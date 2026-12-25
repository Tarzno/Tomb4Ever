#include "../tomb4/pch.h"
#include "spotcam.h"
#include "tomb4fx.h"
#include "../specific/3dmath.h"
#include "control.h"
#include "camera.h"
#include "switch.h"
#include "../specific/dxshell.h"
#include "../specific/input.h"
#include "lara.h"
#include "gameflow.h"
#include "../tomb4/tomb4.h"
#include "trng/trng.h"
#include "trng/trng_condition.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_standby.h"
#include "trng/trng_automaticfov.h"

SPOTCAM SpotCam[MAXIMUM_SPOTCAMS];
int32_t bTrackCamInit = 0;
int32_t bUseSpotCam = 0;
int32_t bDisableLaraControl = 0;
int16_t LastSequence;
int16_t CurrentFov;
int16_t number_spotcams;

static PHD_VECTOR LaraFixedPosition;
static PHD_VECTOR InitialCameraPosition;
static PHD_VECTOR InitialCameraTarget;

static int32_t camera_xposition[18];
static int32_t camera_yposition[18];
static int32_t camera_zposition[18];
static int32_t camera_xtarget[18];
static int32_t camera_ytarget[18];
static int32_t camera_ztarget[18];
static int32_t camera_roll[18];
static int32_t camera_fov[18];
static int32_t camera_speed[18];
static int32_t CameraFade;
static int32_t LaraHealth;
static int32_t LaraAir;
static int32_t spline_to_camera;
static int32_t spline_from_camera;
static int32_t bCheckTrigger = 0;
static int32_t current_spline_position;
static int16_t current_sequence;
static int16_t current_spline_camera;
static int16_t current_camera_cnt;
static int16_t first_camera;
static int16_t last_camera;
static int16_t InitialCameraRoom;
static int16_t LastFov;
static int16_t spotcam_timer;
static int16_t spotcam_loopcnt;
static uint8_t SpotRemap[CAMERA_COUNT];
static uint8_t CameraCnt[CAMERA_COUNT];

void SetSplineData(int32_t num, int32_t cam) {
	SPOTCAM* spotcam;
	ITEM_INFO* item;

	spotcam = &SpotCam[cam];

	camera_xposition[num] = spotcam->x;
	camera_yposition[num] = spotcam->y;
	camera_zposition[num] = spotcam->z;
	camera_xtarget[num] = spotcam->tx;
	camera_ytarget[num] = spotcam->ty;
	camera_ztarget[num] = spotcam->tz;

	if (spotcam->flags & 0x10) {
		camera_xtarget[num] = LaraFixedPosition.x;
		camera_ytarget[num] = LaraFixedPosition.y;
		camera_ztarget[num] = LaraFixedPosition.z;
	} else {
		camera_xtarget[num] = spotcam->tx;
		camera_ytarget[num] = spotcam->ty;
		camera_ztarget[num] = spotcam->tz;
	}

	if (spotcam->flags & 2) {
		item = &items[spotcam->timer];

		if (item) {
			camera_xtarget[num] = item->pos.x_pos;
			camera_ytarget[num] = item->pos.y_pos;
			camera_ztarget[num] = item->pos.z_pos;
		}
	}

	camera_roll[num] = spotcam->roll;
	camera_speed[num] = spotcam->speed;
	camera_fov[num] = spotcam->fov;
}


// T4P_DEBUG_SPOTCAM_STOP - report every place a running flyby is cancelled.
// A flyby that dies one frame after starting looks identical to one that was
// never started, and this engine has six different places that can clear
// bUseSpotCam; this says which one did it. Only fires on a real cancellation
// (bUseSpotCam was actually set), so it stays quiet during normal play.
// Finding that TRNG flipeffect 120 was killing Movement At The Monastery's
// intro flyby took one run with this.
void NGDebugSpotCamStop(const char* where) {
	static const char* enabled = nullptr;
	static bool checked = false;
	if (!checked) {
		checked = true;
		enabled = T4P_GETENV("T4P_DEBUG_SPOTCAM_STOP");
	}
	if (!enabled || !bUseSpotCam) {
		return;
	}

	fprintf(stderr, "SPOTCAM_STOP: gc=%u cancelled by %s (sequence %d, camera %d of %d..%d)\n",
	        (uint32_t)GlobalCounter, where, LastSequence, current_spline_camera, first_camera, last_camera);
	fflush(stderr);
}

// The cut back to Lara at the end of a fly-by (flag 0x40, and TRNG's Escape
// key). The exe puts the camera and the lens back while the fly-by's last frame
// has still to be drawn: its view matrix is made, but the sky is placed by the
// camera's position (0x44E3FC) and the rooms are gathered from its room, so that
// one frame has a black sky. An error, corrected in every game
// (log 1213): the frame is drawn as the fly-by left it, and the
// camera goes back at the start of the next one, before anything reads it.
static bool cut_pending = false;
static int16_t cut_fov;                // the fly-by's lens; another one set since stays
static bool cut_made = false;
static uint32_t cut_made_frame;

void SpotCamFinishCut() {
	if (!cut_pending)
		return;

	cut_pending = false;
	camera.pos.x = InitialCameraPosition.x;
	camera.pos.y = InitialCameraPosition.y;
	camera.pos.z = InitialCameraPosition.z;
	camera.target.x = InitialCameraTarget.x;
	camera.target.y = InitialCameraTarget.y;
	camera.target.z = InitialCameraTarget.z;
	camera.pos.room_number = InitialCameraRoom;

	if (CurrentFov == cut_fov)
		SpotcamResetFOV();

	cut_made = true;
	cut_made_frame = GlobalCounter;
}

bool SpotCamCutPending() {
	return cut_pending;
}

void InitialiseSpotCam(int16_t Sequence) {
	SPOTCAM* s;
	int32_t next_spline_camera, num;

	if (Sequence >= CAMERA_COUNT) {
		// Invalid spotcam!
		return;
	}

	if (bTrackCamInit && Sequence == LastSequence) {
		bTrackCamInit = 0;
		return;
	}

	SpotCamFinishCut();   // the next one starts from there

	// Until log 1037 a guard stood here: "a fly-by is on and it is this one:
	// leave". It was written for a group performed every frame (the Monastery's
	// idle fly-by), whose fly-by snapped back to its first camera - but every
	// caller sets bUseSpotCam BEFORE the call, so the same fly-by started twice
	// with no other between was never set up the second time and stood wherever
	// the first had ended. The exe has no such test (0x45F600); what keeps a
	// running fly-by going is the callers', see ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE.

	LastFov = CurrentFov;
	CameraFade = -1;
	LastSequence = Sequence;
	bTrackCamInit = 0;
	spotcam_timer = 0;
	spotcam_loopcnt = 0;
	bDisableLaraControl = 0;
	LaraHealth = lara_item->hit_points;
	LaraAir = lara.air;
	InitialCameraTarget.x = camera.target.x;
	InitialCameraTarget.y = camera.target.y;
	InitialCameraTarget.z = camera.target.z;
	InitialCameraPosition.x = camera.pos.x;
	InitialCameraPosition.y = camera.pos.y;
	InitialCameraPosition.z = camera.pos.z;
	InitialCameraRoom = camera.pos.room_number;
	LaraFixedPosition.x = lara_item->pos.x_pos;
	LaraFixedPosition.y = lara_item->pos.y_pos;
	LaraFixedPosition.z = lara_item->pos.z_pos;
	current_sequence = Sequence;
	current_spline_camera = 0;

	for (int32_t i = 0; i < SpotRemap[Sequence]; i++)
		current_spline_camera += CameraCnt[i];

	current_camera_cnt = CameraCnt[SpotRemap[Sequence]];

	// TEMP DEBUG (Movement At The Monastery idle-flyby repro): confirm what
	// InitialiseSpotCam(14) - the real, engine-fired sequence for this
	// checkpoint's ENV_PLAYER_IS_SLEEPING flyby - actually resolves to.
	if (T4P_GETENV("T4P_DEBUG_SPOTCAM_INIT")) {
		fprintf(stderr, "SPOTCAM_INIT: level=%d Sequence=%d SpotRemap[Seq]=%d current_spline_camera=%d current_camera_cnt=%d\n",
		        (int32_t)gfCurrentLevel, Sequence, SpotRemap[Sequence], current_spline_camera, current_camera_cnt);
		fflush(stderr);
	}
	first_camera = current_spline_camera;
	last_camera = first_camera + current_camera_cnt - 1;
	current_spline_position = 0;
	spline_to_camera = 0;
	s = &SpotCam[current_spline_camera];

	if (s->flags & 0x400 || gfGameMode == GF_GAME_MODE_TITLE) {
		bDisableLaraControl = 1;

		if (gfGameMode != GF_GAME_MODE_TITLE)
			SetFadeClip(NGFlepExePatches()->flyby_bars_height[0], 1);   // 16 (0x45F78F), a Customizer constant (log 745)
	}

	if (s->flags & 8) {
		spline_from_camera = 0;
		num = 0;
		SetSplineData(num, first_camera);	//INLINED
		num++;
		next_spline_camera = first_camera;

		for (int32_t i = 0; i < current_camera_cnt; i++) {
			SetSplineData(num, next_spline_camera);	//INLINED
			num++;
			next_spline_camera++;
		}

		SetSplineData(num, last_camera);	//INLINED
	} else if (s->flags & 1) {
		spline_from_camera = 0;
		num = 0;
		next_spline_camera = current_spline_camera;
		SetSplineData(num, next_spline_camera);	//INLINED
		num++;

		while (num < 4) {
			if (next_spline_camera > last_camera)
				next_spline_camera = first_camera;

			SetSplineData(num, next_spline_camera);
			num++;
			next_spline_camera++;
		}

		current_spline_camera++;

		if (current_spline_camera > last_camera)
			current_spline_camera = first_camera;

		if (s->flags & 0x4000)
			bCheckTrigger = 1;
	} else {
		spline_from_camera = 1;
		camera_xtarget[0] = InitialCameraTarget.x;
		camera_ytarget[0] = InitialCameraTarget.y;
		camera_ztarget[0] = InitialCameraTarget.z;
		camera_xposition[0] = InitialCameraPosition.x;
		camera_yposition[0] = InitialCameraPosition.y;
		camera_zposition[0] = InitialCameraPosition.z;
		camera_roll[0] = 0;
		camera_fov[0] = CurrentFov;
		camera_speed[0] = s->speed;
		camera_xposition[1] = camera_xposition[0];
		camera_yposition[1] = camera_yposition[0];
		camera_zposition[1] = camera_zposition[0];
		camera_xtarget[1] = camera_xtarget[0];
		camera_ytarget[1] = camera_ytarget[0];
		camera_ztarget[1] = camera_ztarget[0];
		camera_roll[1] = camera_roll[0];
		camera_fov[1] = camera_fov[0];
		camera_speed[1] = camera_speed[0];
		num = current_spline_camera;
		SetSplineData(2, num);
		num++;

		if (num > last_camera)
			num = first_camera;

		SetSplineData(3, num);
	}
}

// A fly-by that switches Lara's control off writes her hit points back to what
// they were when it started, on every frame (CalculateSpotCams; exe 0x45FE5F).
// In the original the medipack keys work all the same: the pack is spent and
// the healing undone on the next frame. An error, and a deliberate deviation
// here in every game:
//  - the keys do nothing while the hit points are held, so the pack is kept;
//  - a pack used while they are NOT held - some flights give the control back
//    and take it again later - or from an inventory a script opened raises the
//    value held, so that the hold cannot take the healing back.
// Damage is undone as in the original.
bool SpotCamHoldsLaraHealth() {
	return bUseSpotCam && bDisableLaraControl;
}

void SpotCamKeepMedipack(bool air) {
	if (bUseSpotCam && lara_item->hit_points > LaraHealth)
		LaraHealth = lara_item->hit_points;
	if (air && bUseSpotCam && lara.air > LaraAir)   // ClassicInventory's items that give air (log 1259)
		LaraAir = lara.air;
}

void InitSpotCamSequences() {
	uint8_t s, cc, ce;

	bTrackCamInit = 0;
	cut_pending = false;
	cut_made = false;
	// Reset LastSequence on every level (re)load: the title's own fly-by leaves it
	// set, and a "same sequence" of another level is a chance hit. (With the guard
	// InitialiseSpotCam had until log 1037 that hit skipped a fly-by altogether -
	// AnotherBloodyChristmas' end-of-level chain, log 321.) -1 is no sequence.
	LastSequence = -1;

	if (number_spotcams) {
		ce = 0;
		s = SpotCam[0].sequence;
		cc = 1;

		for (int32_t i = 1; i < number_spotcams; i++) {
			if (SpotCam[i].sequence == s)
				cc++;
			else {
				CameraCnt[ce] = cc;
				SpotRemap[s] = ce;
				s = SpotCam[i].sequence;
				cc = 1;
				ce++;
			}
		}

		CameraCnt[ce] = cc;
		SpotRemap[s] = ce;
	}

	if (T4P_GETENV("T4P_DEBUG_SPOTCAM_INIT")) {
		fprintf(stderr, "SPOTCAM_SEQ_INIT: level=%d number_spotcams=%d CameraCnt[0]=%d SpotRemap[0]=%d\n",
		        (int32_t)gfCurrentLevel, (int32_t)number_spotcams, (int32_t)CameraCnt[0], (int32_t)SpotRemap[0]);
		fflush(stderr);
	}
}

int32_t Spline(int32_t x, int32_t* knots, int32_t nk) {
	int32_t* k;
	int32_t span, c1, c2;

	span = x * (nk - 3) >> 16;

	if (span >= nk - 3)
		span = nk - 4;

	k = &knots[span];
	x = x * (nk - 3) - span * 65536;
	c1 = (k[1] >> 1) - (k[2] >> 1) - k[2] + k[1] + (k[3] >> 1) + ((-k[0] - 1) >> 1);
	c2 = 2 * k[2] - 2 * k[1] - (k[1] >> 1) - (k[3] >> 1) + k[0];
	return ((int64_t)x * (((int64_t)x * (((int64_t)x * c1 >> 16) + c2) >> 16) + (k[2] >> 1) + ((-k[0] - 1) >> 1)) >> 16) + k[1];
}

// A sequence is over: the engine's own end (exe 0x460C36) and TRNG's Escape key
// (DisabilitaFly, 1.3.0.7 0x10003ddc - the same instructions over again, always
// with the cut back to where the camera stood when the fly-by began).
static void EndSpotCam(bool cut_back) {
	SetFadeClip(0, 1);
	bUseSpotCam = 0;
	bDisableLaraControl = 0;
	bCheckTrigger = 0;
	camera.old_type = FIXED_CAMERA;
	camera.type = CHASE_CAMERA;
	camera.speed = 1;

	if (cut_back) {
		cut_pending = true;
		cut_fov = CurrentFov;
	} else
		SpotcamResetFOV();
}

// TRNG's two fly-by keys, the rest of its patch 0xB0 at the head of
// CalculateSpotCams (log 1213; 1.3.0.7 0x100ccdca, then 0x100ccd7d). True: the
// routine is left at once.
//  - CUST_PAUSE_FLY_CAMERA: the sequence stands still while the key is down, the
//    world runs on. (TRNG sets the tracking flag and calls InitialiseSpotCam for
//    the same sequence, which only clears the flag again and leaves.)
//  - CUST_ESCAPE_FLY_CAMERA: the sequence ends.
// The keys are read in the raw key array, as condition 12 reads it: a script's
// key is a place on the keyboard.
//
// Two errors of TRNG's are corrected:
//  - not on the title screen. A [Title] setting is every level's, and there
//    Escape - the way out of the options - ended the background's fly-by for
//    good: the camera went to the hidden Lara of the title level;
//  - Lara's hit points and air are held while the fly-by stands still, as during
//    the rest of it (CalculateSpotCams; TRNG leaves before that line).
static bool NGFlybyKeys() {
	if (!ng_script_is_trng || gfGameMode == GF_GAME_MODE_TITLE)
		return false;

	const MOD_LEVEL_MISC_INFO* misc = get_game_mod_level_misc_info(gfCurrentLevel);
	static const bool trace = T4P_GETENV("T4P_DEBUG_FLYBY_KEYS") != nullptr;
	const bool pause = misc->flyby_pause && NGScancodeIsDown(misc->flyby_pause_key);
	const bool escape = !pause && misc->flyby_escape && NGScancodeIsDown(misc->flyby_escape_key);

	if (!pause && !escape)
		return false;

	// The view is the last one made. When the camera was put back at the top of
	// this very frame (a fly-by that follows another at once, the key still
	// down) it is the old fly-by's: make the one that belongs to the camera.
	if (cut_made && cut_made_frame == (uint32_t)GlobalCounter)
		phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);

	if (pause) {
		bTrackCamInit = 0;

		if (trace) {
			fprintf(stderr, "FLYBY_KEYS: gc=%u held: sequence %d camera %d position %d, Lara's hit points %d\n", (uint32_t)GlobalCounter,
			        (int32_t)LastSequence, (int32_t)current_spline_camera, current_spline_position, (int32_t)lara_item->hit_points);
			fflush(stderr);
		}

		return true;
	}

	if (trace) {
		fprintf(stderr, "FLYBY_KEYS: gc=%u ended: sequence %d camera %d position %d\n", (uint32_t)GlobalCounter,
		        (int32_t)LastSequence, (int32_t)current_spline_camera, current_spline_position);
		fflush(stderr);
	}

	NGDebugSpotCamStop("CUST_ESCAPE_FLY_CAMERA");
	EndSpotCam(true);
	return true;
}

void CalculateSpotCams() {
	SPOTCAM* FirstCam;
	SPOTCAM* CurrentCam;
	ITEM_INFO* item;
	CAMERA_INFO backup;
	camera_type ctype;
	int32_t cpx, cpy, cpz, ctx, cty, ctz, cspeed, cfov, croll, next_spline_camera, num;
	int32_t cs, cp, clen, tlen, cx, cy, cz, lx, ly, lz, sp;
	static int32_t bFirstLook = 0;
	int16_t spline_cnt;

	NGStandbyFlybyFrame();   // TRNG's patch 0xB0: the idle clock (log 1020)

	if (bDisableLaraControl) {
		lara_item->hit_points = (int16_t)LaraHealth;
		lara.air = (int16_t)LaraAir;
	}

	if (NGFlybyKeys())
		return;

	FirstCam = &SpotCam[first_camera];
	sp = 0;

	if (FirstCam->flags & 8)
		spline_cnt = current_camera_cnt + 2;
	else
		spline_cnt = 4;

	cpx = Spline(current_spline_position, camera_xposition, spline_cnt);
	cpy = Spline(current_spline_position, camera_yposition, spline_cnt);
	cpz = Spline(current_spline_position, camera_zposition, spline_cnt);
	ctx = Spline(current_spline_position, camera_xtarget, spline_cnt);
	cty = Spline(current_spline_position, camera_ytarget, spline_cnt);
	ctz = Spline(current_spline_position, camera_ztarget, spline_cnt);
	cspeed = Spline(current_spline_position, camera_speed, spline_cnt);
	croll = Spline(current_spline_position, camera_roll, spline_cnt);
	cfov = Spline(current_spline_position, camera_fov, spline_cnt);
	CurrentCam = &SpotCam[current_spline_camera];

	// TEMP DEBUG (Movement At The Monastery idle-flyby repro): the flyby
	// activates and positions the camera at the first point, but never
	// advances - check whether current_spline_position/cspeed/spotcam_timer
	// are actually progressing frame to frame.
	if (T4P_GETENV("T4P_DEBUG_SPOTCAM_CALC")) {
		static int32_t dbg_frame = 0;
		fprintf(stderr, "SPOTCAM_CALC[%d]: level=%d pos=(%d,%d,%d) target=(%d,%d,%d) current_spline_position=%d cspeed=%d spotcam_timer=%d current_spline_camera=%d first_camera=%d last_camera=%d FirstCamFlags=%04x CurrentCamFlags=%04x\n",
		        dbg_frame++, (int32_t)gfCurrentLevel, cpx, cpy, cpz, ctx, cty, ctz, current_spline_position, cspeed, spotcam_timer, current_spline_camera, first_camera, last_camera, (uint16_t)FirstCam->flags, (uint16_t)CurrentCam->flags);
		fflush(stderr);
	}

	if (CurrentCam->flags & 0x1000 && CameraFade != current_spline_camera)
		CameraFade = current_spline_camera;

	if (CurrentCam->flags & 0x2000 && CameraFade != current_spline_camera)
		CameraFade = current_spline_camera;

	if (FirstCam->flags & 8) {
		cp = 0;
		cs = 0x2000;
		lx = lara_item->pos.x_pos;
		ly = lara_item->pos.y_pos;
		lz = lara_item->pos.z_pos;

		for (int32_t i = 0; i < 8; i++) {
			tlen = 0x10000;

			for (int32_t j = 0; j < 8; j++) {
				cx = Spline(sp, camera_xposition, spline_cnt) - lx;
				cy = Spline(sp, camera_yposition, spline_cnt) - ly;
				cz = Spline(sp, camera_zposition, spline_cnt) - lz;
				clen = phd_sqrt(SQUARE(cx) + SQUARE(cy) + SQUARE(cz));

				if (clen <= tlen) {
					cp = sp;
					tlen = clen;
				}

				sp += cs;

				if (sp > 0x10000)
					break;
			}

			cs >>= 1;
			sp = cp - (cs << 1);

			if (sp < 0)
				sp = 0;
		}

		current_spline_position += (cp - current_spline_position) >> 5;

		if (FirstCam->flags & 1) {
			if (abs(cp - current_spline_position) > 0x8000)
				current_spline_position = cp;
		}

		// The position itself is held to 0 - 0x10000 (exe 0x4600D1); the port
		// tested cp, which is never outside (log 1058).
		if (current_spline_position < 0)
			current_spline_position = 0;
		else if (current_spline_position > 0x10000)
			current_spline_position = 0x10000;
	} else if (!spotcam_timer)
		current_spline_position += cspeed;


	if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
		fprintf(stderr, "STANDBY_TRACE: spotcam frame=%u raw_input=0x%x IN_LOOK=%d gun_status=%d flags0x200=%d\n",
		        (uint32_t)GlobalCounter, raw_input_this_frame, (raw_input_this_frame & IN_LOOK) != 0, lara.gun_status, (FirstCam->flags & 0x200) != 0);
		fflush(stderr);
	}

	// Use the raw pre-debounce input, not `input`: while Lara holds a torch
	// (or has a weapon drawn), gun_status is LG_READY and S_UpdateInput's
	// look-vs-target-lock debounce fully swallows the first ~6 frames of
	// every Look press, so a normal quick tap never shows up in `input` at
	// all. That made this "hold Look to peek at your own camera during an
	// idle/spotcam flyby" override - the only real interrupt this sequence
	// has - silently do nothing for a torch-equipped tap, even though the
	// same tap without a weapon drawn works immediately.
	if (!(raw_input_this_frame & IN_LOOK))
		bFirstLook = 0;

	if (FirstCam->flags & 0x200 || !(raw_input_this_frame & IN_LOOK) || gfGameMode == GF_GAME_MODE_TITLE) {
		camera.pos.x = cpx;
		camera.pos.y = cpy;
		camera.pos.z = cpz;

		if (FirstCam->flags & 0x28) {
			camera.target.x = lara_item->pos.x_pos;
			camera.target.y = lara_item->pos.y_pos;
			camera.target.z = lara_item->pos.z_pos;
		} else {
			camera.target.x = ctx;
			camera.target.y = cty;
			camera.target.z = ctz;
		}

		if (CurrentCam->flags & 2) {
			item = &items[SpotCam[current_spline_camera].timer];

			if (item) {
				camera.target.x = item->pos.x_pos;
				camera.target.y = item->pos.y_pos;
				camera.target.z = item->pos.z_pos;
			}
		}

		if (IsRoomOutside(cpx, cpy, cpz) == -2) {
			camera.pos.room_number = SpotCam[current_spline_camera].room_number;
			GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &camera.pos.room_number);
		} else
			camera.pos.room_number = IsRoomOutsideNo;

		// FLEP "Quake camera" (stub behind 0x460297, log 748): flybys shake too.
		NGFlepSpotcamBounce();

		AlterFOV((int16_t)cfov);
		phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, (int16_t)croll);

		if (bCheckTrigger) {
			ctype = camera.type;
			camera.type = HEAVY_CAMERA;

			if (gfCurrentLevel)
				TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 1, 0);
			else {
				TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 0, 0);
				TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 1, 0);
			}

			camera.type = ctype;
			bCheckTrigger = 0;
		}

		if (FirstCam->flags & 8)
			bTrackCamInit = 1;
		else if (current_spline_position > 0x10000 - cspeed) {
			if (CurrentCam->flags & 0x4000)
				bCheckTrigger = 1;

			if (CurrentCam->flags & 0x100) {
				if (spotcam_timer)
					spotcam_timer--;
				else
					spotcam_timer = SpotCam[current_spline_camera].timer >> 4;
			}

			if (!spotcam_timer) {
				current_spline_position = 0;

				if (current_spline_camera == first_camera)
					next_spline_camera = last_camera;
				else
					next_spline_camera = current_spline_camera - 1;

				num = 1;

				if (spline_from_camera) {
					spline_from_camera = 0;
					next_spline_camera = first_camera - 1;
				} else {
					if (CurrentCam->flags & 0x800)
						bDisableLaraControl = 0;

					if (CurrentCam->flags & 0x400) {
						SetFadeClip(NGFlepExePatches()->flyby_bars_height[1], 1);   // 16 (0x460479)
						bDisableLaraControl = 1;
					}

					num = 0;

					if (CurrentCam->flags & 0x80) {
						next_spline_camera = first_camera + (SpotCam[current_spline_camera].timer & 0xF);
						current_spline_camera = (int16_t)next_spline_camera;
						SetSplineData(num, next_spline_camera);	//INLINED
						num = 1;
					}

					SetSplineData(num, next_spline_camera);	//INLINED
					num++;
				}

				next_spline_camera++;

				while (num < 4) {
					if (FirstCam->flags & 4) {
						if (next_spline_camera > last_camera)
							next_spline_camera = first_camera;
					} else if (next_spline_camera > last_camera)
						next_spline_camera = last_camera;

					SetSplineData(num, next_spline_camera);	//INLINED
					next_spline_camera++;
					num++;
				}

				current_spline_camera++;

				if (current_spline_camera > last_camera) {
					if (FirstCam->flags & 4) {
						spotcam_loopcnt++;
						current_spline_camera = first_camera;
					} else if (FirstCam->flags & 0x40 || spline_to_camera) {
						if (bCheckTrigger) {
							ctype = camera.type;
							camera.type = HEAVY_CAMERA;

							if (gfCurrentLevel)
								TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 1, 0);
							else {
								TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 0, 0);
								TestTriggersAtXYZ(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number, 1, 0);
							}

							// TRNG - in case we've reset the camera sequence via a trigger.
							if (current_spline_camera <= last_camera) {
								return;
							}

							camera.type = ctype;
							bCheckTrigger = 0;
						}

						NGDebugSpotCamStop("sequence-end");
						EndSpotCam((FirstCam->flags & 0x40) != 0);
					} else {
						current_spline_camera--;
						SetSplineData(0, current_spline_camera - 1);	//both inlined
						SetSplineData(1, current_spline_camera);
						memcpy(&backup, &camera, sizeof(CAMERA_INFO));
						camera.old_type = FIXED_CAMERA;
						camera.type = CHASE_CAMERA;
						camera.speed = 1;
						CalculateCamera();
						camera_fov[2] = CurrentFov;
						InitialCameraPosition.x = camera.pos.x;
						InitialCameraPosition.y = camera.pos.y;
						InitialCameraPosition.z = camera.pos.z;
						InitialCameraTarget.x = camera.target.x;
						InitialCameraTarget.y = camera.target.y;
						InitialCameraTarget.z = camera.target.z;
						camera_xposition[2] = camera.pos.x;
						camera_yposition[2] = camera.pos.y;
						camera_zposition[2] = camera.pos.z;
						camera_xtarget[2] = camera.target.x;
						camera_ytarget[2] = camera.target.y;
						camera_ztarget[2] = camera.target.z;
						camera_roll[2] = 0;
						camera_roll[3] = 0;   // exe 0x460B6C: the stale roll of the last segment bent the glide back to Lara (log 1058)
						camera_speed[2] = camera_speed[1];
						camera_xposition[3] = camera.pos.x;
						camera_yposition[3] = camera.pos.y;
						camera_zposition[3] = camera.pos.z;
						camera_xtarget[3] = camera.target.x;
						camera_ytarget[3] = camera.target.y;
						camera_ztarget[3] = camera.target.z;
						camera_fov[3] = CurrentFov;
						camera_speed[3] = camera_speed[1] >> 1;
						memcpy(&camera, &backup, sizeof(CAMERA_INFO));
						phd_LookAt(backup.pos.x, backup.pos.y, backup.pos.z, backup.target.x, backup.target.y, backup.target.z, (int16_t)croll);
						spline_to_camera = 1;
					}
				}
			}
		}
	} else if (FirstCam->flags & 8) {
		if (!bFirstLook) {
			camera.old_type = FIXED_CAMERA;
			bFirstLook = 1;
		}

		CalculateCamera();
	} else {
		NGDebugSpotCamStop("sequence-finished");
		SetFadeClip(0, 1);
		bUseSpotCam = 0;
		bDisableLaraControl = 0;
		camera.speed = 1;
		SpotcamResetFOV();
		CalculateCamera();
		bCheckTrigger = 0;
	}
}

// The angle from before the fly-by, or the one the level chose with Plugin_AutomaticFov (log 1264).
void SpotcamResetFOV() {
	AlterFOV(NGAutomaticFovHasOwnNormal() ? NGAutomaticFovNormal() : LastFov);
}

// T4Larson's FLYBY_STOP: the fly-by's own end, wherever it stands; nothing when none runs.
void SpotcamStopNow() {
	if (!bUseSpotCam)
		return;
	NGDebugSpotCamStop("FURR FLYBY_STOP");
	EndSpotCam(false);
}

// The level went back to the standard angle while a fly-by runs: what the fly-by's end brings back.
void SpotcamForgetFOV() {
	LastFov = DEGREES_TO_ROTATION(DEFAULT_FOV);
}

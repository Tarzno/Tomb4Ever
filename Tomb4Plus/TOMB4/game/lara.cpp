#include "../tomb4/pch.h"

#include "objects/general/clockworkbeetle.h"
#include "objects/general/parallel_bars.h"
#include "objects/general/tightrope.h"

#include "objects/vehicles/bike.h"
#include "objects/vehicles/jeep.h"
#include "objects/vehicles/kayak.h"
#include "objects/vehicles/minecart.h"
#include "objects/vehicles/quadbike.h"

#include "lara.h"
#include "lara_states.h"
#include "trng/trng_flep_patches.h"
#include "objects.h"
#include "laramisc.h"
#include "collide.h"
#include "larafire.h"
#include "control.h"
#include "draw.h"
#include "../specific/audio.h"
#include "../specific/3dmath.h"
#include "sound.h"
#include "laraswim.h"
#include "larasurf.h"
#include "laraclmb.h"
#include "newinv.h"
#include "rope.h"
#include "delstuff.h"
#include "camera.h"
#include "../specific/input.h"
#include "gameflow.h"
#include "tomb4fx.h"
#include "../tomb4/tomb4.h"

#include "trng/trng.h"
#include "trng/trng_drones.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_globaltrigger.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "box.h"
#include "trng/trng_tokyosu.h"
#include "trng/trng_freeclimbing.h"
#include "trng/trng_kitten.h"
#include "trng/trng_vehicle_collision.h"
#include "trng/trng_automaticfov.h"
#include "trep/trep_extras.h"
#include "trng/trng_akyvmix.h"   // NGAkyVMix01UseDisabled (log 1302)

// TRNG keeps both state tables at 256 entries (DLL 0x10153b90 / 0x10153f90 in
// 1.3.0.7), so that a plugin can add states of its own; the entries past the
// last one written here are filled by PadLaraStateTables - TRNG leaves them
// NULL and crashes on a state nobody installed, the port does nothing there.
void(*lara_control_routines[NUM_LARA_STATE_SLOTS])(ITEM_INFO* item, COLL_INFO* coll) = {
	lara_as_walk,
	lara_as_run,
	lara_as_stop,
	lara_as_forwardjump,
	lara_void_func,
	lara_as_fastback,
	lara_as_turn_r,
	lara_as_turn_l,
	lara_as_death,
	lara_as_fastfall,
	lara_as_hang,
	lara_as_reach,
	lara_as_splat,
	lara_as_tread,
	lara_void_func,
	lara_as_compress,
	lara_as_back,
	lara_as_swim,
	lara_as_glide,
	lara_as_null,
	lara_as_fastturn,
	lara_as_stepright,
	lara_as_stepleft,
	lara_void_func,
	lara_as_slide,
	lara_as_backjump,
	lara_as_rightjump,
	lara_as_leftjump,
	lara_as_upjump,
	lara_as_fallback,
	lara_as_hangleft,
	lara_as_hangright,
	lara_as_slideback,
	lara_as_surftread,
	lara_as_surfswim,
	lara_as_dive,
	lara_as_pushblock,
	lara_as_pullblock,
	lara_as_ppready,
	lara_as_pickup,
	lara_as_switchon,
	lara_as_switchon,
	lara_as_usekey,
	lara_as_usepuzzle,
	lara_as_uwdeath,
	lara_void_func,
	lara_as_special,
	lara_as_surfback,
	lara_as_surfleft,
	lara_as_surfright,
	lara_void_func,
	lara_void_func,
	lara_as_swandive,
	lara_as_fastdive,
	lara_as_null,
	lara_as_waterout,
	lara_as_climbstnc,
	lara_as_climbing,
	lara_as_climbleft,
	lara_as_climbend,
	lara_as_climbright,
	lara_as_climbdown,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_as_wade,
	lara_as_waterroll,
	lara_as_pickupflare,
	lara_void_func,
	lara_void_func,
	lara_as_deathslide,
	lara_as_duck,
	lara_as_duck,
	lara_as_dash,
	lara_as_dashdive,
	lara_as_hang2,
	lara_as_monkeyswing,
	lara_as_monkeyl,
	lara_as_monkeyr,
	lara_as_monkey180,
	lara_as_all4s,
	lara_as_crawl,
	lara_as_hangturnl,
	lara_as_hangturnr,
	lara_as_all4turnl,
	lara_as_all4turnr,
	lara_as_crawlb,
	lara_void_func,
	lara_void_func,
	lara_as_controlled,
	lara_as_ropel,
	lara_as_roper,
	lara_as_controlled,
	lara_as_controlled,
	lara_as_controlled,
	lara_as_controlledl,
	lara_as_controlledl,
	lara_as_controlled,
	lara_as_pickup,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_poleleft,
	lara_as_poleright,
	lara_as_pulley,
	lara_as_duckl,
	lara_as_duckr,
	lara_as_extcornerl,
	lara_as_extcornerr,
	lara_as_intcornerl,
	lara_as_intcornerr,
	lara_as_rope,
	lara_as_climbrope,
	lara_as_climbroped,
	lara_as_rope,
	lara_as_rope,
	lara_void_func,
	lara_as_controlled,
	// TRNG - imported from Tomb5
	lara_as_swimcheat,
	lara_as_trpose,
	lara_as_null,
	lara_as_trwalk,
	lara_as_trfall,
	lara_as_trfall,
	lara_as_null,
	lara_as_null,
	lara_as_switchon,
	lara_as_null,
	lara_as_parallelbars,
	lara_as_pbleapoff,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null,
	lara_as_null
};

void(*lara_collision_routines[NUM_LARA_STATE_SLOTS])(ITEM_INFO* item, COLL_INFO* coll) = {
	lara_col_walk,
	lara_col_run,
	lara_col_stop,
	lara_col_forwardjump,
	lara_col_pose,
	lara_col_fastback,
	lara_col_turn_r,
	lara_col_turn_l,
	lara_col_death,
	lara_col_fastfall,
	lara_col_hang,
	lara_col_reach,
	lara_col_splat,
	lara_col_tread,
	lara_col_pose,
	lara_col_compress,
	lara_col_back,
	lara_col_swim,
	lara_col_glide,
	lara_default_col,
	lara_col_pose,
	lara_col_stepright,
	lara_col_stepleft,
	lara_col_roll2,
	lara_col_slide,
	lara_col_backjump,
	lara_col_rightjump,
	lara_col_leftjump,
	lara_col_upjump,
	lara_col_fallback,
	lara_col_hangleft,
	lara_col_hangright,
	lara_col_slideback,
	lara_col_surftread,
	lara_col_surfswim,
	lara_col_dive,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_col_uwdeath,
	lara_col_roll,
	lara_void_func,
	lara_col_surfback,
	lara_col_surfleft,
	lara_col_surfright,
	lara_void_func,
	lara_void_func,
	lara_col_swandive,
	lara_col_fastdive,
	lara_default_col,
	lara_default_col,
	lara_col_climbstnc,
	lara_col_climbing,
	lara_col_climbleft,
	lara_void_func,
	lara_col_climbright,
	lara_col_climbdown,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_col_wade,
	lara_col_waterroll,
	lara_default_col,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_col_duck,
	lara_col_duck,
	lara_col_dash,
	lara_col_dashdive,
	lara_col_hang2,
	lara_col_monkeyswing,
	lara_col_monkeyl,
	lara_col_monkeyr,
	lara_col_monkey180,
	lara_col_all4s,
	lara_col_crawl,
	lara_col_hangturnlr,
	lara_col_hangturnlr,
	lara_col_all4turnlr,
	lara_col_all4turnlr,
	lara_col_crawlb,
	lara_void_func,
	lara_col_crawl2hang,
	lara_default_col,
	lara_void_func,
	lara_void_func,
	lara_default_col,
	lara_void_func,
	lara_void_func,
	lara_col_turnswitch,
	lara_void_func,
	lara_void_func,
	lara_default_col,
	lara_col_polestat,
	lara_col_poleup,
	lara_col_poledown,
	lara_void_func,
	lara_void_func,
	lara_default_col,
	lara_col_ducklr,
	lara_col_ducklr,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_col_rope,
	lara_void_func,
	lara_void_func,
	lara_col_ropefwd,
	lara_col_ropefwd,
	lara_void_func,
	lara_void_func,
	// TRNG - imported from Tomb5
	lara_col_swim,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_default_col,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func,
	lara_void_func
};

static bool PadLaraStateTables() {
	for (int32_t i = 0; i < NUM_LARA_STATE_SLOTS; i++) {
		if (!lara_control_routines[i]) {
			lara_control_routines[i] = lara_void_func;
		}
		if (!lara_collision_routines[i]) {
			lara_collision_routines[i] = lara_void_func;
		}
	}
	return true;
}
static const bool lara_state_tables_padded = PadLaraStateTables();

LARA_INFO lara;
ITEM_INFO* lara_item;
int16_t DashTimer;

static int16_t LeftClimbTab[4] = { HALF_BLOCK_SIZE, BLOCK_SIZE, BLOCK_SIZE * 2, CLICK_SIZE };
static int16_t RightClimbTab[4] = { BLOCK_SIZE * 2, CLICK_SIZE, HALF_BLOCK_SIZE, BLOCK_SIZE };

// Lara leans with the slope while she crawls (TR5's; upstream's, and the Easter Gardens
// plugin's). The TR4 exe has none of it: a DELIBERATE DEVIATION kept at the port's decision
// (2026-12-11, log 1042), with its two side effects taken out - see T4PLaraIsLeaning.
static bool lara_crawl_lean = false;   // the pitch she has now came from here

bool T4PLaraIsLeaning() {
	return lara_crawl_lean && lara_item && lara_item->pos.x_rot && lara.vehicle == NO_ITEM && lara.RopePtr == -1 &&
	       (lara.water_status == LW_ABOVE_WATER || lara.water_status == LW_WADE);
}

static void TiltHer(ITEM_INFO* item, int32_t rad, int32_t height) {
	FLOOR_INFO* floor;
	FVECTOR plane;
	int32_t wy[4];
	int32_t yT, y, wx, wz, dy;
	int16_t room_number, rotX, rotZ;

	if (!tomb4.crawltilt) {
		return;
	}

	yT = item->pos.y_pos - height - 162;
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, yT, item->pos.z_pos, &room_number);
	y = GetHeight(floor, item->pos.x_pos, yT, item->pos.z_pos);

	if (!OnObject) {
		plane.x = -(float)tiltyoff / 4;
		plane.y = -(float)tiltxoff / 4;
	} else {
		wx = item->pos.x_pos & 0xFFFFFC00 | 0xFF;
		wz = item->pos.z_pos & 0xFFFFFC00 | 0xFF;
		room_number = item->room_number;
		floor = GetFloor(wx, yT, wz, &room_number);
		wy[0] = GetHeight(floor, wx, yT, wz);
		wx = item->pos.x_pos & 0xFFFFFC00 | 0x2FF;
		wz = item->pos.z_pos & 0xFFFFFC00 | 0xFF;
		room_number = item->room_number;
		floor = GetFloor(wx, yT, wz, &room_number);
		wy[1] = GetHeight(floor, wx, yT, wz);
		wx = item->pos.x_pos & 0xFFFFFC00 | 0xFF;
		wz = item->pos.z_pos & 0xFFFFFC00 | 0x2FF;
		room_number = item->room_number;
		floor = GetFloor(wx, yT, wz, &room_number);
		wy[2] = GetHeight(floor, wx, yT, wz);
		plane.x = (float)(wy[1] - wy[0]) / HALF_BLOCK_SIZE;
		plane.y = (float)(wy[2] - wy[0]) / HALF_BLOCK_SIZE;
	}

	plane.z = item->pos.y_pos - plane.x * item->pos.x_pos - plane.y * item->pos.z_pos;

	for (int32_t i = 0; i < 4; i++) {
		wx = item->pos.x_pos + (rad * phd_sin(item->pos.y_rot + 0x4000 * i) >> W2V_SHIFT);
		wz = item->pos.z_pos + (rad * phd_cos(item->pos.y_rot + 0x4000 * i) >> W2V_SHIFT);
		room_number = item->room_number;
		floor = GetFloor(wx, yT, wz, &room_number);
		wy[i] = GetHeight(floor, wx, yT, wz);

		if (abs(y - wy[i]) > rad / 2)
			wy[i] = (int32_t)(plane.x * wx + plane.y * wz + plane.z);
	}

	dy = wy[0] - wy[2];
	rotX = (int16_t)phd_atan(2 * rad, dy);

	if (dy > 0 && rotX > 0 || dy < 0 && rotX < 0) {
		rotX = -rotX;
	}

	dy = wy[3] - wy[1];
	rotZ = (int16_t)phd_atan(2 * rad, dy);

	if (dy > 0 && rotZ > 0 || dy < 0 && rotZ < 0) {
		rotZ = -rotZ;
	}

	if (abs(rotX - item->pos.x_rot) < DEGREES_TO_ROTATION(3)) {
		item->pos.x_rot = rotX;
	} else if (rotX > item->pos.x_rot) {
		item->pos.x_rot += DEGREES_TO_ROTATION(3);
	}
	else if (rotX < item->pos.x_rot) {
		item->pos.x_rot -= DEGREES_TO_ROTATION(3);
	}

	if (item->pos.x_rot > 0x2000) {
		item->pos.x_rot = 0x2000;
	} else if (item->pos.x_rot < -0x2000) {
		item->pos.x_rot = -0x2000;
	}

	if (abs(rotZ - item->pos.z_rot) < DEGREES_TO_ROTATION(3)) {
		item->pos.z_rot = rotZ;
	} else if (rotZ > item->pos.z_rot) {
		item->pos.z_rot += DEGREES_TO_ROTATION(3);
	} else if (rotZ < item->pos.z_rot) {
		item->pos.z_rot -= DEGREES_TO_ROTATION(3);
	}

	if (item->pos.z_rot > 0x2000) {
		item->pos.z_rot = 0x2000;
	} else if (item->pos.z_rot < -0x2000) {
		item->pos.z_rot = -0x2000;
	}

	if (item->pos.x_rot)
		lara_crawl_lean = true;
}

void lara_void_func(ITEM_INFO* item, COLL_INFO* coll) {

}

void LaraAboveWater(ITEM_INFO* item, COLL_INFO* coll) {
	// T4P_DEBUG_GUN_STATUS - one line per CHANGE of lara.gun_status, naming the
	// phase of the frame it happened in. gun_status == LG_HANDS_BUSY silently
	// disables every ACTION-driven grab (lara_as_forwardjump/lara_as_fallback ->
	// AS_REACH, lara_col_reach's edge catch, PoleCollision), and its only general
	// clear is the idle-breath rule at the top of LaraControl - which cannot fire
	// while Lara is sliding, falling or otherwise never standing still. "Lara
	// will not grab X any more" is this variable until proven otherwise.
	static int32_t dbg_gs_prev = -1;
	const bool dbg_gs = T4P_GETENV("T4P_DEBUG_GUN_STATUS") != NULL;
#define DBG_GS(where) do { if (dbg_gs && (int32_t)lara.gun_status != dbg_gs_prev) { \
	fprintf(stderr, "GUNSTAT: gc=%u %s %d -> %d anim=%d state=%d frame=%d\n", (uint32_t)GlobalCounter, where, \
	dbg_gs_prev, (int32_t)lara.gun_status, item->anim_number, item->current_anim_state, item->frame_number); \
	fflush(stderr); dbg_gs_prev = (int32_t)lara.gun_status; } } while (0)
	DBG_GS("entry");
	coll->old.x = item->pos.x_pos;
	coll->old.y = item->pos.y_pos;
	coll->old.z = item->pos.z_pos;
	coll->old_anim_state = item->current_anim_state;
	coll->old_anim_number = item->anim_number;
	coll->old_frame_number = item->frame_number;
	coll->radius = 100;
	coll->trigger_index = 0;
	coll->slopes_are_walls = 0;
	coll->slopes_are_pits = 0;
	coll->lava_is_pit = 0;
	coll->enable_baddie_push = true;
	coll->enable_spaz = true;

	// On FLEP's minecart and quad bike she looks left and right on her own (hook at
	// exe 0x420996, in front of the stock test).
	NGFlepVehicleLook();

	if (input & IN_LOOK && lara.look) {
		LookLeftRight();
	} else {
		ResetLook();
	}

	lara.look = 1;

	// FLEP's vehicles come before TRNG's (hook at exe 0x4209C3, log 1315). Once Lara has left the cart, or a quad bike
	// has blown up, the rest of her frame runs on foot.
	if (IsOnQuadBike()) {
		if (QuadBikeControl())
			return;
	} else if (lara.vehicle != NO_ITEM && NGMineCartSlot() >= 0 && items[lara.vehicle].object_number == NGMineCartSlot()) {
		if (MineCartControl())
			return;
	} else if (lara.vehicle != NO_ITEM) {
		// TRNG's EseguiVeicoli (patch 0xE here, exe 0x4209C9): the jeep, the motorbike and
		// the kayak run their control routine with TRNG's vehicle collision on - the objects
		// and statics near them are floor or wall (log 1065). In the games that are not TRNG
		// games too, by the port's ruling (log 1066): their own engine lets a vehicle pass
		// through everything. The kayak exists only in TRNG games.
		const int16_t vehicle_slot = items[lara.vehicle].object_number;
		const bool ng_vehicle = vehicle_slot == T4PlusGetMotorbikeSlotID() || vehicle_slot == T4PlusGetJeepSlotID() ||
		                        (NGKayakSlot() >= 0 && vehicle_slot == NGKayakSlot());

		if (ng_vehicle) {
			NGVehicleCollisionBegin(lara.vehicle);
		}

		if (items[lara.vehicle].object_number == T4PlusGetMotorbikeSlotID()) {
			BikeControl(lara.vehicle);
		} else if (items[lara.vehicle].object_number == T4PlusGetJeepSlotID()) {
			JeepControl(lara.vehicle);
		} else if (NGKayakSlot() >= 0 && items[lara.vehicle].object_number == NGKayakSlot()) {
			KayakControl();
		}

		NGVehicleCollisionEnd();
		return;
	}

	if (item->current_anim_state != AS_DEATH && gfLevelFlags & GF_TRAIN && item->pos.y_pos >= 0) {
		if (item->pos.z_pos <= 51900 || item->pos.z_pos >= 53554) {
			ForcedFixedCamera.y = -BLOCK_SIZE;
			ForcedFixedCamera.z = item->pos.z_pos > 51900 ? 55296 : 50176;
		} else {
			ForcedFixedCamera.y = -(CLICK_SIZE + HALF_CLICK_SIZE);
			ForcedFixedCamera.z = 52736;
		}

		ForcedFixedCamera.x = item->pos.x_pos;
		ForcedFixedCamera.room_number = item->room_number;
		UseForcedFixedCamera = 1;
		item->anim_number = LARA_ANIM_TRAINDEATH;
		item->frame_number = anims[LARA_ANIM_TRAINDEATH].frame_base;
		item->current_anim_state = AS_DEATH;
		item->pos.y_rot = -0x4000;
		item->gravity_status = 0;
		item->fallspeed = 0;
		item->speed = 0;
	}

	// T4P_DEBUG_PB_ACTION (log 1180): ACTION for her own routines only, taken
	// away again after the collision routine (parallel_bars.cpp).
	const bool dbg_pb_action = !(input & IN_ACTION) && NGDebugParallelBarsAction(item);
	ng_debug_pb_action_for_records = dbg_pb_action;

	if (dbg_pb_action)
		input |= IN_ACTION;

	{
		const int16_t ng_state_run = item->current_anim_state;
		lara_control_routines[ng_state_run](item, coll);
		// Plugin_TokyoSU's CB_STATE_ID_LARA_CTRL / CBT_AFTER callback for
		// state 8 (the camera of a creature's kill scene); idle otherwise.
		if (ng_state_run == AS_DEATH) {
			NGTokyoSUAfterLaraDeathState();
		}
		// Plugin_Freeclimbing_Krystian's CBT_AFTER callbacks for states 10, 11,
		// 56, 61 and 75; idle unless the level names the plugin's slot.
		NGFreeclimbAfterLaraControl(item, coll);
	}
	DBG_GS("after_state_routine");

	if (item->pos.z_rot < -DEGREES_TO_ROTATION(1)) {
		item->pos.z_rot += DEGREES_TO_ROTATION(1);
	} else if (item->pos.z_rot > DEGREES_TO_ROTATION(1)) {
		item->pos.z_rot -= DEGREES_TO_ROTATION(1);
	} else {
		item->pos.z_rot = 0;
	}

	// Her pitch levels out a degree a frame: upstream's step, not the exe's (0x420AD2 levels the roll only; the crawl
	// lean needs it). Where the game ships Plugin_Kitten, its CB_CYCLE_END does the same at the end of the cycle
	// (log 1130) and this one stands aside, so it is not done twice.
	if (NGKittenLevelsLaraPitch()) {
		if (!item->pos.x_rot)
			lara_crawl_lean = false;
	} else if (item->pos.x_rot < -DEGREES_TO_ROTATION(1)) {
		item->pos.x_rot += DEGREES_TO_ROTATION(1);
	} else if (item->pos.x_rot > DEGREES_TO_ROTATION(1)) {
		item->pos.x_rot -= DEGREES_TO_ROTATION(1);
	} else {
		item->pos.x_rot = 0;
		lara_crawl_lean = false;
	}

	if (lara.turn_rate < -LARA_TURN_DECREMENT) {
		lara.turn_rate += LARA_TURN_DECREMENT;
	} else if (lara.turn_rate > LARA_TURN_DECREMENT) {
		lara.turn_rate -= LARA_TURN_DECREMENT;
	} else {
		lara.turn_rate = 0;
	}

	item->pos.y_rot += lara.turn_rate;
	int32_t dbg_bx = item->pos.x_pos, dbg_bz = item->pos.z_pos;
	AnimateLara(item);
	DBG_GS("after_AnimateLara");
	int32_t dbg_ax = item->pos.x_pos, dbg_az = item->pos.z_pos;
	LaraBaddieCollision(item, coll);
	DBG_GS("after_LaraBaddieCollision");
	if (T4P_GETENV("T4P_DEBUG_COLL_TRACE")) {
		fprintf(stderr, "MOVESEQ: gc=%u before_anim=(%d,%d) after_anim=(%d,%d) after_baddie=(%d,%d) state=%d anim=%d speed=%d fallspeed=%d\n",
		        (uint32_t)GlobalCounter, dbg_bx, dbg_bz, dbg_ax, dbg_az,
		        item->pos.x_pos, item->pos.z_pos, item->current_anim_state, item->anim_number,
		        item->speed, item->fallspeed);
		fflush(stderr);
	}

	if (lara.vehicle == NO_ITEM) {
		lara_collision_routines[item->current_anim_state](item, coll);
	}
	DBG_GS("after_collision_routine");

	if (dbg_pb_action)
		input &= ~IN_ACTION;

	// TEMP DEBUG (excavator barrier repro): one line per frame with the resolved
	// collision result - coll_type/shift/quadrant plus the front/mid probe
	// heights - to see exactly what stops Lara's forward run.
	if (T4P_GETENV("T4P_DEBUG_COLL_TRACE")) {
		fprintf(stderr, "COLL: gc=%u pos=(%d,%d,%d) yrot=%d quad=%d coll_type=%d shift=(%d,%d,%d) hit_static=%d "
		        "mid(f=%d c=%d t=%d) front(f=%d c=%d t=%d) left(f=%d t=%d) right(f=%d t=%d)\n",
		        (uint32_t)GlobalCounter, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
		        (int32_t)coll->quadrant, (int32_t)coll->coll_type, coll->shift.x, coll->shift.y, coll->shift.z,
		        (int32_t)coll->hit_static,
		        coll->mid_floor, coll->mid_ceiling, coll->mid_type,
		        coll->front_floor, coll->front_ceiling, coll->front_type,
		        coll->left_floor, coll->left_type, coll->right_floor, coll->right_type);
		fflush(stderr);
	}

	UpdateLaraRoom(item, -(LARA_STANDARD_HEIGHT / 2));
	LaraGun();
	DBG_GS("after_LaraGun");

	// TEMP DEBUG (ladder repro): trace Lara's anim/state on every change.
	if (T4P_GETENV("T4P_DEBUG_LARA")) {
		static int32_t dbg_frame = 0;
		static int16_t last_anim = -1;
		static int16_t last_state = -1;
		static int16_t last_hp = -32768;
		dbg_frame++;
		// A frame in which the HP changed is always printed, with the delta:
		// "what hurt Lara" starts from the frame it happened in and the
		// burn flag (7/frame is fire, anything else is not).
		if (last_hp != -32768 && item->hit_points != last_hp) {
			fprintf(stderr, "LARA f=%d gc=%u hp %d -> %d (%+d) burn=%d\n", dbg_frame, (uint32_t)GlobalCounter,
			        (int32_t)last_hp, (int32_t)item->hit_points, (int32_t)(item->hit_points - last_hp), (int32_t)lara.burn);
		}
		last_hp = item->hit_points;
		if (item->anim_number != last_anim || item->current_anim_state != last_state || dbg_frame % 30 == 0) {
			fprintf(stderr, "LARA f=%d anim=%d frm=%d state=%d goal=%d pos=(%d,%d,%d) room=%d yrot=%d climb=%d gun=%d guntype=%d lit=%d armlock=%d hp=%d\n",
			        dbg_frame, item->anim_number, item->frame_number - anims[item->anim_number].frame_base,
			        item->current_anim_state, item->goal_anim_state,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
			        item->pos.y_rot, lara.IsClimbing, lara.gun_status, lara.gun_type, (int32_t)lara.LitTorch, (int32_t)lara.left_arm.lock, item->hit_points);
			fflush(stderr);
			last_anim = item->anim_number;
			last_state = item->current_anim_state;
		}
	}

	// Trace Lara's four weapon-state fields whenever any of them changes. These
	// are the SDK's pFlagsLaraHands / pObjInLaraHandsNow / pObjInLaraHandsNext /
	// pWeaponSelected, which is the vocabulary TRNG's own triggers are written
	// in - so this is the hook for anything that claims to change what Lara is
	// holding or has selected (flipeffects 83, 96, 107, 408 ...).
	if (T4P_GETENV("T4P_DEBUG_WEAPON_TRACE")) {
		static int16_t last_status = -1, last_now = -1, last_next = -1, last_sel = -1;
		if (lara.gun_status != last_status || lara.gun_type != last_now ||
		    lara.request_gun_type != last_next || lara.last_gun_type != last_sel) {
			fprintf(stderr, "WEAPON gc=%u status=%d in_hands=%d requested=%d selected=%d\n",
			        (uint32_t)GlobalCounter, lara.gun_status, lara.gun_type,
			        lara.request_gun_type, lara.last_gun_type);
			fflush(stderr);
			last_status = lara.gun_status;
			last_now = lara.gun_type;
			last_next = lara.request_gun_type;
			last_sel = lara.last_gun_type;
		}
	}

	// TEMP DEBUG (teleporter repro): trace the trigger sector under Lara.
	if (T4P_GETENV("T4P_DEBUG_TRIGGER")) {
		static int32_t dbg_cnt = 0;
		if (++dbg_cnt % 15 == 0) {
			fprintf(stderr, "TRIG: room=%d pos=(%d,%d,%d) floor=%d trig=%p first=%04x\n",
			        item->room_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        item->floor, (void*)coll->trigger_index,
			        coll->trigger_index ? (uint16_t)coll->trigger_index[0] : 0);
			fflush(stderr);
		}
	}

	TestTriggers(coll->trigger_index, false, 0);
}

void SetCornerAnim(ITEM_INFO* item, COLL_INFO* coll, int16_t rot, int16_t flip) {
	lara.look = 0;
	coll->enable_spaz = false;
	coll->enable_baddie_push = false;

	// The exe also asks for IN_ACTION here (0x4269E8 `test cl,40h; je <drop>`):
	// letting go of Action during the corner drops Lara. FLEP's "Corner shimmy
	// without pressing Action" NOPs that test; upstream had no test at all (739).
	if (lara_item->hit_points > 0 && ((input & IN_ACTION) || NGFlepExePatches()->corner_shimmy_no_action)) {
		if (flip) {
			if (lara.IsClimbing) {
				item->anim_number = LARA_ANIM_CLIMBSTNC;
				item->frame_number = anims[LARA_ANIM_CLIMBSTNC].frame_base;
				item->goal_anim_state = AS_CLIMBSTNC;
				item->current_anim_state = AS_CLIMBSTNC;
			} else {
				item->anim_number = LARA_ANIM_GRABLEDGE;
				item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base + 21;
				item->goal_anim_state = AS_HANG;
				item->current_anim_state = AS_HANG;
			}

			coll->old.x = int32_t(size_t(lara.CornerX) & 0xffffffff);
			item->pos.x_pos = int32_t(size_t(lara.CornerX) & 0xffffffff);
			coll->old.z = int32_t(size_t(lara.CornerZ) & 0xffffffff);
			item->pos.z_pos = int32_t(size_t(lara.CornerZ) & 0xffffffff);
			item->pos.y_rot += rot;
		}
	} else {
		item->anim_number = LARA_ANIM_FALLDOWN;
		item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
		item->goal_anim_state = AS_FORWARDJUMP;
		item->current_anim_state = AS_FORWARDJUMP;
		item->gravity_status = 1;
		item->speed = 2;
		item->pos.y_pos += CLICK_SIZE;
		item->fallspeed = 1;
		lara.gun_status = LG_NO_ARMS;
		item->pos.y_rot += rot / 2;
	}
}

int32_t CanLaraHangSideways(ITEM_INFO* item, COLL_INFO* coll, int16_t angle) {
	int32_t oldx = item->pos.x_pos;
	int32_t oldz = item->pos.z_pos;
	int32_t x = item->pos.x_pos;
	int32_t z = item->pos.z_pos;
	lara.move_angle = angle + item->pos.y_rot;

	switch (uint16_t(lara.move_angle + 0x2000) / 0x4000) {
		case NORTH:
			z += 16;
			break;

		case EAST:
			x += 16;
			break;

		case SOUTH:
			z -= 16;
			break;

		case WEST:
			x -= 16;
			break;
	}

	item->pos.x_pos = x;
	item->pos.z_pos = z;
	coll->old.y = item->pos.y_pos;
	bool res = LaraHangTest(item, coll);
	item->pos.x_pos = oldx;
	item->pos.z_pos = oldz;
	lara.move_angle = angle + item->pos.y_rot;
	return !res;
}

void lara_as_hang(ITEM_INFO* item, COLL_INFO* coll) {
	lara.IsClimbing = 0;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (input & IN_LOOK)
		LookUpDown();

	// Tomb4Plus
	MOD_LEVEL_LARA_INFO *mod_lara_info = get_game_mod_level_lara_info(gfCurrentLevel);
	// TREP's "jump / drop from a ledge" (AoD Redux, exe 0x425FAC -> stub
	// 0xC411E0, log 785): in the hang animation only, JUMP unless Lara hangs on
	// a climbable wall, BACK only when she does not (there BACK is the stock
	// climb down the ladder).
	if (mod_lara_info->ledge_to_jump_state >= 0) {
		if ((input & IN_JUMP) && item->anim_number == LARA_ANIM_GRABLEDGE && lara.climb_status != 1) {
			item->goal_anim_state = mod_lara_info->ledge_to_jump_state;
			lara.gun_status = LG_NO_ARMS;
		}
	}

	if (mod_lara_info->ledge_to_down_state >= 0) {
		if ((input & IN_BACK) && item->anim_number == LARA_ANIM_GRABLEDGE && !lara.climb_status) {
			item->goal_anim_state = mod_lara_info->ledge_to_down_state;
			lara.gun_status = LG_NO_ARMS;
		}
	}

	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(60);
}

void lara_col_hang(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t flag;

	item->fallspeed = 0;
	item->gravity_status = 0;

	// Tomb4Plus - revert to requiring a ledge climb delay for shimmying sideways since not having seems to cause bugs
	// when treversing corners if the player immediately starts pressing left or right.
	flag = (item->anim_number == LARA_ANIM_GRABLEDGE && item->frame_number == anims[LARA_ANIM_GRABLEDGE].frame_base + 21);

	if (flag) {
		if (input & IN_LEFT || input & IN_LSTEP) {
			if (CanLaraHangSideways(item, coll, -0x4000)) {
				item->goal_anim_state = AS_HANGLEFT;
				return;
			}

			flag = LaraHangLeftCornerTest(item, coll);

			if (flag) {
				if (flag <= 0)
					item->goal_anim_state = AS_CORNERINTL;
				else
					item->goal_anim_state = AS_CORNEREXTL;

				return;
			}
		}

		if (input & IN_RIGHT || input & IN_RSTEP) {
			if (CanLaraHangSideways(item, coll, 0x4000)) {
				item->goal_anim_state = AS_HANGRIGHT;
				return;
			}

			flag = LaraHangRightCornerTest(item, coll);

			if (flag) {
				if (flag <= 0)
					item->goal_anim_state = AS_CORNERINTR;
				else
					item->goal_anim_state = AS_CORNEREXTR;

				return;
			}
		}
	}

	lara.move_angle = item->pos.y_rot;
	LaraHangTest(item, coll);

	// FLEP patch (patches.bin 0x425e9f): the frame-21 gate on the CLIMB-UP half
	// is NOPed - pull up from any frame of the grab anim. The shimmy gate above
	// keeps its stock frame check, matching the patched exe.
	if (tomb4.fix_climb_up_delay || NGFlepExePatches()->hang_climb_any_frame)
		flag = item->anim_number == LARA_ANIM_GRABLEDGE;
	else
		flag = (item->anim_number == LARA_ANIM_GRABLEDGE && item->frame_number == anims[LARA_ANIM_GRABLEDGE].frame_base + 21);

	// "Why won't Lara pull up from this hang?" / "why won't she get onto the
	// ladder?" - every input both gates read, one line per frame while hanging
	// with FORWARD or BACK held (log 373; widened to BACK for the climb-down
	// half, which is where `climb` below is the whole answer).
	if (T4P_GETENV("T4P_DEBUG_HANG_TRACE") && (input & (IN_FORWARD | IN_BACK))) {
		fprintf(stderr, "HANGTRACE: gc=%u anim=%d relframe=%d flag=%d pos=(%d,%d,%d) yrot=%d "
		        "front(f=%d c=%d) mid(f=%d c=%d) l2(f=%d c=%d) r2(f=%d c=%d) "
		        "hit_static=%d coll_type=%d climb=%d duck=%d walk=%d\n",
		        (uint32_t)GlobalCounter, item->anim_number,
		        item->frame_number - anims[item->anim_number].frame_base, flag,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
		        coll->front_floor, coll->front_ceiling, coll->mid_floor, coll->mid_ceiling,
		        coll->left_floor2, coll->left_ceiling2, coll->right_floor2, coll->right_ceiling2,
		        (int32_t)coll->hit_static, (int32_t)coll->coll_type, (int32_t)lara.climb_status,
		        !!(input & IN_DUCK), !!(input & IN_WALK));
		fflush(stderr);
	}

	if (flag) {
		if (input & IN_FORWARD) {
			if (coll->front_floor > -850 && coll->front_floor < -650 && abs(coll->left_floor2 - coll->right_floor2) < 60 && !coll->hit_static) {
				if (coll->front_floor - coll->front_ceiling >= 0 &&
				        coll->front_floor - coll->left_ceiling2 >= 0 &&
				        coll->front_floor - coll->right_ceiling2 >= 0) {
					if (input & IN_DUCK) {
						item->goal_anim_state = AS_HANG2DUCK;
						item->required_anim_state = AS_DUCK;
					} else if (input & IN_WALK)
						item->goal_anim_state = AS_GYMNAST;
					else
						item->goal_anim_state = AS_NULL;

					return;
				}

				// The exe has ONE threshold for the three gaps: -256 with DUCK held,
				// 0 without (0x425EB9 `and edx,20000000h` .. `xor al,al`), so the
				// pull-up into a crawlspace needs DUCK. FLEP's "Quick crawlspace
				// climb" drops that (its stub forces the duck bit, below); upstream
				// asked for no DUCK in any game (log 739).
				if (((input & IN_DUCK) || NGFlepExePatches()->hang_pullup_min_gap < -CLICK_SIZE) &&
				        coll->front_floor - coll->front_ceiling >= -CLICK_SIZE &&
				        coll->front_floor - coll->left_ceiling2 >= -CLICK_SIZE &&
				        coll->front_floor - coll->right_ceiling2 >= -CLICK_SIZE) {
					item->goal_anim_state = AS_HANG2DUCK;
					item->required_anim_state = AS_DUCK;
					return;
				}

				// FLEP patch (patches.bin 0x425ed9 -> trampoline): the duck
				// pull-in window widened beyond -CLICK_SIZE (ABC -351 =
				// openings down to 411 units), duck forced by the patch, and
				// the side ceiling probes not consulted in the widened band.
				// hang_pullup_min_gap stays -CLICK_SIZE when unpatched, which
				// this branch must not widen - hence the strict '<' gate.
				if (NGFlepExePatches()->hang_pullup_min_gap < -CLICK_SIZE &&
				        coll->front_floor - coll->front_ceiling >= NGFlepExePatches()->hang_pullup_min_gap) {
					item->goal_anim_state = AS_HANG2DUCK;
					item->required_anim_state = AS_DUCK;
					return;
				}
			}

			if (lara.climb_status && coll->mid_ceiling <= -CLICK_SIZE && abs(coll->left_ceiling2 - coll->right_ceiling2) < 60) {
				if (LaraTestClimbStance(item, coll))
					item->goal_anim_state = AS_CLIMBSTNC;
				else {
					item->anim_number = LARA_ANIM_HANGUP;
					item->frame_number = anims[LARA_ANIM_HANGUP].frame_base;
					item->goal_anim_state = AS_HANG;
					item->current_anim_state = AS_HANG;
				}
			} else {
				if (input & IN_BACK && lara.climb_status && coll->mid_floor > 344) {
					if (input & IN_BACK && lara.climb_status && coll->mid_floor > 344) {
						if (LaraTestClimbStance(item, coll))
							item->goal_anim_state = AS_CLIMBSTNC;
						else {
							item->anim_number = LARA_ANIM_HANGDOWN;
							item->frame_number = anims[LARA_ANIM_HANGDOWN].frame_base;
							item->goal_anim_state = AS_HANG;
							item->current_anim_state = AS_HANG;
						}
					}
				}
			}
		} else if (input & IN_BACK && lara.climb_status && coll->mid_floor > 344) {
			if (LaraTestClimbStance(item, coll))
				item->goal_anim_state = AS_CLIMBSTNC;
			else {
				item->anim_number = LARA_ANIM_HANGDOWN;
				item->frame_number = anims[LARA_ANIM_HANGDOWN].frame_base;
				item->goal_anim_state = AS_HANG;
				item->current_anim_state = AS_HANG;
			}
		}
	}
}

int16_t LaraCeilingFront(ITEM_INFO* item, int16_t ang, int32_t dist, int32_t h) {
	int32_t x, y, z, height;
	int16_t room_num;

	x = item->pos.x_pos + ((dist * phd_sin(ang)) >> W2V_SHIFT);
	y = item->pos.y_pos - h;
	z = item->pos.z_pos + ((dist * phd_cos(ang)) >> W2V_SHIFT);
	room_num = item->room_number;
	height = GetCeiling(GetFloor(x, y, z, &room_num), x, y, z);

	if (height != NO_HEIGHT)
		height += h - item->pos.y_pos;

	return (int16_t)height;
}

int16_t LaraFloorFront(ITEM_INFO* item, int16_t ang, int32_t dist) {
	int32_t x, y, z, height;
	int16_t room_num;

	room_num = item->room_number;
	x = item->pos.x_pos + ((dist * phd_sin(ang)) >> W2V_SHIFT);
	y = item->pos.y_pos - LARA_STANDARD_HEIGHT;
	z = item->pos.z_pos + ((dist * phd_cos(ang)) >> W2V_SHIFT);
	height = GetHeight(GetFloor(x, y, z, &room_num), x, y, z);

	if (height != NO_HEIGHT)
		height -= item->pos.y_pos;

	return (int16_t)height;
}

int32_t LaraFallen(ITEM_INFO* item, COLL_INFO* coll) {
	if (lara.water_status == LW_WADE || coll->mid_floor <= (CLICK_SIZE + HALF_CLICK_SIZE))
		return 0;

	item->anim_number = LARA_ANIM_FALLDOWN;
	item->current_anim_state = AS_FORWARDJUMP;
	item->goal_anim_state = AS_FORWARDJUMP;
	item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
	item->fallspeed = 0;
	item->gravity_status = 1;
	return 1;
}

int32_t TestLaraSlide(ITEM_INFO* item, COLL_INFO* coll) {
	static int16_t old_ang = 1;
	int16_t ang_diff, ang;

	if (abs(coll->tilt_x) <= 2 && abs(coll->tilt_z) <= 2)
		return 0;

	ang = 0;

	if (coll->tilt_x > 2)
		ang = -0x4000;
	else if (coll->tilt_x < -2)
		ang = 0x4000;

	if (coll->tilt_z > 2 && coll->tilt_z > abs(coll->tilt_x))
		ang = -0x8000;
	else if (coll->tilt_z < -2 && (-coll->tilt_z > abs(coll->tilt_x)))
		ang = 0;

	ang_diff = ang - item->pos.y_rot;
	ShiftItem(item, coll);

	if (ang_diff >= -0x4000 && ang_diff <= 0x4000) {
		if (item->current_anim_state != AS_SLIDE || old_ang != ang) {
			item->anim_number = LARA_ANIM_SLIDE;
			item->frame_number = anims[LARA_ANIM_SLIDE].frame_base;
			item->goal_anim_state = AS_SLIDE;
			item->current_anim_state = AS_SLIDE;
			item->pos.y_rot = ang;
		}
	} else {
		if (item->current_anim_state != AS_SLIDEBACK || old_ang != ang) {
			item->anim_number = LARA_ANIM_SLIDEBACK;
			item->frame_number = anims[LARA_ANIM_SLIDEBACK].frame_base;
			item->goal_anim_state = AS_SLIDEBACK;
			item->current_anim_state = AS_SLIDEBACK;
			item->pos.y_rot = ang - 0x8000;
		}
	}

	lara.move_angle = ang;
	old_ang = ang;
	return 1;
}

int32_t LaraHitCeiling(ITEM_INFO* item, COLL_INFO* coll) {
	if (coll->coll_type != CT_TOP && coll->coll_type != CT_CLAMP)
		return 0;

	item->pos.x_pos = coll->old.x;
	item->pos.y_pos = coll->old.y;
	item->pos.z_pos = coll->old.z;
	item->goal_anim_state = AS_STOP;
	item->current_anim_state = AS_STOP;
	item->anim_number = LARA_ANIM_STOP;
	item->frame_number = anims[LARA_ANIM_STOP].frame_base;
	item->speed = 0;
	item->fallspeed = 0;
	item->gravity_status = 0;
	return 1;
}

void lara_as_duckl(ITEM_INFO* item, COLL_INFO* coll) {
	if ((input & (IN_DUCK | IN_LEFT)) != (IN_DUCK | IN_LEFT) || item->hit_points <= 0)
		item->goal_anim_state = AS_DUCK;

	item->pos.y_rot -= HALF_DEGREES_TO_ROTATION(3);
}

void lara_as_duckr(ITEM_INFO* item, COLL_INFO* coll) {
	if ((input & (IN_DUCK | IN_LEFT)) != (IN_DUCK | IN_LEFT) || item->hit_points <= 0)
		item->goal_anim_state = AS_DUCK;

	item->pos.y_rot += HALF_DEGREES_TO_ROTATION(3);
}

void lara_col_ducklr(ITEM_INFO* item, COLL_INFO* coll) {
	lara.IsDucked = 1;

	if (input & IN_LOOK)
		LookUpDown();

	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot;
	coll->facing = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT);

	if (LaraFallen(item, coll))
		lara.gun_status = LG_NO_ARMS;
	else if (!TestLaraSlide(item, coll)) {
		if (coll->mid_ceiling < -(LARA_STANDARD_HEIGHT - LARA_CROUCH_HEIGHT))
			lara.keep_ducked = 0;
		else
			lara.keep_ducked = 1;

		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_duck(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_spaz = true;
	coll->enable_baddie_push = true;
	lara.IsDucked = 1;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_ALL4S;
		return;
	}

	if (input & IN_LOOK)
		LookUpDown();

	// A replaced lara_as_duck (Quest of Gold's exe, log 702) tests a lit flare
	// for age != 0 only, and adds the crouch roll below. The stock test's lifetime
	// (0x420EFC) is the level's: TRNG rewrites it with the other five (log 1131).
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	const bool roll_patch = flep->crouch_roll_anim > 0;
	const bool flare_ok = lara.gun_type != WEAPON_FLARE ||
	                      (lara.flare_age && (roll_patch ||
	                       lara.flare_age < get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks));

	if (input & (IN_FORWARD | IN_BACK)) {
		if (input & IN_DUCK || lara.keep_ducked) {
			if (lara.gun_status == LG_NO_ARMS && lara.water_status != LW_WADE) {
				if (lara_item->anim_number == LARA_ANIM_DUCKBREATHE || lara_item->anim_number == 245) {
					if (!(input & (IN_FLARE | IN_DRAW))) {
						if (flare_ok) {
							lara.torso_y_rot = 0;
							lara.torso_x_rot = 0;
							item->goal_anim_state = AS_ALL4S;
						}
					}
				}
			}
		}
	} else if (roll_patch && input & IN_SPRINT && lara.water_status != LW_WADE &&
	           (lara_item->anim_number == LARA_ANIM_DUCKBREATHE || lara_item->anim_number == 245) &&
	           !(input & (IN_FLARE | IN_DRAW)) && flare_ok) {
		// The exe's crouch roll: no gun_status test, the floor ahead probed at
		// start, start+step, ... <= limit, and only the ANIMATION is set - the
		// state follows from AnimateLara, so lara_col_duck keeps the collision.
		for (int32_t dist = flep->crouch_roll_probe_start; dist <= flep->crouch_roll_probe_limit; dist += flep->crouch_roll_probe_step) {
			const int32_t h = LaraFloorFront(item, item->pos.y_rot, dist);
			if (h < -flep->crouch_roll_probe_range || h > flep->crouch_roll_probe_range)
				return;
		}
		lara_item->anim_number = flep->crouch_roll_anim;
		lara_item->frame_number = anims[flep->crouch_roll_anim].frame_base;
	}
}

void lara_col_duck(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->facing = item->pos.y_rot;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT);

	if (LaraFallen(item, coll))
		lara.gun_status = LG_NO_ARMS;
	else if (!TestLaraSlide(item, coll)) {
		if (coll->mid_ceiling < -(LARA_STANDARD_HEIGHT - LARA_CROUCH_HEIGHT))
			lara.keep_ducked = 0;
		else
			lara.keep_ducked = 1;

		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;

		if (input & IN_DUCK && lara.water_status != LW_WADE || lara.keep_ducked || item->anim_number != LARA_ANIM_DUCKBREATHE) {
			if (input & IN_LEFT)
				item->goal_anim_state = AS_DUCKROTL;
			else if (input & IN_RIGHT)
				item->goal_anim_state = AS_DUCKROTR;
		} else
			item->goal_anim_state = AS_STOP;
	}
}

void lara_as_all4s(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_DEATH;
		return;
	}

	// Tomb4Plus - crawlspace jumping
	if (input & IN_JUMP) {
		MOD_LEVEL_LARA_INFO *mod_lara_info = get_game_mod_level_lara_info(gfCurrentLevel);
		const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

		if (flep->crawl_jump_anim > 0) {
			// FLEP's crawlspace jump (0x421040 -> the patch's own lara_as_all4s):
			// floor 768 ahead deep enough, ceiling there open, a clear line of
			// sight, and - unlike the manifest jump below - the floor only 256
			// ahead must already drop away by more than crawl_jump_min_near.
			int16_t c = LaraCeilingFront(item, item->pos.y_rot, (HALF_BLOCK_SIZE + CLICK_SIZE), HALF_BLOCK_SIZE);

			if (LaraFloorFront(item, item->pos.y_rot, (HALF_BLOCK_SIZE + CLICK_SIZE)) >= flep->crawl_jump_min_pit && c != NO_HEIGHT && c <= 0) {
				MESH_INFO* StaticMesh;
				GAME_VECTOR s;
				GAME_VECTOR d;
				PHD_VECTOR v;

				s.x = lara_item->pos.x_pos;
				s.y = lara_item->pos.y_pos - (HALF_CLICK_SIZE - (QUARTER_CLICK_SIZE / 2));
				s.z = lara_item->pos.z_pos;
				s.room_number = lara_item->room_number;
				d.x = s.x + ((BLOCK_SIZE - CLICK_SIZE) * phd_sin(lara_item->pos.y_rot) >> W2V_SHIFT);
				d.y = s.y + (HALF_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2));
				d.z = s.z + ((BLOCK_SIZE - CLICK_SIZE) * phd_cos(lara_item->pos.y_rot) >> W2V_SHIFT);

				if (LOS(&s, &d) && ObjectOnLOS2(&s, &d, &v, &StaticMesh) == 999 &&
				        LaraFloorFront(item, item->pos.y_rot, CLICK_SIZE) > flep->crawl_jump_min_near) {
					item->anim_number = flep->crawl_jump_anim;
					item->frame_number = anims[flep->crawl_jump_anim].frame_base;
					item->goal_anim_state = flep->crawl_jump_state;
					item->current_anim_state = flep->crawl_jump_state;
				}
			}
		} else if (mod_lara_info->crawlspace_jump_animation >= 0) {

			MESH_INFO* StaticMesh;
			GAME_VECTOR s;
			GAME_VECTOR d;
			PHD_VECTOR v;

			if (LaraFloorFront(item, item->pos.y_rot, (HALF_BLOCK_SIZE + CLICK_SIZE)) >= mod_lara_info->crawlspace_jump_pit_deepness_threshold && LaraCeilingFront(item, item->pos.y_rot, (HALF_BLOCK_SIZE + CLICK_SIZE), HALF_BLOCK_SIZE) != NO_HEIGHT &&
			        LaraCeilingFront(item, item->pos.y_rot, (HALF_BLOCK_SIZE + CLICK_SIZE), HALF_BLOCK_SIZE) <= 0) {
				s.x = lara_item->pos.x_pos;
				s.y = lara_item->pos.y_pos - (HALF_CLICK_SIZE - (QUARTER_CLICK_SIZE / 2));
				s.z = lara_item->pos.z_pos;
				s.room_number = lara_item->room_number;
				d.x = s.x + ((BLOCK_SIZE - CLICK_SIZE) * phd_sin(lara_item->pos.y_rot) >> W2V_SHIFT);
				d.y = s.y + (HALF_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2));
				d.z = s.z + ((BLOCK_SIZE - CLICK_SIZE) * phd_cos(lara_item->pos.y_rot) >> W2V_SHIFT);

				if (LOS(&s, &d)) {
					if (ObjectOnLOS2(&s, &d, &v, &StaticMesh) == 999) {
						item->anim_number = mod_lara_info->crawlspace_jump_animation;
						item->frame_number = anims[mod_lara_info->crawlspace_jump_animation].frame_base;
						item->goal_anim_state = AS_CONTROLLED;
						item->current_anim_state = AS_CONTROLLED;
					}
				}
			}
		}
	}

	if (input & IN_LOOK)
		LookUpDown();

	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;
	coll->enable_spaz = false;
	coll->enable_baddie_push = true;

	if (item->anim_number == LARA_ANIM_DUCK_TO_ALL4S)
		lara.gun_status = LG_HANDS_BUSY;

	camera.target_elevation = -4186;
}

void lara_col_all4s(ITEM_INFO* item, COLL_INFO* coll) {
	ITEM_INFO** itemlist;
	MESH_INFO** meshlist;
	int32_t slope, x, z, collided;
	int16_t height;

	item->fallspeed = 0;
	item->gravity_status = 0;

	if (item->goal_anim_state == AS_CRAWL2HANG)
		return;

	lara.move_angle = item->pos.y_rot;
	coll->facing = item->pos.y_rot;
	coll->radius = 200;
	coll->bad_pos = (CLICK_SIZE - 1);
	coll->bad_neg = -(CLICK_SIZE - 1);
	coll->bad_ceiling = LARA_CROUCH_HEIGHT;
	coll->slopes_are_walls = 1;
	coll->slopes_are_pits = 1;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT);
	TiltHer(item, 140, LARA_CROUCH_HEIGHT);

	if (LaraFallen(item, coll))
		lara.gun_status = LG_NO_ARMS;
	else if (!TestLaraSlide(item, coll)) {
		slope = abs(coll->left_floor2 - coll->right_floor2) >= 120;
		lara.keep_ducked = coll->mid_ceiling >= -(LARA_STANDARD_HEIGHT - LARA_CROUCH_HEIGHT);
		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT && coll->mid_floor > -CLICK_SIZE)
			item->pos.y_pos += coll->mid_floor;

		if ((input & IN_DUCK || lara.keep_ducked) && (!(input & (IN_FLARE | IN_DRAW)) || input & IN_FORWARD) && lara.water_status != LW_WADE) {
			if (tomb4.flexible_crawling)
				collided = (
					item->anim_number == LARA_ANIM_ALL4S ||
					item->anim_number == LARA_ANIM_ALL4S2 ||
					item->anim_number == LARA_ANIM_ALL4S_TO_IDLE_END_R ||
					item->anim_number == LARA_ANIM_ALL4S_TO_IDLE_END_L);
			else
				collided = (
					item->anim_number == LARA_ANIM_ALL4S
					|| item->anim_number == LARA_ANIM_ALL4S2);

			if (collided) {
				if (input & IN_FORWARD) {
					height = LaraFloorFront(item, item->pos.y_rot, CLICK_SIZE);

					if (height < (CLICK_SIZE - 1) && height > -(CLICK_SIZE - 1) && height_type != BIG_SLOPE)
						item->goal_anim_state = AS_CRAWL;
				} else if (input & IN_BACK) {
					height = LaraCeilingFront(item, item->pos.y_rot, -300, HALF_CLICK_SIZE);

					// T4P_DEBUG_CRAWL_TRACE - print both probes behind Lara and
					// every gate they feed, then (below) the crawl-to-hang
					// object probe. Written for log 487.
					if (T4P_GETENV("T4P_DEBUG_CRAWL_TRACE")) {
						int16_t dbg_floor = LaraFloorFront(item, item->pos.y_rot, -300);
						fprintf(stderr, "CRAWLBACK: pos=(%d,%d,%d) yrot=%d ceilfront=%d (NO_HEIGHT=%d gate_gt256=%d) "
						        "floorfront=%d slope=%d height_type=%d mid_ceiling=%d mid_floor=%d keep_ducked=%d action=%d\n",
						        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
						        height, height == NO_HEIGHT, height > CLICK_SIZE,
						        dbg_floor, slope, height_type, coll->mid_ceiling, coll->mid_floor,
						        (int32_t)lara.keep_ducked, !!(input & IN_ACTION));
						fflush(stderr);
					}

					if (height == NO_HEIGHT || height > CLICK_SIZE)
						return;

					height = LaraFloorFront(item, item->pos.y_rot, -300);

					if (height < (CLICK_SIZE - 1) && height > -(CLICK_SIZE - 1) && height_type != BIG_SLOPE)
						item->goal_anim_state = AS_CRAWLBACK;
					else {
						if (input & IN_ACTION && height > (HALF_BLOCK_SIZE + CLICK_SIZE) && !slope) {
							x = item->pos.x_pos;
							z = item->pos.z_pos;
							item->pos.x_pos -= 100 * phd_sin(coll->facing) >> W2V_SHIFT;
							item->pos.z_pos -= 100 * phd_cos(coll->facing) >> W2V_SHIFT;
							itemlist = (ITEM_INFO**)&tsv_buffer[0];
							meshlist = (MESH_INFO**)&tsv_buffer[1024];
							collided = GetCollidedObjects(item, 100, 1, itemlist, meshlist, 0);
							// TRNG numeric patch 0x50 (tomb4.exe 0x44872E, inside
							// GetCollidedObjects' item loop - the ONLY site that
							// patch number is used at in the whole exe). Vanilla
							// refuses the crawl-to-hang whenever ANY object is
							// within 100 units of the probe - including the
							// pushable Lara is standing ON, which makes climbing
							// down off a tread-able block impossible. Paolone's own
							// note at this call site in the SDK's Tomb4PatchedCode
							// listing spells out the rule: "se c'e' un solo indice
							// ed e' un pushable con ocb diverso da zero allora
							// ignorarlo" - if the single collided object is a
							// pushable with non-zero OCB, ignore it.
							//
							// Scoped to THIS caller rather than to GetCollidedObjects
							// itself: moveblok.cpp uses the same function to test
							// whether a block may move into another object, and a
							// global skip would let two pushables merge.
							if (collided && get_game_mod_global_info()->trng_pushable_extended_ocb &&
							        (!meshlist || !meshlist[0]) && itemlist[0] && !itemlist[1] &&
							        itemlist[0]->object_number >= PUSHABLE_OBJECT1 &&
							        itemlist[0]->object_number <= PUSHABLE_OBJECT5 &&
							        itemlist[0]->trigger_flags != 0) {
								collided = 0;
							}

							if (T4P_GETENV("T4P_DEBUG_CRAWL_TRACE")) {
								fprintf(stderr, "CRAWLBACK: crawl2hang probe at (%d,%d,%d) collided=%d",
								        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, collided);
								for (int32_t dbg_i = 0; itemlist[dbg_i]; dbg_i++)
									fprintf(stderr, "  item obj=%d pos=(%d,%d,%d)", itemlist[dbg_i]->object_number,
									        itemlist[dbg_i]->pos.x_pos, itemlist[dbg_i]->pos.y_pos, itemlist[dbg_i]->pos.z_pos);
								for (int32_t dbg_i = 0; meshlist[dbg_i]; dbg_i++)
									fprintf(stderr, "  static id=%d pos=(%d,%d,%d) flags=%#x", meshlist[dbg_i]->static_number,
									        meshlist[dbg_i]->x, meshlist[dbg_i]->y, meshlist[dbg_i]->z, meshlist[dbg_i]->Flags);
								fprintf(stderr, "\n");
								fflush(stderr);
							}
							item->pos.x_pos = x;
							item->pos.z_pos = z;

							if (!collided) {
								switch (uint16_t(item->pos.y_rot + 0x2000) / 0x4000) {
									case NORTH:
										item->pos.y_rot = 0;
										item->pos.z_pos = (item->pos.z_pos & ~0x3FF) + 225;
										break;

									case EAST:
										item->pos.y_rot = 0x4000;
										item->pos.x_pos = (item->pos.x_pos & ~0x3FF) + 225;
										break;

									case SOUTH:
										item->pos.y_rot = -0x8000;
										item->pos.z_pos = (item->pos.z_pos | 0x3FF) - 225;
										break;

									case WEST:
										item->pos.y_rot = -0x4000;
										item->pos.x_pos = (item->pos.x_pos | 0x3FF) - 225;
										break;
								}

								item->goal_anim_state = AS_CRAWL2HANG;
							}
						}
					}
				} else if (input & IN_LEFT) {
					item->anim_number = LARA_ANIM_ALL4TURNL;
					item->frame_number = anims[LARA_ANIM_ALL4TURNL].frame_base;
					item->current_anim_state = AS_ALL4TURNL;
					item->goal_anim_state = AS_ALL4TURNL;
				} else if (input & IN_RIGHT) {
					item->anim_number = LARA_ANIM_ALL4TURNR;
					item->frame_number = anims[LARA_ANIM_ALL4TURNR].frame_base;
					item->current_anim_state = AS_ALL4TURNR;
					item->goal_anim_state = AS_ALL4TURNR;
				}
			}
		} else
			item->goal_anim_state = AS_DUCK;
	}
}

void lara_as_crawl(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_ALL4S;
		return;
	}

	if (input & IN_LOOK)
		LookUpDown();

	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;
	coll->enable_spaz = false;
	coll->enable_baddie_push = true;
	camera.target_elevation = -4186;

	if (input & IN_FORWARD && (input & IN_DUCK || lara.keep_ducked) && lara.water_status != LW_WADE) {
		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(3))
				lara.turn_rate = -DEGREES_TO_ROTATION(3);
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(3))
				lara.turn_rate = DEGREES_TO_ROTATION(3);
		}
	} else
		item->goal_anim_state = AS_ALL4S;
}

void lara_col_crawl(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot;
	coll->radius = 200;
	coll->bad_pos = (CLICK_SIZE - 1);
	coll->bad_neg = -(CLICK_SIZE - 1);
	coll->bad_ceiling = LARA_CROUCH_HEIGHT;
	coll->slopes_are_pits = 1;
	coll->slopes_are_walls = 1;
	coll->facing = lara.move_angle;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT); // Is this correct, should it be inverted?
	TiltHer(item, 140, LARA_CROUCH_HEIGHT);

	if (LaraDeflectEdgeDuck(item, coll)) {
		item->current_anim_state = AS_ALL4S;
		item->goal_anim_state = AS_ALL4S;

		if (item->anim_number != LARA_ANIM_ALL4S) {
			item->anim_number = LARA_ANIM_ALL4S;
			item->frame_number = anims[LARA_ANIM_ALL4S].frame_base;
		}
	} else if (LaraFallen(item, coll))
		lara.gun_status = LG_NO_ARMS;
	else if (!TestLaraSlide(item, coll)) {
		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT && coll->mid_floor > -CLICK_SIZE)
			item->pos.y_pos += coll->mid_floor;
	}
}

int32_t LaraDeflectEdgeDuck(ITEM_INFO* item, COLL_INFO* coll) {
	if (coll->coll_type == CT_FRONT || coll->coll_type == CT_TOP_FRONT) {
		ShiftItem(item, coll);
		item->gravity_status = 0;
		item->speed = 0;
		return 1;
	} else if (coll->coll_type == CT_LEFT) {
		ShiftItem(item, coll);
		item->pos.y_rot += DEGREES_TO_ROTATION(2);
	} else if (coll->coll_type == CT_RIGHT) {
		ShiftItem(item, coll);
		item->pos.y_rot -= DEGREES_TO_ROTATION(2);
	}

	return 0;
}

void lara_as_all4turnl(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {   // 0x421736: dead, she turns no further (log 1055)
		item->goal_anim_state = AS_ALL4S;
		return;
	}

	coll->enable_spaz = false;
	coll->enable_baddie_push = true;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(23);
	item->pos.y_rot -= HALF_DEGREES_TO_ROTATION(3);

	if (!(input & IN_LEFT))
		item->goal_anim_state = AS_ALL4S;
}

void lara_as_all4turnr(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {   // 0x4217E6: dead, she turns no further (log 1055)
		item->goal_anim_state = AS_ALL4S;
		return;
	}

	coll->enable_spaz = false;
	coll->enable_baddie_push = true;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(23);
	item->pos.y_rot += HALF_DEGREES_TO_ROTATION(3);

	if (!(input & IN_RIGHT))
		item->goal_anim_state = AS_ALL4S;
}

void lara_col_all4turnlr(ITEM_INFO* item, COLL_INFO* coll) {
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT);
	TiltHer(item, 140, LARA_CROUCH_HEIGHT);

	if (!TestLaraSlide(item, coll) && coll->mid_floor != NO_HEIGHT && coll->mid_floor > -CLICK_SIZE)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_crawlb(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0 || lara.water_status == LW_WADE) {
		item->goal_anim_state = AS_ALL4S;
		return;
	}

	if (input & IN_LOOK)
		LookUpDown();

	coll->enable_spaz = false;
	coll->enable_baddie_push = true;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(23);

	if (input & IN_BACK) {
		if (input & IN_RIGHT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(3))
				lara.turn_rate = -DEGREES_TO_ROTATION(3);
		} else if (input & IN_LEFT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(3))
				lara.turn_rate = DEGREES_TO_ROTATION(3);
		}
	} else
		item->goal_anim_state = AS_ALL4S;
}

void lara_col_crawlb(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 0;
	item->fallspeed = 0;
	coll->radius = 250;
	coll->bad_pos = (CLICK_SIZE - 1);
	coll->bad_neg = -(CLICK_SIZE - 1);
	coll->bad_ceiling = LARA_CROUCH_HEIGHT;
	coll->slopes_are_pits = 1;
	coll->slopes_are_walls = 1;
	lara.move_angle = item->pos.y_rot + 0x8000;
	coll->facing = lara.move_angle;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_CROUCH_HEIGHT);
	TiltHer(item, 140, LARA_CROUCH_HEIGHT);

	if (LaraDeflectEdgeDuck(item, coll)) {
		item->current_anim_state = AS_ALL4S;
		item->goal_anim_state = AS_ALL4S;

		if (item->anim_number != LARA_ANIM_ALL4S) {
			item->anim_number = LARA_ANIM_ALL4S;
			item->frame_number = anims[LARA_ANIM_ALL4S].frame_base;
		}
	} else if (LaraFallen(item, coll))
		lara.gun_status = LG_NO_ARMS;
	else if (!TestLaraSlide(item, coll)) {
		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT && coll->mid_floor > -CLICK_SIZE)
			item->pos.y_pos += coll->mid_floor;

		lara.move_angle = item->pos.y_rot;
	}
}

void lara_col_crawl2hang(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t* bounds;
	int32_t edge, edge_catch;
	int16_t angle;

	camera.target_angle = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(60);
	coll->enable_spaz = false;
	coll->enable_baddie_push = false;

	if (item->anim_number != LARA_ANIM_CRAWL_TO_HANG)
		return;

	item->fallspeed = HALF_BLOCK_SIZE;
	item->pos.y_pos += (CLICK_SIZE - 1);
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	lara.move_angle = item->pos.y_rot;
	coll->facing = lara.move_angle;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 870);
	edge_catch = LaraTestEdgeCatch(item, coll, &edge);

	if (!edge_catch)
		return;

	if (edge_catch < 0 && !LaraTestHangOnClimbWall(item, coll))
		return;

	angle = item->pos.y_rot;

	if (angle >= -DEGREES_TO_ROTATION(35) && angle <= DEGREES_TO_ROTATION(35))
		angle = 0;
	else if (angle >= 10014 && angle <= 22754)
		angle = 0x4000;
	else if (angle >= 26397 || angle <= -26397)
		angle = -0x8000;
	else if (angle >= -22754 && angle <= -10014)
		angle = -0x4000;

	if (angle & 0x3FFF)
		return;

	if (TestHangSwingIn(item, angle)) {
		lara.head_y_rot = 0;
		lara.head_x_rot = 0;
		lara.torso_y_rot = 0;
		lara.torso_x_rot = 0;
		item->anim_number = LARA_ANIM_HANG2STOP;
		item->frame_number = anims[LARA_ANIM_HANG2STOP].frame_base;
		item->current_anim_state = AS_HANG2;
		item->goal_anim_state = AS_HANG2;
	} else {
		item->anim_number = LARA_ANIM_GRABLEDGE;
		item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base;
		item->current_anim_state = AS_HANG;
		item->goal_anim_state = AS_HANG;
	}

	bounds = GetBoundsAccurate(item);

	if (edge_catch <= 0)
		item->pos.y_pos = edge - bounds[2];
	else {
		item->pos.y_pos += coll->front_floor - bounds[2];
		item->pos.x_pos += coll->shift.x;
		item->pos.z_pos += coll->shift.z;
	}

	item->gravity_status = 1;
	item->pos.y_rot = angle;
	item->speed = 2;
	item->fallspeed = 1;
	lara.gun_status = LG_HANDS_BUSY;
}

void lara_as_dash(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0 || !DashTimer || !(input & IN_SPRINT) || lara.water_status == LW_WADE) {
		item->goal_anim_state = AS_RUN;
		return;
	}

	DashTimer--;

	if (input & IN_DUCK && (lara.gun_status == LG_NO_ARMS || lara.gun_type == WEAPON_NONE || lara.gun_type == WEAPON_PISTOLS ||
	                        lara.gun_type == WEAPON_REVOLVER || lara.gun_type == WEAPON_UZI || lara.gun_type == WEAPON_FLARE)) {
		item->goal_anim_state = AS_DUCK;
		return;
	}

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
			lara.turn_rate = -DEGREES_TO_ROTATION(4);

		item->pos.z_rot -= HALF_DEGREES_TO_ROTATION(3);

		if (item->pos.z_rot < -DEGREES_TO_ROTATION(16))
			item->pos.z_rot = -DEGREES_TO_ROTATION(16);
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate > DEGREES_TO_ROTATION(4))
			lara.turn_rate = DEGREES_TO_ROTATION(4);

		item->pos.z_rot += HALF_DEGREES_TO_ROTATION(3);

		if (item->pos.z_rot > DEGREES_TO_ROTATION(16))
			item->pos.z_rot = DEGREES_TO_ROTATION(16);
	}

	if (!(input & IN_JUMP) || item->gravity_status) {
		if (input & IN_FORWARD) {
			if (input & IN_WALK)
				item->goal_anim_state = AS_WALK;
			else
				item->goal_anim_state = AS_DASH;
		} else if (!(input & (IN_LEFT | IN_RIGHT)))
			item->goal_anim_state = AS_STOP;
	} else
		item->goal_anim_state = AS_DASHDIVE;
}

void lara_col_dash(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	// TRNG's still collision (exe 0x422089, patch 0x10B -> DLL 0x100d98c3).
	if (NGStillCollisionInForce() && NGStillCollisionStopped()) {
		NGStillCollisionSetLaraAnim(LARA_ANIM_HITWALLLEFT);
		return;
	}

	if (TestLaraVault(item, coll))
		return;

	if (LaraDeflectEdge(item, coll)) {
		item->pos.z_rot = 0;

		if (TestWall(item, CLICK_SIZE, 0, -(HALF_BLOCK_SIZE + HALF_CLICK_SIZE))) {
			item->current_anim_state = AS_SPLAT;
			item->anim_number = LARA_ANIM_HITWALLLEFT;
			item->frame_number = anims[LARA_ANIM_HITWALLLEFT].frame_base;
			return;
		}

		LaraCollideStop(item, coll);
	}

	if (LaraFallen(item, coll))
		return;

	if (coll->mid_floor >= -(CLICK_SIZE + HALF_CLICK_SIZE) && coll->mid_floor < -HALF_CLICK_SIZE) {
		if (item->frame_number >= 3 && item->frame_number <= 14) {
			item->anim_number = LARA_ANIM_RUNSTEPUP_LEFT;
			item->frame_number = anims[LARA_ANIM_RUNSTEPUP_LEFT].frame_base;
		} else {
			item->anim_number = LARA_ANIM_RUNSTEPUP_RIGHT;
			item->frame_number = anims[LARA_ANIM_RUNSTEPUP_RIGHT].frame_base;
		}
	}

	if (TestLaraSlide(item, coll))
		return;

	if (coll->mid_floor < 50) {
		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	} else
		item->pos.y_pos += 50;
}

void GetLaraCollisionInfo(ITEM_INFO* item, COLL_INFO* coll) {
	coll->facing = lara.move_angle;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_STANDARD_HEIGHT);
}

void lara_as_dashdive(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->goal_anim_state != AS_DEATH && item->goal_anim_state != AS_STOP && item->goal_anim_state != AS_RUN && item->fallspeed > 131)
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_dashdive(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->speed < 0)
		lara.move_angle = item->pos.y_rot - 0x8000;
	else
		lara.move_angle = item->pos.y_rot;

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -CLICK_SIZE;
	coll->bad_ceiling = 192;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);
	LaraDeflectEdgeJump(item, coll);

	if (LaraFallen(item, coll))
		return;

	if (item->speed < 0)
		lara.move_angle = item->pos.y_rot;

	if (coll->mid_floor <= 0 && item->fallspeed > 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else if (lara.water_status == LW_WADE || !(input & IN_FORWARD) || input & IN_WALK)
			item->goal_anim_state = AS_STOP;
		else
			item->goal_anim_state = AS_RUN;

		item->gravity_status = 0;
		item->fallspeed = 0;
		item->pos.y_pos += coll->mid_floor;
		item->speed = 0;
		AnimateLara(item);
	}

	ShiftItem(item, coll);

	if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

int32_t LaraLandedBad(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t land_speed;

	land_speed = item->fallspeed - 140;

	if (land_speed <= 0)
		return 0;

	if (land_speed <= 14)
		// The exe: -1000 * speed^2, a multiply for /49, then `sar edx,6` (0x422A49) -
		// /196. The shift is a Customizer constant ("Falling Damage", log 745).
		item->hit_points += int16_t(-1000 * SQUARE(land_speed) / (49 << (NGFlepExePatches()->fall_damage_shift - 4)));
	else
		item->hit_points = -1;

	return item->hit_points <= 0;
}

void MonkeySwingFall(ITEM_INFO* item) {
	item->goal_anim_state = AS_UPJUMP;
	item->current_anim_state = AS_UPJUMP;
	item->anim_number = LARA_ANIM_STOPHANG;
	item->frame_number = anims[LARA_ANIM_STOPHANG].frame_base + 9;
	item->speed = 2;
	item->gravity_status = 1;
	item->fallspeed = 1;
	item->pos.y_pos += CLICK_SIZE;
	lara.gun_status = LG_NO_ARMS;
}

void MonkeySwingSnap(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t room_num;

	room_num = item->room_number;
	item->pos.y_pos = GetCeiling(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num),
	                             item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) + 704;
}

void lara_as_hang2(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;

	if (NGFlepExePatches()->hang2_camera_fix) {
		// FLEP "Fix inconsistent camera angle when hanging" (0x422C2A, log 742):
		// the camera from above when she can NOT monkey swing, none when she can.
		if (!lara.CanMonkeySwing) {
			camera.target_angle = 0;
			camera.target_elevation = -DEGREES_TO_ROTATION(60);
		} else if (!(input & IN_ACTION) || item->hit_points <= 0) {
			MonkeySwingFall(item);
			return;
		}
	} else if (lara.CanMonkeySwing) {
		if (!(input & IN_ACTION) || item->hit_points <= 0) {
			MonkeySwingFall(item);
			return;
		}

		camera.target_angle = 0;
		camera.target_elevation = -DEGREES_TO_ROTATION(60);
	}

	if (input & IN_LOOK)
		LookUpDown();
}

void lara_col_hang2(ITEM_INFO* item, COLL_INFO* coll) {
	item->fallspeed = 0;
	item->gravity_status = 0;

	if (lara.CanMonkeySwing) {
		coll->bad_pos = -NO_HEIGHT;
		coll->bad_neg = NO_HEIGHT;
		coll->bad_ceiling = 0;
		coll->slopes_are_walls = 0;
		lara.move_angle = item->pos.y_rot;
		coll->facing = lara.move_angle;
		coll->radius = 100;
		GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 600);

		if (input & IN_FORWARD && coll->coll_type != CT_FRONT && abs(coll->mid_ceiling - coll->front_ceiling) < 50)
			item->goal_anim_state = AS_MONKEYSWING;
		else if (input & IN_LSTEP && TestMonkeyLeft(item, coll))
			item->goal_anim_state = AS_MONKEYL;
		else if (input & IN_RSTEP && TestMonkeyRight(item, coll))
			item->goal_anim_state = AS_MONKEYR;
		else if (input & IN_LEFT)
			item->goal_anim_state = AS_HANGTURNL;
		else if (input & IN_RIGHT)
			item->goal_anim_state = AS_HANGTURNR;
		else if (NGFlepExePatches()->monkey_turn_stop_anim && (input & IN_ROLL) &&
		         item->anim_number != NGFlepExePatches()->monkey_turn_stop_anim) {
			// "Monkeyswing: 180 degree turn (stop)" (stub behind 0x422DFE, log 746):
			// ROLL puts Lara on the game's turn animation.
			item->anim_number = NGFlepExePatches()->monkey_turn_stop_anim;
			item->frame_number = anims[item->anim_number].frame_base;
		}

		MonkeySwingSnap(item, coll);
	} else {
		LaraHangTest(item, coll);

		if (item->goal_anim_state == AS_HANG2) {
			if (input & IN_FORWARD && coll->front_floor > -850 && coll->front_floor < -650 && coll->front_floor - coll->front_ceiling >= 0 &&
			        coll->left_floor2 - coll->left_ceiling2 >= 0 && coll->right_floor2 - coll->right_ceiling2 >= 0 && !coll->hit_static) {
				if (input & IN_WALK)
					item->goal_anim_state = AS_GYMNAST;
				else
					item->goal_anim_state = AS_NULL;
			} else if (input & (IN_FORWARD | IN_DUCK) &&
			           // The exe's second test (0x422E7B, log 1041): FORWARD or DUCK, and the
			           // three gaps down to one click - the pull-up into a crawlspace out of
			           // the swinging hang. Upstream had the first test's zeros and FORWARD
			           // alone here, so this branch could never run.
			           coll->front_floor > -850 && coll->front_floor < -650 &&
			           coll->front_floor - coll->front_ceiling >= -CLICK_SIZE && coll->left_floor2 - coll->left_ceiling2 >= -CLICK_SIZE &&
			           coll->right_floor2 - coll->right_ceiling2 >= -CLICK_SIZE && !coll->hit_static) {
				item->goal_anim_state = AS_HANG2DUCK;
				item->required_anim_state = AS_DUCK;
			} else if (input & IN_LEFT || input & IN_LSTEP)
				item->goal_anim_state = AS_HANGLEFT;
			else if (input & IN_RIGHT || input & IN_RSTEP)
				item->goal_anim_state = AS_HANGRIGHT;
		}
	}
}

void lara_as_monkeyswing(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_HANG2;
		return;
	}

	coll->enable_spaz = false;
	coll->enable_baddie_push = false;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;

	if (input & IN_LOOK)
		LookUpDown();

	if (input & IN_FORWARD)
		item->goal_anim_state = AS_MONKEYSWING;
	else
		item->goal_anim_state = AS_HANG2;

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(3)) {
			lara.turn_rate = -DEGREES_TO_ROTATION(3);
			// The exe returns here (0x42370C), past the tail the patch hooks.
			return;
		}
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate > DEGREES_TO_ROTATION(3))
			lara.turn_rate = DEGREES_TO_ROTATION(3);
	}

	// "Monkeyswing: 180 degree turn (move)" (stub behind 0x423731, log 746).
	if (NGFlepExePatches()->monkey_turn_move_anim && (input & IN_ROLL) &&
	        item->anim_number != NGFlepExePatches()->monkey_turn_move_anim) {
		item->anim_number = NGFlepExePatches()->monkey_turn_move_anim;
		item->frame_number = anims[item->anim_number].frame_base;
	}
}

void lara_col_monkeyswing(ITEM_INFO* item, COLL_INFO* coll) {
	if (!(input & IN_ACTION) || !lara.CanMonkeySwing) {
		MonkeySwingFall(item);
		return;
	}

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = NO_HEIGHT;
	coll->bad_ceiling = 0;
	lara.move_angle = item->pos.y_rot;
	coll->slopes_are_walls = 0;   // 0x42378A (log 1055)
	coll->facing = lara.move_angle;
	coll->radius = 100;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 600);

	if (coll->coll_type == CT_FRONT || abs(coll->mid_ceiling - coll->front_ceiling) > 50) {
		item->anim_number = LARA_ANIM_MONKEYHANG;
		item->frame_number = anims[LARA_ANIM_MONKEYHANG].frame_base;
		item->current_anim_state = AS_HANG2;
		item->goal_anim_state = AS_HANG2;
	} else {
		if (abs(coll->mid_ceiling - coll->left_ceiling2) > 50) {
			ShiftItem(item, coll);
			item->pos.y_rot += DEGREES_TO_ROTATION(5);
		} else if (abs(coll->mid_ceiling - coll->right_ceiling2) > 50) {
			ShiftItem(item, coll);
			item->pos.y_rot -= DEGREES_TO_ROTATION(5);
		}

		camera.target_elevation = DEGREES_TO_ROTATION(10);
		MonkeySwingSnap(item, coll);
	}
}

void lara_as_monkeyl(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_HANG2;
		return;
	}

	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;

	if (input & IN_LSTEP)
		item->goal_anim_state = AS_MONKEYL;
	else
		item->goal_anim_state = AS_HANG2;

	camera.target_elevation = DEGREES_TO_ROTATION(10);
}

void lara_col_monkeyl(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION && lara.CanMonkeySwing) {
		if (TestMonkeyLeft(item, coll))
			MonkeySwingSnap(item, coll);
		else {
			item->anim_number = LARA_ANIM_MONKEYHANG;
			item->current_anim_state = AS_HANG2;
			item->goal_anim_state = AS_HANG2;
			item->frame_number = anims[LARA_ANIM_MONKEYHANG].frame_base;
		}
	} else
		MonkeySwingFall(item);
}

void lara_as_monkeyr(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_HANG2;
		return;
	}

	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;

	if (input & IN_RSTEP)
		item->goal_anim_state = AS_MONKEYR;
	else
		item->goal_anim_state = AS_HANG2;

	camera.target_elevation = DEGREES_TO_ROTATION(10);
}

void lara_col_monkeyr(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION && lara.CanMonkeySwing) {
		if (TestMonkeyRight(item, coll))
			MonkeySwingSnap(item, coll);
		else {
			item->anim_number = LARA_ANIM_MONKEYHANG;
			item->current_anim_state = AS_HANG2;
			item->goal_anim_state = AS_HANG2;
			item->frame_number = anims[LARA_ANIM_MONKEYHANG].frame_base;
		}
	} else
		MonkeySwingFall(item);
}

void lara_as_hangturnl(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {   // 0x423A16: dead, she turns no further (log 1055)
		item->goal_anim_state = AS_HANG2;
		return;
	}

	camera.target_elevation = DEGREES_TO_ROTATION(10);
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	item->pos.y_rot -= HALF_DEGREES_TO_ROTATION(3);

	if (!(input & IN_LEFT))
		item->goal_anim_state = AS_HANG2;
}

void lara_as_hangturnr(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {   // 0x423AF6: dead, she turns no further (log 1055)
		item->goal_anim_state = AS_HANG2;
		return;
	}

	camera.target_elevation = DEGREES_TO_ROTATION(10);
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	item->pos.y_rot += HALF_DEGREES_TO_ROTATION(3);

	if (!(input & IN_RIGHT))
		item->goal_anim_state = AS_HANG2;
}

void lara_col_hangturnlr(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION && lara.CanMonkeySwing) {
		coll->bad_pos = -NO_HEIGHT;
		coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
		coll->bad_ceiling = 0;
		lara.move_angle = item->pos.y_rot;
		coll->facing = item->pos.y_rot;
		coll->radius = 100;
		coll->slopes_are_walls = 1;
		GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 600);
		MonkeySwingSnap(item, coll);
	} else
		MonkeySwingFall(item);
}

void lara_as_monkey180(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	item->goal_anim_state = AS_HANG2;
}

void lara_col_monkey180(ITEM_INFO* item, COLL_INFO* coll) {
	lara_col_monkeyswing(item, coll);
}

void lara_as_hangleft(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(60);

	if (!(input & (IN_LEFT | IN_LSTEP)))
		item->goal_anim_state = AS_HANG;
}

void lara_col_hangleft(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot - 0x4000;
	coll->radius = 102;
	LaraHangTest(item, coll);
	lara.move_angle = item->pos.y_rot - 0x4000;
}

void lara_as_hangright(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = 0;
	camera.target_elevation = -DEGREES_TO_ROTATION(60);

	if (!(input & (IN_RIGHT | IN_RSTEP)))
		item->goal_anim_state = AS_HANG;
}

void lara_col_hangright(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot + 0x4000;
	coll->radius = 102;
	LaraHangTest(item, coll);
	lara.move_angle = item->pos.y_rot + 0x4000;
}

void lara_as_extcornerl(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t flip;

	if (tr5_camera_behaviour) {
		camera.target_angle = 0;
	} else {
		camera.target_angle = 0x4000;
	}

	camera.target_elevation = -6144;
	flip = item->anim_number == LARA_ANIM_EXTCORNERL_END || item->anim_number == LARA_ANIM_EXTCLIMBL_END;
	SetCornerAnim(item, coll, 0x4000, flip);

	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_extcornerr(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t flip;

	if (tr5_camera_behaviour) {
		camera.target_angle = 0;
	} else {
		camera.target_angle = -0x4000;
	}

	camera.target_elevation = -6144;
	flip = item->anim_number == LARA_ANIM_EXTCORNERR_END || item->anim_number == LARA_ANIM_EXTCLIMBR_END;
	SetCornerAnim(item, coll, -0x4000, flip);

	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_intcornerl(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t flip;

	if (tr5_camera_behaviour) {
		camera.target_angle = 0;
	} else {
		camera.target_angle = -0x4000;
	}

	camera.target_elevation = -6144;
	flip = item->anim_number == LARA_ANIM_INTCORNERL_END || item->anim_number == LARA_ANIM_INTCLIMBL_END;
	SetCornerAnim(item, coll, -0x4000, flip);

	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_intcornerr(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t flip;

	camera.target_angle = 0x4000;
	camera.target_elevation = -6144;
	flip = item->anim_number == LARA_ANIM_INTCORNERR_END || item->anim_number == LARA_ANIM_INTCLIMBR_END;
	SetCornerAnim(item, coll, 0x4000, flip);

	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_splat(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
}

void lara_col_splat(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->slopes_are_walls = 1;
	coll->slopes_are_pits = 1;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);
	ShiftItem(item, coll);

	if (coll->mid_floor >= -CLICK_SIZE && coll->mid_floor <= CLICK_SIZE)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_compress(ITEM_INFO* item, COLL_INFO* coll) {
	if (lara.water_status != LW_WADE) {
		if (input & IN_FORWARD && LaraFloorFront(item, item->pos.y_rot, CLICK_SIZE) >= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
			item->goal_anim_state = AS_FORWARDJUMP;
			lara.move_angle = item->pos.y_rot;
		} else if (input & IN_LEFT && LaraFloorFront(item, item->pos.y_rot - 0x4000, CLICK_SIZE) >= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
			item->goal_anim_state = AS_LEFTJUMP;
			lara.move_angle = item->pos.y_rot - 0x4000;
		} else if (input & IN_RIGHT && LaraFloorFront(item, item->pos.y_rot + 0x4000, CLICK_SIZE) >= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
			item->goal_anim_state = AS_RIGHTJUMP;
			lara.move_angle = item->pos.y_rot + 0x4000;
		} else if (input & IN_BACK && LaraFloorFront(item, item->pos.y_rot - 0x8000, CLICK_SIZE) >= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
			item->goal_anim_state = AS_BACKJUMP;
			lara.move_angle = item->pos.y_rot + 0x8000;
		}
	}

	if (item->fallspeed > 131)
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_compress(ITEM_INFO* item, COLL_INFO* coll) {
	item->fallspeed = 0;
	item->gravity_status = 0;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = NO_HEIGHT;
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (LaraFallen(item, coll))
		return;

	if (coll->mid_ceiling > -100) {
		item->anim_number = LARA_ANIM_STOP;
		item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		item->goal_anim_state = AS_STOP;
		item->current_anim_state = AS_STOP;
		item->speed = 0;
		item->fallspeed = 0;
		item->gravity_status = 0;
		item->pos.x_pos = coll->old.x;
		item->pos.y_pos = coll->old.y;
		item->pos.z_pos = coll->old.z;
	}

	if (coll->mid_floor > -CLICK_SIZE && coll->mid_floor < CLICK_SIZE)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_back(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (!lara.IsMoving) {
		if (input & IN_BACK && (input & IN_WALK || lara.water_status == LW_WADE))
			item->goal_anim_state = AS_BACK;
		else
			item->goal_anim_state = AS_STOP;

		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
				lara.turn_rate = -DEGREES_TO_ROTATION(4);
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(4))
				lara.turn_rate = DEGREES_TO_ROTATION(4);
		}
	}
}

// How Lara's height follows the floor at the end of three collision routines
// - standing (0x424EDD), turning on the spot (0x427CAF) and walking backwards
// (0x428026). TRNG replaces the stock two instructions there with its numeric
// patches 0x1D, 0x1F and 0x20, three copies of one rule
// (NumericalTrngPatchesCode.txt, "palude 8 / 10 / 11"): in a swamp room
// (room flag 4) a floor BELOW her feet pulls her down by 2 a frame instead of
// at once, a floor exactly at her feet changes nothing, and a floor above
// them - like any floor outside a swamp - is taken at once.
// Until log 778 the three sites each had their own version: standing also
// sank by 2 when the floor was AT her feet (and was lifted back the frame
// after), turning ignored a floor above her feet, and walking backwards had
// the swamp branch behind a test that made it unreachable.
static void LaraFollowFloorOrSink(ITEM_INFO* item, COLL_INFO* coll) {
	if (T4PlusIsRoomSwamp(&room[item->room_number]) && coll->mid_floor >= 0) {
		if (coll->mid_floor > 0)
			item->pos.y_pos += 2;
	} else if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_col_back(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot + 0x8000;
	coll->bad_pos = lara.water_status == LW_WADE ? -NO_HEIGHT : (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_pits = 1;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (LaraDeflectEdge(item, coll))
		LaraCollideStop(item, coll);

	if (LaraFallen(item, coll))
		return;

	if (coll->mid_floor > HALF_CLICK_SIZE && coll->mid_floor < (CLICK_SIZE + HALF_CLICK_SIZE)) {
		// The exe tests ABSOLUTE frames 964..993 (0x427FDD), which the walk-back
		// animation never has, so the step down is always the left-foot one.
		// FLEP's "Fix Lara's backstep down animation" tests frames start..end of
		// the CURRENT animation (parameters, 27..56 by default). Upstream had
		// its own constants, 565..594, for every game (log 739).
		const NG_FLEP_EXE_PATCHES* flep_back = NGFlepExePatches();
		const int32_t back_frame = item->frame_number - anims[item->anim_number].frame_base;

		if (flep_back->backstep_frames_patched
		        ? (back_frame >= flep_back->backstep_start_frame && back_frame <= flep_back->backstep_end_frame)
		        : (item->frame_number >= 964 && item->frame_number <= 993))
		{
			item->anim_number = LARA_ANIM_BACKSTEPD_RIGHT;
			item->frame_number = anims[LARA_ANIM_BACKSTEPD_RIGHT].frame_base;
		} else {
			item->anim_number = LARA_ANIM_BACKSTEPD_LEFT;
			item->frame_number = anims[LARA_ANIM_BACKSTEPD_LEFT].frame_base;
		}
	}

	if (TestLaraSlide(item, coll))
		return;

	// The 50-a-frame step down while wading is FLEP's "Fix wade snap" (0x42801F;
	// not in a room with flag 4). The exe adds the whole difference; upstream
	// had the step for every game and without the room test (log 739).
	if (NGFlepExePatches()->wade_step_down_back && lara.water_status == LW_WADE && coll->mid_floor >= 50 &&
	        !(room[item->room_number].flags & ROOM_SWAMP))
		item->pos.y_pos += 50;
	else
		LaraFollowFloorOrSink(item, coll); // TRNG patch 0x20
}

void lara_as_null(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_spaz = false;
	coll->enable_baddie_push = false;
}

void lara_as_fastturn(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (lara.turn_rate >= 0) {
		lara.turn_rate = DEGREES_TO_ROTATION(8);

		if (!(input & IN_RIGHT))
			item->goal_anim_state = AS_STOP;
	} else {
		lara.turn_rate = -DEGREES_TO_ROTATION(8);

		if (!(input & IN_LEFT))
			item->goal_anim_state = AS_STOP;
	}
}

void lara_as_stepright(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (!lara.IsMoving) {
		if (!(input & IN_RSTEP))
			item->goal_anim_state = AS_STOP;

		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
				lara.turn_rate = -DEGREES_TO_ROTATION(4);
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(4))
				lara.turn_rate = DEGREES_TO_ROTATION(4);
		}
	}
}

void lara_col_stepright(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->current_anim_state == AS_STEPRIGHT)
		lara.move_angle = item->pos.y_rot + 0x4000;
	else
		lara.move_angle = item->pos.y_rot - 0x4000;

	item->gravity_status = 0;
	item->fallspeed = 0;
	coll->bad_pos = lara.water_status == LW_WADE ? -NO_HEIGHT : HALF_CLICK_SIZE;
	coll->slopes_are_walls = 1;
	coll->slopes_are_pits = 1;
	coll->bad_neg = -HALF_CLICK_SIZE;
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (LaraDeflectEdge(item, coll))
		LaraCollideStop(item, coll);

	if (LaraFallen(item, coll))
		return;

	if (TestLaraSlide(item, coll))
		return;

	// FLEP's "Fix wade snap", 0x428103 - see lara_col_back.
	if (NGFlepExePatches()->wade_step_down_side && lara.water_status == LW_WADE && coll->mid_floor >= 50 &&
	        !(room[item->room_number].flags & ROOM_SWAMP))
		item->pos.y_pos += 50;
	else if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_stepleft(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (!lara.IsMoving) {
		if (!(input & IN_LSTEP))
			item->goal_anim_state = AS_STOP;

		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
				lara.turn_rate = -DEGREES_TO_ROTATION(4);
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(4))
				lara.turn_rate = DEGREES_TO_ROTATION(4);
		}
	}
}

void lara_col_stepleft(ITEM_INFO* item, COLL_INFO* coll) {
	lara_col_stepright(item, coll);
}

void lara_as_slide(ITEM_INFO* item, COLL_INFO* coll) {
	camera.target_elevation = -DEGREES_TO_ROTATION(45);

	if (input & IN_JUMP && !(input & IN_BACK))
		item->goal_anim_state = AS_FORWARDJUMP;
}

void lara_col_slide(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	lara_slide_slope(item, coll);
}

void lara_as_backjump(ITEM_INFO* item, COLL_INFO* coll) {
	camera.target_angle = DEGREES_TO_ROTATION(135);

	if (item->fallspeed <= 131) {
		if (item->goal_anim_state == AS_RUN)
			item->goal_anim_state = AS_STOP;
		else if (input & (IN_FORWARD | IN_ROLL) && item->goal_anim_state != AS_STOP)
			item->goal_anim_state = AS_TWIST;
	} else
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_backjump(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot + 0x8000;
	lara_col_jumper(item, coll);
}

void lara_as_rightjump(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;

	if (item->fallspeed <= 131) {
		if (input & IN_LEFT && item->goal_anim_state != AS_STOP)
			item->goal_anim_state = AS_TWIST;
	} else
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_rightjump(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot + 0x4000;
	lara_col_jumper(item, coll);
}

void lara_as_leftjump(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;

	if (item->fallspeed <= 131) {
		if (input & IN_RIGHT && item->goal_anim_state != AS_STOP)
			item->goal_anim_state = AS_TWIST;
	} else
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_leftjump(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot - 0x4000;
	lara_col_jumper(item, coll);
}

void lara_as_fallback(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->fallspeed > 131)
		item->goal_anim_state = AS_FASTFALL;

	if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS)
		item->goal_anim_state = AS_REACH;
}

void lara_col_fallback(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot - 0x8000;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 192;
	GetLaraCollisionInfo(item, coll);
	LaraDeflectEdgeJump(item, coll);

	if (coll->mid_floor <= 0 && item->fallspeed > 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else
			item->goal_anim_state = AS_STOP;

		item->fallspeed = 0;
		item->gravity_status = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_slideback(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_JUMP && !(input & IN_FORWARD))
		item->goal_anim_state = AS_BACKJUMP;
}

void lara_col_slideback(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot + 0x8000;
	lara_slide_slope(item, coll);
}

void lara_col_roll(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	item->gravity_status = 0;
	item->fallspeed = 0;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (TestLaraSlide(item, coll))
		return;

	if (LaraFallen(item, coll))
		return;

	ShiftItem(item, coll);

	if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_col_roll2(ITEM_INFO* item, COLL_INFO* coll) {
	if (tr5_camera_behaviour) {
		camera.lara_node = LM_HIPS;
	} else {
		camera.lara_node = -1;
	}

	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot + 0x8000;
	coll->slopes_are_walls = 1;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (TestLaraSlide(item, coll))
		return;

	if (coll->mid_floor > 200) {
		item->fallspeed = 0;
		item->anim_number = LARA_ANIM_FALLBACK;
		item->frame_number = anims[LARA_ANIM_FALLBACK].frame_base;
		item->current_anim_state = AS_FALLBACK;
		item->goal_anim_state = AS_FALLBACK;
		item->gravity_status = 1;
	} else {
		ShiftItem(item, coll);

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_pushblock(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.flags = 1;
	camera.target_angle = DEGREES_TO_ROTATION(90);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_pullblock(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.flags = 1;
	camera.target_angle = DEGREES_TO_ROTATION(35);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
	if (tr5_camera_behaviour) {
		camera.lara_node = LM_TORSO;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_ppready(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = DEGREES_TO_ROTATION(75);

	if (!(input & IN_ACTION))
		item->goal_anim_state = AS_STOP;
}

void lara_as_pickup(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = -DEGREES_TO_ROTATION(130);
	camera.target_elevation = -DEGREES_TO_ROTATION(15);
	camera.target_distance = BLOCK_SIZE;

	if (item->frame_number == anims[LARA_ANIM_PLINTHLO].frame_end - 1 ||
	        item->frame_number == anims[LARA_ANIM_PLINTHHI].frame_end - 1 ||
	        item->frame_number == anims[LARA_ANIM_CROWBAR].frame_end - 1)
		lara.gun_status = LG_NO_ARMS;
}

void lara_as_pickupflare(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = DEGREES_TO_ROTATION(130);
	camera.target_elevation = -DEGREES_TO_ROTATION(15);
	camera.target_distance = BLOCK_SIZE;

	if (item->frame_number == anims[item->anim_number].frame_end - 1)
		lara.gun_status = LG_NO_ARMS;
}

void lara_as_switchon(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = DEGREES_TO_ROTATION(80);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
	camera.target_distance = BLOCK_SIZE;
	camera.speed = 6;

	if (item->frame_number == anims[LARA_ANIM_BLOCKSWITCH].frame_end - 1 ||
	        item->frame_number == anims[LARA_ANIM_CROWSWITCH].frame_end - 1)
		lara.gun_status = LG_NO_ARMS;
}

void lara_as_usekey(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = -DEGREES_TO_ROTATION(80);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
	camera.target_distance = BLOCK_SIZE;
}

void lara_as_usepuzzle(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.target_angle = -DEGREES_TO_ROTATION(80);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
	camera.target_distance = BLOCK_SIZE;

	if (item->frame_number == anims[item->anim_number].frame_end && item->item_flags[0]) {
		item->anim_number = item->item_flags[0];
		item->frame_number = anims[item->anim_number].frame_base;
		item->current_anim_state = AS_CONTROLLED;
	}
}

void lara_as_special(ITEM_INFO* item, COLL_INFO* coll) {
	camera.flags = 1;
	camera.target_angle = DEGREES_TO_ROTATION(170);
	camera.target_elevation = -DEGREES_TO_ROTATION(25);
}

void lara_as_swandive(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = true;
	coll->enable_spaz = false;

	if (item->fallspeed > 131 && item->goal_anim_state != AS_DIVE)
		item->goal_anim_state = AS_FASTDIVE;
}

void lara_col_swandive(ITEM_INFO* item, COLL_INFO* coll) {
	// TRNG's still collision (exe 0x428501, patch 0x107 -> DLL 0x100d983e).
	// Stopped, the DLL runs its hook (0x100d3470) and leaves the routine at
	// its end (0x42855F): no deflection, but no landing test either, so a
	// stop in the dive let her sink through the floor until anim 158 (which
	// the hook makes anim 32) - 17 to 297 units for five frames in log 969's
	// test. Corrected (log 970, the port's ruling): the hook, then the floor
	// probe and the landing; only the deflection is skipped
	// (T4P_DEBUG_STILL_LANDING_ORIGINAL=1: as the DLL).
	const bool still_stop = NGStillCollisionInForce() && NGStillCollisionStopped();

	if (still_stop) {
		NGStillCollisionSwandiveStop(coll);

		if (NGStillCollisionSkipsLanding())
			return;
	}

	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	GetLaraCollisionInfo(item, coll);

	if (!still_stop)
		LaraDeflectEdgeJump(item, coll);

	if (coll->mid_floor <= 0 && item->fallspeed > 0) {
		item->goal_anim_state = AS_STOP;
		item->fallspeed = 0;
		item->gravity_status = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_fastdive(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ROLL && item->goal_anim_state == AS_FASTDIVE)
		item->goal_anim_state = AS_TWIST;

	coll->enable_baddie_push = true;
	coll->enable_spaz = false;
	item->speed = 95 * item->speed / 100;
}

void lara_col_fastdive(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	GetLaraCollisionInfo(item, coll);
	LaraDeflectEdgeJump(item, coll);

	if (coll->mid_floor <= 0 && item->fallspeed > 0) {
		if (item->fallspeed <= 133)
			item->goal_anim_state = AS_STOP;
		else
			item->goal_anim_state = AS_DEATH;

		item->fallspeed = 0;
		item->gravity_status = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_waterout(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
	camera.flags = 1;
	if (tr5_camera_behaviour) {
		camera.lara_node = LM_HIPS;
	} else {
		camera.lara_node = -1;
	}
}

void lara_as_wade(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	camera.target_elevation = -DEGREES_TO_ROTATION(22);

	if (T4PlusIsRoomSwamp(&room[item->room_number])) {
		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
				lara.turn_rate = -DEGREES_TO_ROTATION(4);

			item->pos.z_rot -= HALF_DEGREES_TO_ROTATION(3);

			if (item->pos.z_rot < -1001)
				item->pos.z_rot = -1001;
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(4))
				lara.turn_rate = DEGREES_TO_ROTATION(4);

			item->pos.z_rot += HALF_DEGREES_TO_ROTATION(3);

			if (item->pos.z_rot > 1001)
				item->pos.z_rot = 1001;
		}

		if (input & IN_FORWARD)
			item->goal_anim_state = AS_WADE;
		else
			item->goal_anim_state = AS_STOP;

		// TRNG's patch 0x26 ends the routine here (`stc / retn` to a RETN at
		// exe 0x427385): in a swamp Forward is always the wade, never the run
		// the common tail below picks while her status is "above water"
		// (log 835).
		if (ng_script_is_trng)
			return;
	} else {
		if (input & IN_LEFT) {
			lara.turn_rate -= LARA_TURN_INCREMENT;

			if (lara.turn_rate < -DEGREES_TO_ROTATION(8))
				lara.turn_rate = -DEGREES_TO_ROTATION(8);

			item->pos.z_rot -= HALF_DEGREES_TO_ROTATION(3);

			if (item->pos.z_rot < -DEGREES_TO_ROTATION(11))
				item->pos.z_rot = -DEGREES_TO_ROTATION(11);
		} else if (input & IN_RIGHT) {
			lara.turn_rate += LARA_TURN_INCREMENT;

			if (lara.turn_rate > DEGREES_TO_ROTATION(8))
				lara.turn_rate = DEGREES_TO_ROTATION(8);

			item->pos.z_rot += HALF_DEGREES_TO_ROTATION(3);

			if (item->pos.z_rot > DEGREES_TO_ROTATION(11))
				item->pos.z_rot = DEGREES_TO_ROTATION(11);
		}
	}

	if (input & IN_FORWARD) {
		if (lara.water_status == LW_ABOVE_WATER)
			item->goal_anim_state = AS_RUN;
		else
			item->goal_anim_state = AS_WADE;
	} else
		item->goal_anim_state = AS_STOP;
}

void lara_col_wade(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (TestLaraVault(item, coll))
		return;

	if (LaraDeflectEdge(item, coll)) {
		item->pos.z_rot = 0;

		if ((coll->front_type == WALL || coll->front_type == SPLIT_TRI) && coll->front_floor < -640 && !T4PlusIsRoomSwamp(&room[item->room_number])) {
			item->current_anim_state = AS_SPLAT;

			if (item->frame_number >= 0 && item->frame_number <= 9) {
				item->anim_number = LARA_ANIM_HITWALLLEFT;
				item->frame_number = anims[LARA_ANIM_HITWALLLEFT].frame_base;
				return;
			}

			if (item->frame_number >= 10 && item->frame_number <= 21) {
				item->anim_number = LARA_ANIM_HITWALLRIGHT;
				item->frame_number = anims[LARA_ANIM_HITWALLRIGHT].frame_base;
				return;
			}
		}

		LaraCollideStop(item, coll);
	}

	if (coll->mid_floor >= -(CLICK_SIZE + HALF_CLICK_SIZE) && coll->mid_floor < -HALF_CLICK_SIZE && !T4PlusIsRoomSwamp(&room[item->room_number])) {
		if (item->frame_number >= 3 && item->frame_number <= 14) {
			item->anim_number = LARA_ANIM_RUNSTEPUP_LEFT;
			item->frame_number = anims[LARA_ANIM_RUNSTEPUP_LEFT].frame_base;
		} else {
			item->anim_number = LARA_ANIM_RUNSTEPUP_RIGHT;
			item->frame_number = anims[LARA_ANIM_RUNSTEPUP_RIGHT].frame_base;
		}
	}

	if (ng_script_is_trng && T4PlusIsRoomSwamp(&room[item->room_number])) {
		// TRNG's patch 0x93 (the whole of lara_col_wade): the 50-a-frame step
		// down is for rooms that are NOT swamp; in a swamp the rule of patches
		// 0x1D / 0x1F / 0x20 applies - 2 a frame down, a floor above her at
		// once unless it is "no floor". Upstream sank her by 50 here (log 835).
		LaraFollowFloorOrSink(item, coll);
	} else if (T4PlusIsRoomSwamp(&room[item->room_number])) {
		if (coll->mid_floor >= 50) {
			item->pos.y_pos += 50;
		} else if (coll->mid_floor < 0) {
			item->pos.y_pos += coll->mid_floor;
		} else if (coll->mid_floor) {
			item->pos.y_pos += 2;
		}
	} else {
		if (coll->mid_floor >= 50)
			item->pos.y_pos += 50;
		else if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_default_col(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_pits = 1;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	// FLEP (0x4287C6 -> the plugin's GetLaraCollisionInfoAndTiltHer): the crawl
	// pickup keeps Lara tilted to the slope. So it does in any game with that pickup
	// while the port's own crawl lean is on (log 1042) - TiltHer asks.
	NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	if ((flep->crawl_pickup_tilt || flep->crawl_pickup_anim > 0) && item->current_anim_state == AS_PICKUP && item->anim_number == flep->crawl_pickup_anim)
		TiltHer(item, 140, LARA_CROUCH_HEIGHT);
}

void lara_as_deathslide(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t room_number;

	room_number = item->room_number;
	camera.target_angle = DEGREES_TO_ROTATION(70);
	GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	coll->trigger_index = trigger_index;

	if (!(input & IN_ACTION)) {
		item->goal_anim_state = AS_FORWARDJUMP;
		AnimateLara(item);
		lara_item->gravity_status = 1;
		lara_item->speed = 100;
		lara_item->fallspeed = 40;
		lara.move_angle = item->pos.y_rot;
	}
}

void lara_as_controlled(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	if (item->anim_number == LARA_ANIM_PLAYHARP && item->frame_number == anims[LARA_ANIM_PLAYHARP].frame_base + 120)
		S_CDPlay(6, 0);

	if (item->anim_number == LARA_ANIM_MINEDETECT) {
		if (item->frame_number == anims[LARA_ANIM_MINEDETECT].frame_base + 16)
			lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetMeshSwap3SlotID()].mesh_index + 2 * LM_RHAND];
		else if (item->frame_number == anims[LARA_ANIM_MINEDETECT].frame_base + 118)
			lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetLaraSkinSlotID()].mesh_index + 2 * LM_RHAND];
	}

	if (item->frame_number == anims[item->anim_number].frame_end - 1) {
		if (item->anim_number == LARA_ANIM_PLAYHARP)
			S_CDPlay(19, 0);

		lara.gun_status = LG_NO_ARMS;

		if (UseForcedFixedCamera)
			UseForcedFixedCamera = 0;
	}
}

void lara_as_controlledl(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;
}

void lara_col_turnswitch(ITEM_INFO* item, COLL_INFO* coll) {
	if (coll->old.x != item->pos.x_pos || coll->old.z != item->pos.z_pos) {
		if (item->anim_number == LARA_ANIM_TURNSWITCHAC) {
			item->pos.y_rot -= 0x4000;
			item->anim_number = LARA_ANIM_TURNSWITCHAD;
			item->frame_number = anims[LARA_ANIM_TURNSWITCHAD].frame_base;
		}

		if (item->anim_number == LARA_ANIM_TURNSWITCHCC) {
			item->pos.y_rot += 0x4000;
			item->anim_number = LARA_ANIM_TURNSWITCHCD;
			item->frame_number = anims[LARA_ANIM_TURNSWITCHCD].frame_base;
		}
	}
}

void lara_as_pulley(ITEM_INFO* item, COLL_INFO* coll) {
	ITEM_INFO* p;

	p = &items[lara.GeneralPtr];
	lara.look = 0;
	coll->enable_spaz = false;
	coll->enable_baddie_push = false;

	// (Flipeffect 534's mark in the OCB is no number of pulls: she lets go, log 1302.)
	const bool disabled = NGAkyVMix01UseDisabled(p);

	if (input & IN_ACTION && p->trigger_flags && !disabled)
		item->goal_anim_state = AS_PULLEY;
	else
		item->goal_anim_state = AS_STOP;

	if (item->anim_number == LARA_ANIM_PULLEY && item->frame_number == anims[LARA_ANIM_PULLEY].frame_base + 44) {
		if (p->trigger_flags && !disabled) {
			if (!p->item_flags[1]) {
				p->trigger_flags--;

				if (!p->trigger_flags) {
					p->status = ITEM_DEACTIVATED;
					p->item_flags[2] = 1;

					if (p->item_flags[3] >= 0)
						p->trigger_flags = abs(p->item_flags[3]);
					else
						p->item_flags[0] = 1;
				} else {
					if (p->item_flags[2]) {
						p->item_flags[2] = 0;
						p->status = ITEM_DEACTIVATED;
					}
				}
			}
		}
	}

	if (item->frame_number == anims[LARA_ANIM_PULLEY2STAT].frame_end - 1)
		lara.gun_status = LG_NO_ARMS;
}

void lara_as_walk(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (lara.IsMoving)
		return;

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(4))
			lara.turn_rate = -DEGREES_TO_ROTATION(4);
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate > DEGREES_TO_ROTATION(4))
			lara.turn_rate = DEGREES_TO_ROTATION(4);
	}

	if (input & IN_FORWARD) {
		if (lara.water_status == LW_WADE)
			item->goal_anim_state = AS_WADE;
		else if (input & IN_WALK)
			item->goal_anim_state = AS_WALK;
		else
			item->goal_anim_state = AS_RUN;
	} else
		item->goal_anim_state = AS_STOP;
}

void lara_col_walk(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 0;
	item->fallspeed = 0;
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	coll->slopes_are_pits = 1;
	coll->lava_is_pit = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	// TRNG's still collision (exe 0x4277DE, patch 0x105 -> DLL 0x100d97c5).
	if (NGStillCollisionInForce() && NGStillCollisionStopped()) {
		NGStillCollisionWalkStop(coll);
		return;
	}

	if (TestLaraVault(item, coll))
		return;

	if (LaraDeflectEdge(item, coll)) {
		if (item->frame_number >= 29 && item->frame_number <= 47) {
			item->anim_number = LARA_ANIM_WALK_STOP_RIGHT;
			item->frame_number = anims[LARA_ANIM_WALK_STOP_RIGHT].frame_base;
		} else {
			if (item->frame_number >= 22 && item->frame_number <= 28 ||
			        item->frame_number >= 48 && item->frame_number <= 57) {
				item->anim_number = LARA_ANIM_WALK_STOP_LEFT;
				item->frame_number = anims[LARA_ANIM_WALK_STOP_LEFT].frame_base;
			} else
				LaraCollideStop(item, coll);
		}
	}

	if (LaraFallen(item, coll))
		return;

	if (coll->mid_floor > HALF_CLICK_SIZE) {
		if (coll->front_floor == NO_HEIGHT || coll->front_floor <= HALF_CLICK_SIZE)
			coll->mid_floor = 0;
		else {
			if (item->frame_number >= 28 && item->frame_number <= 45) {
				item->anim_number = LARA_ANIM_WALKSTEPD_RIGHT;
				item->frame_number = anims[LARA_ANIM_WALKSTEPD_RIGHT].frame_base;
			} else {
				item->anim_number = LARA_ANIM_WALKSTEPD_LEFT;
				item->frame_number = anims[LARA_ANIM_WALKSTEPD_LEFT].frame_base;
			}
		}
	}

	if (coll->mid_floor >= -(CLICK_SIZE + HALF_CLICK_SIZE) && coll->mid_floor < -HALF_CLICK_SIZE) {
		if (coll->front_floor == NO_HEIGHT || coll->front_floor < -(CLICK_SIZE + HALF_CLICK_SIZE) || coll->front_floor >= -HALF_CLICK_SIZE)
			coll->mid_floor = 0;
		else {
			if (item->frame_number >= 27 && item->frame_number <= 44) {
				item->anim_number = LARA_ANIM_WALKSTEPUP_RIGHT;
				item->frame_number = anims[LARA_ANIM_WALKSTEPUP_RIGHT].frame_base;
			} else {
				item->anim_number = LARA_ANIM_WALKSTEPUP_LEFT;
				item->frame_number = anims[LARA_ANIM_WALKSTEPUP_LEFT].frame_base;
			}
		}
	}

	if (TestLaraSlide(item, coll))
		return;

	if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_run(ITEM_INFO* item, COLL_INFO* coll) {
	static int32_t jump_ok = 1;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_DEATH;
		return;
	}

	if (input & IN_ROLL) {
		item->anim_number = LARA_ANIM_ROLL;
		item->frame_number = anims[LARA_ANIM_ROLL].frame_base + 2;
		item->current_anim_state = AS_ROLL;
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (input & IN_SPRINT && DashTimer) {
		item->goal_anim_state = AS_DASH;
		return;
	}

	if (input & IN_DUCK && lara.water_status != LW_WADE &&
	        (lara.gun_status == LG_NO_ARMS || lara.gun_type == WEAPON_NONE || lara.gun_type == WEAPON_PISTOLS ||
	         lara.gun_type == WEAPON_REVOLVER || lara.gun_type == WEAPON_UZI || lara.gun_type == WEAPON_FLARE)) {
		item->goal_anim_state = AS_DUCK;
		return;
	}

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(8))
			lara.turn_rate = -DEGREES_TO_ROTATION(8);

		item->pos.z_rot -= HALF_DEGREES_TO_ROTATION(3);

		if (item->pos.z_rot < -DEGREES_TO_ROTATION(11))
			item->pos.z_rot = -DEGREES_TO_ROTATION(11);
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate > DEGREES_TO_ROTATION(8))
			lara.turn_rate = DEGREES_TO_ROTATION(8);

		item->pos.z_rot += HALF_DEGREES_TO_ROTATION(3);

		if (item->pos.z_rot > DEGREES_TO_ROTATION(11))
			item->pos.z_rot = DEGREES_TO_ROTATION(11);
	}

	if (item->anim_number == LARA_ANIM_STARTRUN)
		jump_ok = NGFlepExePatches()->run_jump_no_delay ? 1 : 0;   // FLEP "Jump delay" (log 742)
	else if (item->anim_number != LARA_ANIM_RUN || item->frame_number == 4)
		jump_ok = 1;

	if (input & IN_JUMP && jump_ok && !item->gravity_status)
		item->goal_anim_state = AS_FORWARDJUMP;
	else if (input & IN_FORWARD) {
		if (lara.water_status == LW_WADE)
			item->goal_anim_state = AS_WADE;
		else if (input & IN_WALK)
			item->goal_anim_state = AS_WALK;
		else
			item->goal_anim_state = AS_RUN;
	} else
		item->goal_anim_state = AS_STOP;
}

void lara_col_run(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	// TRNG's still collision (exe 0x4279B9, patch 0x104 -> DLL 0x100d9780): a
	// stop it recorded this frame takes the place of the vault test and of
	// the wall test - straight to the bump (its own flag) or to the stop.
	bool still_stop = false;

	if (NGStillCollisionInForce()) {
		NGStillCollisionRunRelease();
		still_stop = NGStillCollisionStopped();
	}

	if (!still_stop && TestLaraVault(item, coll))
		return;

	if (still_stop || LaraDeflectEdge(item, coll)) {
		if (!still_stop)
			item->pos.z_rot = 0;

		if (still_stop ? NGStillCollisionSplat()
		               : (item->anim_number != LARA_ANIM_STARTRUN && TestWall(item, CLICK_SIZE, 0, -(HALF_BLOCK_SIZE + HALF_CLICK_SIZE)))) {
			item->current_anim_state = AS_SPLAT;

			if (item->frame_number >= 0 && item->frame_number <= 9) {
				item->anim_number = LARA_ANIM_HITWALLLEFT;
				item->frame_number = anims[LARA_ANIM_HITWALLLEFT].frame_base;
				return;
			}

			if (item->frame_number >= 10 && item->frame_number <= 21) {
				item->anim_number = LARA_ANIM_HITWALLRIGHT;
				item->frame_number = anims[LARA_ANIM_HITWALLRIGHT].frame_base;
				return;
			}
		}

		LaraCollideStop(item, coll);
	}

	if (LaraFallen(item, coll))
		return;

	if (coll->mid_floor >= -(CLICK_SIZE + HALF_CLICK_SIZE) && coll->mid_floor < -HALF_CLICK_SIZE) {
		if (coll->front_floor == NO_HEIGHT || coll->front_floor < -(CLICK_SIZE + HALF_CLICK_SIZE) || coll->front_floor >= -HALF_CLICK_SIZE)
			coll->mid_floor = 0;
		else {
			if (item->frame_number >= 3 && item->frame_number <= 14) {
				item->anim_number = LARA_ANIM_RUNSTEPUP_LEFT;
				item->frame_number = anims[LARA_ANIM_RUNSTEPUP_LEFT].frame_base;
			} else {
				item->anim_number = LARA_ANIM_RUNSTEPUP_RIGHT;
				item->frame_number = anims[LARA_ANIM_RUNSTEPUP_RIGHT].frame_base;
			}
		}
	}

	if (TestLaraSlide(item, coll))
		return;

	if (coll->mid_floor < 50) {
		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	} else
		item->pos.y_pos += 50;
}

void lara_as_fastback(ITEM_INFO* item, COLL_INFO* coll) {
	item->goal_anim_state = AS_STOP;

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(6))
			lara.turn_rate = -DEGREES_TO_ROTATION(6);
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate > DEGREES_TO_ROTATION(6))
			lara.turn_rate = DEGREES_TO_ROTATION(6);
	}
}

void lara_col_fastback(ITEM_INFO* item, COLL_INFO* coll) {
	item->fallspeed = 0;
	item->gravity_status = 0;
	lara.move_angle = item->pos.y_rot + 0x8000;
	coll->slopes_are_walls = 0;
	coll->slopes_are_pits = 1;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (coll->mid_floor > 200) {
		item->current_anim_state = AS_FALLBACK;
		item->goal_anim_state = AS_FALLBACK;
		item->anim_number = LARA_ANIM_FALLBACK;
		item->frame_number = anims[LARA_ANIM_FALLBACK].frame_base;
		item->fallspeed = 0;
		item->gravity_status = 1;
		return;
	}

	if (TestLaraSlide(item, coll))
		return;

	if (LaraDeflectEdge(item, coll))
		LaraCollideStop(item, coll);

	if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_turn_r(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	lara.turn_rate += LARA_TURN_INCREMENT;

	if (lara.gun_status != LG_READY || lara.water_status == LW_WADE) {
		if (lara.turn_rate > DEGREES_TO_ROTATION(4)) {
			if (input & IN_WALK || lara.water_status == LW_WADE)
				lara.turn_rate = DEGREES_TO_ROTATION(4);
			else
				item->goal_anim_state = AS_FASTTURN;
		}
	} else
		item->goal_anim_state = AS_FASTTURN;

	if (!(input & IN_FORWARD)) {
		if (!(input & IN_RIGHT))
			item->goal_anim_state = AS_STOP;

		return;
	}

	if (lara.water_status == LW_WADE)
		item->goal_anim_state = AS_WADE;
	else if (input & IN_WALK)
		item->goal_anim_state = AS_WALK;
	else
		item->goal_anim_state = AS_RUN;
}

void lara_col_turn_r(ITEM_INFO* item, COLL_INFO* coll) {
	item->fallspeed = 0;
	item->gravity_status = 0;
	lara.move_angle = item->pos.y_rot;
	coll->slopes_are_walls = 1;
	coll->slopes_are_pits = 1;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (coll->mid_floor <= 100 || T4PlusIsRoomSwamp(&room[item->room_number])) {
		if (TestLaraSlide(item, coll))
			return;

		LaraFollowFloorOrSink(item, coll); // TRNG patch 0x1F
	} else {
		item->fallspeed = 0;
		item->anim_number = LARA_ANIM_FALLDOWN;
		item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
		item->current_anim_state = AS_FORWARDJUMP;
		item->goal_anim_state = AS_FORWARDJUMP;
		item->gravity_status = 1;
	}
}

void lara_as_turn_l(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	lara.turn_rate -= LARA_TURN_INCREMENT;

	if (lara.gun_status != LG_READY || lara.water_status == LW_WADE) {
		if (lara.turn_rate < -DEGREES_TO_ROTATION(4)) {
			if (input & IN_WALK || lara.water_status == LW_WADE)
				lara.turn_rate = -DEGREES_TO_ROTATION(4);
			else
				item->goal_anim_state = AS_FASTTURN;
		}
	} else
		item->goal_anim_state = AS_FASTTURN;

	if (!(input & IN_FORWARD)) {
		if (!(input & IN_LEFT))
			item->goal_anim_state = AS_STOP;

		return;
	}

	if (lara.water_status == LW_WADE)
		item->goal_anim_state = AS_WADE;
	else if (input & IN_WALK)
		item->goal_anim_state = AS_WALK;
	else
		item->goal_anim_state = AS_RUN;
}

void lara_col_turn_l(ITEM_INFO* item, COLL_INFO* coll) {
	lara_col_turn_r(item, coll);
}

void lara_as_death(ITEM_INFO* item, COLL_INFO* coll) {
	lara.look = 0;
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	if (BinocularRange) {
		BinocularRange = 0;
		LaserSight = 0;
		AlterFOV(NGAutomaticFovNormal());
		lara_item->mesh_bits = -1;
		lara.Busy = 0;
	}
}

void lara_col_death(ITEM_INFO* item, COLL_INFO* coll) {
	StopSoundEffect(SFX_LARA_FALL);
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	coll->radius = 400;
	GetLaraCollisionInfo(item, coll);
	ShiftItem(item, coll);
	item->hit_points = -1;
	lara.air = -1;

	if (coll->mid_floor != NO_HEIGHT)
		item->pos.y_pos += coll->mid_floor;
}

void lara_as_fastfall(ITEM_INFO* item, COLL_INFO* coll) {
	item->speed = 95 * item->speed / 100;

	if (item->fallspeed == 154)
		SoundEffect(SFX_LARA_FALL, &item->pos, SFX_DEFAULT);

	if (item->frame_number == anims[330].frame_end - 1)		//fall off pole
		lara.gun_status = LG_NO_ARMS;
}

void lara_col_fastfall(ITEM_INFO* item, COLL_INFO* coll) {
	item->gravity_status = 1;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 192;
	GetLaraCollisionInfo(item, coll);
	LaraSlideEdgeJump(item, coll);

	if (coll->mid_floor <= 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else {
			item->goal_anim_state = AS_STOP;
			item->current_anim_state = AS_STOP;
			item->anim_number = LARA_ANIM_LANDFAR;
			item->frame_number = anims[LARA_ANIM_LANDFAR].frame_base;
		}

		StopSoundEffect(SFX_LARA_FALL);
		item->fallspeed = 0;
		item->gravity_status = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_stop(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t height, ceiling, fheight, rheight;

	fheight = NO_HEIGHT;
	rheight = NO_HEIGHT;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_DEATH;
		return;
	}

	if (item->anim_number != 226 && item->anim_number != 228)
		StopSoundEffect(SFX_LARA_SLIPPING);

	if (UseInventoryItems(item))
		return;

	if (input & IN_ROLL && lara.water_status != LW_WADE) {
		item->anim_number = LARA_ANIM_ROLL;
		item->frame_number = anims[LARA_ANIM_ROLL].frame_base + 2;
		item->current_anim_state = AS_ROLL;
		item->goal_anim_state = AS_STOP;
		return;
	}

	if (input & IN_DUCK && lara.water_status != LW_WADE && item->current_anim_state == AS_STOP &&
	        (lara.gun_status == LG_NO_ARMS || lara.gun_type == WEAPON_NONE || lara.gun_type == WEAPON_PISTOLS ||
	         lara.gun_type == WEAPON_REVOLVER || lara.gun_type == WEAPON_UZI || lara.gun_type == WEAPON_FLARE ||
	         NGFlepExePatches()->crouch_with_any_weapon)) {   // FLEP, 0x424900 (log 741)
		item->goal_anim_state = AS_DUCK;
		return;
	}

	item->goal_anim_state = AS_STOP;

	if (input & IN_LOOK)
		LookUpDown();

	if (input & IN_FORWARD)
		fheight = LaraFloorFront(item, item->pos.y_rot, 104);
	else if (input & IN_BACK)
		rheight = LaraFloorFront(item, item->pos.y_rot + 0x8000, 104);


	if (T4PlusIsRoomSwamp(&room[item->room_number])) {
		if (input & IN_LEFT)
			item->goal_anim_state = AS_TURN_L;
		else if (input & IN_RIGHT)
			item->goal_anim_state = AS_TURN_R;
	} else {
		// TRNG numeric patch 0x1A (exe 0x424975, DLL 1.3.0.7 stub 0x100d3fd6):
		// out of a swamp, after the floor probes above, WALK + FORWARD held while
		// a conditional dummy's condition has read false this frame arms the
		// input filter's forward block (NGArmDummyForwardBlock, log 950). This
		// frame's input still goes to the walk below; the filter acts from the
		// next one.
		//
		// DELIBERATE DEVIATION (log 950, the port's ruling): TRNG
		// arms on the frame's flag alone - ANY false dummy query counts (Lara's
		// own spot, an enemy's) - so on level ground inside a shaped floor's
		// sectors a walk from standing stopped after one stride. Here it also
		// needs the floor 104 ahead (fheight, the FORWARD probe above; height_type
		// is still that probe's) to be one lara_col_walk refuses: more than
		// 384 up or down, a wall, or a big slope / diagonal that rises or falls.
		// At a shaped edge the block holds as in TRNG; patch 0x125's arming on a
		// stopped walk is unchanged.
		if (ng_script_is_trng && (input & IN_WALK) && (input & IN_FORWARD)) {
			const bool walk_refuses_ahead = fheight > CLICK_SIZE + HALF_CLICK_SIZE ||
			                                fheight < -(CLICK_SIZE + HALF_CLICK_SIZE) ||
			                                ((height_type == BIG_SLOPE || height_type == DIAGONAL) && fheight != 0);

			if (walk_refuses_ahead)
				NGArmDummyForwardBlock("lara_as_stop (patch 0x1A)");
		}

		if (input & IN_LSTEP) {
			height = LaraFloorFront(item, item->pos.y_rot - 0x4000, 116);
			ceiling = LaraCeilingFront(item, item->pos.y_rot - 0x4000, 116, LARA_STANDARD_HEIGHT);

			if (height < HALF_CLICK_SIZE && height > -HALF_CLICK_SIZE && height_type != BIG_SLOPE && ceiling <= 0)
				item->goal_anim_state = AS_STEPLEFT;
		} else if (input & IN_RSTEP) {
			height = LaraFloorFront(item, item->pos.y_rot + 0x4000, 116);
			ceiling = LaraCeilingFront(item, item->pos.y_rot + 0x4000, 116, LARA_STANDARD_HEIGHT);

			if (height < HALF_CLICK_SIZE && height > -HALF_CLICK_SIZE && height_type != BIG_SLOPE && ceiling <= 0)
				item->goal_anim_state = AS_STEPRIGHT;
		} else if (input & IN_LEFT)
			item->goal_anim_state = AS_TURN_L;
		else if (input & IN_RIGHT)
			item->goal_anim_state = AS_TURN_R;
	}

	if (lara.water_status == LW_WADE) {
		if (input & IN_JUMP && !(T4PlusIsRoomSwamp(&room[item->room_number])))
			item->goal_anim_state = AS_COMPRESS;

		if (input & IN_FORWARD) {
			bool goin = false;

			if (!T4PlusIsRoomSwamp(&room[item->room_number])) {
				if (fheight >= 383 || fheight <= -383)
					goin = true;
				else
					lara_as_wade(item, coll);
			} else {
				if (fheight <= -383)
					goin = true;
				else
					lara_as_wade(item, coll);
			}

			if (goin) {
				lara.move_angle = item->pos.y_rot;
				coll->bad_pos = -NO_HEIGHT;
				coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
				coll->bad_ceiling = 0;
				coll->radius = 102;
				coll->slopes_are_walls = 1;
				GetLaraCollisionInfo(item, coll);

				if (!TestLaraVault(item, coll))
					coll->radius = 100;
			}
		} else if (input & IN_BACK && rheight < 383 && rheight > -383)
			lara_as_back(item, coll);
	} else if (input & IN_JUMP)
		item->goal_anim_state = AS_COMPRESS;
	else if (input & IN_FORWARD) {
		ceiling = LaraCeilingFront(item, item->pos.y_rot, 104, LARA_STANDARD_HEIGHT);
		height = LaraFloorFront(item, item->pos.y_rot, 104);

		if ((height_type == BIG_SLOPE || height_type == DIAGONAL) && height < 0 || ceiling > 0) {
			item->goal_anim_state = AS_STOP;
			return;
		}

		if (height >= -CLICK_SIZE || fheight >= -CLICK_SIZE) {
			if (input & IN_WALK)
				lara_as_walk(item, coll);
			else
				lara_as_run(item, coll);
		} else {
			lara.move_angle = item->pos.y_rot;
			coll->bad_pos = -NO_HEIGHT;
			coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
			coll->bad_ceiling = 0;
			coll->radius = 102;
			coll->slopes_are_walls = 1;
			GetLaraCollisionInfo(item, coll);

			if (!TestLaraVault(item, coll)) {
				coll->radius = 100;
				item->goal_anim_state = AS_STOP;
			}
		}
	} else if (input & IN_BACK) {
		if (input & IN_WALK) {
			if (rheight < 383 && rheight > -383 && height_type != BIG_SLOPE)
				lara_as_back(item, coll);
		} else if (rheight > -383)
			item->goal_anim_state = AS_FASTBACK;
	}
}

void lara_col_stop(ITEM_INFO* item, COLL_INFO* coll) {
	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = (CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	item->gravity_status = 0;
	item->fallspeed = 0;
	coll->slopes_are_pits = 1;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (LaraHitCeiling(item, coll))
		return;

	if (LaraFallen(item, coll))
		return;

	if (TestLaraSlide(item, coll))
		return;

	ShiftItem(item, coll);
	LaraFollowFloorOrSink(item, coll); // TRNG patch 0x1D
}

void lara_col_pose(ITEM_INFO* item, COLL_INFO* coll) {
	lara_col_stop(item, coll);
}

void lara_as_upjump(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->fallspeed > 131)
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_upjump(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t* bounds;
	int32_t edge, edge_catch;
	int16_t angle;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_STOP;
		return;
	}

	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 192;
	coll->hit_ceiling = 0;
	coll->facing = item->speed >= 0 ? lara.move_angle : lara.move_angle - 0x8000;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, LARA_STANDARD_HEIGHT + 108);

	if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS && !coll->hit_static) {
		if (lara.CanMonkeySwing && coll->coll_type == CT_TOP) {
			item->goal_anim_state = AS_HANG2;
			item->current_anim_state = AS_HANG2;
			item->anim_number = LARA_ANIM_UPJUMPGRAB;
			item->frame_number = anims[LARA_ANIM_UPJUMPGRAB].frame_base;
			item->gravity_status = 0;
			item->speed = 0;
			item->fallspeed = 0;
			lara.gun_status = LG_HANDS_BUSY;
			MonkeySwingSnap(item, coll);
			return;
		}

		if (coll->coll_type == CT_FRONT && coll->mid_ceiling <= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
			edge_catch = LaraTestEdgeCatch(item, coll, &edge);

			if (edge_catch && (edge_catch >= 0 || LaraTestHangOnClimbWall(item, coll))) {
				angle = item->pos.y_rot;

				if (angle >= -DEGREES_TO_ROTATION(35) && angle <= DEGREES_TO_ROTATION(35))
					angle = 0;
				else if (angle >= 10014 && angle <= 22754)
					angle = 0x4000;
				else if (angle >= 26397 || angle <= -26397)
					angle = -0x8000;
				else if (angle >= -22754 && angle <= -10014)
					angle = -0x4000;

				if (!(angle & 0x3FFF)) {
					if (TestHangSwingIn(item, angle)) {
						item->anim_number = LARA_ANIM_UPJUMPGRAB;
						item->frame_number = anims[LARA_ANIM_UPJUMPGRAB].frame_base;
						item->goal_anim_state = AS_HANG2;
						item->current_anim_state = AS_HANG2;
					} else {
						item->anim_number = LARA_ANIM_GRABLEDGE;
						item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base + 12;
						item->goal_anim_state = AS_HANG;
						item->current_anim_state = AS_HANG;
					}

					bounds = GetBoundsAccurate(item);

					if (edge_catch <= 0)
						item->pos.y_pos = edge - bounds[2] + 4;
					else
						item->pos.y_pos += coll->front_floor - bounds[2];

					item->pos.x_pos += coll->shift.x;
					item->pos.z_pos += coll->shift.z;
					item->pos.y_rot = angle;
					item->gravity_status = 0;
					item->speed = 0;
					item->fallspeed = 0;
					lara.gun_status = LG_HANDS_BUSY;
					lara.torso_y_rot = 0;
					lara.torso_x_rot = 0;
					return;
				}
			}
		}
	}

	ShiftItem(item, coll);

	if (coll->coll_type == CT_CLAMP || coll->coll_type == CT_TOP || coll->coll_type == CT_TOP_FRONT || coll->hit_ceiling)
		item->fallspeed = 1;

	if (coll->coll_type == CT_NONE) {
		if (item->fallspeed < -70) {
			if (input & IN_FORWARD && item->speed < 5)
				item->speed++;
			else if (input & IN_BACK && item->speed > -5)
				item->speed -= 2;
		}
	} else
		item->speed = item->speed <= 0 ? -2 : 2;

	if (item->fallspeed > 0 && coll->mid_floor <= 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else
			item->goal_anim_state = AS_STOP;

		item->gravity_status = 0;
		item->fallspeed = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_as_forwardjump(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->goal_anim_state == AS_SWANDIVE || item->goal_anim_state == AS_REACH)
		item->goal_anim_state = AS_FORWARDJUMP;

	if (item->goal_anim_state != AS_DEATH && item->goal_anim_state != AS_STOP && item->goal_anim_state != AS_RUN) {
		if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS)
			item->goal_anim_state = AS_REACH;

		if (input & (IN_ROLL | IN_BACK))
			item->goal_anim_state = AS_TWIST;

		if (input & IN_WALK && lara.gun_status == LG_NO_ARMS)
			item->goal_anim_state = AS_SWANDIVE;

		if (item->fallspeed > 131)
			item->goal_anim_state = AS_FASTFALL;
	}

	if (input & IN_LEFT) {
		lara.turn_rate -= LARA_TURN_INCREMENT;

		if (lara.turn_rate < -DEGREES_TO_ROTATION(3))
			lara.turn_rate = -DEGREES_TO_ROTATION(3);
	} else if (input & IN_RIGHT) {
		lara.turn_rate += LARA_TURN_INCREMENT;

		if (lara.turn_rate >= DEGREES_TO_ROTATION(3))
			lara.turn_rate = DEGREES_TO_ROTATION(3);
	}
}

void lara_col_forwardjump(ITEM_INFO* item, COLL_INFO* coll) {
	if (item->speed < 0)
		lara.move_angle = item->pos.y_rot + 0x8000;
	else
		lara.move_angle = item->pos.y_rot;

	// TRNG's still collision (exe 0x42535D, patch 0x106 -> DLL 0x100d9805).
	// Stopped, the DLL runs its hook (0x100d3415) and leaves the routine at
	// its end (0x42540D): no deflection, but no landing test either, so a
	// stop while she falls (anims 34 / 35, which the hook leaves alone) let
	// her sink through the floor until she cleared the object - 716 units in
	// log 970's test. Corrected (log 970, the port's ruling on the swan dive's
	// twin): the hook, then the floor probe and the landing; only the
	// deflection is skipped (T4P_DEBUG_STILL_LANDING_ORIGINAL=1: as the DLL).
	const bool still_stop = NGStillCollisionInForce() && NGStillCollisionStopped();

	if (still_stop) {
		NGStillCollisionJumpStop(coll);

		if (NGStillCollisionSkipsLanding())
			return;
	}

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 192;
	GetLaraCollisionInfo(item, coll);

	if (!still_stop)
		LaraDeflectEdgeJump(item, coll);

	if (item->speed < 0)
		lara.move_angle = item->pos.y_rot;

	if (coll->mid_floor <= 0 && item->fallspeed > 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else {
			if (lara.water_status == LW_WADE)
				item->goal_anim_state = AS_STOP;
			else {
				if (input & IN_FORWARD && !(input & IN_WALK))
					item->goal_anim_state = AS_RUN;
				else
					item->goal_anim_state = AS_STOP;
			}
		}

		item->gravity_status = 0;
		item->fallspeed = 0;
		item->speed = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;

		// FLEP "Fix jumping through objects" (0x425405 NOPed, log 742).
		if (!NGFlepExePatches()->forwardjump_no_land_animate)
			AnimateLara(item);
	}
}

void lara_as_reach(ITEM_INFO* item, COLL_INFO* coll) {
	camera.target_angle = DEGREES_TO_ROTATION(85);

	if (item->fallspeed > 131)
		item->goal_anim_state = AS_FASTFALL;
}

void lara_col_reach(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t* bounds;
	int32_t edge, edge_catch;
	int16_t angle;

	if (lara.RopePtr == -1)
		item->gravity_status = 1;

	lara.move_angle = item->pos.y_rot;
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = 0;
	coll->bad_ceiling = 192;
	GetLaraCollisionInfo(item, coll);

	if (T4P_GETENV("T4P_DEBUG_LARA_REACH")) {
		fprintf(stderr, "LARA_REACH: GlobalCounter=%u pos=(%d,%d,%d) room=%d IN_ACTION=%d gun_status=%d hit_static=%d mid_ceiling=%d mid_floor=%d coll_type=%d front_floor=%d fallspeed=%d speed=%d\n",
		        (uint32_t)GlobalCounter, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
		        (input & IN_ACTION) != 0, lara.gun_status, coll->hit_static, coll->mid_ceiling, coll->mid_floor, coll->coll_type,
		        coll->front_floor, item->fallspeed, item->speed);
		fflush(stderr);
	}

	if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS && !coll->hit_static) {
		if (lara.CanMonkeySwing && coll->coll_type == CT_TOP) {
			lara.head_y_rot = 0;
			lara.head_x_rot = 0;
			lara.torso_y_rot = 0;
			lara.torso_x_rot = 0;
			item->anim_number = LARA_ANIM_HANG2STOP;
			item->frame_number = anims[LARA_ANIM_HANG2STOP].frame_base;
			item->goal_anim_state = AS_HANG2;
			item->current_anim_state = AS_HANG2;
			item->gravity_status = 0;
			item->speed = 0;
			item->fallspeed = 0;
			lara.gun_status = LG_HANDS_BUSY;
			return;
		}

		if (coll->mid_ceiling <= -(CLICK_SIZE + HALF_CLICK_SIZE) && coll->mid_floor >= 200 && coll->coll_type == CT_FRONT) {
			edge_catch = LaraTestEdgeCatch(item, coll, &edge);

			if (T4P_GETENV("T4P_DEBUG_LARA_REACH")) {
				fprintf(stderr, "LARA_REACH_EDGECATCH: GlobalCounter=%u edge_catch=%d edge=%d\n",
				        (uint32_t)GlobalCounter, edge_catch, edge);
				fflush(stderr);
			}

			if (edge_catch && (edge_catch >= 0 || LaraTestHangOnClimbWall(item, coll))) {
				angle = item->pos.y_rot;

				if (angle >= -DEGREES_TO_ROTATION(35) && angle <= DEGREES_TO_ROTATION(35))
					angle = 0;
				else if (angle >= 10014 && angle <= 22754)
					angle = 0x4000;
				else if (angle >= 26397 || angle <= -26397)
					angle = -0x8000;
				else if (angle >= -22754 && angle <= -10014)
					angle = -0x4000;

				if (!(angle & 0x3FFF)) {
					if (TestHangSwingIn(item, angle)) {
						lara.head_y_rot = 0;
						lara.head_x_rot = 0;
						lara.torso_y_rot = 0;
						lara.torso_x_rot = 0;
						item->anim_number = LARA_ANIM_HANG2STOP;
						item->frame_number = anims[LARA_ANIM_HANG2STOP].frame_base;
						item->goal_anim_state = AS_HANG2;
						item->current_anim_state = AS_HANG2;
					} else {
						item->anim_number = LARA_ANIM_GRABLEDGE;
						item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base;
						item->goal_anim_state = AS_HANG;
						item->current_anim_state = AS_HANG;
					}

					bounds = GetBoundsAccurate(item);

					if (edge_catch <= 0)
						item->pos.y_pos = edge - bounds[2] - 22;
					else {
						item->pos.y_pos += coll->front_floor - bounds[2];

						switch (uint16_t(item->pos.y_rot + 0x2000) / 0x4000) {
							case NORTH:
								item->pos.z_pos = (item->pos.z_pos | 0x3FF) - 100;
								item->pos.x_pos += coll->shift.x;
								break;

							case EAST:
								item->pos.x_pos = (item->pos.x_pos | 0x3FF) - 100;
								item->pos.z_pos += coll->shift.z;
								break;

							case SOUTH:
								item->pos.z_pos = (item->pos.z_pos & ~0x3FF) + 100;
								item->pos.x_pos += coll->shift.x;
								break;

							case WEST:
								item->pos.x_pos = (item->pos.x_pos & ~0x3FF) + 100;
								item->pos.z_pos += coll->shift.z;
								break;
						}
					}

					item->pos.y_rot = angle;
					item->gravity_status = 1;
					item->speed = 2;
					item->fallspeed = 1;
					lara.gun_status = LG_HANDS_BUSY;
					return;
				}
			}
		}
	}

	LaraSlideEdgeJump(item, coll);
	GetLaraCollisionInfo(item, coll);
	ShiftItem(item, coll);

	if (item->fallspeed > 0 && coll->mid_floor <= 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else {
			item->gravity_status = 0;
			item->goal_anim_state = AS_STOP;
			item->fallspeed = 0;

			if (coll->mid_floor != NO_HEIGHT)
				item->pos.y_pos += coll->mid_floor;
		}
	}
}

void lara_col_polestat(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t room_num;

	if (item->hit_points <= 0) {
		item->goal_anim_state = AS_FASTFALL;
		return;
	}

	coll->enable_spaz = false;
	coll->enable_baddie_push = false;

	if (item->frame_number == anims[327].frame_end - 1)		//jumping off
		lara.gun_status = LG_NO_ARMS;

	if (item->anim_number != LARA_ANIM_POLESTAT)
		return;

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 192;
	lara.move_angle = item->pos.y_rot;
	coll->facing = lara.move_angle;
	coll->radius = 100;
	coll->slopes_are_walls = 1;
	GetLaraCollisionInfo(item, coll);

	if (input & IN_ACTION) {
		item->goal_anim_state = AS_POLESTAT;

		if (input & IN_LEFT)
			item->goal_anim_state = AS_POLELEFT;
		else if (input & IN_RIGHT)
			item->goal_anim_state = AS_POLERIGHT;

		if (input & IN_LOOK)
			LookUpDown();

		if (input & IN_FORWARD) {
			room_num = item->room_number;

			if (item->pos.y_pos - GetCeiling(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num),
			                                 item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) > BLOCK_SIZE)
				item->goal_anim_state = AS_POLEUP;
		} else if (input & IN_BACK && coll->mid_floor > 0) {
			item->goal_anim_state = AS_POLEDOWN;
			item->item_flags[2] = 0;
		}

		if (input & IN_JUMP)
			item->goal_anim_state = AS_BACKJUMP;
	} else if (coll->mid_floor <= 0)
		item->goal_anim_state = AS_STOP;
	else {
		item->goal_anim_state = AS_FASTFALL;
		item->pos.x_pos -= (QUARTER_CLICK_SIZE * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
		item->pos.z_pos -= (QUARTER_CLICK_SIZE * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	}
}

void lara_as_poleleft(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	if (((input & (IN_LEFT | IN_ACTION)) != (IN_LEFT | IN_ACTION)) || input & (IN_FORWARD | IN_BACK) || item->hit_points <= 0)
		item->goal_anim_state = AS_POLESTAT;
	else
		item->pos.y_rot += CLICK_SIZE;
}

void lara_as_poleright(ITEM_INFO* item, COLL_INFO* coll) {
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	if (((input & (IN_RIGHT | IN_ACTION)) != (IN_RIGHT | IN_ACTION)) || input & (IN_FORWARD | IN_BACK) || item->hit_points <= 0)
		item->goal_anim_state = AS_POLESTAT;
	else
		item->pos.y_rot -= CLICK_SIZE;
}

void lara_col_poleup(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t room_num;

	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	if (input & IN_LOOK)
		LookUpDown();

	if (((input & (IN_FORWARD | IN_ACTION)) != (IN_FORWARD | IN_ACTION)) || item->hit_points <= 0)
		item->goal_anim_state = AS_POLESTAT;

	room_num = item->room_number;

	if (item->pos.y_pos - GetCeiling(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num),
	                                 item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) < BLOCK_SIZE)
		item->goal_anim_state = AS_POLESTAT;
}

void lara_col_poledown(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t room_number;

	coll->enable_spaz = false;
	coll->enable_baddie_push = false;

	if (input & IN_LOOK)
		LookUpDown();

	if (((input & (IN_BACK | IN_ACTION)) != (IN_BACK | IN_ACTION)) || item->hit_points <= 0)
		item->goal_anim_state = AS_POLESTAT;

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -384;
	coll->bad_ceiling = 0;
	lara.move_angle = item->pos.y_rot;
	coll->slopes_are_walls = 1;
	coll->facing = lara.move_angle;
	coll->radius = 100;
	GetLaraCollisionInfo(item, coll);

	if (coll->mid_floor < 0) {
		room_number = item->room_number;
		item->floor = GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
		                        item->pos.x_pos, item->pos.y_pos - LARA_STANDARD_HEIGHT, item->pos.z_pos);

		if (item->floor != NO_HEIGHT)
			item->pos.y_pos = item->floor;   // 0x423EA3: she ends her slide standing ON the floor (log 1055)

		item->goal_anim_state = AS_POLESTAT;
		item->item_flags[2] = 0;
	}

	if (input & IN_LEFT)
		item->pos.y_rot += CLICK_SIZE;
	else if (input & IN_RIGHT)
		item->pos.y_rot -= CLICK_SIZE;

	if (item->anim_number == LARA_ANIM_POLESLIDEE)
		item->item_flags[2] -= BLOCK_SIZE;
	else
		item->item_flags[2] += CLICK_SIZE;

	SoundEffect(SFX_LARA_POLE_LOOP, &item->pos, SFX_DEFAULT);

	if (item->item_flags[2] <= 0x4000) {
		if (item->item_flags[2] < 0)
			item->item_flags[2] = 0;
	} else
		item->item_flags[2] = 0x4000;

	item->pos.y_pos += item->item_flags[2] >> 8;
}

void lara_as_rope(ITEM_INFO* item, COLL_INFO* coll) {
	if (!(input & IN_ACTION))
		FallFromRope(item);

	if (input & IN_LOOK)
		LookUpDown();
}

void lara_col_rope(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION) {
		UpdateRopeSwing(item);

		if (input & IN_SPRINT) {
			lara.RopeDFrame = (anims[LARA_ANIM_SWINGFWD].frame_base + 32) << 8;
			lara.RopeFrame = lara.RopeDFrame;
			item->goal_anim_state = AS_ROPEFWD;
		} else if (input & IN_FORWARD && lara.RopeSegment > 4)
			item->goal_anim_state = AS_CLIMBROPE;
		else if (input & IN_BACK && lara.RopeSegment < 21) {
			item->goal_anim_state = AS_SLIDEROPE;
			lara.RopeFlag = 0;
			lara.RopeCount = 0;
		} else if (input & IN_LEFT)
			item->goal_anim_state = AS_ROPELEFT;
		else if (input & IN_RIGHT)
			item->goal_anim_state = AS_ROPERIGHT;
	} else
		FallFromRope(item);
}

void lara_as_ropel(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION) {
		if (input & IN_LEFT)
			lara.RopeY += CLICK_SIZE;
		else
			item->goal_anim_state = AS_ROPE;
	} else
		FallFromRope(item);
}

void lara_as_roper(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION) {
		if (input & IN_RIGHT)
			lara.RopeY -= CLICK_SIZE;
		else
			item->goal_anim_state = AS_ROPE;
	} else
		FallFromRope(item);
}

void lara_col_ropefwd(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t Vel;

	camera.target_distance = (BLOCK_SIZE * 2);
	UpdateRopeSwing(item);

	if (item->anim_number == LARA_ANIM_SWINGFWD) {
		if (input & IN_SPRINT) {
			if (abs(lara.RopeLastX) < 9000)
				Vel = 192 * (9000 - abs(lara.RopeLastX)) / 9000;
			else
				Vel = 0;

			ApplyVelocityToRope(lara.RopeSegment - 2, item->pos.y_rot + (!lara.RopeDirection ? 32760 : 0), (uint16_t)(Vel >> 5));
		}

		if (lara.RopeFrame < lara.RopeDFrame) {
			lara.RopeFrame += lara.RopeFrameRate;

			if (lara.RopeFrame > lara.RopeDFrame)
				lara.RopeFrame = lara.RopeDFrame;
		} else if (lara.RopeFrame > lara.RopeDFrame) {
			lara.RopeFrame -= lara.RopeFrameRate;

			if (lara.RopeFrame < lara.RopeDFrame)
				lara.RopeFrame = lara.RopeDFrame;
		}

		item->frame_number = (int16_t)(lara.RopeFrame >> 8);

		if (!(input & IN_SPRINT) && lara.RopeFrame >> 8 == anims[LARA_ANIM_SWINGFWD].frame_base + 32 &&
		        lara.RopeMaxXBackward < 6750 && lara.RopeMaxXForward < 6750) {
			item->anim_number = LARA_ANIM_SWING2HANG;
			item->frame_number = anims[LARA_ANIM_SWING2HANG].frame_base;
			item->current_anim_state = AS_ROPE;
			item->goal_anim_state = AS_ROPE;
		}

		if (input & IN_JUMP)
			JumpOffRope(item);
	} else if (item->frame_number == anims[LARA_ANIM_ROPEKICK].frame_base + 15)
		ApplyVelocityToRope(lara.RopeSegment, item->pos.y_rot, CLICK_SIZE);   // 0x4245DC push 100h; half of it before log 1055
}

void lara_as_climbrope(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ROLL)
		FallFromRope(item);
	else {
		camera.target_angle = DEGREES_TO_ROTATION(30);

		if (anims[item->anim_number].frame_end == item->frame_number) {
			item->frame_number = anims[item->anim_number].frame_base;
			lara.RopeSegment -= 2;
		}

		if (!(input & IN_FORWARD) || lara.RopeSegment <= 4)
			item->goal_anim_state = AS_ROPE;
	}
}

void lara_as_climbroped(ITEM_INFO* item, COLL_INFO* coll) {
	if (input & IN_ACTION) {
		camera.target_angle = DEGREES_TO_ROTATION(30);

		if (lara.RopeCount) {
			if (!lara.RopeFlag) {
				lara.RopeCount--;   // 0x4247B8 (log 1055)
				lara.RopeOffset += lara.RopeDownVel;

				if (!lara.RopeCount)
					lara.RopeFlag = 1;

				return;
			}
		} else if (!lara.RopeFlag) {
			lara.RopeOffset = 0;
			lara.RopeDownVel = (uint32_t)(RopeList[lara.RopePtr].MeshSegment[lara.RopeSegment + 1].y - RopeList[lara.RopePtr].MeshSegment[lara.RopeSegment].y) >> 17;
			lara.RopeCount = 0;
			lara.RopeOffset += lara.RopeDownVel;
			lara.RopeFlag = 1;
			return;
		}

		if (item->anim_number == LARA_ANIM_ROPESLIDEL && item->frame_number == anims[item->anim_number].frame_end) {
			item->frame_number = anims[item->anim_number].frame_base;
			lara.RopeFlag = 0;
			lara.RopeSegment++;
			lara.RopeOffset = 0;
		}

		if (!(input & IN_BACK) || lara.RopeSegment >= 21)
			item->goal_anim_state = AS_ROPE;
	} else
		FallFromRope(item);
}

void lara_col_jumper(ITEM_INFO* item, COLL_INFO* coll) {
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -384;
	coll->bad_ceiling = 192;
	GetLaraCollisionInfo(item, coll);
	LaraDeflectEdgeJump(item, coll);

	if (item->fallspeed > 0 && coll->mid_floor <= 0) {
		if (LaraLandedBad(item, coll))
			item->goal_anim_state = AS_DEATH;
		else
			item->goal_anim_state = AS_STOP;

		item->fallspeed = 0;
		item->gravity_status = 0;

		if (coll->mid_floor != NO_HEIGHT)
			item->pos.y_pos += coll->mid_floor;
	}
}

void lara_slide_slope(ITEM_INFO* item, COLL_INFO* coll) {
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -HALF_BLOCK_SIZE;
	coll->bad_ceiling = 0;
	GetLaraCollisionInfo(item, coll);

	if (!LaraHitCeiling(item, coll)) {
		LaraDeflectEdge(item, coll);

		if (coll->mid_floor <= 200) {
			TestLaraSlide(item, coll);
			item->pos.y_pos += coll->mid_floor;

			if (abs(coll->tilt_x) <= 2 && abs(coll->tilt_z) <= 2) {
				item->goal_anim_state = AS_STOP;
				StopSoundEffect(SFX_LARA_SLIPPING);
			}
		} else {
			if (item->current_anim_state == AS_SLIDE) {
				item->anim_number = LARA_ANIM_FALLDOWN;
				item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
				item->current_anim_state = AS_FORWARDJUMP;
				item->goal_anim_state = AS_FORWARDJUMP;
			} else {
				item->anim_number = LARA_ANIM_FALLBACK;
				item->frame_number = anims[LARA_ANIM_FALLBACK].frame_base;
				item->current_anim_state = AS_FALLBACK;
				item->goal_anim_state = AS_FALLBACK;
			}

			StopSoundEffect(SFX_LARA_SLIPPING);
			item->gravity_status = 1;
			item->fallspeed = 0;
		}
	}
}

void ResetLook() {
	if (camera.type != LOOK_CAMERA) {
		if (lara.head_x_rot > -DEGREES_TO_ROTATION(2) && lara.head_x_rot < DEGREES_TO_ROTATION(2))
			lara.head_x_rot = 0;
		else
			lara.head_x_rot -= lara.head_x_rot / 8;

		if (lara.head_y_rot > -DEGREES_TO_ROTATION(2) && lara.head_y_rot < DEGREES_TO_ROTATION(2))
			lara.head_y_rot = 0;
		else
			lara.head_y_rot -= lara.head_y_rot / 8;

		if (lara.gun_status != LG_HANDS_BUSY && lara.vehicle == NO_ITEM) {
			lara.torso_x_rot = lara.head_x_rot;
			lara.torso_y_rot = lara.head_y_rot;
		}
	}
}

// The look keys' speed through the binoculars, DEGREES_TO_ROTATION(2) *
// (1792 - zoom) / 3072 or / 1536, is the exe's (0x42892F): it slows as the zoom
// grows and reaches 0 at 1792. The exe never zooms past 1536. TRNG's flipeffect
// 365 lets it reach 2048 without touching this formula, so on Windows the keys
// turn the view the WRONG way past 1792, past the head's limits, and up / down
// can flip from one end to the other. Corrected here (the port's ruling, log
// 1189): past 1536 the keys keep the speed they have at 1536. A no-op whenever
// the zoom stays within the exe's own limit.
static int32_t NGBinocularLookRange() {
	return BinocularRange > 1536 ? 1536 : BinocularRange;
}

void LookUpDown() {
	if (lara.vehicle == NO_ITEM) {
		camera.type = LOOK_CAMERA;

		if (input & IN_FORWARD) {
			input -= IN_FORWARD;

			if (lara.head_x_rot > -DEGREES_TO_ROTATION(35)) {
				if (BinocularRange)
					lara.head_x_rot -= int16_t(DEGREES_TO_ROTATION(2) * (1792 - NGBinocularLookRange()) / 3072);
				else
					lara.head_x_rot -= DEGREES_TO_ROTATION(2);
			}
		} else if (input & IN_BACK) {
			input -= IN_BACK;

			if (lara.head_x_rot < DEGREES_TO_ROTATION(30)) {
				if (BinocularRange)
					lara.head_x_rot += int16_t(DEGREES_TO_ROTATION(2) * (1792 - NGBinocularLookRange()) / 3072);
				else
					lara.head_x_rot += DEGREES_TO_ROTATION(2);
			}
		}

		if (lara.gun_status != LG_HANDS_BUSY && !lara.left_arm.lock && !lara.right_arm.lock)
			lara.torso_x_rot = lara.head_x_rot;
	}
}

void LookLeftRight() {
	if (lara.vehicle == NO_ITEM) {
		camera.type = LOOK_CAMERA;

		if (input & IN_LEFT) {
			input -= IN_LEFT;
			if (lara.head_y_rot > -DEGREES_TO_ROTATION(44)) {
				if (BinocularRange)
					lara.head_y_rot -= int16_t(DEGREES_TO_ROTATION(2) * (1792 - NGBinocularLookRange()) / 1536);
				else
					lara.head_y_rot -= DEGREES_TO_ROTATION(2);
			}
		} else if (input & IN_RIGHT) {
			input -= IN_RIGHT;

			if (lara.head_y_rot < DEGREES_TO_ROTATION(44)) {
				if (BinocularRange)
					lara.head_y_rot += int16_t(DEGREES_TO_ROTATION(2) * (1792 - NGBinocularLookRange()) / 1536);
				else
					lara.head_y_rot += DEGREES_TO_ROTATION(2);
			}
		}

		if (lara.gun_status != LG_HANDS_BUSY && !lara.left_arm.lock && !lara.right_arm.lock)
			lara.torso_y_rot = lara.head_y_rot;
	}
}

int32_t UseInventoryItems(ITEM_INFO* item) {
	int32_t in_use, goin;
	int16_t flags;

	in_use = GLOBAL_inventoryitemchosen;
	goin = 0;

	if (item->anim_number == LARA_ANIM_BREATH && lara.gun_status == LG_NO_ARMS && in_use != NO_ITEM) {
		if (in_use >= WATERSKIN1_EMPTY && in_use <= WATERSKIN2_5) {
			item->item_flags[2] = LARA_WATER_MESH;

			if (in_use != WATERSKIN1_3 && in_use != WATERSKIN2_5 && (LaraNodeUnderwater[3] || LaraNodeUnderwater[6])) {
				if (in_use >= WATERSKIN1_3)
					lara.big_water_skin = 6;
				else
					lara.small_water_skin = 4;

				item->anim_number = LARA_ANIM_FILLWATERSKIN;
				goin = 1;
			} else if (in_use != WATERSKIN1_EMPTY && in_use != WATERSKIN2_EMPTY) {
				if (in_use > WATERSKIN1_3) {
					item->item_flags[3] = lara.big_water_skin - 1;
					lara.big_water_skin = 1;
				} else {
					item->item_flags[3] = lara.small_water_skin - 1;
					lara.small_water_skin = 1;
				}

				item->anim_number = LARA_ANIM_POURWATERSKIN;
				goin = 1;
			}
		} else if (in_use >= PICKUP_ITEM1 && in_use <= PICKUP_ITEM4) {
			flags = inventry_objects_list[in_use - 138].flags;

			if (flags & 0x8000) {
				item->item_flags[2] = LARA_DIRT_MESH;
				item->anim_number = LARA_ANIM_POURWATERSKIN;
				goin = 1;
			} else if (flags & 0x4000) {
				item->item_flags[2] = LARA_PETROL_MESH;
				item->anim_number = LARA_ANIM_POURWATERSKIN;
				goin = 1;
			}
		} else if (in_use == PUZZLE_ITEM8) {
			if (inventry_objects_list[INV_PUZZLE8_ITEM].flags & 0x2000) {
				if (item->room_number == 25 || item->room_number == 26) {
					remove_inventory_item(PUZZLE_ITEM8);
					item->anim_number = LARA_ANIM_MINEDETECT;
					goin = 1;
				}
			}
		} else if (in_use == CLOCKWORK_BEETLE) {
			item->anim_number = LARA_ANIM_USEBEETLE;
			TriggerClockworkBeetle(1);
			goin = 1;
		}

		if (goin) {
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = AS_CONTROLLED;
			item->goal_anim_state = AS_CONTROLLED;
			lara.gun_status = LG_HANDS_BUSY;
			GLOBAL_inventoryitemchosen = NO_ITEM;
			return 1;
		}
	}

	// TRNG patch 0x53 replaces the exe's `return 0` (0x424E3E), which EVERY path
	// that does not use the item reaches: Lara not in her breath animation
	// (0x424C7F), her hands not free - weapons drawn (0x424C8D) -, no item
	// (0x424C96, where TRNG's handler 0x100d57b6 returns at once), or an item the
	// exe has no use for here. So TRNG runs the GT_USED_INVENTORY_ITEM records and
	// opens a diary item whenever Lara stands with an item chosen; if either
	// happened the item counts as used - the chosen-item global is cleared, so the
	// end-of-frame SayNo does not fire. Until log 1162 this sat inside the
	// breath / hands-free block above, so with weapons drawn Lara said "No". TRNG
	// installs the patch for the whole game, so the gate is the game, not the
	// level's NGLE flag.
	if (in_use != NO_ITEM && ng_script_is_trng && NGProcessUsedInventoryItem(in_use)) {
		GLOBAL_inventoryitemchosen = NO_ITEM;
		return 1;
	}
	// Behind it Plugin_Drones: its controller, its folded drone (log 1318).
	if (in_use != NO_ITEM && NGDronesUseItem(in_use)) {
		GLOBAL_inventoryitemchosen = NO_ITEM;
		return 1;
	}

	return 0;
}

void LaraDeflectEdgeJump(ITEM_INFO* item, COLL_INFO* coll) {
	ShiftItem(item, coll);

	switch (coll->coll_type) {
		case CT_FRONT:
		case CT_TOP_FRONT:

			if (!lara.climb_status || item->speed != 2) {
				if (coll->mid_floor > HALF_BLOCK_SIZE) {
					item->current_anim_state = AS_FASTFALL;
					item->goal_anim_state = AS_FASTFALL;
					item->anim_number = LARA_ANIM_FASTSPLAT;
					item->frame_number = anims[LARA_ANIM_FASTSPLAT].frame_base + 1;
				} else if (coll->mid_floor <= HALF_CLICK_SIZE) {
					item->current_anim_state = AS_LAND;
					item->goal_anim_state = AS_LAND;
					item->anim_number = LARA_ANIM_LAND;
					item->frame_number = anims[LARA_ANIM_LAND].frame_base;
				}

				item->speed /= 4;
				lara.move_angle += 0x8000;

				if (item->fallspeed <= 0)
					item->fallspeed = 1;
			}

			break;

		case CT_LEFT:
			item->pos.y_rot += DEGREES_TO_ROTATION(5);
			break;

		case CT_RIGHT:
			item->pos.y_rot -= DEGREES_TO_ROTATION(5);
			break;

		case CT_TOP:

			if (item->fallspeed <= 0)
				item->fallspeed = 1;

			break;

		case CT_CLAMP:
			item->pos.z_pos -= (100 * phd_cos(coll->facing)) >> W2V_SHIFT;
			item->pos.x_pos -= (100 * phd_sin(coll->facing)) >> W2V_SHIFT;
			item->speed = 0;
			coll->mid_floor = 0;

			if (item->fallspeed < 1)
				item->fallspeed = 16;

			break;
	}
}

void ApplyVelocityToRope(int32_t node, uint16_t angle, uint16_t n) {
	int32_t xvel, zvel;

	// The exe zero-extends the velocity (0x423F50 `and ecx,0FFFFh`); FLEP's "Fix
	// rope glitch" sign-extends it. The manifest key can still force the fix,
	// but no longer defaults to on (log 739).
	if (get_game_mod_global_info()->fix_rope_glitch || NGFlepExePatches()->rope_velocity_signed) {
		xvel = rcossin_tbl[((angle & 0xfff0) >> 3)] * 4 * (int32_t)(int16_t)n >> 2;
		zvel = rcossin_tbl[((angle & 0xfff0) >> 3) + 1] * 4 * (int32_t)(int16_t)n >> 2;
	} else {
		xvel = n * phd_sin(angle) >> 2;
		zvel = n * phd_cos(angle) >> 2;
	}

	SetPendulumVelocity(xvel, 0, zvel);
}

static int32_t IsValidHangPos(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t angle;

	if (LaraFloorFront(item, lara.move_angle, 100) >= 200) {
		angle = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

		switch (angle) {
			case NORTH:
				item->pos.z_pos += 4;
				break;

			case EAST:
				item->pos.x_pos += 4;
				break;

			case SOUTH:
				item->pos.z_pos -= 4;
				break;

			case WEST:
				item->pos.x_pos -= 4;
				break;
		}

		coll->bad_pos = -NO_HEIGHT;
		coll->bad_neg = -HALF_BLOCK_SIZE;
		coll->bad_ceiling = 0;
		lara.move_angle = item->pos.y_rot;
		GetLaraCollisionInfo(item, coll);

		if (coll->mid_ceiling < 0 && coll->coll_type == CT_FRONT && !coll->hit_static && abs(coll->front_floor - coll->right_floor2) < 60)
			return 1;
	}

	return 0;
}

int32_t LaraTestHangOnClimbWall(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t* bounds;
	int32_t shift, result;
	int16_t angle, l, r;

	if (!lara.climb_status || item->fallspeed < 0)
		return 0;

	angle = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

	switch (angle) {
		case NORTH:
		case SOUTH:
			item->pos.z_pos += coll->shift.z;
			break;

		case EAST:
		case WEST:
			item->pos.x_pos += coll->shift.x;
			break;
	}

	bounds = GetBoundsAccurate(item);

	if (lara.move_angle != item->pos.y_rot) {
		r = LaraCeilingFront(item, item->pos.y_rot, 0, 0);
		l = LaraCeilingFront(item, lara.move_angle, HALF_CLICK_SIZE, 0);

		if (abs(r - l) > 60)
			return 0;
	}

	if (!LaraTestClimbPos(item, coll->radius, coll->radius, bounds[2], bounds[3] - bounds[2], &shift) ||
	        !LaraTestClimbPos(item, coll->radius, -coll->radius, bounds[2], bounds[3] - bounds[2], &shift))
		return 0;

	result = LaraTestClimbPos(item, coll->radius, 0, bounds[2], bounds[3] - bounds[2], &shift);

	if (!result)
		return 0;

	if (result != 1)
		item->pos.y_pos += shift;

	return 1;
}

int32_t LaraHangRightCornerTest(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t oldx, oldz, front, x, z, flag;
	int16_t oldy, angle;

	if (item->anim_number != LARA_ANIM_GRABLEDGE || coll->hit_static)
		return 0;

	oldx = item->pos.x_pos;
	oldy = item->pos.y_rot;
	oldz = item->pos.z_pos;
	front = coll->front_floor;
	angle = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

	switch (angle) {
		case NORTH:
		case SOUTH:
			x = oldx ^ ((uint16_t)oldx ^ (uint16_t)oldz) & (BLOCK_SIZE - 1);
			z = oldz ^ ((uint16_t)oldx ^ (uint16_t)oldz) & (BLOCK_SIZE - 1);
			break;

		default:
			x = (oldx & ~(BLOCK_SIZE - 1)) - (oldz & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
			z = (oldz & ~(BLOCK_SIZE - 1)) - (oldx & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
			break;
	}

	item->pos.x_pos = x;
	item->pos.z_pos = z;
	item->pos.y_rot += 0x4000;
	lara.CornerX = (void*)(size_t(x) & 0xffffffff);
	lara.CornerZ = (void*)(size_t(z) & 0xffffffff);
	flag = -IsValidHangPos(item, coll);

	if (flag) {
		if (lara.climb_status) {
			if (!(GetClimbTrigger(x, item->pos.y_pos, z, item->room_number) & LeftClimbTab[angle]))
				flag = 0;
		} else if (abs(front - coll->front_floor) > 60)
			flag = 0;
	}

	if (!flag) {
		item->pos.x_pos = oldx;
		item->pos.y_rot = oldy;
		item->pos.z_pos = oldz;
		lara.move_angle = oldy;

		if (LaraFloorFront(item, item->pos.y_rot + 0x4000, 116) < 0)
			return 0;

		switch (angle) {
			case NORTH:
				x = ((item->pos.x_pos + BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.z_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				z = ((item->pos.z_pos + BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.x_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				break;

			case SOUTH:
				x = ((item->pos.x_pos - BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.z_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				z = ((item->pos.z_pos - BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.x_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				break;

			case WEST:
				x = (item->pos.x_pos ^ ((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1)) - BLOCK_SIZE;
				z = ((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1) ^ (item->pos.z_pos + BLOCK_SIZE);
				break;

			default:
				x = (((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1)) ^ (item->pos.x_pos + BLOCK_SIZE);
				z = (item->pos.z_pos ^ (((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1))) - BLOCK_SIZE;
				break;
		}

		item->pos.x_pos = x;
		item->pos.z_pos = z;
		item->pos.y_rot -= 0x4000;
		lara.CornerX = (void*)(size_t(x) & 0xffffffff);
		lara.CornerZ = (void*)(size_t(z) & 0xffffffff);
		flag = IsValidHangPos(item, coll);

		if (flag) {
			item->pos.x_pos = oldx;
			item->pos.y_rot = oldy;
			item->pos.z_pos = oldz;
			lara.move_angle = oldy;

			if (lara.climb_status) {
				if (!(GetClimbTrigger(x, item->pos.y_pos, z, item->room_number) & RightClimbTab[angle])) {
					front = LaraFloorFront(item, item->pos.y_rot, 116);

					if (abs(coll->front_floor - front) > 60 || front < -(HALF_BLOCK_SIZE + CLICK_SIZE))
						flag = 0;
				}
			} else {
				if (abs(front - coll->front_floor) <= 60) {
					switch (angle) {
						case NORTH:

							if ((oldx & (BLOCK_SIZE - 1)) < HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case EAST:

							if ((oldz & (BLOCK_SIZE - 1)) > HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case SOUTH:

							if ((oldx & (BLOCK_SIZE - 1)) > HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case WEST:

							if ((oldz & (BLOCK_SIZE - 1)) < HALF_BLOCK_SIZE)
								flag = 0;

							break;
					}
				} else
					flag = 0;
			}

			return flag;
		}
	}

	item->pos.x_pos = oldx;
	item->pos.y_rot = oldy;
	item->pos.z_pos = oldz;
	lara.move_angle = oldy;
	return flag;
}

int32_t LaraHangLeftCornerTest(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t oldx, oldz, front, x, z, flag;
	int16_t oldy, angle;

	if (item->anim_number != LARA_ANIM_GRABLEDGE || coll->hit_static)
		return 0;

	oldx = item->pos.x_pos;
	oldy = item->pos.y_rot;
	oldz = item->pos.z_pos;
	front = coll->front_floor;
	angle = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

	switch (angle) {
		case NORTH:
		case SOUTH:
			x = (oldx & ~(BLOCK_SIZE - 1)) - (oldz & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
			z = (oldz & ~(BLOCK_SIZE - 1)) - (oldx & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
			break;

		default:
			x = oldx ^ ((uint16_t)oldx ^ (uint16_t)oldz) & (BLOCK_SIZE - 1);
			z = oldz ^ ((uint16_t)oldx ^ (uint16_t)oldz) & (BLOCK_SIZE - 1);
			break;
	}

	item->pos.x_pos = x;
	item->pos.z_pos = z;
	item->pos.y_rot -= 0x4000;
	lara.CornerX = (void*)(size_t(x) & 0xffffffff);
	lara.CornerZ = (void*)(size_t(z) & 0xffffffff);
	flag = -IsValidHangPos(item, coll);

	if (flag) {
		if (lara.climb_status) {
			if (!(GetClimbTrigger(x, item->pos.y_pos, z, item->room_number) & RightClimbTab[angle]))
				flag = 0;
		} else if (abs(front - coll->front_floor) > 60)
			flag = 0;
	}

	if (!flag) {
		item->pos.x_pos = oldx;
		item->pos.y_rot = oldy;
		item->pos.z_pos = oldz;
		lara.move_angle = oldy;

		if (LaraFloorFront(item, item->pos.y_rot - 0x4000, 116) < 0)
			return 0;

		switch (angle) {
			case NORTH:
				x = (item->pos.x_pos ^ ((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1)) - BLOCK_SIZE;
				z = ((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1) ^ (item->pos.z_pos + BLOCK_SIZE);
				break;

			case SOUTH:
				x = (((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1)) ^ (item->pos.x_pos + BLOCK_SIZE);
				z = (((uint16_t)item->pos.x_pos ^ (uint16_t)item->pos.z_pos) & (BLOCK_SIZE - 1)) ^ (item->pos.z_pos - BLOCK_SIZE);
				break;

			case WEST:
				x = (item->pos.x_pos & ~(BLOCK_SIZE - 1)) - (item->pos.z_pos & (BLOCK_SIZE - 1));
				z = (item->pos.z_pos & ~(BLOCK_SIZE - 1)) - (item->pos.x_pos & (BLOCK_SIZE - 1));
				break;

			default:
				x = ((item->pos.x_pos + BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.z_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				z = ((item->pos.z_pos + BLOCK_SIZE) & ~(BLOCK_SIZE - 1)) - (item->pos.x_pos & (BLOCK_SIZE - 1)) + BLOCK_SIZE;
				break;
		}

		item->pos.x_pos = x;
		item->pos.z_pos = z;
		item->pos.y_rot += 0x4000;
		lara.CornerX = (void*)(size_t(x) & 0xffffffff);
		lara.CornerZ = (void*)(size_t(z) & 0xffffffff);
		flag = IsValidHangPos(item, coll);

		if (flag) {
			item->pos.x_pos = oldx;
			item->pos.y_rot = oldy;
			item->pos.z_pos = oldz;
			lara.move_angle = oldy;

			if (lara.climb_status) {
				if (!(GetClimbTrigger(x, item->pos.y_pos, z, item->room_number) & LeftClimbTab[angle])) {
					front = LaraFloorFront(item, item->pos.y_rot, 116);

					if (abs(coll->front_floor - front) > 60 || front < -(HALF_BLOCK_SIZE + CLICK_SIZE))
						flag = 0;
				}
			} else {
				if (abs(front - coll->front_floor) <= 60) {
					switch (angle) {
						case NORTH:

							if ((oldx & (BLOCK_SIZE - 1)) > HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case EAST:

							if ((oldz & (BLOCK_SIZE - 1)) < HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case SOUTH:

							if ((oldx & (BLOCK_SIZE - 1)) < HALF_BLOCK_SIZE)
								flag = 0;

							break;

						case WEST:

							if ((oldz & (BLOCK_SIZE - 1)) > HALF_BLOCK_SIZE)
								flag = 0;

							break;
					}
				} else
					flag = 0;
			}

			return flag;
		}
	}

	item->pos.x_pos = oldx;
	item->pos.y_rot = oldy;
	item->pos.z_pos = oldz;
	lara.move_angle = oldy;
	return flag;
}

void LaraSlideEdgeJump(ITEM_INFO* item, COLL_INFO* coll) {
	ShiftItem(item, coll);

	switch (coll->coll_type) {
		case CT_LEFT:
			item->pos.y_rot += DEGREES_TO_ROTATION(5);
			break;

		case CT_RIGHT:
			item->pos.y_rot -= DEGREES_TO_ROTATION(5);
			break;

		case CT_TOP:
		case CT_TOP_FRONT:

			if (item->fallspeed <= 0)
				item->fallspeed = 1;

			break;

		case CT_CLAMP:
			item->pos.z_pos -= (100 * phd_cos(coll->facing)) >> W2V_SHIFT;
			item->pos.x_pos -= (100 * phd_sin(coll->facing)) >> W2V_SHIFT;
			item->speed = 0;
			coll->mid_floor = 0;

			if (item->fallspeed <= 0)
				item->fallspeed = 16;

			break;
	}
}

void JumpOffRope(ITEM_INFO* item) {
	if (lara.RopePtr != -1) {
		if (item->pos.x_rot >= 0) {
			item->fallspeed = -112;
			item->speed = item->pos.x_rot / HALF_CLICK_SIZE;
		} else {
			item->speed = 0;
			item->fallspeed = -20;
		}

		item->pos.x_rot = 0;
		item->gravity_status = 1;
		lara.gun_status = LG_NO_ARMS;

		if (item->frame_number - anims[LARA_ANIM_SWINGFWD].frame_base <= 21)
			item->anim_number = 386;
		else if (item->frame_number - anims[LARA_ANIM_SWINGFWD].frame_base <= 42)
			item->anim_number = 407;
		else
			item->anim_number = 406;

		item->frame_number = anims[item->anim_number].frame_base;
		item->current_anim_state = AS_REACH;
		item->goal_anim_state = AS_REACH;
		lara.RopePtr = -1;
	}
}

void UpdateRopeSwing(ITEM_INFO* item) {
	int32_t temp;
	static uint8_t LegsSwinging;

	if (lara.RopeMaxXForward > 9000)
		lara.RopeMaxXForward = 9000;

	if (lara.RopeMaxXBackward > 9000)
		lara.RopeMaxXBackward = 9000;

	if (lara.RopeDirection) {
		if (item->pos.x_rot > 0 && item->pos.x_rot - lara.RopeLastX < -100) {
			lara.RopeArcFront = lara.RopeLastX;
			lara.RopeDirection = 0;
			lara.RopeMaxXBackward = 0;
			temp = (15 * lara.RopeMaxXForward / 18000 + anims[LARA_ANIM_SWINGFWD].frame_base + 47) << 8;

			if (temp > lara.RopeDFrame) {
				lara.RopeDFrame = temp;
				LegsSwinging = 1;
			} else
				LegsSwinging = 0;

			SoundEffect(lara.RopePtr >= 0 ? trep_extras.rope_sound[lara.RopePtr & 15] : SFX_LARA_ROPE_CREAK, &item->pos, 0);
		} else if (lara.RopeLastX < 0 && lara.RopeFrame == lara.RopeDFrame) {
			LegsSwinging = 0;
			lara.RopeDFrame = (15 * lara.RopeMaxXBackward / 18000 + anims[LARA_ANIM_SWINGFWD].frame_base + 47) << 8;
			lara.RopeFrameRate = 15 * lara.RopeMaxXBackward / 9000 + 1;
		} else if (lara.RopeFrameRate < HALF_BLOCK_SIZE)
			lara.RopeFrameRate += (LegsSwinging ? 31 : 7) * lara.RopeMaxXBackward / 9000 + 1;
	} else if (item->pos.x_rot < 0 && item->pos.x_rot - lara.RopeLastX > 100) {
		lara.RopeArcBack = lara.RopeLastX;
		lara.RopeDirection = 1;
		lara.RopeMaxXForward = 0;
		temp = (anims[LARA_ANIM_SWINGFWD].frame_base - 15 * lara.RopeMaxXBackward / 18000 + 17) << 8;

		if (temp < lara.RopeDFrame) {
			lara.RopeDFrame = temp;
			LegsSwinging = 1;
		} else
			LegsSwinging = 0;

		SoundEffect(lara.RopePtr >= 0 ? trep_extras.rope_sound[lara.RopePtr & 15] : SFX_LARA_ROPE_CREAK, &item->pos, 0);
	} else if (lara.RopeLastX > 0 && lara.RopeFrame == lara.RopeDFrame) {
		LegsSwinging = 0;
		lara.RopeDFrame = (anims[LARA_ANIM_SWINGFWD].frame_base - 15 * lara.RopeMaxXForward / 18000 + 17) << 8;
		lara.RopeFrameRate = 15 * lara.RopeMaxXForward / 9000 + 1;
	} else if (lara.RopeFrameRate < HALF_BLOCK_SIZE)
		lara.RopeFrameRate += (LegsSwinging ? 31 : 7) * lara.RopeMaxXForward / 9000 + 1;

	lara.RopeLastX = item->pos.x_rot;

	if (lara.RopeDirection) {
		if (item->pos.x_rot > lara.RopeMaxXForward)
			lara.RopeMaxXForward = item->pos.x_rot;
	} else if (item->pos.x_rot < -lara.RopeMaxXBackward)
		lara.RopeMaxXBackward = abs(item->pos.x_rot);
}

void FallFromRope(ITEM_INFO* item) {
	int32_t l;

	l = abs(CurrentPendulum.Velocity.x >> 16) + abs(CurrentPendulum.Velocity.z >> 16);
	item->speed = int16_t(l >> 1);
	item->pos.x_rot = 0;
	item->pos.y_pos += 320;
	item->anim_number = LARA_ANIM_FALLDOWN;
	item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
	item->current_anim_state = AS_FORWARDJUMP;
	item->goal_anim_state = AS_FORWARDJUMP;
	item->fallspeed = 0;
	item->gravity_status = 1;
	lara.gun_status = LG_NO_ARMS;
	lara.RopePtr = -1;
}

int16_t GetDirOctant(int32_t rot) {
	rot = abs(rot);
	return rot >= 0x2000 && rot <= 0x6000;
}

int16_t TestMonkeyLeft(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t oct;

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = NO_HEIGHT;
	coll->bad_ceiling = 0;
	lara.move_angle = item->pos.y_rot - 0x4000;
	coll->facing = lara.move_angle;
	coll->radius = 100;
	coll->slopes_are_walls = 0;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 600);

	if (abs(coll->mid_ceiling - coll->front_ceiling) > 50)
		return 0;

	if (coll->coll_type != CT_NONE) {
		oct = GetDirOctant(item->pos.y_rot);

		if (!oct && (coll->coll_type == CT_FRONT || coll->coll_type == CT_LEFT))
			return 0;

		if (oct == 1 && (coll->coll_type == CT_RIGHT || coll->coll_type == CT_LEFT))
			return 0;
	}

	return 1;
}

int16_t TestMonkeyRight(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t oct;

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -384;
	coll->bad_ceiling = 0;
	lara.move_angle = item->pos.y_rot + 0x4000;
	coll->facing = lara.move_angle;
	coll->radius = 100;
	coll->slopes_are_walls = 0;
	GetCollisionInfo(coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 600);

	if (abs(coll->mid_ceiling - coll->front_ceiling) > 50)
		return 0;

	if (coll->coll_type != CT_NONE) {
		oct = GetDirOctant(item->pos.y_rot);

		if (!oct && coll->coll_type == CT_FRONT)
			return 0;

		if (oct == 1 && (coll->coll_type == CT_FRONT || coll->coll_type == CT_RIGHT || coll->coll_type == CT_LEFT))
			return 0;
	}

	return 1;
}

int32_t LaraTestEdgeCatch(ITEM_INFO* item, COLL_INFO* coll, int32_t* edge) {
	int16_t* bounds;
	int32_t hdif;

	bounds = GetBoundsAccurate(item);
	hdif = coll->front_floor - bounds[2];

	if ((hdif >= 0 || item->fallspeed + hdif >= 0) && (hdif <= 0 || item->fallspeed + hdif <= 0)) {
		if (abs(coll->left_floor2 - coll->right_floor2) >= 60)
			return 0;

		return 1;
	}

	hdif = item->pos.y_pos + bounds[2];

	if (hdif >> 8 == (hdif + item->fallspeed) >> 8)
		return 0;

	if (item->fallspeed > 0)
		*edge = (hdif + item->fallspeed) & ~(CLICK_SIZE - 1);
	else
		*edge = hdif & ~(CLICK_SIZE - 1);

	return -1;
}

int32_t TestHangSwingIn(ITEM_INFO* item, int16_t angle) {
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c;
	int16_t room_number;

	x = item->pos.x_pos;
	y = item->pos.y_pos;
	z = item->pos.z_pos;
	room_number = item->room_number;

	switch (angle) {
		case 0:
			z += CLICK_SIZE;
			break;

		case 0x4000:
			x += CLICK_SIZE;
			break;

		case -0x4000:
			x -= CLICK_SIZE;
			break;

		case -0x8000:
			z -= CLICK_SIZE;
			break;
	}

	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);
	c = GetCeiling(floor, x, y, z);
	return h != NO_HEIGHT && h - y > 0 && c - y < -400 && y - c - 819 > -72;
}

int32_t LaraDeflectEdge(ITEM_INFO* item, COLL_INFO* coll) {
	if (coll->coll_type == CT_FRONT || coll->coll_type == CT_TOP_FRONT) {
		ShiftItem(item, coll);
		item->goal_anim_state = AS_STOP;
		item->speed = 0;
		item->gravity_status = 0;
		return 1;
	} else if (coll->coll_type == CT_LEFT) {
		ShiftItem(item, coll);
		item->pos.y_rot += DEGREES_TO_ROTATION(5);
		return 0;
	} else if (coll->coll_type == CT_RIGHT) {
		ShiftItem(item, coll);
		item->pos.y_rot -= DEGREES_TO_ROTATION(5);
	}

	return 0;
}

int32_t TestLaraVault(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t hdif, slope;
	int16_t angle;

	if (!(input & IN_ACTION) || lara.gun_status != LG_NO_ARMS || coll->coll_type != CT_FRONT)
		return 0;

	angle = item->pos.y_rot;

	if (angle >= -DEGREES_TO_ROTATION(30) && angle <= DEGREES_TO_ROTATION(30))
		angle = 0;
	else if (angle >= 10924 && angle <= 21844)
		angle = 0x4000;
	else if (angle >= 27307 || angle <= -27307)
		angle = -0x8000;
	else if (angle >= -21844 && angle <= -10924)
		angle = -0x4000;

	if (angle & 0x3FFF)
		return 0;

	hdif = coll->front_floor;
	slope = abs(coll->left_floor2 - coll->right_floor2) >= 60;

	if (hdif >= -(HALF_BLOCK_SIZE + HALF_CLICK_SIZE) && hdif <= -(CLICK_SIZE + HALF_CLICK_SIZE)) {
		if (!slope && hdif - coll->front_ceiling >= 0 && coll->left_floor2 - coll->left_ceiling2 >= 0 && coll->right_floor2 - coll->right_ceiling2 >= 0 && !(T4PlusIsRoomSwamp(&room[item->room_number]) && lara.water_surface_dist < -(HALF_BLOCK_SIZE + CLICK_SIZE))) {
			item->anim_number = LARA_ANIM_VAULT2;
			item->frame_number = anims[LARA_ANIM_VAULT2].frame_base;
			item->current_anim_state = AS_NULL;
			item->goal_anim_state = AS_STOP;
			item->pos.y_pos += hdif + HALF_BLOCK_SIZE;
			lara.gun_status = LG_HANDS_BUSY;
		} else
			return 0;
	} else if (hdif >= -((CLICK_SIZE * 3) + HALF_CLICK_SIZE) && hdif <= -(HALF_BLOCK_SIZE + HALF_CLICK_SIZE)) {
		// TRNG's patch 0x18: no three-click vault at a side flipeffect 330
		// marked as non-hangable (log 836).
		if (NGLaraFacesNonHangableSide())
			return 0;

		if (!slope && hdif - coll->front_ceiling >= 0 && coll->left_floor2 - coll->left_ceiling2 >= 0 && coll->right_floor2 - coll->right_ceiling2 >= 0 && !(T4PlusIsRoomSwamp(&room[item->room_number]) && lara.water_surface_dist < -(HALF_BLOCK_SIZE + CLICK_SIZE))) {
			item->anim_number = LARA_ANIM_VAULT3;
			item->frame_number = anims[LARA_ANIM_VAULT3].frame_base;
			item->current_anim_state = AS_NULL;
			item->goal_anim_state = AS_STOP;
			item->pos.y_pos += hdif + (HALF_BLOCK_SIZE + CLICK_SIZE);
			lara.gun_status = LG_HANDS_BUSY;
		} else
			return 0;
	} else if (!slope && hdif >= -1920 && hdif <= -((CLICK_SIZE * 3) + HALF_CLICK_SIZE)) {
		// TRNG's patch 0x19 refuses the jump up in ANY swamp room - its own
		// comment at exe 0x422436: "without the test on the height from the
		// water" (the two vaults, patches 0x17 / 0x18, do have the depth test).
		// The depth test here was upstream's (log 835).
		if (T4PlusIsRoomSwamp(&room[item->room_number]) &&
		        (ng_script_is_trng || lara.water_surface_dist < -(HALF_BLOCK_SIZE + CLICK_SIZE))) {
			return 0;
		}

		item->anim_number = LARA_ANIM_STOP;
		item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		item->current_anim_state = AS_STOP;
		item->goal_anim_state = AS_UPJUMP;
		lara.calc_fallspeed = int16_t(-3 - phd_sqrt(-9600 - 12 * hdif));
		AnimateLara(item);
	} else {
		if (!lara.climb_status)
			return 0;

		// FLEP "Remove jump to ladder" (0x422494, log 742) skips this branch.
		if (!NGFlepExePatches()->no_ladder_upjump
			&& hdif <= -(BLOCK_SIZE + HALF_BLOCK_SIZE + CLICK_SIZE + HALF_CLICK_SIZE)
			&& lara.water_status != LW_WADE
			&& coll->left_floor2 <= -(BLOCK_SIZE + HALF_BLOCK_SIZE + CLICK_SIZE + HALF_CLICK_SIZE)
			&& coll->right_floor2 <= -(BLOCK_SIZE * 2)
			&& coll->mid_ceiling <= (-(BLOCK_SIZE * 2) + HALF_CLICK_SIZE + LARA_STANDARD_HEIGHT)) {
			item->anim_number = LARA_ANIM_STOP;
			item->frame_number = anims[LARA_ANIM_STOP].frame_base;
			item->goal_anim_state = AS_UPJUMP;
			item->current_anim_state = AS_STOP;
			lara.calc_fallspeed = -116;
			AnimateLara(item);
		} else if ((hdif < -BLOCK_SIZE || coll->front_ceiling >= LARA_STANDARD_HEIGHT - CLICK_SIZE)
			&& coll->mid_ceiling <= (-CLICK_SIZE * 5 + LARA_STANDARD_HEIGHT)) {
			ShiftItem(item, coll);

			if (LaraTestClimbStance(item, coll)) {
				item->anim_number = LARA_ANIM_STOP;
				item->frame_number = anims[LARA_ANIM_STOP].frame_base;
				item->current_anim_state = AS_STOP;
				item->goal_anim_state = AS_CLIMBSTNC;
				AnimateLara(item);
				item->pos.y_rot = angle;
				lara.gun_status = LG_HANDS_BUSY;
				return 1;
			}

			return 0;
		} else
			return 0;
	}

	item->pos.y_rot = angle;
	ShiftItem(item, coll);
	angle = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

	switch (angle) {
		case NORTH:
			item->pos.z_pos = (item->pos.z_pos | 0x3FF) - 100;
			break;

		case EAST:
			item->pos.x_pos = (item->pos.x_pos | 0x3FF) - 100;
			break;

		case SOUTH:
			item->pos.z_pos = (item->pos.z_pos & ~0x3FF) + 100;
			break;

		case WEST:
			item->pos.x_pos = (item->pos.x_pos & ~0x3FF) + 100;
			break;
	}

	return 1;
}

int32_t LaraTestClimbStance(ITEM_INFO* item, COLL_INFO* coll) {
	int32_t shift_r, shift_l;

	if (LaraTestClimbPos(item, coll->radius, coll->radius + 120, -700, HALF_BLOCK_SIZE, &shift_r) != 1)
		return 0;

	if (LaraTestClimbPos(item, coll->radius, -120 - coll->radius, -700, HALF_BLOCK_SIZE, &shift_l) != 1)
		return 0;

	if (shift_r) {
		if (shift_l) {
			if (shift_r < 0 != shift_l < 0)
				return 0;

			if (shift_r < 0 && shift_l < shift_r)
				shift_r = shift_l;
			else if (shift_r > 0 && shift_l > shift_r)
				shift_r = shift_l;
		}

		item->pos.y_pos += shift_r;
	} else if (shift_l)
		item->pos.y_pos += shift_l;

	return 1;
}

int32_t TestWall(ITEM_INFO* item, int32_t front, int32_t right, int32_t down) {
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c;
	int16_t angle, room_num;

	room_num = item->room_number;
	x = item->pos.x_pos;
	y = down + item->pos.y_pos;
	z = item->pos.z_pos;
	angle = (uint16_t)(item->pos.y_rot + 0x2000) / 0x4000;

	switch (angle) {
		case NORTH:
			x -= right;
			break;

		case EAST:
			z -= right;
			break;

		case SOUTH:
			x += right;
			break;

		case WEST:
			z += right;
			break;
	}

	GetFloor(x, y, z, &room_num);

	switch (angle) {
		case NORTH:
			z += front;
			break;

		case EAST:
			x += front;
			break;

		case SOUTH:
			z -= front;
			break;

		case WEST:
			x -= front;
			break;
	}

	floor = GetFloor(x, y, z, &room_num);
	h = GetHeight(floor, x, y, z);
	c = GetCeiling(floor, x, y, z);

	if (h == NO_HEIGHT)
		return 1;

	if (h - y <= 0 || c - y >= 0)
		return 2;

	return 0;
}

void LaraCollideStop(ITEM_INFO* item, COLL_INFO* coll) {
	switch (coll->old_anim_state) {
		case AS_STOP:
		case AS_TURN_R:
		case AS_TURN_L:
		case AS_FASTTURN:
			item->current_anim_state = coll->old_anim_state;
			item->anim_number = coll->old_anim_number;
			item->frame_number = coll->old_frame_number;

			if (input & IN_LEFT)
				item->goal_anim_state = AS_TURN_L;
			else if (input & IN_RIGHT)
				item->goal_anim_state = AS_TURN_R;
			else
				item->goal_anim_state = AS_STOP;

			AnimateLara(item);
			break;

		default:
			item->anim_number = LARA_ANIM_STOP;

			// TRNG numeric patch 0x125 (exe 0x42286E, DLL 1.3.0.7 stub
			// 0x100d9ee0, the same in 1.2.2.6 and 1.2.2.7): a stopped walk, walk
			// back or side-step also puts Lara in the STANDING state at once.
			// The stock code leaves the old state (WALK, BACK, STEPRIGHT /
			// LEFT) on the stop animation until an animation change replaces
			// it, and until then that state's control routine, not
			// lara_as_stop, reads the input. A stopped WALK first arms the
			// "dummy false" forward block (log 950). TRNG's goal
			// is 0 (AS_WALK); lara_as_stop sets its own goal next frame before
			// anything reads it.
			if (ng_script_is_trng) {
				switch (coll->old_anim_state) {
					case AS_WALK:
						NGArmDummyForwardBlock("LaraCollideStop (patch 0x125)");
						[[fallthrough]];

					case AS_BACK:
					case AS_STEPRIGHT:
					case AS_STEPLEFT:
						item->current_anim_state = AS_STOP;
						item->goal_anim_state = AS_WALK;
						break;
				}
			}

			item->frame_number = anims[LARA_ANIM_STOP].frame_base;
			break;
	}
}

void SnapLaraToEdgeOfBlock(ITEM_INFO* item, COLL_INFO* coll, int16_t angle) {
	if (item->current_anim_state == AS_HANGRIGHT) {
		switch (angle) {
			case NORTH:
				item->pos.x_pos = coll->old.x & ~0x3FF | 0x390;
				break;

			case EAST:
				item->pos.z_pos = coll->old.z & ~0x3FF | 0x70;
				break;

			case SOUTH:
				item->pos.x_pos = coll->old.x & ~0x3FF | 0x70;
				break;

			default:
				item->pos.z_pos = coll->old.z & ~0x3FF | 0x390;
				break;
		}
	} else if (item->current_anim_state == AS_HANGLEFT) {
		switch (angle) {
			case NORTH:
				item->pos.x_pos = coll->old.x & ~0x3FF | 0x70;
				break;

			case EAST:
				item->pos.z_pos = coll->old.z & ~0x3FF | 0x390;
				break;

			case SOUTH:
				item->pos.x_pos = coll->old.x & ~0x3FF | 0x390;
				break;

			default:
				item->pos.z_pos = coll->old.z & ~0x3FF | 0x70;
				break;
		}
	}
}

bool LaraHangTest(ITEM_INFO* item, COLL_INFO* coll) {
	int16_t* bounds;
	int32_t x, z, oldfloor, hdif, flag;
	int16_t angle, move, wall, ceiling, dir;

	move = 0;
	flag = 0;
	angle = lara.move_angle;

	if (angle == int16_t(item->pos.y_rot - 0x4000))
		move = -100;
	else if (angle == int16_t(item->pos.y_rot + 0x4000))
		move = 100;

	wall = LaraFloorFront(item, angle, 100);

	if (wall < 200)
		flag = 1;

	ceiling = LaraCeilingFront(item, angle, 100, 0);
	dir = uint16_t(item->pos.y_rot + 0x2000) / 0x4000;

	switch (dir) {
		case NORTH:
			item->pos.z_pos += 4;
			break;

		case EAST:
			item->pos.x_pos += 4;
			break;

		case SOUTH:
			item->pos.z_pos -= 4;
			break;

		case WEST:
			item->pos.x_pos -= 4;
			break;
	}

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -384;
	coll->bad_ceiling = 0;
	lara.move_angle = item->pos.y_rot;
	GetLaraCollisionInfo(item, coll);

	if (lara.climb_status) {
		if (input & IN_ACTION && item->hit_points > 0) {
			lara.move_angle = angle;

			if (!LaraTestHangOnClimbWall(item, coll)) {
				if (item->anim_number != LARA_ANIM_GRABRIGHT && item->anim_number != LARA_ANIM_GRABLEFT) {
					SnapLaraToEdgeOfBlock(item, coll, dir);
					item->pos.y_pos = coll->old.y;
					item->anim_number = LARA_ANIM_GRABLEDGE;
					item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base + 21;
					item->current_anim_state = AS_HANG;
					item->goal_anim_state = AS_HANG;
				}

				return true;
			}

			if (item->anim_number == LARA_ANIM_GRABLEDGE && item->frame_number == anims[LARA_ANIM_GRABLEDGE].frame_base + 21 && LaraTestClimbStance(item, coll))
				item->goal_anim_state = AS_CLIMBSTNC;
		} else {
			item->anim_number = LARA_ANIM_FALLDOWN;
			item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
			item->current_anim_state = AS_FORWARDJUMP;
			item->goal_anim_state = AS_FORWARDJUMP;
			item->pos.y_pos += CLICK_SIZE;
			item->gravity_status = 1;
			item->speed = 2;
			item->fallspeed = 1;
			lara.gun_status = LG_NO_ARMS;
		}
	} else if (input & IN_ACTION && item->hit_points > 0 && coll->front_floor <= 0) {
		if (flag && wall > 0 && (move > 0 && coll->left_floor > coll->right_floor || move < 0 && coll->left_floor < coll->right_floor))
			flag = 0;

		bounds = GetBoundsAccurate(item);
		oldfloor = coll->front_floor;
		hdif = coll->front_floor - bounds[2];
		wall = 0;
		x = item->pos.x_pos;
		z = item->pos.z_pos;

		switch (dir) {
			case NORTH:
				x += move;
				break;

			case EAST:
				z -= move;
				break;

			case SOUTH:
				x -= move;
				break;

			case WEST:
				z += move;
				break;
		}

		lara.move_angle = angle;

		if (CLICK_SIZE << dir & GetClimbTrigger(x, item->pos.y_pos, z, item->room_number)) {
			if (!LaraTestHangOnClimbWall(item, coll))
				hdif = 0;
		} else if (abs(coll->left_floor2 - coll->right_floor2) >= 60 && (move < 0 && coll->left_floor2 != coll->front_floor || move > 0 && coll->right_floor2 != coll->front_floor))
			wall = 1;

		coll->front_floor = oldfloor;

		if (!wall && coll->mid_ceiling < 0 && coll->coll_type == CT_FRONT && !flag && !coll->hit_static && ceiling <= -950 && hdif >= -60 && hdif <= 60) {
			switch (dir) {
				case NORTH:
				case SOUTH:
					item->pos.z_pos += coll->shift.z;
					break;

				case EAST:
				case WEST:
					item->pos.x_pos += coll->shift.x;
					break;
			}

			item->pos.y_pos += hdif;
		} else {
			item->pos.x_pos = coll->old.x;
			item->pos.y_pos = coll->old.y;
			item->pos.z_pos = coll->old.z;

			if (item->current_anim_state == AS_HANGLEFT || item->current_anim_state == AS_HANGRIGHT) {
				// TRNG's patch 0x63 (0x4232F6)
				if (get_game_mod_level_lara_info(gfCurrentLevel)->disable_forcing_anim_96)
					return false;

				item->anim_number = LARA_ANIM_GRABLEDGE;
				item->frame_number = anims[LARA_ANIM_GRABLEDGE].frame_base + 21;
				item->current_anim_state = AS_HANG;
				item->goal_anim_state = AS_HANG;
			}

			return true;
		}
	} else {
		item->current_anim_state = AS_UPJUMP;
		item->goal_anim_state = AS_UPJUMP;
		item->anim_number = LARA_ANIM_STOPHANG;
		item->frame_number = anims[LARA_ANIM_STOPHANG].frame_base + 9;
		bounds = GetBoundsAccurate(item);
		item->pos.x_pos += coll->shift.x;
		item->pos.y_pos += bounds[3];
		item->pos.z_pos += coll->shift.z;
		item->gravity_status = 1;
		item->speed = 2;
		item->fallspeed = 1;
		lara.gun_status = LG_NO_ARMS;
	}

	return false;
}

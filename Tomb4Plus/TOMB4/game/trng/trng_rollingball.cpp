#include "../../tomb4/pch.h"
#include "trng_rollingball.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_action.h"
#include "../control.h"
#include "../objects.h"
#include "../items.h"
#include "../effects.h"
#include "../collide.h"
#include "../sphere.h"
#include "../draw.h"
#include "../sound.h"
#include "../lara.h"
#include "../../specific/function_stubs.h"
#include "../../specific/file.h"

// ---------------------------------------------------------------------------
// Plugin_Rollingball — TR1-style rolling boulder on CLASSIC_ROLLINGBALL (506).
//
// Faithful reimplementation of Plugin_Rollingball.dll (PDB path names it as
// part of "trle tr1reimagined"; Kitten Adventure and TRBiohazard reuse it).
// Its CB_INIT_OBJECTS (0x10001f90, a jump to 0x10001f10) installs, on its slot (default 0x1fa = 506,
// hard-coded in the DLL's static init), when the slot is present:
//     initialise = 0x100017c0
//     control    = 0x10001a70
//     collision  = 0x10001860
//     obj flags  = save_position | save_hitpoints | save_flags | save_anim |
//                  water_creature | using_drawanimating_item        (0x378)
// The flag word is ASSIGNED (`mov [slot+0x32], cx`, the SDK's enumFSLOT values ORed together), so it
// also drops `loaded`, which the exe's SaveLevelData never asks; the port keeps `loaded`, as for
// Plugin_Blade's word (log 1116). Its savegame data in TRNG's chunk 0x8046 is the SDK template's and
// nothing else - trng_plugin_template_data.cpp (log 1124).
//
// The ball has no horizontal mover of its own: its rolling animation (rel 1,
// state 1) carries a velocity (60/frame in Kitten2) that AnimateItem applies
// along y_rot, and the anim's own PLAYSFX commands play the rolling loop
// (SFX 147). The control does everything else:
//   - waits for TriggerActive
//   - probes one radius AHEAD (4-way orientation): no floor there, a floor
//     above the ball's base (any step up), or a ceiling lower than the ball's
//     top each STOP the ball (snap to its own floor, item_flags[2]=0, and
//     freeze — return before AnimateItem) unless OCB==1 (one-shot: set anim
//     rel 2 via TRNG's set-animation service and clear the OCB) or the ball is
//     currently playing anim rel 2 (TRBiohazard's "release" anim)
//   - probes UNDER the ball: falls with gravity (+6/frame below 130, +1
//     beyond) when off the floor, sets goal state 1 (roll) when on it,
//     marks item_flags[0] airborne on a >512 drop or when water lies >=256
//     below, splashes when it meets the water surface, and glues y to the
//     floor while rolling
//   - AnimateItem + room update, then kills anything active it touches
//     (hit_points = 0; undead slots get NG Action 14 extras 2+6:
//     explode + hide)
//
// The collision (0x10001860) is TR1's boulder crush: while item_flags[2] is
// set, an airborne Lara takes 100 damage with blood, a grounded Lara dies
// instantly (lots of blood, aligned to the ball's yaw, Lara animation 139 —
// the level supplies the crush anim there, exactly like TR1). A ball that is
// not rolling is simply solid.
//
// item_flags use: [0] = airborne while rolling, [2] = in motion (dangerous).
// AssignSlot= overrides and the plugin's two Customize records (1 = custom
// front-death anim for Lara, 2 = custom gravity increment) are not used by
// any installed game — the parser logs plugin customizes generically, so a
// level that does use them stays visible in the log.
// ---------------------------------------------------------------------------

#define CLASSIC_ROLLINGBALL_GRAVITY_LIMIT 130
#define CLASSIC_ROLLINGBALL_ANIM_ROLL_RELEASE 2 // OCB-1 release anim (rel)
#define CLASSIC_ROLLINGBALL_LARA_DEATH_ANIM 139 // TR1's boulder-death slot

// Mirror of the DLL's probe-result block at 0x1000d090 (memset to 0 per
// probe): floor/ceiling/water at a point, and "the point has no floor".
static struct {
	bool no_floor;      // byte 0x1000d090
	int32_t floor;      // 0x1000d097 (GetHeight; holds NO_HEIGHT when absent)
	int32_t ceiling;    // 0x1000d09b (GetCeiling)
	int32_t water;      // 0x1000d0a3 (GetWaterHeight; NO_HEIGHT when none)
} rb_probe;

static void NGClassicRollingballProbe(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	rb_probe.no_floor = false;
	rb_probe.floor = 0;
	rb_probe.ceiling = 0;
	rb_probe.water = 0;

	FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
	if (!floor) {
		rb_probe.no_floor = true;
		return;
	}

	rb_probe.floor = GetHeight(floor, x, y, z);
	if (rb_probe.floor == NO_HEIGHT) {
		rb_probe.no_floor = true;
		return;
	}

	rb_probe.ceiling = GetCeiling(floor, x, y, z);
	rb_probe.water = GetWaterHeight(x, y, z, room_number);
}

// DLL 0x10001610: +6/frame until 130, then +1/frame (no hard cap). The
// increment is customizable via the plugin's Customize 2 — unused by any
// installed game, so the default is transcribed directly.
static int32_t NGClassicRollingballGravity(int32_t fallspeed) {
	if (fallspeed < CLASSIC_ROLLINGBALL_GRAVITY_LIMIT) {
		return fallspeed + 6;
	}
	return fallspeed + 1;
}

// The shared stop block of the DLL's three "path ahead is blocked" cases:
// snap the ball onto its own floor, drop the dangerous flag, and decide
// whether the control continues this frame. OCB 1 arms a one-shot release
// animation (rel 2); otherwise only a ball still playing that anim keeps
// animating while blocked — everything else freezes in place.
static bool NGClassicRollingballStop(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	NGClassicRollingballProbe(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	item->pos.y_pos = rb_probe.floor;
	item->item_flags[2] = 0;

	if (item->trigger_flags == 1) {
		// The DLL performs TRNG's SRV_F_EseguiAnimNemico(item, 2, -1) here —
		// our NGSetItemAnimation is that service's semantics.
		NGSetItemAnimation((uint16_t)item_number, CLASSIC_ROLLINGBALL_ANIM_ROLL_RELEASE,
		                   true, true, false, false);
		item->trigger_flags = 0;
		return true;
	}

	return (item->anim_number - objects[item->object_number].anim_index)
	        == CLASSIC_ROLLINGBALL_ANIM_ROLL_RELEASE;
}

// DLL 0x100057c0, transcribed: set a Lara animation by its slot-relative
// number, skipping when already playing and refusing (with the plugin's own
// log line) when the level's Lara has no real animation there. The frame-size
// byte (interpolation high byte) is the DLL's missing-animation detector.
static void NGClassicRollingballSetLaraAnimation(int32_t anim_rel) {
	int16_t abs_anim = (int16_t)(objects[lara_item->object_number].anim_index + anim_rel);

	if (lara_item->anim_number == abs_anim) {
		return;
	}

	if (!(anims[abs_anim].interpolation >> 8)) {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_Rollingball: missing animation number %d for Lara", anim_rel);
		return;
	}

	lara_item->frame_number = anims[abs_anim].frame_base;
	lara_item->current_anim_state = anims[abs_anim].current_anim_state;
	lara_item->goal_anim_state = anims[abs_anim].current_anim_state;
	lara_item->anim_number = abs_anim;
}

// DLL 0x100017c0: rest the item on its slot's first animation and leave it
// inactive-but-collidable. Runs from InitialiseItem exactly like the DLL's
// initialise hook does under the real engine.
static void NGClassicRollingballInitialise(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	item->current_anim_state = 0;
	item->goal_anim_state = 0;
	item->anim_number = objects[item->object_number].anim_index;
	item->frame_number = anims[item->anim_number].frame_base;

	// The DLL writes the whole status dword as 0x20: collidable, everything
	// else cleared.
	item->active = 0;
	item->status = ITEM_INACTIVE;
	item->gravity_status = 0;
	item->hit_status = 0;
	item->collidable = 1;
	item->looked_at = 0;
	item->dynamic_light = 0;
	item->poisoned = 0;
	item->ai_bits = 0;
	item->really_active = 0;

	item->item_flags[2] = 0;
}

// DLL 0x10001670: after the ball has moved, everything active within 1024
// units in its (portal-corrected) room chain that its bounds touch is killed
// outright — except slots flagged undead, which get NG Action 14 extras 2 + 6
// (explode, then hide) so they still die visibly.
static void NGClassicRollingballCrushItems(int16_t item_number, int32_t radius) {
	ITEM_INFO *ball = &items[item_number];

	int16_t room_number = ball->room_number;
	GetFloor(ball->pos.x_pos, ball->pos.y_pos, ball->pos.z_pos, &room_number);

	for (int16_t idx = room[room_number].item_number; idx != NO_ITEM; idx = items[idx].next_item) {
		if (idx == item_number) {
			continue;
		}

		ITEM_INFO *other = &items[idx];

		int32_t dx = abs(ball->pos.x_pos - other->pos.x_pos);
		int32_t dy = abs(ball->pos.y_pos - other->pos.y_pos);
		int32_t dz = abs(ball->pos.z_pos - other->pos.z_pos);
		int32_t dist = dx > dz ? dx : dz;
		if (dy > dist) {
			dist = dy;
		}
		if (dist > 0x400) {
			continue;
		}

		if (TriggerActive(other) != 1) {
			continue;
		}

		// DLL: status dword & 2 — the low bit of the 2-bit status field, set
		// for ITEM_ACTIVE and ITEM_INVISIBLE.
		if (!(other->status & 1)) {
			continue;
		}

		if (!TestBoundsCollide(other, ball, radius)) {
			continue;
		}

		if (objects[other->object_number].undead) {
			NGPerformTRNGAction((uint16_t)((2 << 8) | KILL_OBJECT), (uint16_t)idx, 0);
			NGPerformTRNGAction((uint16_t)((6 << 8) | KILL_OBJECT), (uint16_t)idx, 0);
		} else {
			other->hit_points = 0;
		}

		if (T4P_GETENV("T4P_DEBUG_ROLLINGBALL")) {
			fprintf(stderr, "T4P_DEBUG_ROLLINGBALL: ball %d crushed item %d (slot %d)\n",
			        item_number, idx, other->object_number);
			fflush(stderr);
		}
	}
}

// DLL 0x10001a70 — the per-frame control. See the file header for the shape.
static void NGClassicRollingballControl(int16_t item_number) {
	static const bool dbg = T4P_GETENV("T4P_DEBUG_ROLLINGBALL") != NULL;
	ITEM_INFO *item = &items[item_number];

	// Radius = half the collision box's x extent; the top uses the y at frame
	// START (before any stop block snaps the ball), exactly like the DLL's
	// early bounds read.
	int16_t *bounds = GetBoundsAccurate(item);
	int32_t radius = (bounds[1] - bounds[0]) / 2;
	int32_t ball_top = item->pos.y_pos + bounds[2];

	if (!TriggerActive(item)) {
		return;
	}

	if (dbg) {
		static int32_t roll_log = 0;
		if ((roll_log++ % 30) == 0) {
			fprintf(stderr, "T4P_DEBUG_ROLLINGBALL: ball %d active pos=(%d,%d,%d) room=%d state=%d fall=%d flags=[%d,%d]\n",
			        item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        item->room_number, item->current_anim_state, item->fallspeed,
			        item->item_flags[0], item->item_flags[2]);
			fflush(stderr);
		}
	}

	// Probe one radius ahead of the facing direction (the plugin is 4-way:
	// anything that is not N/E/S is treated as W).
	{
		int32_t px = item->pos.x_pos;
		int32_t pz = item->pos.z_pos;
		switch ((uint16_t)item->pos.y_rot) {
		case 0x0000: pz += radius; break;
		case 0x4000: px += radius; break;
		case 0x8000: pz -= radius; break;
		default:     px -= radius; break;
		}
		NGClassicRollingballProbe(px, item->pos.y_pos, pz, item->room_number);
	}

	// The three blocked cases, each falling through to the next check when the
	// stop block lets the frame continue (OCB release / release anim playing).
	if (rb_probe.no_floor) {
		if (!NGClassicRollingballStop(item_number)) {
			return;
		}
	}
	if (rb_probe.floor < item->pos.y_pos) { // any step up ahead blocks
		if (!NGClassicRollingballStop(item_number)) {
			return;
		}
	}
	if (ball_top < rb_probe.ceiling) { // ceiling ahead lower than the top
		if (!NGClassicRollingballStop(item_number)) {
			return;
		}
	}

	// From here on the probe is at the ball's own position.
	NGClassicRollingballProbe(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

	// Falling from rest (still state 0, floor below): plain gravity, landing
	// exactly on the floor.
	if (item->current_anim_state == 0 && rb_probe.floor != item->pos.y_pos) {
		item->item_flags[2] = 1;
		item->fallspeed = (int16_t)NGClassicRollingballGravity(item->fallspeed);
		if (item->pos.y_pos + item->fallspeed > rb_probe.floor) {
			item->pos.y_pos = rb_probe.floor;
		} else {
			item->pos.y_pos += item->fallspeed;
		}
	}

	// On the floor: roll (the state-1 animation's velocity is the mover).
	if (rb_probe.floor == item->pos.y_pos) {
		item->item_flags[2] = 1;
		item->goal_anim_state = 1;
		item->fallspeed = 0;
	}

	// Airborne markers: a >2-click drop below while rolling, or water lying
	// 256+ under the ball.
	if (rb_probe.floor - item->pos.y_pos > 0x200 && item->current_anim_state == 1) {
		item->item_flags[0] = 1;
	}
	if (rb_probe.water - item->pos.y_pos >= 0x100) {
		item->item_flags[0] = 1;
	}

	if (item->item_flags[0] == 1) {
		item->fallspeed = (int16_t)NGClassicRollingballGravity(item->fallspeed);
		item->pos.y_pos += item->fallspeed;
	}

	// Landed (at or below the floor while airborne).
	if (item->item_flags[0] == 1 && rb_probe.floor <= item->pos.y_pos) {
		item->item_flags[0] = 0;
		item->fallspeed = 0;
	}

	// Meeting the water surface.
	if (item->pos.y_pos - rb_probe.water < item->fallspeed ||
	        item->pos.y_pos - rb_probe.water < 0x40) {
		Splash(item);
	}

	// Glued to the floor while rolling on it.
	if (item->item_flags[0] == 0 && item->current_anim_state == 1) {
		item->pos.y_pos = rb_probe.floor;
	}

	// The rolling loop is played by the animation's own sound commands; in the
	// air the DLL just silences it.
	if (item->pos.y_pos != rb_probe.floor) {
		StopSoundEffect(SFX_ROLLING_BALL);
	}

	AnimateItem(item);

	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);
	}

	NGClassicRollingballCrushItems(item_number, radius);
}

// DLL 0x10001860 — solid body when parked, TR1 boulder crush while moving.
static void NGClassicRollingballCollision(int16_t item_number, ITEM_INFO *laraitem, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];

	int32_t dx = abs(item->pos.x_pos - laraitem->pos.x_pos);
	int32_t dy = abs(item->pos.y_pos - laraitem->pos.y_pos);
	int32_t dz = abs(item->pos.z_pos - laraitem->pos.z_pos);
	int32_t dist = dx > dz ? dx : dz;
	if (dy > dist) {
		dist = dy;
	}
	if (dist > 0x400) {
		return;
	}

	if (!TestBoundsCollide(item, laraitem, coll->radius)) {
		return;
	}
	if (!TestCollision(item, laraitem)) {
		return;
	}

	if (item->item_flags[2] == 0) {
		ItemPushLara(item, laraitem, coll, 0, 1);
		return;
	}

	ItemPushLara(item, laraitem, coll, 1, 1);
	if (laraitem->hit_points <= 0) {
		return;
	}

	if (laraitem->fallspeed != 0) {
		// Airborne: hurt, don't crush.
		laraitem->hit_points -= 100;
		DoLotsOfBlood(laraitem->pos.x_pos, laraitem->pos.y_pos, laraitem->pos.z_pos,
		              100, 0, laraitem->room_number, 100);
	} else {
		// Grounded: rolled over.
		laraitem->hit_points = 0;
		DoLotsOfBlood(laraitem->pos.x_pos, laraitem->pos.y_pos - 0x200, laraitem->pos.z_pos,
		              100, 0, laraitem->room_number, 100);
	}

	if (laraitem->hit_points < 1 && laraitem->fallspeed == 0) {
		// The DLL's Customize 1 can substitute a facing-the-ball death anim;
		// no installed game declares it, so only the default path is here:
		// align Lara with the ball and play the level's boulder-death anim.
		laraitem->pos.y_rot = item->pos.y_rot;
		NGClassicRollingballSetLaraAnimation(CLASSIC_ROLLINGBALL_LARA_DEATH_ANIM);

		if (T4P_GETENV("T4P_DEBUG_ROLLINGBALL")) {
			fprintf(stderr, "T4P_DEBUG_ROLLINGBALL: ball %d CRUSHED Lara (anim %d)\n",
			        item_number, CLASSIC_ROLLINGBALL_LARA_DEATH_ANIM);
			fflush(stderr);
		}
	}
}

// Same tolerant name gate the other plugin ports use: a declaring level names
// it "Plugin_Rollingball" (Kitten Adventure does, as its script's plugin 7).
static bool NGRollingballLevelUsesPlugin() {
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		char *name = NGGetPluginString((int16_t)i);
		if (name && strstr(name, "Rollingball")) {
			return true;
		}
	}
	return false;
}

// TRNG's plugin loader runs every PlugIn*.dll in the level folder whether or
// not a Plugin= record names it (see NGBladeIsInstalled for the disassembly
// note), so the DLL's presence on disk is a faithful gate on its own.
static bool NGRollingballIsInstalled() {
	return T4PFileExists("Plugin_Rollingball.dll");
}

void NGRollingballSetupSlot() {
	if (!NGRollingballLevelUsesPlugin() && !NGRollingballIsInstalled()) {
		return;
	}

	OBJECT_INFO *obj = &objects[CLASSIC_ROLLINGBALL];
	if (!obj->loaded) {
		return;
	}

	// The slot's flag word as the exe's object table holds it (OBJECT_INFO +0x32), for the trace.
	auto flag_word = [](const OBJECT_INFO *o) {
		return (uint32_t)(o->loaded | o->intelligent << 1 | o->non_lot << 2 | o->save_position << 3 |
		                  o->save_hitpoints << 4 | o->save_flags << 5 | o->save_anim << 6 | o->semi_transparent << 7 |
		                  o->water_creature << 8 | o->using_drawanimating_item << 9 | o->HitEffect << 10 |
		                  o->undead << 12 | o->save_mesh << 13);
	};
	const uint32_t word_before = flag_word(obj);

	obj->initialise = NGClassicRollingballInitialise;
	obj->control = NGClassicRollingballControl;
	obj->collision = NGClassicRollingballCollision;

	// The DLL sets the slot's flags to 0x378 (an assignment; the slot's word
	// is 0x201 before it here - `loaded`, kept, and the draw bit, which 0x378
	// holds too) - these drive the classic savegame's per-item stream, so they
	// must match the real engine exactly.
	obj->save_position = 1;
	obj->save_hitpoints = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;
	obj->water_creature = 1;
	obj->using_drawanimating_item = 1;

	// Under the real engine the DLL's initialise runs from InitialiseItem's
	// tail; our port initialises the level's items BEFORE this setup runs
	// (same ordering the TokyoSU port works around), so re-apply it to the
	// placed balls here. A savegame restore runs after this and re-instates
	// the saved state on top, exactly as it does over the DLL's initialise.
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == CLASSIC_ROLLINGBALL) {
			NGClassicRollingballInitialise((int16_t)i);
		}
	}

	if (T4P_GETENV("T4P_DEBUG_ROLLINGBALL")) {
		fprintf(stderr, "T4P_DEBUG_ROLLINGBALL: CLASSIC_ROLLINGBALL slot set up with Plugin_Rollingball behaviour "
		        "(flag word 0x%04x -> 0x%04x; the DLL's 0x378, `loaded` kept)\n", word_before, flag_word(obj));
		fflush(stderr);
	}
}

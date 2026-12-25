#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_minisub.h"
#include "trng_script_parser.h"

#include "../../specific/function_stubs.h"
#include "../../specific/3dmath.h"
#include "../../tomb4/mod_config.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../objects.h"
#include "../control.h"
#include "../gameflow.h"
#include "../box.h"
#include "../items.h"
#include "../lara.h"
#include "../lara1gun.h"
#include "../collide.h"
#include "../people.h"
#include "../sphere.h"
#include "../sound.h"
#include "../effect2.h"
#include "../effects.h"
#include "../tomb4fx.h"

// ---------------------------------------------------------------------------
// TRNG's mini-sub: slot 486 ENEMY_SUB_MARINE, slot 487 ENEMY_SUB_MARINE_MIP and
// slot 488 SUB_MARINE_MISSLE, the torpedo (log 1102).
//
// TR5's mini-sub (Deepsea Dive), as TRNG put it into tomb4: Paolone's code is
// TR5's machine code with the exe's addresses put in (Oggetti.cpp, "ROBA PER
// ENEMY SUB MARINE"), plus his OCB options, his own torpedo damage and the
// swimming height the frogman shares (CambiaYSub). No installed game places one
// (no .tr4 carries slots 486-488): built so that a level which does works.
//
// Read in Paolone's source of 1.3.1.0 and compared instruction by instruction,
// numbers included, with the four DLL builds the games ship - 1.2.2.6 (Coyote
// Creek 2), 1.2.2.7 (Requiem) and both 1.3.0.7 builds: the same code in all four
// but for one thing, below. The 1.3.0.7 addresses:
//
//   InitSlotEnemySubMarine  0x100bb614  slot 486: flags |= 0x1D7A, CreatureCollision,
//                                       shadow 128, 100 hit points, pivot 200, radius
//                                       512, bite 0, MIP distance 0x1C00, X rotation
//                                       on bones 0 and 1; then (C code, 0x100bc2f1)
//                                       slot 487 flags |= 0x20, slot 488 flags = 0x229
//                                       and its control - all only if 486 is loaded
//   InitialiseMinisub       0x1001f44b
//   MinisubControl          0x10020354
//   FireTorpedo             0x1001f652
//   TriggerTorpedoSteam     0x1001f4c0
//   TriggerMiniSubMist      0x1001f7c1  the bubbles
//   TriggerMinisubLight     0x1001f913
//   TorpedoControl          0x1001fe63  1.2.2.6 has no land explosion (OCB 0x2000)
//   CambiaYSub              0x1001fa0b  the mini-sub's half (1.3.1.0 adds a dry-room
//                                       rule that no shipped build has)
//   phd_atan                0x10011020  TRNG's own, see "Errors" below
//
// The OCB (manual, NEW_SUBMARINE):
//   0x0FFF  frames between two torpedoes; 0 = 120 (InitialiseMinisub writes 0x78)
//   0x1000  fire at a Lara out of the water, and torpedoes may leave water rooms
//   0x2000  no bubbles; torpedoes explode on land when Lara is not under water;
//           the sub's height ignores the water surface (only the ceiling counts)
// TRNG keeps the OCB of the sub that ran LAST in a global (SubMarineOcb), which
// the torpedoes and CambiaYSub read: ng_minisub_ocb here.
//
// Followed although odd (what the original does):
// * laraInfo.ahead: when the sub's enemy is Lara, TRNG never writes it, and
//   Targetable reads it. The slot holds what the routine that ran just before at
//   that stack depth left there: TRNG's control hook (patch 0x28) first calls
//   GestioneControlObject, whose saved EBP - the main loop's frame pointer, never
//   0 - lands exactly on it. So it is "ahead" in the original, as the other branch
//   sets it explicitly (TR5's own `ahead = 1`).
// * TriggerUnderwaterExplosion is pushed one argument and reads two: the second
//   ("vehicle") is the torpedo's item number on a hit (pushed for KillItem) and
//   the caller's EDI on a wall (0x80, the exe's item loop) - never 0. So both take
//   the small "vehicle" explosion: one burst, one bubble, a small splash.
// * A hit costs Lara the Enemy= damage of slot 488 (100 by default) AND TR5's 200.
// * TR5's engine loop sound (198) is left out by TRNG ("interferisce").
//
// Errors of the original corrected (the port's ruling; recorded in
// docs/deliberate-deviations.md):
// * Lara's angle when the sub follows an AI object: the call site pushes
//   (dz, dx) for TR5's phd_atan, but TRNG's own phd_atan takes ecx / edx - there
//   the sub's enemy pointer and its own x. The angle that decides firing and the
//   close turn was noise; here it is the angle to Lara, as TR5 meant.
// * The torpedo looks for a flare among the items made during play, from
//   level_items to 256 - TR5's array size. TRNG levels have more items (53 of the
//   237 installed levels have over 255), and there no torpedo ever chased a flare.
//   Here the search runs to the end of the item array.
// * The torpedo's pitch: when the difference wraps, TR5 (and TRNG) put in the YAW
//   to the target instead of the pitch; here the pitch.
// ---------------------------------------------------------------------------

#define MINISUB_OCB_TIME          0x0FFF
#define MINISUB_OCB_OUT_OF_WATER  0x1000
#define MINISUB_OCB_NO_BUBBLES    0x2000

#define MINISUB_TURN              0x16C   // 2 degrees
#define TORPEDO_SFX               361
#define TORPEDO_FIRE_SFX          68
#define TORPEDO_EXPLOSION_SFX     105
#define TORPEDO_LARA_HIT_SFX      31

// TRNG puts the light on node 7, an entry the exe's NodeOffsets leaves empty
// ({0, 0, 0}, mesh 0: TRNG's own hydra uses 5). This port's entry 7 is its hydra's
// mouth, so the mini-sub takes the next empty entry - the same {0, 0, 0}, mesh 0.
#define NODE_ID_TRNG_MINISUB      8

// The light's flags: 0x50AA = SF_SCALE | SF_DEF | SF_NOKILL | SF_ITEM |
// SF_ATTACHEDNODE and 0x4000, a bit tomb4 does not read.
#define MINISUB_LIGHT_FLAGS       0x50AA

static uint16_t ng_minisub_ocb = 0;

static bool NGMinisubTrace() {
	static int32_t on = -1;

	if (on < 0) {
		const char* e = T4P_GETENV("T4P_DEBUG_MINISUB");
		on = e && *e && *e != '0';
	}

	return on != 0;
}

// The bubbles (TriggerMiniSubMist): from p1 towards p2, sizes halved `factor` times.
static void NGMinisubBubbles(PHD_VECTOR* p1, PHD_VECTOR* p2, int32_t factor) {
	SPARKS* sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0x20;
	sptr->sG = 0x20;
	sptr->sB = 0x20;
	sptr->dR = 0x50;
	sptr->dG = 0x50;
	sptr->dB = 0x50;
	sptr->ColFadeSpeed = 2;
	sptr->FadeToBlack = 8;
	sptr->Life = (uint8_t)((GetRandomControl() & 7) + 16);
	sptr->sLife = sptr->Life;
	sptr->TransType = 2;
	sptr->x = (GetRandomControl() & 0x1F) + p1->x - 16;
	sptr->y = (GetRandomControl() & 0x1F) + p1->y - 16;
	sptr->z = (GetRandomControl() & 0x1F) + p1->z - 16;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0x7F) - p1->x + p2->x - 64);
	sptr->Yvel = (int16_t)((GetRandomControl() & 0x7F) + p2->y - p1->y - 64);
	sptr->Zvel = (int16_t)((GetRandomControl() & 0x7F) + p2->z - p1->z - 64);
	sptr->Friction = 0;
	sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 30);   // TR5's 17
	sptr->Gravity = (int16_t)(-4 - (GetRandomControl() & 3));
	sptr->MaxYvel = 0;
	sptr->Scalar = 1;
	sptr->Flags = SF_ROTATE | SF_DEF | SF_SCALE;
	sptr->RotAng = (int16_t)(GetRandomControl() & 0xFFF);
	sptr->RotAdd = (int8_t)((GetRandomControl() & 0x3F) - 32);
	const int32_t size = (GetRandomControl() & 0xF) + 32;
	sptr->dSize = (uint8_t)(size << 1);
	sptr->sSize = (uint8_t)(size >> factor);
	sptr->Size = sptr->sSize;
}

// TriggerTorpedoSteam: brighter, with friction; the sprite is GetFreeSpark's.
static void NGMinisubTorpedoSteam(PHD_VECTOR* p1, PHD_VECTOR* p2, int32_t factor) {
	SPARKS* sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0x20;
	sptr->sG = 0x20;
	sptr->sB = 0x20;
	sptr->dR = 0x80;
	sptr->dG = 0x80;
	sptr->dB = 0x80;
	sptr->ColFadeSpeed = 2;
	sptr->FadeToBlack = 8;
	sptr->Life = (uint8_t)((GetRandomControl() & 7) + 16);
	sptr->sLife = sptr->Life;
	sptr->TransType = 2;
	sptr->x = (GetRandomControl() & 0x1F) + p1->x - 16;
	sptr->y = (GetRandomControl() & 0x1F) + p1->y - 16;
	sptr->z = (GetRandomControl() & 0x1F) + p1->z - 16;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0x7F) - p1->x + p2->x - 64);
	sptr->Yvel = (int16_t)((GetRandomControl() & 0x7F) + p2->y - p1->y - 64);
	sptr->Friction = 0x33;
	sptr->Zvel = (int16_t)((GetRandomControl() & 0x7F) + p2->z - p1->z - 64);
	sptr->Gravity = (int16_t)(-4 - (GetRandomControl() & 3));
	sptr->MaxYvel = 0;
	sptr->Scalar = (uint8_t)(2 - factor);
	sptr->Flags = SF_UNUSED2 | SF_ROTATE | SF_DEF | SF_SCALE;
	sptr->RotAng = (int16_t)(GetRandomControl() & 0xFFF);
	sptr->RotAdd = (int8_t)((GetRandomControl() & 0x3F) - 32);
	const int32_t size = (GetRandomControl() & 0xF) + 32;
	sptr->sSize = (uint8_t)size;
	sptr->Size = (uint8_t)size;
	sptr->dSize = (uint8_t)(size << 1);
}

// TriggerMinisubLight: a two-frame glow on the sub's first mesh, every frame.
static void NGMinisubLight(int16_t item_number) {
	SPARKS* sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0xFF;
	sptr->sG = 0xFF;
	sptr->sB = 0xFF;
	const uint8_t g = (uint8_t)((GetRandomControl() & 0x1F) - 0x20);
	sptr->ColFadeSpeed = 2;
	sptr->dG = g;
	sptr->Life = 2;
	sptr->dR = (uint8_t)(g >> 1);
	sptr->dB = (uint8_t)(g >> 1);
	sptr->sLife = 2;
	sptr->TransType = 2;
	sptr->FadeToBlack = 0;
	sptr->Flags = (int16_t)MINISUB_LIGHT_FLAGS;
	sptr->FxObj = (uint8_t)item_number;
	sptr->NodeNumber = NODE_ID_TRNG_MINISUB;
	sptr->x = 0;
	sptr->z = 0;
	sptr->y = 0;
	sptr->Xvel = 0;
	sptr->Yvel = 0;
	sptr->Zvel = 0;
	sptr->MaxYvel = 0;
	sptr->Gravity = 0;
	sptr->Scalar = 1;
	sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 11);
	const uint8_t size = (uint8_t)((GetRandomControl() & 7) + 0xC0);
	sptr->dSize = size;
	sptr->sSize = size;
	sptr->Size = size;
}

// FireTorpedo: eight puffs of steam at the tube (joint 4), the torpedo where the last
// one started, heading as the sub does.
static void NGMinisubFireTorpedo(ITEM_INFO* sub) {
	// No torpedo model: TRNG marks the slot loaded and would draw nothing sane. The
	// port keeps `loaded` as the level's (log 804) and fires nothing.
	if (!objects[SUB_MARINE_MISSLE].loaded)
		return;

	const int16_t torpedo_number = CreateItem();

	if (torpedo_number == NO_ITEM)
		return;

	ITEM_INFO* torpedo = &items[torpedo_number];
	// At the free slot's old position, as the original (it has not been placed yet).
	SoundEffect(TORPEDO_FIRE_SFX, &torpedo->pos, SFX_ALWAYS);
	torpedo->object_number = SUB_MARINE_MISSLE;
	torpedo->shade = (int16_t)0xC210;

	PHD_VECTOR p1 = {}, p2 = {};

	for (int32_t i = 0; i < 8; i++) {
		p1.x = (GetRandomControl() & 0x7F) - 414;
		p1.y = -320;
		p1.z = 352;
		GetJointAbsPosition(sub, &p1, 4);
		p2.x = (GetRandomControl() & 0x3FF) - 862;
		p2.y = -320 - (GetRandomControl() & 0x3FF);
		p2.z = (GetRandomControl() & 0x3FF) - 160;
		GetJointAbsPosition(sub, &p2, 4);
		NGMinisubTorpedoSteam(&p1, &p2, 0);
	}

	// The torpedo is in no room list yet: the room GetFloor finds is its own.
	int16_t room_number = sub->room_number;
	GetFloor(p1.x, p1.y, p1.z, &room_number);
	torpedo->room_number = room_number;
	torpedo->pos.x_pos = p1.x;
	torpedo->pos.y_pos = p1.y;
	torpedo->pos.z_pos = p1.z;
	InitialiseItem(torpedo_number);
	torpedo->pos.x_rot = 0;
	torpedo->pos.y_rot = sub->pos.y_rot;
	torpedo->pos.z_rot = 0;
	torpedo->speed = 0;
	torpedo->fallspeed = 0;
	torpedo->item_flags[0] = NO_ITEM;
	AddActiveItem(torpedo_number);

	if (NGMinisubTrace()) {
		fprintf(stderr, "MINISUB: gc=%u sub %d fires torpedo %d at %d,%d,%d room %d heading %d\n", (uint32_t)GlobalCounter,
		        (int32_t)(sub - items), torpedo_number, p1.x, p1.y, p1.z, (int32_t)room_number, (int32_t)sub->pos.y_rot);
		fflush(stderr);
	}
}

// InitialiseMinisub (0x1001f44b).
static void NGInitialiseMinisub(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	InitialiseCreature(item_number);
	item->anim_number = objects[ENEMY_SUB_MARINE].anim_index;
	item->frame_number = anims[item->anim_number].frame_base;
	item->goal_anim_state = 0;
	item->current_anim_state = 0;

	// T4P_DEBUG_MINISUB_OCB=<value>: every mini-sub gets this OCB (test runs; no installed
	// level places one).
	if (const char* force = T4P_GETENV("T4P_DEBUG_MINISUB_OCB"))
		item->trigger_flags = (int16_t)strtol(force, NULL, 0);

	if (!(item->trigger_flags & MINISUB_OCB_TIME))
		item->trigger_flags |= 0x78;
}

// CambiaYSub (0x1001fa0b), the mini-sub's half. With Lara out of the water (her room
// not a water room) the sub sinks 16 a frame to 1024 above the floor. Otherwise it
// moves 16 a frame towards 400 above her, kept 1024 from the floor and from the
// water's surface (the ceiling, where that is lower, or always with OCB 0x2000),
// halfway between the two where the room is lower than that.
static void NGMinisubChangeHeight(ITEM_INFO* item) {
	int16_t room_number = item->room_number;

	if (!(ng_minisub_ocb & MINISUB_OCB_NO_BUBBLES) && !(room[lara_item->room_number].flags & ROOM_UNDERWATER)) {
		const int32_t y = item->pos.y_pos + 16;
		FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		const int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (height - y >= 1024)
			item->pos.y_pos += 16;

		return;
	}

	int32_t dy = (item->pos.y_pos - 400) - lara_item->pos.y_pos;
	const bool near_lara = abs(dy) < 1024;
	const int32_t step = dy > 0 ? -16 : 16;
	const int32_t y = item->pos.y_pos + step;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	const int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	int32_t top = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	const int32_t ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (ceiling > top || (ng_minisub_ocb & MINISUB_OCB_NO_BUBBLES))
		top = ceiling;

	const bool near_top = abs(y - top) < 1024;
	const bool near_floor = abs(y - height) < 1024;

	if (near_floor && near_top) {
		dy = (height - top) / 2;
		item->pos.y_pos = height - dy + 500;
		return;
	}

	if (near_floor) {
		item->pos.y_pos -= 16;
		return;
	}

	if (near_top) {
		item->pos.y_pos += 16;
		return;
	}

	if (near_lara)
		return;

	item->pos.y_pos += step;
}

// MinisubControl (0x10020354).
void NGMinisubControl(int16_t item_number) {
	if (!CreatureActive(item_number))
		return;

	ITEM_INFO* item = &items[item_number];
	CREATURE_INFO* sub = (CREATURE_INFO*)item->data;
	AI_INFO info, lara_info;

	ng_minisub_ocb = (uint16_t)item->trigger_flags;
	const int16_t fire_time = (int16_t)(ng_minisub_ocb & MINISUB_OCB_TIME);

	if (item->ai_bits)
		GetAITarget(sub);
	else
		sub->enemy = lara_item;

	CreatureAIInfo(item, &info);
	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	const int16_t angle = CreatureTurn(item, sub->maximum_turn);

	memset(&lara_info, 0, sizeof(lara_info));

	if (sub->enemy == lara_item) {
		lara_info.angle = info.angle;
		lara_info.distance = info.distance;
	} else {
		const int32_t dz = lara_item->pos.z_pos - item->pos.z_pos;
		const int32_t dx = lara_item->pos.x_pos - item->pos.x_pos;
		lara_info.angle = (int16_t)(phd_atan(dz, dx) - item->pos.y_rot);   // corrected, see the top
		lara_info.distance = (int32_t)((uint32_t)dz * (uint32_t)dz + (uint32_t)dx * (uint32_t)dx);
	}

	lara_info.ahead = 1;   // both branches, see the top

	int16_t tilt = (int16_t)(item->item_flags[0] + (angle >> 1));

	if (tilt > 0x800)
		tilt = 0x800;
	else if (tilt < -0x800)
		tilt = -0x800;

	if (abs(tilt) < 0x40)
		item->item_flags[0] = 0;
	else if (tilt < 0)
		item->item_flags[0] = (int16_t)(tilt + 0x40);
	else
		item->item_flags[0] = (int16_t)(tilt - 0x40);

	const int16_t joint = (int16_t)(info.x_angle - 0x2000);
	sub->maximum_turn = MINISUB_TURN;

	if (sub->flags < fire_time)
		sub->flags++;

	ITEM_INFO* enemy = sub->enemy;
	sub->enemy = lara_item;

	if (Targetable(item, &lara_info) &&
	        ((ng_minisub_ocb & MINISUB_OCB_OUT_OF_WATER) || lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE)) {
		if (sub->flags >= fire_time && lara_info.angle > -0x4000 && lara_info.angle < 0x4000) {
			NGMinisubFireTorpedo(item);
			sub->flags = 0;
		}

		item->goal_anim_state = lara_info.distance < 0x900000 ? 0 : 1;

		if (info.distance < 0x100000) {
			sub->maximum_turn = 0;

			if (abs(lara_info.angle) < MINISUB_TURN)
				item->pos.y_rot += lara_info.angle;
			else if (lara_info.angle < 0)
				item->pos.y_rot -= MINISUB_TURN;
			else
				item->pos.y_rot += MINISUB_TURN;
		}
	} else
		item->goal_anim_state = 1;

	// T4P_DEBUG_MINISUB_FIRE_AT=<GlobalCounter>: one torpedo then, whatever the sub sees
	// (test runs: the paths of a torpedo leaving the water).
	if (const char* force = T4P_GETENV("T4P_DEBUG_MINISUB_FIRE_AT")) {
		if ((uint32_t)GlobalCounter == (uint32_t)strtol(force, NULL, 0))
			NGMinisubFireTorpedo(item);
	}

	sub->enemy = enemy;
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, joint);
	CreatureJoint(item, 1, joint);

	if (!(ng_minisub_ocb & MINISUB_OCB_NO_BUBBLES)) {
		const int32_t side = (GlobalCounter & 1) ? 200 : -200;
		const int32_t node = (GlobalCounter & 1) ? 1 : 2;
		PHD_VECTOR p1, p2;

		p1 = { side, 320, 90 };
		GetJointAbsPosition(item, &p1, node);
		p2 = { side, 1280, 90 };
		GetJointAbsPosition(item, &p2, node);
		NGMinisubBubbles(&p1, &p2, 0);

		p1 = { side, 320, -100 };
		GetJointAbsPosition(item, &p1, node);
		p2 = { side, 1280, -100 };
		GetJointAbsPosition(item, &p2, node);
		NGMinisubBubbles(&p1, &p2, 0);
	}

	NGMinisubLight(item_number);

	// The headlight's beam: where it meets a wall within 16 blocks, a green light.
	GAME_VECTOR start, target;
	start.x = 0;
	start.y = -600;
	start.z = -40;
	start.room_number = item->room_number;
	GetJointAbsPosition(item, (PHD_VECTOR*)&start, 0);
	target.x = 0;
	target.y = -15784;
	target.z = -40;
	target.room_number = item->room_number;
	GetJointAbsPosition(item, (PHD_VECTOR*)&target, 0);

	if (!LOS(&start, &target)) {
		const int32_t dx = target.x - start.x;
		const int32_t dy = target.y - start.y;
		const int32_t dz = target.z - start.z;
		const int32_t distance = (int32_t)phd_sqrt((uint32_t)(dz * dz + dy * dy + dx * dx));

		if (distance < 0x4000) {
			const int32_t left = 0x4000 - distance;
			const int32_t c = (GetRandomControl() & 0xF) + 0x40 + (left >> 7);
			const int32_t falloff = (GetRandomControl() & 1) + 12 + (left >> 11);
			TriggerDynamic(target.x, target.y, target.z, falloff, c >> 1, c, c >> 1);
		}
	}

	if (sub->reached_goal && sub->enemy) {
		if (sub->enemy->flags & 2)
			item->item_flags[3] = (int16_t)((item->TOSSPAD & 0xFF) - 1);

		item->item_flags[3]++;
		sub->reached_goal = 0;
		sub->enemy = NULL;
	}

	sub->LOT.is_jumping = 1;
	CreatureAnimation(item_number, angle, tilt);
	NGMinisubChangeHeight(item);
	CreatureUnderwater(item, 1200);   // TR5: -14080

	if (NGMinisubTrace() && !(GlobalCounter % 30)) {
		fprintf(stderr, "MINISUB: gc=%u sub %d at %d,%d,%d room %d heading %d anim %d state %d->%d timer %d/%d enemy %s"
		        " lara angle %d dist %d ocb 0x%04x\n", (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->pos.y_rot,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)sub->flags, (int32_t)fire_time,
		        sub->enemy == lara_item ? "Lara" : sub->enemy ? "AI" : "none", (int32_t)lara_info.angle, lara_info.distance,
		        (uint32_t)ng_minisub_ocb);
		fflush(stderr);
	}
}

// The land explosion (MiaEsplosioneTerra, 1.2.2.7 on).
static void NGMinisubLandExplosion(ITEM_INFO* item) {
	TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -2, 0, item->room_number);

	for (int32_t i = 0; i < 3; i++)
		TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -1, 0, item->room_number);
}

// TorpedoControl (0x1001fe63).
void NGTorpedoControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	PHD_VECTOR pos;

	SoundEffect(TORPEDO_SFX, &item->pos, SFX_ALWAYS);

	// The target: a burning flare thrown during play, else Lara. The flare found is
	// kept by number; its place is kept a quarter-size in the three state words (TR5's
	// way) for when it has gone out.
	if (item->item_flags[0] == NO_ITEM) {
		bool found = false;

		for (int32_t i = level_items; i < ITEM_COUNT; i++) {   // TRNG: to 256, see the top
			const ITEM_INFO* flare = &items[i];

			if (flare->object_number == FLARE_ITEM && flare->active) {
				item->item_flags[0] = (int16_t)i;
				pos.x = flare->pos.x_pos;
				pos.y = flare->pos.y_pos;
				pos.z = flare->pos.z_pos;
				found = true;

				if (NGMinisubTrace()) {
					fprintf(stderr, "MINISUB: gc=%u torpedo %d goes for flare %d at %d,%d,%d\n", (uint32_t)GlobalCounter,
					        item_number, i, pos.x, pos.y, pos.z);
					fflush(stderr);
				}

				break;
			}
		}

		if (!found) {
			pos.x = lara_item->pos.x_pos;
			pos.y = lara_item->pos.y_pos;
			pos.z = lara_item->pos.z_pos;
		}
	} else {
		const int32_t n = item->item_flags[0];
		const ITEM_INFO* flare = n >= 0 && n < ITEM_COUNT ? &items[n] : NULL;

		if (flare && flare->active && flare->object_number == FLARE_ITEM) {
			pos.x = flare->pos.x_pos;
			pos.y = flare->pos.y_pos;
			pos.z = flare->pos.z_pos;
			item->current_anim_state = (int16_t)(pos.x >> 2);
			item->goal_anim_state = (int16_t)(pos.y >> 2);
			item->required_anim_state = (int16_t)(pos.z >> 2);
		} else {
			pos.x = item->current_anim_state * 4;
			pos.y = item->goal_anim_state * 4;
			pos.z = item->required_anim_state * 4;
		}
	}

	int16_t angles[2];
	phd_GetVectorAngles(pos.x - item->pos.x_pos, pos.y - item->pos.y_pos, pos.z - item->pos.z_pos, angles);

	if (item->speed < 48)
		item->speed += 4;
	else if (item->speed < 192)
		item->speed++;

	const int16_t steered = item->item_flags[1]++;

	if (steered < 60) {
		int32_t dy = (int32_t)(uint16_t)angles[0] - (int32_t)(uint16_t)item->pos.y_rot;

		if (abs(dy) > 0x8000)
			dy = (int32_t)(uint16_t)item->pos.y_rot - (int32_t)(uint16_t)angles[0];

		int32_t dx = (int32_t)(uint16_t)angles[1] - (int32_t)(uint16_t)item->pos.x_rot;

		if (abs(dx) > 0x8000)
			dx = (int32_t)(uint16_t)item->pos.x_rot - (int32_t)(uint16_t)angles[1];   // TRNG: angles[0], see the top

		dy >>= 3;
		dx >>= 3;

		if (dy > 0x200)
			dy = 0x200;
		else if (dy < -0x200)
			dy = -0x200;

		if (dx > 0x200)
			dx = 0x200;
		else if (dx < -0x200)
			dx = -0x200;

		item->pos.y_rot += (int16_t)dy;
		item->pos.x_rot += (int16_t)dx;
	}

	const int32_t old_x = item->pos.x_pos;
	const int32_t old_y = item->pos.y_pos;
	const int32_t old_z = item->pos.z_pos;
	item->pos.z_rot += (int16_t)(item->speed << 4);
	const int32_t c = (phd_cos(item->pos.x_rot) * item->speed) >> W2V_SHIFT;
	item->pos.x_pos += (phd_sin(item->pos.y_rot) * c) >> W2V_SHIFT;
	item->pos.y_pos += (phd_sin(-item->pos.x_rot) * item->speed) >> W2V_SHIFT;
	item->pos.z_pos += (phd_cos(item->pos.y_rot) * c) >> W2V_SHIFT;

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	const int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	const int32_t ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->pos.y_pos >= height || item->pos.y_pos <= ceiling ||
	        (!(ng_minisub_ocb & MINISUB_OCB_OUT_OF_WATER) && !(room[room_number].flags & ROOM_UNDERWATER))) {
		item->pos.x_pos = old_x;
		item->pos.y_pos = old_y;
		item->pos.z_pos = old_z;

		const bool on_land = (ng_minisub_ocb & MINISUB_OCB_NO_BUBBLES) && lara.water_status != LW_UNDERWATER &&
		                     is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);

		if (on_land)
			NGMinisubLandExplosion(item);
		else
			TriggerUnderwaterExplosion(item, 1);   // "vehicle", see the top

		SoundEffect(TORPEDO_EXPLOSION_SFX, &item->pos, SFX_ALWAYS);
		KillItem(item_number);

		if (NGMinisubTrace()) {
			fprintf(stderr, "MINISUB: gc=%u torpedo %d explodes at %d,%d,%d room %d (floor %d ceiling %d%s), %s explosion\n",
			        (uint32_t)GlobalCounter, item_number, old_x, old_y, old_z, (int32_t)room_number, height, ceiling,
			        room[room_number].flags & ROOM_UNDERWATER ? "" : ", out of the water", on_land ? "land" : "underwater");
			fflush(stderr);
		}

		return;
	}

	if (ItemNearLara(&item->pos, 200)) {
		const int16_t damage = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, SUB_MARINE_MISSLE)->damage_1;
		lara_item->hit_status = 1;
		lara_item->hit_points -= damage;
		KillItem(item_number);
		TriggerUnderwaterExplosion(item, 1);
		SoundEffect(TORPEDO_EXPLOSION_SFX, &item->pos, SFX_ALWAYS);
		SoundEffect(TORPEDO_LARA_HIT_SFX, &lara_item->pos, SFX_ALWAYS);
		lara_item->hit_points -= 200;

		if (NGMinisubTrace()) {
			fprintf(stderr, "MINISUB: gc=%u torpedo %d hits Lara (%d + 200), hit points now %d\n", (uint32_t)GlobalCounter,
			        item_number, (int32_t)damage, (int32_t)lara_item->hit_points);
			fflush(stderr);
		}

		// TRNG also counts a byte up and down here and at 400 (TestTorpedo) that
		// nothing reads.
		return;
	}

	if (room_number != item->room_number)
		ItemNewRoom(item_number, room_number);

	if (!(ng_minisub_ocb & MINISUB_OCB_NO_BUBBLES)) {
		const int32_t shift = (GlobalCounter & 1) + 2;
		PHD_VECTOR p1 = { 0, 0, -64 };
		GetJointAbsPosition(item, &p1, 0);
		PHD_VECTOR p2 = { 0, 0, -(64 << shift) };
		GetJointAbsPosition(item, &p2, 0);
		NGMinisubBubbles(&p1, &p2, 1);
	}
}

// The flags TRNG ORs into slot 486: 0x1D7A = intelligent, save_position,
// save_hitpoints, save_flags, save_anim, water_creature, HitEffect 3, undead.
void NGSetupMinisubObjects() {
	if (!ng_script_is_trng)
		return;

	ng_minisub_ocb = 0;
	OBJECT_INFO* obj = &objects[ENEMY_SUB_MARINE];

	if (!obj->loaded)
		return;

	obj->intelligent = 1;
	obj->save_position = 1;
	obj->save_hitpoints = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;
	obj->water_creature = 1;
	obj->HitEffect = 3;
	obj->undead = 1;
	obj->initialise = NGInitialiseMinisub;
	obj->control = NGMinisubControl;
	obj->collision = CreatureCollision;
	obj->shadow_size = 128;
	obj->hit_points = 100;
	obj->pivot_length = 200;
	obj->radius = 512;
	obj->bite_offset = 0;
	obj->object_mip = 0x1C00;
	bones[obj->bone_index] |= X_ROTATION_FLAG;
	bones[obj->bone_index + 4] |= X_ROTATION_FLAG;

	objects[ENEMY_SUB_MARINE_MIP].save_flags = 1;

	// The torpedo's word is set whole, 0x229: save_position, save_flags,
	// using_drawanimating_item - and `loaded`, which stays the level's here (log 804).
	obj = &objects[SUB_MARINE_MISSLE];
	obj->intelligent = 0;
	obj->non_lot = 0;
	obj->save_position = 1;
	obj->save_hitpoints = 0;
	obj->save_flags = 1;
	obj->save_anim = 0;
	obj->semi_transparent = 0;
	obj->water_creature = 0;
	obj->using_drawanimating_item = 1;
	obj->HitEffect = 0;
	obj->undead = 0;
	obj->save_mesh = 0;
	obj->control = NGTorpedoControl;

	if (NGMinisubTrace()) {
		fprintf(stderr, "MINISUB: level %d sets up slot 486 (torpedo model %s)\n", (int32_t)gfCurrentLevel,
		        objects[SUB_MARINE_MISSLE].loaded ? "loaded" : "MISSING");
		fflush(stderr);
	}
}

#include "../tomb4/pch.h"
#include "objects.h"
#include "control.h"
#include "sound.h"
#include "sphere.h"
#include "effect2.h"
#include "../specific/function_stubs.h"
#include "items.h"
#include "tomb4fx.h"
#include "traps.h"
#include "lara_states.h"
#include "collide.h"
#include "draw.h"
#include "newinv.h"
#include "switch.h"
#include "delstuff.h"
#include "effects.h"
#include "../specific/3dmath.h"
#include "debris.h"
#include "camera.h"
#include "box.h"
#include "../specific/input.h"
#include "lara.h"
#include "../specific/file.h"
#include "gameflow.h"
#include "../specific/platform.h"
#include "trng/trng_script_parser.h"
#include "trng/trng.h"   // NGStoreItemIndexUsedByLara (log 1206)
#include "trng/trng_flep_patches.h"

OBJECT_INFO objects[NUMBER_OBJECTS];

static int16_t StatuePlinthBounds[] = {
	0,
	0,
	-QUARTER_CLICK_SIZE,
	0,
	0,
	0,
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10),
	-DEGREES_TO_ROTATION(30),
	DEGREES_TO_ROTATION(30),
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10)
};

static int16_t PoleBounds[] = {
	-CLICK_SIZE,
	CLICK_SIZE,
	0,
	0,
	-HALF_BLOCK_SIZE,
	HALF_BLOCK_SIZE,
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10),
	-DEGREES_TO_ROTATION(30),
	DEGREES_TO_ROTATION(30),
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10)
};
static PHD_VECTOR PolePos = { 0, 0, -208 };
static PHD_VECTOR PolePosR = { 0, 0, 0 };

void ControlMapper(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	SPARKS* sptr;
	PHD_VECTOR pos;
	int32_t rg, h;
	int16_t room_number;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->frame_number - anims[item->anim_number].frame_base >= 200) {
		SoundEffect(SFX_MAPPER_LAZER, &item->pos, SFX_DEFAULT);
		item->mesh_bits |= 2;
		pos.x = 0;
		pos.y = 0;
		pos.z = 0;
		GetJointAbsPosition(item, &pos, 1);
		rg = (GetRandomControl() & 0x1F) + 192;
		TriggerDynamic(pos.x, pos.y, pos.z, (GetRandomControl() & 3) + 16, rg, rg, 0);
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		for (int32_t i = 0; i < 2; i++) {
			sptr = &spark[GetFreeSpark()];
			sptr->On = 1;
			sptr->sR = (GetRandomControl() & 0x7F) + 64;
			sptr->sG = sptr->sR - (GetRandomControl() & 0x1F);	// 0x455B19 (log 1057)
			sptr->sB = 0;
			sptr->dR = (GetRandomControl() & 0x7F) + 64;
			sptr->dG = sptr->dR - (GetRandomControl() & 0x1F);
			sptr->dB = 0;
			sptr->ColFadeSpeed = 4;
			sptr->FadeToBlack = 4;
			sptr->TransType = 2;
			sptr->Life = 12;
			sptr->sLife = 12;
			sptr->x = pos.x;
			sptr->y = h;
			sptr->z = pos.z;
			sptr->Xvel = (GetRandomControl() & 0x3FF) - HALF_BLOCK_SIZE;
			sptr->Yvel = -CLICK_SIZE - (GetRandomControl() & 0x7F);
			sptr->Zvel = (GetRandomControl() & 0x3FF) - HALF_BLOCK_SIZE;
			sptr->Friction = 4;
			sptr->Scalar = 2;
			sptr->sSize = (GetRandomControl() & 0xF) + (QUARTER_CLICK_SIZE / 4);
			sptr->Size = sptr->sSize;
			sptr->dSize = (GetRandomControl() & 1) + 3;
			sptr->MaxYvel = 0;
			sptr->Gravity = (GetRandomControl() & 0x1F) + (QUARTER_CLICK_SIZE / 2);
			sptr->Flags = SF_DEF | SF_SCALE;
		}
	}

	AnimateItem(item);
}

void ControlLightningConductor(int16_t item_number) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	PHD_VECTOR pos2;
	int16_t r, g, b, room_number;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->trigger_flags == 2) {
		if (!flip_stats[1])
			return;

		if (item->item_flags[3] < 120) {
			item->item_flags[0] = 0;
			item->item_flags[3]++;
			return;
		}

		if (!item->item_flags[0]) {
			item->item_flags[0] = (GetRandomControl() & 3) + 4;
			item->item_flags[1] = (GetRandomControl() & 0x3FF) - 0x200;
		}
	} else if (item->trigger_flags == 1 && flip_stats[1]) {
		KillItem(item_number);
		return;
	}

	if (item->item_flags[0]) {
		SoundEffect(SFX_ELEC_ARCING_LOOP, &item->pos, SFX_DEFAULT);
		item->item_flags[0]--;
		b = (GetRandomControl() & 0x3F) + 192;
		g = b - (GetRandomControl() & 0x1F);
		r = g - (GetRandomControl() & 0xFF);

		if (r < 0)
			r = 0;

		pos.x = (GetRandomControl() & 0x1FF) + item->pos.x_pos - CLICK_SIZE;
		pos.y = item->pos.y_pos;
		pos.z = (GetRandomControl() & 0x1FF) + item->pos.z_pos - CLICK_SIZE;
		TriggerLightning((PHD_VECTOR*)&item->pos, &pos, (GetRandomControl() & 0xF) + 16, RGBA(r, g, b, 24), 3, 24, 3);
		pos2.x = item->pos.x_pos + item->item_flags[1];
		pos2.y = item->pos.y_pos - 4096;
		pos2.z = item->pos.z_pos + item->item_flags[1];

		if (GetRandomControl() & 7 && item->item_flags[0])
			TriggerLightning(&pos2, (PHD_VECTOR*)&item->pos, (GetRandomControl() & 0x1F) + 16, RGBA(r, g, b, 32), 0, 48, 3);
		else
			TriggerLightning(&pos2, (PHD_VECTOR*)&item->pos, (GetRandomControl() & 0x1F) + 48, RGBA(r, g, b, 32), 1, 48, 3);

		room_number = lara_item->room_number;

		if (room_number == 87 || room_number == 22 || room_number == 10 || room_number == 15) {
			FlashFadeR = r >> (GlobalCounter & 1 ? 1 : 2);
			FlashFadeG = g >> (GlobalCounter & 1 ? 1 : 2);
			FlashFadeB = b >> (GlobalCounter & 1 ? 1 : 2);
			FlashFader = 32;
		}

		TriggerLightningGlow(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, RGBA(r, g, b, 64));

		if (item->trigger_flags == 2 && !item->item_flags[0]) {
			ExplodeItemNode(&items[item->item_flags[2] & 0xFF], 0, 0, -128);
			KillItem(item->item_flags[2] & 0xFF);
			ExplodeItemNode(&items[item->item_flags[2] >> 8], 0, 0, -128);
			KillItem(item->item_flags[2] >> 8);
			KillItem(item_number);
		} else {
			if (item->trigger_flags == 1 && !lara.burn && !((item->pos.x_pos ^ lara_item->pos.x_pos) & -BLOCK_SIZE) &&
			        !((item->pos.z_pos ^ lara_item->pos.z_pos) & -BLOCK_SIZE) && lara_item->pos.y_pos <= item->pos.y_pos) {
				LaraBurn();
				lara_item->hit_points = 0;
			}
		}
	} else if (!(GetRandomControl() & NGFlepExePatches()->conductor_mask)) {   // 0x3F (0x45651C, log 745)
		SoundEffect(SFX_THUNDER_CRACK, &item->pos, SFX_DEFAULT);
		item->item_flags[0] = (GetRandomControl() & 3) + 4;
		item->item_flags[1] = (GetRandomControl() & 0x3FF) - 0x200;
	}
}

// TRNG "NEW BRIDGES" (manual: from 1.2.2.4). TRNG puts ONE floor and ONE ceiling
// routine on all six bridge slots (log 941): DLL 1.3.0.7 floor 0x1001194a, ceiling
// 0x10011c6a (both 1.3.0.7 builds, da4285a5 and 89e32926); 1.2.2.6 0x10012a68 /
// 0x10012d4b; 1.2.2.7 the same pair around 0x10010a27; Paolone's source (1.3.1.0,
// Oggetti.cpp) ProcMyBridgeFloor / ProcMyBridgeCeiling, the same code (log 1007).
//
// * The slope comes from the SLOT: FLAT 0, TILT1 1, TILT2 2, TILT3 3, TILT4 4
//   clicks across the sector; BRIDGE_CUSTOM alone reads it from the OCB, bits 0..5
//   (the manual: "The Tilt Grade works only for the BRIDGE_CUSTOM object"). The
//   height is y + (tilt * 256 * offset) >> 10 = y + (tilt * offset) >> 2, offset the
//   exe's SubBridgeTilt (GetOffset below).
// * THICKNESS: OCB bits 8..15 in units of 64 (0 means 4 = the stock 256 underside).
//   Coyote Creek 2's water tank is nine BRIDGE_FLATs with OCB 0x2000: thickness
//   32*64 = 2048, so under the tank top the ceiling comes down to the platform floor
//   and the tank interior is solid - that is the tank's wall.
// * ONE test decides floor or ceiling (DLL 0x10011897, IsTestSotto): the point is
//   UNDER the bridge when it is below the bridge's height there - or, without OCB
//   bit 6 (64, "Enable Hanging"), while Lara is jumping up or reaching (anim
//   28 / 75 / 76 / 77 / 79 / 81 or state AS_REACH) from more than 100 below it. The
//   floor applies when the point is not under it, the underside when it is: so
//   without bit 64 Lara can neither catch the bridge's edge nor pass up through it -
//   she meets its underside. (Until log 1007 the port's ceilings had only the
//   height test: a bridge whose top was within reach of a jumping Lara was then
//   neither floor nor ceiling for her.)
// * A SLOPE OF MORE THAN 2 IS A SLIDE (TILT3, TILT4, a BRIDGE_CUSTOM grade of 3 or
//   more), unless OCB bit 7 (128, OCB_BRDG_NO_SLIDING) is set: the floor gives
//   BIG_SLOPE, not an object (OnObject 0), and the exe's floor tilts by the
//   bridge's turn (y_rot 0: X +tilt, 0x8000: X -tilt, 0x4000: Z -tilt, 0xC000:
//   Z +tilt; any other turn none), and raises TRNG's TestBridgeSlide flag
//   (NGBridgeSlide, cleared at GetHeight's start by patch 0x124), from which
//   GetCollisionInfo takes Lara's tilt (patch 0x126) - so she slides as on a steep
//   floor. The exe's X / Z here are its InclinationX (0x7FE0F4, the floordata's LOW
//   byte) and InclinationZ (0x7FE0EC, the high byte): this port's tiltyoff and
//   tiltxoff.
//
// All of it is TRNG's DLL, so it applies ONLY to a TRNG script (log 704). Stock
// tomb4's bridge routines have a fixed 256 underside, no hang rule and no slide:
// The Quest of Gold (own Gold.exe, no NG script) has an OCB-0 BRIDGE_FLAT that Lara
// must catch from a twisting back jump (Portail, room 35, item 86) - the hang rule
// made that edge ungrabbable here while Windows grabs it.
//
// Not reproduced (an error of TRNG, log 1007): its CEILING routine, when it gives
// the underside, also writes TestOverPlatform = 1 and InclinationType = 0 (OnObject,
// height_type) - the floor's bookkeeping, copied. GetCollisionInfo reads
// height_type after GetCeiling, so in TRNG every probe under a bridge reports a flat
// floor type whatever the floor below is.
//
// A slot given these routines by AssignSlot runs them with its own fixed slope here;
// TRNG's switch has no case for such a slot and uses an unset slope.
static int32_t NGBridgeThickness(ITEM_INFO* item) {
	if (!ng_script_is_trng)
		return 256;
	int32_t clicks = (item->trigger_flags >> 8) & 0xff;
	if (clicks == 0)
		clicks = 4;
	return clicks << 6;
}

// The jump half of TRNG's under-the-bridge test: Lara counts as under the bridge
// while she jumps up or reaches from more than 100 below it, unless its OCB has
// "Enable Hanging" (64).
static bool NGBridgeHangRule(ITEM_INFO* item, int32_t level) {
	if (!ng_script_is_trng || item->trigger_flags & 0x40)
		return false;
	int32_t a = lara_item->anim_number;
	if (a == 28 || a == 75 || a == 76 || a == 77 || a == 79 || a == 81 || lara_item->current_anim_state == AS_REACH)
		return lara_item->pos.y_pos - level > 100;
	return false;
}

static void NGBridgeFloorAt(ITEM_INFO* item, int32_t tilt, int32_t level, int32_t y, int32_t* height) {
	if (level < y || NGBridgeHangRule(item, level))
		return;

	*height = level;

	if (ng_script_is_trng && tilt > 2 && !(item->trigger_flags & 0x80)) {
		height_type = BIG_SLOPE;
		tiltxoff = 0;
		tiltyoff = 0;
		OnObject = 0;
		NGBridgeSlide = 1;

		switch ((uint16_t)item->pos.y_rot) {
			case 0x0000:
				tiltyoff = tilt;
				break;
			case 0x8000:
				tiltyoff = -tilt;
				break;
			case 0x4000:
				tiltxoff = -tilt;
				break;
			case 0xC000:
				tiltxoff = tilt;
				break;
		}
	} else {
		height_type = WALL;
		OnObject = 1;
	}
}

static void NGBridgeCeilingAt(ITEM_INFO* item, int32_t level, int32_t y, int32_t* height) {
	if (level < y || NGBridgeHangRule(item, level))
		*height = level + NGBridgeThickness(item);
}

void BridgeFlatFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeFloorAt(item, 0, item->pos.y_pos, y, height);
}

void BridgeFlatCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeCeilingAt(item, item->pos.y_pos, y, height);
}

int32_t GetOffset(ITEM_INFO* item, int32_t x, int32_t z) {
	// The exe NEGATES (0x4553A1, 0x4553C3): on the sector's edge that gives 0
	// where the slope needs 1023. FLEP's "Fix bridge bug" makes both a NOT,
	// which upstream had for every game (log 739).
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

	if (!item->pos.y_rot)
		return (flep->bridge_offset_not_x ? ~x : -x) & 0x3FF;
	else if (item->pos.y_rot == -0x8000)
		return x & 0x3FF;
	else if (item->pos.y_rot == 0x4000)
		return z & 0x3FF;
	else
		return (flep->bridge_offset_not_z ? ~z : -z) & 0x3FF;
}

void BridgeTilt1Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeFloorAt(item, 1, item->pos.y_pos + (GetOffset(item, x, z) >> 2), y, height);
}

void BridgeTilt1Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeCeilingAt(item, item->pos.y_pos + (GetOffset(item, x, z) >> 2), y, height);
}

void BridgeTilt2Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeFloorAt(item, 2, item->pos.y_pos + (GetOffset(item, x, z) >> 1), y, height);
}

void BridgeTilt2Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeCeilingAt(item, item->pos.y_pos + (GetOffset(item, x, z) >> 1), y, height);
}

void BridgeTilt3Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeFloorAt(item, 3, item->pos.y_pos + ((GetOffset(item, x, z) * 3) >> 2), y, height);
}

void BridgeTilt3Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeCeilingAt(item, item->pos.y_pos + ((GetOffset(item, x, z) * 3) >> 2), y, height);
}

void BridgeTilt4Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeFloorAt(item, 4, item->pos.y_pos + GetOffset(item, x, z), y, height);
}

void BridgeTilt4Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	NGBridgeCeilingAt(item, item->pos.y_pos + GetOffset(item, x, z), y, height);
}

// tomb4.exe's OWN bridge routines, without TRNG's rules above - what a slot made a
// bridge by `Enemy=` NEF_SET_AS_BRIDGE_FLAT / _TILT1 / _TILT2 gets (log 941). TRNG's
// slot set-up (kit DLL da4285a5, routine 0x100bbe7f) first gives the six bridge slots
// its own floor / ceiling (0x10002f45 / 0x10001415, at 0x100bc040 and 0x100bc00d), then
// runs AssignSlot (0x100bc42a), and only then the Enemy= loop, which writes the exe's
// addresses: FLAT 0x455340 / 0x455370, TILT1 0x455390 (see mod_config.cpp) /
// 0x455420, TILT2 0x455460 / 0x4554B0. So such a bridge has the fixed 256 underside
// and no hang rule whatever its OCB holds, even when AssignSlot had first copied a
// BRIDGE_FLAT onto the slot. GetOffset is the exe's SubBridgeTilt as FLEP left it.
static void StockBridgeFloorAt(int32_t level, int32_t y, int32_t* height) {
	if (level >= y) {
		*height = level;
		height_type = WALL;
		OnObject = 1;
	}
}

static void StockBridgeCeilingAt(int32_t level, int32_t y, int32_t* height) {
	if (level < y)
		*height = level + 256;
}

void StockBridgeFlatFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeFloorAt(item->pos.y_pos, y, height);
}

void StockBridgeFlatCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeCeilingAt(item->pos.y_pos, y, height);
}

void StockBridgeTilt1Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeFloorAt(item->pos.y_pos + (GetOffset(item, x, z) >> 2), y, height);
}

void StockBridgeTilt1Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeCeilingAt(item->pos.y_pos + (GetOffset(item, x, z) >> 2), y, height);
}

void StockBridgeTilt2Floor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeFloorAt(item->pos.y_pos + (GetOffset(item, x, z) >> 1), y, height);
}

void StockBridgeTilt2Ceiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	StockBridgeCeilingAt(item->pos.y_pos + (GetOffset(item, x, z) >> 1), y, height);
}

// BRIDGE_CUSTOM: the slope is the OCB's "Tilt Grade", bits 0..5 (0-63 clicks across
// the sector) - the one bridge slot that reads it (see the head of the TRNG routines).
void BridgeCustomFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	const int32_t tilt_grade = item->trigger_flags & 0x3F;
	NGBridgeFloorAt(item, tilt_grade, item->pos.y_pos + ((GetOffset(item, x, z) * tilt_grade) >> 2), y, height);
}

void BridgeCustomCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	const int32_t tilt_grade = item->trigger_flags & 0x3F;
	NGBridgeCeilingAt(item, item->pos.y_pos + ((GetOffset(item, x, z) * tilt_grade) >> 2), y, height);
}

void StatuePlinthCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int16_t* bounds;
	int16_t room_number, y_rot;

	item = &items[item_number];

	if (input & IN_ACTION && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && !l->gravity_status &&
	        lara.gun_status == LG_NO_ARMS && !item->trigger_flags && !item->item_flags[0]) {
		if (!item->item_flags[1]) {
			bounds = GetBoundsAccurate(item);
			StatuePlinthBounds[0] = bounds[0];
			StatuePlinthBounds[1] = bounds[1];
			StatuePlinthBounds[4] = bounds[4] - 200;
			StatuePlinthBounds[5] = bounds[4] + 200;
			y_rot = item->pos.y_rot;
			item->pos.y_rot = l->pos.y_rot;

			if (TestLaraPosition(StatuePlinthBounds, item, l)) {
				if (have_i_got_object(PUZZLE_ITEM5)) {
					GLOBAL_enterinventory = PUZZLE_ITEM5;
					item->item_flags[1] = 1;
				}
			}

			item->pos.y_rot = y_rot;
			return;
		}

		if (GLOBAL_inventoryitemchosen == PUZZLE_ITEM5) {
			l->anim_number = LARA_ANIM_PLINTHHI;
			l->frame_number = anims[LARA_ANIM_PLINTHHI].frame_base;
			l->current_anim_state = AS_CONTROLLED;
			lara.gun_status = LG_HANDS_BUSY;
			GLOBAL_inventoryitemchosen = NO_ITEM;
			return;
		}
	} else if (item->item_flags[1]) {
		if (GLOBAL_inventoryitemchosen == PUZZLE_ITEM5) {
			l->anim_number = LARA_ANIM_PLINTHHI;
			l->frame_number = anims[LARA_ANIM_PLINTHHI].frame_base;
			l->current_anim_state = AS_CONTROLLED;
			lara.gun_status = LG_HANDS_BUSY;
			GLOBAL_inventoryitemchosen = NO_ITEM;
			return;
		}
	}

	if (l->anim_number == LARA_ANIM_PLINTHHI && l->frame_number == anims[LARA_ANIM_PLINTHHI].frame_base + 45) {
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
		TestTriggers(trigger_index, true, item->flags & IFL_CODEBITS);
		item->mesh_bits = 255;
		item->item_flags[0] = 1;
		lara.puzzleitems[4]--;
	} else {
		item->item_flags[1] = 0;
		ObjectCollision(item_number, l, coll);
	}
}

void TriggerRopeFlame(PHD_VECTOR* pos) {
	SPARKS* sptr;

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 255;
	sptr->sG = (GetRandomControl() & 0x1F) + 48;
	sptr->sB = 48;
	sptr->dR = (GetRandomControl() & 0x3F) - 64;
	sptr->dG = (GetRandomControl() & 0x3F) + 0x80;
	sptr->dB = 32;
	sptr->FadeToBlack = 4;
	sptr->ColFadeSpeed = (GetRandomControl() & 3) + 4;
	sptr->TransType = 2;
	sptr->Life = (GetRandomControl() & 3) + 24;
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0xF) + pos->x - 8;
	sptr->y = pos->y;
	sptr->z = (GetRandomControl() & 0xF) + pos->z - 8;
	sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Friction = 5;
	sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;

	if (!(GetRandomControl() & 3))
		sptr->Flags |= SF_NOKILL;

	sptr->RotAng = GetRandomControl() & 0xFFF;

	if (GetRandomControl() & 1)
		sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
	else
		sptr->RotAdd = (GetRandomControl() & 0xF) + 16;

	if (GetRandomControl() & 0xF) {
		sptr->Yvel = -24 - (GetRandomControl() & 0xF);
		sptr->Gravity = -24 - (GetRandomControl() & 0x1F);
		sptr->MaxYvel = -16 - (GetRandomControl() & 7);
	} else {
		sptr->Yvel = (GetRandomControl() & 0xF) + 24;
		sptr->MaxYvel = 0;
		sptr->Gravity = (GetRandomControl() & 0x1F) + 24;
	}

	sptr->Scalar = 2;
	sptr->Size = (GetRandomControl() & 0xF) + 96;
	sptr->sSize = sptr->Size;
	sptr->dSize = sptr->Size >> 3;
}

void ControlBurningRope(int16_t item_number) {
	ITEM_INFO* item;
	SPHERE* sphere;
	PHD_VECTOR pos;
	int32_t passes;
	int16_t nmeshes;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	nmeshes = objects[item->object_number].nmeshes - 1;

	if (!(GlobalCounter & 3)) {
		GetSpheres(item, Slist, 1);
		sphere = &Slist[item->item_flags[0] >> 1];

		for (int32_t i = item->item_flags[0]; i < item->item_flags[1]; i++) {
			if (item->mesh_bits & (1 << (i >> 1))) {
				if (i & 1 && GlobalCounter & 4) {
					pos.x = (sphere->x + sphere[1].x) >> 1;
					pos.y = (sphere->y + sphere[1].y) >> 1;
					pos.z = (sphere->z + sphere[1].z) >> 1;
					TriggerRopeFlame(&pos);
				} else if (!(GlobalCounter & 4)) {
					pos.x = sphere->x;
					pos.y = sphere->y;
					pos.z = sphere->z;
					TriggerRopeFlame(&pos);
				}
			}

			if (i & 1)
				sphere++;
		}

		if (item->item_flags[3]) {
			if (item->item_flags[0] > 1)
				item->item_flags[0]--;

			if (item->item_flags[1] < nmeshes << 1)
				item->item_flags[1]++;
		}
	}

	DebrisFlags = 1;

	if (item->item_flags[3]) {
		item->item_flags[3]--;

		if (!item->item_flags[3]) {
			item->item_flags[1] = item->item_flags[2];
			item->item_flags[0] = item->item_flags[2];
			ExplodeItemNode(item, item->item_flags[2], 0, 0x100);
		}
	} else if (GlobalCounter & 1) {
		passes = 0;

		if (item->item_flags[0] > 0) {
			item->item_flags[0]--;
			ExplodeItemNode(item, item->item_flags[0], 0, 0x100);
		} else
			passes++;

		if (item->item_flags[1] < nmeshes) {
			item->item_flags[1]++;
			ExplodeItemNode(item, item->item_flags[1], 0, 0x100);
		} else
			passes++;

		if (passes == 2) {
			if (gfCurrentLevel != 27)
				TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 1, 0);

			KillItem(item_number);
		}
	}

	DebrisFlags = 0;
}

void BurningRopeCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	SPHERE* sphere;
	PHD_VECTOR pos;
	int32_t nSpheres, dx, dy, dz;

	item = &items[item_number];

	if (item->trigger_flags || !lara.LitTorch)
		return;

	nSpheres = GetSpheres(item, Slist, 1);
	dx = item->pos.x_pos - lara_item->pos.x_pos;
	dy = item->pos.y_pos - lara_item->pos.y_pos;
	dz = item->pos.z_pos - lara_item->pos.z_pos;

	if (dx > 0x1000 || dx < -0x1000 || dy > 0x800 || dy < -0x800 || dz > 0x1000 || dz < -0x1000)
		return;

	pos.x = -(QUARTER_CLICK_SIZE / 2);
	pos.y = QUARTER_CLICK_SIZE;
	pos.z = CLICK_SIZE;
	GetLaraJointPos(&pos, LMX_HAND_L);

	for (int32_t i = 0; i < nSpheres; i++) {
		sphere = &Slist[i];
		dx = abs(sphere->x - pos.x);
		dy = abs(sphere->y - pos.y);
		dz = abs(sphere->z - pos.z);

		if (dx < sphere->r && dy < sphere->r && dz < sphere->r) {
			if (gfCurrentLevel == 27) {
				SoundEffect(SFX_BOULDER_FALL, 0, SFX_DEFAULT);
				TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 1, 0);
			}

			item->trigger_flags = 1;
			item->item_flags[0] = i << 1;
			item->item_flags[1] = i << 1;
			item->item_flags[2] = i;
			item->item_flags[3] = 150;
			AddActiveItem(item_number);
			item->status = ITEM_ACTIVE;
			item->flags |= IFL_CODEBITS;
			return;	// the first node the torch touches (0x455EB0; the decomp went on to the last - log 1057)
		}
	}
}

void ControlWaterfall(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		item->status = ITEM_ACTIVE;

		if (item->trigger_flags == 668)
			SoundEffect(SFX_SAND_LOOP, &item->pos, SFX_DEFAULT);
		else if (item->trigger_flags == 777)
			SoundEffect(SFX_WATERFALL_LOOP, &item->pos, SFX_DEFAULT);
	} else {
		if (item->trigger_flags == 2 || item->trigger_flags == 668)
			item->status = ITEM_INVISIBLE;
	}
}

// Customize=CUST_WATERFALL_SPEED (log 782). tomb4 moves the waterfall texture
// 7 texels up a frame (`add eax, -7` at 0x4558BA, inside a 64-texel wrap).
// TRNG keeps one BYTE per level (cust block +0xd27, default 0xf9) and writes
// it into that operand at every level load (0x100ba36d); its reader
// (0x10069eaa) stores the LOW BYTE of the script word whatever it is - so an
// IGNORE in the script is 0xff, a crawl of one texel a frame, and not "the
// default". Shadow of Darkness' second level and ABC's fifth have exactly that.
static int8_t ng_waterfall_speed[MAX_NG_LEVELS];
static bool ng_waterfall_speed_ready = false;

void NGSetWaterfallSpeed(int32_t level, uint16_t pixel_scroll) {
	if (!ng_waterfall_speed_ready) {
		memset(ng_waterfall_speed, -7, sizeof(ng_waterfall_speed));
		ng_waterfall_speed_ready = true;
	}
	if (level >= 0 && level < MAX_NG_LEVELS) {
		// A [Title] record (level 0) is every level's: the reader writes the byte
		// into the default block too (0x10069ec6, log 900).
		const int32_t last = level == 0 ? MAX_NG_LEVELS : level + 1;
		for (int32_t lvl = level; lvl < last; lvl++) {
			ng_waterfall_speed[lvl] = (int8_t)(pixel_scroll & 0xff);
		}
		if (T4P_GETENV("T4P_DEBUG_LIGHT_OBJECT")) {
			fprintf(stderr, "T4P_DEBUG_LIGHT_OBJECT: level %d waterfall scroll %d a frame (script word %#x)\n", level,
			        (int32_t)ng_waterfall_speed[level], (uint32_t)pixel_scroll);
		}
	}
}

static int32_t NGWaterfallSpeed() {
	if (!ng_script_is_trng || !ng_waterfall_speed_ready || gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS) {
		// The exe's own operand: -7, or what a hand patch made of it (log 784).
		return NGFlepExePatches()->waterfall_scroll;
	}
	return ng_waterfall_speed[gfCurrentLevel];
}

void AnimateWaterfalls() {
	TEXTURESTRUCT* tex;
	OBJECT_INFO* obj;
	float off;
	static int32_t vOff = 0;

	vOff += NGWaterfallSpeed();
	vOff &= 0x3F;
	off = (float)vOff * float(1.0F / 256.0F);

	for (int32_t i = 0; i < 3; i++) {
		obj = &objects[WATERFALL1 + i];

		if (obj->loaded) {
			tex = AnimatingWaterfalls[i];
			tex->v1 = AnimatingWaterfallsV[i] + off;
			tex->v2 = AnimatingWaterfallsV[i] + off;
			tex->v3 = AnimatingWaterfallsV[i] + off + 0.25F;
			tex->v4 = AnimatingWaterfallsV[i] + off + 0.25F;

			tex++;
			tex->v1 = AnimatingWaterfallsV[i] + off;
			tex->v2 = AnimatingWaterfallsV[i] + off;
			tex->v3 = AnimatingWaterfallsV[i] + off + 0.25F;
			tex->v4 = AnimatingWaterfallsV[i] + off + 0.25F;
		}
	}
}

void ControlTriggerTriggerer(int16_t item_number) {
	ITEM_INFO* item;
	int16_t* data;

	item = &items[item_number];
	GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &item->room_number), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	data = trigger_index;

	if (data) {
		if ((*data & 0x1F) == LAVA_TYPE) {
			if (*data & 0x8000)
				return;

			data++;
		}

		if ((*data & 0x1F) == CLIMB_TYPE) {
			if (*data & 0x8000)
				return;

			data++;
		}

		if ((*data & 0x1F) == MONKEY_TYPE) {
			if (*data & 0x8000)
				return;

			data++;
		}

		if ((*data & 0x1F) == TRIGTRIGGER_TYPE) {
			if (TriggerActive(item))
				*data |= IFL_TRIGGERED;
			else
				*data &= ~IFL_TRIGGERED;
		}
	}
}

void PoleCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int16_t roty;

	item = &items[item_num];

	if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH ||
	        lara.IsMoving && lara.GeneralPtr == item_num) {
		roty = item->pos.y_rot;
		item->pos.y_rot = l->pos.y_rot;

		if (TestLaraPosition(PoleBounds, item, l)) {
			if (MoveLaraPosition(&PolePos, item, l)) {
				// TRNG's numeric patch 0x118 (the exe's 0x455656): the pole Lara takes hold of
				// from standing is the item she uses - the jumps onto a pole set nothing (log 1206).
				if (ng_script_is_trng)
					NGStoreItemIndexUsedByLara(item_num);
				l->anim_number = LARA_ANIM_STAT2POLE;
				l->frame_number = anims[LARA_ANIM_STAT2POLE].frame_base;
				l->current_anim_state = AS_POLESTAT;
				lara.IsMoving = 0;
				lara.gun_status = LG_HANDS_BUSY;
			} else
				lara.GeneralPtr = item_num;
		} else {
			if (lara.IsMoving && lara.GeneralPtr == item_num) {
				lara.IsMoving = 0;
				lara.gun_status = LG_NO_ARMS;
			}
		}

		item->pos.y_rot = roty;
	} else if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS && l->gravity_status && l->fallspeed > 0 &&
	           (l->current_anim_state == AS_REACH || l->current_anim_state == AS_UPJUMP)) {
		if (TestBoundsCollide(item, l, 100) && TestCollision(item, l)) {
			roty = item->pos.y_rot;
			item->pos.y_rot = l->pos.y_rot;

			if (l->current_anim_state == AS_REACH) {
				PolePosR.y = l->pos.y_pos - item->pos.y_pos + 10;
				l->anim_number = LARA_ANIM_REACH2POLE;
				l->frame_number = anims[LARA_ANIM_REACH2POLE].frame_base;
			} else {
				PolePosR.y = l->pos.y_pos - item->pos.y_pos + 66;
				l->anim_number = LARA_ANIM_JUMP2POLE;
				l->frame_number = anims[LARA_ANIM_JUMP2POLE].frame_base;
			}

			AlignLaraPosition(&PolePosR, item, l);
			l->gravity_status = 0;
			l->fallspeed = 0;
			l->current_anim_state = AS_POLESTAT;
			lara.gun_status = LG_HANDS_BUSY;
			item->pos.y_rot = roty;
		}
	} else {
		if ((l->current_anim_state < AS_POLESTAT || l->current_anim_state > AS_POLERIGHT) && l->current_anim_state != AS_BACKJUMP)
			ObjectCollision(item_num, l, coll);
	}
}

void ControlAnimatingSlots(int16_t item_number) {
	ITEM_INFO* item;
	PHD_VECTOR pos;

	item = &items[item_number];

	if (TriggerActive(item)) {
		item->status = ITEM_ACTIVE;
		AnimateItem(item);

		if (item->trigger_flags == 666) {
			pos.x = 0;
			pos.y = 0;
			pos.z = 0;
			GetJointAbsPosition(item, &pos, 0);
			SoundEffect(SFX_HELICOPTER_LOOP, (PHD_3DPOS*)&pos, SFX_DEFAULT);

			if (item->frame_number == anims[item->anim_number].frame_end)
				item->flags &= ~IFL_CODEBITS;
		}
	} else if (item->trigger_flags == 2)
		item->status = ITEM_INVISIBLE;
}

void SmashObjectControl(int16_t item_number) {
	ITEM_INFO* item;
	int32_t speed;

	item = &items[item_number];

	if (item->flags & IFL_INVISIBLE)
		return;

	if (lara.vehicle != NO_ITEM) {
		if (ItemNearLara(&item->pos, HALF_BLOCK_SIZE))
			SmashObject(item_number);
	} else if (item->touch_bits) {
		item->touch_bits = 0;
		speed = (lara_item->speed * phd_cos(lara_item->pos.y_rot - item->pos.y_rot)) >> W2V_SHIFT;

		if (abs(speed) >= 50)
			SmashObject(item_number);
	}
}

void SmashObject(int16_t item_number) {
	if (item_number >= ITEM_COUNT) {
		platform_fatal_error("SmashObject: item_number out of range!");
		return;
	}

	ITEM_INFO* item;
	ROOM_INFO* r;
	BOX_INFO* box;
	int32_t sector;

	item = &items[item_number];
	r = &room[item->room_number];
	sector = ((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT);
	box = &boxes[r->floor[sector].box];

	if (box->overlap_index & BLOCKABLE) {
		box->overlap_index &= ~BLOCKED;
	}

	SoundEffect(SFX_EXPLOSION1, &item->pos, SFX_DEFAULT);
	SoundEffect(SFX_EXPLOSION2, &item->pos, SFX_DEFAULT);
	item->collidable = 0;
	item->mesh_bits = 0xFFFE;
	ExplodingDeath2(item_number, -1, 0x100);
	item->flags |= IFL_INVISIBLE;

	if (item->status == ITEM_ACTIVE) {
		RemoveActiveItem(item_number);
	}

	item->status = ITEM_DEACTIVATED;
}

void EarthQuake(int16_t item_number) {
	ITEM_INFO* item;
	int32_t pitch;
	int16_t earth_item;

	item = &items[item_number];

	bool quake_running = TriggerActive(item) != 0;

	// TEMP DEBUG (endless-tremor repro): report this object starting and
	// stopping. With OCB 0 it shakes the camera every frame for as long as it
	// stays triggered - it has no self-terminating branch, unlike OCB 888/333
	// below - so a missed untrigger reads as an earthquake that never ends.
	if (T4P_GETENV("T4P_DEBUG_EARTHQUAKE")) {
		static int32_t last_state = -1;
		if (last_state != (int32_t)quake_running) {
			last_state = (int32_t)quake_running;
			fprintf(stderr, "EARTHQUAKE_OBJ: gc=%u item=%d ocb=%d timer=%d -> %s\n",
			        (uint32_t)GlobalCounter, item_number, item->trigger_flags, item->timer,
			        quake_running ? "SHAKING" : "stopped");
			fflush(stderr);
		}
	}

	if (!quake_running)
		return;

	if (item->trigger_flags == 888) {
		camera.bounce = -QUARTER_CLICK_SIZE - (GetRandomControl() & 0x1F);
		SoundEffect(SFX_EARTHQUAKE_LOOP, 0, SFX_DEFAULT);
		item->item_flags[3]++;

		if (item->item_flags[3] > 150) {
			SoundEffect(SFX_DOOR_GEN_THUD, 0, SFX_DEFAULT);
			KillItem(item_number);
		}
	} else if (item->trigger_flags == 333) {
		if (item->item_flags[0] >= 495)
			KillItem(item_number);
		else {
			item->item_flags[0]++;
			SoundEffect(SFX_EARTHQUAKE_LOOP, 0, SFX_DEFAULT);
		}
	} else {
		if (!item->item_flags[1])
			item->item_flags[1] = 100;

		if (!item->item_flags[2]) {
			if (abs(item->item_flags[0] - item->item_flags[1]) < 16) {
				if (item->item_flags[1] == 20) {
					item->item_flags[1] = 100;
					item->item_flags[2] = (GetRandomControl() & 0x7F) + 90;
				} else {
					item->item_flags[1] = 20;
					item->item_flags[2] = (GetRandomControl() & 0x7F) + 30;
				}
			}
		}

		if (item->item_flags[2])
			item->item_flags[2]--;

		if (item->item_flags[0] <= item->item_flags[1])
			item->item_flags[0] += (GetRandomControl() & 7) + 2;
		else
			item->item_flags[0] -= (GetRandomControl() & 7) + 2;

		pitch = (item->item_flags[0] << 16) + 0x1000000;
		SoundEffect(SFX_EARTHQUAKE_LOOP, 0, pitch | SFX_SETPITCH);
		camera.bounce = -item->item_flags[0];

		if (GetRandomControl() < 1024) {
			for (earth_item = room[item->room_number].item_number; earth_item != NO_ITEM; earth_item = item->next_item) {
				item = &items[earth_item];

				if (item->object_number == FLAME_EMITTER && item->status != ITEM_ACTIVE && item->status != ITEM_DEACTIVATED) {
					AddActiveItem(earth_item);
					item->status = ITEM_ACTIVE;
					item->timer = 0;
					item->flags |= IFL_CODEBITS;
					break;
				}
			}
		}
	}
}

#include "../../../tomb4/pch.h"

#include "tightrope.h"

#include "../../../global/types.h"
#include "../../control.h"
#include "../../lara.h"
#include "../../lara_states.h"
#include "../../../specific/input.h"
#include "../../collide.h"
#include "../../../specific/function_stubs.h"
#include "../../delstuff.h"

#include "../../trng/trng.h"
#include "../../trng/trng_script_parser.h"   // ng_script_is_trng

// Imported from Troye's Tomb5 project, then compared routine by routine with
// TRNG 1.3.0.7 (log 832): fall test 0x1001c86f, initialise 0x1001c8ec,
// collision 0x1001c94c, pose 0x1001cb19, walk 0x1001cc39, fall 0x1001cd99.
// What TRNG adds to TR5's rope is the item's OCB, kept from the moment Lara
// steps on (word 0x101933da), and a "keys off" byte (0x101933d8):
//   OCB 0   TR5's rope.
//   OCB 1   hard: a Left or Right pressed in balance makes her lean that way
//           with the keys off; while she leans, at frame 17 of the lean the
//           correcting key must be held and the other not, or the keys go off;
//           the random loss of balance comes twice as often while standing.
//   OCB 2   very hard: the same with the test at frame 13, and twice as often
//           while walking too.
//   OCB 3   impossible: the keys are off from the first step.
//   negative: she rights herself without a key.
// "Keys off" hides Left and Right from every later test until the next rope,
// so the lean runs into the fall. The five bytes are in no savegame chunk of
// TRNG; this port keeps them in its private chunk 0x8464.
// A rope whose item status is not 0 cannot be stepped on - that is how TRNG's
// actions 77 / 78 ("disable / enable tight-rope") work; the Tomb5 code tested
// Lara's gravity flag in that place.

LARA_TIGHTROPE_EXTRASTATE lara_tightrope_extrastate;

static void GetTighRopeFallOff(int32_t chance) {
	if (lara_item->hit_points <= 0 || lara_item->hit_status) {
		lara_item->anim_number = LARA_ANIM_TROPEFALLOFF_L;
		lara_item->frame_number = anims[LARA_ANIM_TROPEFALLOFF_L].frame_base;
		lara_item->current_anim_state = AS_TROPEFALL_L;
		lara_item->goal_anim_state = AS_TROPEFALL_L;
	}

	if (!lara_tightrope_extrastate.TightRopeFall && !(GetRandomControl() & chance)) {
		if (GetRandomControl() & 0xF)
			lara_tightrope_extrastate.TightRopeFall = 1;
		else
			lara_tightrope_extrastate.TightRopeFall = 2;
	}
}

// Left / Right pressed in balance on a hard rope: lean that way, keys off.
static bool TightRopeFutileKey(ITEM_INFO* item) {
	if (item->goal_anim_state == AS_TROPEFALL_L || item->goal_anim_state == AS_TROPEFALL_R)
		return true;

	if (input & IN_LEFT) {
		item->goal_anim_state = AS_TROPEFALL_L;
		lara_tightrope_extrastate.NoKeys = 1;
		return true;
	}

	if (input & IN_RIGHT) {
		item->goal_anim_state = AS_TROPEFALL_R;
		lara_tightrope_extrastate.NoKeys = 1;
		return true;
	}

	return false;
}

static inline int32_t TightRopeInput() {
	return lara_tightrope_extrastate.NoKeys ? input & ~(IN_LEFT | IN_RIGHT) : input;
}

void lara_as_trpose(ITEM_INFO* item, COLL_INFO* coll) {
	// Added to better match TRNG
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	const int16_t ocb = lara_tightrope_extrastate.Ocb;
	int32_t in;

	if (input & IN_LOOK)
		LookUpDown();

	if (!(ocb & 0x80) && ocb != 0 && TightRopeFutileKey(item))
		return;

	GetTighRopeFallOff((ocb & 0xff) ? 63 : 127);

	if (lara_item->current_anim_state == AS_TROPEFALL_L)
		return;

	in = TightRopeInput();

	if (lara_tightrope_extrastate.TightRopeFall) {
		if (GetRandomControl() & 1)
			item->goal_anim_state = AS_TROPEFALL_R;
		else
			item->goal_anim_state = AS_TROPEFALL_L;
	} else if (in & IN_FORWARD)
		item->goal_anim_state = AS_TROPEWALK;
	else if (in & IN_ROLL || in & IN_BACK) {
		if (item->anim_number == LARA_ANIM_TRPOSE) {
			item->current_anim_state = AS_TROPETURN;
			item->anim_number = LARA_ANIM_TROPETURN;
			item->frame_number = anims[LARA_ANIM_TROPETURN].frame_base;
			GetTighRopeFallOff(1);
		}
	}
}

void lara_as_trwalk(ITEM_INFO* item, COLL_INFO* coll) {
	// Added to better match TRNG
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	const int16_t ocb = lara_tightrope_extrastate.Ocb;
	FLOOR_INFO* floor;
	int32_t in;
	int16_t room_number;

	if (lara_tightrope_extrastate.TightRopeOnCount)
		lara_tightrope_extrastate.TightRopeOnCount--;
	else if (lara_tightrope_extrastate.TightRopeOff) {
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

		if (GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) == item->pos.y_pos) {
			lara_tightrope_extrastate.TightRopeOff = 0;
			item->goal_anim_state = AS_TROPEGETOFF;
		}
	} else {
		if (ocb > 0 && TightRopeFutileKey(item))
			return;

		GetTighRopeFallOff((int8_t)(ocb & 0xff) > 1 ? 63 : 127);
	}

	if (lara_item->current_anim_state != AS_TROPEFALL_L) {
		in = TightRopeInput();

		if (in & IN_LOOK)
			LookUpDown();

		if (item->goal_anim_state != AS_TROPEGETOFF &&
		        (lara_tightrope_extrastate.TightRopeFall || (in & (IN_BACK | IN_ROLL) || !(in & IN_FORWARD)) && !lara_tightrope_extrastate.TightRopeOnCount && !lara_tightrope_extrastate.TightRopeOff))
			item->goal_anim_state = AS_TROPEPOSE;
	}
}

void lara_as_trfall(ITEM_INFO* item, COLL_INFO* coll) {
	// Added to better match TRNG
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	const int16_t ocb = lara_tightrope_extrastate.Ocb;
	PHD_VECTOR pos;
	int32_t UndoInput, WrongInput, UndoAnim, UndoFrame, in;

	if (item->anim_number == LARA_ANIM_TROPEFALLOFF_L || item->anim_number == LARA_ANIM_TROPEFALLOFF_R) {
		if (item->frame_number == anims[item->anim_number].frame_end) {
			pos.x = 0;
			pos.y = 0;
			pos.z = 0;
			GetLaraJointPos(&pos, LMX_FOOT_R);
			item->pos.x_pos = pos.x;
			item->pos.y_pos = pos.y + 75;
			item->pos.z_pos = pos.z;
			item->goal_anim_state = AS_FASTFALL;
			item->current_anim_state = AS_FASTFALL;
			item->anim_number = LARA_ANIM_FASTFALL;
			item->frame_number = anims[LARA_ANIM_FASTFALL].frame_base;
			item->fallspeed = 81;
			lara.gun_status = LG_NO_ARMS;
		}

		return;
	}

	if (lara_tightrope_extrastate.TightRopeOnCount)
		lara_tightrope_extrastate.TightRopeOnCount--;

	if (item->anim_number == LARA_ANIM_TROPEFALL_L) {
		UndoInput = IN_RIGHT;
		WrongInput = IN_LEFT;
		UndoAnim = LARA_ANIM_TROPEUNDO_L;
	} else if (item->anim_number == LARA_ANIM_TROPEFALL_R) {
		UndoInput = IN_LEFT;
		WrongInput = IN_RIGHT;
		UndoAnim = LARA_ANIM_TROPEUNDO_R;
	} else
		return;

	// The hard ropes' moment of truth: at one frame of the lean (17 with OCB 1,
	// 13 otherwise) the correcting key must be down and the other up.
	if (ocb > 0 && !lara_tightrope_extrastate.NoKeys &&
	        item->frame_number - anims[item->anim_number].frame_base == (ocb == 1 ? 17 : 13) &&
	        ((input & WrongInput) || !(input & UndoInput))) {
		item->goal_anim_state = item->anim_number == LARA_ANIM_TROPEFALL_L ? AS_TROPEFALL_L : AS_TROPEFALL_R;
		lara_tightrope_extrastate.NoKeys = 1;
		return;
	}

	UndoFrame = anims[item->anim_number].frame_end + anims[UndoAnim].frame_base - item->frame_number;
	in = TightRopeInput();

	if ((ocb < 0 || in & UndoInput) && !lara_tightrope_extrastate.TightRopeOnCount) {
		item->anim_number = (int16_t)UndoAnim;
		item->frame_number = (int16_t)UndoFrame;
		item->current_anim_state = AS_TROPEUNDOFALL;
		item->goal_anim_state = AS_TROPEPOSE;
		lara_tightrope_extrastate.TightRopeFall--;
	} else if (in & WrongInput && lara_tightrope_extrastate.TightRopeOnCount < 10)
		lara_tightrope_extrastate.TightRopeOnCount += (GetRandomControl() & 3) + 2;
}

static int16_t TightRopeBounds[12] = { -256, 256, 0, 0, -256, 256, -1820, 1820, -5460, 5460, -1820, 1820 };
static PHD_VECTOR TightRopePos = { 0, 0, 0 };

void InitialiseTightRope(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (!item->pos.y_rot)
		item->pos.z_pos -= CLICK_SIZE;
	else if (item->pos.y_rot == 0x4000)
		item->pos.x_pos -= CLICK_SIZE;
	else if (item->pos.y_rot == -0x4000)
		item->pos.x_pos += CLICK_SIZE;
	else if (item->pos.y_rot == -0x8000)
		item->pos.z_pos += CLICK_SIZE;
}

void TightRopeCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;

	item = &items[item_num];

	if (input & IN_ACTION && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && item->status == 0 &&
	        lara.gun_status == LG_NO_ARMS || lara.IsMoving && lara.GeneralPtr == item_num) {
		item->pos.y_rot += 0x8000;

		if (TestLaraPosition(TightRopeBounds, item, l)) {
			if (MoveLaraPosition(&TightRopePos, item, l)) {
				l->current_anim_state = AS_TROPEGETON;
				l->anim_number = LARA_ANIM_TROPEGETON;
				l->frame_number = anims[LARA_ANIM_TROPEGETON].frame_base;
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_y_rot = 0;
				lara.torso_z_rot = 0;
				lara_tightrope_extrastate.TightRopeOnCount = 60;
				lara_tightrope_extrastate.TightRopeOff = 0;
				lara_tightrope_extrastate.TightRopeFall = 0;
				lara_tightrope_extrastate.Ocb = ng_script_is_trng ? item->trigger_flags : 0;
				lara_tightrope_extrastate.NoKeys = lara_tightrope_extrastate.Ocb == 3;

				if (T4P_GETENV("T4P_DEBUG_TIGHTROPE")) {
					fprintf(stderr, "TIGHTROPE: on rope item %d, ocb %d, keys %s\n", (int32_t)item_num,
					        (int32_t)lara_tightrope_extrastate.Ocb, lara_tightrope_extrastate.NoKeys ? "off" : "on");
					fflush(stderr);
				}
			} else
				lara.GeneralPtr = item_num;
		} else if (lara.IsMoving && lara.GeneralPtr == item_num)
			lara.IsMoving = 0;

		item->pos.y_rot += 0x8000;
	} else if (l->current_anim_state == AS_TROPEWALK && l->goal_anim_state != AS_TROPEGETOFF && !lara_tightrope_extrastate.TightRopeOff &&
	           item->pos.y_rot == l->pos.y_rot && ((abs(item->pos.x_pos - l->pos.x_pos) + abs(item->pos.z_pos - l->pos.z_pos)) < (HALF_BLOCK_SIZE + HALF_CLICK_SIZE)))
		lara_tightrope_extrastate.TightRopeOff = 1;
}

void SetupLaraTightropeExtraState() {
	lara_tightrope_extrastate.TightRopeFall = 0;
	lara_tightrope_extrastate.TightRopeOff = 0;
	lara_tightrope_extrastate.TightRopeOnCount = 0;
	lara_tightrope_extrastate.Ocb = 0;
	lara_tightrope_extrastate.NoKeys = 0;
}
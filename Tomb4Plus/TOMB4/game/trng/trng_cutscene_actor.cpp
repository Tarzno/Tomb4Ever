#include "../../tomb4/pch.h"

#include "trng_cutscene_actor.h"
#include "trng_action.h"

#include "trng.h"
#include "trng_cutscene_camera.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"

#include "../control.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../lot.h"
#include "../objects.h"
#include "../objects/creatures/voncroy.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/mod_config.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

#include <vector>

namespace {

int16_t basic_collision[NG_MAX_BASIC_COLLISIONS];
int32_t basic_collision_count = 0;
int16_t actors[NG_MAX_ACTORS];   // StrBaseSaveActors, by item where TRNG has the slot
int32_t actor_count = 0;
int16_t taken_out[NG_MAX_ACTORS];   // by action 86 (E)=1 in the frame taken_out_frame
int32_t taken_out_count = 0;
uint32_t taken_out_frame = 0;
bool said_no_leading_actor = false;

// Parameters=PARAM_SWAP_ANIMATIONS, of all levels.
struct AnimSwapRecord {
	int32_t level;
	int16_t id;
	uint16_t source, target;
	int16_t count;
};
std::vector<AnimSwapRecord> anim_swap_records;

// What 393 has exchanged in this level, in the order it was done.
struct AnimSwap {
	int16_t id;
	uint16_t slot;
};
AnimSwap anim_swaps[NG_MAX_ANIM_SWAPS];
int32_t anim_swap_count = 0;
uint32_t anim_swap_serial = 0;
// Every animation's first frame as the level file has it, taken at the level's first exchange; empty before.
std::vector<int16_t> own_first_frame;

// What 397 and 398 have changed about Von Croy's meshes, in order: `other_slot` is the slot his mesh `mesh`
// was exchanged with, or one of the two hands.
const int32_t VON_CROY_RIGHT_HAND = 18;
const uint16_t HAND_EMPTY = 0xfffe;
const uint16_t HAND_WITH_KNIFE = 0xfffd;
struct VonCroyChange {
	uint16_t mesh;
	uint16_t other_slot;
};
VonCroyChange von_croy_changes[NG_MAX_VON_CROY_CHANGES];
int32_t von_croy_change_count = 0;
int32_t von_croy_mode = -1;   // 398's, -1 = the level's own
int16_t* von_croy_empty_hand = nullptr;   // as the level's setup left them (0x100bbef7 / 0x100bbf15)
int16_t* von_croy_knife_hand = nullptr;

// GetBestFrame's bounding box, the fields the routine reads.
const int32_t BOUNDS_MIN_Y = 2;
const int32_t BOUNDS_MAX_Y = 3;
const int32_t BOUNDS_MAX_Z = 5;

const int32_t ACTOR_GRAVITY = 5;
const int32_t ACTOR_FIRST_FALLSPEED = 30;
const int32_t ACTOR_MAX_FALLSPEED = 128;
// How many of an object's animations TrovaAnimazioneStop looks at (0x100bf935).
const int32_t STANDING_ANIMATION_SEARCH = 32;

// T4P_DEBUG_ACTOR=1: the list's changes, one line a frame for each actor with a basic collision, every
// heavy trigger the leading actor (or a flagged slot) stands on.
bool ActorTrace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_ACTOR") != nullptr;
	return on;
}

int32_t FindBasicCollision(int16_t item_number) {
	for (int32_t i = 0; i < basic_collision_count; i++) {
		if (basic_collision[i] == item_number)
			return i;
	}
	return -1;
}

int32_t FindActor(int16_t item_number) {
	for (int32_t i = 0; i < actor_count; i++) {
		if (actors[i] == item_number)
			return i;
	}
	return -1;
}

bool StandingAnimation(int32_t anim_number) {
	return anims[anim_number].velocity == 0 && anims[anim_number].acceleration == 0;
}

// TrovaAnimazioneStop (0x100bf90e): the object's first animation without speed and acceleration, else its
// first one. CORRECTED (the port's ruling, log 1237): TRNG looks at 32 animations from the object's first
// whatever the object has, so one without a standing animation took the next object's.
int32_t FindStandingAnimation(int32_t slot) {
	int32_t count = T4PlusObjectAnimCount(slot);
	if (count > STANDING_ANIMATION_SEARCH)
		count = STANDING_ANIMATION_SEARCH;
	for (int32_t i = 0; i < count; i++) {
		if (StandingAnimation(objects[slot].anim_index + i))
			return i;
	}
	return 0;
}

bool RoomExists(const ITEM_INFO* item) {
	return item->room_number >= 0 && item->room_number < number_rooms;
}

// SetAsActor (0x1003bb05). TRNG puts the animating control routine (0x4554F0) in the SLOT, so every object
// of the slot becomes an actor with the one that was named - the other guards stop thinking, and one that
// walks goes on through the walls. CORRECTED (the port's ruling, log 1238): the named one only.
void SetAsActor(int16_t item_number, bool initialise) {
	ITEM_INFO* item = &items[item_number];

	if (FindActor(item_number) < 0) {
		if (actor_count >= NG_MAX_ACTORS) {
			NGLog(NG_LOG_TYPE_ERROR, "ERROR: more than %d cutscene actors (action 86)", NG_MAX_ACTORS);
			return;
		}
		actors[actor_count++] = item_number;
	}

	if (initialise) {
		NGSetItemAnimation((uint16_t)item_number, (uint32_t)FindStandingAnimation(item->object_number), true, false, false, true);
		item->goal_anim_state = item->current_anim_state;
	}

	// CORRECTED (same ruling): TRNG does not look whether the actor has a role, so one that action 87 had
	// named leading actor became the extra one as well.
	const int16_t leading = NGCutsceneActorItem(0);
	const int16_t extra = NGCutsceneActorItem(1);
	if (leading != item_number && extra != item_number) {
		if (leading == NO_ITEM)
			NGSetCutsceneActor(item_number, 0);
		else if (extra == NO_ITEM)
			NGSetCutsceneActor(item_number, 1);
	}
}

// RestoreActor (0x1003bc73): the AI, the basic collision and the role. CORRECTED (same ruling): TRNG takes
// the role away only from an actor that had a basic collision.
void RestoreActor(int16_t item_number) {
	const int32_t place = FindActor(item_number);
	if (place >= 0)
		actors[place] = actors[--actor_count];

	const int32_t collision = FindBasicCollision(item_number);
	if (collision >= 0)
		basic_collision[collision] = basic_collision[--basic_collision_count];

	for (int32_t role = 0; role < 2; role++) {
		if (NGCutsceneActorItem(role) == item_number)
			NGSetCutsceneActor(NO_ITEM, role);
	}
}

// An enemy in the level thinks with one of the five AI records. While it is an actor another enemy may get
// its record (EnableBaddieAI makes the loser invisible - and the animating control shows it again), and its
// own control then reads a record that is not there: TRNG crashes. The game's own way out, for an enemy that
// came without one, is CreatureActive's: invisible until a record is free.
void FindRecordForEnemy(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	if (!objects[item->object_number].intelligent || !item->active || item->data || (item->flags & IFL_CLEARBODY))
		return;
	item->status = EnableBaddieAI(item_number, 0) ? ITEM_ACTIVE : ITEM_INVISIBLE;
}

// RimuoviNemico (0x1003bdc2): gone without a death; the one-shot flag keeps every trigger from bringing it
// back.
void TakeOutEnemy(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	item->status = ITEM_INVISIBLE;
	RemoveActiveItem(item_number);
	if (objects[item->object_number].intelligent)   // elsewhere `data` is no AI record
		DisableBaddieAI(item_number);
	item->flags |= IFL_INVISIBLE;

	if (taken_out_frame != (uint32_t)GlobalCounter) {
		taken_out_frame = (uint32_t)GlobalCounter;
		taken_out_count = 0;
	}
	if (taken_out_count < NG_MAX_ACTORS)
		taken_out[taken_out_count++] = item_number;
}

// RipristinaNemico (0x1003be23).
void BringBackEnemy(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	item->status = ITEM_INACTIVE;
	item->flags &= ~IFL_INVISIBLE;
	AddActiveItem(item_number);
	if (objects[item->object_number].intelligent)
		EnableBaddieAI(item_number, 0);
}

static_assert(VON_CROY == 39 && MESHSWAP1 == 417 && ANIMATING1 == 427, "flipeffect 397 counts in the exe's slots");

const AnimSwapRecord* FindAnimSwapRecord(int32_t id) {
	for (int32_t i = (int32_t)anim_swap_records.size() - 1; i >= 0; i--) {
		if (anim_swap_records[i].level == (int32_t)gfCurrentLevel && anim_swap_records[i].id == id)
			return &anim_swap_records[i];
	}
	return nullptr;
}

bool SlotLoaded(int32_t slot) {
	return slot >= 0 && slot < NUMBER_OBJECTS && objects[slot].loaded;
}

// For the trace: one number for the order of the whole animation table.
uint32_t AnimTableSum() {
	uint32_t sum = 2166136261u;
	for (int32_t i = 0; i < num_anims; i++)
		sum = (sum ^ (uint16_t)anims[i].frame_base) * 16777619u;
	return sum;
}

// SwapAnimations (0x1007e814). `carry`: an object that is playing one of the animations goes with it.
// CORRECTED (the port's ruling, log 1241): TRNG leaves it on its number, where its frame belongs to neither
// the new animation's frames nor its length - the body is drawn from some other animation's frames, or the
// movement breaks off. Here the movement plays to its end, and the new one shows when it starts next.
// `backwards` undoes an exchange whose two rows overlap; for any other it is the same thing.
void ExchangeAnimations(const AnimSwapRecord& record, int32_t slot, bool backwards, bool carry) {
	const int32_t first = objects[slot].anim_index;
	const int32_t count = record.count < num_anims ? record.count : num_anims;
	int32_t outside = 0;

	if (own_first_frame.empty()) {
		if (ActorTrace())
			fprintf(stderr, "ACTOR: the level's own animation table: %08x\n", AnimTableSum());
		own_first_frame.resize(num_anims);
		for (int32_t i = 0; i < num_anims; i++)
			own_first_frame[i] = anims[i].frame_base;
	}

	for (int32_t n = 0; n < count; n++) {
		const int32_t i = backwards ? count - 1 - n : n;
		const int32_t a = first + record.source + i;
		const int32_t b = first + record.target + i;
		if (a < 0 || b < 0 || a >= num_anims || b >= num_anims) {   // TRNG: whatever lies behind the table
			outside++;
			continue;
		}
		if (a == b)
			continue;
		const ANIM_STRUCT held = anims[a];
		anims[a] = anims[b];
		anims[b] = held;

		if (!carry)
			continue;
		for (int32_t item_number = 0; item_number < ITEM_COUNT; item_number++) {
			ITEM_INFO* item = &items[item_number];
			if (item->anim_number == a)
				item->anim_number = (int16_t)b;
			else if (item->anim_number == b)
				item->anim_number = (int16_t)a;
		}
	}
	anim_swap_serial++;

	if (outside)
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_SWAP_ANIMATIONS,%d: %d of %d animations of slot %d lie outside the level's table",
		      (int32_t)record.id, outside, count, slot);
	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u slot %d: animations %d-%d and %d-%d changed places (record %d%s%s), table %08x\n", (uint32_t)GlobalCounter,
		        slot, (int32_t)record.source, record.source + count - 1, (int32_t)record.target, record.target + count - 1,
		        (int32_t)record.id, backwards ? ", taken back" : "", carry ? "" : ", from the save", AnimTableSum());
		fflush(stderr);
	}
}

// Do two exchanges have an animation in common? Then their order counts.
bool AnimSwapsTouch(const AnimSwapRecord& r, int32_t slot, const AnimSwapRecord& other, int32_t other_slot) {
	const int32_t mine[2] = { objects[slot].anim_index + r.source, objects[slot].anim_index + r.target };
	const int32_t theirs[2] = { objects[other_slot].anim_index + other.source, objects[other_slot].anim_index + other.target };
	for (int32_t a : mine) {
		for (int32_t b : theirs) {
			if (a < b + other.count && b < a + r.count)
				return true;
		}
	}
	return false;
}

// SalvaSwapAnim (0x1009cff0): an exchange made twice is none, so it leaves the list. CORRECTED: TRNG takes it
// out wherever it stands; when an exchange made in between shares an animation with it the two do not cancel
// out, and the list must say what was done.
void NoteAnimSwap(const AnimSwapRecord& record, int32_t slot) {
	const int32_t between = record.source > record.target ? record.source - record.target : record.target - record.source;
	for (int32_t i = anim_swap_count - 1; i >= 0 && between >= record.count; i--) {
		if (anim_swaps[i].id == record.id && anim_swaps[i].slot == slot) {
			for (anim_swap_count--; i < anim_swap_count; i++)
				anim_swaps[i] = anim_swaps[i + 1];
			return;
		}
		const AnimSwapRecord* other = FindAnimSwapRecord(anim_swaps[i].id);
		if (other && AnimSwapsTouch(record, slot, *other, anim_swaps[i].slot))
			break;
	}
	if (anim_swap_count >= NG_MAX_ANIM_SWAPS) {   // TRNG writes on behind its list
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 393: more than %d exchanges of animations in force - this one is not kept", NG_MAX_ANIM_SWAPS);
		return;
	}
	anim_swaps[anim_swap_count++] = { record.id, (uint16_t)slot };
}

// Is the object in Von Croy's slot Von Croy? AssignSlot or a plugin can have put something else there (TRBiohazard's
// is a mummy), which his routines and his hand would not fit; TRNG does not look.
bool IsVonCroy(const char* flipeffect) {
	const bool is = SlotLoaded(VON_CROY) && (objects[VON_CROY].control == VoncroyControl || objects[VON_CROY].control == VoncroyRaceControl);
	if (!is)
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %s: this level has no Von Croy - nothing done", flipeffect);
	return is;
}

// One change of his meshes. False when it cannot be made.
bool ChangeVonCroyMesh(int32_t mesh, uint16_t other_slot) {
	if (!SlotLoaded(VON_CROY) || mesh < 0 || mesh >= objects[VON_CROY].nmeshes)
		return false;
	int16_t** mine = &meshes[objects[VON_CROY].mesh_index + mesh * 2];

	if (other_slot == HAND_EMPTY || other_slot == HAND_WITH_KNIFE) {
		// The entry that shows while the knife is put away (meshswap_meshbits bit 18).
		int16_t* hand = other_slot == HAND_EMPTY ? von_croy_empty_hand : von_croy_knife_hand;
		if (mesh != VON_CROY_RIGHT_HAND || !hand)
			return false;
		mine[1] = hand;
		return true;
	}

	if (!SlotLoaded(other_slot) || mesh >= objects[other_slot].nmeshes)
		return false;
	int16_t** theirs = &meshes[objects[other_slot].mesh_index + mesh * 2];
	for (int32_t i = 0; i < 2; i++) {
		int16_t* held = mine[i];
		mine[i] = theirs[i];
		theirs[i] = held;
	}
	return true;
}

// The list the savegame gets, as short as it can be: an exchange made twice is none, a hand replaces the hand
// before it - unless a change of the same mesh lies between.
void NoteVonCroyChange(uint16_t mesh, uint16_t other_slot) {
	const bool hand = other_slot == HAND_EMPTY || other_slot == HAND_WITH_KNIFE;
	for (int32_t i = von_croy_change_count - 1; i >= 0; i--) {
		VonCroyChange& change = von_croy_changes[i];
		if (change.mesh != mesh)
			continue;
		if (hand && (change.other_slot == HAND_EMPTY || change.other_slot == HAND_WITH_KNIFE)) {
			change.other_slot = other_slot;
			return;
		}
		if (!hand && change.other_slot == other_slot) {
			for (von_croy_change_count--; i < von_croy_change_count; i++)
				von_croy_changes[i] = von_croy_changes[i + 1];
			return;
		}
		break;
	}
	if (von_croy_change_count >= NG_MAX_VON_CROY_CHANGES) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffects 397 / 398: more than %d changes of Von Croy's meshes - this one is not saved", NG_MAX_VON_CROY_CHANGES);
		return;
	}
	von_croy_changes[von_croy_change_count++] = { mesh, other_slot };
}

void SetVonCroyMode(int32_t mode) {
	von_croy_mode = mode;
	objects[VON_CROY].control = mode ? VoncroyRaceControl : VoncroyControl;
}

} // namespace

void NGResetCutsceneActors() {
	basic_collision_count = 0;
	actor_count = 0;
	taken_out_count = 0;
	said_no_leading_actor = false;

	// The level's own animations and meshes are in place: nothing is exchanged (0x1006cba8).
	anim_swap_count = 0;
	own_first_frame.clear();
	von_croy_change_count = 0;
	von_croy_mode = -1;
	von_croy_empty_hand = von_croy_knife_hand = nullptr;
	if (SlotLoaded(VON_CROY) && objects[VON_CROY].nmeshes > VON_CROY_RIGHT_HAND) {
		von_croy_knife_hand = meshes[objects[VON_CROY].mesh_index + VON_CROY_RIGHT_HAND * 2];
		von_croy_empty_hand = meshes[objects[VON_CROY].mesh_index + VON_CROY_RIGHT_HAND * 2 + 1];
	}
}

void NGResetAnimSwapParams() {
	anim_swap_records.clear();
}

bool NGRegisterAnimSwapParam(int32_t level, const uint16_t* words, uint32_t word_count) {
	if (word_count < 4) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_SWAP_ANIMATIONS: the record has %u words, 4 needed - dropped (level %d)", word_count, level);
		return false;
	}
	int32_t held = 0;
	for (const AnimSwapRecord& r : anim_swap_records)
		held += r.level == level;
	if (held >= NG_MAX_ANIM_SWAP_RECORDS) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_SWAP_ANIMATIONS: more than %d in one level section, id %u dropped (level %d)",
		      NG_MAX_ANIM_SWAP_RECORDS, words[0], level);
		return false;
	}
	const int16_t id = (int16_t)words[0];
	if (id < 0 || id >= NG_MAX_ANIM_SWAP_RECORDS * 10) {   // TRNG does not test for a negative one
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_SWAP_ANIMATIONS: id %u is out of range (0-%d) - dropped (level %d)",
		      words[0], NG_MAX_ANIM_SWAP_RECORDS * 10 - 1, level);
		return false;
	}
	anim_swap_records.push_back({ level, id, words[1], words[2], (int16_t)words[3] });
	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: level %d Parameters=PARAM_SWAP_ANIMATIONS,%d: from %u and from %u, %d of them\n",
		        level, (int32_t)id, words[1], words[2], (int32_t)(int16_t)words[3]);
		fflush(stderr);
	}
	return true;
}

void NGSwapActorAnimations(int32_t param_id, int32_t who) {
	const int16_t item_number = who == 0 ? lara.item_number : NGCutsceneActorItem(who - 1);
	if (item_number < 0 || item_number >= level_items) {
		// TRNG says so too, then goes on with what stands in memory before the first item.
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 393: %s - nothing exchanged",
		      who == 1 ? "no leading actor" : who == 2 ? "no extra actor" : "(E) names no actor");
		return;
	}
	const AnimSwapRecord* record = FindAnimSwapRecord(param_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 393: no Parameters=PARAM_SWAP_ANIMATIONS record with id %d", param_id);
		return;
	}
	const int32_t slot = items[item_number].object_number;
	NoteAnimSwap(*record, slot);
	ExchangeAnimations(*record, slot, false, true);
}

void NGUndoAnimSwaps() {
	while (anim_swap_count > 0) {
		const AnimSwap& swap = anim_swaps[--anim_swap_count];
		if (const AnimSwapRecord* record = FindAnimSwapRecord(swap.id))
			ExchangeAnimations(*record, swap.slot, true, true);
	}
}

// CORRECTED (the port's ruling, log 1241): TRNG follows the link to the old number, so an exchanged animation
// that starts by a link - and nearly all do - is over at once, or begins among some other animation's frames.
void NGFitLinkedFrame(ITEM_INFO* item) {
	const int32_t anim_number = item->anim_number;
	if (anim_number < 0 || anim_number >= (int32_t)own_first_frame.size())
		return;
	const ANIM_STRUCT& now = anims[anim_number];
	if (now.frame_base == own_first_frame[anim_number])
		return;
	const int32_t frame = now.frame_base + item->frame_number - own_first_frame[anim_number];
	item->frame_number = frame >= now.frame_base && frame <= now.frame_end ? (int16_t)frame : now.frame_base;
}

uint32_t NGAnimSwapSerial() {
	return anim_swap_serial;
}

int32_t NGAnimSwapCount() {
	return anim_swap_count;
}

void NGGetAnimSwap(int32_t index, uint16_t out[2]) {
	out[0] = (uint16_t)anim_swaps[index].id;
	out[1] = anim_swaps[index].slot;
}

// The items of a save are where the exchange left them, so none is carried. CORRECTED (the port's ruling, log
// 1241): TRNG 1.3.0.7 makes the exchanges of a loaded save (0x100d10e3) with the routine that undoes them - the
// last first, and the list is empty afterwards: 394 cannot take them back and the next save has none. Paolone's
// 1.3.1.0 keeps the list.
void NGRestoreAnimSwap(uint16_t param_id, uint16_t slot) {
	const AnimSwapRecord* record = FindAnimSwapRecord((int16_t)param_id);
	if (!record || !SlotLoaded(slot) || anim_swap_count >= NG_MAX_ANIM_SWAPS) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame: an exchange of animations (PARAM_SWAP_ANIMATIONS,%d, slot %u) that this level does not have - left out",
		      (int32_t)(int16_t)param_id, slot);
		return;
	}
	anim_swaps[anim_swap_count++] = { record->id, slot };
	ExchangeAnimations(*record, slot, false, false);
}

void NGSwapVonCroyMesh(int32_t mesh, int32_t list_index) {
	const int32_t other_slot = list_index < 3 ? MESHSWAP1 + list_index : ANIMATING1 + list_index - 3;
	if (!IsVonCroy("397"))
		return;
	if (other_slot == VON_CROY || !ChangeVonCroyMesh(mesh, (uint16_t)other_slot)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 397: Von Croy or slot %d has no mesh %d - nothing exchanged", other_slot, mesh);
		return;
	}
	NoteVonCroyChange((uint16_t)mesh, (uint16_t)other_slot);
	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u Von Croy's mesh %d and slot %d's changed places (%d changes kept)\n", (uint32_t)GlobalCounter,
		        mesh, other_slot, von_croy_change_count);
		fflush(stderr);
	}
}

void NGSetVonCroyData(int32_t what, int32_t value) {
	switch (what) {
		case 0:
			lara.location = (int8_t)value;
			break;
		case 1:
			lara.highest_location = (int8_t)value;
			break;
		case 2:
			lara.locationPad = (int8_t)value;   // Lara's next frame clears it (0x42FE15)
			break;
		case 3:
			if (!IsVonCroy("398"))
				return;
			SetVonCroyMode(value ? 1 : 0);
			break;
		case 4: {
			const uint16_t hand = value ? HAND_WITH_KNIFE : HAND_EMPTY;
			if (!IsVonCroy("398"))
				return;
			if (ChangeVonCroyMesh(VON_CROY_RIGHT_HAND, hand))
				NoteVonCroyChange((uint16_t)VON_CROY_RIGHT_HAND, hand);
			break;
		}
		default:
			return;
	}
	if (ActorTrace()) {
		static const char* const names[] = { "lara.location", "lara.highest_location", "lara.locationPad", "Von Croy's mode", "Von Croy's knife" };
		fprintf(stderr, "ACTOR: gc=%u %s = %d\n", (uint32_t)GlobalCounter, names[what], value);
		fflush(stderr);
	}
}

bool NGIsCutsceneActor(int16_t item_number) {
	return actor_count && FindActor(item_number) >= 0;
}

bool NGCutsceneEnemyTakenOut(int16_t item_number) {
	if (taken_out_count == 0 || taken_out_frame != (uint32_t)GlobalCounter || items[item_number].active)
		return false;
	for (int32_t i = 0; i < taken_out_count; i++) {
		if (taken_out[i] == item_number)
			return true;
	}
	return false;
}

void NGTransformEnemyInActor(int16_t item_number, int32_t mode) {
	if (item_number < 0 || item_number >= level_items || item_number == lara.item_number) {
		NGLog(NG_LOG_TYPE_ERROR, "ERROR: action 86 for item %d - no moveable of this level", (int32_t)item_number);
		return;
	}
	ITEM_INFO* item = &items[item_number];

	switch (mode) {
		case 0:
			NGActivateMoveable(item_number, 0, false);
			SetAsActor(item_number, true);
			break;
		case 1:
			RestoreActor(item_number);
			TakeOutEnemy(item_number);
			break;
		case 2:
			SetAsActor(item_number, true);
			break;
		case 3:
			RestoreActor(item_number);
			FindRecordForEnemy(item_number);
			break;
		case 4:
			SetAsActor(item_number, false);
			break;
		case 5:
			BringBackEnemy(item_number);
			SetAsActor(item_number, true);
			break;
		default:
			break;
	}

	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u action 86 (E)=%d on item %d (slot %d) at %d,%d,%d anim %d status %d flags %#x active %d AI record %s hp %d - %d actors, leading %d, extra %d\n",
		        (uint32_t)GlobalCounter, mode, (int32_t)item_number, (int32_t)item->object_number,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), (int32_t)item->status,
		        (uint32_t)(uint16_t)item->flags, (int32_t)item->active, item->data ? "yes" : "no", (int32_t)item->hit_points,
		        actor_count, (int32_t)NGCutsceneActorItem(0), (int32_t)NGCutsceneActorItem(1));
		fflush(stderr);
	}
}

// CORRECTED (the port's ruling, log 1238): TRNG's list has one item per slot, the first that was made an
// actor, and none for an object that had the animating control already - the others kept their collision
// and their role.
void NGFreeCutsceneActors() {
	const int32_t count = actor_count;
	while (actor_count > 0) {
		const int16_t item_number = actors[actor_count - 1];
		RestoreActor(item_number);
		FindRecordForEnemy(item_number);
	}

	if (count && ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u flipeffect 394 - %d actors are enemies again, leading %d, extra %d, %d with a basic collision\n",
		        (uint32_t)GlobalCounter, count, (int32_t)NGCutsceneActorItem(0), (int32_t)NGCutsceneActorItem(1), basic_collision_count);
		fflush(stderr);
	}
}

void NGSetActorBasicCollision(int16_t item_number, int32_t mode) {
	const int32_t place = FindBasicCollision(item_number);

	if (mode == 0) {
		if (place < 0) {
			if (basic_collision_count >= NG_MAX_BASIC_COLLISIONS) {
				NGLog(NG_LOG_TYPE_ERROR, "ERROR reached max number of actor whom add Basic Collision");
				return;
			}
			basic_collision[basic_collision_count++] = item_number;
			// The actor is saved where it stands (chunk 0x8006) - an object's animation moves it
			// without a word to anyone, and the classic record of an ANIMATING has no place.
			NGAddItemMoved(item_number);
		}
	} else if (mode == 1) {
		if (place >= 0)
			basic_collision[place] = basic_collision[--basic_collision_count];
	}

	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u action 88 (E)=%d on item %d (slot %d) - %d with a basic collision\n",
		        (uint32_t)GlobalCounter, mode, (int32_t)item_number, (int32_t)items[item_number].object_number, basic_collision_count);
		fflush(stderr);
	}
}

// GestioneBasicCollision, 0x100bf97f. Four errors of the original are corrected by the port's ruling (log
// 1237), each marked below; the rest is its routine step by step - its own gravity (30, then +5 a frame up
// to 128), a floor of any height climbed at once, and a wall asked for only straight ahead, at the box's
// front edge.
void NGActorBasicCollision(int16_t item_number) {
	if (basic_collision_count == 0 || FindBasicCollision(item_number) < 0)
		return;

	ITEM_INFO* item = &items[item_number];
	if (!RoomExists(item))
		return;

	const int16_t* bounds = GetBestFrame(item);
	const int32_t old_y = item->pos.y_pos;
	bool moved = false;
	bool wall = false;

	if (item->fallspeed) {
		item->pos.y_pos += item->fallspeed;
		item->fallspeed += ACTOR_GRAVITY;
		if (item->fallspeed > ACTOR_MAX_FALLSPEED)
			item->fallspeed = ACTOR_MAX_FALLSPEED;
		moved = true;
	}

	const int32_t top = item->pos.y_pos + bounds[BOUNDS_MIN_Y];
	// Only a rolling ball's origin is not at its feet.
	const int32_t feet = item->object_number == ROLLINGBALL ? bounds[BOUNDS_MAX_Y] : 0;
	const int32_t bottom = item->pos.y_pos + feet;

	int32_t dx, dz;
	NGCircularOffset((uint16_t)item->pos.y_rot, bounds[BOUNDS_MAX_Z], &dx, &dz);
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos + dx, item->pos.y_pos, item->pos.z_pos + dz, &room_number);

	// Backwards away from the wall it faces, an actor is not stopped (TRNG pushes it into the wall there:
	// its step back is three times the NEGATIVE speed).
	if (GetHeight(floor, item->pos.x_pos + dx, item->pos.y_pos, item->pos.z_pos + dz) == NO_HEIGHT && item->speed >= 0) {
		wall = true;
		if (item->speed) {
			NGCircularOffset((uint16_t)(item->pos.y_rot - 0x7fff), item->speed * 3, &dx, &dz);
			item->pos.x_pos += dx;
			item->pos.z_pos += dz;
			NGRehomeItem(item_number, 0);
		}
		// CORRECTED: TRNG starts the standing animation again in every frame at the wall, so the actor
		// stays on its first frame and no other animation ever gets going. Here only one that walks is
		// replaced.
		if (!StandingAnimation(item->anim_number)) {
			NGSetItemAnimation((uint16_t)item_number, (uint32_t)FindStandingAnimation(item->object_number), true, false, false, true);
			item->goal_anim_state = item->current_anim_state;
		}
		item->speed = 0;
		// CORRECTED: TRNG returns here, so an actor that falls with a wall before it passes the floor
		// and is never seen again.
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (height == NO_HEIGHT) {
		// Inside a wall there is nothing to stand on: TRNG's test would put the actor at -32512.
		item->pos.y_pos = old_y;
		item->fallspeed = 0;
	} else {
		item->floor = height;

		if (bottom > height) {
			item->fallspeed = 0;
			item->pos.y_pos = height - feet;
			moved = true;
		}
		if (bottom == height)
			item->fallspeed = 0;
		if (bottom < height && item->fallspeed == 0)
			item->fallspeed = ACTOR_FIRST_FALLSPEED;

		const int32_t ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
		if (top < ceiling) {
			item->pos.y_pos = ceiling - bounds[BOUNDS_MIN_Y];
			moved = true;
		}

		if (moved)
			NGRehomeItem(item_number, 0);
	}

	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u item %d at %d,%d,%d room %d floor %d fallspeed %d speed %d anim %d frame %d%s\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, height, (int32_t)item->fallspeed, (int32_t)item->speed,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), wall ? " WALL" : "");
		fflush(stderr);
	}
}

// 0x100bfea9 (every Enemy= slot with NEF_EASY_HEAVY_ENABLING, 0x0100) and 0x100bff97 (the leading actor,
// unless the flag already did it): TestTriggers(floor data under the item, heavy, 0).
//
// The manual on the flag: "This flag gives the current enemy the ability to enable heavy triggers. By
// default only some moveables enable heavy triggers and it is necessary to place an AI_ object in the
// target sector with the heavy trigger to enable it." So it removes vanilla's precondition, not the
// mechanism. From log 507 to 1237 the port did this after the item loop: the item the triggers then named as the
// one that set them off was the loop's last, and the third argument was the item's code bits, with which an
// enemy worked a HEAVYSWITCH - TRNG passes 0, and such a trigger wants a pushable or a shot object.
//
// heavy = true, so this cannot repeat log 476: TestTriggers' reset of Lara's flags is gated on !heavy.
bool NGActorHeavyTriggers(int16_t item_number) {
	static const bool easy_off = T4P_GETENV("T4P_DEBUG_NO_EASY_HEAVY") != nullptr;

	ITEM_INFO* item = &items[item_number];
	const bool easy = !easy_off && (get_game_mod_level_object_customization_for_slot(gfCurrentLevel, item->object_number)->nef_flags & NEF_EASY_HEAVY_ENABLING);
	if (!easy && item_number != NGCutsceneActorItem(0))
		return true;
	if (!RoomExists(item))
		return true;

	// GetHeight is what publishes `trigger_index`; the height itself is not used.
	int16_t room_number = item->room_number;
	GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
	          item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (T4P_GETENV("T4P_DEBUG_EASY_HEAVY") || (trigger_index && ActorTrace())) {
		fprintf(stderr, "EASYHEAVY: gc=%u item=%d obj=%d%s pos=(%d,%d,%d) room=%d(->%d) trigger_index=%p\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->object_number, easy ? "" : " (leading actor)",
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)room_number, (void*)trigger_index);
		fflush(stderr);
	}

	const bool was_active = item->active;
	TestTriggers(trigger_index, true, 0);
	return !(was_active && !item->active);
}

int32_t NGLeadingActorDistanceCondition(uint16_t condition_number, int32_t distance) {
	const int16_t item_number = NGCutsceneActorItem(0);
	if (item_number == NO_ITEM) {
		// TRNG logs this each time it is asked - every frame, for a GlobalTrigger.
		if (!said_no_leading_actor) {
			said_no_leading_actor = true;
			NGLog(NG_LOG_TYPE_ERROR, "ERROR: Leading actor not yet set (condition %u)", (uint32_t)condition_number);
		}
		return 0;
	}

	ITEM_INFO* item = &items[item_number];
	if (!RoomExists(item))
		return 0;

	int16_t room_number = item->room_number;
	int32_t measured;
	if (condition_number == 88 || condition_number == 89) {
		// While the floor is read no other condition runs (see condition 92).
		NGStoreInsideConditionCount(NGGetInsideConditionCount() + 1);
		FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		measured = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) - item->pos.y_pos;
		NGStoreInsideConditionCount(NGGetInsideConditionCount() - 1);
	} else {
		const int16_t* bounds = GetBestFrame(item);
		FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		measured = item->pos.y_pos + bounds[BOUNDS_MIN_Y] - GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	}

	const bool at_least = condition_number == 88 || condition_number == 90;
	const int32_t result = (at_least ? measured >= distance : measured <= distance) ? 1 : 0;

	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: gc=%u condition %u: item %d y %d is %d from the %s, asked %s %d -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)condition_number, (int32_t)item_number, item->pos.y_pos, measured,
		        condition_number < 90 ? "floor" : "ceiling", at_least ? ">=" : "<=", distance, result);
		fflush(stderr);
	}
	return result;
}

// Von Croy's exchanged meshes, his knife and his mode (397 / 398) stand at the end of the chunk; TRNG saves
// none of them (the port's ruling, log 1241).
// CORRECTED: TRNG saves neither list nor - unless a cutscene shot is on (chunk 0x804B) - who the actors
// are, so after a load the actor hangs in the air and walks through walls, and an enemy made an actor
// attacks.
uint32_t NGCutsceneActorsWriteSave(uint16_t* words) {
	const int16_t leading = NGCutsceneActorItem(0);
	const int16_t extra = NGCutsceneActorItem(1);
	const bool von_croy = von_croy_change_count > 0 || von_croy_mode != -1;
	if (basic_collision_count == 0 && actor_count == 0 && leading == NO_ITEM && extra == NO_ITEM && !von_croy)
		return 0;

	uint32_t count = 0;
	words[count++] = (uint16_t)leading;
	words[count++] = (uint16_t)extra;
	words[count++] = (uint16_t)basic_collision_count;
	for (int32_t i = 0; i < basic_collision_count; i++) {
		words[count++] = (uint16_t)basic_collision[i];
		words[count++] = (uint16_t)items[basic_collision[i]].fallspeed;
	}
	words[count++] = (uint16_t)actor_count;
	for (int32_t i = 0; i < actor_count; i++)
		words[count++] = (uint16_t)actors[i];
	if (von_croy) {
		words[count++] = (uint16_t)von_croy_mode;
		words[count++] = (uint16_t)von_croy_change_count;
		for (int32_t i = 0; i < von_croy_change_count; i++) {
			words[count++] = von_croy_changes[i].mesh;
			words[count++] = von_croy_changes[i].other_slot;
		}
	}
	return count;
}

void NGCutsceneActorsReadSave(const uint16_t* words, uint32_t count) {
	if (count < 3)
		return;

	NGCutsceneCameraRestoreRoles((int16_t)words[0], (int16_t)words[1]);

	basic_collision_count = 0;
	uint32_t held = words[2];
	if (held > (count - 3) / 2)
		held = (count - 3) / 2;
	for (uint32_t i = 0; i < held && basic_collision_count < NG_MAX_BASIC_COLLISIONS; i++) {
		const int16_t item_number = (int16_t)words[3 + i * 2];
		if (item_number < 0 || item_number >= level_items || FindBasicCollision(item_number) >= 0)
			continue;
		basic_collision[basic_collision_count++] = item_number;
		items[item_number].fallspeed = (int16_t)words[4 + i * 2];
	}

	// The actors of action 86 (log 1238); a chunk of build 1237 ends before them.
	actor_count = 0;
	uint32_t at = 3 + held * 2;
	uint32_t wanted = at < count ? words[at++] : 0;
	for (; wanted && at < count && actor_count < NG_MAX_ACTORS; wanted--, at++) {
		const int16_t item_number = (int16_t)words[at];
		if (item_number >= 0 && item_number < level_items && FindActor(item_number) < 0)
			actors[actor_count++] = item_number;
	}

	// Von Croy (log 1241); without him the chunk ends here. The level's own meshes are in place again.
	if (at + 2 <= count) {
		const int16_t mode = (int16_t)words[at++];
		uint32_t changes = words[at++];
		const bool is_he = IsVonCroy("397 / 398 (from a savegame)");
		if (is_he && mode != -1)
			SetVonCroyMode(mode ? 1 : 0);
		for (; is_he && changes && at + 2 <= count; changes--, at += 2) {
			if (ChangeVonCroyMesh(words[at], words[at + 1]))
				NoteVonCroyChange(words[at], words[at + 1]);
		}
	}

	if (ActorTrace()) {
		fprintf(stderr, "ACTOR: read from the save - leading %d, extra %d, %d with a basic collision, %d actors, Von Croy's mode %d and %d changes\n",
		        (int32_t)NGCutsceneActorItem(0), (int32_t)NGCutsceneActorItem(1), basic_collision_count, actor_count,
		        von_croy_mode, von_croy_change_count);
		fflush(stderr);
	}
}

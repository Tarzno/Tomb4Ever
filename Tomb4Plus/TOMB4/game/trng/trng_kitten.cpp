#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "trng_kitten.h"
#include "trng.h"

#include "../objects.h"
#include "../items.h"
#include "../control.h"
#include "../sound.h"
#include "../effects.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../gameflow.h"
#include "../collide.h"
#include "../draw.h"
#include "../newinv.h"
#include "../pickup.h"
#include "../../specific/file.h"
#include "../../specific/input.h"
#include "../../specific/function_stubs.h"   // GetRandomControl
#include "../effect2.h"                       // spark[], GetFreeSpark
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "trng_script_parser.h"               // ng_script_is_trng
#include "trng_cinv_savedata.h"               // NGTrngPluginNumber, NGPluginReadDll, NGPluginDllHas, NGPluginParseTokens

#include <string>
#include <vector>

namespace {

// The plugin's own collect sound (SoundEffect(0xd4, ...) in the original).
const int32_t NG_KITTEN_COLLECT_SFX = 0xd4;

// ItemNearLara(&item->pos, 0x180) - 384 units, one and a half clicks. Generous
// on purpose: the coin is meant to be taken by running through it.
const int32_t NG_KITTEN_COLLECT_RADIUS = 0x180;

// Paws are counted as puzzle item 6 (index 5): the level reads savegame memory
// 0x2D, which is lara.puzzleitems[5], into the variable its paw counter prints.
const int32_t NG_KITTEN_PAW_PUZZLE_ITEM = 5;
// The golden-head counter; the stock PUZZLE_ITEM11 pickup fills it, and the
// plugin's secret-2 case reads tomb4's live head counter from the same place.
const int32_t NG_KITTEN_HEAD_PUZZLE_ITEM = 10;

int32_t ng_kitten_paw_count = 0;

// ---------------------------------------------------------------------------
// PER-LEVEL paw / golden-head totals (log 467).
//
// Plugin_Kitten keeps two five-word arrays indexed by LevelNow - paws at
// 0x10005410, written by the ANIMATING10 PICKUP itself (0x10002569), and heads
// at 0x1000541A, written by its secret-2 case (0x1000111A) - snapshots them on
// secret 3, saves them in a private savegame chunk, and SUMS ALL TEN at secret
// 5 to decide the ending: > 130 collected -> level 8, the bonus level.
//
// This port used to keep only the CURRENT level's two counters
// (lara.puzzleitems[5] / [10]) and sum THOSE at the gate. They reset at every
// level start - measured: 0/0 at the top of level 5 after four completed
// levels - so the sum could never exceed 28 against a threshold of 130 and the
// bonus level was unreachable. The arrays below are the fix.
//
// They are banked continuously rather than on the pickup event: the value
// written is the same either way (the array always mirrors the live counter
// for the level being played), and it cannot be missed by a pickup path we
// have not hooked.
static int16_t ng_kitten_level_paws[NG_KITTEN_COUNTED_LEVELS];
static int16_t ng_kitten_level_heads[NG_KITTEN_COUNTED_LEVELS];

static int32_t NGKittenCountedLevelIndex() {
	// The plugin indexes [LevelNow*2 + 0x1000540E], i.e. level 1 -> slot 0.
	int32_t index = gfCurrentLevel - 1;
	if (index < 0 || index >= NG_KITTEN_COUNTED_LEVELS)
		return -1;
	return index;
}

bool ng_kitten_checked_present = false;
bool ng_kitten_present = false;

// The level-change snapshot (log 1123). The plugin copies both arrays aside on secret 3 (0x10001130: heads to
// 0x100053a0, paws to 0x100053b4, the flag 0x100053aa) and its cbInitLoadNewLevel (0x10001f60) puts them back at the
// next level's start - or, with no snapshot taken, ZEROES both arrays. A savegame load then restores them from the
// plugin's GLOBAL block (cbLoadMyData, 0x10001e00). So the totals reach a level only through secret 3 or a load.
int16_t ng_kitten_snapshot_paws[NG_KITTEN_COUNTED_LEVELS];
int16_t ng_kitten_snapshot_heads[NG_KITTEN_COUNTED_LEVELS];
bool ng_kitten_snapshot_taken = false;

// The plugin's own slot bits are on (log 1123) - the question the savegame reader asks of an older save.
bool ng_kitten_coin_bits = false;
bool ng_kitten_spark_bits = false;

// ---------------------------------------------------------------------------
// THE BUILD READ (log 1123). One build of Plugin_Kitten exists, Kitten Adventure's (17,408 bytes, md5 aafebb39,
// Visual Studio 2019), and its slot bits, its spark emitter and its savegame data below are read in it. The pieces,
// each found once in it: CB_INIT_OBJECTS whole (0x10002580 - the three slots' writes), cbSaveMyData's LOCAL token
// (0x10001cd1) and GLOBAL token (0x10001d86), cbLoadMyData's GLOBAL copy (0x10001e48). Another build would be
// another program: none of the four is then used, and a line says so.
int32_t ng_kitten_build_known = -1;

bool NGKittenIsBuildRead() {
	if (ng_kitten_build_known >= 0) {
		return ng_kitten_build_known > 0;
	}
	ng_kitten_build_known = 0;
	if (!NGKittenPluginPresent()) {
		return false;
	}
	static const int16_t init_objects[] = {
		0x0F, 0xB7, 0x05, 0x12, 0xD8, 0x52, 0x00, 0xA8, 0x01, 0x74, 0x22, 0x25, 0xFF, 0xFD, 0x00, 0x00, 0xC7, 0x05, 0xF0,
		0xD7, 0x52, 0x00, 0xE0, 0x22, 0x00, 0x10, 0x83, 0xC8, 0x20, 0xC7, 0x05, 0xFC, 0xD7, 0x52, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x66, 0xA3, 0x12, 0xD8, 0x52, 0x00, 0x80, 0x3D, 0x70, 0xD1, 0x7F, 0x00, 0x03, 0x75, 0x28, 0x0F, 0xB7, 0x05,
		0xD2, 0xF8, 0x52, 0x00, 0xA8, 0x01, 0x74, 0x1D, 0x83, 0xC8, 0x60, 0xC7, 0x05, 0xB0, 0xF8, 0x52, 0x00, 0xF0, 0x54,
		0x45, 0x00, 0xC7, 0x05, 0xC0, 0xF8, 0x52, 0x00, 0x20, 0x13, 0x00, 0x10, 0x66, 0xA3, 0xD2, 0xF8, 0x52, 0x00, 0x0F,
		0xB7, 0x05, 0x92, 0x26, 0x53, 0x00, 0xA8, 0x01, 0x74, 0x33, 0xB9, 0x00, 0x01, 0x00, 0x00, 0xC7, 0x05, 0x6C, 0x26,
		0x53, 0x00, 0x20, 0x1C, 0x00, 0x10, 0x83, 0xC8, 0x28, 0xC7, 0x05, 0x70, 0x26, 0x53, 0x00, 0xF0, 0x24, 0x00, 0x10,
		0xC7, 0x05, 0x80, 0x26, 0x53, 0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x89, 0x0D, 0x8E, 0x26, 0x53, 0x00, 0x66, 0xA3,
		0x92, 0x26, 0x53, 0x00, 0xC3};
	static const int16_t save_local[] = {0xC7, 0x41, 0x02, 0x02, 0x00, 0x02, 0x00, 0xA0, 0x24, 0x54, 0x00, 0x10, 0x88,
	                                     0x41, 0x06};
	static const int16_t save_global[] = {0xC7, 0x04, 0x72, 0x0C, 0x00, 0x03, 0x00, 0x0F, 0x10, 0x05, 0x10, 0x54, 0x00,
	                                      0x10, 0x0F, 0x11, 0x44, 0x72, 0x04, 0xA1, 0x20, 0x54, 0x00, 0x10, 0x89, 0x44,
	                                      0x72, 0x14, 0x83, 0xC6, 0x0C};
	static const int16_t load_global[] = {0x0F, 0x10, 0x44, 0x4B, 0x04, 0x0F, 0x11, 0x05, 0x10, 0x54, 0x00, 0x10, 0x8B,
	                                      0x44, 0x4B, 0x14, 0xA3, 0x20, 0x54, 0x00, 0x10};
	std::vector<uint8_t> dll;
	if (NGPluginReadDll("Plugin_Kitten.dll", dll) && dll.size() == 17408 &&
	    NGPluginDllHas(dll, init_objects, sizeof(init_objects) / sizeof(init_objects[0])) &&
	    NGPluginDllHas(dll, save_local, sizeof(save_local) / sizeof(save_local[0])) &&
	    NGPluginDllHas(dll, save_global, sizeof(save_global) / sizeof(save_global[0])) &&
	    NGPluginDllHas(dll, load_global, sizeof(load_global) / sizeof(load_global[0]))) {
		ng_kitten_build_known = 1;
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Plugin_Kitten: Plugin_Kitten.dll is a build the port has not read (Kitten Adventure's has 17408 bytes) - its "
		      "slot bits, spark emitter and chunk 0x8046 are left out, the coins' routines kept");
	}
	static bool told = false;   // once a run: the answer is asked again at every level start
	if (ng_kitten_build_known > 0 && !told) {
		told = true;
		NGLog(NG_LOG_TYPE_PRINT,
		      "Plugin_Kitten: the coins' and the spark emitters' slots as its CB_INIT_OBJECTS sets them; savegame data in "
		      "TRNG's chunk 0x8046 as plugin %d (the paws and golden heads of levels 1-5)",
		      NGTrngPluginNumber("Plugin_Kitten.dll"));
	}
	return ng_kitten_build_known > 0;
}

} // namespace

void NGKittenBankLevelTotals() {
	if (!NGKittenPluginPresent())
		return;
	int32_t index = NGKittenCountedLevelIndex();
	if (index < 0)
		return;
	ng_kitten_level_paws[index] = (int16_t)lara.puzzleitems[NG_KITTEN_PAW_PUZZLE_ITEM];
	ng_kitten_level_heads[index] = (int16_t)lara.puzzleitems[NG_KITTEN_HEAD_PUZZLE_ITEM];
}

int32_t NGKittenGetCollectedTotal() {
	int32_t total = 0;
	for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++)
		total += ng_kitten_level_paws[i] + ng_kitten_level_heads[i];
	return total;
}

int32_t NGKittenGetLevelPaws(int32_t level) {
	int32_t index = level - 1;
	return (index >= 0 && index < NG_KITTEN_COUNTED_LEVELS) ? ng_kitten_level_paws[index] : 0;
}

int32_t NGKittenGetLevelHeads(int32_t level) {
	int32_t index = level - 1;
	return (index >= 0 && index < NG_KITTEN_COUNTED_LEVELS) ? ng_kitten_level_heads[index] : 0;
}

void NGKittenSetLevelTotals(int32_t level, int32_t paws, int32_t heads) {
	int32_t index = level - 1;
	if (index < 0 || index >= NG_KITTEN_COUNTED_LEVELS)
		return;
	ng_kitten_level_paws[index] = (int16_t)paws;
	ng_kitten_level_heads[index] = (int16_t)heads;
}

void NGKittenResetLevelTotals() {
	for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
		ng_kitten_level_paws[i] = 0;
		ng_kitten_level_heads[i] = 0;
	}
}

// Secret 3's snapshot (0x10001130), taken just before the level ends.
static void NGKittenTakeSnapshot() {
	for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
		ng_kitten_snapshot_paws[i] = ng_kitten_level_paws[i];
		ng_kitten_snapshot_heads[i] = ng_kitten_level_heads[i];
	}
	ng_kitten_snapshot_taken = true;
}

// cbInitLoadNewLevel's half for the totals (0x10001f60), at every level start, the title's too: the snapshot back
// if secret 3 took one, else both arrays zeroed. A savegame load reads the plugin's chunk afterwards. Until log 1123
// the port cleared them on the title only, so a level reached another way kept them, and a load of a save without
// them (one of ours from before 1123 with nothing collected) kept the session's.
static void NGKittenLevelStartTotals() {
	for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
		ng_kitten_level_paws[i] = ng_kitten_snapshot_taken ? ng_kitten_snapshot_paws[i] : 0;
		ng_kitten_level_heads[i] = ng_kitten_snapshot_taken ? ng_kitten_snapshot_heads[i] : 0;
	}
	ng_kitten_snapshot_taken = false;
}

bool NGKittenPluginPresent() {
	if (ng_kitten_checked_present)
		return ng_kitten_present;

	ng_kitten_checked_present = true;

	// TRNG's own rule is a folder scan, so presence of the DLL is the honest
	// test - the script never mentions this plugin at all.
	//
	// Asked QUIETLY. Every other level answers "no" here, and routing the question
	// through T4PFileOpen made each of them print "Component not found:
	// Plugin_Kitten.dll" on startup - an error-shaped line for a question whose
	// normal answer is no, which reads as one level reaching into another's folder.
	// It never was: the probe only ever looks beside the level being loaded.
	ng_kitten_present = T4PFileExists("Plugin_Kitten.dll");

	if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
		fprintf(stderr, "KITTEN: Plugin_Kitten.dll %s\n", ng_kitten_present ? "present - coin behaviour active" : "absent");
		fflush(stderr);
	}

	return ng_kitten_present;
}

void NGKittenCoinControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	// The original's two tests (0x100024f0): the item's STATUS - bits 1-2 of the
	// bit-field word at item + 0x15EA - is ITEM_INVISIBLE, or its flags word is
	// negative, IFL_CLEARBODY, which KillItem sets. Until log 1123 the port read
	// the first as `item->flags & 6` and set those two bits of the flags word
	// itself when a coin was taken; the plugin never writes the flags word.
	if (item->status == ITEM_INVISIBLE || (item->flags & IFL_CLEARBODY)) {
		return;
	}

	// Keeps the coin spinning. This is why the coin animates at all - without a
	// control routine an ANIMATING just sits on frame 0.
	AnimateItem(item);

	if (!ItemNearLara(&item->pos, NG_KITTEN_COLLECT_RADIUS)) {
		return;
	}

	SoundEffect(NG_KITTEN_COLLECT_SFX, &lara_item->pos, SFX_DEFAULT);

	// The count the HUD shows is an INVENTORY count, not a private counter.
	// The level's trigger group 87 runs core flipeffect 244 three times to copy
	// savegame-memory values into the variables its HUD strings print:
	//
	//   savegame memory 0x2D = lara.puzzleitems[5]  -> #0072  (paws, top line)
	//   savegame memory 0x32 = lara.puzzleitems[10] -> #0002  (cats, second line)
	//
	// so incrementing the puzzle item is what actually makes the counter move -
	// and it is what the plugin does too (its counter byte is inside Lara's
	// struct, not a private global). 244 and the #XXXX substitution were both
	// already in place; this increment was the only missing link.
	if (lara.puzzleitems[NG_KITTEN_PAW_PUZZLE_ITEM] < 127)
		lara.puzzleitems[NG_KITTEN_PAW_PUZZLE_ITEM]++;

	ng_kitten_paw_count = lara.puzzleitems[NG_KITTEN_PAW_PUZZLE_ITEM];

	if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
		fprintf(stderr, "KITTEN: collected coin item %d at (%d,%d,%d) - paw count now %d\n",
		        item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, ng_kitten_paw_count);
		fflush(stderr);
	}

	// KillItem sets IFL_CLEARBODY, which the guard above reads, and the save
	// writes the coin as a cleared body.
	KillItem(item_number);
}

namespace {

// Kitten3's "Underwater Light Piece" receptacle. Plugin_Kitten.dll installs a
// bespoke collision routine over objects[PUZZLE_HOLE3] (function 0x10001320 in the
// DLL), gated on CurrentLevel==3 (tomb4.exe global 0x7fd170, i.e. gfCurrentLevel).
// Disassembled and cross-checked call by call against the SDK's symbolised
// tomb4.exe listing: it calls the SAME GetBoundsAccurate/TestLaraPosition/
// MoveLaraPosition/PuzzleDone the stock PuzzleHoleCollision (pickup.cpp) uses, and
// even its "control" field write (0x4554f0) turned out to be nothing but a
// redundant re-assignment of ControlAnimatingSlots - the exact function this port's
// generic PUZZLE_HOLE setup already installs, so only the collision half was ever
// a gap. The one real difference from stock: the gate checks Lara TREADING water
// (AS_TREAD/LARA_ANIM_TREAD) instead of standing (AS_STOP/LARA_ANIM_BREATH), which
// is a state she can never reach underwater - so with nothing overriding it, the
// slot fell back to the land-only stock function and the action key did nothing.
//
// Insertion plays Lara's anim 491 (added to this level's own Lara moveable; state
// stays AS_TREAD throughout - `tr4_anims.py Kitten3.tr4 LARA` confirms
// state=13=AS_TREAD, frames 17984-18132, falling through to anim 108=LARA_ANIM_TREAD)
// and completes at frame_base+110, matching this level's already-identified-but-
// unported "lara_as_tread anim-491" hook (docs/unimplemented-and-open.md). The
// bounds (static defaults plus +-768 padding on X/Z) are read verbatim out of the
// DLL's .data. One open detail: the original calls TRNG numbered patch 0x82
// ("make inventory item invariable - avoid it disappearing after use") instead of
// remove_inventory_item() here; this port removes the item normally, matching the
// level's 1-piece-per-hole design (two PUZZLE_ITEM3 pickups for two PUZZLE_HOLE3
// receptacles) - worth revisiting if play shows the piece should persist.

const int16_t NG_KITTEN_PUZZLE3_INSERT_ANIM = 491;
const int16_t NG_KITTEN_PUZZLE3_INSERT_FINISH_OFFSET = 110;
const PHD_VECTOR NG_KITTEN_PUZZLE3_INSERT_POS = { 0, -490, 0 };

void NGKittenPuzzleHole3UWCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_num];

	bool gate = ((input & IN_ACTION || GLOBAL_inventoryitemchosen != NO_ITEM) &&
	             lara.gun_status == LG_NO_ARMS && l->current_anim_state == AS_TREAD &&
	             l->anim_number == LARA_ANIM_TREAD) ||
	            (lara.IsMoving && lara.GeneralPtr == item_num);

	if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
		fprintf(stderr, "KITTEN: PUZZLE_HOLE3 %d gate=%d action=%d chosen=%d state=%d(want %d) anim=%d(want %d) ismoving=%d genptr=%d\n",
		        item_num, gate, (input & IN_ACTION) != 0, (int32_t)GLOBAL_inventoryitemchosen,
		        l->current_anim_state, AS_TREAD, l->anim_number, LARA_ANIM_TREAD,
		        lara.IsMoving, lara.GeneralPtr);
		fflush(stderr);
	}

	if (gate) {
		int16_t* accurate = GetBoundsAccurate(item);
		int16_t yrot = item->pos.y_rot;
		item->pos.y_rot = l->pos.y_rot;

		int16_t bounds[12] = { 0, 0, -768, -256, 0, 0, -5460, 5460, -5460, 5460, -1820, 1820 };
		bounds[0] = accurate[0] - 768;
		bounds[1] = accurate[1] + 768;
		bounds[4] = accurate[4] - 768;
		bounds[5] = accurate[5] + 768;

		if (TestLaraPosition(bounds, item, l)) {
			if (!lara.IsMoving) {
				if (GLOBAL_inventoryitemchosen == NO_ITEM) {
					if (have_i_got_object(PUZZLE_ITEM3))
						GLOBAL_enterinventory = PUZZLE_ITEM3;
					item->pos.y_rot = yrot;
					return;
				}
				if (GLOBAL_inventoryitemchosen != PUZZLE_ITEM3) {
					item->pos.y_rot = yrot;
					return;
				}
			}

			PHD_VECTOR pos = NG_KITTEN_PUZZLE3_INSERT_POS;
			if (MoveLaraPosition(&pos, item, l)) {
				remove_inventory_item(PUZZLE_ITEM3);

				l->anim_number = NG_KITTEN_PUZZLE3_INSERT_ANIM;
				l->current_anim_state = AS_TREAD;
				l->frame_number = anims[NG_KITTEN_PUZZLE3_INSERT_ANIM].frame_base;
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.gun_status = LG_HANDS_BUSY;
				item->flags |= IFL_TRIGGERED;
				item->item_flags[0] = 1;

				if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
					fprintf(stderr, "KITTEN: PUZZLE_HOLE3 %d - inserting Underwater Light Piece\n", item_num);
					fflush(stderr);
				}
			}

			lara.GeneralPtr = item_num;
			GLOBAL_inventoryitemchosen = NO_ITEM;
		} else if (lara.IsMoving && lara.GeneralPtr == item_num) {
			lara.IsMoving = 0;
			lara.gun_status = LG_NO_ARMS;
		}

		item->pos.y_rot = yrot;
	} else if (lara.GeneralPtr == item_num && l->current_anim_state == AS_TREAD &&
	           l->frame_number == anims[NG_KITTEN_PUZZLE3_INSERT_ANIM].frame_base + NG_KITTEN_PUZZLE3_INSERT_FINISH_OFFSET &&
	           item->item_flags[0]) {
		PuzzleDone(item, item_num);
		item->item_flags[0] = 0;

		if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
			fprintf(stderr, "KITTEN: PUZZLE_HOLE3 %d - insertion complete\n", item_num);
			fflush(stderr);
		}
	} else {
		ObjectCollision(item_num, l, coll);
	}
}

// ---------------------------------------------------------------------------
// SPIKEY_FLOOR as Plugin_Kitten makes it: an invisible SPARK EMITTER (log 1123).
//
// The plugin's CB_INIT_OBJECTS (0x10002580) gives slot 131 the control routine
// 0x100022e0, no draw routine, no "draw as animating" and save_flags - in every
// level that has the slot loaded; Kitten 3 has 8 such items (rooms 92 and 101,
// OCB 11) and Kitten 4 16 (rooms 45, 46, 60, 64; OCB 11 and 15, half of them
// active from the start). Their model, one small mesh, is never drawn. Until
// log 1123 the port gave the slot nothing: the meshes were drawn and nothing
// rose from them.
//
// The routine, read whole: while the item's trigger is active, a countdown in
// item_flags[2] runs from 15-30 to 0; every frame it is below 15 one spark
// rises from a point that is fixed for the cycle - item_flags[0] / [1], a
// random offset within OCB % 10 sectors along Z and OCB / 10 sectors along X,
// less 544 - and at 0 the next cycle draws a new point. Level 4's sparks run
// from orange-red to red-yellow (embers), the others' from green-yellow to
// olive (fireflies). Three in four are SF_UNUSED2 sprites (the exe's animated
// "explosion" sprite flag) pulled down fast, one in four the default sprite
// 14, drifting.
//
// A digit 0 in the OCB is a division by zero in the original (an exception);
// here that axis gets no offset. Kitten's OCBs are 11 and 15.
//
// T4P_DEBUG_KITTEN_SPARKS=1: one line per new cycle of each emitter.
void NGKittenSparkEmitterControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	if (!TriggerActive(item)) {
		return;
	}

	if (!item->item_flags[2]) {
		const int32_t ocb = item->trigger_flags;
		const int32_t z_span = (ocb % 10) << 10;
		const int32_t x_span = (ocb / 10) << 10;
		int32_t r = GetRandomControl();
		item->item_flags[0] = (int16_t)(z_span ? r % z_span : 0);
		r = GetRandomControl();
		item->item_flags[1] = (int16_t)(x_span ? r % x_span : 0);
		item->item_flags[2] = (int16_t)((GetRandomControl() & 0xf) + 0xf);

		if (T4P_GETENV("T4P_DEBUG_KITTEN_SPARKS")) {
			fprintf(stderr, "KITTEN_SPARKS: item %d (room %d, OCB %d) new cycle: point x%+d z%+d, %d frames\n", item_number,
			        (int32_t)item->room_number, ocb, item->item_flags[1] - 544, item->item_flags[0] - 544,
			        (int32_t)item->item_flags[2]);
			fflush(stderr);
		}
	}

	item->item_flags[2]--;
	if (item->item_flags[2] >= 0xf) {
		return;
	}

	SPARKS *sptr = &spark[GetFreeSpark()];
	sptr->On = 1;

	if (gfCurrentLevel == 4) {
		sptr->sR = 255;
		sptr->sG = (GetRandomControl() & 0x1f) + 48;
		sptr->sB = 48;
		sptr->dR = (GetRandomControl() & 0x3f) + 192;
		sptr->dG = (GetRandomControl() & 0x3f) + 128;
		sptr->dB = 32;
	} else {
		sptr->sR = (GetRandomControl() & 0x1f) + 48;
		sptr->sG = (GetRandomControl() & 0x3f) + 64;
		sptr->sB = 16;
		sptr->dR = (GetRandomControl() & 0x3f) + 15;
		sptr->dG = (GetRandomControl() & 0x2f) + 64;
		sptr->dB = 0;
	}

	sptr->FadeToBlack = 4;
	sptr->ColFadeSpeed = (GetRandomControl() & 3) + 4;
	sptr->TransType = 2;
	sptr->sLife = sptr->Life = (GetRandomControl() & 3) + 24;
	sptr->x = (GetRandomControl() & 0x3f) + item->pos.x_pos + item->item_flags[1] - 544;
	sptr->y = item->pos.y_pos;
	sptr->z = (GetRandomControl() & 0x3f) + item->pos.z_pos + item->item_flags[0] - 544;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0x1ff) - 256);
	sptr->Yvel = (int16_t)(-512 - (GetRandomControl() & 0x3ff));
	sptr->Friction = 6;
	sptr->Zvel = (int16_t)((GetRandomControl() & 0x1ff) - 256);
	sptr->RotAng = (int16_t)(GetRandomControl() & 0xfff);
	sptr->MaxYvel = 0;
	sptr->RotAdd = (int8_t)((GetRandomControl() & 0x3f) - 32);
	sptr->sSize = sptr->Size = (GetRandomControl() & 0xf) + 32;
	sptr->dSize = sptr->sSize >> 2;

	if (GetRandomControl() & 3) {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;   // 0x21a
		sptr->Scalar = 3;
		sptr->Gravity = (int16_t)((GetRandomControl() & 0x3f) + 32);
	} else {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE;                // 0x1a
		sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 14);
		sptr->Scalar = 1;
		sptr->Gravity = 7;
	}
}

} // namespace

void NGKittenSetupObjects() {
	ng_kitten_coin_bits = false;
	ng_kitten_spark_bits = false;
	if (!NGKittenPluginPresent())
		return;
	const bool build = NGKittenIsBuildRead();

	// SPIKEY_FLOOR (131), whatever the level (see NGKittenSparkEmitterControl):
	// its word `&= ~0x200, |= 0x20` - no "draw as animating", save_flags.
	OBJECT_INFO *emitter = &objects[SPIKEY_FLOOR];
	if (build && emitter->loaded) {
		emitter->control = NGKittenSparkEmitterControl;
		emitter->draw_routine = 0;
		emitter->using_drawanimating_item = 0;
		emitter->save_flags = 1;
		ng_kitten_spark_bits = true;

		if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
			fprintf(stderr, "KITTEN: installed the spark emitter on SPIKEY_FLOOR (slot %d)\n", (int32_t)SPIKEY_FLOOR);
			fflush(stderr);
		}
	}

	OBJECT_INFO *obj = &objects[ANIMATING10];
	if (obj->loaded) {
		// Mirrors what the plugin writes into objects[445]. The NULL collision is
		// the half that makes the coin passable - the stock ANIMATING block above
		// gives every ANIMATING slot ObjectCollision, which is precisely why the
		// coins read as solid walls in this port until now. Its initialise is a
		// bare `ret` (0x10001c20).
		obj->initialise = 0;
		obj->control = NGKittenCoinControl;
		obj->collision = 0;

		// Its word `|= 0x28`: save_position and save_flags (the slot's stock
		// save_anim stays), and a shadow of 256. Until log 1123 the port left
		// save_position out "to keep the savegame interoperable" - it did the
		// opposite: every coin's record was 9 bytes short of the original's, so
		// our saves crashed the original on load and the port read the
		// original's out of step. An older save of ours is read in its layout
		// (NGKittenSlotsUsePre1123Bits, the savegame reader's legacy probe).
		if (build) {
			obj->save_position = 1;
			obj->save_flags = 1;
			obj->shadow_size = 256;
			ng_kitten_coin_bits = true;
		}

		if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
			fprintf(stderr, "KITTEN: installed coin routines on ANIMATING10 (slot %d)%s\n", (int32_t)ANIMATING10,
			        build ? " with the plugin's save bits and shadow" : "");
			fflush(stderr);
		}
	}

	// See NGKittenPuzzleHole3UWCollision above. Gated on the level exactly like the
	// original plugin so it never touches PUZZLE_HOLE3 in any other level. Its
	// word `|= 0x60` (save_flags, save_anim) and its control 0x4554f0
	// (ControlAnimatingSlots) are what the slot has already (checked, log 1123).
	if (gfCurrentLevel == 3) {
		OBJECT_INFO *hole = &objects[PUZZLE_HOLE3];
		if (hole->loaded) {
			hole->collision = NGKittenPuzzleHole3UWCollision;

			if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
				fprintf(stderr, "KITTEN: installed underwater receptacle collision on PUZZLE_HOLE3 (slot %d)\n", (int32_t)PUZZLE_HOLE3);
				fflush(stderr);
			}
		}
	}
}

// The plugin's hook at 0x45AD92 (installed by its CB_INIT_PROGRAM, 0x10001680): the exe's savegame restore turns a used
// puzzle hole into its PUZZLE_DONE slot when the slot's collision is PuzzleHoleCollision (0x457700); the hook accepts the
// plugin's own under-water collision (0x10001320) as well. Without it a receptacle of Kitten 3 that had taken its
// Underwater Light Piece came back empty after a load (log 1123; logs 413 / 430 had read the hook as a draw-routine
// tweak).
bool NGKittenIsUnderwaterHoleCollision(void (*collision)(int16_t, ITEM_INFO *, COLL_INFO *)) {
	return collision != 0 && collision == NGKittenPuzzleHole3UWCollision;
}

void NGKittenOnSecretTrigger(int32_t secret_number) {
	if (!NGKittenPluginPresent())
		return;

	// Transcribed from the plugin's dispatcher at 0x10001060 (see the header
	// comment for the full decode and the hook-installation trail). The
	// original falls through into the stock secret code after each case, so
	// the caller must still run T4PTriggerSecret - this function only adds
	// the plugin's side effects.
	switch (secret_number) {
		case 3:
			// The plugin snapshots its per-level paw/cat arrays here so they
			// survive the transition; our counters live in lara.puzzleitems
			// (5 = paws, 10 = golden heads), which persist across levels and
			// savegames natively, so only the level advance itself is needed.
			// The original writes NNuovoLivello = LevelNow + 1 verbatim and
			// touches nothing else (no start-pos, no timer).
			// Bank the finished level's totals before leaving it, then the
			// plugin's own snapshot step (the next level's start puts it back).
			NGKittenBankLevelTotals();
			NGKittenTakeSnapshot();
			gfLevelComplete = (uint8_t)(gfCurrentLevel + 1);

			if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
				fprintf(stderr, "KITTEN: secret-3 progression trigger -> gfLevelComplete=%d\n", gfLevelComplete);
				fflush(stderr);
			}
			break;

		case 5: {
			// The final-level ending gate. The plugin sums its ten per-level
			// counter words (paws + golden heads across every level), and so
			// do we now. Until log 467 this added the two CURRENT-LEVEL
			// counters instead, on the mistaken belief that they accumulate;
			// they reset every level, so the gate could never open. Threshold
			// and both
			// destinations are the plugin's own constants: > 0x82 (130)
			// collected -> level 8 (the bonus level), else 0x63 (99), which
			// is past nLevels and sends the gameflow back to the title.
			// Sum ALL TEN per-level words, as the plugin does. Bank the
			// level being finished first - the gate fires from its own
			// floordata trigger, which can land before the next frame's
			// routine banking.
			NGKittenBankLevelTotals();
			int32_t total = NGKittenGetCollectedTotal();
			gfLevelComplete = (total > 0x82) ? 8 : 0x63;

			if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
				fprintf(stderr, "KITTEN: secret-5 ending gate: total=%d -> gfLevelComplete=%d (%s)\n",
				        total, gfLevelComplete, total > 0x82 ? "bonus level" : "credits/title");
				fflush(stderr);
			}
			break;
		}

		case 1: {
			// The race-end force-dismount, transcribed from the dispatcher's
			// case 1 (0x1000106f..0x100010f2): find the level's first JEEP-slot
			// item (tomb4 0x46BB60), and if Lara is riding exactly that item -
			// KillItem it, clear lara.vehicle, and stand Lara up in anim 11,
			// state 2/2 (the plugin's own literal values). The level 3 jeep
			// race fires SECRET 1 from a heavy trigger at the finish (room 112)
			// immediately before flipeffect 79 teleports Lara to the paddock;
			// without this dismount she stays vehicle-bound, JeepControl snaps
			// her position back to the jeep every frame, and the teleport
			// half-executes into a corrupt room/position pair (frozen camera
			// live, black screen after a save+reload there).
			int16_t jeep_item = NO_ITEM;
			for (int32_t i = 0; i < level_items; i++) {
				if (items[i].object_number == JEEP) {
					jeep_item = (int16_t)i;
					break;
				}
			}

			if (jeep_item != NO_ITEM && lara.vehicle == jeep_item) {
				KillItem(jeep_item);
				lara.vehicle = NO_ITEM;
				lara_item->anim_number = 11;
				lara_item->frame_number = anims[11].frame_base;
				lara_item->current_anim_state = AS_STOP;
				lara_item->goal_anim_state = AS_STOP;
			}

			if (T4P_GETENV("T4P_DEBUG_KITTEN")) {
				fprintf(stderr, "KITTEN: secret-1 race-end dismount: jeep_item=%d lara.vehicle now %d\n",
				        (int32_t)jeep_item, (int32_t)lara.vehicle);
				fflush(stderr);
			}
			break;
		}

		case 2:
			// Counter sync into the plugin's per-level array - nothing to do,
			// our counter is read straight from lara.puzzleitems by the HUD.
			break;

		default:
			break;
	}
}

bool NGKittenIsCoinSlot(int32_t object_number) {
	// Gated on plugin presence: ANIMATING10 is an ordinary stock slot in any
	// level that doesn't ship Plugin_Kitten, and there the whitelist heal is
	// still the right call.
	return object_number == ANIMATING10 && NGKittenPluginPresent();
}

int32_t NGKittenGetPawCount() {
	return ng_kitten_paw_count;
}

void NGKittenSetPawCount(int32_t count) {
	ng_kitten_paw_count = count;
}

void NGKittenResetCounters() {
	ng_kitten_paw_count = 0;
	// Re-armed per level: the DLL check is cheap but the answer can change
	// between games, and a function-static "already checked" flag latching on
	// one game's folder is exactly the trap this project has hit before.
	ng_kitten_checked_present = false;
	ng_kitten_present = false;
	ng_kitten_build_known = -1;
	NGKittenLevelStartTotals();
}

// Plugin_Kitten's CB_CYCLE_BEGIN, 0x100021F0. See trng_kitten.h for the
// decoded original and why it exists at all.
//
// The level guard is the plugin's own, not ours: the DLL compares tomb4's
// `LevelNow` (0x7FD170) against 5 before doing anything, so the hook is inert
// on every other Kitten level.
#define NG_KITTEN_DOPPELGANGER_LEVEL 5

// T4P_DEBUG_KITTEN_TOTALS - dump the two counters the secret-5 bonus gate adds
// up, once per level. The question this answers: are lara.puzzleitems[5]/[10]
// the CURRENT LEVEL's paw/head counts (as the plugin's own per-level arrays
// are) or a running total across the game? The gate compares their sum against
// 130, and Kitten's maximum is 140 across five levels - so if they are
// per-level the gate can never open.
static void NGKittenDumpTotals() {
	if (!T4P_GETENV("T4P_DEBUG_KITTEN_TOTALS"))
		return;
	static int32_t dumped_for_level = -1;
	if (dumped_for_level == gfCurrentLevel || (int32_t)GlobalCounter < 30)
		return;
	dumped_for_level = gfCurrentLevel;
	int32_t paws = lara.puzzleitems[NG_KITTEN_PAW_PUZZLE_ITEM];
	int32_t heads = lara.puzzleitems[NG_KITTEN_HEAD_PUZZLE_ITEM];
	int32_t total = NGKittenGetCollectedTotal();
	fprintf(stderr, "KITTEN_TOTALS: level=%d live paws=%d heads=%d | banked", gfCurrentLevel, paws, heads);
	for (int32_t i = 1; i <= NG_KITTEN_COUNTED_LEVELS; i++)
		fprintf(stderr, " L%d=%d/%d", i, NGKittenGetLevelPaws(i), NGKittenGetLevelHeads(i));
	fprintf(stderr, " | total=%d gate needs >%d -> %s\n",
	        total, NG_KITTEN_BONUS_THRESHOLD,
	        total > NG_KITTEN_BONUS_THRESHOLD ? "BONUS LEVEL" : "credits/title");
	fflush(stderr);
}

// T4P_DEBUG_KITTEN_SEED_TOTALS="<paws>,<heads>" - fill EVERY counted level's
// banked totals with these values, once per level load. Written to repair a
// save made before the per-level arrays existed (log 467): such a save has no
// history at all, so a completed run still reads as one level's worth and the
// bonus gate stays shut. Seeding 25,3 restores what a full run would have
// banked. It is a repair tool, not a cheat toggle - it overwrites real
// progress, so only use it on a save you have copied aside first.
static void NGKittenSeedTotals() {
	const char* spec = T4P_GETENV("T4P_DEBUG_KITTEN_SEED_TOTALS");
	if (!spec)
		return;
	static int32_t seeded_for_level = -1;
	if (seeded_for_level == gfCurrentLevel || gfCurrentLevel == 0 || (int32_t)GlobalCounter < 2)
		return;
	int32_t paws = 0, heads = 0;
	if (sscanf(spec, "%d,%d", &paws, &heads) != 2)
		return;
	seeded_for_level = gfCurrentLevel;
	for (int32_t level = 1; level <= NG_KITTEN_COUNTED_LEVELS; level++)
		NGKittenSetLevelTotals(level, paws, heads);
	fprintf(stderr, "T4P_DEBUG_KITTEN_SEED_TOTALS: every level set to %d paws / %d heads (total %d)\n",
	        paws, heads, NGKittenGetCollectedTotal());
	fflush(stderr);
}

// T4P_DEBUG_KITTEN_SECRET="<gc>:<n>" - run the plugin's secret-<n> case once at that GlobalCounter of a
// level, as the TO_SECRET trigger does (log 1123: level 1's secret 3 is a HEAVY trigger Lara cannot fire). Test only.
static void NGKittenForceSecret() {
	const char *spec = T4P_GETENV("T4P_DEBUG_KITTEN_SECRET");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}
	static bool fired = false;   // once per run: the next level's counter passes the same value
	int32_t at = 0, n = 0;
	if (!fired && sscanf(spec, "%d:%d", &at, &n) == 2 && (int32_t)GlobalCounter == at) {
		fired = true;
		fprintf(stderr, "T4P_DEBUG_KITTEN_SECRET: secret %d at gc %d, level %d\n", n, at, gfCurrentLevel);
		fflush(stderr);
		NGKittenOnSecretTrigger(n);
	}
}

void NGKittenCycleBegin() {
	NGKittenDumpTotals();
	NGKittenForceSecret();

	// Keep this level's slot in step with the live counters. Each level start
	// zeroes them or puts secret 3's snapshot back (NGKittenResetCounters, log
	// 1123); a savegame load restores them from the plugin's chunk afterwards.
	if (gfCurrentLevel != 0) {
		NGKittenBankLevelTotals();
		// After the banking, so a seeded value is not immediately overwritten
		// by this level's live counters.
		NGKittenSeedTotals();
	}
	if (!NGKittenPluginPresent()) {
		return;
	}
	if (gfCurrentLevel != NG_KITTEN_DOPPELGANGER_LEVEL) {
		return;
	}

	// FindItemBySlot (tomb4 0x46BB60): the FIRST item of the slot, by index.
	ITEM_INFO *item = nullptr;
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == ANIMATING1) {
			item = &items[i];
			break;
		}
	}
	if (!item) {
		return;
	}

	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	// Only while it is standing exactly ON the floor - mid-fall it triggers
	// nothing, which is what stops the twin arming the tiles as it drops
	// through the hole those very tiles opened.
	if (item->pos.y_pos != item->floor) {
		return;
	}

	// The DLL repeats the lookup here rather than reusing the result above.
	// Kept: both calls leave the same global `trigger_index` behind, and
	// TestTriggers reads that global, not an argument.
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (T4P_GETENV("T4P_DEBUG_KITTEN_HEAVY")) {
		static int32_t last_sector_x = -1, last_sector_z = -1;
		int32_t sector_x = item->pos.x_pos >> WALL_SHIFT;
		int32_t sector_z = item->pos.z_pos >> WALL_SHIFT;
		if (sector_x != last_sector_x || sector_z != last_sector_z) {
			last_sector_x = sector_x;
			last_sector_z = sector_z;
			fprintf(stderr, "KITTEN_HEAVY: doppelganger on sector (%d,%d) room %d pos=(%d,%d,%d) floor=%d\n",
			        sector_x, sector_z, (int32_t)item->room_number,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->floor);
			fflush(stderr);
		}
	}

	TestTriggers(trigger_index, true, 0);
}

// Plugin_Kitten's CB_CYCLE_END, 0x10002290 (log 1130), whole:
//
//     if (LaraLocationFlags == 0) {                   // 0x80DECC = lara.water_status, LW_ABOVE_WATER
//         x = Ptr_Lara->pos.x_rot;                    // 0x80E01C, +0x4C
//         if (x < -182) x += 182;
//         else if (x > 182) x -= 182;
//         else x = 0;
//     }
//     return 0;
//
// No level test, no vehicle test: it runs at the end of every cycle (TRNG's FineCiclo), on the jeep and on the rope
// as well, where her pitch is set again the next cycle - so there she is drawn a degree flatter than the vehicle or
// the rope, and a jump off the rope reads the flattened pitch. Above water and on foot the same step is upstream's in
// LaraAboveWater, which stands aside where this plugin is shipped (NGKittenLevelsLaraPitch), so it is not done twice.
// The stock exe has neither (0x420AD2 levels her roll only): without the plugin a pitch left over - the jeep's after
// the race-end dismount of secret 1, level 3 - would stay.
bool NGKittenLevelsLaraPitch() {
	return NGKittenPluginPresent();
}

void NGKittenCycleEnd() {
	if (!lara_item || !NGKittenPluginPresent() || lara.water_status != LW_ABOVE_WATER) {
		return;
	}

	int16_t x = lara_item->pos.x_rot;
	if (x < -DEGREES_TO_ROTATION(1)) {
		x += DEGREES_TO_ROTATION(1);
	} else if (x > DEGREES_TO_ROTATION(1)) {
		x -= DEGREES_TO_ROTATION(1);
	} else {
		x = 0;
	}

	if (T4P_GETENV("T4P_DEBUG_KITTEN_PITCH") && x != lara_item->pos.x_rot) {
		fprintf(stderr, "KITTEN_PITCH: gc=%u pitch %d -> %d vehicle=%d rope=%d state=%d\n", (uint32_t)GlobalCounter,
		        (int32_t)lara_item->pos.x_rot, (int32_t)x, (int32_t)lara.vehicle, (int32_t)lara.RopePtr,
		        (int32_t)lara_item->current_anim_state);
		fflush(stderr);
	}
	lara_item->pos.x_rot = x;
}

#if T4P_LEGACY_SAVES
// ---------------------------------------------------------------------------
// The save bits before log 1123: ANIMATING10 without save_position, SPIKEY_FLOOR
// with no save bit at all (the slot had none). Asked only where this level runs
// the plugin's bits and has an item of either slot.
bool NGKittenHasPre1123Question(int32_t level_items) {
	if (!ng_kitten_coin_bits && !ng_kitten_spark_bits) {
		return false;
	}
	for (int32_t i = 0; i < level_items; i++) {
		if ((ng_kitten_coin_bits && items[i].object_number == ANIMATING10) ||
		    (ng_kitten_spark_bits && items[i].object_number == SPIKEY_FLOOR)) {
			return true;
		}
	}
	return false;
}

void NGKittenSlotsUsePre1123Bits(bool old) {
	if (ng_kitten_coin_bits) {
		objects[ANIMATING10].save_position = old ? 0 : 1;
	}
	if (ng_kitten_spark_bits) {
		objects[SPIKEY_FLOOR].save_flags = old ? 0 : 1;
	}
}
#endif

bool NGKittenIsSparkEmitterSlot(int32_t object_number) {
	return ng_kitten_spark_bits && object_number == SPIKEY_FLOOR;
}

// ---------------------------------------------------------------------------
// Plugin_Kitten's chunk 0x8046 (log 1123), as its cbSaveMyData (0x10001c40) writes it, an older SDK's:
//   LOCAL   {2, 2}           - the struct is one byte (0x10005424), and this SDK's size leaves it out: the byte the
//                               routine puts after the tag is overwritten by the next token. Nothing reads the byte but
//                               the load, which takes the next token's size word for it.
//   actions {3, 1, 0}        - the template's progressive actions; the plugin makes none.
//   GLOBAL  {12, 3, 10 words} - the paws of levels 1-5 (0x10005410), then their golden heads (0x1000541a).
//   {0, 0}
// cbLoadMyData (0x10001e00) copies the GLOBAL's 20 bytes back. A savegame of level 1 written on Windows has the
// chunk as plugin 6, word for word this with every total 0. Until log 1123 the port kept the totals in its private
// 0x845C, which is still read from older saves (trng_savegame.cpp).
int32_t NGKittenPluginNumber() {
	return NGTrngPluginNumber("Plugin_Kitten.dll");
}

bool NGKittenPluginDataWritable() {
	return ng_script_is_trng && NGKittenIsBuildRead() && NGKittenPluginNumber() > 0;
}

int32_t NGKittenPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGKittenPluginDataWritable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGKittenPluginNumber());
	if (with_local) {
		w.push_back(2);   // LOCAL, empty (above)
		w.push_back(2);
		w.push_back(3);   // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(2 + 2 * NG_KITTEN_COUNTED_LEVELS);
		w.push_back(3);
		for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
			w.push_back((uint16_t)ng_kitten_level_paws[i]);
		}
		for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
			w.push_back((uint16_t)ng_kitten_level_heads[i]);
		}
	}
	w.push_back(0);   // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_KITTEN_SAVEDATA")) {
		fprintf(stderr, "KITTEN_SAVEDATA: written (%s%s):", with_local ? "LOCAL " : "", with_global ? "GLOBAL" : "");
		for (uint16_t one : w) {
			fprintf(stderr, " %04x", one);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return (int32_t)w.size();
}

bool NGReadKittenPluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGKittenPluginDataWritable() || count < 1 || words[0] != (uint16_t)NGKittenPluginNumber()) {
		return false;   // TRNG hands a chunk to a plugin by its number alone
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const uint16_t *global = NULL;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 0) {
				return false;   // this SDK's LOCAL token is always empty
			}
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false;   // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 4 * NG_KITTEN_COUNTED_LEVELS) {
				return false;   // the plugin copies 20 bytes whatever the token holds
			}
			global = t.data;
			break;
		default:
			return false;
		}
	}
	if (global) {
		for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
			ng_kitten_level_paws[i] = (int16_t)global[i];
			ng_kitten_level_heads[i] = (int16_t)global[NG_KITTEN_COUNTED_LEVELS + i];
		}
	}
	NGLog(NG_LOG_TYPE_PRINT, "Plugin_Kitten: its data read from chunk 0x8046%s, plugin %u (%s)", hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], global ? "GLOBAL" : "LOCAL");
	if (T4P_GETENV("T4P_DEBUG_KITTEN_SAVEDATA")) {
		fprintf(stderr, "KITTEN_SAVEDATA: read%s (%s):", hub_block ? " from a hub block" : "", global ? "GLOBAL" : "no GLOBAL");
		for (int32_t i = 0; i < NG_KITTEN_COUNTED_LEVELS; i++) {
			fprintf(stderr, " L%d=%d/%d", i + 1, ng_kitten_level_paws[i], ng_kitten_level_heads[i]);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return true;
}

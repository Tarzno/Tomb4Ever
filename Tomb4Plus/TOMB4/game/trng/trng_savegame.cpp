#include "trng_particlesystem.h"
#include <algorithm>
#include <vector>
#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include "../../tomb4/save_convert.h"

#include "../lara.h"
#include "../savegame.h"
#include "trng.h"
#include "trng_keypad.h"
#include "trng_action.h"
#include "trng_condition.h"
#include "trng_flipeffect.h"
#include "trng_fmv.h"   // chunk 0x8004 (log 1269)
#include "trng_cranes.h"
#include "trng_drones.h"
#include "trng_savegame.h"
#include "trng_organizer.h"
#include "trng_triggergroup.h"
#include "trng_tokyosu.h"
#include "trng_scale_item.h"
#include "trng_transform.h"   // action 102 (log 1252)
#include "trng_kitten.h"
#include "trng_add_effect.h"
#include "trng_progressive_action.h"
#include "trng_extra_state.h"
#include "trng_elevator.h"
#include "trng_cutscene_actor.h"
#include "trng_cutscene_camera.h"
#include "trng_speech.h"
#include "trng_classic_inventory.h"
#include "trng_flep_image.h"   // NGReadTrngTimerTextPointers
#include "trng_anim_texture.h"  // TRNG's chunk 0x8030 (log 1012)
#include "../../specific/file.h"   // aranges, nAnimUVRanges
#include "../../tomb4/tomb4plus/t4plus_items.h"

#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../gameflow.h"
#include "trng_vscroll.h"
#include "../../specific/function_table.h"
#include "trng_globaltrigger.h"
#include "../../specific/audio.h"
#include "../objects/vehicles/kayak.h"
#include "../objects/vehicles/minecart.h"
#include "../objects/general/parallel_bars.h"   // chunk 0x800F's two fields (log 1051)
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../items.h"   // ItemNewRoom (link a moved item into its saved room)
#include "../footprnt.h"   // PlugIn_footprints' chunk 0x8046 (log 1111)
#include "trng_plugin_camera.h"   // Plugin_Camera's chunk 0x8046 (log 1112)
#include "trng_plugin_bass.h"     // Plugin_BASS's chunk 0x8046 (log 1121)
#include "trng_chocolatefanflaresfx.h" // Plugin_ChocolateFanFlareSFX's chunk 0x8046 (log 1122)
#include "trng_plugin_template_data.h"  // Plugin_ObjectHelper's, Plugin_Video's, Plugin_AODfanChocolateFanChronicles', Plugin_Blade's, Plugin_Rollingball's and Plugin_Fog's chunks 0x8046 (logs 1113-1116, 1124, 1126)
#include "trng_chocolatefan.h"           // Plugin_AODfanChocolateFanTR1's chunk 0x8046 (log 1117)
#include "trng_automaticfov.h"           // Plugin_AutomaticFov's chunk 0x8046 (log 1118)
#include "../control.h"
#include "../../specific/polyinsert.h"
#include "../../tomb4/tomb4plus/t4plus_weather.h"
#include "../../specific/trng_background.h"   // the pop-up image in chunk 0x800F (log 1015)
#include "trng_akyvmix.h"
#include "../tomb4fx.h"
#include "../objects/general/tightrope.h"
#include "trng_show_sprite.h"
#include "trng_custom_bar.h"
#include "trng_anim_texture.h"
#include "trng_weather.h"
#include "trng_diary.h"
#include "trng_script_parser.h"
#include "trng_savegame_shot.h"
#include "trng_flep_patches.h"
#include "trng_freeclimbing.h"
#include "trng_fish.h"
#include "trng_cinv_savedata.h"
#include "trng_akyvmix02_savedata.h"
#include "trng_akyvmix03_savedata.h"
#include "trng_akyvmix01_savedata.h"
#include "trng_tokyosu_savedata.h"
#include "trng_flep_savedata.h"
#include "trng_deserteagle.h"     // Plugin_DesertEagle's chunk 0x8046 (log 1128)
#include "../objects/effects/locusts.h"
#include "../../tomb4/tomb4plus/t4plus_mirror.h"   // chunk 0x8013

// Raised from 0x8000: the real TRNG engine writes NG blocks far larger than
// that (Movement At The Monastery: 51942 bytes), and an oversized block was
// rejected wholesale with "overflow!", silently discarding EVERY piece of TRNG
// state in an original-engine savegame. Reading those is the direction that
// matters for savegame exchange between players.
// Raised again for TRNG's Customize=CUST_INNER_SCREENSHOT (chunk 0x8460): the
// picture stored inside a savegame is up to 640*480*3 = 900 KB on its own, far
// past the 128 KB that was ample for state alone. Only games that ask for a
// picture ever come near this; the block is written at its real length, so a
// save without one is exactly the size it always was.
#define MAX_NG_SAVEGAME_BUFFER_SIZE 0x140000

uint32_t ng_savegame_buffer_size = 0;
int8_t ng_savegame_buffer[MAX_NG_SAVEGAME_BUFFER_SIZE];

bool NGIsNGSavegame() {
	return ng_savegame_buffer_size > 0;
}

uint32_t NGWriteOldFlipeffects(uint32_t position) {
	uint32_t old_flipeffect_size = 0;
	old_flipeffect_size += sizeof(uint16_t);
	old_flipeffect_size += sizeof(uint16_t);
	old_flipeffect_size += sizeof(uint16_t);
	for (int32_t i = 0; i < old_flipeffect_count; i++) {
		if (i < NG_MAX_OLD_FLIPEFFECTS) {
			old_flipeffect_size += sizeof(uint16_t);
			old_flipeffect_size += sizeof(uint32_t);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old flipeffect overflow!");
		}
	}

	old_flipeffect_size /= sizeof(uint16_t);

	NG_WRITE_16(ng_savegame_buffer, position, old_flipeffect_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8003);

	NG_WRITE_16(ng_savegame_buffer, position, old_flipeffect_count);
	for (int32_t i = 0; i < old_flipeffect_count; i++) {
		if (i < NG_MAX_OLD_FLIPEFFECTS) {
			NG_WRITE_16(ng_savegame_buffer, position, old_flipeffects[i].flags);
			NG_WRITE_32(ng_savegame_buffer, position, old_flipeffects[i].offset_floor_data);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old flipeffect overflow!");
		}
	}

	return position;
}

// TRNG chunk 0x8004: which videos have been shown, 128 bytes of 0 or 1 (VetFmvEseguiti; written at
// 0x10066b67, 0x80 bytes). In every file, and in the hub's Lara block. Zeros until log 1269.
//
// This used to compute its own size with a loop whose bound it incremented
// inside the body: `for (i = 0; i < size; i++) { if (i < 128) size++; else
// log("Old fmv overflow!"); }`. Because i and size advanced together the loop
// ran until i hit 128, then logged **four** times before terminating - which is
// exactly the four "Old fmv overflow!" lines that appeared on every single
// save. It was pure noise: the value it arrived at, 132 bytes = 66 words, is
// the correct size, and the chunk was always written correctly. Replaced with
// the arithmetic it was doing the long way round.
#define NG_OLD_FMV_BYTES 128

uint32_t NGWriteOldFMV(uint32_t position) {
	// size word + ident word + the flag bytes, reported in 16-bit words.
	const uint32_t old_fmv_size = (sizeof(uint16_t) + sizeof(uint16_t) + NG_OLD_FMV_BYTES) / sizeof(uint16_t);

	NG_WRITE_16(ng_savegame_buffer, position, old_fmv_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8004);

	for (int32_t i = 0; i < NG_OLD_FMV_BYTES; i++) {
		NG_WRITE_8(ng_savegame_buffer, position, NGFmvWasShown(i) ? 1 : 0);
	}

	return position;
}

uint32_t NGWriteCoordinates(uint32_t position) {
	if (moved_item_indicies_count > 0) {
		uint32_t coordinates_size = 0;
		coordinates_size += sizeof(uint16_t);
		coordinates_size += sizeof(uint16_t);
		coordinates_size += sizeof(uint16_t);
		for (int32_t i = 0; i < moved_item_indicies_count; i++) {
			coordinates_size += sizeof(uint16_t);
		}

		for (int32_t i = 0; i < moved_item_indicies_count; i++) {
			coordinates_size += sizeof(uint16_t);
			coordinates_size += sizeof(uint16_t);
			coordinates_size += sizeof(uint16_t);

			coordinates_size += sizeof(uint32_t);
			coordinates_size += sizeof(uint32_t);
			coordinates_size += sizeof(uint32_t);
			coordinates_size += sizeof(uint16_t);
		}

		coordinates_size /= sizeof(uint16_t);

		NG_WRITE_16(ng_savegame_buffer, position, coordinates_size);
		NG_WRITE_16(ng_savegame_buffer, position, 0x8006);

		NG_WRITE_16(ng_savegame_buffer, position, moved_item_indicies_count);
		for (int32_t i = 0; i < moved_item_indicies_count; i++) {
			NG_WRITE_16(ng_savegame_buffer, position, moved_item_indicies[i]);
		}

		for (int32_t i = 0; i < moved_item_indicies_count; i++) {
			ITEM_INFO* item = T4PlusGetItemInfoForID(moved_item_indicies[i]);
			if (item) {
				// TRNG's order: y rotation, then x (StrSalvaCords' OrientingH,
				// OrientingV; Coyote Creek 2's DLL reads them so at 0x1009cae5, and
				// a Windows save of Mists of Avalon holds its two doors' authored
				// yaw -16384 in the first word). Until log 1098 x went first, so
				// every moved item crossing the engines came turned on its side.
				NG_WRITE_16(ng_savegame_buffer, position, item->pos.y_rot);
				NG_WRITE_16(ng_savegame_buffer, position, item->pos.x_rot);
				// TRNG writes `FlagsMain & 4` - the status field's high bit in place,
				// so 4 (Tomb_NextGeneration.cpp 32044; TRBiohazard's Windows saves).
				// Both readers test for non-zero; until log 1129 we wrote 1.
				if (item->status & 0x02) {
					NG_WRITE_16(ng_savegame_buffer, position, 4);
				} else {
					NG_WRITE_16(ng_savegame_buffer, position, 0);
				}
				NG_WRITE_32(ng_savegame_buffer, position, item->pos.x_pos);
				NG_WRITE_32(ng_savegame_buffer, position, item->pos.y_pos);
				NG_WRITE_32(ng_savegame_buffer, position, item->pos.z_pos);
				NG_WRITE_16(ng_savegame_buffer, position, item->room_number);
			} else {
				NG_WRITE_16(ng_savegame_buffer, position, 0);
				NG_WRITE_16(ng_savegame_buffer, position, 0);
				NG_WRITE_16(ng_savegame_buffer, position, 0);
				NG_WRITE_32(ng_savegame_buffer, position, 0);
				NG_WRITE_32(ng_savegame_buffer, position, 0);
				NG_WRITE_32(ng_savegame_buffer, position, 0);
				NG_WRITE_16(ng_savegame_buffer, position, 0);
			}
		}

		// T4Plus chunk 0x8475 (log 1098): "this block's 0x8006 is in TRNG's
		// order". A block of ours without it (it holds 0x8440) was written with
		// x first. One word, the version: 1.
		NG_WRITE_16(ng_savegame_buffer, position, 3);
		NG_WRITE_16(ng_savegame_buffer, position, 0x8475);
		NG_WRITE_16(ng_savegame_buffer, position, 1);
	}
	return position;
}

// The on-screen timer states ride in THIS chunk in the real engine's format
// (log 421, replacing the T4Plus-private chunks 0x8453/0x8454 of logs 419/420
// so saves stay cross-compatible with Windows TRNG). The DLL models them as
// slot records in the same 0x20-byte array this chunk dumps - decoded from
// the flip-264/265/269/270 handlers, the action-52 creator (dispatch case 51,
// table 0x10041072) and the per-record processor (66-case dispatch at
// 0x1004c717, index = type-1):
//   type 0x2f (= AZ_TIMER_TRNG):      TRNG timer RUNNING. +6 = variable id
//     (0x73 global / 0x33 local), +8 = i32 increment (+1 up / -1 countdown).
//     Flip 265 stops the timer by freeing the record.
//   type 0x30 (= AZ_SHOW_TIMER_TRNG): TRNG timer DISPLAYED. +2 = id, +4 =
//     hide countdown in ticks (0xffff = forever), +6 = 4, +8 = pointer to the
//     DLL's own placeholder text ("#0073" / "#0033" - the display is
//     literally a print-text whose text is the variable placeholder; the DLL
//     is fixed-base so the pointer survives a round trip, but its VALUE is per
//     DLL build: 0x1015a3e0/e8 in 1.3.0.7, see NGReadTrngTimerTextPointers),
//     +0xc = 0, +0xe = 0xffff, +0x10 = 2, +0x14 = u32 position.
//   type 0x24 (= AZ_SHOW_TIMER_ITEM): the action-52 item countdown readout.
//     +2 = item index, +4 = linger countdown (created as 0x1e = 30, exactly
//     our TIMER_TRACKER_TIMEOUT), +6 = the action's (E) format value.
// The timer VALUES ride separately in chunks 0x8038/0x8039 (TRNG's variable
// block) and the item's own timer in the classic stream - both already
// interop. Our runtime keeps this state in globals rather than records, so
// the records are synthesized here and consumed by the reader below.
static int32_t NGSynthesizeTimerSlotRecords(NGProgressiveAction* out, int32_t max_out) {
	int32_t n = 0;

	int16_t global_inc, local_inc;
	uint16_t global_pos, local_pos;
	int32_t global_hide, local_hide;
	if (!NGGetTimerDisplayState(&global_inc, &global_pos, &global_hide,
	                            &local_inc, &local_pos, &local_hide)) {
		global_inc = local_inc = 0;
		global_pos = local_pos = 0;
		global_hide = local_hide = 0;
	}

	// The record's text pointer is an address INSIDE the game's own DLL, and a
	// different one in every build - so it is read from the DLL the game ships,
	// not assumed. The two constants are 1.3.0.7's and used to be written for
	// every game: a Coyote Creek 2 (1.2.2.6) or TR Requiem (1.2.2.7) save with a
	// TRNG timer on screen then handed the Windows engine a pointer into the
	// middle of unrelated DLL data to print (savegame pointer sweep, log 715).
	static uint32_t global_text_ptr = 0x1015a3e0, local_text_ptr = 0x1015a3e8;
	static bool text_ptrs_read = false;
	if (!text_ptrs_read) {
		text_ptrs_read = true;
		uint32_t g = 0, l = 0;
		if (NGReadTrngTimerTextPointers(&g, &l)) {
			global_text_ptr = g;
			local_text_ptr = l;
		} else {
			NGLog(NG_LOG_TYPE_NOTE, "savegame: the timer texts were not found in Tomb_NextGeneration.dll - "
			      "a saved TRNG timer display carries 1.3.0.7's addresses");
		}
		if (T4P_GETENV("T4P_DEBUG_TIMER_TEXT_PTR")) {
			fprintf(stderr, "TIMERTEXTPTR: global=%#x local=%#x\n", global_text_ptr, local_text_ptr);
			fflush(stderr);
		}
	}

	const struct { uint16_t id; int16_t inc; uint16_t pos; int32_t hide; uint32_t text_ptr; } timers[2] = {
		{ 0x73, global_inc, global_pos, global_hide, global_text_ptr },
		{ 0x33, local_inc, local_pos, local_hide, local_text_ptr },
	};
	for (int32_t t = 0; t < 2; t++) {
		if (timers[t].inc != 0 && n < max_out) {
			NGProgressiveAction* r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = (NGProgressiveActionType)0x2f;
			r->argument1_u16 = timers[t].id;
			r->argument2_u32[0] = (uint32_t)(int32_t)timers[t].inc;
		}
		// hide == 0 means the readout is gone - the DLL frees the record then.
		if (timers[t].pos != 0 && timers[t].hide != 0 && n < max_out) {
			NGProgressiveAction* r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = (NGProgressiveActionType)0x30;
			r->item_index = (int16_t)timers[t].id;
			r->duration = (timers[t].hide < 0 || timers[t].hide > 0xfffe) ? 0xffff : (uint16_t)timers[t].hide;
			r->argument1_u16 = 4;
			r->argument2_u32[0] = timers[t].text_ptr;
			r->argument2_u32[1] = 0xffff0000;   // words +0xc = 0, +0xe = 0xffff
			r->argument2_u32[2] = 0x00000002;   // words +0x10 = 2, +0x12 = 0
			r->argument2_u32[3] = timers[t].pos;
		}
	}

	// One record per item with a countdown, in the port's list order (log 1051;
	// the one on screen alone before that).
	int32_t tracker_item;
	uint16_t tracker_type, tracker_remaining;
	for (int32_t slot = 0; NGGetDisplayTimerState(&slot, &tracker_item, &tracker_type, &tracker_remaining) && n < max_out; slot++) {
		ITEM_INFO* item = T4PlusGetItemInfoForID(tracker_item);
		// The record is alive by the draw's own test (0x10052890): it dies
		// only once the linger has run out AND the timer is exactly 0 or -1.
		// A NEGATIVE timer keeps it up with linger 0 - TR Requiem's Grail
		// countdown - so "linger != 0" dropped it from every save (log 664).
		const bool alive = item && !(tracker_remaining == 0 &&
		                             (item->timer == 0 || item->timer == -1));
		if (alive) {
			NGProgressiveAction* r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = (NGProgressiveActionType)0x24;
			r->item_index = (int16_t)tracker_item;
			r->duration = tracker_remaining;
			r->argument1_u16 = tracker_type;
		}
	}

	return n;
}

// The timers' records at most: TRNG's two timers, each running and shown, and the
// countdowns of action 52.
#define NG_MAX_TIMER_RECORDS (4 + 16)

// How many synthesised in-flight-movement records this chunk will carry. One
// per active axis lane, so an item moving on two axes contributes two.
#define NG_MAX_SYNTHESIZED_MOVE_RECORDS 64

// The texts on screen as TRNG's type-7 records (log 954; NGGetPrintRecords
// has the field map). In a savegame file AND in a level's hub block, as TRNG
// keeps them (log 1010): its hub preparation ("Prepared HUB For Level",
// 0x100cdb17 - SalvataggioHubNg, from Patch_CF at the end of the exe's
// level-leaving save, exe 0x45B1B6) runs while the level and its texts are
// still live, and its level block keeps every progressive record but Lara's
// five (types 3-5 / 15 / 16, which go to the second block 0x100cdb99) - so a
// text on screen when Lara leaves a level is back when she returns. Until log
// 1010 the port left them out of the hub block.
// +8 (the text pointer) and +0x18 / +0x1c (x, y in the window's pixels) are
// written 0: TRNG's load sets all three before the record is drawn
// (0x100b36f5 -> 0x1007c002, 0x100b3704 -> 0x1007ba75).
#define NG_MAX_PRINT_RECORDS (2 + MAX_NG_DISPLACED_PRINTS + MAX_NG_SUBTITLE_SLOTS)

// The scrolls on screen as TRNG's type-0x28 / 0x29 records (log 972;
// trng_vscroll.h has the field map). Kept by the same writer rule as type 7
// (0x10067e90: every type above 16 goes where type 7 goes - the file, and the
// per-level hub block; in the port's hub block too since log 1010).
#define NG_MAX_SCROLL_RECORDS (16 + 8)

static int32_t NGSynthesizeScrollRecords(NGProgressiveAction *out, int32_t max_out) {
	NG_SCROLL_RECORD scrolls[NG_MAX_SCROLL_RECORDS];
	const int32_t count = NGGetScrollRecords(scrolls, max_out < NG_MAX_SCROLL_RECORDS ? max_out : NG_MAX_SCROLL_RECORDS);
	for (int32_t i = 0; i < count; i++) {
		NGProgressiveAction *r = &out[i];
		memset(r, 0, sizeof(*r));
		r->type = (NGProgressiveActionType)scrolls[i].type;
		r->item_index = (int16_t)scrolls[i].string_word;
		r->duration = 0;
		r->argument1_u16 = scrolls[i].size_byte;
		r->argument2_u32[0] = 0;   // +8: the text pointer, re-read by TRNG's drawer each frame
		r->argument2_u32[1] = (uint32_t)scrolls[i].format | ((uint32_t)scrolls[i].param_id << 16);
		r->argument2_u32[2] = (uint32_t)scrolls[i].color | ((uint32_t)scrolls[i].fixed_coord << 16);
		r->argument2_u32[3] = (uint32_t)scrolls[i].text_offset | ((uint32_t)scrolls[i].flag16 << 16);
		memcpy(&r->argument2_u32[4], &scrolls[i].speed, sizeof(float));
		memcpy(&r->argument2_u32[5], &scrolls[i].moving_coord, sizeof(float));
	}
	return count;
}

static int32_t NGSynthesizePrintRecords(NGProgressiveAction *out, int32_t max_out) {
	NG_PRINT_RECORD prints[NG_MAX_PRINT_RECORDS];
	const int32_t count = NGGetPrintRecords(prints, NG_MAX_PRINT_RECORDS);
	int32_t n = 0;
	for (int32_t i = 0; i < count && n < max_out; i++) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = (NGProgressiveActionType)7;
		r->item_index = (int16_t)prints[i].string_word;
		r->duration = prints[i].frames;
		r->argument1_u16 = prints[i].size_byte;
		r->argument2_u32[1] = (uint32_t)prints[i].format | ((uint32_t)prints[i].param_id << 16);
		r->argument2_u32[2] = prints[i].color;
		r->argument2_u32[3] = prints[i].position;
	}
	return n;
}

// Which block a writer fills (log 1011) - TRNG's FormattaHeaderSavegame(
// TestCompleto, TestSoloLara) in the port's words: a savegame file's whole NG
// block, a hub LEVEL block (what stays with the level left), or the hub's Lara
// block (what follows the player). trng_savegame.h has the list.
enum NGBlockKind { NG_BLOCK_FILE, NG_BLOCK_HUB_LEVEL, NG_BLOCK_HUB_LARA };

// Lara's five progressive record types: AZ_BLOCK_DISABLE_KEY 3,
// AZ_BLOCK_SENDING_KEY 4, AZ_HIDE_SCREEN 5, AZ_LARA_TRANSPARENT 15,
// AZ_LARA_INVULNERABLE 16. FormattaHeaderSavegame puts them into the Lara block
// and every other type into the level's.
static bool NGProgressiveTypeFollowsLara(uint16_t type) {
	return type == 3 || type == 4 || type == 5 || type == 15 || type == 16;
}

// What the port keeps in structures of its own and TRNG in its progressive actions
// (log 1053): rotations, colours, fog, free hands, flipmaps, faded and thawing objects,
// scaled statics, sprites, bars, Windows-font lines, the attached effects ... - each
// file's NGSynthesize...Records has the fields. All of level types. Where the port has a
// chunk of its own as well, its own saves are restored from that (NGRestorePortRecord).
static int32_t NGSynthesizePortRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = NGSynthesizeExtraStateRecords(out, max_out);
	n += NGSynthesizeFlipeffectRecords(out + n, max_out - n);
	n += NGSynthesizeScaleRecords(out + n, max_out - n);
	n += NGSynthesizeSpriteRecords(out + n, max_out - n);
	n += NGSynthesizeCustomBarRecords(out + n, max_out - n);
	n += NGSynthesizeWTextRecords(out + n, max_out - n);
	n += NGSynthesizeAddEffectRecords(out + n, max_out - n);
	return n;
}

// Such a record out of a savegame; `ports` says whether the port wrote the block. True:
// dealt with.
static bool NGRestorePortRecord(const NGProgressiveAction *record, bool ports) {
	if (NGRestoreSharedStateRecord(record) || NGRestoreCustomBarRecord(record))
		return true;
	switch ((int32_t)record->type) {
		case AZ_ADD_EFFECT:            // 0x843A
		case AZ_ROTATE_STATIC:         // 0x843D
		case AZ_ROTATE_MOVEABLE:       // 0x8448
		case AZ_CHANGE_COLOR_STATIC:   // 0x8444
		case AZ_CHANGE_FOG_DISTANCE:   // 0x8464
		case AZ_PULSE_FOG_DISTANCE:
		case AZ_TEMP_FREE_HANDS:       // 0x8449
		case AZ_TRANSPARENT_ENEMY:     // 0x8446
		case AZ_RESUME_FROZEN:         // 0x8458
		case AZ_ALTERNATE_FLIPMAP:     // 0x8433
		case AZ_SCALE_STATIC:          // 0x845B
		case AZ_SHOW_SPRITE:           // 0x843C
		case AZ_PRINT_WINDOWS_TEXT:    // 0x8452
		case 66:                       // AZ_CAMERA_INFINITE, 0x8459
			break;
		case AZ_PRINT_WINDOWS_STRING:
			// The inventory's own texts in the Windows font, up for one frame - with an
			// address of the memory the other engine ran in.
			return true;
		default:
			return false;
	}
	// A lift's blood on Lara (effect id 0xffff) is in no chunk of the port's own: it is
	// restored from this record whoever wrote the save (log 1163).
	if (record->type == AZ_ADD_EFFECT && record->argument2_s16[4] == -1) {
		NGRestoreAddEffectRecord(record);
		return true;
	}
	// The stop picture of flipeffect 402 and what is left of a sprite's entrance are in
	// TRNG's record only; the port's chunk 0x843C puts the sprite on screen (log 1192, 1228).
	if (ports && record->type == AZ_SHOW_SPRITE) {
		NGRestoreShowSpriteDetails(record);
		return true;
	}
	if (ports)
		return true;
	if (!NGRestoreExtraStateRecord(record) && !NGRestoreFlipeffectRecord(record) && !NGRestoreScaleRecord(record) &&
	        !NGRestoreSpriteRecord(record) && !NGRestoreWTextRecord(record)) {
		NGRestoreAddEffectRecord(record);
	}
	return true;
}

// An item made during play (a thing action 102 turned something into, an item action 97 laid down) gets another
// number when a save is read: what names one is written with that (log 1252; sgSavedItemNumber). TRNG writes the number
// it had, which is the same as long as nothing made before it is gone. One the save does not hold keeps its number here,
// as before.
static int16_t NGItemNumberForSave(int16_t item_number) {
	const int32_t saved = item_number < level_items ? item_number : sgSavedItemNumber(item_number);
	return (int16_t)(saved >= 0 ? saved : item_number);
}

static NGProgressiveAction NGProgressiveRecordForSave(const NGProgressiveAction* r) {
	NGProgressiveAction record = *r;
	switch (record.type) {
		case AZ_TRANSFORM_ITEM:
			record.argument2_s16[0] = NGItemNumberForSave(record.argument2_s16[0]);
			if (record.argument2_s16[5] & 0x1000)   // the new object is there; its slot until then
				record.argument2_s16[1] = NGItemNumberForSave(record.argument2_s16[1]);
			break;
		case AZ_ROTATE_ITEM_HORIZONTAL:
		case AZ_ROTATE_ITEM_VERTICAL:
		case AZ_TURN_FACING_HORIZONTAL:
		case AZ_TURN_FACING_VERTICAL:
		case AZ_ADD_EFFECT:
		case AZ_MOVE_ANIMATING:
		case AZ_MOVE_MOVEABLE:
		case AZ_ROTATE_MOVEABLE:
		case AZ_CHANGE_COLOR_MOVEABLE:
		case AZ_SHOW_TIMER_ITEM:
		case AZ_TRANSPARENT_ENEMY:
		case AZ_RESUME_FROZEN:
		case AZ_H_CIRCULAR_ROTATE:
			record.item_index = NGItemNumberForSave(record.item_index);
			break;
		default:
			break;
	}
	return record;
}

uint32_t NGWriteProgressiveActions(uint32_t position, NGBlockKind kind) {
	NGProgressiveAction timer_records[2 + NG_MAX_TIMER_RECORDS + NG_MAX_PRINT_RECORDS + NG_MAX_SCROLL_RECORDS];
	int32_t timer_record_count = 0;
	// Lara's protection and transparency, two of her own five types (log 1051).
	if (kind != NG_BLOCK_HUB_LEVEL) {
		timer_record_count = NGSynthesizeLaraProtectionRecords(timer_records, 2);
	}
	// The synthesized records - timers, texts and scrolls on screen (log 1010),
	// in-flight movement - are all of level types: a file and a level block.
	if (kind != NG_BLOCK_HUB_LARA) {
		timer_record_count += NGSynthesizeTimerSlotRecords(timer_records + timer_record_count, NG_MAX_TIMER_RECORDS);
		timer_record_count += NGSynthesizePrintRecords(timer_records + timer_record_count, NG_MAX_PRINT_RECORDS);
		timer_record_count += NGSynthesizeScrollRecords(timer_records + timer_record_count, NG_MAX_SCROLL_RECORDS);
	}

	// In-flight item movement, in TRNG's OWN form (type 13), so the real engine
	// sees it - our chunk 0x8445 is private and it skips it (log 611).
	NGProgressiveAction move_records[NG_MAX_SYNTHESIZED_MOVE_RECORDS];
	int32_t move_record_count = 0;
	static NGProgressiveAction port_records[NG_MAX_PROGRESSIVE_ACTIONS];
	int32_t port_record_count = 0;
	if (kind != NG_BLOCK_HUB_LARA) {
		port_record_count = NGSynthesizePortRecords(port_records, NG_MAX_PROGRESSIVE_ACTIONS);
		move_record_count = NGSynthesizeItemMovementRecords(move_records, NG_MAX_SYNTHESIZED_MOVE_RECORDS);
		// ... and the static sibling, type 29 (log 615). Same chunk, same reason.
		move_record_count += NGSynthesizeStaticMovementRecords(
		        move_records + move_record_count, NG_MAX_SYNTHESIZED_MOVE_RECORDS - move_record_count);
	}

	int32_t live_count = progressive_action_count;
	if (live_count > NG_MAX_PROGRESSIVE_ACTIONS) {
		NGLog(NG_LOG_TYPE_ERROR, "Progressive action overflow!");
		live_count = NG_MAX_PROGRESSIVE_ACTIONS;
	}
	// The live records this block takes: all of them in a file, Lara's five in
	// the Lara block, the others in a level block (log 1011).
	static int16_t stored_index[NG_MAX_PROGRESSIVE_ACTIONS];
	int32_t stored_count = 0;
	for (int32_t i = 0; i < live_count; i++) {
		if (progressive_actions[i].type == AZ_LIGHTNING && progressive_actions[i].item_index >= MAX_NG_LIGHTNINGS)
			continue;   // a plugin's bolt (NGStartLightningBetween): no script defines the record it names
		const bool laras = NGProgressiveTypeFollowsLara((uint16_t)progressive_actions[i].type);
		if (kind == NG_BLOCK_FILE || (kind == NG_BLOCK_HUB_LARA) == laras) {
			stored_index[stored_count++] = (int16_t)i;
		}
	}
	int32_t total_count = stored_count + timer_record_count + move_record_count + port_record_count;
	// TRNG's load copies the records into a list of 100 without looking.
	if (total_count > NG_MAX_PROGRESSIVE_ACTIONS) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8007: %d records, TRNG's list holds %d - the rest left out",
		      total_count, NG_MAX_PROGRESSIVE_ACTIONS);
		total_count = NG_MAX_PROGRESSIVE_ACTIONS;
	}

	// A file always has the chunk; a hub block only when it has records, as
	// FormattaHeaderSavegame writes it (TotTempAzioni).
	if (kind != NG_BLOCK_FILE && total_count == 0) {
		return position;
	}

	// size word (header-inclusive, in words): size + ident + count + records
	// of 16 words each (4 u16 + 6 u32 = the DLL's 0x20-byte slot record).
	uint32_t chunk_size_words = 3 + (uint32_t)total_count * 16;

	NG_WRITE_16(ng_savegame_buffer, position, chunk_size_words);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8007);

	NG_WRITE_16(ng_savegame_buffer, position, total_count);
	for (int32_t i = 0; i < total_count; i++) {
		const NGProgressiveAction* r;
		if (i < stored_count)
			r = &progressive_actions[stored_index[i]];
		else if (i < stored_count + timer_record_count)
			r = &timer_records[i - stored_count];
		else if (i < stored_count + timer_record_count + move_record_count)
			r = &move_records[i - stored_count - timer_record_count];
		else
			r = &port_records[i - stored_count - timer_record_count - move_record_count];
		const NGProgressiveAction saved = NGProgressiveRecordForSave(r);
		r = &saved;
		NG_WRITE_16(ng_savegame_buffer, position, r->type);
		NG_WRITE_16(ng_savegame_buffer, position, r->item_index);
		NG_WRITE_16(ng_savegame_buffer, position, r->duration);
		NG_WRITE_16(ng_savegame_buffer, position, r->argument1_u16);
		for (int32_t j = 0; j < NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT; j++) {
			NG_WRITE_32(ng_savegame_buffer, position, r->argument2_u32[j]);
		}
	}

	return position;
}

// GT_NO_ACTION_ON_ITEM (type 37, log 1199). TRNG 1.3.0.7 0x1005ba1c walks its list of
// running effects (0x10376ea7, 0x20 bytes each, count 0x10376ea5) and calls the item
// busy when ANY record with a type other than 0 has that item number at +2 - whatever
// the record is; a scaling's +2 is its PARAM_SCALE_ITEM id, a sprite's its
// PARAM_SHOW_SPRITE id, and those count too. The port keeps much of that list in its
// own structures and rebuilds it, in TRNG's form, only when it writes a save - so this
// asks exactly what a file save would hold: the live records, then the same
// synthesizers in the same order as NGWriteProgressiveActions (kind NG_BLOCK_FILE).
// Keep the two in step. A record TRNG runs and the port neither keeps nor synthesizes
// is missed here as it is in a save.
bool NGTrngRecordNamesItem(int16_t item_index) {
	int32_t live_count = progressive_action_count;
	if (live_count > NG_MAX_PROGRESSIVE_ACTIONS)
		live_count = NG_MAX_PROGRESSIVE_ACTIONS;
	for (int32_t i = 0; i < live_count; i++) {
		if (progressive_actions[i].type != 0 && progressive_actions[i].item_index == item_index)
			return true;
	}
	static NGProgressiveAction synthesized[2 + NG_MAX_TIMER_RECORDS + NG_MAX_PRINT_RECORDS + NG_MAX_SCROLL_RECORDS +
	                                       NG_MAX_SYNTHESIZED_MOVE_RECORDS + NG_MAX_PROGRESSIVE_ACTIONS];
	int32_t n = NGSynthesizeLaraProtectionRecords(synthesized, 2);
	n += NGSynthesizeTimerSlotRecords(synthesized + n, NG_MAX_TIMER_RECORDS);
	n += NGSynthesizePrintRecords(synthesized + n, NG_MAX_PRINT_RECORDS);
	n += NGSynthesizeScrollRecords(synthesized + n, NG_MAX_SCROLL_RECORDS);
	const int32_t move_start = n;
	n += NGSynthesizeItemMovementRecords(synthesized + n, NG_MAX_SYNTHESIZED_MOVE_RECORDS);
	n += NGSynthesizeStaticMovementRecords(synthesized + n, NG_MAX_SYNTHESIZED_MOVE_RECORDS - (n - move_start));
	n += NGSynthesizePortRecords(synthesized + n, NG_MAX_PROGRESSIVE_ACTIONS);
	for (int32_t i = 0; i < n; i++) {
		if (synthesized[i].type != 0 && synthesized[i].item_index == item_index)
			return true;
	}
	return false;
}

uint32_t NGWriteOldActions(uint32_t position) {
	uint32_t old_action_size = 0;
	old_action_size += sizeof(uint16_t);
	old_action_size += sizeof(uint16_t);
	old_action_size += sizeof(uint16_t);
	for (int32_t i = 0; i < old_action_count; i++) {
		if (i < NG_MAX_OLD_ACTIONS) {
			old_action_size += sizeof(uint16_t);
			old_action_size += sizeof(uint32_t);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old action overflow!");
		}
	}

	old_action_size /= sizeof(uint16_t);

	NG_WRITE_16(ng_savegame_buffer, position, old_action_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8008);

	NG_WRITE_16(ng_savegame_buffer, position, old_action_count);
	for (int32_t i = 0; i < old_action_count; i++) {
		if (i < NG_MAX_OLD_ACTIONS) {
			NG_WRITE_16(ng_savegame_buffer, position, old_actions[i].flags);
			NG_WRITE_32(ng_savegame_buffer, position, old_actions[i].offset_floor_data);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old action overflow!");
		}
	}

	return position;
}

uint32_t NGWriteOldConditions(uint32_t position) {
	uint32_t old_condition_size = 0;
	old_condition_size += sizeof(uint16_t);
	old_condition_size += sizeof(uint16_t);
	old_condition_size += sizeof(uint16_t);
	for (int32_t i = 0; i < old_condition_count; i++) {
		if (i < NG_MAX_OLD_CONDITIONS) {
			old_condition_size += sizeof(uint16_t);
			old_condition_size += sizeof(uint32_t);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old condition overflow!");
		}
	}

	old_condition_size /= sizeof(uint16_t);

	NG_WRITE_16(ng_savegame_buffer, position, old_condition_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x800E);

	NG_WRITE_16(ng_savegame_buffer, position, old_condition_count);
	for (int32_t i = 0; i < old_condition_count; i++) {
		if (i < NG_MAX_OLD_CONDITIONS) {
			NG_WRITE_16(ng_savegame_buffer, position, old_conditions[i].flags);
			NG_WRITE_32(ng_savegame_buffer, position, old_conditions[i].offset_floor_data);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Old condition overflow!");
		}
	}

	return position;
}

// TRNG's StrDatiVariabili, packed (492 bytes). A level block's copy has Lara's
// four fields zero (EstraiDatiVariabili(false) never copies them) and the Lara
// block's copy, chunk 0x8036 VAR_DATA_LARA, ONLY those four: KeysToStop,
// StatusNG (& INFINITE_AIR | DISABLE_WEAPONS | HIDE_HOLSTERS | IMMORTAL_LARA),
// TestDisableFeatures, CounterGame (log 1011).
enum {
	NG_SNG_INFINITE_AIR = 0x01,
	NG_SNG_DISABLE_WEAPONS = 0x02,
	NG_SNG_HIDE_HOLSTERS = 0x04,
	NG_SNG_IMMORTAL_LARA = 0x08,
	NG_SNG_SUPER_BINOCULARS = 0x200,   // flipeffect 365 (log 1189)
};

// What a savegame keeps of a bar's state word: all but NG_RBS_BURNT, which lasts a frame.
#define NG_RBS_SAVED (NG_RBS_SHOWN | NG_RBS_BLINKING | NG_RBS_RESTORING | NG_RBS_EMPTY | NG_RBS_BLINK_PHASE | NG_RBS_NAMED)

// A bar that had its name on screen has it again (log 1233). TRNG has the text itself in
// the save, a print record in chunk 0x8007 (NGRestorePrintRecord), and the bit beside it;
// the port writes neither for Windows - without the bit TRNG puts the name up anew on
// Lara's next frame in the room - and keeps the bit in its own 0x8434 / 0x8450. A bar that
// was on screen had its name there, bit or no bit: the port's saves before log 1233.
static void NGRestoreRoomBarName(NG_ROOM_BAR *bar) {
	const bool cold = bar == &ng_cold_bar;
	const NG_DAMAGE_SETUP &setup = cold ? current_cold_water_setup : current_damage_room_setup;
	if ((bar->state & (NG_RBS_NAMED | NG_RBS_SHOWN)) && setup.bar_name_string != 0xffff) {
		NGShowRoomBarName(cold, setup.bar_name_string, (setup.flags & DMG_LITTLE_TEXT) != 0);
		bar->state |= NG_RBS_NAMED;
	}
}

static uint16_t NGRoomBarValueForSave(const NG_ROOM_BAR *bar) {
	return bar->value < 0 ? 0 : bar->value > NG_ROOM_BAR_FULL ? NG_ROOM_BAR_FULL : (uint16_t)bar->value;
}

// The inverse. 0 / 0 is no bar of TRNG's (an empty one is SHOWN at least): it is
// what the port wrote until log 1051.
static void NGRestoreRoomBar(NG_ROOM_BAR *bar, uint16_t value, uint16_t flags) {
	if ((!value && !flags) || value > NG_ROOM_BAR_FULL)
		return;
	bar->value = value;
	bar->state = flags & NG_RBS_SAVED;
	bar->blink_timer = 0;
	NGRestoreRoomBarName(bar);
}

// StatusNG's bits that only ever SET something here - a save of the port's own
// keeps the first two in chunks of its own as well, read after this one.
static void NGRestoreStatusNG(uint32_t status_ng) {
	if (status_ng & NG_SNG_DISABLE_WEAPONS)
		NGRestoreLaraWeaponsDisabled(1);
	if (status_ng & NG_SNG_HIDE_HOLSTERS)
		lara.holster = T4PlusGetLaraSlotID();
}

uint32_t NGWriteVariableData(uint32_t position, NGBlockKind kind) {
	uint32_t variable_data_size = 248;
	const bool laras = kind != NG_BLOCK_HUB_LEVEL;   // Lara's four fields
	const bool level = kind != NG_BLOCK_HUB_LARA;    // the other fields

	int32_t start_pos = position;

	NG_WRITE_16(ng_savegame_buffer, position, variable_data_size);
	NG_WRITE_16(ng_savegame_buffer, position, kind == NG_BLOCK_HUB_LARA ? 0x8036 : 0x800F);

	// The two bars (log 1051): value 0..10000, 10000 = full, and the FPD_ flags,
	// which are the port's NG_RBS_. The zeros of before 1051 gave Windows an EMPTY
	// bar that climbed back on screen. The blink timer rides in 0x8434 / 0x8450, and so
	// does 0x80, "the name is on screen" (NGRestoreRoomBarName).
	NG_WRITE_16(ng_savegame_buffer, position, level ? NGRoomBarValueForSave(&ng_cold_bar) : 0);
	NG_WRITE_16(ng_savegame_buffer, position, level ? ng_cold_bar.state & ~NG_RBS_NAMED : 0);
	NG_WRITE_16(ng_savegame_buffer, position, level ? NGRoomBarValueForSave(&ng_damage_bar) : 0);
	NG_WRITE_16(ng_savegame_buffer, position, level ? ng_damage_bar.state & ~NG_RBS_NAMED : 0);
	// KeysToStop. A CutScene= level's own block is in it in a file, as TRNG has it there, and
	// stays behind when Lara leaves the level (log 1244).
	NG_CUTSCENE_LEVEL_SAVE cutscene = {};
	const bool cutscene_level = level && NGCutsceneLevelForSave(&cutscene);
	NG_WRITE_32(ng_savegame_buffer, position, laras ? ng_input_to_disable | (cutscene_level ? (int32_t)cutscene.keys : 0) : 0);

	// TRNG's StatusNG word (0x10269a79), its SNG_ bits that outlive a frame (log
	// 1051): 1 infinite air, 2 flipeffect 107's weapons off, 4 108's hidden
	// holsters, 8 the typed cheat GODS, 0x200 flipeffect 365's super zoom (log
	// 1189). TRNG writes the word whole into a save and masks it to the first four
	// for the Lara block of a hub (EstraiDatiVariabili(true)), so 0x200 goes into
	// a save only; the others are TRNG's own one-frame requests.
	int32_t status_ng = 0;
	if (NGLaraHasInfiniteAir()) {
		status_ng |= NG_SNG_INFINITE_AIR;
	}
	if (NGAreLaraWeaponsDisabled()) {
		status_ng |= NG_SNG_DISABLE_WEAPONS;
	}
	if (lara.holster == T4PlusGetLaraSlotID()) {
		status_ng |= NG_SNG_HIDE_HOLSTERS;
	}
	if (NGTypedCheatGodsMarker()) {
		status_ng |= NG_SNG_IMMORTAL_LARA;
	}
	if (ng_super_binoculars && laras && level) {
		status_ng |= NG_SNG_SUPER_BINOCULARS;
	}
	NG_WRITE_32(ng_savegame_buffer, position, laras ? status_ng : 0);
	// "disable feature flags" - flipeffects 121/122, written whole as TRNG does. A
	// cutscene shot holds the LOOK bit while it runs (log 929); the shot is saved
	// with it (chunks 0x804A / 0x804B, log 930) and its release clears the bit.
	NG_WRITE_16(ng_savegame_buffer, position, laras ? ng_disabled_skills : 0);
	NG_WRITE_32(ng_savegame_buffer, position, laras ? ng_game_counter : 0);
	// The exe's level flags (trng_weather.h, NGRestoreLevelFlags): TRNG's load stores
	// them as they are, so the zero of before 1051 took the level's sky, horizon and
	// lightning away on Windows - for good, the next save there held the zero.
	NG_WRITE_16(ng_savegame_buffer, position, level ? gfLevelFlags : 0);

	int32_t layer1_color = (gfLayer1Col.a << 24) & 0xff000000 | (gfLayer1Col.r << 16) & 0x00ff0000 | (gfLayer1Col.g << 8) & 0x0000ff00 | (gfLayer1Col.b) & 0x000000ff;
	NG_WRITE_32(ng_savegame_buffer, position, level ? layer1_color : 0);

	int32_t layer2_color = (gfLayer2Col.a << 24) & 0xff000000 | (gfLayer2Col.r << 16) & 0x00ff0000 | (gfLayer2Col.g << 8) & 0x0000ff00 | (gfLayer2Col.b) & 0x000000ff;
	NG_WRITE_32(ng_savegame_buffer, position, level ? layer2_color : 0);

	NG_WRITE_8(ng_savegame_buffer, position, level ? gfLayer1Vel : 0);
	NG_WRITE_8(ng_savegame_buffer, position, level ? gfLayer2Vel : 0);

	if (level && S_CDGetChannelIsActive(1) && S_CDGetChannelIsLooping(1)) {
		NG_WRITE_16(ng_savegame_buffer, position, S_CDGetTrackID(1));
	} else {
		NG_WRITE_16(ng_savegame_buffer, position, -1);
	}

	NG_WRITE_16(ng_savegame_buffer, position, level ? NGLevelNGFlagsForSave() : 0);

	if (level && S_CDGetChannelIsActive(1) && !S_CDGetChannelIsLooping(1)) {
		NG_WRITE_16(ng_savegame_buffer, position, S_CDGetTrackID(1));
	} else {
		NG_WRITE_16(ng_savegame_buffer, position, -1);
	}

	uint64_t channel_1_position = S_CDGetChannelPosition(1);

	// An idle channel's position is 0, as TRNG writes it (its save routine zeroes
	// Canale1StartPos / Canale2StartPos before filling them; the Windows re-saves of
	// log 1189 show 0 where the port wrote -1 until log 1190). Neither engine reads a
	// position without a track, so this only makes the bytes the same.
	if (level && S_CDGetChannelIsActive(1)) {
		NG_WRITE_32(ng_savegame_buffer, position, uint32_t((channel_1_position * sizeof(int32_t)) & 0xffffffff));
	} else {
		NG_WRITE_32(ng_savegame_buffer, position, 0);
	}


	if (level && S_CDGetChannelIsActive(0) && S_CDGetChannelIsLooping(0)) {
		NG_WRITE_16(ng_savegame_buffer, position, S_CDGetTrackID(0));
	} else {
		NG_WRITE_16(ng_savegame_buffer, position, -1);
	}

	if (level && S_CDGetChannelIsActive(0) && !S_CDGetChannelIsLooping(0)) {
		NG_WRITE_16(ng_savegame_buffer, position, S_CDGetTrackID(0));
	} else {
		NG_WRITE_16(ng_savegame_buffer, position, -1);
	}

	uint64_t channel_0_position = S_CDGetChannelPosition(0);
	if (level && S_CDGetChannelIsActive(0)) {
		NG_WRITE_32(ng_savegame_buffer, position, uint32_t((channel_0_position * sizeof(int32_t)) & 0xffffffff));
	} else {
		NG_WRITE_32(ng_savegame_buffer, position, 0);
	}

	NG_WRITE_FLOAT(ng_savegame_buffer, position, level ? LevelFogStart : 0.0f);

	NG_WRITE_32(ng_savegame_buffer, position, 0); // Unused
	NG_WRITE_32(ng_savegame_buffer, position, 0); // Unused

	// The pushable Lara has hold of, -1 = none (TRNG's IndicePushSpinto; its pushable
	// routine makes it -1 again whenever she is in none of the three states).
	int16_t pushable = -1;
	if (level && lara_item && lara.GeneralPtr < ITEM_COUNT &&
	        (lara_item->current_anim_state == AS_PUSHBLOCK || lara_item->current_anim_state == AS_PULLBLOCK ||
	         lara_item->current_anim_state == AS_PPREADY)) {
		pushable = (int16_t)lara.GeneralPtr;
	}
	NG_WRITE_16(ng_savegame_buffer, position, level ? pushable : 0);

	int32_t bar_turns = 0, bar_frames = 0;
	NGParallelBarsGetCharge(&bar_turns, &bar_frames);
	NG_WRITE_16(ng_savegame_buffer, position, level ? bar_turns : 0);
	NG_WRITE_32(ng_savegame_buffer, position, level ? bar_frames : 0);


	// The pop-up image that is up (log 1015): TestPopUp, Contatore, IdImageCmd, as
	// RiempiDatiVariabili writes them and the hub's level block copies them. Zero
	// when none is up, as TRNG writes it; the Lara block holds zeros here.
	uint16_t pop_up_counter = 0, pop_up_image_id = 0;
	const bool pop_up = level && NGPopupImageForSave(&pop_up_counter, &pop_up_image_id);
	NG_WRITE_16(ng_savegame_buffer, position, pop_up ? 1 : 0);
	NG_WRITE_16(ng_savegame_buffer, position, pop_up ? pop_up_counter : 0);
	NG_WRITE_16(ng_savegame_buffer, position, pop_up ? pop_up_image_id : 0);

	NG_WRITE_8(ng_savegame_buffer, position, level && IsVolumetric() ? 1 : 0);
	NG_WRITE_8(ng_savegame_buffer, position, level ? 1 : 0); // TODO: Hardware Fog
	NG_WRITE_16(ng_savegame_buffer, position, 0); // Unused

	NG_WRITE_16(ng_savegame_buffer, position, level ? (int16_t)(LevelFogEnd / float(BLOCK_SIZE)) : 0);

	int32_t fog_color = (gfDistanceFog.a << 24) & 0xff000000 | (gfDistanceFog.r << 16) & 0x00ff0000 | (gfDistanceFog.g << 8) & 0x0000ff00 | (gfDistanceFog.b) & 0x000000ff;
	NG_WRITE_32(ng_savegame_buffer, position, level ? fog_color : 0);

	// FogDistanceNow - TRNG reads it and never writes it (NGFogStartBlocksForSave) -
	// and FogBulbMaxDistance, which TRNG writes and never reads (log 1030).
	int32_t fog_bulb_range = get_game_mod_level_environment_info(gfCurrentLevel)->fog_bulb_range;
	NGGetFogBulbRange(&fog_bulb_range);
	NG_WRITE_16(ng_savegame_buffer, position, level ? NGFogStartBlocksForSave() : 0);
	NG_WRITE_16(ng_savegame_buffer, position, level ? (int16_t)fog_bulb_range : 0);

	for (int32_t i = 0; i < 100; i++) {
		NG_WRITE_32(ng_savegame_buffer, position, 0); // TODO: Unused
	}

	int32_t end_pos = position;

	int32_t total_pos = end_pos - start_pos;

	return position;
}

uint32_t NGWriteGlobalVariables(uint32_t position) {
	uint32_t global_variable_size_size = 0;
	global_variable_size_size += sizeof(uint16_t);
	global_variable_size_size += sizeof(uint16_t);

	global_variable_size_size += sizeof(uint32_t);
	global_variable_size_size += sizeof(uint32_t);
	global_variable_size_size += sizeof(uint32_t);
	global_variable_size_size += sizeof(uint32_t);

	global_variable_size_size += sizeof(ng_string1);
	global_variable_size_size += sizeof(ng_string2);
	global_variable_size_size += sizeof(ng_string3);
	global_variable_size_size += sizeof(ng_string4);

	for (int32_t i = 0; i < STORE_VARIABLE_COUNT; i++) {
		global_variable_size_size += sizeof(uint32_t);
	}

	global_variable_size_size += sizeof(ng_last_text_input);
	global_variable_size_size += sizeof(uint32_t);
	global_variable_size_size += sizeof(uint32_t);
	// The Big Text's 400 bytes: TRNG's 320-byte field and the 20 unused
	// dwords after it (VetExtra), which hold a Big Text's characters 320..399
	// (log 1186).
	global_variable_size_size += sizeof(ng_text_big);

	global_variable_size_size /= sizeof(uint16_t);

	NG_WRITE_16(ng_savegame_buffer, position, global_variable_size_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8038);

	NG_WRITE_32(ng_savegame_buffer, position, ng_global_alfa);
	NG_WRITE_32(ng_savegame_buffer, position, ng_global_beta);
	NG_WRITE_32(ng_savegame_buffer, position, ng_global_delta);
	NG_WRITE_32(ng_savegame_buffer, position, ng_global_timer);

	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_string1, sizeof(ng_string1), position);
	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_string2, sizeof(ng_string2), position);
	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_string3, sizeof(ng_string3), position);
	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_string4, sizeof(ng_string4), position);

	for (int32_t i = 0; i < STORE_VARIABLE_COUNT; i++) {
		NG_WRITE_32(ng_savegame_buffer, position, ng_store_variables[i]);
	}

	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_last_text_input, sizeof(ng_last_text_input), position);

	NG_WRITE_32(ng_savegame_buffer, position, ng_last_input_number);
	NG_WRITE_32(ng_savegame_buffer, position, ng_current_value);

	NG_WRITE_FIXED_STRING(ng_savegame_buffer, &ng_text_big, sizeof(ng_text_big), position);

	return position;
}

// Chunk 0x8014, TRNG's tamper copy (log 953). TRNG 1.3.0.7 writes it into every
// savegame file (the writer at 0x100681b9, behind the same "a file, not a level
// store" switch as 0x8011): 70 bytes, count 70 - the classic struct's bytes
// +0x112..+0x155 (file 0x169..0x1AC: weapons, puzzle items, keys, pickups and
// the ammunition after them) each plus its index, the level byte, 0. Its level
// byte is the exe's LevelNow; this one is the struct's own (+0x190), which TRNG's
// check compares it with - the same value unless a script set bit 7 of it, when
// TRNG would refuse its own save. Checked against the Windows saves of Mists of
// Avalon (put in order), Mystery of the Dark Pyramid, The Cursed Conundrum and
// Another Bloody Christmas: all 69 bytes match their structs. Built from
// `savegame` as sgSaveGame left it; S_SaveGame changes nothing of those bytes.
// (NG_TAMPER_COPY_FIRST 0x112, NG_TAMPER_COPY_BYTES 0x44, NG_TAMPER_LEVEL_BYTE 0x190: trng_savegame.h)

static uint32_t NGWriteTamperCopy(uint32_t position) {
	const uint8_t* s = (const uint8_t*)&savegame;
	NG_WRITE_16(ng_savegame_buffer, position, 3 + 70 / 2);   // 38 words
	NG_WRITE_16(ng_savegame_buffer, position, 0x8014);
	NG_WRITE_16(ng_savegame_buffer, position, 70);
	for (int32_t i = 0; i < NG_TAMPER_COPY_BYTES; i++) {
		NG_WRITE_8(ng_savegame_buffer, position, (uint8_t)(s[NG_TAMPER_COPY_FIRST + i] + i));
	}
	NG_WRITE_8(ng_savegame_buffer, position, s[NG_TAMPER_LEVEL_BYTE]);
	NG_WRITE_8(ng_savegame_buffer, position, 0);
	return position;
}

// Chunk 0x801A, global-trigger enabled/halted state.
//
// TRNG stores this PER RECORD, in the order the level's GlobalTriggers were
// parsed: its count equals the level's GlobalTrigger record count (259 for
// Movement At The Monastery, matching that level's 259 records). We hold the
// state INDEXED BY TRIGGER ID instead, in an array of MAX_NG_GLOBAL_TRIGGER_ID,
// because ids are sparse - this level uses ids up to 1201 and its meditation
// mats live at 700-713, and Kitten Adventure uses id 3000. The ceiling is now
// the whole u16 range, so no legal id can be dropped again.
//
// Writing the whole 2000-entry array announced a count of 2000 to any reader
// expecting a record count, and cost ~3.5 KB per save. Write it TRNG's way
// instead: one entry per record, in parse order. That is lossless, because a
// trigger id can only carry state if a record defines it.
//
// NOTE the id/index distinction: `i` indexes the record table, `record_id` is
// the trigger id that indexes our state array. Conflating them would silently
// drop every trigger whose id exceeds the record count - the exact regression
// this comment exists to prevent.
uint32_t NGWriteGlobalTriggerState(uint32_t position) {
	NG_LEVEL_RECORD_DATA* records = ng_levels[gfCurrentLevel].records;
	int32_t count = records ? (int32_t)records->global_trigger_count : 0;

	if (count < 0) {
		count = 0;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count));
	NG_WRITE_16(ng_savegame_buffer, position, 0x801A);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);

	for (int32_t i = 0; i < count; i++) {
		int32_t record_id = records->global_trigger_table[i].record_id;
		uint16_t flags = 0;

		if (record_id >= 0 && record_id < MAX_NG_GLOBAL_TRIGGER_ID) {
			if (ng_global_trigger_states[record_id].is_disabled) {
				flags |= FGT_DISABLED;
			}
			if (ng_global_trigger_states[record_id].is_halted) {
				flags |= FGT_PAUSE_ONE_SHOT;
			}
		}

		NG_WRITE_16(ng_savegame_buffer, position, flags);
	}

	return position;
}

uint32_t NGWriteRoomFlags(uint32_t position) {
	uint32_t room_flags_size = 0;
	room_flags_size += sizeof(uint16_t);
	room_flags_size += sizeof(uint16_t);

	room_flags_size += sizeof(uint16_t);
	for (int32_t i = 0; i < ng_total_flip_rooms; i++) {
		room_flags_size += sizeof(uint16_t);
	}

	room_flags_size /= sizeof(uint16_t);;

	NG_WRITE_16(ng_savegame_buffer, position, room_flags_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x801C);

	NG_WRITE_16(ng_savegame_buffer, position, ng_total_flip_rooms);
	for (int32_t i = 0; i < ng_total_flip_rooms; i++) {
		int32_t room_index = NGFindIndexForRoom(i);
		if (room_index != -1 && room_index < number_rooms) {
			int16_t flags = room[room_index].flags & 0x1C35;
			NG_WRITE_16(ng_savegame_buffer, position, flags);
		} else {
			NG_WRITE_16(ng_savegame_buffer, position, 0xFFFF);
		}
	}

	return position;
}

// Chunk 0x801D, as TRNG writes it right behind 0x801C (0x10067328: element
// size 1, count = the level's rooms): the count, then one intensity byte a
// room. Checked against the save written by the Windows original
// (Mists of Avalon, a new game: 82 rooms, 44 words).
uint32_t NGWriteWeatherIntensity(uint32_t position) {
	const int32_t count = number_rooms < NG_ROOM_WATER_INTENSITY_SIZE ? number_rooms : NG_ROOM_WATER_INTENSITY_SIZE;
	const uint32_t bytes = sizeof(uint16_t) * 3 + (uint32_t)count;

	NG_WRITE_16(ng_savegame_buffer, position, (bytes + 1) / sizeof(uint16_t));
	NG_WRITE_16(ng_savegame_buffer, position, 0x801D);
	NG_WRITE_16(ng_savegame_buffer, position, count);
	for (int32_t i = 0; i < count; i++) {
		NG_WRITE_8(ng_savegame_buffer, position, ng_room_water_intensity[i]);
	}
	if (bytes & 1) {
		// TRNG's writer (0x10065e9e) rounds the byte count up and copies one byte
		// more from its source for an odd count; its reader never looks at it.
		NG_WRITE_8(ng_savegame_buffer, position, 0);
	}

	return position;
}

uint32_t NGWriteOCBItems(uint32_t position) {
	uint32_t ocb_item_size = 0;
	ocb_item_size += sizeof(uint16_t);
	ocb_item_size += sizeof(uint16_t);

	ocb_item_size += sizeof(uint16_t);
	for (int32_t i = 0; i < level_items; i++) {
		ocb_item_size += sizeof(uint16_t);
	}

	ocb_item_size /= 2;

	NG_WRITE_16(ng_savegame_buffer, position, ocb_item_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x804D);

	NG_WRITE_16(ng_savegame_buffer, position, level_items);
	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO* item = T4PlusGetItemInfoForID(i);
		if (item) {
			NG_WRITE_16(ng_savegame_buffer, position, item->trigger_flags);
		} else {
			NG_WRITE_16(ng_savegame_buffer, position, 0);
		}
	}

	return position;
}

uint32_t NGWriteLocalVariables(uint32_t position) {
	uint32_t local_variables_size = 0;
	local_variables_size += sizeof(uint16_t);
	local_variables_size += sizeof(uint16_t);

	local_variables_size += sizeof(uint32_t);
	local_variables_size += sizeof(uint32_t);
	local_variables_size += sizeof(uint32_t);
	local_variables_size += sizeof(uint32_t);

	local_variables_size /= 2;

	NG_WRITE_16(ng_savegame_buffer, position, local_variables_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8039);

	NG_WRITE_32(ng_savegame_buffer, position, ng_local_alfa);
	NG_WRITE_32(ng_savegame_buffer, position, ng_local_beta);
	NG_WRITE_32(ng_savegame_buffer, position, ng_local_delta);
	NG_WRITE_32(ng_savegame_buffer, position, ng_local_timer);

	return position;
}

uint32_t NGWriteFrozenItems(uint32_t position) {
	uint32_t frozen_items_size = 0;
	uint16_t frozen_item_count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (NGIsItemFrozen(i) && sgSavedItemNumber(i) >= 0) {
			frozen_item_count++;
		}
	}

	frozen_items_size += sizeof(uint16_t);
	frozen_items_size += sizeof(uint16_t);
	frozen_items_size += sizeof(uint16_t);

	for (int32_t i = 0; i < frozen_item_count; i++) {
		frozen_items_size += sizeof(uint16_t);
		frozen_items_size += sizeof(uint16_t);
	}

	frozen_items_size /= 2;

	NG_WRITE_16(ng_savegame_buffer, position, frozen_items_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x803A);
	NG_WRITE_16(ng_savegame_buffer, position, frozen_item_count);

	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (NGIsItemFrozen(i) && sgSavedItemNumber(i) >= 0) {
			NG_WRITE_16(ng_savegame_buffer, position, sgSavedItemNumber(i));
			NG_WRITE_16(ng_savegame_buffer, position, NGGetItemFrozenTimer(i));
		}
	}

	return position;
}

// TRNG chunk 0x803C (NO_COLL_ITEMS): items with collision disabled via NG
// action 61 (DISABLE_ITEM_COLLISION). The restore side (case 0x803C above)
// has existed since this file was first written; this write side did not -
// the effect (NGDisableItemCollision) is pure runtime state
// (ng_items_extradata[].collison_disabled), so a save taken any time after
// it fires forgets it, and on reload the item's default (usually solid)
// collision comes back while whatever one-shot trigger disabled it
// correctly remembers already having fired and never runs again. Found via
// Kitten3's room-31 note: TriggerGroup 229/action 61 disables item 64's
// collision so Lara can reach it, fired once (unconditionally, at level
// start) by Organizer 10 - which self-disables after running and DOES
// persist that via chunk 0x844D, so on any subsequent save/load the post
// silently reverts to solid forever. Same shape as the standing project
// lesson: ask "is this state saved?" for anything with a duration or toggle.
uint32_t NGWriteNoCollItems(uint32_t position) {
	uint32_t no_coll_items_size = 0;
	uint16_t no_coll_item_count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (NGIsItemCollisionDisabled(i) && sgSavedItemNumber(i) >= 0) {
			no_coll_item_count++;
		}
	}

	no_coll_items_size += sizeof(uint16_t);
	no_coll_items_size += sizeof(uint16_t);
	no_coll_items_size += sizeof(uint16_t);

	for (int32_t i = 0; i < no_coll_item_count; i++) {
		no_coll_items_size += sizeof(uint16_t);
	}

	no_coll_items_size /= 2;

	NG_WRITE_16(ng_savegame_buffer, position, no_coll_items_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x803C);
	NG_WRITE_16(ng_savegame_buffer, position, no_coll_item_count);

	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (NGIsItemCollisionDisabled(i) && sgSavedItemNumber(i) >= 0) {
			NG_WRITE_16(ng_savegame_buffer, position, sgSavedItemNumber(i));
		}
	}

	return position;
}

// TRNG chunk 0x8022, the statics a save carries. TRNG's TrovaStaticsAlterati
// (Tomb_NextGeneration.cpp 30793) walks every room as it stands and lists each
// static whose OCB has OCBS_SALVARE (2) set - every TRNG trigger that touches a
// static sets it (move, rotate, colour, 160-165, 180-190, scale, the mine) - or
// OCBS_ATTIVO (1) clear (shattered). Since log 1129 the port lists by the same
// rule, so its list is TRNG's to the byte. Until then it listed every static
// that differed from a level-start snapshot - the same set, except that with a
// flipmap on it also listed the flipped rooms' statics (FlipMap swaps the room
// structs, so slot r held another room's meshes) and that a trigger the port
// ran without the bit (160-165, 172, 191) was found only by the snapshot.
//
// The snapshot stays as a SAFETY NET: a static that changed and carries neither
// mark (a site of the port's that misses the bit, a static restored from a save
// of ours written before 1129) is written all the same, given the bit TRNG would
// have set, and named once in the log. The snapshot is keyed by each room's MESH
// ARRAY, which travels with the struct when FlipMap swaps two rooms, so a flipped
// room is compared with its own level-start state. Allocated with game_malloc,
// so it is torn down with the level.
struct NG_MESH_SNAPSHOT {
	int32_t x;
	int32_t y;
	int32_t z;
	int16_t y_rot;
	int16_t shade;
	int16_t Flags;
};
static NG_MESH_SNAPSHOT *ng_mesh_snapshot = NULL;
static int32_t *ng_mesh_snapshot_room_offset = NULL;
static MESH_INFO **ng_mesh_snapshot_room_meshes = NULL;
static int32_t ng_mesh_snapshot_room_count = 0;
static bool ng_mesh_snapshot_gap_logged = false;

void NGSnapshotRoomMeshes() {
	ng_mesh_snapshot = NULL;
	ng_mesh_snapshot_room_offset = NULL;
	ng_mesh_snapshot_room_meshes = NULL;
	ng_mesh_snapshot_room_count = number_rooms;
	ng_mesh_snapshot_gap_logged = false;

	if (number_rooms <= 0)
		return;

	ng_mesh_snapshot_room_offset = (int32_t*)game_malloc(number_rooms * sizeof(int32_t));
	ng_mesh_snapshot_room_meshes = (MESH_INFO**)game_malloc(number_rooms * sizeof(MESH_INFO*));
	int32_t total_meshes = 0;
	for (int32_t r = 0; r < number_rooms; r++) {
		ng_mesh_snapshot_room_offset[r] = total_meshes;
		ng_mesh_snapshot_room_meshes[r] = room[r].num_meshes > 0 ? room[r].mesh : NULL;
		total_meshes += room[r].num_meshes;
	}

	if (!total_meshes)
		return;

	ng_mesh_snapshot = (NG_MESH_SNAPSHOT*)game_malloc(total_meshes * sizeof(NG_MESH_SNAPSHOT));
	for (int32_t r = 0; r < number_rooms; r++) {
		for (int32_t m = 0; m < room[r].num_meshes; m++) {
			NG_MESH_SNAPSHOT *snapshot = &ng_mesh_snapshot[ng_mesh_snapshot_room_offset[r] + m];
			MESH_INFO *mesh = &room[r].mesh[m];
			snapshot->x = mesh->x;
			snapshot->y = mesh->y;
			snapshot->z = mesh->z;
			snapshot->y_rot = mesh->y_rot;
			snapshot->shade = mesh->shade;
			snapshot->Flags = mesh->Flags;
		}
	}
}

// The level-start record of the mesh array slot r holds now: its own, or - with
// the room flipped - its partner's. -1 when the array is not one the snapshot saw.
static int32_t NGSnapshotRoomOf(int32_t r) {
	MESH_INFO *meshes = room[r].mesh;
	if (!meshes || room[r].num_meshes <= 0)
		return -1;
	if (ng_mesh_snapshot_room_meshes[r] == meshes)
		return r;
	for (int32_t s = 0; s < ng_mesh_snapshot_room_count; s++) {
		if (ng_mesh_snapshot_room_meshes[s] == meshes)
			return s;
	}
	return -1;
}

static bool NGMeshChangedFromSnapshot(int32_t snapshot_room, int32_t m) {
	if (snapshot_room < 0)
		return false;
	NG_MESH_SNAPSHOT *snapshot = &ng_mesh_snapshot[ng_mesh_snapshot_room_offset[snapshot_room] + m];
	MESH_INFO *mesh = &ng_mesh_snapshot_room_meshes[snapshot_room][m];
	return snapshot->x != mesh->x || snapshot->y != mesh->y || snapshot->z != mesh->z ||
	       snapshot->y_rot != mesh->y_rot || snapshot->shade != mesh->shade ||
	       snapshot->Flags != mesh->Flags;
}

// TRNG's rule: OCBS_SALVARE set or OCBS_ATTIVO clear.
static bool NGStaticSaveListed(const MESH_INFO *mesh) {
	return (mesh->Flags & 0x0002) || !(mesh->Flags & 0x0001);
}

uint32_t NGWriteChangedStatics(uint32_t position) {
	if (number_rooms <= 0)
		return position;
	const bool have_snapshot = ng_mesh_snapshot && ng_mesh_snapshot_room_count == number_rooms;

	uint16_t listed_count = 0;
	for (int32_t r = 0; r < number_rooms; r++) {
		const int32_t snapshot_room = have_snapshot ? NGSnapshotRoomOf(r) : -1;
		for (int32_t m = 0; m < room[r].num_meshes; m++) {
			MESH_INFO *mesh = &room[r].mesh[m];
			if (NGStaticSaveListed(mesh))
				listed_count++;
			else if (NGMeshChangedFromSnapshot(snapshot_room, m)) {
				if (T4P_GETENV("T4P_DEBUG_STATICS_SAVE")) {
					const NG_MESH_SNAPSHOT *was = &ng_mesh_snapshot[ng_mesh_snapshot_room_offset[snapshot_room] + m];
					fprintf(stderr, "STATICS_SAVE: slot room %d (level-start room %d, flipped_room %d, flip %d) mesh %d: "
					        "now (%d,%d,%d) rot %d shade %#x OCB %#x static %d; at level start (%d,%d,%d) rot %d shade %#x OCB %#x\n",
					        r, snapshot_room, (int32_t)room[r].flipped_room, (int32_t)room[r].FlipNumber, m,
					        mesh->x, mesh->y, mesh->z, mesh->y_rot, (uint16_t)mesh->shade, (uint16_t)mesh->Flags,
					        (int32_t)mesh->static_number, was->x, was->y, was->z, was->y_rot, (uint16_t)was->shade,
					        (uint16_t)was->Flags);
				}
				// The safety net: give it the bit TRNG's trigger would have set.
				if (!ng_mesh_snapshot_gap_logged) {
					ng_mesh_snapshot_gap_logged = true;
					NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8022: static %d of room %d changed since the level began "
					      "but carries no OCBS_SALVARE (OCB %#06x) - given the bit and saved; something changed it "
					      "without TRNG's mark (once per level)", m, r, (uint16_t)mesh->Flags);
				}
				mesh->Flags |= 0x0002;
				listed_count++;
			}
		}
	}

	if (!listed_count)
		return position;

	// size + ident + count, then 11 words per entry.
	uint32_t statics_size = 3 + listed_count * 11;

	NG_WRITE_16(ng_savegame_buffer, position, statics_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8022);
	NG_WRITE_16(ng_savegame_buffer, position, listed_count);

	for (int32_t r = 0; r < number_rooms; r++) {
		for (int32_t m = 0; m < room[r].num_meshes; m++) {
			MESH_INFO *mesh = &room[r].mesh[m];
			if (!NGStaticSaveListed(mesh))
				continue;
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)r);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)m);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)mesh->Flags);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)mesh->x);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)mesh->y);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)mesh->z);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)mesh->y_rot);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)mesh->shade);
		}
	}

	return position;
}

// T4Plus custom chunk 0x8433: FE 333/334 flipmap alternation state (unknown
// chunks are skipped by size on read, so this stays compatible).
uint32_t NGWriteFlipmapAlternation(uint32_t position) {
	uint16_t active_count = 0;
	for (int32_t i = 0; i < MAX_FLIPMAPS; i++) {
		if (ng_flipmap_alternation[i].active)
			active_count++;
	}

	if (!active_count)
		return position;

	// size + ident + count, then 3 words per entry.
	uint32_t chunk_size = 3 + active_count * 3;

	NG_WRITE_16(ng_savegame_buffer, position, chunk_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8433);
	NG_WRITE_16(ng_savegame_buffer, position, active_count);

	for (int32_t i = 0; i < MAX_FLIPMAPS; i++) {
		if (!ng_flipmap_alternation[i].active)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_flipmap_alternation[i].interval);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_flipmap_alternation[i].counter);
	}

	return position;
}

// T4Plus custom chunks 0x8434 (damage-room bar, Damage= command) and 0x8450
// (cold-water bar): the state of one NG_ROOM_BAR. Nothing is written for a bar
// at rest.
//
// TWO FORMS, told apart by the chunk's size. 5 words is what the port wrote
// until log 912: a "visible" word and the bar as FRAMES LEFT of seconds * 30.
// 6 words is the record as TRNG keeps it: the state word (NG_RBS_*), the value
// 0..10000 and the blink timer. NGReadRoomBarState reads both.
//
// From log 912 to 1097 the size word said 7 for those 6 words. This port reads
// by content and never noticed; a reader that steps by the size - TRNG's, and
// NGBlockHasChunk - lost its way after it: on Windows every chunk behind a
// running bar was gone (log 1098). NGChunkWords() steps such a chunk right.
static uint32_t NGWriteRoomBarState(uint32_t position, uint16_t ident, const NG_ROOM_BAR *bar) {
	if (!bar->state && bar->value >= NG_ROOM_BAR_FULL)
		return position;

	// size + ident + state + value (2 words) + blink timer.
	NG_WRITE_16(ng_savegame_buffer, position, 6);
	NG_WRITE_16(ng_savegame_buffer, position, ident);
	NG_WRITE_16(ng_savegame_buffer, position, bar->state);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)bar->value);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)bar->blink_timer);

	return position;
}

uint32_t NGWriteDamageBarState(uint32_t position) {
	return NGWriteRoomBarState(position, 0x8434, &ng_damage_bar);
}

uint32_t NGWriteColdBarState(uint32_t position) {
	return NGWriteRoomBarState(position, 0x8450, &ng_cold_bar);
}

// The reader of the two chunks above; block_words is the chunk's own size.
static void NGReadRoomBarState(NG_ROOM_BAR *bar, const NG_DAMAGE_SETUP *setup, uint32_t block_words, uint16_t first_word, int32_t value) {
	if (block_words >= 6) {
		if (value >= 0 && value <= NG_ROOM_BAR_FULL) {
			bar->state = first_word & NG_RBS_SAVED;
			bar->value = value;
			NGRestoreRoomBarName(bar);
		}
		return;
	}

#if T4P_LEGACY_SAVES
	// The form before log 912: frames left of seconds * 30.
	int32_t frames = (int32_t)setup->seconds_for_death * 30;
	if (frames <= 0)
		frames = 1;
	if (value < 0 || value > frames)
		return;

	bar->value = (int32_t)((int64_t)value * NG_ROOM_BAR_FULL / frames);
	bar->state = first_word ? NG_RBS_SHOWN : 0;
	if (first_word && value == 0)
		bar->state |= NG_RBS_EMPTY;
	// As the newer form's branch above: a bar on screen had its name there (log 1233). Left out here
	// until log 1292, the name came with Lara's next frame in the room - and a save converted before that
	// frame (CONVERT=) held the bar without the bit, which a second conversion then set.
	NGRestoreRoomBarName(bar);
#else
	(void)setup;
	T4POldSaveForm("a damage or cold bar counted in frames (before log 912)");
#endif
}

// T4Plus custom chunk 0x8435: AkyVMix02 plugin variable bank (flip 587 /
// condition 114 state - e.g. the four-hole spike puzzle's switch counter).
// A hub's level block (for_hub) carries the variables of the LEVEL only: the
// game's ones must not go back to an old value when the level is re-entered.
uint32_t NGWriteAkyVMix02Variables(uint32_t position, bool for_hub) {
	if (NGAky02PluginDataWritable())   // in TRNG's 0x8046 since log 1104
		return position;
	int32_t bank_size = NGAkyVMix02GetVariableBankSize();
	uint16_t nonzero_count = 0;
	for (int32_t i = 0; i < bank_size; i++) {
		if (NGAkyVMix02GetVariable(i) != 0 && !(for_hub && NGAkyVMix02VariableIsGlobal(i)))
			nonzero_count++;
	}

	if (!nonzero_count)
		return position;

	// size + ident + count, then index word + value dword per entry.
	uint32_t chunk_size = 3 + nonzero_count * 3;

	NG_WRITE_16(ng_savegame_buffer, position, chunk_size);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8435);
	NG_WRITE_16(ng_savegame_buffer, position, nonzero_count);

	for (int32_t i = 0; i < bank_size; i++) {
		int32_t value = NGAkyVMix02GetVariable(i);
		if (!value || (for_hub && NGAkyVMix02VariableIsGlobal(i)))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)value);
	}

	return position;
}

// T4Plus custom chunk 0x8438: which AkyVMix02 text panel (flipeffect 591) is
// showing in each of the plugin's 5 slots. Only the record ids need saving -
// the record contents come from the script - but they do need saving, or
// reloading mid-challenge loses the on-screen counter the player is racing.
uint32_t NGWriteAkyVMix02Panels(uint32_t position) {
	if (NGAky02PluginDataWritable())   // in TRNG's 0x8046 since log 1104
		return position;
	uint16_t used = 0;
	for (int32_t i = 0; i < AKYVMIX02_PANEL_SLOTS; i++) {
		if (NGAkyVMix02GetPanelSlotRecord(i))
			used++;
	}

	if (!used)
		return position;

	// size + ident + count, then slot word + record word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8438);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < AKYVMIX02_PANEL_SLOTS; i++) {
		uint16_t record_id = NGAkyVMix02GetPanelSlotRecord(i);
		if (!record_id)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, record_id);
	}

	return position;
}

// T4Plus custom chunk 0x843D: flipeffect-172 static rotations. A static left
// turning by a trigger the player has already passed must still be turning after
// a reload, and one part-way through a finite rotation must resume rather than
// restart. The static's own angle is already covered by the STATICS chunk.
uint32_t NGWriteStaticRotations(uint32_t position) {
	uint16_t used = (uint16_t)NGGetActiveStaticRotationCount();
	if (!used)
		return position;

	// size + ident + count, then record word + remaining long per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 3));
	NG_WRITE_16(ng_savegame_buffer, position, 0x843D);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t record = 0;
		int32_t remaining = 0;
		if (!NGGetActiveStaticRotation(i, &record, &remaining))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(remaining & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((remaining >> 16) & 0xffff));
	}

	return position;
}

// T4Plus custom chunk 0x8448: flipeffect-173 MOVEABLE rotations, the sibling of
// 0x843D above. The item's own angle rides along in items[], but the fact that
// it is still turning does not - and every level that uses 173 asks for an
// ENDLESS rotation, so without this a spinning object simply stopped on reload.
uint32_t NGWriteItemRotations(uint32_t position) {
	uint16_t used = (uint16_t)NGGetActiveItemRotationCount();
	if (!used)
		return position;

	// size + ident + count, then record word + two remaining longs per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 5));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8448);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t record = 0;
		int32_t remaining_h = 0, remaining_v = 0;
		if (!NGGetActiveItemRotation(i, &record, &remaining_h, &remaining_v))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(remaining_h & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((remaining_h >> 16) & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(remaining_v & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((remaining_v >> 16) & 0xffff));
	}

	return position;
}

// T4Plus custom chunk 0x8444: flipeffect-191 ANIMATED static colours. Only the
// pulse/shade types are here - a one-shot COLTYPE_SET_COLOR writes the static's
// own shade word, which the STATICS chunk already saves, so it needs nothing.
// The phase is saved so a reload resumes mid-cycle instead of snapping.
uint32_t NGWriteStaticColors(uint32_t position) {
	uint16_t used = (uint16_t)NGGetActiveStaticColorCount();
	if (!used)
		return position;

	// size + ident + count, then record word + phase word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8444);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t record = 0;
		int32_t phase = 0;
		if (!NGGetActiveStaticColor(i, &record, &phase))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(phase & 0xffff));
	}

	return position;
}

// T4Plus custom chunk 0x843F: sky layers, lightning and the rain/snow state
// (flipeffects 150 / 151 / 156 / 157). None of these were saved by anything -
// gfLevelFlags is reloaded from the gameflow and the weather types from the
// manifest, so a storm switched off by a trigger came straight back on reload.
uint32_t NGWriteWeatherState(uint32_t position) {
	uint16_t sky_flags = 0;
	uint16_t rain = 0;
	uint16_t snow = 0;
	NGGetWeatherState(&sky_flags, &rain, &snow);

	// size + ident + three state words; two more when a fading layer took the
	// lightning colour along (log 1267): red | green << 8, blue.
	uint8_t r = 0, g = 0, b = 0;
	const bool lightning = NGGetLightningColourMoved(&r, &g, &b);
	NG_WRITE_16(ng_savegame_buffer, position, lightning ? 7 : 5);
	NG_WRITE_16(ng_savegame_buffer, position, 0x843F);
	NG_WRITE_16(ng_savegame_buffer, position, sky_flags);
	NG_WRITE_16(ng_savegame_buffer, position, rain);
	NG_WRITE_16(ng_savegame_buffer, position, snow);
	if (lightning) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(r | (g << 8)));
		NG_WRITE_16(ng_savegame_buffer, position, b);
	}

	return position;
}

// TRNG's own chunk 0x8011: the 22-byte print-string style block (1.3.0.7
// 0x1037b64e, writer 0x1006823a; Requiem 0x104a6760). Current values first -
// +0 u32 colour (flip 66's <&>, a CL_), +4 u16 position (flip 66's (E), an
// FT_), +6 u16 format, +8 u8 blink, +9 u8 size - then the defaults the level
// start sets them to (0x10044dc3): +0xa/+0xb size bytes 0, +0xc u32 colour 2
// (CL_WHITE), +0x10 u16 position 1 (FT_BOTTOM_CENTER), +0x12 u8 blink 0x10,
// +0x13 u16 format 0x8000, +0x15 pad. The port models only flip 66's colour
// and position (ng_persistent_print_style); without this chunk a reload put
// action 52's countdown back at the default position (log 664).
#define NG_PRINT_DEFAULT_COLOR CL_WHITE
#define NG_PRINT_DEFAULT_POSITION FT_BOTTOM_CENTER
#define NG_PRINT_DEFAULT_FORMAT 0x8000
#define NG_PRINT_DEFAULT_BLINK 0x10

uint32_t NGWritePrintStringStyle(uint32_t position) {
	const NG_PRINT_STYLE &style = ng_persistent_print_style;
	// An UNSET value is the block as the level start leaves it - the level's
	// TextFormat= when it has one (log 954: Mystery of the Dark Pyramid's Windows
	// save holds colour 6 and format 0 here; the port wrote 2 and 0x8000 for
	// every game).
	uint16_t start_color, start_position, start_format;
	NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
	const uint16_t color = style.color_cl != NG_PRINT_STYLE_UNSET ? style.color_cl : start_color;
	const uint16_t pos = style.alignment_ft != NG_PRINT_STYLE_UNSET ? style.alignment_ft : start_position;

	// size + ident + 22 bytes.
	NG_WRITE_16(ng_savegame_buffer, position, 13);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8011);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)color);
	NG_WRITE_16(ng_savegame_buffer, position, pos);
	NG_WRITE_16(ng_savegame_buffer, position, start_format);
	NG_WRITE_8(ng_savegame_buffer, position, NG_PRINT_DEFAULT_BLINK);
	// +9: the current print size - flipeffect 81's byte, or the level's
	// TextFormat= size bits while none has been set (log 763).
	NG_WRITE_8(ng_savegame_buffer, position, NGCurrentPrintSizeByte());
	NG_WRITE_8(ng_savegame_buffer, position, 0);
	NG_WRITE_8(ng_savegame_buffer, position, 0);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)NG_PRINT_DEFAULT_COLOR);
	NG_WRITE_16(ng_savegame_buffer, position, NG_PRINT_DEFAULT_POSITION);
	NG_WRITE_8(ng_savegame_buffer, position, NG_PRINT_DEFAULT_BLINK);
	NG_WRITE_16(ng_savegame_buffer, position, NG_PRINT_DEFAULT_FORMAT);
	NG_WRITE_8(ng_savegame_buffer, position, 0);

	return position;
}

// T4Plus custom chunk 0x844B: the print block's blink bit and speed (flipeffect
// 75; log 1221 - until then a master switch and an interval of the port's own,
// the same two words). TRNG keeps both in chunk 0x8011 (+6 & 0x2000, +8), but
// the port writes the level start's values there (NGWritePrintStringStyle), so
// this chunk, which the reader meets after 0x8011, carries them whenever they
// differ from what 0x8011 says.
uint32_t NGWriteTextBlink(uint32_t position) {
	const bool on = NGPrintBlinkOn();
	const uint8_t speed = NGPrintBlinkSpeed();
	uint16_t start_color, start_position, start_format;
	NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
	if (on == ((start_format & FT_BLINK_CHARS) != 0) && speed == NG_PRINT_DEFAULT_BLINK) {
		return position;   // chunk 0x8011 says it
	}

	// size + ident + bit + speed.
	NG_WRITE_16(ng_savegame_buffer, position, 4);
	NG_WRITE_16(ng_savegame_buffer, position, 0x844B);
	NG_WRITE_16(ng_savegame_buffer, position, on ? 1 : 0);
	NG_WRITE_16(ng_savegame_buffer, position, speed);

	return position;
}

// T4Plus custom chunk 0x844A: flipeffect-344 horizon mesh swaps. meshes[] is
// rebuilt from the level file on load, so a sky changed by a trigger reverted.
// The effect toggles, so only the SET of swapped list indices needs saving.
uint32_t NGWriteHorizonMeshSwaps(uint32_t position) {
	uint16_t used = (uint16_t)NGGetSwappedHorizonMeshCount();
	if (!used) {
		return position;
	}

	// size + ident + count, then one word per swapped list index.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used));
	NG_WRITE_16(ng_savegame_buffer, position, 0x844A);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, NGGetSwappedHorizonMesh(i));
	}

	return position;
}

// T4Plus custom chunk 0x844E: flipeffect-340/341 slot mesh swaps - the
// slot-level cousin of 0x844A, same reasoning: meshes[] is rebuilt from the
// level file on load, so a swapped object's appearance reverted. Each entry is
// the resolved slot PAIR; re-applying the swap on load restores both objects
// and repopulates the set.
uint32_t NGWriteSlotMeshSwaps(uint32_t position) {
	uint16_t used = (uint16_t)NGGetSwappedSlotPairCount();
	if (!used) {
		return position;
	}

	// size + ident + count, then two words per swapped pair.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x844E);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t slot_a = 0, slot_b = 0;
		NGGetSwappedSlotPair(i, &slot_a, &slot_b);
		NG_WRITE_16(ng_savegame_buffer, position, slot_a);
		NG_WRITE_16(ng_savegame_buffer, position, slot_b);
	}

	return position;
}

// T4Plus custom chunk 0x846E (log 891): the slots flipeffect 106 wrote Lara's
// mesh pointers into, by their END STATE - meshes[] is rebuilt from the level
// file on load, and the backup is what a later 99 / 105 puts on her. Per slot:
// the slot, its mesh count, then per mesh the level's own mesh entry (an index
// into mesh_vtxbuf, the same after the level loads again; 0xffff = not found,
// left as loaded). Behind the slots, since log 1234, the same again for the
// ALTERNATE of every mesh, slot by slot and without the two words in front: action
// 92 exchanges the two. Older builds step over that part; a save without it keeps
// the alternates the replay of 0x8045 gives. Written after 0x844A / 0x844E, whose
// re-applied exchanges it overrides for these slots, and before 0x8440, whose refresh
// copies the skin slot onto Lara. TRNG keeps 106 in chunk 0x8019 as a record to
// replay, which the port writes beside this one (log 1053) - the Windows engine skips
// this chunk.
//
// Since log 1247 every slot the mesh triggers 99 / 105 / 106 and 413 - 421 write is in it,
// LARA's own included, and a third part stands behind the alternates: count, then six words
// a mesh - joints and hair put on took over the header of the ones the level load stitched
// (NGTransferMeshHeader): level mesh entry, x, y, z, vertex count, stitched.
uint32_t NGWriteSkinBackupSlots(uint32_t position) {
	int32_t count = NGGetSkinBackupSlotCount();
	if (!count)
		return position;

	const int32_t headers = NGGetGivenMeshHeaderCount();
	uint32_t words = 3 + 1 + 6 * headers;
	for (int32_t i = 0; i < count; i++)
		words += 2 + 2 * objects[NGGetSkinBackupSlot(i)].nmeshes;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)words);
	NG_WRITE_16(ng_savegame_buffer, position, 0x846E);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {
		const int32_t slot = NGGetSkinBackupSlot(i);
		const int32_t n = objects[slot].nmeshes;
		NGDebugPrintSlotMeshes("in a save", slot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)slot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)n);
		for (int32_t m = 0; m < n; m++) {   // NG_WRITE_16 is more than one statement - keep the braces
			const int32_t entry = NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + m * 2]);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(entry < 0 || entry > 0xfffe ? 0xffff : entry));
		}
	}
	for (int32_t i = 0; i < count; i++) {
		const int32_t slot = NGGetSkinBackupSlot(i);
		for (int32_t m = 0; m < (int32_t)objects[slot].nmeshes; m++) {
			const int32_t entry = NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + m * 2 + 1]);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(entry < 0 || entry > 0xfffe ? 0xffff : entry));
		}
	}
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)headers);
	for (int32_t i = 0; i < headers; i++) {
		uint16_t header[6];
		NGGetGivenMeshHeader(i, header);
		for (int32_t k = 0; k < 6; k++) {
			NG_WRITE_16(ng_savegame_buffer, position, header[k]);
		}
	}
	return position;
}

// T4Plus custom chunk 0x846F (log 894): Plugin_Cranes' falling items - the
// plugin's own progressive action AXN_FALLING_DOWN_ITEM, an object a driven
// crane let go of in mid-air. The plugin keeps them in its LOCAL save data,
// TRNG's chunk 0x8046, where the port writes them since log 1110 for the two
// builds it knows (trng_cranes.cpp); this chunk is written only for another
// build, and read for older saves. A savegame and a hub block. Count, then per
// item 11 words: item, speed / acceleration / top speed (two words each, low
// first), sound (-1 none), the item to ignore (the crane), FDI_ flags, the OCB
// the item gets back when it lands.
uint32_t NGWriteCraneFallingItems(uint32_t position) {
	if (NGCranesPluginDataWritable())
		return position;   // in TRNG's 0x8046 since log 1110, where the plugin saves them
	const int32_t count = NGCranesFallingItemCount();
	if (count <= 0)
		return position;
	uint16_t words[100 * 11];
	const int32_t n = NGCranesWriteFallingItems(words, 100 * 11);
	const int32_t records = n / 11;
	if (records <= 0)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + records * 11));
	NG_WRITE_16(ng_savegame_buffer, position, 0x846F);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)records);
	for (int32_t i = 0; i < records * 11; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
		NG_WRITE_16(ng_savegame_buffer, position, words[i]);
	}
	return position;
}

// TRNG chunk 0x803E (log 928): the fish, as TRNG's writer has them
// (0x10068505 - a count chunk of 18-byte StrSalvaFish records, written only
// when there is a fish; in a savegame and in a level's hub block, not in the
// Lara-only block). See trng_fish.cpp for the record.
uint32_t NGWriteFish(uint32_t position) {
	uint8_t records[128 * NG_FISH_SAVE_RECORD_SIZE];
	const int32_t count = NGFishWriteSaveRecords(records, 128);
	if (count <= 0)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * (NG_FISH_SAVE_RECORD_SIZE / 2)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x803E);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count * NG_FISH_SAVE_RECORD_SIZE; i++) {   // NG_WRITE_8 is more than one statement - keep the braces
		NG_WRITE_8(ng_savegame_buffer, position, records[i]);
	}
	return position;
}

// TRNG chunk 0x803B (log 938): the locusts of a level whose script says
// Customize=CUST_SAVE_LOCUST, ENABLED (TRNG 0x100687a4: the level's byte, then
// a count chunk of 30-byte records; in a savegame and in a level's hub block,
// and written with a count of 0 when there is no locust). The count and the
// order of the records are the port's correction of the original's - see
// locusts.cpp.
uint32_t NGWriteLocusts(uint32_t position) {
	if (!get_game_mod_level_environment_info(gfCurrentLevel)->save_locusts)
		return position;
	uint8_t records[MAX_LOCUSTS * LOCUST_SAVE_RECORD_SIZE];
	const int32_t count = LocustsWriteSaveRecords(records, MAX_LOCUSTS);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * (LOCUST_SAVE_RECORD_SIZE / 2)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x803B);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count * LOCUST_SAVE_RECORD_SIZE; i++) {   // NG_WRITE_8 is more than one statement - keep the braces
		NG_WRITE_8(ng_savegame_buffer, position, records[i]);
	}
	if (T4P_GETENV("T4P_DEBUG_LOCUSTS")) {
		fprintf(stderr, "LOCUSTS: chunk 0x803B written with %d locusts\n", count);
		fflush(stderr);
	}
	return position;
}

// TRNG chunk 0x8045 (log 931): the meshes action 92 exchanged with their
// alternates - a count chunk of 4-byte records {u16 slot, u16 mesh}, written
// when there is one (TRNG 0x1006828f, in the block of 0x8011 / 0x8019: a
// savegame and a level's hub block).
uint32_t NGWriteObjectMeshSwaps(uint32_t position) {
	const int32_t count = NGGetObjectMeshSwapCount();
	if (count <= 0)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8045);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {
		uint16_t slot = 0, mesh = 0;
		NGGetObjectMeshSwap(i, &slot, &mesh);
		NG_WRITE_16(ng_savegame_buffer, position, slot);
		NG_WRITE_16(ng_savegame_buffer, position, mesh);
	}
	return position;
}

// TRNG chunks 0x804B and 0x804A (log 930): the cutscene camera's two roles and
// its shot, as TRNG's writer has them (0x100673f8 - only while a shot is
// active; a count chunk of two 32-bit item indices, then the 138-byte record
// as a fixed blob; in a savegame and in a level's hub block, not in the
// Lara-only block). See trng_cutscene_camera.cpp for the record.
uint32_t NGWriteCutsceneCamera(uint32_t position) {
	int32_t roles[2];
	uint8_t blob[NG_CUTSCENE_CAMERA_SAVE_SIZE];
	if (!NGCutsceneCameraWriteSave(roles, blob))
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, 3 + 4);
	NG_WRITE_16(ng_savegame_buffer, position, 0x804B);
	NG_WRITE_16(ng_savegame_buffer, position, 2);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)roles[0]);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)roles[1]);
	NG_WRITE_16(ng_savegame_buffer, position, 2 + NG_CUTSCENE_CAMERA_SAVE_SIZE / 2);
	NG_WRITE_16(ng_savegame_buffer, position, 0x804A);
	for (int32_t i = 0; i < NG_CUTSCENE_CAMERA_SAVE_SIZE; i++) {   // NG_WRITE_8 is more than one statement - keep the braces
		NG_WRITE_8(ng_savegame_buffer, position, blob[i]);
	}
	return position;
}

// T4Plus custom chunk 0x8449: the free-hands record of flipeffects 211 / 212 /
// 213 (TRNG's progressive action 42, see trng_flipeffect.cpp). lara.gun_status
// and the other fields are saved cleared by the stock code; what to put back,
// and when, is ours. Words: the time part (long: frames left, -1 no time
// limit, 0 none), the gun_status to put back, the animation part (0xffff
// none; log 637), and since log 999 gun_type, request_gun_type and Lara's flag
// byte | 0x100. A build before 637 stops after the third word, one before 999
// after the fourth - each resyncs on the size, and reads "no time limit" (-1)
// as nothing to count.
uint32_t NGWriteTemporaryFreeHands(uint32_t position) {
	NGFreeHandsState state;
	if (!NGGetFreeHandsState(&state)) {
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, 9);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8449);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.frames & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((state.frames >> 16) & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.gun_status);
	NG_WRITE_16(ng_savegame_buffer, position, state.until_anim < 0 ? 0xffff : (uint16_t)state.until_anim);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.gun_type);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.request_gun_type);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.flags | (state.full ? 0x100 : 0)));

	return position;
}

// T4Plus custom chunk 0x8447 (logs 121-1197): "flipeffect 86 overrode GF_TIMER". No
// longer written since log 1198 - flipeffect 86 writes the timer's value in the classic
// save area, as TRNG does, and never GF_TIMER; an old save's chunk is read and ignored.

// T4Plus custom chunk 0x8445: in-flight NG item movement (actions 30-35).
// Position is already saved with items[]; what was missing is the "still N units
// to travel at speed S, then repeat" that NGHandleItemMovement() carries out.
// Without it a moving item froze on reload and an endlessly looping one - like
// Movement At The Monastery's kitchen lift - stopped for good.
uint32_t NGWriteItemMovement(uint32_t position) {
	uint16_t used = (uint16_t)NGGetMovingItemCount();
	if (!used)
		return position;

	// size + ident + count, then item word + NG_ITEM_MOVEMENT_SAVE_WORDS per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * (1 + NG_ITEM_MOVEMENT_SAVE_WORDS)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8445);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(used | NG_ITEM_MOVEMENT_CHUNK_V2));   // v2 flag rules (log 658)

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t item = 0;
		uint16_t words[NG_ITEM_MOVEMENT_SAVE_WORDS] = {};
		if (!NGGetMovingItemSaveData(i, &item, words))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, NGItemNumberForSave((int16_t)item));
		for (int32_t j = 0; j < NG_ITEM_MOVEMENT_SAVE_WORDS; j++) {
			NG_WRITE_16(ng_savegame_buffer, position, words[j]);
		}
	}

	return position;
}

// T4Plus custom chunk 0x8460: TRNG's Customize=CUST_INNER_SCREENSHOT picture -
// the frozen game scene at the moment of saving, shown by a SavegamePanel= for
// the selected slot. Payload is `width`, `height`, then width*height*3 bytes of
// 24-bit RGB, top row first.
//
// It is the only chunk here big enough to need the NG block's EXTENDED size
// form: a size word with bit 15 set means the real word count is
// ((word & 0x7fff) << 16) | the following word. 900 KB is 460800 words, which
// does not fit the ordinary 16-bit field. The reader has always understood this
// form (it is how real TRNG blocks are framed); this is the first place we
// write it. See trng_savegame_shot.cpp for why the image is stored raw.
uint32_t NGWriteInnerScreenshot(uint32_t position) {
	int32_t width = 0, height = 0;
	const uint8_t *rgb = NGPendingInnerScreenshot(&width, &height);
	if (!rgb || width <= 0 || height <= 0) {
		return position;
	}

	const uint32_t pixel_bytes = (uint32_t)width * (uint32_t)height * 3;
	// header: 2 size words + ident + width + height
	const uint32_t size_words = 5 + (pixel_bytes + 1) / 2;

	if (position + (size_t)size_words * 2 + 16 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		// Never overrun the block the way 15410 bytes of classic area once
		// overran sample_lut (log 513) - drop the picture, keep the save.
		NGLog(NG_LOG_TYPE_ERROR,
		      "NGWriteInnerScreenshot: %dx%d picture does not fit the NG block - saving without it",
		      width, height);
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(0x8000 | (size_words >> 16)));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(size_words & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8460);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)width);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)height);

	memcpy(&ng_savegame_buffer[position], rgb, pixel_bytes);
	position += pixel_bytes;
	if (pixel_bytes & 1) {
		// Chunk sizes are counted in WORDS, so an odd payload needs a pad byte
		// or every chunk after this one is read one byte out of step.
		NG_WRITE_8(ng_savegame_buffer, position, 0);
	}

	return position;
}

// T4Plus custom chunk 0x8468 (log 790): Plugin_ParticleSystem's saved state -
// its game tick and the particles of the groups a script marked `saved`, with
// their data tables (NGParticleSystemSave). The plugin itself keeps this in
// TRNG's per-plugin block (chunk 0x8046), where the port writes and reads it
// since log 1109 for the plugin build Cleopatra ships; this chunk is written
// only for a build the port does not know, and read for older saves. Payload: byte count (two words, low
// first), the bytes, a pad byte when the count is odd. Always in the extended
// size form - 4096 particles do not fit a 16-bit word count. Written only in
// a level that runs level scripts.
static uint32_t NGWriteParticleSystem(uint32_t position) {
	if (NGParticlePluginDataWritable()) {
		return position;   // in TRNG's 0x8046 since log 1109, where the plugin saves it
	}
	std::vector<uint8_t> bytes;
	NGParticleSystemSave(bytes);
	if (bytes.empty()) {
		return position;
	}

	const uint32_t count = (uint32_t)bytes.size();
	const uint32_t size_words = 5 + (count + 1) / 2;

	if (position + (size_t)size_words * 2 + 16 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "NGWriteParticleSystem: %u bytes of particles do not fit the NG block - saving without them", count);
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(0x8000 | (size_words >> 16)));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(size_words & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8468);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(count & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(count >> 16));
	memcpy(&ng_savegame_buffer[position], bytes.data(), count);
	position += count;
	if (count & 1) {
		NG_WRITE_8(ng_savegame_buffer, position, 0);
	}
	return position;
}

// TRNG chunk 0x803F: one WORD per TriggerGroup RECORD, in the level's record
// order - the record's first command's flags word, whose TGROUP_DISABLED bit
// (0x200) is the runtime "already performed" state of a TGROUP_SINGLE_SHOT
// group. Without it a scene the author marked play-once re-armed on every level
// load, which is also every savegame load and every level transition.
//
// TRNG's writer is at 0x100686e0: `for (i = 0; i < *(u32*)base; i++) emit
// word[base + i*0x206 + 0xa]`, count-form, element size 2, and it runs for the
// savegame block AND for a hub block (both callers pass its mode argument 0).
// It emits nothing when the level has no TriggerGroups.
//
// THE FORMAT DEPENDS ON THE DLL VERSION (log 595). The description above is
// 1.2.2.7 and later (TRRequiem's "1.2.2.7+" writer at 0x1005ef00 emits every
// record's word, 1.3.0.7's at 0x1006872b likewise). **1.2.2.6 and earlier write
// a LIST OF RECORD INDICES** - only the groups whose flags carry TGROUP_DISABLED
// (writer 0x100538de: `if (word[rec] & 0x200) list[n++] = i`), and the chunk is
// omitted when the list is empty. Its reader (0x10086256) has NO bounds check:
// `word[0x101d4848 + idx*0x184] |= 0x200` for every listed word. Fed our
// one-word-per-record form it read a flags word as an index, and Coyote Creek
// 2's own engine crashed loading our save (EXCEPTION_ACCESS_VIOLATION at
// 0x1008629b, index 0x5400). A save must load in the game's OWN engine, so the
// shape follows the DLL the game ships.
bool NGTriggerGroupChunkIsIndexList(void) {
	return !is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
}

uint32_t NGWriteTriggerGroupFlags(uint32_t position) {
	int32_t used = NGGetTriggerGroupRecordCount();
	if (used <= 0)
		return position;

	if (NGTriggerGroupChunkIsIndexList()) {
		int32_t spent = 0;
		for (int32_t i = 0; i < used; i++) {
			if (NGGetTriggerGroupSaveWord(i) & TGROUP_DISABLED)
				spent++;
		}
		if (spent == 0)
			return position;

		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + spent));
		NG_WRITE_16(ng_savegame_buffer, position, 0x803F);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)spent);
		for (int32_t i = 0; i < used; i++) {
			if (NGGetTriggerGroupSaveWord(i) & TGROUP_DISABLED) {
				NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
			}
		}
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used));
	NG_WRITE_16(ng_savegame_buffer, position, 0x803F);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)used);

	for (int32_t i = 0; i < used; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, NGGetTriggerGroupSaveWord(i));
	}

	return position;
}

// T4Plus custom chunk 0x845F: a running PARAM_SET_CAMERA override (flipeffect
// 214). It is a timed effect, so a save taken while one is up has to bring it
// back with the right number of frames left; 0xffff is the "until replaced"
// form the (E)=0 case produces.
uint32_t NGWriteSetCamera(uint32_t position) {
	uint16_t record = 0;
	uint16_t frames = 0;
	if (!NGGetSetCameraSaveState(&record, &frames))
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 4);
	NG_WRITE_16(ng_savegame_buffer, position, 0x845F);
	NG_WRITE_16(ng_savegame_buffer, position, record);
	NG_WRITE_16(ng_savegame_buffer, position, frames);

	return position;
}

// TRNG's chunks 0x8046, one per plugin whose data the port writes (log 1103 ClassicInventory,
// log 1104 AkyVMix02, log 1105 AkyVMix03, log 1106 AkyVMix01, log 1107 TokyoSU, log 1108 FLEP,
// log 1109 ParticleSystem, log 1110 Cranes, log 1111 footprints, log 1112 Camera, log 1113 ObjectHelper, log 1114 Video,
// log 1115 AODfanChocolateFanChronicles, log 1116 Blade, log 1117 AODfanChocolateFanTR1, log 1118 AutomaticFov, log 1121
// BASS, log 1122 ChocolateFanFlareSFX, log 1123 Kitten, log 1124 Rollingball, log 1125 Freeclimbing_Krystian, log 1126
// Fog, log 1127 FlexiblePatcher, log 1318 Drones, log 1319 MechWarrior, log 1320 SW_Robot, log 1321 Cleaner): the
// plugin's
// number, its LOCAL
// block (and its list of progressive actions - empty but for AkyVMix01's, Cranes' and Cleaner's; ParticleSystem's
// particles; footprints' prints are in its LOCAL block) and / or its GLOBAL block, in the layout of the
// build the game ships - trng_cinv_savedata.h, trng_akyvmix02_savedata.h, trng_akyvmix03_savedata.h,
// trng_akyvmix01_savedata.h, trng_tokyosu_savedata.h, trng_flep_savedata.h (FLEP's: the game's
// patches.dll; FlexiblePatcher's), trng_particlesystem.h, trng_cranes.h, ../footprnt.h, trng_plugin_camera.h, trng_plugin_template_data.h,
// trng_chocolatefan.h, trng_automaticfov.h, trng_plugin_bass.h, trng_chocolatefanflaresfx.h, trng_kitten.h,
// trng_freeclimbing.h. A savegame carries
// both, a hub's level block the LOCAL one, the hub's Lara block the GLOBAL one, as TRNG's
// FormattaHeaderSavegame has it; TRNG writes them in the order of its plugin numbers, each with
// CopiaInHeader(NGTAG_PLUGIN_DATA, NO_ARRAY, ...): past 0x7FFF words the size takes two words.
static uint32_t NGWritePluginChunks(uint32_t position, bool with_local, bool with_global) {
	struct Writer { int32_t number; int32_t (*words)(uint16_t *, int32_t, bool, bool); const char *name; };
	Writer w[] = {{NGCinvPluginDataWritable() ? NGTrngPluginNumber("Plugin_ClassicInventory.dll") : 0, NGCinvPluginDataWords,
	                "ClassicInventory"},
	               {NGAky02PluginDataWritable() ? NGAky02PluginNumber() : 0, NGAky02PluginDataWords, "AkyVMix02"},
	               {NGAky03PluginDataWritable() ? NGAky03PluginNumber() : 0, NGAky03PluginDataWords, "AkyVMix03"},
	               {NGAky01PluginDataWritable() ? NGAky01PluginNumber() : 0, NGAky01PluginDataWords, "AkyVMix01"},
	               {NGTsuPluginDataWritable() ? NGTsuPluginNumber() : 0, NGTsuPluginDataWords, "TokyoSU"},
	               {NGFlepPluginDataWritable() ? NGFlepPluginNumber() : 0, NGFlepPluginDataWords, "FLEP"},
	               {NGParticlePluginDataWritable() ? NGParticlePluginNumber() : 0, NGParticlePluginDataWords, "ParticleSystem"},
	               {NGCranesPluginDataWritable() ? NGCranesPluginNumber() : 0, NGCranesPluginDataWords, "Cranes"},
	               {NGFootprintsPluginDataWritable() ? NGFootprintsPluginNumber() : 0, NGFootprintsPluginDataWords, "footprints"},
	               {NGPluginCameraDataWritable() ? NGPluginCameraNumber() : 0, NGPluginCameraDataWords, "Camera"},
	               {NGObjectHelperDataWritable() ? NGObjectHelperNumber() : 0, NGObjectHelperDataWords, "ObjectHelper"},
	               {NGVideoDataWritable() ? NGVideoNumber() : 0, NGVideoDataWords, "Video"},
	               {NGAODfanChroniclesDataWritable() ? NGAODfanChroniclesNumber() : 0, NGAODfanChroniclesDataWords,
	                "AODfanChocolateFanChronicles"},
	               {NGBladeDataWritable() ? NGBladeNumber() : 0, NGBladeDataWords, "Blade"},
	               {NGChocolateFanTR1DataWritable() ? NGChocolateFanTR1Number() : 0, NGChocolateFanTR1DataWords,
	                "AODfanChocolateFanTR1"},
	               {NGAutomaticFovDataWritable() ? NGAutomaticFovNumber() : 0, NGAutomaticFovDataWords, "AutomaticFov"},
	               {NGPluginBassDataWritable() ? NGPluginBassNumber() : 0, NGPluginBassDataWords, "BASS"},
	               {NGChocolateFanFlareSFXDataWritable() ? NGChocolateFanFlareSFXNumber() : 0, NGChocolateFanFlareSFXDataWords,
	                "ChocolateFanFlareSFX"},
	               {NGKittenPluginDataWritable() ? NGKittenPluginNumber() : 0, NGKittenPluginDataWords, "Kitten"},
	               {NGRollingballDataWritable() ? NGRollingballNumber() : 0, NGRollingballDataWords, "Rollingball"},
	               {NGFreeclimbPluginDataWritable() ? NGFreeclimbPluginNumber() : 0, NGFreeclimbPluginDataWords,
	                "Freeclimbing_Krystian"},
	               {NGFogDataWritable() ? NGFogNumber() : 0, NGFogDataWords, "Fog"},
	               {NGFlexPatcherDataWritable() ? NGFlexPatcherNumber() : 0, NGFlexPatcherDataWords, "FlexiblePatcher"},
	               {NGDesertEagleDataWritable() ? NGDesertEagleNumber() : 0, NGDesertEagleDataWords, "DesertEagle"},
	               {NGDronesDataWritable() ? NGDronesNumber() : 0, NGDronesDataWords, "Drones"},
	               {NGMechWarriorDataWritable() ? NGMechWarriorNumber() : 0, NGMechWarriorDataWords, "MechWarrior"},
	               {NGSwRobotDataWritable() ? NGSwRobotNumber() : 0, NGSwRobotDataWords, "SW_Robot"},
	               {NGCleanerDataWritable() ? NGCleanerNumber() : 0, NGCleanerDataWords, "Cleaner"}};
	std::stable_sort(std::begin(w), std::end(w), [](const Writer &a, const Writer &b) { return a.number < b.number; });
	// ParticleSystem's block holds up to 4096 + 1024 particle records with their data tables.
	static std::vector<uint16_t> words(MAX_NG_SAVEGAME_BUFFER_SIZE / 2);
	for (const Writer &one : w) {
		if (!one.number)
			continue;
		const int32_t room = position + 16 + 3 * 2 < MAX_NG_SAVEGAME_BUFFER_SIZE
		                         ? (int32_t)((MAX_NG_SAVEGAME_BUFFER_SIZE - position - 16) / 2) - 3
		                         : 0;
		const int32_t n = room > 0 ? one.words(words.data(), room, with_local, with_global) : 0;
		if (n <= 0) {
			if (room <= 0)
				NGLog(NG_LOG_TYPE_ERROR, "NGWritePluginChunks: the NG buffer is full - %s's chunk 0x8046 left out", one.name);
			continue;
		}
		const uint32_t size = 2 + (uint32_t)n;
		if (size > 0x7fff) {   // the long form counts its second word
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(0x8000 | ((size + 1) >> 16)));
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((size + 1) & 0xffff));
		} else {
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)size);
		}
		NG_WRITE_16(ng_savegame_buffer, position, 0x8046);
		for (int32_t i = 0; i < n; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
			NG_WRITE_16(ng_savegame_buffer, position, words[i]);
		}
	}
	return position;
}

// T4Plus custom chunk 0x845E: the ClassicInventory ring's selected item, which
// its condition 103 tests. The plugin keeps it in its own SAVED block and it
// deliberately outlives the inventory being closed, so a GlobalTrigger polling
// "did the player look at this?" must still see it after a reload.
uint32_t NGWriteCinvSelectedItem(uint32_t position) {
	const int16_t selected = NGCinvGetSelectedInvItem();
	if (selected < 0 || NGCinvPluginDataWritable())   // in TRNG's 0x8046 since log 1103
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 3);
	NG_WRITE_16(ng_savegame_buffer, position, 0x845E);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)selected);

	return position;
}

// T4Plus custom chunk 0x8474 (log 983): ClassicInventory's LAST USED item,
// condition 104 - `item_id_used`, the field after `item_id_selected` in the
// plugin's saved LOCAL block. Set when a visit ends by an item's action, cleared
// when the ring opens; written only while it names an item.
uint32_t NGWriteCinvUsedItem(uint32_t position) {
	const int16_t used = NGCinvGetUsedInvItem();
	if (used < 0 || NGCinvPluginDataWritable())   // in TRNG's 0x8046 since log 1103
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 3);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8474);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)used);

	return position;
}

// T4Plus custom chunk 0x845D: in-flight NG item movement on TRNG's PROFILE
// mover - the second integrator, used by PARAM_MOVE_ITEM records that carry a
// gravity/speed profile or a direction relative to the item's own facing. Its
// state has nothing in common with 0x8445's "N units at speed S", so it needs
// its own chunk rather than a wider 0x8445 (which would desync every existing
// save). Without it a falling item saved mid-flight comes back hanging in the
// air with its move already forgotten.
uint32_t NGWriteItemProfileMovement(uint32_t position) {
	uint16_t used = (uint16_t)NGGetProfileMovingItemCount();
	if (!used)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * (1 + NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x845D);
	// v2 (log 1143): these moves are not in 0x8007 - only the ones that name no
	// PARAM_MOVE_ITEM record come here now.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(used | NG_ITEM_MOVEMENT_CHUNK_V2));

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t item = 0;
		uint16_t words[NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS] = {};
		if (!NGGetProfileMovingItemSaveData(i, &item, words))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, item);
		for (int32_t j = 0; j < NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS; j++) {
			NG_WRITE_16(ng_savegame_buffer, position, words[j]);
		}
	}

	return position;
}

// T4Plus custom chunk 0x844C: in-flight NG STATIC movement (flipeffect 166),
// the sibling of 0x8445 above. The static's position is already carried by the
// 0x8022 statics chunk; what was missing is the movement itself.
//
// Measured before the fix: Movement At The Monastery's trigger group 205 starts
// 31 statics on endless loops, and every one of them stopped permanently on the
// next reload.
uint32_t NGWriteStaticMovement(uint32_t position) {
	uint16_t used = (uint16_t)NGGetMovingStaticCount();
	if (!used)
		return position;

	// size + ident + count, then static word + NG_STATIC_MOVEMENT_SAVE_WORDS per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * (1 + NG_STATIC_MOVEMENT_SAVE_WORDS)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x844C);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t static_id = 0;
		uint16_t words[NG_STATIC_MOVEMENT_SAVE_WORDS] = {};
		if (!NGGetMovingStaticSaveData(i, &static_id, words))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, static_id);
		for (int32_t j = 0; j < NG_STATIC_MOVEMENT_SAVE_WORDS; j++) {
			NG_WRITE_16(ng_savegame_buffer, position, words[j]);
		}
	}

	return position;
}

// T4Plus custom chunk 0x845A: hit points of live TokyoSU-driven NPCs. Until
// log 851 their slots kept save_hitpoints clear (log 456; since 851 they carry
// the plugin's save bits and the stock stream holds the number as well), so the stock stream carries no health for them and a
// restore left them at 0 - which the slot setup then reads as "uninitialised"
// and refills to full. On a 450-hit-point boss that reads as invulnerability:
// Kitten Adventure level 5's doppelganger came back at full health after every
// death, so no amount of play could finish the fight. Only NPCs that are alive
// AND damaged are written, so an untouched level adds nothing to the file.
uint32_t NGWriteTokyoSUHitPoints(uint32_t position) {
	uint16_t used = (uint16_t)NGTokyoSUCollectSavedHitPoints();
	if (!used)
		return position;

	// size + ident + count, then item word + hit-point word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x845A);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t item = 0;
		int16_t hp = 0;
		if (!NGTokyoSUGetSavedHitPoints(i, &item, &hp))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, item);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)hp);
	}

	return position;
}

// T4Plus custom chunk 0x846A (log 804): the position of items whose slot LOST
// save_position to an Enemy= TombFlags word (Mists of Avalon's five scorpions:
// the script's 0x472 is the manual's value, which lacks the bit). The classic
// stream holds no position for them - that is the original's layout, and the
// original puts them back where the level placed them after every load. Here
// the position rides privately, so a save of this port keeps them in place and
// the original, which skips the chunk, behaves as it always did.
// Per item, 13 words: item, x, y, z (two words each, low first), room, x_rot,
// y_rot, z_rot, speed, fallspeed. An item KillItem removed is not written.
//
// And a TURN_SWITCH that has been used (log 1323): the exe saves its animation and flags but not that it now stands a
// quarter turn further, so after a load it was back at the angle the level gave it, its handles across the way Lara
// had left them. FLEP has a patch for it ("Save Turn Switch direction"); a game without that patch gets the angle from
// here - of such an item only y_rot is read back, its place is TRNG's to restore if a trigger moved it.
static bool SavesPlacePrivately(const ITEM_INFO* item) {
	if (item->flags & IFL_CLEARBODY)
		return false;
	return T4PlusEnemySlotLostSavePosition(item->object_number) ||
	       item->object_number == TURN_SWITCH && !objects[TURN_SWITCH].save_position && item->item_flags[0];
}

uint32_t NGWriteLostSavePositions(uint32_t position) {

	uint16_t used = 0;
	for (int32_t i = 0; i < level_items; i++) {
		if (SavesPlacePrivately(&items[i])) {
			used++;
		}
	}
	if (!used) {
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 13));
	NG_WRITE_16(ng_savegame_buffer, position, 0x846A);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO* item = &items[i];
		if (!SavesPlacePrivately(item)) {
			continue;
		}
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(item->pos.x_pos & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)item->pos.x_pos >> 16));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(item->pos.y_pos & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)item->pos.y_pos >> 16));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(item->pos.z_pos & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)item->pos.z_pos >> 16));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->room_number);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->pos.x_rot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->pos.y_rot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->pos.z_rot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->speed);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)item->fallspeed);
	}

	return position;
}

// T4Plus custom chunk 0x845B: in-flight PARAM_SCALE_ITEM growth (flipeffect
// 352). The static's Flags word - which is where the size lives - is rebuilt
// from the level file on load, so a dome caught mid-expansion came back at its
// authored size and a finished one un-grew. Only records actually scaling are
// written, so a level that never fires 352 adds nothing to the file.
uint32_t NGWriteScaleItems(uint32_t position) {
	uint16_t used = (uint16_t)NGGetActiveScaleItemCount();
	if (!used)
		return position;

	// size + ident + count, then record word + size word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x845B);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t record = 0;
		int16_t size = 0;
		if (!NGGetActiveScaleItem(i, &record, &size))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)size);
	}

	return position;
}

// T4Plus custom chunk 0x845C: Kitten Adventure's PER-LEVEL paw / golden-head
// totals. Plugin_Kitten keeps two five-word arrays and saves them in a private
// chunk of its own; this is the same thing in our own chunk space. Without it
// the game-wide total resets on every reload and the secret-5 gate - "more
// than 130 collected -> the bonus level" - can never open. Written only when
// something has actually been collected, so no other game pays for it.
// Since log 1123 the totals are in Plugin_Kitten's own chunk 0x8046 (its GLOBAL
// block, trng_kitten.cpp); this one is written only where that cannot be (a
// build of the plugin not read) and still read from older saves.
uint32_t NGWriteKittenLevelTotals(uint32_t position) {
	if (!NGKittenPluginPresent() || NGKittenPluginDataWritable())
		return position;
	if (NGKittenGetCollectedTotal() <= 0)
		return position;

	// size + ident, then a paw word and a head word per counted level.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(2 + NG_KITTEN_COUNTED_LEVELS * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x845C);

	for (int32_t level = 1; level <= NG_KITTEN_COUNTED_LEVELS; level++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)NGKittenGetLevelPaws(level));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)NGKittenGetLevelHeads(level));
	}

	return position;
}

// T4Plus custom chunk 0x8446: per-item transparency set by NG action 53.
// It lives only in ng_items_extradata, so nothing carried it across a save.
// Movement At The Monastery fades out the PULLEY standing in for Yeshe's
// dangling legs - a 10-mesh, 2086-unit chain - and on reload it came back fully
// opaque, hanging through the whole room. Only items actually faded are
// written, so a level that never calls action 53 adds nothing to the file.
uint32_t NGWriteItemFadeOverrides(uint32_t position) {
	uint16_t used = (uint16_t)NGGetFadeOverrideCount();
	if (!used)
		return position;

	// size + ident + count, then item word + fade word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8446);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t item = 0;
		uint16_t fade = 0;
		if (!NGGetFadeOverrideSaveData(i, &item, &fade))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, NGItemNumberForSave((int16_t)item));
		NG_WRITE_16(ng_savegame_buffer, position, fade);
	}

	return position;
}

// T4Plus custom chunk 0x8451: the rideable minecart's in-flight CARTINFO. The
// cart's malloc'd CARTINFO (turn pivot/angle, speed, slope) is not in the item
// stream, so a save taken mid-bend reloaded with a fresh one, could not re-enter
// the turn it was already past, and drove straight off the curve into the wall
// (killing Lara). Written only while Lara is riding a minecart.
uint32_t NGWriteMineCartState(uint32_t position) {
	if (NGMineCartSlot() < 0)
		return position;
	int32_t v = lara.vehicle;
	if (v < 0 || v >= level_items)
		return position;
	ITEM_INFO* cart = &items[v];
	if (cart->object_number != NGMineCartSlot() || !cart->data)
		return position;
	CARTINFO* c = (CARTINFO*)cart->data;

	// size(1) + ident(1) + item(1) + CARTINFO(15) = 18 words (size counts itself).
	NG_WRITE_16(ng_savegame_buffer, position, 18);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8451);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)v);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)c->Speed);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)c->MidPos);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)c->FrontPos);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)c->TurnX);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)c->TurnZ);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c->TurnLen);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c->TurnRot);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c->YVel);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c->Gradient);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint8_t)c->Flags | ((uint8_t)c->StopDelay << 8)));
	return position;
}

// T4Plus custom chunk 0x8463: each active creature's `enemy`, as an ITEM INDEX.
//
// The classic area carries this as a raw pointer, which cannot cross to another
// process - see the comment on the writer in savegame.cpp. It now always writes
// 0 there ("no enemy", which the original turns back into Lara), and the true
// target rides here so our own restore is unchanged.
//
// Payload: count, then {u16 item, u16 enemy_item} per entry.
//   < ITEM_COUNT  the enemy is that item
//   0xfffe        the enemy is the creature's OWN ai_target (a waypoint copy
//                 inside CREATURE_INFO, not an item) - an escort standing at a
//                 node, a FOLLOW creature at its goal
//   0xfffd        no enemy
//   0xffff        written before log 706 for BOTH of the last two: "not an
//                 item". The reader leaves such an entry to the classic
//                 restore's reached_goal rule, which is what tells them apart.
// A build from before log 706 reads 0xfffe/0xfffd as "no enemy", as it did 0xffff.
uint32_t NGWriteCreatureEnemies(uint32_t position) {
	uint16_t used = 0;
	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO *item = &items[i];
		if (item->data && objects[item->object_number].intelligent && item->active)
			used++;
	}
	if (!used)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8463);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO *item = &items[i];
		if (!item->data || !objects[item->object_number].intelligent || !item->active)
			continue;
		CREATURE_INFO *creature = (CREATURE_INFO *)item->data;
		uint16_t enemy = 0xfffd;
		if (creature->enemy == &creature->ai_target) {
			enemy = 0xfffe;
		} else if (creature->enemy >= &items[0] && creature->enemy < &items[ITEM_COUNT]) {
			enemy = (uint16_t)(creature->enemy - items);
		}
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, enemy);
	}

	return position;
}

// TRNG's chunk 0x8041, NGTAG_KAYAK_EXTRA_DATA (log 1097): while Lara rides a
// kayak, the hull's data block as TRNG keeps it - 0x2E bytes, TR3's KAYAKINFO,
// the layout in kayak.cpp - in a savegame and in a hub block, as
// Paolone's FormattaHeaderSavegame writes it (`CopiaInHeader(NGTAG_KAYAK_EXTRA_DATA,
// NO_ARRAY, 0x2e, ...)`: 2 + 23 words). Without it a save of ours taken in the
// kayak loaded on Windows with the hull's block as InitialiseKayak left it: at
// rest, and the oar's flag clear, so the climb-out left the oar in Lara's hand.
// Until log 1097 the port wrote its own chunk 0x8462 here instead (still read).
uint32_t NGWriteKayakState(uint32_t position) {
	uint8_t record[NG_KAYAK_TRNG_RECORD_SIZE];

	if (!NGKayakWriteTRNGRecord(record))
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 2 + NG_KAYAK_TRNG_RECORD_SIZE / 2);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8041);
	for (int32_t i = 0; i < NG_KAYAK_TRNG_RECORD_SIZE; i++) {   // NG_WRITE_8 is more than one statement - keep the braces
		NG_WRITE_8(ng_savegame_buffer, position, record[i]);
	}

	return position;
}

// TRNG's own chunk 0x8030, NGTAG_STATUS_ANIM_RANGES (log 1012): which of the
// level's animated textures are stopped (flipeffect 56) and which scroll the
// other way (60). TRNG writes it into every savegame and hub LEVEL block of a level
// with animated textures - `{3 + n, 0x8030, n, n flag words}`, one word per entry of
// its two lists, the scrolling ones first - and the Windows original reads it from
// ours. Since log 1038 the port builds TRNG's lists itself, so the order is TRNG's in
// every level. (Until then the port also wrote a chunk of its own, 0x843E; it is
// still read.)
uint32_t NGWriteAnimRangeStatus(uint32_t position) {
	const int32_t total = NGAnimRangeCount();
	if (total <= 0)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + total));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8030);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)total);
	for (int32_t i = 0; i < total; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, NGGetAnimRangeFlags(i));
	}
	return position;
}

// T4Plus custom chunk 0x843C: the flipeffect-357 on-screen sprites. A sprite
// shown by a trigger the player has already passed must survive a reload; the
// remaining duration and animation tick are saved so it resumes rather than
// restarting.
uint32_t NGWriteShowSprites(uint32_t position) {
	uint16_t used = (uint16_t)NGGetVisibleShowSpriteCount();
	if (!used)
		return position;

	// size + ident + count, then record/remaining/tick word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 3));
	NG_WRITE_16(ng_savegame_buffer, position, 0x843C);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t record = 0, remaining = 0, tick = 0;
		if (!NGGetVisibleShowSprite(i, &record, &remaining, &tick))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, remaining);
		NG_WRITE_16(ng_savegame_buffer, position, tick);
	}

	return position;
}

// T4Plus custom chunk 0x8452: permanent NG-extra subtitle slots
// (ng_subtitle_slots[]). A line shown "forever" (flip 203/363 with a
// DurateTime of -1/IGNORE, or a WTEXT record's 0xffff) is set up ONCE by
// whatever trigger first calls NGShowSubtitle and then just sits in the slot
// array indefinitely - nothing re-issues that call on a mid-level savegame
// restore, so without this chunk such a line silently stayed blank after
// every reload. Kitten Adventure's paw/cat HUD counters are exactly this: a
// permanent flip-203 line shown at level start, still showing the icon
// beside it (chunk 0x843C already covers that) but with the number gone.
// Only ACTIVE slots are written; a timed line that already expired needs no
// record.
uint32_t NGWriteSubtitleSlots(uint32_t position) {
	uint16_t used = 0;
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (ng_subtitle_slots[i].active)
			used++;
	}

	if (!used)
		return position;

	// size + ident + count, then a 7-word header + 1 dword (frames_remaining)
	// per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 9));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8452);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (!ng_subtitle_slots[i].active)
			continue;

		const NG_SUBTITLE_SLOT &s = ng_subtitle_slots[i];
		NG_WRITE_16(ng_savegame_buffer, position, s.string_id);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)s.print_text_id);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)s.text_source);
		NG_WRITE_16(ng_savegame_buffer, position, s.wtext_id);
		NG_WRITE_16(ng_savegame_buffer, position, s.size_characters_sc);
		NG_WRITE_16(ng_savegame_buffer, position, s.style.color_cl);
		NG_WRITE_16(ng_savegame_buffer, position, s.style.alignment_ft);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)s.frames_remaining);
	}

	return position;
}

// T4Plus custom chunk 0x8455: object slots NG action 14 (KILL_OBJECT) has
// genuinely killed this level (trng_action.cpp's ng_script_killed_slots[]).
// The classic per-item stream's "cleared body" record (packed & 0x2000) is
// deliberately bare - no room for a "was this legitimate" marker without
// breaking byte compatibility with the real engine's save format - so
// NGIsNeverClearedFixture's per-level exemption list has to live here
// instead, restored BEFORE RestoreLevelData's classic item loop consults it.
// Without this a level's own scripted "actor disappears after this scene"
// puzzle NPC (e.g. Kitten3's Leon the Tiger) came back on every reload.
uint32_t NGWriteScriptKilledSlots(uint32_t position) {
	if (T4P_GETENV("T4P_DEBUG_SCRIPT_KILL")) {
		fprintf(stderr, "SCRIPTKILL: writing chunk, count=%d\n", ng_script_killed_slot_count);
		fflush(stderr);
	}
	if (!ng_script_killed_slot_count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + ng_script_killed_slot_count));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8455);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_script_killed_slot_count);

	for (int32_t i = 0; i < ng_script_killed_slot_count; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_script_killed_slots[i]);
	}

	return position;
}

// TRNG's own chunk 0x8012 (log 1053; trng_elevator.cpp has the record).
uint32_t NGWriteElevators(uint32_t position) {
	if (!ng_elevator_count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + ng_elevator_count * (NG_ELEVATOR_TRNG_RECORD_BYTES / 2)));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8012);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_elevator_count);
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		uint8_t record[NG_ELEVATOR_TRNG_RECORD_BYTES];
		NGElevatorFillTrngRecord(i, record);
		for (int32_t b = 0; b < NG_ELEVATOR_TRNG_RECORD_BYTES; b++) {   // NG_WRITE_8 is more than one statement
			NG_WRITE_8(ng_savegame_buffer, position, record[b]);
		}
	}
	return position;
}

// TRNG's own chunk 0x8013, the hidden rooms flipeffect 88 has switched off (log 1242; writer 0x10067190, reader
// 0x100b25c0): a count and the room numbers. A flicker that runs is a record of type 14 in 0x8007.
uint32_t NGWriteHiddenRoomsOff(uint32_t position) {
	const int32_t count = T4PHiddenRoomsOffCount();
	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8013);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)T4PHiddenRoomOff(i));
	}
	return position;
}

// TRNG's own chunk 0x8019, the mesh exchanges (log 1053; NGNoteMeshSwapRecord).
uint32_t NGWriteMeshSwaps(uint32_t position) {
	const int32_t count = NGGetMeshSwapRecordCount();
	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 3));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8019);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {
		uint16_t words[3];
		NGGetMeshSwapRecord(i, words);
		NG_WRITE_16(ng_savegame_buffer, position, words[0]);
		NG_WRITE_16(ng_savegame_buffer, position, words[1]);
		NG_WRITE_16(ng_savegame_buffer, position, words[2]);
	}
	return position;
}

// TRNG 1.3.1.0's own chunk 0x804F, the single mesh exchanges of flipeffects 419 - 421 (log
// 1247; its writer 0x1006c096, reader 0x100b9f3c): count, then four words a record - flags,
// slot, the slot's mesh, Lara's mesh. Older builds have neither the triggers nor the chunk.
uint32_t NGWriteSingleMeshSwaps(uint32_t position) {
	const int32_t count = NGGetSingleMeshSwapCount();
	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 4));
	NG_WRITE_16(ng_savegame_buffer, position, 0x804F);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {
		uint16_t words[4];
		NGGetSingleMeshSwap(i, words);
		for (int32_t k = 0; k < 4; k++) {   // NG_WRITE_16 is more than one statement - keep the braces
			NG_WRITE_16(ng_savegame_buffer, position, words[k]);
		}
	}
	return position;
}

// TRNG 1.3.1.0's own chunk 0x8051, the scaled slots of actions 98 - 101 and flipeffect 437 (log 1251; writer
// 0x1006c0e0, reader 0x100b9f90): count, then seven words a record - the slot,
// percent, the offset, four reserved. Only slots with a size are in it, and it is left out without any.
uint32_t NGWriteSlotScales(uint32_t position) {
	int32_t count = 0, y_offset;
	for (int32_t slot = 0; slot < NUMBER_OBJECTS; slot++)
		count += NGGetSlotScale(slot, &y_offset) != 0;
	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 7));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8051);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t slot = 0; slot < NUMBER_OBJECTS; slot++) {
		const int32_t percent = NGGetSlotScale(slot, &y_offset);
		if (!percent)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)slot);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)percent);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)y_offset);
		NG_WRITE_32(ng_savegame_buffer, position, 0);
		NG_WRITE_32(ng_savegame_buffer, position, 0);
	}
	return position;
}

// T4Plus custom chunk 0x8456: NGLE Elevator= state (trng_elevator.h), the port's own
// beside TRNG's 0x8012 above. Deliberately small: door open/closed state is fully re-derivable from
// (current_floor, state) and self-heals every WAITING tick instead of being
// persisted, and the in-flight Y interpolation already rides the EXISTING
// chunk 0x8445 for free (every item this feature arms goes through the same
// generic mover actions 30/31 use). base_y is re-captured fresh from the
// item's own position every level entry, before any restore runs (see
// NGElevatorSetupLevel's call site in NGLevelSetup, which always precedes
// sgRestoreGame) - written here anyway as a 2-word diagnostic, so a restore
// that disagrees with the freshly-captured value can be logged rather than
// silently trusted.
uint32_t NGWriteElevatorState(uint32_t position) {
	if (!ng_elevator_count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + ng_elevator_count * 9));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8456);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_elevator_count);

	for (int32_t i = 0; i < ng_elevator_count; i++) {
		NGElevatorRuntime &e = ng_elevators[i];
		NG_WRITE_16(ng_savegame_buffer, position, e.elevator_ngle_id);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.state);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.current_floor);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.target_floor);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)e.base_y);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.wait_timer);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.bounce_direction);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)e.last_keypad_selected_floor);
	}

	return position;
}

// T4Plus custom chunk 0x843B: AkyVMix02's flipeffect-595 sprite overlays. Every
// record this level ships is an endless pulse (hold == -2), so one started
// before a save is still meant to be pulsing after the reload. The fade tick is
// saved too, so the overlay resumes mid-pulse instead of flashing back to black.
// T4Plus custom chunk 0x8457: AkyVMix03's flipeffect-603 sound-sample edits.
// LoadSamples re-reads sample_infos from the level file on every load, so an
// SFX the level had muted comes back at its authored volume unless the armed
// slots are restored and re-applied. One word per armed slot: slot, record id.
uint32_t NGWriteAkyVMix03SoundSlots(uint32_t position) {
	if (NGAky03PluginDataWritable())   // in TRNG's 0x8046 since log 1105
		return position;
	uint16_t used = 0;
	for (int32_t i = 0; i < NGAkyVMix03GetSoundSlotCount(); i++) {
		if (NGAkyVMix03GetSoundSlot(i, NULL))
			used++;
	}

	if (!used)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8457);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < NGAkyVMix03GetSoundSlotCount(); i++) {
		uint16_t record = 0;
		if (!NGAkyVMix03GetSoundSlot(i, &record))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, record);
	}

	return position;
}

// T4Plus custom chunk 0x8458: NG action 59 (E)=2/3 progressive thaws in flight.
// The thaw is a four-second countdown that ends by lifting a freeze, and the
// freeze itself IS saved - so a save taken mid-shake reloaded with the enemy
// frozen forever and no countdown left to release it. Five words per item:
// item, ticks, effect, and the base Y as two words (it is a full int32 and
// the shake is displacing the live one, so saving the displaced value would
// leave the enemy a few units off the floor for good).
uint32_t NGWriteItemThaws(uint32_t position) {
	uint16_t used = (uint16_t)NGGetThawingItemCount();
	if (!used)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 5));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8458);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < (int32_t)used; i++) {
		uint16_t item = 0, ticks = 0, effect = 0;
		int32_t base_y = 0;
		if (!NGGetThawSaveData(i, &item, &ticks, &effect, &base_y))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, item);
		NG_WRITE_16(ng_savegame_buffer, position, ticks);
		NG_WRITE_16(ng_savegame_buffer, position, effect);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(base_y & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((base_y >> 16) & 0xffff));
	}

	return position;
}

// T4Plus custom chunk 0x8459: flipeffect 406's infinite-camera lock. Written
// only while a lock is actually held, which no installed level currently does
// (see the trigger's comment in trng_flipeffect.cpp) - but the lock re-arms
// camera.timer every frame, so without this a save taken under a locked camera
// would reload with the camera quietly timing out.
uint32_t NGWriteInfiniteCameraLock(uint32_t position) {
	uint16_t camera_number = 0, item_index = 0;
	if (!NGGetInfiniteCameraLockSaveData(&camera_number, &item_index))
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 4);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8459);
	NG_WRITE_16(ng_savegame_buffer, position, camera_number);
	NG_WRITE_16(ng_savegame_buffer, position, item_index);

	return position;
}

uint32_t NGWriteAkyVMix02SpriteOverlays(uint32_t position) {
	if (NGAky02PluginDataWritable())   // in TRNG's 0x8046 since log 1104
		return position;
	uint16_t used = 0;
	for (int32_t i = 0; i < AKYVMIX02_OVERLAY_SLOTS; i++) {
		if (NGAkyVMix02GetOverlaySlotState(i, NULL, NULL, NULL))
			used++;
	}

	if (!used)
		return position;

	// size + ident + count, then slot/record/phase/tick word per entry.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 4));
	NG_WRITE_16(ng_savegame_buffer, position, 0x843B);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < AKYVMIX02_OVERLAY_SLOTS; i++) {
		uint16_t record = 0, phase = 0, tick = 0;
		if (!NGAkyVMix02GetOverlaySlotState(i, &record, &phase, &tick))
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, record);
		NG_WRITE_16(ng_savegame_buffer, position, phase);
		NG_WRITE_16(ng_savegame_buffer, position, tick);
	}

	return position;
}

// T4Plus custom chunk 0x846B: AkyVMix02's "drops on the lens" (flipeffect
// 596) - which record is loaded, the effect's state and its stop mode. The
// drops themselves build up again after a load.
uint32_t NGWriteAkyVMix02LensDrops(uint32_t position) {
	if (NGAky02PluginDataWritable())   // in TRNG's 0x8046 since log 1104
		return position;
	uint16_t record = 0, active = 0, mode = 0;
	if (!NGAkyVMix02GetLensDropsState(&record, &active, &mode))
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 5);
	NG_WRITE_16(ng_savegame_buffer, position, 0x846B);
	NG_WRITE_16(ng_savegame_buffer, position, record);
	NG_WRITE_16(ng_savegame_buffer, position, active);
	NG_WRITE_16(ng_savegame_buffer, position, mode);

	return position;
}

// The strings each diary holds (flipeffects 219/220/221) - which pages a diary
// has is gameplay progress. Since log 1011 in TRNG's own chunk 0x8043,
// NGTAG_DIARY_DATA (FormattaHeaderSavegame; layout read in the Windows saves of
// Ashes Beyond Time, Mists of Avalon and The Cursed Conundrum): a word count,
// then the number of diaries and per diary its id, its string count and the
// strings, each an extra NG string as 0x8000 | index. Every diary the LEVEL
// defines is written, an empty one too; a level without one writes {1, 0}. It
// goes into a file and into the hub's Lara block - the diary follows the
// player. Until 1011 the port wrote its own chunk 0x8442 (still read).
//
// TRNG's list starts with the Diary= record's FirstString (its parser puts it
// there, Tomb_NextGeneration.cpp ~35685); the port keeps that apart as the
// diary's opening page and lists only the strings added since. Translated here
// and in the reader: the opening page first, then the added ones; a list read
// back gives its head to the opening page (a diary carried from a level whose
// FirstString differs opens on that one, as in TRNG).
uint32_t NGWriteDiaries(uint32_t position) {
	static uint16_t words[1 + MAX_NG_DIARIES * (3 + MAX_NG_DIARY_ENTRIES)];
	uint32_t n = 0;
	words[n++] = 0;   // the number of diaries, filled in below
	for (int32_t d = 0; d < MAX_NG_DIARIES; d++) {
		const NG_DIARY *diary = NGGetDiary((int16_t)(d + 1));
		if (!diary) {
			continue;
		}
		const int32_t count = NGGetDiaryEntryCount(d);
		const uint16_t first = NGGetDiaryFirstWord(d);
		words[0]++;
		words[n++] = (uint16_t)(d + 1);
		words[n++] = (uint16_t)(count + (first != 0xffff ? 1 : 0));
		if (first != 0xffff) {
			words[n++] = first;
		}
		for (int32_t e = 0; e < count; e++) {
			words[n++] = (uint16_t)(0x8000 | (NGGetDiaryEntry(d, e) & 0x7fff));
		}
	}

	// size + ident + word count, then the words.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + n));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8043);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)n);
	for (uint32_t i = 0; i < n; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
		NG_WRITE_16(ng_savegame_buffer, position, words[i]);
	}

	return position;
}

// T4Plus custom chunk 0x844F: the last value typed into a keypad switch
// (condition 19 reads it, and the manual's own example keys doors off it).
// The real TRNG keeps it inside its main save zone ([0x101d9802]+0x1e0), so
// it survives save/load there too. Written only when it differs from the
// level-start default of 0. Stored as two words so the cancel value (-1)
// round-trips.
uint32_t NGWriteKeypadLastValue(uint32_t position) {
	if (ng_last_keypad_value == 0)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 4);
	NG_WRITE_16(ng_savegame_buffer, position, 0x844F);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(ng_last_keypad_value & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((ng_last_keypad_value >> 16) & 0xffff));

	return position;
}

// T4Plus custom chunk 0x8441: flipeffect 107's "usage of weapons disabled".
// Only written while it is set - a level that never uses the trigger costs
// nothing, and its absence on load correctly means "enabled".
uint32_t NGWriteLaraWeaponsDisabled(uint32_t position) {
	if (!NGAreLaraWeaponsDisabled())
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 3);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8441);
	NG_WRITE_16(ng_savegame_buffer, position, 1);

	return position;
}

// T4Plus custom chunk 0x8464 (log 723): small pieces of state that a level
// load resets and that had no chunk - AkyVMix01's fly-cheat switch, "all walls
// climbable" and running earthquake, AkyVMix02's reached checkpoints, the
// tightrope's balance counters, Evil Lara's "falling" flags, the far view set
// by flipeffect 159, an "Infinite" screen flash (355) and a running fog ramp or
// pulse (195/196/198), and since log 783 the free-climbing plugin's "left leg"
// byte, AkyVMix01's invulnerable enemy (item + 1) and AkyVMix03's five enemy
// bar sets as seven more words. Written only when something differs from the
// level-load state. All of it is this port's own state; the Windows engine
// skips the chunk, so a save carried there has none of it.
//   flags, checkpoint mask, quake type, quake intensity (2), start intensity (2),
//   frames left (2), tightrope OnCount | Off << 8, tightrope Fall | twins << 8,
//   far view sectors, flash counter, flash R | G << 8, flash B,
//   fog flags, fog from (2, float bits), fog to (2), fog period, fog tick (2),
//   free-climbing "left leg", invulnerable enemy + 1, five enemy bar sets,
//   tightrope OCB, tightrope "keys off" (log 832),
//   AkyVMix01's Baddy with infinite ammunition + 1 (log 934), its held mutant (5, log 935),
//   the turned camera (log 1250; TRNG saves the running turn or sway in 0x8007, the angle nowhere)
uint32_t NGWriteSmallPortState(uint32_t position) {
	NGAkyVMixSavedState aky;
	NGAkyVMixGetSavedState(&aky);
	// Log 1106: AkyVMix01's walls, earthquake and enemies go in TRNG's 0x8046 when its layout is
	// known; this chunk then keeps only the fly cheat (which the plugin does not save) and says so.
	const bool aky01_in_8046 = NGAky01PluginDataWritable();
	if (aky01_in_8046) {
		aky.flags &= (uint16_t)~(2 | 4 | 0x10 | 0x20);
		aky.quake_type = 0;
		aky.quake_intensity = aky.quake_start_intensity = aky.quake_frames_left = 0;
		aky.invulnerable_item = aky.infinite_ammo_item = -1;
	}
	uint16_t twins = NGTokyoSUGetEvilLaraFallingMask();
	const LARA_TIGHTROPE_EXTRASTATE &rope = lara_tightrope_extrastate;

	NGFogRampSavedState fog;
	NGGetFogRampSavedState(&fog);
	uint8_t far_view = NGGetFarViewOverride();
	uint16_t flash = (FlashFader & 1) ? (uint16_t)FlashFader : 0;

	// Log 1125: Plugin_Freeclimbing_Krystian's leg byte goes in TRNG's 0x8046 when its build is read; the word here
	// is then 0, which the reader leaves alone (it would otherwise undo the 0x8046 chunk read before it).
	uint16_t freeclimb = NGFreeclimbPluginDataWritable() ? 0 : NGFreeclimbGetSavedState();
	uint16_t invulnerable = (uint16_t)(aky.invulnerable_item + 1);
	uint16_t infinite_ammo = (uint16_t)(aky.infinite_ammo_item + 1);
	int32_t rage_mode = 0, rage_item = -1, rage_counter = 0;
	int16_t rage_time = 0;
	NGAkyVMix01GetMutantRage(&rage_mode, &rage_item, &rage_time, &rage_counter);
	if (aky01_in_8046) {
		rage_mode = 0;
		rage_time = 0;
		rage_counter = 0;
	}
	uint16_t bar_sets[5];
	bool any_bar_set = false;
	for (int32_t i = 0; i < 5; i++) {
		bar_sets[i] = NGAky03PluginDataWritable() ? 0 : NGAkyVMix03GetEnemyBarSet(i);   // in TRNG's 0x8046 since log 1105
		any_bar_set = any_bar_set || bar_sets[i] != 0;
	}

	if (!aky.flags && !aky.checkpoint_mask && !twins && !far_view && !flash && !(fog.flags & 1) &&
	        !rope.TightRopeOnCount && !rope.TightRopeOff && !rope.TightRopeFall && !rope.Ocb && !rope.NoKeys && !freeclimb && !invulnerable && !infinite_ammo && !rage_mode && !any_bar_set &&
	        !NGGetCameraTurn())
		return position;
	if (aky01_in_8046)
		aky.flags |= 0x40;

	NG_WRITE_16(ng_savegame_buffer, position, 41);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8464);
	NG_WRITE_16(ng_savegame_buffer, position, aky.flags);
	NG_WRITE_16(ng_savegame_buffer, position, aky.checkpoint_mask);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)aky.quake_type);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_intensity & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_intensity >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_start_intensity & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_start_intensity >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_frames_left & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)aky.quake_frames_left >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(rope.TightRopeOnCount | (rope.TightRopeOff << 8)));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(rope.TightRopeFall | ((twins & 0xff) << 8)));
	NG_WRITE_16(ng_savegame_buffer, position, far_view);
	NG_WRITE_16(ng_savegame_buffer, position, flash);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((FlashFadeR & 0xff) | ((FlashFadeG & 0xff) << 8)));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(FlashFadeB & 0xff));
	NG_WRITE_16(ng_savegame_buffer, position, (fog.flags & 1) ? fog.flags : 0);
	uint32_t from_bits = 0, to_bits = 0;
	memcpy(&from_bits, &fog.from, sizeof(from_bits));
	memcpy(&to_bits, &fog.to, sizeof(to_bits));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(from_bits & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(from_bits >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(to_bits & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(to_bits >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(fog.period > 0xffff ? 0xffff : fog.period));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)fog.tick & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)fog.tick >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, freeclimb);
	NG_WRITE_16(ng_savegame_buffer, position, invulnerable);
	for (int32_t i = 0; i < 5; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, bar_sets[i]);
	}
	// Log 832: the rope's OCB and its "keys off" byte.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)rope.Ocb);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)rope.NoKeys);
	// Log 934: AkyVMix01 flipeffect 548's Baddy with infinite ammunition, item + 1.
	NG_WRITE_16(ng_savegame_buffer, position, infinite_ammo);
	// Log 935: AkyVMix01 flipeffect 554's held mutant - mode, item + 1, the
	// time last asked for, the frames mode 2 has held him.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)rage_mode);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(rage_mode ? rage_item + 1 : 0));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)rage_time);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)rage_counter & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)rage_counter >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)NGGetCameraTurn());

	return position;
}

// T4Plus custom chunk 0x847B (log 1271): what AkyVMix01's flipeffects on objects keep - 555's
// places, 570's platforms, 539's MIP distances, 576's shatterable meshes, the OCBs and flags 556 /
// 573 - 575 changed - all of it, also what the plugin's own block in TRNG's 0x8046 carries (one
// place each) and what the plugin forgets. A count, then five words a record
// (NGAkyVMix01ObjectWords). In a file and in a hub's level block; the Windows engine skips it.
uint32_t NGWriteAkyVMix01Objects(uint32_t position, bool for_hub) {
	uint16_t words[1 + 5 * 1300];   // 584 alone can change 119 x 7 fields (log 1304)
	const int32_t n = NGAkyVMix01ObjectWords(words, (int32_t)(sizeof(words) / sizeof(words[0])), for_hub);
	if (n <= 0)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(n + 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x847B);
	for (int32_t i = 0; i < n; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, words[i]);
	}
	return position;
}

// T4Plus custom chunk 0x8473 (log 926): Plugin_AkyVMix01's sun mover
// (flipeffect 531) and its five pulsing-colour places (565). The plugin keeps
// both in its own level data, which TRNG saves with the game and clears at a
// level start; here they are this port's state, written only when something
// differs from a level start. The Windows engine skips the chunk.
//   sun flags, sun frames, speed x / y / z, position x / y / z (2 words each),
//   then per place: on, item, colour (2); since log 1266 flipeffect 524's move
//   behind them: flags | direction << 8, speed, step, target (2) - the reader
//   takes a chunk without them. Since log 1267, only when one of its triggers
//   has run, the colours behind that: whether the sun's was set, it (2), 525's
//   flag | running << 8, frames, counter, then for the sun, layer 1 and layer 2:
//   flag | mode << 8, phase | running << 8, from r | g << 8, from b | to r << 8,
//   to g | b << 8, the colour of the moment (3), speed, step, counter, total,
//   the ColorRGB id
#define NG_AKYVMIX01_LIGHT_WORDS 31
#define NG_AKYVMIX01_LIGHT_WORDS_1266 36
#define NG_AKYVMIX01_LIGHT_WORDS_1267 (NG_AKYVMIX01_LIGHT_WORDS_1266 + 6 + 3 * 13)
uint32_t NGWriteAkyVMix01Lights(uint32_t position) {
	NGAkyVMix01LightState state;
	if (NGAky01PluginDataWritable())   // in TRNG's 0x8046 since log 1106
		return position;
	if (!NGAkyVMix01GetLightState(&state))
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (state.colours ? NG_AKYVMIX01_LIGHT_WORDS_1267 : NG_AKYVMIX01_LIGHT_WORDS_1266) + 2);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8473);
	NG_WRITE_16(ng_savegame_buffer, position, state.sun_flags);
	NG_WRITE_16(ng_savegame_buffer, position, state.sun_frames);
	for (int32_t i = 0; i < 3; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.sun_speed[i]);
	}
	for (int32_t i = 0; i < 3; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)state.sun_pos[i] & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)state.sun_pos[i] >> 16));
	}
	for (int32_t i = 0; i < 5; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, state.pulse_active[i]);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.pulse_item[i]);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.pulse_colour[i] & 0xffff));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.pulse_colour[i] >> 16));
	}
	NG_WRITE_16(ng_savegame_buffer, position, state.axis_flags);
	NG_WRITE_16(ng_savegame_buffer, position, state.axis_speed);
	NG_WRITE_16(ng_savegame_buffer, position, state.axis_step);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)state.axis_target & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)((uint32_t)state.axis_target >> 16));
	if (!state.colours)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, state.sun_coloured);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.sun_colour & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.sun_colour >> 16));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(state.fade.flag | (state.fade.running ? 0x100 : 0)));
	NG_WRITE_16(ng_savegame_buffer, position, state.fade.frames);
	NG_WRITE_16(ng_savegame_buffer, position, state.fade.counter);
	for (const AkyVMix01ColourCycle &c : state.cycles) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(c.flag | (c.mode << 8)));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(c.phase | (c.running ? 0x100 : 0)));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(c.from[0] | (c.from[1] << 8)));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(c.from[2] | (c.to[0] << 8)));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(c.to[1] | (c.to[2] << 8)));
		for (int32_t i = 0; i < 3; i++) {
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c.now[i]);
		}
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c.speed);
		NG_WRITE_16(ng_savegame_buffer, position, c.step);
		NG_WRITE_16(ng_savegame_buffer, position, c.counter);
		NG_WRITE_16(ng_savegame_buffer, position, c.total);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)c.colour_id);
	}

	return position;
}

// T4Plus custom chunk 0x8440: the slots Lara's skin, joints, hair and shooting head come
// from. Until log 1247 flipeffects 99 / 105 put the donors' slots there and this was the
// whole outfit; since then they move the meshes themselves, as TRNG does, which chunk
// 0x846E holds, and only the skin's slot changes - to LARA's own, "her table is the
// truth" (NGRestoreLaraSkinSlots reads both). Always written: it is also what marks a
// block as the port's.
uint32_t NGWriteLaraSkinSlots(uint32_t position) {
	uint16_t skin = 0, joints = 0, hair = 0, scream = 0;
	NGGetLaraSkinSlots(&skin, &joints, &hair, &scream);

	NG_WRITE_16(ng_savegame_buffer, position, 6);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8440);
	NG_WRITE_16(ng_savegame_buffer, position, skin);
	NG_WRITE_16(ng_savegame_buffer, position, joints);
	NG_WRITE_16(ng_savegame_buffer, position, hair);
	NG_WRITE_16(ng_savegame_buffer, position, scream);

	return position;
}

// T4Plus custom chunk 0x8439: flipeffect 100's Lara mesh swaps (e.g. the red hat
// she wears to ride the flying horse). TRNG has its own SWAP_MESH chunk (0x8019)
// which this port still only skips; this records the source slot per mesh so a
// reload restores the same appearance instead of resetting Lara to normal.
uint32_t NGWriteLaraMeshSwaps(uint32_t position) {
	uint16_t used = 0;
	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		if (NGGetLaraMeshSourceSlot(i) != 0)
			used++;
	}

	if (!used)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8439);
	NG_WRITE_16(ng_savegame_buffer, position, used);

	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		int16_t slot = NGGetLaraMeshSourceSlot(i);
		if (!slot)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)slot);
	}

	return position;
}

// T4Plus custom chunk 0x843A: AddEffect attachments (ACTION 48/49). These are
// applied by triggers the player may already have walked past, so without this
// a save/load silently drops every attached light, halo, smoke and mist.
uint32_t NGWriteAddEffectAttachments(uint32_t position) {
	int32_t used = NGGetActiveAddEffectCount();
	if (!used)
		return position;

	// A runtime-spawned item (a flying coal bolt, >= level_items) is not
	// restored by the classic save, so its saved attachment would land on
	// whatever unrelated spawn later recycles the index. Since log 1252 one that
	// IS restored has its effect written, with the number it will have.
	int32_t kept = 0;
	for (int32_t i = 0; i < used; i++) {
		int16_t item = -1;
		uint8_t effect_id = 0;
		if (NGGetActiveAddEffect(i, &item, &effect_id) && sgSavedItemNumber(item) >= 0)
			kept++;
	}
	if (!kept)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + kept * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x843A);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)kept);

	for (int32_t i = 0; i < used; i++) {
		int16_t item = -1;
		uint8_t effect_id = 0;
		if (!NGGetActiveAddEffect(i, &item, &effect_id) || sgSavedItemNumber(item) < 0)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)sgSavedItemNumber(item));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)effect_id);
	}

	return position;
}

// T4Plus custom chunk 0x8476 (log 1203): the AddEffects on STATICS (actions 83 / 84) -
// size, id, count, then per effect the static's NGLE index, the effect id, the frames
// left (0xffff = until removed), and the emit / pause phase (byte 0) with its frame
// count (byte 1). The port's own saves restore them from here; TRNG's records in 0x8007
// (a negative item) are for the Windows original, which cannot name static 0.
uint32_t NGWriteStaticAddEffects(uint32_t position) {
	const int32_t used = NGGetActiveStaticAddEffectCount();
	if (!used)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 4));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8476);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)used);
	for (int32_t i = 0; i < used; i++) {
		int32_t static_id = 0;
		uint8_t effect_id = 0, pausing = 0, count = 0;
		uint16_t frames = 0xffff;
		NGGetActiveStaticAddEffect(i, &static_id, &effect_id, &frames, &pausing, &count);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)static_id);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)effect_id);
		NG_WRITE_16(ng_savegame_buffer, position, frames);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(pausing | (count << 8)));
	}
	return position;
}

// T4Plus custom chunk 0x8477 (log 1211): the speeches in progress (action 91) and the
// colours and positions of flipeffects 399-401 - the words of NGSpeechWriteSave. TRNG saves
// neither: a load there ends every speech, with its text left on the screen for good (its
// print record IS in 0x8007) and the rest of its commands never carried out. A savegame
// only: a speech does not outlive its level.
uint32_t NGWriteSpeech(uint32_t position) {
	uint16_t words[NG_SPEECH_SAVE_MAX_WORDS];
	const uint32_t count = NGSpeechWriteSave(words);
	if (!count)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(2 + count));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8477);
	for (uint32_t i = 0; i < count; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
		NG_WRITE_16(ng_savegame_buffer, position, words[i]);
	}
	return position;
}

// TRNG's own chunk 0x8044, the animations flipeffect 393 has exchanged (log 1241; writer 0x10067330, reader
// 0x100b2ad0): a count, then the script record's id and the slot of each, in the order it was done.
uint32_t NGWriteAnimSwaps(uint32_t position) {
	const int32_t count = NGAnimSwapCount();
	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 2));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8044);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (int32_t i = 0; i < count; i++) {
		uint16_t words[2];
		NGGetAnimSwap(i, words);
		NG_WRITE_16(ng_savegame_buffer, position, words[0]);
		NG_WRITE_16(ng_savegame_buffer, position, words[1]);
	}
	return position;
}

// T4Plus custom chunk 0x8479 (log 1244): the keys a CutScene= level still blocks, three 32-bit
// words (NG_CUTSCENE_LEVEL_SAVE). Only in such a level, in a file and in the level's hub block.
static uint32_t NGWriteCutsceneLevel(uint32_t position) {
	NG_CUTSCENE_LEVEL_SAVE cutscene;
	if (!NGCutsceneLevelForSave(&cutscene))
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, 8);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8479);
	NG_WRITE_32(ng_savegame_buffer, position, cutscene.keys);
	NG_WRITE_32(ng_savegame_buffer, position, cutscene.keys_timed);
	NG_WRITE_32(ng_savegame_buffer, position, cutscene.laras_keys);
	return position;
}

// T4Plus custom chunk 0x8478 (log 1237): the leading and the extra actor (action 87) and
// the actors with a basic collision (action 88) - leading, extra, a count, then (item,
// fall speed) pairs. TRNG saves the two roles only while a cutscene shot is on (0x804B)
// and the collision never. In a savegame and in a level's hub block.
uint32_t NGWriteCutsceneActors(uint32_t position) {
	uint16_t words[NG_CUTSCENE_ACTOR_SAVE_MAX_WORDS];
	const uint32_t count = NGCutsceneActorsWriteSave(words);
	if (!count)
		return position;
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(2 + count));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8478);
	for (uint32_t i = 0; i < count; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
		NG_WRITE_16(ng_savegame_buffer, position, words[i]);
	}
	return position;
}

// T4Plus custom chunk 0x8436: flipeffect 91 invulnerability countdown
// (-1 = until explicitly removed). Saving mid-sequence and reloading must
// not drop the protection, or the scripted fire kills Lara on the reload.
//
// Since 2026-08-04 the chunk also carries the (E) visual effect id and the
// current blink alpha (size 6 words instead of 4); the reader accepts both
// layouts, so older saves simply restore the protection without the visual -
// which is exactly what they showed when they were written.
uint32_t NGWriteLaraInvulnerability(uint32_t position) {
	int32_t frames = NGGetLaraInvulnerableFrames();
	if (!frames)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, 6);
	NG_WRITE_16(ng_savegame_buffer, position, 0x8436);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)frames);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)NGGetLaraInvulnerableEffect());
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)NGGetLaraInvulnerableAlpha());

	return position;
}

// T4Plus custom chunk 0x844D: organizer runtime state (enabled + tick), one
// entry per organizer whose state differs from the parse-time default.
//
// TRNG saves this in its own chunk 0x801E, written as well since log 1051 (above). Without
// persistence, a save made while an organizer is mid-run silently drops the
// pending appointments. That is not hypothetical: MatM's teleport crystal
// re-arms its F1/F2 keyboard triggers via organizer 217 ONE SECOND after each
// teleport, and a save made inside that window (teleport, then instant save)
// froze the keys disabled forever - the crystal deadlocked. "Is this state
// saved?" - it is now.
// TRNG's own chunk 0x801E (log 1051): 8 bytes per Organizer= record of the level,
// in the script's order - StrStatusOrganizer {enabled, next appointment, the time
// of the last one}. The time is CounterGame's, in frames with FO_TICK_TIME and in
// whole seconds without; the port counts the frames SINCE that time instead
// (current_tick, as the next pass will compare it). Written for every organizer,
// always, as TRNG does: 0x844D below holds only those that changed, so a finished
// FO_ENABLED organizer used to come back running from the port's own save too.
static bool NGOrganizerInTicks(const NG_LEVEL_RECORD_DATA *records, int32_t index) {
	return (records->organizer_table[index].record.flags & 0x04) != 0;
}

uint32_t NGWriteStatusOrganizer(uint32_t position) {
	const NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	const int32_t count = records ? (int32_t)records->organizer_count : 0;

	if (!count)
		return position;

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + count * 4));
	NG_WRITE_16(ng_savegame_buffer, position, 0x801E);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);

	for (int32_t i = 0; i < count; i++) {
		const int32_t record_id = records->organizer_table[i].record_id;
		NG_ORGANIZER_STATE state;
		if (record_id >= 0 && record_id < MAX_NG_ORGANIZERS)
			state = ng_organizer_states[record_id];

		// Below zero - the counter of a save from before 1051 starts at 0 - it
		// wraps, and TRNG's unsigned difference wraps back.
		int32_t start = 0;
		if (state.is_enabled || state.current_tick) {
			start = (int32_t)ng_game_counter + 1 - NGOrganizerElapsed(&state);
			if (!NGOrganizerInTicks(records, i))
				start = start >= 0 ? start / 30 : -((29 - start) / 30);
		}
		NG_WRITE_16(ng_savegame_buffer, position, state.is_enabled ? 1 : 0);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)state.next_appointment);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)start);
	}

	return position;
}

struct NG_STATUS_ORGANIZER {
	uint16_t enabled, next;
	uint32_t start;
};
static std::vector<NG_STATUS_ORGANIZER> ng_saved_organizers;   // 0x801E, until the counter is known
static std::vector<uint16_t> ng_organizers_from_844d;          // the record ids 0x844D has set

void NGOrganizersAfterLoad() {
	const NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	const size_t count = records ? (size_t)records->organizer_count : 0;

	if (!ng_saved_organizers.empty() && ng_saved_organizers.size() != count) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x801E holds %u organizers, the level has %u - they take their level-start state",
		      (uint32_t)ng_saved_organizers.size(), (uint32_t)count);
	} else {
		for (size_t i = 0; i < ng_saved_organizers.size(); i++) {
			const NG_STATUS_ORGANIZER &saved = ng_saved_organizers[i];
			const int32_t record_id = records->organizer_table[i].record_id;
			if (record_id < 0 || record_id >= MAX_NG_ORGANIZERS ||
			        std::find(ng_organizers_from_844d.begin(), ng_organizers_from_844d.end(), (uint16_t)record_id) != ng_organizers_from_844d.end())
				continue;

			NG_ORGANIZER_STATE *state = &ng_organizer_states[record_id];
			state->is_enabled = saved.enabled != 0;
			state->next_appointment = saved.next;
			if (saved.enabled) {
				const uint32_t unit = NGOrganizerInTicks(records, (int32_t)i) ? 1 : 30;
				const int32_t ticks = (int32_t)(ng_game_counter + 1 - saved.start * unit);
				state->current_tick = ticks > 0 ? ticks : 0;
			} else {
				state->current_tick = 0;
			}
		}
		if (!ng_saved_organizers.empty() && T4P_GETENV("T4P_DEBUG_ORGANIZER_INIT_TRACE")) {
			for (size_t i = 0; i < count; i++) {
				const int32_t record_id = records->organizer_table[i].record_id;
				fprintf(stderr, "ORGANIZER_RESTORED: counter=%u record_id=%d saved {%u, %u, %u} -> enabled=%d next=%d tick=%d\n",
				        ng_game_counter, record_id, ng_saved_organizers[i].enabled, ng_saved_organizers[i].next, ng_saved_organizers[i].start,
				        (int32_t)ng_organizer_states[record_id].is_enabled, ng_organizer_states[record_id].next_appointment,
				        ng_organizer_states[record_id].current_tick);
			}
			fflush(stderr);
		}
	}
	ng_saved_organizers.clear();
	ng_organizers_from_844d.clear();
}

uint32_t NGWriteOrganizerState(uint32_t position) {
	NG_LEVEL_RECORD_DATA* records = ng_levels[gfCurrentLevel].records;
	int32_t count = records ? (int32_t)records->organizer_count : 0;

	uint16_t changed = 0;
	for (int32_t i = 0; i < count; i++) {
		int32_t record_id = records->organizer_table[i].record_id;
		if (record_id < 0 || record_id >= MAX_NG_ORGANIZERS)
			continue;
		if (ng_organizer_states[record_id].is_enabled || ng_organizer_states[record_id].current_tick != 0 ||
		    ng_organizer_states[record_id].next_appointment != 0)
			changed++;
	}

	if (!changed)
		return position;

	// size + ident + count, then 5 words per entry. It was 4 before the organizer
	// gained its next_appointment index; the reader branches on this size so a
	// save written by the older build still loads (see the 0x844D case there).
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + changed * 5));
	NG_WRITE_16(ng_savegame_buffer, position, 0x844D);
	NG_WRITE_16(ng_savegame_buffer, position, changed);

	for (int32_t i = 0; i < count; i++) {
		int32_t record_id = records->organizer_table[i].record_id;
		if (record_id < 0 || record_id >= MAX_NG_ORGANIZERS)
			continue;
		if (!ng_organizer_states[record_id].is_enabled && ng_organizer_states[record_id].current_tick == 0 &&
		    ng_organizer_states[record_id].next_appointment == 0)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)record_id);
		NG_WRITE_16(ng_savegame_buffer, position, ng_organizer_states[record_id].is_enabled ? 1 : 0);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)NGOrganizerElapsed(&ng_organizer_states[record_id]));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)ng_organizer_states[record_id].next_appointment);
	}

	return position;
}

// T4Plus custom chunk 0x8437: the NG action 55/56/57 position slots. TRNG
// keeps these in its savegame memory, and this level teleports a flame
// emitter onto Lara's saved position, so a save between the store and the
// restore must not lose it. Only non-zero slots are written.
uint32_t NGWritePositionSlots(uint32_t position) {
	uint16_t used = 0;
	for (int32_t i = 0; i < NG_POSITION_SLOT_SAVE_COUNT; i++) {
		if (NGGetPositionSlot(i))
			used++;
	}
	if (!used)
		return position;

	// size + ident + count + 3 words per entry. The size word counted only
	// 1 + used*3 until 2026-08-05 - harmless while the chunk was always empty
	// (the per-frame position-slot reset guaranteed that), but the day the
	// reset was fixed, real entries appeared and the undersized word desynced
	// the whole chunk walk on load, silently dropping every chunk after this
	// one. The reader heals blocks written in that window.
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(3 + used * 3));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8437);
	NG_WRITE_16(ng_savegame_buffer, position, used);
	for (int32_t i = 0; i < NG_POSITION_SLOT_SAVE_COUNT; i++) {
		int32_t value = NGGetPositionSlot(i);
		if (!value)
			continue;
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)i);
		NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)value);
	}

	return position;
}

// ---------------------------------------------------------------------------
// The NG HUB. See the long comment in trng_savegame.h for what it is and where
// the real engine's version lives; this is the storage and the hooks.
//
// TRNG's StrBaseNG_Hub (log 1011): ten level slots used as a ring - TotHub of
// them in use, LastIndex the one written last - and the Lara block. Each block
// is held as TRNG holds it: the chunks, then two zero words (NGTAG_END_SEQUENCE
// twice), so it goes into chunk 0x8035 as it is and a Windows save's comes out
// as it is. `level` 0 marks a free slot (the TITLE level has no NG state).
// ---------------------------------------------------------------------------
struct NG_HUB_ENTRY {
	int32_t level;
	uint32_t size;      // bytes, even, the two closing zero words included
	uint8_t *data;
};

static NG_HUB_ENTRY ng_hub[MAX_NG_HUB_LEVELS];
static uint16_t ng_hub_total = 0;        // TRNG's TotHub
static uint16_t ng_hub_last_index = 0;   // TRNG's LastIndex
static NG_HUB_ENTRY ng_hub_lara;         // the Lara block (`level` unused)

// True while NGReadNGSavegameInfo() is reading a HUB block rather than a file's:
// 0x8007 then appends to the live list (TRNG reads the Lara block and the level
// block into one, ScansioneSavegameHeader), and the "written by the original
// engine" answer stays the one of the file the session was loaded from.
static bool ng_hub_block_reading = false;

// Lara's variable data from a Lara block (chunk 0x8036), merged after the level
// block as UnisciDatiVariabili does.
static bool ng_hub_lara_var_pending = false;
static uint32_t ng_hub_lara_keys = 0;
static uint32_t ng_hub_lara_status = 0;
static uint32_t ng_hub_lara_counter = 0;   // CounterGame (log 1051)
static uint16_t ng_hub_lara_features = 0;

static bool NGHubDebug() {
	return T4P_GETENV("T4P_DEBUG_NG_HUB") != NULL;
}

static void NGHubDropBlock(NG_HUB_ENTRY *entry) {
	if (entry->data) {
		SYSTEM_FREE(entry->data);
	}
	entry->data = NULL;
	entry->size = 0;
}

static NG_HUB_ENTRY *NGHubFind(int32_t level) {
	for (int32_t i = 0; i < MAX_NG_HUB_LEVELS; i++) {
		if (ng_hub[i].level == level && ng_hub[i].data) {
			return &ng_hub[i];
		}
	}
	return NULL;
}

// SalvataggioHubNg's choice of slot: the level's own, else the next unused one,
// else - all ten in use - the one after LastIndex.
static NG_HUB_ENTRY *NGHubClaim(int32_t level) {
	int32_t index = -1;
	for (int32_t i = 0; i < ng_hub_total && i < MAX_NG_HUB_LEVELS; i++) {
		if (ng_hub[i].level == level) {
			index = i;
			break;
		}
	}
	if (index == -1) {
		if (ng_hub_total < MAX_NG_HUB_LEVELS) {
			index = ng_hub_total++;
		} else {
			index = ng_hub_last_index + 1;
			if (index >= MAX_NG_HUB_LEVELS) {
				index = 0;
			}
			if (ng_hub[index].level > 0 && NGHubDebug()) {
				fprintf(stderr, "NGHUB: all ten slots in use - level %d's block gives way to level %d\n",
				        ng_hub[index].level, level);
				fflush(stderr);
			}
		}
	}
	ng_hub_last_index = (uint16_t)index;
	NGHubDropBlock(&ng_hub[index]);
	ng_hub[index].level = level;
	return &ng_hub[index];
}

// Copy `size` bytes of chunks into `entry` in TRNG's form: padded to a whole
// word, then the two closing zero words. TRNG counts a block in WORDS in one
// 16-bit word (StrMiniNG_Header.TotWords), so a block past 65535 words cannot
// be written in its form - dropped, with a log line naming it.
static bool NGHubKeepChunks(NG_HUB_ENTRY *entry, const uint8_t *chunks, uint32_t size, const char *what) {
	NGHubDropBlock(entry);
	const uint32_t padded = (size + 1) & ~1u;
	const uint32_t total = padded + 4;
	if (total / 2 > 0xffff) {
		NGLog(NG_LOG_TYPE_ERROR, "NG hub: %s is %u words, more than TRNG's hub can count (65535) - not kept", what, total / 2);
		return false;
	}
	entry->data = (uint8_t *)SYSTEM_MALLOC(total);
	if (!entry->data) {
		NGLog(NG_LOG_TYPE_ERROR, "NG hub: failed to allocate %u bytes for %s", total, what);
		return false;
	}
	memcpy(entry->data, chunks, size);
	memset(entry->data + size, 0, total - size);
	entry->size = total;
	return true;
}

// A block already in TRNG's form, `words` words of a file: kept whole, with
// the two closing zero words added only if it lacks them (TRNG's reader walks
// a block until a chunk of size 0 - without them it would run on).
static bool NGHubKeepTrngBlock(NG_HUB_ENTRY *entry, const uint8_t *block, uint32_t words, const char *what) {
	const uint32_t bytes = words * 2;
	const bool closed = bytes >= 4 && block[bytes - 1] == 0 && block[bytes - 2] == 0 &&
	                    block[bytes - 3] == 0 && block[bytes - 4] == 0;
	return NGHubKeepChunks(entry, block, closed ? bytes - 4 : bytes, what);
}

// CONVERT= (log 1292): a level's block as it is held (false: the hub has none for it), and another put
// in its place - same slot, the ring's counters untouched.
bool NGHubCopyBlock(int32_t level, std::vector<uint8_t>* out) {
	const NG_HUB_ENTRY* e = NGHubFind(level);
	if (!e)
		return false;
	out->assign(e->data, e->data + e->size);
	return true;
}

bool NGHubReplaceBlock(int32_t level, const uint8_t* data, uint32_t size) {
	NG_HUB_ENTRY* e = NGHubFind(level);
	// A level the ring had no block for (a save from before the port kept TRNG's half of a stored level):
	// it takes a slot as it would when Lara next left it.
	if (!e && size >= 4) {
		e = NGHubClaim(level);
		if (e) {
			e->data = (uint8_t*)SYSTEM_MALLOC(4);
			if (e->data)
				memset(e->data, 0, 4);
			e->size = 4;
		}
	}
	if (!e || !e->data || size < 4)
		return false;
	uint8_t* copy = (uint8_t*)SYSTEM_MALLOC(size);
	if (!copy)
		return false;
	memcpy(copy, data, size);
	SYSTEM_FREE(e->data);
	e->data = copy;
	e->size = size;
	return true;
}

// CONVERT= (log 1292): what the NG hub holds, a line per block - the level, its bytes and a sum of them.
void NGHubPrintState() {
	for (int32_t i = -1; i < MAX_NG_HUB_LEVELS; i++) {
		const NG_HUB_ENTRY* e = i < 0 ? &ng_hub_lara : &ng_hub[i];
		if (!e->data)
			continue;
		uint32_t sum = 0;
		for (uint32_t b = 0; b < e->size; b++)
			sum = sum * 31 + e->data[b];
		if (i < 0)
			printf("T4P_STATE hub ng lara bytes %u sum %08x\n", e->size, sum);
		else
			printf("T4P_STATE hub ng slot %d level %d bytes %u sum %08x\n", i, e->level, e->size, sum);
	}
	printf("T4P_STATE hub ng total %d last %d\n", (int32_t)ng_hub_total, (int32_t)ng_hub_last_index);
}

void NGHubReset() {
	for (int32_t i = 0; i < MAX_NG_HUB_LEVELS; i++) {
		NGHubDropBlock(&ng_hub[i]);
		ng_hub[i].level = 0;
	}
	NGHubDropBlock(&ng_hub_lara);
	ng_hub_total = 0;
	ng_hub_last_index = 0;
	// The port's lists of dropped flares and torches (log 925) are the third
	// part of a hub level and go with the other two - in a game without TRNG
	// too, where the loop above had nothing to drop.
	sgHubLightsReset();
	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: reset\n");
		fflush(stderr);
	}
}

void NGHubForgetLevel(int32_t level) {
	sgHubLightsForgetLevel(level);   // log 925; before the return below - a plain game has no NG entry
	NG_HUB_ENTRY *entry = (level > 0) ? NGHubFind(level) : NULL;
	if (!entry) {
		return;
	}
	// The slot stays counted in TotHub with level 0 - TRNG's search never
	// matches it, and a Windows engine reading the file sees the same.
	NGHubDropBlock(entry);
	entry->level = 0;
	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: forgot level %d (dropped from the classic hub table)\n", level);
		fflush(stderr);
	}
}

// The chunks of the block the writer has just put into ng_savegame_buffer:
// after the 'NG' word, up to where its chunks end (ng_block_chunks_end).
static uint32_t ng_block_chunks_end = 0;

// The hub's Lara block - what follows the player (FormattaHeaderSavegame with
// TestSoloLara), in TRNG's order: FMV flags, Lara's progressive records, the
// diary (0x8043), the global variables, Lara's variable data; then the port's own
// invulnerability (flipeffect 91) and weapons-off (flipeffect 107) chunks, which
// TRNG keeps as AZ_LARA_INVULNERABLE and SNG_DISABLE_WEAPONS of the same block.
static void NGWriteHubLaraBlock() {
	memset(ng_savegame_buffer, 0x00, MAX_NG_SAVEGAME_BUFFER_SIZE);
	uint32_t position = 0;
	NG_WRITE_16(ng_savegame_buffer, position, NGLE_START_SIGNATURE);
	position = NGWriteOldFMV(position);
	position = NGWritePluginChunks(position, false, true);   // the plugins' GLOBAL data (logs 1103, 1104)
	position = NGWriteProgressiveActions(position, NG_BLOCK_HUB_LARA);
	position = NGWriteDiaries(position);
	position = NGWriteGlobalVariables(position);
	position = NGWriteVariableData(position, NG_BLOCK_HUB_LARA);
	position = NGWriteLaraInvulnerability(position);
	position = NGWriteLaraWeaponsDisabled(position);
	ng_block_chunks_end = position;
	ng_savegame_buffer_size = 0;
}

void NGHubStoreLevel(int32_t level) {
	if (!get_game_mod_global_info()->trng_savegames || level <= 0) {
		return;
	}

	// GT_BEFORE_SAVING_VARIABLES (type 30, log 1199): TRNG's hub store (SalvataggioHubNg,
	// 1.3.0.7 0x10068d76) fires it with the level being left before it fills the hub.
	// Not by a conversion (CONVERT=, log 1292): Lara left this level months ago, and what the trigger did
	// then is in the block being read and stored again.
	if (!T4PConvertRuns())
		NGDetectedGlobalTriggerEvent(GT_BEFORE_SAVING_VARIABLES, level, false);

	// The writer owns ng_savegame_buffer. Nothing else is using it here - a
	// level transition is not inside a save or a load - but leave the shared
	// size at 0 afterwards so NGIsNGSavegame() never reports a hub block as if
	// it were a savegame's own NG block.
	NGWriteNGSavegameInfo(true);
	NG_HUB_ENTRY *entry = NGHubClaim(level);
	if (!NGHubKeepChunks(entry, (const uint8_t *)ng_savegame_buffer + 2, ng_block_chunks_end - 2, "a level block")) {
		entry->level = 0;
	}

	NGWriteHubLaraBlock();
	NGHubKeepChunks(&ng_hub_lara, (const uint8_t *)ng_savegame_buffer + 2, ng_block_chunks_end - 2, "the Lara block");
	ng_savegame_buffer_size = 0;

	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: stored level %d, %u bytes (slot %d of %d), Lara block %u bytes\n", level,
		        entry->size, (int32_t)(entry - ng_hub), (int32_t)ng_hub_total, ng_hub_lara.size);
		fflush(stderr);
	}
}

// Read one block in TRNG's form through the file reader: the 'NG' word in
// front, zeros behind (the reader stops at the first chunk of size 0).
static void NGHubApplyBlock(const NG_HUB_ENTRY *entry) {
	if (2 + entry->size + 8 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "NG hub: a block of %u bytes does not fit the NG buffer", entry->size);
		return;
	}
	uint32_t position = 0;
	NG_WRITE_16(ng_savegame_buffer, position, NGLE_START_SIGNATURE);
	memcpy(&ng_savegame_buffer[position], entry->data, entry->size);
	memset(&ng_savegame_buffer[position + entry->size], 0, 8);
	ng_savegame_buffer_size = position + entry->size + 8;
	ng_hub_block_reading = true;
	NGReadNGSavegameInfo();
	ng_hub_block_reading = false;
	ng_savegame_buffer_size = 0;
}

bool NGHubRestoreLevel(int32_t level, bool with_level_block) {
	if (!get_game_mod_global_info()->trng_savegames || level <= 0) {
		return false;
	}

	ng_hub_lara_var_pending = false;

	// TRNG's level start (zPatchesTomb4 ~3675): the Lara block when there is
	// one, then the level's own block, then UnisciDatiVariabili.
	if (ng_hub_lara.data) {
		NGHubApplyBlock(&ng_hub_lara);
		if (NGHubDebug()) {
			fprintf(stderr, "NGHUB: applied the Lara block, %u bytes, entering level %d\n", ng_hub_lara.size, level);
			fflush(stderr);
		}
	}

	NG_HUB_ENTRY *entry = with_level_block ? NGHubFind(level) : NULL;
	if (entry) {
		NGHubApplyBlock(entry);
		NGCutsceneCameraAfterLoad();   // log 930 - as sgRestoreGame does after its own read
		NGObjectMeshSwapsAfterLoad();   // log 931 - action 92's exchanges, the same
		NGPopupImageAfterLoad();        // log 1015 - the pop-up image, the same (TestHubLevel)
		if (NGHubDebug()) {
			fprintf(stderr, "NGHUB: restored level %d, %u bytes\n", level, entry->size);
			fflush(stderr);
		}
	} else if (with_level_block && NGHubDebug()) {
		fprintf(stderr, "NGHUB: nothing stored for level %d\n", level);
		fflush(stderr);
	}

	// UnisciDatiVariabili: KeysToStop and CounterGame are Lara's, StatusNG and
	// TestDisableFeatures are OR-ed with hers. The level block holds zeros there.
	if (ng_hub_lara_var_pending) {
		ng_input_to_disable = ng_hub_lara_keys;
		ng_game_counter = ng_hub_lara_counter;
		if (ng_hub_lara_status & NG_SNG_INFINITE_AIR) {
			ng_lara_infinite_air = true;
		}
		if (ng_hub_lara_status & NG_SNG_IMMORTAL_LARA) {
			NGTypedCheatSetGodsMarker(true);
		}
		NGRestoreStatusNG(ng_hub_lara_status);
		ng_disabled_skills |= ng_hub_lara_features;
		ng_hub_lara_var_pending = false;
	}

	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: entering level %d - Global Alfa %d, diary pages:", level, ng_global_alfa);
		for (int32_t d = 0; d < MAX_NG_DIARIES; d++) {
			if (NGGetDiaryEntryCount(d) > 0 || NGGetDiaryFirstWord(d) != 0xffff) {
				fprintf(stderr, " diary %d = %d (opens on %#06x)", d + 1, NGGetDiaryEntryCount(d), NGGetDiaryFirstWord(d));
			}
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}

	NGOrganizersAfterLoad();   // chunk 0x801E, by the counter just merged (log 1051)

	// The entry stays in its slot, as in TRNG: leaving this level again
	// overwrites it, and nothing reads it while the level is the live one.
	return entry != NULL;
}

// Chunk 0x8035, NGTAG_NG_HUB_HEADERS, in TRNG's layout (Tomb_NextGeneration.cpp
// ~32420): TotHub, LastIndex, the Lara block's word count and words, then all
// ten slots as {level, word count, words}. The size always takes the extended
// two-word form. Written into every TRNG savegame - empty it is the 23 zero
// words every Windows save holds.
uint32_t NGHubWriteChunk(uint32_t position) {
	uint32_t payload_words = 3 + ng_hub_lara.size / 2;
	for (int32_t i = 0; i < MAX_NG_HUB_LEVELS; i++) {
		payload_words += 2 + ng_hub[i].size / 2;
	}
	const uint32_t size_words = 3 + payload_words;

	if (position + (size_t)size_words * 2 + 16 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "NGHubWriteChunk: the hub (%u words) does not fit the NG block - saving it empty", payload_words);
		NG_WRITE_16(ng_savegame_buffer, position, 0x8000);
		NG_WRITE_16(ng_savegame_buffer, position, 3 + 23);
		NG_WRITE_16(ng_savegame_buffer, position, 0x8035);
		for (int32_t i = 0; i < 23; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
			NG_WRITE_16(ng_savegame_buffer, position, 0);
		}
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(0x8000 | (size_words >> 16)));
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(size_words & 0xffff));
	NG_WRITE_16(ng_savegame_buffer, position, 0x8035);
	NG_WRITE_16(ng_savegame_buffer, position, ng_hub_total);
	NG_WRITE_16(ng_savegame_buffer, position, ng_hub_last_index);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(ng_hub_lara.size / 2));
	if (ng_hub_lara.size) {
		memcpy(&ng_savegame_buffer[position], ng_hub_lara.data, ng_hub_lara.size);
		position += ng_hub_lara.size;
	}
	for (int32_t i = 0; i < MAX_NG_HUB_LEVELS; i++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(ng_hub[i].data ? ng_hub[i].level : 0));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(ng_hub[i].size / 2));
		if (ng_hub[i].size) {
			memcpy(&ng_savegame_buffer[position], ng_hub[i].data, ng_hub[i].size);
			position += ng_hub[i].size;
		}
	}

	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: wrote chunk 0x8035, TotHub %u, LastIndex %u, Lara block %u words, %u words in all\n",
		        ng_hub_total, ng_hub_last_index, ng_hub_lara.size / 2, size_words);
		fflush(stderr);
	}

	return position;
}

// The read half of 0x8035 - a Windows save's or ours. It copies out of the very
// buffer the chunk switch is walking, so every block is lifted into its own
// allocation first. Every count is the FILE's: a block that runs past the
// chunk ends the read there.
static void NGHubReadTrngChunk(size_t offset, size_t chunk_end) {
	if (offset + 6 > chunk_end) {
		return;
	}
	const uint16_t total = NG_READ_16(ng_savegame_buffer, offset);
	const uint16_t last_index = NG_READ_16(ng_savegame_buffer, offset);
	const uint32_t lara_words = NG_READ_16(ng_savegame_buffer, offset);
	if (offset + (size_t)lara_words * 2 > chunk_end) {
		NGLog(NG_LOG_TYPE_ERROR, "NG hub: chunk 0x8035's Lara block (%u words) runs past the chunk", lara_words);
		return;
	}
	NGHubDropBlock(&ng_hub_lara);
	if (lara_words > 2) {
		NGHubKeepTrngBlock(&ng_hub_lara, (const uint8_t *)&ng_savegame_buffer[offset], lara_words, "the Lara block");
	}
	offset += (size_t)lara_words * 2;
	ng_hub_total = total < MAX_NG_HUB_LEVELS ? total : MAX_NG_HUB_LEVELS;
	ng_hub_last_index = last_index < MAX_NG_HUB_LEVELS ? last_index : 0;
	int32_t kept = 0;
	for (int32_t i = 0; i < MAX_NG_HUB_LEVELS; i++) {
		if (offset + 4 > chunk_end) {
			NGLog(NG_LOG_TYPE_ERROR, "NG hub: chunk 0x8035 ends at slot %d of 10", i);
			break;
		}
		const int32_t level = NG_READ_16(ng_savegame_buffer, offset);
		const uint32_t words = NG_READ_16(ng_savegame_buffer, offset);
		if (offset + (size_t)words * 2 > chunk_end) {
			NGLog(NG_LOG_TYPE_ERROR, "NG hub: chunk 0x8035 slot %d (level %d, %u words) runs past the chunk", i, level, words);
			break;
		}
		NGHubDropBlock(&ng_hub[i]);
		ng_hub[i].level = 0;
		// A block is its chunks and the two closing zero words; less than that
		// is an empty slot.
		if (level > 0 && words > 2 &&
		    NGHubKeepTrngBlock(&ng_hub[i], (const uint8_t *)&ng_savegame_buffer[offset], words, "a level block")) {
			ng_hub[i].level = level;
			kept++;
		}
		offset += (size_t)words * 2;
	}
	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: read chunk 0x8035, TotHub %u, LastIndex %u, Lara block %u words, %d level blocks\n",
		        total, last_index, lara_words, kept);
		fflush(stderr);
	}
}

#if T4P_LEGACY_SAVES
// The read half of the port's own chunk 0x8461 (logs 559-1010), kept for the
// saves written with it: each entry is a whole NG block in the file's form ('NG'
// word, chunks, terminator, a 0x8024 trailer perhaps). It becomes a level block
// in TRNG's form, without the chunks that follow the player (0x8004, 0x8038,
// 0x8442, 0x8436, 0x8441) - the Lara block carries those once a level has
// been left.
static void NGHubReadLegacyChunk(size_t *offset) {
	uint16_t entries = NG_READ_16(ng_savegame_buffer, *offset);

	for (int32_t i = 0; i < (int32_t)entries; i++) {
		int32_t level = (int32_t)NG_READ_16(ng_savegame_buffer, *offset);
		uint32_t size = NG_READ_32(ng_savegame_buffer, *offset);

		if (size == 0 || *offset + size > ng_savegame_buffer_size) {
			NGLog(NG_LOG_TYPE_ERROR, "NG hub: chunk 0x8461 entry %d (level %d) has an impossible size %u", i, level, size);
			return;
		}

		const uint8_t *block = (const uint8_t *)&ng_savegame_buffer[*offset];
		static uint8_t filtered[MAX_NG_SAVEGAME_BUFFER_SIZE / 4];
		uint32_t kept = 0;
		uint32_t at = 2;   // after the 'NG' word
		while (at + 4 <= size) {
			uint32_t words = block[at] | (block[at + 1] << 8);
			uint32_t head = 2;
			if (words & 0x8000) {
				words = ((words & 0x7fff) << 16) | (block[at + 2] | (block[at + 3] << 8));
				head = 4;
			}
			if (words == 0 || at + head + 2 > size) {
				break;
			}
			const uint16_t type = block[at + head] | (block[at + head + 1] << 8);
			const uint32_t bytes = NGChunkWords(type, words) * 2;   // log 1098: the mis-sized bars
			if (type == 0 || at + bytes > size) {
				break;
			}
			const bool laras = type == 0x8004 || type == 0x8038 || type == 0x8442 || type == 0x8436 || type == 0x8441;
			if (!laras && type != 0x8024 && kept + bytes <= sizeof(filtered)) {
				memcpy(&filtered[kept], &block[at], bytes);
				kept += bytes;
			}
			at += bytes;
		}
		if (level > 0) {
			NG_HUB_ENTRY *entry = NGHubClaim(level);
			if (!NGHubKeepChunks(entry, filtered, kept, "a level block of chunk 0x8461")) {
				entry->level = 0;
			}
		}
		*offset += (size + 1) & ~(size_t)1;
	}
	if (NGHubDebug()) {
		fprintf(stderr, "NGHUB: read the port's old chunk 0x8461, %u levels\n", entries);
		fflush(stderr);
	}
}
#endif

// T4Plus custom chunk 0x8472 (log 925): the flares and burning torches the
// player left lying in the hub's OTHER levels (savegame.h has the why). Per
// level: its number and a count; per item 15 words - type (0 flare, 1 torch, 2 an
// inventory item NG action 97 laid down, whose last 32 bits are its slot - log 1246),
// x, y, z (32 bits each), the three rotations, room, speed, fall speed, and 32
// bits of the flare's age or the torch's flame. Numbers only, so nothing here
// depends on a compiler's layout. Written to a file and never into a hub block:
// like 0x8461 it is about the levels the player is not in. The Windows engine
// skips it and so loses the items, which is what it does with them anyway.
#define NG_HUB_LIGHT_WORDS 15

// How many of a level's list belong into 0x8472: all but the objects of action 102.
static int32_t NGHubPlainLights(int32_t level) {
	int32_t n = 0;
	const SG_HUB_LIGHT *list = sgHubLightsOf(level);
	for (int32_t i = 0; i < sgHubLightsCount(level); i++) {
		n += list[i].type != SG_MADE_OBJECT;
	}
	return n;
}

static uint32_t NGWriteHubLights(uint32_t position) {
	uint32_t levels = 0, lights = 0;
	for (int32_t level = 1; level < SG_HUB_LIGHT_LEVELS; level++) {
		const int32_t n = NGHubPlainLights(level);
		if (n > 0) {
			levels++;
			lights += (uint32_t)n;
		}
	}

	if (!levels) {
		return position;
	}

	// size + ident + level count, then the levels. Past 0x7fff words the size
	// takes the extended two-word form (as 0x8460 / 0x8461).
	uint32_t size_words = 3 + levels * 2 + lights * NG_HUB_LIGHT_WORDS;
	const bool extended = size_words > 0x7fff;
	if (extended) {
		size_words++;
	}

	if (position + (size_t)size_words * 2 + 16 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "NGWriteHubLights: %u dropped flares / torches do not fit the NG block - saving without them",
		      lights);
		return position;
	}

	if (extended) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(0x8000 | (size_words >> 16)));
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)(size_words & 0xffff));
	} else {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)size_words);
	}
	NG_WRITE_16(ng_savegame_buffer, position, 0x8472);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)levels);

	for (int32_t level = 1; level < SG_HUB_LIGHT_LEVELS; level++) {
		const int32_t n = NGHubPlainLights(level);
		if (n <= 0) {
			continue;
		}
		const SG_HUB_LIGHT *list = sgHubLightsOf(level);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)level);
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)n);
		for (int32_t i = 0; i < sgHubLightsCount(level); i++) {
			if (list[i].type == SG_MADE_OBJECT) {   // chunk 0x847A
				continue;
			}
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].type);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)list[i].pos.x_pos);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)list[i].pos.y_pos);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)list[i].pos.z_pos);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].pos.x_rot);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].pos.y_rot);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].pos.z_rot);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].room_number);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].speed);
			NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)list[i].fallspeed);
			NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)list[i].value);
		}
	}

	if (T4P_GETENV("T4P_DEBUG_HUB_LIGHTS")) {
		fprintf(stderr, "HUB_LIGHTS: wrote chunk 0x8472, %u levels, %u dropped flares / torches\n", levels, lights);
		fflush(stderr);
	}

	return position;
}

// T4Plus custom chunk 0x847A (log 1252): what action 102 turned something into. A count, then per object 34 words: the
// level it is in - 0 = the level being saved -, its place among that level's things made during play, then place, room and
// speeds as in 0x8472, its slot, and what TRNG's record of it holds (SG_MADE_STATE: numbers only, field by field).
// For the level being saved the classic area has TRNG's own record of it, and only the two values that one
// leaves out - its OCB and how far a body has faded - are taken from here. The Windows engine skips the chunk.
#define NG_MADE_OBJECT_WORDS 34
static_assert(NG_MADE_OBJECT_WORDS == 2 + 14 + SG_MADE_WORDS, "chunk 0x847A");

static uint32_t NGWriteMadeObject(uint32_t position, int32_t level, int32_t index, const SG_HUB_LIGHT &light) {
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)level);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)index);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)light.pos.x_pos);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)light.pos.y_pos);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)light.pos.z_pos);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.pos.x_rot);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.pos.y_rot);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.pos.z_rot);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.room_number);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.speed);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.fallspeed);
	NG_WRITE_32(ng_savegame_buffer, position, (uint32_t)light.value);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.hit_points);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.timer);
	NG_WRITE_16(ng_savegame_buffer, position, light.made.flags);
	NG_WRITE_32(ng_savegame_buffer, position, light.made.bits);
	NG_WRITE_32(ng_savegame_buffer, position, light.made.mesh_bits);
	for (int32_t k = 0; k < 4; k++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.item_flags[k]);
	}
	for (int32_t k = 0; k < 5; k++) {
		NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.anim[k]);
	}
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.ocb);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)light.made.after_death);
	return position;
}

static uint32_t NGWriteMadeObjects(uint32_t position) {
	static std::vector<SG_HUB_LIGHT> here;
	sgMadeObjectsCollect(here);
	uint32_t count = 0;
	for (const SG_HUB_LIGHT &light : here) {
		count += light.type == SG_MADE_OBJECT;
	}
	for (int32_t level = 1; level < SG_HUB_LIGHT_LEVELS; level++) {
		count += (uint32_t)(sgHubLightsCount(level) - NGHubPlainLights(level));
	}
	if (!count) {
		return position;
	}
	const uint32_t size_words = 3 + count * NG_MADE_OBJECT_WORDS;
	if (size_words > 0x7fff || position + (size_t)size_words * 2 + 16 >= MAX_NG_SAVEGAME_BUFFER_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "NGWriteMadeObjects: %u transformed objects do not fit the NG block - those of the other levels are lost", count);
		return position;
	}

	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)size_words);
	NG_WRITE_16(ng_savegame_buffer, position, 0x847A);
	NG_WRITE_16(ng_savegame_buffer, position, (uint16_t)count);
	for (size_t i = 0; i < here.size(); i++) {
		if (here[i].type == SG_MADE_OBJECT) {
			position = NGWriteMadeObject(position, 0, (int32_t)i, here[i]);
		}
	}
	for (int32_t level = 1; level < SG_HUB_LIGHT_LEVELS; level++) {
		const SG_HUB_LIGHT *list = sgHubLightsOf(level);
		for (int32_t i = 0; i < sgHubLightsCount(level); i++) {
			if (list[i].type == SG_MADE_OBJECT) {
				position = NGWriteMadeObject(position, level, i, list[i]);
			}
		}
	}
	return position;
}

// The savegame of a game WITHOUT TRNG (log 925). Such a file is the classic area
// and nothing else, and stays exactly that while the port has nothing of its own
// to say. When it has - today only chunk 0x8472 - the file gets a block in the
// NG form behind the classic area: the signature, the port's chunks, the
// terminator and the footer, so the one reader finds it the one way
// (NGReadNGSavegameBuffer, ReadLegacySavegameStruct). No TRNG chunk is in it and
// the game's own engine, which reads a fixed number of bytes, never gets that far.
void NGWritePrivateSavegameInfo() {
	ng_savegame_buffer_size = 0;

	uint32_t position = 0;
	NG_WRITE_16(ng_savegame_buffer, position, NGLE_START_SIGNATURE);

	const uint32_t chunks_start = position;
	position = NGWriteHubLights(position);
	if (position == chunks_start) {
		return;
	}

	NG_WRITE_32(ng_savegame_buffer, position, 0);
	NG_WRITE_32(ng_savegame_buffer, position, NGLE_END_SIGNATURE);
	const uint32_t footer = position + sizeof(uint32_t);
	NG_WRITE_32(ng_savegame_buffer, position, footer);
	ng_savegame_buffer_size = position;
}

void NGWriteNGSavegameInfo(bool for_hub) {
	// GT_BEFORE_SAVING_VARIABLES (type 30, log 1199): TRNG 1.3.0.7 0x100cd9c6
	// (SalvaNGHeaderSavegame, a savegame or backgame file) fires it with the level now,
	// before it gathers the variables and formats its chunks - after the classic area,
	// as here. The hub's own firing is in NGHubStoreLevel.
	if (!for_hub)
		NGDetectedGlobalTriggerEvent(GT_BEFORE_SAVING_VARIABLES, gfCurrentLevel, false);
	memset(ng_savegame_buffer, 0x00, MAX_NG_SAVEGAME_BUFFER_SIZE);
	ng_savegame_buffer_size = 0;
	const NGBlockKind kind = for_hub ? NG_BLOCK_HUB_LEVEL : NG_BLOCK_FILE;

	NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, NGLE_START_SIGNATURE);

	// A hub LEVEL block leaves out what follows the player - the FMV flags,
	// Lara's progressive records, the global variables, the diary, Lara's
	// variable data, her invulnerability and weapons-off - which go into the
	// hub's Lara block instead (NGWriteHubLaraBlock; log 1011).
	ng_savegame_buffer_size = NGWriteOldFlipeffects(ng_savegame_buffer_size);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteOldFMV(ng_savegame_buffer_size);
		NGCinvCountSave();   // the plugin counts a save before its save screen writes it (log 1103)
	}
	// TRNG writes the plugins' chunks 0x8046 right after its 0x8015 (log 1103).
	ng_savegame_buffer_size = NGWritePluginChunks(ng_savegame_buffer_size, true, !for_hub);
	ng_savegame_buffer_size = NGWriteCoordinates(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteProgressiveActions(ng_savegame_buffer_size, kind);
	ng_savegame_buffer_size = NGWritePrintStringStyle(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteOldActions(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteOldConditions(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteHiddenRoomsOff(ng_savegame_buffer_size);   // 0x8013, TRNG's (log 1242)
	ng_savegame_buffer_size = NGWriteVariableData(ng_savegame_buffer_size, kind);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteGlobalVariables(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteGlobalTriggerState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteElevators(ng_savegame_buffer_size);   // 0x8012, TRNG's (log 1053)
	ng_savegame_buffer_size = NGWriteMeshSwaps(ng_savegame_buffer_size);   // 0x8019, TRNG's (log 1053)
	// TRNG's own order: 0x801A, 0x8014, 0x8011 (a level's hub block is no file).
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteTamperCopy(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteRoomFlags(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteWeatherIntensity(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteOCBItems(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteLocalVariables(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteFrozenItems(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteNoCollItems(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteChangedStatics(ng_savegame_buffer_size);

	ng_savegame_buffer_size = NGWriteFlipmapAlternation(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteDamageBarState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteColdBarState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix02Variables(ng_savegame_buffer_size, for_hub);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteLaraInvulnerability(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteStatusOrganizer(ng_savegame_buffer_size);   // 0x801E, TRNG's (log 1051)
	ng_savegame_buffer_size = NGWriteOrganizerState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWritePositionSlots(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix02Panels(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteSmallPortState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix01Lights(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix01Objects(ng_savegame_buffer_size, for_hub);   // 0x847B (log 1271)
	{
		// T4Plus custom chunk 0x8467 (log 748): the earthquake of FLEP's "Quake
		// camera" - strength (2 words), centre item, on/off. Written only when it
		// differs from the level-load state, and only where the plugin's own data
		// in TRNG's chunk 0x8046 does not carry it (since log 1108 it does in every
		// game whose patches.dll saves it; since log 1127 FlexiblePatcher's does).
		int32_t strength, status;
		int16_t quake_item;
		NGFlepQuakeGetState(&strength, &quake_item, &status);
		if ((strength != -66 || quake_item != -1 || status) && !NGFlepPluginDataCarriesQuake() && !NGFlexPatcherDataWritable()) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 6);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8467);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)((uint32_t)strength & 0xffff));
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)((uint32_t)strength >> 16));
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)quake_item);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)status);
		}
	}
	ng_savegame_buffer_size = NGWriteParticleSystem(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix02SpriteOverlays(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix02LensDrops(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAkyVMix03SoundSlots(ng_savegame_buffer_size);
	{
		// T4Plus custom chunk 0x8471 (log 896): Plugin_AkyVMix03's enemy bar
		// sets - what the plugin saves of them in its Local block that is not
		// script data (flags, the records the copies came from, the bar code,
		// the sound, the pulse / blink counters). After 0x8464, whose five set
		// ids it supersedes on a load. Written only when a set is in use.
		bool any = false;
		for (int32_t i = 0; i < NG_AKYVMIX03_BAR_SETS && !NGAky03PluginDataWritable(); i++) {   // 0x8046 since log 1105
			any = any || !NGAkyVMix03EnemyBarStateIsDefault(i);
		}
		if (any) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 3 + NG_AKYVMIX03_BAR_SETS * NG_AKYVMIX03_BAR_SAVE_WORDS);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8471);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, NG_AKYVMIX03_BAR_SETS);
			for (int32_t i = 0; i < NG_AKYVMIX03_BAR_SETS; i++) {
				uint16_t words[NG_AKYVMIX03_BAR_SAVE_WORDS];
				NGAkyVMix03GetEnemyBarState(i, words);
				for (int32_t w = 0; w < NG_AKYVMIX03_BAR_SAVE_WORDS; w++) {
					NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, words[w]);
				}
			}
		}
	}
	ng_savegame_buffer_size = NGWriteItemThaws(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteInfiniteCameraLock(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteShowSprites(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteSubtitleSlots(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteScriptKilledSlots(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteStaticRotations(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteItemRotations(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteStaticColors(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAnimRangeStatus(ng_savegame_buffer_size);   // 0x8030, TRNG's (log 1012)
	ng_savegame_buffer_size = NGWriteWeatherState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteItemMovement(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteCreatureEnemies(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteItemProfileMovement(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteCinvSelectedItem(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteCinvUsedItem(ng_savegame_buffer_size);   // 0x8474 (log 983)
	ng_savegame_buffer_size = NGWriteSetCamera(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteAnimSwaps(ng_savegame_buffer_size);   // 0x8044, TRNG's (log 1241)
	ng_savegame_buffer_size = NGWriteObjectMeshSwaps(ng_savegame_buffer_size);   // 0x8045 (action 92)
	ng_savegame_buffer_size = NGWriteSingleMeshSwaps(ng_savegame_buffer_size);   // 0x804F (419 - 421, log 1247)
	ng_savegame_buffer_size = NGWriteSlotScales(ng_savegame_buffer_size);   // 0x8051 (98 - 101 and 437, log 1251)
	ng_savegame_buffer_size = NGWriteFish(ng_savegame_buffer_size);   // 0x803E, before 0x803F as TRNG has it
	ng_savegame_buffer_size = NGWriteCutsceneCamera(ng_savegame_buffer_size);   // 0x804B, 0x804A
	ng_savegame_buffer_size = NGWriteCutsceneActors(ng_savegame_buffer_size);   // 0x8478 (log 1237)
	ng_savegame_buffer_size = NGWriteCutsceneLevel(ng_savegame_buffer_size);   // 0x8479 (log 1244)
	ng_savegame_buffer_size = NGWriteTriggerGroupFlags(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteLocusts(ng_savegame_buffer_size);   // 0x803B, after 0x803F as TRNG has it
	// A hub block is state, not a snapshot of a moment: the picture belongs to
	// the save the player took, and copying ~900 KB of it into every level's
	// hub slot would multiply a Mists of Avalon savegame by the number of
	// levels visited.
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteInnerScreenshot(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteStaticMovement(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteItemFadeOverrides(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteTokyoSUHitPoints(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteLostSavePositions(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteScaleItems(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteKittenLevelTotals(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteMineCartState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteKayakState(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteTemporaryFreeHands(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteHorizonMeshSwaps(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteSlotMeshSwaps(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteSkinBackupSlots(ng_savegame_buffer_size);   // after 0x844A / 0x844E, before 0x8440
	ng_savegame_buffer_size = NGWriteCraneFallingItems(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteTextBlink(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteLaraMeshSwaps(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteLaraSkinSlots(ng_savegame_buffer_size);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteLaraWeaponsDisabled(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteKeypadLastValue(ng_savegame_buffer_size);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteDiaries(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteAddEffectAttachments(ng_savegame_buffer_size);
	ng_savegame_buffer_size = NGWriteStaticAddEffects(ng_savegame_buffer_size);
	if (!for_hub) {
		ng_savegame_buffer_size = NGWriteSpeech(ng_savegame_buffer_size);
	}
	ng_savegame_buffer_size = NGWriteElevatorState(ng_savegame_buffer_size);

	// T4Plus custom chunk 0x8465 (log 724): ClassicInventory's compass / Load /
	// Save quantities, three words. The plugin's GLOBAL save data, so it goes
	// into a savegame only - a hub block restored on re-entering a level must
	// not bring back that level's old values. Written when one is not 1.
	if (!for_hub && !NGCinvPluginDataWritable()) {   // in TRNG's 0x8046 since log 1103
		int32_t qty[3];
		if (NGCinvGetPrivateQtys(qty)) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 5);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8465);
			for (int32_t i = 0; i < 3; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
				NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)(qty[i] > 0xffff ? 0xffff : qty[i]));
			}
		}
	}

	// T4Plus custom chunk 0x8466 (log 730): the quantities of ClassicInventory's
	// plugin-made items (CINV_ITEM_NEW1.., Shadow of Darkness' passport), one
	// word each. The plugin's GLOBAL save data like 0x8465, so a savegame only.
	// Written when one is not 0.
	if (!for_hub && !NGCinvPluginDataWritable()) {   // in TRNG's 0x8046 since log 1103
		int32_t new_qty[NG_CINV_NEW_ITEM_COUNT];
		if (NGCinvGetNewItemQtys(new_qty)) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 2 + NG_CINV_NEW_ITEM_COUNT);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8466);
			for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
				NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)(int16_t)(new_qty[i] > 32767 ? 32767 : new_qty[i]));
			}
		}
	}

	// T4Plus custom chunk 0x8470 (log 895): ClassicInventory's map items, the
	// marker each was last turned to (the plugin's GLOBAL save data,
	// inventory_data.map_marker_active[256]) - a savegame only. Count, then
	// (item index, marker) pairs for the ones that are not 0.
	if (!for_hub && !NGCinvPluginDataWritable()) {   // in TRNG's 0x8046 since log 1103
		int16_t pairs[2 * 64];
		const int32_t n = NGCinvWriteMapMarkers(pairs, 64);
		if (n > 0) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)(3 + 2 * n));
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8470);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)n);
			for (int32_t i = 0; i < 2 * n; i++) {   // NG_WRITE_16 is more than one statement - keep the braces
				NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)pairs[i]);
			}
		}
	}

	// T4Plus custom chunk 0x846C (log 856): Plugin_TokyoSU's "monks attack
	// Lara" global, one word. The plugin saves it with its own savegame data
	// (ABC 0x100011e7, callback 1) and clears it at every level load (callback
	// 4). Since log 1107 it goes in TRNG's 0x8046 (trng_tokyosu_savedata.h) -
	// and so, as TRNG does, into a hub block too; this chunk is written only
	// for a TokyoSU build the port has no layout for, and still read in older
	// saves. The Windows engine skips it.
	if (!for_hub && !NGTsuPluginDataWritable() && NGTokyoSUGetMonksAttackLara()) {
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 2 + 1);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x846C);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 1);
	}

	// T4Plus custom chunk 0x846D (log 874): Plugin_TokyoSU's own copy of Lara's
	// two poison words as its Lizard's gas left them (Cleopatra 0x10036bdb /
	// 0x10036bdd), two words. The plugin saves it with its own savegame data
	// (reader 0x10001392, sub-block 2) and clears it at every level load. Since
	// log 1107 it goes in TRNG's 0x8046 (LOCAL +0x12 / +0x14), a hub block's
	// too; this chunk only as for 0x846C above. Written when it is not zero; the
	// Windows engine skips the chunk (Lara's own poison words are in the classic area).
	if (!for_hub && !NGTsuPluginDataWritable()) {
		int16_t gas_poisoned = 0, gas_dpoisoned = 0;
		NGTokyoSUGetGasPoison(&gas_poisoned, &gas_dpoisoned);
		if (gas_poisoned || gas_dpoisoned) {
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 2 + 2);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x846D);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)gas_poisoned);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)gas_dpoisoned);
		}
	}

	// T4Plus custom chunk 0x8469 (log 796 / 797): the ring ClassicInventory
	// opens on (the plugin's LOCAL `ring_id_selected`). One word. The selected
	// ITEM (`item_id_selected`, condition 103) has had its own chunk 0x845E
	// since log 492. Per level, so it goes into a hub block too. The plugin
	// keeps both in its own save block, in its compiler's layout; these are
	// ours, and the Windows engine skips them. Written when it is not the
	// level-start ring.
	{
		const int32_t sel_ring = NGCinvSelectedRing();
		if (sel_ring != NG_CINV_RING_INVENTORY && !NGCinvPluginDataWritable()) {   // in TRNG's 0x8046 since log 1103
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 2 + 1);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8469);
			NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, (uint16_t)sel_ring);
		}
	}

	// Last of the real chunks, and never inside a hub block itself: the hub
	// carries the OTHER levels' NG blocks, so nesting it would recurse. TRNG's
	// own chunk 0x8035 since log 1011 (the port's 0x8461 before).
	if (!for_hub) {
		ng_savegame_buffer_size = NGHubWriteChunk(ng_savegame_buffer_size);
		// ...and what lies about in those levels (chunk 0x8472, log 925).
		ng_savegame_buffer_size = NGWriteHubLights(ng_savegame_buffer_size);
		// ...and the objects action 102 made, here and there (0x847A, log 1252).
		ng_savegame_buffer_size = NGWriteMadeObjects(ng_savegame_buffer_size);
	}
	ng_block_chunks_end = ng_savegame_buffer_size;

	// TRNG closes its NG block with a VERSION_HEADER chunk (0x8024) carrying
	// its version and a flags word - measured as 1.3.0.7 / flags 8 in a real
	// Movement At The Monastery savegame, and always the LAST chunk, so it is
	// a trailer rather than a header despite the name. Ablation testing showed
	// the real engine does not require it (a TRNG save with 0x8024 stripped
	// still loads), but writing it costs 14 bytes and matches the original;
	// our own reader already parses and discards it.
	//
	// The flags word - TRNG's AggiornaFlagVersion (Tomb_NextGeneration.cpp
	// ~30987; 1.3.0.7 0x10065fe0 into 0x1023b4e0, read for logs 953 and
	// 1139). Its VER_ bits: 0 BLINDED_SAVEGAME = Settings= SET_BLIND_SAVEGAMES;
	// 1 CRYPTED_TR4 = TestAttivaCryptTr4, set only by TRNG's level-crypting
	// run (0x100609c1, reached through an import patch), never in play - 0;
	// 2 OLD_FORMAT_SAVEGAME = no NG script (the short save), and this port
	// writes an NG block only with one - 0; 3 GLOBAL_SOUND_MAP = the level's
	// FLT_EXTRA_SOUND_TABLE (2048-entry sound map; NGLevelSetGlobalSoundMap);
	// 4 CRYPTED_SCRIPT_DAT, 5 DISABLED_CHEATS, 6 PERFORM_FROM_CD = the
	// Settings= bits. TRNG ORs them into a word it never clears, at every
	// save, so a bit once set stays set until the program ends - kept here.
	// Nothing in the DLL reads the word back from a save (it goes to
	// VersioneSavegame, which nothing reads). Checked on all five Windows
	// saves we hold: Mists of Avalon 0x0001 (no global sound map), The Cursed
	// Conundrum 0x0028, Movement at the Monastery, Another Bloody Christmas
	// and Mystery of the Dark Pyramid 0x0008 - each level of those four has
	// the map. Until log 1139 bit 3 was always written. Bit 0 is what tells
	// OUR reader that the classic area is in TRNG's scrambled order
	// (NGSavegameFileIsBlind).
	// A hub block has no trailer: TRNG's level and Lara blocks end with their
	// last chunk (log 1011).
	if (!for_hub) {
		const TRNG_ENGINE_VERSION& version = get_game_mod_global_info()->trng_engine_version;
		const uint16_t settings = ng_script_is_trng ? NGScriptSettingsFlags() : 0;
		static uint16_t flags = 0;   // TRNG's GlobTomb4.BaseVersione.Flags: only ever ORed
		if (settings & 0x0002)
			flags |= 0x0001;
		if (ng_level_info[gfCurrentLevel].is_using_global_sound_map)
			flags |= 0x0008;
		if (settings & 0x0008)
			flags |= 0x0010;
		if (settings & 0x0001)
			flags |= 0x0020;
		if (settings & 0x0004)
			flags |= 0x0040;
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 7); // size in words
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, 0x8024);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, version.trng_version_major);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, version.trng_version_minor);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, version.trng_version_maintainence);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, version.trng_version_build);
		NG_WRITE_16(ng_savegame_buffer, ng_savegame_buffer_size, flags);
	}

	// End
	NG_WRITE_32(ng_savegame_buffer, ng_savegame_buffer_size, 0);

	NG_WRITE_32(ng_savegame_buffer, ng_savegame_buffer_size, NGLE_END_SIGNATURE);
	NG_WRITE_32(ng_savegame_buffer, ng_savegame_buffer_size, ng_savegame_buffer_size + sizeof(uint32_t));
}

void NGWriteNGSavegameBuffer(FILE* file) {
	if (ng_savegame_buffer_size > 0) {
		fwrite(ng_savegame_buffer, ng_savegame_buffer_size, 1, file);
	}
}

// ---------------------------------------------------------------------------
// Settings= SET_BLIND_SAVEGAMES (0x0002) - log 953, TRNG 1.3.0.7 (Mists of
// Avalon's DLL; the same table is in the 1.3.0.x DLLs of Coyote Creek 2,
// Requiem and the 2023 build).
//
// TRNG's save path copies the 457-byte struct head (exe 0x7F75A0) and the
// 32224-byte level buffer into one 32681-byte area and, when the script's
// Settings= word has bit 0x02 (its copy at 0x101bd761) and the save is not
// in the short stock-size mode, writes the first 15660 bytes in another order
// (0x1004539b): out[k] = in[90 * (k / 90) + table[k % 90]], 174 blocks of 90.
// The rest it XORs with 3 and with a byte that holds 3, i.e. leaves it alone.
// The load (0x100451c0) undoes the order whenever the SCRIPT has the bit - so
// the Windows engine turns a save of a blind game that is NOT in that order
// into garbage, which is what Mists of Avalon (Settings= 0x0022, the only
// installed game with the bit) did to this port's saves (log 792). A byte sum
// does not see the order, so the checksum holds either way.
//
// Decoded from the DLL and checked on a savegame written on Windows
// (Mists of Avalon, a new game): put back in order,
// its struct carries Lara's item 93, the level byte 1 and all 68 bytes of
// TRNG's own copy of the inventory in chunk 0x8014.
//
// This port's reader does not ask the script: it asks the file. TRNG sets
// bit 0 of chunk 0x8024's flags from the same Settings= bit when it writes the
// save, and a save of this port from before log 953 (in plain order) has it
// clear - those keep loading here, where TRNG would scramble them too.
static const uint8_t ng_blind_savegame_table[90] = {
	38, 71, 69, 67, 29, 77, 64, 9, 32, 63, 30, 37, 41, 3, 5, 1, 46, 31,
	35, 11, 79, 61, 44, 10, 23, 82, 75, 40, 18, 72, 12, 19, 39, 74, 0, 73,
	62, 7, 6, 15, 59, 66, 88, 65, 57, 34, 28, 86, 26, 47, 55, 43, 2, 16,
	56, 51, 49, 53, 60, 33, 85, 48, 45, 78, 81, 22, 83, 42, 89, 76, 20, 8,
	52, 36, 27, 58, 70, 13, 25, 87, 54, 14, 50, 80, 68, 4, 17, 84, 24, 21,
};
#define NG_BLIND_SAVEGAME_BLOCK 90
#define NG_BLIND_SAVEGAME_BYTES 0x3d2c   // 15660 = 174 blocks

void NGBlindSavegameOrder(uint8_t* classic, size_t size, bool to_file) {
	static uint8_t ordered[NG_BLIND_SAVEGAME_BYTES];
	if (size < NG_BLIND_SAVEGAME_BYTES)
		return;   // not a TRNG-size area - TRNG does not scramble a short save either
	for (size_t k = 0; k < NG_BLIND_SAVEGAME_BYTES; k++) {
		const size_t from = NG_BLIND_SAVEGAME_BLOCK * (k / NG_BLIND_SAVEGAME_BLOCK) +
		                    ng_blind_savegame_table[k % NG_BLIND_SAVEGAME_BLOCK];
		if (to_file)
			ordered[k] = classic[from];
		else
			ordered[from] = classic[k];
	}
	memcpy(classic, ordered, NG_BLIND_SAVEGAME_BYTES);
}

// The trailer of a save is TRNG's 0x8024 chunk and then the block's end:
//   07 00 | 24 80 | 4 version words | flags | 00 00 00 00 | "NGLE" | u32
// so the flags word sits 14 bytes before the end of the file. Only that exact
// shape counts; anything else (no NG block, a save from before 0x8024 was
// written) is a plain one.
static bool ng_blind_trailer(const uint8_t* tail26) {
	uint32_t signature = 0;
	memcpy(&signature, tail26 + 18, sizeof(signature));
	return tail26[0] == 7 && tail26[1] == 0 && tail26[2] == 0x24 && tail26[3] == 0x80 &&
	       (tail26[12] & 0x01) != 0 &&
	       tail26[14] == 0 && tail26[15] == 0 && tail26[16] == 0 && tail26[17] == 0 &&
	       signature == NGLE_END_SIGNATURE;
}

bool NGSavegameWritesBlind() {
	// The block about to be written decides, so the classic area's order and
	// the trailer that announces it cannot disagree.
	return ng_script_is_trng && ng_savegame_buffer_size >= 26 &&
	       ng_blind_trailer((const uint8_t*)ng_savegame_buffer + ng_savegame_buffer_size - 26);
}

// The tamper check (log 953). TRNG's (0x1005ac36 -> 0x100656a5) runs in the
// 0x8014 case of its chunk reader, so a save WITHOUT the chunk is never
// checked, and it compares 68 bytes + the level byte - not the trailing 0 - with
// the struct just loaded; the reaction (ptr_StrutturaDriver += 16) needs the
// SCRIPT's SET_BLIND_SAVEGAMES. This walks the file's NG block by the chunks'
// own size words and trusts what it found only when the walk ends exactly on
// the closing `0000 0000 NGLE footer` - a block it cannot walk (a save of this
// port from August 2026 with one of the three mis-sized chunks the reader heals,
// none of which carries 0x8014) is not checked, so it can never be refused by
// mistake.
//
// NGSavegameTamperCopyDiffering (log 1291) is that walk and that comparison without the question
// whether this game refuses: how many of the 69 bytes differ, or -1 when the file has no copy that
// can be trusted. `copy_offset` gets the place of the copy's first byte in the file - the game
// manager's savegame editor (tomb4/save_edit.cpp) keeps the copy in step with what it changes.
int32_t NGSavegameTamperCopyDiffering(FILE* file, const LEGACY_SAVEGAME_INFO* save, long* copy_offset) {
	if (copy_offset)
		*copy_offset = -1;
	if (!file || !save)
		return -1;

	const long here = ftell(file);
	int32_t differing = -1;
	std::vector<uint8_t> block;
	do {
		if (fseek(file, 0, SEEK_END) != 0)
			break;
		const long file_size = ftell(file);
		uint32_t tail[2] = {0, 0};
		if (file_size < 12 || fseek(file, file_size - 8, SEEK_SET) != 0 ||
		        fread(tail, sizeof(uint32_t), 2, file) != 2 || tail[0] != NGLE_END_SIGNATURE ||
		        tail[1] == 0 || (long)tail[1] > file_size)
			break;
		block.resize(tail[1]);
		if (fseek(file, file_size - (long)tail[1], SEEK_SET) != 0 ||
		        fread(block.data(), 1, block.size(), file) != block.size())
			break;
		const size_t n = block.size();
		if (n < 14 || (block[0] | (block[1] << 8)) != NGLE_START_SIGNATURE)
			break;

		const uint8_t* copy = nullptr;
		size_t pos = 2;
		bool consistent = false;
		while (pos + 4 <= n) {
			uint32_t size = block[pos] | (block[pos + 1] << 8);
			size_t header = 2;
			if (size & 0x8000) {
				size = ((size & 0x7fff) << 16) | (uint32_t)(block[pos + 2] | (block[pos + 3] << 8));
				header = 4;
			}
			const uint16_t id = (uint16_t)(block[pos + header] | (block[pos + header + 1] << 8));
			if (size == 0 || id == 0) {
				consistent = pos + 12 == n;   // 0000 0000, "NGLE", the footer
				break;
			}
			const size_t next = pos + (size_t)size * 2;
			if (next <= pos || next > n)
				break;
			if (id == 0x8014 && header == 2 && size == 38 &&
			        (block[pos + 4] | (block[pos + 5] << 8)) == 70)
				copy = &block[pos + 6];
			pos = next;
		}
		if (!consistent || !copy)
			break;

		const uint8_t* s = (const uint8_t*)save;
		differing = 0;
		for (int32_t i = 0; i < NG_TAMPER_COPY_BYTES; i++) {
			if (copy[i] != (uint8_t)(s[NG_TAMPER_COPY_FIRST + i] + i))
				differing++;
		}
		if (copy[NG_TAMPER_COPY_BYTES] != s[NG_TAMPER_LEVEL_BYTE])
			differing++;
		if (copy_offset)
			*copy_offset = file_size - (long)tail[1] + (long)(copy - block.data());
	} while (false);

	fseek(file, here, SEEK_SET);
	return differing;
}

bool NGSavegameProtectsItsSaves() {
	return ng_script_is_trng && (NGScriptSettingsFlags() & 0x0002) != 0;
}

bool NGSavegameFileRefused(FILE* file, const LEGACY_SAVEGAME_INFO* save) {
	if (!NGSavegameProtectsItsSaves() || !file || !save)
		return false;
	const int32_t differing = NGSavegameTamperCopyDiffering(file, save, nullptr);
	if (differing > 0) {
		Log(1, "NGSavegameFileRefused: %d of the 69 bytes of TRNG's tamper copy (chunk 0x8014) differ "
		       "from the save - changed outside the game; Settings= SET_BLIND_SAVEGAMES refuses it.",
		    differing);
	}
	return differing > 0;
}

const char* NGSavegameRefusedText() {
	return "This savegame was changed outside the game.\n"
	       "The game protects its saves, so it cannot be loaded.";
}

const char* NGSavegameRefusedLine() {
	return "Changed outside the game - this game protects its saves";
}

bool NGSavegameFileIsBlind(FILE* file, long file_size) {
	if (file_size < 26)
		return false;
	const long here = ftell(file);
	uint8_t tail[26];
	bool blind = fseek(file, file_size - 26, SEEK_SET) == 0 &&
	             fread(tail, 1, sizeof(tail), file) == sizeof(tail) &&
	             ng_blind_trailer(tail);
	fseek(file, here, SEEK_SET);
	return blind;
}

// Whether the NG block parsed last was written by the ORIGINAL engine (log 787).
// TRNG puts a SAVEGAME_INFOS chunk (0x8031, 510 bytes: the level file's name,
// Lara's state ...) into every save; this port never writes one. Seen in the
// two Windows-written TRNG saves at hand (The Cursed Conundrum's shipped
// savegame.0, one of Another Bloody Christmas) and in none of 60 of ours.
// A hub re-entry with no stored NG block does not parse anything and so keeps
// the answer of the file the session was loaded from.
static bool ng_savegame_block_is_original_engines = false;

bool NGSavegameBlockIsOriginalEngines() {
	return ng_savegame_block_is_original_engines;
}

// A chunk's length in words, from its size word - but the damage and cold bars
// (0x8434 / 0x8450) of logs 912-1097 said 7 for their 6 words (log 1098).
uint32_t NGChunkWords(uint16_t type, uint32_t words) {
#if T4P_LEGACY_SAVES
	if ((type == 0x8434 || type == 0x8450) && words == 7)
		return 6;
#endif
	return words;
}

// Whether the NG block in the buffer holds a chunk.
static bool NGBlockHasChunk(uint16_t id) {
	size_t offset = 2;
	while (offset + 6 <= ng_savegame_buffer_size) {
		const size_t start = offset;
		const uint16_t size_info = NG_READ_16(ng_savegame_buffer, offset);
		uint32_t words = size_info;
		if (size_info & 0x8000)
			words = ((size_info & 0x7fff) * 65536) + NG_READ_16(ng_savegame_buffer, offset);
		const uint16_t type = NG_READ_16(ng_savegame_buffer, offset);
		if (type == id)
			return true;
		if (type == 0 || words < 2)
			return false;
		offset = start + (size_t)NGChunkWords(type, words) * sizeof(uint16_t);
	}
	return false;
}

// Whether the NG block in the buffer is one of the port's own from before log 838, told by what it lacks: TRNG writes
// its chunk 0x801D always, and so has the port since that log; 0x8031 marks a file of the original's, 0x8440 a stored
// level's block of ours. (Log 1293: 132 of the 136 old TRNG savegames, none of the 136 converted ones and none of the
// Windows files at hand.) The parts of such a file are old in ways no single chunk shows.
bool NGSavegameBlockIsOldPortForm() {
	if (!NGIsNGSavegame() || !get_game_mod_global_info()->trng_savegames || NGBlockHasChunk(0x801D))
		return false;
	return ng_hub_block_reading ? NGBlockHasChunk(0x8440) : !NGBlockHasChunk(0x8031);
}

// A creature held still by action 58 and hidden by the picture between two levels (log 1253). That picture hides every
// creature at work (KillActiveBaddies, exe 0x47E629), the level just left is stored after it, and back in it each shows
// itself again with its next step (CreatureActive 0x43F370) - which a frozen one does not take: it stayed invisible until
// it thawed, in the original too; corrected by the port's ruling. One that waits for a free AI place is invisible as
// well, but has no AI data; it stays as it is.
static void NGShowFrozenCreatures() {
	for (int16_t item_number = next_item_active; item_number != NO_ITEM; item_number = items[item_number].next_active) {
		ITEM_INFO* item = &items[item_number];
		if (item->status != ITEM_INVISIBLE || !item->data || !objects[item->object_number].intelligent || !NGIsItemFrozen(item_number))
			continue;
		item->status = ITEM_ACTIVE;
		if (T4P_GETENV("T4P_DEBUG_FROZEN")) {
			fprintf(stderr, "FROZEN shown again: item=%d obj=%d ticks=%d\n", (int32_t)item_number, (int32_t)item->object_number,
			        NGGetItemFrozenTimer(item_number));
			fflush(stderr);
		}
	}
}

void NGReadNGSavegameInfo() {
	size_t offset = 0;

	// A hub block has no SAVEGAME_INFOS chunk either way; the answer stays the
	// one of the file the session was loaded from (log 1011).
	if (!ng_hub_block_reading) {
		ng_savegame_block_is_original_engines = false;
	}

	if (NGIsNGSavegame()) {
		uint16_t header_ident = NG_READ_16(ng_savegame_buffer, offset);
		if (header_ident != NGLE_START_SIGNATURE) { // NGLE
			return;
		}

		// Every block the port writes, file or hub, holds its chunk 0x8440.
		const bool block_is_ports = NGBlockHasChunk(0x8440);
		// 0x8006's rotations: TRNG's order (y, then x) unless the block is one of
		// ours from before log 1098 - 0x8440 and no 0x8475 - which wrote x first.
		// T4P_DEBUG_KAYAK_AS_WINDOWS reads every block as Windows does.
#if T4P_LEGACY_SAVES
		const bool coordinates_x_first = block_is_ports && !NGBlockHasChunk(0x8475) && !NGKayakAsWindows();
		const bool block_has_mesh_swaps = NGBlockHasChunk(0x8019);
#else
		const bool coordinates_x_first = false;
		const bool block_has_mesh_swaps = NGBlockHasChunk(0x8019);
		if (NGSavegameBlockIsOldPortForm())
			T4POldSaveForm(ng_hub_block_reading ? "a stored level written before log 838 (no chunk 0x801D)" :
			                                      "a TRNG block written before log 838 (no chunk 0x801D)");
		if (block_is_ports && NGBlockHasChunk(0x8006) && !NGBlockHasChunk(0x8475))
			T4POldSaveForm("moved objects with their x rotation first (before log 1098)");
#endif

		uint16_t total_causale = 0;
		// TRNG's per-plugin chunks 0x8046 stepped over, named in ONE line after
		// the loop (a Windows save of Ashes Beyond Time holds ten; log 1012).
		int32_t plugin_chunks = 0;
		char plugin_list[200] = "";

		while (1) {
			size_t start_offset = offset;

			uint16_t size_info = NG_READ_16(ng_savegame_buffer, offset);
			uint32_t block_size = 0;
			uint32_t extra_words = 0;
			if (size_info & 0x8000) {
				block_size = ((size_info & 0x7fff) * 65536) + NG_READ_16(ng_savegame_buffer, offset);
			} else {
				block_size = size_info;
			}

			if (offset + (block_size - sizeof(uint16_t)) >= ng_savegame_buffer_size) {
				NGLog(NG_LOG_TYPE_ERROR, "NGReadNGSavegameBuffer: overflow!");
				return;
			}

			uint16_t block_type = NG_READ_16(ng_savegame_buffer, offset);

			if (block_type == 0) {
				break;
			}

			switch (block_type) {
#if !T4P_LEGACY_SAVES
				// The port's private chunks no build has written since the log named: stepped over.
				case 0x843E:   // animated textures (log 1038)
				case 0x8442:   // the diary (log 1011)
				case 0x8443:   // the fog switched off (log 1030)
				case 0x8447:   // flipeffect 86's timer (log 1198)
				case 0x8453:   // action 52's countdown (log 421)
				case 0x8454:   // the timers on screen (log 421)
				case 0x8461:   // the hub (log 1011)
				case 0x8462: { // the kayak (log 1097)
					char form[64];
					snprintf(form, sizeof(form), "the port's old chunk 0x%04X", block_type);
					T4POldSaveForm(form);
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
#endif
				case 0x8003: { // OLD_EFFECTS
					// The count is the FILE's. Records past the table are not
					// stored (the chunk's own size steps over them), and the
					// live count must not keep the file's number: every user of
					// the table walks `count` entries and the append in
					// NGExecuteFlipEffects writes at [count] (log 712).
					const uint32_t file_count = NG_READ_16(ng_savegame_buffer, offset);
					for (uint32_t i = 0; i < file_count && i < NG_MAX_OLD_FLIPEFFECTS; i++) {
						old_flipeffects[i].flags = NG_READ_16(ng_savegame_buffer, offset);
						old_flipeffects[i].offset_floor_data = NG_READ_32(ng_savegame_buffer, offset);
					}
					if (file_count > NG_MAX_OLD_FLIPEFFECTS) {
						offset += (size_t)(file_count - NG_MAX_OLD_FLIPEFFECTS) * (sizeof(uint16_t) + sizeof(uint32_t));
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8003: %u old flipeffects, the table holds %d - the rest dropped",
						      file_count, NG_MAX_OLD_FLIPEFFECTS);
					}
					old_flipeffect_count = file_count < NG_MAX_OLD_FLIPEFFECTS ? file_count : NG_MAX_OLD_FLIPEFFECTS;
					break;
				}
				case 0x8004: { // OLD_FMV
					for (int32_t i = 0; i < NG_OLD_FMV_BYTES; i++) {
						const uint8_t performed_fmv = NG_READ_8(ng_savegame_buffer, offset);
						NGFmvSetShown(i, performed_fmv != 0);
					}
					break;
				}
				case 0x8006: { // COORDINATES
					// Layout: count, `count` item indices, `count` records. The
					// indices are read back from the buffer for the record loop
					// rather than from moved_item_indicies[], so a file with
					// more entries than the list holds still has every position
					// APPLIED while only the list is capped - at one below the
					// array size, because NGAddItemMoved writes at [count] before
					// it tests the count (log 712; the old code stored the file's
					// count and wrote past the array).
					const int32_t file_count = NG_READ_16(ng_savegame_buffer, offset);
					const uint32_t indices_offset = offset;
					offset += (uint32_t)file_count * sizeof(uint16_t);

					moved_item_indicies_count = 0;
					for (int32_t i = 0; i < file_count && i < NG_MAX_SAVED_COORDINATES - 1; i++) {
						uint32_t index_offset = indices_offset + (uint32_t)i * sizeof(uint16_t);
						moved_item_indicies[i] = NG_READ_16(ng_savegame_buffer, index_offset);
						moved_item_indicies_count = i + 1;
					}
					if (file_count > NG_MAX_SAVED_COORDINATES - 1) {
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8006: %d moved items, the list holds %d - positions applied, "
						      "the extra items will not be re-saved", file_count, NG_MAX_SAVED_COORDINATES - 1);
					}

					for (int32_t i = 0; i < file_count; i++) {
						uint32_t index_offset = indices_offset + (uint32_t)i * sizeof(uint16_t);
						const int16_t moved_item_index = (int16_t)NG_READ_16(ng_savegame_buffer, index_offset);
						const uint16_t first_rot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t second_rot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t x_rot = coordinates_x_first ? first_rot : second_rot;
						const uint16_t y_rot = coordinates_x_first ? second_rot : first_rot;
						uint16_t invisible_flag = NG_READ_16(ng_savegame_buffer, offset);

						int32_t x_pos = NG_READ_32(ng_savegame_buffer, offset);
						int32_t y_pos = NG_READ_32(ng_savegame_buffer, offset);
						int32_t z_pos = NG_READ_32(ng_savegame_buffer, offset);
						uint16_t room_number = NG_READ_16(ng_savegame_buffer, offset);

						// Only one of the level's own items (log 1200): TRNG applies the
						// record to whatever slot the index names, and a slot past them
						// (a flare, a free one) holds nothing a load restored - linking
						// it into a room's draw list below would draw a stranger.
						ITEM_INFO *item = T4PlusGetItemInfoForID(moved_item_index);
						if (item && moved_item_index >= level_items) {
							NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8006: item %d is not one of the level's %d items - its record is not applied",
							      (int32_t)moved_item_index, level_items);
							item = NULL;
						}
						if (item) {
							item->pos.x_pos = x_pos;
							item->pos.y_pos = y_pos;
							item->pos.z_pos = z_pos;

							item->pos.x_rot = x_rot;
							item->pos.y_rot = y_rot;

							// TRNG (1.3.0.7 0x100cbadd) sets FlagsMain |= 6 - status 3,
							// invisible - for any non-zero word, and the word is the
							// status's HIGH bit (FlagsMain & 4), which a DEACTIVATED item
							// (2) carries too: a used puzzle hole or keyhole, a dead enemy,
							// an animating whose animation ended in KILL. On Windows such an
							// item vanishes after a load (Peak Pyramid 1 lists three puzzle
							// holes). The port keeps the status the classic restore gave
							// it when that is DEACTIVATED - a correction of TRNG's error,
							// the port's ruling (log 1200, docs/deliberate-deviations.md).
							if (invisible_flag) {
								if (item->status != ITEM_DEACTIVATED) {
									item->status = ITEM_INVISIBLE;
								}
							} else {
								item->status &= ~0x02;
							}

							// Link the item into its SAVED room's draw list first.
							// UpdateItemRoom alone re-derives the room by tracing
							// portals from the item's CURRENT (stale, pre-move) room
							// - fine for a short trigger-move, but it silently fails
							// when an item moved across the level: the rideable
							// minecart travels from room 2 to room 102, and GetFloor
							// cannot reach 102 from 2, so the cart's room stayed 2 -
							// it sat in room 102's space but in room 2's item list and
							// was never drawn (looked "gone" after the ride). The
							// saved room_number is authoritative, so honour it.
							// TRNG writes it and never reads it back (InitDopoLoadGame:
							// AggiornaPosizioneItem from the current room) - a deliberate
							// deviation, the port's ruling (log 1110,
							// docs/deliberate-deviations.md): do not "fix" it to TRNG's.
							if (room_number < number_rooms && item->room_number != room_number) {
								ItemNewRoom(moved_item_index, room_number);
							}
							NGRehomeItem(moved_item_index, -256);   // TRNG 0x100cbb25: re-home AND item->floor (log 655)
							Log(2, "savegame chunk 0x8006: item %d (slot %d) to (%d,%d,%d) room %d, y rotation %d, x rotation %d (%s)",
							    (int32_t)moved_item_index, (int32_t)item->object_number, x_pos, y_pos, z_pos,
							    (int32_t)item->room_number, (int32_t)item->pos.y_rot, (int32_t)item->pos.x_rot,
							    coordinates_x_first ? "a block of ours before log 1098: x first" : "TRNG's order: y first");
						}
					}
					break;
				}
				case 0x8475: { // T4Plus (log 1098): 0x8006 in TRNG's order - used through NGBlockHasChunk
					offset = start_offset + (size_t)block_size * sizeof(uint16_t);
					break;
				}
				case 0x8007: { // PROGR_ACTIONS
					// This used to read into a LOCAL `uint32_t
					// progressive_action_count`, which shadowed the global of the
					// same name (trng_progressive_action.cpp). The array below was
					// repopulated correctly, but the global count stayed at 0 - it
					// is reset by the level load that precedes the restore - and
					// NGExecuteProgressiveActions() iterates the GLOBAL. So every
					// in-flight progressive action was silently dropped on load:
					// a moving lift or platform stopped, a rotation froze, a fog
					// ramp or scrolling text never resumed.
					//
					// The neighbouring 0x8008 case assigns its global directly,
					// which is what this always meant to do.
					uint32_t saved_count = NG_READ_16(ng_savegame_buffer, offset);
					// A hub block's records are ADDED to the live list: TRNG reads
					// the Lara block and then the level block into one list
					// (ScansioneSavegameHeader: "this tag may be read twice").
					// A file's replace it, as before (log 1011).
					int32_t stored = ng_hub_block_reading ? progressive_action_count : 0;
					if (stored < 0 || stored > NG_MAX_PROGRESSIVE_ACTIONS) {
						stored = 0;
					}
					// Lara's transparency waits for the end of the list: the
					// protection it belongs to can stand behind it (a 411 ahead
					// of the 91 that then takes its record over).
					NGProgressiveAction lara_transparent;
					bool lara_is_transparent = false;
					for (uint32_t i = 0; i < saved_count; i++) {
						NGProgressiveAction record;
						uint16_t progressive_action_type = NG_READ_16(ng_savegame_buffer, offset);
						record.type = static_cast<NGProgressiveActionType>(progressive_action_type);
						record.item_index = NG_READ_16(ng_savegame_buffer, offset);
						record.duration = NG_READ_16(ng_savegame_buffer, offset);
						record.argument1_u16 = NG_READ_16(ng_savegame_buffer, offset);
						for (int32_t j = 0; j < NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT; j++) {
							record.argument2_u32[j] = NG_READ_32(ng_savegame_buffer, offset);
						}

						// The on-screen timer records (see the writer's field
						// map) live in our engine as globals, not executor
						// records - route them there. This is ALSO what makes a
						// REAL-engine save's mid-timer readout come back in our
						// port (log 421).
						if (record.type == 0x2f) {                  // TRNG timer running
							int32_t inc = (int32_t)record.argument2_u32[0];
							if (record.argument1_u16 == 0x73) {
								NGRestoreTimerRunState(true, (int16_t)inc);
							} else if (record.argument1_u16 == 0x33) {
								NGRestoreTimerRunState(false, (int16_t)inc);
							}
							continue;
						}
						if (record.type == 0x30) {                  // TRNG timer displayed
							uint16_t id = (uint16_t)record.item_index;
							int32_t hide = (record.duration == 0xffff) ? -1 : (int32_t)record.duration;
							uint32_t pos = record.argument2_u32[3];
							if (id == 0x73) {
								NGRestoreTimerShowState(true, (uint16_t)pos, hide);
							} else if (id == 0x33) {
								NGRestoreTimerShowState(false, (uint16_t)pos, hide);
							}
							continue;
						}
						if (record.type == 0x24) {                  // action-52 item countdown
							NGRestoreDisplayTimerState(record.item_index,
							                           record.argument1_u16 & 0x7f,
							                           record.duration);
							continue;
						}
						// A text on screen (log 954; NGGetPrintRecords has the
						// field map). Until then a Windows save's record sat in
						// the list unused and went into every later save as it
						// was.
						if (record.type == 7) {
							NG_PRINT_RECORD print;
							print.string_word = (uint16_t)record.item_index;
							print.frames = record.duration;
							print.size_byte = record.argument1_u16;
							print.format = (uint16_t)(record.argument2_u32[1] & 0xffff);
							print.param_id = (uint16_t)(record.argument2_u32[1] >> 16);
							print.color = (uint16_t)(record.argument2_u32[2] & 0xffff);
							print.position = (uint16_t)(record.argument2_u32[3] & 0xffff);
							NGRestorePrintRecord(print);
							continue;
						}
						// A scroll on screen (log 972; NG_SCROLL_RECORD has the
						// field map). Until then a Windows save's record sat in
						// the list unused and was written back as it was.
						if (record.type == 0x28 || record.type == 0x29) {
							NG_SCROLL_RECORD scroll;
							scroll.type = (uint16_t)record.type;
							scroll.string_word = (uint16_t)record.item_index;
							scroll.size_byte = record.argument1_u16;
							scroll.format = (uint16_t)(record.argument2_u32[1] & 0xffff);
							scroll.param_id = (uint16_t)(record.argument2_u32[1] >> 16);
							scroll.color = (uint16_t)(record.argument2_u32[2] & 0xffff);
							scroll.fixed_coord = (uint16_t)(record.argument2_u32[2] >> 16);
							scroll.text_offset = (uint16_t)(record.argument2_u32[3] & 0xffff);
							scroll.flag16 = (uint16_t)(record.argument2_u32[3] >> 16);
							memcpy(&scroll.speed, &record.argument2_u32[4], sizeof(float));
							memcpy(&scroll.moving_coord, &record.argument2_u32[5], sizeof(float));
							NGRestoreScrollRecord(scroll);
							continue;
						}

						// What the port keeps in structures of its own (log 1053;
						// 42, free hands, since log 999).
						if (NGRestorePortRecord(&record, block_is_ports))
							continue;

						// In-flight item movement (log 611). This is TRNG's own
						// representation, so it arrives both from our saves and
						// from a real TRNG one; either way it becomes runtime
						// movement state rather than a progressive action, since
						// our executor has no type-13 handler. For our own saves
						// the richer private chunk 0x8445 is read afterwards and
						// overwrites this with the sounds and trigger flags too.
						if (record.type == AZ_MOVE_ANIMATING || record.type == AZ_MOVE_MOVEABLE) {
							if (NGRestoreItemMovementFromProgressiveRecord(&record))
								continue;
						}
						// Flipeffects 91 / 411 on Lara (log 1051). The port's own
						// 0x8436, read later, holds the same protection.
						if (record.type == AZ_LARA_IMMORTAL) {
							NGRestoreLaraProtectionRecord(&record);
							continue;
						}
						if (record.type == AZ_LARA_TRANSPARENT) {
							lara_transparent = record;
							lara_is_transparent = true;
							continue;
						}
						if (record.type == AZ_MOVE_STATIC) {
							NGRestoreStaticMovementFromProgressiveRecord(&record);
							continue;
						}

						if (stored < NG_MAX_PROGRESSIVE_ACTIONS) {
							progressive_actions[stored++] = record;
						} else {
							NGLog(NG_LOG_TYPE_ERROR, "Progressive action overflow!");
						}
					}

					if (lara_is_transparent)
						NGRestoreLaraProtectionRecord(&lara_transparent);

					// Clamped: the loop above only stores the first
					// NG_MAX_PROGRESSIVE_ACTIONS, so the count must not claim more
					// than that or the executor would walk uninitialised entries.
					// (A short read cannot desync the file - the chunk loop resyncs
					// to the declared block size.)
					progressive_action_count = stored;

					if (T4P_GETENV("T4P_DEBUG_PROGRESSIVE_ACTIONS")) {
						fprintf(stderr, "PROGACT: restored %d progressive action(s) from savegame\n", progressive_action_count);
						for (int32_t i = 0; i < progressive_action_count; i++) {
							fprintf(stderr, "  [%d] type=%d item=%d duration=%u\n", i,
							        (int32_t)progressive_actions[i].type, progressive_actions[i].item_index,
							        progressive_actions[i].duration);
						}
						fflush(stderr);
					}
					break;
				}
				case 0x8008: { // OLD_ACTIONS
					const uint32_t file_count = NG_READ_16(ng_savegame_buffer, offset);
					for (uint32_t i = 0; i < file_count && i < NG_MAX_OLD_ACTIONS; i++) {
						old_actions[i].flags = NG_READ_16(ng_savegame_buffer, offset);
						old_actions[i].offset_floor_data = NG_READ_32(ng_savegame_buffer, offset);
					}
					if (file_count > NG_MAX_OLD_ACTIONS) {
						offset += (size_t)(file_count - NG_MAX_OLD_ACTIONS) * (sizeof(uint16_t) + sizeof(uint32_t));
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8008: %u old actions, the table holds %d - the rest dropped",
						      file_count, NG_MAX_OLD_ACTIONS);
					}
					old_action_count = file_count < NG_MAX_OLD_ACTIONS ? file_count : NG_MAX_OLD_ACTIONS;
					break;
				}
				case 0x800E: { // OLD_CONDITION
					const int32_t file_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < file_count && i < NG_MAX_OLD_CONDITIONS; i++) {
						old_conditions[i].flags = NG_READ_16(ng_savegame_buffer, offset);
						old_conditions[i].offset_floor_data = NG_READ_32(ng_savegame_buffer, offset);
					}
					if (file_count > NG_MAX_OLD_CONDITIONS) {
						offset += (size_t)(file_count - NG_MAX_OLD_CONDITIONS) * (sizeof(uint16_t) + sizeof(uint32_t));
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x800E: %d old conditions, the table holds %d - the rest dropped",
						      file_count, NG_MAX_OLD_CONDITIONS);
					}
					old_condition_count = file_count < NG_MAX_OLD_CONDITIONS ? file_count : NG_MAX_OLD_CONDITIONS;
					break;
				}
				case 0x800F: { // VARIABLE_DATA
					uint16_t cold_intensity = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t cold_flags = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t damage_intensity = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t damage_flags = NG_READ_16(ng_savegame_buffer, offset);
					ng_input_to_disable = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t status_ng = NG_READ_32(ng_savegame_buffer, offset);

					ng_lara_infinite_air = status_ng & NG_SNG_INFINITE_AIR;
					ng_super_binoculars = (status_ng & NG_SNG_SUPER_BINOCULARS) != 0;   // log 1189
					// The typed cheat GODS (log 897).
					NGTypedCheatSetGodsMarker((status_ng & NG_SNG_IMMORTAL_LARA) != 0);
					NGRestoreStatusNG(status_ng);
					NGRestoreRoomBar(&ng_cold_bar, cold_intensity, cold_flags);
					NGRestoreRoomBar(&ng_damage_bar, damage_intensity, damage_flags);

					ng_disabled_skills = NG_READ_16(ng_savegame_buffer, offset);   // restored whole, as 0x100b1ac6 does
					ng_game_counter = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t level_now_flags = NG_READ_16(ng_savegame_buffer, offset);

					int32_t layer1_color = NG_READ_32(ng_savegame_buffer, offset);
					gfLayer1Col.a = ((layer1_color & 0xff000000) >> 24);
					gfLayer1Col.r = ((layer1_color & 0x00ff0000) >> 16);
					gfLayer1Col.g = ((layer1_color & 0x0000ff00) >> 8);
					gfLayer1Col.b = ((layer1_color & 0x000000ff) >> 0);
					int32_t layer2_color = NG_READ_32(ng_savegame_buffer, offset);
					gfLayer2Col.a = ((layer2_color & 0xff000000) >> 24);
					gfLayer2Col.r = ((layer2_color & 0x00ff0000) >> 16);
					gfLayer2Col.g = ((layer2_color & 0x0000ff00) >> 8);
					gfLayer2Col.b = ((layer2_color & 0x000000ff) >> 0);

					gfLayer1Vel = NG_READ_8(ng_savegame_buffer, offset);
					gfLayer2Vel = NG_READ_8(ng_savegame_buffer, offset);

					int16_t secondary_loop_cd_track = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t level_ng_flags = NG_READ_16(ng_savegame_buffer, offset);
					if (level_now_flags)
						NGRestoreLevelFlags(level_now_flags, level_ng_flags);
					int16_t secondary_single_cd_track = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t cd_channel_2_offset = NG_READ_32(ng_savegame_buffer, offset);

					if (secondary_loop_cd_track != -1) {
						S_CDPlayExt(secondary_loop_cd_track, 1, true, false);
					}

					if (secondary_single_cd_track != -1) {
						S_CDPlayExt(secondary_single_cd_track, 1, false, false);
					}

					if (secondary_loop_cd_track != -1 || secondary_single_cd_track != -1) {
						if (cd_channel_2_offset != 0xffffffff) {
							S_CDSeek(1, cd_channel_2_offset / sizeof(int32_t));
						}
					}

					int16_t main_loop_cd_track = NG_READ_16(ng_savegame_buffer, offset);
					int16_t main_single_cd_track = NG_READ_16(ng_savegame_buffer, offset);

					if (main_loop_cd_track != -1) {
						S_CDPlayExt(main_loop_cd_track, 0, true, false);
					}

					if (main_single_cd_track != -1) {
						S_CDPlayExt(main_single_cd_track, 0, false, false);
					}

					uint32_t cd_channel_1_offset = NG_READ_32(ng_savegame_buffer, offset);

					if (main_loop_cd_track != -1 || main_single_cd_track != -1) {
						if (cd_channel_1_offset != 0xffffffff) {
							S_CDSeek(0, cd_channel_1_offset / sizeof(int32_t));
						}
					}

					// What a savegame asks us to resume is the whole story for
					// "a narration plays when I load". A ONE-SHOT track here is
					// a speech cue that was mid-sentence at save time; whether
					// resuming it is right, and whether the seek actually lands,
					// is exactly what this reports.
					if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
						fprintf(stderr, "AUDIO_RESTORE: ch0 loop=%d single=%d seek=%s | ch1 loop=%d single=%d seek=%s\n",
						        (int32_t)main_loop_cd_track, (int32_t)main_single_cd_track,
						        (cd_channel_1_offset == 0xffffffff || (main_loop_cd_track == -1 && main_single_cd_track == -1)) ? "none" : std::to_string(cd_channel_1_offset / sizeof(int32_t)).c_str(),
						        (int32_t)secondary_loop_cd_track, (int32_t)secondary_single_cd_track,
						        (cd_channel_2_offset == 0xffffffff || (secondary_loop_cd_track == -1 && secondary_single_cd_track == -1)) ? "none" : std::to_string(cd_channel_2_offset / sizeof(int32_t)).c_str());
						fflush(stderr);
					}

					LevelFogStart = NG_READ_FLOAT(ng_savegame_buffer, offset);
#if T4P_LEGACY_SAVES
					// With the fog switched off (flipeffect 197) the port's saves of before
					// log 1029 hold a start of 16384 blocks - TRNG's "no fog" is 120 - and
					// an end of -32768, put right below.
					if (LevelFogStart >= 16384.0F * float(BLOCK_SIZE))
						LevelFogStart = 120.0F * float(BLOCK_SIZE);
#else
					if (LevelFogStart >= 16384.0F * float(BLOCK_SIZE))
						T4POldSaveForm("the fog switched off as before log 1029");
#endif

					int32_t unused_1 = NG_READ_32(ng_savegame_buffer, offset);
					int32_t unused_2 = NG_READ_32(ng_savegame_buffer, offset);

					int16_t current_pushable_index = NG_READ_16(ng_savegame_buffer, offset);

					int16_t parallel_bar_rounds = NG_READ_16(ng_savegame_buffer, offset);
					int32_t parallel_bar_frames = NG_READ_32(ng_savegame_buffer, offset);
					NGParallelBarsRestoreCharge((uint16_t)parallel_bar_rounds, parallel_bar_frames);
					// The pop-up image (log 1015): reopened by NGPopupImageAfterLoad once
					// every chunk is read, as TRNG's InitDopoLoadGame does.
					uint16_t test_pop_up_image = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t pop_up_counter = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t pop_up_image_index = NG_READ_16(ng_savegame_buffer, offset);
					NGQueuePopupImageRestore(test_pop_up_image, pop_up_counter, pop_up_image_index);

					int8_t volumetric_fx = NG_READ_8(ng_savegame_buffer, offset);
					// TRNG puts the saved setting back whichever it was (zPatchesTomb4
					// 2455). Until log 1030 only "off" came back: a level that forces
					// distance fog and had gone over to Volumetric FX by flipeffect 61
					// (Movement At The Monastery) loaded in distance fog.
					if (!volumetric_fx) {
						t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;
					} else if (ng_script_is_trng) {
						t4_override_fog_mode = T4P_FOG_FORCE_VOLUMETRIC;
					}
					int8_t hardware_fog = NG_READ_8(ng_savegame_buffer, offset);
					int16_t unused_3 = NG_READ_16(ng_savegame_buffer, offset);

					int16_t end_fog_sectors = NG_READ_16(ng_savegame_buffer, offset);
					if (end_fog_sectors != 0) {
						const MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);
#if T4P_LEGACY_SAVES
						// The port's saves of before log 1030 hold tomb4's 20 blocks in a
						// level whose script has no FogRange=, where TRNG's fog ends at the
						// World far view: the level's own end holds there. No trigger of an
						// installed game sets 20 blocks in such a level. And -32768: see
						// the start, above.
						if ((ng_script_is_trng && end_fog_sectors == DEFAULT_FOG_END_BLOCKS && !environment_info->fog_range_in_script)
						        || end_fog_sectors == INT16_MIN)
							LevelFogEnd = (float)environment_info->fog_end_range;
						else
#else
						(void)environment_info;
						if (end_fog_sectors == INT16_MIN)
							T4POldSaveForm("the fog switched off as before log 1029");
#endif
							LevelFogEnd = float(end_fog_sectors) * float(BLOCK_SIZE);
					}

					int32_t fog_color = NG_READ_32(ng_savegame_buffer, offset);

					SetDistanceFogColor(
					    ((fog_color & 0x00ff0000) >> 16),
					    ((fog_color & 0x0000ff00) >> 8),
					    ((fog_color & 0x000000ff) >> 0)
					);

					NGRestoreFogStartBlocks((int16_t)NG_READ_16(ng_savegame_buffer, offset));
					int16_t max_fog_bulb_distance = NG_READ_16(ng_savegame_buffer, offset);   // TRNG does not read it either

					// The reserved tail: 100 dwords in TRNG 1.3.x, 25 in 1.2.2.x (TR
					// Requiem's Windows save, log 1052).
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
				case 0x8012: { // ELEVATORS (log 1053; NGWriteElevators) - the port's own saves go by 0x8456
					const uint16_t elevator_count = NG_READ_16(ng_savegame_buffer, offset);
					if (!block_is_ports && elevator_count == ng_elevator_count &&
					        block_size >= 3 + elevator_count * (NG_ELEVATOR_TRNG_RECORD_BYTES / 2)) {
						for (int32_t i = 0; i < elevator_count; i++)
							NGElevatorTakeTrngRecord(i, (const uint8_t *)ng_savegame_buffer + offset + i * NG_ELEVATOR_TRNG_RECORD_BYTES);
					} else if (!block_is_ports) {
						NGLog(NG_LOG_TYPE_ERROR, "savegame: %u elevators, this level's script has %d - left out",
						      elevator_count, ng_elevator_count);
					}
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
				case 0x8013: { // MIRRORS (log 1242; NGWriteHiddenRoomsOff)
					const uint16_t room_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < room_count && 3 + (uint32_t)(i + 1) <= block_size; i++) {
						const uint16_t hidden_room = NG_READ_16(ng_savegame_buffer, offset);
						T4PSwitchHiddenRoom(hidden_room, false);
					}
					break;
				}
				case 0x8019: { // SWAP_MESH (log 1053; NGNoteMeshSwapRecord)
					const uint16_t swap_count = NG_READ_16(ng_savegame_buffer, offset);
					NGResetMeshSwapRecords();
					for (int32_t i = 0; i < swap_count && 3 + (uint32_t)(i + 1) * 3 <= block_size; i++) {
						const uint16_t way = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t slot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t other_slot = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreMeshSwapRecord(way, slot, other_slot, !block_is_ports);
					}
					break;
				}
				case 0x804F: { // SWAP_SINGLE_MESH (TRNG 1.3.1.0, log 1247; NGExchangeLaraSingleMesh)
					const uint16_t single_count = NG_READ_16(ng_savegame_buffer, offset);
					NGResetSingleMeshSwaps();
					for (int32_t i = 0; i < single_count && 3 + (uint32_t)(i + 1) * 4 <= block_size; i++) {
						uint16_t words[4];
						for (int32_t k = 0; k < 4; k++) {   // NG_READ_16 is more than one statement - keep the braces
							words[k] = NG_READ_16(ng_savegame_buffer, offset);
						}
						NGRestoreSingleMeshSwap(words, !block_is_ports);
					}
					break;
				}
				case 0x8051: { // SLOT_INFO (TRNG 1.3.1.0, log 1251; NGWriteSlotScales)
					const uint16_t scaled_count = NG_READ_16(ng_savegame_buffer, offset);
					NGResetSlotScales();
					for (int32_t i = 0; i < scaled_count && 3 + (uint32_t)(i + 1) * 7 <= block_size; i++) {
						const uint16_t slot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t percent = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t y_offset = NG_READ_16(ng_savegame_buffer, offset);
						offset += 4 * sizeof(uint16_t);
						NGSetSlotScale(slot, percent, (int16_t)y_offset);
					}
					break;
				}
				case 0x801A: { // STATUS_GTRIGGERS
					// Two layouts are accepted, see NGWriteGlobalTriggerState.
					// TRNG's (and now ours) is one entry per GlobalTrigger
					// RECORD in parse order; savegames written by older builds
					// of this port hold one entry per trigger ID across the
					// whole MAX_NG_GLOBAL_TRIGGERS array. A count equal to the
					// level's record count means the former - the two can only
					// be confused by a level whose record count happens to
					// equal the array size, which would also make the two
					// layouts identical.
					uint16_t global_trigger_count = NG_READ_16(ng_savegame_buffer, offset);
					NG_LEVEL_RECORD_DATA* records = ng_levels[gfCurrentLevel].records;
					uint32_t level_count = records ? records->global_trigger_count : 0;

					// Identify the legacy layout by what is actually distinctive
					// about it - it always announced exactly the array size -
					// rather than by "the count matches this level's records".
					// That equality test looked equivalent but was not: any fix
					// that changes how many records a level yields breaks it for
					// every save written before the fix. Raising the id ceiling
					// so Kitten Adventure's id 3000 is kept did exactly that, and
					// the old test would then have restored that level's saves
					// through the wrong branch, applying flags to unrelated ids.
#if T4P_LEGACY_SAVES
					bool per_record = (records != NULL && global_trigger_count != MAX_NG_GLOBAL_TRIGGERS);
#else
					const bool per_record = (records != NULL);
					if (global_trigger_count == MAX_NG_GLOBAL_TRIGGERS && level_count != MAX_NG_GLOBAL_TRIGGERS) {
						T4POldSaveForm("the GlobalTriggers' states by their numbers (not read)");
						offset += (size_t)global_trigger_count * sizeof(uint16_t);
						break;
					}
#endif

					int32_t gt_spent_shots = 0;
					for (uint32_t i = 0; i < global_trigger_count; i++) {
						// Always consume the word, even when it cannot be
						// applied: skipping the read would desynchronise every
						// remaining entry in the chunk.
						uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
						int32_t target;

						if (per_record) {
							// A per-record chunk longer than this level's record
							// table can only be stale data; consume and ignore.
							if (i >= level_count) {
								continue;
							}
							target = records->global_trigger_table[i].record_id;
							// A plain FGT_SINGLE_SHOT trigger that fired in a build of this port from before
							// log 694 was left waiting instead of disabled; nothing in either engine sets the
							// waiting bit on one today. NOT behind T4P_LEGACY_SAVES (log 1293): the savegames
							// converted by log 1292 hold it still. The repair of the time sat in the trigger's
							// first evaluation (trng_globaltrigger.cpp), and a conversion writes its file
							// before that. Here a load makes it good, and CONVERT= with it. The 83 that held
							// it were converted again on 2026-12-22: this goes with the switched-off readers.
							const uint32_t shot = records->global_trigger_table[i].record.flags;
							if ((flags & FGT_PAUSE_ONE_SHOT) && (shot & FGT_SINGLE_SHOT) && !(shot & FGT_SINGLE_SHOT_RESUMED)) {
								flags = (uint16_t)((flags & ~FGT_PAUSE_ONE_SHOT) | FGT_DISABLED);
								gt_spent_shots++;
							}
						} else {
							target = (int32_t)i;
						}

						if (target >= 0 && target < MAX_NG_GLOBAL_TRIGGER_ID) {
							ng_global_trigger_states[target].is_disabled = flags & FGT_DISABLED;
							ng_global_trigger_states[target].is_halted = flags & FGT_PAUSE_ONE_SHOT;
						} else {
							NGLog(NG_LOG_TYPE_ERROR, "GTrigger overflow!");
						}
					}
					if (gt_spent_shots)
						Log(1, "savegame: level %d: %d single-shot GlobalTrigger(s) saved as waiting by a build before log 694 - spent, as they are",
						    gfCurrentLevel, gt_spent_shots);
					break;
				}
				case 0x801C: { // ROOM_FLAGS
					uint16_t room_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < room_count; i++) {
						uint16_t room_flags = NG_READ_16(ng_savegame_buffer, offset);
						// 0xFFFF is the writer's "no room here" (a flip alternate),
						// and TRNG's reader (0x100cb9ec) skips it whatever the
						// resolver says. Ours did not: a save from the original, or
						// one of ours from before log 711 - whose table was filled
						// the other way round - would have OR-ed all sixteen bits
						// into a room's flags.
						if (i < number_rooms && room_flags != 0xFFFF) {
							int32_t room_index = NGFindIndexForRoom(i);
							if (room_index != -1 && room_index < number_rooms) {
								uint16_t new_room_flags = room[room_index].flags & ~0x1C35;
								new_room_flags |= room_flags;

#if T4P_LEGACY_SAVES
								// A swamp room TRNG cleaned of its water flag at the
								// level load (patch 0x94): a save of this port from
								// before log 835 carries the flag (see
								// NGSwampRoomsAreNotWater).
								if ((new_room_flags & ROOM_SWAMP) && (new_room_flags & ROOM_UNDERWATER) && NGSwampRoomKeepsNoWaterFlag(i)) { // i: the room as built
									new_room_flags &= ~ROOM_UNDERWATER;

									if (T4P_GETENV("T4P_DEBUG_SWAMP")) {
										fprintf(stderr, "[SWAMP] room %d: the save's water flag dropped on load\n", i);
										fflush(stderr);
									}
								}
#endif

								room[room_index].flags = new_room_flags;
							}
						}
					}
					break;
				}
				case 0x801D: { // WEATHER_INTENSITY
					// One byte a room, the room as built: its rain / snow intensity,
					// which flipeffect 117 can change (TRNG reader 0x100b2cf9; it then
					// clears both "last room" marks, as the flipeffect does).
					uint16_t room_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < room_count; i++) {
						uint8_t weather_intensity = NG_READ_8(ng_savegame_buffer, offset);
						if (i < number_rooms && i < NG_ROOM_WATER_INTENSITY_SIZE)
							ng_room_water_intensity[i] = weather_intensity;
					}
					// A chunk's size is counted in words, so an odd room count
					// leaves one pad byte (TRNG's writer and ours both write it;
					// TRNG's reader copies the bytes out and walks on by the
					// size word). Step over it - until log 851 the size check
					// below called every such save a "size of block mismatch".
					if (room_count & 1) {
						offset += sizeof(uint8_t);
					}
					NGWeatherRoomIntensityChanged();
					break;
				}
				case 0x804D: { // OCB_ITEMS
					uint16_t item_ocb_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < item_ocb_count; i++) {
						uint16_t item_ocb = NG_READ_16(ng_savegame_buffer, offset);
						ITEM_INFO *item = T4PlusGetItemInfoForID(i);
						if (item) {
							item->trigger_flags = item_ocb;
						}
					}
					break;
				}
				case 0x801E: { // STATUS_ORGANIZER (log 1051; NGWriteStatusOrganizer)
					// Kept until every chunk is read: the times in it are by the
					// counter of chunk 0x800F, which TRNG writes further on.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t status_organizer_count = NG_READ_16(ng_savegame_buffer, offset);
					ng_saved_organizers.clear();
					for (uint32_t i = 0; i < status_organizer_count && offset + 4 * sizeof(uint16_t) <= chunk_end; i++) {
						NG_STATUS_ORGANIZER saved;
						saved.enabled = NG_READ_16(ng_savegame_buffer, offset);
						saved.next = NG_READ_16(ng_savegame_buffer, offset);
						saved.start = NG_READ_32(ng_savegame_buffer, offset);
						ng_saved_organizers.push_back(saved);
					}
					offset = chunk_end;
					break;
				}
				case 0x8032: { // MINI_SHOT - stepped over on purpose (log 1012)
					// TRNG's picture for its savegame panel. The port's panel shows its
					// own (0x8460); a Windows save shows none there.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					NGLog(NG_LOG_TYPE_NOTE,
					      "NGReadNGSavegameBuffer: chunk 0x8032 (TRNG's savegame-panel picture, %u bytes) stepped over",
					      (uint32_t)(block_size > 2 ? (block_size - 2) * sizeof(uint16_t) : 0));
					offset = chunk_end;
					break;
				}
				case 0x8011: { // PRINT_STRING
					uint32_t color = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t position = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
					uint8_t blink_speed = NG_READ_8(ng_savegame_buffer, offset);
					uint8_t flags_micro = NG_READ_8(ng_savegame_buffer, offset);
					uint8_t def_flags_micro = NG_READ_8(ng_savegame_buffer, offset);
					uint8_t def_all_flags_micro = NG_READ_8(ng_savegame_buffer, offset);
					uint32_t def_color = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t def_position = NG_READ_16(ng_savegame_buffer, offset);
					uint8_t def_blink_speed = NG_READ_8(ng_savegame_buffer, offset);
					uint16_t def_flags = NG_READ_16(ng_savegame_buffer, offset);
					uint8_t unused = NG_READ_8(ng_savegame_buffer, offset);
					// Flip 66 stores <&>/(E) as they are (0x1009dd60), so a value
					// equal to TRNG's level-start default is "never set" - which is
					// UNSET here, keeping the TextFormat= fallback (log 664).
					// Since log 954 the level start's own value (the level's
					// TextFormat=, which a Windows save and the port's newer ones
					// hold here) reads as UNSET too; the file's default stays for
					// the port's older saves. Either way the same colour is drawn.
					uint16_t start_color, start_position, start_format;
					NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
					const uint16_t saved_color = (uint16_t)(color & 0xffff);
					ng_persistent_print_style.color_cl =
					        (saved_color == (uint16_t)def_color || saved_color == start_color) ? NG_PRINT_STYLE_UNSET : saved_color;
					ng_persistent_print_style.alignment_ft =
					        (position == def_position || position == start_position) ? NG_PRINT_STYLE_UNSET : position;
					// +9, the current print size (flipeffect 81). A save from before
					// log 763 holds 0 here; in a level whose TextFormat= has size
					// bits that reads as "81 set normal size" - only prints made
					// with the current settings (64 / 65) are affected.
					NGRestorePrintSizeByte(flags_micro);
					// +6's blink bit and +8, the blink speed (log 1221): what TRNG's
					// own reader restores. The port writes the level start's here;
					// its chunk 0x844B, read later, holds the truth when they differ.
					NGRestoreTextBlink((flags & FT_BLINK_CHARS) != 0, blink_speed);
					break;
				}
				case 0x8014: { // BLIND_SAVE
					uint16_t blind_savegame_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < blind_savegame_count; i++) {
						uint8_t blind_savegame = NG_READ_8(ng_savegame_buffer, offset);
					}
					if (blind_savegame_count & 1) {
						offset += sizeof(uint8_t); // the pad byte - see 0x801D
					}
					break;
				}
				case 0x8015: { // CASUALE
					total_causale = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < total_causale; i++) {
						uint16_t causale = NG_READ_16(ng_savegame_buffer, offset);
					}
					break;
				}
				case 0x8433: { // T4Plus: flipmap alternation (FE 333/334)
					uint16_t alt_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < alt_count; i++) {
						uint16_t flip_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t interval = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t counter = NG_READ_16(ng_savegame_buffer, offset);
						if (flip_id < MAX_FLIPMAPS) {
							ng_flipmap_alternation[flip_id].active = true;
							ng_flipmap_alternation[flip_id].interval = interval > 0 ? interval : 1;
							ng_flipmap_alternation[flip_id].counter = counter > 0 ? counter : 1;
						}
					}
					break;
				}
				case 0x8434:   // T4Plus: damage-room bar state (Damage=)
				case 0x8450: { // T4Plus: cold-water freeze bar state
					const bool cold = block_type == 0x8450;
					NG_ROOM_BAR *bar = cold ? &ng_cold_bar : &ng_damage_bar;
					uint16_t first_word = NG_READ_16(ng_savegame_buffer, offset);
					int32_t value = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
					NGReadRoomBarState(bar, cold ? &current_cold_water_setup : &current_damage_room_setup, block_size, first_word, value);
					if (block_size >= 6) {
						int16_t blink_timer = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						bar->blink_timer = blink_timer > 0 && blink_timer <= 30 ? blink_timer : 0;
					}
					break;
				}
				case 0x844D: { // T4Plus: organizer runtime state
					uint16_t organizer_state_count = NG_READ_16(ng_savegame_buffer, offset);
					// The entry was 4 words before the organizer gained its
					// next_appointment index and is 5 now. Measure the stride from
					// the chunk's own size rather than assuming it, so a save from
					// the older build still loads - and CONVERT it, because the two
					// layouts do not merely differ in width, they mean different
					// things: the old `tick` was ticks since the organizer STARTED,
					// measured against absolute appointment times, while the new one
					// is ticks since the last appointment FIRED. Our absolute times
					// are a prefix sum, so the old value maps exactly onto the new
					// pair: the pending appointment is the first whose absolute time
					// is still ahead, and the new tick is the remainder past the one
					// before it.
					bool has_next_index = organizer_state_count > 0 &&
					                      block_size >= (uint32_t)(3 + organizer_state_count * 5);
#if !T4P_LEGACY_SAVES
					if (organizer_state_count > 0 && !has_next_index) {
						T4POldSaveForm("Organizers counted from their start (not read)");
						offset = start_offset + (block_size * sizeof(uint16_t));
						break;
					}
#endif
					for (int32_t i = 0; i < organizer_state_count; i++) {
						uint16_t record_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t enabled = NG_READ_16(ng_savegame_buffer, offset);
						int32_t tick = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						int32_t next_appointment = 0;
						if (has_next_index)
							next_appointment = (int32_t)NG_READ_16(ng_savegame_buffer, offset);
						if (record_id < MAX_NG_ORGANIZERS) {
							ng_organizers_from_844d.push_back(record_id);   // it wins over 0x801E
							ng_organizer_states[record_id].is_enabled = enabled != 0;
#if T4P_LEGACY_SAVES
							if (has_next_index) {
								ng_organizer_states[record_id].current_tick = tick;
								ng_organizer_states[record_id].next_appointment = next_appointment;
							} else {
								NGRestoreLegacyOrganizerTick(record_id, tick);
							}
#else
							ng_organizer_states[record_id].current_tick = tick;
							ng_organizer_states[record_id].next_appointment = next_appointment;
#endif
						}
					}
					break;
				}
				case 0x8437: { // T4Plus: NG action 55/56/57 position slots
					uint16_t slot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < slot_count; i++) {
						uint16_t slot_key = NG_READ_16(ng_savegame_buffer, offset);
						int32_t slot_value = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						NGSetPositionSlot(slot_key, slot_value);
					}
					break;
				}
				case 0x8436: { // T4Plus: flipeffect 91 invulnerability
					int32_t frames = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
					// Old layout (4 words) carried only the countdown; the
					// current one (6 words) adds the visual effect id and the
					// blink phase. Branch on the chunk's own size so both load.
					int32_t effect = 0;
					int32_t alpha = -1;
					if (block_size >= 6) {
						effect = NG_READ_16(ng_savegame_buffer, offset);
						alpha = NG_READ_16(ng_savegame_buffer, offset);
					}
#if !T4P_LEGACY_SAVES
					else
						T4POldSaveForm("Lara's protection as its countdown alone");
#endif
					NGRestoreLaraInvulnerableFrames(frames, effect, alpha);
					break;
				}
				case 0x8435: { // T4Plus: AkyVMix02 plugin variable bank
					uint16_t var_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < var_count; i++) {
						uint16_t var_index = NG_READ_16(ng_savegame_buffer, offset);
						int32_t var_value = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						NGAkyVMix02SetVariable(var_index, var_value);
					}
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8442: { // T4Plus: diary contents (flipeffects 219/220/221) - saves before log 1011
					uint16_t entry_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < entry_count; i++) {
						uint16_t diary_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t string_id = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreDiaryEntry(diary_id, string_id);
					}
					break;
				}
#endif
				case 0x8441: { // T4Plus: flipeffect 107 weapons disabled
					uint16_t weapons_disabled = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreLaraWeaponsDisabled(weapons_disabled);
					break;
				}
				case 0x844F: { // T4Plus: last value typed into a keypad
					uint16_t low = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t high = NG_READ_16(ng_savegame_buffer, offset);
					ng_last_keypad_value = (int32_t)(((uint32_t)high << 16) | low);
					break;
				}
				case 0x8465: { // T4Plus: ClassicInventory compass / Load / Save quantities
					int32_t qty[3];
					for (int32_t i = 0; i < 3; i++)
						qty[i] = NG_READ_16(ng_savegame_buffer, offset);
					NGCinvRestorePrivateQtys(qty);
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x8465: ClassicInventory compass=%d load=%d save=%d\n", qty[0], qty[1], qty[2]);
						fflush(stderr);
					}
					break;
				}
				case 0x846C: { // T4Plus: TokyoSU's "monks attack Lara" (log 856)
					const uint16_t on = NG_READ_16(ng_savegame_buffer, offset);
					NGTokyoSUSetMonksAttackLara(on != 0);
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x846C: TokyoSU monks attack Lara=%u\n", (uint32_t)on);
						fflush(stderr);
					}
					break;
				}
				case 0x846E: { // T4Plus: flipeffect 106's backup slots, by end state (log 891)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t slot_count = NG_READ_16(ng_savegame_buffer, offset);
					std::vector<std::pair<uint16_t, uint16_t>> slots;   // and its mesh count
					for (int32_t i = 0; i < slot_count && offset + 2 * sizeof(uint16_t) <= chunk_end; i++) {
						const uint16_t slot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t n = NG_READ_16(ng_savegame_buffer, offset);
						slots.push_back({ slot, n });
						for (int32_t m = 0; m < n && offset + sizeof(uint16_t) <= chunk_end; m++) {
							const uint16_t entry = NG_READ_16(ng_savegame_buffer, offset);
							if (entry != 0xffff)
								NGRestoreSkinBackupSlotMesh(slot, m, entry, false,   // checks slot, mesh and entry
								                            ng_hub_block_reading || !NGWasLaraMeshRestoredFromClassicChunk(m));
						}
						if (T4P_GETENV("T4P_DEBUG_SKIN_MESHES") && slot < NUMBER_OBJECTS && objects[slot].loaded) {
							fprintf(stderr, "NG_0x846E: slot %u, %u meshes restored, now:", slot, n);
							for (int32_t m = 0; m < (int32_t)objects[slot].nmeshes; m++)
								fprintf(stderr, " %d", NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + m * 2]));
							fprintf(stderr, "\n");
							fflush(stderr);
						}
					}
					// The alternates (log 1234); a save from before ends here.
					for (const auto &saved : slots) {
						for (int32_t m = 0; m < saved.second && offset + sizeof(uint16_t) <= chunk_end; m++) {
							const uint16_t entry = NG_READ_16(ng_savegame_buffer, offset);
							if (entry != 0xffff)
								NGRestoreSkinBackupSlotMesh(saved.first, m, entry, true, false);
						}
					}
					// Joints and hair that took over the level's stitching (log 1247); a save from before ends here.
					if (offset + sizeof(uint16_t) <= chunk_end) {
						const uint16_t headers = NG_READ_16(ng_savegame_buffer, offset);
						for (int32_t i = 0; i < headers && offset + 6 * sizeof(uint16_t) <= chunk_end; i++) {
							uint16_t header[6];
							for (int32_t k = 0; k < 6; k++) {
								header[k] = NG_READ_16(ng_savegame_buffer, offset);
							}
							NGRestoreGivenMeshHeader(header);   // checks the mesh entry
						}
					}
					offset = chunk_end;
					break;
				}
				case 0x846F: { // T4Plus: Plugin_Cranes' falling items (log 894)
					const uint16_t records = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < records; i++) {
						uint16_t w[11];
						for (int32_t k = 0; k < 11; k++) {   // NG_READ_16 is more than one statement - keep the braces
							w[k] = NG_READ_16(ng_savegame_buffer, offset);
						}
						NGCranesRestoreFallingItem(w);   // checks the item index
						if (T4P_GETENV("T4P_DEBUG_CRANE")) {
							fprintf(stderr, "NG_0x846F: falling item %d restored (speed %d, flags %#x)\n", (int32_t)(int16_t)w[0],
							        (int32_t)((uint32_t)w[1] | ((uint32_t)w[2] << 16)), (uint32_t)w[9]);
							fflush(stderr);
						}
					}
					break;
				}
				case 0x846D: { // T4Plus: TokyoSU's copy of Lara's poison (log 874)
					const int16_t gas_poisoned = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					const int16_t gas_dpoisoned = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					NGTokyoSUSetGasPoison(gas_poisoned, gas_dpoisoned);
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x846D: TokyoSU gas poison copy %d/%d\n", (int32_t)gas_poisoned,
						        (int32_t)gas_dpoisoned);
						fflush(stderr);
					}
					break;
				}
				case 0x8469: { // T4Plus: the ring ClassicInventory opens on
					const int32_t sel_ring = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					NGCinvSetSelectedRing(sel_ring);            // clamps to a ring id
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x8469: ClassicInventory ring=%d\n", sel_ring);
						fflush(stderr);
					}
					break;
				}
				case 0x8471: { // T4Plus: AkyVMix03's enemy bar sets (log 896)
					// The reader measures: a set count, then that many blocks of
					// NG_AKYVMIX03_BAR_SAVE_WORDS; a shorter chunk is ignored.
					const uint16_t n = NG_READ_16(ng_savegame_buffer, offset);
					if (block_size >= (uint32_t)(3 + n * NG_AKYVMIX03_BAR_SAVE_WORDS)) {
						for (int32_t i = 0; i < n; i++) {   // NG_READ_16 is more than one statement - keep the braces
							uint16_t words[NG_AKYVMIX03_BAR_SAVE_WORDS];
							for (int32_t w = 0; w < NG_AKYVMIX03_BAR_SAVE_WORDS; w++) {
								words[w] = NG_READ_16(ng_savegame_buffer, offset);
							}
							if (i < NG_AKYVMIX03_BAR_SETS) {
								NGAkyVMix03SetEnemyBarState(i, words);
							}
						}
					}
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x8471: %u AkyVMix03 enemy bar sets\n", (uint32_t)n);
						fflush(stderr);
					}
					break;
				}
				case 0x8470: { // T4Plus: ClassicInventory's map markers (log 895)
					const uint16_t n = NG_READ_16(ng_savegame_buffer, offset);
					int16_t pairs[2 * 64];
					int32_t kept = 0;
					for (int32_t i = 0; i < n; i++) {   // NG_READ_16 is more than one statement - keep the braces
						const int16_t idx = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						const int16_t marker = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						if (kept < 64) { pairs[2 * kept] = idx; pairs[2 * kept + 1] = marker; kept++; }
					}
					NGCinvRestoreMapMarkers(pairs, kept);   // checks the item index
					break;
				}
				case 0x8466: { // T4Plus: ClassicInventory plugin-made item quantities
					int32_t new_qty[NG_CINV_NEW_ITEM_COUNT];
					for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++)
						new_qty[i] = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					NGCinvRestoreNewItemQtys(new_qty);
					break;
				}
				case 0x8467: { // T4Plus: FLEP "Quake camera" earthquake state (log 748; since log 1108 in FLEP's 0x8046 where its patches.dll saves it - read for older saves)
					uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
					int16_t quake_item = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					uint16_t status = NG_READ_16(ng_savegame_buffer, offset);
					NGFlepQuakeSetState((int32_t)(lo | (hi << 16)), quake_item, status ? 1 : 0);
					break;
				}
				case 0x8464: { // T4Plus: small port state (see NGWriteSmallPortState)
					NGAkyVMixSavedState aky;
					aky.invulnerable_item = -1;
					aky.infinite_ammo_item = -1;
					aky.flags = NG_READ_16(ng_savegame_buffer, offset);
					aky.checkpoint_mask = NG_READ_16(ng_savegame_buffer, offset);
					aky.quake_type = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
					aky.quake_intensity = (int32_t)(lo | (hi << 16));
					lo = NG_READ_16(ng_savegame_buffer, offset);
					hi = NG_READ_16(ng_savegame_buffer, offset);
					aky.quake_start_intensity = (int32_t)(lo | (hi << 16));
					lo = NG_READ_16(ng_savegame_buffer, offset);
					hi = NG_READ_16(ng_savegame_buffer, offset);
					aky.quake_frames_left = (int32_t)(lo | (hi << 16));
					uint16_t rope_a = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t rope_b = NG_READ_16(ng_savegame_buffer, offset);
					NGAkyVMixRestoreSavedState(&aky);
					lara_tightrope_extrastate.TightRopeOnCount = (uint8_t)(rope_a & 0xff);
					lara_tightrope_extrastate.TightRopeOff = (uint8_t)(rope_a >> 8);
					lara_tightrope_extrastate.TightRopeFall = (uint8_t)(rope_b & 0xff);
					NGTokyoSUSetEvilLaraFallingMask((uint16_t)(rope_b >> 8));
					if (block_size >= 25) {
						uint16_t far_view = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flash = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flash_rg = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flash_b = NG_READ_16(ng_savegame_buffer, offset);
						NGFogRampSavedState fog;
						fog.flags = NG_READ_16(ng_savegame_buffer, offset);
						lo = NG_READ_16(ng_savegame_buffer, offset);
						hi = NG_READ_16(ng_savegame_buffer, offset);
						uint32_t bits = lo | (hi << 16);
						memcpy(&fog.from, &bits, sizeof(bits));
						lo = NG_READ_16(ng_savegame_buffer, offset);
						hi = NG_READ_16(ng_savegame_buffer, offset);
						bits = lo | (hi << 16);
						memcpy(&fog.to, &bits, sizeof(bits));
						fog.period = NG_READ_16(ng_savegame_buffer, offset);
						lo = NG_READ_16(ng_savegame_buffer, offset);
						hi = NG_READ_16(ng_savegame_buffer, offset);
						fog.tick = (int32_t)(lo | (hi << 16));
						NGRestoreFarViewOverride((uint8_t)(far_view & 0xff));
						if (flash & 1) {
							FlashFader = (int16_t)flash;
							FlashFadeR = (int16_t)(flash_rg & 0xff);
							FlashFadeG = (int16_t)(flash_rg >> 8);
							FlashFadeB = (int16_t)(flash_b & 0xff);
						}
						if (fog.flags & 1)
							NGRestoreFogRampSavedState(&fog);
						if (block_size >= 26) {
							// Plugin_Freeclimbing_Krystian's leg byte: here in saves of ours before log 1125; since
							// then in TRNG's 0x8046 (read earlier in the file) and 0 here - a 0 is not restored, the
							// level start has already cleared it.
							const uint16_t freeclimb = NG_READ_16(ng_savegame_buffer, offset);
							if (freeclimb)
								NGFreeclimbRestoreSavedState(freeclimb);
						}
						if (block_size >= 27) {
							// AkyVMix01's invulnerable enemy (flipeffect 542), item + 1.
							int32_t invulnerable = (int32_t)NG_READ_16(ng_savegame_buffer, offset) - 1;
							if (invulnerable >= 0 && invulnerable < level_items)
								NGAkyVMix01RestoreInvulnerableEnemy(invulnerable);
						}
						if (block_size >= 32) {
							// AkyVMix03's enemy bar sets that are on (flipeffect 604).
							for (int32_t i = 0; i < 5; i++)
								NGAkyVMix03SetEnemyBarSet(i, NG_READ_16(ng_savegame_buffer, offset));
						}
						if (block_size >= 34) {
							lara_tightrope_extrastate.Ocb = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							lara_tightrope_extrastate.NoKeys = NG_READ_16(ng_savegame_buffer, offset) ? 1 : 0;
						}
						if (block_size >= 35) {
							// AkyVMix01's Baddy with infinite ammunition (flipeffect 548), item + 1.
							int32_t infinite_ammo = (int32_t)NG_READ_16(ng_savegame_buffer, offset) - 1;
							if (infinite_ammo >= 0 && infinite_ammo < level_items)
								NGAkyVMix01RestoreInfiniteAmmoBaddy(infinite_ammo);
							if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
								fprintf(stderr, "AKYVMIX01_FLIP548: restored from the savegame - infinite item %d\n", infinite_ammo);
								fflush(stderr);
							}
						}
						if (block_size >= 40) {
							// AkyVMix01's held mutant (flipeffect 554).
							int32_t rage_mode = NG_READ_16(ng_savegame_buffer, offset);
							int32_t rage_item = (int32_t)NG_READ_16(ng_savegame_buffer, offset) - 1;
							int16_t rage_time = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							uint32_t rage_lo = NG_READ_16(ng_savegame_buffer, offset);
							uint32_t rage_hi = NG_READ_16(ng_savegame_buffer, offset);
							if ((rage_mode == 1 || rage_mode == 2) && rage_item >= 0 && rage_item < level_items)
								NGAkyVMix01RestoreMutantRage(rage_mode, rage_item, rage_time, (int32_t)(rage_lo | (rage_hi << 16)));
							if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
								fprintf(stderr, "AKYVMIX01_FLIP554: restored from the savegame - mode %d, held item %d, time %d, counter %d\n",
								        rage_mode, rage_item, (int32_t)rage_time, (int32_t)(rage_lo | (rage_hi << 16)));
								fflush(stderr);
							}
						}
						if (block_size >= 41)
							NGSetCameraTurn((int16_t)NG_READ_16(ng_savegame_buffer, offset));
						if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
							fprintf(stderr, "NG_0x8464: far view=%u flash=%u rgb=(%u,%u,%u) fog flags=%u from=%.0f to=%.0f period=%d tick=%d\n",
							        far_view, flash, flash_rg & 0xff, flash_rg >> 8, flash_b & 0xff,
							        fog.flags, fog.from, fog.to, fog.period, fog.tick);
							fflush(stderr);
						}
					}
					if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
						fprintf(stderr, "NG_0x8464: flags=%u checkpoints=0x%x quake type=%d intensity=%d frames_left=%d "
						        "tightrope on=%u off=%u fall=%u ocb=%d keys_off=%u twins=0x%x\n",
						        aky.flags, aky.checkpoint_mask, (int32_t)aky.quake_type, aky.quake_intensity,
						        aky.quake_frames_left, rope_a & 0xff, rope_a >> 8, rope_b & 0xff,
						        (int32_t)lara_tightrope_extrastate.Ocb, (uint32_t)lara_tightrope_extrastate.NoKeys, rope_b >> 8);
						fflush(stderr);
					}
					break;
				}
				case 0x8440: { // T4Plus: flipeffects 99/105 whole-body skin swap
					uint16_t skin = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t joints = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t hair = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t scream = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreLaraSkinSlots(skin, joints, hair, scream, ng_hub_block_reading);
					break;
				}
				case 0x8439: { // T4Plus: flipeffect 100 Lara mesh swaps
					uint16_t swap_count = NG_READ_16(ng_savegame_buffer, offset);
					if (T4P_GETENV("T4P_DEBUG_MESH_RESTORE")) {
						fprintf(stderr, "NG_0x8439: swap_count=%u\n", swap_count);
						fflush(stderr);
					}
					for (int32_t i = 0; i < swap_count; i++) {
						uint16_t mesh = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t e_index = NG_READ_16(ng_savegame_buffer, offset);
						if (T4P_GETENV("T4P_DEBUG_MESH_RESTORE")) {
							fprintf(stderr, "NG_0x8439:   [%d] mesh=%u e_index=%u\n", i, mesh, e_index);
							fflush(stderr);
						}
						// Recording the source is not enough: the classic
						// restore has already rebuilt lara.mesh_ptrs and falls
						// back to the plain skin for meshes its mapping table
						// does not know (the flashlight hand is exactly such a
						// case - the beam lights restored but the flashlight
						// itself vanished on every reload). Re-apply through
						// NGSetLaraMeshSourceSlot, which runs the swap the same
						// way flipeffect 100 does - INCLUDING the (E)-index ->
						// slot resolution through TRNG's SET_STANDARD_MESH
						// table. The stored value is the raw script (E), so
						// saves written while (E) was misread as a raw slot id
						// (the missing-right-hand bug) heal on load.
						//
						// BUT: this record has no expiry. Flipeffect 100 stamps
						// it once and nothing clears it - if a weapon is drawn
						// afterwards (draw_shotgun_meshes and friends assign
						// lara.mesh_ptrs directly, bypassing this bookkeeping
						// entirely), the record silently goes stale while still
						// reading as "in use". Re-applying it unconditionally on
						// every later reload then overwrites a correctly
						// classic-restored weapon/held-item mesh with whatever
						// flipeffect 100 last set - e.g. a shotgun drawn after an
						// earlier "hands back to normal" call (mesh=10/13, E=8 ->
						// LARA_SKIN) vanished on every reload while the anim pose
						// and firing (both driven by gun_status/gun_type, not
						// mesh_ptrs) stayed correct, which is what made this look
						// like a mesh problem rather than a state problem.
						// Skip the re-apply when the classic chunk already
						// reproduced this exact mesh index (a mapping-table
						// match): that value reflects lara.mesh_ptrs AS IT WAS
						// at the moment of save and is authoritative whenever it
						// is available, so it wins over a possibly-stale record.
						if (!NGWasLaraMeshRestoredFromClassicChunk(mesh)) {
							NGSetLaraMeshSourceSlot(mesh, (int16_t)e_index);
						} else if (T4P_GETENV("T4P_DEBUG_MESH_RESTORE")) {
							fprintf(stderr, "NG_0x8439:   [%d] SKIPPED - classic chunk already restored mesh %u\n", i, mesh);
							fflush(stderr);
						}
					}
					break;
				}
				case 0x843A: { // T4Plus: AddEffect attachments (action 48/49)
					uint16_t attach_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < attach_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t effect_id = NG_READ_16(ng_savegame_buffer, offset);
						NGAddEffectToItem((int16_t)item, (uint8_t)effect_id);
					}
					break;
				}
				case 0x8476: { // T4Plus (log 1203): AddEffects on statics, actions 83 / 84
					const uint16_t static_effect_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < static_effect_count; i++) {
						const uint16_t static_id = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t effect_id = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t frames = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t phase = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreStaticAddEffect(static_id, (uint8_t)effect_id, frames, (uint8_t)(phase & 0xff), (uint8_t)(phase >> 8));
					}
					break;
				}
				case 0x8477: { // T4Plus (log 1211): the speeches and their text styles
					const size_t speech_end = start_offset + (block_size * sizeof(uint16_t));
					uint16_t words[NG_SPEECH_SAVE_MAX_WORDS];
					uint32_t count = 0;
					while (offset + 2 <= speech_end && count < NG_SPEECH_SAVE_MAX_WORDS) {
						words[count++] = NG_READ_16(ng_savegame_buffer, offset);
					}
					NGSpeechReadSave(words, count);
					break;
				}
				case 0x8478: { // T4Plus (log 1237): the cutscene actors and their basic collision
					const size_t actors_end = start_offset + (block_size * sizeof(uint16_t));
					uint16_t words[NG_CUTSCENE_ACTOR_SAVE_MAX_WORDS];
					uint32_t count = 0;
					while (offset + 2 <= actors_end && count < NG_CUTSCENE_ACTOR_SAVE_MAX_WORDS) {
						words[count++] = NG_READ_16(ng_savegame_buffer, offset);
					}
					offset = actors_end;
					NGCutsceneActorsReadSave(words, count);
					break;
				}
				case 0x8479: { // T4Plus (log 1244): what a CutScene= level blocks
					NG_CUTSCENE_LEVEL_SAVE cutscene;
					cutscene.keys = NG_READ_32(ng_savegame_buffer, offset);
					cutscene.keys_timed = NG_READ_32(ng_savegame_buffer, offset);
					cutscene.laras_keys = NG_READ_32(ng_savegame_buffer, offset);
					NGCutsceneLevelReadSave(cutscene);
					break;
				}
				case 0x8438: { // T4Plus: AkyVMix02 visible text panels
					uint16_t panel_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < panel_count; i++) {
						uint16_t panel_slot = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t panel_record = NG_READ_16(ng_savegame_buffer, offset);
						NGAkyVMix02SetPanelSlotRecord(panel_slot, panel_record);
					}
					break;
				}
				case 0x8457: { // T4Plus: AkyVMix03 flipeffect-603 sound-sample edits
					uint16_t sound_slot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < sound_slot_count; i++) {
						uint16_t sound_slot = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t sound_record = NG_READ_16(ng_savegame_buffer, offset);
						NGAkyVMix03SetSoundSlot(sound_slot, sound_record);
					}
					// The samples themselves are reloaded from the level file,
					// so restoring the slots is not enough - push them back out.
					NGAkyVMix03ReapplySoundSlots();
					break;
				}
				case 0x8458: { // T4Plus: NG action 59 (E)=2/3 progressive thaws
					uint16_t thaw_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < thaw_count; i++) {
						uint16_t thaw_item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t thaw_ticks = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t thaw_effect = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t base_y_low = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t base_y_high = NG_READ_16(ng_savegame_buffer, offset);
						int32_t base_y = (int32_t)((uint32_t)base_y_low | ((uint32_t)base_y_high << 16));
						NGRestoreItemThaw(thaw_item, thaw_ticks, thaw_effect, base_y);
					}
					break;
				}
				case 0x8459: { // T4Plus: flipeffect 406 infinite-camera lock
					uint16_t locked_camera = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t locked_item = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreInfiniteCameraLock(locked_camera, locked_item);
					break;
				}
				case 0x843B: { // T4Plus: AkyVMix02 flipeffect-595 sprite overlays
					uint16_t overlay_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < overlay_count; i++) {
						uint16_t overlay_slot = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t overlay_record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t overlay_phase = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t overlay_tick = NG_READ_16(ng_savegame_buffer, offset);
						NGAkyVMix02SetOverlaySlotState(overlay_slot, overlay_record, overlay_phase, overlay_tick);
					}
					break;
				}
				case 0x846B: { // T4Plus: AkyVMix02 flipeffect-596 drops on the lens
					uint16_t lens_record = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t lens_active = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t lens_mode = NG_READ_16(ng_savegame_buffer, offset);
					NGAkyVMix02SetLensDropsState(lens_record, lens_active, lens_mode);
					break;
				}
				case 0x843C: { // T4Plus: flipeffect-357 on-screen sprites
					uint16_t sprite_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < sprite_count; i++) {
						uint16_t record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t remaining = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t tick = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreVisibleShowSprite(record, remaining, tick);
					}
					break;
				}
				case 0x8452: { // T4Plus: permanent NG-extra subtitle slots
					uint16_t slot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < slot_count; i++) {
						uint16_t string_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t print_text_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t text_source = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t wtext_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t size_characters_sc = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t color_cl = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t alignment_ft = NG_READ_16(ng_savegame_buffer, offset);
						uint32_t frames_remaining = NG_READ_32(ng_savegame_buffer, offset);
						NGRestoreSubtitleSlot(string_id, (uint8_t)print_text_id, (int32_t)frames_remaining,
						                      (uint8_t)text_source, wtext_id, size_characters_sc,
						                      color_cl, alignment_ft);
					}
					break;
				}
				case 0x8455: { // T4Plus: script-killed slots (KILL_OBJECT heal exemption)
					uint16_t slot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < slot_count; i++) {
						uint16_t object_number = NG_READ_16(ng_savegame_buffer, offset);
						if (ng_script_killed_slot_count < NG_MAX_SCRIPT_KILLED_SLOTS) {
							ng_script_killed_slots[ng_script_killed_slot_count++] = object_number;
						}
					}
					if (T4P_GETENV("T4P_DEBUG_SCRIPT_KILL")) {
						fprintf(stderr, "SCRIPTKILL: read chunk, slot_count=%d total_count_now=%d\n",
						        (int32_t)slot_count, ng_script_killed_slot_count);
						fflush(stderr);
					}
					break;
				}
				case 0x8456: { // T4Plus: NGLE Elevator= state (trng_elevator.h)
					uint16_t elevator_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < elevator_count; i++) {
						uint16_t elevator_ngle_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t state = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t current_floor = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t target_floor = NG_READ_16(ng_savegame_buffer, offset);
						uint32_t base_y = NG_READ_32(ng_savegame_buffer, offset);
						uint16_t wait_timer = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t bounce_direction = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t last_keypad_selected_floor = NG_READ_16(ng_savegame_buffer, offset);

						bool matched = false;
						for (int32_t ei = 0; ei < ng_elevator_count; ei++) {
							NGElevatorRuntime &e = ng_elevators[ei];
							if (!e.configured || e.elevator_ngle_id != elevator_ngle_id)
								continue;
							matched = true;
							if (e.base_y != (int32_t)base_y) {
								NGLog(NG_LOG_TYPE_ERROR, "NGRestoreNGSavegameInfo: elevator %u base_y mismatch (fresh=%d saved=%u)",
								      elevator_ngle_id, e.base_y, base_y);
							}
							e.state = (int32_t)state;
							e.current_floor = (int32_t)current_floor;
							e.target_floor = (int32_t)target_floor;
							e.wait_timer = (int32_t)wait_timer;
							e.bounce_direction = (int16_t)bounce_direction;
							e.last_keypad_selected_floor = (int16_t)last_keypad_selected_floor;
							NGElevatorAfterRestore(ei);   // 0x8445 stands before this chunk
							break;
						}
						if (!matched) {
							// Not a fault - this level's script may have changed
							// since the save was written (level version mismatch).
							NGLog(NG_LOG_TYPE_ERROR, "NGRestoreNGSavegameInfo: saved elevator %u not found in this level, skipped", elevator_ngle_id);
						}
					}
					break;
				}
				case 0x8463: { // T4Plus: each creature's enemy, as an ITEM INDEX
					// The classic area's raw pointer is deliberately 0 now (see the
					// writer in savegame.cpp), so this is what restores the target.
					// An older save has no such chunk and still decodes its encoded
					// pointer on the classic path, so both forms load.
					uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					for (uint16_t n = 0; n < count; n++) {
						uint16_t item_index = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t enemy_index = NG_READ_16(ng_savegame_buffer, offset);
						if (item_index >= ITEM_COUNT)
							continue;
						ITEM_INFO *item = &items[item_index];
						if (!item->data)
							continue;
						CREATURE_INFO *creature = (CREATURE_INFO *)item->data;
						if (enemy_index < ITEM_COUNT) {
							creature->enemy = &items[enemy_index];
						} else if (enemy_index == 0xfffe) {
							creature->enemy = &creature->ai_target;
						} else if (enemy_index == 0xfffd) {
							creature->enemy = nullptr;
						}
#if !T4P_LEGACY_SAVES
						else if (enemy_index == 0xffff)
							T4POldSaveForm("a creature's enemy as \"not an item\" (before log 706)");
#endif
						// 0xffff (a pre-706 save): "not an item" - none, or the
						// creature's own ai_target. Keep what the classic restore
						// decided from reached_goal; forcing NULL here is what
						// lost an escort's waypoint.
					}
					break;
				}
				case 0x8445: { // T4Plus: in-flight NG item movement (actions 30-35)
					// This chunk is the complete picture of what was moving, and
					// the type-13 records already read out of 0x8007 put the same
					// moves into whichever lane was free. A lane-1 entry here does
					// not overwrite that - it lands beside it - so clear every
					// named item's lanes first, or a move whose lane 0 had finished
					// restores twice and travels twice as far (log 620 found the
					// static twin of this: the bottle overshot by its remaining
					// 3584 units).
					uint16_t move_count = NG_READ_16(ng_savegame_buffer, offset);
					const bool v2 = (move_count & NG_ITEM_MOVEMENT_CHUNK_V2) != 0;
					move_count &= (uint16_t)~NG_ITEM_MOVEMENT_CHUNK_V2;
#if !T4P_LEGACY_SAVES
					if (!v2 && move_count) {
						T4POldSaveForm("objects on the move without the lane's mark (before log 658; not read)");
						offset = start_offset + (block_size * sizeof(uint16_t));
						break;
					}
#endif
					uint32_t entries_offset = offset;
					for (int32_t i = 0; i < move_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						offset += NG_ITEM_MOVEMENT_SAVE_WORDS * sizeof(uint16_t);
						NGClearItemMovementLanes(item);
					}
					offset = entries_offset;
					uint16_t seen_items[512];
					int32_t seen_count = 0;
					for (int32_t i = 0; i < move_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t words[NG_ITEM_MOVEMENT_SAVE_WORDS];
						for (int32_t j = 0; j < NG_ITEM_MOVEMENT_SAVE_WORDS; j++) {
							words[j] = NG_READ_16(ng_savegame_buffer, offset);
						}
						bool seen = false;
						for (int32_t k = 0; k < seen_count; k++) {
							if (seen_items[k] == item) {
								seen = true;
								break;
							}
						}
						if (!seen && seen_count < 512)
							seen_items[seen_count++] = item;
						// v2: a dedicated marker. Pre-658: bit 0x10 was both the
						// lane-1 marker and the lane-0 param flag (log 658).
#if T4P_LEGACY_SAVES
						const bool lane1 = v2 ? (words[13] & NG_ITEM_MOVEMENT_LANE1_ENTRY) != 0
						                      : NGMovementEntryIsLane1Legacy(words, seen);
#else
						const bool lane1 = (words[13] & NG_ITEM_MOVEMENT_LANE1_ENTRY) != 0;
#endif
						NGRestoreMovingItemSaveData(item, words, lane1);
					}
					break;
				}
				case 0x803F: { // TRNG: TriggerGroup flags - the TGROUP_DISABLED "already performed" bit
					uint16_t group_count = NG_READ_16(ng_savegame_buffer, offset);
					if (NGTriggerGroupChunkIsIndexList()) {
						// TRNG <= 1.2.2.6: a list of the RECORD INDICES that are
						// spent (see NGWriteTriggerGroupFlags). Everything not listed
						// is armed - the level parse just reset every flag - so only
						// the DISABLED bit is carried, and an index the level does not
						// have is skipped where the real engine would write past its
						// table.
						const int32_t live_count = NGGetTriggerGroupRecordCount();
						// A save this port wrote BEFORE log 595 carries the per-record
						// form for this game too. An index list of the same length as
						// the record table can only be "every group spent", i.e. the
						// words 0,1,..,n-1 in order; anything else of that length is
						// the legacy form, and it is read as such (a flags word per
						// record) rather than as indices. `tools/trng_savegame_fix_803f.py`
						// rewrites such a file for the game's own engine.
						bool legacy = ((int32_t)group_count == live_count);
						if (legacy) {
							uint32_t probe = offset;
							for (int32_t i = 0; i < group_count && legacy; i++) {
								uint16_t w = NG_READ_16(ng_savegame_buffer, probe);
								if (w != (uint16_t)i)
									break;
								if (i == group_count - 1)
									legacy = false;
							}
						}
#if T4P_LEGACY_SAVES
						if (legacy) {
							NGLog(NG_LOG_TYPE_PRINT, "Savegame chunk 0x803F is in the pre-595 per-record form; reading it as such.");
							for (int32_t i = 0; i < group_count; i++) {
								uint16_t group_flags = NG_READ_16(ng_savegame_buffer, offset);
								NGRestoreTriggerGroupSaveWord(i, group_flags);
							}
							break;
						}
#else
						if (legacy && group_count > 0)
							T4POldSaveForm("the TriggerGroups' states one word a group in a game that lists them (before log 595)");
#endif
						for (int32_t i = 0; i < group_count; i++) {
							uint16_t record_index = NG_READ_16(ng_savegame_buffer, offset);
							if (record_index < live_count) {
								NGRestoreTriggerGroupSaveWord(record_index,
								        NGGetTriggerGroupSaveWord(record_index) | TGROUP_DISABLED);
							} else {
								NGLog(NG_LOG_TYPE_ERROR,
								      "Savegame chunk 0x803F names TriggerGroup record %u but level %d parses %d; skipped.",
								      (uint32_t)record_index, (int32_t)gfCurrentLevel, live_count);
							}
						}
						break;
					}
					// The chunk is positional - word i belongs to record i - so a count
					// that disagrees with this level's record count means the two parses
					// disagree and every word after the first difference would land on
					// the wrong group. TRNG has no such check because only TRNG ever
					// wrote its own file; for us the mismatch is the interesting event,
					// so say so instead of applying a misaligned restore.
					const int32_t live_count = NGGetTriggerGroupRecordCount();
					const bool aligned = ((int32_t)group_count == live_count);
					if (!aligned) {
						NGLog(NG_LOG_TYPE_ERROR,
						      "Savegame chunk 0x803F holds %u TriggerGroups but level %d parses %d; "
						      "skipping (one-shot groups will re-arm).",
						      (uint32_t)group_count, (int32_t)gfCurrentLevel, live_count);
					}
					for (int32_t i = 0; i < group_count; i++) {
						// NG_READ_16 advances `offset`, so it cannot be a call argument -
						// and it must run for every word either way, to keep `offset` in
						// step with the chunk's declared size.
						uint16_t group_flags = NG_READ_16(ng_savegame_buffer, offset);
						if (aligned) {
							NGRestoreTriggerGroupSaveWord(i, group_flags);
						}
					}
					break;
				}
				case 0x845F: { // T4Plus: a running PARAM_SET_CAMERA override (flipeffect 214)
					uint16_t set_camera_record = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t set_camera_frames = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreSetCameraSaveState(set_camera_record, set_camera_frames);
					break;
				}
				case 0x845E: { // T4Plus: the ClassicInventory ring's selected item (condition 103)
					// NG_READ_16 is a statement macro that advances `offset`,
					// so it cannot be used as a call argument.
					uint16_t cinv_selected = NG_READ_16(ng_savegame_buffer, offset);
					NGCinvSetSelectedInvItem((int16_t)cinv_selected);
					break;
				}
				case 0x8474: { // T4Plus: the ClassicInventory item used last (condition 104, log 983)
					uint16_t cinv_used = NG_READ_16(ng_savegame_buffer, offset);
					NGCinvSetUsedInvItem((int16_t)cinv_used);
					break;
				}
				case 0x845D: { // T4Plus: in-flight NG item movement on the PROFILE mover
					uint16_t move_count = NG_READ_16(ng_savegame_buffer, offset);
					const bool v2 = (move_count & NG_ITEM_MOVEMENT_CHUNK_V2) != 0;   // log 1143
					move_count &= (uint16_t)~NG_ITEM_MOVEMENT_CHUNK_V2;
#if !T4P_LEGACY_SAVES
					if (!v2 && move_count) {
						T4POldSaveForm("profile moves beside TRNG's record of them (before log 1143; not read)");
						offset = start_offset + (block_size * sizeof(uint16_t));
						break;
					}
#endif
					for (int32_t i = 0; i < move_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t words[NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS];
						for (int32_t j = 0; j < NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS; j++) {
							words[j] = NG_READ_16(ng_savegame_buffer, offset);
						}
						NGRestoreProfileMovingItemSaveData(item, words, v2);
					}
					break;
				}
				case 0x844C: { // T4Plus: in-flight NG static movement (flipeffect 166)
					// Same two passes as 0x8445 above, for the same reason.
					uint16_t move_count = NG_READ_16(ng_savegame_buffer, offset);
					const bool v2 = (move_count & NG_ITEM_MOVEMENT_CHUNK_V2) != 0;
					move_count &= (uint16_t)~NG_ITEM_MOVEMENT_CHUNK_V2;
					uint32_t entries_offset = offset;
					for (int32_t i = 0; i < move_count; i++) {
						uint16_t static_id = NG_READ_16(ng_savegame_buffer, offset);
						offset += NG_STATIC_MOVEMENT_SAVE_WORDS * sizeof(uint16_t);
						NGClearStaticMovementLanes(static_id);   // a profile move from 0x8007 stays (log 1142)
					}
					offset = entries_offset;
					for (int32_t i = 0; i < move_count; i++) {
						uint16_t static_id = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t words[NG_STATIC_MOVEMENT_SAVE_WORDS];
						for (int32_t j = 0; j < NG_STATIC_MOVEMENT_SAVE_WORDS; j++) {
							words[j] = NG_READ_16(ng_savegame_buffer, offset);
						}
						NGRestoreMovingStaticSaveData(static_id, words);
					}
					break;
				}
				case 0x8451: { // T4Plus: rideable minecart CARTINFO (mid-ride resume)
					// NG_READ_* are statement macros (they advance `offset`), so
					// read into locals first, then assemble the struct.
					uint16_t cart_item = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t speed = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t midpos = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t frontpos = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t turnx = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t turnz = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t turnlen = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t turnrot = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t yvel = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t gradient = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t packed = NG_READ_16(ng_savegame_buffer, offset);
					CARTINFO c = {};
					c.Speed = (int32_t)speed;
					c.MidPos = (int32_t)midpos;
					c.FrontPos = (int32_t)frontpos;
					c.TurnX = (int32_t)turnx;
					c.TurnZ = (int32_t)turnz;
					c.TurnLen = (int16_t)turnlen;
					c.TurnRot = (int16_t)turnrot;
					c.YVel = (int16_t)yvel;
					c.Gradient = (int16_t)gradient;
					c.Flags = (int8_t)(packed & 0xFF);
					c.StopDelay = (int8_t)((packed >> 8) & 0xFF);
					NGMineCartSetRestoreState((int16_t)cart_item, &c);
					break;
				}
				case 0x8041: { // TRNG: the kayak Lara rides, its data block (log 1097; zPatchesTomb4.cpp NGTAG_KAYAK_EXTRA_DATA)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					if (offset + NG_KAYAK_TRNG_RECORD_SIZE <= chunk_end) {
						NGKayakReadTRNGRecord((const uint8_t*)ng_savegame_buffer + offset);
					} else {
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8041: %u words, the kayak's record needs %d bytes - skipped",
						      (uint32_t)block_size, NG_KAYAK_TRNG_RECORD_SIZE);
					}
					offset = chunk_end;
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8462: { // T4Plus: the kayak's in-flight KAYAK_INFO (written until log 1097; TRNG's 0x8041 since)
					uint16_t kayak_item = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t turn_rot = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t velocity = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t front_fall = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t left_fall = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t right_fall = NG_READ_32(ng_savegame_buffer, offset);
					uint32_t water = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t strokes = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t turn_forward = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t water_paddle = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t latch_mist = NG_READ_16(ng_savegame_buffer, offset);
					KAYAK_INFO k = {};
					k.turn_rot = (int32_t)turn_rot;
					k.velocity = (int32_t)velocity;
					k.front_fallspeed = (int32_t)front_fall;
					k.left_fallspeed = (int32_t)left_fall;
					k.right_fallspeed = (int32_t)right_fall;
					k.water = (int32_t)water;
					k.stroke_count = (int16_t)strokes;
					k.turn = (int8_t)(turn_forward & 0xFF);
					k.forward = (int8_t)((turn_forward >> 8) & 0xFF);
					k.true_water = (int8_t)(water_paddle & 0xFF);
					k.paddle_equipped = (int8_t)((water_paddle >> 8) & 0xFF);
					k.frame2_latched = (int8_t)(latch_mist & 0xFF);
					k.mist_counter = (int8_t)((latch_mist >> 8) & 0xFF);
					NGKayakSetRestoreState((int16_t)kayak_item, &k);
					break;
				}
#endif
				case 0x844B: { // T4Plus: the print block's blink bit and speed (log 1221)
					uint16_t blink_enabled = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t blink_speed = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreTextBlink(blink_enabled != 0, blink_speed);
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8453: { // LEGACY (written only by 2026-08-22 builds, logs 419-420):
					// the action-52 countdown state now rides in chunk 0x8007 as a
					// Windows-format type-0x24 record (log 421); kept for those saves
					int32_t timer_item = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
					uint16_t timer_type = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t remaining_timeout = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreDisplayTimerState(timer_item, timer_type, remaining_timeout);
					break;
				}
				case 0x8454: { // LEGACY (written only by the log-420 build, 2026-08-22):
					// now rides in chunk 0x8007 as type-0x2f/0x30 records (log 421)
					int16_t global_inc = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					uint16_t global_pos = NG_READ_16(ng_savegame_buffer, offset);
					int32_t global_hide = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
					int16_t local_inc = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
					uint16_t local_pos = NG_READ_16(ng_savegame_buffer, offset);
					int32_t local_hide = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
					NGRestoreTimerDisplayState(global_inc, global_pos, global_hide,
					                           local_inc, local_pos, local_hide);
					break;
				}
#endif
				case 0x844A: { // T4Plus: flipeffect-344 horizon mesh swaps
					uint16_t swap_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < swap_count; i++) {
						uint16_t list_index = NG_READ_16(ng_savegame_buffer, offset);
						// Re-applying the swap both restores the sky and puts
						// the index back into the set.
						NGSwapHorizonMesh(list_index);
#if T4P_LEGACY_SAVES
						if (!block_has_mesh_swaps)
							NGNoteHorizonSwapOfOldSave(list_index);
#else
						if (!block_has_mesh_swaps)
							T4POldSaveForm("mesh exchanges without TRNG's list of them (before log 1053)");
#endif
					}
					break;
				}
				case 0x844E: { // T4Plus: flipeffect-340/341 slot mesh swaps
					uint16_t pair_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < pair_count; i++) {
						uint16_t slot_a = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t slot_b = NG_READ_16(ng_savegame_buffer, offset);
						// Slots are stored RESOLVED; re-applying restores the
						// meshes and repopulates the set.
						NGSwapSlotMeshes(slot_a, slot_b, 341);
#if T4P_LEGACY_SAVES
						if (!block_has_mesh_swaps)
							NGNoteMeshSwapRecord(0, slot_a, slot_b);
#else
						if (!block_has_mesh_swaps)
							T4POldSaveForm("mesh exchanges without TRNG's list of them (before log 1053)");
#endif
					}
					break;
				}
				case 0x8449: { // T4Plus: the free-hands record (flipeffects 211 / 212 / 213)
#if !T4P_LEGACY_SAVES
					if (block_size < 9) {
						T4POldSaveForm("the free-hands record in part (before log 999; not read)");
						offset = start_offset + (block_size * sizeof(uint16_t));
						break;
					}
#endif
					NGFreeHandsState state = {};
					uint16_t fh_lo = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t fh_hi = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t prev_hands = NG_READ_16(ng_savegame_buffer, offset);
					state.frames = (int32_t)(((uint32_t)fh_hi << 16) | fh_lo);
					state.gun_status = (int16_t)prev_hands;
					state.until_anim = -1;
					if (block_size >= 6) {   // the 211 word, absent from pre-637 saves
						uint16_t until_anim = NG_READ_16(ng_savegame_buffer, offset);
						state.until_anim = (until_anim == 0xffff) ? -1 : (int32_t)until_anim;
					}
					if (block_size >= 9) {   // the other three fields, since log 999
						state.gun_type = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						state.request_gun_type = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
						state.flags = (uint8_t)(flags & 0xf7);
						state.full = (flags & 0x100) != 0;
					} else if (state.frames < 0) {
						state.frames = 0;   // a pre-999 build never wrote "no time limit"
					}
					NGRestoreFreeHandsState(state);
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8447: { // T4Plus, logs 121-1197: flipeffect 86's GF_TIMER override
					// Read and ignored since log 1198: TRNG's flipeffect 86 never touches
					// GF_TIMER (the level's script decides it), and the timer it starts
					// is Level.Timer, which the classic save area carries.
					uint16_t timer_shown = NG_READ_16(ng_savegame_buffer, offset);
					(void)timer_shown;
					break;
				}
#endif
				case 0x845C: { // T4Plus: Kitten per-level paw/head totals (written before log 1123; since then 0x8046)
					for (int32_t level = 1; level <= NG_KITTEN_COUNTED_LEVELS; level++) {
						uint16_t paws = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t heads = NG_READ_16(ng_savegame_buffer, offset);
						NGKittenSetLevelTotals(level, (int16_t)paws, (int16_t)heads);
					}
					break;
				}
				case 0x845B: { // T4Plus: in-flight static scaling (flipeffect 352)
					uint16_t scale_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < scale_count; i++) {
						uint16_t record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t size = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreActiveScaleItem(record, (int16_t)size);
					}
					break;
				}
				case 0x846A: { // T4Plus: positions of items whose slot lost save_position (see the writer)
					uint16_t pos_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < pos_count; i++) {
						uint16_t w[13];
						for (int32_t k = 0; k < 13; k++) {
							w[k] = NG_READ_16(ng_savegame_buffer, offset);
						}
						// The count and the indices are the file's: test both.
						if (w[0] < level_items && items[w[0]].object_number == TURN_SWITCH && !objects[TURN_SWITCH].save_position) {
							items[w[0]].pos.y_rot = (int16_t)w[9];   // log 1323
							continue;
						}
						if (w[0] >= level_items || !T4PlusEnemySlotLostSavePosition(items[w[0]].object_number) ||
						        (items[w[0]].flags & IFL_CLEARBODY) || w[7] >= number_rooms) {
							continue;
						}
						ITEM_INFO* item = &items[w[0]];
						item->pos.x_pos = (int32_t)((uint32_t)w[1] | ((uint32_t)w[2] << 16));
						item->pos.y_pos = (int32_t)((uint32_t)w[3] | ((uint32_t)w[4] << 16));
						item->pos.z_pos = (int32_t)((uint32_t)w[5] | ((uint32_t)w[6] << 16));
						item->pos.x_rot = (int16_t)w[8];
						item->pos.y_rot = (int16_t)w[9];
						item->pos.z_rot = (int16_t)w[10];
						item->speed = (int16_t)w[11];
						item->fallspeed = (int16_t)w[12];
						if (item->room_number != (int16_t)w[7]) {
							ItemNewRoom((int16_t)w[0], (int16_t)w[7]);
						}
						if (objects[item->object_number].shadow_size) {
							int16_t probe_room = item->room_number;
							FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &probe_room);
							item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
						}
						if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
							fprintf(stderr, "ENEMY: chunk 0x846A put item %d at (%d,%d,%d) room %d\n", (int32_t)w[0],
							        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
							fflush(stderr);
						}
					}
					break;
				}
				case 0x845A: { // T4Plus: TokyoSU NPC hit points (see the writer)
					uint16_t hp_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < hp_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t hp = NG_READ_16(ng_savegame_buffer, offset);
						NGTokyoSURestoreHitPoints(item, (int16_t)hp);
					}
					break;
				}
				case 0x8446: { // T4Plus: per-item transparency (NG action 53)
					uint16_t fade_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < fade_count; i++) {
						uint16_t item = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t fade = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreFadeOverride(item, fade);
					}
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8443: { // T4Plus: all fog switched off (flipeffect 197), no payload
					// Not written since log 1030: chunk 0x800F above holds the whole
					// state - Volumetric FX off and where the fog starts.
					break;
				}
#endif
				case 0x8444: { // T4Plus: flipeffect-191 animated static colours
					uint16_t col_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < col_count; i++) {
						uint16_t record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t phase = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreStaticColor(record, (int32_t)phase);
					}
					break;
				}
				case 0x843F: { // T4Plus: sky layers, lightning, rain/snow state
					uint16_t sky_flags = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t rain = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t snow = NG_READ_16(ng_savegame_buffer, offset);
					NGRestoreWeatherState(sky_flags, rain, snow);
					if (block_size >= 7) {
						const uint16_t rg = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t b = NG_READ_16(ng_savegame_buffer, offset);
						NGSetLightningColour((uint8_t)rg, (uint8_t)(rg >> 8), (uint8_t)b);
					}
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x843E: { // T4Plus: animated-texture ranges - saves made before log 1038
					uint16_t range_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < range_count; i++) {
						uint16_t range = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t uv_offset = NG_READ_16(ng_savegame_buffer, offset);
						(void)uv_offset;   // the scroll position: starts afresh, as in TRNG
						NGRestoreOldAnimTextureRange(range, flags, i == 0);
					}
					break;
				}
#endif
				case 0x8448: { // T4Plus: flipeffect-173 moveable rotations
					uint16_t irot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < irot_count; i++) {
						uint16_t record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t h_lo = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t h_hi = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t v_lo = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t v_hi = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreItemRotation(record,
						                      (int32_t)(((uint32_t)h_hi << 16) | h_lo),
						                      (int32_t)(((uint32_t)v_hi << 16) | v_lo));
					}
					break;
				}
				case 0x843D: { // T4Plus: flipeffect-172 static rotations
					uint16_t rot_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < rot_count; i++) {
						uint16_t record = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t lo = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t hi = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreStaticRotation(record, (int32_t)(((uint32_t)hi << 16) | lo));
					}
					break;
				}
				case 0x8022: { // STATICS
					uint16_t changed_statics_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < changed_statics_count; i++) {
						uint16_t room_index = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t static_index = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
						uint32_t pos_x = NG_READ_32(ng_savegame_buffer, offset);
						uint32_t pos_y = NG_READ_32(ng_savegame_buffer, offset);
						uint32_t pos_z = NG_READ_32(ng_savegame_buffer, offset);
						uint16_t rotation = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t color = NG_READ_16(ng_savegame_buffer, offset);

						// Reapply saved static state (moved gates, etc.).
						if (room_index < number_rooms && static_index < room[room_index].num_meshes) {
							MESH_INFO *mesh = &room[room_index].mesh[static_index];
							mesh->Flags = (int16_t)flags;
							mesh->x = (int32_t)pos_x;
							mesh->y = (int32_t)pos_y;
							mesh->z = (int32_t)pos_z;
							mesh->y_rot = (int16_t)rotation;
							mesh->shade = (int16_t)color;
						}
					}
					break;
				}
				case 0x8023: { // OBJECT_TIMER
					uint16_t timer_count = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t long_timer = NG_READ_32(ng_savegame_buffer, offset);
					uint16_t short_timer = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < timer_count; i++) {
						uint16_t item_index = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t custom_a = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t custom_b = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t custom_c = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t custom_d = NG_READ_16(ng_savegame_buffer, offset);
					}
					break;
				}
				case 0x8024: { // VERSION_HEADER
					uint16_t version_a = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t version_b = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t version_c = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t version_d = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
					break;
				}
				case 0x8030: { // STATUS_ANIM_RANGES - TRNG's own, read since log 1012
					// One word per entry of TRNG's two lists; see
					// NGWriteAnimRangeStatus. A count that is not the level's has no
					// known order: a save of the port's from before log 1038 can
					// hold one, and then its 0x843E, further on, says the same.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t total = NG_READ_16(ng_savegame_buffer, offset);
					const int32_t level_total = NGAnimRangeCount();
					if (total != level_total || offset + total * sizeof(uint16_t) > chunk_end) {
						bool any = false;
						for (size_t at = offset; at + sizeof(uint16_t) <= chunk_end && !any; at += sizeof(uint16_t)) {
							uint16_t w;
							memcpy(&w, (const uint8_t *)ng_savegame_buffer + at, sizeof(w));
							any = w != 0;
						}
						NGLog(any ? NG_LOG_TYPE_PRINT : NG_LOG_TYPE_NOTE,
						      "NGReadNGSavegameBuffer: chunk 0x8030 (TRNG's animated textures%s) not read - "
						      "%u entries%s, the level has %d",
						      ng_hub_block_reading ? ", hub block" : "", (uint32_t)total,
						      any ? " with stops / reversals" : ", all zero", level_total);
						offset = chunk_end;
						break;
					}
					for (int32_t i = 0; i < (int32_t)total; i++) {
						const uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreAnimRangeFlags(i, flags);
					}
					break;
				}
				case 0x8042: { // ASSIGNED_SLOT - stepped over on purpose (log 1012)
					// TRNG writes the level's AssignSlot= list here and never reads
					// it back - "only saved, not reloaded, because it serves only
					// OmniExplorer, not the game" (Paolone's source). Nothing lost.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					NGLog(NG_LOG_TYPE_NOTE,
					      "NGReadNGSavegameBuffer: chunk 0x8042 (TRNG's AssignSlot list, %u words) stepped over - TRNG "
					      "itself never reads it back",
					      (uint32_t)(block_size > 2 ? block_size - 2 : 0));
					offset = chunk_end;
					break;
				}
				case 0x8046: { // PLUGIN_DATA (log 1012; ClassicInventory's read since log 1103, AkyVMix02's since 1104, AkyVMix03's since 1105, AkyVMix01's since 1106, TokyoSU's since 1107, FLEP's since 1108, ParticleSystem's since 1109, Cranes' since 1110, footprints' since 1111, Camera's since 1112, ObjectHelper's since 1113, Video's since 1114, AODfanChocolateFanChronicles' since 1115, Blade's since 1116, AODfanChocolateFanTR1's since 1117, AutomaticFov's since 1118, BASS's since 1121, ChocolateFanFlareSFX's since 1122, Kitten's since 1123, Rollingball's since 1124, Freeclimbing_Krystian's since 1125, Fog's since 1126, FlexiblePatcher's since 1127)
					// One chunk per plugin: its number, then what the plugin's own
					// CB_SAVING_GAME wrote, in that plugin build's layout.
					// ClassicInventory's, AkyVMix01's, AkyVMix02's, AkyVMix03's, TokyoSU's,
					// FLEP's, ParticleSystem's, Cranes', footprints', Camera's, ObjectHelper's, Video's,
					// AODfanChocolateFanChronicles', Blade's, AODfanChocolateFanTR1's, AutomaticFov's, BASS's,
					// ChocolateFanFlareSFX's, Kitten's, Rollingball's, Freeclimbing_Krystian's, Fog's and FlexiblePatcher's are read (trng_cinv_savedata.cpp,
					// trng_akyvmix0N_savedata.cpp, trng_tokyosu_savedata.cpp,
					// trng_flep_savedata.cpp, particlesystem/ps_main.cpp, trng_cranes.cpp,
					// ../footprnt.cpp, trng_plugin_camera.cpp, trng_plugin_template_data.cpp, trng_chocolatefan.cpp,
					// trng_automaticfov.cpp, trng_plugin_bass.cpp, trng_chocolatefanflaresfx.cpp, trng_kitten.cpp,
					// trng_freeclimbing.cpp);
					// the other plugins' state the port keeps in its own chunks, and a
					// Windows save's starts afresh here.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					if (chunk_end > offset && chunk_end <= ng_savegame_buffer_size) {
						std::vector<uint16_t> words((chunk_end - offset) / sizeof(uint16_t));
						memcpy(words.data(), (const uint8_t *)ng_savegame_buffer + offset, words.size() * sizeof(uint16_t));
						if (NGReadCinvPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadAky02PluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadAky03PluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadAky01PluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadDronesData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||   // before TokyoSU's: one of its LOCALs has the same size
						    NGReadTsuPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadFlepPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadParticlePluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadCranesPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadFootprintsPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadPluginCameraData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadObjectHelperData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadVideoData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadAODfanChroniclesData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadBladeData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadChocolateFanTR1Data(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadAutomaticFovData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadPluginBassData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadChocolateFanFlareSFXData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadKittenPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadRollingballData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadFreeclimbPluginData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadFogData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadMechWarriorData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadSwRobotData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadCleanerData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadFlexPatcherData(words.data(), (int32_t)words.size(), ng_hub_block_reading) ||
						    NGReadDesertEagleData(words.data(), (int32_t)words.size(), ng_hub_block_reading)) {
							offset = chunk_end;
							break;
						}
					}
					const uint16_t plugin_id = NG_READ_16(ng_savegame_buffer, offset);
					const size_t used = strlen(plugin_list);
					if (used + 24 < sizeof(plugin_list)) {
						snprintf(plugin_list + used, sizeof(plugin_list) - used, "%s%u (%u bytes)",
						         plugin_chunks ? ", " : "", (uint32_t)plugin_id,
						         (uint32_t)(chunk_end > offset ? chunk_end - offset : 0));
					}
					plugin_chunks++;
					offset = chunk_end;
					break;
				}
				case 0x8031: { // SAVEGAME_INFOS
					ng_savegame_block_is_original_engines = true;
					uint16_t flags = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t first_shatter = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t last_shatter = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t lara_state_id = NG_READ_16(ng_savegame_buffer, offset);
					uint16_t lara_hp = NG_READ_16(ng_savegame_buffer, offset);

					int8_t tr4_name[32];
					for (int32_t i = 0; i < sizeof(tr4_name); i++) {
						tr4_name[i] = NG_READ_8(ng_savegame_buffer, offset);
					}

					int16_t vehicle = NG_READ_16(ng_savegame_buffer, offset);

					int8_t buffer_a[157];
					for (int32_t i = 0; i < sizeof(buffer_a); i++) {
						buffer_a[i] = NG_READ_8(ng_savegame_buffer, offset);
					}

					int8_t buffer_b[68];
					for (int32_t i = 0; i < sizeof(buffer_b); i++) {
						buffer_b[i] = NG_READ_8(ng_savegame_buffer, offset);
					}

					uint16_t room_flags = NG_READ_16(ng_savegame_buffer, offset);
					uint32_t offset_lara = NG_READ_32(ng_savegame_buffer, offset);

					uint16_t buffer_c[117];
					for (int32_t i = 0; i < (sizeof(buffer_c) / sizeof(uint16_t)); i++) {
						buffer_c[i] = NG_READ_16(ng_savegame_buffer, offset);
					}

					uint8_t dummy = NG_READ_8(ng_savegame_buffer, offset);

					break;
				}
				case 0x8035: { // HUB_HEADERS - the hub, a Windows save's or ours (log 1011)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					if (!ng_hub_block_reading) {
						NGHubReadTrngChunk(offset, chunk_end <= ng_savegame_buffer_size ? chunk_end : ng_savegame_buffer_size);
					}
					offset = chunk_end;
					break;
				}
				case 0x8036: { // VAR_DATA_LARA - only ever in a hub's Lara block
					// TRNG keeps the four fields of Lara's and merges them after
					// the level block (UnisciDatiVariabili); NGHubRestoreLevel
					// does the merge.
					offset += 4 * sizeof(uint16_t);   // cold and damage: not Lara's
					ng_hub_lara_keys = NG_READ_32(ng_savegame_buffer, offset);
					ng_hub_lara_status = NG_READ_32(ng_savegame_buffer, offset);
					ng_hub_lara_features = NG_READ_16(ng_savegame_buffer, offset);
					ng_hub_lara_counter = NG_READ_32(ng_savegame_buffer, offset);
					ng_hub_lara_var_pending = true;
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
				case 0x8038: { // VAR_GLOBAL_TRNG
					ng_global_alfa = NG_READ_32(ng_savegame_buffer, offset);
					ng_global_beta = NG_READ_32(ng_savegame_buffer, offset);
					ng_global_delta = NG_READ_32(ng_savegame_buffer, offset);
					ng_global_timer = NG_READ_32(ng_savegame_buffer, offset);

					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_string1, sizeof(ng_string1), offset);
					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_string2, sizeof(ng_string2), offset);
					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_string3, sizeof(ng_string3), offset);
					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_string4, sizeof(ng_string4), offset);
					// The four text variables are printed as C strings (#0020..
					// #0023); a save whose 80 bytes hold no terminator - a damaged
					// file, or one from an engine that filled the buffer - would
					// print on into whatever follows the array.
					ng_string1[sizeof(ng_string1) - 1] = 0;
					ng_string2[sizeof(ng_string2) - 1] = 0;
					ng_string3[sizeof(ng_string3) - 1] = 0;
					ng_string4[sizeof(ng_string4) - 1] = 0;

					for (int32_t i = 0; i < STORE_VARIABLE_COUNT; i++) {
						ng_store_variables[i] = NG_READ_32(ng_savegame_buffer, offset);
					}

					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_last_text_input, sizeof(ng_last_text_input), offset);

					ng_last_input_number = NG_READ_32(ng_savegame_buffer, offset);
					ng_current_value = NG_READ_32(ng_savegame_buffer, offset);

					// 400 bytes: the 320-byte field and VetExtra's 80 after it, where a
					// longer Big Text runs on (log 1186); the last byte is forced to a
					// terminator as for the text variables above.
					NG_READ_FIXED_STRING(ng_savegame_buffer, &ng_text_big, sizeof(ng_text_big), offset);
					ng_text_big[sizeof(ng_text_big) - 1] = 0;
					ng_last_text_input[sizeof(ng_last_text_input) - 1] = 0;

					break;
				}
				case 0x8039: { // VAR_LOCAL_TRNG
					ng_local_alfa = NG_READ_32(ng_savegame_buffer, offset);
					ng_local_beta = NG_READ_32(ng_savegame_buffer, offset);
					ng_local_delta = NG_READ_32(ng_savegame_buffer, offset);
					ng_local_timer = NG_READ_32(ng_savegame_buffer, offset);
					break;
				}
				case 0x803A: { // FROZEN_ITEMS
					uint16_t total_frozen_items = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < total_frozen_items; i++) {
						uint16_t item_index = NG_READ_16(ng_savegame_buffer, offset);
						uint16_t duration = NG_READ_16(ng_savegame_buffer, offset);
						// The guard has to be on the index the record NAMES; it
						// was on the loop counter, which is always a valid item.
						ITEM_INFO* item = T4PlusGetItemInfoForID(item_index);
						if (item) {
							NGSetItemFreezeTimer(item_index, duration);
						}
					}
					break;
				}
				case 0x8044: { // TRNG: the animations flipeffect 393 exchanged (log 1241; reader 0x100b2ad0)
					const uint16_t swap_count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < swap_count && 3 + (uint32_t)(i + 1) * 2 <= block_size; i++) {
						const uint16_t param_id = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t slot = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreAnimSwap(param_id, slot);
					}
					break;
				}
				case 0x8045: { // TRNG: the meshes action 92 exchanged with their alternates (log 931; reader 0x100b1fe9)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < (int32_t)count && offset + 2 * sizeof(uint16_t) <= chunk_end; i++) {
						const uint16_t slot = NG_READ_16(ng_savegame_buffer, offset);
						const uint16_t mesh = NG_READ_16(ng_savegame_buffer, offset);
						NGRestoreObjectMeshSwap(slot, mesh);
					}
					offset = chunk_end;
					break;
				}
				case 0x804B: { // TRNG: the cutscene camera's leading / extra actor (log 930; reader 0x100b2b65)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					if (count >= 2 && offset + 2 * sizeof(uint32_t) <= chunk_end) {
						const int32_t leading = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						const int32_t extra = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						NGCutsceneCameraRestoreRoles(leading, extra);
					}
					offset = chunk_end;
					break;
				}
				case 0x804A: { // TRNG: the cutscene camera's shot (log 930; reader 0x100b2b3d)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					if (offset + NG_CUTSCENE_CAMERA_SAVE_SIZE <= chunk_end) {
						NGCutsceneCameraRestoreShot((const uint8_t*)ng_savegame_buffer + offset);
					} else {
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x804A: %u words, the cutscene camera's record needs %d bytes - skipped",
						      (uint32_t)block_size, NG_CUTSCENE_CAMERA_SAVE_SIZE);
					}
					offset = chunk_end;
					break;
				}
				case 0x803B: { // TRNG: the locusts (log 938; reader 0x100b2fca - whatever the script says)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					const size_t fit = (chunk_end > offset) ? (chunk_end - offset) / LOCUST_SAVE_RECORD_SIZE : 0;
					if (count > fit) {
						NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x803B: names %u locusts, holds %u - the rest is not read", (uint32_t)count, (uint32_t)fit);
						count = (uint16_t)fit;
					}
					LocustsRestoreSaveRecords((const uint8_t*)ng_savegame_buffer + offset, count);
					if (T4P_GETENV("T4P_DEBUG_LOCUSTS")) {
						fprintf(stderr, "LOCUSTS: chunk 0x803B read, %u locusts\n", (uint32_t)count);
						fflush(stderr);
					}
					offset = chunk_end;
					break;
				}
				case 0x803E: { // TRNG: the fish (log 928; reader 0x100b30bf)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					int32_t restored = 0;
					NGFishRestoreBegin();
					for (int32_t i = 0; i < count && offset + NG_FISH_SAVE_RECORD_SIZE <= chunk_end; i++) {
						NGFishRestoreRecord((const uint8_t*)ng_savegame_buffer + offset);
						offset += NG_FISH_SAVE_RECORD_SIZE;
						restored++;
					}
					if (T4P_GETENV("T4P_DEBUG_FISH")) {
						fprintf(stderr, "FISH: chunk 0x803E names %u fish, %d read, %d in the level now\n", (uint32_t)count, restored, NGFishCount());
						fflush(stderr);
					}
					offset = chunk_end;
					break;
				}
				case 0x803C: { // NO_COLL_ITEMS
					uint16_t total_no_coll_items = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < total_no_coll_items; i++) {
						uint16_t item_index = NG_READ_16(ng_savegame_buffer, offset);
						ITEM_INFO* item = T4PlusGetItemInfoForID(item_index);
						if (item) {
							NGDisableItemCollision(item_index);
						}
					}
					break;
				}
				case 0x8043: { // DIARY_DATA - TRNG's, a Windows save's or ours (log 1011)
					// ScansioneSavegameHeader: a diary the level does not define
					// is skipped (GetDiarioConID); one it does gets exactly the
					// strings of the chunk. Every count is the file's.
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint32_t total_words = NG_READ_16(ng_savegame_buffer, offset);
					const size_t words_end = offset + (size_t)total_words * 2 <= chunk_end ? offset + (size_t)total_words * 2 : chunk_end;
					if (offset + 2 <= words_end) {
						const uint32_t diaries = NG_READ_16(ng_savegame_buffer, offset);
						for (uint32_t d = 0; d < diaries && offset + 4 <= words_end; d++) {
							const uint16_t diary_id = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t strings = NG_READ_16(ng_savegame_buffer, offset);
							const NG_DIARY *diary = NGGetDiary((int16_t)diary_id);
							if (diary) {
								NGDiaryClear(diary_id);
								// An empty list has no opening page either.
								NGRestoreDiaryFirstWord(diary_id, 0xffff);
							}
							for (uint32_t k = 0; k < strings && offset + 2 <= words_end; k++) {
								const uint16_t word = NG_READ_16(ng_savegame_buffer, offset);
								if (!diary) {
									continue;
								}
								// The list's head is the opening page - the Diary=
								// record's FirstString where the list began - not an
								// added string (NGWriteDiaries).
								if (k == 0) {
									NGRestoreDiaryFirstWord(diary_id, word);
									continue;
								}
								if (word & 0x8000) {
									NGRestoreDiaryEntry(diary_id, word & 0x7fff);
								} else {
									NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x8043: diary %u string %#06x is not an extra NG string - skipped",
									      diary_id, word);
								}
							}
						}
					}
					offset = chunk_end;
					break;
				}
				case 0x804C: { // SLOT_FLAGS
					uint16_t total_slot_flags = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < total_slot_flags; i++) {
						uint16_t slot_flags = NG_READ_16(ng_savegame_buffer, offset);
					}
					break;
				}
				case 0x8460: { // T4Plus: the CUST_INNER_SCREENSHOT picture
					// Not gameplay state - the savegame panel reads it straight
					// out of the FILE for whichever slot is selected
					// (trng_savegame_shot.cpp), so loading a game skips it. The
					// explicit case exists so it is skipped by its own size
					// instead of tripping the "size of block mismatch" resync.
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
				case 0x8468: { // T4Plus: Plugin_ParticleSystem's saved particles (log 790; since log 1109 in the plugin's 0x8046 - read for older saves)
					uint32_t count = NG_READ_16(ng_savegame_buffer, offset);
					count |= (uint32_t)NG_READ_16(ng_savegame_buffer, offset) << 16;
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					// The count is the file's: never past the chunk.
					if (offset + count <= chunk_end) {
						NGParticleSystemLoad((const uint8_t *)&ng_savegame_buffer[offset], count);
					} else {
						NGLog(NG_LOG_TYPE_ERROR, "NG savegame: chunk 0x8468 names %u bytes in a chunk of %u", count, (uint32_t)(chunk_end - offset));
					}
					offset = chunk_end;
					break;
				}
				case 0x8472: { // T4Plus: dropped flares / torches of the hub's other levels (log 925)
					// Every count is the FILE's: the chunk's own end bounds the
					// reads, a level's list is capped, and the room and the slot
					// are tested when the item is made (sgSpawnDroppedLight).
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t levels = NG_READ_16(ng_savegame_buffer, offset);
					static SG_HUB_LIGHT lights[SG_HUB_LIGHTS_PER_LEVEL];
					for (int32_t l = 0; l < (int32_t)levels && offset + 2 * sizeof(uint16_t) <= chunk_end; l++) {
						const int32_t level = (int32_t)NG_READ_16(ng_savegame_buffer, offset);
						const int32_t count = (int32_t)NG_READ_16(ng_savegame_buffer, offset);
						int32_t kept = 0;
						for (int32_t i = 0; i < count && offset + NG_HUB_LIGHT_WORDS * sizeof(uint16_t) <= chunk_end; i++) {
							SG_HUB_LIGHT light;
							light.type = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							if (light.type != 0 && light.type != 2)
								light.type = 1;
							light.pos.x_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
							light.pos.y_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
							light.pos.z_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
							light.pos.x_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.pos.y_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.pos.z_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.room_number = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.speed = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.fallspeed = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							light.value = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
							if (kept < SG_HUB_LIGHTS_PER_LEVEL) {
								lights[kept++] = light;
							}
						}
						sgHubLightsPut(level, lights, kept);
					}
					offset = chunk_end;
					break;
				}
				case 0x847A: { // T4Plus: what action 102 turned something into (log 1252; NGWriteMadeObject)
					const size_t chunk_end = start_offset + (block_size * sizeof(uint16_t));
					const uint16_t count = NG_READ_16(ng_savegame_buffer, offset);
					for (int32_t i = 0; i < (int32_t)count && offset + NG_MADE_OBJECT_WORDS * sizeof(uint16_t) <= chunk_end; i++) {
						SG_HUB_LIGHT light;
						const int32_t level = (int32_t)NG_READ_16(ng_savegame_buffer, offset);
						const int32_t index = (int32_t)NG_READ_16(ng_savegame_buffer, offset);
						light.type = SG_MADE_OBJECT;
						light.pos.x_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						light.pos.y_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						light.pos.z_pos = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						light.pos.x_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.pos.y_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.pos.z_rot = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.room_number = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.speed = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.fallspeed = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.value = (int32_t)NG_READ_32(ng_savegame_buffer, offset);
						light.made.hit_points = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.made.timer = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.made.flags = NG_READ_16(ng_savegame_buffer, offset);
						light.made.bits = NG_READ_32(ng_savegame_buffer, offset);
						light.made.mesh_bits = NG_READ_32(ng_savegame_buffer, offset);
						for (int32_t k = 0; k < 4; k++) {
							light.made.item_flags[k] = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						}
						for (int32_t k = 0; k < 5; k++) {
							light.made.anim[k] = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						}
						light.made.ocb = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						light.made.after_death = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						if (level == 0) {
							sgMadeObjectFinish(index, light.value, light.made);
						} else {
							sgHubLightsInsert(level, index, light);
						}
					}
					offset = chunk_end;
					break;
				}
				case 0x847B: { // T4Plus: AkyVMix01's flipeffects on objects (log 1271; NGWriteAkyVMix01Objects)
					const int32_t count = (int32_t)block_size - 2;
					if (count > 0) {
						std::vector<uint16_t> words((size_t)count);
						for (int32_t i = 0; i < count; i++) {
							words[(size_t)i] = NG_READ_16(ng_savegame_buffer, offset);
						}
						NGAkyVMix01ReadObjectWords(words.data(), count);
					}
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
				case 0x8473: { // T4Plus: AkyVMix01's sun mover and pulsing colours (log 926)
					// A short chunk is left alone; an item index is the
					// file's and is tested where it is used.
					if (block_size >= NG_AKYVMIX01_LIGHT_WORDS + 2) {
						NGAkyVMix01LightState state = {};
						state.sun_flags = NG_READ_16(ng_savegame_buffer, offset);
						state.sun_frames = NG_READ_16(ng_savegame_buffer, offset);
						for (int32_t i = 0; i < 3; i++) {
							state.sun_speed[i] = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
						}
						for (int32_t i = 0; i < 3; i++) {
							const uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
							state.sun_pos[i] = (int32_t)(lo | (hi << 16));
						}
						for (int32_t i = 0; i < 5; i++) {
							state.pulse_active[i] = NG_READ_16(ng_savegame_buffer, offset);
							state.pulse_item[i] = (int16_t)NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
							state.pulse_colour[i] = lo | (hi << 16);
						}
						if (block_size >= NG_AKYVMIX01_LIGHT_WORDS_1266 + 2) {
							state.axis_flags = NG_READ_16(ng_savegame_buffer, offset);
							state.axis_speed = NG_READ_16(ng_savegame_buffer, offset);
							state.axis_step = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
							state.axis_target = (int32_t)(lo | (hi << 16));
						}
						if (block_size >= NG_AKYVMIX01_LIGHT_WORDS_1267 + 2) {
							state.sun_coloured = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t lo = NG_READ_16(ng_savegame_buffer, offset);
							const uint32_t hi = NG_READ_16(ng_savegame_buffer, offset);
							state.sun_colour = lo | (hi << 16);
							const uint16_t fade = NG_READ_16(ng_savegame_buffer, offset);
							state.fade.flag = (uint8_t)fade;
							state.fade.running = (fade & 0x100) != 0;
							state.fade.frames = NG_READ_16(ng_savegame_buffer, offset);
							state.fade.counter = NG_READ_16(ng_savegame_buffer, offset);
							for (AkyVMix01ColourCycle &c : state.cycles) {
								uint16_t w[13];
								for (uint16_t &word : w) {
									word = NG_READ_16(ng_savegame_buffer, offset);
								}
								c.flag = (uint8_t)w[0];
								c.mode = (uint8_t)(w[0] >> 8);
								c.phase = (uint8_t)w[1];
								c.running = (w[1] & 0x100) != 0;
								c.from[0] = (uint8_t)w[2];
								c.from[1] = (uint8_t)(w[2] >> 8);
								c.from[2] = (uint8_t)w[3];
								c.to[0] = (uint8_t)(w[3] >> 8);
								c.to[1] = (uint8_t)w[4];
								c.to[2] = (uint8_t)(w[4] >> 8);
								for (int32_t i = 0; i < 3; i++)
									c.now[i] = (int16_t)w[5 + i];
								c.speed = (int16_t)w[8];
								c.step = w[9];
								c.counter = w[10];
								c.total = w[11];
								c.colour_id = (int16_t)w[12];
							}
						}
						NGAkyVMix01SetLightState(&state);
					}
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
#if T4P_LEGACY_SAVES
				case 0x8461: { // T4Plus: the NG hub before log 1011 - other levels' NG blocks
					NGHubReadLegacyChunk(&offset);
					// Trust the chunk's own size word for the resync: a hub
					// entry whose size did not add up returns early, and a
					// short read here must not desync everything after it.
					offset = start_offset + (block_size * sizeof(uint16_t));
					break;
				}
#endif
				default: {
					break;
				}
			}

			size_t expected_block_size = start_offset + (block_size * sizeof(uint16_t));

			if (offset != expected_block_size) {
#if T4P_LEGACY_SAVES
				if (block_type == 0x8437 && offset == expected_block_size + 2 * sizeof(uint16_t)) {
					// Saves written on 2026-08-05, between the position-slot
					// reset fix and the size-word fix, declare this block two
					// words short (1+used*3 instead of 3+used*3). The content
					// is intact - trust the consumed offset instead of the bad
					// size word, else every chunk after this one is lost.
					NGLog(NG_LOG_TYPE_PRINT,
					      "NGReadNGSavegameBuffer: healed undersized 0x8437 block from a 2026-08-05 save");
				} else if (block_type == 0x8453 && offset == expected_block_size + 2 * sizeof(uint16_t)) {
					// Same bug shape, same day-window: 0x8453 chunks written on
					// 2026-08-22 (between logs 419 and 420) declare size 4
					// where the header-inclusive convention needs 6. Content
					// intact; trust the consumed offset (log 420).
					NGLog(NG_LOG_TYPE_PRINT,
					      "NGReadNGSavegameBuffer: healed undersized 0x8453 block from a 2026-08-22 save");
				} else if ((block_type == 0x8434 || block_type == 0x8450) && block_size == 7 &&
				           offset + sizeof(uint16_t) == expected_block_size) {
					// The damage and cold bars of logs 912-1097 declared 7 words
					// and held 6 (log 1098). Until then this branch jumped to the
					// size word's end, two bytes into the next chunk: the next
					// size word read as garbage, "overflow!", and every chunk
					// behind a running bar - the NG hub, diaries, mesh swaps,
					// skin slots - was lost on load, here as on Windows.
					NGLog(NG_LOG_TYPE_PRINT,
					      "NGReadNGSavegameBuffer: healed oversized 0x%04X (room bar) block from a log 912-1097 save", block_type);
				} else if (block_type == 0x8462 && block_size == 22 &&
				           offset + 3 * sizeof(uint16_t) == expected_block_size) {
					// Every kayak chunk written before the 2026-11-13 code review
					// declares 22 words and holds 19 (the writer's own arithmetic
					// slip). The content is intact and the next chunk starts where
					// the reader stopped - trust the consumed offset, else the jump
					// lands 6 bytes into the next chunk and everything after it
					// (skin slots, mesh swaps, diaries, elevators, the NG hub) is
					// misread.
					NGLog(NG_LOG_TYPE_PRINT,
					      "NGReadNGSavegameBuffer: healed oversized 0x8462 (kayak) block from a pre-2026-11-13 save");
				} else {
#else
				{
					if (block_type == 0x8437 || block_type == 0x8434 || block_type == 0x8450)
						T4POldSaveForm("a chunk whose size word is wrong (before log 1098)");
#endif
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGSavegameBuffer: size of block (0x%04X) mismatch!", block_type);
					offset = expected_block_size;
				}
			}

			if (offset >= ng_savegame_buffer_size) {
				NGLog(NG_LOG_TYPE_ERROR, "NGReadNGSavegameBuffer: overflow!");
				return;
			}
		}

		NGShowFrozenCreatures();
		NGTransformAfterLoad(block_is_ports);
		NGFmvAfterLoad(block_is_ports);

		if (plugin_chunks) {
			NGLog(NG_LOG_TYPE_PRINT,
			      "NGReadNGSavegameBuffer: %d chunk(s) 0x8046 of TRNG's plugins stepped over%s - plugin %s%s; the port "
			      "runs its plugins itself, their state from this save starts afresh",
			      plugin_chunks, ng_hub_block_reading ? " (hub block)" : "", plugin_list,
			      strlen(plugin_list) + 24 >= sizeof(plugin_list) ? ", ..." : "");
		}
	}
}

void NGReadNGSavegameBuffer(FILE *file) {
	memset(ng_savegame_buffer, 0x00, MAX_NG_SAVEGAME_BUFFER_SIZE);
	ng_savegame_buffer_size = 0;

	int32_t original_file_position = ftell(file);
	if (fseek(file, -int32_t((sizeof(uint32_t) * 2)), SEEK_END) == 0) {
		uint32_t ngle_ident = 0;
		fread(&ngle_ident, sizeof(uint32_t), 1, file);
		if (ngle_ident == NGLE_END_SIGNATURE) {
			uint32_t ngle_buffer_end = ftell(file);

			uint32_t footer_offset = 0;
			fread(&footer_offset, sizeof(uint32_t), 1, file);
			if (fseek(file, -int32_t(footer_offset), SEEK_END) == 0) {
				int32_t ngle_buffer_start = ftell(file);
				uint16_t header_ident;
				fread(&header_ident, sizeof(uint16_t), 1, file);
				if (header_ident == NGLE_START_SIGNATURE) {
					if (fseek(file, -int32_t(sizeof(uint16_t)), SEEK_CUR) == 0) {
						uint32_t buffer_size = ngle_buffer_end - ngle_buffer_start;
						if (buffer_size < MAX_NG_SAVEGAME_BUFFER_SIZE) {
							if (fread(ng_savegame_buffer, sizeof(int8_t), buffer_size, file) == buffer_size) {
								ng_savegame_buffer_size = buffer_size;
							}
						} else {
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGSavegameBuffer: overflow!");
						}
					}
				}
			}
		}
	}
	fseek(file, original_file_position, SEEK_SET);
}
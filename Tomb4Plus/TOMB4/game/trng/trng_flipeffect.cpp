#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include <vector>
#include "../objects/general/parallel_bars.h"

#include "../../specific/function_stubs.h"
#include "../../specific/audio.h"
#include "../camera.h"
#include "../spotcam.h"
#include "trng_cutscene_camera.h"
#include "trng_demo.h"
#include "trng_input_box.h"
#include "trng_speech.h"
#include "trng_cutscene_actor.h"
#include "../control.h"
#include "../debris.h"
#include "../effects.h"
#include "../effect2.h"
#include "../flmtorch.h"
#include "../gameflow.h"
#include "../newinv.h"
#include "../items.h"
#include "../lara.h"
#include "../laramisc.h"        // mycoll - Lara's collision record (flipeffect 103)
#include "trng_add_effect.h"     // NGAddEffectToItem (flipeffect 87)
#include "../lara_states.h"
#include "../objects.h"
#include "../savegame.h"
#include "../sound.h"
#include "../tomb4fx.h"
#include "../draw.h"   // GetBoundsAccurate / static_objects - lightning OTYPE positions (log 637)
#include "../traps.h"
#include "../../specific/file.h"
#include "../../specific/dxsound.h"
#include "../../specific/gamemain.h"   // S_SaveGame / S_LoadGame, for the backup flipeffects
#include "../../specific/trng_background.h"
#include "../../specific/LoadSave.h"
#include "../../specific/polyinsert.h"   // IsVolumetric - flipeffect 224's guard
#include "../../specific/drawroom.h"     // mesh_vtxbuf - flipeffect 106's saved mesh entries
#include "../lara1gun.h"   // NGFinishInterruptedTwoHandedWeaponUndraw - flipeffects 77/80

#include "trng.h"
#include "trng_action.h"
#include "trng_arithmetic.h"
#include "trng_custom_bar.h"
#include "trng_extra_state.h"
#include "trng_vscroll.h"
#include "trng_flipeffect.h"
#include "trng_fmv.h"
#include "trng_inventory.h"
#include "trng_standby.h"
#include "trng_whirlpool.h"
#include "../laraskin.h"
#include "trng_scale_item.h"
#include "trng_show_sprite.h"
#include "trng_anim_texture.h"
#include "trng_weather.h"
#include "../../tomb4/tomb4plus/t4plus_weather.h"
#include "trng_diary.h"
#include "trng_script_parser.h"
#include "trng_triggergroup.h"
#include "trng_organizer.h"

#include "../../tomb4/mod_config.h"
#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "../../tomb4/tomb4plus/t4plus_savegame.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

#include "../../specific/function_table.h"
#include "../../specific/3dmath.h"
#include "trng_progressive_action.h"
#include "trng_particlesystem.h"
#include "trng_plugin_camera.h"   // Plugin_Camera's flipeffects (log 1112)
#include "trng_akyvmix.h"         // Plugin_AkyVMix01's from floordata (log 1301)
#include "trng_drones.h"
#include "trng_flep_triggers.h"   // FLEP's two plugins' (log 1311)
#include "trng_automaticfov.h"
#include "trng_chocolatefan.h"
#include "../footprnt.h"
#include "trng_classic_inventory.h"   // and ClassicInventory's (log 1308)
#include "trng_plugin_bass.h"     // Plugin_BASS's flipeffects (log 1121)
#include "trng_chocolatefanflaresfx.h" // Plugin_ChocolateFanFlareSFX's flipeffects (log 1122)
#include "trng_fish.h"

uint32_t scanned_flipeffect_count = 0;
NGScannedFlipEffect scanned_flipeffects[NG_MAX_SCANNED_FLIPEFFECTS];
uint32_t old_flipeffect_count;
NGOldTrigger old_flipeffects[NG_MAX_OLD_FLIPEFFECTS];

void NGAttractLaraInDirection(uint8_t direction, uint8_t speed) {
	switch (direction) {
		// West
		case 0x00:
			lara_item->pos.x_pos -= speed;
			break;
		// North West
		case 0x01:
			lara_item->pos.z_pos += speed;
			lara_item->pos.x_pos -= speed;
			break;
		// North
		case 0x02:
			lara_item->pos.z_pos += speed;
			break;
		// North East
		case 0x03:
			lara_item->pos.z_pos += speed;
			lara_item->pos.x_pos += speed;
			break;
		// East
		case 0x04:
			lara_item->pos.x_pos += speed;
			break;
		// South East
		case 0x05:
			lara_item->pos.x_pos += speed;
			lara_item->pos.z_pos -= speed;
			break;
		// South
		case 0x06:
			lara_item->pos.z_pos -= speed;
			break;
		// South West
		case 0x07:
			lara_item->pos.x_pos -= speed;
			lara_item->pos.z_pos -= speed;
			break;
		default:
			NGLog(NG_LOG_TYPE_ERROR, "lara_attract_lara_in_direction_on_ground_and_in_air_with_speed: unknown direction!");
			break;
	}
}

// TRNG's "inventory item index" is NOT a linear offset from PUZZLE_ITEM1 - it is
// an explicit table. Tomb_NextGeneration.dll copies a -1 terminated static list
// at 0x1015c9c0 into the runtime array at 0x10369933 (the copy loop is at
// 0x1004630f), and every one of the four inventory flipeffects indexes THAT
// array: flip 47 at 0x1009d3e6, 48 at 0x1009d41b, 49 at 0x1009d46d, 50 at
// 0x1009d4a1, all as `word [idx*4 + 0x10369933]`.
//
// The list is transcribed below verbatim. It agrees with a linear
// `id + PUZZLE_ITEM1` for ids 0..0x47 only: at 0x48 it SKIPS BURNING_TORCH_ITEM
// (247), so everything from the clockwork beetle to QUEST_ITEM6 sat one slot
// low, and at 0x52 it jumps to the waterskins (296) rather than continuing into
// MAP/PUZZLE_HOLE. The weapon ranges the old piecewise formula special-cased
// (0x5C, 0x67, 0x6B) were already right; the twenty entries between 0x48 and
// 0x5B were not. Mists of Avalon's courtyard note is what caught it: its PICKUP
// trigger runs flip 48 with id 0x4C, which is QUEST_ITEM1 (the level's Diary),
// and we resolved it to MINE_DETECTOR - a slot with no storage at all, so the
// grant silently did nothing and only logged
// "T4PlusSetInventoryCount: unimplemented inventory item type!".
static const int16_t NG_INVENTORY_ITEM_SLOTS[] = {
	PUZZLE_ITEM1, PUZZLE_ITEM2, PUZZLE_ITEM3, PUZZLE_ITEM4,
	PUZZLE_ITEM5, PUZZLE_ITEM6, PUZZLE_ITEM7, PUZZLE_ITEM8,
	PUZZLE_ITEM9, PUZZLE_ITEM10, PUZZLE_ITEM11, PUZZLE_ITEM12,
	PUZZLE_ITEM1_COMBO1, PUZZLE_ITEM1_COMBO2,
	PUZZLE_ITEM2_COMBO1, PUZZLE_ITEM2_COMBO2,
	PUZZLE_ITEM3_COMBO1, PUZZLE_ITEM3_COMBO2,
	PUZZLE_ITEM4_COMBO1, PUZZLE_ITEM4_COMBO2,
	PUZZLE_ITEM5_COMBO1, PUZZLE_ITEM5_COMBO2,
	PUZZLE_ITEM6_COMBO1, PUZZLE_ITEM6_COMBO2,
	PUZZLE_ITEM7_COMBO1, PUZZLE_ITEM7_COMBO2,
	PUZZLE_ITEM8_COMBO1, PUZZLE_ITEM8_COMBO2,
	KEY_ITEM1, KEY_ITEM2, KEY_ITEM3, KEY_ITEM4,
	KEY_ITEM5, KEY_ITEM6, KEY_ITEM7, KEY_ITEM8,
	KEY_ITEM9, KEY_ITEM10, KEY_ITEM11, KEY_ITEM12,
	KEY_ITEM1_COMBO1, KEY_ITEM1_COMBO2,
	KEY_ITEM2_COMBO1, KEY_ITEM2_COMBO2,
	KEY_ITEM3_COMBO1, KEY_ITEM3_COMBO2,
	KEY_ITEM4_COMBO1, KEY_ITEM4_COMBO2,
	KEY_ITEM5_COMBO1, KEY_ITEM5_COMBO2,
	KEY_ITEM6_COMBO1, KEY_ITEM6_COMBO2,
	KEY_ITEM7_COMBO1, KEY_ITEM7_COMBO2,
	KEY_ITEM8_COMBO1, KEY_ITEM8_COMBO2,
	PICKUP_ITEM1, PICKUP_ITEM2, PICKUP_ITEM3, PICKUP_ITEM4,
	PICKUP_ITEM1_COMBO1, PICKUP_ITEM1_COMBO2,
	PICKUP_ITEM2_COMBO1, PICKUP_ITEM2_COMBO2,
	PICKUP_ITEM3_COMBO1, PICKUP_ITEM3_COMBO2,
	PICKUP_ITEM4_COMBO1, PICKUP_ITEM4_COMBO2,
	EXAMINE1, EXAMINE2, EXAMINE3,
	CROWBAR_ITEM,
	CLOCKWORK_BEETLE, CLOCKWORK_BEETLE_COMBO1, CLOCKWORK_BEETLE_COMBO2,
	MINE_DETECTOR,
	QUEST_ITEM1, QUEST_ITEM2, QUEST_ITEM3,
	QUEST_ITEM4, QUEST_ITEM5, QUEST_ITEM6,
	WATERSKIN1_EMPTY, WATERSKIN1_1, WATERSKIN1_2, WATERSKIN1_3,
	WATERSKIN2_EMPTY, WATERSKIN2_1, WATERSKIN2_2,
	WATERSKIN2_3, WATERSKIN2_4, WATERSKIN2_5,
	PISTOLS_ITEM, PISTOLS_AMMO_ITEM,
	UZI_ITEM, UZI_AMMO_ITEM,
	SHOTGUN_ITEM, SHOTGUN_AMMO1_ITEM, SHOTGUN_AMMO2_ITEM,
	CROSSBOW_ITEM, CROSSBOW_AMMO1_ITEM, CROSSBOW_AMMO2_ITEM, CROSSBOW_AMMO3_ITEM,
	GRENADE_GUN_ITEM, GRENADE_GUN_AMMO1_ITEM, GRENADE_GUN_AMMO2_ITEM, GRENADE_GUN_AMMO3_ITEM,
	SIXSHOOTER_ITEM, SIXSHOOTER_AMMO_ITEM,
	BIGMEDI_ITEM, SMALLMEDI_ITEM,
	LASERSIGHT_ITEM, BINOCULARS_ITEM,
	FLARE_ITEM,
};

int16_t NGGetInventoryObjectIDForByte(uint8_t inventory_id) {
	if (inventory_id >= (sizeof(NG_INVENTORY_ITEM_SLOTS) / sizeof(NG_INVENTORY_ITEM_SLOTS[0]))) {
		// The DLL's array is -1 terminated and it does not range-check either;
		// an index past the end reads whatever follows. Refuse instead.
		NGLog(NG_LOG_TYPE_ERROR, "NGGetInventoryObjectIDForByte: inventory item index %u is out of range!", inventory_id);
		return NO_ITEM;
	}

	return NG_INVENTORY_ITEM_SLOTS[inventory_id];
}

// Flipeffects 47..50 all go through TRNG's one inventory routine
// (NGInventoryItemOp, trng_inventory.cpp - DLL 0x1003a063): 47 is "set to 0"
// (0x1009d3d9), 48 "one more" (0x1009d40e), 49 "one less" (0x1009d461), 50
// "set to (E)" (0x1009d495). What that means per item - a weapon is its PRESENT
// bit, shotgun shells count by six - is the routine's business. Before log 758
// these did raw arithmetic on the item's whole field, so "one more" of a weapon
// Lara already held made its byte 10 and took the weapon away.

// NGLE - 47
bool inventory_remove_inventory_item(uint8_t inventory_id, uint8_t _unused) {
	int16_t object_number = NGGetInventoryObjectIDForByte(inventory_id);
	if (object_number == NO_ITEM)
		return true;

	NGInventoryItemOp(object_number, NG_INV_OP_SET, 0);

	return true;
}

// NGLE - 48
bool inventory_increase_inventory_items_by_one_in_x_way(uint8_t inventory_id, uint8_t show_popup) {
	int16_t object_number = NGGetInventoryObjectIDForByte(inventory_id);
	if (object_number == NO_ITEM)
		return true;

	// (E)=1 is "show animation of item (like it was picked up)". A frame of
	// Kitten Adventure shows the item's name under it (logs 473 / 474), which no
	// code of the original prints: only for a game whose manifest asks for it
	// (caption_scripted_pickups, log 1024 - it stood over the name Goddess of
	// Time's script prints at the same place).
	//
	// With the animation the DLL does not count at all: it calls tomb4's
	// AddDisplayPickup (0x452530 through the pointer at 0x101598d8), i.e. the
	// REAL pickup - a box of ammunition brings a box, a weapon its first
	// ammunition, flares a dozen. Without it: "one more" (operation 2).
	if (show_popup) {
		T4ShowObjectPickup(object_number, MAX_PICKUP_DISPLAYABLE_LIFETIME,
		                   get_game_mod_level_misc_info(gfCurrentLevel)->caption_scripted_pickups);
		DEL_picked_up_object(object_number);
		T4PlusSetValidLaraGunType();
	} else {
		NGInventoryItemOp(object_number, NG_INV_OP_ADD, 0);
	}

	return true;
}

// NGLE - 49
bool inventory_decrease_inventory_items_by_one_in_x_way(uint8_t inventory_id, uint8_t _unused) {
	int16_t object_number = NGGetInventoryObjectIDForByte(inventory_id);
	if (object_number == NO_ITEM)
		return true;

	NGInventoryItemOp(object_number, NG_INV_OP_REMOVE, 0);

	return true;
}

// NGLE - 50
bool inventory_set_inventory_items(uint8_t inventory_id, uint8_t count) {
	int16_t object_number = NGGetInventoryObjectIDForByte(inventory_id);
	if (object_number == NO_ITEM)
		return true;

	NGInventoryItemOp(object_number, NG_INV_OP_SET, count);

	return true;
}

// NGLE - 51
bool disable_input_for_time(uint8_t input, uint8_t timer) {
	if (input < (sizeof(NG_INPUT_CODES) / sizeof(int32_t))) {
		NGDisableInputForTime(NG_INPUT_CODES[input], (int32_t)timer * NG_TICKS_PER_SECOND);
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "Invalid id for input command!");
	}

	return true;
}

// NGLE - 52
bool keyboard_enable_input(uint8_t input, uint8_t _unused) {
	if (input < (sizeof(NG_INPUT_CODES) / sizeof(int32_t))) {
		NGEnableInput(NG_INPUT_CODES[input]);
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "Invalid id for input command!");
	}

	return true;
}

// NGLE - 53
bool keyboard_simulate_receivement_of_keyboard_command(uint8_t input, uint8_t timer) {
	// "All keys" cannot be simulated: TRNG's handler leaves at once.
	if (input == 0)
		return true;

	if (timer < (sizeof(NG_SIMULATION_TIMES) / sizeof(int32_t))) {
		if (input < (sizeof(NG_INPUT_CODES) / sizeof(int32_t))) {
			NGSimulateInputForTime(NG_INPUT_CODES[input], NG_SIMULATION_TIMES[timer] / NG_TICKS_PER_SECOND);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid id for input command!");
		}
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "Invalid simulation time for simulated keyboard command!");
	}

	return true;
}

// NGLE - 54
bool hide_screen_for_time(int32_t seconds, bool black_screen) {
	ng_drawing_state = NG_DRAW_STATE_FROZEN;

	if (black_screen) {
		ng_drawing_state = NG_DRAW_STATE_BLANK;
	}

	if (seconds > 0) {
		NGProgressiveAction *prog_action = prog_action = NGCreateProgressiveAction();

		if (prog_action) {
			prog_action->type = AZ_HIDE_SCREEN;
			prog_action->duration = seconds * NG_TICKS_PER_SECOND;
		}
	}

	return true;
}

// NGLE - 55
bool show_screen() {
	ng_drawing_state = NG_DRAW_STATE_ACTIVE;

	return true;
}

// NGLE - 63
bool kill_and_or_set_lara_on_fire(uint8_t death_type, uint8_t extra_timer) {
	switch (death_type) {
		case 0x00: // Zero Lara hitpoints
			lara_item->hit_points = 0;
			lara_item->hit_status = 1;
			break;
		case 0x01: // Zero Lara hitpoints and set on fire
			lara_item->hit_points = 0;
			lara_item->hit_status = 1;
			LaraBurn();
			break;
		case 0x02: // Just set Lara on fire (With the original executable, it sometimes doesn't execute. TRNG bug?)
			LaraBurn();
			break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "kill_and_or_set_lara_on_fire: Unsupported death type.");
			break;
	}
	return true;
}

// NGLE - 65
bool print_standard_x_string_on_screen_for_e_seconds(uint8_t string_id, uint8_t timer) {
	NG_PRINT_STYLE style = NGConsumeNextPrintStyle();
	// The print takes the current size as it is now (flipeffect 81; DLL
	// 0x1009dccf copies the byte into the print's record).
	style.size_byte = ng_persistent_print_style.size_byte;
	const int32_t time = timer ? timer * NG_TICKS_PER_SECOND : -1;
	NGDisplacePrintStringFor((uint16_t)string_id, style);
	if (NGPrintBesideLevelName(string_id, time, style))
		return true;
	gfLegend = string_id;
	ng_legend_style = style;
	// This one is a print-string flipeffect, so the level's TextFormat= colour
	// and position apply to it - see the draw site in gameflow.cpp.
	ng_legend_from_print_flipeffect = true;
	gfLegendTime = time;

	return true;
}

// NGLE - 64
// The string is a word since log 1211: a speech (trng_speech.cpp) prints any of them, the
// flipeffects one of the first 256.
// own_place: flipeffects 424 / 425, whose string may start with "#x:y:" (NGReadTextFormatter).
bool print_ngextra_x_string_on_screen_for_e_seconds(uint16_t string_id, uint8_t timer, bool own_place) {
	NG_PRINT_STYLE style = NGConsumeNextPrintStyle();
	style.size_byte = ng_persistent_print_style.size_byte;
	if (own_place)
		NGReadTextFormatter(string_id, &style);
	NGDisplacePrintStringFor((uint16_t)(string_id | 0x8000), style);
	ng_extra_legend_string_id = string_id;
	ng_extra_legend_style = style;
	if (T4P_GETENV("T4P_DEBUG_TEXT_DRAW")) {
		// What this print captured (65535 = the level's TextFormat=).
		fprintf(stderr, "TEXT_DRAW: flip 64 string %u captures cl=%u ft=%u size=%u\n", (uint32_t)string_id,
		        (uint32_t)ng_extra_legend_style.color_cl, (uint32_t)ng_extra_legend_style.alignment_ft,
		        (uint32_t)ng_extra_legend_style.size_byte);
		fflush(stderr);
	}
	if (timer == 0) {
		ng_extra_legend_time = -1;
	} else {
		ng_extra_legend_time = timer * NG_TICKS_PER_SECOND;
	}

	return true;
}

// Flipeffect 204, and the end of a speech's text: the string may be showing via the
// single-slot ng_extra_legend mechanism (flip 64) or the pool (flip 203 / 363) - clear
// whichever one actually has it.
void NGRemoveExtraStringFromScreen(uint16_t string_id) {
	if (ng_extra_legend_string_id == string_id)
		ng_extra_legend_time = 0;
	NGRemoveDisplacedPrintString((uint16_t)(string_id | 0x8000));
	NGHideSubtitle(string_id);
}

// IMAGES_SHOW_IMAGE_WITH_DATA_IN_X_IMAGE_SCRIPT_COMMAND_FOR_SECONDS
bool show_image_with_data_in_x_image_script_command_for_seconds(uint8_t image_command_id, uint8_t seconds) {
	// The Image= command's own IF_POP_IMAGE flag picks the mode, and the two are
	// not variations on a theme: a pop-up is an overlay drawn while play
	// continues, a non-pop-up freezes the game until it is dismissed. Treating
	// every image as a pop-up is what made Movement At The Monastery's two intro
	// screens invisible - the second overwrote the first in the same frame (one
	// popup slot), and the level's own teardown group then removed it with
	// flipeffect 218 before a single frame had been drawn.
	const NG_IMAGE_COMMAND *img = NGGetImageCommand((int16_t)image_command_id);
	if (img && !(img->flags & IF_POP_IMAGE)) {
		if (img->flags & IF_EFFECT_CROSS_FADE)   // 0x100a32cf (log 1212)
			NGCrossFadeImageStart((int16_t)image_command_id, seconds);
		else
			NGShowBlockingImage((int16_t)image_command_id, (int32_t)seconds);
		return true;
	}

	// 1.3.0.7 0x100a3205: 0 seconds is 0xFFFF (until flipeffect 218), else E * 30.
	NGShowPopupImage((int16_t)image_command_id, seconds == 0 ? (uint16_t)0xFFFF : (uint16_t)(seconds * NG_TICKS_PER_SECOND));
	return true;
}

// IMAGES_REMOVE_FROM_SCREEN_THE_CURRENT_POP_UP_IMAGE
bool remove_from_screen_the_current_pop_up_image(uint8_t _unused1, uint8_t _unused2) {
	NGRemovePopupImage();
	return true;
}

// NGLE - 68
bool play_cd_track_channel_1(uint8_t track_id, uint8_t looping) {
	NGNoteStandbyCdPlay(0);
	// Channel 1 is TRNG's *background* channel: the manual's own description
	// of the two-channel scheme is that looped music lives here and that when
	// a single-playback sound on it finishes, "the previous looped audio
	// track is restored on channel1". Without that, every one-shot voice line
	// the script plays here (Movement At The Monastery uses many) permanently
	// killed the area's music - it went silent the moment the line ended.
	S_CDPlayExt(track_id, 0, looping, !looping);

	return true;
}

// NGLE - 69
bool stop_all_cd_tracks(uint8_t _unused_1, uint8_t _unused_2) {
	S_CDStopExt(0);
	S_CDStopExt(1);

	return true;
}

// Flipeffects 70-74: "Sound. Play/Stop <&>sound sample ... for (E)time".
//
// Transcribed from Tomb_NextGeneration.dll (1.3.0.7): 70 and 71 share the handler
// at 0x1009de29, 72/73 the one at 0x1009df23, 74 is 0x1009dfdc.
//
//   70/71: sample = low byte (+0x100 for 71). If the level's sound map has no such
//          sample (`sample_lut[sample] < 0`) log an error and do nothing. Otherwise
//          SoundEffect(sample, &lara_item->pos, 2) - AT LARA, not position-less -
//          and, unless (E) is 0x1f ("single playing"), allocate a PROGRESSIVE ACTION
//          record of type 8 holding the sample and a frame count: 0xffff for (E) 0
//          ("endless"), else (E) * 30.
//   tick (0x1004ecc6): count down unless 0xffff; at zero free the record and STOP
//          the sample; otherwise request it again, at Lara, every frame.
//   72/73: StopSoundEffect(sample) and free every type-8 record for that sample.
//   74:    free every type-8 record, then stop all samples.
//
// Until log 709 this was a private per-sample table, and it was wrong three ways:
// the "endless" state (-1) was never requested again, so an endless loop was heard
// for one frame; the table had NumSamples (370) entries while flipeffect 71 indexes
// 256..511; and nothing saved it. The record is TRNG's own, so chunk 0x8007
// carries it - a loop survives a reload and travels to the Windows engine and back.
//
// One representation difference, kept on purpose: TRNG allocates a new record on
// every call, even for a sample that already has one; this keeps ONE per sample
// (endless wins, otherwise the longer remaining time). What is heard is the same
// except that TRNG restarts the sample for a frame when the shorter of two timed
// records expires - and a trigger that fires every frame cannot fill the table.
static NGProgressiveAction *NGFindLoopedSoundRecord(int32_t sample) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_SOUND_SAMPLE && progressive_actions[i].item_index == sample) {
			return &progressive_actions[i];
		}
	}
	return nullptr;
}

static bool NGPlaySoundSampleFlipeffect(int32_t flip_number, int32_t sample, uint8_t extra) {
	if (!sample_lut || sample < 0 || sample >= sample_lut_size || sample_lut[sample] < 0) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: this level has no sound sample %d.", flip_number, sample);
		return true;
	}

	SoundEffect(sample, &lara_item->pos, SFX_ALWAYS);

	extra &= 0x7f;
	if (extra == 0x1f) {
		return true; // single playing: no record
	}

	const uint16_t frames = (extra == 0) ? 0xffff : (uint16_t)(extra * NG_TICKS_PER_SECOND);

	NGProgressiveAction *record = NGFindLoopedSoundRecord(sample);
	if (record) {
		if (record->duration != 0xffff && frames > record->duration) {
			record->duration = frames;
		}
		return true;
	}

	record = NGCreateProgressiveAction();
	if (record) {
		*record = {};
		record->type = AZ_SOUND_SAMPLE;
		record->item_index = (int16_t)sample;
		record->duration = frames;
	}
	return true;
}

// Flipeffects 72 / 73 stop with the EXE's StopSoundEffect (1.3.0.7 handler 0x1009df23 calls [0x101597fc] = 0x45EBF0), not
// with TRNG's own one-voice stop that ends a timed sound (NGStopSoundEffect, log 1159) - keep the two apart.
static bool NGStopSoundSampleFlipeffect(int32_t sample) {
	if (sample_lut && sample >= 0 && sample < sample_lut_size && sample_lut[sample] >= 0) {
		StopSoundEffect(sample);
	}

	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_SOUND_SAMPLE && progressive_actions[i].item_index == sample) {
			progressive_actions[i].type = AZ_NONE;
		}
	}
	return true;
}

// NGLE - 70
bool play_sound_from_first_group(uint8_t sound_sample, uint8_t timer) {
	return NGPlaySoundSampleFlipeffect(70, sound_sample, timer);
}

// NGLE - 71
bool play_sound_from_second_group(uint8_t sound_sample, uint8_t timer) {
	return NGPlaySoundSampleFlipeffect(71, 256 + sound_sample, timer);
}

// NGLE - 72
bool stop_sound_from_first_group(uint8_t sound_sample, uint8_t _unused_2) {
	return NGStopSoundSampleFlipeffect(sound_sample);
}

// NGLE - 73
bool stop_sound_from_second_group(uint8_t sound_sample, uint8_t _unused_2) {
	return NGStopSoundSampleFlipeffect(256 + sound_sample);
}

// NGLE - 74
bool stop_all_sound_samples(uint8_t _unused_1, uint8_t _unused_2) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_SOUND_SAMPLE) {
			progressive_actions[i].type = AZ_NONE;
		}
	}

	S_SoundStopAllSamples();

	return true;
}

// ---------------------------------------------------------------------------
// Flipeffects 77 / 80, 418, 422 / 423: Lara put into an animation of any slot.
//
// TRNG does nothing when she is in that animation already, so a trigger performed on every
// frame lets it play: 77 / 80 in every build our games ship (1.3.0.7 0x1009e105, Coyote
// Creek 2's 0x10066938, Requiem's 0x10076b80), 418 (1.3.1.0 0x100af2a3), 422 / 423 (worker
// 0x10058b02, 0x10058b93). Up to log 1248 the port started 77 / 80 anew each time and held
// her on the first frame for as long as the trigger was performed.
//
// first_frame and state_id are -1 for the animation's own. The goal state and, for
// 77 / 80 / 418, the speed stay as they are. 77 / 80 / 418 do not ask whether the level has
// the slot: one it lacks has its first animation at 0, so Lara plays her OWN animation of
// that number, on Windows and here. 422 / 423 ask (NGForceCustomLaraAnimation).
//
// Guarded here, not in the DLL: an animation number past the level's last one, and a slot
// that has meshes but no animations (a holster, say). Its first animation is stored as -1,
// which TRNG reads as 65535: frame and state come from 2.6 MB behind the table.
// ---------------------------------------------------------------------------
static_assert(CUSTOM_LARA == 508, "flipeffects 422 / 423 play TRNG's slot 508");

static void NGForceLaraSlotAnimation(int32_t flip, int32_t slot, int32_t animation, int32_t first_frame, int32_t state_id, bool set_speed) {
	const int32_t wanted = objects[slot].anim_index >= 0 ? objects[slot].anim_index + animation : num_anims;
	if (lara_item->anim_number == wanted)
		return;
	if (wanted >= num_anims) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: this level has no animation %d of slot %d - Lara left as she is", flip, animation, slot);
		return;
	}

	// A newer, script-authoritative animation is about to take over Lara's
	// body - don't let an older, still-in-flight two-handed-weapon undraw
	// keep running in the background and clobber whatever mesh setup the new
	// animation's own animcommands do. See NGFinishInterruptedTwoHandedWeaponUndraw
	// (log 381 - ABC's L6 boss-death cutscene, missing right-hand pistol).
	NGFinishInterruptedTwoHandedWeaponUndraw();

	const ANIM_STRUCT *anim = &anims[wanted];
	lara_item->anim_number = (int16_t)wanted;
	lara_item->frame_number = anim->frame_base;
	if (first_frame > 0) {
		// 422's (E). A frame behind the animation's last one: TRNG draws what lies there for
		// one frame, then goes on to the next animation; here it is the last frame.
		const int32_t last = anim->frame_end > anim->frame_base ? anim->frame_end : anim->frame_base;
		const int32_t frame = anim->frame_base + first_frame;
		lara_item->frame_number = (int16_t)(frame < last ? frame : last);
	}
	lara_item->current_anim_state = state_id >= 0 ? (int16_t)state_id : anim->current_anim_state;
	if (set_speed)
		lara_item->speed = (int16_t)(anim->velocity & 0xffff);   // the LOW word, as 169 - 171
	if (lara.vehicle != NO_ITEM)
		NGLaraAnimWatchReport("NGForceLaraSlotAnimation");
}

// 422 / 423 (TRNG 1.3.1.0 only): the worker 0x10058b02 wants the slot loaded and the animation
// to have frames, and says so in TRNG's log if not.
static void NGForceCustomLaraAnimation(int32_t flip, int32_t animation, int32_t first_frame, int32_t state_id) {
	if (!objects[CUSTOM_LARA].loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: animation %d - this level has no CUSTOM_LARA slot", flip, animation);
		return;
	}
	const int32_t wanted = objects[CUSTOM_LARA].anim_index + animation;
	if (lara_item->anim_number != wanted && objects[CUSTOM_LARA].anim_index >= 0 && wanted < num_anims && !(anims[wanted].interpolation & 0xFF00)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: animation %d of CUSTOM_LARA has no frames", flip, animation);
		return;
	}
	NGForceLaraSlotAnimation(flip, CUSTOM_LARA, animation, first_frame, state_id, true);
}

// NGLE - 77
bool force_lara_animation_0_255_of_slot_animation(uint8_t animation_index, uint8_t object_id) {
	NGForceLaraSlotAnimation(77, object_id, animation_index, -1, -1, false);
	return true;
}

// NGLE - 78. 127 leaves that one of the two alone (1.3.0.7 handler 0x1009e16f; log 1248).
bool lara_force_x_state_id_and_e_next_state_id_for_lara(uint8_t state_id, uint8_t next_state_id) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(lara.item_number);
	if (item) {
		if (state_id != 127)
			item->current_anim_state = state_id;
		if (next_state_id != 127)
			item->goal_anim_state = next_state_id;
	}

	return true;
}

// NGLE - 79
bool move_lara_to_lara_start_pos_in_x_way(uint8_t ocb, uint8_t teleport_type) {
	int32_t lara_start_pos_id = NGFindIndexForLaraStartPosWithMatchingOCB(ocb);
	if (lara_start_pos_id < 0) {
		// Worth shouting about: scripts use this to stage Lara for a scene,
		// so a silent failure here strands the whole sequence that follows
		// with no other symptom.
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 79: no LARA_START_POS with OCB %u exists - Lara was NOT moved", ocb);
	}
	if (lara_start_pos_id >= 0) {
		AIOBJECT* ai = &AIObjects[lara_start_pos_id];
		if (ai) {
			// Both branches funnel into the DLL's one teleport worker
			// (0x100828b1): set the position, probe the floor at y-128, store
			// the height into lara_item->floor, move rooms, then SetMapRoom +
			// InitialiseCamera. The camera re-init is load-bearing: without it
			// a chase camera left behind at the departure point has no path to
			// the destination and freezes where it stood (Kitten3's jeep-race
			// finish). We have no visited-rooms map, so SetMapRoom has no
			// counterpart here.
			int32_t y_offset = lara_item->floor - lara_item->pos.y_pos;

			if (teleport_type == 1) {
				// Keep the in-sector displacement and the height above the
				// floor; Lara's heading is kept too (only the direct warp
				// takes the AI object's angle).
				lara_item->pos.x_pos = (ai->x & ~0x3ff) | (lara_item->pos.x_pos & 0x3ff);
				lara_item->pos.y_pos = ai->y;
				lara_item->pos.z_pos = (ai->z & ~0x3ff) | (lara_item->pos.z_pos & 0x3ff);
			} else {
				// Warp directly
				lara_item->pos.x_pos = ai->x;
				lara_item->pos.y_pos = ai->y;
				lara_item->pos.z_pos = ai->z;
				lara_item->pos.y_rot = ai->y_rot;
			}

			// A LOCAL room for the probe - GetFloor rewrites it as it walks,
			// and the previous code passed &ai->room_number here, silently
			// re-anchoring the AI object itself for every later teleport.
			int16_t probe_room = ai->room_number;
			FLOOR_INFO* floor = GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos - 128, lara_item->pos.z_pos, &probe_room);
			lara_item->floor = GetHeight(floor, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

			if (teleport_type == 1)
				lara_item->pos.y_pos = lara_item->floor - y_offset;

			if (lara_item->room_number != ai->room_number)
				ItemNewRoom(lara.item_number, ai->room_number);

			InitialiseCamera();

			return true;
		}
	}

	return false;
}

// NGLE - 80
bool force_lara_animation_256_512_of_slot_animation(uint8_t animation_index, uint8_t object_id) {
	NGForceLaraSlotAnimation(80, object_id, animation_index + 256, -1, -1, false);
	return true;
}

// NGLE - 82
bool delay_load_x_level_in_seconds(uint8_t level_id, uint8_t level_timer) {
	if (T4P_GETENV("T4P_DEBUG_FLIP82")) {   // was unconditional (left from the sleigh/teleporter repro)
		fprintf(stderr, "FLIP82: gc=%u level_id=%d level_timer=%d gfCurrentLevel=%d\n",
		        (uint32_t)GlobalCounter, level_id, level_timer, gfCurrentLevel);
		fflush(stderr);
	}
	if (level_timer < 0x1f) {
		pending_level_load_timer = level_timer * NG_TICKS_PER_SECOND;
	} else {
		// Not sure how this works. Editor calls it 'perform one single time', but it doesn't seem to do anything.
		pending_level_load_timer = -1;
	}
	// The level number is written to the engine VERBATIM - no offset. Decoded
	// byte-for-byte from Tomb_NextGeneration.dll (handler 0x1009e361): it stores
	// the raw <&> byte, and the executor (0x1004ed4c) does `NNuovoLivello = level`
	// with no +/-1. NNuovoLivello / LevelNow are already title=0, first-playable=1
	// (matching gfCurrentLevel), so the title is index 0 and needs no correction.
	// The earlier `-1` (2026-08-13) was mis-derived: it was blamed on the
	// AkyVMix02 cross-level door, but "Violent Night" has NO flip-82 in its
	// floordata at all - that door is a Plugin_AkyVMix02 trigger with its own
	// numbering, decoded/handled separately, NOT stock flip-82. With `-1`, ABC's
	// end-of-"coldinside" chain (flip 82, level=4) loaded level 3 = coldinside
	// itself (self-restart) instead of level 4 = christmastrees.
	pending_level_load_id = level_id;

	return true;
}


// NGLE - 83
// TRNG 1.3.0.7 0x1009e3c8: one press of the Draw key when Lara's hands are not free, and for a
// flare in the hand `last_gun_type = 0` with it - after which the player's own Draw key does
// nothing until a weapon is picked in the inventory. Here the flare and the torch are dropped by
// asking for no weapon, and a weapon just being drawn (TRNG's key press is lost on it) goes back
// the same way. Not with free hands: asked for in the water or on a vehicle, "no weapon" becomes
// the last weapon (LaraGun) and the Draw key is dead from then on - so it was until log 1244.
void NGTakeWeaponsFromLarasHands() {
	if (lara.gun_type == WEAPON_FLARE || lara.gun_type == WEAPON_TORCH || lara.gun_status == LG_DRAW_GUNS)
		lara.request_gun_type = WEAPON_NONE;
	else if (lara.gun_status == LG_READY)
		lara.gun_status = LG_UNDRAW_GUNS;
}

bool remove_weapons_or_flares_from_laras_hands(uint8_t _unused1, uint8_t _unused2) {
	NGTakeWeaponsFromLarasHands();

	return true;
}

// NGLE - 84
bool cutscene_set_fade_in_for_x_time(uint8_t fade_time, uint8_t _unused2) {
	SetScreenFadeIn(fade_time);

	return true;
}

// NGLE - 85
bool cutscene_set_fade_out_for_x_time_in_way(uint8_t fade_time, uint8_t fade_type) {
	SetScreenFadeOut(fade_time, fade_type);

	return true;
}

// NGLE - 89
bool damage_lara_life_by_percentage(uint8_t timer, uint8_t _unused2) {
	const int32_t MAX_LARA_HEALTH = 1000; // May need this to be customizable.

	if (lara_item->hit_points > 0) {
		int32_t new_hit_points = lara_item->hit_points;
		if (timer <= 9) {
			int32_t health_multiple = (MAX_LARA_HEALTH / 1000);
			new_hit_points -= (int32_t)(health_multiple * (timer + 1));
		} else if (timer <= 18) {
			int32_t health_multiple = (MAX_LARA_HEALTH / 100);
			new_hit_points -= (int32_t)(health_multiple * (timer - 8));
		} else {
			int32_t health_multiple = (MAX_LARA_HEALTH / 10);
			new_hit_points -= (int32_t)(health_multiple * (timer - 17));
		}

		if (new_hit_points < 0)
			new_hit_points = 0;

		lara_item->hit_points = new_hit_points;
		lara_item->hit_status = true;
	}

	return true;
}

// NGLE - 90
bool recharge_lara_life_by_percentage(uint8_t timer, uint8_t _unused2) {
	const int32_t MAX_LARA_HEALTH = 1000; // May need this to be customizable.

	if (lara_item->hit_points > 0) {
		int32_t new_hit_points = lara_item->hit_points;
		if (timer <= 9) {
			int32_t health_multiple = (MAX_LARA_HEALTH / 1000);
			new_hit_points += (int32_t)(health_multiple * (timer + 1));
		} else if (timer <= 18) {
			int32_t health_multiple = (MAX_LARA_HEALTH / 100);
			new_hit_points += (int32_t)(health_multiple * (timer - 8));
		} else {
			int32_t health_multiple = (MAX_LARA_HEALTH / 10);
			new_hit_points += (int32_t)(health_multiple * (timer - 17));
		}

		if (new_hit_points > MAX_LARA_HEALTH)
			new_hit_points = MAX_LARA_HEALTH;

		lara_item->hit_points = new_hit_points;
		lara_item->hit_status = true;
	}

	return true;
}

// NGLE - 96: "Disarm Lara in <&> way" - 0 weapons and ammunition, 1 weapons
// only. Tomb_NextGeneration.dll 0x1009eeba (log 759):
//
//   - each of the six weapons is SET to 0 through the inventory routine
//     (table 0x101687ec): its PRESENT bit goes, the loaded ammunition type and
//     the lasersight stay - so a weapon the level hands back later ("add one",
//     which only sets that bit) is loaded as it was. This used to zero the
//     whole byte, and the weapon came back with nothing loaded;
//   - with <&> = 0 every ammunition is SET to 0 as well (table 0x101687fc) -
//     the PISTOLS' too, which was left out here. Under ClassicInventory that
//     is what keeps a pistol-ammunition item off the ring of a disarmed Lara;
//   - then Lara's hands: plain holsters, hands "free" when they were "ready",
//     a WEAPON in her hands or asked for is dropped (a flare or the torch -
//     7 and above - stays), the hand meshes, the aim, the weapon's own item
//     is killed, both arms' frames, the gun on her back, the last weapon.
bool lara_disarm_lara(uint8_t remove_weapons_only, uint8_t _unusued) {
	static const int16_t weapon_slots[] = {
		PISTOLS_ITEM, UZI_ITEM, SHOTGUN_ITEM, CROSSBOW_ITEM, GRENADE_GUN_ITEM, SIXSHOOTER_ITEM
	};
	static const int16_t ammo_slots[] = {
		PISTOLS_AMMO_ITEM, UZI_AMMO_ITEM, SHOTGUN_AMMO1_ITEM, SHOTGUN_AMMO2_ITEM,
		CROSSBOW_AMMO1_ITEM, CROSSBOW_AMMO2_ITEM, CROSSBOW_AMMO3_ITEM,
		GRENADE_GUN_AMMO1_ITEM, GRENADE_GUN_AMMO2_ITEM, GRENADE_GUN_AMMO3_ITEM,
		SIXSHOOTER_AMMO_ITEM
	};

	for (int16_t slot : weapon_slots) {
		NGInventoryItemOp(slot, NG_INV_OP_SET, 0);
	}
	if (remove_weapons_only == 0) {
		for (int16_t slot : ammo_slots) {
			NGInventoryItemOp(slot, NG_INV_OP_SET, 0);
		}
	}

	lara.holster = T4PlusGetLaraHolstersSlotID();
	if (lara.gun_status == LG_READY)
		lara.gun_status = LG_NO_ARMS;
	if (lara.gun_type < WEAPON_FLARE)
		lara.gun_type = WEAPON_NONE;
	if (lara.request_gun_type < WEAPON_FLARE)
		lara.request_gun_type = WEAPON_NONE;

	lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
	lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_RHAND * 2];

	lara.gun_status = LG_NO_ARMS;
	lara.target = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;

	if (lara.weapon_item != NO_ITEM) {
		KillItem(lara.weapon_item);
		lara.weapon_item = NO_ITEM;
	}

	lara.right_arm.frame_number = 0;
	lara.left_arm.frame_number = 0;
	lara.back_gun = 0;
	lara.last_gun_type = WEAPON_NONE;

	return true;
}

// NGLE - 104
bool lara_toggle_infinite_air(uint8_t enabled, uint8_t _unused) {
	ng_lara_infinite_air = enabled;

	return true;
}

// NGLE - 109
bool global_trigger_enable_disable(uint8_t enable, uint8_t global_trigger_id) {
	ng_global_trigger_states[global_trigger_id].is_disabled = enable > 0 ? false : true;

	return true;
}

// NGLE - 115
bool set_room_type(uint8_t room_number, uint8_t room_type) {
	int32_t indexed_room_number = NGFindIndexForRoom(room_number);
	if (indexed_room_number >= number_rooms || indexed_room_number < 0) {
		// TRNG (0x1009f8a0) drops the trigger without a word when the resolver
		// answers -1, which it does for the ALTERNATE half of a flip pair.
		if (NGIsFlipAlternateRoom(room_number)) {
			NGLog(NG_LOG_TYPE_PRINT, "SET_ROOM_TYPE: room %d is a flip alternate - ignored, as TRNG does", (int32_t)room_number);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "SET_ROOM_TYPE: room %d does not exist", (int32_t)room_number);
		}
		return false;
	}

	ROOM_INFO* r = &room[indexed_room_number];
	if (r) {
		switch (room_type) {
			case 0: {
				r->flags |= ROOM_UNDERWATER;
				break;
			}
			case 1: {
				r->flags |= 0x02;
				break;
			}
			case 2: {
				r->flags |= ROOM_SWAMP;
				break;
			}
			case 3: {
				r->flags |= ROOM_OUTSIDE;
				break;
			}
			case 4: {
				r->flags |= ROOM_DAMAGE;
				break;
			}
			case 5: {
				r->flags |= ROOM_NOT_INSIDE;
				break;
			}
			case 6: {
				r->flags |= ROOM_INSIDE;
				break;
			}
			case 7: {
				r->flags |= ROOM_NO_LENSFLARE;
				break;
			}
			case 8: {
				r->flags |= ROOM_CAUSTICS;
				break;
			}
			case 9: {
				r->flags |= ROOM_REFLECTIONS;
				break;
			}
			case 10: {
				r->flags |= ROOM_SNOW;
				break;
			}
			case 11: {
				r->flags |= ROOM_RAIN;
				break;
			}
			case 12: {
				r->flags |= ROOM_COLD;
				break;
			}
			default: {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "SET_ROOM_TYPE: unsupported room type!");
				return false;
			}
		}
	}

	return true;
}

// NGLE - 116
bool remove_room_type(uint8_t room_number, uint8_t room_type) {
	int32_t indexed_room_number = NGFindIndexForRoom(room_number);
	if (indexed_room_number >= number_rooms || indexed_room_number < 0) {
		if (NGIsFlipAlternateRoom(room_number)) {
			NGLog(NG_LOG_TYPE_PRINT, "REMOVE_ROOM_TYPE: room %d is a flip alternate - ignored, as TRNG does", (int32_t)room_number);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "REMOVE_ROOM_TYPE: room %d does not exist", (int32_t)room_number);
		}
		return false;
	}

	ROOM_INFO* r = &room[indexed_room_number];
	if (r) {
		switch (room_type) {
			case 0: {
				r->flags &= ~ROOM_UNDERWATER;
				break;
			}
			case 1: {
				r->flags &= ~0x02;
				break;
			}
			case 2: {
				r->flags &= ~ROOM_SWAMP;
				break;
			}
			case 3: {
				r->flags &= ~ROOM_OUTSIDE;
				break;
			}
			case 4: {
				r->flags &= ~ROOM_DAMAGE;
				break;
			}
			case 5: {
				r->flags &= ~ROOM_NOT_INSIDE;
				break;
			}
			case 6: {
				r->flags &= ~ROOM_INSIDE;
				break;
			}
			case 7: {
				r->flags &= ~ROOM_NO_LENSFLARE;
				break;
			}
			case 8: {
				r->flags &= ~ROOM_CAUSTICS;
				break;
			}
			case 9: {
				r->flags &= ~ROOM_REFLECTIONS;
				break;
			}
			case 10: {
				r->flags &= ~ROOM_SNOW;
				break;
			}
			case 11: {
				r->flags &= ~ROOM_RAIN;
				break;
			}
			case 12: {
				r->flags &= ~ROOM_COLD;
				break;
			}
			default: {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "REMOVE_ROOM_TYPE: unsupported room type!");
				return false;
			}
		}
	}

	return true;
}

// NGLE - 100: "Lara. (Mesh) Set single <&>Lara mesh with mesh got from (E)slot".
//
// (T) is the Lara mesh, using the manual's own list, which is this engine's
// lara_mesh enum in order: 0 hips ... 14 head, plus two entries past the body -
// 15 "Object on the Lara's Back" and 16 "Objects in the Holsters" - that are not
// lara.mesh_ptrs entries at all (DrawLara draws those from dedicated slots), so
// they are reported rather than half-done.
//
// (E) is an INDEX into NG_Center's "SET_STANDARD_MESH" slot list, NOT a raw
// slot id. The list below is TRNG's own: flipeffect 100's handler (DLL
// 0x1009f16f) resolves its slot argument as `[[0x103df40f] + E*4]`, and
// 0x103df40f is initialised (at 0x10044cb0) to the 106-entry, -1-terminated
// static table at 0x10159c28 - dumped verbatim here. Entries 0-8 are identity
// (which is why the weapon-hand branches E=1..6 worked under the old raw-slot
// reading); entry 9 skips LARA_SKIN_JOINTS, and everything above drifts
// further. In Movement At The Monastery the flashlight swap is E=101, which is
// NOT slot 101 (SAS_DRAG_BLOKE, a corrupted joints-slot alias whose mesh 10
// has no vertices after CreateSkinningData's nVerts<<=8) but table[101] =
// slot 450 (ANIMATING12_MIP), whose mesh 10 is the 67-vertex
// hand-holding-a-flashlight mesh. Installing the alias is what made Lara's
// right hand disappear.
//
// RETRACTION (2026-08-05, same day as the claim): an earlier comment here
// declared (E) "a RAW slot id... settled by disassembly" and warned against
// indirection readings. That disassembly was of flipeffects 77/80 (force
// animation), which DO take raw slots - flipeffect 100's own handler was never
// read. The "ordinal into the loaded slots" idea was indeed wrong, but wrong
// because the indirection is this FIXED table, not the loaded-slot order.
static const int16_t ng_set_standard_mesh_slot_table[] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 10,
	11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
	21, 22, 23, 24, 25, 26, 27, 28, 29, 36,
	38, 40, 42, 44, 46, 48, 50, 52, 54, 56,
	58, 60, 62, 64, 66, 68, 70, 72, 74, 76,
	78, 80, 82, 83, 85, 92, 94, 96, 98, 100,
	103, 105, 108, 109, 110, 111, 112, 296, 297, 298,
	299, 300, 301, 302, 303, 304, 305, 409, 410, 411,
	412, 413, 414, 415, 416, 417, 418, 419, 420, 421,
	428, 430, 432, 434, 436, 438, 440, 442, 444, 446,
	448, 450, 452, 454, 456, 458,
};
#define NG_SET_STANDARD_MESH_SLOT_COUNT \
	((int32_t)(sizeof(ng_set_standard_mesh_slot_table) / sizeof(ng_set_standard_mesh_slot_table[0])))

// Movement At The Monastery uses flipeffect 100 seventeen times. Under the
// corrected (E) reading the level's calls resolve to: the flashlight hand
// (E=101 -> ANIMATING12_MIP), the hatted head for the flying horse (E=85 ->
// MESHSWAP1 - under the raw reading this resolved to a 1-mesh banner and was
// skipped, so the hat NEVER appeared via this path), a left-hand swap (E=87 ->
// MESHSWAP3), and restores from E=0. The per-mesh source is remembered so it
// can be saved - a swap that vanishes on reload would be its own bug. What is
// stored is the RAW (E) index, not the resolved slot: chunk 0x8439 written by
// the buggy build holds E=101, and resolving at re-apply time heals those
// saves for free.
int16_t ng_lara_mesh_source_slot[LARA_MESH_PTR_COUNT];

bool lara_set_single_mesh_from_slot(uint8_t lara_mesh, int32_t slot) {
	// Resolve the (E) index through TRNG's table. Out-of-range indices cannot
	// come from NG_Center; treat them like an absent slot and skip.
	if (slot < 0 || slot >= NG_SET_STANDARD_MESH_SLOT_COUNT) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect 100: (E)=%d is outside the SET_STANDARD_MESH list (0..%d) - no mesh swap",
		      slot, NG_SET_STANDARD_MESH_SLOT_COUNT - 1);
		return true;
	}

	int32_t resolved = ng_set_standard_mesh_slot_table[slot];

	// <&> 15 and 16 are not lara.mesh_ptrs entries. The DLL's handler
	// (0x1009f16f) stores the resolved slot THROUGH pointers at 0x101687d8 /
	// 0x101687d0 - entries of TRNG's engine-variable table - which point at
	// tomb4.exe's Lara.back_gun and Lara.holster. The vanilla engine already
	// draws both every frame (delstuff.cpp: back_gun's mesh 14 on the torso
	// node, holster's meshes 4 and 8 on the thigh nodes), and both fields ride
	// the classic savegame (savegame.cpp), so assignment is the whole feature.
	// MatM uses <&>=15 (E)=3: the shotgun on Lara's back for a cutscene.
	if (lara_mesh == 15 || lara_mesh == 16) {
		// A non-zero slot must be loaded and have the mesh the draw will read
		// (14 for the back object, 8 for the holsters), else skip like the
		// other validate-and-skip paths - the DLL writes blindly, but feeding
		// the draw a garbage mesh_index is worse than doing nothing.
		int32_t needed_mesh = (lara_mesh == 15) ? 14 : 8;
		if (resolved != 0 &&
		        (resolved >= NUMBER_OBJECTS || !objects[resolved].loaded ||
		         needed_mesh >= (int32_t)objects[resolved].nmeshes)) {
			NGLog(NG_LOG_TYPE_PRINT,
			      "Flipeffect 100: (E)=%d resolves to slot %d, which is not loaded or has no mesh %d - %s unchanged",
			      slot, resolved, needed_mesh, lara_mesh == 15 ? "back object" : "holsters");
			return true;
		}
		if (lara_mesh == 15) {
			// 0 = nothing on the back (DrawLara gates on `if (lara.back_gun)`).
			lara.back_gun = (int16_t)resolved;
		} else {
			// The holster draw gates on `lara.holster != LARA slot`, so "back
			// to none" is the LARA slot id, which is what resolved 0 means.
			lara.holster = resolved ? (uint16_t)resolved : (uint16_t)T4PlusGetLaraSlotID();
		}
		if (T4P_GETENV("T4P_DEBUG_MESH")) {
			fprintf(stderr, "NGLARAMESH: %s <- (E)=%d slot %d\n",
			        lara_mesh == 15 ? "back_gun" : "holster", slot, resolved);
			fflush(stderr);
		}
		return true;
	}

	if (lara_mesh >= LARA_MESH_PTR_COUNT) {
		// An author error the real engine "performs" as an out-of-bounds write
		// past Lara.mesh_ptrs (MatM ships one: <&>=30). Skipping is the safe
		// divergence.
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect 100: Lara mesh %u does not exist (the real engine corrupts memory here) - skipped",
		      lara_mesh);
		return true;
	}

	// (E)=0 resolves to slot 0 (LARA), i.e. "back to normal". In this port the
	// LARA slot's mesh pointers are the canonical current appearance only after
	// LaraInitialiseMeshes has copied the LARA_SKIN meshes over them; restoring
	// from the skin slot directly is equivalent and proven (the flashlight
	// teardown TG 234/342 uses it every time Lara leaves a dark zone).
	int32_t source_slot = resolved ? resolved : T4PlusGetLaraSkinSlotID();

	// A slot the level does not load (log 892, open-list entry 27b; the port's
	// ruling: follow what the original shows). The DLL's handler
	// (0x1009f16f) checks nothing, and an unloaded slot has mesh index 0 there
	// (LoadObjects zeroes every slot, exe 0x47309F) - LARA's own table in every
	// installed level - so mesh n becomes the one of her own outfit. Until log
	// 892 this was skipped (and logged as "the real engine skips this too",
	// which it does not). No installed level reaches this: a census of every
	// 99 / 100 / 105 / 106 call in trigger groups and floordata found none (the
	// "MatM (E)=32" call an August note named is not in the installed level).
	if (resolved != 0 && resolved < NUMBER_OBJECTS && !objects[resolved].loaded) {
		lara.mesh_ptrs[lara_mesh] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + lara_mesh * 2];
		ng_lara_mesh_source_slot[lara_mesh] = 0;   // her own mesh: nothing for chunk 0x8439 to restore
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect 100: (E)=%d resolves to slot %d, which is not loaded in this level - mesh %u becomes the one "
		      "of her own outfit, as on the original (it reads the slot as Lara's own mesh table)",
		      slot, resolved, lara_mesh);
		return true;
	}

	if (source_slot < 0 || source_slot >= NUMBER_OBJECTS || !objects[source_slot].loaded) {
		NGLog(NG_LOG_TYPE_PRINT, "Flipeffect 100: (E)=%d resolves to slot %d, which is not usable - no mesh swap",
		      slot, source_slot);
		return true;
	}

	// If the source has no mesh at this index, DO NOTHING. Do not clamp to mesh 0
	// and do not read past the object - clamping once hung a banner off Lara's
	// head and reading past a donor produced a stretched roof beam. Reading past
	// is what the original does (its handler checks nothing, log 891): a
	// correction, not TRNG's behaviour.
	int32_t source_mesh = lara_mesh;
	if (source_mesh >= (int32_t)objects[source_slot].nmeshes) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect 100: (E)=%d resolves to slot %d with only %d mesh(es), so it has no mesh %u - no mesh swap "
		      "(TRNG does not check, and takes a mesh of the object stored after it)",
		      slot, source_slot, (int32_t)objects[source_slot].nmeshes, lara_mesh);
		return true;
	}

	// Note: meshes[] holds each mesh slot as a PAIR - the object's own mesh at +0
	// and its MESHSWAP variant at +1 (see DrawAnimatingItem's meshpp[0]/[1]).
	// Flipeffect 100 takes the object's own mesh; taking the variant was tried and
	// is identical for objects that have no meshswap, so it is not the answer to
	// anything.
	lara.mesh_ptrs[lara_mesh] = meshes[objects[source_slot].mesh_index + source_mesh * 2];
	ng_lara_mesh_source_slot[lara_mesh] = (int16_t)slot;

	if (T4P_GETENV("T4P_DEBUG_MESH")) {
		// The mesh's own bounding sphere, so "is this even the right size for a
		// body part?" is answerable without a screenshot.
		MESH_DATA* md = (MESH_DATA*)lara.mesh_ptrs[lara_mesh];
		fprintf(stderr, "NGLARAMESH: mesh %u <- (E)=%d slot %d mesh %d (of %d) centre=(%d,%d,%d) radius=%d nVerts=%d\n",
		        lara_mesh, slot, source_slot, source_mesh, (int32_t)objects[source_slot].nmeshes,
		        md ? md->x : 0, md ? md->y : 0, md ? md->z : 0, md ? md->r : 0, md ? md->nVerts : 0);
		fflush(stderr);
	}

	return true;
}

// Flipeffects 99 and 105 - the WHOLE-BODY counterparts of 100.
//
//   99:  Lara. (Mesh) Swap meshes of Lara with <&>slot in (E)way
//   105: Lara. (Mesh) Copy meshes from <&>slot to Lara meshes in (E)way
//
// `<&>` is a SWAP_MESH_SLOT list index resolving to a base slot that holds a
// replacement LARA_SKIN; (E) says how many of the slots FOLLOWING the resolved
// base are also used, and for what. The manual's own worked example (its
// "Remap Lara Skin" walkthrough) puts the new skin in BADDY1_MIP and the
// matching joints in BADDY2, then calls 105 with (E) = "Lara Skin + Lara
// Joints (Slot+1)" - which is where the Slot+N convention below comes from.
//
// Both exchange or copy MESH POINTERS in meshes[], as TRNG's worker does (below,
// NGRunLaraMeshWorker). Until log 1247 the port re-pointed the slot numbers of the
// per-level object config instead (lara_skin_slot and its three siblings) and left
// the donors' meshes alone - the same picture for one outfit put on and off, which
// is all an installed game does, but another one as soon as a donor slot is read
// again: two outfits in a row, or the mesh triggers of slots (340 / 341 / 344, and
// 413 - 421 of TRNG 1.3.1.0) on a slot she has worn.
// NG_Center's #SWAP_MESH_SLOT# list, dumped verbatim from the DLL's 77-entry,
// -1-terminated table at 0x10159af0 (read via the pointer at 0x103df40b, set
// up at 0x10044ca6). It is the <&> namespace of flipeffects 99/105/106 (their
// handlers at 0x1009f133/0x1009f3eb/0x1009f436 all resolve <&> through it
// before calling the shared skin worker), the (E) namespace of 340, and the
// <&> namespace of 344. There is NO identity range - entry 0 is slot 36 - so
// a raw-slot reading is wrong for every value, the same bug family as
// flipeffect 100's (E) (see the SET_STANDARD_MESH table above).
static const int16_t ng_swap_mesh_slot_list[] = {
	 36,  38,  40,  42,  44,  46,  48,  50,  52,  54,  56,  58,  60,  62,  64,  66,
	 68,  70,  72,  74,  76,  78,  80,  82,  83,  85,  92,  94,  96,  98, 100, 103,
	105, 108, 109, 110, 111, 112, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305,
	409, 410, 411, 412, 413, 414, 415, 416, 417, 418, 419, 420, 421, 428, 430, 432,
	434, 436, 438, 440, 442, 444, 446, 448, 450, 452, 454, 456, 458,
};
#define NG_SWAP_MESH_SLOT_LIST_COUNT \
	((int32_t)(sizeof(ng_swap_mesh_slot_list) / sizeof(ng_swap_mesh_slot_list[0])))

// -1 when the index is outside the list (cannot come from NG_Center). Exposed
// (trng_flipeffect.h) because ActionNG 37 resolves its (E) slot through the same
// #SWAP_MESH_SLOT# list.
int32_t NGResolveSwapMeshSlot(int32_t list_index, int32_t flip) {
	if (list_index < 0 || list_index >= NG_SWAP_MESH_SLOT_LIST_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: %d is past the end of the SWAP_MESH_SLOT list (%d entries)",
		      flip, list_index, NG_SWAP_MESH_SLOT_LIST_COUNT);
		return -1;
	}
	return ng_swap_mesh_slot_list[list_index];
}

struct NGLaraSkinWay {
	int8_t joints;      // slot offset, or -1 if this way does not set it
	int8_t hair;
	int8_t scream;
};

// Indexed by (E). Straight from the manual's own <START_EFFECT_99_E_H> list.
const NGLaraSkinWay ng_lara_skin_ways[] = {
	{-1, -1, -1},   // 0: Lara Skin (standard)
	{ 1, -1, -1},   // 1: + Lara Joints (Slot+1)
	{ 1,  2, -1},   // 2: + Joints (Slot+1) + Hairs (Slot+2)
	{ 1,  2,  3},   // 3: + Joints (Slot+1) + Hairs (Slot+2) + ShootingHead (Slot+3)
	{-1, -1,  1},   // 4: + Shooting Head (Slot+1)
	{-1,  2,  1},   // 5: + Shooting Head (Slot+1) + Hairs (Slot+2)
};

// A donor has to be Lara-shaped. Requiring at least as many meshes as the skin
// currently in use is the cheapest honest test, and it is what stops this
// feature from wrecking Lara when a level asks for something impossible - see
// the comment on the call sites below.
//
// This is a correction, not TRNG's behaviour (log 891 read it): the handlers of
// 99 / 105 / 106 (0x1009f133 / 0x1009f3eb / 0x1009f436) call the worker
// 0x1007c3c8 straight away, and the worker checks neither "loaded" nor the
// mesh count - it moves 15 meshes in and out of every slot it names. A slot
// the level does not load has mesh index 0 there (LoadObjects zeroes every
// slot, exe 0x47309F), which is LARA's own table in every installed level: the
// skin part then moves Lara's meshes onto themselves (99 / 105 also re-point
// lara.mesh_ptrs at them, undoing flipeffect 100's single meshes), the parts
// after it put joints, hair or a head into LARA's table. A short slot is run
// past into the next slot's meshes. The log lines said "the real engine skips
// this too" until log 891.
static bool NGLaraSkinDonorUsable(int32_t slot, int32_t needed_meshes, const char* what, int32_t flip) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect %d: %s slot %d is not loaded in this level - nothing changed "
		      "(TRNG's worker does not check: there it reads as mesh index 0, Lara's own table)", flip, what, slot);
		return false;
	}

	if ((int32_t)objects[slot].nmeshes < needed_meshes) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect %d: %s slot %d has %d mesh(es), fewer than Lara's %d - not a Lara skin, "
		      "so nothing changed (TRNG's worker does not check, and would run into the next slot's meshes)",
		      flip, what, slot, (int32_t)objects[slot].nmeshes, needed_meshes);
		return false;
	}

	return true;
}

// The outfit Lara wears is LARA's own mesh table - on the original always. This port's
// config names the slot her skin comes from (LARA_SKIN, which LaraInitialiseMeshes
// copies onto LARA at a level's start); once a trigger has written LARA's table, the
// table is the truth and that name points at it, so that every routine that fetches
// "her own" hand or head finds what she wears. A level load puts the name back
// (NGResetLaraSkinSlots). Also called before LARA_SKIN itself is written, which on the
// original changes nothing she wears.
static void NGLaraWearsHerOwnTable() {
	get_game_mod_level_objects_info(gfCurrentLevel)->lara_skin_slot = T4PlusGetLaraSlotID();
}

// Before exchanging the JOINTS (slot 9) and HAIR (slot 30) meshes, TRNG's
// worker calls 0x1007c38d per mesh: it copies the CURRENT mesh's centre
// (x,y,z) and its nVerts word onto the donor's. nVerts is where the load-time
// skinning (CreateSkinningData) leaves its `<<= 8` "stitched" mark, so the
// donor joints inherit it - without this Easter Gardens' pink variant drew its
// shoulder joints unstitched and they showed see-through gaps.
//
// A donor that is no joint - any mesh of <&>'s next slot - can have fewer vertices than
// the count it takes over, or none: drawn, it was read past its end (log 1247). So the
// header a mesh has been given is kept here as given, for the next mesh to take over, and
// the mesh itself gets no more vertices than it has.
//
// The level load stitches the level's own joints and hair only, so the given headers go
// into a save with the slots' end state (chunk 0x846E, log 1247).
struct NGGivenMeshHeader {
	int32_t entry;                  // the mesh, a level mesh entry
	int16_t x, y, z, vertices;      // as given
	bool shifted;                   // IsSkinShiftedMesh of the mesh it began with
	int32_t own_vertices;
};
static std::vector<NGGivenMeshHeader> ng_given_mesh_headers;

static NGGivenMeshHeader* NGFindGivenMeshHeader(int32_t entry) {
	for (NGGivenMeshHeader& given : ng_given_mesh_headers) {
		if (given.entry == entry)
			return &given;
	}
	return NULL;
}

static void NGGiveMeshHeader(int32_t entry, int16_t x, int16_t y, int16_t z, int16_t vertices, bool shifted) {
	if (entry < 0 || entry >= num_level_meshes)
		return;
	MESH_DATA* mesh = mesh_vtxbuf[entry];
	NGGivenMeshHeader* given = NGFindGivenMeshHeader(entry);
	if (!given) {
		ng_given_mesh_headers.push_back({ entry, 0, 0, 0, 0, false, mesh->Buffer ? (int32_t)mesh->nVerts : 0 });
		given = &ng_given_mesh_headers.back();
	}
	mesh->x = given->x = x;
	mesh->y = given->y = y;
	mesh->z = given->z = z;
	given->vertices = vertices;
	mesh->nVerts = vertices > given->own_vertices ? (int16_t)given->own_vertices : vertices;
	given->shifted = shifted;
	if (shifted)
		NoteSkinShiftedMesh((const int16_t*)mesh);
}

static void NGTransferMeshHeader(int16_t* from, int16_t* to) {
	const int32_t giver = NGMeshEntryOfPointer(from), taker = NGMeshEntryOfPointer(to);
	if (giver < 0 || taker < 0 || giver == taker)
		return;
	if (const NGGivenMeshHeader* given = NGFindGivenMeshHeader(giver)) {
		const NGGivenMeshHeader header = *given;   // the list may move
		NGGiveMeshHeader(taker, header.x, header.y, header.z, header.vertices, header.shifted);
	} else {
		const MESH_DATA* src = (const MESH_DATA*)from;
		NGGiveMeshHeader(taker, src->x, src->y, src->z, src->nVerts, IsSkinShiftedMesh(from));
	}
}

int32_t NGGetGivenMeshHeaderCount() {
	return (int32_t)ng_given_mesh_headers.size();
}

void NGGetGivenMeshHeader(int32_t index, uint16_t out[6]) {
	const NGGivenMeshHeader& given = ng_given_mesh_headers[index];
	out[0] = (uint16_t)given.entry;
	out[1] = (uint16_t)given.x;
	out[2] = (uint16_t)given.y;
	out[3] = (uint16_t)given.z;
	out[4] = (uint16_t)given.vertices;
	out[5] = given.shifted ? 1 : 0;
}

void NGRestoreGivenMeshHeader(const uint16_t words[6]) {
	NGGiveMeshHeader(words[0], (int16_t)words[1], (int16_t)words[2], (int16_t)words[3], (int16_t)words[4], words[5] != 0);
}

// The hands an outfit change leaves alone because they hold something: a jump table of
// TRNG's worker (0x1007c835) by the REQUESTED weapon ([+0x50] of TRNG's address table,
// pObjInLaraHandsNext) and gun_status ([+0x48], pFlagsLaraHands, 4 = ready): pistols /
// uzis both hands while ready; revolver, shotgun, grenade gun, crossbow the right while
// ready; a flare the left always; the torch the left while ready.
static bool NGLaraHandHoldsSomething(int32_t lara_mesh) {
	if (lara_mesh != LM_RHAND && lara_mesh != LM_LHAND)
		return false;
	const bool ready = (lara.gun_status == LG_READY);
	switch (lara.request_gun_type) {
		case WEAPON_PISTOLS:
		case WEAPON_UZI:
			return ready;
		case WEAPON_REVOLVER:
		case WEAPON_SHOTGUN:
		case WEAPON_GRENADE:
		case WEAPON_CROSSBOW:
			return ready && lara_mesh == LM_RHAND;
		case WEAPON_FLARE:
			return lara_mesh == LM_LHAND;
		case WEAPON_TORCH:
			return ready && lara_mesh == LM_LHAND;
		default:
			return false;
	}
}

// What TRNG's worker (0x1007c3c8) does to lara.mesh_ptrs on every 99 / 105 call
// (106 sets 0x8000 and skips it): after the mesh exchange or copy it points every
// one of them at LARA's table - the outfit she now wears - except the hands that hold
// something. For every live 99 / 105 since log 893 (open-list entry 27c, the port's
// ruling "A"), and since log 892 also for a <&> slot the level does not load with (E) 0,
// which the worker reads as mesh index 0 - LARA's own table in every installed level -
// so its exchange moves her meshes onto themselves before this. Beyond what the outfit
// change moves anyway, this replaces flipeffect 100's single pieces (and a hand in the
// middle of a draw, which the draw sets again at its frame).
static void NGPointLaraMeshAtOwnTable(int32_t lara_mesh) {
	if (NGLaraHandHoldsSomething(lara_mesh))
		return;
	lara.mesh_ptrs[lara_mesh] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + lara_mesh * 2];
	ng_lara_mesh_source_slot[lara_mesh] = 0;   // a flipeffect-100 mesh undone is not restored by chunk 0x8439
}

static void NGPointLaraMeshesAtOwnTable() {
	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
		NGPointLaraMeshAtOwnTable(i);
}

static void NGNoteSkinBackupSlot(int32_t slot);   // the slots a save holds by their end state, below

// One slot of hers (LARA, the joints, the hair, the shooting head) against one donor
// slot: `take` = the donor's meshes go onto hers, `give` = hers go into the donor.
// 99 does both, 105 / 415 only take, 106 only gives. The drawn entry of each pair only.
static int32_t NGMoveLaraMeshes(int32_t own_slot, int32_t donor_slot, bool take, bool give, bool headers) {
	int32_t count = objects[own_slot].nmeshes;
	if ((int32_t)objects[donor_slot].nmeshes < count)
		count = objects[donor_slot].nmeshes;
	if (count > LARA_MESH_PTR_COUNT)
		count = LARA_MESH_PTR_COUNT;
	for (int32_t i = 0; i < count; i++) {
		int16_t** own = &meshes[objects[own_slot].mesh_index + i * 2];
		int16_t** donor = &meshes[objects[donor_slot].mesh_index + i * 2];
		int16_t* const old_own = *own;
		if (take) {
			if (headers)
				NGTransferMeshHeader(old_own, *donor);
			*own = *donor;
		}
		if (give)
			*donor = old_own;
	}
	if (take)
		NGNoteSkinBackupSlot(own_slot);
	if (give)
		NGNoteSkinBackupSlot(donor_slot);
	return count;
}

// TRNG's worker for 99, 105, 106 and (1.3.1.0) 415: 0x1007c3c8 in 1.3.0.7, 0x10081682 in
// 1.3.1.0, the same routine with two flags on the way word (0x1009f3fb: 105 ORs 0x4000,
// 106 ORs 0x8000; 415 is 105 again). For each of Lara's 15 meshes:
//     old = meshes[LARA + 2i]
//     unless 0x8000:  meshes[LARA + 2i] = meshes[donor + 2i]
//     unless 0x4000:  meshes[donor + 2i] = old
// and, without 0x8000, lara.mesh_ptrs (NGPointLaraMeshesAtOwnTable); then for each part
// the (E) names - joints (slot 9), hair (30), shooting head (10), the donor counting up
// from <&>'s slot by one per part - the same with that slot, the headers of joints and
// hair first (NGTransferMeshHeader).
// So 99 EXCHANGES - the same trigger fired twice swaps back, which is how Easter Gardens'
// "Outfit Swap Card" toggles colour variants; 105 only COPIES - the donor keeps its
// meshes, and a second 105 changes nothing; 106 changes nothing Lara draws: it puts what
// she wears into the donor slots, and a later 99 / 105 from those puts it on her again.
// Flipeffect 100's single meshes live in lara.mesh_ptrs alone and are in none of it.
//
// Three errors of the original are not followed: the worker copies 15 meshes into and
// out of every slot whatever its mesh count (a hair slot has 6, so nine of the next
// slot's meshes go with it), it checks no slot is loaded, and a part she has no slot for
// (no shooting head in the level) is taken as LARA's own table. Every donor is validated
// before any mesh moves, a part moves only the meshes both slots have, and a part she
// does not have is left out.
//
// meshes[] is rebuilt from the level file on every load, so every slot written is saved
// by its end state (chunk 0x846E, NGNoteSkinBackupSlot).
static bool NGRunLaraMeshWorker(int32_t base_slot, uint8_t way, int32_t flip) {
	if (way >= (sizeof(ng_lara_skin_ways) / sizeof(ng_lara_skin_ways[0]))) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: (E)=%u is not a documented way (0-5)", flip, way);
		return false;
	}
	if (base_slot < 0)
		return false;

	const bool take = flip != 106, give = flip == 99 || flip == 106;
	const NGLaraSkinWay& w = ng_lara_skin_ways[way];
	const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);
	const int32_t lara_slot = T4PlusGetLaraSlotID();
	const int32_t needed = LARA_MESH_PTR_COUNT;

	// A slot the level does not load, (E) 0: see NGPointLaraMeshesAtOwnTable. With a
	// way naming joints, hair or a head the original would also put those into LARA's
	// table - an error, refused below with the rest.
	if (take && way == 0 && base_slot < NUMBER_OBJECTS && !objects[base_slot].loaded) {
		NGPointLaraMeshesAtOwnTable();
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect %d: slot %d is not loaded in this level - her meshes are pointed at her own outfit's (a ready "
		      "weapon's hands kept), as on the original (log 892)", flip, base_slot);
		return true;
	}

	// Validate EVERY slot this way will touch before changing any of them.
	// A partial swap would leave Lara wearing one body and moving with another's
	// joints, which is far worse than doing nothing.
	if (!NGLaraSkinDonorUsable(lara_slot, needed, "Lara's", flip) || !NGLaraSkinDonorUsable(base_slot, needed, "skin", flip))
		return false;
	if (w.joints >= 0 && !NGLaraSkinDonorUsable(base_slot + w.joints, needed, "joints", flip))
		return false;
	if (w.scream >= 0 && !NGLaraSkinDonorUsable(base_slot + w.scream, needed, "shooting head", flip))
		return false;
	// Hair is its own shape (a braid, not a body), so it only has to exist.
	if (w.hair >= 0 && !NGLaraSkinDonorUsable(base_slot + w.hair, 1, "hair", flip))
		return false;

	NGMoveLaraMeshes(lara_slot, base_slot, take, give, false);
	if (take) {
		NGLaraWearsHerOwnTable();
		NGPointLaraMeshesAtOwnTable();
	}

	struct Part { const char* what; int32_t own, offset; bool headers; };
	const Part parts[3] = {
		{ "joints", info->lara_skin_joints_slot, w.joints, true },
		{ "hair", info->lara_hair_slot, w.hair, true },
		// -1: CUST_DISABLE_SCREAMING_HEAD. The meshes move all the same; nothing draws them.
		{ "shooting head", info->lara_scream_slot >= 0 ? info->lara_scream_slot : LARA_SCREAM, w.scream, false },
	};
	for (const Part& part : parts) {
		if (part.offset < 0)
			continue;
		if (part.own < 0 || part.own >= NUMBER_OBJECTS || !objects[part.own].loaded) {
			NGLog(NG_LOG_TYPE_PRINT, "Flipeffect %d: Lara has no %s in this level (slot %d is not loaded) - that part is left out",
			      flip, part.what, part.own);
			continue;
		}
		NGMoveLaraMeshes(part.own, base_slot + part.offset, take, give, part.headers);
	}

	NGLog(NG_LOG_TYPE_PRINT, "Flipeffect %d: Lara's meshes %s slot %d (way %u)", flip,
	      !take ? "backed up into" : give ? "exchanged with" : "copied from", base_slot, way);
	return true;
}

// <&> is an index into the SWAP_MESH_SLOT list, not a slot id - the DLL's own 99/105/106
// handlers resolve it before the worker (2026-08-05; the raw reading made MatM's outfit
// change, <&>=30, look for slot 30 instead of slot 100 and fail its donor validation
// silently). The Slot+N offsets then apply to the RESOLVED base, matching NG_Center's own
// worked example where the joints sit in the engine slot right after the skin.
bool NGSwapLaraSkinFromSlot(uint8_t swap_index, uint8_t way, int32_t flip) {
	return NGRunLaraMeshWorker(NGResolveSwapMeshSlot(swap_index, flip), way, flip);
}

// ---------------------------------------------------------------------------
// The slots a save holds by their END STATE (chunk 0x846E; log 891 for 106's backups,
// since log 1247 every slot 99 / 105 / 106 and 413 - 421 write, LARA's own included).
// meshes[] is rebuilt from the level file on every load, so per mesh the level's own mesh
// entry it points at is saved, and since log 1234 the one its alternate points at. A slot
// whose pointers 340 / 341 / 344 move elsewhere takes its partner into the set
// (NGNoteSlotMeshesExchanged), so the end state of both is saved too.
//
// TRNG keeps lists of CALLS and runs through them after a load: 99 / 105 / 106 / 340 / 341
// / 344 / 413 - 416 in 0x8019, action 92 in 0x8045, 419 - 421 in 0x804F, one list after
// the other. Which came first across two lists is lost, and so is what the list's own rule
// takes out (an exchange made twice is struck even when another came between; a copy
// strikes every earlier record of its OTHER slot) - so after a load the original can show
// other meshes than before it. Here every such slot is put back as it stood once every
// list has been run.
// ---------------------------------------------------------------------------
#define MAX_NG_SKIN_BACKUP_SLOTS 128
static int16_t ng_skin_backup_slots[MAX_NG_SKIN_BACKUP_SLOTS];
static int32_t ng_skin_backup_slot_count = 0;

// Entries a save named, written again behind action 92's exchanges (log 1234).
struct NGSkinBackupEntry {
	int32_t place;   // in meshes[]
	int32_t entry;   // in mesh_vtxbuf
};
static std::vector<NGSkinBackupEntry> ng_skin_backup_restored;

static bool NGSlotHasObjectMeshSwap(int32_t slot);   // action 92, below

static bool NGIsSkinBackupSlot(int32_t slot) {
	for (int32_t i = 0; i < ng_skin_backup_slot_count; i++) {
		if (ng_skin_backup_slots[i] == slot)
			return true;
	}
	return false;
}

static void NGNoteSkinBackupSlot(int32_t slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || NGIsSkinBackupSlot(slot))
		return;
	if (ng_skin_backup_slot_count >= MAX_NG_SKIN_BACKUP_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "more than %d slots hold other meshes than the level's - slot %d is not saved",
		      MAX_NG_SKIN_BACKUP_SLOTS, slot);
		return;
	}
	ng_skin_backup_slots[ng_skin_backup_slot_count++] = (int16_t)slot;
}

void NGResetSkinBackupSlots() {
	ng_skin_backup_slot_count = 0;
	ng_given_mesh_headers.clear();
	NGResetSingleMeshSwaps();
	ng_skin_backup_restored.clear();
}

int32_t NGGetSkinBackupSlotCount() {
	return ng_skin_backup_slot_count;
}

int32_t NGGetSkinBackupSlot(int32_t index) {
	return (index >= 0 && index < ng_skin_backup_slot_count) ? ng_skin_backup_slots[index] : -1;
}

void NGNoteSlotMeshesExchanged(int32_t slot_a, int32_t slot_b) {
	if (NGIsSkinBackupSlot(slot_a) || NGIsSkinBackupSlot(slot_b) || NGSlotHasObjectMeshSwap(slot_a) ||
	        NGSlotHasObjectMeshSwap(slot_b)) {
		NGNoteSkinBackupSlot(slot_a);
		NGNoteSkinBackupSlot(slot_b);
	}
}

// The level's own mesh entry (an index into mesh_vtxbuf, which nothing writes
// after the load) a meshes[] pointer shows, or -1. A number of the level file,
// so it means the same thing after the level is loaded again.
int32_t NGMeshEntryOfPointer(const int16_t* mesh) {
	if (!mesh || !mesh_vtxbuf)
		return -1;
	for (int32_t i = 0; i < num_level_meshes; i++) {
		if ((const int16_t*)mesh_vtxbuf[i] == mesh)
			return i;
	}
	return -1;
}

// The savegame reader's half: mesh `mesh` of `slot` shows level entry `entry`. The
// drawn one is written at once, for chunk 0x8440 behind it, and both again after
// action 92's exchanges (NGSkinBackupAfterObjectMeshSwaps). `carry`: what Lara shows
// goes with LARA's own table - it is her table the level load gave her; not where the
// classic save area has already put back the very mesh she showed.
void NGRestoreSkinBackupSlotMesh(int32_t slot, int32_t mesh, int32_t entry, bool alternate, bool carry) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded || mesh < 0 ||
	        mesh >= (int32_t)objects[slot].nmeshes || entry < 0 || entry >= num_level_meshes)
		return;
	const int32_t place = objects[slot].mesh_index + mesh * 2 + (alternate ? 1 : 0);
	if (!alternate) {
		int16_t* const before = meshes[place];
		meshes[place] = (int16_t*)mesh_vtxbuf[entry];
		if (carry && slot == T4PlusGetLaraSlotID() && mesh < LARA_MESH_PTR_COUNT && lara.mesh_ptrs[mesh] == before)
			lara.mesh_ptrs[mesh] = meshes[place];
	}
	ng_skin_backup_restored.push_back({ place, entry });
	NGNoteSkinBackupSlot(slot);
}

// Both entries of every mesh of a slot, by the level's own mesh entry (log 1234).
void NGDebugPrintSlotMeshes(const char* when, int32_t slot) {
	if (!T4P_GETENV("T4P_DEBUG_SKIN_MESHES"))
		return;
	fprintf(stderr, "SLOT_MESHES: gc=%u %s: slot %d:", (uint32_t)GlobalCounter, when, slot);
	for (int32_t m = 0; m < (int32_t)objects[slot].nmeshes; m++)
		fprintf(stderr, " %d/%d", NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + m * 2]),
		        NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + m * 2 + 1]));
	fprintf(stderr, "\n");
	fflush(stderr);
}

static void NGSkinBackupAfterObjectMeshSwaps() {
	for (const NGSkinBackupEntry &restored : ng_skin_backup_restored)
		meshes[restored.place] = (int16_t*)mesh_vtxbuf[restored.entry];
	ng_skin_backup_restored.clear();
	for (int32_t i = 0; i < ng_skin_backup_slot_count; i++)
		NGDebugPrintSlotMeshes("after a load", ng_skin_backup_slots[i]);
}

// <&> is a SWAP_MESH_SLOT list index like its siblings' (DLL handler 0x1009f436).
bool NGBackupLaraSkinIntoSlot(uint8_t swap_index, uint8_t way) {
	return NGRunLaraMeshWorker(NGResolveSwapMeshSlot(swap_index, 106), way, 106);
}

// T4P_DEBUG_SKIN_MESHES=1: after each of 99 / 105 / 106, the level mesh entry
// every mesh Lara draws shows, and those of the slots named - "which outfit is
// she wearing, and what does the backup slot hold?" as numbers.
void NGDebugPrintLaraSkinMeshes(int32_t flip, int32_t base_slot) {
	if (!T4P_GETENV("T4P_DEBUG_SKIN_MESHES"))
		return;
	const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);
	auto row = [](const char* what, int32_t slot) {
		if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded) {
			fprintf(stderr, "  %-9s slot %d not loaded\n", what, slot);
			return;
		}
		fprintf(stderr, "  %-9s slot %3d:", what, slot);
		int32_t n = objects[slot].nmeshes < LARA_MESH_PTR_COUNT ? objects[slot].nmeshes : LARA_MESH_PTR_COUNT;
		for (int32_t i = 0; i < n; i++)
			fprintf(stderr, " %d", NGMeshEntryOfPointer(meshes[objects[slot].mesh_index + i * 2]));
		fprintf(stderr, "\n");
	};
	fprintf(stderr, "SKIN_MESHES: gc=%u after flipeffect %d: skin=%d joints=%d hair=%d scream=%d "
	        "gun_status=%d request_gun_type=%d\n",
	        (uint32_t)GlobalCounter, flip, (int32_t)info->lara_skin_slot, (int32_t)info->lara_skin_joints_slot,
	        (int32_t)info->lara_hair_slot, (int32_t)info->lara_scream_slot,
	        (int32_t)lara.gun_status, (int32_t)lara.request_gun_type);
	fprintf(stderr, "  mesh_ptrs          :");
	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
		fprintf(stderr, " %d", NGMeshEntryOfPointer(lara.mesh_ptrs[i]));
	fprintf(stderr, "\n");
	row("LARA", T4PlusGetLaraSlotID());
	row("joints", info->lara_skin_joints_slot);
	row("hair", info->lara_hair_slot);
	for (int32_t k = 0; k < 4 && base_slot >= 0; k++)
		row(k ? "slot+k" : "<&> slot", base_slot + k);
	fflush(stderr);
}

// Flipeffect 108: <&> 0 = show holsters, 1 = hide them (like with young Lara).
// `lara.holster` is a slot id supplying the holster meshes, and it is already in
// the vanilla savegame, so this needs no chunk of its own.
bool NGSetLaraHolstersVisible(uint8_t hide) {
	lara.holster = hide ? T4PlusGetLaraSlotID() : T4PlusGetLaraHolstersSlotID();
	return true;
}

// Flipeffects 99/105 change the per-level object config (its skin slot becomes LARA's own
// table, NGLaraWearsHerOwnTable; until log 1247 all four ids became the donors'), and it is
// read from the manifest ONCE per process (winmain.cpp) - it is not rebuilt at
// a level load, whatever the comment at chunk 0x8440's writer used to say. So a
// swap outlived the game it was made in: New Game without quitting, or a load
// of a save without that chunk, started in the swapped outfit with the level's
// toggle inverted, and the loader stitched the donor's joints instead of
// Lara's (log 721, review round 2 entry 5).
//
// Called at the top of S_LoadLevelFile, i.e. before CreateSkinningData reads
// these ids: every level goes back to the ids it had at the first level load of
// this process. A swap that should survive comes back afterwards the way it
// always did - chunk 0x8440, from the savegame or from the NG hub block.
void NGResetLaraSkinSlots() {
	struct Baseline { int16_t skin, joints, hair, scream; };
	static Baseline baseline[MOD_LEVEL_COUNT];
	static bool baseline_taken = false;

	if (!baseline_taken) {
		baseline_taken = true;
		for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
			const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(i);
			baseline[i] = { info->lara_skin_slot, info->lara_skin_joints_slot, info->lara_hair_slot, info->lara_scream_slot };
		}
		return;
	}

	if (T4P_GETENV("T4P_DEBUG_KEEP_SKIN_SWAP"))   // the pre-721 behaviour, for an A/B
		return;

	for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
		MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(i);
		const Baseline& b = baseline[i];
		if (info->lara_skin_slot == b.skin && info->lara_skin_joints_slot == b.joints &&
		        info->lara_hair_slot == b.hair && info->lara_scream_slot == b.scream)
			continue;
		Log(1, "NGResetLaraSkinSlots: level %d was left with an outfit swap (skin=%d joints=%d hair=%d scream=%d) - "
		       "back to skin=%d joints=%d hair=%d scream=%d before the level file loads.",
		    i, (int32_t)info->lara_skin_slot, (int32_t)info->lara_skin_joints_slot, (int32_t)info->lara_hair_slot,
		    (int32_t)info->lara_scream_slot, (int32_t)b.skin, (int32_t)b.joints, (int32_t)b.hair, (int32_t)b.scream);
		info->lara_skin_slot = b.skin;
		info->lara_skin_joints_slot = b.joints;
		info->lara_hair_slot = b.hair;
		info->lara_scream_slot = b.scream;
	}
}

void NGGetLaraSkinSlots(uint16_t *skin, uint16_t *joints, uint16_t *hair, uint16_t *scream) {
	MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);
	*skin = (uint16_t)info->lara_skin_slot;
	*joints = (uint16_t)info->lara_skin_joints_slot;
	*hair = (uint16_t)info->lara_hair_slot;
	*scream = (uint16_t)info->lara_scream_slot;
}

#if T4P_LEGACY_SAVES
static bool NGMeshSwapRecordIsCopyFrom(int32_t slot);   // TRNG's list, below
#endif

// Chunk 0x8440. Since log 1247 the meshes themselves are in chunk 0x846E, read before
// this one, and only LARA's own slot says "her table is the truth". A save from before
// names the donor slots she wore: they are exchanged with hers now, or copied when the
// save's list (0x8019) has them as a copy - the same picture, and the donors as TRNG has
// them. Her live pointers came back with the classic save, or with her from another
// level of the hub; only what shows LARA's table of the level load moves with it.
void NGRestoreLaraSkinSlots(uint16_t skin, uint16_t joints, uint16_t hair, uint16_t scream, bool hub) {
	const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);
	const int32_t lara_slot = T4PlusGetLaraSlotID();
#if T4P_LEGACY_SAVES
	auto put_on = [](int32_t own, uint16_t donor, bool headers, bool copied) {
		if (own < 0 || own >= NUMBER_OBJECTS || donor >= NUMBER_OBJECTS || (int32_t)donor == own ||
		        !objects[own].loaded || !objects[donor].loaded)
			return false;
		NGMoveLaraMeshes(own, donor, true, !copied, headers);
		return true;
	};
#endif

	if ((int32_t)skin == lara_slot) {
		NGLaraWearsHerOwnTable();
		return;   // 0x846E has put the four slots back
	}
#if T4P_LEGACY_SAVES
	const bool copied = NGMeshSwapRecordIsCopyFrom(skin);
	if (skin != (uint16_t)info->lara_skin_slot) {
		int16_t* before[LARA_MESH_PTR_COUNT];
		for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
			before[i] = meshes[objects[lara_slot].mesh_index + i * 2];
		if (put_on(lara_slot, skin, false, copied)) {
			NGLaraWearsHerOwnTable();
			for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
				if (lara.mesh_ptrs[i] == before[i] && (hub || !NGWasLaraMeshRestoredFromClassicChunk(i)))
					lara.mesh_ptrs[i] = meshes[objects[lara_slot].mesh_index + i * 2];
			}
		}
		NGLog(NG_LOG_TYPE_PRINT, "savegame: an outfit of a build before log 1247 - slot %u %s hers", (uint32_t)skin,
		      copied ? "copied onto" : "exchanged with");
	}
	// The trigger's <&> slot is so many before the part's (ng_lara_skin_ways).
	put_on(info->lara_skin_joints_slot, joints, true, NGMeshSwapRecordIsCopyFrom(joints - 1));
	put_on(info->lara_hair_slot, hair, true, NGMeshSwapRecordIsCopyFrom(hair - 2));
	if (info->lara_scream_slot >= 0)
		put_on(info->lara_scream_slot, scream, false,
		       NGMeshSwapRecordIsCopyFrom(scream - 3) || NGMeshSwapRecordIsCopyFrom(scream - 1));
#else
	auto donor = [](int32_t own, uint16_t slot) { return own >= 0 && slot < NUMBER_OBJECTS && (int32_t)slot != own; };
	if (donor(info->lara_skin_slot, skin) || donor(info->lara_skin_joints_slot, joints) || donor(info->lara_hair_slot, hair) ||
	        donor(info->lara_scream_slot, scream))
		T4POldSaveForm("an outfit by its donor slots (before log 1247)");
#endif
}

// Flipeffect 107: Lara. (Weapons) <&>Enable/disable usage of weapons.
//   <&> 0 = enable newly, 1 = disable (the weapons REMAIN in the inventory).
// Flares and the torch are not weapons and stay available - see LaraGun().
bool ng_lara_weapons_disabled = false;

bool NGSetLaraWeaponsDisabled(uint8_t disable) {
	ng_lara_weapons_disabled = (disable != 0);
	NGLog(NG_LOG_TYPE_PRINT, "Flipeffect 107: usage of weapons %s",
	      ng_lara_weapons_disabled ? "DISABLED" : "enabled");
	return true;
}

bool NGAreLaraWeaponsDisabled() {
	return ng_lara_weapons_disabled;
}

void NGRestoreLaraWeaponsDisabled(uint16_t disabled) {
	ng_lara_weapons_disabled = (disabled != 0);
}

void NGResetLaraWeaponsDisabled() {
	ng_lara_weapons_disabled = false;
}

void NGResetLaraMeshSwaps() {
	memset(ng_lara_mesh_source_slot, 0, sizeof(ng_lara_mesh_source_slot));
}

// T4P_DEBUG_FORCE_LARA_MESH="<mesh>,<slot>[;<mesh>,<slot>...]" - apply a mesh
// swap without reaching the trigger that does it, so the result can be looked at
// headlessly. Waits for a level and for its object slots to be loaded.
// T4P_DEBUG_FORCE_LARA_SKIN="<gc>:<slot>,<way>[;<gc>:<slot>,<way>...]" - drive
// flipeffect 99/105 without reaching the trigger. Needed because every call site
// in the whole corpus is a HEAVY trigger, fired by a moveable rather than by
// Lara, so there is nothing to walk onto; and no level's trigger GROUPS contain
// these flipeffects either, which is the route normally preferred over a force
// hook. Sibling of T4P_DEBUG_FORCE_LARA_MESH, which exists for flipeffect 100
// for the same reason.
void NGDebugForceLaraSkinSwap() {
	const char* spec_env = T4P_GETENV("T4P_DEBUG_FORCE_LARA_SKIN");
	if (!spec_env || gfCurrentLevel == 0) {
		return;
	}

	char spec[256];
	strncpy(spec, spec_env, sizeof(spec) - 1);
	spec[sizeof(spec) - 1] = 0;

	static int32_t applied_upto = -1;
	for (char* part = strtok(spec, ";"); part; part = strtok(NULL, ";")) {
		int32_t gc = 0, slot = 0, way = 0, flip = 99;
		if (sscanf(part, "%d:%d,%d,%d", &gc, &slot, &way, &flip) >= 3) {
			if ((int32_t)GlobalCounter >= gc && gc > applied_upto) {
				applied_upto = gc;
				if (flip != 105)
					flip = 99;
				NGSwapLaraSkinFromSlot((uint8_t)slot, (uint8_t)way, flip);
				const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);
				fprintf(stderr, "T4P_DEBUG_FORCE_LARA_SKIN: GlobalCounter=%u flipeffect %d slot-index %d way %d -> skin slot %d joints %d\n",
				        (uint32_t)GlobalCounter, flip, slot, way, (int32_t)info->lara_skin_slot,
				        (int32_t)info->lara_skin_joints_slot);
				fflush(stderr);
			}
		}
	}
}

void NGDebugForceLaraMeshSwap() {
	NGDebugForceLaraSkinSwap();

	const char* spec_env = T4P_GETENV("T4P_DEBUG_FORCE_LARA_MESH");
	if (!spec_env) {
		return;
	}

	if (gfCurrentLevel == 0) {
		return;
	}

	char spec[256];
	strncpy(spec, spec_env, sizeof(spec) - 1);
	spec[sizeof(spec) - 1] = 0;

	// Two forms. "<mesh>,<(E)>[;…]" applies once, 60 frames in. The scheduled
	// form "<gc>:<mesh>,<(E)>[;…]" applies each entry when GlobalCounter reaches
	// <gc>, so several candidate donors can be compared in ONE run by pairing it
	// with a T4P_DEBUG_SCREENSHOT_ONCE_AT_GLOBALCOUNTER list at the same counts -
	// far cheaper than one headless run per candidate.
	if (strchr(spec, ':')) {
		static int32_t applied_upto = -1;
		for (char* part = strtok(spec, ";"); part; part = strtok(NULL, ";")) {
			int32_t gc = 0, mesh = 0, e = 0;
			if (sscanf(part, "%d:%d,%d", &gc, &mesh, &e) == 3) {
				if ((int32_t)GlobalCounter >= gc && gc > applied_upto) {
					applied_upto = gc;
					fprintf(stderr, "T4P_DEBUG_FORCE_LARA_MESH: GlobalCounter=%u mesh %d <- slot %d\n",
					        (uint32_t)GlobalCounter, mesh, e);
					fflush(stderr);
					lara_set_single_mesh_from_slot((uint8_t)mesh, e);
				}
			}
		}
		return;
	}

	static bool forced = false;
	static int32_t delay = 0;
	if (forced || ++delay < 60) {
		return;
	}
	forced = true;

	for (char* part = strtok(spec, ";"); part; part = strtok(NULL, ";")) {
		int32_t mesh = 0, e = 0;
		if (sscanf(part, "%d,%d", &mesh, &e) == 2) {
			fprintf(stderr, "T4P_DEBUG_FORCE_LARA_MESH: mesh %d <- slot %d\n", mesh, e);
			fflush(stderr);
			lara_set_single_mesh_from_slot((uint8_t)mesh, e);
		}
	}
}

// T4P_DEBUG_DUMP_SLOT_MESHES=<slot>[,<slot>...]
// For each slot, its mesh_index/nmeshes and the bounding sphere of every
// mesh-pair entry from mesh_index onwards up to Lara's 15 - so "does
// mesh_index + 14*2 land on a head-sized mesh?" is answerable offline. Also
// names the object that owns each entry, which is what tells you whether the
// arithmetic has run off the end of the donor into its neighbour.
void NGDebugDumpSlotMeshes() {
	const char* spec_env = T4P_GETENV("T4P_DEBUG_DUMP_SLOT_MESHES");
	if (!spec_env) {
		return;
	}

	static bool dumped = false;
	if (dumped || gfCurrentLevel == 0) {
		return;
	}
	dumped = true;

	// "inv" cross-references the inventory table: for every entry, the object
	// slot it stands for, its ordinal in the loaded-slot list, and its inventory
	// NAME. That is how "which slot is the Riding Hat?" gets answered from the
	// level's own naming rather than by guessing at mesh shapes.
	if (!strcmp(spec_env, "inv")) {
		for (int32_t i = 0; i < NUM_INVOBJ; i++) {
			INVOBJ* io = &inventry_objects_list[i];
			int32_t slot = io->object_number;
			if (slot < 0 || slot >= NUMBER_OBJECTS) {
				continue;
			}
			int32_t ordinal = -1, seen = 0;
			for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
				if (!objects[s].loaded) {
					continue;
				}
				if (s == slot) {
					ordinal = seen;
					break;
				}
				seen++;
			}
			const char* nm = GetFixedStringForTextID(io->objname);
			fprintf(stderr, "INVLIST: inv=%3d slot=%4d loaded=%d ordinal=%3d name=\"%s\"\n",
			        i, slot, (int32_t)objects[slot].loaded, ordinal, nm ? nm : "(null)");
		}
		fflush(stderr);
		return;
	}

	// "all" enumerates every loaded slot in ascending order with its ordinal.
	// NOTE: flipeffect 100's (E) is an index into TRNG's fixed SET_STANDARD_MESH
	// table (see lara_set_single_mesh_from_slot) - it is NEITHER a raw slot id
	// NOR this loaded-slot ordinal. The ordinal is kept only because it makes
	// this list easy to cross-reference; the useful part of the dump is the
	// per-slot mesh counts.
	if (!strcmp(spec_env, "all")) {
		int32_t ordinal = 0;
		for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
			if (!objects[s].loaded) {
				continue;
			}
			MESH_DATA* md = (MESH_DATA*)meshes[objects[s].mesh_index];
			fprintf(stderr, "SLOTLIST: ordinal=%3d slot=%4d nmeshes=%2d mesh_index=%5d mesh0 r=%4d nVerts=%3d\n",
			        ordinal, s, (int32_t)objects[s].nmeshes, (int32_t)objects[s].mesh_index,
			        md ? md->r : 0, md ? md->nVerts : 0);
			ordinal++;
		}
		fflush(stderr);
		return;
	}

	char spec[256];
	strncpy(spec, spec_env, sizeof(spec) - 1);
	spec[sizeof(spec) - 1] = 0;

	for (char* part = strtok(spec, ","); part; part = strtok(NULL, ",")) {
		int32_t slot = atoi(part);
		if (slot < 0 || slot >= NUMBER_OBJECTS) {
			continue;
		}
		OBJECT_INFO* obj = &objects[slot];
		fprintf(stderr, "SLOTMESHES: slot %d loaded=%d mesh_index=%d nmeshes=%d\n",
		        slot, (int32_t)obj->loaded, (int32_t)obj->mesh_index, (int32_t)obj->nmeshes);
		if (!obj->loaded) {
			continue;
		}
		for (int32_t k = 0; k < 15; k++) {
			int32_t idx = obj->mesh_index + k * 2;
			// Which object owns this entry? The last slot whose range covers it.
			int32_t owner = -1;
			for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
				if (objects[s].loaded && idx >= objects[s].mesh_index &&
				    idx < objects[s].mesh_index + (int32_t)objects[s].nmeshes * 2) {
					owner = s;
					break;
				}
			}
			MESH_DATA* md = (MESH_DATA*)meshes[idx];
			// The bounding sphere in the header is WAD metadata and can be stale;
			// the vertex extents are what actually gets drawn. Print both so a
			// disagreement is visible.
			float vx0 = 0, vx1 = 0, vy0 = 0, vy1 = 0, vz0 = 0, vz1 = 0;
			if (md && md->Buffer && md->nVerts > 0) {
				vx0 = vx1 = md->Buffer[0].x;
				vy0 = vy1 = md->Buffer[0].y;
				vz0 = vz1 = md->Buffer[0].z;
				for (int32_t v = 1; v < md->nVerts; v++) {
					GFXVERTEX* gv = &md->Buffer[v];
					if (gv->x < vx0) vx0 = gv->x;
					if (gv->x > vx1) vx1 = gv->x;
					if (gv->y < vy0) vy0 = gv->y;
					if (gv->y > vy1) vy1 = gv->y;
					if (gv->z < vz0) vz0 = gv->z;
					if (gv->z > vz1) vz1 = gv->z;
				}
			}
			fprintf(stderr, "SLOTMESHES:   +%2d (meshes[%4d]) owner_slot=%4d sphere=(%5d,%5d,%5d) r=%4d nVerts=%3d verts x[%.0f..%.0f] y[%.0f..%.0f] z[%.0f..%.0f]\n",
			        k, idx, owner, md ? md->x : 0, md ? md->y : 0, md ? md->z : 0,
			        md ? md->r : 0, md ? md->nVerts : 0, vx0, vx1, vy0, vy1, vz0, vz1);

			// The ODD entry of the pair is the MESHSWAP variant. Report it only
			// when it actually differs from the own mesh - for most objects the
			// loader leaves them the same, so a difference is the interesting case
			// (it means the level supplied an alternate mesh for this body part).
			MESH_DATA* sw = (MESH_DATA*)meshes[idx + 1];
			if (sw && sw != md) {
				fprintf(stderr, "SLOTMESHES:       ^ MESHSWAP variant (meshes[%4d]) sphere=(%5d,%5d,%5d) r=%4d nVerts=%3d\n",
				        idx + 1, sw->x, sw->y, sw->z, sw->r, sw->nVerts);
			}
		}
	}
	fflush(stderr);
}

int16_t NGGetLaraMeshSourceSlot(int32_t lara_mesh) {
	if (lara_mesh < 0 || lara_mesh >= LARA_MESH_PTR_COUNT) {
		return 0;
	}
	return ng_lara_mesh_source_slot[lara_mesh];
}

void NGSetLaraMeshSourceSlot(int32_t lara_mesh, int16_t slot) {
	if (lara_mesh < 0 || lara_mesh >= LARA_MESH_PTR_COUNT) {
		return;
	}
	// Re-apply rather than just recording it: this is the savegame restore path.
	lara_set_single_mesh_from_slot((uint8_t)lara_mesh, (uint8_t)slot);
}

// NGLE - 118
bool perform_triggergroup_from_script_in_specific_way(uint8_t trigger_group_id, uint8_t execution_type) {
	return NGTriggerGroupFunction(trigger_group_id, execution_type);
}

// NGLE - 124  "FlipMap. Enable <&>flipmap with (E)buttons for activation"
//
// The scripted equivalent of a classic flipmap trigger carrying a chosen
// button mask, and it is the SAME body as the engine's own `TO_FLIPMAP` case
// in `TestTriggers` (non-SWITCH arm) - which is the corroboration that settled
// the decode.
//
// TRNG: flipeffect handler 0x1009fde8 pushes `(E) << 8` and `<&>`, then calls
// 0x10099ff2:
//
//     if (FlipMaps[f] & 0x100) return;              // one shot already spent
//     FlipMaps[f] |= (buttons & 0x3e00);
//     if ((FlipMaps[f] & 0x3e00) == 0x3e00) {
//         if (buttons & 0x100) FlipMaps[f] |= 0x100;
//         if (!FlipStats[f]) DoFlipMap(f);          // flip ON
//     } else if (FlipStats[f]) {
//         DoFlipMap(f);                             // buttons incomplete: flip BACK
//     }
//
// The `<< 8` is why `(E)` is the NGLE trigger-button panel read as a bitmask:
// bits 1..5 land on `IFL_CODEBITS` and bit 6 on `IFL_INVISIBLE`, TR4's one-shot.
// Coyote Creek 2's Aquatlantis passes (E) = 0x3f, i.e. all five buttons plus
// one shot, for flipmap 0 - "flip it now, once".
bool flipmap_enable_with_buttons(uint8_t flipmap_id, uint8_t buttons) {
	if (flipmap_id >= MAX_FLIPMAPS)
		return false;

	const int32_t mask = (int32_t)buttons << 8;

	// TRNG returns before touching anything once the one shot is spent.
	if (flipmap[flipmap_id] & IFL_INVISIBLE) {
		// Traced too: a spent one shot is a SILENT no-op, and "no line at all"
		// is indistinguishable from "the flipeffect never fired".
		if (T4P_GETENV("T4P_DEBUG_FLIPMAP_BUTTONS")) {
			fprintf(stderr, "FLIPBUTTONS: gc=%u flipmap=%d buttons=%#x -> IGNORED, one shot already spent (flipmap[]=%#x)\n",
			        (uint32_t)GlobalCounter, (int32_t)flipmap_id, (uint32_t)mask,
			        (uint32_t)flipmap[flipmap_id]);
			fflush(stderr);
		}
		return true;
	}

	flipmap[flipmap_id] |= mask & IFL_CODEBITS;

	if ((flipmap[flipmap_id] & IFL_CODEBITS) == IFL_CODEBITS) {
		if (mask & IFL_INVISIBLE)
			flipmap[flipmap_id] |= IFL_INVISIBLE;

		if (!flip_stats[flipmap_id])
			FlipMap(flipmap_id);
	} else if (flip_stats[flipmap_id]) {
		// Not all buttons set any more and the room IS flipped: flip it back.
		FlipMap(flipmap_id);
	}

	if (T4P_GETENV("T4P_DEBUG_FLIPMAP_BUTTONS")) {
		// Room count as well as state: "flipped, but this flipmap owns no
		// rooms" and "not flipped at all" look identical without it.
		char owned[256];
		int32_t n = 0, used = 0;
		owned[0] = 0;
		for (int32_t i = 0; i < number_rooms; i++) {
			if (room[i].flipped_room < 0 || room[i].FlipNumber != flipmap_id)
				continue;
			n++;
			if (used < (int32_t)sizeof(owned) - 16)
				used += snprintf(owned + used, sizeof(owned) - used, " %d->%d", i, (int32_t)room[i].flipped_room);
		}
		fprintf(stderr, "FLIPBUTTONS: gc=%u flipmap=%d buttons=%#x -> flipmap[]=%#x flip_stats=%d rooms_owned=%d:%s\n",
		        (uint32_t)GlobalCounter, (int32_t)flipmap_id, (uint32_t)mask,
		        (uint32_t)flipmap[flipmap_id], (int32_t)flip_stats[flipmap_id], n, owned);
		fflush(stderr);
	}

	return true;
}

// NGLE - 125
bool flipmap_on(uint8_t flipmap_id, uint8_t _unused_2) {
	if (flipmap_id >= MAX_FLIPMAPS) {
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 125: flipmap %d does not exist (the engine has %d)", (int32_t)flipmap_id, MAX_FLIPMAPS);
		return false;
	}

	flipmap[flipmap_id] |= IFL_CODEBITS;

	if (!flip_stats[flipmap_id])
		FlipMap(flipmap_id);

	return true;
}

// NGLE - 126
bool flipmap_off(uint8_t flipmap_id, uint8_t _unused_2) {
	if (flipmap_id >= MAX_FLIPMAPS) {
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 126: flipmap %d does not exist (the engine has %d)", (int32_t)flipmap_id, MAX_FLIPMAPS);
		return false;
	}

	flipmap[flipmap_id] &= ~(IFL_CODEBITS);

	if (flip_stats[flipmap_id])
		FlipMap(flipmap_id);

	return true;
}

// NGLE - 333/334: continuous flipmap alternation (e.g. blinking laser rooms).
NG_FLIPMAP_ALTERNATION ng_flipmap_alternation[MAX_FLIPMAPS];

void NGResetFlipmapAlternation() {
	memset(ng_flipmap_alternation, 0, sizeof(ng_flipmap_alternation));
}

void NGProcessFlipmapAlternation() {
	for (int32_t i = 0; i < MAX_FLIPMAPS; i++) {
		NG_FLIPMAP_ALTERNATION* alt = &ng_flipmap_alternation[i];
		if (!alt->active)
			continue;

		// TRNG's record counts its byte down to 0 and flips on the frame AFTER
		// (1.3.0.7 0x1004dc44): every (E) + 1 frames. Until log 1053 every (E).
		if (alt->counter > 0) {
			alt->counter--;
			continue;
		}
		alt->counter = alt->interval;

		if (flip_stats[i]) {
			flipmap_off((uint8_t)i, 0);
		} else {
			flipmap_on((uint8_t)i, 0);
		}

		// TEMP DEBUG (laser repro)
		if (T4P_GETENV("T4P_DEBUG_FLIPALT")) {
			fprintf(stderr, "FLIPALT: flipmap %d toggled to %d (interval %d)\n", i, flip_stats[i], alt->interval);
			fflush(stderr);
		}
	}
}

// NGLE - 333
bool flipmap_alternative_continuously(uint8_t flipmap_id, uint8_t frame_interval) {
	if (flipmap_id >= MAX_FLIPMAPS)
		return false;

	NG_FLIPMAP_ALTERNATION* alt = &ng_flipmap_alternation[flipmap_id];
	alt->active = true;
	alt->interval = frame_interval;
	alt->counter = alt->interval;
	return true;
}

// NGLE - 334
bool flipmap_stop_alternate(uint8_t flipmap_id, uint8_t final_flipmap_type) {
	if (flipmap_id >= MAX_FLIPMAPS)
		return false;

	ng_flipmap_alternation[flipmap_id].active = false;

	if (final_flipmap_type) {
		flipmap_on(flipmap_id, 0);
	} else {
		flipmap_off(flipmap_id, 0);
	}
	return true;
}

static NG_ORGANIZER* organizer_record_for_id(uint16_t organizer_id);

// NGLE - 127
bool organizer_enable(uint8_t organizer_id_lower, uint8_t organizer_id_upper) {
	uint16_t organizer_id = ((int16_t)organizer_id_upper << 8) | (int16_t)organizer_id_lower;
	if (organizer_id >= MAX_NG_ORGANIZERS) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer enable (127): id %d is out of range", (int32_t)organizer_id);
		return false;
	}
	if (const NG_ORGANIZER* organizer = organizer_record_for_id(organizer_id); organizer && (organizer->flags & NG_FO_DEMO_ORGANIZER)) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer enable (127): organizer %d belongs to a demo, which alone runs it", (int32_t)organizer_id);
		return false;
	}
	bool should_reset = NGIsOrganizerEnabled(organizer_id) == false;

	NGToggleOrganizer(organizer_id, true);

	// Docs say that if the organizer is disabled, if enable with flipeffect, it should always start from the beginning.
	if (should_reset)
		NGResetOrganizer(organizer_id);

	return true;
}

// NGLE - 128
bool organizer_disable(uint8_t organizer_id_lower, uint8_t organizer_id_upper) {
	uint16_t organizer_id = ((int16_t)organizer_id_upper << 8) | (int16_t)organizer_id_lower;
	if (organizer_id >= MAX_NG_ORGANIZERS) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer disable (128): id %d is out of range", (int32_t)organizer_id);
		return false;
	}
	if (const NG_ORGANIZER* organizer = organizer_record_for_id(organizer_id); organizer && (organizer->flags & NG_FO_DEMO_ORGANIZER)) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer disable (128): organizer %d belongs to a demo, which alone runs it", (int32_t)organizer_id);
		return false;
	}
	NGToggleOrganizer(organizer_id, false);

	return true;
}

// NGLE - 376
bool organizer_resume_from_first_command(uint8_t organizer_id_lower, uint8_t organizer_id_upper) {
	uint16_t organizer_id = ((int16_t)organizer_id_upper << 8) | (int16_t)organizer_id_lower;

	// Unlike organizer_enable(), "from the first command" resets
	// unconditionally rather than only when transitioning disabled->enabled -
	// confirmed via real playthrough: Movement At The Monastery's checkpoint
	// strength-upgrade sequence uses this to restart its organizer (which
	// applies the actual strength upgrade + "Novice" card) every time the
	// idle flyby completes, not just the first time.
	if (organizer_id >= MAX_NG_ORGANIZERS) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer resume (376): id %d is out of range", (int32_t)organizer_id);
		return false;
	}
	NGToggleOrganizer(organizer_id, true);
	NGResetOrganizer(organizer_id);

	return true;
}

// Flipeffects 376, 377 and 378 all RESUME an organizer and differ only in what
// they do to its schedule position and its clock. Decoded from
// Tomb_NextGeneration.dll, whose organizer runtime state is
// {u16 enabled; u16 next_appointment; u32 reference_time} at
// [StrGlob + id*8 + 0x320ce]; the flipeffect jump table (base 0x100a8633, index
// n-47) was verified against the KNOWN entry 376 -> 0x100a748f before these were
// read:
//
//   376 (0x100a748f)  next_appointment = 0;  reference_time = now   restart
//   377 (0x100a7576)  next_appointment kept; reference_time = 0      fire next NOW
//   378 (0x100a760f)  next_appointment kept; reference_time = now    next waits in full
//
// Our NG_ORGANIZER_STATE now carries both halves (see trng_extra_state.h), so all
// three are direct transcriptions: `current_tick` is TRNG's elapsed time, and
// zeroing it is `reference_time = now`.
//
// 377's `reference_time = 0` makes TRNG's elapsed effectively infinite, so the
// pending appointment is instantly due. Setting the clock to exactly that
// appointment's own wait has the identical effect on the very next processor pass,
// without a sentinel that would keep counting up.
//
// ng_organizer_states[] is keyed by record_id, but the APPOINTMENTS live in the
// record table keyed by table position, so a resume that needs the schedule walks it.
static NG_ORGANIZER* organizer_record_for_id(uint16_t organizer_id) {
	if (!ng_levels[gfCurrentLevel].records)
		return NULL;
	int32_t organizer_count = ng_levels[gfCurrentLevel].records->organizer_count;
	for (int32_t i = 0; i < organizer_count; i++) {
		if (ng_levels[gfCurrentLevel].records->organizer_table[i].record_id == organizer_id)
			return &ng_levels[gfCurrentLevel].records->organizer_table[i].record;
	}
	return NULL;
}

// NGLE - 377
bool organizer_resume_from_next_command_immediate(uint8_t organizer_id_lower, uint8_t organizer_id_upper) {
	uint16_t organizer_id = ((int16_t)organizer_id_upper << 8) | (int16_t)organizer_id_lower;
	NG_ORGANIZER* organizer = organizer_record_for_id(organizer_id);
	if (!organizer || organizer->appointment_count == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer resume (377): the organizer %d is missing", (int32_t)organizer_id);
		return false;
	}
	ng_organizer_states[organizer_id].current_tick =
		NGOrganizerWaitForNextAppointment(organizer_id, organizer);
	ng_organizer_states[organizer_id].clock_shift = 0;
	NGToggleOrganizer(organizer_id, true);
	return true;
}

// NGLE - 378
bool organizer_resume_from_next_command_in_its_own_time(uint8_t organizer_id_lower, uint8_t organizer_id_upper) {
	uint16_t organizer_id = ((int16_t)organizer_id_upper << 8) | (int16_t)organizer_id_lower;
	NG_ORGANIZER* organizer = organizer_record_for_id(organizer_id);
	if (!organizer || organizer->appointment_count == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "organizer resume (378): the organizer %d is missing", (int32_t)organizer_id);
		return false;
	}
	// reference_time = now, schedule position untouched: the appointment we are
	// pointing at has its whole wait still to run.
	ng_organizer_states[organizer_id].current_tick = 0;
	ng_organizer_states[organizer_id].clock_shift = 0;
	NGToggleOrganizer(organizer_id, true);
	return true;
}

// NGLE - 129
bool sound_play_cd_track_channel_2(uint8_t track_id, uint8_t looping) {
	NGNoteStandbyCdPlay(1);
	S_CDPlayExt(track_id, 1, looping, false);

	return true;
}

// NGLE - 130
bool sound_stop_cd_track_on_channel(uint8_t channel_id, uint8_t _unused) {
	// There are two audio channels; S_CDStopExt indexes its table with this.
	if (channel_id > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 130: audio channel %u does not exist", channel_id);
		return true;
	}
	S_CDStopExt(channel_id);

	return true;
}


// NGLE - 133
bool sound_set_x_volume_for_audio_track_on_channel(uint8_t volume, uint8_t channel) {
	// Not sure how accurate this behaviour is.
	if (!is_mod_trng_version_equal_or_greater_than_target(1, 1, 8, 7)) {
		if (volume == 0) {
			volume = 100;
		}
	}

	if (channel > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 133: audio channel %u does not exist", channel);
		return true;
	}
	S_CDSetChannelVolume(volume, channel);
	return true;
}

// NGLE - 134
bool lara_attract_lara_in_direction_on_ground_with_speed(uint8_t direction, uint8_t speed) {
	if (lara_item->pos.y_pos >= lara_item->floor) {
		NGAttractLaraInDirection(direction, speed);
	}

	return true;
}

// NGLE - 135
bool lara_attract_lara_in_direction_in_air_with_speed(uint8_t direction, uint8_t speed) {
	if (lara_item->pos.y_pos < lara_item->floor) {
		NGAttractLaraInDirection(direction, speed);
	}

	return true;
}

// NGLE - 136
// The <&> value is a 3-bit field, decoded per NG_Center's own value list for
// this trigger (manual block <START_EFFECT_136_T_H>):
//   bit 0: direction        - 0 = Upward, 1 = Down
//   bit 1: phase            - 0 = ONLY during the matching phase (up while
//          jumping / down while falling), 1 = "Always, jumping/falling phase"
//   bit 2: proportional     - 0 = shift position by (E) units per frame,
//          1 = accelerate fallspeed by (E) per frame
// The bit-1 polarity was originally implemented the other way round (gate when
// SET), which made <&>=6 - "Upward Proportional (Always)", the value MatM's
// canyon updraft columns use for its leap-of-faith secret - do nothing for a
// FALLING Lara, so the wind never caught her and the leap was unsurvivable.
bool lara_attract_lara_up_down(uint8_t type, uint8_t speed) {
	int32_t y_offset = 0;

	if (lara_item->fallspeed != 0) {
		if (type & 0x01) {
			y_offset = speed;
			if (!(type & 0x02) && lara_item->fallspeed < 0) {
				return true;
			}
		} else {
			y_offset = -speed;
			if (!(type & 0x02) && lara_item->fallspeed > 0) {
				return true;
			}
		}
	}

	if (type & 0x04) {
		lara_item->fallspeed += y_offset;
	} else {
		lara_item->pos.y_pos += y_offset;
	}

	return true;
}

// NGLE - 354
bool itemgroup_perform_x_trigger_with_e_itemgroup_of_statics(uint8_t trigger_value, uint8_t item_group) {
	if (item_group >= MAX_NG_ITEM_GROUPS) {
		return false;
	}

	NG_ITEM_GROUP& group = current_item_groups[item_group];

	// Decoded from the DLL (was a debug-only stub before 2026-08-05): the
	// handler (0x100a6406) resolves the (E) ItemGroup and, once per MEMBER,
	// calls TRNG's exported-trigger executor (0x1007e99f) with first_field 0
	// and <&> as the id. On that path the executor checks a runtime
	// "TriggerGroup id present" table and performs the TRIGGERGROUP with
	// that id - so <&> names a TriggerGroup, and the whole flipeffect is
	// "perform TriggerGroup <&> as many times as ItemGroup (E) has members".
	//
	// The repetition is load-bearing, not a quirk: Movement At The
	// Monastery's hanging-bowl finale is F354(<&>=TG 177, (E)=group 35 with
	// 31 statics), and TG 177 is an ELSE-chain that handles exactly ONE
	// statue per run (its first branch whose AkyVMix01 wholeness condition
	// matches, then the chain breaks) - hiding the statue's static and
	// lighting a flame in its place. Running it once per member is what
	// works through all of them.
	//
	// Our executor has no per-member "found item" substitution; TG 177 uses
	// only concrete targets, so none is needed here. If a level's F354
	// TriggerGroup ever reads the member as its target, that machinery goes
	// here.
	for (int32_t i = 0; i < group.item_count; i++) {
		NGTriggerGroupFunction(trigger_value, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}

	// The statics dump below predates the decode and stays: it answers
	// "which statics does this group actually reference" without a debugger.
	if (T4P_GETENV("T4P_DEBUG_ITEMGROUP_STATICS")) {
		fprintf(stderr, "ITEMGROUP_STATICS: trigger_value=%u item_group=%u item_count=%d\n", trigger_value, item_group, group.item_count);
		for (int32_t i = 0; i < group.item_count; i++) {
			int16_t script_item = group.item_list[i];
			if (script_item >= 0) {
				fprintf(stderr, "  [%d] script_item=%d -> MOVEABLE (non-negative, unexpected for a statics group)\n", i, script_item);
				continue;
			}
			for (int32_t convention = 0; convention < 2; convention++) {
				int32_t static_id = convention == 0 ? -script_item : (-script_item - 1);
				if (static_id < 0 || static_id >= NG_STATIC_ID_TABLE_SIZE) {
					fprintf(stderr, "  [%d] script_item=%d convention=%d -> STATIC out-of-range static_id=%d\n", i, script_item, convention, static_id);
					continue;
				}
				NGStaticTableEntry& entry = ng_static_id_table[static_id];
				if (entry.remapped_room_index < 0 || entry.remapped_room_index >= NG_ROOM_REMAP_TABLE_SIZE) {
					fprintf(stderr, "  [%d] script_item=%d convention=%d -> STATIC static_id=%d invalid remap=%d\n", i, script_item, convention, static_id, entry.remapped_room_index);
					continue;
				}
				int16_t real_room = ng_room_remap_table[entry.remapped_room_index].room_index;
				if (real_room < 0 || real_room >= number_rooms || entry.mesh_id < 0 || entry.mesh_id >= room[real_room].num_meshes) {
					fprintf(stderr, "  [%d] script_item=%d convention=%d -> STATIC static_id=%d invalid room/mesh (room=%d mesh=%d)\n", i, script_item, convention, static_id, real_room, entry.mesh_id);
					continue;
				}
				MESH_INFO& mesh = room[real_room].mesh[entry.mesh_id];
				fprintf(stderr, "  [%d] script_item=%d convention=%d -> STATIC static_id=%d room=%d static_number=%d pos=(%d,%d,%d) flags=%#06x\n",
				        i, script_item, convention, static_id, real_room, mesh.static_number, mesh.x, mesh.y, mesh.z, (uint16_t)mesh.Flags);
			}
		}
		fflush(stderr);
	}

	return true;
}

// NGLE - 158
bool lara_attract_lara_in_direction_on_ground_and_in_air_with_speed(uint8_t direction, uint8_t speed) {
	NGAttractLaraInDirection(direction, speed);

	return true;
}

// NGLE - 159
// The far view a level load sets comes from the script; one set by this
// flipeffect is remembered so savegame chunk 0x8464 can put it back (log 723).
static uint8_t ng_far_view_override_sectors = 0;

void NGResetFarViewOverride() {
	ng_far_view_override_sectors = 0;
}

uint8_t NGGetFarViewOverride() {
	return ng_far_view_override_sectors;
}

void NGRestoreFarViewOverride(uint8_t sectors) {
	ng_far_view_override_sectors = sectors;
	if (sectors)
		ClipRange = (float)sectors * float(BLOCK_SIZE);
}

bool distance_set_level_far_view_distance_to_x_number_of_sectors(uint8_t sectors, uint8_t _unused) {
	ClipRange = (float)sectors * float(BLOCK_SIZE);
	ng_far_view_override_sectors = sectors;

	return true;
}

// Flipeffects 163/164/165 set a room static's transparency. TRNG stores this in
// the static's own OCB word, which the level file carries in TR4's otherwise
// unused Intensity2 field and which our loader keeps in MESH_INFO::Flags - so
// setting the bit here is all that is needed, and savegame chunk 0x8022 (which
// saves each static's whole Flags word) persists it for free.
//
// Note the mutual exclusion: a static carrying the SCALE bit uses its low 12
// bits as a scale percentage, so the glass/ice bits are meaningless there and
// must not be set.

// --- flipeffect 172: rotating room statics (see trng_flipeffect.h) ---------

#define MAX_NG_ACTIVE_STATIC_ROTATIONS 16

struct NGStaticRotation {
	bool active = false;
	uint16_t record_id = 0;
	// Rotation units still to turn. Negative = endless (FROT_LOOP).
	int32_t remaining = 0;
};

static NGStaticRotation ng_static_rotations[MAX_NG_ACTIVE_STATIC_ROTATIONS];

// Resolves a record's ItemIndex (an NGLE static id) to the room static it names.
static MESH_INFO *NGResolveRotationStatic(const NG_ROTATE_ITEM *rec, uint16_t record_id) {
	uint16_t static_id = rec->index_item;
	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 172: record %u names static id %u, out of range", record_id, static_id);
		return NULL;
	}
	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 172: record %u static id %u resolves to no room or mesh", record_id, static_id);
		return NULL;
	}
	return mesh;
}

void NGResetStaticRotations() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		ng_static_rotations[i] = NGStaticRotation();
	}
}

// A flipeffect that names a PARAM_MOVE_ITEM / PARAM_ROTATE_ITEM record the level does
// not have does nothing (TRNG: `if (i == -1) ... break`, with a line in its log) - the
// script's leftovers. Until log 1049 the empty record was run: item or static 0, over
// no distance - a real static in Peak Pyramid.
static bool NGScriptRecordMissing(bool defined, int32_t flipeffect, const char *what, int32_t record_id) {
	if (!defined)
		NGLog(NG_LOG_TYPE_PRINT, "flipeffect %d: the level has no %s %d - nothing done, as TRNG", flipeffect, what, record_id);
	return !defined;
}

void NGStartStaticRotation(uint16_t record_id) {
	if (record_id >= MAX_NG_ROTATE_ITEMS) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 172: PARAM_ROTATE_ITEM id %u out of range", record_id);
		return;
	}
	const NG_ROTATE_ITEM *rec = &current_rotate_items[record_id];
	if (NGScriptRecordMissing(rec->defined, 172, "PARAM_ROTATE_ITEM", record_id))
		return;
	if (!rec->speed_h_rotation || rec->speed_h_rotation == 0xffff ||
	    rec->dir_h_rotation == 0xffff || !rec->dir_h_rotation) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Flipeffect 172: PARAM_ROTATE_ITEM %u has no horizontal rotation (dir %u speed %u) - nothing to do",
		      record_id, rec->dir_h_rotation, rec->speed_h_rotation);
		return;
	}
	if (rec->dir_v_rotation != 0xffff && rec->dir_v_rotation != 0) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Flipeffect 172: PARAM_ROTATE_ITEM %u asks for VERTICAL rotation, which a room static cannot do - ignored",
		      record_id);
	}
	if (!NGResolveRotationStatic(rec, record_id)) {
		return;
	}

	// A static that is turning already keeps its turn, whichever record started it
	// (TRNG's starter 0x1009ae1e leaves; until log 1053 the turn began again).
	NGStaticRotation *slot = NULL;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		if (ng_static_rotations[i].active && current_rotate_items[ng_static_rotations[i].record_id].index_item == rec->index_item)
			return;
	}
	{
		for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
			if (!ng_static_rotations[i].active) {
				slot = &ng_static_rotations[i];
				break;
			}
		}
	}
	if (!slot) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 172: already rotating %d statics, dropping record %u",
		      MAX_NG_ACTIVE_STATIC_ROTATIONS, record_id);
		return;
	}

	// FROT_LOOP turns forever and the manual says the angle is then ignored.
	bool endless = (rec->flags & 0x0001) != 0 || rec->h_rotation_angle == 0xffff;
	slot->active = true;
	slot->record_id = record_id;
	slot->remaining = endless ? -1 : (int32_t)rec->h_rotation_angle;
	// The starter marks the static for the savegame (0x1009ae1e's `or cl, 2`, log 1129).
	if (MESH_INFO *turned = NGResolveRotationStatic(rec, record_id))
		turned->Flags |= NG_STATIC_OCB_SAVE;

	if (T4P_GETENV("T4P_DEBUG_STATIC_ROTATE")) {
		fprintf(stderr, "STATICROT: GlobalCounter=%u start record %u static %u dir %u speed %u angle %d%s\n",
		        (uint32_t)GlobalCounter, record_id, rec->index_item, rec->dir_h_rotation,
		        rec->speed_h_rotation, slot->remaining, endless ? " (endless)" : "");
		fflush(stderr);
	}
}

void NGUpdateStaticRotations() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		NGStaticRotation &rot = ng_static_rotations[i];
		if (!rot.active) {
			continue;
		}
		const NG_ROTATE_ITEM *rec = &current_rotate_items[rot.record_id];
		MESH_INFO *mesh = NGResolveRotationStatic(rec, rot.record_id);
		if (!mesh) {
			rot = NGStaticRotation();
			continue;
		}
		// A static that is no longer there (shattered: bit 0 of its flags cleared) ends its
		// turn, with no sound (the DLL's type-31 tick 0x10052394, `and ecx, 1` on the mesh's
		// +0x10; log 1149). Until then it went on turning unseen.
		if (!(mesh->Flags & 1)) {
			if (T4P_GETENV("T4P_DEBUG_STATIC_ROTATE")) {
				fprintf(stderr, "STATICROT: GlobalCounter=%u record %u: the static is gone (flags %#x) - turn ended\n",
				        (uint32_t)GlobalCounter, rot.record_id, (uint32_t)(uint16_t)mesh->Flags);
				fflush(stderr);
			}
			rot = NGStaticRotation();
			continue;
		}
		PHD_3DPOS sound_at = {};
		sound_at.x_pos = mesh->x;
		sound_at.y_pos = mesh->y;
		sound_at.z_pos = mesh->z;

		// The frame after the last step ends the turn with the record's final sound - TRNG's
		// count is one more than the steps (log 1149; until then the turn ended on its last
		// step and neither sound played).
		if (rot.remaining == 0) {
			if (rec->final_sound != -1)
				SoundEffect(rec->final_sound, &sound_at, SFX_ALWAYS);
			rot.active = false;
			if (T4P_GETENV("T4P_DEBUG_STATIC_ROTATE")) {
				fprintf(stderr, "STATICROT: GlobalCounter=%u record %u finished, final sound %d\n",
				        (uint32_t)GlobalCounter, rot.record_id, (int32_t)rec->final_sound);
				fflush(stderr);
			}
			continue;
		}

		int32_t step = (int32_t)rec->speed_h_rotation;
		if (rot.remaining > 0 && step > rot.remaining) {
			step = rot.remaining;   // land exactly on the authored angle
		}

		// ROTH_CLOCKWISE 1 turns one way, ROTH_INV_CLOCKWISE 2 the other.
		mesh->y_rot = (int16_t)(mesh->y_rot + (rec->dir_h_rotation == 2 ? -step : step));
		if (rot.remaining > 0)
			rot.remaining -= step;
		// Every frame that turns plays the moving sound (SoundEffect lets a sample that is
		// still playing go on).
		if (rec->moving_sound != -1)
			SoundEffect(rec->moving_sound, &sound_at, SFX_ALWAYS);
	}
}

// ---------------------------------------------------------------------------
// Flipeffect 173: rotate a MOVEABLE from a PARAM_ROTATE_ITEM record. Same record
// type as flipeffect 172, which rotates a room static - the difference is only
// what `index_item` names, an NGLE moveable id here rather than a static id.
// Kept as its own slot table because a level can turn statics and moveables at
// once, and because a moveable can also rotate VERTICALLY, which a static
// cannot: `pos.x_rot` has no MESH_INFO counterpart.
// ---------------------------------------------------------------------------

#define MAX_NG_ACTIVE_ITEM_ROTATIONS 16

struct NGItemRotation {
	bool active = false;
	uint16_t record_id = 0;
	// Rotation units still to turn on each axis. Negative = endless (FROT_LOOP).
	int32_t remaining_h = 0;
	int32_t remaining_v = 0;
};

static NGItemRotation ng_item_rotations[MAX_NG_ACTIVE_ITEM_ROTATIONS];

// Resolves a record's ItemIndex (an NGLE moveable id) to the item it names,
// exactly as the move-item family does.
static ITEM_INFO *NGResolveRotationItem(const NG_ROTATE_ITEM *rec, uint16_t record_id) {
	if (rec->index_item >= NG_SCRIPT_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 173: record %u names moveable id %u, out of range", record_id, rec->index_item);
		return NULL;
	}

	int16_t script_item = ng_script_id_table[rec->index_item].script_index;
	if (script_item == -1) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 173: record %u names moveable id %u, which this level does not have",
		      record_id, rec->index_item);
		return NULL;
	}

	return T4PlusGetItemInfoForID(script_item);
}

// A direction word is "unset" as either NGLE's IGNORE or a plain zero, and an
// axis with no direction or no speed simply does not turn.
static bool NGRotationAxisActive(uint16_t dir, uint16_t speed) {
	return dir != 0 && dir != 0xffff && speed != 0 && speed != 0xffff;
}

void NGStartItemRotation(uint16_t record_id) {
	if (record_id >= MAX_NG_ROTATE_ITEMS) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 173: PARAM_ROTATE_ITEM id %u out of range", record_id);
		return;
	}

	const NG_ROTATE_ITEM *rec = &current_rotate_items[record_id];
	if (NGScriptRecordMissing(rec->defined, 173, "PARAM_ROTATE_ITEM", record_id))
		return;
	bool h = NGRotationAxisActive(rec->dir_h_rotation, rec->speed_h_rotation);
	bool v = NGRotationAxisActive(rec->dir_v_rotation, rec->speed_v_rotation);
	if (!h && !v) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Flipeffect 173: PARAM_ROTATE_ITEM %u turns on neither axis (dir_h %u speed_h %u, dir_v %u speed_v %u) - nothing to do",
		      record_id, rec->dir_h_rotation, rec->speed_h_rotation, rec->dir_v_rotation, rec->speed_v_rotation);
		return;
	}

	ITEM_INFO *rot_item = NGResolveRotationItem(rec, record_id);
	if (!rot_item) {
		return;
	}

	// TRNG's starter (DLL 0x1009ae1e) puts the item on the moved-item list
	// (0x1004aa12, the same call flipeffect 167's starter 0x1009a173 makes), so
	// chunk 0x8006 carries its x/y rotation in a savegame. Without this an
	// ANIMATING - no save_position - came back at its authored angle after a
	// finite turn had finished (log 723, review round 2 entry 7).
	NGAddItemMoved((int32_t)(rot_item - items));

	// An object that is turning already keeps its turn (as 172's static).
	NGItemRotation *slot = NULL;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		if (ng_item_rotations[i].active && current_rotate_items[ng_item_rotations[i].record_id].index_item == rec->index_item)
			return;
	}
	{
		for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
			if (!ng_item_rotations[i].active) {
				slot = &ng_item_rotations[i];
				break;
			}
		}
	}
	if (!slot) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 173: already rotating %d moveables, dropping record %u",
		      MAX_NG_ACTIVE_ITEM_ROTATIONS, record_id);
		return;
	}

	// FROT_LOOP turns forever and the manual says the angle is then ignored.
	bool endless = (rec->flags & 0x0001) != 0;
	slot->active = true;
	slot->record_id = record_id;
	slot->remaining_h = !h ? 0 : ((endless || rec->h_rotation_angle == 0xffff) ? -1 : (int32_t)rec->h_rotation_angle);
	slot->remaining_v = !v ? 0 : ((endless || rec->v_rotation_angle == 0xffff) ? -1 : (int32_t)rec->v_rotation_angle);

	if (T4P_GETENV("T4P_DEBUG_ITEM_ROTATE")) {
		fprintf(stderr, "ITEMROT: gc=%u start record %u moveable %u  h(dir %u speed %u rem %d)  v(dir %u speed %u rem %d)%s\n",
		        (uint32_t)GlobalCounter, record_id, rec->index_item,
		        rec->dir_h_rotation, rec->speed_h_rotation, slot->remaining_h,
		        rec->dir_v_rotation, rec->speed_v_rotation, slot->remaining_v,
		        endless ? " (endless)" : "");
		fflush(stderr);
	}
}

// Turns one axis by its step, clamping to whatever is left, and reports whether it
// turned this frame (an axis with nothing left does not).
static bool NGStepRotationAxis(int16_t *angle, uint16_t dir, uint16_t speed, int32_t *remaining) {
	if (*remaining == 0) {
		return false;
	}

	int32_t step = (int32_t)speed;
	if (*remaining > 0 && step > *remaining) {
		step = *remaining;   // land exactly on the authored angle
	}

	// Direction 1 turns one way, 2 the other - the same ROTH_ pair flipeffect
	// 172 uses for statics.
	*angle = (int16_t)(*angle + (dir == 2 ? -step : step));

	if (*remaining > 0) {
		*remaining -= step;
		if (*remaining < 0)
			*remaining = 0;
	}
	return true;
}

void NGUpdateItemRotations() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		NGItemRotation &rot = ng_item_rotations[i];
		if (!rot.active) {
			continue;
		}

		const NG_ROTATE_ITEM *rec = &current_rotate_items[rot.record_id];
		ITEM_INFO *item = NGResolveRotationItem(rec, rot.record_id);
		if (!item) {
			rot = NGItemRotation();
			continue;
		}

		bool turned_h = NGStepRotationAxis(&item->pos.y_rot, rec->dir_h_rotation, rec->speed_h_rotation, &rot.remaining_h);
		// ROTV_FORWARD (1) turns x_rot DOWN, ROTV_BACKWARD (2) up (0x1009b0a5: the neg
		// is the first one's) - the other way round until log 1053; no installed script turns one.
		bool turned_v = NGStepRotationAxis(&item->pos.x_rot, rec->dir_v_rotation == 2 ? 1 : 2, rec->speed_v_rotation, &rot.remaining_v);

		if (T4P_GETENV("T4P_DEBUG_ITEM_ROTATE") && ((uint32_t)GlobalCounter % 30) == 0) {
			fprintf(stderr, "ITEMROT: gc=%u record %u turning -> y_rot=%d x_rot=%d (rem h=%d v=%d) moving sound %d\n",
			        (uint32_t)GlobalCounter, rot.record_id, item->pos.y_rot, item->pos.x_rot,
			        rot.remaining_h, rot.remaining_v, (int32_t)rec->moving_sound);
			fflush(stderr);
		}

		// As TRNG's type-32 tick (0x100524ab in 1.3.0.7, 0x1004996f in Requiem's 1.2.2.7): a
		// frame that turns plays the record's moving sound at the item; the frame after the
		// last step - TRNG's count is one more than the steps - plays the final sound and ends
		// the turn (log 1149; until then it ended on its last step and neither sound played).
		if (turned_h || turned_v) {
			if (rec->moving_sound != -1)
				SoundEffect(rec->moving_sound, &item->pos, SFX_ALWAYS);
			continue;
		}
		const int32_t final_played = rec->final_sound != -1 ? SoundEffect(rec->final_sound, &item->pos, SFX_ALWAYS) : 0;
		rot.active = false;
		if (T4P_GETENV("T4P_DEBUG_ITEM_ROTATE")) {
			fprintf(stderr, "ITEMROT: gc=%u record %u finished (y_rot=%d x_rot=%d) final sound %d (%s)\n",
			        (uint32_t)GlobalCounter, rot.record_id, item->pos.y_rot, item->pos.x_rot, (int32_t)rec->final_sound,
			        rec->final_sound == -1 ? "none" : final_played ? "played" : "not played");
			fflush(stderr);
		}
	}
}

// ---------------------------------------------------------------------------
// Flipeffects 97 / 98: TRNG's BACKUP files - a save/restore namespace separate
// from the numbered slots, used by a level to snapshot and roll back without
// touching the player's own saves.
//
// Both handlers in Tomb_NextGeneration.dll only QUEUE the operation (they write
// a request code and the index to globals) and something later performs it. That
// is not an implementation detail to ignore: saving means serialising the live
// game, and restoring means tearing the level down and rebuilding it, neither of
// which can happen part-way through a trigger list. So the same split is kept
// here - the flipeffect records the request, ControlPhase services it.
//
// The file is TRNG's `Data//Demo%d.backup` (the format string is in the DLL).
// The name is kept; the location is not - it goes in this port's per-game save
// directory rather than the game folder's Data/, which is where everything else
// this engine writes lives.
// ---------------------------------------------------------------------------

enum NGBackupRequest {
	NG_BACKUP_NONE = 0,
	NG_BACKUP_SAVE,
	NG_BACKUP_LOAD,
};

static int32_t ng_backup_request = NG_BACKUP_NONE;
static int32_t ng_backup_index = 0;
static int32_t ng_backup_load_mode = 0;
// (E) 1 / 2 (log 884): the frames still to run before the screen is hidden, and what the
// drawing state was before this load hid it (put back if the backup cannot be read).
static int32_t ng_backup_countdown = 0;
static bool ng_backup_hid_screen = false;
static NG_DRAW_STATE ng_backup_draw_state_before = NG_DRAW_STATE_ACTIVE;

static void NGBackupFileName(int32_t index, char *out, size_t out_size) {
	snprintf(out, out_size, "Demo%d.backup", index);
}

void NGRequestBackupSave(int32_t index) {
	ng_backup_request = NG_BACKUP_SAVE;
	ng_backup_index = index;
}

// 0x1009f0e3: (E) 0 is request 2, the load at the next frame; any other (E) is request 4
// with a count of 3 (0x10269b9e) and the index word <&> | (E) << 8.
void NGRequestBackupLoad(int32_t index, int32_t mode) {
	ng_backup_request = NG_BACKUP_LOAD;
	ng_backup_index = index;
	ng_backup_load_mode = mode;
	ng_backup_countdown = mode ? 3 : 0;
	ng_backup_hid_screen = false;
}

void NGResetBackupRequest() {
	ng_backup_request = NG_BACKUP_NONE;
	ng_backup_countdown = 0;
	ng_backup_hid_screen = false;
}

// Returns non-zero when the caller must end the level loop with that status -
// a restore has replaced the game state and the level has to be rebuilt from it,
// which is the same code (2) the load-game menu path returns.
int32_t NGProcessBackupRequest() {
	if (ng_backup_request == NG_BACKUP_NONE) {
		return 0;
	}

	// (E) 1 and 2 (0x10060189, the request-4 branch of TRNG's per-frame routine): the game
	// runs on for two more frames; on the third the screen is hidden by performing
	// flipeffect 54 with no time limit - (E) 1 as its (E) 1 "let current frame", (E) 2 as
	// its (E) 0 "black screen"; any other (E) hides nothing - and the load is the frame after
	// (the request becomes 2). The hidden screen covers the loading screen too (RenderLoadPic,
	// NGLoadScreenHidden) and ends when the restored level is set up (NGSetupLevelExtraState;
	// TRNG 0x1007b84d clears flipeffect 54's flag when the request is 3, "a backup was loaded").
	if (ng_backup_request == NG_BACKUP_LOAD && ng_backup_countdown > 0) {
		if (--ng_backup_countdown > 0) {
			return 0;
		}
		if (ng_backup_load_mode == 1 || ng_backup_load_mode == 2) {
			ng_backup_draw_state_before = ng_drawing_state;
			ng_backup_hid_screen = true;
			hide_screen_for_time(0, ng_backup_load_mode == 2);
		}
		if (T4P_GETENV("T4P_DEBUG_BACKUP")) {
			fprintf(stderr, "BACKUP: gc=%u load of backup %d, (E)=%d: %s, the load is next frame\n", (uint32_t)GlobalCounter,
			        ng_backup_index, ng_backup_load_mode,
			        ng_backup_load_mode == 1 ? "screen frozen" : ng_backup_load_mode == 2 ? "screen black" : "screen left as it is");
			fflush(stderr);
		}
		return 0;
	}

	int32_t request = ng_backup_request;
	int32_t index = ng_backup_index;
	int32_t mode = ng_backup_load_mode;
	ng_backup_request = NG_BACKUP_NONE;

	char name[64];
	NGBackupFileName(index, name, sizeof(name));

	if (request == NG_BACKUP_SAVE) {
		// "Silent" is the whole point: no menu, no slot list, no save counter
		// shown. sgSaveGame() fills the savegame struct from the live game
		// exactly as the save menu does; S_SaveGame writes it to our file.
		sgSaveGame(true);
		int32_t ok = S_SaveGame(0, name);

		if (T4P_GETENV("T4P_DEBUG_BACKUP")) {
			fprintf(stderr, "BACKUP: gc=%u saved backup %d to \"%s\" -> %s\n",
			        (uint32_t)GlobalCounter, index, name, ok ? "ok" : "FAILED");
			fflush(stderr);
		}
		return 0;
	}

	// (E) selects how the load is presented: 0 standard (progress bar + load camera), 1 the
	// last game frame stays up, 2 black (the manual's "hidden screen" and "black screen").
	// 1 and 2 have hidden the screen above, three frames after the flipeffect.
	if (!S_LoadGame(0, name)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 98: backup file \"%s\" does not exist or is unreadable", name);
		// TRNG goes on to the level reload whatever the read gave (0x1006021d returns 0x82
		// unconditionally), and the reload ends the hidden screen. This port keeps the level
		// running instead (log 775), so it must show the screen again itself.
		if (ng_backup_hid_screen) {
			ng_drawing_state = ng_backup_draw_state_before;
			ng_backup_hid_screen = false;
		}
		return 0;
	}

	if (T4P_GETENV("T4P_DEBUG_BACKUP")) {
		fprintf(stderr, "BACKUP: gc=%u restored backup %d from \"%s\" ((E)=%d), restarting the level\n",
		        (uint32_t)GlobalCounter, index, name, mode);
		fflush(stderr);
	}
	ng_backup_hid_screen = false;

	return 2;
}

// ---------------------------------------------------------------------------
// Flipeffect 344: "Swap mesh of current Horizontal object with <&>Slot mesh".
//
// "Horizontal" is a mistranslation of HORIZON: the handler in
// Tomb_NextGeneration.dll swaps against a hard-coded slot 0x1cb = 459, which is
// the HORIZON (skybox) slot. So this trigger changes the sky.
//
// Its <&> is not a slot number but an index into the same #SWAP_MESH_SLOT#
// list flipeffects 99/105/106/340 use - ng_swap_mesh_slot_list, defined above
// the whole-body skin swap that shares it. The levels pass 61, 69 and 76,
// which are slots 428, 444 and 458 (ANIMATING1_MIP, ANIMATING9_MIP,
// ANIMATING16_MIP), and reading <&> as a slot directly would have swapped the
// sky with whatever object happens to live at slot 61.
//
// The swap itself is of MESH POINTERS in the global meshes[] table, one
// own-mesh entry per mesh over the HORIZON's own mesh count - the DLL does not
// touch either object's mesh_index or nmeshes. That matters: it means the exchange is
// symmetric and calling the trigger again puts the original sky back.
// ---------------------------------------------------------------------------

// Which list indices are currently swapped. meshes[] is rebuilt from the level
// file on every load, so without this the sky reverts on reload - the same bug
// class as the fog, fade, item-movement and rotation fixes. Each call TOGGLES,
// so the set is all that needs saving; re-applying it restores the same state.
#define MAX_NG_SWAPPED_HORIZON_MESHES 16
static uint16_t ng_swapped_horizon_meshes[MAX_NG_SWAPPED_HORIZON_MESHES];
static int32_t ng_swapped_horizon_mesh_count = 0;

static void NGNoteHorizonMeshSwapped(uint16_t list_index) {
	for (int32_t i = 0; i < ng_swapped_horizon_mesh_count; i++) {
		if (ng_swapped_horizon_meshes[i] != list_index) {
			continue;
		}
		// Swapped back: drop it from the set.
		ng_swapped_horizon_meshes[i] = ng_swapped_horizon_meshes[--ng_swapped_horizon_mesh_count];
		return;
	}

	if (ng_swapped_horizon_mesh_count < MAX_NG_SWAPPED_HORIZON_MESHES) {
		ng_swapped_horizon_meshes[ng_swapped_horizon_mesh_count++] = list_index;
	}
}

int32_t NGGetSwappedHorizonMeshCount() {
	return ng_swapped_horizon_mesh_count;
}

uint16_t NGGetSwappedHorizonMesh(int32_t index) {
	return (index >= 0 && index < ng_swapped_horizon_mesh_count) ? ng_swapped_horizon_meshes[index] : 0;
}

void NGResetSwappedHorizonMeshes() {
	ng_swapped_horizon_mesh_count = 0;
	NGResetMeshSwapRecords();
}

// ---------------------------------------------------------------------------
// TRNG's own list of the mesh exchanges a level has made (log 1053): what 99 / 105 /
// 106 / 340 / 341 / 344 and action 37 each add, and what it saves as chunk 0x8019 -
// three words a record, the way (0x4000 a copy, 0x8000 a backup), the slot (0 = Lara)
// and the other slot - and runs through again after a load, meshes[] being the level
// file's again by then. The rule is SalvaRecordSwapMesh's: an exchange made twice is
// none, so it leaves the list; a copy takes every earlier record of its OTHER slot out.
//
// The port keeps its own state for the same things by its END (0x844A / 0x844E /
// 0x8440 / 0x846E), which its saves are restored from; this list is there to be
// written - without it the Windows original had the level file's own sky again after
// loading one of ours, in the nine installed games that exchange it (344) - and to be
// run through when a save the original wrote comes in.
// ---------------------------------------------------------------------------

struct NGMeshSwapRecord {
	uint16_t way;
	int16_t slot;
	int16_t other_slot;
};

#define MAX_NG_MESH_SWAP_RECORDS 100
static NGMeshSwapRecord ng_mesh_swap_records[MAX_NG_MESH_SWAP_RECORDS];
static int32_t ng_mesh_swap_record_count = 0;

void NGResetMeshSwapRecords() {
	ng_mesh_swap_record_count = 0;
}

void NGNoteMeshSwapRecord(uint16_t way, int32_t slot, int32_t other_slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || other_slot < 0 || other_slot >= NUMBER_OBJECTS)
		return;
	if (way & 0x4000) {
		int32_t kept = 0;
		for (int32_t i = 0; i < ng_mesh_swap_record_count; i++) {
			if (ng_mesh_swap_records[i].other_slot != other_slot)
				ng_mesh_swap_records[kept++] = ng_mesh_swap_records[i];
		}
		ng_mesh_swap_record_count = kept;
	} else {
		for (int32_t i = 0; i < ng_mesh_swap_record_count; i++) {
			const NGMeshSwapRecord &r = ng_mesh_swap_records[i];
			if (r.way != way || r.slot != slot || r.other_slot != other_slot)
				continue;
			for (ng_mesh_swap_record_count--; i < ng_mesh_swap_record_count; i++)
				ng_mesh_swap_records[i] = ng_mesh_swap_records[i + 1];
			return;
		}
	}
	if (ng_mesh_swap_record_count >= MAX_NG_MESH_SWAP_RECORDS) {
		NGLog(NG_LOG_TYPE_ERROR, "more than %d mesh exchanges in one level - one is not saved for the Windows original",
		      MAX_NG_MESH_SWAP_RECORDS);
		return;
	}
	ng_mesh_swap_records[ng_mesh_swap_record_count++] = { way, (int16_t)slot, (int16_t)other_slot };
}

#if T4P_LEGACY_SAVES
// Whether the list holds `slot` as the donor of a copy onto Lara (105, 415).
static bool NGMeshSwapRecordIsCopyFrom(int32_t slot) {
	for (int32_t i = 0; i < ng_mesh_swap_record_count; i++) {
		if (ng_mesh_swap_records[i].slot == 0 && (ng_mesh_swap_records[i].way & 0x4000) && ng_mesh_swap_records[i].other_slot == slot)
			return true;
	}
	return false;
}
#endif

int32_t NGGetMeshSwapRecordCount() {
	return ng_mesh_swap_record_count;
}

void NGGetMeshSwapRecord(int32_t index, uint16_t out[3]) {
	out[0] = ng_mesh_swap_records[index].way;
	out[1] = (uint16_t)ng_mesh_swap_records[index].slot;
	out[2] = (uint16_t)ng_mesh_swap_records[index].other_slot;
}

static int32_t NGSwapMeshListIndexOfSlot(int32_t slot) {
	for (int32_t i = 0; i < (int32_t)(sizeof(ng_swap_mesh_slot_list) / sizeof(ng_swap_mesh_slot_list[0])); i++) {
		if (ng_swap_mesh_slot_list[i] == slot)
			return i;
	}
	return -1;
}

// One record out of a save: `run` makes the exchange (a save the Windows original
// wrote), else it is only noted (one of the port's own, whose chunks above hold it).
void NGRestoreMeshSwapRecord(uint16_t way, int32_t slot, int32_t other_slot, bool run) {
	NGNoteMeshSwapRecord(way, slot, other_slot);
	if (!run)
		return;
	const int32_t list_index = NGSwapMeshListIndexOfSlot(other_slot);
	if (slot == 0) {
		NGRunLaraMeshWorker(other_slot, (uint8_t)(way & 0xff), (way & 0x8000) ? 106 : (way & 0x4000) ? 105 : 99);
	} else if (way & 0x4000) {
		NGCopySlotMeshes(slot, other_slot, 414);
	} else if (slot == HORIZON && list_index >= 0) {
		NGSwapHorizonMesh((uint16_t)list_index);
	} else {
		NGSwapSlotMeshes(slot, other_slot, 341);
	}
}

#if T4P_LEGACY_SAVES
// A save of the port's own from before log 1053 has the port's chunks and no list.
void NGNoteHorizonSwapOfOldSave(uint16_t list_index) {
	const int32_t list_size = (int32_t)(sizeof(ng_swap_mesh_slot_list) / sizeof(ng_swap_mesh_slot_list[0]));
	if (list_index < list_size)
		NGNoteMeshSwapRecord(0, HORIZON, ng_swap_mesh_slot_list[list_index]);
}
#endif

// The worker of 340 / 341 / 344, action 37 and (1.3.1.0) the copies 413 / 414 / 416. Up to
// 1.3.0.7 (0x1003b32b) it exchanges the drawn entry of each mesh only and counts by its
// first slot; 1.3.1.0's (0x1003c81d) takes the alternate too - the mesh an item's meshswap
// bits or action 92 show - and stops at the shorter slot, as the port always has.
static bool NGSlotWorkerTakesAlternates() {
	return is_mod_trng_version_equal_or_greater_than_target(1, 3, 1, 0);
}

static int32_t NGExchangeSlotMeshes(int32_t slot_a, int32_t slot_b) {
	const int32_t count = objects[slot_a].nmeshes < objects[slot_b].nmeshes ? objects[slot_a].nmeshes : objects[slot_b].nmeshes;
	const int32_t step = NGSlotWorkerTakesAlternates() ? 1 : 2;
	for (int32_t i = 0; i < count * 2; i += step) {
		int16_t* const mesh = meshes[objects[slot_a].mesh_index + i];
		meshes[objects[slot_a].mesh_index + i] = meshes[objects[slot_b].mesh_index + i];
		meshes[objects[slot_b].mesh_index + i] = mesh;
	}
	return count;
}

void NGSwapHorizonMesh(uint16_t list_index) {
	const int32_t list_size = (int32_t)(sizeof(ng_swap_mesh_slot_list) / sizeof(ng_swap_mesh_slot_list[0]));
	if (list_index >= list_size) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 344: <&> %u is past the end of the swap-mesh slot list (%d entries)",
		      list_index, list_size);
		return;
	}

	int16_t other_slot = ng_swap_mesh_slot_list[list_index];
	OBJECT_INFO *horizon = &objects[HORIZON];
	OBJECT_INFO *other = &objects[other_slot];

	if (!horizon->loaded || !other->loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 344: HORIZON loaded=%d, slot %d loaded=%d - nothing swapped",
		      horizon->loaded ? 1 : 0, other_slot, other->loaded ? 1 : 0);
		return;
	}

	// The DLL loops over the HORIZON's mesh count, so a shorter partner slot
	// would be read past its end. Refuse rather than reproduce that.
	if (other->nmeshes < horizon->nmeshes) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 344: slot %d has %d meshes, fewer than HORIZON's %d - nothing swapped",
		      other_slot, other->nmeshes, horizon->nmeshes);
		return;
	}

	const void *before_horizon = meshes[horizon->mesh_index];
	const void *before_other = meshes[other->mesh_index];

	// The handler (DLL 1.3.0.7 0x100a5cd4) is `push SWAP_MESH_SLOT[<&>] / push
	// 1CBh / call 0x10002c43` - the worker flipeffects 340 / 341 use, with the
	// HORIZON as its first slot. That worker steps both mesh indices by TWO
	// (meshes[] holds a pair per mesh; only the own-mesh entry is exchanged).
	// The loop here stepped by one until log 775, which is the same thing for
	// a one-mesh horizon - and every installed level's horizon has one.
	NGExchangeSlotMeshes(HORIZON, other_slot);

	NGNoteHorizonMeshSwapped(list_index);
	NGNoteSlotMeshesExchanged(HORIZON, other_slot);

	if (T4P_GETENV("T4P_DEBUG_SWAP_MESH")) {
		fprintf(stderr, "SWAPMESH: gc=%u flipeffect 344 swapped HORIZON (%d meshes at %d) with slot %d (at %d): "
		        "%p<->%p became %p<->%p\n",
		        (uint32_t)GlobalCounter, horizon->nmeshes, horizon->mesh_index, other_slot, other->mesh_index,
		        before_horizon, before_other,
		        (const void*)meshes[horizon->mesh_index], (const void*)meshes[other->mesh_index]);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Flipeffects 340/341: swap the MESH POINTERS of two object slots - the
// slot-level cousin of 344, changing the appearance of every instance of both
// objects. Both route to the DLL's worker 0x1003b32b (via thunk 0x10002c43):
//
//   nA = objects[slotA].nmeshes; a = objects[slotA].mesh_index; b = objects[slotB].mesh_index;
//   for (i = 0; i < nA; i++, a += 2, b += 2) swap(meshes[a], meshes[b]);
//
// Note the STRIDE 2: only the own-mesh entry of each meshes[] pair is
// exchanged, never the odd MESHSWAP-variant entry, and the loop is bounded by
// slot A's mesh count alone - the DLL happily walks past a shorter slot B into
// its neighbours' pointers. We bound by the shorter of the two and log the
// difference instead of reproducing that corruption.
//
//   340 "Swap Mesh of <&>Extra Lara Slots with that of (E)Slot" (0x100a5ab1):
//       slotA = <&> VERBATIM (the #LARA_OTHER_SLOTS# list stores raw slot
//       ids), slotB = SWAP_MESH_SLOT[(E)]. No installed level uses it.
//   341 "Swap mesh of <&>Slot with mesh of (E)Slot" (0x100a5ae9): BOTH params
//       resolve through the #SLOT_MESH_MOVEABLES# list below (the DLL's
//       121-entry, -1-terminated table at 0x10159dd4, read via the pointer at
//       0x103df413). Kitten Adventure 3 fires it three times, <&>=7 (E)=94 ->
//       slots 43 and 429.
//
// meshes[] is rebuilt from the level file on every load, so like 344 the
// applied swaps are a toggle SET that must be saved and re-applied - chunk
// 0x844E, keyed by the resolved slot pair.
// ---------------------------------------------------------------------------

static const int16_t ng_slot_mesh_moveables_list[] = {
	 31,  32,  34,  35,  37,  37,  41,  43,  45,  47,  49,  51,  53,  55,  57,  59,
	 61,  63,  65,  67,  69,  71,  73,  75,  77,  79,  81,  83,  84,  86,  87,  88,
	 89,  90,  91,  93,  95,  97,  99, 101, 102, 104, 106, 107, 117, 118, 119, 120,
	121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 138, 139, 140, 141, 149, 150,
	156, 157, 158, 159, 160, 161, 162, 163, 246, 247, 306, 307, 308, 309, 310, 311,
	312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 417, 418, 419, 427, 429, 431,
	433, 435, 437, 439, 441, 443, 445, 447, 449, 451, 453, 455, 457, 465, 467, 471,
	481, 482, 483, 484, 485, 486, 488, 489, 490,
};
#define NG_SLOT_MESH_MOVEABLES_LIST_COUNT \
	((int32_t)(sizeof(ng_slot_mesh_moveables_list) / sizeof(ng_slot_mesh_moveables_list[0])))

// The set of currently-swapped slot pairs, for chunk 0x844E. Each successful
// swap toggles its (unordered) pair in and out of the set.
#define MAX_NG_SWAPPED_SLOT_PAIRS 16
static uint16_t ng_swapped_slot_pairs[MAX_NG_SWAPPED_SLOT_PAIRS][2];
static int32_t ng_swapped_slot_pair_count = 0;

static void NGNoteSlotMeshesSwapped(uint16_t slot_a, uint16_t slot_b) {
	for (int32_t i = 0; i < ng_swapped_slot_pair_count; i++) {
		bool same = (ng_swapped_slot_pairs[i][0] == slot_a && ng_swapped_slot_pairs[i][1] == slot_b) ||
		            (ng_swapped_slot_pairs[i][0] == slot_b && ng_swapped_slot_pairs[i][1] == slot_a);
		if (!same)
			continue;
		ng_swapped_slot_pairs[i][0] = ng_swapped_slot_pairs[--ng_swapped_slot_pair_count][0];
		ng_swapped_slot_pairs[i][1] = ng_swapped_slot_pairs[ng_swapped_slot_pair_count][1];
		return;
	}
	if (ng_swapped_slot_pair_count < MAX_NG_SWAPPED_SLOT_PAIRS) {
		ng_swapped_slot_pairs[ng_swapped_slot_pair_count][0] = slot_a;
		ng_swapped_slot_pairs[ng_swapped_slot_pair_count][1] = slot_b;
		ng_swapped_slot_pair_count++;
	}
}

int32_t NGGetSwappedSlotPairCount() {
	return ng_swapped_slot_pair_count;
}

void NGGetSwappedSlotPair(int32_t index, uint16_t *slot_a, uint16_t *slot_b) {
	if (index >= 0 && index < ng_swapped_slot_pair_count) {
		*slot_a = ng_swapped_slot_pairs[index][0];
		*slot_b = ng_swapped_slot_pairs[index][1];
	} else {
		*slot_a = 0;
		*slot_b = 0;
	}
}

void NGResetSwappedSlotPairs() {
	ng_swapped_slot_pair_count = 0;
}

// The savegame reader re-applies through this too - re-swapping both restores
// the meshes and puts the pair back into the set.
void NGSwapSlotMeshes(int32_t slot_a, int32_t slot_b, int32_t flip) {
	if (slot_a < 0 || slot_a >= NUMBER_OBJECTS || slot_b < 0 || slot_b >= NUMBER_OBJECTS ||
	        !objects[slot_a].loaded || !objects[slot_b].loaded) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect %d: slot %d (loaded=%d) / slot %d (loaded=%d) - nothing swapped",
		      flip, slot_a, slot_a >= 0 && slot_a < NUMBER_OBJECTS && objects[slot_a].loaded,
		      slot_b, slot_b >= 0 && slot_b < NUMBER_OBJECTS && objects[slot_b].loaded);
		return;
	}

	int32_t count = (int32_t)objects[slot_a].nmeshes;
	if ((int32_t)objects[slot_b].nmeshes < count) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect %d: slot %d has %d meshes, slot %d only %d - swapping the shorter count "
		      "(the DLL would walk past the end into neighbouring slots)",
		      flip, slot_a, count, slot_b, (int32_t)objects[slot_b].nmeshes);
		count = (int32_t)objects[slot_b].nmeshes;
	}

	// She keeps what she wears when LARA_SKIN's meshes move - and when LARA's own do
	// (action 37 on her item), her table is what she has from then on.
	for (const int32_t slot : { slot_a, slot_b }) {
		if (slot == T4PlusGetLaraSkinSlotID() || slot == T4PlusGetLaraSlotID())
			NGLaraWearsHerOwnTable();
	}
	NGExchangeSlotMeshes(slot_a, slot_b);

	NGNoteSlotMeshesSwapped((uint16_t)slot_a, (uint16_t)slot_b);
	NGNoteSlotMeshesExchanged(slot_a, slot_b);

	if (T4P_GETENV("T4P_DEBUG_SWAP_MESH")) {
		fprintf(stderr, "SWAPMESH: gc=%u flipeffect %d swapped slot %d <-> slot %d (%d mesh pairs)\n",
		        (uint32_t)GlobalCounter, flip, slot_a, slot_b, count);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Flipeffects 413, 414, 416 (TRNG 1.3.1.0 only, log 1247): the meshes of one slot COPIED
// into another, both entries of each, as many as both slots have. The worker is 340 /
// 341's (0x1003c81d) with 0x4000: it leaves its first slot alone, so the first slot is the
// one copied FROM.
//   413 (0x100af03e) "COPY TO <&>Extra Lara Slots the meshes taken FROM (E)Slot":
//       from SWAP_MESH_SLOT[(E)] to slot <&>, a slot number as 340's
//   414 (0x100af0ac) "COPY TO <&>Slot the meshes taken FROM (E)Slot": both SLOT_MESH_MOVEABLES
//   416 (0x100af1b5) "Copy mesh from <&>Slot to HORIZON slot": from SWAP_MESH_SLOT[<&>]
// (415, 0x100af136, is 105 under another number.) A slot the level does not load has no
// meshes, so nothing is copied - the original's own outcome. The joints of a copy put into
// LARA_SKIN_JOINTS (9) or HAIR (30) are drawn as rigid meshes, not stitched to her body:
// only the outfit triggers hand the stitching over, and an object that is not Lara-shaped
// wants none.
// ---------------------------------------------------------------------------
void NGCopySlotMeshes(int32_t from_slot, int32_t to_slot, int32_t flip) {
	if (from_slot < 0 || from_slot >= NUMBER_OBJECTS || to_slot < 0 || to_slot >= NUMBER_OBJECTS ||
	        !objects[from_slot].loaded || !objects[to_slot].loaded) {
		NGLog(NG_LOG_TYPE_PRINT, "Flipeffect %d: slot %d or slot %d is not loaded in this level - nothing copied",
		      flip, from_slot, to_slot);
		return;
	}
	if (to_slot == T4PlusGetLaraSkinSlotID())
		NGLaraWearsHerOwnTable();   // she keeps what she wears; only the slot's own meshes change
	const int32_t count = objects[from_slot].nmeshes < objects[to_slot].nmeshes ? objects[from_slot].nmeshes : objects[to_slot].nmeshes;
	for (int32_t i = 0; i < count * 2; i++)
		meshes[objects[to_slot].mesh_index + i] = meshes[objects[from_slot].mesh_index + i];
	NGNoteSkinBackupSlot(to_slot);

	if (T4P_GETENV("T4P_DEBUG_SWAP_MESH")) {
		fprintf(stderr, "SWAPMESH: gc=%u flipeffect %d copied slot %d's meshes into slot %d (%d)\n",
		        (uint32_t)GlobalCounter, flip, from_slot, to_slot, count);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Flipeffects 419 - 421 (TRNG 1.3.1.0 only, log 1247): ONE mesh of Lara exchanged with one
// mesh of another slot.
//   419 (0x100af30a): Lara's mesh (E) with mesh (E) of <&>
//   420 (0x100af37c): her right hand (10) with mesh (E) of <&>
//   421 (0x100af3e8): her left hand (13) with mesh (E) of <&>
// <&> is an index into a list of its own (VetExtraLaraSlots, 0x1017b698: her slots from 1
// on, then the MESHSWAPs, the newer weapons' and the custom slots). The worker 0x10081575
// exchanges the drawn entry of the two and points lara.mesh_ptrs at LARA's table; the
// same trigger again puts both back. Unlike flipeffect 100 it is LARA's own table that
// changes, so the mesh stays when she has holstered a weapon, and 106 backs it up.
//
// Corrected (the port's ruling): the worker also points a hand at the table
// that holds a drawn weapon, a flare or the torch - the weapon is invisible then, live and
// after every load. Here such a hand shows the new mesh once it is empty, as for 99 / 105.
// Guarded (the DLL tests nothing): a mesh number the slot or Lara does not have, which
// there takes a mesh of the next slot; a slot the level does not load, which there reads
// as LARA's own table - 419 then only undoes a single piece of flipeffect 100, as here;
// 420 / 421 would put another part of her body into her hand.
//
// TRNG keeps the calls in a list of their own, saved as chunk 0x804F: {flags (always 0 from
// these), slot, its mesh, Lara's mesh}. An exchange made twice leaves the list (0x10081199).
// After a load it runs through it LAST, behind 0x8019 and 0x8045 (0x100d9e5b).
// ---------------------------------------------------------------------------
static const int16_t ng_extra_lara_slots_list[] = {
	  1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  15,  16,
	 17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  33, 417,
	418, 419, 420, 421, 466, 468, 469, 493, 501, 503, 505, 507, 508, 509, 510, 511,
	512, 513, 514, 515, 516, 517, 518, 519,
};

struct NGSingleMeshSwapRecord {
	uint16_t flags;
	int16_t slot, mesh, lara_mesh;
};
#define MAX_NG_SINGLE_MESH_SWAPS 100   // TRNG's MAX_SWAP_MESH
static NGSingleMeshSwapRecord ng_single_mesh_swaps[MAX_NG_SINGLE_MESH_SWAPS];
static int32_t ng_single_mesh_swap_count = 0;
static std::vector<NGSingleMeshSwapRecord> ng_single_mesh_swaps_to_run;   // of a save the original wrote

void NGResetSingleMeshSwaps() {
	ng_single_mesh_swap_count = 0;
	ng_single_mesh_swaps_to_run.clear();
}

static void NGNoteSingleMeshSwap(const NGSingleMeshSwapRecord& record) {
	for (int32_t i = 0; i < ng_single_mesh_swap_count; i++) {
		const NGSingleMeshSwapRecord& r = ng_single_mesh_swaps[i];
		if (r.slot != record.slot || r.mesh != record.mesh || r.lara_mesh != record.lara_mesh)
			continue;
		for (ng_single_mesh_swap_count--; i < ng_single_mesh_swap_count; i++)
			ng_single_mesh_swaps[i] = ng_single_mesh_swaps[i + 1];
		return;
	}
	if (ng_single_mesh_swap_count >= MAX_NG_SINGLE_MESH_SWAPS) {
		NGLog(NG_LOG_TYPE_ERROR, "more than %d single mesh exchanges in one level - one is not saved for the Windows original",
		      MAX_NG_SINGLE_MESH_SWAPS);
		return;
	}
	ng_single_mesh_swaps[ng_single_mesh_swap_count++] = record;
}

int32_t NGGetSingleMeshSwapCount() {
	return ng_single_mesh_swap_count;
}

void NGGetSingleMeshSwap(int32_t index, uint16_t out[4]) {
	out[0] = ng_single_mesh_swaps[index].flags;
	out[1] = (uint16_t)ng_single_mesh_swaps[index].slot;
	out[2] = (uint16_t)ng_single_mesh_swaps[index].mesh;
	out[3] = (uint16_t)ng_single_mesh_swaps[index].lara_mesh;
}

// One record of chunk 0x804F. `run`: the original wrote the save - the exchange is made
// once every other chunk is in (NGObjectMeshSwapsAfterLoad). One of ours has it in 0x846E.
void NGRestoreSingleMeshSwap(const uint16_t words[4], bool run) {
	const NGSingleMeshSwapRecord record = { words[0], (int16_t)words[1], (int16_t)words[2], (int16_t)words[3] };
	if (run)
		ng_single_mesh_swaps_to_run.push_back(record);
	else
		NGNoteSingleMeshSwap(record);
}

static void NGExchangeLaraSingleMesh(int32_t slot, int32_t mesh, int32_t lara_mesh, int32_t flip) {
	if (lara_mesh < 0 || lara_mesh >= LARA_MESH_PTR_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: Lara has no mesh %d - nothing exchanged", flip, lara_mesh);
		return;
	}
	if (slot < 0 || slot >= NUMBER_OBJECTS)
		return;
	if (!objects[slot].loaded) {
		if (mesh == lara_mesh)
			NGPointLaraMeshAtOwnTable(lara_mesh);
		NGLog(NG_LOG_TYPE_PRINT, "Flipeffect %d: slot %d is not loaded in this level - her mesh %d is her own outfit's",
		      flip, slot, lara_mesh);
		return;
	}
	if (mesh < 0 || mesh >= (int32_t)objects[slot].nmeshes) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: slot %d has %d meshes, mesh %d asked for - nothing exchanged "
		      "(TRNG does not check, and takes a mesh of the object stored after it)",
		      flip, slot, (int32_t)objects[slot].nmeshes, mesh);
		return;
	}

	const int32_t lara_slot = T4PlusGetLaraSlotID();
	if (slot == T4PlusGetLaraSkinSlotID())
		NGLaraWearsHerOwnTable();
	int16_t** own = &meshes[objects[lara_slot].mesh_index + lara_mesh * 2];
	int16_t** other = &meshes[objects[slot].mesh_index + mesh * 2];
	int16_t* const before = *own;
	*own = *other;
	*other = before;
	NGLaraWearsHerOwnTable();
	NGPointLaraMeshAtOwnTable(lara_mesh);
	NGNoteSkinBackupSlot(lara_slot);
	NGNoteSkinBackupSlot(slot);
	NGNoteSingleMeshSwap({ 0, (int16_t)slot, (int16_t)mesh, (int16_t)lara_mesh });

	if (T4P_GETENV("T4P_DEBUG_SWAP_MESH")) {
		fprintf(stderr, "SWAPMESH: gc=%u flipeffect %d exchanged Lara's mesh %d with slot %d's %d%s\n", (uint32_t)GlobalCounter,
		        flip, lara_mesh, slot, mesh, NGLaraHandHoldsSomething(lara_mesh) ? " (the hand holds something and keeps it)" : "");
		fflush(stderr);
	}
}

static void NGSwapLaraSingleMesh(uint8_t list_index, int32_t mesh, int32_t lara_mesh, int32_t flip) {
	const int32_t list_size = (int32_t)(sizeof(ng_extra_lara_slots_list) / sizeof(ng_extra_lara_slots_list[0]));
	if (list_index >= list_size) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: <&> %u is past the end of the list of Lara's extra slots (%d entries)",
		      flip, (uint32_t)list_index, list_size);
		return;
	}
	NGExchangeLaraSingleMesh(ng_extra_lara_slots_list[list_index], mesh, lara_mesh, flip);
}

// T4P_DEBUG_MESH_TABLE=1: behind every mesh trigger and a load, every entry of meshes[]
// that is not the level file's own, and what Lara shows - by the level's mesh entries, so
// that a run can be compared with TRNG's own code (tools/dll_twin/meshcopies_dll.py).
void NGDebugPrintMeshTable(const char* when) {
	if (!T4P_GETENV("T4P_DEBUG_MESH_TABLE"))
		return;
	static int32_t layout_of_level = -1;
	if (layout_of_level != gfCurrentLevel) {
		layout_of_level = gfCurrentLevel;
		fprintf(stderr, "MESHLAYOUT: %d entries, skin %d:", (int32_t)num_level_meshes, (int32_t)T4PlusGetLaraSkinSlotID());
		for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
			if (objects[s].loaded && objects[s].nmeshes)
				fprintf(stderr, " %d:%d:%d", s, (int32_t)objects[s].mesh_index, (int32_t)objects[s].nmeshes);
		}
		fprintf(stderr, "\nMESHFIRST:");   // an entry that repeats an earlier one, as the second of a pair does
		for (int32_t i = 0; i < num_level_meshes; i++)
			fprintf(stderr, " %d", NGMeshEntryOfPointer((const int16_t*)mesh_vtxbuf[i]));
		fprintf(stderr, "\nMESHHEADERS:");   // x, y, z, vertices, as the level load left them
		for (int32_t i = 0; i < num_level_meshes; i++)
			fprintf(stderr, " %d,%d,%d,%d", mesh_vtxbuf[i]->x, mesh_vtxbuf[i]->y, mesh_vtxbuf[i]->z, mesh_vtxbuf[i]->nVerts);
		fprintf(stderr, "\n");
	}
	fprintf(stderr, "MESHTABLE: gc=%u %s: gun=%d/%d lara", (uint32_t)GlobalCounter, when, (int32_t)lara.gun_status,
	        (int32_t)lara.request_gun_type);
	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
		fprintf(stderr, " %d", NGMeshEntryOfPointer(lara.mesh_ptrs[i]));
	fprintf(stderr, " table");
	for (int32_t i = 0; i < num_level_meshes; i++) {
		if (meshes[i] != (int16_t*)mesh_vtxbuf[i])
			fprintf(stderr, " %d:%d", i, NGMeshEntryOfPointer(meshes[i]));
	}
	fprintf(stderr, " headers");
	for (const NGGivenMeshHeader& given : ng_given_mesh_headers)
		fprintf(stderr, " %d:%d,%d,%d,%d", given.entry, given.x, given.y, given.z, given.vertices);
	fprintf(stderr, "\n");
	fflush(stderr);
}

// ---------------------------------------------------------------------------
// Action 92 (log 931; newer than the 1.2.2.7 manual, so it has no name there):
// exchange ONE mesh of a moveable's SLOT with that mesh's ALTERNATE - the odd
// entry of the meshes[] pair, the one an item's meshswap bits draw (Von Croy's
// hand with the knife, a baddy's with the sword; the same mesh again for a slot
// the engine gives no alternate). Every item of the slot changes. TRNG's
// worker 0x1003e1eb(slot, mesh, record), reached from the action's handler
// 0x10040faa with the item's object number, (E) and 1:
//
//   i = objects[slot].mesh_index + 2 * mesh;  swap(meshes[i], meshes[i + 1]);
//   record: the pair (slot, mesh) is TOGGLED in a list (count 0x103df04b,
//           4-byte records {u16 slot, u16 mesh} from 0x103df04f) - appended
//           when absent, replaced by the last record when present.
//
// The list is what TRNG saves (chunk 0x8045, in a savegame and in a level's hub
// block), empties at a level start (0x1006cc12) and replays after a load
// (0x100d0eda, called from the after-load routine 0x100d10c6: each pair
// exchanged again WITHOUT recording) - meshes[] is built anew from the level
// file on every load.
//
// Corrected (an error of the original): 0x100d0eda ends with "count = 0", so
// the replayed exchanges are in the picture but no longer in the list, and the
// NEXT save has no chunk - save, load, save, load and the mesh is the level's
// again. Here the list stays.
// Guarded (the DLL tests nothing): a slot that is not loaded, and a mesh number
// beyond the slot's meshes, which in the DLL exchanges a pair of the NEXT slot.
// A slot that another effect has written or exchanged as well is put back by its
// end state behind the replay (log 1234, the block at flipeffect 106). No installed
// level has both.
// ---------------------------------------------------------------------------

#define MAX_NG_OBJECT_MESH_SWAPS 256
static uint16_t ng_object_mesh_swaps[MAX_NG_OBJECT_MESH_SWAPS][2];   // slot, mesh
static int32_t ng_object_mesh_swap_count = 0;

static bool NGSlotHasObjectMeshSwap(int32_t slot) {
	for (int32_t i = 0; i < ng_object_mesh_swap_count; i++) {
		if (ng_object_mesh_swaps[i][0] == (uint16_t)slot)
			return true;
	}
	return false;
}

static bool NGExchangeObjectMesh(int32_t slot, int32_t mesh, const char *who) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: slot %d is not in this level - no mesh exchanged", who, slot);
		return false;
	}
	if (mesh < 0 || mesh >= (int32_t)objects[slot].nmeshes) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: slot %d has %d meshes, mesh %d asked for - nothing exchanged",
		      who, slot, (int32_t)objects[slot].nmeshes, mesh);
		return false;
	}
	int16_t **pair = &meshes[objects[slot].mesh_index + mesh * 2];
	int16_t *own = pair[0];
	pair[0] = pair[1];
	pair[1] = own;
	if (T4P_GETENV("T4P_DEBUG_SWAP_MESH")) {
		fprintf(stderr, "SWAPMESH: gc=%u %s: slot %d mesh %d now shows level mesh %d, its alternate %d\n",
		        (uint32_t)GlobalCounter, who, slot, mesh,
		        NGMeshEntryOfPointer(pair[0]), NGMeshEntryOfPointer(pair[1]));
		fflush(stderr);
	}
	return true;
}

void NGSwapObjectMeshWithAlternate(int32_t slot, int32_t mesh) {
	if (!NGExchangeObjectMesh(slot, mesh, "action 92"))
		return;
	for (int32_t i = 0; i < ng_object_mesh_swap_count; i++) {
		if (ng_object_mesh_swaps[i][0] != (uint16_t)slot || ng_object_mesh_swaps[i][1] != (uint16_t)mesh)
			continue;
		ng_object_mesh_swaps[i][0] = ng_object_mesh_swaps[--ng_object_mesh_swap_count][0];
		ng_object_mesh_swaps[i][1] = ng_object_mesh_swaps[ng_object_mesh_swap_count][1];
		return;
	}
	if (ng_object_mesh_swap_count < MAX_NG_OBJECT_MESH_SWAPS) {
		ng_object_mesh_swaps[ng_object_mesh_swap_count][0] = (uint16_t)slot;
		ng_object_mesh_swaps[ng_object_mesh_swap_count][1] = (uint16_t)mesh;
		ng_object_mesh_swap_count++;
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "action 92: more than %d exchanged meshes - slot %d mesh %d will not be in a savegame",
		      MAX_NG_OBJECT_MESH_SWAPS, slot, mesh);
	}
}

int32_t NGGetObjectMeshSwapCount() {
	return ng_object_mesh_swap_count;
}

void NGGetObjectMeshSwap(int32_t index, uint16_t *slot, uint16_t *mesh) {
	const bool valid = index >= 0 && index < ng_object_mesh_swap_count;
	*slot = valid ? ng_object_mesh_swaps[index][0] : 0;
	*mesh = valid ? ng_object_mesh_swaps[index][1] : 0;
}

void NGResetObjectMeshSwaps() {
	ng_object_mesh_swap_count = 0;
}

// The savegame reader's half (chunk 0x8045): the pair goes into the list; the
// exchange itself waits for NGObjectMeshSwapsAfterLoad, as in TRNG.
void NGRestoreObjectMeshSwap(uint16_t slot, uint16_t mesh) {
	if (ng_object_mesh_swap_count >= MAX_NG_OBJECT_MESH_SWAPS)
		return;
	ng_object_mesh_swaps[ng_object_mesh_swap_count][0] = slot;
	ng_object_mesh_swaps[ng_object_mesh_swap_count][1] = mesh;
	ng_object_mesh_swap_count++;
}

// After every chunk is read (TRNG 0x100d0eda), in both restore paths. A pair
// the level cannot take (another level's file, a damaged save) leaves the list.
void NGObjectMeshSwapsAfterLoad() {
	int32_t kept = 0;
	for (int32_t i = 0; i < ng_object_mesh_swap_count; i++) {
		const uint16_t slot = ng_object_mesh_swaps[i][0], mesh = ng_object_mesh_swaps[i][1];
		if (!NGExchangeObjectMesh(slot, mesh, "savegame chunk 0x8045"))
			continue;
		ng_object_mesh_swaps[kept][0] = slot;
		ng_object_mesh_swaps[kept][1] = mesh;
		kept++;
	}
	ng_object_mesh_swap_count = kept;
	const std::vector<NGSingleMeshSwapRecord> singles = ng_single_mesh_swaps_to_run;
	ng_single_mesh_swaps_to_run.clear();
	for (const NGSingleMeshSwapRecord& r : singles)   // TRNG's last list (log 1247); notes itself again
		NGExchangeLaraSingleMesh(r.slot, r.mesh, r.lara_mesh, r.lara_mesh == LM_RHAND ? 420 : r.lara_mesh == LM_LHAND ? 421 : 419);
	NGSkinBackupAfterObjectMeshSwaps();
	NGDebugPrintMeshTable("after a load");
}

// Flipeffect 341's parameter resolution; -1 when outside the list.
int32_t NGResolveSlotMeshMoveable(int32_t list_index, int32_t flip) {
	if (list_index < 0 || list_index >= NG_SLOT_MESH_MOVEABLES_LIST_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: %d is past the end of the SLOT_MESH_MOVEABLES list (%d entries)",
		      flip, list_index, NG_SLOT_MESH_MOVEABLES_LIST_COUNT);
		return -1;
	}
	return ng_slot_mesh_moveables_list[list_index];
}

// ---------------------------------------------------------------------------
// Flipeffect 179: stop the movements of every static in one room. The movement
// itself is NG action/flipeffect 166's, held per static in the same
// NG_MOVEMENT_INFO shape items use, so "stop" is clearing both axes' remaining
// AND repeat units - leaving the repeat set would restart the static on its next
// step, which is exactly what the endlessly-looping kitchen lift did for items.
// ---------------------------------------------------------------------------
void NGStopStaticMovementsInRoom(int32_t room_number) {
	if (room_number < 0 || room_number >= number_rooms) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 179: room %d is out of range", room_number);
		return;
	}

	int32_t stopped = 0;
	for (int32_t static_id = 0; static_id < NG_STATIC_ID_TABLE_SIZE; static_id++) {
		NGStaticTableEntry *entry = &ng_static_id_table[static_id];
		// The index is an int16 straight out of level chunk 0x8021.
		if (entry->remapped_room_index < 0 || entry->remapped_room_index >= NG_ROOM_REMAP_TABLE_SIZE) {
			continue;
		}
		int32_t entry_room = ng_room_remap_table[entry->remapped_room_index].room_index;
		if (entry_room != room_number) {
			continue;
		}

		// An id the level does not use still maps to room 0 through a zeroed
		// entry, so require a real movement before touching it - otherwise
		// "stop room 0" would walk the whole 8192-entry table clearing nothing
		// and counting thousands of phantom statics.
		if (!NGStaticHasHorizontalMoveInFlight(static_id) &&
		    !NGGetStaticVerticalMovementRemainingUnits(static_id) &&
		    !NGGetStaticHorizontalMovementRepeatUnits(static_id) &&
		    !NGGetStaticVerticalMovementRepeatUnits(static_id)) {
			continue;
		}

		NGStopStaticMovement(static_id);
		stopped++;
	}

	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 179 stopped %d moving static(s) in room %d\n",
		        (uint32_t)GlobalCounter, stopped, room_number);
		fflush(stderr);
	}
}

// Flipeffects 174-178, the STOP halves of 166/167/172/173 (log 629). In TRNG
// each walks the progressive-action record list (32-byte records at
// 0x10376ea7, count at 0x10376ea5) and zeroes the type word of every record
// of one TYPE whose target matches: 174 = type 0x1f (static rotation) for the
// static, 175 = type 0x1f for the room, 176 = the moveable-rotation type for
// the room, 177 = type 0x1d (static move) for the static, 178 = type 0x1e
// (moveable PARAM move) for the room (0x100a136b..0x100a16cc). Our rotations
// are per-record slots and our moves per-lane state, so "zero the record"
// is "deactivate the slot" / "clear the lane".

// The room a static rotation record's static lives in, or -1.
static int32_t NGStaticRotationRoom(uint16_t record_id) {
	if (record_id >= MAX_NG_ROTATE_ITEMS)
		return -1;
	const NG_ROTATE_ITEM *rec = &current_rotate_items[record_id];
	if (rec->index_item >= NG_STATIC_ID_TABLE_SIZE)
		return -1;
	int32_t room_number = -1;
	if (!NGResolveStaticMesh(rec->index_item, &room_number))
		return -1;
	return room_number;
}

void NGStopStaticRotationsForStatic(uint16_t static_id) {
	int32_t stopped = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		NGStaticRotation &rot = ng_static_rotations[i];
		if (rot.active && rot.record_id < MAX_NG_ROTATE_ITEMS &&
		    current_rotate_items[rot.record_id].index_item == static_id) {
			rot = NGStaticRotation();
			stopped++;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 174 stopped %d rotation(s) of static %u\n",
		        (uint32_t)GlobalCounter, stopped, static_id);
		fflush(stderr);
	}
}

void NGStopStaticRotationsInRoom(int32_t room_number) {
	int32_t stopped = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		NGStaticRotation &rot = ng_static_rotations[i];
		if (rot.active && NGStaticRotationRoom(rot.record_id) == room_number) {
			rot = NGStaticRotation();
			stopped++;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 175 stopped %d static rotation(s) in room %d\n",
		        (uint32_t)GlobalCounter, stopped, room_number);
		fflush(stderr);
	}
}

void NGStopItemRotationsInRoom(int32_t room_number) {
	int32_t stopped = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		NGItemRotation &rot = ng_item_rotations[i];
		if (!rot.active || rot.record_id >= MAX_NG_ROTATE_ITEMS)
			continue;
		ITEM_INFO *item = NGResolveRotationItem(&current_rotate_items[rot.record_id], rot.record_id);
		if (item && item->room_number == room_number) {
			rot = NGItemRotation();
			stopped++;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 176 stopped %d moveable rotation(s) in room %d\n",
		        (uint32_t)GlobalCounter, stopped, room_number);
		fflush(stderr);
	}
}

void NGStopStaticMotion(uint16_t static_id) {
	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 177: static id %u out of range", static_id);
		return;
	}
	const bool was_moving = NGStaticHasHorizontalMoveInFlight(static_id) ||
	                        NGGetStaticVerticalMovementRemainingUnits(static_id) != 0;
	NGStopStaticMovement(static_id);
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 177 stop static %u (was %s)\n",
		        (uint32_t)GlobalCounter, static_id, was_moving ? "moving" : "still");
		fflush(stderr);
	}
}

void NGStopItemMotionsInRoom(int32_t room_number) {
	if (room_number < 0 || room_number >= number_rooms) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 178: room %d is out of range", room_number);
		return;
	}
	const int32_t stopped = NGStopItemParamMovesInRoom(room_number);
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 178 stopped %d moveable(s) in room %d\n",
		        (uint32_t)GlobalCounter, stopped, room_number);
		fflush(stderr);
	}
}

// NG action 47, "Disable. Disable all continuous actions on <#>Moveable", and
// flipeffect 147, which performs it on every member of an ItemGroup (0x100a049a:
// one call of the action executor per member, action 0x2f, extra 0x1000). The
// action (0x1003f904) walks TRNG's progressive-action record list and zeroes
// the type of EVERY record whose target is the item, whatever its type, then
// runs the per-type cancel hook (0x10052c76: a plugin CB_11 notification and,
// for a few types, a "stop this sound/effect" call). Our records are spread
// over per-feature state, so this is the union of the item-keyed ones:
//   - the three movement lanes (click moves AND param moves - 178 spares the
//     click moves because it filters by TYPE; 47 does not filter),
//   - progressive_actions[] entries on the item (rotations 43/44-style, the
//     circular turning of action 80, ...),
//   - the record-driven item rotations (flip 172's moveable records),
//   - the action-52 countdown display when it tracks this item.
// A freeze (action 58) is NOT a record on the original (its handler never
// touches the table) and is left alone. Sounds a cancelled record was playing
// are not modelled per record here, so nothing is stopped for them.
//
// The test really is "the word at +2 equals the item's index" and nothing
// else (0x1003f92b: `movsx ecx, word [record + 2] / cmp ecx, item`), for every
// record up to the table's count, whatever its type. So a record that keeps
// something OTHER than an item there - a lightning's parameter id, a sound's
// number - is cancelled when that number happens to equal the item's index,
// on the original as here (review round 2, entry 14, asked whether the loop
// below is too broad: it is the original's breadth). The static movers are
// kept outside progressive_actions[], so their share of that accident is
// NGStopStaticMovesWithRoomIndex.
int32_t NGDisableContinuousActionsOnItem(int32_t item_index) {
	if (item_index < 0 || item_index >= level_items)
		return 0;
	int32_t cancelled = 0;

	cancelled += NGStopAllItemMoves(item_index);
	cancelled += NGStopStaticMovesWithRoomIndex(item_index);

	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction &pa = progressive_actions[i];
		if (pa.type != AZ_NONE && pa.item_index == item_index) {
			pa.type = AZ_NONE;
			cancelled++;
		}
	}

	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		NGItemRotation &rot = ng_item_rotations[i];
		if (!rot.active || rot.record_id >= MAX_NG_ROTATE_ITEMS)
			continue;
		ITEM_INFO *item = NGResolveRotationItem(&current_rotate_items[rot.record_id], rot.record_id);
		if (item == &items[item_index]) {
			rot = NGItemRotation();
			cancelled++;
		}
	}

	if (NGCancelCountdownDisplayForItem(item_index))
		cancelled++;

	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u action 47 cancelled %d continuous action(s) on item %d\n",
		        (uint32_t)GlobalCounter, cancelled, item_index);
		fflush(stderr);
	}
	return cancelled;
}

// ---------------------------------------------------------------------------
// Flipeffect 359 "Weather. Perform a lightning with data in <&>Parameters for
// (E) tick frames" and 362 "stop the endless lightning" (log 637). TRNG runs
// the bolt as a progressive-action record of type 0x3d (AZ_LIGHTNING):
//   +2 PARAM_LIGHTNING id   +4 frames left (0 -> 0xffff, endless)
//   +6 "done" byte          +7 "first frame" byte
//   +8/+0xc/+0x10 target    +0x14/+0x18/+0x1c source     (world units)
// Kept in that layout inside NGProgressiveAction (item_index / duration /
// argument1_u16 / argument2_i32[0..5]) so chunk 0x8007 carries it verbatim.
//
// Setup (0x100a683e): the target is the OTYPE_ reference's position, or, for
// IGNORE, a random far point (0x1009c779: 8-27 sectors from Lara, within +/-45
// degrees of her facing, clamped to the level's room bounds, one click above
// the floor of the room found there); the source is the reference's position
// or, for IGNORE, a point 10 sectors above the target scattered +/-0x100
// (+/-0x1000 with LGTN_INCLINED_RANDOM). A reference that resolves to nothing
// kills the record. A target that is Lara sets the "done" byte: the bolt's end
// neither explodes nor kills her. Then, once, what the flags do to HER
// (0x100a6b56, NGLightningStartEffects). Tick (0x1004c97c): see NGTickLightning.
// ---------------------------------------------------------------------------

// The top-centre of a moveable's bounding box, turned as it stands (0x10001f37).
static void NGItemTopCentre(ITEM_INFO *item, PHD_VECTOR *out) {
	int16_t *bounds = GetBoundsAccurate(item);
	int32_t s = phd_sin(item->pos.y_rot), c = phd_cos(item->pos.y_rot);
	int32_t minx = INT32_MAX, maxx = INT32_MIN, minz = INT32_MAX, maxz = INT32_MIN;
	const int32_t cx[4] = { bounds[0], bounds[1], bounds[1], bounds[0] };
	const int32_t cz[4] = { bounds[4], bounds[4], bounds[5], bounds[5] };
	for (int32_t k = 0; k < 4; k++) {
		int32_t rx = (cx[k] * c + cz[k] * s) >> W2V_SHIFT;
		int32_t rz = (cz[k] * c - cx[k] * s) >> W2V_SHIFT;
		if (rx < minx) minx = rx;
		if (rx > maxx) maxx = rx;
		if (rz < minz) minz = rz;
		if (rz > maxz) maxz = rz;
	}
	out->x = item->pos.x_pos + (minx + maxx) / 2;
	out->y = item->pos.y_pos + bounds[2];
	out->z = item->pos.z_pos + (minz + maxz) / 2;
}

// The DLL's 0x1009ca53: an OTYPE_ reference to a world position. A moveable
// gives the top-centre of its rotated bounding box (0x10001f37), a static the
// same from its collision box, an AI null-mesh its position. Returns false
// when the reference names nothing (TRNG logs and gives up).
static bool NGResolveObjectTypePosition(int16_t ref, PHD_VECTOR *out, bool *is_lara) {
	if (is_lara) *is_lara = false;
	if (ref & 0x4000) {                                    // OTYPE_AI_DATA: null-mesh OCB
		int32_t ocb = ref & 0x3fff;
		for (int32_t i = 0; i < nAIObjects; i++) {
			if (AIObjects[i].trigger_flags == ocb) {
				out->x = AIObjects[i].x;
				out->y = AIObjects[i].y;
				out->z = AIObjects[i].z;
				return true;
			}
		}
		NGLog(NG_LOG_TYPE_ERROR, "Lightning: no AI null-mesh with OCB %d", ocb);
		return false;
	}
	if (ref & 0x2000) {                                    // OTYPE_STATIC
		uint32_t static_id = (uint32_t)(ref & 0x1fff);
		int32_t room_number = -1;
		MESH_INFO *mesh = NGResolveStaticMesh(static_id, &room_number);
		if (!mesh) {
			NGLog(NG_LOG_TYPE_ERROR, "Lightning: static %u resolves to no mesh", static_id);
			return false;
		}
		const STATIC_INFO &st = static_objects[mesh->static_number];
		int32_t s = phd_sin(mesh->y_rot), c = phd_cos(mesh->y_rot);
		int32_t minx = INT32_MAX, maxx = INT32_MIN, minz = INT32_MAX, maxz = INT32_MIN;
		const int32_t cx[4] = { st.x_minc, st.x_maxc, st.x_maxc, st.x_minc };
		const int32_t cz[4] = { st.z_minc, st.z_minc, st.z_maxc, st.z_maxc };
		for (int32_t k = 0; k < 4; k++) {
			int32_t rx = (cx[k] * c + cz[k] * s) >> W2V_SHIFT;
			int32_t rz = (cz[k] * c - cx[k] * s) >> W2V_SHIFT;
			if (rx < minx) minx = rx; if (rx > maxx) maxx = rx;
			if (rz < minz) minz = rz; if (rz > maxz) maxz = rz;
		}
		out->x = mesh->x + (minx + maxx) / 2;
		out->y = mesh->y + st.y_minc;
		out->z = mesh->z + (minz + maxz) / 2;
		return true;
	}
	// OTYPE_MOVEABLE (the default): NGLE index through the level's id table.
	if (ref < 0 || ref >= NG_SCRIPT_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Lightning: moveable reference %d out of range", ref);
		return false;
	}
	int32_t item_index = ng_script_id_table[ref].script_index;
	if (item_index < 0 || item_index >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "Lightning: NGLE moveable %d is not in this level", ref);
		return false;
	}
	ITEM_INFO *item = &items[item_index];
	NGItemTopCentre(item, out);
	if (is_lara && item->object_number == 0) *is_lara = true;
	return true;
}

// The DLL's 0x1009c779, transcribed: the random "far" target of a sky bolt.
static bool NGRandomFarLightningTarget(PHD_VECTOR *out) {
	int32_t minx = 0x32000, maxx = 0, minz = 0x32000, maxz = 0;
	int32_t ymin = 0x8000, ymax = -0x8000;
	for (int32_t i = 0; i < number_rooms; i++) {
		const ROOM_INFO &r = room[i];
		if (r.x < minx) minx = r.x;
		if (r.x + (r.y_size << 10) > maxx) maxx = r.x + (r.y_size << 10);
		if (r.z < minz) minz = r.z;
		if (r.z + (r.x_size << 10) > maxz) maxz = r.z + (r.x_size << 10);
		if (r.maxceiling < ymin) ymin = r.maxceiling;
		if (r.minfloor > ymax) ymax = r.minfloor;
	}
	minx += 0x800; maxx -= 0xc00; minz += 0x800; maxz -= 0xc00; ymin += 0x80; ymax -= 0x80;

	int32_t distance = (rand() % 20 + 8) << 10;
	int16_t angle = (int16_t)(lara_item->pos.y_rot + 0x2000 - rand() % 0x4000);
	int32_t dx, dz;
	NGCircularOffset((uint16_t)angle, distance, &dx, &dz);
	int32_t x = lara_item->pos.x_pos + dx;
	int32_t z = lara_item->pos.z_pos + dz;
	if (x < minx) x = minx;
	if (x > maxx) x = maxx;
	if (z < minz) z = minz;
	if (z > maxz) z = maxz;
	int32_t y = lara_item->pos.y_pos;
	int16_t room_number = lara_item->room_number;
	FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
	if (floor) {
		if (room_number != lara_item->room_number)
			GetFloor(x, y, z, &room_number);
		if (room_number >= 0 && room_number < number_rooms)
			y = room[room_number].minfloor - 0x100;
	}
	out->x = x; out->y = y; out->z = z;
	return true;
}

// 0x100a6b56, when the bolt starts: LGTN_HEARTHQUAKE shakes the ground when the target is within six squares of Lara (eleven for
// a random one); LGTN_FIRE_LARA sets her on fire, with LGTN_KILL_TARGET she is dead at once; LGTN_LARA_SCREAM is her voice to it.
// Until log 1320 the port looked for them in the bolt's tick only, where they are not (log 637).
static void NGLightningStartEffects(const NG_LIGHTNING &p, const PHD_VECTOR &target) {
	if (p.flags & LGTN_HEARTHQUAKE) {
		const int32_t dx = target.x - lara_item->pos.x_pos, dy = target.y - lara_item->pos.y_pos, dz = target.z - lara_item->pos.z_pos;
		if (phd_sqrt(dx * dx + dy * dy + dz * dz) <= (p.target == -1 ? 11 : 6) * 1024)
			effect_routines[1](lara_item);
	}
	if (p.flags & LGTN_FIRE_LARA) {
		const bool dead = (p.flags & LGTN_KILL_TARGET) != 0;
		if (p.flags & LGTN_LARA_SCREAM)
			SoundEffect(dead ? SFX_LARA_INJURY : SFX_LARA_FALL, NULL, SFX_DEFAULT);
		kill_and_or_set_lara_on_fire(dead ? 1 : 2, 0);
	}
}

static NGProgressiveAction *NGNewLightning(uint16_t param_id, uint16_t ticks) {
	NGProgressiveAction *rec = NGCreateProgressiveAction();
	if (!rec) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 359: no free progressive-action slot");
		return NULL;
	}
	memset(rec, 0, sizeof(*rec));
	rec->type = AZ_LIGHTNING;
	rec->item_index = param_id;
	rec->duration = ticks;
	rec->argument1_u16 = 0x0100;   // done = 0, first frame = 1
	return rec;
}

// What a plugin does with SRV_CREATE_PARAM_COMMAND and flipeffect 359 (Plugin_SW_Robot, log 1320): a bolt between two moveables whose
// PARAM_LIGHTNING record is made for it and gone with it. The records lie behind the script's; NGWrite0x8007 leaves such a bolt out of
// a savegame, no script defines what it names.
void NGStartLightningBetween(const NG_LIGHTNING &bolt, ITEM_INFO *source, ITEM_INFO *target, uint8_t ticks) {
	bool used[NG_LIGHTNING_SLOTS - MAX_NG_LIGHTNINGS] = {};
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_LIGHTNING && progressive_actions[i].item_index >= MAX_NG_LIGHTNINGS && progressive_actions[i].item_index < NG_LIGHTNING_SLOTS)
			used[progressive_actions[i].item_index - MAX_NG_LIGHTNINGS] = true;
	}
	int32_t slot = 0;
	while (slot < NG_LIGHTNING_SLOTS - MAX_NG_LIGHTNINGS && used[slot])
		slot++;
	PHD_VECTOR to, from;
	NGItemTopCentre(target, &to);
	NGItemTopCentre(source, &from);
	NGProgressiveAction *rec = slot < NG_LIGHTNING_SLOTS - MAX_NG_LIGHTNINGS ? NGNewLightning((uint16_t)(MAX_NG_LIGHTNINGS + slot), ticks) : NULL;
	if (rec) {
		current_lightnings[MAX_NG_LIGHTNINGS + slot] = bolt;
		current_lightnings[MAX_NG_LIGHTNINGS + slot].source = current_lightnings[MAX_NG_LIGHTNINGS + slot].target = 0;   // moveables, whichever
		current_lightning_defined[MAX_NG_LIGHTNINGS + slot] = true;
		if (target->object_number == LARA)
			rec->argument1_u16 |= 1;
		rec->argument2_i32[0] = to.x; rec->argument2_i32[1] = to.y; rec->argument2_i32[2] = to.z;
		rec->argument2_i32[3] = from.x; rec->argument2_i32[4] = from.y; rec->argument2_i32[5] = from.z;
	}
	NGLightningStartEffects(bolt, to);
	if (T4P_GETENV("T4P_DEBUG_LIGHTNING")) {
		fprintf(stderr, "LIGHTNING: gc=%u a plugin's bolt %d for %u ticks: source (%d,%d,%d) -> target (%d,%d,%d), flags %#x\n",
		        (uint32_t)GlobalCounter, rec ? slot : -1, (uint32_t)ticks, from.x, from.y, from.z, to.x, to.y, to.z, bolt.flags);
		fflush(stderr);
	}
}

void NGStartLightning(uint8_t param_id, uint8_t ticks) {
	if (param_id >= MAX_NG_LIGHTNINGS || !current_lightning_defined[param_id]) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 359: PARAM_LIGHTNING %u is not defined in this level", (uint32_t)param_id);
		return;
	}
	NGProgressiveAction *rec = NGNewLightning(param_id, ticks ? ticks : 0xffff);
	if (!rec)
		return;
	const NG_LIGHTNING &p = current_lightnings[param_id];

	PHD_VECTOR target, source;
	bool to_lara = false;
	if (p.target == -1) {
		NGRandomFarLightningTarget(&target);
	} else if (!NGResolveObjectTypePosition(p.target, &target, &to_lara)) {
		rec->type = AZ_NONE;
		return;
	}
	if (to_lara)
		rec->argument1_u16 |= 1;
	if (p.source == -1) {
		int32_t scatter = (p.flags & 0x2000) ? 0x2000 : 0x200;   // LGTN_INCLINED_RANDOM
		source.x = target.x + scatter / 2 - rand() % scatter;
		source.y = target.y - 0x2800;
		source.z = target.z + scatter / 2 - rand() % scatter;
	} else if (!NGResolveObjectTypePosition(p.source, &source, NULL)) {
		rec->type = AZ_NONE;
		return;
	}
	rec->argument2_i32[0] = target.x; rec->argument2_i32[1] = target.y; rec->argument2_i32[2] = target.z;
	rec->argument2_i32[3] = source.x; rec->argument2_i32[4] = source.y; rec->argument2_i32[5] = source.z;
	NGLightningStartEffects(p, target);

	if (T4P_GETENV("T4P_DEBUG_LIGHTNING")) {
		fprintf(stderr, "LIGHTNING: gc=%u flipeffect 359 param %u for %u ticks: source (%d,%d,%d) -> target (%d,%d,%d), flags %#x\n",
		        (uint32_t)GlobalCounter, (uint32_t)param_id, (uint32_t)ticks, source.x, source.y, source.z, target.x, target.y, target.z, p.flags);
		fflush(stderr);
	}
}

// 0x100a6ca2: an endless bolt is ended by giving it ONE frame to live, so the
// tick runs its end-of-life effects (final flash, explode/kill the target).
void NGStopEndlessLightning(uint8_t param_id) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction &pa = progressive_actions[i];
		if (pa.type == AZ_LIGHTNING && pa.item_index == param_id)
			pa.duration = 1;
	}
}

static void NGLightningScreenFlash(uint32_t color) {
	if (FlashFader != 0)
		return;
	FlashFadeR = (int16_t)((color >> 16) & 0xff);
	FlashFadeG = (int16_t)((color >> 8) & 0xff);
	FlashFadeB = (int16_t)(color & 0xff);
	FlashFader = 20;
}

// The tick at 0x1004c97c, in its order.
void NGTickLightning(NGProgressiveAction *rec) {
	if (rec->duration != 0xffff)
		rec->duration--;

	const uint32_t param_id = (uint32_t)rec->item_index;
	if (param_id >= NG_LIGHTNING_SLOTS || !current_lightning_defined[param_id]) {
		NGLog(NG_LOG_TYPE_ERROR, "Lightning: PARAM_LIGHTNING %u vanished", param_id);
		rec->type = AZ_NONE;
		return;
	}
	NG_LIGHTNING &p = current_lightnings[param_id];
	const bool first_frame = (rec->argument1_u16 >> 8) != 0;
	uint32_t color = p.color;

	// LGTN_RANDOM_COLOR, on the record's first frame: nudge each channel by a
	// random byte; if none overflowed past 0xb4, saturate one random channel.
	// The result is written BACK into the parameter record.
	if ((p.flags & 0x1000) && first_frame) {
		uint8_t ch[3] = { (uint8_t)color, (uint8_t)(color >> 8), (uint8_t)(color >> 16) };
		bool ok = true;
		for (int32_t i = 0; i < 3; i++) {
			ch[i] = (uint8_t)(ch[i] + (GetRandomControl() & 0xff));
			if (ch[i] > 0xb4) ok = false;
		}
		if (ok)
			ch[rand() % 3] = 0xff;
		color = (uint32_t)ch[0] | ((uint32_t)ch[1] << 8) | ((uint32_t)ch[2] << 16);
		p.color = color;
	}

	PHD_VECTOR target = { rec->argument2_i32[0], rec->argument2_i32[1], rec->argument2_i32[2] };
	PHD_VECTOR source = { rec->argument2_i32[3], rec->argument2_i32[4], rec->argument2_i32[5] };
	PHD_3DPOS sound_pos;
	sound_pos.x_pos = target.x; sound_pos.y_pos = target.y; sound_pos.z_pos = target.z;
	PHD_3DPOS *sound_at = (p.flags & 0x80) ? NULL : &sound_pos;   // LGTN_GLOBAL_SOUND
	// SoundEffect indexes (and can write) sample_lut[] with the record's id.
	const bool sound_ok = p.sound != -1 && sample_lut && (int32_t)p.sound >= 0 && (int32_t)p.sound < sample_lut_size;

	// IntervalTime gate: fire only on frames where the exe's 0..255 oscillator
	// has no bit of (interval - 1) set.
	if ((wibble & (p.interval - 1)) == 0) {
		if (p.flags & 0x2) {                                        // LGTN_FLASH_SCREEN
			if (rec->duration == 0xffff || p.interval > 0)
				NGLightningScreenFlash(color);
		}
		int8_t variation = (int8_t)(p.intensity + (GetRandomControl() & 0x1f));
		TriggerLightning(&source, &target, variation, (int32_t)(color | ((uint32_t)p.particle_durate << 24)),
		                 (uint8_t)p.alfa, (uint8_t)p.size, (uint8_t)p.beta);
		if (p.flags & 0x4)                                          // LGTN_ADD_GLOVE_LIGHT
			TriggerLightningGlow(target.x, target.y, target.z, (int32_t)(color | ((uint32_t)(uint8_t)variation << 25)));
		if ((p.flags & 0x1) && sound_ok)                            // LGTN_PLAY_SOUND
			SoundEffect(p.sound, sound_at, 0);
	}
	// The DLL asks for the sound a second time on every frame, gated or not
	// (0x1004ccf7); SoundEffect de-duplicates a sample already playing.
	if ((p.flags & 0x1) && sound_ok)
		SoundEffect(p.sound, sound_at, 0);

	if (rec->duration == 0) {
		if ((p.flags & 0x2) && p.interval == 0)
			NGLightningScreenFlash(color);
		const bool done = (rec->argument1_u16 & 0xff) != 0;
		if (!done) {
			if (p.flags & 0x8) {                                    // LGTN_EXPLODE_TARGET
				if (p.flags & 0x40) {                               // ... with LGTN_KILL_TARGET
					if (p.target & 0x2000) {
						NGPerformTRNGFlipEffect(STATIC_EXPLODE, (int16_t)(p.target & 0x1fff), 0);
					} else if (p.target >= 0 && p.target < NG_SCRIPT_ID_TABLE_SIZE) {
						int32_t item_index = ng_script_id_table[p.target].script_index;
						if (item_index >= 0)
							NGPerformTRNGAction((uint16_t)((1 << 8) | ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT), (uint16_t)item_index, 0);
					}
				} else {
					int32_t ddx = target.x - lara_item->pos.x_pos, ddy = target.y - lara_item->pos.y_pos, ddz = target.z - lara_item->pos.z_pos;
					int32_t dist = phd_sqrt(ddx * ddx + ddy * ddy + ddz * ddz);
					if (dist < 0x2800) {
						int16_t room_number = lara_item->room_number;
						GetFloor(target.x, target.y, target.z, &room_number);
						if (room_number >= 0 && room_number < number_rooms) {
							TriggerExplosionSparks(target.x, target.y, target.z, 3, -2, 0, room_number);
							for (int32_t i = 0; i < 3; i++)
								TriggerExplosionSparks(target.x, target.y, target.z, 3, -1, 0, room_number);
						}
					}
				}
			} else if (p.flags & 0x40) {                            // LGTN_KILL_TARGET alone
				if (!(p.target & 0x6000)) {
					int32_t item_index = (p.target >= 0 && p.target < NG_SCRIPT_ID_TABLE_SIZE) ? ng_script_id_table[p.target].script_index : -1;
					if (item_index >= 0)
						NGPerformTRNGAction((uint16_t)KILL_OBJECT, (uint16_t)item_index, 0);
				}
			}
		}
		rec->type = AZ_NONE;
	}
	rec->argument1_u16 &= 0x00ff;   // first-frame flag off
}

// ---------------------------------------------------------------------------
// Flipeffects 211 / 212 / 213: temporary "free hands" (log 999).
//
// TRNG keeps it as progressive action 42, AZ_TEMP_FREE_HANDS (creator
// 0x10055228 = SospendiHardCoded, tick 0x1004e577; read in TRBiohazard's and
// Shadow of Darkness' 1.3.0.7). The record holds +2 an animation or -1, +4 a
// frame count or 0xFFFF for none, and the four fields it clears when it is
// made and puts back when it ends: +6 gun_status, +8 gun_type,
// +0xA request_gun_type, +0xC Lara's flag byte (exe 0x80DF04, the low byte of
// the bitfield after `wet[]`: flare in the left hand, look, burn, keep_ducked,
// is-moving, can-monkey-swing, two unused bits).
//   211 <animation>: (animation, -1) - free hands WHILE Lara plays it; the tick
//       ends the record on the first frame she does not (an equal animation
//       skips the end, 0x1004e59e). Until log 999 the port ended it the other
//       way round, when she started the animation.
//   212 <&> seconds: (-1, seconds * 30); 0 seconds is (-1, -1) - no time limit,
//       until 213 (0x100a3005). Until log 999 the port did nothing for 0.
//   213: the first record's frame count becomes 1, so it ends on the next tick.
// The tick is stepped once a frame from control.cpp beside the other NG timers.
//
// Two corrections of the original, both on purpose:
//  * TRNG makes a NEW record at every call, and each saves the fields as they
//    are then - already cleared by the record before it - so when records
//    overlap, the last to end puts back the cleared state and Lara's weapons
//    never come back. Here there is one record: the first call saves the
//    fields, every call clears them again (as each TRNG call does), and the
//    state is put back when every part has ended - an animation part (211) and
//    a time part (212: the later end wins, no limit beats any count).
//  * The burn bit is neither cleared nor put back. It is the flame's own
//    bookkeeping (LaraBurn sets it, the flame clears it in water); a stale value
//    put back would leave Lara fire-proof with no flame, or unprotected under
//    one. TRNG treats it as one bit of the byte.
// The Animation= flag FAN_SET_FREE_HANDS_TEMP makes the same record in TRNG
// (SospendiHardCoded(AnimIndex, -1), as 211) and does so here since log 1001
// (trng_animation.cpp; the port's decision).
// ---------------------------------------------------------------------------
static bool ng_free_hands_armed = false;
// The animation part: free hands while Lara plays this animation (-1 = none).
static int32_t ng_free_hands_until_anim = -1;
// The time part: > 0 frames left, -1 no time limit, 0 none.
static int32_t ng_free_hands_frames = 0;
static NGFreeHandsState ng_free_hands_saved;

static uint8_t NGLaraFreeHandsFlagByte() {
	// burn (0x08) left out on purpose - see above.
	return (uint8_t)((lara.flare_control_left ? 0x01 : 0) | (lara.Unused1 ? 0x02 : 0) | (lara.look ? 0x04 : 0) |
	                 (lara.keep_ducked ? 0x10 : 0) | (lara.IsMoving ? 0x20 : 0) | (lara.CanMonkeySwing ? 0x40 : 0) |
	                 (lara.Unused2 ? 0x80 : 0));
}

static void NGSetLaraFreeHandsFlagByte(uint8_t b) {
	lara.flare_control_left = (b & 0x01) ? 1 : 0;
	lara.Unused1 = (b & 0x02) ? 1 : 0;
	lara.look = (b & 0x04) ? 1 : 0;
	lara.keep_ducked = (b & 0x10) ? 1 : 0;
	lara.IsMoving = (b & 0x20) ? 1 : 0;
	lara.CanMonkeySwing = (b & 0x40) ? 1 : 0;
	lara.Unused2 = (b & 0x80) ? 1 : 0;
}

static void NGFreeHandsTrace(const char *what) {
	if (T4P_GETENV("T4P_DEBUG_FREE_HANDS")) {
		fprintf(stderr, "FREEHANDS: gc=%u %s - anim part %d, time part %d, saved gun_status %d gun_type %d request %d flags %#04x%s; now gun_status %d gun_type %d\n",
		        (uint32_t)GlobalCounter, what, ng_free_hands_until_anim, ng_free_hands_frames,
		        ng_free_hands_saved.gun_status, ng_free_hands_saved.gun_type, ng_free_hands_saved.request_gun_type,
		        ng_free_hands_saved.flags, ng_free_hands_saved.full ? "" : " (gun_status only)",
		        lara.gun_status, lara.gun_type);
		fflush(stderr);
	}
}

// SospendiHardCoded's half that touches Lara: save on the first call, clear on every call.
static void NGFreeHandsClearFields() {
	if (!ng_free_hands_armed) {
		ng_free_hands_saved.gun_status = lara.gun_status;
		ng_free_hands_saved.gun_type = lara.gun_type;
		ng_free_hands_saved.request_gun_type = lara.request_gun_type;
		ng_free_hands_saved.flags = NGLaraFreeHandsFlagByte();
		ng_free_hands_saved.full = true;
		ng_free_hands_armed = true;
	}
	lara.gun_status = LG_NO_ARMS;
	lara.gun_type = WEAPON_NONE;
	lara.request_gun_type = WEAPON_NONE;
	NGSetLaraFreeHandsFlagByte(0);
}

void NGSetTemporaryFreeHandsUntilAnimation(int32_t animation) {
	NGFreeHandsClearFields();
	ng_free_hands_until_anim = animation;
	NGFreeHandsTrace("211 / Animation= FAN_SET_FREE_HANDS_TEMP: free hands while Lara plays the animation");
}

void NGSetTemporaryFreeHands(int32_t seconds) {
	NGFreeHandsClearFields();
	if (seconds <= 0) {
		ng_free_hands_frames = -1;
	} else if (ng_free_hands_frames != -1) {
		const int32_t frames = seconds * NG_TICKS_PER_SECOND;
		if (frames > ng_free_hands_frames)
			ng_free_hands_frames = frames;
	}
	NGFreeHandsTrace(seconds <= 0 ? "212: free hands with no time limit" : "212: free hands for a time");
}

static void NGFreeHandsPutBack(const char *why) {
	lara.gun_status = ng_free_hands_saved.gun_status;
	if (ng_free_hands_saved.full) {
		lara.gun_type = ng_free_hands_saved.gun_type;
		lara.request_gun_type = ng_free_hands_saved.request_gun_type;
		NGSetLaraFreeHandsFlagByte(ng_free_hands_saved.flags);
	}
	ng_free_hands_armed = false;
	ng_free_hands_until_anim = -1;
	ng_free_hands_frames = 0;
	NGFreeHandsTrace(why);
}

void NGRemoveFreeHands() {
	// 213 (0x100a3045): the frame count becomes 1; the next tick ends the record.
	if (!ng_free_hands_armed)
		return;
	ng_free_hands_until_anim = -1;
	ng_free_hands_frames = 1;
	NGFreeHandsTrace("213: ends on the next tick");
}

void NGUpdateTemporaryFreeHands() {
	if (!ng_free_hands_armed)
		return;
	if (ng_free_hands_until_anim >= 0 && lara_item && lara_item->anim_number != ng_free_hands_until_anim)
		ng_free_hands_until_anim = -1;
	if (ng_free_hands_frames > 0)
		ng_free_hands_frames--;
	if (ng_free_hands_until_anim < 0 && ng_free_hands_frames == 0)
		NGFreeHandsPutBack("ended, fields put back");
}

bool NGGetFreeHandsState(NGFreeHandsState *out) {
	if (!ng_free_hands_armed)
		return false;
	*out = ng_free_hands_saved;
	out->until_anim = ng_free_hands_until_anim;
	out->frames = ng_free_hands_frames;
	return true;
}

void NGRestoreFreeHandsState(const NGFreeHandsState &state) {
	if (state.until_anim < 0 && state.frames == 0) {
		return;
	}
	ng_free_hands_saved = state;
	ng_free_hands_until_anim = state.until_anim;
	ng_free_hands_frames = state.frames;
	ng_free_hands_armed = true;
	NGFreeHandsTrace("restored from a savegame");
}

// A record of type 42 in a TRNG savegame's chunk 0x8007 (a save written on
// Windows): the creator's layout above. Several records (TRNG makes one a
// call) become the one record here: the first saved fields, the parts merged.
void NGRestoreFreeHandsFromTRNGRecord(uint16_t anim_word, uint16_t frames_word, uint16_t gun_status, uint32_t gun_words, uint32_t flag_word) {
	if (!ng_free_hands_armed) {
		ng_free_hands_saved.gun_status = (int16_t)gun_status;
		ng_free_hands_saved.gun_type = (int16_t)(gun_words & 0xffff);
		ng_free_hands_saved.request_gun_type = (int16_t)(gun_words >> 16);
		ng_free_hands_saved.flags = (uint8_t)(flag_word & 0xf7);
		ng_free_hands_saved.full = true;
		ng_free_hands_armed = true;
		ng_free_hands_until_anim = -1;
		ng_free_hands_frames = 0;
	}
	if (anim_word != 0xffff)
		ng_free_hands_until_anim = anim_word;
	if (frames_word == 0xffff) {
		if (anim_word == 0xffff)
			ng_free_hands_frames = -1;   // 212 with 0 seconds
	} else if (ng_free_hands_frames != -1 && (int32_t)frames_word > ng_free_hands_frames) {
		ng_free_hands_frames = frames_word;
	}
	NGFreeHandsTrace("restored from a TRNG record (type 42)");
}

void NGResetTemporaryFreeHands() {
	// A new level: TRNG's records go with the old one, nothing is put back.
	ng_free_hands_armed = false;
	ng_free_hands_until_anim = -1;
	ng_free_hands_frames = 0;
}

int32_t NGGetActiveItemRotationCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		if (ng_item_rotations[i].active) count++;
	}
	return count;
}

bool NGGetActiveItemRotation(int32_t index, uint16_t *out_record, int32_t *out_remaining_h, int32_t *out_remaining_v) {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		if (!ng_item_rotations[i].active) continue;
		if (count++ != index) continue;
		*out_record = ng_item_rotations[i].record_id;
		*out_remaining_h = ng_item_rotations[i].remaining_h;
		*out_remaining_v = ng_item_rotations[i].remaining_v;
		return true;
	}
	return false;
}

void NGRestoreItemRotation(uint16_t record_id, int32_t remaining_h, int32_t remaining_v) {
	if (record_id >= MAX_NG_ROTATE_ITEMS) {   // the per-frame loop indexes current_rotate_items[] with it
		NGLog(NG_LOG_TYPE_ERROR, "NGRestoreItemRotation: record %u is not a PARAM_ROTATE_ITEM id - dropped", record_id);
		return;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		if (ng_item_rotations[i].active) continue;
		ng_item_rotations[i].active = true;
		ng_item_rotations[i].record_id = record_id;
		ng_item_rotations[i].remaining_h = remaining_h;
		ng_item_rotations[i].remaining_v = remaining_v;
		return;
	}
	NGLog(NG_LOG_TYPE_ERROR, "NGRestoreItemRotation: no free slot for record %u", record_id);
}

void NGResetItemRotations() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS; i++) {
		ng_item_rotations[i] = NGItemRotation();
	}
}

int32_t NGGetActiveStaticRotationCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		if (ng_static_rotations[i].active) count++;
	}
	return count;
}

bool NGGetActiveStaticRotation(int32_t index, uint16_t *out_record, int32_t *out_remaining) {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		if (!ng_static_rotations[i].active) continue;
		if (count++ != index) continue;
		if (out_record) *out_record = ng_static_rotations[i].record_id;
		if (out_remaining) *out_remaining = ng_static_rotations[i].remaining;
		return true;
	}
	return false;
}

void NGRestoreStaticRotation(uint16_t record, int32_t remaining) {
	if (record >= MAX_NG_ROTATE_ITEMS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGRestoreStaticRotation: record %u is not a PARAM_ROTATE_ITEM id - dropped", record);
		return;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS; i++) {
		if (ng_static_rotations[i].active) continue;
		ng_static_rotations[i].active = true;
		ng_static_rotations[i].record_id = record;
		ng_static_rotations[i].remaining = remaining;
		return;
	}
}


// --- flipeffect 191: static colour from a PARAM_COLOR_ITEM record ----------
//
// A room static's colour IS its MESH_INFO::shade: the renderer unpacks that
// word as 5:5:5 RGB (`(shade & 0x1f) << 3` and friends, output.cpp), so setting
// a static's colour is a single write with no renderer change.
//
// TRNG's handler resolves <&> through an id->record table and calls its colour
// starter with a "this is a static" flag that flipeffect 191 always passes as 1
// - so 191 is statics-only even though a PARAM_COLOR_ITEM record can name a
// moveable, and the manual's trigger list has no moveable counterpart.

#define MAX_NG_ACTIVE_STATIC_COLORS 64   // Coyote Creek 2's level 6 has 22 pulse records (until log 1049 room for 16)

// A pulse or a shade at work. TRNG keeps it as a progressive action (type 0x21) of
// floats that it steps every frame; what they come to is a function of the frames
// gone by, so `phase` is all this port keeps - and saves (chunk 0x8444).
struct NGStaticColor {
	bool active = false;          // only the ANIMATED types occupy a slot
	uint16_t record_id = 0;
	int32_t phase = 0;            // frames since it was started (NGStaticColorSteps keeps it small)
};

static NGStaticColor ng_static_colors[MAX_NG_ACTIVE_STATIC_COLORS];

static int16_t NGPackShade555(int32_t r, int32_t g, int32_t b) {
	// The inverse of the renderer's unpack: 8 bits per channel down to 5.
	if (r < 0) r = 0; else if (r > 255) r = 255;
	if (g < 0) g = 0; else if (g > 255) g = 255;
	if (b < 0) b = 0; else if (b > 255) b = 255;
	return (int16_t)(((r >> 3) & 0x1f) | (((g >> 3) & 0x1f) << 5) | (((b >> 3) & 0x1f) << 10));
}

// Shares NGResolveRotationStatic's addressing: a record's ItemIndex is an NGLE
// static id, resolved through ng_static_id_table and the room remap.
static MESH_INFO *NGResolveColorStatic(const NG_COLOR_ITEM *rec, uint16_t record_id) {
	uint16_t static_id = rec->index_item;
	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u names static id %u, out of range", record_id, static_id);
		return NULL;
	}
	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u static id %u resolves to no room or mesh", record_id, static_id);
		return NULL;
	}
	return mesh;
}

static bool NGGetColorItemRGB(uint16_t color_id, int32_t out[3]) {
	// 0xffff (the record's IGNORE) and an id the level does not define: TRNG's
	// starter leaves at once (1.3.0.7 0x1009b20f).
	if (color_id >= MAX_NG_COLOR_RGB || !current_color_rgbs[color_id].defined) {
		return false;
	}
	const NG_COLOR_RGB &c = current_color_rgbs[color_id];
	out[0] = c.r;
	out[1] = c.g;
	out[2] = c.b;
	return true;
}

// Reports the static it resolved and the shade word before/after, not just the
// RGB it intended - "computed a colour" and "wrote it into the right MESH_INFO"
// are different claims, and only the second one is the feature.
static void NGColorTrace(const char *what, uint16_t record_id, uint16_t static_id,
                         int32_t r, int32_t g, int32_t b, int16_t was, int16_t now) {
	static bool checked = false;
	static bool enabled = false;
	if (!checked) {
		checked = true;
		enabled = T4P_GETENV("T4P_DEBUG_STATIC_COLOR") != nullptr;
	}
	if (!enabled)
		return;
	fprintf(stderr, "STATICCOL: GlobalCounter=%u record %u static %u %s -> (%d,%d,%d) shade %#06x -> %#06x\n",
	        (uint32_t)GlobalCounter, record_id, static_id, what, r, g, b,
	        (uint16_t)was, (uint16_t)now);
	fflush(stderr);
}

void NGResetStaticColors() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS; i++) {
		ng_static_colors[i] = NGStaticColor();
	}
}

// How many steps of 1 / speed away from colour 1 an animation stands after `phase`
// frames. TRNG's counter (1.2.2.6 0x10040670, 1.3.0.x the same) starts at speed + 1 and
// is set to speed at each turn, and the frame of a turn does not step: the first way out
// takes `speed` steps, every way after it speed - 1 - so the colour never comes quite
// back. `*phase` is brought into the first turn or the cycle of 2 x speed frames after it.
static int32_t NGStaticColorSteps(int32_t *phase, int32_t speed) {
	if (*phase <= speed)
		return *phase;
	const int32_t cycle = (*phase - (speed + 1)) % (2 * speed);
	*phase = speed + 1 + cycle;
	return cycle < speed ? speed - cycle : 1 + (cycle - speed);
}

// Flipeffect 191 (TRNG's starter: 1.2.2.6 0x10064158, 1.3.0.7 0x1009b0f0 on, rewritten
// from it in log 1049 - until then the two animated types were the manual's words: white
// and back in `speed` frames, where the original takes `speed` frames each way).
void NGStartStaticColor(uint16_t record_id) {
	if (record_id >= MAX_NG_COLOR_ITEMS) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: PARAM_COLOR_ITEM id %u out of range", record_id);
		return;
	}
	const NG_COLOR_ITEM *rec = &current_color_items[record_id];

	MESH_INFO *mesh = NGResolveColorStatic(rec, record_id);
	if (!mesh) {
		return;
	}

	int32_t c1[3];
	if (!NGGetColorItemRGB(rec->color1_id, c1)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u names ColorRGB id %u, which the level does not define",
		      record_id, rec->color1_id);
		return;
	}

	// The animation that runs on this static, whichever record started it.
	NGStaticColor *running = NULL;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS && !running; i++) {
		if (ng_static_colors[i].active && current_color_items[ng_static_colors[i].record_id].index_item == rec->index_item)
			running = &ng_static_colors[i];
	}

	if (rec->color_type == NG_COLTYPE_SET_COLOR) {
		// One-shot: it ends an animation (0x1006423f), and needs no slot - the static's
		// own shade is already covered by the STATICS savegame chunk.
		if (running)
			*running = NGStaticColor();
		int16_t was = mesh->shade;
		mesh->shade = NGPackShade555(c1[0], c1[1], c1[2]);
		mesh->Flags |= NG_STATIC_OCB_SAVE;   // 0x1009b151 marks it for the savegame (log 1129)
		NGColorTrace("set", record_id, rec->index_item, c1[0], c1[1], c1[2], was, mesh->shade);
		return;
	}

	if (rec->color_type != NG_COLTYPE_SET_PULSE && rec->color_type != NG_COLTYPE_SHADE_COLORS) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u has COLTYPE %u, which is not one of the three documented types",
		      record_id, rec->color_type);
		return;
	}

	// A static that is animated already keeps its animation (0x10064372).
	if (running)
		return;

	// SHADE needs a second colour; the manual only requires one for PULSE.
	int32_t c2[3];
	if (rec->color_type == NG_COLTYPE_SHADE_COLORS && !NGGetColorItemRGB(rec->color2_id, c2)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u is COLTYPE_SHADE_COLORS but its second ColorRGB id %u is unset",
		      record_id, rec->color2_id);
		return;
	}

	if (!(rec->speed & 0xff)) {
		// "The valid range for speed is minimum= 1" - a zero would divide by
		// zero in the cycle maths and is an authoring slip, not a mode.
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: record %u is an animated COLTYPE but its SpeedChange is 0", record_id);
		return;
	}

	NGStaticColor *slot = NULL;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS && !slot; i++) {
		if (!ng_static_colors[i].active)
			slot = &ng_static_colors[i];
	}
	if (!slot) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 191: no free colour slot for record %u", record_id);
		return;
	}

	slot->active = true;
	slot->record_id = record_id;
	slot->phase = 0;
	mesh->Flags |= NG_STATIC_OCB_SAVE;   // so does the animation's start (0x1009b151's second `or dl, 2`, log 1129)
	NGColorTrace(rec->color_type == NG_COLTYPE_SET_PULSE ? "pulse start" : "shade start",
	             record_id, rec->index_item, c1[0], c1[1], c1[2], mesh->shade, mesh->shade);
}

void NGUpdateStaticColors() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS; i++) {
		NGStaticColor &col = ng_static_colors[i];
		if (!col.active) {
			continue;
		}
		const NG_COLOR_ITEM *rec = &current_color_items[col.record_id];
		MESH_INFO *mesh = NGResolveColorStatic(rec, col.record_id);
		const int32_t speed = rec->speed & 0xff;   // the DLL's counter is a byte
		int32_t c1[3], c2[3] = { 0, 0, 0 };
		// A shattered static ends it (0x1004064f).
		if (!mesh || !(mesh->Flags & 1) || !speed || !NGGetColorItemRGB(rec->color1_id, c1) ||
		    (rec->color_type == NG_COLTYPE_SHADE_COLORS && !NGGetColorItemRGB(rec->color2_id, c2))) {
			col = NGStaticColor();
			continue;
		}

		col.phase++;
		const int32_t steps = NGStaticColorSteps(&col.phase, speed);
		int32_t rgb[3];
		for (int32_t c = 0; c < 3; c++) {
			float step;
			if (rec->color_type == NG_COLTYPE_SHADE_COLORS) {
				// As documented: from colour 1 to colour 2. The DLL gets this wrong - see
				// below - and no installed game shades.
				step = (float)(c2[c] - c1[c]) / (float)speed;
			} else {
				// PULSE: "the same colour, its brightness raised" by 64. The DLL means to
				// divide the DIFFERENCE by the speed, but subtracts the record's step word
				// instead of its colour word (`fsub [rec + 8]`, 0x1006454f) - 0 in a record
				// not used before - so each step is target / speed and the pulse goes up by
				// the whole target. Followed: it is what Coyote Creek 2's author saw when
				// choosing dark colours for it.
				step = (float)(c1[c] + 64 > 255 ? 255 : c1[c] + 64) / (float)speed;
			}
			// The float is kept within 0..255 at every step; only the first way out can
			// reach the bound, and the way back starts from there.
			float peak = (float)c1[c] + step * (float)speed;
			peak = peak > 255.0F ? 255.0F : peak < 0.0F ? 0.0F : peak;
			float v = col.phase <= speed ? (float)c1[c] + step * (float)steps : peak - step * (float)(speed - steps);
			rgb[c] = (int32_t)(v > 255.0F ? 255.0F : v < 0.0F ? 0.0F : v);
		}

		const int16_t was = mesh->shade;
		mesh->shade = NGPackShade555(rgb[0], rgb[1], rgb[2]);
		if (col.phase % 10 == 0)
			NGColorTrace("step", col.record_id, rec->index_item, rgb[0], rgb[1], rgb[2], was, mesh->shade);
	}
}

int32_t NGGetActiveStaticColorCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS; i++) {
		if (ng_static_colors[i].active) count++;
	}
	return count;
}

bool NGGetActiveStaticColor(int32_t index, uint16_t *out_record, int32_t *out_phase) {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS; i++) {
		if (!ng_static_colors[i].active) continue;
		if (count++ != index) continue;
		if (out_record) *out_record = ng_static_colors[i].record_id;
		if (out_phase) *out_phase = ng_static_colors[i].phase;
		return true;
	}
	return false;
}

void NGRestoreStaticColor(uint16_t record, int32_t phase) {
	if (record >= MAX_NG_COLOR_ITEMS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGRestoreStaticColor: record %u is not a PARAM_COLOR_ITEM id - dropped", record);
		return;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS; i++) {
		if (ng_static_colors[i].active) continue;
		ng_static_colors[i].active = true;
		ng_static_colors[i].record_id = record;
		ng_static_colors[i].phase = phase;
		return;
	}
}


// --- flipeffects 195/196/198: distance-fog ramp and pulse -----------------

static bool ng_fog_ramp_active = false;
static bool ng_fog_ramp_is_pulse = false;
static float ng_fog_ramp_from = 0.0F;
static float ng_fog_ramp_to = 0.0F;
static int32_t ng_fog_ramp_period = 0;   // frames for one from->to leg
static int32_t ng_fog_ramp_tick = 0;

// The unit flipeffect 194 already established.
static float NGFogValueToStart(uint8_t value) {
	return (float(BLOCK_SIZE) * 120.0F) - (float(BLOCK_SIZE) * (float)value);
}

void NGResetFogPulse() {
	ng_fog_ramp_active = false;
	ng_fog_ramp_is_pulse = false;
	ng_fog_ramp_tick = 0;
}

// A running ramp or pulse for savegame chunk 0x8464 (log 723). The fog value of
// the moment is in TRNG's own chunk already; without this the ramp stopped
// where the save caught it and a pulse stood still.
void NGGetFogRampSavedState(NGFogRampSavedState *out) {
	out->flags = (uint16_t)((ng_fog_ramp_active ? 1 : 0) | (ng_fog_ramp_is_pulse ? 2 : 0));
	out->from = ng_fog_ramp_from;
	out->to = ng_fog_ramp_to;
	out->period = ng_fog_ramp_period;
	out->tick = ng_fog_ramp_tick;
}

void NGRestoreFogRampSavedState(const NGFogRampSavedState *in) {
	ng_fog_ramp_active = (in->flags & 1) != 0 && in->period > 0;
	ng_fog_ramp_is_pulse = (in->flags & 2) != 0;
	ng_fog_ramp_from = in->from;
	ng_fog_ramp_to = in->to;
	ng_fog_ramp_period = in->period;
	ng_fog_ramp_tick = in->tick;
}

void NGSetFogDistanceRamp(uint8_t target_value, uint8_t seconds, bool pulse) {
	// One that runs already goes on (0x100a2096 / 0x100a21c4).
	if (ng_fog_ramp_active && ng_fog_ramp_is_pulse == pulse)
		return;
	ng_fog_ramp_from = LevelFogStart;
	ng_fog_ramp_to = NGFogValueToStart(target_value);
	ng_fog_ramp_period = (int32_t)seconds * NG_TICKS_PER_SECOND;
	if (ng_fog_ramp_period < 1) {
		// No time given - jump straight there rather than divide by zero.
		NGSetFogStart(ng_fog_ramp_to);
		ng_fog_ramp_active = false;
		return;
	}
	ng_fog_ramp_tick = 0;
	ng_fog_ramp_is_pulse = pulse;
	ng_fog_ramp_active = true;

	if (T4P_GETENV("T4P_DEBUG_FOG")) {
		fprintf(stderr, "FOGRAMP: GlobalCounter=%u %s from %.0f to %.0f over %d frames\n",
		        (uint32_t)GlobalCounter, pulse ? "pulse" : "ramp",
		        ng_fog_ramp_from, ng_fog_ramp_to, ng_fog_ramp_period);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// What this file keeps of its own, as TRNG's progressive-action records (log 1053) -
// chunk 0x8007, for the Windows original, and out of a save it wrote. The port's own
// saves are restored from its own chunks (0x843D, 0x8448, 0x8444, 0x8464, 0x8449,
// 0x8433), so the reader hands these records on only when the save has none of them.
// The fields are Paolone's source's (CreaAzioneRotateItem, EseguiCambiaColoreItem, flipeffects
// 195 / 196 / 212 / 333 and the per-frame routine), seen again in 1.3.0.7 (the
// dispatch at 0x1004c717, table 0x10052a4e).
// ---------------------------------------------------------------------------

// Frames an axis has left as TRNG counts them: one more than the steps it still makes.
static int16_t NGRotationCycles(int32_t remaining, uint16_t speed) {
	if (remaining < 0)
		return -1;
	const int32_t cycles = speed ? remaining / speed + 1 : 1;
	return (int16_t)(cycles > 0x7fff ? 0x7fff : cycles);
}

// AZ_ROTATE_STATIC 31 / AZ_ROTATE_MOVEABLE 32: +2 the static's place in its room or
// the item, +4 the room, +6 the record's flags, +8 / +0xA frames left H / V, +0xC / +0xE
// the two sounds, +0x10 / +0x12 the steps, +0x14 / +0x16 the directions (-1 = that axis
// is done). An axis the record turns is written even with nothing left (log 1149): the
// port keeps a turn for one frame after its last step, as TRNG does, and there TRNG's
// count is 1 - a static's record with a count of 0 would turn on in TRNG for ever.
static void NGFillRotationRecord(NGProgressiveAction *r, const NG_ROTATE_ITEM *rec, int32_t remaining_h, int32_t remaining_v,
                                 bool has_h, bool has_v) {
	r->argument1_u16 = rec->flags;
	r->argument2_s16[6] = -1;
	r->argument2_s16[7] = -1;
	if (has_h) {
		r->argument2_s16[0] = NGRotationCycles(remaining_h, rec->speed_h_rotation);
		r->argument2_s16[4] = (int16_t)(rec->dir_h_rotation == 2 ? -rec->speed_h_rotation : rec->speed_h_rotation);
		r->argument2_s16[6] = (int16_t)rec->dir_h_rotation;
	}
	if (has_v) {
		r->argument2_s16[1] = NGRotationCycles(remaining_v, rec->speed_v_rotation);
		r->argument2_s16[5] = (int16_t)(rec->dir_v_rotation == 2 ? rec->speed_v_rotation : -rec->speed_v_rotation);
		r->argument2_s16[7] = (int16_t)rec->dir_v_rotation;
	}
	r->argument2_s16[2] = rec->moving_sound;
	r->argument2_s16[3] = rec->final_sound;
}

int32_t NGSynthesizeFlipeffectRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_ROTATIONS && n < max_out; i++) {
		if (!ng_static_rotations[i].active)
			continue;
		const NG_ROTATE_ITEM *rec = &current_rotate_items[ng_static_rotations[i].record_id];
		int32_t room_number = -1;
		MESH_INFO *mesh = rec->index_item < NG_STATIC_ID_TABLE_SIZE ? NGResolveStaticMesh(rec->index_item, &room_number) : NULL;
		if (!mesh || room_number < 0 || room_number >= number_rooms)
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_ROTATE_STATIC;
		r->item_index = (int16_t)(mesh - room[room_number].mesh);
		r->duration = (uint16_t)room_number;
		NGFillRotationRecord(r, rec, ng_static_rotations[i].remaining, 0, true, false);
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ITEM_ROTATIONS && n < max_out; i++) {
		if (!ng_item_rotations[i].active)
			continue;
		const NG_ROTATE_ITEM *rec = &current_rotate_items[ng_item_rotations[i].record_id];
		const ITEM_INFO *item = NGResolveRotationItem(rec, ng_item_rotations[i].record_id);
		if (!item)
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_ROTATE_MOVEABLE;
		r->item_index = (int16_t)(item - items);
		r->duration = (uint16_t)item->room_number;
		NGFillRotationRecord(r, rec, ng_item_rotations[i].remaining_h, ng_item_rotations[i].remaining_v,
		                     NGRotationAxisActive(rec->dir_h_rotation, rec->speed_h_rotation),
		                     NGRotationAxisActive(rec->dir_v_rotation, rec->speed_v_rotation));
	}
	// AZ_CHANGE_COLOR_STATIC 33: +2 / +4 as above, +6 frames to the turn (byte), +7 the
	// speed (byte), +8 three floats, the step of each channel, +0x14 three, the colour now.
	for (int32_t i = 0; i < MAX_NG_ACTIVE_STATIC_COLORS && n < max_out; i++) {
		if (!ng_static_colors[i].active)
			continue;
		const NG_COLOR_ITEM *rec = &current_color_items[ng_static_colors[i].record_id];
		const int32_t speed = rec->speed & 0xff;
		int32_t room_number = -1;
		MESH_INFO *mesh = rec->index_item < NG_STATIC_ID_TABLE_SIZE ? NGResolveStaticMesh(rec->index_item, &room_number) : NULL;
		int32_t c1[3], c2[3] = { 0, 0, 0 };
		if (!mesh || room_number < 0 || room_number >= number_rooms || !speed || !NGGetColorItemRGB(rec->color1_id, c1) ||
		        (rec->color_type == NG_COLTYPE_SHADE_COLORS && !NGGetColorItemRGB(rec->color2_id, c2)))
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_CHANGE_COLOR_STATIC;
		r->item_index = (int16_t)(mesh - room[room_number].mesh);
		r->duration = (uint16_t)room_number;
		int32_t phase = ng_static_colors[i].phase;
		const int32_t steps = NGStaticColorSteps(&phase, speed);
		// On the first way out `speed + 1` frames, on every way after it `speed`.
		const bool first = phase <= speed;
		const int32_t cycle = phase - (speed + 1);
		const bool outward = first || cycle >= speed;
		r->argument1_u8[0] = (uint8_t)(first ? speed + 1 - phase : outward ? speed - (cycle - speed) : speed - cycle);
		r->argument1_u8[1] = (uint8_t)speed;
		for (int32_t c = 0; c < 3; c++) {
			const float step = rec->color_type == NG_COLTYPE_SHADE_COLORS
			                   ? (float)(c2[c] - c1[c]) / (float)speed
			                   : (float)(c1[c] + 64 > 255 ? 255 : c1[c] + 64) / (float)speed;
			float peak = (float)c1[c] + step * (float)speed;
			peak = peak > 255.0F ? 255.0F : peak < 0.0F ? 0.0F : peak;
			const float v = first ? (float)c1[c] + step * (float)steps : peak - step * (float)(speed - steps);
			r->argument2_f32[c] = outward ? step : -step;
			r->argument2_f32[c + 3] = v > 255.0F ? 255.0F : v < 0.0F ? 0.0F : v;
		}
	}
	// AZ_CHANGE_FOG_DISTANCE 38 / AZ_PULSE_FOG_DISTANCE 39: +4 frames left of this way,
	// +6 (39) frames of a way, +8 the fog's start now, +0xC where it goes, +0x10 its step.
	if (ng_fog_ramp_active && ng_fog_ramp_period > 0 && n < max_out) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = ng_fog_ramp_is_pulse ? AZ_PULSE_FOG_DISTANCE : AZ_CHANGE_FOG_DISTANCE;
		float step = (ng_fog_ramp_to - ng_fog_ramp_from) / (float)ng_fog_ramp_period;
		int32_t left = ng_fog_ramp_period - ng_fog_ramp_tick;
		if (ng_fog_ramp_is_pulse) {
			const int32_t t = ng_fog_ramp_tick % (ng_fog_ramp_period * 2);
			left = ng_fog_ramp_period - t;
			if (left <= 0) {
				left += ng_fog_ramp_period;
				step = -step;
			}
			r->argument1_u16 = (uint16_t)ng_fog_ramp_period;
		}
		r->duration = (uint16_t)(left < 1 ? 1 : left);
		r->argument2_f32[0] = LevelFogStart;
		r->argument2_f32[1] = ng_fog_ramp_to;
		r->argument2_f32[2] = step;
	}
	// AZ_TEMP_FREE_HANDS 42 (NGRestoreFreeHandsFromTRNGRecord has the fields): TRNG has a
	// record a call, so one for each part that runs.
	if (ng_free_hands_armed) {
		for (int32_t part = 0; part < 2 && n < max_out; part++) {
			if (part == 0 ? ng_free_hands_until_anim < 0 : ng_free_hands_frames == 0)
				continue;
			NGProgressiveAction *r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = AZ_TEMP_FREE_HANDS;
			r->item_index = part == 0 ? (int16_t)ng_free_hands_until_anim : -1;
			r->duration = (part == 0 || ng_free_hands_frames < 0) ? 0xffff : (uint16_t)ng_free_hands_frames;
			r->argument1_u16 = (uint16_t)ng_free_hands_saved.gun_status;
			r->argument2_u16[0] = (uint16_t)ng_free_hands_saved.gun_type;
			r->argument2_u16[1] = (uint16_t)ng_free_hands_saved.request_gun_type;
			r->argument2_u16[2] = ng_free_hands_saved.flags;
		}
	}
	// AZ_ALTERNATE_FLIPMAP 51: +2 the flipmap, +4 no end, +6 / +7 frames left and the
	// interval (bytes).
	for (int32_t i = 0; i < MAX_FLIPMAPS && n < max_out; i++) {
		if (!ng_flipmap_alternation[i].active)
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_ALTERNATE_FLIPMAP;
		r->item_index = (int16_t)i;
		r->duration = 0xffff;
		r->argument1_u8[0] = (uint8_t)ng_flipmap_alternation[i].counter;
		r->argument1_u8[1] = (uint8_t)ng_flipmap_alternation[i].interval;
	}
	return n;
}

// False: not one of this file's types.
bool NGRestoreFlipeffectRecord(const NGProgressiveAction *r) {
	switch (r->type) {
		case AZ_ROTATE_STATIC: {
			for (int32_t id = 0; id < MAX_NG_ROTATE_ITEMS; id++) {
				const NG_ROTATE_ITEM *rec = &current_rotate_items[id];
				if (!rec->defined || rec->index_item >= NG_STATIC_ID_TABLE_SIZE ||
				        rec->dir_h_rotation != r->argument2_u16[6] || rec->speed_h_rotation != abs(r->argument2_s16[4]))
					continue;
				int32_t room_number = -1;
				MESH_INFO *mesh = NGResolveStaticMesh(rec->index_item, &room_number);
				if (!mesh || room_number != r->duration || mesh - room[room_number].mesh != r->item_index)
					continue;
				const int32_t cycles = r->argument2_s16[0];
				NGRestoreStaticRotation((uint16_t)id, cycles < 0 ? -1 : (cycles - 1) * rec->speed_h_rotation);
				return true;
			}
			return true;
		}
		case AZ_ROTATE_MOVEABLE: {
			for (int32_t id = 0; id < MAX_NG_ROTATE_ITEMS; id++) {
				const NG_ROTATE_ITEM *rec = &current_rotate_items[id];
				if (!rec->defined || rec->index_item >= NG_SCRIPT_ID_TABLE_SIZE ||
				        ng_script_id_table[rec->index_item].script_index != r->item_index)
					continue;
				const bool h = r->argument2_s16[6] != -1, v = r->argument2_s16[7] != -1;
				if ((h && (rec->dir_h_rotation != r->argument2_u16[6] || rec->speed_h_rotation != abs(r->argument2_s16[4]))) ||
				        (v && (rec->dir_v_rotation != r->argument2_u16[7] || rec->speed_v_rotation != abs(r->argument2_s16[5]))))
					continue;
				const int32_t ch = r->argument2_s16[0], cv = r->argument2_s16[1];
				NGRestoreItemRotation((uint16_t)id, !h ? 0 : ch < 0 ? -1 : (ch - 1) * rec->speed_h_rotation,
				                      !v ? 0 : cv < 0 ? -1 : (cv - 1) * rec->speed_v_rotation);
				return true;
			}
			return true;
		}
		case AZ_CHANGE_COLOR_STATIC: {
			for (int32_t id = 0; id < MAX_NG_COLOR_ITEMS; id++) {
				const NG_COLOR_ITEM *rec = &current_color_items[id];
				const int32_t speed = rec->speed & 0xff;
				if ((rec->color_type != NG_COLTYPE_SET_PULSE && rec->color_type != NG_COLTYPE_SHADE_COLORS) ||
				        !speed || speed != r->argument1_u8[1] || rec->index_item >= NG_STATIC_ID_TABLE_SIZE)
					continue;
				int32_t room_number = -1, c1[3], c2[3];
				MESH_INFO *mesh = NGResolveStaticMesh(rec->index_item, &room_number);
				if (!mesh || room_number != r->duration || mesh - room[room_number].mesh != r->item_index ||
				        !NGGetColorItemRGB(rec->color1_id, c1))
					continue;
				// Outward when a channel's step has the sign it started with.
				bool outward = true;
				const bool shade = rec->color_type == NG_COLTYPE_SHADE_COLORS && NGGetColorItemRGB(rec->color2_id, c2);
				for (int32_t c = 0; c < 3; c++) {
					const float start = shade ? (float)(c2[c] - c1[c]) : 1.0F;
					if (start * r->argument2_f32[c] < 0.0F)
						outward = false;
				}
				// Which first way out or a later one this is no record says: taken for a later one.
				const int32_t left = r->argument1_u8[0] > speed ? speed : r->argument1_u8[0];
				const int32_t cycle = outward ? speed + (speed - left) : speed - left;
				NGRestoreStaticColor((uint16_t)id, speed + 1 + cycle);
				return true;
			}
			return true;
		}
		case AZ_CHANGE_FOG_DISTANCE:
		case AZ_PULSE_FOG_DISTANCE: {
			const bool pulse = r->type == AZ_PULSE_FOG_DISTANCE;
			const int32_t period = pulse ? r->argument1_u16 : r->duration;
			if (period < 1)
				return true;
			ng_fog_ramp_active = true;
			ng_fog_ramp_is_pulse = pulse;
			ng_fog_ramp_period = period;
			ng_fog_ramp_to = r->argument2_f32[1];
			ng_fog_ramp_from = r->argument2_f32[0];
			ng_fog_ramp_tick = 0;
			if (pulse) {
				// The way it is on: the one whose start now is the record's.
				const float step = r->argument2_f32[2];
				const int32_t done = period - r->duration < 0 ? 0 : period - r->duration;
				const float out_from = ng_fog_ramp_to - step * (float)period;
				const float back_from = ng_fog_ramp_to + step * (float)period;
				const bool outward = fabsf(out_from + step * (float)done - r->argument2_f32[0]) <=
				                     fabsf(ng_fog_ramp_to + step * (float)done - r->argument2_f32[0]);
				ng_fog_ramp_from = outward ? out_from : back_from;
				ng_fog_ramp_tick = outward ? done : period + done;
			}
			return true;
		}
		case AZ_TEMP_FREE_HANDS:
			NGRestoreFreeHandsFromTRNGRecord((uint16_t)r->item_index, r->duration, r->argument1_u16,
			                                 r->argument2_u32[0], r->argument2_u32[1]);
			return true;
		case AZ_ALTERNATE_FLIPMAP:
			if (r->item_index >= 0 && r->item_index < MAX_FLIPMAPS) {
				ng_flipmap_alternation[r->item_index].active = true;
				ng_flipmap_alternation[r->item_index].counter = r->argument1_u8[0];
				ng_flipmap_alternation[r->item_index].interval = r->argument1_u8[1];
			}
			return true;
		default:
			return false;
	}
}

// The creator behind flipeffects 228/229 (0x1009b868). <&> is the "way":
// bits 0-2 the amplitude exponent (2^n sectors, 0-5 = 1..32), bit 3 PULSE
// rather than RANDOM; (E) indexes the speed table {180,120,90,60,30,15} frames
// (6 s .. 0.5 s). The record bounds are current +/- amplitude/2 and the step
// is amplitude/frames per frame; a RANDOM run starts with rand(frames/2)+15
// frames before its first coin toss, a PULSE runs until 230 stops it.
void NGStartFogLimitChange(uint8_t which, uint8_t way, uint8_t speed) {
	static const uint16_t speed_frames[] = { 180, 120, 90, 60, 30, 15 };
	float *limit = (which == 1) ? &LevelFogEnd : &LevelFogStart;

	NGProgressiveAction *rec = NULL;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_CHANGE_FOG_DENSITY &&
		    (progressive_actions[i].argument1_u16 >> 8) == which) {
			rec = &progressive_actions[i];
			break;
		}
	}
	if (!rec)
		rec = NGCreateProgressiveAction();
	if (!rec) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %u: no free progressive-action slot for the fog limit change", which == 1 ? 228u : 229u);
		return;
	}

	const float amplitude = (float)(1 << (way & 7)) * (float)BLOCK_SIZE;
	const uint16_t frames = speed < 6 ? speed_frames[speed] : 0;
	const bool pulse = (way & 8) != 0;

	memset(rec, 0, sizeof(*rec));
	rec->type = AZ_CHANGE_FOG_DENSITY;
	rec->duration = frames;
	rec->argument1_u16 = (uint16_t)((pulse ? 8 : 0) | ((uint16_t)which << 8));
	rec->argument2_f32[0] = *limit - amplitude / 2.0f;
	rec->argument2_f32[1] = *limit + amplitude / 2.0f;
	rec->argument2_f32[2] = frames ? amplitude / (float)frames : amplitude;   // a zero (E) divides by zero on the original
	rec->item_index = pulse ? (int16_t)0xffff : (int16_t)(rand() % (frames / 2 > 0 ? frames / 2 : 1) + 15);

	if (T4P_GETENV("T4P_DEBUG_FOG")) {
		fprintf(stderr, "FOGLIMIT: gc=%u flipeffect %u: %s limit %.0f, %s +/-%.0f over %u frames (step %.1f, first leg %d)\n",
		        (uint32_t)GlobalCounter, which == 1 ? 228u : 229u, which == 1 ? "END" : "START", *limit,
		        pulse ? "pulse" : "random", amplitude / 2.0f, frames, rec->argument2_f32[2], (int32_t)rec->item_index);
		fflush(stderr);
	}
}

void NGStopFogPulse(uint8_t new_value) {
	ng_fog_ramp_active = false;
	ng_fog_ramp_is_pulse = false;
	NGSetFogStart(NGFogValueToStart(new_value));

	if (T4P_GETENV("T4P_DEBUG_FOG")) {
		fprintf(stderr, "FOGRAMP: GlobalCounter=%u stop, fog start set to %.0f (value %u)\n",
		        (uint32_t)GlobalCounter, LevelFogStart, new_value);
		fflush(stderr);
	}
}

void NGUpdateFogPulse() {
	if (!ng_fog_ramp_active) {
		return;
	}
	// With Volumetric FX on, TRNG's pulse (type 39) ends on its first frame
	// (1.3.0.7 0x1004e6e6) - the ramp (38) does not ask. Since log 1053.
	if (ng_fog_ramp_is_pulse && IsVolumetric()) {
		ng_fog_ramp_active = false;
		return;
	}

	ng_fog_ramp_tick++;
	int32_t t = ng_fog_ramp_tick;

	if (!ng_fog_ramp_is_pulse) {
		if (t >= ng_fog_ramp_period) {
			NGSetFogStart(ng_fog_ramp_to);
			ng_fog_ramp_active = false;
			return;
		}
	} else {
		// A pulse runs there and back and keeps going until flipeffect 198
		// stops it - which is exactly why 198 exists as a separate trigger.
		int32_t cycle = ng_fog_ramp_period * 2;
		t %= cycle;
		if (t > ng_fog_ramp_period) {
			t = cycle - t;
		}
	}

	float f = (float)t / (float)ng_fog_ramp_period;
	NGSetFogStart(ng_fog_ramp_from + (ng_fog_ramp_to - ng_fog_ramp_from) * f);
}

static bool static_set_transparency(uint8_t static_id_lower, uint8_t static_id_upper, uint16_t set_bits) {
	uint16_t static_id = ((uint16_t)static_id_upper << 8) | (uint16_t)static_id_lower;
	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "Static transparency: script static id %u out of range", static_id);
		return true;
	}

	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		NGLog(NG_LOG_TYPE_ERROR, "Static transparency: script static id %u resolves to no room or mesh", static_id);
		return true;
	}

	// A shattered static is left alone (TRNG's 163-165, 0x100a0e49 / 0x100a0f1a /
	// 0x100a0feb in 1.3.0.7: `if (!(OCB & 1)) break`).
	if (!(mesh->Flags & NG_STATIC_OCB_ACTIVE))
		return true;

	if (mesh->Flags & NG_STATIC_OCB_SCALE) {
		NGLog(NG_LOG_TYPE_ERROR, "Static transparency: static %u is a SCALE static (OCB %#06x); transparency does not apply",
		      static_id, (uint16_t)mesh->Flags);
		return true;
	}

	mesh->Flags |= NG_STATIC_OCB_SAVE;   // TRNG's `or al, 2` first: the static goes into the savegame (0x8022, log 1129)
	mesh->Flags &= ~(NG_STATIC_OCB_GLASS | NG_STATIC_OCB_ICE);
	mesh->Flags |= set_bits;

	if (T4P_GETENV("T4P_DEBUG_STATIC_TRANSPARENCY")) {
		fprintf(stderr, "STATICTRANS: script id %u -> room %d mesh %d, flags now %#06x (glass alpha %u, ice alpha %u)\n",
		        static_id, room_number, (int32_t)(mesh - room[room_number].mesh), (uint16_t)mesh->Flags,
		        NGStaticGlassAlpha(), NGStaticIceAlpha());
		fflush(stderr);
	}
	return true;
}

// NGLE - 160
bool static_shatter(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	NGShatterStatic(mesh, room_number);
	return true;
}

// The same for a static found otherwise (a plugin names it by TRNG's spare index 6000).
void NGShatterStatic(MESH_INFO *mesh, int32_t room_number) {
	if (mesh) {

		PHD_3DPOS pos;
		pos.x_pos = mesh->x;
		pos.y_pos = mesh->y;
		pos.z_pos = mesh->z;

		if (mesh->Flags & 1) {
			ShatterObject(0, mesh, 128, room_number, 0);
			// The list holds 16 and is drained once a frame; a script can
			// shatter more than that in one frame, the stock callers cannot.
			// Queued: ControlPhase's drain runs the sector's heavy triggers
			// once. Only when the list is full are they run here instead
			// (log 819 - they used to run in both places).
			const bool shatter_queued = SmashedMeshCount < 16;

			if (shatter_queued) {
				SmashedMeshRoom[SmashedMeshCount] = room_number;
				SmashedMesh[SmashedMeshCount] = mesh;
				SmashedMeshCount++;
			}
			mesh->Flags &= ~1;
			mesh->Flags |= NG_STATIC_OCB_SAVE;   // TRNG's 160 sets it after the shatter (log 1129)

			MOD_LEVEL_STATIC_INFO* static_info = &get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number];
			if (static_info->shatter_sound_id >= 0) {
				SoundEffect(static_info->shatter_sound_id, &pos, SFX_DEFAULT);
			}

			if (!shatter_queued)
				NGShatterFireHeavyTriggers(mesh->x, mesh->y, mesh->z, (int16_t)room_number);
		}
	}
}

// NGLE - 161
bool static_remove_collision_for_x_static(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	// TRNG's 161/162 (0x100a0d6d in 1.3.0.7): a shattered static is left alone, a
	// whole one gets the save bit, then the collision bit (log 1129).
	if (mesh && (mesh->Flags & NG_STATIC_OCB_ACTIVE)) {
		mesh->Flags |= NG_STATIC_OCB_SAVE;
		mesh->Flags |= 4; // Add no-collision flag
	}

	return true;
}

// NGLE - 162
bool static_restore_collision_for_x_static(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh && (mesh->Flags & NG_STATIC_OCB_ACTIVE)) {   // as 161
		mesh->Flags |= NG_STATIC_OCB_SAVE;
		mesh->Flags &= ~4; // Removes no-collision flag
	}

	return true;
}

// NGLE - 166
// The distance TRNG's SIMPLE mover actually travels for a PARAM_MOVE_ITEM
// record. `StartMoveItem` (Tomb_NextGeneration.dll 0x1009a173, the arm at
// 0x1009a3f3..0x1009a4f8) does not store the distance at all: it stores
// `frames = distance / speed` (integer division; 1 when speed is 0) and a
// per-frame step of +/-speed, and the per-frame case for the record type
// (0x10051c22, dispatched from the table at 0x10052a4e) adds that step to one
// axis for that many frames and stops. So a record whose distance is not a
// multiple of its speed travels floor(distance / speed) * speed - which the
// script manual warns about under PARAM_MOVE_ITEM's Speed field ("otherwise
// there will be an error in the compute for the final distance"). It is not a
// rounding detail: Kitten Adventure's shot-palm coconut (log 443, distance
// 3405 at speed 190) lands 27 units ABOVE its floor in TRNG, 3230 units down,
// and a mover that ran the full 3405 buried it 148 units under the ground.
// 54 of Mists of Avalon's 115 records are 12-16 units short the same way.
static int32_t NGSimpleMoverTravel(const NG_MOVE_ITEM *move_item) {
	if (move_item->speed == 0) {
		return 0;
	}
	return (int32_t)(move_item->distance / move_item->speed) * (int32_t)move_item->speed;
}

bool static_move_static_with_data_in_x_parameter_list(uint8_t move_param_id_lower, uint8_t move_param_id_upper) {
	uint16_t move_param_id = ((int16_t)move_param_id_upper << 8) | (int16_t)move_param_id_lower;

	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: gc=%u flipeffect 166 move-record %d\n",
		        (uint32_t)GlobalCounter, move_param_id);
		fflush(stderr);
	}

	if (move_param_id >= MAX_NG_MOVE_ITEMS)
		return false;

	bool is_valid = false;

	NG_MOVE_ITEM *move_item = &current_move_items[move_param_id];
	if (NGScriptRecordMissing(move_item->defined, 166, "PARAM_MOVE_ITEM", move_param_id))
		return false;

	NGDebugOverrideMoveRecord(move_param_id, move_item);   // T4P_DEBUG_MOVE_RECORD (log 1141; statics 1142)
	int32_t direction = move_item->direction & 0xff;
	int32_t script_static = move_item->index_item;
	int32_t travel = NGSimpleMoverTravel(move_item);

	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		GAME_VECTOR gv = NGGetGameVectorForStatic((uint16_t)script_static);
		fprintf(stderr, "STATICMOVE: record %d -> static %d flags=%#06x dir=%d dist=%d (travels %d) speed=%d at room=%d (%d,%d,%d)\n",
		        move_param_id, script_static, move_item->flags, direction,
		        move_item->distance, travel, move_item->speed, gv.room_number, gv.x, gv.y, gv.z);
		fflush(stderr);
	}

	// The record must name a static this level has. TRNG's StartMoveItem
	// (0x1009a1fb, static branch) reads the room and mesh straight out of its
	// static table with no test at all, so an unassigned id there is a record
	// built on room -1 - nothing an author can rely on. Here it used to arm the
	// mover anyway: the vertical lane indexed the 8192-entry state array with
	// whatever `index_item` held (0xffff = IGNORE included), and the tick then
	// played the move's sounds and fired its triggers at (0, 0, 0) in an
	// unwritten room number.
	{
		int32_t resolved_room = -1;
		if (script_static >= NG_STATIC_ID_TABLE_SIZE || !NGResolveStaticMesh((uint32_t)script_static, &resolved_room)) {
			NGLog(NG_LOG_TYPE_ERROR, "flipeffect 166: move record %d names static %d, which this level does not have - not moved",
			      (int32_t)move_param_id, script_static);
			return false;
		}
	}

	// TRNG's choice of mover, as for an item (CreaMoveItem; log 1142): a speed
	// profile, a gravity on DIR_UP / DIR_DOWN or a direction relative to the
	// static's own facing runs on the profile mover, from the static's own
	// position and facing.
	// The move keeps its own sounds and trigger flags (log 1143: several can run
	// on one static, and beside the simple lanes, whose sounds stay theirs).
	// False = nothing armed: the same move already running (TRNG's error
	// corrected, see NGProfileMoveRefused), no free slot, or a record the mover
	// cannot run - each logged or traced there.
	if (NGItemMovementNeedsProfileMover(move_item->flags, move_item->direction))
		return NGStartStaticProfileMovement((uint32_t)script_static, move_item, move_param_id);

	// The simple mover reads four flags - the loop, the end trigger and the two
	// "while moving" triggers - and TRNG's ignores the rest here (log 1142): a
	// gravity on a compass direction, FMOV_WAIT_STAND_ON_FLOOR, the actor flags
	// (read for items only) and FMOV_IGNORE_FLOOR_COLLISION. Refusing that last one
	// left Another Bloody Christmas' pushed-aside pool table (record 2, static 479,
	// flags 0x40) frozen in place over its trap door; until 1142 the others were
	// still refused, with an "unimplemented" line. No installed record has them.

	switch (direction) {
		case DIR_NORTH: {
			int16_t current_angle = (int16_t)0xC000;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				current_angle += (int16_t)0x8000;
			}
			// StartMoveItem's rule, not "idle": a move in another direction
			// runs beside this one (see NGArmStaticHorizontalMove).
			if (NGArmStaticHorizontalMove(script_static, (int16_t)current_angle, travel,
			                              (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0,
			                              move_item->speed)) {
				is_valid = true;
			}
			break;
		}
		case DIR_EAST: {
			int16_t current_angle = 0x0000;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				current_angle += (int16_t)0x8000;
			}
			// StartMoveItem's rule, not "idle": a move in another direction
			// runs beside this one (see NGArmStaticHorizontalMove).
			if (NGArmStaticHorizontalMove(script_static, (int16_t)current_angle, travel,
			                              (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0,
			                              move_item->speed)) {
				is_valid = true;
			}
			break;
		}
		case DIR_SOUTH: {
			int16_t current_angle = 0x4000;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				current_angle += (int16_t)0x8000;
			}
			// StartMoveItem's rule, not "idle": a move in another direction
			// runs beside this one (see NGArmStaticHorizontalMove).
			if (NGArmStaticHorizontalMove(script_static, (int16_t)current_angle, travel,
			                              (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0,
			                              move_item->speed)) {
				is_valid = true;
			}
			break;
		}
		case DIR_WEST: {
			int16_t current_angle = (int16_t)0x8000;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				current_angle += (int16_t)0x8000;
			}
			// StartMoveItem's rule, not "idle": a move in another direction
			// runs beside this one (see NGArmStaticHorizontalMove).
			if (NGArmStaticHorizontalMove(script_static, (int16_t)current_angle, travel,
			                              (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0,
			                              move_item->speed)) {
				is_valid = true;
			}
			break;
		}
		case DIR_UP:
		case DIR_DOWN: {
			// StartMoveItem's rule here too, not "idle" (review round 2,
			// entry 14): a move the other way runs beside this one - see
			// NGArmStaticVerticalMove. World y grows downward, so UP moves by
			// negative units.
			int32_t direction_sign = (direction == DIR_UP) ? -1 : 1;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				direction_sign = -direction_sign;
			}
			if (NGArmStaticVerticalMove(script_static, direction_sign * travel,
			                            move_item->flags != 0xffff && (move_item->flags & FMOV_INFINITE_LOOP) != 0,
			                            direction_sign * move_item->speed)) {
				is_valid = true;
			}
			break;
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "static_move_static_with_data_in_x_parameter_list: unimplemented direction 0x%04x", move_item->direction);
			break;
		}
	}

	if (is_valid) {
		// TRNG's progressive record for a static move is built AROUND the
		// PARAM_MOVE_ITEM id rather than around the parameters we just copied
		// into the lanes, so keep the id for the savegame (log 615).
		NGSetStaticMoveParamId((uint32_t)script_static, move_param_id);

		NGSetStaticMovementInProgressSound(script_static, move_item->moving_sound);
		NGSetStaticMovementFinishedSound(script_static, move_item->final_sound);

		if (move_item->flags & FMOV_HEAVY_AT_END) {
			NGSetStaticMovementTriggerHeavyAtEnd(script_static, true);
		} else {
			NGSetStaticMovementTriggerHeavyAtEnd(script_static, false);
		}

		if (move_item->flags & FMOV_TRIGGERS_ALL) {
			NGSetStaticMovementTriggerNormalWhenMoving(script_static, true);
		} else {
			NGSetStaticMovementTriggerNormalWhenMoving(script_static, false);
		}

		if (move_item->flags & FMOV_HEAVY_ALL) {
			NGSetStaticMovementTriggerHeavyWhenMoving(script_static, true);
		} else {
			NGSetStaticMovementTriggerHeavyWhenMoving(script_static, false);
		}
	}

	return true;
}

// NGLE - 167
bool moveable_move_moveable_with_data_in_x_parameter_list(uint8_t move_param_id_lower, uint8_t move_param_id_upper) {
	uint16_t move_param_id = ((int16_t)move_param_id_upper << 8) | (int16_t)move_param_id_lower;

	if (move_param_id >= MAX_NG_MOVE_ITEMS)
		return false;

	bool is_valid = false;

	NG_MOVE_ITEM *move_item = &current_move_items[move_param_id];
	if (NGScriptRecordMissing(move_item->defined, 167, "PARAM_MOVE_ITEM", move_param_id))
		return false;

	NGDebugOverrideMoveRecord(move_param_id, move_item);   // T4P_DEBUG_MOVE_RECORD (log 1141)

	int32_t direction = move_item->direction & 0xff;
	int32_t travel = NGSimpleMoverTravel(move_item);
	int32_t script_item = -1;
	if (move_item->flags & (FMOV_USE_LEADING_ACTOR_INDEX | FMOV_USE_EXTRA_ACTOR_INDEX)) {
		// The actor flags (log 1142; StartMoveItem 0x1009a23f / 0x1009a27a in
		// 1.3.0.7): the move takes the leading (0x10) or extra (0x20) actor of NG
		// action 87 instead of the record's item - the extra one when both are
		// set. A role unset ends it with the DLL's own line. No installed record.
		if (move_item->flags & FMOV_USE_LEADING_ACTOR_INDEX) {
			script_item = NGCutsceneActorItem(0);
			if (script_item == NO_ITEM) {
				NGLog(NG_LOG_TYPE_ERROR, "ERROR: index of Leading Actor not valid (-1)");
				return false;
			}
		}
		if (move_item->flags & FMOV_USE_EXTRA_ACTOR_INDEX) {
			script_item = NGCutsceneActorItem(1);
			if (script_item == NO_ITEM) {
				NGLog(NG_LOG_TYPE_ERROR, "ERROR: index of Extra Actor not valid (-1)");
				return false;
			}
		}
	} else {
		script_item = NGScriptItemIndex(move_item->index_item);
		if (script_item == -1) {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid script ID!");
			return false;
		}
	}

	// TRNG picks its mover from the record, not from a flag whitelist: a
	// gravity/speed PROFILE, or a direction relative to the item's own facing,
	// goes to the second integrator (see NGStartItemProfileMovement). The two
	// TRBiohazard level7 records - flags 0x0480, FMOV_APPLE_GRAVITY plus
	// FMOV_WAIT_STAND_ON_FLOOR, direction DIR_TURNING_LEFT_45 - land there.
	// The move keeps its own sounds and trigger flags (log 1143: several can run
	// on one item, and beside the simple lanes, whose sounds stay theirs). False
	// = nothing armed: the same move already running (TRNG's error corrected,
	// see NGProfileMoveRefused), no free slot, or a record the mover cannot run -
	// each logged or traced there.
	if (NGItemMovementNeedsProfileMover(move_item->flags, move_item->direction)) {
		if (!NGStartItemProfileMovement((uint32_t)script_item, move_item, move_param_id))
			return false;
		NGAddItemMoved(script_item);
		return true;
	}

	// Nothing is refused here any more (log 1142): of the flags the simple mover
	// reads four (loop, end trigger, the two "while moving" triggers); the actor
	// flags were taken above; a speed profile went to the profile mover; and a
	// gravity on a compass direction, FMOV_WAIT_STAND_ON_FLOOR and
	// FMOV_IGNORE_FLOOR_COLLISION leave a record here, where TRNG ignores them
	// (WAIT_STAND is read by the profile mover alone, 0x10051faf). Until 1142 a gravity and the actor flags were refused with an
	// "unimplemented" line. No installed record has either.

	switch (direction) {
		case DIR_NORTH: {
			{
				int16_t current_angle = (int16_t)0xC000;
				if (move_item->direction & DIR_INVERT_DIRECTION) {
					current_angle += (int16_t)0x8000;
				}
				if (NGArmItemHorizontalMove(script_item, (int16_t)current_angle, travel,
				                            (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0, move_item->speed,
				                            NG_MOVE_ARM_SAME_DIRECTION)) {
					is_valid = true;
				}
			}
			break;
		}
		case DIR_EAST: {
			{
				int16_t current_angle = (int16_t)0x0000;
				if (move_item->direction & DIR_INVERT_DIRECTION) {
					current_angle += (int16_t)0x8000;
				}
				if (NGArmItemHorizontalMove(script_item, (int16_t)current_angle, travel,
				                            (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0, move_item->speed,
				                            NG_MOVE_ARM_SAME_DIRECTION)) {
					is_valid = true;
				}
			}
			break;
		}
		case DIR_SOUTH: {
			{
				int16_t current_angle = (int16_t)0x4000;
				if (move_item->direction & DIR_INVERT_DIRECTION) {
					current_angle += (int16_t)0x8000;
				}
				if (NGArmItemHorizontalMove(script_item, (int16_t)current_angle, travel,
				                            (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0, move_item->speed,
				                            NG_MOVE_ARM_SAME_DIRECTION)) {
					is_valid = true;
				}
			}
			break;
		}
		case DIR_WEST: {
			{
				int16_t current_angle = (int16_t)0x8000;
				if (move_item->direction & DIR_INVERT_DIRECTION) {
					current_angle += (int16_t)0x8000;
				}
				if (NGArmItemHorizontalMove(script_item, (int16_t)current_angle, travel,
				                            (move_item->flags & FMOV_INFINITE_LOOP) ? travel : 0, move_item->speed,
				                            NG_MOVE_ARM_SAME_DIRECTION)) {
					is_valid = true;
				}
			}
			break;
		}
		case DIR_UP:
		case DIR_DOWN: {
			// StartMoveItem's rule here too, not "idle" (review round 2,
			// entry 14): a move the other way runs beside this one - see
			// NGArmItemVerticalParamMove, which also signs a looping move's
			// return leg (a loop that STARTED downward used to get a return
			// leg of the wrong sign and climb without end). World y grows
			// downward, so UP moves by negative units.
			int32_t direction_sign = (direction == DIR_UP) ? -1 : 1;
			if (move_item->direction & DIR_INVERT_DIRECTION) {
				direction_sign = -direction_sign;
			}
			if (NGArmItemVerticalParamMove(script_item, direction_sign * travel,
			                               (move_item->flags & FMOV_INFINITE_LOOP) != 0,
			                               direction_sign * move_item->speed)) {
				NGDebugTraceItemMovement("arm-script", script_item);
				is_valid = true;
			}
			break;
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "moveable_move_moveable_with_data_in_x_parameter_list: unimplemented direction 0x%04x", move_item->direction);
			break;
		}
	}

	if (is_valid) {
		// Register the item as moved, exactly as every move ACTION does. Without
		// this the savegame keeps the movement (chunk 0x8445, which enumerates by
		// movement state) but NOT the position (chunk 0x8006, which enumerates
		// this list), and slots like BRIDGE_* have no `save_position` to fall back
		// on - so on reload the item snaps to its authored height and carries on
		// mid-leg from there. That position/movement desync is precisely what
		// stranded Movement At The Monastery's lift 1216 units up (entry 242); it
		// happened there through a build that had no 0x8445 at all, but this path
		// could cause it live for any object driven only by a `MoveItem=` record.
		NGAddItemMoved(script_item);

		NGSetItemMovementInProgressSound(script_item, move_item->moving_sound);
		NGSetItemMovementFinishedSound(script_item, move_item->final_sound);

		if (move_item->flags & FMOV_HEAVY_AT_END) {
			NGSetItemMovementTriggerHeavyAtEnd(script_item, true);
		} else {
			NGSetItemMovementTriggerHeavyAtEnd(script_item, false);
		}

		if (move_item->flags & FMOV_TRIGGERS_ALL) {
			NGSetItemMovementTriggerNormalWhenMoving(script_item, true);
		} else {
			NGSetItemMovementTriggerNormalWhenMoving(script_item, false);
		}

		if (move_item->flags & FMOV_HEAVY_ALL) {
			NGSetItemMovementTriggerHeavyWhenMoving(script_item, true);
		} else {
			NGSetItemMovementTriggerHeavyWhenMoving(script_item, false);
		}

		NGSetItemMovementIgnoreFloorCollision(script_item, (move_item->flags & FMOV_IGNORE_FLOOR_COLLISION) != 0);
	}

	return true;
}

// NGLE - 168
bool sound_play_sound_single_playback_of_global_sound_map(uint8_t lower_sample_id, uint8_t upper_sample_id) {
	int32_t indexed_sound_sample = (int32_t)lower_sample_id | ((int32_t)(upper_sample_id) << 8 & 0xff00);

	// SoundEffect indexes sample_lut[] with this and WRITES -2 into it for a
	// missing sample; the id is 16 bits wide (same bound as flipeffects 70/71).
	if (!sample_lut || indexed_sound_sample >= sample_lut_size) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 168: this level has no sound sample %d.", indexed_sound_sample);
		return true;
	}

	SoundEffect(indexed_sound_sample, NULL, SFX_ALWAYS);
	return true;
}

// NGLE - 169, 170, 171 - transcribed from Tomb_NextGeneration.dll.
//
// All three call one helper (0x100552ec, reached through the thunk at
// 0x10002edc) as f(anim, slot, set_goal_state):
//
//   frame_number      = anim->frame_base
//   if (slot == 0) {                      // 0 means Lara
//       current_anim_state = anim->current_anim_state;
//       if (set_goal_state) goal_anim_state = current_anim_state;
//   }
//   speed             = anim->velocity
//   anim_number       = anim
//
// 169 passes set_goal_state = 0, 170 passes 1, 171 passes 0 and then writes
// state 69 over the current state. So the "preserve" in 169's name is about
// the GOAL state, not the current one - it sets the current state either way.
//
// **Leaving the goal state stale is not cosmetic.** It is what the animation
// dispatcher steers by: TRBiohazard's springboard forces Lara into a jump
// animation (170, anim 464, whose ACMD_JUMPVEL launches her at fallspeed
// -190). She triggers it from a standing start, so goal_anim_state was still
// AS_STOP - and eleven frames into the ascent the jump chain reached an
// animation offering a "-> AS_STOP" change, took it because the goal still
// said so, and played a LANDING in mid-air. Her rise was cut off at
// fallspeed -46 with a third of the climb left, which is exactly the height
// she needed to reach the ledge.
bool lara_force_x_animation_for_lara_preserve_state_id(uint8_t lower_anim_id, uint8_t upper_anim_id) {
	int32_t animation_index = (int32_t)lower_anim_id | ((int32_t)(upper_anim_id) << 8 & 0xff00);

	int32_t animation_index_offset = objects[T4PlusGetLaraSlotID()].anim_index + animation_index;

	NGSetItemAnimation(lara.item_number, animation_index_offset, true, false, true, false);

	return true;
}

// NGLE - 170
bool lara_force_x_animation_for_lara_set_new_state_id(uint8_t lower_anim_id, uint8_t upper_anim_id) {
	int32_t animation_index = (int32_t)lower_anim_id | ((int32_t)(upper_anim_id) << 8 & 0xff00);
	int32_t animation_index_offset = objects[T4PlusGetLaraSlotID()].anim_index + animation_index;

	NGSetItemAnimation(lara.item_number, animation_index_offset, true, true, true, false);

	return true;
}

// NGLE - 171
bool lara_force_x_animation_for_lara_set_neutral_state_id(uint8_t lower_anim_id, uint8_t upper_anim_id) {
	int32_t animation_index = (int32_t)lower_anim_id | ((int32_t)(upper_anim_id) << 8 & 0xff00);
	int32_t animation_index_offset = objects[T4PlusGetLaraSlotID()].anim_index + animation_index;

	NGSetItemAnimation(lara.item_number, animation_index_offset, true, false, true, false);
	ITEM_INFO* item = T4PlusGetItemInfoForID(lara.item_number);
	if (item) {
		item->current_anim_state = 69;
	}

	return true;
}


// NGLE - 180
bool static_explode(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	// TRNG 1.3.0.7 0x100a1763, read in log 951 (until then the port had the dry
	// half only, ShatterObject's last argument 0, and its own sound and bounce):
	//   * a static already gone (Flags bit 0 clear) - nothing;
	//   * Lara's water status (the SDK's pLaraLocationFlags, StrGlobAddress
	//     +0x58: LLF_GROUND 0 ...) 0: TriggerExplosionSparks (0x434480) once
	//     with -2 and three times with -1; any other - Lara in water, on it or
	//     wading, wherever the static is - TriggerUnderwaterExplosion (0x42B080)
	//     on a stand-in item carrying the static's position and room;
	//   * ShatterObject (0x432F00) with NoXZVel -2, bit 0 cleared, the static
	//     queued on the smashed list, OCBS_SALVARE (2) set as flipeffects
	//     181-188 do;
	//   * tomb4's ExplosionFX (0x437270): the sound, camera.bounce -75 and
	//     `flipeffect = -1`.
	if (mesh && (mesh->Flags & 1)) {
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NG_F180: gc=%u static %u room %d at (%d,%d,%d) lara water_status %d -> %s\n",
			        (uint32_t)GlobalCounter, (uint32_t)static_id, room_number, mesh->x, mesh->y, mesh->z,
			        (int32_t)lara.water_status, lara.water_status == LW_ABOVE_WATER ? "sparks" : "underwater explosion");
			fflush(stderr);
		}
		if (lara.water_status == LW_ABOVE_WATER) {
			TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -2, 0, room_number);
			for (int32_t i = 0; i < 3; i++)
				TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -1, 0, room_number);
		} else {
			ITEM_INFO stand_in;
			memset(&stand_in, 0, sizeof(stand_in));
			stand_in.pos.x_pos = mesh->x;
			stand_in.pos.y_pos = mesh->y;
			stand_in.pos.z_pos = mesh->z;
			stand_in.room_number = (int16_t)room_number;
			TriggerUnderwaterExplosion(&stand_in, 0);
		}

		ShatterObject(0, mesh, 128, (int16_t)room_number, -2);
		mesh->Flags &= ~1;

		// The list holds 16 and is drained once a frame; a script can shatter
		// more than that in one frame, the stock callers cannot (TRNG does not
		// test, the port does). Queued: ControlPhase's drain runs the sector's
		// heavy triggers once. Only when the list is full are they run here
		// instead (log 819 - they used to run in both places).
		const bool shatter_queued = SmashedMeshCount < 16;
		if (shatter_queued) {
			SmashedMeshRoom[SmashedMeshCount] = room_number;
			SmashedMesh[SmashedMeshCount] = mesh;
			SmashedMeshCount++;
		}
		mesh->Flags |= 2;   // OCBS_SALVARE

		if (!shatter_queued)
			NGShatterFireHeavyTriggers(mesh->x, mesh->y, mesh->z, (int16_t)room_number);

		ExplosionFX(nullptr);
	}

	return true;
}


// Flipeffects 181..188, "Statics. <Explosion|Poison|Damage|Burning>. Set/Remove
// <attribute> for <&>static". Each pair is ONE handler in the DLL (1.3.0.7:
// 181/182 at 0x100a19b8, 183/184 at 0x100a1a7b, ...) that ORs OCBS_SALVARE (2,
// "save this static's flags") into the static's flags word, then sets the
// attribute bit for the odd number and clears it for the even one. The bits
// are the SDK's OCBS_ static OCB flags, so a static made explosive by trigger
// is indistinguishable from one authored so - the collision code in
// collide.cpp reads the same word.
static bool static_set_attribute(uint8_t static_id_lower, uint8_t static_id_upper, uint16_t bit, bool set, const char *who) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;
	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: static id %u resolves to no static mesh", who, static_id);
		return true;
	}
	mesh->Flags |= 2;   // OCBS_SALVARE
	if (set) {
		mesh->Flags |= bit;
	} else {
		mesh->Flags &= (int16_t)~bit;
	}
	return true;
}

// NGLE - 189
bool static_visibility_set_as_invisible(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		// Once per id: TR Requiem's Inferno fires this every frame at NGLE
		// static 1026, a hole in an otherwise dense id run in the level's
		// 0x8021 table - a static the author deleted after wiring the
		// trigger. Nothing to hide on either engine.
		static uint16_t reported[16];
		static int32_t reported_count = 0;
		bool seen = false;
		for (int32_t i = 0; i < reported_count; i++) if (reported[i] == static_id) seen = true;
		if (!seen) {
			if (reported_count < 16) reported[reported_count++] = static_id;
			NGLog(NG_LOG_TYPE_ERROR, "static_visibility_set_as_invisible: static id %u resolves to no static mesh (reported once)", static_id);
		}
		return true;
	}

	// Bit 0 = visible. Bit 1 additionally records "driven by a script
	// flipeffect rather than by the player", which is what lets
	// AkyVMix01's condition 216 tell a shot-out static (mode 0, tests
	// bits 0 AND 1 clear) from one the script hid itself (mode 2).
	// Without setting it, a script that reacts to a shot static by
	// hiding it stays true forever and re-runs its whole reaction
	// every frame - see trng_akyvmix.h. Matches TRNG's shared 189/190
	// handler (DLL 0x100a1ccc), which sets bit 1 unconditionally.
	mesh->Flags &= ~1;
	mesh->Flags |= 2;

	return true;
}

// NGLE - 190
bool static_visibility_render_newly_visible(uint8_t static_id_lower, uint8_t static_id_upper) {
	uint16_t static_id = ((int16_t)static_id_upper << 8) | (int16_t)static_id_lower;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (!mesh) {
		NGLog(NG_LOG_TYPE_ERROR, "static_visibility_render_newly_visible: static id %u resolves to no static mesh", static_id);
		return true;
	}

	if (T4PDebugShatterEnabled()) {
		fprintf(stderr, "SHATTERSHOW: flip190 ngle_static=%u -> room=%d mesh=%d static=%d flags=0x%04x\n",
		        static_id, room_number, (int32_t)(mesh - room[room_number].mesh), mesh->static_number, (uint16_t)mesh->Flags);
		fflush(stderr);
	}
	// Bit 1 is NOT cleared here. TRNG's flipeffects 189 and 190 share
	// one handler (Tomb_NextGeneration.dll 0x100a1ccc) which does an
	// unconditional `or [mesh+0x10], 2` BEFORE branching on the
	// flipeffect number, and only then sets bit 0 for 190 / clears it
	// for 189. So bit 1 means "this static has been driven by a script
	// flipeffect at least once", not "is currently hidden" - it is
	// sticky, and AkyVMix01 condition 216 mode 2 stays true after a
	// static is shown again. Clearing it here made mode 2 go false and
	// mode 0 ("shot out by the player") go true for a static the script
	// had merely restored.
	mesh->Flags |= 1;
	mesh->Flags |= 2;

	return true;
}

// NGLE - 193
bool play_track_on_channel_with_restore(uint8_t track_id, uint8_t channel_id) {
	if (channel_id > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 193: audio channel %u does not exist", channel_id);
		return true;
	}
	NGNoteStandbyCdPlay(channel_id);
	// Until log 1053 the music engine's own "put the old track back" did this: it knew a
	// LOOPING track only, began it from the start, lost it when a second 193 came before
	// the first was over - and with every save made while the line played.
	NGPlayCdWithRestore(track_id, channel_id);
	return true;
}

// NGLE - 199
bool lara_light_or_put_out_torch_in_laras_hand(uint8_t light_torch, uint8_t _unused) {
	lara.LitTorch = light_torch;
	return true;
}

// NGLE - 200
bool lara_give_or_remove_torch_to_or_from_hand_of_lara(uint8_t give_torch, uint8_t _unused) {
	if (give_torch) {
		if (lara.gun_type != WEAPON_TORCH) {
			lara.request_gun_type = WEAPON_TORCH;
			lara.gun_type = WEAPON_TORCH;
			lara.flare_control_left = 1;
			lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index;
			lara.gun_status = LG_READY;
			lara.left_arm.lock = 0;
			lara.left_arm.frame_number = 0;
			lara.left_arm.frame_base = anims[objects[TORCH_ANIM].anim_index].frame_ptr;
			lara.mesh_ptrs[LM_LHAND] = meshes[objects[TORCH_ANIM].mesh_index + LM_LHAND * 2];
		}
	} else {
		if (lara.gun_type == WEAPON_TORCH) {
			lara.flare_control_left = 0;
			lara.LitTorch = 0;
			lara.left_arm.lock = 0;
			lara.gun_type = WEAPON_NONE;
			lara.request_gun_type = WEAPON_NONE;
			lara.gun_status = LG_NO_ARMS;
			lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
		}
	}
	return true;
}

// NGLE - 231
bool variables_add_value_to_x_variable(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_ADD, variable, value);
	return true;
}

// NGLE - 232
bool variables_set_x_variable_to_value(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_SET, variable, value);

	// TEMP DEBUG (Movement At The Monastery strength-upgrade repro): confirm
	// exactly which variable gets set to what, and the resulting
	// ng_global_delta (variable index 8 = Global Delta Byte 1 - a strong
	// candidate for the strength-level variable, given trigger group 151's
	// condition entries reference the same index 8).
	if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
		fprintf(stderr, "VARIABLES_SET: variable=%u value=%u -> ng_global_delta=%d ng_global_alfa=%d ng_global_beta=%d\n",
		        variable, value, ng_global_delta, ng_global_alfa, ng_global_beta);
		fflush(stderr);
	}

	return true;
}

// NGLE - 233
bool variables_subtract_value_from_x_variable(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_SUBTRACT, variable, value);
	return true;
}

// NGLE - 234
bool variables_set_in_x_variable_the_bit(uint8_t variable, uint8_t bit) {
	NGNumericOperation(NG_BIT_SET, variable, bit);
	return true;
}

// NGLE - 235
bool variables_clear_in_x_variable_the_bit(uint8_t variable, uint8_t bit) {
	NGNumericOperation(NG_BIT_CLEAR, variable, bit);
	return true;
}

// NGLE - 244
bool variables_copy_to_x_numeric_variable_the_savegame_memory_value(uint8_t variable, uint8_t savegame_value) {
	int32_t value = NGNumericGetSavegameValue(savegame_value);
	NGNumericOperation(NG_SET, variable, value);
	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: flip 244 savegame field %u = %d -> variable %u (now %d)\n",
		        (uint32_t)savegame_value, value, (uint32_t)variable, NGNumericGetVariable(variable));
		fflush(stderr);
	}
	return true;
}

// NGLE - 245
bool variables_copy_from_x_numeric_variable_the_savegame_memory_value(uint8_t numeric_variable, uint8_t savegame_variable) {
	int32_t value = NGNumericGetVariable(numeric_variable);
	NGNumericSetSavegameValue(savegame_variable, value);
	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: flip 245 variable %u = %d -> savegame field %u\n",
		        (uint32_t)numeric_variable, value, (uint32_t)savegame_variable);
		fflush(stderr);
	}
	return true;
}

// NGLE - 246
bool variables_set_in_x_savegame_memory_the_value(uint32_t variable, int32_t value) {
	NGNumericSetSavegameValue(variable, value);
	return true;
}

// NGLE - 247
bool variables_set_in_x_savegame_memory_the_bit(uint32_t variable, uint8_t bit) {
	int32_t value = NGNumericGetSavegameValue(variable);
	value |= (int32_t)(1u << (bit & 31)); // DLL 0x100a3d54: `shl eax,cl`, count modulo 32
	NGNumericSetSavegameValue(variable, value);
	return true;
}

// NGLE - 248
bool variables_clear_in_x_savegame_memory_the_bit(uint32_t variable, uint8_t bit) {
	int32_t value = NGNumericGetSavegameValue(variable);
	value &= ~(int32_t)(1u << (bit & 31));
	NGNumericSetSavegameValue(variable, value);
	return true;
}

// NGLE - 249
bool variables_add_to_x_savegame_memory_the_value(uint32_t variable, int32_t value) {
	int32_t savegame_value = NGNumericGetSavegameValue(variable);
	savegame_value += value;
	NGNumericSetSavegameValue(variable, savegame_value);
	return true;
}

// NGLE - 250
bool variables_subtract_to_x_savegame_memory_the_value(uint32_t variable, int32_t value) {
	int32_t savegame_value = NGNumericGetSavegameValue(variable);
	savegame_value -= value;
	NGNumericSetSavegameValue(variable, savegame_value);
	return true;
}

// NGLE - 251
bool variables_multiply_x_variable_by_value(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_MULTIPLY, variable, value);
	return true;
}

// NGLE - 252
bool variables_set_in_x_numeric_variable_the_negative_value(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_SET, variable, -128 + value);
	return true;
}

// NGLE - 303. NG_Center's own (E) list reads "Random Number between 0 and
// (E)" (manual block <START_EFFECT_303_E_H>), i.e. an inclusive [0, E]
// uniform roll into the <&> numeric variable. The engine's own RNG is used;
// which generator TRNG uses internally does not matter to any consumer, only
// the range does. MatM's teleport crystal is the motivating use: F2 rolls
// [0,14] into variable 11 and TriggerGroup 178 branches on it to fourteen
// LARA_START_POS destinations - with this left as a stub the variable stayed
// 0 and "random" teleportation always chose the first one.
bool variables_generate_in_x_numeric_variable_the_random_number(uint8_t variable, uint8_t max_value) {
	NGNumericOperation(NG_SET, variable, (uint32_t)(GetRandomControl() % ((int32_t)max_value + 1)));
	return true;
}

// NGLE - 253
bool variables_divide_x_variable_by_value(uint8_t variable, uint8_t value) {
	NGNumericOperation(NG_DIVIDE, variable, value);
	return true;
}

// NGLE - 264
bool variables_start_the_x_trng_timer_in_mode(uint8_t set_global_timer, uint8_t countdown_timer) {
	if (set_global_timer) {
		if (countdown_timer) {
			ng_global_timer_frame_increment = -1;
		} else {
			ng_global_timer_frame_increment = 1;
		}
	} else {
		if (countdown_timer) {
			ng_local_timer_frame_increment = -1;
		} else {
			ng_local_timer_frame_increment = 1;
		}
	}

	return true;
}

// NGLE - 265
bool variables_stop_the_x_trng_timer(uint8_t set_global_timer, uint8_t _unused) {
	if (set_global_timer) {
		ng_global_timer_frame_increment = 0;
	} else {
		ng_local_timer_frame_increment = 0;
	}

	return true;
}

// NGLE - 266
bool variables_initialize_the_x_trng_timer_to_seconds(uint8_t set_global_timer, uint8_t seconds) {
	if (set_global_timer)
		ng_global_timer = (int32_t)(seconds) * NG_TICKS_PER_SECOND;
	else
		ng_local_timer = (int32_t)(seconds) * NG_TICKS_PER_SECOND;

	return true;
}

// NGLE - 267: 266 with the seconds taken from Parameters=PARAM_BIG_NUMBERS[(E)]
// (handler 0x100a44c6: <&> 0 = the local timer (variable 0x73), else the global
// one (0x33); `imul edx,edx,0x1e` on the u16 big number). Read from
// Tomb_NextGeneration.dll 1.3.0.7 and Paolone's 1.3.1.0 source, which agree; no
// installed game uses it (log 1185).
bool variables_initialize_the_x_trng_timer_to_big_number_seconds(uint8_t set_global_timer, uint8_t big_number_id) {
	if (big_number_id >= MAX_NG_BIG_NUMBERS) {
		NGLog(NG_LOG_TYPE_ERROR, "variables_initialize_the_x_trng_timer_to_big_number_seconds: big number id %u out of range", (uint32_t)big_number_id);
		return true;
	}
	int32_t seconds = (int32_t)current_big_numbers[big_number_id].big_number;
	if (set_global_timer)
		ng_global_timer = seconds * NG_TICKS_PER_SECOND;
	else
		ng_local_timer = seconds * NG_TICKS_PER_SECOND;

	return true;
}

// NGLE - 268
bool variables_initialize_the_x_trng_timer_to_frame_ticks(uint8_t set_global_timer, uint8_t frame_ticks) {
	if (set_global_timer)
		ng_global_timer = (int32_t)(frame_ticks);
	else
		ng_local_timer = (int32_t)(frame_ticks);

	return true;
}

// NGLE - 269
bool variables_show_x_trng_timer_in_position(uint8_t set_global_timer, uint8_t position) {

	// Positions 8..11 (under the bars) are placed by NGDrawTimer since log 822.
	if (set_global_timer) {
		ng_global_timer_position = (NGTimerPosition)(position);
		ng_global_timer_time_until_hide = -1;
		ng_global_timer_by_flyby = NGFlybyPutsUp();
	} else {
		ng_local_timer_position = (NGTimerPosition)(position);
		ng_local_timer_time_until_hide = -1;
		ng_local_timer_by_flyby = NGFlybyPutsUp();
	}

	return true;
}

// NGLE - 270
bool variables_hide_the_x_trng_timer_in_seconds(uint8_t set_global_timer, uint8_t seconds) {
	if (set_global_timer) {
		if (ng_global_timer_time_until_hide < 0) {
			ng_global_timer_time_until_hide = (int32_t)(seconds) * NG_TICKS_PER_SECOND;
		}
	} else {
		if (ng_local_timer_time_until_hide < 0) {
			ng_local_timer_time_until_hide = (int32_t)(seconds) * NG_TICKS_PER_SECOND;
		}
	}

	return true;
}

// NGLE - 284
bool variables_numeric_invert_the_sign_of_x_numeric_value(uint8_t variable, uint8_t _unused) {
	NGNumericOperation(NG_INVERT_SIGN, variable, NGNumericGetVariable(variable));
	return true;
}

// NGLE - 335
bool variables_set_the_x_inventory_item_as_selected_inventory_memory(uint8_t inventory_item, uint8_t _unused) {
	ng_selected_inventory_item_memory = inventory_item;
	return true;
}

// NGLE - 345
//
// The id is the WHOLE 16-bit parameter word - DLL handler 0x100a5d0f reads the
// dispatcher's untouched copy of it (`[ebp-0xf4]`, saved at 0x1009d2e8 before the
// word is split into its low byte and (E) byte), looks the group up and clears
// bit 0x200 of its flags. So: low byte first, like every other TriggerGroup
// flipeffect here. Until log 709 the two bytes were taken the other way round,
// which turned id 22 into 5632 and id 127 into 32512: the lookup failed, the
// error below was logged and the group was never re-enabled (Easter Gardens'
// TriggerGroup 16 in all five levels, Movement At The Monastery's 124-126).
bool triggergroup_enable_newly_the_oneshot_x_triggergroup_already_performed(uint8_t trigger_group_id_lower, uint8_t trigger_group_id_upper) {
	uint16_t trigger_group_id = (trigger_group_id_upper << 8) | trigger_group_id_lower;
	// The lookup itself rejects an id this level does not define, so the only
	// thing to report here is that there is no such group - not that the id is
	// too large for a table, which is no longer a thing that can happen.
	NG_TRIGGER_GROUP *group = NGGetTriggerGroup(trigger_group_id);
	if (!group) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 345: this level defines no TriggerGroup %u.", trigger_group_id);
		return false;
	}

	group->oneshot_triggered = false;

	return true;
}

// NGLE - 355
bool screen_flash_screen_with_light_color_for_duration(uint8_t flash_color, uint8_t duration) {
	switch (flash_color) {
		case 0: {
			// Red Light
			FlashFadeR = 0xff;
			FlashFadeG = 0x40;
			FlashFadeB = 0x00;
			break;
		}
		case 1: {
			// Orange
			FlashFadeR = 0xff;
			FlashFadeG = 0x80;
			FlashFadeB = 0x00;
			break;
		}
		case 2: {
			// Yellow
			FlashFadeR = 0xff;
			FlashFadeG = 0xc0;
			FlashFadeB = 0x40;
			break;
		}
		case 3: {
			// White
			FlashFadeR = 0xff;
			FlashFadeG = 0xff;
			FlashFadeB = 0xff;
			break;
		}
		case 4: {
			// Green. Blue is 0x0f, not 0x0a - read out of the DLL's own colour
			// tables (0x10168734/0x10168740/0x1016874c, indexed by <&>), which
			// every other entry here already matches exactly.
			FlashFadeR = 0x0a;
			FlashFadeG = 0xe5;
			FlashFadeB = 0x0f;
			break;
		}
		case 5: {
			// Purple
			FlashFadeR = 0xf0;
			FlashFadeG = 0x1d;
			FlashFadeB = 0xd5;
			break;
		}
		case 6: {
			// Light Green
			FlashFadeR = 0x55;
			FlashFadeG = 0xea;
			FlashFadeB = 0x59;
			break;
		}
		case 7: {
			// Blue
			FlashFadeR = 0x23;
			FlashFadeG = 0x27;
			FlashFadeB = 0xe8;
			break;
		}
		case 8: {
			// Azure
			FlashFadeR = 0x4e;
			FlashFadeG = 0xd5;
			FlashFadeB = 0xe1;
			break;
		}
		case 9: {
			// Grey
			FlashFadeR = 0x8c;
			FlashFadeG = 0x8c;
			FlashFadeB = 0x8c;
			break;
		}
		case 10: {
			// Brown
			FlashFadeR = 0x71;
			FlashFadeG = 0x28;
			FlashFadeB = 0x32;
			break;
		}
		default:
			FlashFadeR = 0x00;
			FlashFadeG = 0x00;
			FlashFadeB = 0x00;
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "screen_flash_screen_with_light_color_for_duration: flash colour is out of range!");
			break;
	}

	// (E) goes STRAIGHT into FlashFader, exactly as TRNG does it - its handler
	// (DLL 0x100a64e2) writes the three colour-table bytes and then the raw (E).
	//
	// The (E) list reads 5:Infinite, 10:Fast, 20:Normal, 30:Slow, 40:Very Slow,
	// which looks like a speed code and is not: FlashFader is a countdown the
	// renderer decays by 2 a frame, so the four named speeds (all EVEN) simply
	// last (E)/2 frames, and 5 is "Infinite" because an ODD value skips zero and
	// runs for ever, pulsing as the drawn intensity wraps. Flipeffect 356 is the
	// off switch. Reading (E) as a fade RATE - which this port did briefly -
	// turns the level's rhythmic flash into a solid hold.
	FlashFader = duration;

	if (T4P_GETENV("T4P_DEBUG_FLASH")) {
		fprintf(stderr, "FLASH: flipeffect 355 colour=%d (E)=%d -> FlashFader=%d%s\n",
		        (int32_t)flash_color, (int32_t)duration, (int32_t)FlashFader,
		        (duration & 1) ? "  (odd: pulses until flipeffect 356)" : "");
		fflush(stderr);
	}

	return true;
}

// NGLE - 356. Ends the flash flipeffect 355 started with (E)=5 "Infinite".
// Without this a level that starts one has no way to take it off the screen.
bool screen_remove_infinite_flash_effect() {
	// The DLL's handler is two instructions - it zeroes the counter (0x100a6564)
	// - and that is the whole feature: with FlashFader 0 the renderer stops
	// drawing the overlay, which ends an "Infinite" flash that would otherwise
	// pulse for the rest of the level.
	if (T4P_GETENV("T4P_DEBUG_FLASH")) {
		fprintf(stderr, "FLASH: flipeffect 356 removed the infinite flash (fader was %d)\n", (int32_t)FlashFader);
		fflush(stderr);
	}

	FlashFader = 0;

	return true;
}


// NGLE - 367 (DLL 0x100a6f7a, log 927)
// With a time: ONE write of a bar height far above the black screen's 150 -
// (seconds + 5) * 30 - and 0 as the height to walk to (the write is 32 bits wide
// and covers both words). The exe's UpdateFadeClip then walks it down a step a
// frame: black until the bars part, then the curtain opens. In no save, TRNG's or the exe's,
// and a load clears it only through RenderLoadPic's load-camera branch (0x47E64C) - log 1151.
// Without a time: the black screen stays until flipeffect 368 - a record.
bool camera_show_black_screen_for_seconds_with_final_curtain_effect(uint8_t timer, uint8_t _unused) {
	if (timer) {
		FadeScreenHeight = (int16_t)((timer + 5) * NG_TICKS_PER_SECOND);
		DestFadeScreenHeight = 0;
		if (T4P_GETENV("T4P_DEBUG_CURTAIN")) {
			fprintf(stderr, "CURTAIN: gc=%u flipeffect 367 for %d s - FadeScreenHeight %d, target 0, step %d\n",
			        (uint32_t)GlobalCounter, (int32_t)timer, (int32_t)FadeScreenHeight, (int32_t)FadeClipSpeed);
			fflush(stderr);
		}
	} else {
		NGCurtainStart(NG_CURTAIN_BLACK_HEIGHT, 0xffff);
	}

	return true;
}

// NGLE - 368 (DLL 0x100a6ffa, log 927): remove the black screen's records. The
// bars stand at 150 and walk to 0 - the curtain opens.
bool camera_stop_black_screen_and_open_curtain() {
	NGCurtainStop(true);

	return true;
}

// NGLE - 369 (DLL 0x100a708e)
// Type 0 removes the cinema bars (not a black screen); 1..5 are heights 20, 30,
// 40, 60, 90 and anything above is 10. No time = until removed.
bool camera_set_cinema_effect_type_for_seconds(uint8_t timer, uint8_t extra_timer) {
	if (timer == 0) {
		NGCurtainStop(false);
		return true;
	}

	static const int16_t heights[5] = { 20, 30, 40, 60, 90 };
	const int16_t height = (timer <= 5) ? heights[timer - 1] : 10;
	NGCurtainStart(height, extra_timer ? (uint16_t)(extra_timer * NG_TICKS_PER_SECOND) : 0xffff);

	return true;
}

// NGLE - 371
bool perform_triggergroup_from_script_in_single_execution_mode(uint8_t trigger_group_id_lower, uint8_t trigger_group_id_upper) {
	uint16_t trigger_group_id = (trigger_group_id_upper << 8) | trigger_group_id_lower;
	return NGTriggerGroupFunction(trigger_group_id, TRIGGER_GROUP_EXECUTION_SINGLE);
}

// NGLE - 372
bool perform_triggergroup_from_script_in_multi_execution_mode(uint8_t trigger_group_id_lower, uint8_t trigger_group_id_upper) {
	uint16_t trigger_group_id = (trigger_group_id_upper << 8) | trigger_group_id_lower;
	return NGTriggerGroupFunction(trigger_group_id, TRIGGER_GROUP_EXECUTION_MULTIPLE);
}

// NGLE - 373
bool perform_triggergroup_from_script_in_continuous_mode(uint8_t trigger_group_id_lower, uint8_t trigger_group_id_upper) {
	uint16_t trigger_group_id = (trigger_group_id_upper << 8) | trigger_group_id_lower;
	return NGTriggerGroupFunction(trigger_group_id, TRIGGER_GROUP_EXECUTION_CONTINUOUS);
}

// NGLE - 192: "TriggerGroup. Stop <&>TriggerGroup (it had been enabled in
// continue mode)". The exact counterpart of the continuous start just above -
// that sets the same flag to true - so this is simply the off switch for a
// group left running every frame.
//
// Bound against MAX_NG_TRIGGER_GROUP_ID, the array's own size, not against a
// count-of-groups constant: an id and a table capacity are different limits in
// this codebase and confusing them writes out of bounds silently.
bool stop_continuous_triggergroup(uint8_t trigger_group_id_lower, uint8_t trigger_group_id_upper) {
	uint16_t trigger_group_id = (trigger_group_id_upper << 8) | trigger_group_id_lower;

	if (trigger_group_id >= MAX_NG_TRIGGER_GROUP_ID) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 192: TriggerGroup id %u is out of range!", trigger_group_id);
		return false;
	}

	NGSetTriggerGroupContinuous(trigger_group_id, false);
	return true;
}


// NGLE - 374
bool enable_global_trigger_with_id(uint8_t global_trigger_id_lower, uint8_t global_trigger_id_upper) {
	uint16_t global_trigger_id = (global_trigger_id_upper << 8) | global_trigger_id_lower;
	ng_global_trigger_states[global_trigger_id].is_disabled = false;

	// TEMP DEBUG (Movement At The Monastery grab-point repro): dump exactly
	// what this global trigger checks/does once enabled, since the
	// strength-upgrade organizer enables several of these and one of them
	// may be what makes the swingpole's ledge grabbable.
	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	for (int32_t i = 0; records && i < records->global_trigger_count && T4P_GETENV("T4P_DEBUG_GLOBALTRIGGER_ENABLE"); i++) {
		if (records->global_trigger_table[i].record_id != global_trigger_id)
			continue;
		const NG_GLOBAL_TRIGGER *gt = &records->global_trigger_table[i].record;
		fprintf(stderr, "GLOBAL_TRIGGER_ENABLE: id=%u flags=%#06x type=%u parameter=%d condition_trigger_group=%u perform_trigger_group=%u on_false_trigger_group=%u\n",
		        global_trigger_id, gt->flags, gt->type, gt->parameter, gt->condition_trigger_group, gt->perform_trigger_group, gt->on_false_trigger_group);
		fflush(stderr);
	}

	return true;
}

// NGLE - 375
bool disable_global_trigger_with_id(uint8_t global_trigger_id_lower, uint8_t global_trigger_id_upper) {
	uint16_t global_trigger_id = (global_trigger_id_upper << 8) | global_trigger_id_lower;
	ng_global_trigger_states[global_trigger_id].is_disabled = true;
	return true;
}

// NGLE - 404
bool trigger_secret(uint8_t secret_number, uint8_t _unused) {
	T4PTriggerSecretWide(secret_number); // the DLL's own 16-bit mask (log 810)
	return true;
}

// NGLE - 407
bool set_lara_holsters(uint8_t holster_type, uint8_t _unused) {
	switch (holster_type) {
		case 0x0d: {
			lara.holster = T4PlusGetLaraHolstersSlotID();
			break;
		};
		case 0x0e: {
			lara.holster = T4PlusGetLaraHolstersPistolsSlotID();
			break;
		};
		case 0x10: {
			lara.holster = T4PlusGetLaraHolstersRevolverSlotID();
			break;
		};
		case 0x0f: {
			lara.holster = T4PlusGetLaraHolstersUzisSlotID();
			break;
		};
		case 0x00: {
			lara.holster = T4PlusGetLaraSlotID();
			break;
		};
		default: {
			lara.holster = holster_type;
		}
	}
	return true;
}

// NGLE - 408
//
// TRNG's handler is a single 16-bit store into the SDK's
// StrGlobAddress::pWeaponSelected, which is `lara.last_gun_type` - the weapon
// Lara is *considered to have selected*, not the one in her hands. The chain
// that identifies it: TRNG's engine-pointer table is the SDK's own
// StrGlobAddress, and its neighbours pin the alignment three independent ways -
// pFlagsLaraHands (whose FLH_ constants run 0..4, i.e. gun_status),
// pObjInLaraHandsNow (which another handler tests `== 8`, WEAPON_TORCH) and
// pObjInLaraHandsNext. TREP's own per-weapon commands (`furr_cmd_activate_*`)
// already set `last_gun_type` for exactly this feature, which corroborates it
// from a second patcher.
//
// Deliberately NOT `request_gun_type`: that would make Lara *draw* the weapon.
// Movement At The Monastery calls this right after flipeffect 107 has disabled
// weapons entirely, so drawing would contradict the level's own script.
bool lara_set_current_selected_weapon(uint8_t weapon, uint8_t _unused2) {
	// TRNG stores the value unvalidated, but ours must not: last_gun_type
	// reaches `weapons[]` (9 entries) by way of request_gun_type/gun_type, so
	// an out-of-range value would be an out-of-bounds read rather than a
	// harmless no-op. WEAPON_NONE..WEAPON_TORCH is the whole enum; the corpus
	// only ever passes 1 (pistols) and 6 (crossbow).
	if (weapon > WEAPON_TORCH) {
		NGLog(NG_LOG_TYPE_ERROR, "LARA_SET_CURRENT_SELECTED_WEAPON_FOR_X: weapon %d out of range, ignored", weapon);
		return false;
	}

	lara.last_gun_type = (int16_t)weapon;

	return true;
}

// NGLE - 411
bool lara_set_x_opacity_for_lara_for_seconds(uint8_t opacity, uint8_t seconds) {
	return false;
}

// The #RECHARGE_256# parameter of flipeffects 110 / 111 / 112 as TRNG reads it
// (1.3.0.7 0x10099ee5, log 909): up to 200 the value is the units themselves;
// above, (value - 200) x 10 is a percentage of the bar's maximum (201 = 10 %,
// 210 = the whole bar). 16-bit arithmetic, as there.
int32_t NGRechargeUnits(uint16_t value, uint16_t maximum) {
	if (value <= 200)
		return value;
	const uint16_t percent = (uint16_t)((value - 200) * 10);
	return (int32_t)percent * (int32_t)maximum / 100;
}

// The separators of flipeffects 240, 242 and 243 ((E) 0-4: " ", ", ", ". ",
// ".\n", ".\n\n"; the table at 1.3.0.7 0x10168d4c). TRNG indexes the table
// unchecked, and (E) 5 reads the first separator's bytes as a pointer (0x20)
// - a crash; the port adds no separator then (log 1186).
static void NGAppendBigTextSeparator(int32_t flip_number, uint8_t separator) {
	static const char *separators[5] = { " ", ", ", ". ", ".\n", ".\n\n" };
	if (separator > 4) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: separator %u is not one of TRNG's five (0-4); none added (TRNG would crash)",
		      flip_number, (uint32_t)separator);
		return;
	}
	NGAppendToBigText(separators[separator]);
}

int32_t NGPerformTRNGFlipEffect(uint16_t flip_number, int16_t full_timer, uint32_t flags) {
	// Bytes, as TRNG treats them (and as the action dispatcher already does).
	// These were int8_t until 2026-10-19 (log 686): any handler widening them -
	// a uint16_t string/record id, an int32_t duration - turned 128..255 into
	// a negative number (log 672's tablet pages were one such case).
	uint8_t timer = (uint8_t)(full_timer & 0xff);
	// Seven bits (1.3.0.7 0x1009d2ef: `(Timer >> 8) & 0x7f`): bit 15 of a floor trigger's word
	// ends its list. A TriggerGroup's step can carry it too - by hand, the editor offers 0..127
	// - and no table of TRNG's has an id that high, so the ids below are built without it.
	uint8_t extra_timer = (uint8_t)((full_timer >> 8) & 0x7f);

	int32_t repeat_type = 1;

	// TEMP DEBUG (Movement At The Monastery book-cutscene repro): trace
	// every NG flipeffect dispatch, since NGLog's "unimplemented" messages
	// are silently discarded in this build (Log() is a no-op unless DO_LOG
	// is defined at compile time).
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NGFLIPEFFECT: number=%u timer=%d extra_timer=%d flags=%#x\n", flip_number, timer, extra_timer, flags);
		fflush(stderr);
	}

	switch (flip_number) {
		case INVENTORY_REMOVE_INVENTORY_ITEM: {
			inventory_remove_inventory_item(timer, extra_timer);
			break;
		}
		case INVENTORY_INCREASE_INVENTORY_ITEMS_BY_ONE_IN_X_WAY: {
			inventory_increase_inventory_items_by_one_in_x_way(timer, extra_timer);
			break;
		}
		case INVENTORY_DECREASE_INVENTORY_ITEMS_BY_ONE: {
			inventory_decrease_inventory_items_by_one_in_x_way(timer, extra_timer);
			break;
		}
		case INVENTORY_SET_INVENTORY_ITEMS: {
			inventory_set_inventory_items(timer, extra_timer);
			break;
		}
		case KEYBOARD_DISABLE_INPUT_FOR_TIME: {
			disable_input_for_time(timer, extra_timer);
			break;
		}
		case KEYBOARD_ENABLE_INPUT: {
			keyboard_enable_input(timer, extra_timer);
			break;
		}
		case KEYBOARD_SIMULATE_RECEIVEMENT_OF_KEYBOARD_COMMAND: {
			keyboard_simulate_receivement_of_keyboard_command(timer, extra_timer);
			break;
		}
		case SCREEN_HIDE_SCREEN_FOR_X_TIME_IN_WAY: {
			hide_screen_for_time(timer, extra_timer == 0);
			break;
		}
		case SCREEN_SHOW_SCREEN: {
			show_screen();
			break;
		}
		case ANIMATED_TEXTURES_STOP_ANIMATION_RANGE: {
			NGStopAnimatedTextureRange(timer, true);
			break;
		}
		case ANIMATED_TEXTURES_RESTART_ANIMATION_RANGE: {
			NGStopAnimatedTextureRange(timer, false);
			break;
		}
		case ANIMATED_TEXTURES_SET_THE_FRAME_OF_TEXTURE_OF_FIRST_P_RANGE: {
			NGSetPRangeFrame(0, timer, extra_timer);
			break;
		}
		case ANIMATED_TEXTURES_SET_THE_FRAME_OF_TEXTURE_OF_SECOND_P_RANGE: {
			NGSetPRangeFrame(1, timer, extra_timer);
			break;
		}
		case ANIMATED_TEXTURES_INVERT_SCROLL_DIRECTION: {
			NGInvertAnimatedTextureRange(timer);
			break;
		}
		case WEATHER_FOG_ENABLE_VOLUMETRIC_FX: {
			NGSetVolumetricFX(true);
			break;
		}
		case WEATHER_FOG_DISABLE_VOLUMETRIC_FX: {
			NGSetVolumetricFX(false);
			break;
		}
		case KILL_AND_OR_SET_LARA_ON_FIRE: {
			kill_and_or_set_lara_on_fire(timer, extra_timer);
			break;
		}
		case TEXT_PRINT_NGEXTRA_STRING_ON_SCREEN_FOR_X_SECONDS: {
			print_ngextra_x_string_on_screen_for_e_seconds((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case TEXT_PRINT_STANDARD_STRING_ON_SCREEN_FOR_X_SECONDS: {
			print_standard_x_string_on_screen_for_e_seconds(timer, extra_timer);
			break;
		}
		case TEXT_SET_COLOR_AND_POSITION_FOR_NEXT_PRINT_STRING_FLIPEFFECT: {
			// <&> = CL_ colour 1-8, (E) = FT_ alignment preset 1-11, either of
			// them 0 meaning "leave unchanged". See NG_PRINT_STYLE.
			NGSetNextPrintStyle((uint16_t)timer, (uint16_t)extra_timer);
			break;
		}
		case TEXT_ERASE_ALL_STRINGS_SHOWED_WITH_PRINT_STRING_EFFECT: {
			NGEraseAllPrintStrings();
			break;
		}
		case PLAY_CD_TRACK_ON_CHANNEL_1: {
			play_cd_track_channel_1(timer, extra_timer);
			break;
		}
		case STOP_ALL_CD_TRACKS: {
			stop_all_cd_tracks(timer, extra_timer);
			break;
		}
		case PLAY_SOUND_FROM_FIRST_GROUP: {
			play_sound_from_first_group(timer, extra_timer);
			break;
		}
		case PLAY_SOUND_FROM_SECOND_GROUP: {
			play_sound_from_second_group(timer, extra_timer);
			break;
		}
		case STOP_SOUND_FROM_FIRST_GROUP: {
			stop_sound_from_first_group(timer, extra_timer);
			break;
		}
		case STOP_SOUND_FROM_SECOND_GROUP: {
			stop_sound_from_second_group(timer, extra_timer);
			break;
		}
		case STOP_ALL_SOUND_SAMPLES: {
			stop_all_sound_samples(timer, extra_timer);
			break;
		}
		case TEXT_SET_BLINK_STATUS_AND_SPEED: {
			// 1.3.0.7 0x1009e048: <&> sets or clears the print block's blink
			// bit - which only the prints with the current settings made
			// after it copy - and (E) is the one blink speed, any value (the
			// manual's list is powers of two, 1 max speed .. 64 very slow).
			// Not a master switch over every blinking line (log 1221).
			NGSetTextBlink(timer != 0, (uint8_t)extra_timer);
			break;
		}
		case TEXT_RESET_ALL_TEXT_FORMATTING_SETTINGS_WITH_DEFAULT_VALUES: {
			NGResetPrintFormat();
			break;
		}
		case FORCE_LARA_ANIMATION_0_255_OF_SLOT_ANIMATION: {
			force_lara_animation_0_255_of_slot_animation(timer, extra_timer);
			break;
		}
		case FORCE_LARA_STATE_ID_AND_NEXT_STATE_ID: {
			lara_force_x_state_id_and_e_next_state_id_for_lara(timer, extra_timer);
			break;
		}
		case MOVE_LARA_TO_START_POS_WITH_OCB_VALUE_IN_X_WAY: {
			// TRNG 1.3.0.7 0x1009e1b7 (log 951): 1, "not again while Lara stays",
			// as every flipeffect; 2, "never again", when no LARA_START_POS has
			// that OCB (0x1009e1d9) - the port used to retry, and log it, on
			// every frame she stood there.
			if (!move_lara_to_lara_start_pos_in_x_way(timer, extra_timer))
				repeat_type = 2;
			break;
		}
		case FORCE_LARA_ANIMATION_256_512_OF_SLOT_ANIMATION: {
			force_lara_animation_256_512_of_slot_animation(timer, extra_timer);
			break;
		}
		case TEXT_SET_SIZE_CHARACTERS_FOR_NEXT_PRINT_STRING_COMMAND: {
			// <&> is an SC_ constant, 0 SC_NORMAL .. 9 atomic. It stays in
			// force for every later "print with the current settings" until
			// the next 81, a 76 or the level's end - NGSetPrintSizeCharacters.
			NGSetPrintSizeCharacters((uint16_t)timer);
			break;
		}
		case DELAY_LOAD_X_LEVEL_IN_SECONDS: {
			delay_load_x_level_in_seconds(timer, extra_timer);
			break;
		}
		case REMOVE_WEAPONS_OR_FLARES_FROM_LARAS_HANDS: {
			remove_weapons_or_flares_from_laras_hands(timer, extra_timer);
			break;
		}
		case CUTSCENE_SET_FADEIN_FOR_X_TIME: {
			cutscene_set_fade_in_for_x_time(timer, extra_timer);
			break;
		}
		case CUTSCENE_SET_FADEOUT_FOR_X_TIME_IN_WAY: {
			cutscene_set_fade_out_for_x_time_in_way(timer, extra_timer);
			break;
		}
		case TIMER_SHOW_OR_HIDE_SCREEN_TIMER: {
			// The CLASSIC TR4 screen timer (not TRNG's global/local timers, which
			// have their own pair in flipeffects 269/270). TRNG 1.3.0.7 0x1009e460
			// (flipeffect table 0x100a8633, anchored on 87 = 0x1009e4a1; Paolone's
			// source agrees) writes only the timer's VALUE, pTimerScreen 0x7F7746 =
			// savegame.Level.Timer: <&> 0 sets it to 0 - stopped, and hidden, since
			// the exe draws it only while it is non-zero - and any other <&> sets it
			// to 1, so it runs from zero (again, if it was running). GF_TIMER, the
			// level's Timer= flag the draw ALSO needs (exe 0x45223D, health.cpp), is
			// never touched: in a level without it the count runs unseen, and
			// condition 20 reads it. Since log 1198; from log 121 the port had
			// toggled GF_TIMER instead (the manual's "show / hide", never read in the
			// DLL) and never started the count. The value is the classic save's own.
			savegame.Level.Timer = timer ? 1 : 0;
			if (T4P_GETENV("T4P_DEBUG_SCREEN_TIMER_TRACE")) {
				fprintf(stderr, "FE86: gc=%u <&>=%d -> Level.Timer=%d GF_TIMER=%s\n", (uint32_t)GlobalCounter,
				        (int32_t)timer, (int32_t)savegame.Level.Timer, (gfLevelFlags & GF_TIMER) ? "SET" : "clear");
			}
			break;
		}
		case ANIMCOMMAND_ADD_TO_CURRENT_OBJECT_EFFECT_FOR_X_TIME: {
			// Flipeffect 87 (1.3.0.7 0x1009e4a1, AddScriptAddEffect 0x10004903): the
			// AddEffect= record <&>+1 on ItemIndexCurrent - the object whose animation
			// command or heavy trigger ran it, else Lara - for (E) seconds, 0 = until it
			// is removed. Already on that object: nothing (the same test as the port's
			// attach). (E) is the dispatcher's 7 bits (log 1190).
			int16_t index = NGGetItemIndexCurrent();
			if (index == -1)
				index = (int16_t)lara.item_number;
			if (index == -1)
				break;
			const int32_t effect_id = (int32_t)timer + 1;
			const int32_t seconds = extra_timer & 0x7f;
			if (effect_id >= MAX_NG_ADD_EFFECTS) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 87: no AddEffect record with id %d in this level", effect_id);
				break;
			}
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 87 AddEffect %d on item %d for %d s\n", effect_id, (int32_t)index, seconds);
				fflush(stderr);
			}
			NGAddEffectToItem(index, (uint8_t)effect_id, seconds ? (uint16_t)(seconds * 30) : (uint16_t)0xffff);
			break;
		}
		case ENABLE_OR_DISABLE_MIRROR_WITH_X_HIDDEN_ROOM: {
			NGSwitchMirror((uint8_t)timer, extra_timer & 0x7f);   // trng_progressive_action.cpp (log 1242)
			break;
		}
		case DAMAGE_LARA_LIFE_BY_PERCENTAGE_OF_FULL_VITALITY: {
			damage_lara_life_by_percentage(timer, extra_timer);
			if (extra_timer == 1) {
				repeat_type = 0;
			}
			break;
		}
		case RECHARGE_LARA_LIFE_BY_PERCENTAGE_OF_FULL_VITALITY: {
			recharge_lara_life_by_percentage(timer, extra_timer);

			if (extra_timer == 1) {
				repeat_type = 0;
			}
			break;
		}

		case LARA_INVULNERABLE_FOR_X_TIME_WITH_EFFECT: {
			NGSetLaraInvulnerable(timer, extra_timer);
			break;
		}
		case LARA_REMOVE_FLAMES: {
			// TRNG's 92 (0x1009ea20) does nothing without a flame on Lara; with one it
			// also clears StatusNG bit 8, the typed cheat GODS's marker (0x1009eae5 -
			// not "unconditionally" as log 897 had it; log 949).
			if (NGRemoveLaraFlame())
				NGTypedCheatSetGodsMarker(false);
			break;
		}
		case LARA_REMOVE_INVULNERABLE_STATUS: {
			NGEndLaraInvulnerable();            // 0x1009eaf6: also the burn bit (log 949)
			NGTypedCheatSetGodsMarker(false);   // 0x1009eba5 (log 897)
			break;
		}
		case ANIMATED_TEXTURES_START_THE_X_TEXTURE_SEQUENCE_FOR_ANIMATED_RANGE: {
			// <&> the TextureSequence= id, (E) the NGLE range - seven bits, as TRNG's
			// dispatcher (1.3.0.7 0x1009ebb8; log 1193).
			NGStartTextureSequence(timer, (uint8_t)(extra_timer & 0x7f));
			break;
		}
		case ANIMATED_TEXTURES_STOP_TEXTURE_SEQUENCE: {
			NGStopTextureSequence(timer);   // 1.3.0.7 0x1009ed6b (log 1193)
			break;
		}
		case LARA_DISARM_LARA: {
			lara_disarm_lara(timer, extra_timer);
			break;
		}
		case BACKUP_SAVE_IN_SILENT_WAY_THE_CURRENT_GAME_IN_X_BACKUP_FILE: {
			// Queued, not done here - see NGProcessBackupRequest.
			NGRequestBackupSave((int32_t)(uint8_t)timer);
			break;
		}
		case BACKUP_RESTORE_THE_X_BACKUP_FILE_IN_WAY: {
			NGRequestBackupLoad((int32_t)(uint8_t)timer, (int32_t)(uint8_t)extra_timer);
			break;
		}
		case LARA_SWAP_MESHES_OF_LARA_WITH_SLOT_IN_WAY: {
			NGSwapLaraSkinFromSlot(timer, extra_timer, 99);
			NGNoteMeshSwapRecord(extra_timer, 0, NGResolveSwapMeshSlot((uint8_t)timer, 99));
			NGDebugPrintLaraSkinMeshes(99, NGResolveSwapMeshSlot((uint8_t)timer, 99));
			break;
		}
		case LARA_SET_SINGLE_X_LARA_MESH_WITH_MESH_GOT_FROM_SLOT: {
			lara_set_single_mesh_from_slot(timer, extra_timer);
			NGDebugPrintLaraSkinMeshes(100, -1);
			break;
		}
		case ANIMCOMMAND_ACTIVATE_HEAVY_TRIGGERS_IN_SECTOR_WHERE_LARA_IS: {
			int16_t room_num = lara_item->room_number;
			FLOOR_INFO* floor_info = GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, &room_num);
			GetHeight(floor_info, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
			TestTriggers(trigger_index, true, 0);
			break;
		}
		case ANIMCOMMAND_TURN_CURRENT_OBJECT_OF_X_DEGREES_IN_WAY: {
			// Flipeffect 102 (1.3.0.7 0x1009f2e0): the facing of the object whose
			// animation command ran last (ItemIndexAnimCommand) turns by <&> x 22.5
			// degrees (<&> << 12, in 16 bits) - (E) 0 clockwise (added), else the other
			// way. TRNG has no test for "none": at a level's start, before any animation
			// command, the port has none and does nothing (log 1190).
			const int16_t index = NGGetItemIndexAnimCommand();
			if (index < 0 || index >= ITEM_COUNT) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 102: no animation command has run in this level - nothing to turn");
				break;
			}
			const int16_t angle = (int16_t)(uint16_t)((uint32_t)timer << 12);
			ITEM_INFO *target = &items[index];
			const int16_t before = target->pos.y_rot;
			if (extra_timer & 0x7f)
				target->pos.y_rot -= angle;
			else
				target->pos.y_rot += angle;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 102 item %d y_rot %d -> %d\n", (int32_t)index, (int32_t)before, (int32_t)target->pos.y_rot);
				fflush(stderr);
			}
			break;
		}
		case ANIMCOMMAND_UPDATE_ALSO_ORIGINAL_LARA_POSITION_AFTER_A_SETPOSITION: {
			// Flipeffect 103 (1.3.0.7 0x1009f360): the "old" position of Lara's
			// collision record (+0x64..+0x6c) becomes where she is, so a collision
			// routine that puts her back puts her where an animation's SETPOS took
			// her, not where the frame began (log 1190).
			if (!lara_item)
				break;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 103 old (%d,%d,%d) -> (%d,%d,%d)\n", mycoll.old.x, mycoll.old.y, mycoll.old.z,
				        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
				fflush(stderr);
			}
			mycoll.old.x = lara_item->pos.x_pos;
			mycoll.old.y = lara_item->pos.y_pos;
			mycoll.old.z = lara_item->pos.z_pos;
			break;
		}
		case LARA_TOGGLE_INFINITE_AIR: {
			lara_toggle_infinite_air(timer, extra_timer);
			break;
		}
		case LARA_COPY_MESHES_FROM_X_SLOT_TO_LARA_MESHES_IN_WAY: {
			NGSwapLaraSkinFromSlot(timer, extra_timer, 105);
			NGNoteMeshSwapRecord((uint16_t)(0x4000 | extra_timer), 0, NGResolveSwapMeshSlot((uint8_t)timer, 105));
			NGDebugPrintLaraSkinMeshes(105, NGResolveSwapMeshSlot((uint8_t)timer, 105));
			break;
		}
		case LARA_BACKUP_MESHES_OF_LARA_IN_X_SLOT_IN_WAY: {
			// <&> is a SWAP_MESH_SLOT list index like its siblings' (DLL
			// handler 0x1009f436); see NGBackupLaraSkinIntoSlot (log 891).
			NGBackupLaraSkinIntoSlot((uint8_t)timer, (uint8_t)extra_timer);
			NGNoteMeshSwapRecord((uint16_t)(0x8000 | extra_timer), 0, NGResolveSwapMeshSlot((uint8_t)timer, 106));
			NGDebugPrintLaraSkinMeshes(106, NGResolveSwapMeshSlot((uint8_t)timer, 106));
			break;
		}
		case LARA_ENABLE_OR_DISABLE_WEAPONS: {
			NGSetLaraWeaponsDisabled(timer);
			break;
		}
		case LARA_HIDE_OR_SHOW_HOLSTER_MESHES: {
			NGSetLaraHolstersVisible(timer);
			break;
		}
		case GLOBAL_TRIGGER_ENABLE_DISABLE: {
			global_trigger_enable_disable(timer, extra_timer);
			break;
		}
		// TRNG 1.3.0.7 0x1009f6e4 (log 909): Lara's air (a word, through
		// GlobAddress.pAirAvailable) grows by the recharge value of <&> against
		// 1800 and is cut back to 1800 - the DLL's own constant, whatever a
		// FLEP air maximum says. The trigger's answer is (E) itself: 0 = perform
		// again every frame while Lara stands there ("30 times for second"),
		// 1 = once while she stays.
		case LARA_INCREASE_AIR_FOR_LARA_OF_X_UNITS_IN_WAY: {
			const int32_t before = lara.air;
			lara.air = (int16_t)(lara.air + NGRechargeUnits(timer, 1800));
			if (lara.air > 1800)
				lara.air = 1800;
			repeat_type = extra_timer & 0x7f;
			if (T4P_GETENV("T4P_DEBUG_LARA_AIR")) {
				fprintf(stderr, "LARA_AIR: gc=%u flipeffect 110 <&>=%d (E)=%d: air %d -> %d\n",
				        (uint32_t)GlobalCounter, (int32_t)timer, (int32_t)(extra_timer & 0x7f), before, (int32_t)lara.air);
				fflush(stderr);
			}
			break;
		}
		// TRNG 1.3.0.7 0x1009f758 / 0x1009f7ab (log 910): the same shape as 110
		// on the damage-room and cold-water bars - the recharge value of <&>
		// against 1000, each unit a thousandth of the bar (NGRechargeBar), and
		// (E) as the trigger's answer.
		case LARA_DECREASE_DAMAGE_BAR_OF_DAMAGE_ROOM_OF_X_UNITS_IN_WAY: {
			NGRechargeDamageBar(NGRechargeUnits(timer, 1000));
			repeat_type = extra_timer & 0x7f;
			break;
		}
		case LARA_DECREASE_COLD_BAR_OF_COLD_ROOM_OF_X_UNITS_IN_WAY: {
			NGRechargeColdBar(NGRechargeUnits(timer, 1000));
			repeat_type = extra_timer & 0x7f;
			break;
		}
		case LARA_HEALTH_POISON_LARA_WITH_X_INTENSITY_OF_POISON: {
			// lara.dpoisoned is the TARGET poison level that lara.poisoned
			// eases towards (3dmath.cpp), and control.cpp costs Lara
			// `poisoned >> 8` health per poison tick - so one unit of the
			// script's "intensity" maps to 256 internal units, i.e. one
			// point of damage per tick. Clamped to the engine's own 4096
			// ceiling.
			int32_t intensity = (uint8_t)timer;
			int32_t target = intensity * 256;
			if (target > 4096)
				target = 4096;
			lara.dpoisoned = (int16_t)target;
			break;
		}
		case LARA_REMOVE_POSION_FROM_LARA: {
			// Same cure a medipack performs (newinv.cpp), plus clearing the
			// eased-toward value so the effect stops immediately rather than
			// decaying.
			lara.dpoisoned = 0;
			lara.poisoned = 0;
			break;
		}
		case SET_ROOM_TYPE: {
			set_room_type(timer, extra_timer);
			break;
		}
		case REMOVE_ROOM_TYPE: {
			remove_room_type(timer, extra_timer);
			break;
		}
		case WEATHER_SET_RAIN_OR_SNOW_INTENSITY_FOR_X_ROOM_WITH_NEW_INTENSITY_VALUE: {
			// 0x1009f96a: (E) into the room's intensity byte (the room as built,
			// no flip-pair resolver), and the camera's room is looked at afresh.
			if (!NGWeatherSetRoomIntensity(timer, extra_timer & 0xff))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 117: room %d does not exist", (int32_t)timer);
			break;
		}
		case PERFORM_TRIGGERGROUP_FROM_SCRIPT_IN_SPECIFIC_WAY:
			// The manual's own (E) list for this flipeffect:
			//   0: Multiple performing (to use when in TriggerGroup there is some condition)
			//   1: Single performing (to use when in TriggerGroup there are only commands)
			//   2: Continue performing (it will be always performed until you stop it)
			// "Multiple" exists precisely so a group holding a CONDITION gets
			// re-tested, so it has to be performed again on every frame the
			// trigger stays active - repeat_type 0 is what tells
			// NGExecuteFlipEffects not to record it in old_flipeffects and thus
			// not to suppress it next frame. Flipeffect 372, the fixed-mode
			// "multi execution" variant of the same operation, already does
			// exactly this a few cases below; 118 was left at the default 1 for
			// every mode, which quietly turned every "poll this condition"
			// trigger into a one-shot - 376 of the 911 floor-data uses in
			// Movement At The Monastery, referencing 18 distinct groups.
			// Checked against that level's own authoring before changing it:
			// ALL 18 of those groups contain a condition, and all 54 of its
			// command-only groups are invoked with mode 1, so the author used
			// the modes exactly as documented and no pure-command group starts
			// re-running. Modes 1 and 2 keep the default: a single performing
			// really is one shot per entry, and a continuous one is already
			// self-sustaining via NGSetTriggerGroupContinuous, so re-capturing
			// it every frame would just restart it.
			if (extra_timer == TRIGGER_GROUP_EXECUTION_MULTIPLE) {
				repeat_type = 0;
			}
			perform_triggergroup_from_script_in_specific_way(timer, extra_timer);
			break;

		case CAMERA_SET_CURRENT_CAMERA_AS_FOLLOW_CAMERA_ON_AXIS_UNTIL_CONDITION: {
			// 0x1009fa1d (log 922): <&> = the axis rule, (E) = until when. An
			// AZ_CAMERA_AXIS record - trng_progressive_action.cpp.
			NGCameraAxisStart((uint16_t)timer, (uint16_t)(extra_timer & 0x7f));
			break;
		}
		case CAMERA_STOP_CURRENT_AXIS_OR_EFFECT_CAMERA_AND_THE_CAMERA_LINKED_WITH_IT: {
			// "Camera. Stop current axis or effect camera and the CAMERA linked
			// with it" - 0x1009fb83, read in log 922. It does three things and
			// no more: the camera records (AZ_CAMERA_TARGET / AXIS / EFFECT)
			// are removed, the camera's timer is set to 1 so that the fixed
			// CAMERA runs out in its next frame as a timed one does, and LOOK
			// and the combat camera are switched back on (the two low bits of
			// the disabled-skills word, 0x1004a541).
			//
			// It does NOT touch a running flyby: Movement At The Monastery runs
			// it as part of its level-start camera cleanup ONE FRAME after
			// starting the intro flyby, and an early version here that stopped
			// the flyby cost the whole intro. Until log 922 this case reset the
			// camera to the chase camera by hand instead (a guess): that could
			// not end a CAMERA whose trigger Lara still stands on - the trigger
			// started it again in the next frame - and it left LOOK and the
			// combat camera disabled.
			NGCameraRecordsStop();
			break;
		}
		// Flipeffects 121/122 (0x1009fc1b / 0x1009fc53): set / clear bit <&>
		// of TRNG's disabled-skills word. The manual lists two skills: 0 =
		// LOOK, 1 = combat camera; the readers are in trng_extra_state.h.
		// Kitten Adventure level 1 disables the combat camera from a HEAVY
		// pad in room 51 and restores it in room 36.
		case LARA_DISABLE_X_SKILL: {
			ng_disabled_skills |= (uint16_t)(1u << (timer & 15));
			if (timer > 1) {
				NGLog(NG_LOG_TYPE_NOTE, "LARA_DISABLE_X_SKILL: skill %u is not one the manual names (0 LOOK, 1 combat camera); bit set, nothing reads it", (uint32_t)timer);
			}
			break;
		}
		case LARA_RESTORE_X_SKILL: {
			ng_disabled_skills &= (uint16_t)~(1u << (timer & 15));
			break;
		}
		case CAMERA_USE_CURRENT_CAMERA_TO_PERFORM_X_EFFECT_AT_DISTANCE_FROM_TARGET: {
			// <&> the effect 0..15, (E) the distance: 0..31 = 1..32 clicks (log 923)
			NGCameraEffectStart((uint16_t)timer, (uint16_t)(extra_timer & 0x7f));
			break;
		}
		case FLIPMAP_ENABLED_X_FLIPMAP_WITH_BUTTONS_FOR_ACTIVATION: {
			flipmap_enable_with_buttons((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case FLIPMAP_ON: {
			flipmap_on(timer, extra_timer);
			break;
		}
		case FLIPMAP_OFF: {
			flipmap_off(timer, extra_timer);
			break;
		}
		case ORGANIZER_ENABLE:
			organizer_enable(timer, extra_timer);
			break;
		case ORGANIZER_DISABLE:
			organizer_disable(timer, extra_timer);
			break;
		case SOUND_PLAY_CD_TRACK_ON_CHANNEL_2: {
			sound_play_cd_track_channel_2(timer, extra_timer);
			break;
		}
		case SOUND_STOP_CD_TRACK_ON_CHANNEL: {
			sound_stop_cd_track_on_channel(timer, extra_timer);
			break;
		}
		case SOUND_PLAY_X_IMPORTED_FILE_IN_LOOP_MODE_ON_CHANNEL:
		case SOUND_PLAY_X_IMPORTED_FILE_IN_SINGLE_PLAY_MODE_ON_CHANNEL: {
			// 131 / 132 (log 630): <&> is an `ImportFile=` slot, (E) the channel.
			// TRNG calls its CD player with `id | 0x4000`, and the player looks
			// the id up in the import-slot table (1.2.2.6: 0x10214480+0x964,
			// -1 = "no such import" -> return without playing, 0x1009b565) and
			// streams the EMBEDDED file through BASS from memory. No installed
			// game embeds a file (`ImportFile=` appears in no script.dat), so
			// the whole mechanism has no customer; Coyote Creek 2 fires 131 ten
			// times in its final level with no import defined and no bass.dll
			// shipped, and the original plays nothing for those - so do we.
			// Implement the import parse + memory stream only when a game
			// actually carries one.
			NGLog(NG_LOG_TYPE_NOTE, "Flipeffect %d: imported file %d on channel %d - this game defines no ImportFile= records, nothing to play (as in the original)",
			      (int32_t)flip_number, (int32_t)timer, (int32_t)extra_timer);
			break;
		}
		case SOUND_SET_X_VOLUME_OF_AUDIO_TRACK_ON_CHANNEL: {
			sound_set_x_volume_for_audio_track_on_channel(timer, extra_timer);
			break;
		}
		case LARA_ATTRACT_LARA_IN_DIRECTION_ON_GROUND_WITH_SPEED: {
			lara_attract_lara_in_direction_on_ground_with_speed(timer, extra_timer);
			repeat_type = 0;
			break;
		}
		case LARA_ATTRACT_LARA_IN_DIRECTION_IN_AIR_WITH_SPEED: {
			lara_attract_lara_in_direction_in_air_with_speed(timer, extra_timer);
			repeat_type = 0;
			break;
		}
		case LARA_ATTRACT_LARA_UP_DOWN: {
			lara_attract_lara_up_down(timer, extra_timer);
			repeat_type = 0;
			break;
		}
		case ITEMGROUP_MOVE_CONTINUOUSLY_FORWARD_BACKWARD_X_ITEMGROUP_OF_CLICKS:
		case ITEMGROUP_MOVE_UP_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_DOWN_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_TO_WEST_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_TO_NORTH_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_TO_EAST_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_TO_SOUTH_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_MOVE_CONTINOUSLY_UPSTAIRS_DOWNSTAIRS_X_ITEMGROUP_FOR_CLICKS:
		case ITEMGROUP_ACTIVATE_ITEMGROUP_WITH_TIMER:
		case ITEMGROUP_UNTRIGGER_ITEMGROUP_WITH_TIMER: {
			// Flipeffects 137-144 (log 1201): "move ItemGroup <&> by (E)
			// clicks" - forward / backward, up, down, west, north, east, south,
			// up / down. TRNG 1.3.0.7 runs them all in one handler (0x100a0383,
			// shared with 145 / 146; Paolone's source trng_flipeffects.cpp 4482):
			// a table filled at start-up (0x100440ed, InitRemapItemGroup) maps
			// flipeffect 137..144 to ACTION 29..36, the same moves for one
			// object; the group is looked up by <&> (TRNG's error line when the
			// level has none), and the action is run with (E) - already cut to
			// 0..127 by the dispatcher - on every member that is not -1, through
			// the action performer (0x10001816 -> EsecuzioneActionTrigger, flags
			// 0x1000 = SCANF_SCRIPT_TRIGGER). Each member therefore follows the
			// single-object rules of actions 29-36 exactly: its own speed (OCB /
			// CUST_SPEED_MOVING), its own "already moving" guard, its place on
			// the moved-items list, and the 0x8007 record a save keeps.
			// The same table maps 145 to action 43 and 146 to 44, "activate / untrigger
			// ItemGroup <&> with (E) timer": each member by that action's rules
			// (NGActivateMoveable; until log 1239 a loop of its own without them).
			uint8_t action = (uint8_t)(MOVE_CONTINUOUSLY_FORWARD_BACKWARD_X_ANIMATING_FOR_CLICKS +
			                           (flip_number - ITEMGROUP_MOVE_CONTINUOUSLY_FORWARD_BACKWARD_X_ITEMGROUP_OF_CLICKS));
			if (flip_number == ITEMGROUP_ACTIVATE_ITEMGROUP_WITH_TIMER)
				action = TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER;
			else if (flip_number == ITEMGROUP_UNTRIGGER_ITEMGROUP_WITH_TIMER)
				action = UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER;
			repeat_type = 1;
			if (timer >= MAX_NG_ITEM_GROUPS || current_item_groups[timer].item_count <= 0) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %u: not found ItemGroup with id=%u", (uint32_t)flip_number, (uint32_t)timer);
				break;
			}
			const NG_ITEM_GROUP &group = current_item_groups[timer];
			const uint16_t action_timer = (uint16_t)(action | ((extra_timer & 0x7f) << 8));
			int32_t moved = 0;
			for (int32_t i = 0; i < group.item_count; i++) {
				const int16_t script_item = group.item_list[i];
				if (script_item == -1)
					continue;
				// TRNG hands the member to the action as it stands; the port's
				// ItemGroup holds NGLE ids (as 145 / 147 read them), resolved here.
				// A member the level lacks, or a static, cannot be moved by an
				// action: logged and skipped (TRNG would move whatever moveable
				// carries that number).
				const int32_t item_id = NGScriptItemIndex(script_item);
				if (item_id < 0 || item_id >= level_items) {
					NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %u: ItemGroup %u member %d is not a moveable of this level - skipped",
					      (uint32_t)flip_number, (uint32_t)timer, (int32_t)script_item);
					continue;
				}
				NGExecuteActionTrigger(0, action_timer, item_id, SCANF_SCRIPT_TRIGGER);
				moved++;
			}
			Log(2, "Flipeffect %u: ItemGroup %u - action %u with (E)=%u on %d of %d member(s)",
			    (uint32_t)flip_number, (uint32_t)timer, (uint32_t)action, (uint32_t)(extra_timer & 0x7f), moved, (int32_t)group.item_count);
			break;
		}
		case ITEMGROUP_DISABLE_ALL_CONTINUOUS_ACTIONS_X_ITEMGROUP: {
			// Flipeffect 147: NG action 47 on every member of ItemGroup <&>.
			// Note what it is NOT: the counterpart of 145. Coyote Creek 2
			// (Eldorado, group 10: two FLAME_EMITTERs) and Mists of Avalon
			// (GoodEvil, groups 5/6: SMOKE_EMITTER_WHITEs) fire 145 to
			// activate the group and later 147 on it, but action 43 creates
			// no record (0x1003b634 never touches the table), so on the
			// original 147 finds nothing to cancel and the emitters keep
			// going. Same here.
			if (timer >= MAX_NG_ITEM_GROUPS) {
				NGLog(NG_LOG_TYPE_ERROR, "ITEMGROUP_DISABLE_ALL_CONTINUOUS_ACTIONS_X_ITEMGROUP: item group %u out of range", (uint32_t)timer);
				break;
			}
			const NG_ITEM_GROUP &group = current_item_groups[timer];
			int32_t total = 0;
			for (int32_t i = 0; i < group.item_count; i++) {
				int16_t script_item = group.item_list[i];
				if (script_item < 0 || script_item >= NG_SCRIPT_ID_TABLE_SIZE)
					continue;
				int16_t item_id = ng_script_id_table[script_item].script_index;
				if (item_id < 0 || item_id >= level_items)
					continue;
				total += NGDisableContinuousActionsOnItem(item_id);
			}
			if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
				fprintf(stderr, "STATICMOVE: gc=%u flipeffect 147 group %u: %d record(s) cancelled over %d member(s)\n",
				        (uint32_t)GlobalCounter, (uint32_t)timer, total, group.item_count);
				fflush(stderr);
			}
			break;
		}
		case TEXT_PRINT_NGEXTRA_STRING_ONSCREEN_FREEZE_GAME_AND_WAIT_FOR_ESCAPE: {
			// Flipeffect 148: the NG-extra sibling of 149. TRNG prints it
			// EXACTLY as flipeffect 64 does - same record, same flip-66 colour
			// and position, the level's own font (DLL 0x100a0585) - and then
			// freezes until Escape. TR Requiem's final-level opening sets
			// TOP_CENTER with flip 66 first (log 661).
			print_ngextra_x_string_on_screen_for_e_seconds((uint8_t)timer, 0);
			NGShowWaitEscapePrintString((uint16_t)(uint8_t)timer, true);
			break;
		}
		case TEXT_PRINT_STANDARD_STRING_ONSCREEN_FREEZE_GAME_AND_WAIT_FOR_ESCAPE: {
			// Flipeffect 149. <&> is a #STRING_LIST_255# standard string id and
			// there is no (E) - the manual gives 149 a `_T_H` block and no
			// `_E_H`. Freezes the game until Escape, unlike the vertical-scroll
			// family's prompt, which only waits. Printed as flipeffect 65
			// prints (see 148).
			print_standard_x_string_on_screen_for_e_seconds((uint8_t)timer, 0);
			NGShowWaitEscapePrintString((uint16_t)(uint8_t)timer, false);
			break;
		}
		case WEATHER_SKY_X_ENABLE_DISABLE_THE_LAYER: {
			NGSetSkyLayerEnabled(timer, extra_timer);
			break;
		}
		case WEATHER_SKY_X_ENABLE_DISABLE_LIGHTNING: {
			NGSetLightningEnabled(timer);
			break;
		}
		case WEATHER_SKY_SET_NEW_X_COLOR_FOR_LAYER: {
			// 152: <&> ColorRGB id, (E) layer (0/1). TR Requiem's Megiddo and
			// final levels (log 628).
			NGSetSkyLayerColor((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case WEATHER_SKY_SET_NEW_X_SPEED_FOR_LAYER: {
			// 153: <&> speed byte, (E) layer (0/1).
			NGSetSkyLayerSpeed((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case WEATHER_SKY_CHANGE_SLOWLY_THE_COLOR_OF_LAYER1_TO_X_COLOR_IN_SECONDS: {
			// 154 / 155: <&> ColorRGB id, (E) seconds; the layer is the
			// flipeffect's own number & 1, as in the DLL (log 1194).
			NGStartSkyLayerFade((uint8_t)timer, 0, (uint8_t)(extra_timer & 0x7f));
			break;
		}
		case WEATHER_SKY_CHANGE_SLOWLY_THE_COLOR_OF_LAYER2_TO_X_COLOR_IN_SECONDS: {
			NGStartSkyLayerFade((uint8_t)timer, 1, (uint8_t)(extra_timer & 0x7f));
			break;
		}
		case WEATHER_SET_X_NEW_STATE_FOR_SNOW_IN_CURRENT_LEVEL: {
			NGSetSnowState(timer);
			break;
		}
		case WEATHER_SET_X_NEW_STATE_FOR_RAIN_IN_CURRENT_LEVEL: {
			NGSetRainState(timer);
			break;
		}
		case LARA_ATTRACT_LARA_IN_DIRECTION_ON_GROUND_AND_IN_AIR_WITH_SPEED: {
			repeat_type = 0;
			lara_attract_lara_in_direction_on_ground_and_in_air_with_speed(timer, extra_timer);
			break;
		}
		case DISTANCE_SET_LEVEL_FAR_VIEW_DISTANCE_TO_X_NUMBER_OF_SECTORS: {
			distance_set_level_far_view_distance_to_x_number_of_sectors(timer, extra_timer);
			break;
		}
		case STATIC_SHATTER: {
			static_shatter(timer, extra_timer);
			break;
		}
		case STATIC_REMOVE_COLLISION_FROM: {
			static_remove_collision_for_x_static(timer, extra_timer);
			break;
		}
		case STATIC_RESTORE_COLLISION_TO: {
			static_restore_collision_for_x_static(timer, extra_timer);
			break;
		}
		case STATIC_SET_ICE_TRANSPARENCY: {
			static_set_transparency(timer, extra_timer, NG_STATIC_OCB_ICE);
			break;
		}
		case STATIC_SET_GLASS_TRANSPARENCY: {
			static_set_transparency(timer, extra_timer, NG_STATIC_OCB_GLASS);
			break;
		}
		case STATIC_REMOVE_TRANSPARENCY: {
			static_set_transparency(timer, extra_timer, 0);
			break;
		}
		case STATIC_MOVE_STATIC_WITH_DATA_IN_X_PARAMETERS_LIST: {
			static_move_static_with_data_in_x_parameter_list(timer, extra_timer);
			break;
		}
		case MOVEABLE_MOVE_MOVEABLE_WITH_DATA_IN_X_PARAMETERS_LIST: {
			moveable_move_moveable_with_data_in_x_parameter_list(timer, extra_timer);
			break;
		}
		case SOUND_PLAY_SOUND_SINGLE_PLAYBACK_OF_GLOBAL_SOUND_MAP: {
			sound_play_sound_single_playback_of_global_sound_map(timer, extra_timer);
			break;
		}
		case LARA_FORCE_X_ANIMATION_FOR_LARA_PRESERVE_STATE_ID: {
			lara_force_x_animation_for_lara_preserve_state_id(timer, extra_timer);
			break;
		}
		case LARA_FORCE_X_ANIMATION_FOR_LARA_SET_NEW_STATE_ID: {
			lara_force_x_animation_for_lara_set_new_state_id(timer, extra_timer);
			break;
		}
		case LARA_FORCE_X_ANIMATION_FOR_LARA_SET_NEUTRAL_STATE_ID: {
			lara_force_x_animation_for_lara_set_neutral_state_id(timer, extra_timer);
			break;
		}
		case STATIC_ROTATE_STATIC_WITH_DATA_OF_X_PARAMETER_LIST: {
			NGStartStaticRotation((uint16_t)timer);
			break;
		}
		case MOVEABLE_ROTATE_MOVEABLE_WITH_DATA_IN_X_PARAMETERS_LIST: {
			// <&> is a PARAM_ROTATE_ITEM record (1-99), the same record type
			// flipeffect 172 uses for statics.
			NGStartItemRotation((uint16_t)timer);
			break;
		}
		case STATIC_STOP_ALL_ROTATION_FOR_X_STATIC: {
			// <&> is a #STATIC_LIST# id (two bytes) or a #ROOMS_255# room.
			NGStopStaticRotationsForStatic((uint16_t)(((uint16_t)extra_timer << 8) | (uint8_t)timer));
			break;
		}
		case STATIC_STOP_ALL_ROTATION_FOR_STATICS_IN_X_ROOM: {
			// <&> is a #STATIC_LIST# id (two bytes) or a #ROOMS_255# room.
			NGStopStaticRotationsInRoom((int32_t)(uint8_t)timer);
			break;
		}
		case MOVEABLE_STOP_ALL_ROTATION_FOR_MOVEABLES_IN_X_ROOM: {
			// <&> is a #STATIC_LIST# id (two bytes) or a #ROOMS_255# room.
			NGStopItemRotationsInRoom((int32_t)(uint8_t)timer);
			break;
		}
		case STATIC_STOP_THE_MOTION_OF_X_STATIC: {
			// <&> is a #STATIC_LIST# id (two bytes) or a #ROOMS_255# room.
			NGStopStaticMotion((uint16_t)(((uint16_t)extra_timer << 8) | (uint8_t)timer));
			break;
		}
		case MOVEABLE_STOP_ALL_MOTIONS_OF_ALL_MOVEABLES_IN_X_ROOM: {
			// <&> is a #STATIC_LIST# id (two bytes) or a #ROOMS_255# room.
			NGStopItemMotionsInRoom((int32_t)(uint8_t)timer);
			break;
		}
		case STATIC_STOP_THE_MOVEMENTS_OF_ALL_STATICS_IN_X_ROOM: {
			// <&> is a room number (#ROOMS_255#).
			NGStopStaticMovementsInRoom((int32_t)(uint8_t)timer);
			break;
		}
		case STATIC_EXPLODE: {
			static_explode(timer, extra_timer);
			break;
		}
		case STATIC_SET_EXPLOSIVE_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x80, true, "STATIC_SET_EXPLOSIVE_ATTRIBUTE");
			break;
		}
		case STATIC_REMOVE_EXPLOSIVE_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x80, false, "STATIC_REMOVE_EXPLOSIVE_ATTRIBUTE");
			break;
		}
		case STATIC_SET_POISON_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x100, true, "STATIC_SET_POISON_ATTRIBUTE");
			break;
		}
		case STATIC_REMOVE_POISON_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x100, false, "STATIC_REMOVE_POISON_ATTRIBUTE");
			break;
		}
		case STATIC_SET_DAMAGE_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x20, true, "STATIC_SET_DAMAGE_ATTRIBUTE");
			break;
		}
		case STATIC_REMOVE_DAMAGE_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x20, false, "STATIC_REMOVE_DAMAGE_ATTRIBUTE");
			break;
		}
		case STATIC_SET_BURNING_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x40, true, "STATIC_SET_BURNING_ATTRIBUTE");
			break;
		}
		case STATIC_REMOVE_BURNING_ATTRIBUTE: {
			static_set_attribute(timer, extra_timer, 0x40, false, "STATIC_REMOVE_BURNING_ATTRIBUTE");
			break;
		}
		case STATIC_VISIBILITY_SET_AS_INVISIBLE: {
			static_visibility_set_as_invisible(timer, extra_timer);
			break;
		}
		case STATIC_VISIBILITY_RENDER_NEWLY_VISIBLE: {
			static_visibility_render_newly_visible(timer, extra_timer);
			break;
		}
		case STATIC_SET_COLOR: {
			NGStartStaticColor((uint16_t)timer);
			break;
		}
		case TRIGGERGROUP_STOP_X_TRIGGERGROUP: {
			stop_continuous_triggergroup(timer, extra_timer);
			break;
		}
		case PLAY_TRACK_ON_CHANNEL_WITH_RESTORE: {
			play_track_on_channel_with_restore(timer, extra_timer);
			break;
		}
		case WEATHER_SET_X_DISTANCE_FOG_VALUE: {
			NGSetFogStart((float(BLOCK_SIZE) * 120.0F) - (float(BLOCK_SIZE) * (float)((uint8_t)timer)));
			break;
		}
		case WEATHER_CHANGE_START_FOR_DISTANCE_TO_X_DISTANCE_IN_SECONDS: {
			// <&> = target distance, (E) = seconds.
			NGSetFogDistanceRamp((uint8_t)timer, (uint8_t)extra_timer, false);
			break;
		}
		case WEATHER_PULSE_START_DISTANCE_FOG_FROM_CURRENT_TO_X_DISTANCE_IN_SECONDS: {
			// <&> = target distance, (E) = seconds. Runs until flipeffect 198.
			NGSetFogDistanceRamp((uint8_t)timer, (uint8_t)extra_timer, true);
			break;
		}
		case WEATHER_ENABLE_OR_DISABLE_ALL_FOG: {
			// <&> 0 = ENABLE, 1 = DISABLE - the inverse of how it reads.
			NGSetAllFogEnabled((uint8_t)timer);
			break;
		}
		case WEATHER_STOP_THE_PULSE_START_DISTANCE_FOG_AND_SET_NEW_X_FOG_DISTANCE: {
			NGStopFogPulse((uint8_t)timer);
			break;
		}
		case LARA_LIGHT_OR_PUT_OUT_THE_TORCH_IN_LARAS_HAND: {
			lara_light_or_put_out_torch_in_laras_hand(timer, extra_timer);
			break;
		}
		case LARA_GIVE_OR_REMOVE_TORCH_TO_OR_FROM_HAND_OF_LARA: {
			lara_give_or_remove_torch_to_or_from_hand_of_lara(timer, extra_timer);
			break;
		}
		case TEXT_VERTICAL_SCROLLING_OF_NGEXTRA_X_STRING_WITH_SPEED: {
			// (T) = NG-extra string, (E) = speed 0-9 (see trng_vscroll.h).
			NGStartVerticalScroll((uint16_t)(uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case TEXT_ABORT_ALL_VERTICAL_SCROLLING_TEXT_OPERATIONS: {
			NGAbortVerticalScroll();
			break;
		}
		case TEXT_PRINT_FORMATTED_TEXT_NGEXTRA_STRING_WITH_FORMATTING_DATA: {
			// Flip 203: (E) is a PARAM_PRINT_TEXT record. (Flip 363 is the
			// WINDOWS FONT variant and takes a PARAM_WTEXT record instead - a
			// different table with the same-looking ids. An older comment here
			// called the two "functionally identical", which is what led to
			// 363's style being resolved out of the wrong table.)
			// A record the level does not have: TRNG's error line and no print
			// (0x100a28b6, shared by 203 and 207-210; log 1220).
			if (NGPrintTextRequire((uint8_t)extra_timer))
				NGShowSubtitle((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case TEXT_REMOVE_X_EXTRA_NGSTRING_FROM_SCREEN: {
			NGRemoveExtraStringFromScreen((uint8_t)timer);
			break;
		}
		case TEXT_VERTICAL_SCROLLING_OF_NGEXTRA_X_STRING_WITH_FORMATTING_DATA: {
			// (T) = NG-extra string, (E) = a Parameters=PARAM_PRINT_TEXT record
			// supplying colour / style / x position. This is the one the
			// prayer-wheel hut's note uses (string 15, record 19).
			NGStartVerticalScrollFormatted((uint16_t)(uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case TEXT_HORIZONTAL_SCROLLING_OF_NGEXTRA_X_STRING_WITH_FORMATTING_DATA: {
			// (T) = NG-extra string, (E) = a PARAM_PRINT_TEXT record: its y,
			// colour, size, format and DurateTime as the speed. TRNG's handler
			// 0x100a2d7f, read in log 972 (see trng_vscroll.h); no installed
			// game uses it.
			NGStartHorizontalScroll((uint16_t)(uint8_t)timer, (uint16_t)(uint8_t)extra_timer);
			break;
		}
		case TEXT_PRINT_PSX_X_STRING_WITH_FORMATTING_DATA: {
			// PSX/PC strings are a real, separate range within the SAME
			// gfStringOffset[]/gfStringWad table GetCustomStringForTextID
			// uses (confirmed via TRNG's own SDK source, trng.cpp's
			// GetString()) - never ng_strings[], despite this call's
			// timer/extra_timer packing otherwise matching flip 203/363.
			// Confirmed empirically against Movement At The Monastery's own
			// script: this string's id, offset by gfNumStandardStrings, is
			// verbatim real letter continuation text.
			if (NGPrintTextRequire((uint8_t)extra_timer))
				NGShowSubtitle((uint8_t)timer, (uint8_t)extra_timer, NG_SUBTITLE_SOURCE_PSX);
			break;
		}
		case TEXT_PRINT_PC_X_STRING_WITH_FORMATTING_DATA: {
			if (NGPrintTextRequire((uint8_t)extra_timer))
				NGShowSubtitle((uint8_t)timer, (uint8_t)extra_timer, NG_SUBTITLE_SOURCE_PC);
			break;
		}
		case TEXT_PRINT_PC_X_STRING_WITH_FORMATTING_DATA_AND_WAIT_FOR_ESCAPE: {
			// A PC string: TRNG adds 300 to the number (the 204 standard and 96
			// PSX strings in front of the PC ones - trng_flipeffects.cpp's
			// `Timer += 300` for 208 and 209) and reads that standard index.
			// Until log 1219 this read standard string <n> itself. A missing
			// record: no print and no wait, as 203 (log 1220).
			if (NGPrintTextRequire((uint8_t)extra_timer))
				NGShowWaitEscapePrompt((uint16_t)((uint8_t)timer + 300), (uint8_t)extra_timer, false);
			break;
		}
		case TEXT_PRINT_NGEXTRA_X_STRING_WITH_FORMATTING_DATA_AND_WAIT_FOR_ESCAPE: {
			// This level's "( press escape to exit )" under a scrolling note.
			if (NGPrintTextRequire((uint8_t)extra_timer))
				NGShowWaitEscapePrompt((uint16_t)(uint8_t)timer, (uint8_t)extra_timer, true);
			break;
		}
		case ANIMCOMMAND_SET_TEMPORARY_FREE_HANDS_UNTIL_IS_PERFORMING_X_ANIMATION: {
			// Flipeffect 211 (0x100a2fdf): the animation id is the WHOLE
			// trigger word (the dispatcher's [ebp-0xf4], <&> | (E) << 8, the
			// manual's #REPEAT#Animation_#0#1000 needing more than a byte),
			// handed to the free-hands record creator with frames = -1: free
			// hands WHILE Lara plays it (log 999). Another Bloody Christmas
			// level 1 fires it with 0x1c0 = 448.
			int32_t animation = (int32_t)(uint8_t)timer | ((int32_t)(extra_timer & 0x7f) << 8);
			NGSetTemporaryFreeHandsUntilAnimation(animation);
			break;
		}
		case ANIMCOMMAND_SET_TEMPORARY_FREE_HANDS_FOR_X_SECONDS: {
			// <&> is a #TIME_LIST_128# value, in seconds; 0 is no time limit,
			// until 213 (0x100a3005, log 999). Another Bloody Christmas,
			// Movement At The Monastery and TRBiohazard give 0.
			NGSetTemporaryFreeHands((int32_t)(uint8_t)timer);
			break;
		}
		case ANIMCOMMAND_REMOVE_FREE_HANDS_AND_RESTORE_PREVIOUS_STATUS: {
			// The cancel half of 211 / 212: the record ends on the next tick.
			// Movement At The Monastery's group 600 takes back group 48's
			// free hands with it.
			NGRemoveFreeHands();
			break;
		}
		case CAMERA_CHANGE_CAMERA_MODE_WITH_X_PARAMETER_FOR_TIME: {
			// <&> names a PARAM_SET_CAMERA record, (E) is a #TIME_LIST_128#
			// duration in seconds (see trng_extra_state.h).
			NGSetCameraStart((uint16_t)timer, (int32_t)(uint8_t)extra_timer);
			break;
		}
		case CAMERA_RESTORE_CAMERA_MODE_AFTER_A_CHANGE_CAMERA_FLIPEFFECT: {
			// The cancel half of 214, and the ONLY way an (E)==0 ("endless")
			// camera override can ever end - see NGSetCameraStop.
			NGSetCameraStop();
			break;
		}
		case ANIMCOMMAND_RESET_THE_NUMBER_OF_TURNS_JUMP_POWER_OF_PARALLEL_BAR: {
			// DLL 0x100a31e2: the turn count and the frame counter go to 0.
			NGParallelBarsResetCharge();
			break;
		}
		case IMAGES_SHOW_IMAGE_WITH_DATA_IN_X_IMAGE_SCRIPT_COMMAND_FOR_SECONDS: {
			show_image_with_data_in_x_image_script_command_for_seconds(timer, extra_timer);
			break;
		}
		case IMAGES_REMOVE_FROM_SCREEN_THE_CURRENT_POP_UP_IMAGE: {
			remove_from_screen_the_current_pop_up_image(timer, extra_timer);
			break;
		}
		case DIARY_ADD_EXTRA_NG_STIRNG_TO_DIARY: {
			// NOTE the reversed order: here <&> is the STRING and (E) the diary,
			// where 220/221/222 all take the diary in <&>. That is what the
			// trigger's own name says ("Add <&>Extra NG String to (E)Diary"), and
			// swapping them files every entry under the wrong diary.
			// Both are UNSIGNED bytes: `timer` is int8 here, and Easter Gardens'
			// string 135 (0x87) sign-extended to 0xff87 - a page that failed
			// to resolve every frame the tablet was open.
			// TRNG (0x100a33c1) skips the string when it is already the
			// diary's LAST entry - a switch pulled twice adds its page once.
			if (NGDiaryLastString((uint8_t)extra_timer) != (int32_t)(uint8_t)timer)
				NGDiaryAddString((uint8_t)extra_timer, (uint8_t)timer);
			break;
		}
		case DIARY_CLEAR_ALL_STRINGS_IN_X_DIARY: {
			NGDiaryClear((uint8_t)timer);
			break;
		}
		case DIARY_REMOVE_LAST_STRING_FROM_X_DIARY: {
			NGDiaryRemoveLast((uint8_t)timer);
			break;
		}
		case DIARY_SHOW_DIARY_AT_PAGE: {
			NGDiaryShow((uint8_t)timer, (uint8_t)extra_timer);
			break;
		}
		case SHOW_STATISTICS_SCREEN: {
			// Takes NO parameters. Three independent confirmations: the
			// manual's own trigger list spells out <&> and (E) in a trigger's
			// name and 223's name is bare; the DLL's case 223 reads neither
			// argument slot (224, right next to it, does); and every one of
			// the 43 floor-data call sites in this collection passes 0.
			//
			// Authored as the tail of a level: the usual shape is
			// "flipeffect 129 (CD track) -> 223 -> action 7 (finish level)".
			// It blocks until the player closes the screen, exactly as the
			// DLL does - see the S_PauseMenu comment for the decode.
			S_PauseMenu(NG_PAUSE_MENU_STATISTICS, true);
			break;
		}
		case WEATHER_SET_THE_X_COLOR_FOR_DISTANCE_FOG: {
			// TRNG opens this handler with "if the volumetric setting is on,
			// do nothing" - with fog bulbs active the distance-fog colour is
			// not what the player is seeing, so the trigger is inert. Audited
			// against the DLL: the colour TABLE we index is byte-for-byte the
			// one TRNG uses (tomb4.exe 0x4abe10), so this guard was the only
			// thing missing.
			if (IsVolumetric()) {
				break;
			}

			// Timer indexes the same preset color table as the classic
			// fog flipeffect (2 = lime green, used for toxic gas floods).
			if (timer < FOG_TABLE_SIZE) {
				int32_t col = FogTableColor[timer];
				SetDistanceFogColor(CLRR(col), CLRG(col), CLRB(col));
				// ModificaColoreFog (0x100b19f7) notes it in the savegame too: savegame memory 0x51 (log 1253).
				savegame.fog_colour.r = (int8_t)CLRR(col);
				savegame.fog_colour.g = (int8_t)CLRG(col);
				savegame.fog_colour.b = (int8_t)CLRB(col);
			}
			break;
		}
		case WEATHER_ENABLE_HARDWARE_FOG: {
			// Flipeffect 225, "(removed, no more effect)" in the manual's own
			// words. The DLL (0x100a35a6) still sets a "hardware fog" byte
			// (0x101c9b6a) and re-applies the fog, which changes nothing this
			// renderer draws. Movement At The Monastery fires it twice.
			NGLog(NG_LOG_TYPE_NOTE, "WEATHER_ENABLE_HARDWARE_FOG (flipeffect 225): removed in TRNG, no effect");
			break;
		}
		case WEATHER_SET_X_MAX_VISIBILITY_DISTANCE_FOR_FOG_BULBS: {
			// Flipeffect 226 (source case 226): BaseFog.NowFogBulbDistance = 120 - <&>.
			NGSetFogBulbRange(120 - (int32_t)((uint8_t)timer));
			break;
		}
		case WEATHER_SET_X_END_FOG_LIMIT_FOR_DISTANCE_FOG: {
			LevelFogEnd = (float(BLOCK_SIZE) * 120.0F) - (float(BLOCK_SIZE) * (float)((uint8_t)timer));
			break;
		}
		// Flipeffects 228 (end limit) / 229 (start limit) / 230 (stop). 228 and
		// 229 (0x100a362f / 0x100a3655) call one creator (0x1009b868) with
		// which = 1 / 2: it reuses an existing type-0x2e record for that limit
		// or takes a free slot, and fills it as NGStartFogLimitChange does.
		// 230 (0x100a367b) zeroes every type-0x2e record whose which byte is
		// <&>. The per-frame tick is AZ_CHANGE_FOG_DENSITY in
		// trng_progressive_action.cpp; the record layout is TRNG's, so a save
		// carries it to the real engine as is.
		case WEATHER_CHANGE_END_LIMIT_OF_DISTANCE_FOG_IN_X_WAY_WITH_SPEED: {
			NGStartFogLimitChange(1, timer, extra_timer);
			break;
		}
		case WEATHER_CHANGE_START_LIMIT_OF_DISTANCE_FOG_IN_X_WAY_WITH_SPEED: {
			NGStartFogLimitChange(2, timer, extra_timer);
			break;
		}
		case WEATHER_STOP_THE_X_CHANGE_LIMIT_OF_DISTANEC_FOG_EFFECT: {
			int32_t stopped = 0;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				NGProgressiveAction &pa = progressive_actions[i];
				if (pa.type == AZ_CHANGE_FOG_DENSITY && (pa.argument1_u16 >> 8) == (timer & 0xff)) {
					pa.type = AZ_NONE;
					stopped++;
				}
			}
			if (T4P_GETENV("T4P_DEBUG_FOG")) {
				fprintf(stderr, "FOGLIMIT: gc=%u flipeffect 230 stopped %d change(s) of the %s limit\n",
				        (uint32_t)GlobalCounter, stopped, timer == 1 ? "END" : timer == 2 ? "START" : "?");
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_ADD_VALUE_TO_X_VARIABLE: {
			variables_add_value_to_x_variable(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_X_VARIABLE_TO_VALUE: {
			variables_set_x_variable_to_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SUBTRACT_VALUE_FROM_X_VARIABLE: {
			variables_subtract_value_from_x_variable(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_VARIABLE_THE_BIT: {
			variables_set_in_x_variable_the_bit(timer, extra_timer);
			break;
		}
		case VARIABLES_CLEAR_IN_X_VARIABLE_THE_BIT: {
			variables_clear_in_x_variable_the_bit(timer, extra_timer);
			break;
		}
		// Flipeffects 236/237: Current Value <-> Store variable <&>. The DLL
		// (0x100a38ab / 0x100a38f0) ORs 0x100 into <&> and goes through its
		// ordinary variable reader/writer, whose store branch decodes the id
		// as index + width bits - NGStoreVariableGet/Set repeat that. Louvre
		// and Shadow of Darkness both carry the same community "enemy HP bar"
		// TriggerGroup, which reads store byte 0 (<&>=0x40) into Current Value
		// and overwrites it with a big number on the very next command.
		case VARIABLES_COPY_CURRENTVALUE_TO_X_STORE_VARIABLE: {
			NGStoreVariableSet(timer, NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_COPY_X_STORE_VARIABLE_TO_CURRENTVALUE: {
			NGNumericOperation(NG_SET, 0xff, NGStoreVariableGet(timer));
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NG_VARIABLES: flip 237 store %#x = %d -> CurrentValue\n", (uint32_t)timer, NGStoreVariableGet(timer));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_THE_X_TEXT_VARIABLE_TO_Y_TEXT_VALUE: {
			// Flipeffect 238: text variable <&> into text variable (E), both through
			// ConvertiCodText (1.3.0.7 handler 0x100a3935; the same in the 1.3.1.0
			// source). Codes and bounds: NGTextVariable (log 1186).
			const int8_t *source = NGTextVariable(NGConvertTextVariableCode(timer), NULL);
			if (source) {
				char copy[BIG_TEXT_ROOM_SIZE];   // the source may be the destination's own text
				strncpy(copy, (const char *)source, sizeof(copy) - 1);
				copy[sizeof(copy) - 1] = 0;
				NGWriteTextVariable(NGConvertTextVariableCode(extra_timer), copy);
			}
			break;
		}
		case VARIABLES_COPY_THE_X_NG_STRING_TO_Y_TEXT_VALUE: {
			// Flipeffect 239: <&> is an NG string index, (E) a text variable.
			//
			// The (E) ids are the SAME numbers the "#00xx" text placeholders
			// use - 0x20..0x23 for Text1..Text4 - which is not a guess: TRNG's
			// id translator (0x1009b9ec) passes the field straight through
			// except for two remaps, 0x36 -> Last Input Text and 0x37 -> Big
			// Text. Both have a store since log 1186 (NGTextVariable).
			char *source = NGGetString((int16_t)(timer | 0x8000));
			if (!source) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_COPY_THE_X_NG_STRING_TO_Y_TEXT_VALUE: NG string %u is missing", (uint32_t)timer);
				break;
			}

			const uint16_t code = NGConvertTextVariableCode(extra_timer);
			NGWriteTextVariable(code, source);

			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				const int8_t *destination = NGTextVariable(code, NULL);
				fprintf(stderr, "NG_MEMORY: flip 239 NG string %u -> text variable %#x = \"%s\"\n",
				        (uint32_t)timer, (uint32_t)code, destination ? (const char *)destination : "(none)");
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_ADD_TO_BIG_TEXT_THE_X_NG_STRING_WITH_SEPARATOR: {
			// Flipeffect 240: separator (E), then Extra NG string <&>, onto the Big
			// Text (1.3.0.7 handler 0x100a39ec; the same in the 1.3.1.0 source). A
			// missing string is passed to strcat unchecked there; the port appends
			// nothing (log 1186).
			const char *text = NGGetString((int16_t)(timer | 0x8000));
			if (!text) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 240: NG string %u is missing; nothing added to the Big Text (TRNG would crash)", (uint32_t)timer);
				break;
			}
			NGAppendBigTextSeparator(240, extra_timer);
			NGAppendToBigText(text);
			break;
		}
		case VARIABLES_CLEAR_THE_X_VARIABLE_GROUP: {
			// Flipeffect 241, "Clear the <&> variable group". Decoded from the
			// 1.3.0.7 DLL (0x100a3a4d, a six-way jump table at 0x100a8c17; a
			// <&> above 5 does nothing): every case is a memset over a slice
			// of TRNG's variable block (`*[0x101d9802]`, 0x388 bytes - the
			// same block savegame chunk 0x8038 dumps), so the slices below
			// are read off that block's layout:
			//   0x000 global alfa/beta/delta/timer (16)   0x010 Text1-4 (4x80)
			//   0x150 store variables (16x4)              0x190 last input text (80)
			//   0x1e0 last input number, 0x1e4 current value, 0x1e8 Big Text (400)
			//   0x378 local alfa/beta/delta/timer (16)
			// Coyote Creek 2 fires <&>=5 from ONESHOT floor triggers near the END
			// of three levels (Coyotetown, Eldorado, Cboss) - the globals its
			// puzzles count with are zeroed on the way out.
			bool clear_globals = false, clear_locals = false, clear_stores = false, clear_texts = false;
			switch (timer) {
				case 0: clear_globals = clear_locals = clear_stores = clear_texts = true; break;  // ALL (0x000..0x388)
				case 1: clear_globals = clear_locals = true; break;   // all common numeric
				case 2: clear_stores = true; break;
				case 3: clear_texts = true; break;
				case 4: clear_locals = true; break;
				case 5: clear_globals = true; break;
				default:
					NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_CLEAR_THE_X_VARIABLE_GROUP: group %u is not one TRNG knows (0-5); nothing cleared", (uint32_t)timer);
					break;
			}
			if (clear_globals) {
				ng_global_alfa = ng_global_beta = ng_global_delta = ng_global_timer = 0;
			}
			if (clear_locals) {
				ng_local_alfa = ng_local_beta = ng_local_delta = ng_local_timer = 0;
			}
			if (clear_stores) {
				memset(ng_store_variables, 0, sizeof(ng_store_variables));
			}
			if (clear_texts) {
				// Case 3 clears Text1-4 (0x10, 0x140 bytes) and then only the
				// FIRST byte of Big Text (`mov byte ptr [eax+0x1e8], 0`) - the
				// last input text between them is left alone. Case 0's whole-
				// block memset takes the rest with it.
				memset(ng_string1, 0, sizeof(ng_string1));
				memset(ng_string2, 0, sizeof(ng_string2));
				memset(ng_string3, 0, sizeof(ng_string3));
				memset(ng_string4, 0, sizeof(ng_string4));
				ng_text_big[0] = 0;
			}
			if (timer == 0) {
				memset(ng_last_text_input, 0, sizeof(ng_last_text_input));
				ng_last_input_number = 0;
				ng_current_value = 0;
				memset(ng_text_big, 0, sizeof(ng_text_big));
			}
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NG_VARIABLES: flip 241 cleared group %u (globals=%d locals=%d stores=%d texts=%d)\n",
				        (uint32_t)timer, clear_globals, clear_locals, clear_stores, clear_texts);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_ADD_TO_BIG_TEXT_THE_X_TEXT_VARIABLE_WITH_SEPARATOR: {
			// Flipeffect 242: separator (E), then text variable <&> (read without
			// ConvertiCodText - the reader takes 0x36 / 0x37 itself), onto the Big
			// Text (1.3.0.7 handler 0x100a3b4b; the same in the 1.3.1.0 source). The
			// separator goes on before the text is read, so the Big Text added to
			// itself repeats with the separator in between (log 1186).
			NGAppendBigTextSeparator(242, extra_timer);
			const int8_t *source = NGTextVariable(timer, NULL);
			if (source) {
				char copy[BIG_TEXT_ROOM_SIZE];
				strncpy(copy, (const char *)source, sizeof(copy) - 1);
				copy[sizeof(copy) - 1] = 0;
				NGAppendToBigText(copy);
			}
			break;
		}
		case VARIABLES_ADD_TO_BIG_TEXT_THE_X_NUMERIC_VARIABLE_WITH_SEPARATOR: {
			// Flipeffect 243: separator (E), then numeric variable <&> as "%d", or
			// as "MM:SS:d" for the two timers 0x33 / 0x73, onto the Big Text
			// (1.3.0.7 handler 0x100a3bb5, ConvertiCodVar 0x1007dfd7: 0xff -> 0x800,
			// 0x35 -> 0x200; the same in the 1.3.1.0 source; log 1186).
			NGAppendBigTextSeparator(243, extra_timer);
			const int32_t value = NGNumericGetVariable(timer);
			if (timer == 0x33 || timer == 0x73) {
				NGAppendToBigText(NGFormatTimer(value));
			} else {
				char number[16];
				snprintf(number, sizeof(number), "%d", value);
				NGAppendToBigText(number);
			}
			break;
		}
		case VARIABLES_COPY_TO_X_NUMERIC_VARIABLE_THE_SAVEGAME_MEMORY_VALUE: {
			variables_copy_to_x_numeric_variable_the_savegame_memory_value(timer, extra_timer);
			break;
		}
		case VARIABLES_COPY_FROM_X_NUMERIC_VARIABLE_THE_SAVEGAME_MEMORY_VALUE: {
			variables_copy_from_x_numeric_variable_the_savegame_memory_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_SAVEGAME_MEMORY_THE_VALUE: {
			variables_set_in_x_savegame_memory_the_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_SAVEGAME_MEMORY_THE_BIT: {
			variables_set_in_x_savegame_memory_the_bit(timer, extra_timer);
			break;
		}
		case VARIABLES_CLEAR_IN_X_SAVEGAME_MEMORY_THE_BIT: {
			variables_clear_in_x_savegame_memory_the_bit(timer, extra_timer);
			break;
		}
		case VARIABLES_ADD_TO_X_SAVEGAME_MEMORY_THE_VALUE: {
			variables_add_to_x_savegame_memory_the_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SUBTRACT_FROM_X_SAVEGAME_MEMORY_THE_VALUE: {
			variables_subtract_to_x_savegame_memory_the_value(timer, extra_timer);
			break;
		}
		case VARIABLES_MULTIPLY_X_VARIABLE_BY_VALUE: {
			variables_multiply_x_variable_by_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_NUMERIC_VARIABLE_THE_NEGATIVE_VALUE: {
			variables_set_in_x_numeric_variable_the_negative_value(timer, extra_timer);
			break;
		}
		case VARIABLES_DIVIDE_X_VARIABLE_BY_VALUE: {
			variables_divide_x_variable_by_value(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_SAVEGAME_MEMORY_THE_NEGATIVE_VALUE: {
			// Flipeffect 254: savegame field <&> = (E) - 128 (handler 0x100a3f9d:
			// zone 0x100, `sub edx,0x80`, the zone writer 0x1009baa4), the
			// savegame-memory twin of 252.
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			NGNumericSetSavegameValue(timer, (int32_t)extra_timer - 128);
			break;
		}
		// The Selected Item memory WRITE family, flipeffects 255/257-261/275.
		// Decoded from Tomb_NextGeneration.dll 1.3.0.7 (handlers 0x100a3ff4,
		// 0x100a408d, 0x100a40e7, 0x100a413c, 0x100a4181, 0x100a41e1,
		// 0x100a47c4): <&> is the FIELD for every one of them except 257,
		// where <&> is the numeric variable and (E) the field - the mirror of
		// 256. All go through the zone writer at 0x1009baa4, which stores the
		// field's declared width; NGSetSelectedItemMemory repeats that.
		//
		// 259 is odd and is transcribed as found: it WRITES `1 << (E)` without
		// reading the field first (0x100a4158: mov edx,1 / shl edx,cl / push),
		// unlike 260 beside it and unlike the savegame-zone pair 247/248, which
		// both read-modify-write. So on the original "set the bit" replaces the
		// whole field with that one bit. No installed level uses 259; the
		// note-level log below is there so the first one that does says so.
		case VARIABLES_SET_IN_X_SELECTED_ITEM_MEMORY_THE_VALUE: {
			// Flipeffect 255: field <&> = (E), the raw byte.
			NGSetSelectedItemMemory(timer, extra_timer);
			break;
		}
		case VARIABLES_COPY_TO_X_NUMERIC_VARIABLE_THE_SELECTED_ITEM_MEMORY: {
			// Flipeffect 256. <&> = numeric variable, (E) = a field of the
			// SELECTED ITEM's memory zone (the DLL's zone 0x400 - see
			// NGGetSelectedItemMemory for how the field table was decoded).
			{
				int32_t mem = NGGetSelectedItemMemory(extra_timer);
				NGNumericOperation(NG_SET, timer, mem);
				if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
					fprintf(stderr, "NG_MEMORY: flip 256 selected_item=%d field=%u -> %d, into variable %u (now %d)\n",
					        ng_selected_item_index, (uint32_t)extra_timer, mem, (uint32_t)timer, NGNumericGetVariable(timer));
					fflush(stderr);
				}
			}
			break;
		}
		case VARIABLES_COPY_FROM_X_NUMERIC_VARIABLE_TO_SELECTED_ITEM_MEMORY: {
			// Flipeffect 257: field (E) = numeric variable <&>. TRBiohazard
			// level 6's TriggerGroup 11 copies a found item's whole pose (fields
			// 25-30) onto item 1684 this way; ABC's TriggerGroup 134 sets a
			// MUTANT's Custom_C (23) from a big number.
			int32_t value = NGNumericGetVariable(timer);
			NGSetSelectedItemMemory(extra_timer, value);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 257 variable %u = %d -> selected item %d field %u\n",
				        (uint32_t)timer, value, ng_selected_item_index, (uint32_t)extra_timer);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_ADD_TO_X_SELECTED_ITEM_MEMORY_THE_VALUE: {
			// Flipeffect 258: field <&> += (E).
			NGSetSelectedItemMemory(timer, NGGetSelectedItemMemory(timer) + (int32_t)extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_SELECTED_ITEM_MEMORY_THE_BIT: {
			// Flipeffect 259: field <&> = 1 << (E) - a WRITE, not an OR (see the
			// family comment above).
			NGLog(NG_LOG_TYPE_NOTE,
			      "VARIABLES_SET_IN_X_SELECTED_ITEM_MEMORY_THE_BIT: field %u <- 1<<%u; TRNG's handler REPLACES the field rather than OR-ing into it, and so does this",
			      (uint32_t)timer, (uint32_t)extra_timer);
			NGSetSelectedItemMemory(timer, (int32_t)(1u << (extra_timer & 31)));
			break;
		}
		case VARIABLES_CLEAR_IN_X_SELECTED_ITEM_MEMORY_THE_BIT: {
			// Flipeffect 260: field <&> &= ~(1 << (E)). TRBiohazard level 7:
			// Organizer 15 -> TriggerGroup 67 clears bit 11 of field 39 ("Flags
			// of Item") on a SAS - ai_bits PATROL1 - so the guard in room 76
			// stops patrolling and engages once Lara enters rooms 6/7/76/77.
			NGSetSelectedItemMemory(timer, NGGetSelectedItemMemory(timer) & ~(int32_t)(1u << (extra_timer & 31)));
			break;
		}
		case VARIABLES_SET_IN_X_SELECTED_ITEM_MEMORY_THE_BIG_NUMBER_VALUE: {
			// Flipeffect 261: field <&> = Parameters=PARAM_BIG_NUMBERS[(E)]
			// (0x100a4205: `mov dx, [ecx*2 + 0x101d8677]`, the same table 263
			// reads).
			if (extra_timer >= MAX_NG_BIG_NUMBERS) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_SET_IN_X_SELECTED_ITEM_MEMORY_THE_BIG_NUMBER_VALUE: big number id %u out of range", (uint32_t)extra_timer);
				break;
			}
			NGSetSelectedItemMemory(timer, current_big_numbers[extra_timer].big_number);
			break;
		}
		case VARIABLES_SET_IN_X_SAVEGAME_MEMORY_THE_BIG_NUMBER_VALUE: {
			// Flipeffect 262: savegame field <&> = Parameters=PARAM_BIG_NUMBERS[(E)]
			// (handler 0x100a4229 reads the u16 table 0x101d8677, as 261 / 263 do).
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			if (extra_timer >= MAX_NG_BIG_NUMBERS) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_SET_IN_X_SAVEGAME_MEMORY_THE_BIG_NUMBER_VALUE: big number id %u out of range", (uint32_t)extra_timer);
				break;
			}
			NGNumericSetSavegameValue(timer, current_big_numbers[extra_timer].big_number);
			break;
		}
		case VARIABLES_SET_IN_X_NUMBERIC_VARIABLE_THE_BIG_NUMBER_VALUE: {
			// Flipeffect 263: <&> variable = Parameters=PARAM_BIG_NUMBERS[(E)].
			// "Big" only means "wider than the byte a trigger's own (E) field
			// can hold" - the DLL reads the table as u16 (0x101d8677, indexed
			// by (E) with stride 2), which is what current_big_numbers stores.
			if (extra_timer >= MAX_NG_BIG_NUMBERS) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_SET_IN_X_NUMBERIC_VARIABLE_THE_BIG_NUMBER_VALUE: big number id %u out of range", (uint32_t)extra_timer);
				break;
			}
			NGNumericOperation(NG_SET, timer, current_big_numbers[extra_timer].big_number);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 263 big number [%u]=%u -> variable %u (now %d)\n",
				        (uint32_t)extra_timer, current_big_numbers[extra_timer].big_number,
				        (uint32_t)timer, NGNumericGetVariable(timer));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_START_THE_X_TRNG_TIMER_TO_MODE: {
			variables_start_the_x_trng_timer_in_mode(timer, extra_timer);
			break;
		}
		case VARIABLES_STOP_THE_X_TRNG_TIMER: {
			variables_stop_the_x_trng_timer(timer, extra_timer);
			break;
		}
		case VARIABLES_INITIALIZE_TRNG_TIMER_TO_X_SECONDS: {
			variables_initialize_the_x_trng_timer_to_seconds(timer, extra_timer);
			break;
		}
		case VARIABLES_INITIALIZE_X_TRNG_TIMER_TO_BIG_NUMBER_SECONDS: {
			variables_initialize_the_x_trng_timer_to_big_number_seconds(timer, extra_timer);
			break;
		}
		case VARIABLES_INITIALIZE_X_TRNG_TIMER_TO_FRAME_TICKS: {
			variables_initialize_the_x_trng_timer_to_frame_ticks(timer, extra_timer);
			break;
		}
		case VARIABLES_SHOW_X_TRNG_TIMER_IN_POSITION: {
			variables_show_x_trng_timer_in_position(timer, extra_timer);
			break;
		}
		case VARIABLES_HIDE_X_TRNG_TIMER_IN_SECONDS: {
			variables_hide_the_x_trng_timer_in_seconds(timer, extra_timer);
			break;
		}
		case VARIABLES_COPY_X_NUMERIC_VARIABLE_TO_CURRENTVALUE: {
			// Flipeffect 271, the mirror of 272 below. No (E).
			ng_current_value = NGNumericGetVariable(timer);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 271 variable %u -> CurrentValue=%d\n", (uint32_t)timer, ng_current_value);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_CURRENTVALUE_TO_X_NUMBERIC_VALUE: {
			// Flipeffect 272. <&> is a #VAR_NORMALS# numeric variable and there
			// is no (E) - the manual gives 272 a `_T_H` block and no `_E_H`,
			// which is how that list spells "no second parameter".
			//
			// CurrentValue is TRNG's scratch accumulator, already modelled here
			// as ng_current_value: NGNumericOperation writes it when an
			// operation targets it, the savegame carries it, and NGLevelSetup
			// zeroes it. So this is the plain assignment it looks like.
			NGNumericOperation(NG_SET, timer, ng_current_value);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 272 CurrentValue=%d -> variable %u (now %d)\n",
				        ng_current_value, (uint32_t)timer, NGNumericGetVariable(timer));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_ADD_TO_X_SAVEGAME_MEMORY_THE_CURRENTVALUE: {
			// Flipeffect 273: savegame field <&> += CurrentValue (handler
			// 0x100a4709: zone 0x100 read, variable 0x800, sum written back).
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			NGNumericSetSavegameValue(timer, NGNumericGetSavegameValue(timer) + NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_SUBTRACT_FROM_X_SAVEGAME_MEMORY_THE_CURRENTVALUE: {
			// Flipeffect 274: savegame field <&> -= CurrentValue (handler 0x100a4766).
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			NGNumericSetSavegameValue(timer, NGNumericGetSavegameValue(timer) - NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_ADD_TO_SELECTED_ITEM_MEMORY_THE_CURRENTVALUE: {
			// Flipeffect 275: field <&> += Current Value (0x100a47c4 reads the
			// field, then variable 0x800, and writes the sum).
			NGSetSelectedItemMemory(timer, NGGetSelectedItemMemory(timer) + NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_SUBTRACT_TO_SELECTED_ITEM_MEMORY_THE_CURRENTVALUE: {
			// Flipeffect 276: selected-item field <&> -= CurrentValue (handler
			// 0x100a4822, zone 0x400 - the mirror of 275). The manual's and the
			// source's comment call it "Savegame Memory"; the code is the item zone.
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			NGSetSelectedItemMemory(timer, NGGetSelectedItemMemory(timer) - NGNumericGetVariable(0xff));
			break;
		}
		// The Code Memory family, flipeffects 277-283 (and 342 below): zone
		// 0x200 of the DLL's memory reader, 24 tomb4.exe globals by field index
		// - see NGGetCodeMemory for the table. Handlers 0x100a4880..0x100a4a56:
		// <&> is always the field; "CurrentValue" is variable 0x800 (our 0xff);
		// 281/282 read-modify-write the bit (unlike the item zone's 259).
		case VARIABLES_COPY_FROM_X_CODE_MEMORY_TO_CURRENTVALUE: {
			NGNumericOperation(NG_SET, 0xff, NGGetCodeMemory(timer));
			break;
		}
		case VARIABLES_COPY_FROM_CURRENTVALUE_TO_X_CODE_MEMORY: {
			// Flipeffect 278. TRBiohazard level 6's TriggerGroup 11 writes field
			// 23, the vehicle index, from Current Value.
			NGSetCodeMemory(timer, NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_SET_IN_X_CODE_MEMORY_THE_VALUE: {
			NGSetCodeMemory(timer, extra_timer);
			break;
		}
		case VARIABLES_ADD_TO_X_CODE_MEMORY_THE_VALUE: {
			NGSetCodeMemory(timer, NGGetCodeMemory(timer) + (int32_t)extra_timer);
			break;
		}
		case VARIABLES_SET_IN_X_CODE_MEMORY_THE_BIT: {
			NGSetCodeMemory(timer, NGGetCodeMemory(timer) | (int32_t)(1u << (extra_timer & 31)));
			break;
		}
		case VARIABLES_CLEAR_IN_X_CODE_MEMORY_THE_BIT: {
			NGSetCodeMemory(timer, NGGetCodeMemory(timer) & ~(int32_t)(1u << (extra_timer & 31)));
			break;
		}
		case VARIABLES_ADD_TO_X_CODE_MEMORY_THE_CURRENTVALUE: {
			NGSetCodeMemory(timer, NGGetCodeMemory(timer) + NGNumericGetVariable(0xff));
			break;
		}
		case VARIABLES_INVERT_THE_SIGN_OF_X_NUMERIC_VALUE: {
			variables_numeric_invert_the_sign_of_x_numeric_value(timer, extra_timer);
			break;
		}
		case VARIABLES_ADD_TO_CURRENTVALUE_THE_X_NUMERIC_VARIABLE: {
			// Flipeffect 285 (0x100a4b05): CurrentValue += variable <&>, the
			// same shape as 287/288 beside it.
			ng_current_value += NGNumericGetVariable(timer);
			break;
		}
		case VARIABLES_SUBTRACT_FROM_CURRENTVALUE_THE_X_NUMERIC_VARIABLE: {
			// Flipeffect 286 (0x100a4b79): CurrentValue -= variable <&>. Mists
			// of Avalon's single use.
			ng_current_value -= NGNumericGetVariable(timer);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 286 CurrentValue -= variable %u -> %d\n", (uint32_t)timer, ng_current_value);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_DIVIDE_CURRENTVALUE_BY_X_NUMERIC_VARIABLE: {
			// Flipeffect 287. SIGNED integer division, straight onto
			// CurrentValue (the DLL does `cdq; idiv`), and a zero divisor is
			// skipped with a diagnostic rather than trapping - the DLL prints a
			// message and leaves CurrentValue alone in that case too.
			int32_t divisor = NGNumericGetVariable(timer);
			if (divisor == 0) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_DIVIDE_CURRENTVALUE_BY_X_NUMERIC_VARIABLE: variable %u is zero, CurrentValue left unchanged", (uint32_t)timer);
				break;
			}
			ng_current_value /= divisor;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 287 CurrentValue /= variable %u (%d) -> %d\n", (uint32_t)timer, divisor, ng_current_value);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_MULTIPLY_CURRENTVALUE_BY_X_NUMERIC_VARIABLE: {
			// Flipeffect 288.
			int32_t multiplier = NGNumericGetVariable(timer);
			ng_current_value *= multiplier;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 288 CurrentValue *= variable %u (%d) -> %d\n", (uint32_t)timer, multiplier, ng_current_value);
				fflush(stderr);
			}
			break;
		}
		case SWITCH_PERFORM_THE_X_SWITCH_SCRIPT_COMMAND: {
			// Flipeffect 289: perform the Switch= record the whole timer word names
			// (handler 0x100a4cfc; trng_triggergroup.cpp, log 1189).
			NGSwitchPerform(((uint32_t)extra_timer << 8) | (uint32_t)timer);
			break;
		}
		case ORGANIZER_RESUME_X_ORGANIZER_IN_Y_WAY: {
			// Flipeffect 290: resume Organizer <&> - the timer's LOW byte only - in
			// (E) way (handler 0x100a4d20 in Tomb_NextGeneration.dll 1.3.0.7, and
			// Paolone's 1.3.1.0 source, which agree; log 1189). Each way is exactly
			// one of 376-378 below: (E) 0 from the first command, 1 the next command
			// at once, 2 the next command in its own time. TRNG masks (E) to seven
			// bits. With another (E) its "at once" flag is a local nothing has set
			// (stack garbage) and the Organizer is enabled either way; here a log
			// line and nothing done. No installed game uses 290.
			switch (extra_timer & 0x7f) {
				case 0:
					organizer_resume_from_first_command(timer, 0);
					break;
				case 1:
					organizer_resume_from_next_command_immediate(timer, 0);
					break;
				case 2:
					organizer_resume_from_next_command_in_its_own_time(timer, 0);
					break;
				default:
					NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 290: Organizer %u with way (E) %u - TRNG offers 0-2 and reads an unset flag for the rest; nothing done",
					      (uint32_t)timer, (uint32_t)(extra_timer & 0x7f));
					break;
			}
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 290 Organizer %u way %u\n", (uint32_t)timer, (uint32_t)(extra_timer & 0x7f));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_TO_X_NUMERIC_VARIABLE_THE_Y_COLOR_RGB: {
			// Flipeffect 291: numeric variable <&> = ColorRGB= colour (E), packed as
			// TRNG packs it when it reads the script (blue | green << 8 | red << 16);
			// an id the level does not define writes nothing (handler 0x100a4e52:
			// id table 0x1025ec6e, -1 = break).
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			if (extra_timer < MAX_NG_COLOR_RGB && current_color_rgbs[extra_timer].defined) {
				const NG_COLOR_RGB &c = current_color_rgbs[extra_timer];
				NGNumericOperation(NG_SET, timer, (int32_t)c.b | ((int32_t)c.g << 8) | ((int32_t)c.r << 16));
			}
			break;
		}
		// 292, 294-296 and 307 (log 1187): the Selected Slot / Selected Animation
		// memory, read in Tomb_NextGeneration.dll 1.3.0.7 (handlers 0x100a4ebd,
		// 0x100a4f34, 0x100a4f8e, 0x100a4fe8, 0x100a53d3) beside Paolone's source;
		// they agree. No installed game uses them (only 293, reading field 9).
		case VARIABLES_SET_THE_X_SLOT_AS_SELECTED_SLOT_MEMORY: {
			// 292: the WHOLE timer word (a slot number does not fit a byte),
			// stored unchecked as the DLL stores it (a short at 0x1036c1a0); the
			// zone's reader and writer check it.
			ng_selected_slot_index = (int16_t)full_timer;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 292 selected slot = %d\n", ng_selected_slot_index);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_FROM_SELECTED_SLOT_MEMORY_TO_X_NUMERIC_VARIABLE: {
			// Flipeffect 293: <&> variable = SelectedSlotMemory[(E)].
			int32_t mem = NGGetSelectedSlotMemory(extra_timer);
			NGNumericOperation(NG_SET, timer, mem);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 293 selected_slot=%d field=%u -> %d, into variable %u (now %d)\n",
				        ng_selected_slot_index, (uint32_t)extra_timer, mem, (uint32_t)timer, NGNumericGetVariable(timer));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_FROM_X_NUMERIC_VARIABLE_TO_SELECTED_SLOT_MEMORY: {
			// 294: SelectedSlotMemory[(E)] = <&> variable.
			int32_t value = NGNumericGetVariable(timer);
			NGSetSelectedSlotMemory(extra_timer, value);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 294 variable %u = %d -> selected slot %d field %u\n",
				        (uint32_t)timer, value, ng_selected_slot_index, (uint32_t)extra_timer);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_FROM_SELECTED_ANIMATION_MEMORY_TO_X_NUMERIC_VARIABLE: {
			// 295: <&> variable = SelectedAnimationMemory[(E)].
			int32_t mem = NGGetSelectedAnimationMemory(extra_timer);
			NGNumericOperation(NG_SET, timer, mem);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 295 selected_animation=%d field=%u -> %d, into variable %u (now %d)\n",
				        ng_selected_animation_index, (uint32_t)extra_timer, mem, (uint32_t)timer, NGNumericGetVariable(timer));
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_FROM_X_NUMERIC_VARIABLE_TO_SELECTED_ANIMATION_MEMORY: {
			// 296: SelectedAnimationMemory[(E)] = <&> variable.
			int32_t value = NGNumericGetVariable(timer);
			NGSetSelectedAnimationMemory(extra_timer, value);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 296 variable %u = %d -> selected animation %d field %u\n",
				        (uint32_t)timer, value, ng_selected_animation_index, (uint32_t)extra_timer);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_SET_THE_X_ANIMATION_AS_SELECTED_ANIMATION_MEMORY: {
			// 307: the whole timer word, unchecked (a short at 0x1036c1a2).
			// The number is the level's ABSOLUTE animation index (anims[]), as
			// NGLE's list gives it.
			ng_selected_animation_index = (int16_t)full_timer;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 307 selected animation = %d\n", ng_selected_animation_index);
				fflush(stderr);
			}
			break;
		}
		// Flipeffects 297-301, the index conversions (handlers 0x100a5042,
		// 0x100a509a, 0x100a512c, 0x100a5179, 0x100a51c7). Read from
		// Tomb_NextGeneration.dll 1.3.0.7 and Paolone's 1.3.1.0 source, which agree;
		// no installed game uses one (log 1185). TRNG indexes its tables with the
		// value unchecked; here a value outside a table reads as the table's own
		// "none" (-1), so 297 keeps the value it was given, as TRNG does for -1.
		case VARIABLES_CONVERT_THE_X_NGLE_ROOM_INDEX_IN_TOMB_ROOM_INDEX_TO_CURRENTVALUE: {
			// 297: CurrentValue = the level's room for NGLE room <&>, the WHOLE
			// timer word (a room number does not fit a byte); -1 keeps <&>.
			int32_t ngle_room = (uint16_t)full_timer;
			int32_t room = (ngle_room < NG_ROOM_REMAP_TABLE_SIZE) ? ng_room_remap_table[ngle_room].room_index : -1;
			NGNumericOperation(NG_SET, 0xff, room == -1 ? ngle_room : room);
			break;
		}
		case VARIABLES_CONVERT_THE_TOMB_ROOM_INDEX_TO_NGLE_ROOM_INDEX_IN_CURRENTVALUE: {
			// 298: CurrentValue (a room of the level) = the first NGLE room that
			// names it; unchanged when none does.
			int32_t value = NGNumericGetVariable(0xff);
			for (int32_t i = 0; i < NG_ROOM_REMAP_TABLE_SIZE; i++) {
				if (ng_room_remap_table[i].room_index == value) {
					NGNumericOperation(NG_SET, 0xff, i);
					break;
				}
			}
			break;
		}
		case VARIABLES_CONVERT_THE_NGLE_ROOM_INDEX_TO_TOMB_ROOM_INDEX_IN_CURRENTVALUE: {
			// 299: CurrentValue = the level's room for NGLE room CurrentValue -
			// unlike 297, -1 is written as it is.
			int32_t value = NGNumericGetVariable(0xff);
			int32_t room = (value >= 0 && value < NG_ROOM_REMAP_TABLE_SIZE) ? ng_room_remap_table[value].room_index : -1;
			NGNumericOperation(NG_SET, 0xff, room);
			break;
		}
		case VARIABLES_CONVERT_THE_TOMB_ITEM_INDEX_TO_NGLE_ITEM_INDEX_IN_CURRENTVALUE: {
			// 300: CurrentValue (an item of the level) = its NGLE index, -1 and an
			// error line when the script cannot name it (GetNgleIndice 0x100606c8).
			int32_t value = NGNumericGetVariable(0xff);
			int32_t ngle = -1;
			if (value >= 0) {
				for (int32_t i = 0; i < NG_SCRIPT_ID_TABLE_SIZE; i++) {
					if (ng_script_id_table[i].script_index == value) {
						ngle = i;
						break;
					}
				}
			}
			if (ngle == -1)
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 300: cannot locate the NGLE index for item %d", value);
			NGNumericOperation(NG_SET, 0xff, ngle);
			break;
		}
		case VARIABLES_CONVERT_THE_NGLE_ITEM_INDEX_TO_TOMB_ITEM_INDEX_IN_CURRENTVALUE: {
			// 301: CurrentValue = the item NGLE index CurrentValue names, -1 if none.
			NGNumericOperation(NG_SET, 0xff, NGScriptItemIndex(NGNumericGetVariable(0xff)));
			break;
		}
		case VARIABLES_SAVE_THE_COORDINATES_AND_FACING_OF_ITEM_INDEX_IN_CURRENTVALUE: {
			// Flipeffect 302 (log 1200; TRNG 1.3.0.7 handler 0x100a5214 calls
			// AggiungiItemMosso 0x1004aa12, Tomb_NextGeneration.cpp 14767): the item
			// whose TOMB index CurrentValue holds joins TRNG's moved-items list, so
			// every later save writes its position, facing and "invisible" bit
			// (chunk 0x8006) and a load puts them back. TRNG takes the value as a
			// WORD: -1 (flipeffect 301's "no such item") is 65535, and anything
			// above 1023 is refused with an error line; an item already listed is
			// left as it is; a full list (1024) refuses with a warning - the port's
			// NGAddItemMoved logs that one. The port also refuses an index that is
			// not one of the level's own items (a flare, a free slot): nothing
			// there survives a load, and a load would link the slot into a room's
			// draw list.
			const uint16_t index = (uint16_t)NGNumericGetVariable(0xff);
			if (index > 1023) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 302: invalid index of item (%d) whose position should be saved", (int32_t)index);
				break;
			}
			if ((int32_t)index >= level_items) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 302: item %d is not one of the level's %d items - not listed",
				      (int32_t)index, level_items);
				break;
			}
			NGAddItemMoved(index);
			Log(2, "Flipeffect 302: item %d (slot %d) is in the moved-items list (%d listed)",
			    (int32_t)index, (int32_t)items[index].object_number, moved_item_indicies_count);
			break;
		}
		case VARIABLES_GENERATE_IN_X_NUMERIC_VARIABLE_THE_RANDOM_NUMBER: {
			variables_generate_in_x_numeric_variable_the_random_number(timer, extra_timer);
			break;
		}
		case VARIABLES_GENERATE_IN_X_NUMERIC_VARIABLE_A_RANDOM_CURRENTVALUE: {
			// Flipeffect 304: numeric variable <&> = a random number from 0 to
			// CurrentValue - 1 (handler 0x100a5298 calls TRNG's Casuale 0x10037ae4:
			// rand(), reduced modulo the argument when not below it). With
			// CurrentValue 0 TRNG divides by zero and Windows stops the game; here
			// the result is 0 (an error of the original corrected). The engine's own
			// generator stands in for the C library's, as in 303.
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			int32_t range = NGNumericGetVariable(0xff);
			int32_t roll = 0;
			if (range == 0)
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 304: CurrentValue is 0 - TRNG divides by zero here; the variable gets 0");
			else
				roll = (int32_t)GetRandomControl() % range;
			NGNumericOperation(NG_SET, timer, roll);
			break;
		}
		case VARIABLES_PERFORM_OPERATION_X_NUMERICVARIABLE_AND_NUMBER: {
			// Flipeffect 305: numeric variable <&> &= (E) (handler 0x100a52fa).
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			NGNumericOperation(NG_SET, timer, NGNumericGetVariable(timer) & (int32_t)extra_timer);
			break;
		}
		case VARIABLES_LOG_PRINT_IN_LOG_FILE_THE_X_EXTRA_NG_STRING: {
			// Flipeffect 308: TRNG writes Extra NG string <&>, its variable
			// placeholders filled in, to its log; here it goes to ours.
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			const char *text = NGGetString((int16_t)(timer | 0x8000));
			NGLog(NG_LOG_TYPE_PRINT, "Flipeffect 308: %s", text ? NGSubstituteVariablePlaceholders(text) : "(no such string)");
			break;
		}
		case VARIABLES_LOG_PRINT_THE_VALUE_OF_X_NUMERIC_VARIABLE_IN_E_FORMAT: {
			// Flipeffect 309: the value of numeric variable <&> to the log, in
			// binary (E bit 4), hexadecimal (bit 2) and decimal (bit 1), in that
			// order, as TRNG writes it.
		// Read from Tomb_NextGeneration.dll 1.3.0.7 (the build most games ship) and
		// Paolone's 1.3.1.0 source, which agree; no installed game uses it (log 1185).
			int32_t value = NGNumericGetVariable(timer);
			char line[160];
			int n = snprintf(line, sizeof(line), "variable %u =", (uint32_t)timer);
			if (extra_timer & 4) {
				n += snprintf(line + n, sizeof(line) - n, " %%");
				for (int b = 31; b >= 0; b--)
					n += snprintf(line + n, sizeof(line) - n, "%c", ((uint32_t)value >> b) & 1 ? '1' : '0');
			}
			if (extra_timer & 2)
				n += snprintf(line + n, sizeof(line) - n, " $%X", (uint32_t)value);
			if (extra_timer & 1)
				snprintf(line + n, sizeof(line) - n, " %d", value);
			NGLog(NG_LOG_TYPE_PRINT, "Flipeffect 309: %s", line);
			break;
		}
		case INVENTORY_POP_UP_INVENTORY_TO_SELECT_X_ITEM_IN_WAY: {
			// Flipeffect 306 (0x100a5350): <&> is an inventory-item INDEX (the
			// same table flips 47-50 use), (E) 1 = complain when missing. TRNG
			// does nothing of its own here: if `have_i_got_object(slot)` it
			// writes the slot into the exe's ItemSlotRichiesto (0x4ac060,
			// our GLOBAL_enterinventory) and the exe's control loop opens the
			// inventory on it exactly as a keyhole would - so the presentation
			// is whatever the game's inventory is (stock ring, or the
			// ClassicInventory plugin, whose OpeningState reads the same
			// pInventoryRequiredSlotItem to pre-select; ours carries it as
			// cinv_open_preselect). If missing and (E)=1 it plays the
			// CUST_SFX TS_MISSING_REQUIRED_ITEM sound (default 2, SFX_LARA_NO;
			// a CUST_SFX record replaces it since log 789) at Lara.
			// Both installed uses (Mists of Avalon TriggerGroup 2 in script
			// levels 15/16) are in test levels the game does not ship.
			int16_t slot = NGGetInventoryObjectIDForByte(timer);
			if (slot == NO_ITEM)
				break;
			if (have_i_got_object(slot)) {
				GLOBAL_enterinventory = slot;
			} else if (extra_timer == 1) {
				SoundEffect(NGCustSfx(NG_TS_MISSING_REQUIRED_ITEM), &lara_item->pos, SFX_ALWAYS);
			}
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 306 item index %u = slot %d, have=%d -> GLOBAL_enterinventory=%d\n",
				        (uint32_t)timer, slot, have_i_got_object(slot) ? 1 : 0, GLOBAL_enterinventory);
				fflush(stderr);
			}
			break;
		}
		case COLLISION_SET_THE_X_SIDE_OF_CLOSED_SECTOR_AS_NON_HANGABLE_FROM_LARA: {
			// Flipeffect 330 (0x100a553b) - see NGNonHangableSide (log 836).
			NGNonHangableSide(timer);
			break;
		}
		case CUSTOM_BAR_SHOW_THE_X_CUSTOM_BAR_ON_SCREEN_FOR_SECONDS: {
			// Flipeffect 331. <&> is a BAR_ constant (only BAR_CUSTOM1..4 are
			// valid here), (E) a duration in seconds, 0 meaning "until hidden".
			NGCustomBarShow(timer, extra_timer);
			break;
		}
		case CUSTOM_BAR_HIDE_THE_X_CUSTOM_BAR: {
			NGCustomBarHide(timer);
			break;
		}
		case FLIPMAP_ALTERNATIVE_CONTINOUSLY_THE_X_FLIPMAP_WITH_THE_E_FRAME_INTERVAL: {
			flipmap_alternative_continuously(timer, extra_timer);
			break;
		}
		case FLIPMAP_STOP_THE_ALTERNATE_OF_X_FLIPMAP_LETTING_THE_E_FLIPMAP_TYPE: {
			flipmap_stop_alternate(timer, extra_timer);
			break;
		}
		case VARIABLES_SET_THE_X_INVENTORY_ITEM_AS_SELECTED_INVENTORY_MEMORY: {
			variables_set_the_x_inventory_item_as_selected_inventory_memory(timer, extra_timer);
			break;
		}
		case VARAIBLES_COPY_FROM_X_NUMERIC_VARIABLE_TO_E_INVENTORY_MEMORY: {
			// Flipeffect 336, and note the direction: FROM the variable TO the
			// memory. (E) is a field of the inventory item that flipeffect 335
			// selected (the DLL's zone 0x2000).
			NGSetInventoryMemory(extra_timer, NGNumericGetVariable(timer));
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 336 variable %u (=%d) -> inventory item %u field %u\n",
				        (uint32_t)timer, NGNumericGetVariable(timer),
				        (uint32_t)ng_selected_inventory_item_memory, (uint32_t)extra_timer);
				fflush(stderr);
			}
			break;
		}
		// Flipeffects 337-339, the rest of the inventory memory (log 1188), as
		// Tomb_NextGeneration.dll 1.3.0.7 has them (handlers 0x100a59d5,
		// 0x100a5a0e, 0x100a5a57; Paolone's 1.3.1.0 source agrees). Note which
		// number is the FIELD: <&> in 337 / 338, (E) in 336 / 339.
		case VARIABLES_SET_IN_X_INVENTORY_MEMORY_THE_E_VALUE: {
			// 337: field <&> = the (E) number itself.
			NGSetInventoryMemory(timer, extra_timer);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 337 value %u -> inventory item %u field %u\n",
				        (uint32_t)extra_timer, (uint32_t)ng_selected_inventory_item_memory, (uint32_t)timer);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_SET_IN_X_INVENTORY_MEMORY_THE_E_BIG_NUMBER: {
			// 338: field <&> = Parameters=PARAM_BIG_NUMBERS[(E)], the u16 table
			// 0x101d8677 read zero-extended (`xor eax, eax / mov ax`), as 261-263.
			if (extra_timer >= MAX_NG_BIG_NUMBERS) {
				NGLog(NG_LOG_TYPE_ERROR, "VARIABLES_SET_IN_X_INVENTORY_MEMORY_THE_E_BIG_NUMBER: big number id %u out of range", (uint32_t)extra_timer);
				break;
			}
			NGSetInventoryMemory(timer, current_big_numbers[extra_timer].big_number);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 338 big number [%u]=%u -> inventory item %u field %u\n",
				        (uint32_t)extra_timer, current_big_numbers[extra_timer].big_number,
				        (uint32_t)ng_selected_inventory_item_memory, (uint32_t)timer);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_COPY_TO_X_NUMERIC_VARIBLE_THE_E_INVENTORY_MEMORY: {
			// 339: variable <&> = field (E) of the selected inventory item.
			NGNumericOperation(NG_SET, timer, NGGetInventoryMemory(extra_timer));
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 339 inventory item %u field %u -> variable %u (now %d)\n",
				        (uint32_t)ng_selected_inventory_item_memory, (uint32_t)extra_timer,
				        (uint32_t)timer, NGNumericGetVariable(timer));
				fflush(stderr);
			}
			break;
		}
		case LARA_SWAP_MESH_OF_X_LARA_SLOTS_WITH_THAT_OF_E_SLOT: {
			// 340: <&> is a RAW slot id (the #LARA_OTHER_SLOTS# list stores
			// them verbatim - handler 0x100a5ab1 passes it straight through);
			// only (E) resolves, via the SWAP_MESH_SLOT list.
			int32_t f340_other = NGResolveSwapMeshSlot((uint8_t)extra_timer, 340);
			if (f340_other >= 0) {
				NGSwapSlotMeshes((uint8_t)timer, f340_other, 340);
				NGNoteMeshSwapRecord(0, (uint8_t)timer, f340_other);
			}
			break;
		}
		case SWAP_MESH_OF_X_SLOT_WITH_MESH_OF_E_SLOT: {
			// 341: BOTH parameters are #SLOT_MESH_MOVEABLES# list indices
			// (handler 0x100a5ae9). Kitten Adventure 3: <&>=7 (E)=94 -> swap
			// slots 43 and 429.
			int32_t f341_a = NGResolveSlotMeshMoveable((uint8_t)timer, 341);
			int32_t f341_b = NGResolveSlotMeshMoveable((uint8_t)extra_timer, 341);
			if (f341_a >= 0 && f341_b >= 0) {
				NGSwapSlotMeshes(f341_a, f341_b, 341);
				NGNoteMeshSwapRecord(0, f341_a, f341_b);
			}
			break;
		}
		case VARIABLES_SET_IN_X_CODE_MEMORY_THE_E_NEGATIVE_NUMBER: {
			// Flipeffect 342: field <&> = (E) - 128 (0x100a5b48: `sub edx, 0x80`).
			NGSetCodeMemory(timer, (int32_t)extra_timer - 0x80);
			break;
		}
		case FISH_CLEAR_ALL_FISH_OF_X_TYPE: {
			// Flipeffect 343 (0x100a5b6a): <&> is the FISH_TYPE list - 0 all,
			// 1 the fish that attack, 2 those that do not, 3..6 one kind.
			NGFishClearType(timer);
			break;
		}
		case SWAP_MESH_OF_CURRENT_HORIZONT_OBJECT_WITH_X_SLOT_MESH: {
			// <&> indexes the #SWAP_MESH_SLOT# list, not a slot directly.
			NGSwapHorizonMesh((uint16_t)(uint8_t)timer);
			NGNoteMeshSwapRecord(0, HORIZON, NGResolveSwapMeshSlot((uint8_t)timer, 344));
			break;
		}
		case TRIGGERGROUP_ENABLE_NEWLY_THE_ONESHOT_X_TRIGGERGROUP_ALREADY_PERFORMED: {
			triggergroup_enable_newly_the_oneshot_x_triggergroup_already_performed(timer, extra_timer);
			break;
		}
		case CAMERA_ENABLE_THE_X_STANDBY_CAMERA_EFFECT_FOR_E_SECONDS: {
			// <&> = StandBy= id, (E) = seconds (0 = endless). trng_standby.cpp.
			NGStandbyFlipEffect((int32_t)(uint8_t)timer, (int32_t)(uint8_t)extra_timer);
			break;
		}
		// 347 / 348 (log 909): an AZ_FREEZE_ALL progressive action - see
		// NGFreezeAllStart in trng_progressive_action.cpp.
		case ENEMY_FREEZE_ALL_ENEMIES_FOR_X_SECONDS_IN_E_WAY: {
			NGFreezeAllStart(timer, extra_timer & 0x7f);
			break;
		}
		case ENEMY_REMOVE_THE_FREEZE_ALL_ENEMIES_MODE: {
			NGFreezeAllStop();
			break;
		}
		case LARA_TRIGGER_CLOCKWISE_WHIRL_AT_X_CENTER_AND_E_DIAMETER: {
			// 0x1006dda8 (log 841): <&> = OCB of the LARA_START_POS at the centre,
			// (E) = diameter in clicks. trng_whirlpool.cpp.
			if (!NGWhirlpoolFlipEffect((int32_t)(uint8_t)timer, (int32_t)(extra_timer & 0x7F), true))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 349: no LARA_START_POS with OCB %d", (int32_t)(uint8_t)timer);
			break;
		}
		case LARA_TRIGGER_UNCLOCKWISE_WHIRL_AT_X_CENTER_AND_E_DIAMETER: {
			if (!NGWhirlpoolFlipEffect((int32_t)(uint8_t)timer, (int32_t)(extra_timer & 0x7F), false))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 350: no LARA_START_POS with OCB %d", (int32_t)(uint8_t)timer);
			break;
		}
		case VARIABLES_CONVERT_FROM_ITEM_ADDRESS_TO_ITEM_INDEX_THE_VALUE_IN_CURRENT_VALUE_VARIABLE: {
			// Flipeffect 351. Zero passes through as zero - the DLL skips the
			// conversion for a null address, and levels rely on that: the value
			// usually comes from "address of the enemy Lara is aiming at",
			// which is zero when she is aiming at nothing, and the script then
			// tests CurrentValue against zero to decide whether there is a
			// target at all.
			if (ng_current_value != 0) {
				ng_current_value = NGItemIndexFromHandle(ng_current_value);
			}
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 351 item handle -> index, CurrentValue=%d\n", ng_current_value);
				fflush(stderr);
			}
			break;
		}
		case STATICS_SCALE_A_STATIC_ITEM_USING_THE_DATA_IN_X_PARAMETERS_COMMAND: {
			NGScaleItem(timer);
			break;
		}
		case STATICS_STOP_THE_ENDLESS_SCALING_OF_THE_STATICS_START_WITH_THE_X_PARAMETERS_COMMAND: {
			// The companion to 352: ends an FSCA_ENDLESS pulse. Implemented
			// alongside it because a level that starts one usually stops it.
			NGStopScaleItem(timer);
			break;
		}
		case ITEMGROUP_PERFORM_X_TRIGGER_WITH_E_ITEMGROUP_OF_STATICS: {
			itemgroup_perform_x_trigger_with_e_itemgroup_of_statics(timer, extra_timer);
			break;
		}
		case SCREEN_FLASH_SCREEN_WITH_LIGHT_COLOR_FOR_DURATION: {

			screen_flash_screen_with_light_color_for_duration(timer, extra_timer);
			break;
		}
		case SCREEN_REMOVE_INFINITE_FLASH_EFFECT: {
			screen_remove_infinite_flash_effect();
			break;
		}
		case SPRITE_SHOW_SPRITE_WITH_DATA_IN_X_PARAMETERS_FOR_DURATION: {
			// <&> = the PARAM_SHOW_SPRITE record, (E) = duration, 0 = until
			// flipeffect 358 removes it. See trng_show_sprite.h.
			//
			// INFERRED, not documented: (E) is read as SECONDS. The manual
			// gives no unit for this one, while its immediate sibling 359
			// spells out "(E)Durate in Tick frames (1/30 second)" - so the
			// unqualified "Duration" here is most likely seconds, and this
			// level's authored value of 5 is a sensible 5s but an absurd
			// 0.17s. It is also the safer error of the two: the level removes
			// these sprites explicitly with 358, so an over-long duration is
			// cleaned up anyway, whereas an over-short one makes the feature
			// invisible. Flip the multiply if a level ever disagrees.
			NGShowSprite((uint16_t)timer, (int32_t)extra_timer * NG_TICKS_PER_SECOND);
			break;
		}
		case SPRITE_REMOVE_FROM_SCREEN_THE_SPRITE_WITH_DATA_IN_X_PARAMETERS: {
			NGRemoveShowSprite((uint16_t)timer);
			break;
		}
		case WEATHER_PERFORM_A_LIGHTNING_WITH_DATA_IN_X_PARAMETER_FOR_E_DURATE_IN_TICK_FRAMES: {
			NGStartLightning(timer, extra_timer);
			break;
		}
		case TEXT_PRINT_UNLIMITED_X_EXTRA_NG_STRING_WITH_CURRENT_SETTINGS_FOR_INFINITE_TIME: {
			// Flipeffect 360 shares flipeffect 64's handler (DLL table entry
			// 0x1009dbcb for 64, 65 and 360): the same record from the current
			// settings, the duration always 0xffff - what 64 does with (E)=0.
			// The string is the parameter's LOW BYTE, as for 64: TRNG's
			// dispatcher keeps `word & 0xff` in the handler's string argument
			// (1.3.0.7 0x1009d313) and the shared handler reads nothing else,
			// although NG_Center offers every string for 360 ("unlimited", its
			// list #NG_STRING_LIST_ALL#). Log 811 read it as a string above 255
			// the port could not hold and tested `timer > 255`, which a byte
			// never is (log 972). No installed game uses 360.
			print_ngextra_x_string_on_screen_for_e_seconds((uint8_t)timer, 0);
			break;
		}
		case WEATHER_SET_IN_ADVANCE_THE_RAIN_SNOW_SETTINGS_USING_THE_INTENSITY_OF_X_ROOM: {
			// 0x100a6c62: the frame's room test with the camera's target room
			// replaced by <&> for the one call.
			if (!NGWeatherPresetFromRoom(timer))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 361: room %d does not exist", (int32_t)timer);
			break;
		}
		case WEATHER_STOP_THE_ENDLESS_LIGHTNING_EFFECT_WITH_X_PARAMETERS: {
			NGStopEndlessLightning(timer);
			break;
		}
		case TEXT_PRINT_EXTRA_NG_X_STRING_WITH_WINDOWS_FONT_AND_FORMATTING_DATA_IN_THE_E_PARAMETERS_COMMAND: {
			// (E) names a PARAM_WTEXT record, which names a WindowsFont= record
			// carrying the real per-line size and ColorRGB - that is how one
			// title card shows several sizes and colours at once. It is NOT a
			// PARAM_PRINT_TEXT id (that is flip 203), so it is passed
			// separately.
			//
			// (E) is passed BOTH ways on purpose. As wtext_id it selects the
			// size and colour, which is decoded and verified. It is also still
			// passed as print_text_id, which is what has always driven this
			// line's PLACEMENT: the PARAM_WTEXT record does carry a rect
			// (stored as NG_WTEXT::left/top/right/bottom) but its units are not
			// decoded - the values run past 1000 in the vertical, so it is
			// neither per-mille of the screen nor 1024x768 pixels. Dropping the
			// print_text_id sent every 363 line to the same default position,
			// stacking the title card's lines on top of each other. Decode the
			// rect before removing it.
			NGShowSubtitle((uint8_t)timer, (uint8_t)extra_timer, NG_SUBTITLE_SOURCE_NG_EXTRA, (uint16_t)(uint8_t)extra_timer);
			break;
		}
		case TEXT_REMOVE_PRINT_EXTRA_NG_X_STRING_WITH_WINDOWS_FONT_THAT_USED_IN_THE_E_PARAMETERS_COMMAND: {
			// The WINDOWS FONT line of string <&> with PARAM_WTEXT (E) only
			// (TRNG 0x100a6e37; log 972).
			NGHideWTextLine((uint16_t)(uint8_t)timer, (uint16_t)(uint8_t)extra_timer);
			break;
		}
		case CAMERA_INCREASE_THE_ZOOM_FACTOR_FOR_BINOCULAR: {
			// Flipeffect 365: the binoculars zoom to 2048 instead of 1536 for the
			// rest of the level (trng_extra_state.cpp, ng_super_binoculars; log 1189).
			ng_super_binoculars = true;
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 365 super zoom on, limit %d\n", (int32_t)NGBinocularMaxRange());
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_MOVE_X_FUEL_TO_BOAT_TANK_IN_E_WAY: {
			// Flipeffect 366 (log 1188; 1.3.0.7 handler 0x100a6ef7, the source
			// agrees): the boat's tank is the Local Long Delta variable (code
			// 0x72, the DLL's 0x1054d348 = its variable block 0x1054cfc8 +
			// 0x378 + 8, which the boat's user control reads and counts down -
			// boat.cpp). <&> is in units of 1800; (E) 0 adds them, 1 sets the
			// tank to them, any other (E) does nothing.
			const uint32_t fuel = (uint32_t)timer * 1800;
			if (extra_timer == 0) {
				NGNumericOperation(NG_ADD, 0x72, fuel);
			} else if (extra_timer == 1) {
				NGNumericOperation(NG_SET, 0x72, fuel);
			}
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 366 fuel %u (way %u) -> Local Long Delta %d\n",
				        fuel, (uint32_t)extra_timer, NGNumericGetVariable(0x72));
				fflush(stderr);
			}
			break;
		}
		case CAMERA_SHOW_BLACK_SCREEN_FOR_SECONDS_WITH_FINAL_CURTAIN_EFFECT: {
			camera_show_black_screen_for_seconds_with_final_curtain_effect(timer, extra_timer);
			break;
		}
		case CAMERA_STOP_BLACK_SCREEN_AND_OPEN_CURTAIN: {
			camera_stop_black_screen_and_open_curtain();
			break;
		}
		case CAMERA_SET_CINEMA_EFFECT_TYPE_FOR_SECONDS: {
			camera_set_cinema_effect_type_for_seconds(timer, extra_timer);
			break;
		}
		case ANIMCOMMAND_IF_CURRENT_ITEM_IS_WADING_WATER_ADD_TWIRLS_WITH_X_INTENSITY: {
			// Flipeffect 370 (1.3.0.7 0x100a7216, AddRippleToItem 0x1009cc96; Paolone's source 7455 / 2352):
			// on ItemIndexCurrent - Lara, with TRNG's error line, when there is none - and only while that
			// object's room is a water room: a ripple at the room's top (its water surface) above the object,
			// SetupRipple(x, maxceiling, z, <&>, (E)) - <&> its size, (E) the exe's ripple flags (0x40 =
			// scattered) - and the exe's Splash when <&> is 100 or more. No room test beyond the flag: deep
			// under water the ripple still sits on the surface (log 1191).
			int32_t index = NGGetItemIndexCurrent();
			if (index < 0 || index >= level_items) {
				NGLog(NG_LOG_TYPE_ERROR, "undefined the owner item index for flipeffect 370");
				index = lara.item_number;
			}
			if (index < 0 || index >= level_items)
				break;
			ITEM_INFO *item = &items[index];
			if (item->room_number < 0 || item->room_number >= number_rooms)
				break;
			const ROOM_INFO *r = &room[item->room_number];
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 370 item %d room %d water=%d ripple size %u flags %#x splash=%d\n",
				        index, (int32_t)item->room_number, (int32_t)((r->flags & ROOM_UNDERWATER) != 0),
				        (uint32_t)timer, (uint32_t)(extra_timer & 0x7f), (int32_t)(timer >= 100));
				fflush(stderr);
			}
			if (!(r->flags & ROOM_UNDERWATER))
				break;
			RIPPLE_STRUCT *ripple = SetupRipple(item->pos.x_pos, r->maxceiling, item->pos.z_pos, timer, extra_timer & 0x7f);
			if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
				fprintf(stderr, "NG_MEMORY: flip 370 ripple %s at (%d,%d,%d)\n", ripple ? "set up" : "NOT set up (table full)",
				        item->pos.x_pos, r->maxceiling, item->pos.z_pos);
				fflush(stderr);
			}
			if (timer >= 100)
				Splash(item);
			break;
		}
		case PERFORM_X_TRIGGERGROUP_FROM_SCRIPT_IN_SINGLE_EXECUTION: {
			perform_triggergroup_from_script_in_single_execution_mode(timer, extra_timer);
			break;
		}
		case PERFORM_X_TRIGGERGROUP_FROM_SCRIPT_IN_MULTI_EXECUTION: {
			repeat_type = 0;
			perform_triggergroup_from_script_in_multi_execution_mode(timer, extra_timer);
			break;
		}
		case PERFORM_X_TRIGGERGROUP_FROM_SCRIPT_IN_CONTINUOUS_EXECUTION: {
			perform_triggergroup_from_script_in_continuous_mode(timer, extra_timer);
			break;
		}
		case GLOBAL_TRIGGER_ENABLE_WITH_ID: {
			enable_global_trigger_with_id(timer, extra_timer);
			break;
		}
		case GLOBAL_TRIGGER_DISABLE_WITH_ID: {
			disable_global_trigger_with_id(timer, extra_timer);
			break;
		}
		case ORGANIZER_RESUME_X_ORGANIZER_FROM_THE_FIRST_COMMAND: {
			organizer_resume_from_first_command(timer, extra_timer);
			break;
		}
		case ORGANIZER_RESUME_X_ORGANIZER_FROM_NEXT_COMMAND_IMMEDIATE: {
			organizer_resume_from_next_command_immediate(timer, extra_timer);
			break;
		}
		case ORGANIZER_RESUME_X_ORGANIZER_FROM_NEXT_COMMAND_IN_THE_GIVEN_TIME_SET_IN_NEXT_COMMAND: {
			organizer_resume_from_next_command_in_its_own_time(timer, extra_timer);
			break;
		}
		case CUTSCENE_PERFORM_THE_DEMO_PAK_AT_X_INDEX_OF_DEMO_SCRIPT_COMMAND: {
			NGDemoPerform(timer | (extra_timer << 8));   // trng_demo.cpp (log 1236)
			break;
		}
		case CUTSCENE_STOP_THE_CURRENT_DEMO_IN_PROGRESS: {
			NGDemoStop();
			break;
		}
		case CUTSCENE_LOOK_AT_LEADING_ACTOR_FROM_X_VIEW_ANGLE_AND_E_DISTANCE: {
			NGCutsceneLookAtActor(0, timer, extra_timer);
			break;
		}
		case CUTSCENE_LOOK_EXTRA_ACTOR_FROM_X_VIEW_ANGLE_AND_E_DISTANCE: {
			NGCutsceneLookAtActor(1, timer, extra_timer);
			break;
		}
		case CUTSCENE_LOOK_LARA_FROM_X_VIEW_ANGLE_AND_E_DISTANCE: {
			NGCutsceneLookAtLara(timer, extra_timer);
			break;
		}
		case CUTSCENE_RESET_CUTSCENE_CAMERA_AND_COME_BACK_TO_LARAS_CHASE_CAMERA: {
			NGCutsceneCameraReset();
			break;
		}
		case CUTSCENE_MOVE_UP_CUTSCENE_CAMERA_OF_X_CLICKS_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraMoveVertical(timer, extra_timer, true);
			break;
		}
		case CUTSCENE_MOVE_DOWN_CUTSCENE_CAMERA_OF_X_CLICKS_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraMoveVertical(timer, extra_timer, false);
			break;
		}
		case CUTSCENE_ZOOM_IN_CUTSCENE_CAMERA_COVERING_X_DISTANCE_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraZoom(timer, extra_timer, true);
			break;
		}
		case CUTSCENE_ZOOM_OUT_CUTSCENE_CAMERA_COVERING_X_DISTANCE_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraZoom(timer, extra_timer, false);
			break;
		}
		case CUTSCENE_ROTATE_AT_RIGHT_CUTSCENE_CAMERA_AROUND_TARGET_BY_X_DEGREES_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraRotate(timer, extra_timer, true);
			break;
		}
		case CUTSCENE_ROTATE_AT_LEFT_CUTSCENE_CAMERA_AROUND_TARGET_BY_X_DEGREES_IN_E_DEMO_FRAMES: {
			NGCutsceneCameraRotate(timer, extra_timer, false);
			break;
		}
		case CUTSCENE_FREEZE_CUTSCENE_CAMERA_FOR_X_DEMO_FRAMES: {
			NGCutsceneCameraFreeze(timer);
			break;
		}
		case CUTSCENE_REMOVE_FREEZE_FROM_CUTSCENE_CAMERA: {
			NGCutsceneCameraUnfreeze();
			break;
		}
		case CUTSCENE_SWAP_ANIMATIONS_SET_IN_DATA_OF_X_PARAMETER_COMMAND_FOR_E_ACTOR: {
			NGSwapActorAnimations((uint8_t)timer, extra_timer & 0x7f);   // trng_cutscene_actor.h (log 1241)
			break;
		}
		// 394 / 395 / 396 read <&> - the LOW byte (log 1222). The DLL's
		// `and ecx, 0xffff` on the parameter (0x100a7c7d ...) only widens a
		// WORD that the dispatcher's entry has already cut to its low byte
		// (0x1009d313: `and dx, 0xff; mov [ebp+0xc], dx` - the source's
		// `Timer &= 0xFF`); log 929 read the widening as "the whole word" and
		// passed (E) along, so a nonzero (E) made 395 / 396 do nothing here.
		case CUTSCENE_FREE_CUTSCENE_X_RESOURCES: {
			NGCutsceneFreeResources(timer);
			break;
		}
		case CUTSCENE_ACTOR_WITH_X_ROLE_WILL_LOOK_AT_LARA: {
			NGCutsceneActorLooksAtLara(timer);
			break;
		}
		case CUTSCENE_LARA_WILL_LOOK_ACTOR_WITH_X_ROLE: {
			NGCutsceneLaraLooksAtActor(timer);
			break;
		}
		case CUTSCENE_SWAP_VON_CROY_X_MESH_WITH_SAME_MESH_OF_E_SLOT: {
			NGSwapVonCroyMesh((uint8_t)timer, extra_timer & 0x7f);
			break;
		}
		case CUTSCENE_SWAP_VON_CROY_X_DATA_WITH_E_VALUE: {
			NGSetVonCroyData((uint8_t)timer, extra_timer & 0x7f);
			break;
		}
		case CUTSCENE_SET_X_COLOR_E_POSITION_OF_LARAS_TEXTS: {
			// 399-401: the colour (a CL_) and the position (an FT_) of the texts a speech
			// (action 91) shows for Lara, the leading and the extra actor (log 1211).
			NGSetSpeechTextStyle(0, timer, extra_timer);
			break;
		}
		case CUTSCENE_SET_X_COLOR_AND_E_POSITION_FOR_LEADING_ACTORS_TEXTS: {
			NGSetSpeechTextStyle(1, timer, extra_timer);
			break;
		}
		case CUTSCENE_SET_X_COLOR_AND_E_POSITION_FOR_EXTRA_ACTORS_TEXTS: {
			NGSetSpeechTextStyle(2, timer, extra_timer);
			break;
		}
		case SPRITE_STOP_THE_ANIMATED_SPRITES_WITH_DATA_IN_X_PARAMETER_AT_E_FRAME: {
			// <&> = the PARAM_SHOW_SPRITE record of a sprite on screen, (E) = the
			// picture to hold at, numbered in the sprite SLOT like the record's own
			// SpriteIndex (not from the sequence's first picture). TRNG 1.3.0.7
			// 0x100a7fdb writes (E), seven bits, into byte +0x1B of the sprite's
			// record; the draw holds while the picture equals it (log 1192). A
			// picture the sequence never shows: it never holds, as on Windows.
			if (!NGSetShowSpriteStop((uint16_t)timer, (uint8_t)(extra_timer & 0x7f)))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 402: not found showing sprite with data in Parameters=PARAM_SHOW_SPRITE,%d", (int)timer);
			break;
		}
		case SPRITE_RESUME_ANIMATION_OF_SPRITES_WITH_DATA_IN_X_PARAMETER: {
			// TRNG 1.3.0.7 0x100a809b: byte +0x1B back to 255 (log 1192).
			if (!NGSetShowSpriteStop((uint16_t)timer, 255))
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 403: not found showing sprite with data in Parameters=PARAM_SHOW_SPRITE,%d", (int)timer);
			break;
		}
		case TRIGGER_SECRET: {
			trigger_secret(timer, extra_timer);
			break;
		}
		case FMV_PLAY_X_FMV: {
			NGFmvTrigger(timer);   // trng_fmv.cpp (log 1268)
			break;
		}
		case FMV_SET_X_FMV_AS_NEWLY_PLAYABLE: {
			NGFmvSetShown(timer, false);   // TRNG 1.3.1.0 only (log 1269)
			break;
		}
		case CAMERA_GET_OR_REMOVE_X_INFINITE_DURATE_FOR_CURRENT_CAMERA: {
			// (E) != 0 takes the camera that is running RIGHT NOW and stops it
			// timing out; (E) == 0 releases that lock and lets it end.
			// Transcribed from Tomb_NextGeneration.dll 0x100a81f6 (flipeffect
			// table 0x100a8633, index n-47, base confirmed: entry 47 is the
			// dispatcher's own fall-through at 0x1009d3d9), with the upkeep in
			// progressive-action type 0x42 at 0x1004c71e:
			//
			//   set:     if (camera.timer == -1) -> "cann't find any enabled
			//                camera, currently", do nothing;
			//            else remember (camera.number, camera.item).
			//   upkeep:  each frame, if camera.number and camera.item still
			//            match, camera.timer = 10; otherwise drop the lock.
			//   remove:  if no lock is held -> "cann't find an enabled, current
			//            infinite camera", do nothing;
			//            else drop it and set camera.timer = 1 so the camera
			//            expires on the next frame.
			//
			// Note what this means for Movement At The Monastery, the only
			// installed level that fires 406: all five of its uses pass (E)=0,
			// and the set path is the ONLY thing in the DLL that creates a
			// type 0x42 record (verified by searching every "mov word ptr
			// [..], 0x42" site). With nothing ever taking the lock, every one
			// of those five removes finds nothing and does nothing - the
			// trigger is a genuine no-op in that level, not a missing feature.
			// Implemented in full anyway so the next level that uses the pair
			// gets it, but do not go looking for a visible change in MatM.
			if (extra_timer != 0) {
				if (camera.timer == -1) {
					NGLog(NG_LOG_TYPE_ERROR, "CAMERA_GET_OR_REMOVE_X_INFINITE_DURATE: no enabled camera currently");
					break;
				}
				NGSetInfiniteCameraLock(camera.number, camera.item);
			} else {
				if (!NGIsInfiniteCameraLocked()) {
					NGLog(NG_LOG_TYPE_ERROR, "CAMERA_GET_OR_REMOVE_X_INFINITE_DURATE: no enabled, current infinite camera");
					break;
				}
				NGClearInfiniteCameraLock();
				camera.timer = 1;
			}
			break;
		}
		case SET_LARA_HOLSTER_TYPE: {
			set_lara_holsters(timer, extra_timer);
			break;
		}
		case LARA_SET_CURRENT_SELECTED_WEAPON_FOR_X: {
			lara_set_current_selected_weapon(timer, extra_timer);
			break;
		}
		case IMAGES_PERFORM_X_INPUT_BOX_PARAMETERS_AND_WAIT_FOR_PLAYER_INPUT: {
			// 0x100a83b9: the whole word is the record's id (log 1212, trng_input_box.h).
			NGPerformInputBox((uint16_t)(((uint16_t)(uint8_t)extra_timer << 8) | (uint8_t)timer));
			break;
		}
		case VARIABLES_CLEAR_X_TEXT_VARIABLE: {
			// Flipeffect 410: the first byte of text variable <&> to 0 (1.3.0.7
			// handler 0x100a843e; the same in the 1.3.1.0 source; log 1186).
			int8_t *text = NGTextVariable(timer, NULL);
			if (text)
				text[0] = 0;
			break;
		}
		case LARA_SET_X_OPACITY_LEVEL_OFLARA_FOR_E_SECONDS: {
			// <&> = opacity alpha (255 = opaque), (E) = duration in seconds
			// (0 = until cleared). <&>=0xff (255) removes the effect. Decoded
			// from Tomb_NextGeneration.dll handler 0x100a8469; see NGSetLaraOpacity.
			uint8_t opacity = (uint8_t)timer;        // <&>
			uint8_t opacity_seconds = (uint8_t)extra_timer; // (E)
			if (opacity == 0xff) {
				NGClearLaraOpacity();
				// Both of the DLL's removal paths clear StatusNG bit 8, GODS's marker
				// (0x100a8501 / 0x100a852d; log 897).
				NGTypedCheatSetGodsMarker(false);
			} else {
				NGSetLaraOpacity(opacity, opacity_seconds);
			}
			break;
		}
		case INVENTORY_SET_INFINITE_AMOUNT_OF_X_INVENTORY_ITEM: {
			// TRNG 1.3.1.0 only (0x100af009, log 1246): the inventory routine's "set" with -1.
			// Ammunition, medipacks and flares become unlimited; a puzzle item, an examine item
			// or the crowbar is a byte and gets 255 of them; everything else is one bit, "Lara
			// has it", and goes as ever when she uses it. (E) is not read.
			const int16_t object_number = NGGetInventoryObjectIDForByte((uint8_t)timer);
			if (object_number != NO_ITEM)
				NGInventoryItemOp(object_number, NG_INV_OP_SET, -1);
			break;
		}
		// Flipeffects 413-416 and 419-421, TRNG 1.3.1.0 only (log 1247): meshes copied between
		// slots and single meshes of Lara exchanged - NGCopySlotMeshes, NGSwapLaraSingleMesh. TRNG
		// keeps seven bits of (E).
		case LARA_COPY_TO_X_EXTRA_LARA_SLOT_THE_MESHES_FROM_E_SLOT: {
			const int32_t from = NGResolveSwapMeshSlot(extra_timer & 0x7f, 413);
			if (from >= 0) {
				NGCopySlotMeshes(from, (uint8_t)timer, 413);
				NGNoteMeshSwapRecord(0x4000, from, (uint8_t)timer);
			}
			break;
		}
		case COPY_MESH_TO_X_SLOT_THE_MESHES_FROM_E_SLOT: {
			const int32_t from = NGResolveSlotMeshMoveable(extra_timer & 0x7f, 414);
			const int32_t to = NGResolveSlotMeshMoveable((uint8_t)timer, 414);
			if (from >= 0 && to >= 0) {
				NGCopySlotMeshes(from, to, 414);
				NGNoteMeshSwapRecord(0x4000, from, to);
			}
			break;
		}
		case LARA_COPY_MESHES_OF_LARA_FROM_X_SLOT_TO_E_SLOTS: {
			const uint8_t way = (uint8_t)(extra_timer & 0x7f);
			NGSwapLaraSkinFromSlot((uint8_t)timer, way, 415);
			NGNoteMeshSwapRecord((uint16_t)(0x4000 | way), 0, NGResolveSwapMeshSlot((uint8_t)timer, 415));
			NGDebugPrintLaraSkinMeshes(415, NGResolveSwapMeshSlot((uint8_t)timer, 415));
			break;
		}
		case COPY_MESH_FROM_X_SLOT_TO_HORIZON_SLOT: {
			const int32_t from = NGResolveSwapMeshSlot((uint8_t)timer, 416);
			if (from >= 0) {
				NGCopySlotMeshes(from, HORIZON, 416);
				NGNoteMeshSwapRecord(0x4000, from, HORIZON);
			}
			break;
		}
		// Flipeffects 418, 422 and 423, TRNG 1.3.1.0 only (log 1248): Lara performs an animation of
		// one of her extra slots - 418 (0x100af24d): (E) is an index into the list 419 - 421 use for
		// <&>, TRNG reads past its end - or of CUSTOM_LARA (508), from frame (E) or with state (E).
		case LARA_FORCE_X_ANIMATION_OF_E_EXTRA_LARA_SLOT: {
			const int32_t index = extra_timer & 0x7f;
			if (index >= (int32_t)(sizeof(ng_extra_lara_slots_list) / sizeof(ng_extra_lara_slots_list[0]))) {
				NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 418: there is no extra slot of Lara number %d", index);
				break;
			}
			NGForceLaraSlotAnimation(418, ng_extra_lara_slots_list[index], (uint8_t)timer, -1, -1, false);
			break;
		}
		case LARA_PERFORM_X_ANIMATION_OF_CUSTOM_LARA_FROM_E_FRAME: {
			NGForceCustomLaraAnimation(422, (uint8_t)timer, extra_timer & 0x7f, -1);
			break;
		}
		case LARA_PERFORM_X_ANIMATION_OF_CUSTOM_LARA_WITH_E_STATE_ID: {
			NGForceCustomLaraAnimation(423, (uint8_t)timer, -1, extra_timer & 0x7f);
			break;
		}
		case LARA_SWAP_E_MESH_OF_LARA_WITH_SAME_MESH_OF_X_SLOT: {
			NGSwapLaraSingleMesh((uint8_t)timer, extra_timer & 0x7f, extra_timer & 0x7f, 419);
			break;
		}
		case LARA_SWAP_RIGHT_HAND_MESH_WITH_E_MESH_OF_X_SLOT: {
			NGSwapLaraSingleMesh((uint8_t)timer, extra_timer & 0x7f, LM_RHAND, 420);
			break;
		}
		case LARA_SWAP_LEFT_HAND_MESH_WITH_E_MESH_OF_X_SLOT: {
			NGSwapLaraSingleMesh((uint8_t)timer, extra_timer & 0x7f, LM_LHAND, 421);
			break;
		}
		// TRNG 1.3.1.0's texts (log 1249; handlers 0x100a424c and 0x100af89d, the source the
		// same). No installed game uses one.
		// 424 is 360 and 425 is 64 - one handler makes all their records - for a string that
		// names its own place in front of its text.
		case TEXT_PRINT_UNLIMITED_X_EXTRA_NG_STRING_WITH_FORMATTERS: {
			print_ngextra_x_string_on_screen_for_e_seconds((uint8_t)timer, 0, true);
			break;
		}
		case TEXT_PRINT_X_EXTRA_NG_STRING_WITH_FORMATTERS_FOR_E_SECONDS: {
			print_ngextra_x_string_on_screen_for_e_seconds((uint8_t)timer, extra_timer & 0x7f, true);
			break;
		}
		// TRNG 1.3.1.0's turned camera (log 1250, NGCameraTurnFlipeffect). No installed game uses one.
		case CAMERA_TURN_OF_X_DEGREES_CLOCKWISE_IN_E_FRAMES:
		case CAMERA_RESET_TURNING_IN_X_FRAMES:
		case CAMERA_TURN_OF_X_DEGREES_COUNTER_CLOCKWISE_IN_E_FRAMES:
		case CAMERA_TURN_FULL_CIRCLE_WITH_E_DIRECTION_IN_X_FRAMES:
		case CAMERA_RIPPLING_EFFECT_BY_X_DEGREES_IN_E_FRAMES:
		case CAMERA_EARTHQUAKE_EFFECT_BY_X_DEGREES_IN_E_FRAMES: {
			NGCameraTurnFlipeffect(flip_number, (uint8_t)timer, extra_timer & 0x7f);
			break;
		}
		// 1.3.1.0 too (log 1251, trng_scale_item.h); the id takes both bytes.
		case SLOT_SCALE_SIZE_OF_ITEMS_WITH_DATA_OF_X_PARAMETERS_COMMAND: {
			NGSlotScaleStart((uint16_t)(timer | ((extra_timer & 0x7f) << 8)));
			break;
		}
		case TEXT_START_CHAIN_TEXTS_WITH_0_255_STRING_AND_PROPORTIONAL_E_TIME: {
			NGChainTextsStart((uint8_t)timer, extra_timer & 0x7f);
			break;
		}
		case TEXT_START_CHAIN_TEXTS_WITH_256_511_STRING_AND_PROPORTIONAL_E_TIME: {
			NGChainTextsStart((uint16_t)((uint8_t)timer + 256), extra_timer & 0x7f);
			break;
		}
		// Flipeffects 434-436: arithmetic on TRNG's numeric variables that only TRNG
		// 1.3.1.0 has (log 1245). Read from Paolone's source and from the DLL built of it
		// (resources/trng_source_paolone, Release/Tomb_NextGeneration.dll: handlers
		// 0x100af917, 0x100af9b7 with its table at 0x100b0532, 0x100afb55), which agree. TRNG
		// keeps seven bits of (E) (0x100a3986). All of it is 32-bit arithmetic that wraps,
		// hence the unsigned steps. No installed game uses one.
		case VARIABLES_PERFORM_THE_CHANGE_SIGN_X_OPERATION_ON_CURRENT_VALUE: {
			// <&> 0 = without its sign, 1 = the sign turned round, 2 = always negative;
			// another <&> changes nothing.
			const int32_t value = NGNumericGetVariable(0xff);
			if ((timer == 0 && value < 0) || timer == 1 || (timer == 2 && value > 0))
				NGNumericOperation(NG_SET, 0xff, 0u - (uint32_t)value);
			break;
		}
		case VARIABLES_PERFORM_THE_E_OPERATION_BETWEEN_CURRENT_VALUE_AND_X_VARIABLE: {
			// CurrentValue = CurrentValue (E) variable <&>; another (E) changes nothing.
			const uint32_t current = (uint32_t)NGNumericGetVariable(0xff);
			const uint32_t variable = (uint32_t)NGNumericGetVariable(timer);
			uint32_t result = current;
			switch (extra_timer & 0x7f) {
				case 0:
					result = current + variable;
					break;
				case 1:
					result = current - variable;
					break;
				case 2:
					result = variable - current;
					break;
				case 3:
					result = current * variable;
					break;
				case 4:
				case 5: {
					// 4: CurrentValue / variable, 5: variable / CurrentValue. By zero TRNG logs
					// this line and changes nothing. [port] The one quotient that does not fit
					// (-2147483648 / -1, a crash in TRNG) changes nothing either.
					const bool by_variable = (extra_timer & 0x7f) == 4;
					const uint32_t dividend = by_variable ? current : variable;
					const uint32_t divisor = by_variable ? variable : current;
					if (divisor == 0) {
						NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 435: attempt to divide by 0 (operation %u, variable %u), CurrentValue left unchanged",
						      (uint32_t)(extra_timer & 0x7f), (uint32_t)timer);
						break;
					}
					if (dividend == 0x80000000u && divisor == 0xffffffffu)
						break;
					result = (uint32_t)((int32_t)dividend / (int32_t)divisor);
					break;
				}
				case 6:
					// The average, rounded towards zero (`cdq / sub / sar 1`).
					result = (uint32_t)((int32_t)(current + variable) / 2);
					break;
				case 7:
					result = (int32_t)current > (int32_t)variable ? variable : current;   // the smaller one
					break;
				case 8:
					result = (int32_t)variable > (int32_t)current ? variable : current;   // the bigger one
					break;
				default:
					break;
			}
			NGNumericOperation(NG_SET, 0xff, result);
			break;
		}
		case VARIABLES_COPY_TO_X_VARIABLE_TWO_TO_THE_POWER_OF_E: {
			// Variable <&> = 2 to the power of (E), cut to the variable's width: the number
			// with bit (E) alone set. `shl` counts modulo 32.
			NGNumericOperation(NG_SET, timer, 1u << (extra_timer & 31));
			break;
		}
		default: {
			if (flip_number < 47) {
				{
					repeat_type = 0;

					int8_t original_trigger_timer = TriggerTimer;
					TriggerTimer = timer;
					effect_routines[flip_number](lara_item);
					TriggerTimer = original_trigger_timer;

					if (flipeffect != -1) {
						repeat_type = 1;
					}

					if (flags & SCANF_BUTTON_ONE_SHOT) {
						repeat_type = 2;
					}
				}
			} else {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unimplemented NGFlipEffect %u!", flip_number);
			}
		}
	}

	if ((flags & SCANF_BUTTON_ONE_SHOT)) {
		repeat_type = 2;
	}

	return repeat_type;
}

// A plugin's flipeffect from FLOORDATA (log 844). TRNG 1.3.0.7 0x1007e99f -
// the routine a TriggerGroup record reaches too (0x10075d7f) - splits the
// trigger's timer word into Timer = word & 0xff and Extra = (word >> 8) & 0x7f,
// calls the plugin's cbFlipEffectMine(number, Timer, Extra, activation flags)
// and hands its TRET answer back as the trigger's repeat rule (0 always, 1 not
// again while Lara stays, 2 never again). Routed here are only the plugins
// whose answer has been read: Plugin_ParticleSystem (its source, at the game's
// revision: PERFORM_ONCE_AND_GO, NEVER_MORE with the one-shot button),
// Plugin_Camera (its DLL, the same answer - log 1112), Plugin_BASS (log 1121) and
// Plugin_ChocolateFanFlareSFX (log 1122), AkyVMix01 - 03 and ClassicInventory (1301, 1308), FLEP's two,
// footprints, AutomaticFov and AODfanChocolateFanTR1 (1311). That is every plugin with triggers of its own:
// the others' handlers are the SDK's warning, and ObjectHelper's and TokyoSU's answer other plugins alone
// (they want SCANF_DIRECT_CALL; tools/by_log/s1311/handlers.py). No installed level has a floordata
// plugin trigger at all (census of log 844: every floor-ID table is empty).
static int32_t NGPerformPluginFlipEffect(uint16_t plugin_id, uint16_t flip_number, int16_t full_timer, uint32_t flags) {
	const char *plugin_string = NGGetPluginString((int16_t)plugin_id);
	const int32_t timer = (uint16_t)full_timer & 0xff;
	const int32_t extra = ((uint16_t)full_timer >> 8) & 0x7f;

	if (plugin_string && strstr(plugin_string, "ParticleSystem")) {
		NGParticleSystemFlipeffect(flip_number, timer | (extra << 8));
		return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (NGIsPluginCameraName(plugin_string) && NGPluginCameraPresent()) {
		// Plugin_Camera (log 1112): the SDK template's answer for every number, its own 1-5 too.
		NGPluginCameraFlipEffect(flip_number, timer);
		return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (NGIsPluginBassName(plugin_string) && NGPluginBassPresent()) {
		// Plugin_BASS (log 1121): the SDK template's answer for every number; the track is Timer + 256 x Extra.
		NGPluginBassFlipEffect(flip_number, timer, extra);
		return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (plugin_string && strstr(plugin_string, "ChocolateFanFlareSFX") && NGChocolateFanFlareSFXPresent()) {
		// Plugin_ChocolateFanFlareSFX (log 1122): the SDK template's answer for every number (0x10001662); a number
		// past 8 gets only the plugin's own warning.
		if (!NGChocolateFanFlareSFXFlipEffect(flip_number, timer, extra))
			NGLog(NG_LOG_TYPE_PRINT, "Plugin_ChocolateFanFlareSFX: flipeffect %u is not one of its eight - the plugin warns and does nothing",
			      (uint32_t)flip_number);
		return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}

	if (plugin_string && strstr(plugin_string, "AkyVMix01")) {
		// Plugin_AkyVMix01 (log 1301): the template's answer for every number (0x10008ff2).
		if (NGAkyVMix01FlipEffect(flip_number, (int16_t)timer, (int16_t)extra))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	// Log 1308: Plugin_AkyVMix02 (0x1000b5d2), Plugin_AkyVMix03 (0x10003f8d) and Plugin_ClassicInventory (its source) - the
	// template's answer for every number too.
	if (plugin_string && strstr(plugin_string, "AkyVMix02")) {
		if (NGAkyVMix02FlipEffect(flip_number, (int16_t)(timer | extra << 8), 0))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (plugin_string && strstr(plugin_string, "AkyVMix03")) {
		if (NGAkyVMix03FlipEffect(flip_number, (int16_t)timer, (int16_t)extra))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (plugin_string && strstr(plugin_string, "ClassicInventory")) {
		if (NGCinvFlipEffect(flip_number, timer, extra))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}

	// Log 1311.
	{
		int32_t answer = 0;
		if (NGFlepFlipEffect(plugin_string, flip_number, (uint16_t)full_timer & 0x7fff, flags, &answer))
			return answer;
	}
	if (NGIsDronesPluginName(plugin_string)) {   // log 1318: its own answers, 0 too
		int32_t answer = 0;
		if (NGDronesFlipEffect(flip_number, (uint16_t)full_timer & 0x7fff, flags, &answer))
			return answer;
	}
	if (plugin_string && strstr(plugin_string, "footprints") && NGLevelPluginIsLoaded(plugin_string)) {
		// 0x100015a0: 1 and 2, any other number the template's warning; the template's answer for all.
		if (NGFootprintsFlipEffect(flip_number, timer))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (plugin_string && strstr(plugin_string, "AutomaticFov") && NGAutomaticFovHasFlipEffects()) {
		// Another Bloody Christmas's build, 0x10001b90: 1 takes both bytes, (Extra << 8) | Timer.
		if (NGAutomaticFovFlipEffect(flip_number, timer | extra << 8))
			return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}
	if (plugin_string && strstr(plugin_string, "AODfanChocolateFanTR1") && NGChocolateFanTR1Build() != NG_TR1_BUILD_NONE &&
	        (flip_number == 1 || flip_number == 2)) {
		// The save crystals to and from Current Value: the plugin does it for a SCRIPT's trigger alone (`test edi, 1000h`, 0x1000170c /
		// 0x100016ba in 1.0.0.7) - from the floor it takes the trigger and does nothing.
		return (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	}

	NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Floordata flipeffect %u of plugin %s (id %u) is not routed or not known",
	      (uint32_t)flip_number, plugin_string ? plugin_string : "?", (uint32_t)plugin_id);
	return 0;
}

int32_t NGExecuteFlipEffect(uint16_t plugin_id, uint16_t flip_number, int16_t full_timer, uint32_t flags) {
	int32_t repeat_type = 0;

	if (T4P_GETENV("T4P_DEBUG_FLIP_FIRE")) {
		fprintf(stderr, "FLIPFIRE: gc=%u flip=%u plugin_id=%u timer=%d flags=%#x\n",
		        (uint32_t)GlobalCounter, flip_number, plugin_id, (int32_t)full_timer, flags);
		fflush(stderr);
	}

	if (plugin_id > 0) {
		if (plugin_id == 0xffff) {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid Plugin ID for Flipeffect %u", flip_number);
			return 0;
		}

		return NGPerformPluginFlipEffect(plugin_id, flip_number, full_timer, flags);
	}

	// TODO: Callback First

	// TODO: Callback Replace

	repeat_type = NGPerformTRNGFlipEffect(flip_number, full_timer, flags);

	// TODO: Callback After

	return repeat_type;
}

void NGExecuteFlipEffects() {
	if (scanned_flipeffect_count == 0) {
		flipeffect = -1;
		for (uint32_t i = 0; i < old_flipeffect_count; i++) {
			if (old_flipeffects[i].flags & SCANF_TEMP_ONE_SHOT)
				old_flipeffects[i].offset_floor_data = 0;
		}

		return;
	}

	for (uint32_t i = 0; i < scanned_flipeffect_count; i++) {
		uint32_t offset_floor_data = scanned_flipeffects[i].offset_floor_data;

		scanned_flipeffects[i].flags &= ~SCANF_YET_TO_PERFORM;

		bool test_run = true;
		for (uint32_t j = 0; j < old_flipeffect_count; j++) {
			if (old_flipeffects[j].offset_floor_data == offset_floor_data) {
				test_run = false;
			} else {
				if (!NGUsingLegacyNGTriggerBehaviour()) {
					if (old_flipeffects[j].offset_floor_data != 0 &&
					        old_flipeffects[j].flags & SCANF_TEMP_ONE_SHOT &&
					        (scanned_flipeffects[i].flags & SCANF_HEAVY) == 0) {
						if ((old_flipeffects[j].offset_floor_data & 0xFF000000) != (offset_floor_data & 0xFF000000)) {
							old_flipeffects[j].offset_floor_data = 0;
						}
					}
				}
			}
		}

		if (test_run) {
			NGScannedFlipEffect *current_flipeffect = &scanned_flipeffects[i];
			if (current_flipeffect->flags & SCANF_HEAVY) {
				NGStoreItemIndexCurrent(current_flipeffect->indice);
			} else {
				NGStoreItemIndexCurrent(lara.item_number);
			}

			NGStoreLastTriggerTimer(current_flipeffect->floor_timer);
			int32_t repeat_type = NGExecuteFlipEffect(current_flipeffect->plugin_id, current_flipeffect->number, current_flipeffect->timer, current_flipeffect->flags);
			NGStoreLastTriggerTimer(0);
			if (repeat_type > 0 && !NGGetIsInsideDummyTrigger()) {
				uint32_t last_flipeffect = 0;
				for (last_flipeffect = 0; last_flipeffect < old_flipeffect_count; last_flipeffect++) {
					if (old_flipeffects[last_flipeffect].offset_floor_data == 0) {
						break;
					}
				}

				// TRNG's table is 512 records too (0x10369b33..0x1036a737) and
				// has no test; ours is the array's. A full table means this
				// trigger is not remembered and performs again next frame.
				if (last_flipeffect >= NG_MAX_OLD_FLIPEFFECTS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGExecuteFlipEffects: old-flipeffect table full (%d) - flipeffect %d not recorded as performed",
					      NG_MAX_OLD_FLIPEFFECTS, (int32_t)current_flipeffect->number);
					continue;
				}

				if (last_flipeffect == old_flipeffect_count) {
					old_flipeffect_count++;
				}

				old_flipeffects[last_flipeffect].offset_floor_data = current_flipeffect->offset_floor_data;
				old_flipeffects[last_flipeffect].flags = 0;
				if (repeat_type == 1) {
					old_flipeffects[last_flipeffect].flags |= SCANF_TEMP_ONE_SHOT;
				}
			}
		}
	}
}

void NGCaptureFlipEffect(uint16_t flip_number, uint16_t timer, uint32_t flip_offset) {

	bool is_testing_heavy = NGGetIsHeavyTesting();

	uint32_t offset_now = flip_offset;
	uint32_t offset_sector = 0;

	if (!NGUsingLegacyNGTriggerBehaviour()) {
		if (is_testing_heavy) {
			offset_sector = (trigger_index - floor_data) * sizeof(uint16_t); // May not be correct
		} else {
			offset_sector = uint32_t((NGGetLastFloorAddress()) - floor_data) * sizeof(uint16_t);
		}

		offset_now |= (offset_sector << 24);
	}

	for (uint32_t i = 0; i < scanned_flipeffect_count; i++) {
		if (scanned_flipeffects[i].offset_floor_data == offset_now) {
			return;
		}
	}

	// 64 flipeffect triggers waiting in one frame; the most any installed sector
	// carries is 18. Past that the trigger is dropped rather than written behind
	// the table (and it is offered again on the next frame Lara stands there).
	if (scanned_flipeffect_count >= NG_MAX_SCANNED_FLIPEFFECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGCaptureFlipEffect: more than %d flipeffect triggers in one frame - flipeffect %d dropped",
		      NG_MAX_SCANNED_FLIPEFFECTS, (int32_t)flip_number);
		return;
	}

	size_t flipeffect_count = scanned_flipeffect_count;

	scanned_flipeffects[flipeffect_count].flags = SCANF_YET_TO_PERFORM | SCANF_FLOOR_DATA;

	if (is_testing_heavy) {
		scanned_flipeffects[flipeffect_count].flags |= SCANF_HEAVY;
		scanned_flipeffects[flipeffect_count].indice = NGGetItemIndexEnabledTrigger();
	} else {
		scanned_flipeffects[flipeffect_count].indice = lara.item_number;
	}

	if (NGGetFloorTriggerNow()[1] & IFL_INVISIBLE) {
		scanned_flipeffects[flipeffect_count].flags |= SCANF_BUTTON_ONE_SHOT;
	}

	scanned_flipeffects[flipeffect_count].number = flip_number;
	scanned_flipeffects[flipeffect_count].offset_floor_data = offset_now;
	scanned_flipeffects[flipeffect_count].timer = timer;
	scanned_flipeffects[flipeffect_count].floor_timer = NGGetFloorTriggerTimer();

	// flip_offset is already the byte offset of this flipeffect trigger from
	// floor_data (computed from the live data pointer in TestTriggers,
	// control.cpp), so it can be used directly - no need to recompute it via a
	// floor_data dereference (which doesn't correspond to anything meaningful
	// here; see the identical fix in NGCaptureAction, trng_action.cpp).
	uint16_t plugin_id = NGGetPluginIDForFloorData(flip_offset >> 1, false);
	scanned_flipeffects[flipeffect_count].plugin_id = plugin_id;

	// Flipeffect 118 ("perform the <&>TriggerGroup in (E) way") is by far the
	// most common floor-data flipeffect in a script-heavy level - Movement At
	// The Monastery uses it 911 times across 111 distinct groups - so anything
	// logged here unconditionally fires on nearly every sector the player
	// crosses. It used to, which is why this is now once per session.
	//
	// The (T)/(E) split is confirmed against the manual: (T) is a TriggerGroup
	// id 1..255 and (E) is the execution mode, whose three values match
	// TRIGGER_GROUP_EXECUTION_MULTIPLE/SINGLE/CONTINUOUS. Real level data only
	// ever holds those three. Flipeffects 371/372/373 cover the cases needing a
	// full 16-bit group id with a fixed mode, and are combined correctly.
	//
	// The mode-specific part - "multiple performing" having to re-run every
	// frame - now lives where it belongs, in the dispatcher's case for this
	// flipeffect (NGPerformTRNGFlipEffect). Nothing is known to be missing at
	// CAPTURE time, so what used to be an unconditional "unimplemented" log
	// here is gone: this is the most common floor-data flipeffect in a
	// script-heavy level (911 uses across 111 groups in Movement At The
	// Monastery), so anything logged unconditionally at this point fires on
	// practically every trigger sector the player crosses.

	scanned_flipeffect_count++;
}

void NGResetScanFlipEffects() {
	uint32_t j = 0;
	for (uint32_t i = 0; i < scanned_flipeffect_count; i++) {
		if (scanned_flipeffects[i].flags & SCANF_YET_TO_PERFORM) {
			scanned_flipeffects[j++] = scanned_flipeffects[i];
		}
	}

	scanned_flipeffect_count = j;
}
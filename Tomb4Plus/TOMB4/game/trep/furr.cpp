#include "../../tomb4/pch.h"

#include "furr.h"
#include "../../tomb4/tomb4plus/t4plus_weather.h"
#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "../control.h"
#include "../../specific/drawbars.h"
#include "../savegame.h"
#include "../health.h"
#include "../camera.h"
#include "../../specific/function_stubs.h"
#include "../../specific/input.h"
#include "../lara.h"
#include "../objects.h"
#include "../effects.h"
#include "../gameflow.h"
#include "../trng/trng_script_parser.h"
#include "../../specific/LoadSave.h"
#include "../tomb4fx.h"
#include "../items.h"
#include "../traps.h"
#include "../sound.h"
#include "../../specific/audio.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../tomb4/tomb4plus/t4plus_mirror.h"
#include "../spotcam.h"
#include "../box.h"
#include "../lot.h"
#include "../people.h"
#include "../newinv.h"
#include "../../specific/specificfx.h"
#include "../../specific/output.h"
#include "../../specific/gamemain.h"
#include "../../specific/3dmath.h"
#include "../trng/trng_flep_patches.h"
#include "../trng/trng_fmv.h"
#include "trep_extras.h"
#include "../hair.h"
#include "../larafire.h"
#include "../laraflar.h"
#include "../laramisc.h"
#include "../objects/effects/scarabs.h"
#include "../../specific/dxsound.h"

uint8_t furr_oneshot_buffer[FURR_ONESHOT_END];
FURRFlipeffectTable furr_flipeffect_table[LAST_FURR_FLIPEFFECT - FIRST_FURR_FLIPEFFECT];

static void furr_oneshot_set(int32_t n, uint8_t value, const char *command);
static void furr_state_set(bool state);
static bool furr_set_supply_address(FURRParameters params, bool add);
static bool furr_set_byte_address(uint32_t address, uint8_t value, const char *command);

// Params:
// ID_1
// ID_2
FURRResult furr_cmd_oneshot(FURRParameters params) {
	if (params.first_parameter == params.second_parameter) {
		furr_oneshot_set(params.first_parameter, 1, "ONESHOT");
	} else {
		Log(1, "Unknown ONESHOT FURR command behaviour!");
		return FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// TO_EQUIP
FURRResult furr_cmd_equip(FURRParameters params) {
	// `mov word [lara.request_gun_type],n` (log 785; 0 = put the weapons away).
	lara.request_gun_type = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_holster_weapons(FURRParameters params) {
	// `cmp byte [lara.gun_status],1 / jle / mov byte [lara.gun_status],3`
	if ((int8_t)lara.gun_status > LG_HANDS_BUSY)
		lara.gun_status = LG_UNDRAW_GUNS;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
// LIMIT
FURRResult furr_cmd_inc_hp(FURRParameters params) {
	items[lara.item_number].hit_points += params.first_parameter;
	if (items[lara.item_number].hit_points > params.second_parameter) {
		items[lara.item_number].hit_points = params.second_parameter;
	}

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
FURRResult furr_cmd_dec_hp(FURRParameters params) {
	items[lara.item_number].hit_points -= params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
// LIMIT
FURRResult furr_cmd_inc_air(FURRParameters params) {
	lara.air += params.first_parameter;
	if (lara.air > params.second_parameter) {
		lara.air = params.second_parameter;
	}

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
FURRResult furr_cmd_dec_air(FURRParameters params) {
	lara.air -= params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
// LIMIT
FURRResult furr_cmd_inc_sprint(FURRParameters params) {
	DashTimer += params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
FURRResult furr_cmd_dec_sprint(FURRParameters params) {
	DashTimer -= params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
FURRResult furr_cmd_set_poison(FURRParameters params) {
	// `mov word [0x80DEF2], n`: the poison she is heading for (dpoisoned). What acts on her (poisoned) follows it, and
	// while there is any the goal goes up by one a frame, until a medipack. This wrote the acting value until log
	// 1299, which then fell back to a goal of 0: Himalayan Mysteries' poison did nothing.
	lara.dpoisoned = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_kill_lara(FURRParameters params) {
	// `mov word [lara_item + 22h],0` - nothing else (log 785).
	items[lara.item_number].hit_points = 0;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_remove_pistols(FURRParameters params) {
	if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE")) {
		fprintf(stderr, "PISTOL_TRACE: furr_cmd_remove_pistols gc=%u\n", (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	lara.pistols_type_carried = 0;

	return FURR_RESULT_OK;
}

// Params:
// ONOFF
FURRResult furr_cmd_set_binoculars(FURRParameters params) {
	lara.binoculars = (uint8_t)params.first_parameter;   // `mov byte`: the number itself

	return FURR_RESULT_OK;
}

// Params:
// ONOFF
FURRResult furr_cmd_set_crowbar(FURRParameters params) {
	lara.crowbar = (uint8_t)params.first_parameter;   // `mov byte`: the number itself

	return FURR_RESULT_OK;
}

// Params:
// ONOFF
FURRResult furr_cmd_set_lasersight(FURRParameters params) {
	lara.lasersight = (uint8_t)params.first_parameter;   // `mov byte`: the number itself

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_deactive_weapons(FURRParameters params) {
	lara.last_gun_type = WEAPON_NONE;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_pistols(FURRParameters params) {
	lara.last_gun_type = WEAPON_PISTOLS;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_uzis(FURRParameters params) {
	lara.last_gun_type = WEAPON_UZI;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_revolver(FURRParameters params) {
	lara.last_gun_type = WEAPON_REVOLVER;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_shotgun(FURRParameters params) {
	lara.last_gun_type = WEAPON_SHOTGUN;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_grenadegun(FURRParameters params) {
	lara.last_gun_type = WEAPON_GRENADE;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_crossbow(FURRParameters params) {
	lara.last_gun_type = WEAPON_CROSSBOW;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_empty_holsters(FURRParameters params) {
	lara.holster = T4PlusGetLaraHolstersSlotID();

	return FURR_RESULT_OK;
}

// Params:
// WEAPON
FURRResult furr_cmd_fill_backdraw(FURRParameters params) {
	// `mov word [lara.back_gun],n` (log 785).
	lara.back_gun = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_remove_all_guns(FURRParameters params) {
	// The template (log 785): undraw what is in hand, empty back and holsters,
	// then zero the six weapon bytes and EVERY ammunition count - the pistols'
	// too, which are -1 (unlimited) otherwise.
	if ((int8_t)lara.gun_status > LG_HANDS_BUSY)
		lara.gun_status = LG_UNDRAW_GUNS;

	lara.back_gun = 0;
	lara.holster = 13;
	lara.last_gun_type = 0;
	lara.pistols_type_carried = 0;
	lara.uzis_type_carried = 0;
	lara.shotgun_type_carried = 0;
	lara.crossbow_type_carried = 0;
	lara.grenade_type_carried = 0;
	lara.sixshooter_type_carried = 0;
	lara.num_pistols_ammo = 0;
	lara.num_uzi_ammo = 0;
	lara.num_revolver_ammo = 0;
	lara.num_shotgun_ammo1 = 0;
	lara.num_shotgun_ammo2 = 0;
	lara.num_grenade_ammo1 = 0;
	lara.num_grenade_ammo2 = 0;
	lara.num_grenade_ammo3 = 0;
	lara.num_crossbow_ammo1 = 0;
	lara.num_crossbow_ammo2 = 0;
	lara.num_crossbow_ammo3 = 0;

	return FURR_RESULT_OK;
}

// Params:
// KEYTYPE
FURRResult furr_cmd_add_key(FURRParameters params) {
	lara.keyitems |= params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// KEYTYPE
FURRResult furr_cmd_remove_key(FURRParameters params) {
	lara.keyitems &= ~params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// QUEST_ITEM_ID
FURRResult furr_cmd_add_questitem(FURRParameters params) {
	if (params.first_parameter >= QUEST_ITEM1 && params.first_parameter <= QUEST_ITEM6) {
		// `or word [lara.questitems], 1 << (id - 252)`: she has it. (Until log 1299 this set the count to
		// the second parameter, which the command has not got: 0.)
		T4PlusSetInventoryCount(params.first_parameter, 1, false);
		return FURR_RESULT_OK;
	} else {
		return FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// QUEST_ITEM_ID
FURRResult furr_cmd_remove_questitem(FURRParameters params) {
	T4PlusSetInventoryCount(params.first_parameter, 0, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_add_examine1(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE1, 1, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_remove_examine1(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE1, 0, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_add_examine2(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE2, 1, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_remove_examine2(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE2, 0, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_add_examine3(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE3, 1, false);

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_remove_examine3(FURRParameters params) {
	T4PlusSetInventoryCount(EXAMINE3, 0, false);

	return FURR_RESULT_OK;
}

// Params:
// WATERSKIN_ID
FURRResult furr_cmd_set_waterskin1(FURRParameters params) {
	lara.small_water_skin = (uint8_t)params.first_parameter & 0xff;

	return FURR_RESULT_OK;
}

// Params:
// WATERSKIN_ID
FURRResult furr_cmd_set_waterskin2(FURRParameters params) {
	lara.big_water_skin = (uint8_t)params.first_parameter & 0xff;

	return FURR_RESULT_OK;
}

// Params:
// PUZZLEITEM_ID, AMOUNT
FURRResult furr_cmd_set_puzzleitem(FURRParameters params) {
	if (params.first_parameter >= PUZZLE_ITEM1 && params.first_parameter <= PUZZLE_ITEM12) {
		T4PlusSetInventoryCount(params.first_parameter, params.second_parameter, false);
		return FURR_RESULT_OK;
	} else {
		return FURR_RESULT_ERROR;
	}
}

// Params:
// PUZZLEITEM_ID, AMOUNT
FURRResult furr_cmd_add_puzzleitem(FURRParameters params) {
	if (params.first_parameter >= PUZZLE_ITEM1 && params.first_parameter <= PUZZLE_ITEM12) {
		lara.puzzleitems[params.first_parameter - 175] += (int8_t)params.second_parameter & 0xff;
		return FURR_RESULT_OK;
	} else {
		return FURR_RESULT_ERROR;
	}
}

// Params:
// PUZZLECOMBO_ID
FURRResult furr_cmd_add_puzzlecombo(FURRParameters params) {
	if (params.first_parameter >= 0 && params.first_parameter <= 15) {
		lara.puzzleitemscombo |= (1 << (params.first_parameter));
		return FURR_RESULT_OK;
	} else {
		return FURR_RESULT_ERROR;
	}
}

// Params:
// SUPPLY_ID
FURRResult furr_cmd_set_supply(FURRParameters params) {
	switch (params.first_parameter) {
		case 0x80DFFF: // (Pistol Ammo)
			if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE")) {
				fprintf(stderr, "PISTOL_TRACE: furr_cmd_set_supply(Pistol Ammo) value=%d gc=%u\n",
				        (int32_t)params.second_parameter, (uint32_t)GlobalCounter);
				fflush(stderr);
			}
			lara.num_pistols_ammo = params.second_parameter;
			break;
		case 0x80E001: // (Uzi Ammo)
			lara.num_uzi_ammo = params.second_parameter;
			break;
		case 0x80E005: // (Shotgun Normal Ammo)
			lara.num_shotgun_ammo1 = params.second_parameter;
			break;
		case 0x80E007: // (Shotgun Wideshot Ammo)
			lara.num_shotgun_ammo2 = params.second_parameter;
			break;
		case 0x80E003: // (Revolver Ammo)
			lara.num_revolver_ammo = params.second_parameter;
			break;
		case 0x80E009: // (Grenade Normal Ammo)
			lara.num_grenade_ammo1 = params.second_parameter;
			break;
		case 0x80E00B: // (Grenade Super Ammo)
			lara.num_grenade_ammo2 = params.second_parameter;
			break;
		case 0x80E00D: // (Grenade Flash Ammo)
			lara.num_grenade_ammo3 = params.second_parameter;
			break;
		case 0x80E00F: // (Crossbow Normal Ammo)
			lara.num_crossbow_ammo1 = params.second_parameter;
			break;
		case 0x80E011: // (Crossbow Poison Ammo)
			lara.num_crossbow_ammo2 = params.second_parameter;
			break;
		case 0x80E013: // (Crossbow Explosive Ammo)
			lara.num_crossbow_ammo3 = params.second_parameter;
			break;
		case 0x80DFF9: // (Small Medkit)
			lara.num_small_medipack = params.second_parameter;
			break;
		case 0x80DFFB: // (Large Medkit)
			lara.num_large_medipack = params.second_parameter;
			break;
		case 0x80DFFD: // (Flares)
			lara.num_flares = params.second_parameter;
			break;
		default:   // any other word of the exe's: T4Larson's one-shot writes the flipeffect's upper half (log 1299)
			return furr_set_supply_address(params, false) ? FURR_RESULT_OK : FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// SUPPLY_ID
FURRResult furr_cmd_add_supply(FURRParameters params) {
	switch (params.first_parameter) {
		case 0x80DFFF: // (Pistol Ammo)
			lara.num_pistols_ammo += params.second_parameter;
			break;
		case 0x80E001: // (Uzi Ammo)
			lara.num_uzi_ammo += params.second_parameter;
			break;
		case 0x80E005: // (Shotgun Normal Ammo)
			lara.num_shotgun_ammo1 += params.second_parameter;
			break;
		case 0x80E007: // (Shotgun Wideshot Ammo)
			lara.num_shotgun_ammo2 += params.second_parameter;
			break;
		case 0x80E003: // (Revolver Ammo)
			lara.num_revolver_ammo += params.second_parameter;
			break;
		case 0x80E009: // (Grenade Normal Ammo)
			lara.num_grenade_ammo1 += params.second_parameter;
			break;
		case 0x80E00B: // (Grenade Super Ammo)
			lara.num_grenade_ammo2 += params.second_parameter;
			break;
		case 0x80E00D: // (Grenade Flash Ammo)
			lara.num_grenade_ammo3 += params.second_parameter;
			break;
		case 0x80E00F: // (Crossbow Normal Ammo)
			lara.num_crossbow_ammo1 += params.second_parameter;
			break;
		case 0x80E011: // (Crossbow Poison Ammo)
			lara.num_crossbow_ammo2 += params.second_parameter;
			break;
		case 0x80E013: // (Crossbow Explosive Ammo)
			lara.num_crossbow_ammo3 += params.second_parameter;
			break;
		case 0x80DFF9: // (Small Medkit)
			lara.num_small_medipack += params.second_parameter;
			break;
		case 0x80DFFB: // (Large Medkit)
			lara.num_large_medipack += params.second_parameter;
			break;
		case 0x80DFFD: // (Flares)
			lara.num_flares += params.second_parameter;
			break;
		default:
			return furr_set_supply_address(params, true) ? FURR_RESULT_OK : FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// WEAPON_ID
FURRResult furr_cmd_add_weapon(FURRParameters params) {
	// `mov byte [the weapon], 9`: there, with its first ammunition chosen, whatever stood there (log 1299; this
	// only added the "there" bit, and a weapon Lara had not had came without an ammunition).
	switch (params.first_parameter) {
		case 0x80DFD2: // (Pistol)
			lara.pistols_type_carried = W_PRESENT | W_AMMO1;
			break;
		case 0x80DFD3: // (Uzi)
			lara.uzis_type_carried = W_PRESENT | W_AMMO1;
			break;
		case 0x80DFD4: // (Shotgun)
			lara.shotgun_type_carried = W_PRESENT | W_AMMO1;
			break;
		case 0x80DFD5: // (Crossbow)
			lara.crossbow_type_carried = W_PRESENT | W_AMMO1;
			break;
		case 0x80DFD6: // (Grenade Gun)
			lara.grenade_type_carried = W_PRESENT | W_AMMO1;
			break;
		case 0x80DFD7: // (Revolver)
			lara.sixshooter_type_carried = W_PRESENT | W_AMMO1;
			break;
		default:
			return furr_set_byte_address((uint32_t)params.first_parameter, 9, "ADD_WEAPON") ? FURR_RESULT_OK : FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// WEAPON_ID
FURRResult furr_cmd_remove_weapon(FURRParameters params) {
	switch (params.first_parameter) {
		case 0x80DFD2: // (Pistol)
			if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE")) {
				fprintf(stderr, "PISTOL_TRACE: furr_cmd_remove_weapon(Pistol) gc=%u\n", (uint32_t)GlobalCounter);
				fflush(stderr);
			}
			lara.pistols_type_carried = W_NONE;
			break;
		case 0x80DFD3: // (Uzi)
			lara.uzis_type_carried = W_NONE;
			break;
		case 0x80DFD4: // (Shotgun)
			lara.shotgun_type_carried = W_NONE;
			break;
		case 0x80DFD5: // (Crossbow)
			lara.crossbow_type_carried = W_NONE;
			break;
		case 0x80DFD6: // (Grenade Gun)
			lara.grenade_type_carried = W_NONE;
			break;
		case 0x80DFD7: // (Revolver)
			lara.sixshooter_type_carried = W_NONE;
			break;
		default:
			return furr_set_byte_address((uint32_t)params.first_parameter, 0, "REMOVE_WEAPON") ? FURR_RESULT_OK : FURR_RESULT_ERROR;
	}

	return FURR_RESULT_OK;
}

// Params:
// SECONDS
FURRResult furr_cmd_start_timer(FURRParameters params) {
	// `cmp [Level.Timer],1 / jge / mov [Level.Timer],1` (log 785). The level's
	// timer runs while it is not 0 (ControlPhase) and shows under flag 0x1000.
	if ((int32_t)savegame.Level.Timer < 1)
		savegame.Level.Timer = 1;

	return FURR_RESULT_OK;
}

// Params:
// TIME
FURRResult furr_cmd_start_timer_from_time(FURRParameters params) {
	if ((int32_t)savegame.Level.Timer <= 0)
		savegame.Level.Timer = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// SECONDS
FURRResult furr_cmd_set_timer(FURRParameters params) {
	savegame.Level.Timer = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_stop_timer(FURRParameters params) {
	savegame.Level.Timer = 0;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_freeze_normal_timer(FURRParameters params) {
	// `if (Timer) Timer--`: run every frame it cancels ControlPhase's +1.
	if (savegame.Level.Timer)
		savegame.Level.Timer--;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_freeze_inverted_timer(FURRParameters params) {
	if (savegame.Level.Timer)
		savegame.Level.Timer++;

	return FURR_RESULT_OK;
}

// Params:
// LEVEL_NUM
FURRResult furr_cmd_load_level(FURRParameters params) {
	// TEMP DEBUG (Kitten Adventure level-1-does-not-advance repro)
	fprintf(stderr, "FURR_LOAD_LEVEL: gc=%u level=%d\n", (uint32_t)GlobalCounter, (uint8_t)params.first_parameter);
	fflush(stderr);
	gfLevelComplete = (uint8_t)params.first_parameter;   // the start position stays (LOAD_LEVEL_POS sets one)

	return FURR_RESULT_OK;
}

// The flash colours are likely not accurate. Should investigate.
// Params:
FURRResult furr_cmd_flash_red(FURRParameters params) {
	FlashFadeR = 0xff;
	FlashFadeG = 0x00;
	FlashFadeB = 0x00;
	if (!FlashFader)   // as the others (log 1299)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_flash_orange(FURRParameters params) {
	FlashFadeR = 0xff;
	FlashFadeG = 0xbe;
	FlashFadeB = 0x00;
	if (!FlashFader)   // the template: `cmp word [FlashFader],0 / jne` (log 785)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_flash_yellow(FURRParameters params) {
	FlashFadeR = 0xff;
	FlashFadeG = 0xff;
	FlashFadeB = 0x00;
	if (!FlashFader)   // the template: `cmp word [FlashFader],0 / jne` (log 785)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_flash_green(FURRParameters params) {
	FlashFadeR = 0x00;
	FlashFadeG = 0xff;
	FlashFadeB = 0x00;
	if (!FlashFader)   // the template: `cmp word [FlashFader],0 / jne` (log 785)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_flash_lightgreen(FURRParameters params) {
	FlashFadeR = 0xbe;
	FlashFadeG = 0xff;
	FlashFadeB = 0x00;
	if (!FlashFader)   // the template: `cmp word [FlashFader],0 / jne` (log 785)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_flash_blue(FURRParameters params) {
	FlashFadeR = 0x00;
	FlashFadeG = 0x00;
	FlashFadeB = 0xff;
	if (!FlashFader)   // the template: `cmp word [FlashFader],0 / jne` (log 785)
		FlashFader = 32;

	return FURR_RESULT_OK;
}

// Params:
// AMOUNT
FURRResult furr_cmd_shake_camera(FURRParameters params) {
	camera.bounce = params.first_parameter;   // `mov [camera.bounce],n` (log 785)

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_shake_camera_soft(FURRParameters params) {
	camera.bounce = -32;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_shake_camera_medium(FURRParameters params) {
	camera.bounce = -256;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_shake_camera_heavy(FURRParameters params) {
	camera.bounce = -1280;

	return FURR_RESULT_OK;
}

// Params:
// DRIP_AMOUNT
FURRResult furr_cmd_lara_drips(FURRParameters params) {
	// The template writes wet[1] .. wet[14] (0x80DEF6 .. 0x80DF03), not wet[0].
	for (int32_t i = 1; i < WET_COUNT; i++) {
		lara.wet[i] = (uint8_t)params.first_parameter;
	}
	return FURR_RESULT_OK;
}


// Params:
// LEGEND_TIME
FURRResult furr_cmd_legend_time(FURRParameters params) {
	// TEMP DEBUG (text-scrambling repro): check whether this parameter
	// looks sane as a standard-table string id vs an NG-extra ng_strings[]
	// index, to figure out which table FURR_SET_LEGEND_STRING/_TIME
	// actually indexes into.
	if (T4P_GETENV("T4P_DEBUG_FURR_LEGEND_TRACE")) {
		fprintf(stderr, "FURR_SET_LEGEND_TIME: value=%d\n", params.first_parameter);
		fflush(stderr);
	}

	gfLegendTime = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// LEGEND_STRING
FURRResult furr_cmd_legend_string(FURRParameters params) {
	if (T4P_GETENV("T4P_DEBUG_FURR_LEGEND_TRACE")) {
		char *as_standard = GetCustomStringForTextID((uint8_t)params.first_parameter);
		char *as_ng_extra = NGGetString((int16_t)((uint8_t)params.first_parameter | 0x8000));
		fprintf(stderr, "FURR_SET_LEGEND_STRING: value=%d as_standard=\"%s\" as_ng_extra=\"%s\"\n",
		        params.first_parameter, as_standard ? as_standard : "(null)", as_ng_extra ? as_ng_extra : "(null)");
		fflush(stderr);
	}

	gfLegend = params.first_parameter;
	ng_legend_from_print_flipeffect = false;   // FURR legend: stock styling

	return FURR_RESULT_OK;
}

// Params:
// ANIM_INDEX
FURRResult furr_cmd_play_anim(FURRParameters params) {
	items[lara.item_number].anim_number = params.first_parameter;
	items[lara.item_number].frame_number = anims[items[lara.item_number].anim_number].frame_base;

	return FURR_RESULT_OK;
}

// Params:
// ORIENTATION
FURRResult furr_cmd_orientate(FURRParameters params) {
	items[lara.item_number].pos.y_rot = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// ROTATION
FURRResult furr_cmd_rotate(FURRParameters params) {
	items[lara.item_number].pos.y_rot += (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// X_COORDINATE
FURRResult furr_cmd_change_position_x(FURRParameters params) {
	items[lara.item_number].pos.x_pos = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// Y_COORDINATE
FURRResult furr_cmd_change_position_y(FURRParameters params) {
	items[lara.item_number].pos.y_pos = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// Z_COORDINATE
FURRResult furr_cmd_change_position_z(FURRParameters params) {
	items[lara.item_number].pos.z_pos = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// ACCEL
FURRResult furr_cmd_change_accel(FURRParameters params) {
	items[lara.item_number].speed = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// VERT_ACCEL
FURRResult furr_cmd_change_vert_accel(FURRParameters params) {
	items[lara.item_number].fallspeed = (int16_t)params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// ROOM_NUMBER
FURRResult furr_cmd_change_room(FURRParameters params) {
	items[lara.item_number].room_number = params.first_parameter;

	return FURR_RESULT_OK;
}

// Params:
// X_AMOUNT
// Z_AMOUNT
FURRResult furr_cmd_add_position(FURRParameters params) {
	// `add dword [lara_item + 40h], x; add dword [lara_item + 48h], z` (log 1299: these were assignments).
	items[lara.item_number].pos.x_pos += params.first_parameter;
	items[lara.item_number].pos.z_pos += params.second_parameter;

	return FURR_RESULT_OK;
}

// MOVE_ITEM_X / _Y / _Z item value, KILL_ITEM item, SET_HP item value (log 1299,
// from their templates). All find the item by adding up records, one at least:
// a 0 is item 1 in the exe. That is an error of the loop's; item 0 is item 0.
static ITEM_INFO *furr_item(int32_t n, const char *command);

FURRResult furr_cmd_move_item_x(FURRParameters params) {
	if (ITEM_INFO *item = furr_item(params.first_parameter, "MOVE_ITEM_X"))
		item->pos.x_pos = params.second_parameter;

	return FURR_RESULT_OK;
}

FURRResult furr_cmd_move_item_y(FURRParameters params) {
	if (ITEM_INFO *item = furr_item(params.first_parameter, "MOVE_ITEM_Y"))
		item->pos.y_pos = params.second_parameter;

	return FURR_RESULT_OK;
}

FURRResult furr_cmd_move_item_z(FURRParameters params) {
	if (ITEM_INFO *item = furr_item(params.first_parameter, "MOVE_ITEM_Z"))
		item->pos.z_pos = params.second_parameter;

	return FURR_RESULT_OK;
}

// `mov word [item + 30h], 1`: after_death starts to count, so the item fades away
// over the frames it is drawn, as a dead enemy's body does, and is removed at
// 128. Not KillItem (this until log 1299): an item sent out of sight first stays.
FURRResult furr_cmd_kill_item(FURRParameters params) {
	if (ITEM_INFO *item = furr_item(params.first_parameter, "KILL_ITEM"))
		item->after_death = 1;

	return FURR_RESULT_OK;
}

// `mov word [item + 22h], value`: the ITEM's hit points (until log 1299 this gave
// Lara the item's number).
FURRResult furr_cmd_set_hp(FURRParameters params) {
	if (ITEM_INFO *item = furr_item(params.first_parameter, "SET_HP"))
		item->hit_points = (int16_t)params.second_parameter;

	return FURR_RESULT_OK;
}

// Params:
// ID
// STATE
FURRResult furr_cmd_oneshot_state(FURRParameters params) {
	// `mov byte [block + n - 47], value`: the number itself - T4Larson's DEC_ONESHOT counts it down.
	furr_oneshot_set(params.first_parameter, (uint8_t)params.second_parameter, "ONESHOT_STATE");

	return FURR_RESULT_OK;
}

// Params:
// WEATHER
FURRResult furr_cmd_change_weather(FURRParameters params) {
	// `mov byte [0xD90270],n` - TREP's weather byte: 1 rain, 2 snow, 3 both. It
	// is not a level's: it stays through level changes, is cleared at the title
	// and saved (log 785).
	// 0 is no weather: the exe's weather routine (0xC43F40) draws by the byte
	// every frame, and draws nothing for 0 (AoD's flipeffect 56, Himalayan's 101).
	TrepWeatherSet((uint8_t)params.first_parameter);

	return FURR_RESULT_OK;
}

// Params:
// LARA_MESH
FURRResult furr_cmd_swap_lara_mesh(FURRParameters params) {
	// An ASSIGNMENT, whatever the name says (log 785): `lara.mesh_ptrs[mesh] =
	// meshes[objects[slot].mesh_index + mesh * 2]`, slot above 458 read as 0,
	// mesh above 14 as 14. Writing Lara's old mesh back into the slot (as this
	// did) flipped her meshes every frame under a trigger without ONESHOT and
	// wrote into her own skin table.
	int32_t slot = params.first_parameter;
	int32_t mesh = params.second_parameter;

	if (slot < 0 || slot > 458)
		slot = 0;

	if (mesh < 0)
		mesh = 0;
	else if (mesh > 14)
		mesh = 14;

	lara.mesh_ptrs[mesh] = meshes[objects[slot].mesh_index + mesh * 2];

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_stop(FURRParameters params) {
	flipeffect = -1;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_ret(FURRParameters params) {
	return FURR_RESULT_RET;
}

// Params:
FURRResult furr_cmd_retn(FURRParameters params) {
	return FURR_RESULT_RET;
}

// Params:
FURRResult furr_cmd_nop(FURRParameters params) {
	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_activate_bar(FURRParameters params) {
	trep_bar_on = 1;   // `mov byte [0xD90214],1` (log 785; TrepBarFrame)

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_deactivate_bar(FURRParameters params) {
	trep_bar_on = 0;

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_lara_on_fire(FURRParameters params) {
	LaraBurn();

	return FURR_RESULT_OK;
}

// Params:
// SHOW_STATS: `mov [0x735B70], 2; push 1; call S_PauseMenu` - the statistics page of the pause menu. Leaving
// that page leads to the menu itself, and the template drops what is chosen there: after "Exit to Title" the
// exe has faded to black and plays on in the dark. Here it leads to the title (log 1322).
static int32_t furr_pending_end;
static void furr_pause_menu(int32_t page) {
	if (S_PauseMenu(page) == 8 && !T4P_GETENV("T4P_DEBUG_FURR_LOAD_GAME_EXE"))
		furr_pending_end = 1;
}

FURRResult furr_cmd_show_stats(FURRParameters params) {
	furr_pause_menu(2);

	return FURR_RESULT_OK;
}

// Params:
// SAMPLE_ID
FURRResult furr_cmd_play_sample(FURRParameters params) {
	furr_state_set(SoundEffect(params.first_parameter, 0, SFX_DEFAULT) != 0);   // its eax, for a _THEN_ behind it

	return FURR_RESULT_OK;
}

// Params:
// SOUNDTRACK_ID
FURRResult furr_cmd_play_soundtrack(FURRParameters params) {
	// `push 0; push n; call S_CDPlay`: once. (A looped track: PLAY_SOUNDTRACK_LOOP.) Through TREP's music
	// engine that call comes back with eax = 0 (0x46C91F: no ADPCM file is open), so a _THEN_ behind it does
	// not act (The Jerusalem Project's 235).
	S_CDPlay(params.first_parameter, 0);
	furr_state_set(false);

	return FURR_RESULT_OK;
}

// Params:
// PICKUP_ID
FURRResult furr_cmd_pickup_item(FURRParameters params) {
	// `call AddDisplayPickup` (0x452530): the display and the game's own
	// pickup rule, weapons and ammunition amounts included (log 785).
	AddDisplayPickup((int16_t)params.first_parameter);

	return FURR_RESULT_OK;
}

// Params:
// DRAW_ID, TIME_TO_DRAW_IN_FRAMES
FURRResult furr_cmd_draw_item(FURRParameters params) {
	T4ShowObjectPickup(params.first_parameter, params.second_parameter);

	return FURR_RESULT_OK;
}

// Params:
// ITEM_ID
FURRResult furr_cmd_activate_item(FURRParameters params) {
	// The template (log 1299), whatever the item is and does: status active, AddActiveItem (0x453C10),
	// EnableBaddieAI(n, 1) (0x454790), all code bits, no touch bits.
	if (ITEM_INFO *item = furr_item(params.first_parameter, "ACTIVATE_ITEM")) {
		item->status = ITEM_ACTIVE;
		AddActiveItem((int16_t)params.first_parameter);
		EnableBaddieAI((int16_t)params.first_parameter, 1);
		item->flags |= IFL_CODEBITS;
		item->touch_bits = 0;
	}

	return FURR_RESULT_OK;
}

// Params:
FURRResult furr_cmd_only_in_water(FURRParameters params) {
	if (lara.water_status == LW_UNDERWATER || lara.water_status == LW_WADE || lara.water_status == LW_SURFACE) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}

// Params:
FURRResult furr_cmd_only_on_land(FURRParameters params) {
	if (lara.water_status == LW_UNDERWATER || lara.water_status == LW_WADE || lara.water_status == LW_SURFACE) {
		return FURR_RESULT_RET;
	}

	return FURR_RESULT_OK;
}

// Params:
// ENVIRONMENT
FURRResult furr_cmd_environment(FURRParameters params) {
	if (lara.water_status == params.first_parameter) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}

// Params:
// BUTTON
FURRResult furr_cmd_if_pressed(FURRParameters params) {
	if (input & params.first_parameter) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}

// Params:
// BUTTON
FURRResult furr_cmd_if_not_pressed(FURRParameters params) {
	if (!(input & params.first_parameter)) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}
//


// Params:
FURRResult furr_cmd_if_carry_guns(FURRParameters params) {
	if (lara.gun_status == LG_READY) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}

FURRResult furr_cmd_if_not_carry_guns(FURRParameters params) {
	if (lara.gun_status != LG_READY) {
		return FURR_RESULT_OK;
	}

	return FURR_RESULT_RET;
}
//

// ---- The address comparisons BYTE_IF= ... DWORD_IF>= (log 889).
// Each is one exe instruction and a return (the templates of TREP's syntax
// files, `tomb4_feature_extractor/syntax*.fln`):
//     BYTE_IFcc  ADDRESS SIGNEDBYTE    80 3D <addr32> <imm8>       j<cc> +1 / ret
//     WORD_IFcc  ADDRESS SIGNEDINTEGER 66 81 3D <addr32> <imm16>   j<cc> +1 / ret
//     DWORD_IFcc ADDRESS LONG          81 3D <addr32> <imm32>      j<cc> +1 / ret
// with cc = je / jne / jg / jl / jle / jge (signed): when the test holds the
// flipeffect goes on, otherwise it ends. The final syntaxTREP.fln has the
// eighteen commented out ("disabled to avoid TREP overflow error");
// syntaxEarly.fln and syntaxT4L.fln keep them. ENVIRONMENT, ONLY_IN_WATER,
// ONLY_ON_LAND and IF_CARRY_GUNS are the same instruction on a fixed address.
//
// ADDRESS is an absolute address in the exe, which this port does not have.
// What it maps, from Tomb4Data.txt and the syntax files' own templates:
//   0x80DEC0..0x80E019  Lara's record (LARA_INFO, 0x15A bytes) in the exe's
//                       layout - the conversion the save writes (savegame.cpp)
//   0x80E01A..0x80E01B  the sprint timer (INC_SPRINT / DEC_SPRINT write it)
//   0x5355D8..0x5355DB  the input word (IF_PRESSED reads it)
//   TREP's own block    0x3000 bytes at 0xD90000 (0x990000 in an exe without
//                       remapped scene memory): the one-shot flags (byte n - 47
//                       for flipeffect n), the bar (+0x210 dword, +0x214 on),
//                       the weather (+0x270), and as stored bytes the rest
//                       (SWAP_INVENTORY's store, ADD_DIARY's list) - log 889
// Any other address cannot be answered: a comparison is logged once and ends
// the flipeffect, as if the test had failed; a MOV_ is logged once and dropped.
#define FURR_EXE_LARA 0x80DEC0u
#define FURR_EXE_SPRINT_TIMER 0x80E01Au
#define FURR_EXE_INPUT 0x5355D8u
#define FURR_EXE_TREP_BLOCK 0xD90000u
#define FURR_EXE_TREP_BLOCK_UNMAPPED_SCENE 0x990000u

// Anchors of the exe's layout (Tomb4Data.txt), against the templates that use them.
static_assert(sizeof(LEGACY_SAVEGAME_LARA_INFO) == FURR_EXE_SPRINT_TIMER - FURR_EXE_LARA, "Lara's record ends where the sprint timer starts");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, gun_status) == 0x80DEC2 - FURR_EXE_LARA, "IF_CARRY_GUNS reads 0x80DEC2");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, water_status) == 0x80DECC - FURR_EXE_LARA, "ENVIRONMENT reads 0x80DECC");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, air) == 0x80DED6 - FURR_EXE_LARA, "INC_AIR writes 0x80DED6");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, holster) == 0x80DF96 - FURR_EXE_LARA, "FILL_HOLSTERS writes 0x80DF96");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, binoculars) == 0x80DFD9 - FURR_EXE_LARA, "SET_BINOCULARS writes 0x80DFD9");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, keyitems) == 0x80DFEF - FURR_EXE_LARA, "ADD_KEY writes 0x80DFEF");
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, beetle_uses) == 0x80E015 - FURR_EXE_LARA, "Tomb4Data: 0x80E015");

// TREP's block as the exe holds it (0x3000 bytes at 0xD90000; cleared at the
// title, TrepStateResetAtTitle). The fields the port keeps in variables of its
// own - the one-shots, the bar, the weather - are read and written there; every
// other byte lives here: SWAP_INVENTORY's store (+0x220), ADD_DIARY's list
// (+0x200 count, +0x27E + 2n entries), whatever a MOV_ puts in.
static uint8_t trep_block_raw[0x3000];
#define TREP_BLOCK_SIZE 0x3000u
#define TREP_BLOCK_BAR 0x210u
#define TREP_BLOCK_BAR_ON 0x214u
#define TREP_BLOCK_SWAP_STORE 0x220u
#define TREP_BLOCK_WEATHER 0x270u

// The exe's view of the memory a FURR command names, built on demand. A write
// goes into the same images and is put back into the port's variables by
// furr_commit_exe_view (Lara's record field by field).
struct FURRExeView {
	bool lara_built = false;
	bool lara_dirty_any = false;
	LEGACY_SAVEGAME_LARA_INFO lara_record;
	bool lara_dirty[sizeof(LEGACY_SAVEGAME_LARA_INFO)] = {};
};

static void furr_build_lara_record(FURRExeView &view) {
	if (view.lara_built)
		return;
	memset(&view.lara_record, 0, sizeof(view.lara_record));
	sgLaraToLegacyRecord(&view.lara_record);
	// The save writes 0 for these three; the exe holds a pointer, and the one
	// test an author can write on a pointer is against 0.
	view.lara_record.target = lara.target ? 1 : 0;
	view.lara_record.creature = lara.creature ? 1 : 0;
	view.lara_record.spaz_effect = lara.spaz_effect ? 1 : 0;
	view.lara_built = true;
}

// Which TREP block an address falls in, and its offset there: the block is at
// 0xD90000, or at 0x990000 in an exe without remapped scene memory (the
// templates pick the base from the PE header byte 0x4002A6).
static bool furr_trep_block_offset(uint32_t address, uint32_t *offset) {
	for (uint32_t base : {FURR_EXE_TREP_BLOCK, FURR_EXE_TREP_BLOCK_UNMAPPED_SCENE}) {
		if (address >= base && address < base + TREP_BLOCK_SIZE) {
			*offset = address - base;
			return true;
		}
	}
	return false;
}

static uint8_t furr_byte_of(uint32_t value, uint32_t index) {
	return (uint8_t)(value >> (8 * index));
}

static uint32_t furr_with_byte(uint32_t value, uint32_t index, uint8_t byte) {
	return (value & ~(0xFFu << (8 * index))) | ((uint32_t)byte << (8 * index));
}

static bool furr_read_exe_byte(FURRExeView &view, uint32_t address, uint8_t *out) {
	if (address >= FURR_EXE_LARA && address < FURR_EXE_SPRINT_TIMER) {
		furr_build_lara_record(view);
		*out = ((const uint8_t *)&view.lara_record)[address - FURR_EXE_LARA];
		return true;
	}

	if (address >= FURR_EXE_SPRINT_TIMER && address < FURR_EXE_SPRINT_TIMER + 2) {
		*out = furr_byte_of((uint16_t)DashTimer, address - FURR_EXE_SPRINT_TIMER);
		return true;
	}

	if (address >= FURR_EXE_INPUT && address < FURR_EXE_INPUT + 4) {
		*out = furr_byte_of((uint32_t)input, address - FURR_EXE_INPUT);
		return true;
	}

	uint32_t off;
	if (furr_trep_block_offset(address, &off)) {
		if (off < FURR_ONESHOT_END - FIRST_FURR_FLIPEFFECT)
			*out = (uint8_t)furr_oneshot_buffer[off + FIRST_FURR_FLIPEFFECT];   // byte n - 47
		else if (off >= TREP_BLOCK_BAR && off < TREP_BLOCK_BAR + 4)
			*out = furr_byte_of((uint32_t)trep_bar_value, off - TREP_BLOCK_BAR);
		else if (off == TREP_BLOCK_BAR_ON)
			*out = trep_bar_on;
		else if (off == TREP_BLOCK_WEATHER)
			*out = trep_weather;
		else
			*out = trep_block_raw[off];
		return true;
	}

	return false;
}

static bool furr_write_exe_byte(FURRExeView &view, uint32_t address, uint8_t byte) {
	if (address >= FURR_EXE_LARA && address < FURR_EXE_SPRINT_TIMER) {
		furr_build_lara_record(view);
		((uint8_t *)&view.lara_record)[address - FURR_EXE_LARA] = byte;
		view.lara_dirty[address - FURR_EXE_LARA] = true;
		view.lara_dirty_any = true;
		return true;
	}

	if (address >= FURR_EXE_SPRINT_TIMER && address < FURR_EXE_SPRINT_TIMER + 2) {
		DashTimer = (int16_t)furr_with_byte((uint16_t)DashTimer, address - FURR_EXE_SPRINT_TIMER, byte);
		return true;
	}

	if (address >= FURR_EXE_INPUT && address < FURR_EXE_INPUT + 4) {
		input = (int32_t)furr_with_byte((uint32_t)input, address - FURR_EXE_INPUT, byte);
		return true;
	}

	// The flipeffect that runs (0x4ACBFC, a word) and the word above it, where a one-shot command leaves its
	// own number: nothing reads that one.
	if (address >= 0x4ACBFCu && address < 0x4ACBFEu) {
		flipeffect = (int16_t)furr_with_byte((uint16_t)flipeffect, address - 0x4ACBFCu, byte);
		return true;
	}
	if (address >= 0x4ACBFEu && address < 0x4ACC00u)
		return true;

	uint32_t off;
	if (furr_trep_block_offset(address, &off)) {
		if (off < FURR_ONESHOT_END - FIRST_FURR_FLIPEFFECT)
			furr_oneshot_buffer[off + FIRST_FURR_FLIPEFFECT] = byte;
		else if (off >= TREP_BLOCK_BAR && off < TREP_BLOCK_BAR + 4)
			trep_bar_value = (int32_t)furr_with_byte((uint32_t)trep_bar_value, off - TREP_BLOCK_BAR, byte);
		else if (off == TREP_BLOCK_BAR_ON)
			trep_bar_on = byte;
		else if (off == TREP_BLOCK_WEATHER)
			TrepWeatherSet(byte);
		else
			trep_block_raw[off] = byte;
		return true;
	}

	return false;
}

// Lara's record, field by field: what a write into the exe's layout changes in
// the port's `lara`. The same fields sgLaraToLegacyRecord copies one to one.
struct FURRLaraField {
	uint16_t offset;
	uint16_t size;
	void (*apply)(const LEGACY_SAVEGAME_LARA_INFO &r);
};

#define FURR_LARA_FIELD(f) \
	{ (uint16_t)offsetof(LEGACY_SAVEGAME_LARA_INFO, f), (uint16_t)sizeof(((LEGACY_SAVEGAME_LARA_INFO *)0)->f), \
	  [](const LEGACY_SAVEGAME_LARA_INFO &r) { lara.f = r.f; } },
#define FURR_LARA_ARRAY(f) \
	{ (uint16_t)offsetof(LEGACY_SAVEGAME_LARA_INFO, f), (uint16_t)sizeof(((LEGACY_SAVEGAME_LARA_INFO *)0)->f), \
	  [](const LEGACY_SAVEGAME_LARA_INFO &r) { for (size_t i = 0; i < sizeof(r.f) / sizeof(r.f[0]); i++) lara.f[i] = r.f[i]; } },
#define FURR_LARA_BITS_OFFSET (offsetof(LEGACY_SAVEGAME_LARA_INFO, water_surface_dist) - 2)
static_assert(offsetof(LEGACY_SAVEGAME_LARA_INFO, wet) + sizeof(((LEGACY_SAVEGAME_LARA_INFO *)0)->wet) == FURR_LARA_BITS_OFFSET,
              "the sixteen flag bits are the word between wet[] and water_surface_dist");

static const FURRLaraField furr_lara_fields[] = {
	FURR_LARA_FIELD(item_number) FURR_LARA_FIELD(gun_status) FURR_LARA_FIELD(gun_type) FURR_LARA_FIELD(request_gun_type)
	FURR_LARA_FIELD(last_gun_type) FURR_LARA_FIELD(calc_fallspeed) FURR_LARA_FIELD(water_status) FURR_LARA_FIELD(climb_status)
	FURR_LARA_FIELD(pose_count) FURR_LARA_FIELD(hit_frame) FURR_LARA_FIELD(hit_direction) FURR_LARA_FIELD(air)
	FURR_LARA_FIELD(dive_count) FURR_LARA_FIELD(death_count) FURR_LARA_FIELD(current_active) FURR_LARA_FIELD(current_xvel)
	FURR_LARA_FIELD(current_yvel) FURR_LARA_FIELD(current_zvel) FURR_LARA_FIELD(spaz_effect_count) FURR_LARA_FIELD(flare_age)
	FURR_LARA_FIELD(vehicle) FURR_LARA_FIELD(weapon_item) FURR_LARA_FIELD(back_gun) FURR_LARA_FIELD(flare_frame)
	FURR_LARA_FIELD(poisoned) FURR_LARA_FIELD(dpoisoned) FURR_LARA_FIELD(electric) FURR_LARA_ARRAY(wet)
	{ (uint16_t)FURR_LARA_BITS_OFFSET, 2, [](const LEGACY_SAVEGAME_LARA_INFO &r) {
		lara.flare_control_left = r.flare_control_left; lara.Unused1 = r.Unused1; lara.look = r.look; lara.burn = r.burn;
		lara.keep_ducked = r.keep_ducked; lara.IsMoving = r.IsMoving; lara.CanMonkeySwing = r.CanMonkeySwing;
		lara.Unused2 = r.Unused2; lara.OnBeetleFloor = r.OnBeetleFloor; lara.BurnGreen = r.BurnGreen; lara.IsDucked = r.IsDucked;
		lara.has_fired = r.has_fired; lara.Busy = r.Busy; lara.LitTorch = r.LitTorch; lara.IsClimbing = r.IsClimbing;
		lara.Fired = r.Fired; } },
	FURR_LARA_FIELD(water_surface_dist) FURR_LARA_FIELD(last_pos.x) FURR_LARA_FIELD(last_pos.y) FURR_LARA_FIELD(last_pos.z)
	FURR_LARA_FIELD(mesh_effects) FURR_LARA_ARRAY(target_angles) FURR_LARA_FIELD(turn_rate) FURR_LARA_FIELD(move_angle)
	FURR_LARA_FIELD(head_y_rot) FURR_LARA_FIELD(head_x_rot) FURR_LARA_FIELD(head_z_rot) FURR_LARA_FIELD(torso_y_rot)
	FURR_LARA_FIELD(torso_x_rot) FURR_LARA_FIELD(torso_z_rot)
	FURR_LARA_FIELD(left_arm.frame_number) FURR_LARA_FIELD(left_arm.anim_number) FURR_LARA_FIELD(left_arm.lock)
	FURR_LARA_FIELD(left_arm.y_rot) FURR_LARA_FIELD(left_arm.x_rot) FURR_LARA_FIELD(left_arm.z_rot) FURR_LARA_FIELD(left_arm.flash_gun)
	FURR_LARA_FIELD(right_arm.frame_number) FURR_LARA_FIELD(right_arm.anim_number) FURR_LARA_FIELD(right_arm.lock)
	FURR_LARA_FIELD(right_arm.y_rot) FURR_LARA_FIELD(right_arm.x_rot) FURR_LARA_FIELD(right_arm.z_rot) FURR_LARA_FIELD(right_arm.flash_gun)
	FURR_LARA_FIELD(holster) FURR_LARA_FIELD(RopeSegment) FURR_LARA_FIELD(RopeDirection) FURR_LARA_FIELD(RopeArcFront)
	FURR_LARA_FIELD(RopeArcBack) FURR_LARA_FIELD(RopeLastX) FURR_LARA_FIELD(RopeMaxXForward) FURR_LARA_FIELD(RopeMaxXBackward)
	FURR_LARA_FIELD(RopeDFrame) FURR_LARA_FIELD(RopeFrame) FURR_LARA_FIELD(RopeFrameRate) FURR_LARA_FIELD(RopeY)
	FURR_LARA_FIELD(RopePtr) FURR_LARA_FIELD(GeneralPtr) FURR_LARA_FIELD(RopeOffset) FURR_LARA_FIELD(RopeDownVel)
	FURR_LARA_FIELD(RopeFlag) FURR_LARA_FIELD(MoveCount) FURR_LARA_FIELD(RopeCount)
	FURR_LARA_FIELD(pistols_type_carried) FURR_LARA_FIELD(uzis_type_carried) FURR_LARA_FIELD(shotgun_type_carried)
	FURR_LARA_FIELD(crossbow_type_carried) FURR_LARA_FIELD(grenade_type_carried) FURR_LARA_FIELD(sixshooter_type_carried)
	FURR_LARA_FIELD(lasersight) FURR_LARA_FIELD(binoculars) FURR_LARA_FIELD(crowbar) FURR_LARA_FIELD(mechanical_scarab)
	FURR_LARA_FIELD(small_water_skin) FURR_LARA_FIELD(big_water_skin) FURR_LARA_FIELD(examine1) FURR_LARA_FIELD(examine2)
	FURR_LARA_FIELD(examine3) FURR_LARA_ARRAY(puzzleitems) FURR_LARA_FIELD(puzzleitemscombo) FURR_LARA_FIELD(keyitems)
	FURR_LARA_FIELD(keyitemscombo) FURR_LARA_FIELD(pickupitems) FURR_LARA_FIELD(pickupitemscombo) FURR_LARA_FIELD(questitems)
	FURR_LARA_FIELD(num_small_medipack) FURR_LARA_FIELD(num_large_medipack) FURR_LARA_FIELD(num_flares)
	FURR_LARA_FIELD(num_pistols_ammo) FURR_LARA_FIELD(num_uzi_ammo) FURR_LARA_FIELD(num_revolver_ammo)
	FURR_LARA_FIELD(num_shotgun_ammo1) FURR_LARA_FIELD(num_shotgun_ammo2) FURR_LARA_FIELD(num_grenade_ammo1)
	FURR_LARA_FIELD(num_grenade_ammo2) FURR_LARA_FIELD(num_grenade_ammo3) FURR_LARA_FIELD(num_crossbow_ammo1)
	FURR_LARA_FIELD(num_crossbow_ammo2) FURR_LARA_FIELD(num_crossbow_ammo3) FURR_LARA_FIELD(beetle_uses)
	FURR_LARA_FIELD(blindTimer) FURR_LARA_FIELD(location) FURR_LARA_FIELD(highest_location) FURR_LARA_FIELD(locationPad)
};
#undef FURR_LARA_FIELD
#undef FURR_LARA_ARRAY

// Once per address: a flipeffect in a trigger zone runs every frame.
static bool furr_first_report(uint32_t address) {
	static uint32_t reported[256];
	static int32_t reported_count;
	for (int32_t r = 0; r < reported_count; r++) {
		if (reported[r] == address)
			return false;
	}
	if (reported_count == 256)
		return false;
	reported[reported_count++] = address;
	return true;
}

// Puts what was written into the exe's layout back into `lara`. The pointer
// fields (mesh pointers, target, creature, the arms' anim bases, the effect
// pointer) and the climb corners have no number the port could take: a write
// there is logged and dropped.
static void furr_commit_exe_view(FURRExeView &view, const char *command) {
	if (!view.lara_dirty_any)
		return;

	bool covered[sizeof(LEGACY_SAVEGAME_LARA_INFO)] = {};
	for (const FURRLaraField &f : furr_lara_fields) {
		bool dirty = false;
		for (uint32_t i = f.offset; i < (uint32_t)f.offset + f.size; i++) {
			covered[i] = true;
			dirty |= view.lara_dirty[i];
		}
		if (dirty)
			f.apply(view.lara_record);
	}

	for (uint32_t i = 0; i < sizeof(LEGACY_SAVEGAME_LARA_INFO); i++) {
		if (view.lara_dirty[i] && !covered[i]) {
			if (furr_first_report(FURR_EXE_LARA + i))
				Log(1, "FURR %s: exe address 0x%06X is a pointer in Lara's record - the write is dropped", command, FURR_EXE_LARA + i);
			break;   // one line per command
		}
	}
}

enum FURRCompare {
	FURR_CMP_EQ,   // je
	FURR_CMP_NE,   // jne
	FURR_CMP_GT,   // jg
	FURR_CMP_LT,   // jl
	FURR_CMP_LE,   // jle
	FURR_CMP_GE,   // jge
};

static const char *furr_compare_name(int32_t width, FURRCompare cc) {
	static const char *names[3][6] = {
		{"BYTE_IF=", "BYTE_IF!=", "BYTE_IF>", "BYTE_IF<", "BYTE_IF<=", "BYTE_IF>="},
		{"WORD_IF=", "WORD_IF!=", "WORD_IF>", "WORD_IF<", "WORD_IF<=", "WORD_IF>="},
		{"DWORD_IF=", "DWORD_IF!=", "DWORD_IF>", "DWORD_IF<", "DWORD_IF<=", "DWORD_IF>="},
	};
	return names[width == 1 ? 0 : width == 2 ? 1 : 2][cc];
}

// Params:
// ADDRESS
// VALUE
static FURRResult furr_compare_exe_memory(FURRParameters params, int32_t width, FURRCompare cc) {
	const uint32_t address = (uint32_t)params.first_parameter;
	FURRExeView view;
	uint32_t raw = 0;

	for (int32_t i = 0; i < width; i++) {
		uint8_t byte = 0;
		if (!furr_read_exe_byte(view, address + (uint32_t)i, &byte)) {
			if (furr_first_report(address)) {
				Log(1, "FURR %s: exe address 0x%06X is not one the port maps (Lara's record 0x80DEC0-0x80E019, the sprint "
				       "timer, the input word, TREP's block) - the flipeffect ends here, as if the test had failed",
				    furr_compare_name(width, cc), address);
			}
			return FURR_RESULT_RET;
		}
		raw |= (uint32_t)byte << (8 * i);
	}

	// The exe compares the operand at the instruction's width, signed.
	int32_t value, operand;
	if (width == 1) {
		value = (int8_t)raw;
		operand = (int8_t)params.second_parameter;
	} else if (width == 2) {
		value = (int16_t)raw;
		operand = (int16_t)params.second_parameter;
	} else {
		value = (int32_t)raw;
		operand = params.second_parameter;
	}

	bool holds = false;
	switch (cc) {
		case FURR_CMP_EQ: holds = value == operand; break;
		case FURR_CMP_NE: holds = value != operand; break;
		case FURR_CMP_GT: holds = value > operand; break;
		case FURR_CMP_LT: holds = value < operand; break;
		case FURR_CMP_LE: holds = value <= operand; break;
		case FURR_CMP_GE: holds = value >= operand; break;
	}

	if (T4P_GETENV("T4P_DEBUG_FURR")) {
		fprintf(stderr, "FURR_COMPARE: gc=%u %s 0x%06X value=%d operand=%d -> %s\n", (uint32_t)GlobalCounter,
		        furr_compare_name(width, cc), address, value, operand, holds ? "go on" : "end");
		fflush(stderr);
	}

	return holds ? FURR_RESULT_OK : FURR_RESULT_RET;
}

FURRResult furr_cmd_byte_if_eql(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_EQ); }
FURRResult furr_cmd_byte_if_not(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_NE); }
FURRResult furr_cmd_byte_if_gt(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_GT); }
FURRResult furr_cmd_byte_if_lt(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_LT); }
FURRResult furr_cmd_byte_if_elt(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_LE); }
FURRResult furr_cmd_byte_if_egt(FURRParameters params) { return furr_compare_exe_memory(params, 1, FURR_CMP_GE); }
FURRResult furr_cmd_word_if_eql(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_EQ); }
FURRResult furr_cmd_word_if_not(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_NE); }
FURRResult furr_cmd_word_if_gt(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_GT); }
FURRResult furr_cmd_word_if_lt(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_LT); }
FURRResult furr_cmd_word_if_elt(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_LE); }
FURRResult furr_cmd_word_if_egt(FURRParameters params) { return furr_compare_exe_memory(params, 2, FURR_CMP_GE); }
FURRResult furr_cmd_dword_if_eql(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_EQ); }
FURRResult furr_cmd_dword_if_not(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_NE); }
FURRResult furr_cmd_dword_if_gt(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_GT); }
FURRResult furr_cmd_dword_if_lt(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_LT); }
FURRResult furr_cmd_dword_if_elt(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_LE); }
FURRResult furr_cmd_dword_if_egt(FURRParameters params) { return furr_compare_exe_memory(params, 4, FURR_CMP_GE); }

// ---- IF_LARA=, IF_LARA!=, IF_LARA>, IF_LARA<, IF_LARA<=, IF_LARA>= (log 889)
// `mov eax,[lara_item]; mov ebx,<offset>; cmp word [eax+ebx],<value>; j<cc> +1 /
// ret`: a signed WORD at any offset of Lara's item, the exe's ITEM_INFO layout
// (the SDK's StrItemTr4). The port's ITEM_INFO is that layout up to item_flags;
// what follows is read from its fields. The light block (+0x52 .. +0x15E9) has
// no counterpart and ends the flipeffect like an unmapped address.
//
// Correction (the port's reading before 889, kept): on the start of a 32-bit
// position - floor +0x00, x / y / z +0x40 / +0x44 / +0x48 - the whole value is
// compared, where the exe takes its low 16 bits and goes wrong beyond 32767.
// T4P_DEBUG_FURR_IF_LARA_WORD=1 compares the word, as the exe.
static_assert(offsetof(ITEM_INFO, item_flags) == 0x34, "the exe's ITEM_INFO up to item_flags");

static bool furr_read_lara_item_byte(uint32_t offset, uint8_t *out) {
	const ITEM_INFO *item = lara_item;
	if (!item)
		return false;

	if (offset < 0x3C) {
		*out = ((const uint8_t *)item)[offset];
		return true;
	}
	if (offset < 0x40) {   // data: a pointer - non-zero or not
		*out = offset == 0x3C && item->data ? 1 : 0;
		return true;
	}
	if (offset < 0x40 + sizeof(PHD_3DPOS)) {
		*out = ((const uint8_t *)&item->pos)[offset - 0x40];
		return true;
	}
	if (offset >= 0x15EA && offset < 0x15EE) {   // the flag bits, in the exe's order
		const uint32_t flags = (uint32_t)item->active | (uint32_t)item->status << 1 | (uint32_t)item->gravity_status << 3 |
		                       (uint32_t)item->hit_status << 4 | (uint32_t)item->collidable << 5 | (uint32_t)item->looked_at << 6 |
		                       (uint32_t)item->dynamic_light << 7 | (uint32_t)item->poisoned << 8 | (uint32_t)item->ai_bits << 9 |
		                       (uint32_t)item->really_active << 14;
		*out = furr_byte_of(flags, offset - 0x15EA);
		return true;
	}
	if (offset >= 0x15EE && offset < 0x15F2) {
		*out = furr_byte_of(item->meshswap_meshbits, offset - 0x15EE);
		return true;
	}
	if (offset >= 0x15F2 && offset < 0x15F6) {
		*out = furr_byte_of((uint32_t)(uint16_t)item->draw_room | (uint32_t)(uint16_t)item->TOSSPAD << 16, offset - 0x15F2);
		return true;
	}
	return false;
}

static FURRResult furr_compare_lara_item(FURRParameters params, FURRCompare cc) {
	static const char *names[6] = {"IF_LARA=", "IF_LARA!=", "IF_LARA>", "IF_LARA<", "IF_LARA<=", "IF_LARA>="};
	const uint32_t offset = (uint32_t)(uint16_t)params.first_parameter;
	const bool whole = (offset == 0x00 || offset == 0x40 || offset == 0x44 || offset == 0x48) &&
	                   !T4P_GETENV("T4P_DEBUG_FURR_IF_LARA_WORD");
	const int32_t width = whole ? 4 : 2;
	uint32_t raw = 0;

	for (int32_t i = 0; i < width; i++) {
		uint8_t byte = 0;
		if (!furr_read_lara_item_byte(offset + (uint32_t)i, &byte)) {
			if (furr_first_report(0x80000000u | offset)) {
				Log(1, "FURR %s: Lara's item offset %u (0x%X) is not one the port maps (0x00-0x51, 0x15EA-0x15F5) - the flipeffect "
				       "ends here, as if the test had failed", names[cc], offset, offset);
			}
			return FURR_RESULT_RET;
		}
		raw |= (uint32_t)byte << (8 * i);
	}

	const int32_t value = whole ? (int32_t)raw : (int32_t)(int16_t)raw;
	const int32_t operand = (int16_t)params.second_parameter;
	bool holds = false;
	switch (cc) {
		case FURR_CMP_EQ: holds = value == operand; break;
		case FURR_CMP_NE: holds = value != operand; break;
		case FURR_CMP_GT: holds = value > operand; break;
		case FURR_CMP_LT: holds = value < operand; break;
		case FURR_CMP_LE: holds = value <= operand; break;
		case FURR_CMP_GE: holds = value >= operand; break;
	}

	if (T4P_GETENV("T4P_DEBUG_FURR")) {
		fprintf(stderr, "FURR_COMPARE: gc=%u %s +0x%X value=%d operand=%d -> %s\n", (uint32_t)GlobalCounter, names[cc], offset,
		        value, operand, holds ? "go on" : "end");
		fflush(stderr);
	}

	return holds ? FURR_RESULT_OK : FURR_RESULT_RET;
}

FURRResult furr_cmd_if_lara_equals(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_EQ); }
FURRResult furr_cmd_if_lara_not(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_NE); }
FURRResult furr_cmd_if_lara_greater_than(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_GT); }
FURRResult furr_cmd_if_lara_less_than(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_LT); }
FURRResult furr_cmd_if_lara_equal_or_greater_than(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_GE); }
FURRResult furr_cmd_if_lara_equal_or_less_than(FURRParameters params) { return furr_compare_lara_item(params, FURR_CMP_LE); }

// ---- The commands that were empty before log 889, each from its template in
// syntaxTREP.fln (EMPTY_BACKDRAW: syntaxT4L.fln / syntaxEarly.fln).

static void furr_trace(const char *what, int32_t a, int32_t b) {
	if (T4P_GETENV("T4P_DEBUG_FURR")) {
		fprintf(stderr, "FURR_CMD: gc=%u %s %d %d\n", (uint32_t)GlobalCounter, what, a, b);
		fflush(stderr);
	}
}

// MOV_BYTE / MOV_WORD / MOV_DWORD ADDRESS value: `mov byte|word|dword [addr], imm`.
static FURRResult furr_move_exe_memory(FURRParameters params, int32_t width, const char *name) {
	const uint32_t address = (uint32_t)params.first_parameter;
	FURRExeView view;

	for (int32_t i = 0; i < width; i++) {
		if (!furr_write_exe_byte(view, address + (uint32_t)i, furr_byte_of((uint32_t)params.second_parameter, (uint32_t)i))) {
			if (furr_first_report(address)) {
				Log(1, "FURR %s: exe address 0x%06X is not one the port maps (Lara's record 0x80DEC0-0x80E019, the sprint timer, "
				       "the input word, TREP's block) - the write is dropped", name, address);
			}
			break;
		}
	}
	furr_commit_exe_view(view, name);
	furr_trace(name, (int32_t)address, params.second_parameter);

	return FURR_RESULT_OK;
}

FURRResult furr_cmd_move_byte(FURRParameters params) { return furr_move_exe_memory(params, 1, "MOV_BYTE"); }
FURRResult furr_cmd_move_word(FURRParameters params) { return furr_move_exe_memory(params, 2, "MOV_WORD"); }
FURRResult furr_cmd_move_dword(FURRParameters params) { return furr_move_exe_memory(params, 4, "MOV_DWORD"); }

// FILL_HOLSTERS WEAPON: `mov word [0x80DF96], 0x00nn` - the holster slot, by
// the syntax file's names 14 PISTOLS, 15 UZIS, 16 REVOLVER (13 the empty ones).
FURRResult furr_cmd_fill_holsters(FURRParameters params) {
	const int32_t slot = params.first_parameter & 0xff;
	switch (slot) {
		case 13: lara.holster = T4PlusGetLaraHolstersSlotID(); break;
		case 14: lara.holster = T4PlusGetLaraHolstersPistolsSlotID(); break;
		case 15: lara.holster = T4PlusGetLaraHolstersUzisSlotID(); break;
		case 16: lara.holster = T4PlusGetLaraHolstersRevolverSlotID(); break;
		default: lara.holster = (uint16_t)slot; break;
	}
	return FURR_RESULT_OK;
}

// EMPTY_BACKDRAW: `mov word [0x80DEEC], 0` - nothing on Lara's back.
FURRResult furr_cmd_empty_backdraw(FURRParameters params) {
	lara.back_gun = 0;
	return FURR_RESULT_OK;
}

// CALL_FLIP FLIPEFFECT: `call [X]`, X the slot of a routine table - the exe's
// own (0x4ABE80 + 4n, n < 47) or FURR's (0xC13000 / 0x813000 + 4(n - 47)); the
// extractor writes X as it finds it. A number below 512 is taken as the
// flipeffect itself (a hand-written manifest). Until log 889 the port indexed
// effect_routines[] with X itself. A stock routine finds the return address
// where its item should be (the template pushes none): eleven of them write
// through it or read it. Here the item is Lara's (log 1322).
#define FURR_EXE_EFFECT_ROUTINES 0x4ABE80u
FURRResult furr_cmd_call_flip(FURRParameters params) {
	static int32_t depth;
	const uint32_t x = (uint32_t)params.first_parameter;
	int32_t n = -1;

	if (x < LAST_FURR_FLIPEFFECT)
		n = (int32_t)x;
	else if (x >= FURR_EXE_EFFECT_ROUTINES && x < FURR_EXE_EFFECT_ROUTINES + 4 * FIRST_FURR_FLIPEFFECT && !(x & 3))
		n = (int32_t)((x - FURR_EXE_EFFECT_ROUTINES) / 4);
	else {
		for (uint32_t base : {0xC13000u, 0x813000u}) {
			if (x >= base && x < base + 4 * (LAST_FURR_FLIPEFFECT - FIRST_FURR_FLIPEFFECT) && !(x & 3))
				n = FIRST_FURR_FLIPEFFECT + (int32_t)((x - base) / 4);
		}
	}

	if (n < 0) {
		if (furr_first_report(x))
			Log(1, "FURR CALL_FLIP: 0x%X names no flipeffect routine table slot - skipped", x);
		return FURR_RESULT_OK;
	}
	if (depth >= 8) {
		if (furr_first_report(0x40000000u | (uint32_t)n))
			Log(1, "FURR CALL_FLIP: flipeffect %d called 8 deep - stopped (the exe would run out of stack)", n);
		return FURR_RESULT_OK;
	}

	furr_trace("CALL_FLIP", n, (int32_t)x);
	depth++;
	if (n >= FIRST_FURR_FLIPEFFECT)
		furr_execute_furr_flipeffect(n);   // the routine itself, not void_effect (which runs the TRIGGER's flipeffect)
	else if (effect_routines[n] != void_effect && lara_item)
		effect_routines[n](lara_item);
	depth--;

	return FURR_RESULT_OK;
}

// UVROTATE n: `mov byte [0x7FD1C9], n` - the script's UV rotation speed.
FURRResult furr_cmd_uvrotate(FURRParameters params) {
	gfUVRotate = (int8_t)params.first_parameter;
	return FURR_RESULT_OK;
}

// SPEEDDN / SPEEDUP: `dec` / `inc dword [0x4BF2F8]` - ControlPhase's frame
// accumulator (framecount += nframes; one game frame per 2): run every frame,
// the game goes at two thirds of its speed / at double speed. ChangeGameSpeed has the guard against two SPEEDUP in one frame.
FURRResult furr_cmd_speeddn(FURRParameters params) {
	ChangeGameSpeed(-1);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_speedup(FURRParameters params) {
	ChangeGameSpeed(1);
	return FURR_RESULT_OK;
}

// CAMERA_FOLLOW: `mov byte [0x7FE752], 1` - the low byte of camera.speed: the
// camera follows at once instead of easing.
FURRResult furr_cmd_camera_follow(FURRParameters params) {
	camera.speed = (int16_t)(((uint16_t)camera.speed & 0xFF00) | 1);
	return FURR_RESULT_OK;
}

// LOCK_CONTROLS / UNLOCK_CONTROLS: `mov dword [0x4BF5C0], 1 / 0` -
// bDisableLaraControl, the flag a "disable Lara control" fly-by sets.
FURRResult furr_cmd_lock_controls(FURRParameters params) {
	bDisableLaraControl = 1;
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_unlock_controls(FURRParameters params) {
	bDisableLaraControl = 0;
	return FURR_RESULT_OK;
}

// MOVE_MIRROR room, z: `mov dword [0x7FDE44], z; mov byte [0x7FD130], room` -
// the level's Mirror= plane and room (255: none). The port also moves the
// mirror the level's Mirror= put in its mirror list.
FURRResult furr_cmd_move_mirror(FURRParameters params) {
	const int32_t room = params.first_parameter & 0xff;
	gfMirrorRoom = room == 255 ? -1 : (int16_t)room;
	gfMirrorZPlane = params.second_parameter;
	T4PMoveScriptMirror(gfMirrorRoom, gfMirrorZPlane);
	furr_trace("MOVE_MIRROR", room, params.second_parameter);
	return FURR_RESULT_OK;
}

// SWAP_INVENTORY: Lara's 66 bytes from 0x80DFD2 (the weapons through the last
// ammunition count), her holsters (0x80DF96) and her back gun (0x80DEEC) change
// places with the store in TREP's block (+0x220: the 66 bytes, +0x262 holsters,
// +0x264 back gun). Never filled, the store is zeros: the first swap takes
// everything and gives nothing.
#define FURR_SWAP_BYTES 0x42u
FURRResult furr_cmd_swap_inventory(FURRParameters params) {
	FURRExeView view;
	uint8_t mine[FURR_SWAP_BYTES + 4];

	for (uint32_t i = 0; i < FURR_SWAP_BYTES; i++)
		furr_read_exe_byte(view, 0x80DFD2u + i, &mine[i]);
	for (uint32_t i = 0; i < 2; i++) {
		furr_read_exe_byte(view, 0x80DF96u + i, &mine[FURR_SWAP_BYTES + i]);
		furr_read_exe_byte(view, 0x80DEECu + i, &mine[FURR_SWAP_BYTES + 2 + i]);
	}

	uint8_t *store = &trep_block_raw[TREP_BLOCK_SWAP_STORE];
	for (uint32_t i = 0; i < FURR_SWAP_BYTES; i++)
		furr_write_exe_byte(view, 0x80DFD2u + i, store[i]);
	for (uint32_t i = 0; i < 2; i++) {
		furr_write_exe_byte(view, 0x80DF96u + i, store[FURR_SWAP_BYTES + i]);
		furr_write_exe_byte(view, 0x80DEECu + i, store[FURR_SWAP_BYTES + 2 + i]);
	}
	furr_commit_exe_view(view, "SWAP_INVENTORY");
	memcpy(store, mine, sizeof(mine));
	furr_trace("SWAP_INVENTORY", 0, 0);

	return FURR_RESULT_OK;
}

// RETURN_TRUE: `mov al, 1` - for a caller that reads the routine's result.
// None does: TREP's dispatcher (0xC15000) and the code it returns to (0x436B84,
// 0x4308E3) discard eax. Nothing to do.
FURRResult furr_cmd_return_true(FURRParameters params) {
	return FURR_RESULT_OK;
}

// RESET: `mov dword [0x4ACBFC], -1` - the flipeffect running, and in its upper
// word the number ONESHOT left there. Nothing reads that word: the exe takes
// the flipeffect as a word (0x436B70), the one-shot stub at 0xC14000 loads it
// into bx and overwrites bx before using it. So RESET is STOP.
FURRResult furr_cmd_reset(FURRParameters params) {
	flipeffect = -1;
	return FURR_RESULT_OK;
}

// USE_BINOCULARS: `mov dword [0x4BF2BC], 0x80` - BinocularRange 128, the
// binocular view (the template does nothing else).
FURRResult furr_cmd_use_binoculars(FURRParameters params) {
	BinocularRange = 128;
	return FURR_RESULT_OK;
}

// ADD_DIARY n: count at +0x200 of TREP's block; below 501 it goes up by one, is
// copied to +0x204 - the page the diary opens on - and n is stored at +0x27E +
// 2 * count. The diary itself: trep_extras.cpp (log 1300), in the games whose
// exe has the "multi-purpose LOAD GAME item"; elsewhere the list is only kept.
FURRResult furr_cmd_add_diary(FURRParameters params) {
	uint32_t count;
	memcpy(&count, &trep_block_raw[0x200], 4);
	if ((int32_t)count < 0x1F5) {
		count++;
		memcpy(&trep_block_raw[0x200], &count, 4);
		memcpy(&trep_block_raw[0x204], &count, 4);
		const uint32_t at = 0x27E + 2 * count;
		if (at + 2 <= TREP_BLOCK_SIZE) {
			const uint16_t id = (uint16_t)params.first_parameter;
			memcpy(&trep_block_raw[at], &id, 2);
		}
	}
	if (!trep_extras.diary_screen && furr_first_report(0x20000000u))
		Log(1, "FURR ADD_DIARY: entry %d kept (%u in the list); this game's exe has no diary to show it", params.first_parameter, count);
	return FURR_RESULT_OK;
}

static int32_t TrepDiaryNumber(uint32_t at) {
	int32_t n;
	memcpy(&n, &trep_block_raw[at], 4);
	return n < 0 ? 0 : n > 0x1F5 ? 0x1F5 : n;
}
int32_t TrepDiaryCount() { return TrepDiaryNumber(0x200); }
int32_t TrepDiaryPage() { return TrepDiaryNumber(0x204); }
void TrepDiarySetPage(int32_t page) { memcpy(&trep_block_raw[0x204], &page, 4); }
int32_t TrepDiaryEntry(int32_t page) {
	uint16_t id = 0;
	if (page > 0 && page <= 0x1F5)
		memcpy(&id, &trep_block_raw[0x27E + 2 * page], 2);
	return id;
}

// CALL ADDRESS: `call <addr>` - an exe routine, with nothing pushed for it. So
// what a script can call is a routine that takes no argument; one that takes
// some finds the return address and FURR's own stack there. The port runs
// (log 1322; each address read in the exe):
//  - the 47 stock flipeffect routines, by the addresses in the exe's own table
//    (0x4ABE80), on Lara - as CALL_FLIP does;
//  - the routines of the templates (GunHit, the inventory, LaraBurn) and those
//    that do something a level could want and take nothing.
// Any other address is named in the log, once, and skipped.
FURRResult furr_cmd_bleed(FURRParameters params);
FURRResult furr_cmd_show_inventory(FURRParameters params);

static const uint32_t furr_stock_flipeffect_address[FIRST_FURR_FLIPEFFECT] = {
	0x4370B0, 0x4370D0, 0x437200, 0x439250, 0x4370A0, 0x437220, 0x437230, 0x437190, 0x437240, 0x425D20,
	0x437170, 0x437270, 0x437420, 0x425D20, 0x437430, 0x437480, 0x4374D0, 0x4374E0, 0x4375B0, 0x437610,
	0x437670, 0x4376F0, 0x437700, 0x425D20, 0x425D20, 0x425D20, 0x437720, 0x425D20, 0x4374F0, 0x4372F0,
	0x4372A0, 0x437730, 0x437790, 0x425D20, 0x425D20, 0x425D20, 0x425D20, 0x425D20, 0x425D20, 0x425D20,
	0x425D20, 0x425D20, 0x425D20, 0x437740, 0x437770, 0x4372D0, 0x437380,
};

static const struct {
	uint32_t address;
	void (*routine)();
} furr_callable[] = {
	{ 0x414D90, LaraBurn },                 // on fire
	{ 0x41FC20, InitialiseHair },
	{ 0x40E1D0, ClearScarabs },
	{ 0x425D20, [] {} },                    // a bare `ret`
	{ 0x428850, ResetLook },                // her head turns back
	{ 0x42D9E0, InitialiseNewWeapon },
	{ 0x42FA90, draw_flare_meshes },
	{ 0x42FAB0, undraw_flare_meshes },
	{ 0x42FAD0, ready_flare },
	{ 0x42FCC0, LaraInitialiseMeshes },
	{ 0x437F20, ClearFires },
	{ 0x442630, InitialiseCamera },         // the camera stands behind her at once
	{ 0x45EC50, SOUND_Stop },
	{ 0x45ECB0, SayNo },
	{ 0x46BDC0, S_CDStop },
	{ 0x471E80, S_SoundStopAllSamples },
	{ 0x47ADB0, [] { furr_pause_menu(0); } },
};

FURRResult furr_cmd_call(FURRParameters params) {
	const uint32_t target = (uint32_t)params.first_parameter;
	furr_trace("CALL", (int32_t)target, 0);
	if (target == 0x40AFA0u)
		return furr_cmd_bleed(params);
	if (target == 0x43B0F0u)
		return furr_cmd_show_inventory(params);
	if (lara_item) {
		for (const auto &entry : furr_callable) {
			if (entry.address == target) {
				entry.routine();
				return FURR_RESULT_OK;
			}
		}
		for (int32_t n = 0; n < FIRST_FURR_FLIPEFFECT; n++) {
			if (furr_stock_flipeffect_address[n] == target) {
				effect_routines[n](lara_item);
				return FURR_RESULT_OK;
			}
		}
	}
	if (furr_first_report(0x10000000u ^ target))
		Log(1, "FURR CALL: exe routine 0x%06X has no counterpart the port can call - skipped", target);
	return FURR_RESULT_OK;
}

// SHATTER_ITEM n: `push 1; push n; call CreatureDie` - the item explodes.
FURRResult furr_cmd_shatter_item(FURRParameters params) {
	const int32_t n = (int16_t)params.first_parameter;
	if (n < 0 || n >= level_items) {
		if (furr_first_report(0x08000000u | (uint32_t)(n & 0xffff)))
			Log(1, "FURR SHATTER_ITEM: item %d is not in this level - skipped", n);
		return FURR_RESULT_OK;
	}
	CreatureDie((int16_t)n, 1);
	furr_trace("SHATTER_ITEM", n, 0);
	return FURR_RESULT_OK;
}

// BLEED: `call 0x40AFA0` - GunHit: blood at a random joint of Lara and her hurt
// sound (its arguments are only handed on to GunShot, which does nothing).
FURRResult furr_cmd_bleed(FURRParameters params) {
	GunHit(0, 0, 0, 0, 0, 0);
	furr_trace("BLEED", 0, 0);
	return FURR_RESULT_OK;
}

// DRAW_BMP n: "pix\<n>.bmp" over the whole screen until Select or Deselect is
// pressed anew (dbinput; the exe's loop 0x37..0x9A), then TIME_Init.
FURRResult furr_cmd_draw_bmp(FURRParameters params) {
	char path[32];
	snprintf(path, sizeof(path), "pix/%d.bmp", params.first_parameter & 0xff);
	if (!TrepShowPictureUntilKey(path) && furr_first_report(0x04000000u | (uint32_t)(params.first_parameter & 0xff)))
		Log(1, "FURR DRAW_BMP: %s not found in the game folder - skipped", path);
	return FURR_RESULT_OK;
}

// SAVE_GAME / LOAD_GAME: `push 0; push IN_SAVE | IN_LOAD; call S_LoadSave`.
// The save screen saves by itself. The load screen only reads the file and
// fades out; ControlPhase loads when S_LoadSave returns a slot, and the template
// drops that result - in the exe the game would go on in the faded-out level.
// The port loads (ControlPhase returns 2 on the frame's end, furr_take_pending_end);
// T4P_DEBUG_FURR_LOAD_GAME_EXE=1 drops the result as the exe does.
int32_t furr_take_pending_end() {
	const int32_t pending = furr_pending_end;
	furr_pending_end = 0;
	return pending;
}

FURRResult furr_cmd_save_game(FURRParameters params) {
	furr_trace("SAVE_GAME", 0, 0);
	S_LoadSave(IN_SAVE, 0, 0);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_load_game(FURRParameters params) {
	furr_trace("LOAD_GAME", 0, 0);
	// T4P_DEBUG_FURR_LOAD_PICK=<slot>: as if that slot were picked on the load
	// screen (S_LoadSave's own S_LoadGame), for a run that cannot press a key.
	int32_t chosen;
	if (const char *pick = T4P_GETENV("T4P_DEBUG_FURR_LOAD_PICK")) {
		chosen = atoi(pick);
		S_LoadGame(chosen);
		fprintf(stderr, "FURR_LOAD_PICK: slot %d read\n", chosen);
		fflush(stderr);
	} else
		chosen = S_LoadSave(IN_LOAD, 0, 0);
	if (chosen >= 0 && !T4P_GETENV("T4P_DEBUG_FURR_LOAD_GAME_EXE"))
		furr_pending_end = 2;
	return FURR_RESULT_OK;
}

// FADEOUT: `push 255; push 0; call SetFade` - to black.
FURRResult furr_cmd_fadeout(FURRParameters params) {
	SetFade(0, 255);
	return FURR_RESULT_OK;
}

// SHOW_INVENTORY: `call 0x43B0F0` - S_CallInventory2, ControlPhase's own call.
// A load chosen on the passport page is followed as LOAD_GAME's.
FURRResult furr_cmd_show_inventory(FURRParameters params) {
	furr_trace("SHOW_INVENTORY", 0, 0);
	if (S_CallInventory2() && !T4P_GETENV("T4P_DEBUG_FURR_LOAD_GAME_EXE"))
		furr_pending_end = 2;
	return FURR_RESULT_OK;
}

// PLAY_FMV n: `push n; call 0xC43840` - TREP's Bink player (trng_fmv.cpp, log 1299). Where the option is off
// - Redux and Himalayan Mysteries - that routine is NOPs, and nothing is played.
FURRResult furr_cmd_play_fmv(FURRParameters params) {
	furr_trace("PLAY_FMV", params.first_parameter, 0);
	if (NGFlepExePatches()->trep_bink_player)
		TrepPlayVideo(params.first_parameter);
	else if (furr_first_report(0x02000000u))
		Log(1, "FURR PLAY_FMV %d: this game's exe has no video player (0xC43840) - not played", params.first_parameter);
	return FURR_RESULT_OK;
}

// DAMP_LOOPED n, ms: the looped music track (bass handle 0xD8C090) slides to
// the music volume less n, not below 0, over ms milliseconds
// (BASS_ChannelSlideAttributes(handle, -1, volume, 0, ms)).
FURRResult furr_cmd_show_damp_looped(FURRParameters params) {
	S_TrepMusicDampLooped((int8_t)params.first_parameter, (uint16_t)params.second_parameter);
	furr_trace("DAMP_LOOPED", (int8_t)params.first_parameter, (uint16_t)params.second_parameter);
	return FURR_RESULT_OK;
}

// NO_FADEOUT: a name this table has carried since the first FURR support; no
// TREP syntax file has a template for it, so no extracted manifest holds it.
FURRResult furr_cmd_no_fadeout(FURRParameters params) {
	if (furr_first_report(0x01000000u))
		Log(1, "FURR NO_FADEOUT: no TREP syntax file defines this command - nothing done");
	return FURR_RESULT_OK;
}
//

// SET_SUPPLY / ADD_SUPPLY and ADD_WEAPON / REMOVE_WEAPON on an address that is no supply and no weapon: the same
// word or byte instruction, wherever it points (log 1299).
static bool furr_set_supply_address(FURRParameters params, bool add) {
	const uint32_t address = (uint32_t)params.first_parameter;
	const char *name = add ? "ADD_SUPPLY" : "SET_SUPPLY";
	FURRExeView view;
	uint16_t value = (uint16_t)params.second_parameter;
	uint8_t low = 0, high = 0;

	if (add) {
		if (!furr_read_exe_byte(view, address, &low) || !furr_read_exe_byte(view, address + 1, &high))
			return false;
		value = (uint16_t)(value + (low | high << 8));
	}
	if (!furr_write_exe_byte(view, address, (uint8_t)value) || !furr_write_exe_byte(view, address + 1, (uint8_t)(value >> 8)))
		return false;
	furr_commit_exe_view(view, name);
	return true;
}

static bool furr_set_byte_address(uint32_t address, uint8_t value, const char *command) {
	FURRExeView view;
	if (!furr_write_exe_byte(view, address, value))
		return false;
	furr_commit_exe_view(view, command);
	return true;
}

// ==== T4Larson's commands (log 1299) ========================================
// `tomb4_feature_extractor/syntaxT4L.fln` (and, without the ones marked T4L,
// the final syntaxTREP.fln): each one's template read as machine code, and run
// beside this code in Unicorn (tools/by_log/s1299/).
//
// The conditionals are one mechanism: IF_ puts its answer into eax (0 or -1),
// _AND_ asks only when eax is not 0, _OR_ only when it is, _ELSE turns it
// round, _THEN_ acts when it is not 0 and leaves -1. An ordinary command
// between them keeps eax (`push eax .. pop eax`) unless it ends in a call:
// furr_state is that register. A flipeffect is entered with its own number in
// it (0x436B70, CALL_FE), so a _THEN_ with no IF_ before it acts.

static bool furr_state = true;
static const char *furr_state_left_by = nullptr;   // a call whose eax nobody wrote down: named when a condition reads it

static bool furr_state_read(const char *by) {
	if (furr_state_left_by) {
		if (furr_first_report(0xE0000000u ^ (uint32_t)(uintptr_t)furr_state_left_by))
			Log(1, "FURR %s: reads what %s left behind, which is not known - taken as true", by, furr_state_left_by);
		furr_state_left_by = nullptr;
	}
	return furr_state;
}

static void furr_state_set(bool state) {
	furr_state = state;
	furr_state_left_by = nullptr;
}

// The exe takes any number for an item; this port's array holds what the level
// has. A number beyond it is no item: false for a condition, nothing done by a
// command, and named once.
static ITEM_INFO *furr_item(int32_t n, const char *command) {
	if (n >= 0 && n < level_items)
		return &items[n];
	if (furr_first_report(0xD0000000u | (uint32_t)(n & 0xffff)))
		Log(1, "FURR %s: item %d is not in this level - skipped", command, n);
	return nullptr;
}

// T4Larson's exes dispatch through a routine of their own (0x436B7F -> 0xC49892,
// 0x4308DC / 0x449563 -> 0xC498EF): see furr_run_triggered.
static bool furr_t4l_rules() {
	return NGFlepExePatches()->trep_t4l_dispatch;
}

static uint8_t furr_oneshot_get(int32_t n) {
	if (n >= FIRST_FURR_FLIPEFFECT && n < FURR_ONESHOT_END)
		return furr_oneshot_buffer[n];
	// From flipeffect 559 on the flag lies among TREP's other bytes (+0x200 ff.).
	uint8_t byte = 0;
	FURRExeView view;
	if (n >= FURR_ONESHOT_END && n < LAST_FURR_FLIPEFFECT)
		furr_read_exe_byte(view, FURR_EXE_TREP_BLOCK + (uint32_t)(n - FIRST_FURR_FLIPEFFECT), &byte);
	return byte;
}

static void furr_oneshot_set(int32_t n, uint8_t value, const char *command) {
	if (n >= FIRST_FURR_FLIPEFFECT && n < FURR_ONESHOT_END) {
		furr_oneshot_buffer[n] = value;
		return;
	}
	if (n >= FURR_ONESHOT_END && n < LAST_FURR_FLIPEFFECT) {
		FURRExeView view;
		furr_write_exe_byte(view, FURR_EXE_TREP_BLOCK + (uint32_t)(n - FIRST_FURR_FLIPEFFECT), value);
		return;
	}
	if (furr_first_report(0xC0000000u | (uint32_t)(n & 0xffff)))
		Log(1, "FURR %s: %d is no scripted flipeffect (%d..%d) - skipped", command, n, FIRST_FURR_FLIPEFFECT, LAST_FURR_FLIPEFFECT - 1);
}

// ---- The trigger commands: a floor trigger made up on the spot and given to
// TestTriggers - T4Larson's as a HEAVY one (`push 0; push 1`, type 5 / 11), the
// final TREP's as Lara's own (type 0 / 9). `first` is the trigger's own word
// (kind << 10), `second` what follows it (a fly-by's flags) or -1.
static void furr_make_trigger(uint8_t type, uint16_t flags, uint16_t first, int32_t second) {
	static int16_t data[4];
	const bool heavy = furr_t4l_rules();

	data[0] = (int16_t)(0x8000 | type << 8 | TRIGGER_TYPE);
	data[1] = (int16_t)flags;
	data[2] = (int16_t)(second < 0 ? 0x8000 | first : first);
	data[3] = (int16_t)(second < 0 ? 0 : second);
	TestTriggers(data, heavy, 0);
}

static void furr_trigger_item(int32_t item, int32_t timer, bool oneshot, const char *command) {
	furr_trace(command, item, timer);
	if (!furr_item(item & 0x3FF, command))
		return;
	furr_make_trigger(furr_t4l_rules() ? HEAVY : TRIGGER, (uint16_t)((oneshot ? 0x3F00 : 0x3E00) | (timer & 0xFF)), (uint16_t)(item & 0x3FF), -1);
}

static void furr_antitrigger_item(int32_t item, const char *command) {
	furr_trace(command, item, 0);
	if (!furr_item(item & 0x3FF, command))
		return;
	furr_make_trigger(furr_t4l_rules() ? HEAVYANTITRIGGER : ANTITRIGGER, 0x3E00, (uint16_t)(item & 0x3FF), -1);
}

static void furr_flipmap(int32_t group, uint16_t kind, const char *command) {
	furr_trace(command, group, 0);
	if (group < 0 || group >= MAX_FLIPMAPS) {
		if (furr_first_report(0xB0000000u | (uint32_t)(group & 0xffff)))
			Log(1, "FURR %s: there is no flip group %d - skipped", command, group);
		return;
	}
	furr_make_trigger(furr_t4l_rules() ? HEAVY : TRIGGER, 0x3E00, (uint16_t)(kind << 10 | (group & 0x3FF)), -1);
}

FURRResult furr_cmd_trigger(FURRParameters p) { furr_trigger_item(p.first_parameter, p.second_parameter, false, "TRIGGER"); return FURR_RESULT_OK; }
FURRResult furr_cmd_trigger_os(FURRParameters p) { furr_trigger_item(p.first_parameter, p.second_parameter, true, "TRIGGER_OS"); return FURR_RESULT_OK; }
FURRResult furr_cmd_antitrigger(FURRParameters p) { furr_antitrigger_item(p.first_parameter, "ANTITRIGGER"); return FURR_RESULT_OK; }
FURRResult furr_cmd_flipmap(FURRParameters p) { furr_flipmap(p.first_parameter, TO_FLIPMAP, "FLIPMAP"); return FURR_RESULT_OK; }
FURRResult furr_cmd_flipon(FURRParameters p) { furr_flipmap(p.first_parameter, TO_FLIPON, "FLIPON"); return FURR_RESULT_OK; }
FURRResult furr_cmd_flipoff(FURRParameters p) { furr_flipmap(p.first_parameter, TO_FLIPOFF, "FLIPOFF"); return FURR_RESULT_OK; }

// FLYBY_START sequence oneshot: the trigger's second word is 0x8000, with 0x100
// (one shot) when the number is not 0.
FURRResult furr_cmd_flyby_start(FURRParameters p) {
	furr_trace("FLYBY_START", p.first_parameter, p.second_parameter);
	furr_make_trigger(furr_t4l_rules() ? HEAVY : TRIGGER, 0x3E00, (uint16_t)(TO_FLYBY << 10 | (p.first_parameter & 0x3FF)),
	                  (p.second_parameter & 0xFF) ? 0x8100 : 0x8000);
	return FURR_RESULT_OK;
}

// FLYBY_STOP: T4Larson's is the fly-by's own end (0x460C3B: the bars, the lock,
// the camera, the angle of view); the final TREP's clears the flag alone.
FURRResult furr_cmd_flyby_stop(FURRParameters p) {
	furr_trace("FLYBY_STOP", bUseSpotCam, 0);
	if (furr_t4l_rules()) {
		furr_state_set(bUseSpotCam != 0);   // eax: the flag, then AlterFOV's leavings
		SpotcamStopNow();
	} else
		bUseSpotCam = 0;
	return FURR_RESULT_OK;
}

// ---- The conditionals' tests
enum FURRConditionKind {
	FURR_COND_ACTIVE, FURR_COND_TRIGGERED, FURR_COND_ROOM, FURR_COND_STATE, FURR_COND_ANIM, FURR_COND_HEALTH,
	FURR_COND_POS_X, FURR_COND_POS_Y, FURR_COND_POS_Z, FURR_COND_SUPPLY, FURR_COND_WEAPON, FURR_COND_FLIPPED,
	FURR_COND_INVCOUNT, FURR_COND_WATERSKIN1, FURR_COND_WATERSKIN2, FURR_COND_DISTANCE, FURR_COND_ONESHOT,
	FURR_COND_NOT_ONESHOT, FURR_COND_ONESHOT_VALUE, FURR_COND_AKEY_PRESSED, FURR_COND_VEHICLE,
	FURR_COND_KINDS
};

struct FURRConditionRow {
	const char *name;
	int32_t args;
	bool compares;      // six names, one per comparison
};

static const FURRConditionRow furr_conditions[FURR_COND_KINDS] = {
	{"ACTIVE", 1, false}, {"TRIGGERED", 1, false}, {"ROOM", 2, false}, {"STATE", 2, false}, {"ANIM", 2, false}, {"HEALTH", 2, true},
	{"POS_X", 2, true}, {"POS_Y", 2, true}, {"POS_Z", 2, true}, {"SUPPLY", 2, true}, {"WEAPON", 1, false}, {"FLIPPED", 1, false},
	{"INVCOUNT", 2, true}, {"WATERSKIN1", 1, true}, {"WATERSKIN2", 1, true}, {"DISTANCE", 3, true}, {"ONESHOT", 1, false},
	{"NOT_ONESHOT", 1, false}, {"ONESHOT", 2, true}, {"AKEY_PRESSED", 1, false}, {"VEHICLE", 0, false},
};
static const char *const furr_condition_prefixes[3] = {"IF_", "_AND_", "_OR_"};
static const char *const furr_condition_signs[6] = {"=", "!=", ">", "<", "<=", ">="};   // FURRCompare's order

// A conditional's token is no row of the table: FURR_CONDITION_TOKEN, the prefix
// (IF / AND / OR), the kind and the comparison. 213 names, one routine.
#define FURR_CONDITION_TOKEN 0x10000
static int32_t furr_condition_token(const char *name) {
	for (int32_t prefix = 0; prefix < 3; prefix++) {
		const size_t n = strlen(furr_condition_prefixes[prefix]);
		if (strncmp(name, furr_condition_prefixes[prefix], n) != 0)
			continue;
		for (int32_t kind = 0; kind < FURR_COND_KINDS; kind++) {
			const size_t k = strlen(furr_conditions[kind].name);
			if (strncmp(name + n, furr_conditions[kind].name, k) != 0)
				continue;
			const char *rest = name + n + k;
			if (!furr_conditions[kind].compares) {
				if (!rest[0])
					return FURR_CONDITION_TOKEN | prefix << 8 | kind << 3;
				continue;
			}
			for (int32_t cc = 0; cc < 6; cc++)
				if (strcmp(rest, furr_condition_signs[cc]) == 0)
					return FURR_CONDITION_TOKEN | prefix << 8 | kind << 3 | cc;
		}
	}
	return -1;
}

static void furr_condition_name(int32_t token, char *out, size_t size) {
	const FURRConditionRow &row = furr_conditions[token >> 3 & 31];
	snprintf(out, size, "%s%s%s", furr_condition_prefixes[token >> 8 & 3], row.name, row.compares ? furr_condition_signs[token & 7] : "");
}

static bool furr_holds(int64_t value, int64_t operand, FURRCompare cc) {
	switch (cc) {
		case FURR_CMP_EQ: return value == operand;
		case FURR_CMP_NE: return value != operand;
		case FURR_CMP_GT: return value > operand;
		case FURR_CMP_LT: return value < operand;
		case FURR_CMP_LE: return value <= operand;
		case FURR_CMP_GE: return value >= operand;
	}
	return false;
}

// Is the item triggered (`flags` high byte, 0x29): the five code bits all set
// and the timer not waiting, turned round by the reverse bit.
static bool furr_item_triggered(const ITEM_INFO *item) {
	const uint8_t high = (uint8_t)((uint16_t)item->flags >> 8);
	bool ok = (high & 0x40) != 0;
	if ((high & 0x3E) == 0x3E && item->timer >= 0)
		ok = !ok;
	return ok;
}

static bool furr_test_condition(int32_t token, const int32_t *arg, const char *name) {
	const FURRConditionKind kind = (FURRConditionKind)(token >> 3 & 31);
	const FURRCompare cc = (FURRCompare)(token & 7);
	const ITEM_INFO *item = nullptr;

	if (kind <= FURR_COND_POS_Z || kind == FURR_COND_DISTANCE) {
		item = furr_item(arg[0], name);
		if (!item)
			return false;
	}

	switch (kind) {
		case FURR_COND_ACTIVE: return item->active;
		case FURR_COND_TRIGGERED: return furr_item_triggered(item);
		case FURR_COND_ROOM: return item->room_number == (int16_t)arg[1];
		case FURR_COND_STATE: return item->current_anim_state == (int16_t)arg[1];
		case FURR_COND_ANIM: return item->anim_number == (int16_t)arg[1];
		case FURR_COND_HEALTH: return furr_holds(item->hit_points, (int16_t)arg[1], cc);
		case FURR_COND_POS_X: return furr_holds(item->pos.x_pos, arg[1], cc);
		case FURR_COND_POS_Y: return furr_holds(item->pos.y_pos, arg[1], cc);
		case FURR_COND_POS_Z: return furr_holds(item->pos.z_pos, arg[1], cc);

		case FURR_COND_SUPPLY:
		case FURR_COND_WEAPON: {   // a word / a byte (bit 0) of Lara's record, by its address
			FURRExeView view;
			uint8_t low = 0, high = 0;
			if (!furr_read_exe_byte(view, (uint32_t)arg[0], &low) ||
			    (kind == FURR_COND_SUPPLY && !furr_read_exe_byte(view, (uint32_t)arg[0] + 1, &high))) {
				if (furr_first_report((uint32_t)arg[0]))
					Log(1, "FURR %s: exe address 0x%06X is not one the port maps - false", name, (uint32_t)arg[0]);
				return false;
			}
			if (kind == FURR_COND_WEAPON)
				return low & 1;
			return furr_holds((int16_t)(low | high << 8), (int16_t)arg[1], cc);
		}

		case FURR_COND_FLIPPED: return arg[0] >= 0 && arg[0] < MAX_FLIPMAPS && flip_stats[arg[0]] != 0;
		case FURR_COND_INVCOUNT: return furr_holds((int16_t)have_i_got_object((int16_t)arg[0]), (int16_t)arg[1], cc);
		case FURR_COND_WATERSKIN1: return furr_holds((int8_t)lara.small_water_skin, (int8_t)arg[0], cc);
		case FURR_COND_WATERSKIN2: return furr_holds((int8_t)lara.big_water_skin, (int8_t)arg[0], cc);

		case FURR_COND_DISTANCE: {
			// The exe squares and adds in 32 bits, which turns round beyond 46340
			// units - 45 squares - and answers wrongly there: counted in 64 here.
			const ITEM_INFO *other = furr_item(arg[1], name);
			if (!other)
				return false;
			const int64_t dx = (int64_t)other->pos.x_pos - item->pos.x_pos;
			const int64_t dy = (int64_t)other->pos.y_pos - item->pos.y_pos;
			const int64_t dz = (int64_t)other->pos.z_pos - item->pos.z_pos;
			return furr_holds(dx * dx + dy * dy + dz * dz, (int64_t)arg[2] * arg[2], cc);
		}

		case FURR_COND_ONESHOT: return furr_oneshot_get(arg[0]) != 0;
		case FURR_COND_NOT_ONESHOT: return furr_oneshot_get(arg[0]) == 0;
		// The exe compares the counter as a SIGNED byte, so 128..255 count as less
		// than nothing; INC_ONESHOT counts to 255. Compared as the numbers they are.
		case FURR_COND_ONESHOT_VALUE: return furr_holds(furr_oneshot_get(arg[0]), (uint8_t)arg[1], cc);
		case FURR_COND_AKEY_PRESSED: return ((uint32_t)input & (uint32_t)arg[0]) != 0;
		case FURR_COND_VEHICLE: return lara.vehicle != NO_ITEM;
		default: return false;
	}
}

static void furr_run_condition(int32_t token, const int32_t *arg) {
	const int32_t prefix = token >> 8 & 3;
	char name[48];
	furr_condition_name(token, name, sizeof(name));

	if (prefix == 0 || furr_state_read(name) == (prefix == 1))
		furr_state_set(furr_test_condition(token, arg, name));

	if (T4P_GETENV("T4P_DEBUG_FURR")) {
		fprintf(stderr, "FURR_COND: gc=%u %s %d %d %d -> %s\n", (uint32_t)GlobalCounter, name, arg[0], arg[1], arg[2],
		        furr_state ? "true" : "false");
		fflush(stderr);
	}
}

FURRResult furr_cmd_else(FURRParameters p) {
	furr_state_set(!furr_state_read("_ELSE"));
	return FURR_RESULT_OK;
}

// _THEN_RETURN: the final TREP's also ends the flipeffect that runs.
FURRResult furr_cmd_then_return(FURRParameters p) {
	if (!furr_state_read("_THEN_RETURN"))
		return FURR_RESULT_OK;
	if (!furr_t4l_rules())
		flipeffect = -1;
	return FURR_RESULT_RET;
}

// CALL_FE n: the routine itself, in T4Larson's exes unless its one-shot flag is
// set. The exe tests `n <= 47` for "one of the game's own" where the first
// scripted one IS 47: that one could never be called, here it can.
#define FURR_CALL_DEPTH 32
static void furr_call_fe(int32_t n, const char *command) {
	static int32_t depth;

	if (n < FIRST_FURR_FLIPEFFECT || n >= LAST_FURR_FLIPEFFECT) {
		if (furr_first_report(0xA0000000u | (uint32_t)(n & 0xffff)))
			Log(1, "FURR %s: %d is no scripted flipeffect - skipped", command, n);
		return;
	}
	if (furr_t4l_rules() && furr_oneshot_get(n))
		return;
	if (depth >= FURR_CALL_DEPTH) {
		if (furr_first_report(0x90000000u | (uint32_t)n))
			Log(1, "FURR %s: flipeffect %d called %d deep - stopped (the exe would run out of stack)", command, n, depth);
		return;
	}
	furr_trace(command, n, 0);
	depth++;
	furr_execute_furr_flipeffect(n);
	depth--;
}

FURRResult furr_cmd_call_fe(FURRParameters p) {
	furr_state_set(true);   // eax: the number, and what the called one leaves in it
	furr_call_fe(p.first_parameter, "CALL_FE");
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_then_call_fe(FURRParameters p) {
	if (furr_state_read("_THEN_CALL_FE")) {
		furr_state_set(true);
		furr_call_fe(p.first_parameter, "_THEN_CALL_FE");
		furr_state_set(true);
	}
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_then_trigger(FURRParameters p) {
	if (furr_state_read("_THEN_TRIGGER"))
		furr_trigger_item(p.first_parameter, p.second_parameter, false, "_THEN_TRIGGER");
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_then_trigger_os(FURRParameters p) {
	if (furr_state_read("_THEN_TRIGGER_OS"))
		furr_trigger_item(p.first_parameter, p.second_parameter, true, "_THEN_TRIGGER_OS");
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_then_antitrigger(FURRParameters p) {
	if (furr_state_read("_THEN_ANTITRIGGER"))
		furr_antitrigger_item(p.first_parameter, "_THEN_ANTITRIGGER");
	return FURR_RESULT_OK;
}

// The four older one-line forms (test item, item to trigger; no timer).
static FURRResult furr_if_item(FURRParameters p, bool triggered, bool anti, const char *name) {
	const ITEM_INFO *item = furr_item(p.first_parameter, name);
	if (item && (triggered ? furr_item_triggered(item) : (bool)item->active)) {
		if (anti)
			furr_antitrigger_item(p.second_parameter, name);
		else
			furr_trigger_item(p.second_parameter, 0, false, name);
	}
	return FURR_RESULT_OK;
}
FURRResult furr_cmd_iftriggered_trigger(FURRParameters p) { return furr_if_item(p, true, false, "IFTRIGGERED_TRIGGER"); }
FURRResult furr_cmd_ifactive_trigger(FURRParameters p) { return furr_if_item(p, false, false, "IFACTIVE_TRIGGER"); }
FURRResult furr_cmd_iftriggered_antitrigger(FURRParameters p) { return furr_if_item(p, true, true, "IFTRIGGERED_ANTITRIGGER"); }
FURRResult furr_cmd_ifactive_antitrigger(FURRParameters p) { return furr_if_item(p, false, true, "IFACTIVE_ANTITRIGGER"); }

// DEC_ONESHOT / INC_ONESHOT n (T4L): the flag as a counter, 0..255.
static void furr_count_oneshot(int32_t n, int32_t step, const char *command) {
	const uint8_t value = furr_oneshot_get(n);
	if (value != (step < 0 ? 0 : 255))
		furr_oneshot_set(n, (uint8_t)(value + step), command);
	furr_trace(command, n, value);
}
FURRResult furr_cmd_dec_oneshot(FURRParameters p) { furr_count_oneshot(p.first_parameter, -1, "DEC_ONESHOT"); return FURR_RESULT_OK; }
FURRResult furr_cmd_inc_oneshot(FURRParameters p) { furr_count_oneshot(p.first_parameter, 1, "INC_ONESHOT"); return FURR_RESULT_OK; }
FURRResult furr_cmd_then_dec_oneshot(FURRParameters p) {
	if (furr_state_read("_THEN_DEC_ONESHOT"))
		furr_count_oneshot(p.first_parameter, -1, "_THEN_DEC_ONESHOT");
	return FURR_RESULT_OK;
}
FURRResult furr_cmd_then_inc_oneshot(FURRParameters p) {
	if (furr_state_read("_THEN_INC_ONESHOT"))
		furr_count_oneshot(p.first_parameter, 1, "_THEN_INC_ONESHOT");
	return FURR_RESULT_OK;
}

// SET_MOVIEBARS height speed: `call 0x4396D0` - SetFadeClip.
FURRResult furr_cmd_set_moviebars(FURRParameters p) {
	SetFadeClip((int16_t)(p.first_parameter & 0xFF), (int16_t)(p.second_parameter & 0xFF));
	furr_trace("SET_MOVIEBARS", p.first_parameter, p.second_parameter);
	return FURR_RESULT_OK;
}

// PLAY_ITEM_ANIM item n: animation n of the item's own slot, from its first
// frame - nothing when it plays it already.
FURRResult furr_cmd_play_item_anim(FURRParameters p) {
	ITEM_INFO *item = furr_item(p.first_parameter, "PLAY_ITEM_ANIM");
	if (item) {
		const int16_t anim = (int16_t)(objects[item->object_number].anim_index + p.second_parameter);
		if (item->anim_number != anim) {
			item->anim_number = anim;
			item->frame_number = anims[anim].frame_base;
		}
		furr_trace("PLAY_ITEM_ANIM", p.first_parameter, p.second_parameter);
	}
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_play_item_frame(FURRParameters p) {
	ITEM_INFO *item = furr_item(p.first_parameter, "PLAY_ITEM_FRAME");
	if (item)
		item->frame_number = (int16_t)(anims[item->anim_number].frame_base + p.second_parameter);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_set_item_state(FURRParameters p) {
	ITEM_INFO *item = furr_item(p.first_parameter, "SET_ITEM_STATE");
	if (item)
		item->current_anim_state = (int16_t)p.second_parameter;
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_set_item_nextstate(FURRParameters p) {
	ITEM_INFO *item = furr_item(p.first_parameter, "SET_ITEM_NEXTSTATE");
	if (item)
		item->goal_anim_state = (int16_t)p.second_parameter;
	return FURR_RESULT_OK;
}

// PLAY_SOUNDTRACK_LOOP track flag: S_CDPlay(track, flag); with flag 1 and a
// track below 256 it is the level's background - started only when it is not
// the one that runs, and remembered as that (0x7FE0FC, CurrentAtmosphere).
FURRResult furr_cmd_play_soundtrack_loop(FURRParameters p) {
	const int32_t track = p.first_parameter & 0xFFFF;
	const int32_t flag = p.second_parameter & 0xFF;
	furr_trace("PLAY_SOUNDTRACK_LOOP", track, flag);
	if (flag == 1 && track < 256) {
		if (CurrentAtmosphere == track)
			return FURR_RESULT_OK;
		CurrentAtmosphere = (uint8_t)track;
	}
	S_CDPlay(track, flag);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_load_level_pos(FURRParameters p) {
	gfLevelComplete = (uint8_t)p.first_parameter;
	gfRequiredStartPos = (uint8_t)p.second_parameter;
	furr_trace("LOAD_LEVEL_POS", p.first_parameter, p.second_parameter);
	return FURR_RESULT_OK;
}

// SET_HANDMESH slot: item_flags[2] of Lara, what the animation commands 43 / 44
// (MeshSwapToPour / MeshSwapFromPour) take her left hand from.
FURRResult furr_cmd_set_handmesh(FURRParameters p) {
	lara_item->item_flags[2] = (int16_t)p.first_parameter;
	return FURR_RESULT_OK;
}

// START_SCROLLER (T4L): `mov byte [block + 0x2000], 1`, for a credits-scroller
// patch neither known T4L exe has: kept in the block, nothing scrolls.
FURRResult furr_cmd_start_scroller(FURRParameters p) {
	trep_block_raw[0x2000] = 1;
	if (furr_first_report(0x80000001u))
		Log(1, "FURR START_SCROLLER: T4Larson's credits scroller is not in the port");
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_remove_puzzlecombo(FURRParameters p) {
	lara.puzzleitemscombo &= ~(1 << (p.first_parameter & 15));
	return FURR_RESULT_OK;
}

// STORE_WEAPONS / STORE_AMMO (T4L): 12 bytes from 0x80DFD2 and 24 from 0x80DFFF
// into the block (+0x2001, +0x200D). RESTORE_WEAPONS ORs the first nine back
// (the weapons, the laser sight, the binoculars, the crowbar); RESTORE_AMMO adds
// the twelve words, 65535 the most - so -1, "without end", stays -1. The
// twelfth is the beetle's counter with the low half of the blind timer.
#define TREP_BLOCK_STORED_WEAPONS 0x2001u
#define TREP_BLOCK_STORED_AMMO 0x200Du
static void furr_store_lara_bytes(uint32_t address, uint32_t count, uint32_t offset) {
	FURRExeView view;
	for (uint32_t i = 0; i < count; i++)
		furr_read_exe_byte(view, address + i, &trep_block_raw[offset + i]);
}

FURRResult furr_cmd_store_weapons(FURRParameters p) {
	furr_store_lara_bytes(0x80DFD2u, 12, TREP_BLOCK_STORED_WEAPONS);
	furr_trace("STORE_WEAPONS", 0, 0);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_store_ammo(FURRParameters p) {
	furr_store_lara_bytes(0x80DFFFu, 24, TREP_BLOCK_STORED_AMMO);
	furr_trace("STORE_AMMO", 0, 0);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_restore_weapons(FURRParameters p) {
	FURRExeView view;
	for (uint32_t i = 0; i < 9; i++) {
		uint8_t byte = 0;
		furr_read_exe_byte(view, 0x80DFD2u + i, &byte);
		furr_write_exe_byte(view, 0x80DFD2u + i, byte | trep_block_raw[TREP_BLOCK_STORED_WEAPONS + i]);
	}
	furr_commit_exe_view(view, "RESTORE_WEAPONS");
	furr_trace("RESTORE_WEAPONS", 0, 0);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_restore_ammo(FURRParameters p) {
	FURRExeView view;
	for (uint32_t i = 0; i < 12; i++) {
		uint8_t low = 0, high = 0;
		furr_read_exe_byte(view, 0x80DFFFu + 2 * i, &low);
		furr_read_exe_byte(view, 0x80DFFFu + 2 * i + 1, &high);
		uint32_t sum = (uint32_t)(low | high << 8) +
		               (uint32_t)(trep_block_raw[TREP_BLOCK_STORED_AMMO + 2 * i] | trep_block_raw[TREP_BLOCK_STORED_AMMO + 2 * i + 1] << 8);
		if (sum > 0xFFFF)
			sum = 0xFFFF;
		furr_write_exe_byte(view, 0x80DFFFu + 2 * i, (uint8_t)sum);
		furr_write_exe_byte(view, 0x80DFFFu + 2 * i + 1, (uint8_t)(sum >> 8));
	}
	furr_commit_exe_view(view, "RESTORE_AMMO");
	furr_trace("RESTORE_AMMO", 0, 0);
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_set_cwbeetle_counter(FURRParameters p) {
	lara.beetle_uses = (uint8_t)p.first_parameter;
	return FURR_RESULT_OK;
}

FURRResult furr_cmd_remove_cwbeetle(FURRParameters p) {
	lara.mechanical_scarab &= 0xF8;
	return FURR_RESULT_OK;
}

// SHOW_TITLE_LOGO (T4L): `mov byte [0x45143F], 1` - from then on the title fades
// its logo in. Only an exe with the patch for it asks (The Jerusalem Project).
uint8_t trep_title_logo;
FURRResult furr_cmd_show_title_logo(FURRParameters p) {
	trep_title_logo = 1;
	furr_trace("SHOW_TITLE_LOGO", 0, 0);
	return FURR_RESULT_OK;
}

// TRY_MOVETO_LARA item x z (T4L): the item goes to the point x beside and z in
// front of Lara, unless a ceiling, a wall or a floor more than 768 above her is
// there. The point is TestHeight's (0x466EE0, the motorbike's); The Jerusalem
// Project's exe also refuses a floor 512 or more below it (0x466FCC -> 0xC49C00).
FURRResult furr_cmd_try_moveto_lara(FURRParameters p) {
	const int32_t x = p.second_parameter, z = p.third_parameter;
	ITEM_INFO *item = furr_item(p.first_parameter, "TRY_MOVETO_LARA");
	furr_state_set(false);
	if (!item || !lara_item)
		return FURR_RESULT_OK;

	const int32_t sz = z * phd_sin(lara_item->pos.x_rot) >> W2V_SHIFT;
	const int32_t sx = x * phd_sin(lara_item->pos.z_rot) >> W2V_SHIFT;
	const int32_t sy = phd_sin(lara_item->pos.y_rot), cy = phd_cos(lara_item->pos.y_rot);
	PHD_VECTOR to;
	to.x = lara_item->pos.x_pos + ((x * cy + z * sy) >> W2V_SHIFT);
	to.y = lara_item->pos.y_pos + sx - sz;
	to.z = lara_item->pos.z_pos + ((z * cy - x * sy) >> W2V_SHIFT);
	int16_t room_number = lara_item->room_number;
	FLOOR_INFO *floor = GetFloor(to.x, to.y, to.z, &room_number);
	const int32_t ceiling = GetCeiling(floor, to.x, to.y, to.z);
	int32_t height = NO_HEIGHT;
	if (to.y >= ceiling && ceiling != NO_HEIGHT) {
		height = GetHeight(floor, to.x, to.y, to.z);
		if (NGFlepExePatches()->trep_test_height_drop && height - to.y >= 512)
			height = NO_HEIGHT;
		else if (to.y > height)
			to.y = height;
	}

	if (height != NO_HEIGHT && lara_item->pos.y_pos - to.y < 768) {
		item->pos.x_pos = to.x;
		item->pos.y_pos = to.y;
		item->pos.z_pos = to.z;
		if (item->room_number != room_number)
			ItemNewRoom((int16_t)p.first_parameter, room_number);
		furr_state_set(true);
	}
	furr_trace(furr_state ? "TRY_MOVETO_LARA: moved" : "TRY_MOVETO_LARA: no room", p.first_parameter, height);
	return FURR_RESULT_OK;
}

// CHANGE_POSITION: Lara's x and z.
FURRResult furr_cmd_change_position(FURRParameters p) {
	lara_item->pos.x_pos = p.first_parameter;
	lara_item->pos.z_pos = p.second_parameter;
	return FURR_RESULT_OK;
}

FURRNameTableEntry furr_name_table[] = {
	{"ONESHOT", FURR_ONESHOT},
	{"EQUIP", FURR_EQUIP},
	{"HOLSTER_WEAPONS", FURR_HOLSTER_WEAPONS},
	{"INC_HP", FURR_INC_HP},
	{"DEC_HP", FURR_DEC_HP},
	{"INC_AIR", FURR_INC_AIR},
	{"DEC_AIR", FURR_DEC_AIR},
	{"INC_SPRINT", FURR_INC_SPRINT},
	{"DEC_SPRINT", FURR_DEC_SPRINT},
	{"SET_POISON", FURR_SET_POISON},
	{"KILL_LARA", FURR_KILL_LARA},
	{"REMOVE_PISTOLS", FURR_REMOVE_PISTOLS},
	{"SET_BINOCULARS", FURR_SET_BINOCULARS},
	{"SET_CROWBAR", FURR_SET_CROWBAR},
	{"SET_LASERSIGHT", FURR_SET_LASERSIGHT},
	{"DEACTIVATE_WEAPONS", FURR_DEACTIVATE_WEAPONS},
	{"ACTIVATE_PISTOLS", FURR_ACTIVATE_PISTOLS},
	{"ACTIVATE_UZIS", FURR_ACTIVATE_UZIS},
	{"ACTIVATE_REVOLVER", FURR_ACTIVATE_REVOLVER},
	{"ACTIVATE_SHOTGUN", FURR_ACTIVATE_SHOTGUN},
	{"ACTIVATE_GRENADEGUN", FURR_ACTIVATE_GRENADEGUN},
	{"ACTIVATE_CROSSBOW", FURR_ACTIVATE_CROSSBOW},
	{"EMPTY_HOLSTERS", FURR_EMPTY_HOLSTERS},
	{"FILL_HOLSTERS", FURR_FILL_HOLSTERS},
	{"EMPTY_BACKDRAW", FURR_EMPTY_BACKDRAW},
	{"FILL_BACKDRAW", FURR_FILL_BACKDRAW},
	{"REMOVE_ALL_GUNS", FURR_REMOVE_ALL_GUNS},
	{"CALL_FLIP", FURR_CALL_FLIP},
	{"MOV_BYTE", FURR_MOV_BYTE},
	{"MOV_WORD", FURR_MOV_WORD},
	{"MOV_DWORD", FURR_MOV_DWORD},
	{"ADD_KEY", FURR_ADD_KEY},
	{"REMOVE_KEY", FURR_REMOVE_KEY},
	{"ADD_QUESTITEM", FURR_ADD_QUESTITEM},
	{"REMOVE_QUESTITEM", FURR_REMOVE_QUESTITEM},
	{"ADD_EXAMINE1", FURR_ADD_EXAMINE1},
	{"REMOVE_EXAMINE1", FURR_REMOVE_EXAMINE1},
	{"ADD_EXAMINE2", FURR_ADD_EXAMINE2},
	{"REMOVE_EXAMINE2", FURR_REMOVE_EXAMINE2},
	{"ADD_EXAMINE3", FURR_ADD_EXAMINE3},
	{"REMOVE_EXAMINE3", FURR_REMOVE_EXAMINE3},
	{"SET_WATERSKIN1", FURR_SET_WATERSKIN1},
	{"SET_WATERSKIN2", FURR_SET_WATERSKIN2},
	{"SET_PUZZLEITEM", FURR_SET_PUZZLEITEM},
	{"ADD_PUZZLEITEM", FURR_ADD_PUZZLEITEM},
	{"ADD_PUZZLECOMBO", FURR_ADD_PUZZLECOMBO},
	{"SET_SUPPLY", FURR_SET_SUPPLY},
	{"ADD_SUPPLY", FURR_ADD_SUPPLY},
	{"ADD_WEAPON", FURR_ADD_WEAPON},
	{"REMOVE_WEAPON", FURR_REMOVE_WEAPON},
	{"START_TIMER", FURR_START_TIMER},
	{"START_TIMER_FROM", FURR_START_TIMER_FROM},
	{"SET_TIMER", FURR_SET_TIMER},
	{"STOP_TIMER", FURR_STOP_TIMER},
	{"FREEZE_NORMAL_TIMER", FURR_FREEZE_NORMAL_TIMER},
	{"FREEZE_INVERTED_TIMER", FURR_FREEZE_INVERTED_TIMER},
	{"LOAD_LEVEL", FURR_LOAD_LEVEL},
	{"FLASH_RED", FURR_FLASH_RED},
	{"FLASH_ORANGE", FURR_FLASH_ORANGE},
	{"FLASH_YELLOW", FURR_FLASH_YELLOW},
	{"FLASH_GREEN", FURR_FLASH_GREEN},
	{"FLASH_LIGHTGREEN", FURR_FLASH_LIGHTGREEN},
	{"FLASH_BLUE", FURR_FLASH_BLUE},
	{"SHAKE_CAMERA", FURR_SHAKE_CAMERA},
	{"SHAKE_CAMERA_SOFT", FURR_SHAKE_CAMERA_SOFT},
	{"SHAKE_CAMERA_MEDIUM", FURR_SHAKE_CAMERA_MEDIUM},
	{"SHAKE_CAMERA_HEAVY", FURR_SHAKE_CAMERA_HEAVY},
	{"LARA_DRIPS", FURR_LARA_DRIPS},
	{"SET_LEGEND_TIME", FURR_SET_LEGEND_TIME},
	{"SET_LEGEND_STRING", FURR_SET_LEGEND_STRING},
	{"PLAY_ANIM", FURR_PLAY_ANIM},
	{"ORIENTATE", FURR_ORIENTATE},
	{"ROTATE", FURR_ROTATE},
	{"CHANGE_POSITION_X", FURR_CHANGE_POSITION_X},
	{"CHANGE_POSITION_Y", FURR_CHANGE_POSITION_Y},
	{"CHANGE_POSITION_Z", FURR_CHANGE_POSITION_Z},
	{"CHANGE_ACCEL", FURR_CHANGE_ACCEL},
	{"CHANGE_VERT_ACCEL", FURR_CHANGE_VERT_ACCEL},
	{"CHANGE_ROOM", FURR_CHANGE_ROOM},
	{"ADD_POSITION", FURR_ADD_POSITION},
	{"UVROTATE", FURR_UVROTATE},
	{"MOVE_ITEM_X", FURR_MOVE_ITEM_X},
	{"MOVE_ITEM_Y", FURR_MOVE_ITEM_Y},
	{"MOVE_ITEM_Z", FURR_MOVE_ITEM_Z},
	{"KILL_ITEM", FURR_KILL_ITEM},
	{"SET_HP", FURR_SET_HP},
	{"SPEEDDN", FURR_SPEEDDN},
	{"SPEEDUP", FURR_SPEEDUP},
	{"CAMERA_FOLLOW", FURR_CAMERA_FOLLOW},
	{"LOCK_CONTROLS", FURR_LOCK_CONTROLS},
	{"UNLOCK_CONTROLS", FURR_UNLOCK_CONTROLS},
	{"MOVE_MIRROR", FURR_MOVE_MIRROR},
	{"ONESHOT_STATE", FURR_ONESHOT_STATE},
	{"SWAP_INVENTORY", FURR_SWAP_INVENTORY},
	{"CHANGE_WEATHER", FURR_CHANGE_WEATHER},
	{"SWAP_LARA_MESH", FURR_SWAP_LARA_MESH},
	{"RETURN_TRUE", FURR_RETURN_TRUE},
	{"STOP", FURR_STOP},
	{"RESET", FURR_RESET},
	{"RET", FURR_RET},
	{"RETN", FURR_RETN},
	{"NOP", FURR_NOP},
	{"USE_BINOCULARS", FURR_USE_BINOCULARS},
	{"ADD_DIARY", FURR_ADD_DIARY},
	{"ACTIVATE_BAR", FURR_ACTIVATE_BAR},
	{"DEACTIVATE_BAR", FURR_DEACTIVATE_BAR},
	{"CALL", FURR_CALL},
	{"SHATTER_ITEM", FURR_SHATTER_ITEM},
	{"LARA_ON_FIRE", FURR_LARA_ON_FIRE},
	{"BLEED", FURR_BLEED},
	{"SHOW_STATS", FURR_SHOW_STATS},
	{"DRAW_BMP", FURR_DRAW_BMP},
	{"PLAY_SAMPLE", FURR_PLAY_SAMPLE},
	{"PLAY_SOUNDTRACK", FURR_PLAY_SOUNDTRACK},
	{"SAVE_GAME", FURR_SAVE_GAME},
	{"LOAD_GAME", FURR_LOAD_GAME},
	{"PICKUP_ITEM", FURR_PICKUP_ITEM},
	{"DRAW_ITEM", FURR_DRAW_ITEM},
	{"FADEOUT", FURR_FADEOUT},
	{"SHOW_INVENTORY", FURR_SHOW_INVENTORY},
	{"PLAY_FMV", FURR_PLAY_FMV},
	{"ACTIVATE_ITEM", FURR_ACTIVATE_ITEM},
	{"DAMP_LOOPED", FURR_DAMP_LOOPED},
	{"ONLY_IN_WATER", FURR_ONLY_IN_WATER},
	{"ONLY_ON_LAND", FURR_ONLY_ON_LAND},
	{"ENVIRONMENT", FURR_ENVIRONMENT},
	{"NO_FADEOUT", FURR_NO_FADEOUT},
	{"IF_PRESSED", FURR_IF_PRESSED},
	{"IF_NOT_PRESSED", FURR_IF_NOT_PRESSED},
	{"IF_LARA=", FURR_IF_LARA_EQUAL},
	{"IF_LARA!=", FURR_IF_LARA_NOT},
	{"IF_LARA>", FURR_IF_LARA_GREATER_THAN},
	{"IF_LARA<", FURR_IF_LARA_LESS_THAN},
	{"IF_LARA>=", FURR_IF_LARA_EQUAL_OR_GREATER_THAN},
	{"IF_LARA<=", FURR_IF_LARA_EQUAL_OR_LESS_THAN},
	{"IF_CARRY_GUNS", FURR_IF_CARRY_GUNS},
	{"IF_NOT_CARRY_GUNS", FURR_IF_NOT_CARRY_GUNS },

	// The names TREP's syntax files give them (log 889)
	{"BYTE_IF=", FURR_BYTE_IF_EQL},
	{"BYTE_IF!=", FURR_BYTE_IF_NOT},
	{"BYTE_IF>", FURR_BYTE_IF_GT},
	{"BYTE_IF<", FURR_BYTE_IF_LT},
	{"BYTE_IF<=", FURR_BYTE_IF_ELT},
	{"BYTE_IF>=", FURR_BYTE_IF_EGT},
	{"WORD_IF=", FURR_WORD_IF_EQL},
	{"WORD_IF!=", FURR_WORD_IF_NOT},
	{"WORD_IF>", FURR_WORD_IF_GT},
	{"WORD_IF<", FURR_WORD_IF_LT},
	{"WORD_IF<=", FURR_WORD_IF_ELT},
	{"WORD_IF>=", FURR_WORD_IF_EGT},
	{"DWORD_IF=", FURR_DWORD_IF_EQL},
	{"DWORD_IF!=", FURR_DWORD_IF_NOT},
	{"DWORD_IF>", FURR_DWORD_IF_GT},
	{"DWORD_IF<", FURR_DWORD_IF_LT},
	{"DWORD_IF<=", FURR_DWORD_IF_ELT},
	{"DWORD_IF>=", FURR_DWORD_IF_EGT},

	// Log 1299
	{"CHANGE_POSITION", FURR_CHANGE_POSITION},
	{"TRIGGER", FURR_TRIGGER},
	{"TRIGGER_OS", FURR_TRIGGER_OS},
	{"ANTITRIGGER", FURR_ANTITRIGGER},
	{"FLYBY_START", FURR_FLYBY_START},
	{"FLYBY_STOP", FURR_FLYBY_STOP},
	{"FLIPMAP", FURR_FLIPMAP},
	{"FLIPON", FURR_FLIPON},
	{"FLIPOFF", FURR_FLIPOFF},
	{"IFTRIGGERED_TRIGGER", FURR_IFTRIGGERED_TRIGGER},
	{"IFACTIVE_TRIGGER", FURR_IFACTIVE_TRIGGER},
	{"IFTRIGGERED_ANTITRIGGER", FURR_IFTRIGGERED_ANTITRIGGER},
	{"IFACTIVE_ANTITRIGGER", FURR_IFACTIVE_ANTITRIGGER},
	{"DEC_ONESHOT", FURR_DEC_ONESHOT},
	{"INC_ONESHOT", FURR_INC_ONESHOT},
	{"_THEN_DEC_ONESHOT", FURR_THEN_DEC_ONESHOT},
	{"_THEN_INC_ONESHOT", FURR_THEN_INC_ONESHOT},
	{"_ELSE", FURR_ELSE},
	{"_THEN_CALL_FE", FURR_THEN_CALL_FE},
	{"_THEN_RETURN", FURR_THEN_RETURN},
	{"CALL_FE", FURR_CALL_FE},
	{"_THEN_TRIGGER", FURR_THEN_TRIGGER},
	{"_THEN_TRIGGER_OS", FURR_THEN_TRIGGER_OS},
	{"_THEN_ANTITRIGGER", FURR_THEN_ANTITRIGGER},
	{"SET_MOVIEBARS", FURR_SET_MOVIEBARS},
	{"PLAY_ITEM_ANIM", FURR_PLAY_ITEM_ANIM},
	{"PLAY_ITEM_FRAME", FURR_PLAY_ITEM_FRAME},
	{"SET_ITEM_STATE", FURR_SET_ITEM_STATE},
	{"SET_ITEM_NEXTSTATE", FURR_SET_ITEM_NEXTSTATE},
	{"PLAY_SOUNDTRACK_LOOP", FURR_PLAY_SOUNDTRACK_LOOP},
	{"LOAD_LEVEL_POS", FURR_LOAD_LEVEL_POS},
	{"SET_HANDMESH", FURR_SET_HANDMESH},
	{"START_SCROLLER", FURR_START_SCROLLER},
	{"REMOVE_PUZZLECOMBO", FURR_REMOVE_PUZZLECOMBO},
	{"STORE_WEAPONS", FURR_STORE_WEAPONS},
	{"STORE_AMMO", FURR_STORE_AMMO},
	{"RESTORE_WEAPONS", FURR_RESTORE_WEAPONS},
	{"RESTORE_AMMO", FURR_RESTORE_AMMO},
	{"TRY_MOVETO_LARA", FURR_TRY_MOVETO_LARA},
	{"SET_CWBEETLE_COUNTER", FURR_SET_CWBEETLE_COUNTER},
	{"REMOVE_CWBEETLE", FURR_REMOVE_CWBEETLE},
	{"SHOW_TITLE_LOGO", FURR_SHOW_TITLE_LOGO},

	// Spellings this table used before log 889, kept as aliases. They come
	// AFTER every opcode: the interpreter reads furr_name_table[opcode] for its
	// log lines, so the first FURR_OPCODE_COUNT entries stay in enum order.
	{"BYTE_IF_EQL", FURR_BYTE_IF_EQL},
	{"BYTE_IF_NOT", FURR_BYTE_IF_NOT},
	{"BYTE_IF_GT", FURR_BYTE_IF_GT},
	{"BYTE_IF_LT", FURR_BYTE_IF_LT},
	{"BYTE_IF_ELT", FURR_BYTE_IF_ELT},
	{"BYTE_IF_EGT", FURR_BYTE_IF_EGT},
	{"WORD_IF_EQL", FURR_WORD_IF_EQL},
	{"WORD_IF_NOT", FURR_WORD_IF_NOT},
	{"WORD_IF_GT", FURR_WORD_IF_GT},
	{"WORD_IF_LT", FURR_WORD_IF_LT},
	{"WORD_IF_ELT", FURR_WORD_IF_ELT},
	{"WORD_IF_EGT", FURR_WORD_IF_EGT},
	{"DWORD_IF_EQL", FURR_DWORD_IF_EQL},
	{"DWORD_IF_NOT", FURR_DWORD_IF_NOT},
	{"DWORD_IF_GT", FURR_DWORD_IF_GT},
	{"DWORD_IF_LT", FURR_DWORD_IF_LT},
	{"DWORD_IF_ELT", FURR_DWORD_IF_ELT},
	{"DWORD_IF_EGT", FURR_DWORD_IF_EGT},
};


FURRDataTable furr_data_table[] = {
	{2, furr_cmd_oneshot}, // ONESHOT
	{1, furr_cmd_equip}, // EQUIP
	{0, furr_cmd_holster_weapons}, // HOLSTER_WEAPONS
	{2, furr_cmd_inc_hp}, // INC_HP
	{1, furr_cmd_dec_hp}, // DEC_HP
	{2, furr_cmd_inc_air}, // INC_AIR
	{1, furr_cmd_dec_air}, // DEC_AIR
	{2, furr_cmd_inc_sprint}, // INC_SPRINT
	{1, furr_cmd_dec_sprint}, // DEC_SPRINT
	{1, furr_cmd_set_poison}, // SET_POISON
	{0, furr_cmd_kill_lara}, // KILL_LARA
	{0, furr_cmd_remove_pistols}, // REMOVE_PISTOLS
	{1, furr_cmd_set_binoculars}, // SET_BINOCULARS
	{1, furr_cmd_set_crowbar}, // SET_CROWBAR
	{1, furr_cmd_set_lasersight}, // SET_LASERSIGHT
	{0, furr_cmd_deactive_weapons}, // DEACTIVATE_WEAPONS
	{0, furr_cmd_activate_pistols}, // ACTIVATE_PISTOLS
	{0, furr_cmd_activate_uzis}, // ACTIVATE_UZIS
	{0, furr_cmd_activate_revolver}, // ACTIVATE_REVOLVER
	{0, furr_cmd_activate_shotgun}, // ACTIVATE_SHOTGUN
	{0, furr_cmd_activate_grenadegun}, // ACTIVATE_GRENADEGUN
	{0, furr_cmd_activate_crossbow}, // ACTIVATE_CROSSBOW
	{0, furr_cmd_empty_holsters}, // FURR_EMPTY_HOLSTERS,
	{1, furr_cmd_fill_holsters}, // FURR_FILL_HOLSTERS,
	{0, furr_cmd_empty_backdraw}, // FURR_EMPTY_BACKDRAW,
	{1, furr_cmd_fill_backdraw}, // FURR_FILL_BACKDRAW,
	{0, furr_cmd_remove_all_guns}, // FURR_REMOVE_ALL_GUNS,
	{1, furr_cmd_call_flip}, // FURR_CALL_FLIP,
	{2, furr_cmd_move_byte}, // FURR_MOV_BYTE,
	{2, furr_cmd_move_word}, // FURR_MOV_WORD,
	{2, furr_cmd_move_dword}, // FURR_MOV_DWORD,
	{1, furr_cmd_add_key}, // FURR_ADD_KEY,
	{1, furr_cmd_remove_key}, // FURR_REMOVE_KEY,
	{1, furr_cmd_add_questitem}, // FURR_ADD_QUESTITEM,
	{1, furr_cmd_remove_questitem}, // FURR_REMOVE_QUESTITEM,
	{0, furr_cmd_add_examine1}, // FURR_ADD_EXAMINE1,
	{0, furr_cmd_remove_examine1}, // FURR_REMOVE_EXAMINE1,
	{0, furr_cmd_add_examine2}, // FURR_ADD_EXAMINE2,
	{0, furr_cmd_remove_examine2}, // FURR_REMOVE_EXAMINE2,
	{0, furr_cmd_add_examine3}, // FURR_ADD_EXAMINE3,
	{0, furr_cmd_remove_examine3}, // FURR_REMOVE_EXAMINE3,
	{1, furr_cmd_set_waterskin1}, // FURR_SET_WATERSKIN1,
	{1, furr_cmd_set_waterskin2}, // FURR_SET_WATERSKIN2,
	{2, furr_cmd_set_puzzleitem}, // FURR_SET_PUZZLEITEM,
	{2, furr_cmd_add_puzzleitem}, // FURR_ADD_PUZZLEITEM,
	{1, furr_cmd_add_puzzlecombo}, // FURR_ADD_PUZZLECOMBO,
	{2, furr_cmd_set_supply},  // FURR_SET_SUPPLY,
	{2, furr_cmd_add_supply}, // FURR_ADD_SUPPLY,
	{1, furr_cmd_add_weapon}, // FURR_ADD_WEAPON,
	{1, furr_cmd_remove_weapon}, // FURR_REMOVE_WEAPON,
	{0, furr_cmd_start_timer}, // FURR_START_TIMER,
	{1, furr_cmd_start_timer_from_time}, // FURR_START_TIMER_FROM,
	{1, furr_cmd_set_timer}, // FURR_SET_TIMER,
	{0, furr_cmd_stop_timer}, // FURR_STOP_TIMER,
	{0, furr_cmd_freeze_normal_timer}, // FURR_FREEZE_NORMAL_TIMER,
	{0, furr_cmd_freeze_inverted_timer}, // FURR_FREEZE_INVERTED_TIMER,
	{1, furr_cmd_load_level}, // FURR_LOAD_LEVEL,
	{0, furr_cmd_flash_red}, // FURR_FLASH_RED,
	{0, furr_cmd_flash_orange}, // FURR_FLASH_ORANGE,
	{0, furr_cmd_flash_yellow}, // FURR_FLASH_YELLOW,
	{0, furr_cmd_flash_green}, // FURR_FLASH_GREEN,
	{0, furr_cmd_flash_lightgreen}, // FURR_FLASH_LIGHTGREEN,
	{0, furr_cmd_flash_blue}, // FURR_FLASH_BLUE,
	{1, furr_cmd_shake_camera}, // FURR_SHAKE_CAMERA,
	{0, furr_cmd_shake_camera_soft}, // FURR_SHAKE_CAMERA_SOFT,
	{0, furr_cmd_shake_camera_medium}, // FURR_SHAKE_CAMERA_MEDIUM,
	{0, furr_cmd_shake_camera_heavy}, // FURR_SHAKE_CAMERA_HEAVY,
	{1, furr_cmd_lara_drips}, // FURR_LARA_DRIPS,
	{1, furr_cmd_legend_time}, // FURR_SET_LEGEND_TIME,
	{1, furr_cmd_legend_string}, // FURR_SET_LEGEND_STRING,
	{1, furr_cmd_play_anim}, // FURR_PLAY_ANIM,
	{1, furr_cmd_orientate}, // FURR_ORIENTATE,
	{1, furr_cmd_rotate}, // FURR_ROTATE,
	{1, furr_cmd_change_position_x}, // FURR_CHANGE_POSITION_X,
	{1, furr_cmd_change_position_y}, // FURR_CHANGE_POSITION_Y,
	{1, furr_cmd_change_position_z}, // FURR_CHANGE_POSITION_Z,
	{1, furr_cmd_change_accel}, // FURR_CHANGE_ACCEL,
	{1, furr_cmd_change_vert_accel}, // FURR_CHANGE_VERT_ACCEL,
	{1, furr_cmd_change_room}, // FURR_CHANGE_ROOM,
	{2, furr_cmd_add_position}, // FURR_ADD_POSITION,
	{1, furr_cmd_uvrotate}, // FURR_UVROTATE,
	{2, furr_cmd_move_item_x},// FURR_MOVE_ITEM_X,
	{2, furr_cmd_move_item_y},// FURR_MOVE_ITEM_Y,
	{2, furr_cmd_move_item_z},// FURR_MOVE_ITEM_Z,
	{1, furr_cmd_kill_item}, // FURR_KILL_ITEM,
	{2, furr_cmd_set_hp}, // FURR_SET_HP,
	{0, furr_cmd_speeddn}, // FURR_SPEEDDN,
	{0, furr_cmd_speedup}, // FURR_SPEEDUP,
	{0, furr_cmd_camera_follow}, // FURR_CAMERA_FOLLOW,
	{0, furr_cmd_lock_controls}, // FURR_LOCK_CONTROLS,
	{0, furr_cmd_unlock_controls},// FURR_UNLOCK_CONTROLS,
	{2, furr_cmd_move_mirror}, // FURR_MOVE_MIRROR,
	{2, furr_cmd_oneshot_state}, // FURR_ONESHOT_STATE,
	{0, furr_cmd_swap_inventory}, // FURR_SWAP_INVENTORY,
	{1, furr_cmd_change_weather}, // FURR_CHANGE_WEATHER,
	{2, furr_cmd_swap_lara_mesh}, // FURR_SWAP_LARA_MESH,
	{0, furr_cmd_return_true}, // FURR_RETURN_TRUE,
	{0, furr_cmd_stop}, // FURR_STOP,
	{0, furr_cmd_reset}, // FURR_RESET,
	{0, furr_cmd_ret}, // FURR_RET,
	{0, furr_cmd_retn}, // FURR_RETN,
	{0, furr_cmd_nop}, // FURR_NOP,
	{0, furr_cmd_use_binoculars}, // FURR_USE_BINOCULARS,
	{1, furr_cmd_add_diary}, // FURR_ADD_DIARY,
	{0, furr_cmd_activate_bar}, // FURR_ACTIVATE_BAR,
	{0, furr_cmd_deactivate_bar}, // FURR_DEACTIVATE_BAR,
	{1, furr_cmd_call}, // FURR_CALL,
	{1, furr_cmd_shatter_item}, // FURR_SHATTER_ITEM,
	{0, furr_cmd_lara_on_fire}, // FURR_LARA_ON_FIRE,
	{0, furr_cmd_bleed}, // FURR_BLEED,
	{0, furr_cmd_show_stats}, // FURR_SHOW_STATS,
	{1, furr_cmd_draw_bmp}, // FURR_DRAW_BMP,
	{1, furr_cmd_play_sample}, // FURR_PLAY_SAMPLE,
	{1, furr_cmd_play_soundtrack}, // FURR_PLAY_SOUNDTRACK,
	{0, furr_cmd_save_game}, // FURR_SAVE_GAME,
	{0, furr_cmd_load_game}, // FURR_LOAD_GAME,
	{1, furr_cmd_pickup_item}, // FURR_PICKUP_ITEM,
	{2, furr_cmd_draw_item}, // FURR_DRAW_ITEM,
	{0, furr_cmd_fadeout}, // FURR_FADEOUT,
	{0, furr_cmd_show_inventory}, // FURR_SHOW_INVENTORY,
	{1, furr_cmd_play_fmv}, // FURR_PLAY_FMV,
	{1, furr_cmd_activate_item}, // FURR_ACTIVATE_ITEM,
	{2, furr_cmd_show_damp_looped}, // FURR_DAMP_LOOPED,
	{0, furr_cmd_only_in_water}, // FURR_ONLY_IN_WATER,
	{0, furr_cmd_only_on_land}, // FURR_ONLY_ON_LAND,
	{1, furr_cmd_environment}, // FURR_ENVIRONMENT,
	{1, furr_cmd_no_fadeout}, // FURR_NO_FADEOUT,

	{1, furr_cmd_if_pressed }, // FURR_IF_PRESSED,
	{1, furr_cmd_if_not_pressed }, // FURR_IF_NOT_PRESSED,

	{2, furr_cmd_if_lara_equals }, // FURR_IF_LARA_EQUAL,
	{2, furr_cmd_if_lara_not }, // FURR_IF_LARA_NOT,
	{2, furr_cmd_if_lara_greater_than }, // FURR_IF_LARA_GREATER_THAN,
	{2, furr_cmd_if_lara_less_than }, // FURR_IF_LARA_LESS_THAN,
	{2, furr_cmd_if_lara_equal_or_greater_than }, // FURR_IF_LARA_EQUAL_OR_GREATER_THAN,
	{2, furr_cmd_if_lara_equal_or_less_than }, // FURR_IF_LARA_EQUAL_OR_LESS_THAN,

	{0, furr_cmd_if_carry_guns }, // FURR_IF_CARRY_GUNS,
	{0, furr_cmd_if_not_carry_guns }, // FURR_IF_NOT_CARRY_GUNS,


	{2, furr_cmd_byte_if_eql }, // FURR_BYTE_IF_EQL (=)
	{2, furr_cmd_byte_if_not }, // FURR_BYTE_IF_NOT (!=)
	{2, furr_cmd_byte_if_gt }, // FURR_BYTE_IF_GT (>)
	{2, furr_cmd_byte_if_lt }, // FURR_BYTE_IF_LT (<)
	{2, furr_cmd_byte_if_elt }, // FURR_BYTE_IF_ELT (<=)
	{2, furr_cmd_byte_if_egt }, // FURR_BYTE_IF_EGT (>=)

	{2, furr_cmd_word_if_eql }, // FURR_WORD_IF_EQL (=)
	{2, furr_cmd_word_if_not }, // FURR_WORD_IF_NOT (!=)
	{2, furr_cmd_word_if_gt }, // FURR_WORD_IF_GT (>)
	{2, furr_cmd_word_if_lt }, // FURR_WORD_IF_LT (<)
	{2, furr_cmd_word_if_elt }, // FURR_WORD_IF_ELT (<=)
	{2, furr_cmd_word_if_egt }, // FURR_WORD_IF_EGT (>=)

	{2, furr_cmd_dword_if_eql }, // FURR_DWORD_IF_EQL (=)
	{2, furr_cmd_dword_if_not }, // FURR_DWORD_IF_NOT (!=)
	{2, furr_cmd_dword_if_gt }, // FURR_DWORD_IF_GT (>)
	{2, furr_cmd_dword_if_lt }, // FURR_DWORD_IF_LT (<)
	{2, furr_cmd_dword_if_elt }, // FURR_DWORD_IF_ELT (<=)
	{2, furr_cmd_dword_if_egt }, // FURR_DWORD_IF_EGT (>=)

	// Log 1299
	{2, furr_cmd_change_position}, // FURR_CHANGE_POSITION
	{2, furr_cmd_trigger}, // FURR_TRIGGER
	{2, furr_cmd_trigger_os}, // FURR_TRIGGER_OS
	{1, furr_cmd_antitrigger}, // FURR_ANTITRIGGER
	{2, furr_cmd_flyby_start}, // FURR_FLYBY_START
	{0, furr_cmd_flyby_stop}, // FURR_FLYBY_STOP
	{1, furr_cmd_flipmap}, // FURR_FLIPMAP
	{1, furr_cmd_flipon}, // FURR_FLIPON
	{1, furr_cmd_flipoff}, // FURR_FLIPOFF
	{2, furr_cmd_iftriggered_trigger}, // FURR_IFTRIGGERED_TRIGGER
	{2, furr_cmd_ifactive_trigger}, // FURR_IFACTIVE_TRIGGER
	{2, furr_cmd_iftriggered_antitrigger}, // FURR_IFTRIGGERED_ANTITRIGGER
	{2, furr_cmd_ifactive_antitrigger}, // FURR_IFACTIVE_ANTITRIGGER
	{1, furr_cmd_dec_oneshot}, // FURR_DEC_ONESHOT
	{1, furr_cmd_inc_oneshot}, // FURR_INC_ONESHOT
	{1, furr_cmd_then_dec_oneshot}, // FURR_THEN_DEC_ONESHOT
	{1, furr_cmd_then_inc_oneshot}, // FURR_THEN_INC_ONESHOT
	{0, furr_cmd_else}, // FURR_ELSE
	{1, furr_cmd_then_call_fe}, // FURR_THEN_CALL_FE
	{0, furr_cmd_then_return}, // FURR_THEN_RETURN
	{1, furr_cmd_call_fe}, // FURR_CALL_FE
	{2, furr_cmd_then_trigger}, // FURR_THEN_TRIGGER
	{2, furr_cmd_then_trigger_os}, // FURR_THEN_TRIGGER_OS
	{1, furr_cmd_then_antitrigger}, // FURR_THEN_ANTITRIGGER
	{2, furr_cmd_set_moviebars}, // FURR_SET_MOVIEBARS
	{2, furr_cmd_play_item_anim}, // FURR_PLAY_ITEM_ANIM
	{2, furr_cmd_play_item_frame}, // FURR_PLAY_ITEM_FRAME
	{2, furr_cmd_set_item_state}, // FURR_SET_ITEM_STATE
	{2, furr_cmd_set_item_nextstate}, // FURR_SET_ITEM_NEXTSTATE
	{2, furr_cmd_play_soundtrack_loop}, // FURR_PLAY_SOUNDTRACK_LOOP
	{2, furr_cmd_load_level_pos}, // FURR_LOAD_LEVEL_POS
	{1, furr_cmd_set_handmesh}, // FURR_SET_HANDMESH
	{0, furr_cmd_start_scroller}, // FURR_START_SCROLLER
	{1, furr_cmd_remove_puzzlecombo}, // FURR_REMOVE_PUZZLECOMBO
	{0, furr_cmd_store_weapons}, // FURR_STORE_WEAPONS
	{0, furr_cmd_store_ammo}, // FURR_STORE_AMMO
	{0, furr_cmd_restore_weapons}, // FURR_RESTORE_WEAPONS
	{0, furr_cmd_restore_ammo}, // FURR_RESTORE_AMMO
	{3, furr_cmd_try_moveto_lara}, // FURR_TRY_MOVETO_LARA
	{1, furr_cmd_set_cwbeetle_counter}, // FURR_SET_CWBEETLE_COUNTER
	{0, furr_cmd_remove_cwbeetle}, // FURR_REMOVE_CWBEETLE
	{0, furr_cmd_show_title_logo}, // FURR_SHOW_TITLE_LOGO
};
static_assert(sizeof(furr_data_table) / sizeof(FURRDataTable) == FURR_OPCODE_COUNT, "one row per opcode");

//

int32_t furr_get_opcode_for_command_string(const char* command_name) {
	for (int32_t i = 0; i < (sizeof(furr_name_table) / sizeof(FURRNameTableEntry)); i++) {
		if (strcmp(command_name, furr_name_table[i].opcode_name) == 0) {
			return furr_name_table[i].opcode_token;
		}
	}

	return furr_condition_token(command_name);
}

int32_t furr_get_arg_count_for_opcode(const FURROpcode opcode) {
	if ((int32_t)opcode >= FURR_CONDITION_TOKEN)
		return furr_conditions[(int32_t)opcode >> 3 & 31].args;

	if (opcode < FURR_OPCODE_COUNT) {
		if (opcode < (sizeof(furr_data_table) / sizeof(FURRDataTable))) {
			FURRDataTable* data_table = &furr_data_table[opcode];
			return data_table->arg_count;
		} else {
			return -1;
		}
	} else {
		return -1;
	}
}

// ---- TREP's saved block (exe 0xD90000, written whole to trepsave.N) beyond
// the one-shot flags: the "multi-purpose bar" and the weather (log 785).
int32_t trep_bar_value = TREP_BAR_FULL;   // +0x210
uint8_t trep_bar_on = 0;                  // +0x214
uint8_t trep_weather = 0;                 // +0x270
// The bar's numbers are operands of its stub (30 / 15 / 40, black and
// 0xFFFFAA00 on disk); eSSe rewrites them per level (esse.cpp: AoD Redux runs
// 2 / 10 / 20 with #E53528).
int32_t trep_bar_fall = 30;
int32_t trep_bar_rise = 15;
int32_t trep_bar_damage = 40;
uint32_t trep_bar_colour_main = 0xFFFFAA00;
uint32_t trep_bar_colour_back = 0xFF000000;

// The title clears the whole block (exe 0x4514AB -> 0xC418F0 / 0xC436A0).
// A level start does not: a one-shot stays spent and the weather stays on
// from one level into the next.
void TrepStateResetAtTitle() {
	furr_clear_oneshot_buffer();
	trep_bar_value = TREP_BAR_FULL;
	trep_bar_on = 0;
	trep_weather = 0;
	memset(trep_block_raw, 0, sizeof(trep_block_raw));   // SWAP_INVENTORY's store, ADD_DIARY's list (log 889)
}

// A trepsave read: the bytes of TREP's block the port keeps raw come from the
// file (a Windows file has the swap store and the diary list there; the port's
// own files hold zeros - S_TREPSavegame does not write them, log 889).
void TrepBlockRawFromSave(const uint8_t *buffer, size_t size) {
	memset(trep_block_raw, 0, sizeof(trep_block_raw));
	if (size > 0x200)
		memcpy(trep_block_raw + 0x200, buffer + 0x200, (size < TREP_BLOCK_SIZE ? size : TREP_BLOCK_SIZE) - 0x200);
}

// A trepsave as T4Larson's games write it here: the exe's own file, 0x3000 bytes from 0xD90000 (0xC41850 / 0xC418D0),
// flag of flipeffect n at byte n - 47. The two older TREP games keep the port's first form (trepsave.cpp).
bool furr_saves_exe_layout() {
	return furr_t4l_rules();
}

void TrepBlockToSave(uint8_t *buffer, size_t size) {
	FURRExeView view;
	for (size_t i = 0; i < size && i < TREP_BLOCK_SIZE; i++)
		furr_read_exe_byte(view, FURR_EXE_TREP_BLOCK + (uint32_t)i, &buffer[i]);
}

void TrepWeatherApply() {
	// T4P_DEBUG_TREP_WEATHER=<1 rain|2 snow|3 both>: as if a FURR CHANGE_WEATHER had run (log 839).
	if (!trep_weather) {
		if (const char *forced = T4P_GETENV("T4P_DEBUG_TREP_WEATHER"))
			trep_weather = (uint8_t)(atoi(forced) & 3);
	}
	if (!trep_weather)
		return;

	t4p_rain_type = (trep_weather == 1 || trep_weather == 3) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
	t4p_snow_type = (trep_weather == 2 || trep_weather == 3) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
}

// CHANGE_WEATHER, or a write to the byte (+0x270): the exe draws the weather by
// the byte every frame (0xC43F40: 1 rain, 2 snow, 3 both, anything else none),
// so 0 switches it OFF - TrepWeatherApply leaves the level's weather alone on 0,
// which is right at a level start and was wrong here until log 889.
void TrepWeatherSet(uint8_t weather) {
	if (T4P_GETENV("T4P_DEBUG_TREP_WEATHER_TRACE") && weather != trep_weather) {   // log 965
		fprintf(stderr, "TREP_WEATHER: gc=%u level=%d byte %d -> %d (1 rain, 2 snow, 3 both)\n", (uint32_t)GlobalCounter,
		        (int32_t)gfCurrentLevel, (int32_t)trep_weather, (int32_t)weather);
		fflush(stderr);
	}
	trep_weather = weather;
	t4p_rain_type = (weather == 1 || weather == 3) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
	t4p_snow_type = (weather == 2 || weather == 3) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
}

// What the trigger stores for flipeffect `id` (exe 0x44ABBC -> 0xC14000): a
// one-shot routine that has run is "no flipeffect".
int32_t FurrTriggeredFlipeffect(int32_t id) {
	// `cmp byte [flag], 1`: a counter of 2 or more (ONESHOT_STATE) lets the trigger through; T4Larson's
	// dispatcher stops it then.
	if (!ng_script_is_trng && id >= FIRST_FURR_FLIPEFFECT && id < LAST_FURR_FLIPEFFECT && furr_oneshot_get(id) == 1)
		return -1;

	return id;
}

// The bar itself (exe 0x4521F3 -> 0xC435D0, in DrawGameInfo right behind the
// health bar, once a drawn frame): shown while below full, falling while a
// zone holds it on (ACTIVATE_BAR every frame), rising otherwise, and taking
// hit points off Lara every frame while it is empty. AoD Redux: the gas of the
// mines, Atlantis and the pyramid.
void TrepBarFrame() {
	// T4P_DEBUG_TREP_BAR=1 traces; =2 also holds the bar on; =3 holds it on and
	// starts it nearly empty (the damage at zero).
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_TREP_BAR")) {
		static bool primed;

		if (atoi(dbg) >= 2)
			trep_bar_on = 1;

		if (atoi(dbg) == 3 && !primed && gfCurrentLevel) {
			primed = true;
			trep_bar_value = 60;
		}
	}

	if (!trep_bar_on && trep_bar_value >= TREP_BAR_FULL)
		return;

	if (trep_bar_value < TREP_BAR_FULL && gfCurrentLevel)
		S_DrawTrepBar(trep_bar_value * 100 / TREP_BAR_FULL, trep_bar_colour_back, trep_bar_colour_main);

	trep_bar_value += trep_bar_on ? -trep_bar_fall : trep_bar_rise;

	if (trep_bar_value <= 0) {
		lara_item->hit_points -= (int16_t)trep_bar_damage;
		trep_bar_value = 0;
	}

	if (trep_bar_value > TREP_BAR_FULL)
		trep_bar_value = TREP_BAR_FULL;

	if (T4P_GETENV("T4P_DEBUG_TREP_BAR")) {
		fprintf(stderr, "TREP_BAR: gc=%u on=%d value=%d lara_hp=%d\n", (uint32_t)GlobalCounter, (int32_t)trep_bar_on, trep_bar_value,
		        (int32_t)lara_item->hit_points);
		fflush(stderr);
	}
}

void furr_clear_oneshot_buffer() {
	memset(furr_oneshot_buffer, 0, sizeof(furr_oneshot_buffer));
}

// The token stream of one FURR flipeffect, run as the exe runs the routine:
// command after command until one ends it. Returns how many commands ran to
// completion (the debug hook T4P_DEBUG_FURR_TEST reports it).
static int32_t furr_run_tokens(const FURRFlipeffectTable *table, int32_t flipeffect_number) {
	int32_t idx = 0;
	int32_t commands = 0;
	FURRResult previous_result = FURR_RESULT_OK;
	while (idx < table->size) {
		FURROpcode opcode = static_cast<FURROpcode>(table->tokens[idx++]);

		if ((int32_t)opcode >= FURR_CONDITION_TOKEN) {   // IF_ / _AND_ / _OR_ (log 1299)
			const int32_t count = furr_get_arg_count_for_opcode(opcode);
			if (((int32_t)opcode >> 3 & 31) >= FURR_COND_KINDS || idx + count > table->size) {
				Log(1, "FURR flipeffect %d: a condition is missing its arguments at the end of the stream - stopped", flipeffect_number);
				return commands;
			}
			int32_t arg[3] = {};
			for (int32_t i = 0; i < count; i++)
				arg[i] = table->tokens[idx++];
			furr_run_condition((int32_t)opcode, arg);
			commands++;
			previous_result = FURR_RESULT_OK;
			continue;
		}

		// Every opcode has a row since log 889 (the eighteen address comparisons
		// were the last without); the guard stays for a table that falls behind
		// the enum again.
		if ((int32_t)opcode < 0 || (size_t)opcode >= sizeof(furr_data_table) / sizeof(FURRDataTable)) {
			Log(1, "FURR flipeffect %d: opcode %d has no implementation - the rest of this flipeffect is skipped",
			    flipeffect_number, (int32_t)opcode);
			return commands;
		}
		FURRDataTable* data_table = &furr_data_table[opcode];

		// A token stream that ends inside an opcode's arguments: stop rather
		// than read them from behind the buffer.
		if (idx + data_table->arg_count > table->size) {
			Log(1, "FURR flipeffect %d: opcode %d is missing its arguments at the end of the stream - stopped", flipeffect_number, (int32_t)opcode);
			return commands;
		}

		int32_t argument_1 = data_table->arg_count >= 1 ? table->tokens[idx++] : 0;
		int32_t argument_2 = data_table->arg_count >= 2 ? table->tokens[idx++] : 0;

		int32_t argument_3 = data_table->arg_count >= 3 ? table->tokens[idx++] : 0;

		FURRParameters params = { previous_result, argument_1, argument_2, argument_3 };

		previous_result = data_table->func_ptr(params);

		// Commands that end in a call of the exe's and leave in eax what it left there.
		switch (opcode) {
			case FURR_SHATTER_ITEM: case FURR_LARA_ON_FIRE: case FURR_BLEED: case FURR_SHOW_STATS: case FURR_CALL: case FURR_CALL_FLIP:
			case FURR_SAVE_GAME: case FURR_LOAD_GAME: case FURR_SHOW_INVENTORY: case FURR_FADEOUT: case FURR_DAMP_LOOPED: case FURR_PLAY_FMV:
				furr_state = true;
				furr_state_left_by = furr_name_table[opcode].opcode_name;
				break;
			default:
				break;
		}
		if (previous_result != FURR_RESULT_RET)
			commands++;
		switch (previous_result) {
			case FURR_RESULT_ERROR: {
				const char *opcode_name = furr_name_table[opcode].opcode_name;
				Log(0, "Opcode %s failed with an error.\n", opcode_name);
				break;
			}
			case FURR_RESULT_UNIMPLEMENTED: {
				const char* opcode_name = furr_name_table[opcode].opcode_name;
				Log(0, "Opcode %s has not yet been implemented.\n", opcode_name);
				break;
			}
			case FURR_RESULT_RET: {
				return commands;
			}
			case FURR_RESULT_FAILED: {
				previous_result = FURR_RESULT_FAILED;
				break;
			}
			case FURR_RESULT_OK: {
				previous_result = FURR_RESULT_OK;
				break;
			}
			default: {
				break;
			}
		}
	}

	return commands;
}

void furr_execute_furr_flipeffect(int32_t flipeffect_id) {
	if (flipeffect_id < FIRST_FURR_FLIPEFFECT) {
		Log(1, "Invalid FURR flipeffect id %u!\n", flipeffect_id);
		return;
	}
	if (flipeffect_id >= LAST_FURR_FLIPEFFECT) {
		Log(1, "Invalid FURR flipeffect id %u!\n", flipeffect_id);
		return;
	}

	// No one-shot test here: the exe makes it when the TRIGGER stores the
	// number (TestTriggers 0x44ABBC; FurrTriggeredFlipeffect below), not when
	// a routine is dispatched - an animation command runs its routine every
	// time (log 785).
	flipeffect_id -= FIRST_FURR_FLIPEFFECT;

	furr_run_tokens(&furr_flipeffect_table[flipeffect_id], flipeffect_id + FIRST_FURR_FLIPEFFECT);
}

// The flipeffect a trigger left running, once a frame (SoundEffects, 0x436B70). TREP calls the routine every frame
// until something ends it. T4Larson's exes (0xC49892) call it only while its flag is 0, with the camera's type
// held at HEAVY_CAMERA - so that a trigger the script makes does not take the camera from a fixed view - and
// end it after the one call: a trigger zone starts it anew each frame, a heavy trigger once.
static void furr_run_with_state(int32_t id, bool guarded) {
	furr_state_set(true);   // eax: the number
	if (!guarded) {
		furr_execute_furr_flipeffect(id);
		return;
	}
	if (furr_oneshot_get(id))
		return;
	const auto held_type = camera.type;
	camera.type = HEAVY_CAMERA;
	furr_execute_furr_flipeffect(id);
	camera.type = held_type;
}

void furr_run_triggered(int32_t id) {
	const bool guarded = furr_t4l_rules();
	furr_run_with_state(id, guarded);
	if (guarded)
		flipeffect = -1;
}

// An animation command's flipeffect (0x4308DC, 0x449563): the routine of the command's number, in T4Larson's exes
// (0xC498EF; the earlier exe of Wessely's Last Will 0xC496E1, which has no more of T4Larson's dispatch than this) under the same guard.
void furr_run_from_animation(int32_t id) {
	furr_run_with_state(id, NGFlepExePatches()->trep_t4l_animation_guard);
}

bool furr_has_flipeffects() {
	for (const FURRFlipeffectTable &t : furr_flipeffect_table)
		if (t.size)
			return true;
	return false;
}

// T4P_DEBUG_FURR_TEST="<gc>:<CMD> [a1] [a2] [a3]|<CMD> ...[;<gc>:...]" (log 889) runs
// a list of FURR commands through the interpreter once GlobalCounter reaches
// <gc>, one stage at a time - for commands no installed game's manifest holds
// (the eighteen address comparisons). Names as a manifest spells them,
// arguments as integers (0x.. allowed). T4P_DEBUG_FURR=1 traces the comparisons.
void furr_debug_test_frame() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FURR_TEST");
	if (!spec || (gfCurrentLevel == 0 && !T4P_GETENV("T4P_DEBUG_FURR_TEST_TITLE")))   // =1: in the title as well (log 1300)
		return;

	#define FURR_TEST_MAX_STAGES 16
	#define FURR_TEST_MAX_TOKENS 96
	static bool fired[FURR_TEST_MAX_STAGES];

	char all[2048];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *save_stage = NULL;
	for (char *seg = strtok_r(all, ";", &save_stage); seg && stage < FURR_TEST_MAX_STAGES;
	     seg = strtok_r(NULL, ";", &save_stage), stage++) {
		char *colon = strchr(seg, ':');
		if (fired[stage] || !colon || (int32_t)GlobalCounter < atoi(seg))
			continue;
		fired[stage] = true;

		// "<gc>:FE <n>" runs the manifest's own flipeffect n.
		int32_t manifest_fe = 0;
		if (sscanf(colon + 1, " FE %d", &manifest_fe) == 1) {
			if (manifest_fe >= FIRST_FURR_FLIPEFFECT && manifest_fe < LAST_FURR_FLIPEFFECT) {
				const FURRFlipeffectTable *own = &furr_flipeffect_table[manifest_fe - FIRST_FURR_FLIPEFFECT];
				furr_state_set(true);
				const int32_t ran = furr_run_tokens(own, manifest_fe);
				fprintf(stderr, "FURR_TEST: gc=%u stage %d: flipeffect %d (%d tokens) ran %d commands\n", (uint32_t)GlobalCounter,
				        stage, manifest_fe, own->size, ran);
				fflush(stderr);
			}
			continue;
		}

		int32_t tokens[FURR_TEST_MAX_TOKENS];
		FURRFlipeffectTable table;
		table.tokens = tokens;
		table.capacity = FURR_TEST_MAX_TOKENS;

		int32_t listed = 0;
		bool bad = false;
		char *save_cmd = NULL;
		for (char *cmd = strtok_r(colon + 1, "|", &save_cmd); cmd; cmd = strtok_r(NULL, "|", &save_cmd)) {
			char name[64] = {};
			long a1 = 0, a2 = 0, a3 = 0;
			if (sscanf(cmd, " %63s %li %li %li", name, &a1, &a2, &a3) < 1)
				continue;
			const int32_t opcode = furr_get_opcode_for_command_string(name);
			int32_t arg_count = opcode < 0 ? 0 : furr_get_arg_count_for_opcode((FURROpcode)opcode);
			if (arg_count < 0)
				arg_count = 0;
			if (opcode < 0 || table.size + 1 + arg_count > FURR_TEST_MAX_TOKENS) {
				fprintf(stderr, "FURR_TEST: stage %d: '%s' %s - stage skipped\n", stage, name,
				        opcode < 0 ? "is not a FURR command" : "does not fit");
				bad = true;
				break;
			}
			tokens[table.size++] = opcode;
			if (arg_count >= 1)
				tokens[table.size++] = (int32_t)a1;
			if (arg_count >= 2)
				tokens[table.size++] = (int32_t)a2;
			if (arg_count >= 3)
				tokens[table.size++] = (int32_t)a3;
			listed++;
		}
		if (bad)
			continue;

		furr_state_set(true);
		const int32_t ran = furr_run_tokens(&table, 0);
		fprintf(stderr, "FURR_TEST: gc=%u stage %d ran %d of %d commands\n", (uint32_t)GlobalCounter, stage, ran, listed);
		// What the log-889 commands change, for the test's eyes.
		fprintf(stderr, "FURR_TEST_STATE: holster=%d back_gun=%d uvrotate=%d framecount=%d camera_speed=%d lock=%d mirror_room=%d "
		                "mirror_z=%d script_mirror=%d binocular=%d flipeffect=%d weather=%d rain=%d snow=%d hp=%d fade=%d\n",
		        (int32_t)lara.holster, (int32_t)lara.back_gun, (int32_t)gfUVRotate, framecount, (int32_t)camera.speed,
		        (int32_t)bDisableLaraControl, (int32_t)gfMirrorRoom, gfMirrorZPlane,
		        t4p_script_mirror_index >= 0 ? (int32_t)t4p_mirror_info[t4p_script_mirror_index].mirror_room : -2, BinocularRange,
		        (int32_t)flipeffect, (int32_t)trep_weather, (int32_t)t4p_rain_type, (int32_t)t4p_snow_type,
		        lara_item ? (int32_t)lara_item->hit_points : -1, (int32_t)DoFade);
		fflush(stderr);
	}
}

void furr_allocate_flipeffect_buffer(int32_t flipeffect_id, int32_t size) {
	if (flipeffect_id < FIRST_FURR_FLIPEFFECT) {
		Log(1, "Invalid FURR flipeffect id %u!\n", flipeffect_id);
		return;
	}
	if (flipeffect_id >= LAST_FURR_FLIPEFFECT) {
		Log(1, "Invalid FURR flipeffect id %u!\n", flipeffect_id);
		return;
	}

	int32_t table_index = flipeffect_id - FIRST_FURR_FLIPEFFECT;

	if (furr_flipeffect_table[table_index].tokens == nullptr && size > 0) {
		furr_flipeffect_table[table_index].tokens = (int32_t*)SYSTEM_MALLOC(size * sizeof(int32_t));
		if (furr_flipeffect_table[table_index].tokens) {
			memset(furr_flipeffect_table[table_index].tokens, 0, size * sizeof(int32_t));
			furr_flipeffect_table[table_index].capacity = size;
		}
	}
}

void furr_free_all_flipeffect_buffers() {
	for (int32_t i = 0; i < LAST_FURR_FLIPEFFECT - FIRST_FURR_FLIPEFFECT; i++) {
		if (furr_flipeffect_table[i].tokens != nullptr) {
			SYSTEM_FREE(furr_flipeffect_table[i].tokens);
			furr_flipeffect_table[i].tokens = nullptr;
			furr_flipeffect_table[i].size = 0;
			furr_flipeffect_table[i].capacity = 0;
		}
	}
}

void furr_add_flipeffect_token(int32_t flipeffect_id, int32_t token) {
	if (flipeffect_id < FIRST_FURR_FLIPEFFECT)
		return;
	if (flipeffect_id >= LAST_FURR_FLIPEFFECT)
		return;

	int32_t table_index = flipeffect_id - FIRST_FURR_FLIPEFFECT;

	if (furr_flipeffect_table[table_index].tokens) {
		if (furr_flipeffect_table[table_index].size >= furr_flipeffect_table[table_index].capacity) {
			Log(1, "FURR flipeffect %d: more tokens than its buffer was sized for (%d) - dropped",
			    flipeffect_id, furr_flipeffect_table[table_index].capacity);
			return;
		}
		furr_flipeffect_table[table_index].tokens[furr_flipeffect_table[table_index].size] = token;

		furr_flipeffect_table[table_index].size++;
	}
}
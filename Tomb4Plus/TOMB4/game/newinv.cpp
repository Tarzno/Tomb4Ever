// The ring inventory of ClassicInventory games in this file (geometry, motion,
// item displays, examine, context ring) is transcribed in parts from
// Plugin_ClassicInventory (https://github.com/jacquesmn/trng_plugin_classicinventory,
// release 1.2.0.0), Copyright (C) 2018 Jacques Niemand, GNU General Public
// License version 3 or later; adapted for Tomb4Plus in 2026. See
// trng/trng_classic_inventory.h.

#include "../tomb4/pch.h"
#include "newinv.h"
#include "trng/trng_harpoon.h"
#include "trng/trng_flep_patches.h"
#include "../specific/trng_ttf_font.h"   // NGPrintTrueTypeString - the pickup-name caption
#include "../specific/LoadSave.h"
#include "../specific/3dmath.h"
#include "objects.h"
#include "draw.h"
#include "delstuff.h"
#include "../specific/polyinsert.h"
#include "../specific/bgfx.h"
#include "../specific/output.h"
#include "../specific/lighting.h"
#include "../specific/d3dmatrix.h"
#include "../specific/dxsound.h"
#include "../specific/trng_background.h"
#include "../specific/plugin_bass_audio.h"
#include "../specific/file.h"
#include "spotcam.h"
#include "lara2gun.h"
#include "lara1gun.h"
#include "text.h"
#include "sound.h"
#include "lara_states.h"
#include "objects/vehicles/minecart.h"
#include "objects/vehicles/quadbike.h"
#include "objects/vehicles/submarine.h"
#include "../specific/audio.h"
#include "larafire.h"
#include "../specific/input.h"
#include "health.h"
#include "gameflow.h"
#include "control.h"
#include "camera.h"
#include "../specific/dxshell.h"
#include "../specific/gamemain.h"
#include "lara.h"
#include "savegame.h"
#include "../tomb4/tomb4.h"
#include "../specific/dxsound.h"
#include "../specific/drawbars.h"
#include "trng/trng.h"
#include "trng/trng_drones.h"
#include "trng/trng_akyvmix02_tools.h"
#include "trng/trng_diary.h"
#include "trng/trng_savegame_shot.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_classic_inventory.h"
#include "trng/trng_automaticfov.h"
#include "../specific/audio.h"
#include "../tomb4/tomb4plus/t4plus_inventory.h"   // T4Plus{Get,Set}InventoryCount (level-made combinations)
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "trng/trng_triggergroup.h"                // NGTriggerGroupFunction
#include "trng/trng_font.h"                        // ng_font_loaded
#include "trng/trng_inventory.h"
#include "trng/trng_globaltrigger.h"            // NGNotifyPickedUpItem (log 1246)
#include "trng/trng_flipeffect.h"               // NGPerformTRNGFlipEffect (the HELP cheat)
#include "trng/trng_show_sprite.h"              // NGDrawSpriteRecord - a picked-up item shown as a sprite
#include "trng/trng_extra_state.h"              // NGValidateInputLoadgame / Savegame
#include "trep/trep_extras.h"                    // the diary, the counted pistols (log 1300)
#include "trep/esse.h"
#include "trng/trng_default_font.h"

#pragma warning(push)
#pragma warning(disable : 4838)
#pragma warning(disable : 4309)
INVOBJ inventry_objects_list[NUM_INVOBJ] = {
	//main items
	{UZI_ITEM, -4, 0x3E8, 0x4000, 0x6000, 0x4000, 2, TXT_Uzi, 0xffffffff},
	{PISTOLS_ITEM, 6, 0x3E8, 0x4000, (int16_t)0xAD4C, (int16_t)0xBD40, 2, TXT_Pistols, 0xffffffff},
	{SHOTGUN_ITEM, -6, 0x280, (int16_t)0x8000, (int16_t)0xC000, 0x2000, 2, TXT_Shotgun, 1},
	{SIXSHOOTER_ITEM, 0, 0x320, 0x4000, 0x2AAA, 0x3BC2, 2, TXT_Revolver, 1},
	{SIXSHOOTER_ITEM, 0, 0x320, 0x4000, 0x2AAA, 0x3BC2, 2, TXT_Revolver_LaserSight, 11},
	{CROSSBOW_ITEM, 0, 0x300, 0x2000, 0x1800, 0, 2, TXT_Crossbow, 1},
	{CROSSBOW_ITEM, 0, 0x300, 0x2000, 0x1800, 0, 2, TXT_Crossbow_LaserSight, 11},
	{GRENADE_GUN_ITEM, 0, 0x320, 0x4000, 0, 0x2ECC, 2, TXT_Grenade_Gun, 0xffffffff},
	{SHOTGUN_AMMO1_ITEM, 0, 0x1F4, 0x4000, 0, 0, 2, TXT_Shotgun_Normal_Ammo, 0xffffffff},
	{SHOTGUN_AMMO2_ITEM, 0, 0x1F4, 0x4000, 0, 0, 2, TXT_Shotgun_Wideshot_Ammo, 0xffffffff},
	{GRENADE_GUN_AMMO1_ITEM, 3, 0x320, 0x4000, 0, 0, 2, TXT_Grenadegun_Normal_Ammo, 0xffffffff},
	{GRENADE_GUN_AMMO2_ITEM, 3, 0x320, 0x4000, 0, 0, 2, TXT_Grenadegun_Super_Ammo, 0xffffffff},
	{GRENADE_GUN_AMMO3_ITEM, 3, 0x320, 0x4000, 0, 0, 2, TXT_Grenadegun_Flash_Ammo, 0xffffffff},
	{CROSSBOW_AMMO1_ITEM, 0, 0x44C, 0x4000, 0, 0, 2, TXT_Crossbow_Normal_Ammo, 0xffffffff},
	{CROSSBOW_AMMO2_ITEM, 0, 0x44C, 0x4000, 0, 0, 2, TXT_Crossbow_Poison_Ammo, 0xffffffff},
	{CROSSBOW_AMMO3_ITEM, 0, 0x44C, 0x4000, 0, 0, 2, TXT_Crossbow_Explosive_Ammo, 0xffffffff},
	{SIXSHOOTER_AMMO_ITEM, 0, 0x2BC, 0x4000, (int16_t)0xF448, 0, 2, TXT_Revolver_Ammo, 0xffffffff},
	{UZI_AMMO_ITEM, 5, 0x2BC, 0, 0x1508, 0, 2, TXT_Uzi_Ammo, 0xffffffff},
	{PISTOLS_AMMO_ITEM, 4, 0x2BC, 0, 0x4000, 0, 2, TXT_Pistol_Ammo, 0xffffffff},
	{LASERSIGHT_ITEM, 2, 0x2BC, 0x4000, 0x7D0, 0, 2, TXT_LaserSight, 0xffffffff},
	{BIGMEDI_ITEM, 2, 0x320, 0, 0, 0, 2, TXT_Large_Medipack, 0xffffffff},
	{SMALLMEDI_ITEM, 0, 0x200, 0, 0x5000, 0, 2, TXT_Small_Medipack, 0xffffffff},
	{BINOCULARS_ITEM, -1, 0x2BC, 0x1000, 0x7D0, 0, 2, TXT_Binoculars, 0xffffffff},
	{FLARE_INV_ITEM, 2, 0x44C, 0x4000, 0, 0, 2, TXT_Flares, 0xffffffff},
	{COMPASS_ITEM, -14, 0x258, 0, 0x36B0, 0, 0, TXT_Compass, 0xffffffff},
	{MEMCARD_LOAD_INV_ITEM, 2, 0xFA0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{MEMCARD_SAVE_INV_ITEM, 2, 0xFA0, 0, 0, 0, 2, TXT_Save, 0xffffffff},

	//waterskins
	{WATERSKIN1_EMPTY, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Small_Waterskin_Empty, 0xffffffff},
	{WATERSKIN1_1, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Small_Waterskin, 0xffffffff},
	{WATERSKIN1_2, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Small_Waterskin2, 0xffffffff},
	{WATERSKIN1_3, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Small_Waterskin3, 0xffffffff},
	{WATERSKIN2_EMPTY, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin_Empty, 0xffffffff},
	{WATERSKIN2_1, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin, 0xffffffff},
	{WATERSKIN2_2, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin2, 0xffffffff},
	{WATERSKIN2_3, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin3, 0xffffffff},
	{WATERSKIN2_4, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin4, 0xffffffff},
	{WATERSKIN2_5, 2, 0x640, 0, (int16_t)0xC950, 0, 2, TXT_Large_WaterSkin5, 0xffffffff},

	//puzzles and their combines
	{PUZZLE_ITEM1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM2, 14, 0x258, 0, (int16_t)0xC000, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM3, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM4, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM5, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM6, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM7, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM8, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM9, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM10, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM11, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM12, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM1_COMBO1, 18, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM1_COMBO2, 18, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM2_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM2_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM3_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM3_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM4_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM4_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM5_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM5_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM6_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM6_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM7_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM7_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM8_COMBO1, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PUZZLE_ITEM8_COMBO2, 8, 1200, 0, 0, 0, 2, TXT_Load, 0xffffffff},

	//keys and their combines
	{KEY_ITEM1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM3, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM4, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM5, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM6, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM7, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM8, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM9, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM10, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	// xrot is 0xC000 for these two in tomb4.exe (table at file offset 0xAC068,
	// records 75 and 76; four games' exes agree) - the decomp had 0 (log 716).
	{KEY_ITEM11, 4, 0x4B0, 0, (int16_t)0xC000, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM12, 8, 0x4B0, 0, (int16_t)0xC000, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM1_COMBO1, 18, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM1_COMBO2, 18, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM2_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM2_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM3_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM3_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM4_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM4_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM5_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM5_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM6_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM6_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM7_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM7_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM8_COMBO1, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{KEY_ITEM8_COMBO2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},

	//pickup items and their combines
	{PICKUP_ITEM1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM2, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM3, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM4, 8, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM1_COMBO1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM1_COMBO2, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM2_COMBO1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM2_COMBO2, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM3_COMBO1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM3_COMBO2, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM4_COMBO1, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},
	{PICKUP_ITEM4_COMBO2, 14, 0x4B0, 0, 0, 0, 2, TXT_Load, 0xffffffff},

	//quest items
	{QUEST_ITEM1, 0, 0x4B0, (int16_t)0x8000, (int16_t)0xC000, 0, 2, TXT_QuestItem1, 0xffffffff},
	{QUEST_ITEM2, 0, 0x400, (int16_t)0x8000, 0, 0, 2, TXT_QuestItem2, 0xffffffff},
	{QUEST_ITEM3, 0, 0x500, (int16_t)0xC000, 0, (int16_t)0xC000, 2, TXT_QuestItem3, 0xffffffff},
	{QUEST_ITEM4, 0, 0x500, (int16_t)0x4000, 0, (int16_t)0xC000, 2, TXT_QuestItem4, 0xffffffff},
	{QUEST_ITEM5, 0, 0x300, 0, 0, 0x2000, 2, TXT_QuestItem5, 0xffffffff},
	{QUEST_ITEM6, 0, 0x300, (int16_t)0x8000, 0, (int16_t)0x2000, 2, TXT_QuestItem6, 0xffffffff},

	//the rest
	{BURNING_TORCH_ITEM, 14, 0x4B0, 0, 0x4000, 0, 2, TXT_Load, 0xffffffff},
	{CROWBAR_ITEM, 4, 0x76C, 0, 0x4000, 0, 2, TXT_Crowbar, 0xffffffff},
	{CLOCKWORK_BEETLE, 14, 0x2BC, 0x4000, 0, 0, 2, TXT_Mechanical_Scarab_With, 0xffffffff},
	{CLOCKWORK_BEETLE_COMBO2, 14, 0x2BC, 0x4000, 0, 0, 2, TXT_Mechanical_Scarab, 0xffffffff},
	{CLOCKWORK_BEETLE_COMBO1, 18, 0x2BC, 0x4000, 0, 0, 2, TXT_Winding_Key, 0xffffffff},
	{EXAMINE1, 4, 0x514, 0, 0x4000, 0, 2, TXT_Load, 0xffffffff},
	{EXAMINE2, 14, 0x4B0, 0, 0x4000, 0, 2, TXT_Load, 0xffffffff},
	{EXAMINE3, 14, 0x4B0, 0, 0x4000, 0, 2, TXT_Load, 0xffffffff}
};
#pragma warning(pop)

// An inventory item's DISPLAYED name.
//
// tomb4's own name for a slot is `inventry_objects_list[].objname`, a TXT_ id
// (per-level for the puzzle/key/pickup slots, whose `Puzzle=`/`Key=` script
// record sets it; a fixed global [Strings] entry for everything else).
// ClassicInventory adds one more layer on top: a level's CUST_CINV_ITEM record
// can rename ANY item, fixed slots included, and that is the only way a game
// can give a fixed slot two different names in two levels - which TRBiohazard
// does with the crowbar ("Machete" globally, "Crowbar" in The Locomotion).
// Returns nullptr only if the slot has no name at all.
// ClassicInventory's plugin-made items: the reserved slots are empty - no object,
// every mesh shown - until a level makes the item (it is then drawn with the
// slot its CUST_CINV_ITEM_MODEL names, NGCinvItemModelSlot).
static_assert(INV_CINV_NEW1_ITEM == NG_CINV_NEW_ITEM_FIRST_INDEX, "plugin-made items sit at the plugin's item index (script id + 120)");
static_assert(NUM_INVOBJ <= RINGME_OBJLIST_SIZE, "RINGME::current_object_list holds one entry per inventory object");
static_assert(INV_CINV_NEW_LAST_ITEM - INV_CINV_NEW1_ITEM + 1 == NG_CINV_NEW_ITEM_COUNT, "reserved slots = NG_CINV_NEW_ITEM_COUNT");
static struct CinvNewItemSlotsInit {
	CinvNewItemSlotsInit() {
		for (int32_t i = INV_CINV_NONE_PAD; i < NUM_INVOBJ; i++) {
			inventry_objects_list[i].object_number = -1;
			inventry_objects_list[i].meshbits = 0xffffffff;
			inventry_objects_list[i].scale1 = 0x3E8;
		}
	}
} cinv_new_item_slots_init;

static const char *InvObjectName(int32_t inv_index) {
	if (NGCinvIsNewItem(inv_index)) {
		const char *made = NGCinvItemName(inv_index);
		return made ? made : "";
	}
	if (inv_index >= 0 && inv_index < NUM_INVOBJ) {
		const char *cinv = NGCinvItemName(inv_index);
		if (cinv) {
			return cinv;
		}
		return GetFixedStringForTextID(inventry_objects_list[inv_index].objname);
	}
	return nullptr;
}

const char *T4PInventoryName(int16_t object_number) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (inventry_objects_list[i].object_number == object_number) {
			// "Load" is what the table holds where a thing has no name (what is only read, a slot the script names nothing for).
			if (inventry_objects_list[i].objname == TXT_Load)
				return "";
			const char *name = InvObjectName(i);
			return name ? name : "";
		}
	}
	return "";
}

// KEY item rows 2..8 each had INV_KEY1_COMBO2_ITEM as their second half - a
// copy-paste in the decompilation, not the original engine. It made every
// two-part KEY except the first uncombinable: `is_item_currently_combinable`
// asks whether Lara holds the OTHER half named here, so holding KEY5_COMBO1 and
// KEY5_COMBO2 matched nothing and the ring offered only USE. The rows are
// internally self-contradicting, which is what names it as a typo rather than a
// quirk: `combine_KeyItem5` clears keyitemscombo bits 8|9, i.e. KEY5_COMBO1 and
// KEY5_COMBO2, exactly the pair the row failed to name. The PUZZLE and PICKUP
// blocks were always right. Found on Mists of Avalon's "Key Head" + "Key Bit"
// (KEY_ITEM5_COMBO1/2), which no player could assemble.
COMBINELIST dels_handy_combine_table[23] = {
	{combine_revolver_lasersight, INV_REVOLVER_ITEM, INV_LASERSIGHT_ITEM, INV_REVOLVER_LASER_ITEM},
	{combine_crossbow_lasersight, INV_CROSSBOW_ITEM, INV_LASERSIGHT_ITEM, INV_CROSSBOW_LASER_ITEM},
	{combine_PuzzleItem1, INV_PUZZLE1_COMBO1_ITEM, INV_PUZZLE1_COMBO2_ITEM, INV_PUZZLE1_ITEM},
	{combine_PuzzleItem2, INV_PUZZLE2_COMBO1_ITEM, INV_PUZZLE2_COMBO2_ITEM, INV_PUZZLE2_ITEM},
	{combine_PuzzleItem3, INV_PUZZLE3_COMBO1_ITEM, INV_PUZZLE3_COMBO2_ITEM, INV_PUZZLE3_ITEM},
	{combine_PuzzleItem4, INV_PUZZLE4_COMBO1_ITEM, INV_PUZZLE4_COMBO2_ITEM, INV_PUZZLE4_ITEM},
	{combine_PuzzleItem5, INV_PUZZLE5_COMBO1_ITEM, INV_PUZZLE5_COMBO2_ITEM, INV_PUZZLE5_ITEM},
	{combine_PuzzleItem6, INV_PUZZLE6_COMBO1_ITEM, INV_PUZZLE6_COMBO2_ITEM, INV_PUZZLE6_ITEM},
	{combine_PuzzleItem7, INV_PUZZLE7_COMBO1_ITEM, INV_PUZZLE7_COMBO2_ITEM, INV_PUZZLE7_ITEM},
	{combine_PuzzleItem8, INV_PUZZLE8_COMBO1_ITEM, INV_PUZZLE8_COMBO2_ITEM, INV_PUZZLE8_ITEM},
	{combine_KeyItem1, INV_KEY1_COMBO1_ITEM, INV_KEY1_COMBO2_ITEM, INV_KEY1_ITEM},
	{combine_KeyItem2, INV_KEY2_COMBO1_ITEM, INV_KEY2_COMBO2_ITEM, INV_KEY2_ITEM},
	{combine_KeyItem3, INV_KEY3_COMBO1_ITEM, INV_KEY3_COMBO2_ITEM, INV_KEY3_ITEM},
	{combine_KeyItem4, INV_KEY4_COMBO1_ITEM, INV_KEY4_COMBO2_ITEM, INV_KEY4_ITEM},
	{combine_KeyItem5, INV_KEY5_COMBO1_ITEM, INV_KEY5_COMBO2_ITEM, INV_KEY5_ITEM},
	{combine_KeyItem6, INV_KEY6_COMBO1_ITEM, INV_KEY6_COMBO2_ITEM, INV_KEY6_ITEM},
	{combine_KeyItem7, INV_KEY7_COMBO1_ITEM, INV_KEY7_COMBO2_ITEM, INV_KEY7_ITEM},
	{combine_KeyItem8, INV_KEY8_COMBO1_ITEM, INV_KEY8_COMBO2_ITEM, INV_KEY8_ITEM},
	{combine_PickupItem1, INV_PICKUP1_COMBO1_ITEM, INV_PICKUP1_COMBO2_ITEM, INV_PICKUP1_ITEM},
	{combine_PickupItem2, INV_PICKUP2_COMBO1_ITEM, INV_PICKUP2_COMBO2_ITEM, INV_PICKUP2_ITEM},
	{combine_PickupItem3, INV_PICKUP3_COMBO1_ITEM, INV_PICKUP3_COMBO2_ITEM, INV_PICKUP3_ITEM},
	{combine_PickupItem4, INV_PICKUP4_COMBO1_ITEM, INV_PICKUP4_COMBO2_ITEM, INV_PICKUP4_ITEM},
	{combine_ClockWorkBeetle, INV_MECHANICAL_SCARAB_ITEM, INV_WINDING_KEY_ITEM, INV_CLOCKWORK_BEETLE_ITEM}
};

// T4P_DEBUG_INV_DUMP's worker (called from control.cpp).
static const char *InvObjectName(int32_t inv_index);
static int32_t NGInvIndexForObject(int32_t object_number);
void T4PDebugDumpInventory(void) {
	fprintf(stderr, "INVLIST: --- everything Lara holds ---\n");
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		int16_t obj = inventry_objects_list[i].object_number;
		if (obj < 0) continue;
		if (have_i_got_object(obj)) {
			// The combine partner is looked up here through the OBJECT slot,
			// not through is_item_currently_combinable() - that helper walks
			// rings[RING_INVENTORY], which only exists while the ring is open,
			// so calling it from the game loop dereferences null.
			int32_t partner = -1, have_partner = 0;
			for (int32_t c = 0; c < 23; c++) {
				if (dels_handy_combine_table[c].item1 == i) partner = dels_handy_combine_table[c].item2;
				else if (dels_handy_combine_table[c].item2 == i) partner = dels_handy_combine_table[c].item1;
				else continue;
				have_partner = inventry_objects_list[partner].object_number >= 0 &&
				               have_i_got_object(inventry_objects_list[partner].object_number);
				break;
			}
			// Puzzle items are the only COUNTED key-class items (lara.puzzleitems[]);
			// "she has the ore" and "she has FOUR ore" are different answers (624).
			int32_t count = -1;
			if (obj >= PUZZLE_ITEM1 && obj <= PUZZLE_ITEM12) count = lara.puzzleitems[obj - PUZZLE_ITEM1];
			fprintf(stderr, "INVLIST: inv=%d objslot=%d flags=%#x combine_partner=%d(%s) have_partner=%d count=%d name='%s'\n",
			        i, (int32_t)obj, (uint32_t)(uint16_t)inventry_objects_list[i].flags,
			        partner, partner >= 0 && InvObjectName(partner) ? InvObjectName(partner) : "-",
			        have_partner, count,
			        InvObjectName(i) ? InvObjectName(i) : "?");
		}
	}
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (inventry_objects_list[i].flags & 0xF000)
			fprintf(stderr, "INVFLAG: inv=%d objslot=%d flags=%#x name='%s'\n",
			        i, (int32_t)inventry_objects_list[i].object_number,
			        (uint32_t)(uint16_t)inventry_objects_list[i].flags,
			        InvObjectName(i) ? InvObjectName(i) : "?");
	}
	fprintf(stderr, "INVLIST: small_skin=%d big_skin=%d\n", (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin);
	fflush(stderr);
}


static int16_t options_table[NUM_INVOBJ] = {
	OPT_EQUIP | OPT_COMBINE | OPT_UZI,			//INV_UZI_ITEM
	OPT_EQUIP | OPT_COMBINE | OPT_PISTOLS,		//INV_PISTOLS_ITEM
	OPT_EQUIP | OPT_COMBINE | OPT_SHOTGUN,		//INV_SHOTGUN_ITEM
	OPT_EQUIP | OPT_COMBINE | OPT_REVOLVER,		//INV_REVOLVER_ITEM
	OPT_EQUIP | OPT_SEPARATE | OPT_REVOLVER,	//INV_REVOLVER_LASER_ITEM
	OPT_EQUIP | OPT_COMBINE | OPT_CROSSBOW,		//INV_CROSSBOW_ITEM
	OPT_EQUIP | OPT_SEPARATE | OPT_CROSSBOW,	//INV_CROSSBOW_LASER_ITEM
	OPT_EQUIP | OPT_COMBINE | OPT_GRENADE,		//INV_GRENADEGUN_ITEM
	OPT_USE,									//INV_SHOTGUN_AMMO1_ITEM
	OPT_USE,									//INV_SHOTGUN_AMMO2_ITEM
	OPT_USE,									//INV_GRENADEGUN_AMMO1_ITEM
	OPT_USE,									//INV_GRENADEGUN_AMMO2_ITEM
	OPT_USE,									//INV_GRENADEGUN_AMMO3_ITEM
	OPT_USE,									//INV_CROSSBOW_AMMO1_ITEM
	OPT_USE,									//INV_CROSSBOW_AMMO2_ITEM
	OPT_USE,									//INV_CROSSBOW_AMMO3_ITEM
	OPT_USE,									//INV_REVOLVER_AMMO_ITEM
	OPT_USE,									//INV_UZI_AMMO_ITEM
	OPT_USE,									//INV_PISTOLS_AMMO_ITEM
	OPT_USE | OPT_COMBINE,						//INV_LASERSIGHT_ITEM
	OPT_USE,									//INV_BIGMEDI_ITEM
	OPT_USE,									//INV_SMALLMEDI_ITEM
	OPT_USE,									//INV_BINOCULARS_ITEM
	OPT_USE,									//INV_FLARE_INV_ITEM
	OPT_USE,									//INV_COMPASS_ITEM
	OPT_LOAD,									//INV_MEMCARD_LOAD_ITEM
	OPT_SAVE,									//INV_MEMCARD_SAVE_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN1_EMPTY_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN1_1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN1_2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN1_3_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_EMPTY_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_3_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_4_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WATERSKIN2_5_ITEM
	OPT_USE,									//INV_PUZZLE1_ITEM
	OPT_USE,									//INV_PUZZLE2_ITEM
	OPT_USE,									//INV_PUZZLE3_ITEM
	OPT_USE,									//INV_PUZZLE4_ITEM
	OPT_USE,									//INV_PUZZLE5_ITEM
	OPT_USE,									//INV_PUZZLE6_ITEM
	OPT_USE,									//INV_PUZZLE7_ITEM
	OPT_USE,									//INV_PUZZLE8_ITEM
	OPT_USE,									//INV_PUZZLE9_ITEM
	OPT_USE,									//INV_PUZZLE10_ITEM
	OPT_USE,									//INV_PUZZLE11_ITEM
	OPT_USE,									//INV_PUZZLE12_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE1_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE1_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE2_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE2_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE3_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE3_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE4_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE4_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE5_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE5_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE6_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE6_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE7_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE7_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE8_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PUZZLE8_COMBO2_ITEM
	OPT_USE,									//INV_KEY1_ITEM
	OPT_USE,									//INV_KEY2_ITEM
	OPT_USE,									//INV_KEY3_ITEM
	OPT_USE,									//INV_KEY4_ITEM
	OPT_USE,									//INV_KEY5_ITEM
	OPT_USE,									//INV_KEY6_ITEM
	OPT_USE,									//INV_KEY7_ITEM
	OPT_USE,									//INV_KEY8_ITEM
	OPT_USE,									//INV_KEY9_ITEM
	OPT_USE,									//INV_KEY10_ITEM
	OPT_USE,									//INV_KEY11_ITEM
	OPT_USE,									//INV_KEY12_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY1_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY1_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY2_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY2_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY3_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY3_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY4_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY4_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY5_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY5_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY6_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY6_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY7_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY7_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY8_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_KEY8_COMBO2_ITEM
	OPT_USE,									//INV_PICKUP1_ITEM
	OPT_USE,									//INV_PICKUP2_ITEM
	OPT_USE,									//INV_PICKUP3_ITEM
	OPT_USE,									//INV_PICKUP4_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP1_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP1_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP2_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP2_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP3_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP3_COMBO2_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP4_COMBO1_ITEM
	OPT_USE | OPT_COMBINE,						//INV_PICKUP4_COMBO2_ITEM
	OPT_USE,									//INV_QUEST1_ITEM
	OPT_USE,									//INV_QUEST2_ITEM
	OPT_USE,									//INV_QUEST3_ITEM
	OPT_USE,									//INV_QUEST4_ITEM
	OPT_USE,									//INV_QUEST5_ITEM
	OPT_USE,									//INV_QUEST6_ITEM
	OPT_USE,									//INV_BURNING_TORCH_ITEM
	OPT_USE,									//INV_CROWBAR_ITEM
	OPT_USE,									//INV_CLOCKWORK_BEETLE_ITEM
	OPT_USE | OPT_COMBINE,						//INV_MECHANICAL_SCARAB_ITEM
	OPT_USE | OPT_COMBINE,						//INV_WINDING_KEY_ITEM
	OPT_EXAMINE,								//INV_EXAMINE1_ITEM
	OPT_EXAMINE,								//INV_EXAMINE2_ITEM
	OPT_EXAMINE									//INV_EXAMINE3_ITEM
};

// TRNG's inventory memory field 9, "Type Flags" (flipeffects 336-339 and
// AkyVMix02, log 1188), is this table: the exe's word table 0x4AC9B8, which the
// DLL writes and reads directly (1.3.0.7 writer 0x1009bbce / reader 0x10020a6f,
// the table record's offset 0xff). TRNG saves the table at start-up
// (0x10045059) and copies it back at every level start (0x1006cee2, 120 words;
// the source's "INIZIALIZZA DATI DEFAULT PER LIVELLO ATTUALE"), before the
// level's CombineItems= and CUST_HARPOON change it again - so a script's value
// lasts until the next level load or savegame load, as here. TRNG ORs a
// CombineItems= rule's COMBINE / SEPARATE bits into the table; here they are
// added where the table is read (NGCombineRuleNamesItem / MakesItem), so an
// entry a script wrote is marked and read as written: the script's value
// replaces those bits too, as it does in TRNG.
static int16_t options_table_stock[NUM_INVOBJ];
static bool options_table_written[NUM_INVOBJ];
static struct OptionsTableStockInit {
	OptionsTableStockInit() {
		memcpy(options_table_stock, options_table, sizeof(options_table_stock));
	}
} options_table_stock_init;

// A hand-patched exe's own two tables (0x4AC068, 20 bytes a row, and 0x4AC9B8): what differs from ours is taken over
// (log 1300: the medipack's and two quest items' place and turn, and LOAD GAME's three options). Called again at each
// level of an eSSe game: `ours` is this file's table as built, so nothing adds up.
void TrepApplyInventoryTables(const uint8_t *rows, const uint8_t *options) {
	for (int32_t i = 0; i < 119 && i < NUM_INVOBJ; i++) {
		INVOBJ *o = &inventry_objects_list[i];
		int16_t row[8], opts;
		memcpy(row, rows + 20 * i, sizeof(row));
		if (row[0] == o->object_number) {
			o->yoff = row[1];
			o->scale1 = row[2];
			o->yrot = row[3];
			o->xrot = row[4];
			o->zrot = row[5];
			o->flags = row[6];
		}
		memcpy(&opts, options + 2 * i, 2);
		if (opts != options_table_stock[i])
			options_table[i] = options_table_stock[i] = opts;
	}
}

void NGInvOptionsLevelReset() {
	memcpy(options_table, options_table_stock, sizeof(options_table));
	memset(options_table_written, 0, sizeof(options_table_written));
}

// The entry as TRNG's table holds it: the level's CombineItems= bits included,
// unless a script wrote the entry since the level started.
int16_t NGInvOptionsGet(int32_t inv) {
	if (inv < 0 || inv >= NUM_INVOBJ) {
		return 0;
	}
	int16_t opts = options_table[inv];
	if (!options_table_written[inv]) {
		if (NGCombineRuleNamesItem(inv))
			opts |= OPT_COMBINE;
		if (NGCombineRuleMakesItem(inv))
			opts |= OPT_SEPARATE;
	}
	return opts;
}

void NGInvOptionsSet(int32_t inv, int16_t opts) {
	if (inv < 0 || inv >= NUM_INVOBJ) {
		return;
	}
	options_table[inv] = opts;
	options_table_written[inv] = true;
}

// CUST_HARPOON at level load (TRNG 1.3.0.7 0x100ba0e8 / 0x100ba1ff): with the
// command the two crossbow entries take the record's view - TopBorder,
// DistanceFromCam and the three orientations - and HRP_DISABLE_LASER_SIGHT
// takes COMBINE away from the crossbow; without it the DLL writes tomb4's own
// numbers back - here: the entries as they were before the harpoon level.
void NGHarpoonApplyInventory(const NG_HARPOON* harpoon) {
	// Nothing is touched in a game that never switches the harpoon on: other
	// code (a game's manifest, FLEP's HK gun) may own these entries.
	static INVOBJ stock[2];
	static int16_t stock_options;
	static bool applied = false;
	if (applied) {
		inventry_objects_list[INV_CROSSBOW_ITEM] = stock[0];
		inventry_objects_list[INV_CROSSBOW_LASER_ITEM] = stock[1];
		options_table[INV_CROSSBOW_ITEM] = stock_options;
		applied = false;
	}
	if (!harpoon->enabled) {
		return;
	}
	stock[0] = inventry_objects_list[INV_CROSSBOW_ITEM];
	stock[1] = inventry_objects_list[INV_CROSSBOW_LASER_ITEM];
	stock_options = options_table[INV_CROSSBOW_ITEM];
	applied = true;
	for (int32_t i = INV_CROSSBOW_ITEM; i <= INV_CROSSBOW_LASER_ITEM; i++) {
		inventry_objects_list[i].scale1 = harpoon->distance;
		inventry_objects_list[i].yoff = harpoon->top_border;
		inventry_objects_list[i].yrot = harpoon->orient_x;
		inventry_objects_list[i].xrot = harpoon->orient_y;
		inventry_objects_list[i].zrot = harpoon->orient_z;
	}
	if (harpoon->flags & NG_HRP_DISABLE_LASER_SIGHT) {
		options_table[INV_CROSSBOW_ITEM] &= ~OPT_COMBINE;
	}
}

static int16_t optmessages[9] = { TXT_USE, TXT_CHOOSE_AMMO, TXT_COMBINE, TXT_SEPERATE, TXT_EQUIP, TXT_COMBINE_WITH, TXT_LOAD_GAME, TXT_SAVE_GAME, TXT_EXAMINE };

int32_t GLOBAL_enterinventory = NO_ITEM;
int32_t GLOBAL_inventoryitemchosen = NO_ITEM;
int32_t GLOBAL_lastinvitem = NO_ITEM;
int32_t InventoryActive = 0;

// The object a receptacle (keyhole / puzzle hole / crowbar door) asked the
// inventory to open on. init_new_inventry consumes GLOBAL_enterinventory to
// position the STOCK list (setup_objectlist_startposition2) and clears it;
// this stash carries the request one step further so the ClassicInventory
// ring (NGCinvResetUI) can open on the same item - without it the ring came
// up at its remembered position and the player had to navigate to the key.
static int32_t cinv_open_preselect = NO_ITEM;

static RINGME* rings[RING_COUNT];
static RINGME pcring1;
static RINGME pcring2;

#define MAX_AMMO_LIST_SIZE 3
// tomb4's list has THREE entries (0x7FE8C0, 8 bytes each) and nothing in the
// routine that fills it counts them. Stock data never asks for more; a TRNG
// CombineItems= rule can (a weapon that is also a half and a product: EQUIP,
// CHOOSE AMMO, COMBINE, SEPARATE). On the original the fourth entry lands in
// eight unused bytes behind the array and is shown like the others; a fifth
// would overwrite the first ammunition record. Here the list simply has room,
// and every append is counted (log 772).
#define MAX_MENU_OPTIONS 8

static AMMOLIST ammo_object_list[MAX_AMMO_LIST_SIZE];
static MENUTHANG current_options[MAX_MENU_OPTIONS];

static int32_t compass_settle_thang;
static int16_t examine_mode = 0;
static int16_t stats_mode;
static uint8_t current_selected_option;
static int8_t menu_active;
static int8_t ammo_active;
static int8_t oldLaraBusy;

static int8_t* current_ammo_type;
static int16_t AmountShotGunAmmo1 = 0;
static int16_t AmountShotGunAmmo2 = 0;
static int16_t AmountGrenadeAmmo1 = 0;
static int16_t AmountGrenadeAmmo2 = 0;
static int16_t AmountGrenadeAmmo3 = 0;
static int16_t AmountCrossBowAmmo1 = 0;
static int16_t AmountCrossBowAmmo2 = 0;
static int16_t AmountCrossBowAmmo3 = 0;
static int16_t AmountUziAmmo = 0;
static int16_t AmountRevolverAmmo = 0;
static int16_t AmountPistolsAmmo = 0;
static int8_t CurrentPistolsAmmoType = 0;
static int8_t CurrentUziAmmoType = 0;
static int8_t CurrentRevolverAmmoType = 0;
static int8_t CurrentShotGunAmmoType = 0;
static int8_t CurrentGrenadeGunAmmoType = 0;
static int8_t CurrentCrossBowAmmoType = 0;
static int8_t StashedCurrentPistolsAmmoType = 0;
static int8_t StashedCurrentUziAmmoType = 0;
static int8_t StashedCurrentRevolverAmmoType = 0;
static int8_t StashedCurrentShotGunAmmoType = 0;
static int8_t StashedCurrentGrenadeGunAmmoType = 0;
static int8_t StashedCurrentCrossBowAmmoType = 0;
static int8_t Stashedcurrent_selected_option = 0;
static int8_t num_ammo_slots;

static int32_t combine_obj1;
static int32_t combine_obj2;
static int16_t ammo_selector_fade_val;
static int16_t ammo_selector_fade_dir;
static int16_t combine_ring_fade_val;
static int16_t combine_ring_fade_dir;
static int16_t normal_ring_fade_val;
static int16_t normal_ring_fade_dir;
static int8_t ammo_selector_flag;
static int8_t combine_type_flag;
static int8_t seperate_type_flag;

static int32_t xoffset;
static int32_t yoffset;
static int32_t OBJLIST_SPACING;
static int32_t pcbright = 0x7F7F7F;
static int16_t inventry_xpos = 0;
static int16_t inventry_ypos = 0;

static uint8_t go_left;
static uint8_t go_right;
static uint8_t go_up;
static uint8_t go_down;
static uint8_t go_select;
static uint8_t go_deselect;
static uint8_t left_repeat;
static uint8_t left_debounce;
static uint8_t right_repeat;
static uint8_t right_debounce;
static uint8_t up_debounce;
static uint8_t down_debounce;
static uint8_t select_debounce;
static uint8_t deselect_debounce;
static uint8_t selection_test;
static uint8_t deselection_test;
static int8_t loading_or_saving;
static bool use_inv_item;

int32_t LoadGame() {
	if (S_LoadSave(IN_LOAD, 1, 1) < 0)
		return -1;
	else
		return 1;
}

int32_t SaveGame() {
	int32_t Save;

	Save = S_LoadSave(IN_SAVE, 1, 1);
	input = 0;
	dbinput = 0;

	if (Save < 0)
		return -1;
	else
		return 1;
}

void init_new_inventry() {
	compass_settle_thang = 4096;
	examine_mode = 0;
	stats_mode = 0;
	// The exe's inventory (0x43B361) draws its items at 80 degrees. The ClassicInventory ring runs instead of that whole
	// routine (CB_INVENTORY_MAIN, IRET_SKIP_ORIGINAL) and has its own angle. S_CallInventory2's end puts the game's back.
	if (!NGCinvActive() || T4P_GETENV("T4P_DEBUG_CINV_OFF")) {
		AlterFOV(DEGREES_TO_ROTATION(DEFAULT_FOV));
	}
	lara.Busy = 0;
	GLOBAL_inventoryitemchosen = -1;
	left_debounce = 0;
	right_debounce = 0;
	up_debounce = 0;
	down_debounce = 0;
	go_left = 0;
	go_right = 0;
	go_up = 0;
	go_down = 0;
	select_debounce = 0;
	deselect_debounce = 0;
	go_select = 0;
	go_deselect = 0;
	left_repeat = 0;
	right_repeat = 0;
	loading_or_saving = 0;
	use_inv_item = false;

	if (lara.num_shotgun_ammo1 == -1)
		AmountShotGunAmmo1 = -1;
	else
		AmountShotGunAmmo1 = NGFlepExePatches()->inv_shotgun_no_divider ? lara.num_shotgun_ammo1 : lara.num_shotgun_ammo1 / 6;   // FLEP "Shotgun 6x Divider OFF" (log 741)

	if (lara.num_shotgun_ammo2 == -1)
		AmountShotGunAmmo2 = -1;
	else
		AmountShotGunAmmo2 = NGFlepExePatches()->inv_shotgun_no_divider ? lara.num_shotgun_ammo2 : lara.num_shotgun_ammo2 / 6;

	AmountGrenadeAmmo1 = lara.num_grenade_ammo1;
	AmountGrenadeAmmo2 = lara.num_grenade_ammo2;
	AmountGrenadeAmmo3 = lara.num_grenade_ammo3;
	AmountCrossBowAmmo1 = lara.num_crossbow_ammo1;
	AmountCrossBowAmmo2 = lara.num_crossbow_ammo2;
	AmountCrossBowAmmo3 = lara.num_crossbow_ammo3;
	AmountUziAmmo = lara.num_uzi_ammo;
	AmountRevolverAmmo = lara.num_revolver_ammo;
	AmountPistolsAmmo = lara.num_pistols_ammo;
	construct_object_list();

	if (GLOBAL_enterinventory == NO_ITEM) {
		if (GLOBAL_lastinvitem != NO_ITEM) {
			if (have_i_got_item((int16_t)GLOBAL_lastinvitem))
				setup_objectlist_startposition((int16_t)GLOBAL_lastinvitem);
			else {
				if (GLOBAL_lastinvitem >= INV_WATERSKIN1_EMPTY_ITEM && GLOBAL_lastinvitem <= INV_WATERSKIN1_3_ITEM) {
					for (int32_t i = INV_WATERSKIN1_EMPTY_ITEM; i <= INV_WATERSKIN1_3_ITEM; i++) {
						if (have_i_got_item(i))
							setup_objectlist_startposition(i);
					}
				} else if (GLOBAL_lastinvitem >= INV_WATERSKIN2_EMPTY_ITEM && GLOBAL_lastinvitem <= INV_WATERSKIN2_5_ITEM) {
					for (int32_t i = INV_WATERSKIN2_EMPTY_ITEM; i <= INV_WATERSKIN2_5_ITEM; i++) {
						if (have_i_got_item(i))
							setup_objectlist_startposition(i);
					}
				}
			}

			GLOBAL_lastinvitem = -1;
		}
	} else {
		// 0xC4A029: asked for by the diary's key, the inventory opens in the diary.
		if (trep_extras.diary_key && GLOBAL_enterinventory == MEMCARD_LOAD_INV_ITEM && have_i_got_item(INV_MEMCARD_LOAD_ITEM)) {
			setup_objectlist_startposition(INV_MEMCARD_LOAD_ITEM);
			examine_mode = 1;
		} else if (have_i_got_object((int16_t)GLOBAL_enterinventory)) {
			setup_objectlist_startposition2((int16_t)GLOBAL_enterinventory);
			cinv_open_preselect = GLOBAL_enterinventory;
		}

		GLOBAL_enterinventory = -1;
	}

	ammo_selector_fade_val = 0;
	ammo_selector_fade_dir = 0;
	combine_ring_fade_val = 0;
	combine_ring_fade_dir = 0;
	combine_type_flag = 0;
	seperate_type_flag = 0;
	combine_obj1 = 0;
	combine_obj2 = 0;
	normal_ring_fade_val = 128;
	normal_ring_fade_dir = 0;
	handle_object_changeover(RING_INVENTORY);
}

// Escape is the inventory key AND tomb4's Deselect (default layout), and Deselect
// acts when the key is let go. A ring-inventory state that the press has just left
// must not hand the release to the state it went back to: the plugin has the one
// INVENTORY command, and `command_first_press` spends it until the key is up
// (logs 983, 1031). With Deselect not held this clears itself on the next frame.
static void NGCinvSpendDeselect() {
	go_deselect = 0;
	deselection_test = 1;
}

void debounce_joystick() {
	go_left = 0;
	go_right = 0;
	go_up = 0;
	go_down = 0;
	go_select = 0;
	go_deselect = 0;

	if (input & IN_LEFT) {
		if (left_repeat >= 8)
			go_left = 1;
		else
			left_repeat++;

		if (!left_debounce)
			go_left = 1;

		left_debounce = 1;
	} else {
		left_debounce = 0;
		left_repeat = 0;
	}

	if (input & IN_RIGHT) {
		if (right_repeat >= 8)
			go_right = 1;
		else
			right_repeat++;

		if (!right_debounce)
			go_right = 1;

		right_debounce = 1;
	} else {
		right_debounce = 0;
		right_repeat = 0;
	}

	if (input & IN_FORWARD) {
		if (!up_debounce)
			go_up = 1;

		up_debounce = 1;
	} else
		up_debounce = 0;

	if (input & IN_BACK) {
		if (!down_debounce)
			go_down = 1;

		down_debounce = 1;
	} else
		down_debounce = 0;

	if (input & IN_ACTION || input & IN_SELECT)
		select_debounce = 1;
	else {
		if (select_debounce == 1 && !selection_test)
			go_select = 1;

		select_debounce = 0;
		selection_test = 0;
	}

	if (input & IN_DESELECT)
		deselect_debounce = 1;
	else {
		if (deselect_debounce == 1 && !deselection_test)
			go_deselect = 1;

		deselect_debounce = 0;
		deselection_test = 0;
	}
}

void DrawInventoryItemMe(INVDRAWITEM* item, int32_t shade, int32_t overlay, int32_t shagflag) {
	ANIM_STRUCT* anim;
	OBJECT_INFO* object;
	PHD_VECTOR vec = {};
	int16_t** meshpp;
	int32_t* bone;
	int16_t* rotation1;
	int16_t* frmptr;
	uint32_t bit;
	int32_t poppush, alpha, compass;

	anim = &anims[objects[item->object_number].anim_index];
	frmptr = anim->frame_ptr;
	object = &objects[item->object_number];

	// T4P_DEBUG_INV_ITEM_DRAW - what each inventory item is actually drawn
	// with. Added for the "Balloons" item, which is visible against a black
	// background and nearly invisible against a light one.
	//
	// Report on the PEAK shade an object reaches, not on its first draw. `shade`
	// climbs from 0 while the ring fades an item in, and it is the peak that
	// decides how the item finally looks: phd_PutPolygonsPickup keeps a
	// polygon's additive flag only while GlobalAlpha is exactly 0xFF000000, and
	// forces drawtype 3 (plain alpha blend) otherwise. Logging the first frames
	// instead showed shade=0 on every item and hid that distinction entirely.
	if (T4P_GETENV("T4P_DEBUG_INV_ITEM_DRAW")) {
		static int32_t peak[512];
		static bool peak_init = false;
		const int32_t on = item->object_number;

		if (!peak_init) {
			for (int32_t i = 0; i < 512; i++) peak[i] = -1;
			peak_init = true;
		}

		if (on >= 0 && on < 512 && shade > peak[on]) {
			peak[on] = shade;

			// Name it, so the log identifies the item rather than a slot number.
			const char *inv_name = "?";
			int32_t inv_scale = -1;
			for (int32_t ii = 0; ii < NUM_INVOBJ; ii++) {
				if (inventry_objects_list[ii].object_number == on) {
					const char *n = InvObjectName(ii);
					if (n) inv_name = n;
					inv_scale = inventry_objects_list[ii].scale1;
					break;
				}
			}

			// The same arithmetic the draw below does, so the log says which
			// blend the item's polygons will actually get.
			const int32_t eff = shade > 127 ? 255 : shade << 1;

			fprintf(stderr, "INV_ITEM_DRAW: object=%d \"%s\" nmeshes=%d scale1=%d shade=%d->alpha=%d (%s)"
			        " overlay=%d shagflag=%d meshbits=%#x\n",
			        on, inv_name, (int32_t)object->nmeshes, inv_scale, shade, eff,
			        eff == 255 ? "per-polygon drawtype kept" : "forced to drawtype 3",
			        overlay, shagflag, item->mesh_bits);
			fflush(stderr);
		}
	}

	phd_PushMatrix();
	phd_RotYXZ(item->yrot, item->xrot, item->zrot);

	if (item->object_number >= EXAMINE1 && item->object_number <= EXAMINE3 && examine_mode) {
		if (item->object_number == EXAMINE1) {
			vec.x = 7168;
			vec.y = 4608;
			vec.z = 4096;
			ScaleCurrentMatrix(&vec);
		} else if (item->object_number == EXAMINE2) {
			vec.x = 5760;
			vec.y = 5120;
			vec.z = 4096;
			ScaleCurrentMatrix(&vec);
		}
	}

	bit = 1;
	meshpp = &meshes[object->mesh_index];
	bone = &bones[object->bone_index];

	if (!shagflag)
		phd_TranslateRel(frmptr[6], frmptr[7], frmptr[8]);

	rotation1 = frmptr + 9;
	gar_RotYXZsuperpack(&rotation1, 0);

	if (item->mesh_bits & 1) {
		if (overlay)
			phd_PutPolygonsPickup(*meshpp, (float)xoffset, (float)yoffset, pcbright);
		else {
			alpha = GlobalAlpha;

			if (shade > 127)
				shade = 255;
			else
				shade <<= 1;

			GlobalAlpha = shade << 24;
			phd_PutPolygonsPickup(*meshpp, (float)xoffset, (float)yoffset, pcbright);
			GlobalAlpha = alpha;
		}
	}

	meshpp += 2;

	for (int32_t i = 0; i < object->nmeshes - 1; i++, meshpp += 2, bone += 4) {
		poppush = *bone;

		if (poppush & 1)
			phd_PopMatrix();

		if (poppush & 2)
			phd_PushMatrix();

		phd_TranslateRel(bone[1], bone[2], bone[3]);
		gar_RotYXZsuperpack(&rotation1, 0);

		if (item->object_number == COMPASS_ITEM) {
			compass = (compass_settle_thang * phd_sin(BLOCK_SIZE * (GnFrameCounter & 0x3F))) >> W2V_SHIFT;
			compass += lara_item->pos.y_rot;
			// A hand patch (log 784, Quest of Gold and AoD Redux 0x43BAE0): `xor`
			// where the exe subtracts 0x8000 - the needle turns against Lara - and
			// a jump over the cheat block below.
			if (NGFlepExePatches()->compass_needle_xor_on)
				phd_RotY(int16_t(compass ^ NGFlepExePatches()->compass_needle_xor));
			else
				phd_RotY(int16_t(compass - 0x8000));

			// tomb4's own inventory cheats are always there, as in the original
			// (the port's ruling, log 895): only a TRNG script's SET_DISABLE_CHEATS
			// takes them away - TRNG patch 0x52 at 0x43BAA7 lets the exe's cheat
			// block run only while that bit is clear (DLL 0x100d57aa). The port's
			// Cheats switch no longer gates them; it keeps upstream's key cheats
			// and the level selection (laramisc.cpp, gameflow.cpp).
			if (lara_item->pos.y_rot > -0x30 && lara_item->pos.y_rot <= 0x30 && !(ng_script_is_trng && NGScriptCheatsDisabled()) &&
			        !NGFlepExePatches()->compass_cheat_off) {
				shade = 96;
				if (T4P_GETENV("T4P_DEBUG_INV_CHEATS")) {   // once per opening: the block is open (log 895)
					static int32_t traced_open = -1;
					if (traced_open != inventry_objects_list[INV_COMPASS_ITEM].object_number + (int32_t)GlobalCounter) {
						traced_open = inventry_objects_list[INV_COMPASS_ITEM].object_number + (int32_t)GlobalCounter;
						fprintf(stderr, "INV_CHEATS: tomb4's cheat block open (Lara yrot %d, gc %u)\n", (int32_t)lara_item->pos.y_rot, (uint32_t)GlobalCounter);
						fflush(stderr);
					}
				}

				if (rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem == INV_SMALLMEDI_ITEM) {
					if (keymap[SDL_SCANCODE_G] && keymap[SDL_SCANCODE_U] && keymap[SDL_SCANCODE_N] && keymap[SDL_SCANCODE_S]) {
						lara.num_large_medipack = -1;
						lara.num_small_medipack = -1;

						if (!(gfLevelFlags & GF_YOUNGLARA)) {
							lara.num_revolver_ammo = -1;
							lara.num_uzi_ammo = -1;
							lara.num_crossbow_ammo1 = -1;
							lara.num_crossbow_ammo2 = -1;
							lara.num_crossbow_ammo3 = -1;
							lara.num_grenade_ammo1 = -1;
							lara.num_grenade_ammo2 = -1;
							lara.num_grenade_ammo3 = -1;
							lara.num_flares = -1;
							lara.num_shotgun_ammo1 = -1;
							lara.num_shotgun_ammo2 = -1;

							lara.lasersight = 1;
							lara.pistols_type_carried |= W_PRESENT;
							lara.uzis_type_carried |= W_PRESENT;
							lara.shotgun_type_carried |= W_PRESENT;
							lara.crossbow_type_carried |= W_PRESENT;
							lara.grenade_type_carried |= W_PRESENT;
							lara.sixshooter_type_carried |= W_PRESENT;
						}
					}
				}

				if (rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem == INV_BIGMEDI_ITEM) {
					if (keymap[SDL_SCANCODE_B] && keymap[SDL_SCANCODE_I] && keymap[SDL_SCANCODE_T] && keymap[SDL_SCANCODE_S])
						dels_give_lara_items_cheat();
				}

				if (rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem == INV_MEMCARD_LOAD_ITEM) {
					if (keymap[SDL_SCANCODE_H] && keymap[SDL_SCANCODE_E] && keymap[SDL_SCANCODE_L] && keymap[SDL_SCANCODE_P]) {
						if (gfCurrentLevel == 2 || gfCurrentLevel == 6 || gfCurrentLevel == 13 || gfCurrentLevel == 21 || gfCurrentLevel == 27)
							skipped_level = 1;

						gfRequiredStartPos = 0;
						gfLevelComplete = gfCurrentLevel + 1;
					}
				}

				// HEAL is upstream's, not tomb4's: only with the port's own Cheats switch on (log 1041).
				if (tomb4.cheats && rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem == INV_MEMCARD_SAVE_ITEM) {
					if (keymap[SDL_SCANCODE_H] && keymap[SDL_SCANCODE_E] && keymap[SDL_SCANCODE_A] && keymap[SDL_SCANCODE_L])
						lara_item->hit_points = 1000;
				}
			}
		}

		bit <<= 1;

		if (bit & item->mesh_bits) {
			if (overlay)
				phd_PutPolygonsPickup(*meshpp, (float)xoffset, (float)yoffset, pcbright);
			else {
				alpha = GlobalAlpha;

				if (shade > 127)
					shade = 255;
				else
					shade <<= 1;

				// The exe shifts the (already doubled) shade of every LATER mesh
				// by 25, not 24 (0x43BD24), so its top bit falls out; FLEP's "Fix
				// multi-mesh inventory item drawing" makes it 24 (log 739).
				GlobalAlpha = (int32_t)((uint32_t)shade << NGFlepExePatches()->inventory_mesh_alpha_shift);
				phd_PutPolygonsPickup(*meshpp, (float)xoffset, (float)yoffset, pcbright);
				GlobalAlpha = alpha;
			}
		}
	}

	phd_PopMatrix();
}

// T4Plus: TRNG's own 2D-object primitive (Tomb_NextGeneration.dll 0x100c0871)
// draws an arbitrary SLOT through the pickup pipeline - it stuffs the slot
// into the exe's pickup-display record, overrides the screen position, calls
// the stock drawer and restores the record. This is the same thing without
// the INVOBJ table, for objects that are not inventory items (the TRNG
// keypad panel). The mesh tree is read live by DrawInventoryItemMe, so
// runtime bone edits - the keypad's button offsets - show up here too.
void DrawSlotObject2D(int32_t object_number, uint32_t mesh_bits, int32_t x, int32_t y,
                      int32_t distance, int16_t xrot, int16_t yrot, int16_t zrot) {
	INVDRAWITEM item = {};

	item.object_number = (int16_t)object_number;
	item.mesh_bits = mesh_bits;
	item.xrot = xrot;
	item.yrot = yrot;
	item.zrot = zrot;

	phd_LookAt(0, BLOCK_SIZE, 0, 0, 0, 0, 0);
	pcbright = 0x7F7F7F;
	SetD3DViewMatrix();
	phd_PushUnitMatrix();
	phd_TranslateRel(0, 0, distance);
	xoffset = x;
	yoffset = y;
	DrawInventoryItemMe(&item, 128, 1, 0);
	phd_PopMatrix();
	xoffset = phd_centerx;
	yoffset = phd_centery;
}

void DrawThreeDeeObject2D(int32_t x, int32_t y, int32_t num, int32_t shade, int32_t xrot, int32_t yrot, int32_t zrot, int32_t bright, int32_t overlay) {
	INVOBJ* objme;
	INVDRAWITEM item = {};

	objme = &inventry_objects_list[num];
	item.xrot = (int16_t)xrot + objme->xrot;
	item.yrot = (int16_t)yrot + objme->yrot;
	item.zrot = (int16_t)zrot + objme->zrot;
	item.object_number = objme->object_number;
	item.mesh_bits = objme->meshbits;
	phd_LookAt(0, BLOCK_SIZE, 0, 0, 0, 0, 0);

	if (!bright)
		pcbright = 0x7F7F7F;
	else if (bright == 1)
		pcbright = 0x2F2F2F;
	else
		pcbright = RGBONLY(bright, bright, bright);

	SetD3DViewMatrix();
	phd_PushUnitMatrix();

	// ClassicInventory plugin CUST_CINV_ITEM_DISPLAY: real author-tuned
	// per-item scale (percentage, 100 = default), read from the level's own
	// script instead of guessed. Skipped for the EXAMINE1/2/3 slots: the
	// stock close-up (do_examine_mode) sets their distance itself, and a
	// ClassicInventory game examines through NGCinvDrawExamine3D instead.
	int32_t distance = objme->scale1;
	if (num != INV_EXAMINE1_ITEM && num != INV_EXAMINE2_ITEM && num != INV_EXAMINE3_ITEM) {
		uint16_t cinv_scale_percent = NGGetClassicInventoryItemScale((int16_t)num);
		if (cinv_scale_percent != 0) {
			distance = objme->scale1 * 100 / cinv_scale_percent;
		}
	}

	phd_TranslateRel(0, 0, distance);

	xoffset = x;
	yoffset = objme->yoff + y;
	DrawInventoryItemMe(&item, shade, overlay, objme->flags & 8);
	phd_PopMatrix();
	xoffset = phd_centerx;
	yoffset = phd_centery;
}

// ---------------------------------------------------------------------------
// ClassicInventory pickup notifier (the plugin's render.cpp draw_pickups):
// replaces the stock corner pickup display whenever the plugin is active.
// One pickup is presented at a time; the model spins one full turn at
// 3 degrees per frame and is then done. It is drawn at the item's PICKUP
// display config — screen position in TRNG micro units (plugin default
// 850,850) and draw distance 0x300/scale (the Distance the plugin passes to
// TRNG's DrawObject2D service; scale 1.0 = 768 units from the camera, which
// is what makes the original's pickups so much bigger than the stock corner
// icon) — with an alpha ramp over the first/last 45 degrees of the spin when
// fade is on (plugin steps of 17/frame). The feed is the stock pickups[]
// queue, exactly like the plugin's PickupSystem polling tomb4's buffer at
// 0x7FD100 and then clearing it.
// ---------------------------------------------------------------------------
static int32_t cinv_pu_invobj = -1;    // inventory-object index being presented; -1 = none
static float   cinv_pu_rot = 0.0f;     // presentation spin, degrees 0..360
static bool cinv_pu_show_name = false;   // caption the notifier (flip 48 (E)=1 only)
static int32_t cinv_pu_frames = 0;     // frames it has been up (the entrance of a sprite)

// The pickup notifier's caption.
//
// TRNG's flipeffect 48 with (E)=1 ("show animation of item like it was picked
// up") prints the granted item's INVENTORY NAME under the spinning item; an
// ordinary floor pickup shows no name at all. That split was measured from the
// reference, not guessed: Kitten's postcard and its "Gates Key" are both flip-48
// grants and both captioned, while medipacks and ammo picked off the floor are
// not (log 473). Nothing in the TRNG 1.3.0.7 / ClassicInventory 1.2.0.0 we ship
// draws it, so this MATCHES THE REFERENCE rather than being verified faithful -
// and since log 1024 it is Kitten's alone (its manifest's caption_scripted_pickups):
// Goddess of Time's script prints the names itself, under this one.
//
// `px`/`py` are the notifier's own position in TRNG micro units (0-1000 across
// each screen dimension); the caption sits 80 of those below it, which is where
// the reference frame puts it and scales with any resolution.
// T4P_DEBUG_NO_PICKUP_NAME=1 turns it off for an A/B against the old behaviour.
#define NG_PICKUP_NAME_DROP_MICRO 80

void NGDrawPickupName(int32_t inv_index, bool show_name, int32_t px_micro, int32_t py_micro, int32_t alpha) {
	if (!show_name || inv_index < 0 || inv_index >= NUM_INVOBJ) {
		return;
	}
	if (T4P_GETENV("T4P_DEBUG_NO_PICKUP_NAME")) {
		return;
	}

	const char *name = InvObjectName(inv_index);
	if (!name || !name[0]) {
		return;
	}

	int32_t text_x = phd_winwidth * px_micro / 1000;
	int32_t text_y = phd_winheight * (py_micro + NG_PICKUP_NAME_DROP_MICRO) / 1000;

	// The reference draws this caption with the NG/TrueType renderer, not
	// tomb4's classic sprite font: a smooth WHITE serif, where the sprite font
	// would give this level's beveled gold. Same renderer the subtitles use
	// (docs/text-rendering.md), sized off screen height like they are, and
	// with the classic font as the fallback the TrueType path always carries.
	const int32_t pixel_size = ((phd_winymax + 1) * 4) / 100;   // 4% of screen height
	uint32_t rgb = 0x00ffffff;
	if (const char *dbg_rgb = T4P_GETENV("T4P_DEBUG_PICKUP_NAME_RGB")) {
		rgb = (uint32_t)strtoul(dbg_rgb, nullptr, 16);
	}
	// Ride the notifier's own fade, so the caption does not sit at full
	// brightness over an item that is still fading in.
	if (alpha < 255) {
		if (alpha < 0) alpha = 0;
		uint32_t r = (((rgb >> 16) & 0xff) * (uint32_t)alpha) / 255;
		uint32_t g = (((rgb >> 8) & 0xff) * (uint32_t)alpha) / 255;
		uint32_t b = ((rgb & 0xff) * (uint32_t)alpha) / 255;
		rgb = (r << 16) | (g << 8) | b;
	}
	if (!NGPrintTrueTypeString(text_x, text_y, rgb, pixel_size, name, FF_CENTER)) {
		PrintString((uint16_t)text_x, (uint16_t)text_y, 2, (char *)name, FF_CENTER);
	}

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_PICKUP_NAME: invobj=%d name=\"%s\" at (%d,%d) micro=(%d,%d)\n",
		        inv_index, name, text_x, text_y, px_micro, py_micro);
		fflush(stderr);
	}
}
static int32_t cinv_pu_alpha = 0;      // 0..255

void NGCinvPickupReset() {
	cinv_pu_invobj = -1;
	cinv_pu_rot = 0.0f;
	cinv_pu_alpha = 0;
}

// GameRenderSystem::cleanup: while the binoculars (or the lasersight's view) are up the
// plugin drops what it was showing and what waits - it does not go on afterwards.
void NGCinvPickupDropAll() {
	NGCinvPickupReset();
	for (int32_t i = 0; i < MAX_PICKUP_DISPLAYABLE_COUNT; i++) {
		pickups[i].life = -1;
	}
}

bool NGCinvPickupPending() {
	if (cinv_pu_invobj >= 0)
		return true;

	for (int32_t i = 0; i < MAX_PICKUP_DISPLAYABLE_COUNT; i++) {
		if (pickups[i].life > 0)
			return true;
	}

	return false;
}

static int16_t NGCinvDeg2Tr(float deg);

void NGCinvDrawPickups() {
	int32_t px, py, scale;
	bool fade;

	if (cinv_pu_invobj < 0) {
		// Claim the next queued stock pickup (and clear its queue entry, the
		// way the plugin clears tomb4's own buffer after converting it).
		for (int32_t i = 0; i < MAX_PICKUP_DISPLAYABLE_COUNT; i++) {
			if (pickups[i].life > 0) {
				cinv_pu_invobj = pickups[i].inv_index >= 0 ? pickups[i].inv_index : convert_obj_to_invobj(pickups[i].object_number);
				cinv_pu_show_name = pickups[i].show_name;
				pickups[i].life = -1;
				cinv_pu_rot = 0.0f;
				cinv_pu_frames = 0;
				if (!NGCinvItemExists(cinv_pu_invobj)) {
					cinv_pu_invobj = -1;   // `pickup_done` at once: nothing to show in this level
					continue;
				}
				NGCinvPickupDisplay((int16_t)cinv_pu_invobj, &px, &py, &scale, &fade);
				cinv_pu_alpha = fade ? 0 : 255;
				if (T4P_GETENV("T4P_DEBUG_CINV")) {
					fprintf(stderr, "CINV_PICKUP: object=%d invobj=%d pos=(%d,%d) scale=%d fade=%d dist=%d\n",
					        pickups[i].object_number, cinv_pu_invobj, px, py, scale, (int32_t)fade, 0x300 * 100 / scale);
					fflush(stderr);
				}
				break;
			}
		}

		if (cinv_pu_invobj < 0)
			return;
	}

	NGCinvPickupDisplay((int16_t)cinv_pu_invobj, &px, &py, &scale, &fade);

	// Plugin order: alpha ramp, then spin, then draw, then the done check.
	if (!fade)
		cinv_pu_alpha = 255;
	else if (cinv_pu_rot <= 45.0f && cinv_pu_alpha < 255)
		cinv_pu_alpha = cinv_pu_alpha + 17 > 255 ? 255 : cinv_pu_alpha + 17;
	else if (cinv_pu_rot >= 315.0f && cinv_pu_alpha > 0)
		cinv_pu_alpha = cinv_pu_alpha - 17 < 0 ? 0 : cinv_pu_alpha - 17;

	cinv_pu_rot += 3.0f;

	INVOBJ* objme = &inventry_objects_list[cinv_pu_invobj];

	// Base pose. The plugin does NOT reuse the level's inventory rotation for
	// the notifier: an item's PICKUP display inherits IDLE, whose orient is
	// (0,0,0), and only the stock items whose setup_ function calls
	// set_tr4_pickup_orientation() take the TR4 angles (setup.cpp). Reusing
	// objme->xrot unconditionally is what laid Kitten's postcard flat - its
	// `Puzzle=` xrot is -90 degrees, so the card span edge-on as a thin bar.
	// The level's own CUST_CINV_ITEM_DISPLAY Type==5 orient wins over both.
	bool pu_use_tr4_orient = false;
	int16_t pu_ox_deg = NG_CINV_IGNORE, pu_oy_deg = NG_CINV_IGNORE, pu_oz_deg = NG_CINV_IGNORE;
	NGCinvPickupOrientation((int16_t)cinv_pu_invobj, &pu_use_tr4_orient, &pu_ox_deg, &pu_oy_deg, &pu_oz_deg);

	int16_t pu_xrot = pu_use_tr4_orient ? objme->xrot : 0;
	int16_t pu_yrot = pu_use_tr4_orient ? objme->yrot : 0;
	int16_t pu_zrot = pu_use_tr4_orient ? objme->zrot : 0;
	if (pu_ox_deg != NG_CINV_IGNORE) pu_xrot = NGCinvDeg2Tr((float)pu_ox_deg);
	if (pu_oy_deg != NG_CINV_IGNORE) pu_yrot = NGCinvDeg2Tr((float)pu_oy_deg);
	if (pu_oz_deg != NG_CINV_IGNORE) pu_zrot = NGCinvDeg2Tr((float)pu_oz_deg);

	// What is shown (log 1260): the item's PICKUP model where the level gives it one
	// (Shadow of Darkness, Another Bloody Christmas and Kitten Adventure do), else its
	// IDLE model - a level's own too (Kitten's grenade gun) - or a sprite. TRNG's
	// DrawObject2D (ShowOggettoSlot, 1.3.0.7 0x100c0871) draws the slot in the place of
	// tomb4's FIRST inventory record, the uzis, and so with that record's y offset of
	// -4, its flags and its mesh mask, every mesh: "this does not work for the PICKUP
	// type", says the plugin's manual of MeshMask. For an item's own object that mask
	// is kept here all the same: without it a revolver or crossbow picked up shows the
	// lasersight it does not have (docs/deliberate-deviations.md).
	NGCinvModel model;
	NGCinvResolveModel(cinv_pu_invobj, NG_CINV_MODEL_PICKUP, &model);
	if (model.slot >= 0 && model.sprite >= 0 && model.size_x > 0 && model.size_y > 0) {
		// PARAM_SHOW_SPRITE with the display's position, the zoom of 15 frames when it
		// fades, until the turn is over.
		const uint16_t words[12] = { 0, (uint16_t)(fade ? FSS_EFFECT_ZOOM : 0xffff), (uint16_t)px, (uint16_t)py,
		                             (uint16_t)model.size_x, (uint16_t)model.size_y, (uint16_t)model.slot, (uint16_t)model.sprite,
		                             0xffff, 0xffff, 0xffff, (uint16_t)(fade ? 15 : 0xffff) };
		const bool drawn = NGDrawSpriteRecord(words, cinv_pu_frames + 1);
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_DRAW: invobj=%d sprite %d of slot %d, %d x %d at %d,%d, frame %d%s\n", cinv_pu_invobj, model.sprite, model.slot,
			        model.size_x, model.size_y, px, py, cinv_pu_frames, drawn ? "" : " - no such sprite");
			fflush(stderr);
		}
	} else if (model.slot >= 0) {
		INVDRAWITEM item = {};
		item.xrot = pu_xrot;
		// render.cpp draw_pickups: the 3-per-frame spin is added to the FIRST
		// DrawObject2D angle, which the SDK calls OrientX and which is tomb4's
		// yrot (StrDatoInventario puts it at +6, where INVOBJ has yrot) - the
		// same axis TR4's own S_DrawPickup spins about.
		item.yrot = (int16_t)((int32_t)(cinv_pu_rot * 65536.0f / 360.0f) & 0xffff) + pu_yrot;
		item.zrot = pu_zrot;
		item.object_number = (int16_t)model.slot;
		item.mesh_bits = model.slot == objme->object_number ? objme->meshbits : 0xffffffff;
		if (T4P_GETENV("T4P_DEBUG_CINV_PICKUP_ALL")) item.mesh_bits = 0xffffffff;   // as TRNG draws it

		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			OBJECT_INFO *oi = &objects[item.object_number];
			fprintf(stderr, "CINV_DRAW: invobj=%d invobj_rot=(%d,%d,%d) tr4_orient=%d cust_orient=(%d,%d,%d) drawn_rot=(%d,%d,%d) ",
			        cinv_pu_invobj, objme->xrot, objme->yrot, objme->zrot, (int32_t)pu_use_tr4_orient,
			        pu_ox_deg, pu_oy_deg, pu_oz_deg, item.xrot, item.yrot, item.zrot);
			fprintf(stderr, "obj=%d (its own %d) nmeshes=%d meshbits=%#x px=%d py=%d xoff_calc=%d yoff_calc=%d winw=%d winh=%d alpha=%d rot=%f\n",
			        item.object_number, (int32_t)objme->object_number, oi->nmeshes, (uint32_t)item.mesh_bits, px, py,
			        phd_winwidth * px / 1000, phd_winheight * py / 1000 - 4,
			        phd_winwidth, phd_winheight, cinv_pu_alpha, cinv_pu_rot);
			fflush(stderr);
		}

		phd_LookAt(0, BLOCK_SIZE, 0, 0, 0, 0, 0);
		pcbright = 0x7F7F7F;
		SetD3DViewMatrix();
		phd_PushUnitMatrix();
		phd_TranslateRel(0, 0, 0x300 * 100 / scale);

		xoffset = phd_winwidth * px / 1000;
		yoffset = phd_winheight * py / 1000 - 4;

		// With `overlay` every mesh takes the alpha the plugin has set (0x4AB7B8):
		// opaque polygons keep their own blending at 255.
		const int32_t saved_alpha = GlobalAlpha;
		GlobalAlpha = (int32_t)((uint32_t)cinv_pu_alpha << 24);
		DrawInventoryItemMe(&item, 128, 1, 0);
		GlobalAlpha = saved_alpha;

		phd_PopMatrix();
		xoffset = phd_centerx;
		yoffset = phd_centery;
	}
	cinv_pu_frames++;

	NGDrawPickupName(cinv_pu_invobj, cinv_pu_show_name, px, py, cinv_pu_alpha);

	if (cinv_pu_rot >= 360.0f) {
		cinv_pu_invobj = -1;
		cinv_pu_show_name = false;
	}
}

// ---------------------------------------------------------------------------
// ClassicInventory 3D ring renderer (Phase 3).
//
// The faithful port of Plugin_ClassicInventory's InventoryRenderSystem: items
// laid out on a horizontal wheel in world space, viewed through one shared
// camera, instead of TR4's flat horizontal strip. Config + defaults come from
// trng_classic_inventory (NGCinvCurrent / NGCinvDefaultRing). Mirrors the
// plugin's render.cpp transform order exactly. See docs/classicinventory-port-plan.md.
// ---------------------------------------------------------------------------

static int16_t NGCinvDeg2Tr(float deg) {
	// TR angle units: 65536 == 360 degrees.
	return (int16_t)((int32_t)(deg * 65536.0f / 360.0f) & 0xffff);
}

// UI state that persists between frames.
static int32_t cinv_active_ring = NG_CINV_RING_INVENTORY;
static int32_t cinv_ring_pos[NG_CINV_MAX_RING_ID + 1]; // selected item index per ring
static float   cinv_anim = 0.0f;                       // rotate animation offset (-1..1), eases to 0
static int32_t cinv_rc_phase = 0;                      // ring-change (Up/Down): 0 none, 1 collapsing old ring, 2 opening new ring
static int32_t cinv_rc_frame = 0;                      // countdown within the current ring-change phase (ring_change_frames..0)
static int32_t cinv_rc_dir = 0;                        // ring-change pitch direction: +1 up, -1 down
static int32_t cinv_rc_target = 0;                     // ring to switch to (swap happens at the phase 1->2 boundary)
static int32_t cinv_menu_mode = 0;                     // 0 = ring browsing, 1 = action menu open
static bool    cinv_resync_pending = false;            // re-sync sel from the engine's selection on the first browse frame after the action menu (combine/separate move it)

// Opening animation: the ring's radius grows from 0 (all items stacked at the
// centre) to full while the whole wheel spins in, matching ClassicInventory's
// open_ring() (radius closed->opened + a 180-degree ring_orient_opened.y spin,
// linear over inventory_open_frames). cinv_open_frame counts up from 0 on open.
static int32_t cinv_open_frame = 0;
static int32_t cinv_closing   = 0;                     // 1 while the close (reverse-collapse) plays
static int32_t cinv_close_frame = 0;
static int32_t cinv_want_close = 0;                    // use/equip: collapse once the active item is back on the ring

// IdleState is the only ring state that takes input (log 961): OpeningState,
// RingRotateState, RingChangeState, ClosingState and CheatState have the base
// no-op input in all five shipped builds. IdleState takes Up, Down and the
// inventory key on a FIRST PRESS (InputState::command_first_press), and
// InputState::update clears a key's "spent" mark only when it is let go - so a
// press made while the ring opens, turns or changes is not lost: it counts once
// the ring is idle if the key is still held. These hold such a press.
static bool    cinv_wait_up = false;
static bool    cinv_wait_down = false;
static bool    cinv_wait_close = false;

// ---------------------------------------------------------------------------
// The ACTIVE item (log 727) - the plugin's ItemActivateState / ItemActiveState /
// ItemCancelState (state.cpp), which this port did not have: Action on a ring
// item used to act at once, with a scale "bump" standing in for the display.
//
// In the plugin, Action on ANY item first ACTIVATES it: the item moves from its
// IDLE display to its ACTIVE display (position, orientation, tilt, scale) over
// item_activate_frames, its spin runs back to rest, and its ACTIVATE animation
// plays - beside the move, or after it when the record says WaitForMotions.
// Only then does a single action run or the action menu appear; an item with no
// action (the compass, ammo) simply stays out until it is cancelled. Cancelling
// plays the CANCEL animation and moves the item back; after USE/EQUIP the item
// goes back without the animation and without turning back, and then the ring
// collapses.
//
// Every value moves LINEARLY (motion.cpp: `value += rate` per frame, landing on
// the target). cinv_disp[] holds the moving item's display values; the ring draw
// uses them for that one item and the resolved IDLE display for all the others.
// ---------------------------------------------------------------------------
enum { CINV_ACT_NONE = 0, CINV_ACT_ACTIVATING, CINV_ACT_ACTIVE, CINV_ACT_CANCELLING, CINV_ACT_EXAMINE };
enum { CINV_AFTER_HOLD = 0, CINV_AFTER_MENU, CINV_AFTER_USE, CINV_AFTER_LOAD, CINV_AFTER_SAVE, CINV_AFTER_EXAMINE,
       CINV_AFTER_AMMO, CINV_AFTER_COMBINE, CINV_AFTER_SEPARATE,     // a single CHOOSE AMMO / COMBINE / SEPARATE action runs at once
       CINV_AFTER_PASSPORT,                                          // the item is a passport: PassportState
       CINV_AFTER_STATS,                                             // the single action is STATISTICS: StatisticsState
       CINV_AFTER_OPTIONS, CINV_AFTER_CONTROLS,                      // OPTIONS / CONTROLS: OptionsState (log 895)
       CINV_AFTER_CUSTOM,                                            // a CUSTOM action: closes like USE, its TriggerGroup runs after
       CINV_AFTER_MAP };                                             // the item is a map: MapState (log 895)
enum { CD_PX, CD_PY, CD_PZ, CD_OX, CD_OY, CD_OZ, CD_TILT, CD_SCALE, CD_SPIN, CD_ROTX, CD_COUNT };   // CD_SPIN/CD_ROTX = ItemDisplay::rot.y / rot.x
enum { CM_ORIENT = 1, CM_TILT = 2, CM_ROT_TO_REST = 4 };
static int32_t cinv_act_phase = CINV_ACT_NONE;
static int16_t cinv_loaded_of = -1;   // NGCinvLoadedAmmoInvItem's last answer for a weapon with groups
static int16_t cinv_act_invitem = -1;          // whose display is cinv_disp[] (kept after a cancel that leads into the close)
static int32_t cinv_act_after = CINV_AFTER_HOLD;   // what the activation was for
static bool    cinv_stats_on = false;              // StatisticsState: the ring is faded out, tomb4's statistics screen is up
static bool    cinv_opt_on = false;                // OptionsState: the ring is faded out, tomb4's options screen is up (log 895)
static bool    cinv_opt_started = false;           // draw_options has set the screen up
static bool    cinv_screen_from_menu = false;      // that screen was chosen from the item's action menu: it returns to it (log 983)
static int32_t cinv_screen_menu_line = 0;          // ... with this line highlighted - the one chosen
static int32_t cinv_single_entry = 0;              // the level action a single-action item runs (an NGCinvItemActionList entry)
static int32_t cinv_used_entry = 0;                // what the close runs for a CUSTOM / map use; 0 = the item's USE / EQUIP
static bool    cinv_instant_exit = false;          // an INSTANT action left from somewhere that has no use to wait for (log 939)
static int32_t cinv_option_entry[8];               // per action-menu line: the level action it stands for (an NGCinvItemActionList entry), 0 = tomb4's own
static bool    cinv_map_on = false;                // MapState (log 895)
static int32_t cinv_map_list[NG_CINV_MAX_ITEM_ACTIONS];   // the map item's actions: marker i is entry i
static int32_t cinv_map_list_count = 0;
static bool    cinv_act_motions_done = false;      // the plugin's `motions_done`
static int32_t cinv_act_display = NG_CINV_DISPLAY_IDLE;   // item_display->config: which display the item is on or moving to
// ExamineState (log 728): the item is at (or moving to / back from) its EXAMINE display.
static bool    cinv_examine_leaving = false;       // moving back to the ACTIVE display
static bool    cinv_examine_script_rot = false;    // orientation = the level's own Examine= rotation (see NGCinvDrawExamine3D)
static bool    cinv_examine_exit_request = false;  // the inventory key was pressed in the examine view
// IdleState: the selected item's SELECTED animation, looping (item.cpp start_item_animation(..., true)).
static int16_t cinv_sa_item = -1;
static int32_t cinv_sa_anim = 0, cinv_sa_count = 0, cinv_sa_frames = 0;
static float   cinv_sa_frame = 0.0f, cinv_sa_start = 0.0f, cinv_sa_rate = 0.0f;
static bool    cinv_cancel_anims = false, cinv_cancel_orient = false, cinv_cancel_anim_started = false;
static float   cinv_disp[CD_COUNT], cinv_disp_rate[CD_COUNT], cinv_disp_to[CD_COUNT];
static int32_t cinv_disp_left = 0;                 // frames left of the display motion
// The item animation being shown (render.cpp `item_anim`): while active, the item
// is drawn on frame cinv_ia_frame of the slot's animation cinv_ia_anim - and it
// STAYS active on its last frame after the motion ends, until it is reset.
static bool    cinv_ia_active = false;
static int32_t cinv_ia_anim = 0;
static float   cinv_ia_frame = 0.0f, cinv_ia_rate = 0.0f, cinv_ia_end = 0.0f;
static int32_t cinv_ia_left = 0;
// Each ring item's spin (item.cpp spin_item / restore_item_spin on motion.cpp's
// Motion; log 959). The main ring's SELECTED item runs a looping spin from
// cinv_spin_start while cinv_spin_on. IdleState::start starts it (spin_item) once
// the ring has opened, has settled after a turn, or has opened after a ring change;
// until then the item that gains the selection stands at rest. A turn
// (rotate_ring -> restore_item_spin(item, 0, 1.5), all five shipped builds) hands
// the item that LOSES the selection a restore: its spin runs back to rest the
// nearer way at 1.5 times its speed, and nothing waits for it, so it may still be
// running back after the ring has settled. spin_item on an item whose restore is
// still running resumes the spin forward from where it got to (Motion::resume).
// A ring of one item (RingRotateLock off, log 956) is the case where the item
// that loses the selection gains it again.
struct NGCinvSpinRestore {
	int32_t start;   // GnFrameCounter at the restore's start; -1 = none
	float   from;    // the spin's angle then
	int32_t dir;     // +1 on to 360, -1 back to 0
	int32_t steps;   // frames until the motion finishes and is removed
};
static int32_t cinv_spin_start = 0;                // GnFrameCounter when the selected item's spin last started from rest
static bool    cinv_spin_on = false;               // ... and it is running (IdleState::start has been)
static NGCinvSpinRestore cinv_spin_rs[NUM_INVOBJ]; // the main ring's restores, by inventory item
static void NGCinvClearSpinRestores(NGCinvSpinRestore *rs);
static int32_t cinv_loop_frame = 0;                // frames since the inventory opened (T4P_DEBUG_CINV_ACTIVATE)
// ---------------------------------------------------------------------------
// The CONTEXT RING (log 729) - the plugin's AmmoContextState / AmmoLoadState /
// ComboContextState / ComboTryState / SeparateState and the RingChangeState(FADE)
// around them (state.cpp). CHOOSE AMMO and COMBINE do not show a list: the ring
// the item came from fades out, a ring of the ammunition (or of the things that
// can be combined) fades in in its place, and the item that is out waits behind
// it on its CONTEXT display. Left/Right turn that ring, Action picks - the picked
// item moves to ITS context display, then the ammunition is loaded or the two are
// combined - and the inventory key goes back. Until this log the port showed the
// stock engine's lists there instead.
//
// A fade is the ring's alpha over round(ring_change_frames / 4) frames
// (inventory.cpp fade_out_ring / fade_in_ring); the item that is out is never
// faded (its alpha_enabled is off). Every step waits for ALL motions to end.
// ---------------------------------------------------------------------------
enum { CINV_CTX_NONE = 0,
       CINV_CTX_ENTER_OUT,   // the item's ring fades out, the item moves to its CONTEXT display
       CINV_CTX_ENTER_IN,    // the context ring fades in
       CINV_CTX_BROWSE,      // AmmoContextState / ComboContextState
       CINV_CTX_PICK,        // AmmoLoadState / ComboTryState: the picked item moves to its CONTEXT display
       CINV_CTX_LEAVE_OUT,   // the context ring fades out
       CINV_CTX_LEAVE_IN,    // the item's ring fades back in
       CINV_CTX_SEP_OUT,     // SeparateState: the ring fades out, then the item is taken apart
       CINV_CTX_SEP_IN };    // the ring of the first half fades in
enum { CINV_CTX_AMMO = 1, CINV_CTX_COMBO = 2 };
enum { CINV_LEAVE_CANCEL = 0, CINV_LEAVE_LOADED, CINV_LEAVE_FAIL };
static int32_t cinv_ctx_phase = CINV_CTX_NONE;
static int32_t cinv_ctx_kind = 0;
static int32_t cinv_ctx_leave = CINV_LEAVE_CANCEL;
static bool    cinv_ctx_single = false;            // the context action is the item's ONLY action: it goes back to the ring afterwards
static bool    cinv_ctx_show_ring = false;         // the ring being drawn is the context ring
static int16_t cinv_ctx_items[NUM_INVOBJ];
static int32_t cinv_ctx_spin[NUM_INVOBJ];          // GnFrameCounter when the item began to spin; -1 = not spinning
static NGCinvSpinRestore cinv_ctx_rs[NUM_INVOBJ];  // its restore after a turn of the context ring, by place
static int32_t cinv_ctx_count = 0, cinv_ctx_sel = 0;
static float   cinv_ctx_anim = 0.0f;               // rotate offset, like cinv_anim
static float   cinv_ring_alpha = 255.0f, cinv_ring_alpha_rate = 0.0f, cinv_ring_alpha_to = 255.0f;
static int32_t cinv_ring_alpha_left = 0;
// ---------------------------------------------------------------------------
// The PASSPORT (log 730) - the plugin's PassportState (state.cpp), for an item
// the level marks with Customize=CUST_CINV_PASSPORT. Its ACTIVATE animation opens
// it on page 1; each page stands for one of the item's actions, in order (Shadow
// of Darkness: Load, Save, Exit to title). Left / Right turn the page (the
// PASSPORT_PAGE2 / _PAGE3 animations, played backwards on the way back), Action
// runs the page's action, the inventory key closes it: from page 2 or 1 the page
// animations run backwards down to the closed cover, from page 3 the CANCEL
// animation closes it. Three pages, as in the plugin ("hardcoded for now").
// ---------------------------------------------------------------------------
static int32_t cinv_pp_page = 0;           // 1..3; 0 = closed
static int32_t cinv_pp_text_page = 0;      // the page whose texts are up (they change when the flip has ended)
static bool    cinv_pp_closing = false;
static bool    cinv_pp_close_inventory = false;   // after it has closed: leave the inventory (a save, exit to title)
static bool    cinv_pp_saving = false;     // the save panel was opened from the passport
static int32_t cinv_last_save_result = 0;  // SaveGame's last non-zero result (1 saved, -1 cancelled)
bool           ng_cinv_exit_to_title = false;     // read by ControlPhase after the inventory has closed
// The picked context item's display values on their way to its CONTEXT display.
static bool    cinv_pick_active = false;
static float   cinv_pick[CD_COUNT], cinv_pick_rate[CD_COUNT], cinv_pick_to[CD_COUNT];
static int32_t cinv_pick_left = 0;

// DebugState (Customize=CUST_CINV_DEBUG, CINV_TRUE; log 945). state.cpp's DebugState,
// opened by the Roll key from seven states - IdleState, ItemActiveState,
// AmmoContextState, ComboContextState, ExamineState, PassportState, MapState (the
// seven calls of the constructor 0x10056560 in the kit's build 1.2.0.1) - and left
// with Escape or Tab for the state it came from. While it is up no other state takes
// input; the ring is drawn as it stands and the only texts are the debug lines
// (clear_hud). Its keys are raw scan codes, the NUMPAD for the camera and the ring
// ("Only the Numpad keys are usable in debug mode", the plugin's own notes), letters
// for the item; what they change is held in memory only.
enum { CINV_DBG_BACK_IDLE = 1, CINV_DBG_BACK_ACTIVE, CINV_DBG_BACK_CONTEXT, CINV_DBG_BACK_EXAMINE,
       CINV_DBG_BACK_PASSPORT, CINV_DBG_BACK_MAP };
enum { CINV_DBG_CAM_PX, CINV_DBG_CAM_PY, CINV_DBG_CAM_PZ, CINV_DBG_CAM_TX, CINV_DBG_CAM_TY, CINV_DBG_CAM_FOV,
       CINV_DBG_CAM_COUNT };
static bool    cinv_dbg_on = false;
static int32_t cinv_dbg_back = 0;                     // the state it goes back to
static int16_t cinv_dbg_invitem = -1;                 // whose display it changes
static int32_t cinv_dbg_type = NG_CINV_DISPLAY_IDLE;  // which of the item's displays
// The camera's live values (CameraView) and the drawn ring's radius (RingDisplay),
// as changes against the configured open view: open_camera / close_camera and
// open_ring / close_ring start from the configured values, so the camera's go back
// when the inventory opens or closes and the radius whenever a ring opens.
// (The item base size and the item displays last as long as the level:
// NGCinvDebugBaseSizeEdit / NGCinvDebugDisplayEdit.)
static float   cinv_dbg_cam[CINV_DBG_CAM_COUNT];
static float   cinv_dbg_radius = 0.0f;
// restore_item_spin(item, 5): the selected item's idle spin runs back to rest the
// nearer way in five frames (Motion::restore, shortest route).
static float   cinv_dbg_spin_from = 0.0f, cinv_dbg_spin_to = 0.0f;
static int32_t cinv_dbg_spin_frame = 0;
// InputState::keys_repeating for the two keys DebugState reads as first presses.
static bool    cinv_dbg_rep_esc = false, cinv_dbg_rep_tab = false;
static bool NGCinvDebugRoll();
static void NGCinvDebugEnter(int16_t invitem, int32_t display_type, int32_t back);
// The ring's durations in frames: the plugin's defaults (setup.cpp: open/close 18,
// rotate 10, ring change 14, item activate 10, one item spin 120) unless the level
// sets its own with Customize=CUST_CINV_DURATION (Kitten: open 16, rotate 11,
// item activate 8). Read from the level's config since log 727; they were fixed
// numbers before.
static int32_t NGCinvDuration(int32_t type, int32_t fallback, int32_t least) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	const int32_t frames = cfg ? cfg->duration[type] : fallback;
	return frames >= least ? frames : least;
}
#define NG_CINV_OPEN_FRAMES        NGCinvDuration(NG_CINV_DURATION_INVENTORY_OPEN, 18, 1)
#define NG_CINV_ROTATE_FRAMES      NGCinvDuration(NG_CINV_DURATION_RING_ROTATE, 10, 1)
#define NG_CINV_RING_CHANGE_FRAMES NGCinvDuration(NG_CINV_DURATION_RING_CHANGE, 14, 1)   // EACH half: close_ring, then open_ring (log 960)
#define NG_CINV_OPEN_SPIN   180.0f                      // ring_orient_opened.y
// Sound ids match the ClassicInventory plugin's defaults (the SFX_ enum values ARE
// the TR4 sample ids; all present in ABC, lut 90/91/92). They are DISTINCT — the open
// and close sounds must NOT be the ring-rotate whoosh (108): 109 opens, 111 closes,
// 108 is only for left/right rotation. All are played at forced full volume via
// NGCinvPlaySound (ABC authors them quiet, so SoundEffect's attenuation buried them).
#define NG_CINV_SFX_OPEN  SFX_MENU_SELECT               // 109 — distinct open sound
#define NG_CINV_SFX_CLOSE SFX_MENU_CHOOSE               // 111 — distinct close sound
#define NG_CINV_SFX_EQUIP SFX_MENU_SELECT               // 109 confirm click when an item is equipped/used

// The active ring's owned items, sorted by sort index, rebuilt each frame.
struct CinvEntry { int16_t invitem; int32_t sort; int32_t rank; int32_t linidx; };
static CinvEntry cinv_entries[NUM_INVOBJ];

// ClassicInventory examine view (defined after NGCinvDrawRing3D below).
void NGCinvExamineReset();
void NGCinvDrawExamine3D();
static int32_t   cinv_count = 0;

// Draw an INV item's mesh tree at the current matrix in true 3D (phd_PutPolygons),
// the world-space counterpart of DrawInventoryItemMe's screen-offset pickup draw.
// ---------------------------------------------------------------------------
// CUST_CINV_LIGHTING: light the ring/examine items from a point IN THE LEVEL.
//
// The plugin does this by MOVING LARA to the configured room/position - offset
// around a circle of `light_radius` by the item's ring angle, so items on
// different sides of the ring catch different light - forcing her to a neutral
// animation, recalculating the engine's lighting, drawing, and restoring her
// (render.cpp set_lighting/restore_lighting). That is why ABC's compass lid is
// green and its rim pink in the original while ours were a flat gold: the
// inventory takes the colour of a chosen spot in the level.
//
// We sample the same point WITHOUT touching Lara: a private ITEM_INFO carries
// the light lists, so `phd_PutPolygons` -> `InitObjectLighting(current_item)`
// lights the mesh from there and Lara's own lighting state is never perturbed
// (the plugin has to restore hers; we have nothing to restore).
static ITEM_INFO ng_cinv_light_item;
static bool ng_cinv_light_active = false;
static ITEM_INFO *ng_cinv_light_source = nullptr;   // what the ring is lit by while active

static void NGCinvSetupItemLighting(const NGCinvConfig *cfg, float ring_angle_degrees) {
	ng_cinv_light_active = false;
	ng_cinv_light_source = nullptr;

	if (!cfg || T4P_GETENV("T4P_DEBUG_CINV_FLAT_LIGHT")) {
		return;   // (the hook: A/B against the old flat lighting)
	}
	// The level's CUST_CINV_LIGHTING over the plugin's default spot in the brightest
	// room (log 958). Where the plugin moves nothing (render.cpp set_lighting returns:
	// no default spot, or a negative room / x / z / radius - 1.2.0.0 0x10015030), the
	// items are drawn with LARA'S OWN lighting as she stands: the plugin lights them
	// through CalculateObjectLightingLara and only recalculates after a move. Kitten's
	// level 6 is such a level (its default spot lies at x -3584).
	int32_t lroom = 0, lx = 0, ly = 0, lz = 0, lrad = 0;
	if (!NGCinvLightingLocation(&lroom, &lx, &ly, &lz, &lrad)) {
		if (lara_item) {
			ng_cinv_light_source = lara_item;
			ng_cinv_light_active = true;
		}
		return;
	}

	ITEM_INFO *li = &ng_cinv_light_item;
	memset(li, 0, sizeof(*li));
	li->object_number = COMPASS_ITEM;   // any slot below GAME_PIECE1: the plain
	                                    // attenuation path, as Lara herself takes
	li->room_number = (int16_t)lroom;
	li->il.pCurrentLights = li->il.CurrentLights;
	li->il.pPrevLights = li->il.PrevLights;
	li->il.room_number = -1;   // != room_number, so the light list is built
	li->il.fcnt = -1;          // snap the ambient instead of fading it in

	const float rad = ring_angle_degrees * 0.017453292f;
	li->il.item_pos.x = lx + (int32_t)((float)lrad * cosf(rad));
	li->il.item_pos.z = lz + (int32_t)((float)lrad * sinf(rad));
	// HALF_BLOCK_SIZE above the configured point. The plugin does not sample there
	// directly: it puts Lara at the point and forces `AnimationNow = 103`, saying
	// only "prevents animation poses from influencing lighting". 103 is
	// LARA_ANIM_BREATH, and the engine's own CalculateObjectLightingLara has a
	// special case for exactly that animation which samples at
	// `pos.y - HALF_BLOCK_SIZE` instead of at her torso joint - a fixed offset with
	// no pose dependency. That offset IS the plugin's sample height, and it
	// matters: sampling at the raw point put the compass under a warm light and
	// turned its lid interior orange where the original's is green.
	li->il.item_pos.y = ly - HALF_BLOCK_SIZE;

	// The light lists fade in over 8 calls (FadeLightList); the plugin runs its
	// recalculation 32 times "to make sure lighting is correct" - do the same so
	// a freshly built list reaches full strength before the item is drawn.
	ITEM_INFO *saved_current = current_item;
	current_item = li;
	for (int32_t i = 0; i < 32; i++) {
		CalcAmbientLight(li);
		CreateLightList(li);
	}
	current_item = saved_current;

	ng_cinv_light_source = li;
	ng_cinv_light_active = true;

	if (T4P_GETENV("T4P_DEBUG_CINV_LIGHT")) {
		static int32_t lc = 0;
		if (lc++ < 12) {
			fprintf(stderr, "CINV_LIGHT: room=%d pos=(%d,%d,%d) radius=%d angle=%.0f ambient=%06X lights=%d\n",
			        lroom, li->il.item_pos.x, li->il.item_pos.y, li->il.item_pos.z,
			        lrad, (double)ring_angle_degrees, li->il.ambient, li->il.nCurrentLights);
			const PCLIGHT *dl = (const PCLIGHT *)li->il.pCurrentLights;
			for (int32_t k = 0; k < li->il.nCurrentLights; k++) {
				fprintf(stderr, "   light[%d] type=%d active=%d rgb=(%.2f,%.2f,%.2f) pos=(%d,%d,%d) outer=%d\n",
				        k, dl[k].Type, dl[k].Active, (double)dl[k].r, (double)dl[k].g, (double)dl[k].b,
				        (int32_t)dl[k].ix, (int32_t)dl[k].iy, (int32_t)dl[k].iz, (int32_t)dl[k].Outer);
			}
			fflush(stderr);
		}
	}
}

static void NGCinvTurnMesh(const NGCinvMeshTurn &turn) {
	if (turn.angle == 0) return;
	if (turn.axis == NG_CINV_AXIS_X) phd_RotX(turn.angle);
	else if (turn.axis == NG_CINV_AXIS_Y) phd_RotY(turn.angle);
	else if (turn.axis == NG_CINV_AXIS_Z) phd_RotZ(turn.angle);
}

// `anim_rel` and `frame` say which stored frame of which of the slot's animations
// poses the item: render.cpp draw_item uses frame 0 of animation 0 unless an item
// animation is active (CUST_CINV_ITEM_ANIMATION), then `round(frame)` of that one.
// A frame number past the animation's last frame is read where the plugin reads
// it: `FrameOffset + frame * FrameSize`, the stored frames simply going on (the
// level's frame data is one block, loaded as it is). Kitten's records do this -
// its compass starts on frame 24 and its small medipack ends on 25 - and those
// are real stored frames (the level holds one more than frame_end says; see
// T4P_DEBUG_CINV's "stored" figure). Only a frame that would leave the block is
// held on the last one.
static bool NGCinvCheatHintOn();   // log 895, with the cheats further down
static void NGCinvArmCheats();
static void NGCinvDrawItemMesh3D(int16_t invitem, int16_t object_number, uint32_t mesh_bits,
                                 int32_t anim_rel = 0, int32_t frame = 0,
                                 bool pos_ignore_anim = false, bool orient_ignore_anim = false) {
	if (object_number == COMPASS_ITEM) {
		if (const char *mb = T4P_GETENV("T4P_DEBUG_CINV_COMPASS_MESHBITS")) {
			mesh_bits = (uint32_t)strtoul(mb, nullptr, 0);
		}
	}
	OBJECT_INFO *object = &objects[object_number];
	if (anim_rel < 0) anim_rel = 0;
	ANIM_STRUCT *anim = &anims[object->anim_index + anim_rel];
	int16_t *frmptr = anim->frame_ptr;
	{
		const int32_t frame_words = anim->interpolation >> 8;
		int32_t rate = anim->interpolation & 0xFF;
		if (rate < 1) rate = 1;
		const int32_t last = (anim->frame_end - anim->frame_base) / rate;
		if (frame < 0) frame = 0;
		if (frame > last) {
			const int16_t *want = anim->frame_ptr + frame_words * frame;
			if (frame_words <= 0 || want + 9 + 2 * object->nmeshes + 2 > frames + num_frame_words) frame = last;
		}
		if (frame_words > 0) frmptr += frame_words * frame;
	}
	int16_t **meshpp = &meshes[object->mesh_index];
	int32_t *bone = &bones[object->bone_index];
	int16_t *rotation1;
	uint32_t bit = 1;

	// Screen bounds/clip for this item from its current world matrix. 0 = fully
	// off-screen (phd_PutPolygons would draw nothing). GlobalAmbient gives the
	// mesh flat lighting (phd_PutPolygons consumes and clears it, else it would
	// call InitObjectLighting(current_item), which is meaningless here).
	int32_t clip = S_GetObjectBounds(frmptr);
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t tc = 0;
		if (tc++ < 8) { fprintf(stderr, "CINV_MESH: obj=%d clip=%d nmeshes=%d\n", (int32_t)object_number, clip, (int32_t)object->nmeshes); fflush(stderr); }
	}
	if (!clip) {
		return;
	}
	const int32_t AMB = 0x9F9F9F;

	phd_PushMatrix();

	// Root mesh: frame translation + packed rotation (frame layout matches
	// DrawInventoryItemMe: [6..8] = translation, [9..] = packed YXZ rotations).
	// PosIgnoreAnim / OrientIgnoreAnim (render.cpp): the plugin then skips the call
	// altogether - for the rotation that means the frame pointer is NOT advanced
	// past the root's entry, and every mesh after it reads the entry before its
	// own. Kept as the plugin has it.
	if (!pos_ignore_anim) phd_TranslateRel(frmptr[6], frmptr[7], frmptr[8]);
	rotation1 = frmptr + 9;
	if (!orient_ignore_anim) gar_RotYXZsuperpack(&rotation1, 0);

	ITEM_INFO *saved_current_item = current_item;
	if (ng_cinv_light_active && ng_cinv_light_source) {
		current_item = ng_cinv_light_source;   // phd_PutPolygons -> InitObjectLighting
	}

	// A compass's pointers and a watch's hands turn about an axis of their own mesh
	// (render.cpp draw_item, log 1258); what hangs on the mesh in the model turns with
	// it. Nothing else does: the needle's turn once ran on every mesh but the first and
	// flung the lid of Kitten Adventure's compass out from under its body.
	// While a cheat could be entered, a pointer is drawn at min(128, alpha) (log 895).
	const bool cheat_hint = NGCinvCheatHintOn();
	const auto draw_mesh = [&](int32_t mesh_index, uint32_t mesh_bit) {
		const NGCinvMeshTurn turn = NGCinvMeshTurnOf(invitem, mesh_index);
		NGCinvTurnMesh(turn);
		if (!(mesh_bits & mesh_bit)) return;
		if (!ng_cinv_light_active) GlobalAmbient = AMB;
		const int32_t saved_alpha = GlobalAlpha;
		if (turn.is_pointer && cheat_hint && ((uint32_t)GlobalAlpha >> 24) > 0x80) {
			GlobalAlpha = (int32_t)(0x80u << 24);
		}
		// The plugin's DLL draws this: no FLEP vertex shader rule (0x816CE0).
		ng_flep_vs.plugin_draw = true;
		phd_PutPolygons(*meshpp, clip);
		ng_flep_vs.plugin_draw = false;
		GlobalAlpha = saved_alpha;
	};
	draw_mesh(0, bit);

	meshpp += 2;

	for (int32_t i = 0; i < object->nmeshes - 1; i++, meshpp += 2, bone += 4) {
		int32_t poppush = *bone;

		if (poppush & 1) phd_PopMatrix();
		if (poppush & 2) phd_PushMatrix();

		phd_TranslateRel(bone[1], bone[2], bone[3]);

		gar_RotYXZsuperpack(&rotation1, 0);

		bit <<= 1;
		draw_mesh(i + 1, bit);
	}

	current_item = saved_current_item;
	// Clear the level-sampled lighting state here so it cannot survive this draw.
	ng_cinv_light_active = false;
	phd_PopMatrix();
}

// Which ClassicInventory ring an owned item belongs to (the level's record, else
// the plugin's default). 0 = none: the plugin makes an item only when its
// object slot is in the level (setup_tr4_item), so an item Lara "holds" whose
// model the level lacks is on no ring - Shadow of Darkness leaves the Load and
// Save models out of its levels for exactly that, and offers a passport
// instead (log 758).
static int32_t NGCinvItemRing(const NGCinvConfig *cfg, int16_t invitem) {
	(void)cfg;
	int32_t ring;
	return NGCinvRingPlacement(invitem, &ring, nullptr, nullptr) ? ring : 0;
}

// Count the owned items assigned to a ring (for non-empty ring detection).
static int32_t NGCinvRingItemCount(const NGCinvConfig *cfg, int32_t ring_id) {
	RINGME *src = rings[RING_INVENTORY];
	int32_t n = 0;
	for (int32_t i = 0; i < src->numobjectsinlist; i++) {
		int16_t invitem = src->current_object_list[i].invitem;
		if (invitem < 0 || invitem >= NUM_INVOBJ) continue;
		if (NGCinvItemHidden(invitem)) continue;   // quantity 0 - not on any ring
		if (NGCinvItemRing(cfg, invitem) == ring_id) n++;
	}
	return n;
}

// The next non-empty ring from `from` in direction dir (+1 down / -1 up). The rings
// are a LINEAR stack ordered by id (Options < ... < Inventory < ... < Items), NOT a
// wheel: navigation CLAMPS at the ends (you can't jump from Options straight to
// Items), which keeps the illusion of rings stacked one above another. Returns `from`
// if there is no non-empty ring further in that direction.
static int32_t NGCinvAdjacentRing(const NGCinvConfig *cfg, int32_t from, int32_t dir) {
	for (int32_t cand = from + dir; cand >= 1 && cand <= NG_CINV_MAX_RING_ID; cand += dir) {
		if (NGCinvRingItemCount(cfg, cand) > 0) return cand;
	}
	return from;   // clamp at the top/bottom of the stack (no wrap)
}

// Build cinv_entries/cinv_count for the active ring, sorted by sort index. Each
// entry keeps its linear index in current_object_list so selection can bridge
// straight into the engine's use/equip path (curobjinlist).
static void NGCinvBuildActiveRing(const NGCinvConfig *cfg) {
	cinv_count = 0;
	RINGME *src = rings[RING_INVENTORY];
	for (int32_t i = 0; i < src->numobjectsinlist; i++) {
		int16_t invitem = src->current_object_list[i].invitem;
		if (invitem < 0 || invitem >= NUM_INVOBJ) continue;
		// The plugin builds each ring by walking its items and skipping any
		// with quantity 0 ("exclude items with zero quantity", its
		// inventory.cpp). Only the three plugin-private items can be hidden
		// this way; everything else is gated by the engine's own owned-items
		// list, which is what current_object_list already is.
		if (NGCinvItemHidden(invitem)) continue;
		// build_ring: a stable sort by sort index of the ring's items in the
		// order the plugin MADE them. Both come from the plugin's own setup
		// (NGCinvRingPlacement): an item without a record has its place among
		// the ring's items that exist in the level, in setup_items order -
		// compass, pistols, shotgun, uzi, revolver, crossbow, grenade gun,
		// lasersight, crowbar, binoculars, flares, LARGE then small medipack.
		// Until log 758 the fallback was the item's place in tomb4's list of
		// what Lara holds, which is another order (small medipack first) and
		// another number space, so a level's own indices sorted against the
		// wrong neighbours.
		int32_t ring = 0, sort = 0, rank = 0;
		if (!NGCinvRingPlacement(invitem, &ring, &sort, &rank) || ring != cinv_active_ring) continue;
		cinv_entries[cinv_count].invitem = invitem;
		cinv_entries[cinv_count].sort = sort;
		cinv_entries[cinv_count].rank = rank;
		cinv_entries[cinv_count].linidx = i;
		cinv_count++;
	}
	for (int32_t a = 1; a < cinv_count; a++) {
		CinvEntry key = cinv_entries[a];
		int32_t b = a - 1;
		while (b >= 0 && (cinv_entries[b].sort > key.sort ||
		                  (cinv_entries[b].sort == key.sort && cinv_entries[b].rank > key.rank))) {
			cinv_entries[b + 1] = cinv_entries[b];
			b--;
		}
		cinv_entries[b + 1] = key;
	}

	// T4P_DEBUG_CINV: the ring as built, whenever it differs from the last one
	// printed - item (INV_ index), its sort index and its place in the
	// plugin's creation order.
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static uint32_t last_sig = 0;
		uint32_t sig = 2166136261u ^ (uint32_t)cinv_active_ring;
		for (int32_t e = 0; e < cinv_count; e++) {
			sig = (sig ^ (uint32_t)cinv_entries[e].invitem) * 16777619u;
		}
		if (sig != last_sig) {
			last_sig = sig;
			fprintf(stderr, "CINV_ORDER: ring %d:", cinv_active_ring);
			for (int32_t e = 0; e < cinv_count; e++) {
				const char *name = InvObjectName(cinv_entries[e].invitem);
				fprintf(stderr, " [inv %d '%s' sort %d rank %d]", (int32_t)cinv_entries[e].invitem, name ? name : "?",
				        cinv_entries[e].sort, cinv_entries[e].rank);
			}
			fprintf(stderr, "\n");
			fflush(stderr);
		}
	}
}

// Reset the ring UI to a valid state when the inventory opens.
void NGCinvResetUI() {
	cinv_anim = 0.0f;
	cinv_menu_mode = 0;
	cinv_open_frame = 0;   // replay the ring-open (collapse-then-spread) animation
	cinv_closing = 0;
	cinv_close_frame = 0;
	cinv_want_close = 0;
	cinv_loaded_of = -1;
	// No item is active when the inventory opens (inventory.cpp rebuilds the
	// items and resets their animations).
	cinv_act_phase = CINV_ACT_NONE;
	cinv_act_invitem = -1;
	cinv_act_motions_done = false;
	cinv_disp_left = 0;
	cinv_ia_active = false;
	cinv_ia_left = 0;
	cinv_spin_start = GnFrameCounter;
	cinv_spin_on = false;                       // IdleState::start, once the ring has opened (log 959)
	NGCinvClearSpinRestores(cinv_spin_rs);
	cinv_loop_frame = 0;
	cinv_act_display = NG_CINV_DISPLAY_IDLE;
	cinv_examine_leaving = false;
	cinv_examine_script_rot = false;
	cinv_examine_exit_request = false;
	cinv_sa_item = -1;
	cinv_pp_page = 0;
	cinv_pp_text_page = 0;
	cinv_pp_closing = false;
	cinv_pp_close_inventory = false;
	cinv_pp_saving = false;
	ng_cinv_exit_to_title = false;
	cinv_ctx_phase = CINV_CTX_NONE;
	cinv_ctx_show_ring = false;
	cinv_ctx_single = false;
	cinv_ctx_count = 0;
	cinv_ctx_anim = 0.0f;
	cinv_ring_alpha = 255.0f;
	cinv_ring_alpha_left = 0;
	cinv_stats_on = false;
	cinv_opt_on = false;
	cinv_opt_started = false;
	cinv_screen_from_menu = false;
	cinv_single_entry = 0;
	cinv_used_entry = 0;
	cinv_instant_exit = false;
	cinv_map_on = false;
	cinv_pick_active = false;
	cinv_pick_left = 0;
	// OpeningState: the camera and the ring start from the configured open view.
	cinv_dbg_on = false;
	cinv_dbg_back = 0;
	memset(cinv_dbg_cam, 0, sizeof(cinv_dbg_cam));
	cinv_dbg_radius = 0.0f;
	NGCinvArmCheats();   // CheatSystem::init (log 895)
	NGCinvPointersOpen();   // CompassSystem::init, StopwatchSystem::init (log 1258)
	// A ring change (Up/Down) that was still running when the inventory closed
	// must not carry on at the next open: it would start that open half
	// collapsed and then jump to the other ring (log 720, review round 2
	// entry 4).
	cinv_rc_phase = 0;
	cinv_rc_frame = 0;
	cinv_rc_dir = 0;
	cinv_rc_target = 0;
	cinv_wait_up = cinv_wait_down = cinv_wait_close = false;
	// Controller::do_inventory marks Left, Right, Up and Down HELD when the
	// inventory opens as spent (1.1.1.0, 1.2.0.0, 1.2.0.1, 1.2.0.2; 1.1.0.0 lacks
	// it, and there a key still held from Lara's run changed the ring once it had
	// opened - corrected for every game, log 961). Up / Down are first presses in
	// IdleState; tomb4's debounce gives the same - no press until the key is let
	// go. Left / Right turn while held either way.
	if (NGCinvActive()) {
		up_debounce = (input & IN_FORWARD) ? 1 : 0;
		down_debounce = (input & IN_BACK) ? 1 : 0;
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_OPEN_KEYS: held as the inventory opens (spent until let go): up=%d down=%d\n", up_debounce, down_debounce);
			fflush(stderr);
		}
	}
	// The open swoosh is played from the draw's first frame (NGCinvDrawRing3D), not
	// here: sounds started before the inventory's own loop begins get stopped when
	// gameplay samples are flushed, so it must fire in-loop like the rotate sound.
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg) return;
	// OpeningState::start: "clear last used item" (condition 104, log 983).
	NGCinvSetUsedInvItem(-1);
	// Make sure the active ring actually has items; otherwise pick the first
	// non-empty ring by id (nav clamps now, so scan the whole stack here).
	if (NGCinvRingItemCount(cfg, cinv_active_ring) == 0) {
		for (int32_t r = 1; r <= NG_CINV_MAX_RING_ID; r++) {
			if (NGCinvRingItemCount(cfg, r) > 0) { cinv_active_ring = r; break; }
		}
	}

	// build_inventory (inventory.cpp): every ring is rebuilt when the inventory
	// opens, and only the item whose id was selected last (the plugin's LOCAL
	// `item_id_selected`) is looked for - the ring that holds it opens on it,
	// every other ring on its first item. So the ring follows the ITEM when a
	// pickup has shifted the places, and a ring left earlier starts over.
	{
		const int16_t want = NGCinvGetSelectedInvItem();
		for (int32_t r = 0; r <= NG_CINV_MAX_RING_ID; r++) cinv_ring_pos[r] = 0;
		NGCinvBuildActiveRing(cfg);
		for (int32_t e = 0; e < cinv_count; e++) {
			if (cinv_entries[e].invitem == want) { cinv_ring_pos[cinv_active_ring] = e; break; }
		}
	}

	// T4P_DEBUG_CINV_SELECT=<object number>: open the ring already selecting that
	// item, so any item's ring pose/spin can be inspected headlessly (the ring
	// otherwise opens on whatever was last selected and injected input cannot
	// navigate it reliably). Same path a receptacle's pre-selection takes.
	if (const char *presel = T4P_GETENV("T4P_DEBUG_CINV_SELECT")) {
		cinv_open_preselect = atoi(presel);
	}

	// A receptacle opened the inventory asking for a specific item
	// (GLOBAL_enterinventory; init_new_inventry has already positioned the
	// stock list on it via setup_objectlist_startposition2). Open the ring on
	// that item too: switch to the ring that owns it and select it - the real
	// engine's pre-selection, carried into the ClassicInventory presentation.
	if (cinv_open_preselect != NO_ITEM) {
		RINGME *src = rings[RING_INVENTORY];
		for (int32_t i = 0; i < src->numobjectsinlist; i++) {
			int16_t invitem = src->current_object_list[i].invitem;
			if (invitem < 0 || invitem >= NUM_INVOBJ) continue;
			if (inventry_objects_list[invitem].object_number != cinv_open_preselect) continue;
			if (NGCinvItemRing(cfg, invitem) < 1) continue;   // no such item in this level
			cinv_active_ring = NGCinvItemRing(cfg, invitem);
			NGCinvBuildActiveRing(cfg);
			for (int32_t e = 0; e < cinv_count; e++) {
				if (cinv_entries[e].linidx == i) {
					cinv_ring_pos[cinv_active_ring] = e;
					break;
				}
			}
			if (T4P_GETENV("T4P_DEBUG_CINV")) {
				fprintf(stderr, "CINV_PRESELECT: obj=%d invitem=%d ring=%d pos=%d\n",
				        cinv_open_preselect, invitem, cinv_active_ring, cinv_ring_pos[cinv_active_ring]);
				fflush(stderr);
			}
			break;
		}
		cinv_open_preselect = NO_ITEM;
	}
}

// Play a menu sfx at forced full volume. ABC authors its menu samples quiet
// (info->volume ~51/76 of 255, ~-10dB) so SoundEffect()'s attenuation leaves the
// swoosh/click nearly inaudible over the frozen scene (verified: they reach
// ma_sound_start at ~-10dB). Resolve the wave and play it directly, unattenuated.
void NGCinvPlaySound(int32_t sfx) {
	if (sfx < 0 || sfx >= sample_lut_size) return;   // a script's sound id is not a checked index
	if (!sample_lut) { SoundEffect(sfx, 0, SFX_ALWAYS); return; }
	int32_t lut = sample_lut[sfx];
	if (lut < 0) { SoundEffect(sfx, 0, SFX_ALWAYS); return; }
	int32_t sample = sample_infos[lut].number;
	if (sample < 0) { SoundEffect(sfx, 0, SFX_ALWAYS); return; }
	if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_PLAYSND: sfx=%d lut=%d sample=%d\n", sfx, lut, sample); fflush(stderr); }
	S_SoundPlaySample(sample, 0x7FFF, 0x10000, 0);   // max volume, unit pitch, centre pan
}

// Play an inventory event's sound: the level's CUST_CINV_SFX override for that plugin
// SfxType if it set one (ABC overrides open=190/close=191), else our default sfx.
void NGCinvPlayEventSound(int32_t sfx_type, int32_t default_sfx) {
	int16_t over = NGCinvSfx(sfx_type);
	if (over == NG_CINV_SFX_UNSET) NGCinvPlaySound(default_sfx);
	else if (over >= 0) NGCinvPlaySound(over);   // a negative id in the record = no sound (sound.cpp SoundSystem::update)
}

// The inventory's own sound for an event (setup.cpp, the InventorySfx defaults).
// ITEM_ACTIVE has none: only an item's own record plays for it.
static int32_t NGCinvDefaultEventSfx(int32_t sfx_type) {
	switch (sfx_type) {
	case NG_CINV_SFX_INVENTORY_OPEN:  return 109;
	case NG_CINV_SFX_INVENTORY_CLOSE: return 111;
	case NG_CINV_SFX_RING_ROTATE:     return 108;
	case NG_CINV_SFX_RING_CHANGE:     return 109;
	case NG_CINV_SFX_ITEM_ACTIVATE:   return 109;
	case NG_CINV_SFX_ITEM_CANCEL:     return 111;
	case NG_CINV_SFX_MENU_CHANGE:     return 111;
	case NG_CINV_SFX_LOAD_AMMO:       return 9;
	case NG_CINV_SFX_COMBINE:         return 114;
	case NG_CINV_SFX_SEPARATE:        return 124;
	case NG_CINV_SFX_FAIL:            return 2;
	default:                          return -1;
	}
}

// state.cpp add_sfx: an event's sound FOR AN ITEM. If the item has its own record
// for the event (Customize=CUST_CINV_ITEM_SFX) that plays - or nothing, when the
// record's sound is negative - and the inventory's sound does not; otherwise the
// inventory's (the level's CUST_CINV_SFX, else the plugin default). `invitem` -1
// = no item. `stop` stops the sound instead (the ITEM_ACTIVE sound, on cancel).
void NGCinvPlayEvent(int32_t sfx_type, int32_t invitem, bool stop = false) {
	int32_t snd;
	const int16_t own = invitem >= 0 ? NGCinvItemSfx(invitem, sfx_type) : NG_CINV_SFX_UNSET;
	if (own != NG_CINV_SFX_UNSET) {
		if (own < 0) return;
		snd = own;
	} else {
		// A CUST_CINV_SFX record REPLACES the inventory's sound for the event,
		// a negative id included - then the event is silent.
		const int16_t over = sfx_type != NG_CINV_SFX_ITEM_ACTIVE ? NGCinvSfx(sfx_type) : NG_CINV_SFX_UNSET;
		snd = over != NG_CINV_SFX_UNSET ? over : NGCinvDefaultEventSfx(sfx_type);
	}
	if (snd < 0) return;
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_SFX: loop=%d event=%d item=%d -> sound %d%s%s\n", cinv_loop_frame, sfx_type, invitem, snd,
		        own != NG_CINV_SFX_UNSET ? " (the item's own)" : "", stop ? " STOP" : "");
		fflush(stderr);
	}
	if (stop) {
		StopSoundEffect(snd);
	} else if (sfx_type == NG_CINV_SFX_ITEM_ACTIVE) {
		SoundEffect(snd, 0, SFX_ALWAYS);   // through the engine, so the cancel can stop it
	} else {
		NGCinvPlaySound(snd);
	}
}

// Close (reverse-collapse) animation control. S_CallInventory2 begins the close on
// exit/after-equip instead of closing outright, then leaves once it has finished.
static int32_t NGCinvOpenTotal() {
	if (const char *o = T4P_GETENV("T4P_DEBUG_CINV_OPEN")) return atoi(o);
	return NG_CINV_OPEN_FRAMES;
}
void NGCinvBeginClose() {
	if (cinv_closing) return;
	cinv_closing = 1;
	cinv_close_frame = 0;
	// ClosingState: close_ring / close_camera run from the configured open view,
	// not from what the debug view changed (log 945).
	memset(cinv_dbg_cam, 0, sizeof(cinv_dbg_cam));
	cinv_dbg_radius = 0.0f;
	NGCinvPlayEventSound(2, NG_CINV_SFX_CLOSE);   // swoosh as the ring collapses
	if(T4P_GETENV("T4P_DEBUG_CINV"))fprintf(stderr,"CINV_SND: close swoosh\n");
}
// 0 = not closing, 1 = collapse in progress, 2 = collapse finished (ok to exit).
int32_t NGCinvCloseState() {
	if (!cinv_closing) return 0;
	return (cinv_close_frame > NGCinvOpenTotal()) ? 2 : 1;
}
// ---- the active item's motions (see the block comment at cinv_act_phase) ----

static void NGCinvDisplayToArray(const NGCinvDisplay &d, float *v) {
	v[CD_PX] = d.pos_x; v[CD_PY] = d.pos_y; v[CD_PZ] = d.pos_z;
	v[CD_OX] = d.orient_x; v[CD_OY] = d.orient_y; v[CD_OZ] = d.orient_z;
	v[CD_TILT] = d.tilt;
	v[CD_SCALE] = d.scale;
}

static float NGCinvWrap360(float a) {
	a = fmodf(a, 360.0f);
	if (a < 0.0f) a += 360.0f;
	return a;
}

// One turn of an item's spin takes item_spin_frames (120 by default; item.cpp
// spin_item).
static int32_t NGCinvSpinFrames() {
	return NGCinvDuration(NG_CINV_DURATION_ITEM_SPIN, 120, 1);
}

// A looping spin started at `start`, in degrees 0..360.
static float NGCinvLoopSpinDegrees(int32_t start) {
	const int32_t turn = NGCinvSpinFrames();
	int32_t f = (GnFrameCounter - start) % turn;
	if (f < 0) f += turn;
	return (float)f * 360.0f / (float)turn;
}

// The angle of a restore that is still running; false when there is none or it
// has finished (the item is at rest, its motion removed).
static bool NGCinvSpinRestoreDegrees(const NGCinvSpinRestore *rs, float *deg) {
	if (rs->start < 0) return false;
	const int32_t n = GnFrameCounter - rs->start;
	if (n < 0 || n >= rs->steps) return false;
	const float a = rs->from + (float)(rs->dir * n) * 1.5f * 360.0f / (float)NGCinvSpinFrames();
	*deg = a < 0.0f ? 0.0f : (a > 360.0f ? 360.0f : a);
	return true;
}

static void NGCinvClearSpinRestores(NGCinvSpinRestore *rs) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) rs[i].start = -1;
}

// The main ring's item as it is drawn: the selected item's looping spin once it
// runs, else a restore that is still running, else at rest.
static float NGCinvItemSpinDegrees(int32_t invitem, bool selected) {
	if (selected && cinv_spin_on) return NGCinvLoopSpinDegrees(cinv_spin_start);
	float a;
	if (invitem >= 0 && invitem < NUM_INVOBJ && NGCinvSpinRestoreDegrees(&cinv_spin_rs[invitem], &a)) return a;
	return 0.0f;
}

// CUST_CINV_DISPLAY's RingRotateLock (default true; no installed game turns it
// off). T4P_DEBUG_CINV_ROTATE_LOCK=0 / 1 overrides it, to test a one-item turn.
static bool NGCinvRingRotateLock(const NGCinvConfig *cfg) {
	if (const char *v = T4P_GETENV("T4P_DEBUG_CINV_ROTATE_LOCK")) return atoi(v) != 0;
	return cfg->ring_rotate_lock;
}

// restore_item_spin(item, 0, 1.5) on a looping spin started at `loop_start` (a
// ring turn's, for the item that loses the selection): Motion::restore with the
// shortest route, then accelerate(1.5) - frame and frame count divided by 1.5 and
// truncated, as motion.cpp does.
static void NGCinvBeginSpinRestore(NGCinvSpinRestore *rs, int32_t loop_start) {
	const int32_t turn = NGCinvSpinFrames();
	int32_t k = (GnFrameCounter - loop_start) % turn;
	if (k < 0) k += turn;
	rs->start = GnFrameCounter;
	rs->from = (float)k * 360.0f / (float)turn;
	int32_t frame = k;
	rs->dir = 1;
	if ((float)k < (float)turn * 0.5f) { rs->dir = -1; frame = turn - k; }   // reverse()
	rs->steps = (int32_t)((float)turn / 1.5f) - (int32_t)((float)frame / 1.5f);
}

// spin_item: resumes a restore that is still running (Motion::resume: frame =
// round(value / 360 * frames)), or starts the spin from rest when the restore has
// finished and been removed, or there was none. Returns the loop's start.
static int32_t NGCinvSpinItem(NGCinvSpinRestore *rs) {
	float a;
	int32_t start = GnFrameCounter;
	if (NGCinvSpinRestoreDegrees(rs, &a))
		start = GnFrameCounter - (int32_t)floorf(a / 360.0f * (float)NGCinvSpinFrames() + 0.5f);
	rs->start = -1;
	return start;
}

// RingRotateState::start (rotate_ring): the main ring's selected item loses the
// selection - its spin, if it runs, starts back to rest - and the item that gains
// it waits for IdleState::start.
static void NGCinvTurnLosesSelection(int16_t invitem) {
	NGCinvDisplay d;
	NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_IDLE, &d);
	const bool spinning = cinv_spin_on && d.spin && invitem >= 0 && invitem < NUM_INVOBJ;
	if (spinning) NGCinvBeginSpinRestore(&cinv_spin_rs[invitem], cinv_spin_start);
	cinv_spin_on = false;
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		if (spinning) {
			const NGCinvSpinRestore &r = cinv_spin_rs[invitem];
			fprintf(stderr, "CINV_TURN: loop=%d item %d loses the selection; its spin at %.0f runs back to %d in %d frames\n",
			        cinv_loop_frame, (int32_t)invitem, (double)r.from, r.dir > 0 ? 360 : 0, r.steps);
		} else {
			fprintf(stderr, "CINV_TURN: loop=%d item %d loses the selection (not spinning)\n", cinv_loop_frame, (int32_t)invitem);
		}
		fflush(stderr);
	}
}

// IdleState::start: spin_item on the main ring's selected item.
static void NGCinvIdleStartSpin(int16_t invitem) {
	const bool resumes = invitem >= 0 && invitem < NUM_INVOBJ && cinv_spin_rs[invitem].start >= 0 &&
	                     GnFrameCounter - cinv_spin_rs[invitem].start < cinv_spin_rs[invitem].steps;
	cinv_spin_start = (invitem >= 0 && invitem < NUM_INVOBJ) ? NGCinvSpinItem(&cinv_spin_rs[invitem]) : GnFrameCounter;
	cinv_spin_on = true;
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_TURN: loop=%d the ring is idle; item %d's spin %s at %.0f\n", cinv_loop_frame, (int32_t)invitem,
		        resumes ? "resumes" : "starts from rest", (double)NGCinvLoopSpinDegrees(cinv_spin_start));
		fflush(stderr);
	}
}

// Start the display motion toward `to` (the eight display values) over `frames`.
// Position and scale always move. CM_ORIENT moves the orientation, each angle the
// SHORTER way round (motion.cpp add_motion_rot); CM_TILT the tilt; CM_ROT_TO_REST
// runs the item's own rotation (the idle spin, or what the player turned in the
// examine view) back to rest the nearer way.
static void NGCinvStartMotion(float *cur, float *rate, float *dst, int32_t *left,
                              const float *to, int32_t what, int32_t frames) {
	for (int32_t k = 0; k < CD_COUNT; k++) dst[k] = cur[k];
	dst[CD_PX] = to[CD_PX];
	dst[CD_PY] = to[CD_PY];
	dst[CD_PZ] = to[CD_PZ];
	dst[CD_SCALE] = to[CD_SCALE];
	if (what & CM_ORIENT) {
		for (int32_t k = CD_OX; k <= CD_OZ; k++) {
			if (cur[k] == to[k]) continue;
			cur[k] = NGCinvWrap360(cur[k]);
			const float diff = fmodf(NGCinvWrap360(to[k]) - cur[k] + 540.0f, 360.0f) - 180.0f;
			dst[k] = cur[k] + diff;
		}
	}
	if (what & CM_TILT) dst[CD_TILT] = to[CD_TILT];
	if (what & CM_ROT_TO_REST) {
		for (int32_t k = CD_SPIN; k <= CD_ROTX; k++) {
			cur[k] = NGCinvWrap360(cur[k]);
			dst[k] = (cur[k] < 180.0f) ? 0.0f : 360.0f;
		}
	}
	if (frames < 1) frames = 1;   // a zero-length Motion still lands on its first update
	for (int32_t k = 0; k < CD_COUNT; k++) rate[k] = (dst[k] - cur[k]) / (float)frames;
	*left = frames;
}

// The motion of the item that is out (cinv_disp[]).
static void NGCinvStartDisplayMotion(const float *to, int32_t what, int32_t frames) {
	NGCinvStartMotion(cinv_disp, cinv_disp_rate, cinv_disp_to, &cinv_disp_left, to, what, frames);
}

// The item moves to another of its displays (change_item_display + the motions).
static void NGCinvMoveToDisplay(int32_t display_type, int32_t what) {
	NGCinvDisplay d;
	NGCinvResolveDisplay(cinv_act_invitem, display_type, &d);
	float to[CD_COUNT];
	NGCinvDisplayToArray(d, to);
	cinv_act_display = display_type;
	NGCinvStartDisplayMotion(to, what, NGCinvDuration(NG_CINV_DURATION_ITEM_ACTIVATE, 10, 0));
}

static bool NGCinvHasItemAnimation(int16_t invitem, int32_t type) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	return cfg && invitem >= 0 && invitem < NG_CINV_MAX_ITEMS && cfg->items[invitem].anim[type].present;
}

// item.cpp start_item_animation: the frame runs frame_start -> frame_end, one
// stored frame per game frame (either direction), and is then held.
static void NGCinvStartItemAnimation(int16_t invitem, int32_t type) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg) return;
	const auto &a = cfg->items[invitem].anim[type];
	int32_t frames = abs((int32_t)a.frame_end - (int32_t)a.frame_start);
	cinv_ia_active = true;
	cinv_ia_anim = a.anim_index;
	cinv_ia_frame = (float)a.frame_start;
	cinv_ia_end = (float)a.frame_end;
	cinv_ia_rate = frames > 0 ? (cinv_ia_end - cinv_ia_frame) / (float)frames : 0.0f;
	cinv_ia_left = frames > 0 ? frames : 1;
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		// How many frames the level really stores for this animation (up to the
		// next animation's first frame) against what frame_end says.
		NGCinvModel trace_model;
		NGCinvResolveModel(invitem, invitem == cinv_act_invitem ? NG_CINV_MODEL_ACTIVE : NG_CINV_MODEL_IDLE, &trace_model);
		const int32_t trace_slot = trace_model.slot;
		const OBJECT_INFO *obj = &objects[trace_slot >= 0 ? trace_slot : 0];
		const int32_t ai = obj->anim_index + cinv_ia_anim;
		int32_t stored = -1;
		if (ai >= 0 && ai + 1 < num_anims && (anims[ai].interpolation >> 8) > 0) {
			stored = (int32_t)(anims[ai + 1].frame_ptr - anims[ai].frame_ptr) / (anims[ai].interpolation >> 8);
		}
		fprintf(stderr, "CINV_ACT: loop=%d item animation type %d of invitem %d: anim %d frames %d -> %d (animation %d: frames 0..%d, stored %d)\n",
		        cinv_loop_frame, type, (int32_t)invitem, cinv_ia_anim, (int32_t)a.frame_start, (int32_t)a.frame_end,
		        ai, ai >= 0 && ai < num_anims ? (int32_t)(anims[ai].frame_end - anims[ai].frame_base) : -1, stored);
		fflush(stderr);
	}
}

static int32_t NGCinvItemActivateFrames() {
	return NGCinvDuration(NG_CINV_DURATION_ITEM_ACTIVATE, 10, 0);
}

// ---- the context ring (see the block comment at cinv_ctx_phase) ----

static int32_t NGCinvItemCount(int32_t invitem);
static int32_t NGCinvLoadedAmmoInvItem(int32_t invitem);
static void NGCinvFormatQty(char *out, size_t out_size, int32_t cnt, bool force);

// inventory.cpp fade_in_ring / fade_out_ring, as RingChangeState(FADE) calls them:
// core::round(ring_change_frames * 0.25f) frames.
static void NGCinvFadeRing(float from, float to, int32_t base_frames = -1) {
	if (base_frames < 0) base_frames = NGCinvDuration(NG_CINV_DURATION_RING_CHANGE, 14, 0);
	const int32_t frames = (int32_t)((float)base_frames * 0.25f + 0.5f);
	cinv_ring_alpha = from;
	cinv_ring_alpha_to = to;
	cinv_ring_alpha_left = frames > 0 ? frames : 1;   // a zero-length Motion lands on its first update
	cinv_ring_alpha_rate = (to - from) / (float)cinv_ring_alpha_left;
}

// Every ammunition type a weapon takes, in tomb4's order (setup.cpp, the
// setup_tr4_ammo list - which gives the pistols, the uzis and the revolver their
// one type too). The index is what Current<Weapon>AmmoType counts. A weapon the level's
// CUST_CINV_AMMO rules has that list instead, up to NG_CINV_MAX_AMMO_PAIRS (log 1261).
static bool NGCinvAmmoIsLevels(int16_t invitem) {
	return NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF") && NGCinvAmmoRuled(invitem);
}

static int32_t NGCinvWeaponAmmoTypes(int16_t invitem, int16_t *types) {
	if (NGCinvAmmoIsLevels(invitem)) {
		NGCinvAmmoPair pairs[NG_CINV_MAX_AMMO_PAIRS];
		const int32_t n = NGCinvAmmoPairs(invitem, pairs);
		for (int32_t i = 0; i < n; i++) types[i] = pairs[i].ammo;
		return n;
	}
	switch (invitem) {
	case INV_PISTOLS_ITEM:
		types[0] = INV_PISTOLS_AMMO_ITEM;
		return 1;
	case INV_UZI_ITEM:
		types[0] = INV_UZI_AMMO_ITEM;
		return 1;
	case INV_REVOLVER_ITEM:
	case INV_REVOLVER_LASER_ITEM:
		types[0] = INV_REVOLVER_AMMO_ITEM;
		return 1;
	case INV_SHOTGUN_ITEM:
		types[0] = INV_SHOTGUN_AMMO1_ITEM;
		types[1] = INV_SHOTGUN_AMMO2_ITEM;
		return 2;
	case INV_CROSSBOW_ITEM:
	case INV_CROSSBOW_LASER_ITEM:
		types[0] = INV_CROSSBOW_AMMO1_ITEM;
		types[1] = INV_CROSSBOW_AMMO2_ITEM;
		types[2] = INV_CROSSBOW_AMMO3_ITEM;
		return 3;
	case INV_GRENADEGUN_ITEM:
		types[0] = INV_GRENADEGUN_AMMO1_ITEM;
		types[1] = INV_GRENADEGUN_AMMO2_ITEM;
		types[2] = INV_GRENADEGUN_AMMO3_ITEM;
		return 3;
	default:
		return 0;
	}
}

// inventory.cpp build_ammo_ring + build_ring: the weapon's ammunition types whose
// item exists in the level (setup_tr4_item makes none for an absent slot) and
// whose quantity is not 0 - unlimited counts. NOT tomb4's list, which shows every
// type, empty ones too.
static int32_t NGCinvBuildAmmoList(int16_t weapon, int16_t *out) {
	int16_t types[NG_CINV_MAX_AMMO_PAIRS];
	const int32_t n = NGCinvWeaponAmmoTypes(weapon, types);
	int32_t count = 0;
	for (int32_t i = 0; i < n; i++) {
		const int32_t slot = inventry_objects_list[types[i]].object_number;
		if (!NGCinvIsNewItem(types[i]) && (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded)) continue;
		if (NGCinvItemCount(types[i]) == 0) continue;
		out[count++] = types[i];
	}
	return count;
}

// setup.cpp action_enabled_ammo: CHOOSE AMMO is offered when that ring would not
// be empty. With the plugin this is true of the pistols as well (their ammunition
// is unlimited, which is not 0), so they show EQUIP and CHOOSE AMMO.
bool NGCinvChooseAmmoEnabled(int16_t invitem) {
	// The level can switch the action off for an item (CUST_CINV_ITEM_ACTION
	// with DISABLE) - and every installed game does, for its one-ammunition
	// weapons: ABC, Kitten, Shadow of Darkness and Cleopatra all disable CHOOSE
	// AMMO on the pistols, so those equip on one press there.
	// setup_ammo_and_combo_actions gives it to the items the setup made; one of the
	// plugin's own needs a record that adds it (log 1261) - and has then no test of its
	// own: a line with nothing behind it is left out here, one with a TriggerGroup is
	// not (log 1263).
	const bool made = NGCinvIsNewItem(invitem);
	if (made && !NGCinvItemHasAction(invitem, NG_CINV_ACTION_CHOOSE_AMMO)) return false;
	int16_t list[NG_CINV_MAX_AMMO_PAIRS];
	const bool own = NGCinvBuildAmmoList(invitem, list) > 0 || (made && NGCinvActionHasGroup(invitem, NG_CINV_ACTION_CHOOSE_AMMO));
	return NGCinvActionOffered(invitem, NG_CINV_ACTION_CHOOSE_AMMO, own);
}

// Is COMBINE a line of the item's menu? action_enabled_combine - but for an item the level
// made (the setup gives COMBINE to its own items alone): there a record must have added it,
// and here the line must do something, a ring or a TriggerGroup (logs 1262, 1263). With
// the conditions of the level's records.
static bool NGCinvCombineOffered(int16_t invitem) {
	bool own;
	if (NGCinvIsNewItem(invitem)) {
		int16_t list[NUM_INVOBJ];
		if (!NGCinvItemHasAction(invitem, NG_CINV_ACTION_COMBINE)) return false;
		own = NGCinvComboRing(invitem, list, NUM_INVOBJ) > 0 || NGCinvActionHasGroup(invitem, NG_CINV_ACTION_COMBINE);
	} else {
		own = NGCinvComboOffered(invitem);
	}
	return NGCinvActionOffered(invitem, NG_CINV_ACTION_COMBINE, own);
}

static bool NGCinvSeparateEnabled(int16_t invitem) {
	return NGCinvActionOffered(invitem, NG_CINV_ACTION_SEPARATE, NGCinvSeparateOffered(invitem));
}

// A context-ring item as it is drawn: its looping spin, or a restore after a turn
// that is still running (log 959), or at rest.
static float NGCinvContextSpinDegrees(int32_t index) {
	if (index < 0 || index >= cinv_ctx_count) return 0.0f;
	if (cinv_ctx_spin[index] >= 0) return NGCinvLoopSpinDegrees(cinv_ctx_spin[index]);
	float a;
	return NGCinvSpinRestoreDegrees(&cinv_ctx_rs[index], &a) ? a : 0.0f;
}

// ItemActiveState::do_action for CHOOSE AMMO / COMBINE: build the context ring,
// send the item to its CONTEXT display and change rings with a fade. False when
// that ring would be empty - nothing happens then.
static bool NGCinvBeginContext(int32_t kind) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg || cinv_act_invitem < 0) return false;

	// do_action: `active_action->action()` first - for these two actions that is
	// only what the level's CUST_CINV_ITEM_ACTION put on them.
	NGCinvRunActionGroups(cinv_act_invitem, kind == CINV_CTX_AMMO ? NG_CINV_ACTION_CHOOSE_AMMO : NG_CINV_ACTION_COMBINE);

	int16_t list[NUM_INVOBJ];
	const int32_t n = (kind == CINV_CTX_AMMO) ? NGCinvBuildAmmoList(cinv_act_invitem, list)
	                                          : NGCinvComboRing(cinv_act_invitem, list, NUM_INVOBJ);
	if (n <= 0) return false;

	// build_ring: sorted by sort index, stable - items with the same index
	// keep the order of the list (the weapon's ammunition types, the combine
	// partners). The index is the item's own, default or the level's
	// (NGCinvRingPlacement).
	int32_t key[NUM_INVOBJ];
	for (int32_t i = 0; i < n; i++) {
		int32_t sort = 0;
		key[i] = NGCinvRingPlacement(list[i], nullptr, &sort, nullptr) ? sort : 0;
	}
	for (int32_t a = 1; a < n; a++) {
		const int16_t it = list[a];
		const int32_t k = key[a];
		int32_t b = a - 1;
		while (b >= 0 && key[b] > k) { list[b + 1] = list[b]; key[b + 1] = key[b]; b--; }
		list[b + 1] = it;
		key[b + 1] = k;
	}

	cinv_ctx_count = n;
	cinv_ctx_sel = 0;
	const int32_t loaded = (kind == CINV_CTX_AMMO) ? NGCinvLoadedAmmoInvItem(cinv_act_invitem) : -1;
	for (int32_t i = 0; i < n; i++) {
		cinv_ctx_items[i] = list[i];
		cinv_ctx_spin[i] = -1;
		cinv_ctx_rs[i].start = -1;
		if (list[i] == loaded) cinv_ctx_sel = i;   // the ammo ring opens on the loaded type
	}
	cinv_ctx_kind = kind;
	cinv_ctx_phase = CINV_CTX_ENTER_OUT;
	cinv_ctx_leave = CINV_LEAVE_CANCEL;
	cinv_ctx_show_ring = false;
	cinv_ctx_anim = 0.0f;
	cinv_pick_active = false;
	cinv_pick_left = 0;
	menu_active = 0;
	cinv_menu_mode = 0;

	NGCinvMoveToDisplay(NG_CINV_DISPLAY_CONTEXT, CM_ORIENT | CM_TILT);
	NGCinvFadeRing(255.0f, 0.0f);
	NGCinvPlayEvent(NG_CINV_SFX_RING_CHANGE, -1);
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_CTX: loop=%d %s ring for invitem %d: %d item(s), selected %d [", cinv_loop_frame,
		        kind == CINV_CTX_AMMO ? "AMMO" : "COMBINE", (int32_t)cinv_act_invitem, n, cinv_ctx_sel);
		for (int32_t i = 0; i < n; i++) fprintf(stderr, " inv%d:obj%d", (int32_t)list[i], (int32_t)inventry_objects_list[list[i]].object_number);
		fprintf(stderr, " ]\n");
		fflush(stderr);
	}
	return true;
}

// SeparateState: the ring fades out, the item is taken apart, and the ring of its
// first half fades in.
static void NGCinvBeginSeparate() {
	NGCinvRunActionGroups(cinv_act_invitem, NG_CINV_ACTION_SEPARATE);
	menu_active = 0;
	cinv_menu_mode = 0;
	cinv_ctx_kind = 0;
	cinv_ctx_phase = CINV_CTX_SEP_OUT;
	cinv_ctx_show_ring = false;
	NGCinvFadeRing(255.0f, 0.0f);
	if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d SEPARATE invitem %d\n", cinv_loop_frame, (int32_t)cinv_act_invitem); fflush(stderr); }
}

// inventory.cpp build_inventory(ring_id, item_id), which a combine or a separate ends with:
// every ring anew, on its first item; shown is the item's ring with the item selected, or
// the INVENTORY ring when that one is empty or there is no item (log 1262).
static void NGCinvRebuildOn(int16_t invitem) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg) return;
	construct_object_list();
	for (int32_t r = 0; r <= NG_CINV_MAX_RING_ID; r++) cinv_ring_pos[r] = 0;
	int32_t ring = invitem >= 0 && invitem < NUM_INVOBJ ? NGCinvItemRing(cfg, invitem) : 0;
	if (ring < 1 || NGCinvRingItemCount(cfg, ring) == 0) ring = NG_CINV_RING_INVENTORY;
	if (NGCinvRingItemCount(cfg, ring) > 0) cinv_active_ring = ring;
	NGCinvBuildActiveRing(cfg);
	for (int32_t e = 0; e < cinv_count; e++) {
		if (cinv_entries[e].invitem == invitem) cinv_ring_pos[cinv_active_ring] = e;
	}
	if (cinv_count > 0) rings[RING_INVENTORY]->curobjinlist = cinv_entries[cinv_ring_pos[cinv_active_ring]].linidx;
}

// build_inventory + IdleState after a combine or a separate: nothing is out any
// more, every item is on its IDLE display, and the ring shows the result.
static void NGCinvContextToIdle(int16_t invitem) {
	cinv_ctx_phase = CINV_CTX_NONE;
	cinv_ctx_show_ring = false;
	cinv_dbg_radius = 0.0f;   // open_ring: the item's ring opens at its configured radius (log 945)
	cinv_pick_active = false;
	cinv_pick_left = 0;
	cinv_ring_alpha = 255.0f;
	cinv_ring_alpha_left = 0;
	cinv_act_phase = CINV_ACT_NONE;
	cinv_act_invitem = -1;
	cinv_act_display = NG_CINV_DISPLAY_IDLE;
	cinv_ia_active = false;
	cinv_ia_left = 0;
	cinv_disp_left = 0;
	menu_active = 0;
	cinv_menu_mode = 0;
	cinv_resync_pending = false;
	cinv_anim = 0.0f;
	cinv_spin_start = GnFrameCounter;
	cinv_spin_on = true;
	NGCinvClearSpinRestores(cinv_spin_rs);      // build_inventory: new items
	NGCinvRebuildOn(invitem);
}

// AmmoLoadState::update: unload what is loaded, load the picked type.
static void NGCinvLoadAmmo(int16_t weapon, int16_t ammo) {
	cinv_loaded_of = -1;
	if (NGCinvAmmoIsLevels(weapon)) {
		NGCinvPairLoad(weapon, ammo, true);
		return;
	}
	int16_t types[3];
	const int32_t n = NGCinvWeaponAmmoTypes(weapon, types);
	int32_t index = -1;
	for (int32_t i = 0; i < n; i++) {
		if (types[i] == ammo) index = i;
	}
	if (index < 0) return;
	switch (weapon) {
	case INV_SHOTGUN_ITEM:
		CurrentShotGunAmmoType = (int8_t)index;
		break;
	case INV_CROSSBOW_ITEM:
	case INV_CROSSBOW_LASER_ITEM:
		CurrentCrossBowAmmoType = (int8_t)index;
		break;
	case INV_GRENADEGUN_ITEM:
		CurrentGrenadeGunAmmoType = (int8_t)index;
		break;
	default:
		break;   // one type only: it is the loaded one already
	}
	// tomb4 writes the choice to Lara when the inventory closes; the ring shows
	// the loaded type's name and count in the action menu, so write it now.
	update_laras_weapons_status();
}

// ComboTryState::update: combine the item that is out with the picked one, if
// they fit. On success the rings are rebuilt on the result at once
// (RingChangeState INSTANT) and nothing is out any more.
static bool NGCinvTryCombine(int16_t active, int16_t picked) {
	int16_t result = -1;
	if (!NGCinvComboTry(active, picked, &result)) return false;
	NGCinvPlayEvent(NG_CINV_SFX_COMBINE, active);
	NGCinvContextToIdle(result);
	return true;
}

// The inventory key (or Deselect) in the context ring: the item starts back to
// its ACTIVE display and the rings change back, with the ring-change sound.
void NGCinvContextCancel() {
	if (cinv_ctx_phase != CINV_CTX_BROWSE || cinv_ctx_anim != 0.0f) return;
	NGCinvSpendDeselect();
	NGCinvMoveToDisplay(NG_CINV_DISPLAY_ACTIVE, CM_ORIENT | CM_TILT);
	NGCinvFadeRing(255.0f, 0.0f);
	NGCinvPlayEvent(NG_CINV_SFX_RING_CHANGE, -1);
	cinv_ctx_leave = CINV_LEAVE_CANCEL;
	cinv_ctx_phase = CINV_CTX_LEAVE_OUT;
	if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d cancelled\n", cinv_loop_frame); fflush(stderr); }
}

int32_t NGCinvContextPhase() {
	return cinv_ctx_phase;
}

// AmmoContextState::input / ComboContextState::input. Left/Right turn the ring
// (RingRotateState - no other input until it has settled), Action picks.
void NGCinvContextInput() {
	if (cinv_ctx_phase != CINV_CTX_BROWSE) return;

	const float rot_step = 1.0f / (float)NG_CINV_ROTATE_FRAMES;
	if (cinv_ctx_anim > 0.0f)      { cinv_ctx_anim -= rot_step; if (cinv_ctx_anim < 0.0f) cinv_ctx_anim = 0.0f; }
	else if (cinv_ctx_anim < 0.0f) { cinv_ctx_anim += rot_step; if (cinv_ctx_anim > 0.0f) cinv_ctx_anim = 0.0f; }
	if (cinv_ctx_anim != 0.0f) return;

	// AmmoContextState::update / ComboContextState::update: spin_item on the
	// selected item - started from rest, or resumed where a turn's restore has got
	// to (log 959).
	if (cinv_ctx_spin[cinv_ctx_sel] < 0) cinv_ctx_spin[cinv_ctx_sel] = NGCinvSpinItem(&cinv_ctx_rs[cinv_ctx_sel]);

	// RingRotateState::start: a context ring of one item turns too when RingRotateLock
	// is off (log 956).
	const NGCinvConfig *cfg = NGCinvCurrent();
	const bool can_turn = cinv_ctx_count > 1 || (cinv_ctx_count == 1 && cfg && !NGCinvRingRotateLock(cfg));
	if (can_turn && (go_right || go_left)) {
		// rotate_ring: the item that loses the selection runs its spin back to rest
		// the nearer way at 1.5 times its speed (log 959; it used to spin on).
		if (cinv_ctx_spin[cinv_ctx_sel] >= 0) {
			NGCinvBeginSpinRestore(&cinv_ctx_rs[cinv_ctx_sel], cinv_ctx_spin[cinv_ctx_sel]);
			cinv_ctx_spin[cinv_ctx_sel] = -1;
		}
		if (go_right) { cinv_ctx_sel = (cinv_ctx_sel + 1) % cinv_ctx_count; cinv_ctx_anim = 1.0f; }
		else          { cinv_ctx_sel = (cinv_ctx_sel - 1 + cinv_ctx_count) % cinv_ctx_count; cinv_ctx_anim = -1.0f; }
		NGCinvPlayEvent(NG_CINV_SFX_RING_ROTATE, -1);
		return;
	}

	if (go_select) {
		// AmmoLoadState::start / ComboTryState::start: the picked item moves to its
		// CONTEXT display and its spin runs back to rest.
		// (Roll is tested below, after Select and the inventory key, as in
		// AmmoContextState / ComboContextState::input.)
		go_select = 0;
		const int16_t inv = cinv_ctx_items[cinv_ctx_sel];
		NGCinvDisplay idle, ctx;
		NGCinvResolveDisplay(inv, NG_CINV_DISPLAY_IDLE, &idle);
		NGCinvResolveDisplay(inv, NG_CINV_DISPLAY_CONTEXT, &ctx);
		NGCinvDisplayToArray(idle, cinv_pick);
		cinv_pick[CD_SPIN] = idle.spin ? NGCinvContextSpinDegrees(cinv_ctx_sel) : 0.0f;
		cinv_pick[CD_ROTX] = 0.0f;
		float to[CD_COUNT];
		NGCinvDisplayToArray(ctx, to);
		NGCinvStartMotion(cinv_pick, cinv_pick_rate, cinv_pick_to, &cinv_pick_left, to,
		                  CM_ORIENT | CM_TILT | CM_ROT_TO_REST, NGCinvItemActivateFrames());
		cinv_pick_active = true;
		cinv_ctx_spin[cinv_ctx_sel] = -1;
		cinv_ctx_phase = CINV_CTX_PICK;
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d picked invitem %d\n", cinv_loop_frame, (int32_t)inv); fflush(stderr); }
	} else if (go_deselect) {
		go_deselect = 0;
		NGCinvContextCancel();
	} else if (NGCinvDebugRoll()) {
		// The debug view on the item that is out, on its CONTEXT display (log 945).
		NGCinvDebugEnter(cinv_act_invitem, NG_CINV_DISPLAY_CONTEXT, CINV_DBG_BACK_CONTEXT);
	}
}

static void NGCinvBeginCancel(bool play_sfx, bool play_anims, bool restore_orient);
void NGCinvBeginCancelFromInput();
void NGCinvPresentItem();

// Once a frame, before the motions step: the states that only wait for motions.
static void NGCinvTickContext(bool in_motion) {
	if (cinv_ctx_phase == CINV_CTX_NONE || in_motion) return;

	switch (cinv_ctx_phase) {
	case CINV_CTX_ENTER_OUT:
		// RingChangeState "halfway": the context ring takes the place of the item's.
		cinv_ctx_show_ring = true;
		cinv_dbg_radius = 0.0f;   // open_ring at the configured radius (log 945)
		NGCinvFadeRing(0.0f, 255.0f);
		cinv_ctx_phase = CINV_CTX_ENTER_IN;
		break;

	case CINV_CTX_ENTER_IN:
		cinv_ctx_phase = CINV_CTX_BROWSE;
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d context ring up\n", cinv_loop_frame); fflush(stderr); }
		break;

	case CINV_CTX_PICK: {
		const int16_t picked = cinv_ctx_items[cinv_ctx_sel];
		if (cinv_ctx_kind == CINV_CTX_AMMO) {
			NGCinvLoadAmmo(cinv_act_invitem, picked);
			NGCinvPlayEvent(NG_CINV_SFX_LOAD_AMMO, cinv_act_invitem);
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d loaded invitem %d into invitem %d\n", cinv_loop_frame, (int32_t)picked, (int32_t)cinv_act_invitem); fflush(stderr); }
			cinv_ctx_leave = CINV_LEAVE_LOADED;
		} else {
			const int16_t active = cinv_act_invitem;
			if (NGCinvTryCombine(active, picked)) {
				if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d combined invitem %d + %d -> ring %d\n", cinv_loop_frame, (int32_t)active, (int32_t)picked, cinv_active_ring); fflush(stderr); }
				break;
			}
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d invitem %d + %d do not combine\n", cinv_loop_frame, (int32_t)active, (int32_t)picked); fflush(stderr); }
			cinv_ctx_leave = CINV_LEAVE_FAIL;
		}
		NGCinvFadeRing(255.0f, 0.0f);   // back to the item's ring, without the ring-change sound
		cinv_ctx_phase = CINV_CTX_LEAVE_OUT;
		break;
	}

	case CINV_CTX_LEAVE_OUT:
		cinv_ctx_show_ring = false;
		cinv_dbg_radius = 0.0f;   // open_ring at the configured radius (log 945)
		cinv_pick_active = false;
		if (cinv_ctx_leave == CINV_LEAVE_FAIL) NGCinvPlayEvent(NG_CINV_SFX_FAIL, -1);
		NGCinvFadeRing(0.0f, 255.0f);
		cinv_ctx_phase = CINV_CTX_LEAVE_IN;
		break;

	case CINV_CTX_LEAVE_IN:
		// The ring is back: the item returns to its ACTIVE display (a cancel sent
		// it there already) and ItemActiveState(true) takes over - the action menu
		// again, or, for an item whose only action this was, back to the ring.
		cinv_ctx_phase = CINV_CTX_NONE;
		cinv_ring_alpha = 255.0f;
		if (cinv_ctx_leave != CINV_LEAVE_CANCEL) NGCinvMoveToDisplay(NG_CINV_DISPLAY_ACTIVE, CM_ORIENT | CM_TILT);
		if (cinv_ctx_single) {
			cinv_act_after = CINV_AFTER_HOLD;
			NGCinvBeginCancel(true, true, true);
		} else {
			cinv_act_after = CINV_AFTER_MENU;
			cinv_menu_mode = 1;
			menu_active = 1;
		}
		break;

	case CINV_CTX_SEP_OUT: {
		const int16_t active = cinv_act_invitem;
		int16_t result = active;
		NGCinvComboSeparate(active, &result);
		NGCinvPlayEvent(NG_CINV_SFX_SEPARATE, active);
		NGCinvContextToIdle(result);
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CTX: loop=%d separated invitem %d -> ring %d\n", cinv_loop_frame, (int32_t)active, cinv_active_ring); fflush(stderr); }
		NGCinvFadeRing(0.0f, 255.0f);
		cinv_ctx_phase = CINV_CTX_SEP_IN;
		break;
	}

	case CINV_CTX_SEP_IN:
		cinv_ctx_phase = CINV_CTX_NONE;
		cinv_ring_alpha = 255.0f;
		break;

	default:
		break;
	}
}


// ---- the passport (see the block comment at cinv_pp_page) ----

// Play one of the item's animations between its two frames, forwards or
// backwards (PassportState: `Motion(anim->frame, frame_start, frame_end, |n|)`).
static bool NGCinvPlayItemFrames(int16_t invitem, int32_t type, bool reverse) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg || !NGCinvHasItemAnimation(invitem, type)) return false;
	const auto &a = cfg->items[invitem].anim[type];
	const float from = (float)(reverse ? a.frame_end : a.frame_start);
	const float to = (float)(reverse ? a.frame_start : a.frame_end);
	const int32_t frames = abs((int32_t)a.frame_end - (int32_t)a.frame_start);
	cinv_ia_active = true;
	cinv_ia_anim = a.anim_index;
	cinv_ia_frame = from;
	cinv_ia_end = to;
	cinv_ia_rate = frames > 0 ? (to - from) / (float)frames : 0.0f;
	cinv_ia_left = frames > 0 ? frames : 1;
	return true;
}

static void NGCinvPassportSound() {
	const int32_t snd = NGCinvPassportSound(cinv_act_invitem);
	if (snd >= 0) NGCinvPlaySound(snd);
}

// PassportState::update while it closes: one step each time the motions end.
static void NGCinvTickPassport(bool in_motion) {
	if (cinv_act_phase != CINV_ACT_ACTIVE || cinv_act_after != CINV_AFTER_PASSPORT || in_motion) return;

	// The save panel has come back: a successful save closes the passport and
	// then the inventory (`closing = true`, post state ClosingState).
	if (cinv_pp_saving && !loading_or_saving) {
		cinv_pp_saving = false;
		if (cinv_last_save_result == 1) {
			cinv_pp_close_inventory = true;
			cinv_pp_closing = true;
		}
	}

	if (!cinv_pp_closing) {
		cinv_pp_text_page = cinv_pp_page;   // a page turn has ended: its texts come up
		return;
	}

	bool playing = false;
	switch (cinv_pp_page) {
	case 1:
		playing = NGCinvPlayItemFrames(cinv_act_invitem, NG_CINV_ANIM_ACTIVATE, true);
		cinv_pp_page = 0;
		break;
	case 2:
		playing = NGCinvPlayItemFrames(cinv_act_invitem, NG_CINV_ANIM_PASSPORT_PAGE2, true);
		cinv_pp_page = 1;
		break;
	case 3:
		playing = NGCinvPlayItemFrames(cinv_act_invitem, NG_CINV_ANIM_CANCEL, false);
		cinv_pp_page = 0;
		break;
	default:
		break;
	}
	if (playing) {
		if (cinv_pp_page != 0) NGCinvPassportSound();
		return;
	}

	// The passport is closed: ItemCancelState without the CANCEL animation - with
	// the cancel sound back to the ring, or silently and on out of the inventory.
	cinv_pp_closing = false;
	cinv_pp_page = 0;
	if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_PASSPORT: loop=%d closed%s\n", cinv_loop_frame, cinv_pp_close_inventory ? ", leaving the inventory" : ""); fflush(stderr); }
	cinv_act_after = CINV_AFTER_HOLD;
	if (cinv_pp_close_inventory) {
		cinv_want_close = 1;
		NGCinvBeginCancel(false, false, true);
	} else {
		NGCinvBeginCancel(true, false, true);
	}
}

// PassportState::input.
static void NGCinvPassportInput() {
	if (cinv_pp_closing || cinv_disp_left > 0 || cinv_ia_left > 0 || loading_or_saving) return;

	int32_t types[NG_CINV_ACTION_TYPE_COUNT];
	const int32_t count = NGCinvNewItemActions(cinv_act_invitem, types, NG_CINV_ACTION_TYPE_COUNT);

	if (go_right) {
		if (cinv_pp_page < 3) {
			if (NGCinvPlayItemFrames(cinv_act_invitem, cinv_pp_page == 1 ? NG_CINV_ANIM_PASSPORT_PAGE2 : NG_CINV_ANIM_PASSPORT_PAGE3, false))
				NGCinvPassportSound();
			cinv_pp_page++;
		}
	} else if (go_left) {
		if (cinv_pp_page > 1) {
			if (NGCinvPlayItemFrames(cinv_act_invitem, cinv_pp_page == 3 ? NG_CINV_ANIM_PASSPORT_PAGE3 : NG_CINV_ANIM_PASSPORT_PAGE2, true))
				NGCinvPassportSound();
			cinv_pp_page--;
		}
	} else if (go_select) {
		go_select = 0;
		if (cinv_pp_page > 0 && cinv_pp_page <= count) {
			const int32_t action = types[cinv_pp_page - 1];
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_PASSPORT: loop=%d page %d action %d\n", cinv_loop_frame, cinv_pp_page, action); fflush(stderr); }
			if (action == NG_CINV_ACTION_LOAD_GAME) {
				loading_or_saving = 1;   // the load panel; a load leaves the inventory by itself
			} else if (action == NG_CINV_ACTION_SAVE_GAME) {
				cinv_last_save_result = 0;
				cinv_pp_saving = true;
				loading_or_saving = 2;
			} else if (action == NG_CINV_ACTION_EXIT_TO_TITLE) {
				ng_cinv_exit_to_title = true;   // action::exit_to_title
				if (NGCinvListActionFlags(cinv_act_invitem, action) & NG_CINV_ACTION_FLAG_INSTANT) {
					cinv_instant_exit = true;   // `if (action->instant) return new ClosedState();` (log 939)
				} else {
					cinv_pp_close_inventory = true;
					cinv_pp_closing = true;
				}
			} else {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "ClassicInventory: passport page action type %d is not implemented", action);
			}
		}
	} else if (go_deselect) {
		go_deselect = 0;
		cinv_pp_closing = true;
	} else if (NGCinvDebugRoll()) {
		// PassportState::input: the debug view on its ACTIVE display (log 945).
		NGCinvDebugEnter(cinv_act_invitem, NG_CINV_DISPLAY_ACTIVE, CINV_DBG_BACK_PASSPORT);
	}
}

// The inventory key on an open passport.
void NGCinvPassportClose() {
	if (cinv_act_phase == CINV_ACT_ACTIVE && cinv_act_after == CINV_AFTER_PASSPORT && !cinv_pp_closing &&
	        cinv_disp_left == 0 && cinv_ia_left == 0) {
		cinv_pp_closing = true;
	}
}

bool NGCinvPassportOpen() {
	return cinv_act_after == CINV_AFTER_PASSPORT && (cinv_act_phase == CINV_ACT_ACTIVATING || cinv_act_phase == CINV_ACT_ACTIVE);
}

// The plugin's LOCAL `ring_id_selected` (with `item_id_selected`, which
// trng_classic_inventory.cpp keeps): reset when a level starts, saved in the
// private chunk 0x8469.
int32_t NGCinvSelectedRing() {
	return cinv_active_ring;
}

void NGCinvSetSelectedRing(int32_t ring) {
	cinv_active_ring = (ring >= 1 && ring <= NG_CINV_MAX_RING_ID) ? ring : NG_CINV_RING_INVENTORY;
}

void NGCinvNoteSaveResult(int32_t result) {
	cinv_last_save_result = result;
}

// ItemActivateState::start.
static void NGCinvBeginActivate(int16_t invitem, int32_t after) {
	NGCinvDisplay idle, act;
	NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_IDLE, &idle);
	NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_ACTIVE, &act);

	cinv_act_invitem = invitem;
	cinv_act_phase = CINV_ACT_ACTIVATING;
	cinv_act_after = after;
	cinv_screen_from_menu = false;
	cinv_act_motions_done = false;
	cinv_act_display = NG_CINV_DISPLAY_ACTIVE;
	cinv_ia_active = false;
	cinv_ia_left = 0;
	cinv_sa_item = -1;   // IdleState::end + reset_item_animations: the SELECTED loop is over

	// From the item as it is drawn this frame: its IDLE display and its spin.
	NGCinvDisplayToArray(idle, cinv_disp);
	cinv_disp[CD_SPIN] = idle.spin ? NGCinvItemSpinDegrees(invitem, true) : 0.0f;
	cinv_disp[CD_ROTX] = 0.0f;
	float to[CD_COUNT];
	NGCinvDisplayToArray(act, to);
	NGCinvStartDisplayMotion(to, CM_ORIENT | CM_TILT | CM_ROT_TO_REST, NGCinvItemActivateFrames());

	if (NGCinvHasItemAnimation(invitem, NG_CINV_ANIM_ACTIVATE) &&
	        !NGCinvCurrent()->items[invitem].anim[NG_CINV_ANIM_ACTIVATE].wait_for_motions) {
		NGCinvStartItemAnimation(invitem, NG_CINV_ANIM_ACTIVATE);
	}
	NGCinvPlayEvent(NG_CINV_SFX_ITEM_ACTIVATE, invitem);   // default 109, or the item's own (Kitten's weapons: 114)
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_ACT: loop=%d ACTIVATE invitem=%d after=%d idle pos=(%g,%g,%g) orient=(%g,%g,%g) tilt=%g scale=%g -> active pos=(%g,%g,%g) orient=(%g,%g,%g) tilt=%g scale=%g, %d frames\n",
		        cinv_loop_frame, (int32_t)invitem, after,
		        (double)idle.pos_x, (double)idle.pos_y, (double)idle.pos_z, (double)idle.orient_x, (double)idle.orient_y, (double)idle.orient_z, (double)idle.tilt, (double)idle.scale,
		        (double)act.pos_x, (double)act.pos_y, (double)act.pos_z, (double)act.orient_x, (double)act.orient_y, (double)act.orient_z, (double)act.tilt, (double)act.scale,
		        NGCinvItemActivateFrames());
		fflush(stderr);
	}
}

// ItemCancelState::start. `play_anims` / `restore_orient` are its play_animations
// and restore_orientation (and restore_model): true for a plain cancel back to the
// ring, false after USE/EQUIP, where the item goes back as it is and the ring then
// collapses (cinv_want_close).
static void NGCinvBeginCancel(bool play_sfx, bool play_anims, bool restore_orient) {
	if (cinv_act_invitem < 0 || cinv_act_phase == CINV_ACT_NONE || cinv_act_phase == CINV_ACT_CANCELLING ||
	        cinv_act_phase == CINV_ACT_EXAMINE) {
		return;
	}
	cinv_act_phase = CINV_ACT_CANCELLING;
	cinv_act_motions_done = false;
	cinv_cancel_anims = play_anims;
	cinv_cancel_orient = restore_orient;
	cinv_cancel_anim_started = false;
	if (play_anims && NGCinvHasItemAnimation(cinv_act_invitem, NG_CINV_ANIM_CANCEL) &&
	        NGCinvCurrent()->items[cinv_act_invitem].anim[NG_CINV_ANIM_CANCEL].wait_for_motions) {
		NGCinvStartItemAnimation(cinv_act_invitem, NG_CINV_ANIM_CANCEL);
		cinv_cancel_anim_started = true;
	}
	if (play_sfx) NGCinvPlayEvent(NG_CINV_SFX_ITEM_CANCEL, cinv_act_invitem);   // default 111
	NGCinvPlayEvent(NG_CINV_SFX_ITEM_ACTIVE, cinv_act_invitem, true);          // "stop active sfx"
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_ACT: loop=%d CANCEL invitem=%d anims=%d restore_orient=%d\n",
		        cinv_loop_frame, (int32_t)cinv_act_invitem, (int32_t)play_anims, (int32_t)restore_orient);
		fflush(stderr);
	}
}

bool NGCinvItemMoving();

// ---- The map item (log 895): CUST_CINV_MAP and MapState ---------------------
// An item with a map record goes on to MapState once it is out. Its actions, in
// the plugin's component order (NGCinvItemActionList), are its markers: marker i
// is action i, and only a marker whose action has something to run and is
// enabled can be shown - its mesh is drawn and every other marker mesh hidden,
// the action's name is the SPECIAL_ACTION text and the item turns to the
// marker's orientation. Left / Right go to the previous / next such marker,
// Action takes it (the inventory closes, the action runs after), the inventory
// key leaves the map if the record allows it. The marker last shown is kept in
// the plugin's global save block (private chunk 0x8470 here).
static int32_t NGCinvMapMarkerEntry(int32_t i) {
	return i < cinv_map_list_count ? cinv_map_list[i] : 0;
}

static bool NGCinvMapMarkerUsable(int16_t invitem, int32_t i) {
	const int32_t e = NGCinvMapMarkerEntry(i);
	return e != 0 && NGCinvListActionRuns(invitem, e) && NGCinvListActionEnabled(invitem, e);
}

// MapState::update_map_marker.
static void NGCinvMapUpdateMarker(int16_t invitem) {
	NGCinvMapState *ms = NGCinvMapStateOf(invitem);
	const NGCinvMap *m = NGCinvItemMap(invitem);
	if (!ms || !m || ms->marker >= m->marker_count) return;
	ms->marker_active = NGCinvMapMarkerUsable(invitem, ms->marker);
	if (!ms->marker_active) return;
	const NGCinvMapMarker &mk = m->marker[ms->marker];
	// The marker's orientation REPLACES the ACTIVE display's, and with it what the
	// debug view changed there (log 945).
	if (float *e = NGCinvDebugDisplayEdit(invitem, NG_CINV_DISPLAY_ACTIVE)) {
		e[NG_CINV_DBG_OX] = e[NG_CINV_DBG_OY] = e[NG_CINV_DBG_OZ] = 0.0f;
	}
	float to[CD_COUNT];
	for (int32_t k = 0; k < CD_COUNT; k++) to[k] = cinv_disp[k];
	to[CD_OX] = mk.orient[0];
	to[CD_OY] = mk.orient[1];
	to[CD_OZ] = mk.orient[2];
	NGCinvStartDisplayMotion(to, CM_ORIENT, NGCinvItemActivateFrames());
	ms->orient_set = true;
	for (int32_t k = 0; k < 3; k++) ms->orient[k] = mk.orient[k];
	NGCinvSetMapMarkerSaved(invitem, ms->marker);
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_MAP: loop=%d item %d marker %d (mesh %d, action entry %d) orient %d,%d,%d\n", cinv_loop_frame, (int32_t)invitem,
		        ms->marker, (int32_t)mk.mesh, NGCinvMapMarkerEntry(ms->marker), (int32_t)mk.orient[0], (int32_t)mk.orient[1], (int32_t)mk.orient[2]);
		fflush(stderr);
	}
}

// MapState::start.
static void NGCinvMapStart() {
	NGCinvMapState *ms = NGCinvMapStateOf(cinv_act_invitem);
	const NGCinvMap *m = NGCinvItemMap(cinv_act_invitem);
	if (!ms || !m) return;
	cinv_map_on = true;
	const int32_t saved = NGCinvMapMarkerSaved(cinv_act_invitem);
	if (saved >= 0 && saved < m->marker_count) ms->marker = saved;
	cinv_map_list_count = NGCinvItemActionList(cinv_act_invitem, cinv_map_list, NG_CINV_MAX_ITEM_ACTIONS);
	NGCinvMapUpdateMarker(cinv_act_invitem);
}

// MapState::input, once nothing moves. Left / Right / Action; the inventory key
// is taken at the top of the inventory loop.
static void NGCinvMapInput() {
	const int16_t invitem = cinv_act_invitem;
	NGCinvMapState *ms = NGCinvMapStateOf(invitem);
	const NGCinvMap *m = NGCinvItemMap(invitem);
	go_deselect = 0;
	if (!ms || !m || NGCinvItemMoving()) return;
	const int32_t count = m->marker_count;
	int32_t idx = ms->marker;
	if (go_left) {
		go_left = 0;
		if (count > 1) {
			do {
				idx = idx == 0 ? count - 1 : idx - 1;
				if (NGCinvMapMarkerUsable(invitem, idx)) break;
			} while (idx != ms->marker);
		}
	} else if (go_right) {
		go_right = 0;
		if (count > 1) {
			do {
				idx = idx + 1 >= count ? 0 : idx + 1;
				if (NGCinvMapMarkerUsable(invitem, idx)) break;
			} while (idx != ms->marker);
		}
	} else if (go_select) {
		go_select = 0;
		if (ms->marker_active && ms->marker < count) {
			// The marker's action is the one used: the item goes back without
			// a sound or animation, the inventory closes, then it runs.
			cinv_used_entry = NGCinvMapMarkerEntry(ms->marker);
			cinv_map_on = false;
			menu_active = 0;
			use_inv_item = true;
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_MAP: loop=%d item %d marker %d taken (entry %d)\n", cinv_loop_frame, (int32_t)invitem, ms->marker, cinv_used_entry); fflush(stderr); }
		}
		return;
	} else if (NGCinvDebugRoll()) {
		// MapState::input: the debug view on its ACTIVE display (log 945).
		NGCinvDebugEnter(invitem, NG_CINV_DISPLAY_ACTIVE, CINV_DBG_BACK_MAP);
		return;
	}
	if (idx != ms->marker) {
		ms->marker = idx;
		NGCinvMapUpdateMarker(invitem);
	}
}

// The meshes of a map item to draw (render.cpp: a marker mesh only while it is
// the active marker). All bits set for an item that is not a map.
static uint32_t NGCinvMapMeshMask(int16_t invitem) {
	const NGCinvMap *m = NGCinvItemMap(invitem);
	if (!m) return 0xffffffffu;
	const NGCinvMapState *ms = NGCinvMapStateOf(invitem);
	uint32_t mask = 0xffffffffu;
	for (int32_t i = 0; i < m->marker_count; i++) {
		if (m->marker[i].mesh < 0 || m->marker[i].mesh >= 32) continue;
		if (!ms || i != ms->marker || !ms->marker_active) mask &= ~(1u << m->marker[i].mesh);
	}
	return mask;
}

// ---- The actions a level's records ADD to an item (log 939) -------------------
// The plugin has no option table: an item HAS a list of actions (the one its setup
// gives it, CHOOSE AMMO / COMBINE / SEPARATE, then whatever CUST_CINV_ITEM_ACTION
// adds), every enabled one is a line of the action menu, and exactly one without
// CONFIRM runs at once (ItemActiveState::start). The port keeps tomb4's option
// table for the actions tomb4 knows; these are the ones it does not have for the
// item: a CUSTOM action, one of a type the plugin does not define, a USE / EQUIP
// the item has not by itself, Load / Save / Statistics / Options / Controls /
// Exit to title. `opts` = tomb4's option bits of the item (0 for the compass and
// a plugin-made item, which have none the plugin knows).
// Not offered: an EXAMINE action a record gives an item with no examine view
// (CUST_CINV_EXAMINE makes that, log 901).
static int32_t cinv_extra_actions(int16_t invitem, int32_t opts, int32_t *out) {
	int32_t list[NG_CINV_MAX_ITEM_ACTIONS];
	const int32_t nl = NGCinvItemActionList(invitem, list, NG_CINV_MAX_ITEM_ACTIONS);
	const int32_t def = NGCinvItemDefaultAction(invitem);
	int32_t n = 0;
	for (int32_t i = 0; i < nl; i++) {
		const int32_t e = list[i];
		if (e > 0) {
			if (e == def || e == NG_CINV_ACTION_CHOOSE_AMMO || e == NG_CINV_ACTION_COMBINE || e == NG_CINV_ACTION_SEPARATE) continue;
			if (e == NG_CINV_ACTION_EXAMINE) continue;
			if ((e == NG_CINV_ACTION_USE && (opts & OPT_USE)) || (e == NG_CINV_ACTION_EQUIP && (opts & OPT_EQUIP)) ||
			        (e == NG_CINV_ACTION_LOAD_GAME && (opts & OPT_LOAD)) || (e == NG_CINV_ACTION_SAVE_GAME && (opts & OPT_SAVE))) continue;
		}
		if (!NGCinvListActionEnabled(invitem, e)) continue;
		out[n++] = e;
	}
	return n;
}

// The action a use stands for: what the menu or a single action named, else the
// item's own USE / EQUIP.
static int32_t cinv_used_action(int32_t invitem) {
	if (cinv_used_entry != 0) return cinv_used_entry;
	return (invitem >= 0 && invitem < NUM_INVOBJ && (options_table[invitem] & OPT_EQUIP)) ? NG_CINV_ACTION_EQUIP : NG_CINV_ACTION_USE;
}

// ItemActiveState::do_action for one of those actions.
static void NGCinvActivationDone();
static void cinv_do_extra_action(int32_t entry) {
	const int32_t after = entry == NG_CINV_ACTION_STATISTICS ? CINV_AFTER_STATS : entry == NG_CINV_ACTION_OPTIONS ? CINV_AFTER_OPTIONS
	                    : entry == NG_CINV_ACTION_CONTROLS ? CINV_AFTER_CONTROLS : entry == NG_CINV_ACTION_LOAD_GAME ? CINV_AFTER_LOAD
	                    : entry == NG_CINV_ACTION_SAVE_GAME ? CINV_AFTER_SAVE : CINV_AFTER_CUSTOM;
	cinv_single_entry = entry;
	cinv_act_after = after;
	NGCinvActivationDone();
}

// StatisticsState::input / OptionsState::update end in ItemActiveState(true), whose
// start sends a single-action item back to the ring (enable_auto_cancel) and shows
// any other item's texts and action menu again - so a screen chosen from a menu of
// several, or from a CONFIRM item's one-line menu, returns to that menu with the
// item still out (all five builds have the one state; log 983 - the port sent the
// item back in every case). True when it did.
static bool NGCinvScreenBackToMenu() {
	if (!cinv_screen_from_menu) {
		return false;
	}
	cinv_screen_from_menu = false;
	cinv_act_after = CINV_AFTER_MENU;
	NGCinvActivationDone();
	// The highlight is the item's ItemAction::active, set when the item came out
	// and moved by Up / Down; ItemActiveState::start leaves it, so the menu comes
	// back on the action that was chosen.
	current_selected_option = cinv_screen_menu_line;
	// The press that left the screen is spent (command_first_press): its release
	// must not reach the menu as a Deselect, which would send the item back at once.
	NGCinvSpendDeselect();
	return true;
}

// ---- OPTIONS / CONTROLS (log 895): OptionsState and render.cpp draw_options --
// The ring fades out, tomb4's own options screen runs inside the inventory -
// CONTROLS starts on its controls page - and the inventory key ends it, unless a
// page below the first is up (for CONTROLS: unless a key is being bound). Then
// the ring fades back in and the item goes back (ItemActiveState(true)).
static void NGCinvOptionsFrame() {
	const bool controls = cinv_act_after == CINV_AFTER_CONTROLS;
	if (!cinv_opt_started) {
		cinv_opt_started = true;
		DoOptionsInventoryBegin(controls);
	} else if (DoOptionsInventoryDone(controls)) {
		cinv_opt_on = false;
		NGCinvFadeRing(0.0f, 255.0f, NGCinvItemActivateFrames());   // OptionsState::end
		if (NGCinvScreenBackToMenu()) {
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_OPTIONS: loop=%d left, back to the menu\n", cinv_loop_frame); fflush(stderr); }
			return;
		}
		NGCinvBeginCancel(true, true, true);
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_OPTIONS: loop=%d left\n", cinv_loop_frame); fflush(stderr); }
		return;
	}
	DoOptions();
}

// The activation has finished (ItemActiveState::start): run the single action, open
// the action menu, or - for an item with nothing to do - just leave it out.
static void NGCinvActivationDone() {
	cinv_ctx_single = false;
	switch (cinv_act_after) {
	case CINV_AFTER_LOAD:
		loading_or_saving = 1;
		break;
	case CINV_AFTER_SAVE:
		cinv_last_save_result = 0;
		loading_or_saving = 2;
		break;
	case CINV_AFTER_STATS:
		// StatisticsState::start: the ring fades out over a quarter of the
		// item-activate time, the texts go, the statistics screen comes up.
		// The item that is out stays (its alpha_enabled is off).
		cinv_stats_on = true;
		NGCinvFadeRing(255.0f, 0.0f, NGCinvItemActivateFrames());
		break;
	case CINV_AFTER_OPTIONS:
	case CINV_AFTER_CONTROLS:
		// OptionsState::start: the same fade, then tomb4's options screen.
		cinv_opt_on = true;
		cinv_opt_started = false;
		NGCinvFadeRing(255.0f, 0.0f, NGCinvItemActivateFrames());
		break;
	case CINV_AFTER_CUSTOM:
		// ItemActiveState::do_action: a CUSTOM action closes the inventory as
		// USE does; its TriggerGroup runs once it has closed. So does every
		// other action a record adds that has no state of its own (log 939),
		// and EXIT TO TITLE, which is done here and uses nothing.
		cinv_used_entry = cinv_single_entry;
		if (cinv_single_entry == NG_CINV_ACTION_EXIT_TO_TITLE) ng_cinv_exit_to_title = true;   // action::exit_to_title
		menu_active = 0;
		use_inv_item = true;
		break;
	case CINV_AFTER_MAP:
		NGCinvMapStart();
		break;
	case CINV_AFTER_USE:
		// The use/equip path in S_CallInventory2 sends the item back and
		// collapses the ring (NGCinvPresentItem).
		menu_active = 0;
		use_inv_item = true;
		break;
	case CINV_AFTER_MENU:
		// Build the ammo/selector state for the SELECTED weapon before entering
		// the action menu. The stock ring calls handle_object_changeover on every
		// rotation (draw_inventory ... curobjinlist++/--); our ring rotates via
		// NGCinvHandleInput, which doesn't, so without this the CHOOSE AMMO list
		// stays stale - it reflects whatever item curobjinlist pointed at when the
		// inventory first opened, which is why each weapon showed a DIFFERENT
		// weapon's ammo (crossbow->Uzi, shotgun->grenade).
		handle_object_changeover(RING_INVENTORY);
		cinv_menu_mode = 1;
		menu_active = 1;
		current_selected_option = 0;
		// The menu may combine/separate and move the engine's selection; re-sync
		// our ring position to it on the first browse frame after it closes.
		cinv_resync_pending = true;
		break;
	case CINV_AFTER_EXAMINE:
		// The only action is EXAMINE: ExamineState takes over from here
		// (NGCinvDrawExamine3D starts it).
		examine_mode = 1;
		stats_mode = 0;
		break;
	case CINV_AFTER_AMMO:
	case CINV_AFTER_COMBINE:
		// The only action is CHOOSE AMMO or COMBINE (a puzzle half): it runs at
		// once, without a one-line menu (ItemActiveState::start, "perform first
		// action if single-action item"). If its ring would be empty the item
		// goes back (do_action's default next state there is the cancel).
		handle_object_changeover(RING_INVENTORY);
		menu_active = 0;
		cinv_ctx_single = true;
		if (!NGCinvBeginContext(cinv_act_after == CINV_AFTER_AMMO ? CINV_CTX_AMMO : CINV_CTX_COMBO)) {
			cinv_act_after = CINV_AFTER_HOLD;
			NGCinvBeginCancel(true, true, true);
		}
		break;
	case CINV_AFTER_SEPARATE:
		cinv_ctx_single = true;
		NGCinvBeginSeparate();
		break;
	case CINV_AFTER_PASSPORT:
		// PassportState::start: "open on first page".
		cinv_pp_page = 1;
		cinv_pp_text_page = 1;
		cinv_pp_closing = false;
		cinv_pp_close_inventory = false;
		cinv_pp_saving = false;
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_PASSPORT: loop=%d open on page 1\n", cinv_loop_frame); fflush(stderr); }
		break;
	default:
		break;
	}
}

// Once per inventory frame while the ring is the active UI: the two state updates
// (ItemActivateState::update / ItemCancelState::update), then the motions.
void NGCinvTickActiveItem() {
	cinv_loop_frame++;
	const bool in_motion = cinv_disp_left > 0 || cinv_ia_left > 0 || cinv_ring_alpha_left > 0 || cinv_pick_left > 0;

	if (cinv_act_phase == CINV_ACT_ACTIVATING && !in_motion) {
		bool started_anim = false;
		if (!cinv_act_motions_done) {
			cinv_act_motions_done = true;
			// WaitForMotions: the animation starts now, after the move.
			if (NGCinvHasItemAnimation(cinv_act_invitem, NG_CINV_ANIM_ACTIVATE) && !cinv_ia_active) {
				NGCinvStartItemAnimation(cinv_act_invitem, NG_CINV_ANIM_ACTIVATE);
				started_anim = true;
			}
		}
		if (!started_anim) {
			cinv_act_phase = CINV_ACT_ACTIVE;
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_ACT: loop=%d ACTIVE\n", cinv_loop_frame); fflush(stderr); }
			NGCinvPlayEvent(NG_CINV_SFX_ITEM_ACTIVE, cinv_act_invitem);   // ItemActivateState::end
			NGCinvActivationDone();
		}
	} else if (cinv_act_phase == CINV_ACT_CANCELLING && !in_motion) {
		if (!cinv_act_motions_done) {
			cinv_act_motions_done = true;
			if (cinv_cancel_anims && NGCinvHasItemAnimation(cinv_act_invitem, NG_CINV_ANIM_CANCEL) && !cinv_cancel_anim_started) {
				NGCinvStartItemAnimation(cinv_act_invitem, NG_CINV_ANIM_CANCEL);
				cinv_cancel_anim_started = true;
			}
			// Back to the IDLE display.
			NGCinvMoveToDisplay(NG_CINV_DISPLAY_IDLE, cinv_cancel_orient ? (CM_ORIENT | CM_TILT) : 0);
		} else {
			// ItemCancelState::end.
			cinv_act_phase = CINV_ACT_NONE;
			if (cinv_cancel_orient) {
				// restore_model: the item is an ordinary ring item again, on
				// frame 0, and its spin starts from rest (IdleState::start).
				cinv_ia_active = false;
				cinv_act_invitem = -1;
				cinv_spin_start = GnFrameCounter;
				cinv_spin_on = true;
			}
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_ACT: loop=%d IDLE again\n", cinv_loop_frame); fflush(stderr); }
		}
	}

	// CHOOSE AMMO / COMBINE / SEPARATE: the context ring's waiting states.
	NGCinvTickContext(in_motion);
	NGCinvTickPassport(in_motion);

	// IdleState: the selected item's SELECTED animation loops while nothing else
	// is going on (motion.cpp: at the end of a pass the value snaps to the start).
	{
		int16_t sel_item = -1;
		// (IdleState::end restores the SELECTED animation when the debug view opens.)
		if (cinv_act_phase == CINV_ACT_NONE && cinv_ctx_phase == CINV_CTX_NONE && !cinv_closing && !cinv_want_close && cinv_rc_phase == 0 && cinv_count > 0 && !cinv_dbg_on) {
			int32_t sp = cinv_ring_pos[cinv_active_ring];
			if (sp < 0) sp = 0;
			if (sp >= cinv_count) sp = cinv_count - 1;
			const int16_t it = cinv_entries[sp].invitem;
			if (NGCinvHasItemAnimation(it, NG_CINV_ANIM_SELECTED)) sel_item = it;
		}
		if (sel_item != cinv_sa_item) {
			cinv_sa_item = sel_item;
			if (sel_item >= 0) {
				const auto &a = NGCinvCurrent()->items[sel_item].anim[NG_CINV_ANIM_SELECTED];
				cinv_sa_anim = a.anim_index;
				cinv_sa_start = (float)a.frame_start;
				cinv_sa_frames = abs((int32_t)a.frame_end - (int32_t)a.frame_start);
				cinv_sa_rate = cinv_sa_frames > 0 ? (float)(a.frame_end - a.frame_start) / (float)cinv_sa_frames : 0.0f;
				cinv_sa_frame = cinv_sa_start;
				cinv_sa_count = 0;
			}
		} else if (sel_item >= 0) {
			if (cinv_sa_count >= cinv_sa_frames) { cinv_sa_frame = cinv_sa_start; cinv_sa_count = 0; }
			cinv_sa_count++;
			cinv_sa_frame += cinv_sa_rate;
		}
	}

	// Use/equip: the ring collapses once the item is back on it.
	if (cinv_act_phase == CINV_ACT_NONE && cinv_want_close && !cinv_closing) {
		cinv_want_close = 0;
		NGCinvBeginClose();
	}

	if (cinv_disp_left > 0) {
		for (int32_t k = 0; k < CD_COUNT; k++) cinv_disp[k] += cinv_disp_rate[k];
		if (--cinv_disp_left == 0) {
			for (int32_t k = 0; k < CD_COUNT; k++) cinv_disp[k] = cinv_disp_to[k];
		}
	}
	if (cinv_ia_left > 0) {
		cinv_ia_frame += cinv_ia_rate;
		if (--cinv_ia_left == 0) cinv_ia_frame = cinv_ia_end;
	}
	if (cinv_ring_alpha_left > 0) {
		cinv_ring_alpha += cinv_ring_alpha_rate;
		if (--cinv_ring_alpha_left == 0) cinv_ring_alpha = cinv_ring_alpha_to;
	}
	if (cinv_pick_left > 0) {
		for (int32_t k = 0; k < CD_COUNT; k++) cinv_pick[k] += cinv_pick_rate[k];
		if (--cinv_pick_left == 0) {
			for (int32_t k = 0; k < CD_COUNT; k++) cinv_pick[k] = cinv_pick_to[k];
		}
	}
}

// Is the item that is out still moving? The action menu takes no input until it
// has arrived (ItemActiveState::input waits for all motions).
bool NGCinvItemMoving() {
	return cinv_disp_left > 0 || cinv_ia_left > 0;
}

// Input while an item is out and nothing else has the keys (no action menu, no
// panel): Deselect sends it back. An item that was activated FOR something - the
// load/save panel, a menu that has since closed, an examine that ended - goes back
// by itself (ItemActiveState's default next state).
void NGCinvActiveItemInput() {
	if (cinv_act_phase != CINV_ACT_ACTIVE) return;   // the plugin takes no input while anything moves
	if (cinv_act_after == CINV_AFTER_PASSPORT) {
		NGCinvPassportInput();
		return;
	}
	if (cinv_opt_on) {
		// The options screen reads the keys itself (DoOptions).
		go_select = go_deselect = 0;
		return;
	}
	if (cinv_act_after == CINV_AFTER_MAP) {
		if (cinv_map_on) NGCinvMapInput();
		return;
	}
	if (cinv_act_after == CINV_AFTER_HOLD || cinv_act_after == CINV_AFTER_STATS) {
		if (go_deselect) {
			go_deselect = 0;
			NGCinvBeginCancelFromInput();
		} else if (cinv_act_after == CINV_AFTER_HOLD && !NGCinvItemMoving() && NGCinvDebugRoll()) {
			// ItemActiveState::input of an item with no action (log 945).
			NGCinvDebugEnter(cinv_act_invitem, NG_CINV_DISPLAY_ACTIVE, CINV_DBG_BACK_ACTIVE);
		}
	} else if (cinv_act_after == CINV_AFTER_SAVE && !loading_or_saving && cinv_last_save_result == 1) {
		// ItemActiveState::do_action, SAVE_GAME: after a save that was made the
		// item goes back as it is (no sound, no animation) and the inventory
		// closes - `ItemCancelState(-> ClosingState, false, false, false, false)`.
		// A panel left without saving sends the item back and stays.
		cinv_last_save_result = 0;
		NGCinvPresentItem();
	} else if (cinv_act_after != CINV_AFTER_USE && !loading_or_saving && !use_inv_item) {
		NGCinvBeginCancel(cinv_act_after == CINV_AFTER_LOAD || cinv_act_after == CINV_AFTER_SAVE, true, true);
	}
}

int32_t NGCinvActiveItemPhase() {
	return cinv_act_phase;
}

int32_t NGCinvLoopFrame() {
	return cinv_loop_frame;
}

// A plain cancel back to the ring, asked for by the player.
void NGCinvBeginCancelFromInput() {
	if (cinv_stats_on) {
		// StatisticsState::input / ::end: the inventory key takes the screen
		// down and fades the ring back in; ItemActiveState(true) then sends a
		// single-action item straight back to the ring.
		cinv_stats_on = false;
		NGCinvFadeRing(0.0f, 255.0f, NGCinvItemActivateFrames());
		if (NGCinvScreenBackToMenu()) {
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_STATS: loop=%d left, back to the menu\n", cinv_loop_frame); fflush(stderr); }
			return;
		}
	}
	NGCinvBeginCancel(true, true, true);
}

// Use/equip chosen (from the ring or from the action menu): the item goes back to
// its place on the ring as it is - no CANCEL animation, orientation kept - and the
// ring then collapses (ItemActiveState::do_action's
// `ItemCancelState(-> ClosingState, false, false, false, false)`). This replaces
// the scale "bump" that stood in for the active display until log 727.
void NGCinvPresentItem() {
	cinv_want_close = 1;
	NGCinvBeginCancel(false, false, false);
}

// Ring navigation + selection. Runs once per frame before the draw. Left/Right
// rotate the ring, Up/Down switch to the next non-empty ring, Select drives the
// engine's own use/equip via the linear curobjinlist. Exit (IN_OPTION) is handled
// by the S_CallInventory2 loop as usual.

// Would the CHOOSE AMMO selector actually have anything to show for this weapon?
// The selector only draws ammo types whose OBJECT is loaded in the level
// (NGTrimAmmoTypesToLoaded truncates at the first missing one), so a weapon carried
// into a level that never loaded its ammo models (e.g. via the give-all-gear cheat,
// or an unusual level) would open an empty selector that draws stray names and a
// garbage object. Mirror the trim's rule — the FIRST ammo type must be loaded — and
// gate CHOOSE AMMO on it, in both the option count and the menu build, so such a
// weapon simply offers EQUIP instead of a broken ammo choice.
bool NGCinvWeaponHasLoadedAmmo(int16_t invitem) {
	int16_t first_ammo;
	switch (invitem) {
		case INV_SHOTGUN_ITEM:                            first_ammo = INV_SHOTGUN_AMMO1_ITEM;   break;
		case INV_CROSSBOW_ITEM: case INV_CROSSBOW_LASER_ITEM: first_ammo = INV_CROSSBOW_AMMO1_ITEM; break;
		case INV_GRENADEGUN_ITEM:                         first_ammo = INV_GRENADEGUN_AMMO1_ITEM; break;
		default: return true;   // weapons without a multi-type CHOOSE AMMO: never blocked
	}
	int32_t slot = inventry_objects_list[first_ammo].object_number;
	return slot >= 0 && slot < NUMBER_OBJECTS && objects[slot].loaded;
}

// ---- Cheats (log 895) -----------------------------------------------------
// The plugin's cheat.cpp, setup_cheats, customize_cheats, IdleState::input and
// CheatState - the same code in all five builds the installed games ship
// (1.1.0.0 .. 1.2.0.2). A cheat belongs to one item. With that item selected on
// the ring, nothing else pressed, the cheat's keys all held and its condition
// true (by default: Lara faces exactly north), the ring fades out, the cheat
// runs, the rings are rebuilt on the same item and fade back in. Each cheat runs
// once per visit to the inventory (CheatSystem::init arms them all at the
// opening). The three built-in ones are tomb4's own inventory cheats as the
// plugin redid them: B I T S on the large medipack, G U N on the small one,
// H E L P on Load.
static NGCinvCheat cinv_cheats[NG_CINV_MAX_CHEATS];
static int32_t cinv_cheat_count = 0;
static bool    cinv_cheat_fire[NG_CINV_MAX_CHEATS];
static int32_t cinv_cheat_phase = 0;        // CheatState: 0 none, 1 the ring fading out, 2 fading back in
static int16_t cinv_cheat_item = -1;        // the item the cheats were entered on

// cheat::cheats_enabled - the script's Settings= has no SET_DISABLE_CHEATS. Nothing
// else, as in the original (the port's ruling, log 895): until 895f they also
// waited for the port's Cheats switch, which now keeps only upstream's additions.
static bool NGCinvCheatsOn() {
	return !NGScriptCheatsDisabled();
}

static bool NGCinvCheatEnabled(const NGCinvCheat &c) {
	if (c.enabled_cg > 0) {
		// `PerformTriggerGroup(id) > 0`; a group the level lacks is not true.
		const NG_TRIGGER_GROUP *group = NGGetTriggerGroupOrEmpty((uint32_t)c.enabled_cg);
		if (!group || group->data_size <= 0) return false;
		return NGTriggerGroupFunction((uint32_t)c.enabled_cg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}
	// cheat::facing_north: OrientationH == 0, exactly (tomb4's own cheat block
	// takes -0x30..0x30).
	return lara_item && lara_item->pos.y_rot == 0;
}

// The compass needle's hint (render.cpp): with cheats on, while any cheat of the
// COMPASS_TRANSPARENT kind could be entered, the needle is drawn at half alpha.
static bool NGCinvCheatHintOn() {
	if (!NGCinvCheatsOn()) return false;
	for (int32_t i = 0; i < cinv_cheat_count; i++) {
		if (cinv_cheats[i].hint_type == NG_CINV_CHEAT_HINT_COMPASS && NGCinvCheatEnabled(cinv_cheats[i])) return true;
	}
	return false;
}

// input.cpp InputState::key_active over TRNG's keyboard array (DirectInput codes,
// 255 of them). T4P_DEBUG_CINV_CHEAT_KEYS="<from>-<to>:<code>,<code>,..." holds
// those codes (decimal or 0x..) on those inventory frames, for a headless run.
static bool NGCinvCheatKeyHeld(int16_t dik) {
	if (dik <= 0) return true;      // key_active_or_zero
	if (dik >= 255) return false;
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_CINV_CHEAT_KEYS")) {
		int32_t from = 0, to = -1;
		const char *colon = strchr(dbg, ':');
		if (colon && sscanf(dbg, "%d-%d", &from, &to) == 2 && cinv_loop_frame >= from && cinv_loop_frame <= to) {
			for (const char *k = colon + 1; k && *k; ) {
				if ((int32_t)strtol(k, nullptr, 0) == dik) return true;
				k = strchr(k, ',');
				if (k) k++;
			}
		}
	}
	const int32_t sc = convert_tomb_keycode_to_sdl_scancode(dik);
	return keymap && sc != SDL_SCANCODE_UNKNOWN && keymap[sc];
}

// Test hooks (log 895), once per level at the first opening - no installed game has
// these records:
//   T4P_DEBUG_CINV_ACTION="<item id>,<type>,<name str>,<context str>,<sort>,<flags>,<cond group>,<trigger group>[;...]"
//     one CUST_CINV_ITEM_ACTION group each (plugin item ids: compass -96, a NEW item 0..);
//   T4P_DEBUG_CINV_MAP="<item id>,<cancelable>,<mesh>,<ox>,<oy>,<oz>[,<mesh>,<ox>,<oy>,<oz>...]"
//     one CUST_CINV_MAP record.
static void NGCinvDebugRecords() {
	static int32_t done_level = -1;
	if (done_level == (int32_t)gfCurrentLevel) return;
	done_level = (int32_t)gfCurrentLevel;
	if (const char *a = T4P_GETENV("T4P_DEBUG_CINV_ACTION")) {
		for (const char *g = a; g && *g; ) {
			int v[8] = { 0, -1, -1, -1, -1, -1, -1, -1 };
			const int n = sscanf(g, "%d,%d,%d,%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
			const int16_t inv = NGMapClassicInventoryItemId((int16_t)v[0]);
			if (n >= 2 && inv >= 0) {
				if (v[1] == NG_CINV_ACTION_CUSTOM)
					NGCinvAddCustomAction((int32_t)gfCurrentLevel, inv, (int16_t)v[2], (int16_t)v[3], (int16_t)v[4], (int16_t)v[5], (int16_t)v[6], (int16_t)v[7]);
				else
					NGCinvSetItemAction((int32_t)gfCurrentLevel, inv, (int16_t)v[1], (int16_t)v[2], (int16_t)v[3], (int16_t)v[4], (int16_t)v[5], (int16_t)v[6], (int16_t)v[7]);
				fprintf(stderr, "T4P_DEBUG_CINV_ACTION: item %d (inv %d) type %d tg %d\n", v[0], (int32_t)inv, v[1], v[7]);
			}
			g = strchr(g, ';');
			if (g) g++;
		}
	}
	if (const char *m = T4P_GETENV("T4P_DEBUG_CINV_MAP")) {
		int v[66];
		int n = 0;
		for (const char *k = m; k && *k && n < 66; ) {
			v[n++] = (int)strtol(k, nullptr, 0);
			k = strchr(k, ',');
			if (k) k++;
		}
		const int16_t inv = n >= 2 ? NGMapClassicInventoryItemId((int16_t)v[0]) : -1;
		if (inv >= 0 && NGCinvBeginMapRecord((int32_t)gfCurrentLevel, inv, (int16_t)v[1])) {
			for (int i = 2; i + 3 < n + 3 && i < n; i += 4) {
				NGCinvAddMapMarker((int32_t)gfCurrentLevel, inv, (int16_t)v[i], (int16_t)(i + 1 < n ? v[i + 1] : -1),
				                   (int16_t)(i + 2 < n ? v[i + 2] : -1), (int16_t)(i + 3 < n ? v[i + 3] : -1));
			}
			fprintf(stderr, "T4P_DEBUG_CINV_MAP: item %d (inv %d), %d markers\n", v[0], (int32_t)inv, NGCinvItemMap(inv) ? NGCinvItemMap(inv)->marker_count : -1);
		}
	}
	fflush(stderr);
}

// CheatSystem::init, at every opening.
static void NGCinvArmCheats() {
	NGCinvDebugRecords();
	cinv_cheat_count = NGCinvBuildCheats(cinv_cheats, NG_CINV_MAX_CHEATS);
	const bool on = NGCinvCheatsOn();
	for (int32_t i = 0; i < cinv_cheat_count; i++) {
		cinv_cheats[i].active = on;
		cinv_cheat_fire[i] = false;
	}
	cinv_cheat_phase = 0;
	cinv_cheat_item = -1;
}

// setup_cheats' give_weapon: one more of it, then load_first_ammo - its first
// ammunition type the level has (setup_tr4_ammo makes none for an absent slot).
static void NGCinvCheatGiveWeapon(int16_t weapon) {
	NGCinvQtyIncrease(weapon, 1);
	if (!NGCinvItemExists(weapon)) return;
	int16_t types[NG_CINV_MAX_AMMO_PAIRS];
	const int32_t n = NGCinvWeaponAmmoTypes(weapon, types);
	for (int32_t i = 0; i < n; i++) {
		if (NGCinvItemExists(types[i])) {
			NGCinvLoadAmmo(weapon, types[i]);
			break;
		}
	}
}

// One cheat's action (cheat::do_active_cheats).
static void NGCinvRunCheat(NGCinvCheat &c) {
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_CHEAT: loop=%d item %d built-in %d TriggerGroup %d runs\n", cinv_loop_frame, (int32_t)c.inv_index, (int32_t)c.builtin, (int32_t)c.action_tg);
		fflush(stderr);
	}
	if (c.action_tg > 0) {
		NGTriggerGroupFunction((uint32_t)c.action_tg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	} else if (c.builtin == NG_CINV_CHEAT_BUILTIN_BITS) {
		NGCinvQtyIncrease(INV_CROWBAR_ITEM, 1);
		NGCinvQtyIncrease(INV_CLOCKWORK_BEETLE_ITEM, 1);
		for (int32_t k = 0; k < 8; k++) NGCinvQtyIncrease((int16_t)(INV_PUZZLE1_ITEM + k), 1);
		for (int32_t k = 0; k < 8; k++) NGCinvQtyIncrease((int16_t)(INV_KEY1_ITEM + k), 1);
		for (int32_t k = 0; k < 4; k++) NGCinvQtyIncrease((int16_t)(INV_PICKUP1_ITEM + k), 1);
		for (int32_t k = 0; k < 6; k++) NGCinvQtyIncrease((int16_t)(INV_QUEST1_ITEM + k), 1);
		NGCinvQtyIncrease(INV_WATERSKIN1_EMPTY_ITEM, 1);
		NGCinvQtyIncrease(INV_WATERSKIN2_EMPTY_ITEM, 1);
		// ... and takes every half of a combination away.
		for (int32_t k = 0; k < 16; k++) NGCinvQtySet((int16_t)(INV_PUZZLE1_COMBO1_ITEM + k), 0);
		for (int32_t k = 0; k < 16; k++) NGCinvQtySet((int16_t)(INV_KEY1_COMBO1_ITEM + k), 0);
		for (int32_t k = 0; k < 8; k++) NGCinvQtySet((int16_t)(INV_PICKUP1_COMBO1_ITEM + k), 0);
	} else if (c.builtin == NG_CINV_CHEAT_BUILTIN_GUN) {
		NGCinvCheatGiveWeapon(INV_PISTOLS_ITEM);
		NGCinvCheatGiveWeapon(INV_SHOTGUN_ITEM);
		NGCinvCheatGiveWeapon(INV_UZI_ITEM);
		NGCinvCheatGiveWeapon(INV_REVOLVER_ITEM);
		NGCinvCheatGiveWeapon(INV_CROSSBOW_ITEM);
		NGCinvCheatGiveWeapon(INV_GRENADEGUN_ITEM);
		NGCinvQtyIncrease(INV_LASERSIGHT_ITEM, 1);
		const int16_t unlimited[] = {
			INV_SMALLMEDI_ITEM, INV_BIGMEDI_ITEM, INV_FLARE_INV_ITEM, INV_PISTOLS_AMMO_ITEM,
			INV_SHOTGUN_AMMO1_ITEM, INV_SHOTGUN_AMMO2_ITEM, INV_UZI_AMMO_ITEM, INV_REVOLVER_AMMO_ITEM,
			INV_CROSSBOW_AMMO1_ITEM, INV_CROSSBOW_AMMO2_ITEM, INV_CROSSBOW_AMMO3_ITEM,
			INV_GRENADEGUN_AMMO1_ITEM, INV_GRENADEGUN_AMMO2_ITEM, INV_GRENADEGUN_AMMO3_ITEM
		};
		for (int16_t inv : unlimited) NGCinvQtySet(inv, NG_CINV_QTY_UNLIMITED);
	} else if (c.builtin == NG_CINV_CHEAT_BUILTIN_HELP) {
		// PerformFlipeffect(nullptr, 4, 0, 0): TRNG's service with plugin 0,
		// tomb4's flipeffect 4 - the level is finished, the next one follows
		// once the inventory has closed.
		NGPerformTRNGFlipEffect(4, 0, 0);
	}
	// A record's own cheat without a TriggerGroup has CheatConfig()'s empty action.
}

// IdleState::input, its last test: the cheats of the selected item whose keys are
// all held (add_active_cheats). True if any - CheatState then runs.
static bool NGCinvCheckCheats(int16_t invitem) {
	bool any = false;
	for (int32_t i = 0; i < cinv_cheat_count; i++) {
		NGCinvCheat &c = cinv_cheats[i];
		if (c.inv_index != invitem || !c.active) continue;
		bool held = true;
		for (int32_t k = 0; k < NG_CINV_CHEAT_KEY_COUNT && held; k++) held = NGCinvCheatKeyHeld(c.keys[k]);
		if (!held || !NGCinvCheatEnabled(c)) continue;
		cinv_cheat_fire[i] = true;
		any = true;
	}
	return any;
}

// CheatState / RingChangeState(FADE): the ring fades out over a quarter of the
// ring-change time (no sound, no texts), the cheats run at the halfway point and
// the rings are rebuilt on the selected item (build_inventory), then it fades in.
static void NGCinvTickCheat() {
	if (cinv_ring_alpha_left > 0) return;   // the motion is still running
	if (cinv_cheat_phase == 1) {
		for (int32_t i = 0; i < cinv_cheat_count; i++) {
			if (!cinv_cheat_fire[i]) continue;
			cinv_cheat_fire[i] = false;
			NGCinvRunCheat(cinv_cheats[i]);
			cinv_cheats[i].active = false;
		}
		construct_object_list();
		if (cinv_cheat_item >= 0) setup_objectlist_startposition(cinv_cheat_item);
		cinv_resync_pending = true;   // the ring position follows the item, not its old place
		NGCinvFadeRing(0.0f, 255.0f);
		cinv_cheat_phase = 2;
	} else if (cinv_cheat_phase == 2) {
		cinv_cheat_phase = 0;          // IdleState: the texts come back
		cinv_spin_start = GnFrameCounter;
		cinv_spin_on = true;
		NGCinvClearSpinRestores(cinv_spin_rs);   // build_inventory: new items
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			const RINGME *r = rings[RING_INVENTORY];
			fprintf(stderr, "CINV_CHEAT: loop=%d back to the ring, selected item %d\n", cinv_loop_frame,
			        r && r->curobjinlist >= 0 && r->curobjinlist < r->numobjectsinlist ? (int32_t)r->current_object_list[r->curobjinlist].invitem : -1);
			fflush(stderr);
		}
	}
}

// ExamineState's target: the item's EXAMINE display - or, for an item the level
// gives no EXAMINE record (EXAMINE1 / EXAMINE3 aside), the calibration of logs
// 365-371 (see NGCinvDrawExamine3D): the plugin's pull and tilt at the item's IDLE
// scale, the level's own Examine= rotation as the orientation. What the debug view
// changed in the EXAMINE display applies to both. Returns the motion's CM_ flags.
static int32_t NGCinvExamineTarget(int16_t invitem, NGCinvDisplay *ex, bool *script_rot) {
	const int32_t obj = inventry_objects_list[invitem].object_number;
	NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_EXAMINE, ex);
	*script_rot = !ex->level_set && obj != EXAMINE1 && obj != EXAMINE3 &&
	              !T4P_GETENV("T4P_DEBUG_CINV_NO_SCRIPT_ROT");
	if (!*script_rot) {
		return CM_ORIENT | CM_TILT | CM_ROT_TO_REST;
	}
	NGCinvDisplay idle;
	NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_IDLE, &idle);
	ex->pos_x = 0.0f; ex->pos_y = 0.0f; ex->pos_z = -156.0f;
	ex->tilt = -45.0f;
	ex->scale = idle.scale;
	if (const float *e = NGCinvDebugDisplayEdit(invitem, NG_CINV_DISPLAY_IDLE)) {
		ex->scale -= e[NG_CINV_DBG_SCALE];   // the IDLE scale as the script has it
	}
	if (const float *e = NGCinvDebugDisplayEdit(invitem, NG_CINV_DISPLAY_EXAMINE)) {
		ex->pos_x += e[NG_CINV_DBG_PX]; ex->pos_y += e[NG_CINV_DBG_PY]; ex->pos_z += e[NG_CINV_DBG_PZ];
		ex->tilt += e[NG_CINV_DBG_TILT];
		ex->scale += e[NG_CINV_DBG_SCALE];
	}
	return CM_TILT | CM_ROT_TO_REST;
}

// ---------------------------------------------------------------------------
// DebugState (CUST_CINV_DEBUG, log 945) - see cinv_dbg_on. state.cpp 3723-4177; in
// the kit's build 1.2.0.1 start 0x10056680, update 0x10056850, input 0x10057a50,
// the same keys, steps and lines.

// `input_state.command_first_press(enumCMD.ROLL) && inventory::debug_enabled`.
static bool NGCinvDebugRoll() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	// T4P_DEBUG_CINV_DEBUG_VIEW=1: as if every level had CUST_CINV_DEBUG (the games
	// with a passport have none - log 1031).
	return cfg && (dbinput & IN_ROLL) && (cfg->debug_enabled || T4P_GETENV("T4P_DEBUG_CINV_DEBUG_VIEW"));
}

// The spin the ring's selected item is drawn with while the debug view is up.
static float NGCinvDebugSpinDegrees() {
	const float t = (float)cinv_dbg_spin_frame / 5.0f;
	return cinv_dbg_spin_from + (cinv_dbg_spin_to - cinv_dbg_spin_from) * (t > 1.0f ? 1.0f : t);
}

static void NGCinvDebugEnter(int16_t invitem, int32_t display_type, int32_t back) {
	if (invitem < 0 || invitem >= NUM_INVOBJ) return;
	cinv_dbg_on = true;
	cinv_dbg_back = back;
	cinv_dbg_invitem = invitem;
	cinv_dbg_type = display_type;
	// DebugState::start: restore_item_spin(item, 5). In these states only the
	// ring's selected item spins (the item that is out has run its spin to rest).
	cinv_dbg_spin_frame = 0;
	cinv_dbg_spin_from = cinv_dbg_spin_to = 0.0f;
	if (back == CINV_DBG_BACK_IDLE) {
		cinv_dbg_spin_from = NGCinvItemSpinDegrees(invitem, true);
		cinv_dbg_spin_to = cinv_dbg_spin_from < 180.0f ? 0.0f : 360.0f;
	}
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_DEBUG: loop=%d debug view on item %d, display %d, from state %d\n",
		        cinv_loop_frame, (int32_t)invitem, display_type, back);
		fflush(stderr);
	}
}

// item::change_item_display(item, type, false, false, true, false, false, true,
// true): the item that is out takes the display's position, orientation, tilt and
// scale at once; its own rotation and its motions stay. The ring's items are drawn
// from their IDLE display every frame, so an IDLE change needs nothing more.
static void NGCinvDebugApplyDisplay() {
	if (cinv_dbg_type == NG_CINV_DISPLAY_IDLE || cinv_dbg_invitem != cinv_act_invitem) return;
	NGCinvDisplay d;
	bool script_rot = false;
	if (cinv_dbg_type == NG_CINV_DISPLAY_EXAMINE) {
		NGCinvExamineTarget(cinv_dbg_invitem, &d, &script_rot);
	} else {
		NGCinvResolveDisplay(cinv_dbg_invitem, cinv_dbg_type, &d);
	}
	float v[CD_COUNT];
	NGCinvDisplayToArray(d, v);
	for (int32_t k = CD_PX; k <= CD_SCALE; k++) {
		if (script_rot && k >= CD_OX && k <= CD_OZ) continue;   // drawn from the Examine= rotation
		cinv_disp[k] = v[k];
	}
}

// Back to the state it came from: each Roll test hands DebugState a NEW one, so
// that state starts again.
static void NGCinvDebugLeave() {
	cinv_dbg_on = false;
	// "debounce for next state": the press that left the view is spent (log 1031).
	NGCinvSpendDeselect();
	switch (cinv_dbg_back) {
	case CINV_DBG_BACK_IDLE: {
		// IdleState::start: spin_item resumes the spin forward from where it is.
		const int32_t turn = NGCinvDuration(NG_CINV_DURATION_ITEM_SPIN, 120, 1);
		const float a = NGCinvWrap360(NGCinvDebugSpinDegrees());
		cinv_spin_start = GnFrameCounter - (int32_t)floorf(a * (float)turn / 360.0f + 0.5f);
		cinv_spin_on = true;
		break;
	}
	case CINV_DBG_BACK_EXAMINE: {
		// ExamineState::start: the item moves to its EXAMINE display - position,
		// orientation, tilt, scale, not its own rotation - in item_activate_frames.
		// Its fade_out_ring starts from 255 again, so in the original the faded ring
		// flashes back and fades out over three frames. Not reproduced: the ring
		// stays faded (the port's ruling, log 956 - an error).
		NGCinvDisplay ex;
		bool script_rot = false;
		const int32_t what = NGCinvExamineTarget(cinv_act_invitem, &ex, &script_rot);
		float to[CD_COUNT];
		for (int32_t k = 0; k < CD_COUNT; k++) to[k] = cinv_disp[k];
		NGCinvDisplayToArray(ex, to);
		NGCinvStartDisplayMotion(to, what & ~CM_ROT_TO_REST, NGCinvItemActivateFrames());
		break;
	}
	case CINV_DBG_BACK_MAP:
		// MapState::start: the saved marker again, its orientation written into the
		// ACTIVE display (NGCinvMapUpdateMarker drops the debug view's change to it).
		NGCinvMapStart();
		break;
	case CINV_DBG_BACK_PASSPORT:
		// PassportState::start sets the page to 1 (0x10054c50 in 1.2.0.1, as in the
		// source) while the book stays open where it is, so the text and the action
		// would be page 1's on page 2 or 3. That is not reproduced: the page is kept.
		break;
	default:
		// ItemActiveState(true), AmmoContextState, ComboContextState: their texts.
		break;
	}
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_DEBUG: loop=%d debug view off, back to state %d\n", cinv_loop_frame, cinv_dbg_back);
		fflush(stderr);
	}
}

// DebugState::input, once a frame while the ring is up. True when the frame is the
// debug view's - it is up, or Escape / Tab has just left it - so no other state
// takes input this frame (the plugin's next state starts on the next one).
static bool NGCinvDebugInput() {
	const bool esc = IsKeyPressed(T4P_KEY_ESCAPE);
	const bool tab = IsKeyPressed(T4P_KEY_TAB);
	cinv_dbg_rep_esc = cinv_dbg_rep_esc && esc;   // InputState::update
	cinv_dbg_rep_tab = cinv_dbg_rep_tab && tab;
	if (!cinv_dbg_on) return false;
	if (cinv_dbg_spin_frame < 5) cinv_dbg_spin_frame++;

	// InventoryInputSystem: a state's input runs only while a command or a key is down.
	bool has_input = input != 0;
	for (int32_t k = 1; k < 255 && !has_input; k++) has_input = IsKeyPressed(k);
	if (!has_input) return true;

	// "use scan codes in case commands are mapped to same keys": the plugin's
	// comments name the keys by their navigation meaning, but scan codes 71..83
	// without the extended bit are the NUMPAD keys.
	const bool ctrl = IsKeyPressed(T4P_KEY_LCONTROL);
	float *cam = cinv_dbg_cam;
	if (!ctrl) {
		if (IsKeyPressed(T4P_KEY_NUMPAD6)) cam[CINV_DBG_CAM_PX] -= 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD4)) cam[CINV_DBG_CAM_PX] += 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD9)) cam[CINV_DBG_CAM_PY] -= 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD7)) cam[CINV_DBG_CAM_PY] += 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD8)) cam[CINV_DBG_CAM_PZ] -= 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD2)) cam[CINV_DBG_CAM_PZ] += 10.0f;
	} else {
		if (IsKeyPressed(T4P_KEY_NUMPAD6)) cam[CINV_DBG_CAM_TX] -= 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD4)) cam[CINV_DBG_CAM_TX] += 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD9)) cam[CINV_DBG_CAM_TY] -= 10.0f;
		if (IsKeyPressed(T4P_KEY_NUMPAD7)) cam[CINV_DBG_CAM_TY] += 10.0f;
	}
	if (IsKeyPressed(T4P_KEY_NUMPADPERIOD)) cam[CINV_DBG_CAM_FOV] -= 1.0f;
	if (IsKeyPressed(T4P_KEY_NUMPAD0))      cam[CINV_DBG_CAM_FOV] += 1.0f;
	if (IsKeyPressed(T4P_KEY_NUMPAD1)) cinv_dbg_radius -= 10.0f;
	if (IsKeyPressed(T4P_KEY_NUMPAD3)) cinv_dbg_radius += 10.0f;
	float *base = NGCinvDebugBaseSizeEdit();
	if (IsKeyPressed(T4P_KEY_Z)) *base -= 100.0f;
	if (IsKeyPressed(T4P_KEY_X)) *base += 100.0f;
	if (float *e = NGCinvDebugDisplayEdit(cinv_dbg_invitem, cinv_dbg_type)) {
		if (!ctrl) {
			if (IsKeyPressed(T4P_KEY_A)) e[NG_CINV_DBG_PX] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_D)) e[NG_CINV_DBG_PX] += 1.0f;
			if (IsKeyPressed(T4P_KEY_E)) e[NG_CINV_DBG_PY] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_Q)) e[NG_CINV_DBG_PY] += 1.0f;
			if (IsKeyPressed(T4P_KEY_S)) e[NG_CINV_DBG_PZ] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_W)) e[NG_CINV_DBG_PZ] += 1.0f;
		} else {
			if (IsKeyPressed(T4P_KEY_W)) e[NG_CINV_DBG_OX] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_S)) e[NG_CINV_DBG_OX] += 1.0f;
			if (IsKeyPressed(T4P_KEY_A)) e[NG_CINV_DBG_OY] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_D)) e[NG_CINV_DBG_OY] += 1.0f;
			if (IsKeyPressed(T4P_KEY_Q)) e[NG_CINV_DBG_OZ] -= 1.0f;
			if (IsKeyPressed(T4P_KEY_E)) e[NG_CINV_DBG_OZ] += 1.0f;
		}
		if (IsKeyPressed(T4P_KEY_R)) e[NG_CINV_DBG_TILT] -= 1.0f;
		if (IsKeyPressed(T4P_KEY_F)) e[NG_CINV_DBG_TILT] += 1.0f;
		if (IsKeyPressed(T4P_KEY_T)) e[NG_CINV_DBG_SCALE] -= 0.01f;
		if (IsKeyPressed(T4P_KEY_G)) e[NG_CINV_DBG_SCALE] += 0.01f;
		NGCinvDebugApplyDisplay();
	}

	// Escape or Tab, first press (and the inventory key is spent with it).
	bool leave = false;
	if (esc && !cinv_dbg_rep_esc) { cinv_dbg_rep_esc = true; leave = true; }
	else if (tab && !cinv_dbg_rep_tab) { cinv_dbg_rep_tab = true; leave = true; }
	if (leave) NGCinvDebugLeave();
	return true;
}

// RingChangeState "halfway" (UP / DOWN): change_item_display(IDLE) removes every
// item's motions and resets its rotation; the new ring's selected item stands at
// rest until IdleState::start (log 959).
static void NGCinvRingChangeHalfway() {
	cinv_spin_on = false;
	NGCinvClearSpinRestores(cinv_spin_rs);
}

// IdleState: the ring has opened and is not turning, changing ring, playing a
// cheat or closing - the only time it takes input (log 961).
static bool NGCinvRingIdle() {
	return cinv_open_frame > NGCinvOpenTotal() && cinv_rc_phase == 0 && cinv_anim == 0.0f &&
	       cinv_cheat_phase == 0 && !cinv_closing && !cinv_want_close;
}

// The inventory key while the ring is browsed (S_CallInventory2 records the press
// in cinv_wait_close; NGCinvHandleInput calls this where IdleState::input reads
// it, before Left / Right): it closes on its first press once the ring is idle;
// while the ring opens, turns, changes or plays a cheat the press waits, and
// closes once the ring is idle if the key is still held - let go before, it is
// lost (log 961; until then the port closed at once, cutting a turn or a ring
// change short).
static void NGCinvTakeWaitingClose() {
	if (!cinv_wait_close) return;
	if (!(input & IN_OPTION)) { cinv_wait_close = false; return; }
	if (!NGCinvRingIdle()) return;
	cinv_wait_close = false;
	if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CLOSE: loop=%d the inventory key closes the ring\n", cinv_loop_frame); fflush(stderr); }
	NGCinvBeginClose();
}

void NGCinvHandleInput() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg) return;

	// Ring change (Up/Down) is a two-phase animation matching the plugin's close-old /
	// open-new transition: phase 1 collapses the current ring, then we swap to the
	// target ring and phase 2 opens it, with a camera pitch (applied in
	// NGCinvDrawRing3D). Advance any in-progress change FIRST; the swap is deferred to
	// the phase-1->2 boundary so NGCinvBuildActiveRing (below) rebuilds the right ring.
	// Each phase runs ring_change_frames (RingChangeState: close_ring and the first
	// pitch over it, then at "halfway" open_ring and the second pitch over it again -
	// all five shipped builds; until log 960 the port gave each half the half of it).
	const int32_t rc_half = NG_CINV_RING_CHANGE_FRAMES;
	if (cinv_rc_phase == 1) {
		if (--cinv_rc_frame <= 0) { cinv_active_ring = cinv_rc_target; cinv_anim = 0.0f; cinv_rc_phase = 2; cinv_rc_frame = rc_half; NGCinvRingChangeHalfway(); }
	} else if (cinv_rc_phase == 2) {
		if (--cinv_rc_frame <= 0) { cinv_rc_phase = 0; cinv_rc_frame = 0; }
	}

	// (A ring change STARTS below, with the rest of IdleState::input.) An Up / Down
	// press waits while its key is held - also through a cheat's fade (log 961).
	if (go_up) cinv_wait_up = true;     else if (!(input & IN_FORWARD)) cinv_wait_up = false;
	if (go_down) cinv_wait_down = true; else if (!(input & IN_BACK))    cinv_wait_down = false;

	NGCinvBuildActiveRing(cfg);
	if (cinv_count == 0) return;

	int32_t &sel = cinv_ring_pos[cinv_active_ring];
	if (sel < 0) sel = 0;
	if (sel >= cinv_count) sel = cinv_count - 1;

	// Follow the engine's own selection when it moved on its own. Combine/separate
	// call setup_objectlist_startposition() to land the STOCK ring's curobjinlist on
	// the result item (e.g. after separating Crossbow+Lasersight it selects the
	// Crossbow). Our `sel` is a position index that persists across the action menu,
	// so once the list is rebuilt that position can point at a different item (the
	// Lasersight), and line ~1151 below would then overwrite curobjinlist with the
	// wrong item — making a follow-up COMBINE build its partner list against the
	// wrong item (the "Crossbow/Lasersight swapped after separate" bug). During
	// normal browsing curobjinlist already equals cinv_entries[sel]'s item (we set it
	// last frame), so this only re-syncs when the engine changed the selection.
	// Gated to the first browse frame after the action menu closes (the only path
	// that runs combine/separate), so inventory-open and ring-switch are untouched.
	if (cinv_resync_pending) {
		cinv_resync_pending = false;
		int32_t stock_cur = rings[RING_INVENTORY]->curobjinlist;
		if (stock_cur >= 0 && stock_cur < rings[RING_INVENTORY]->numobjectsinlist) {
			int16_t stock_item = rings[RING_INVENTORY]->current_object_list[stock_cur].invitem;
			if (stock_item != cinv_entries[sel].invitem) {
				for (int32_t i = 0; i < cinv_count; i++) {
					if (cinv_entries[i].invitem == stock_item) {
						if (T4P_GETENV("T4P_DEBUG_CINV")) {
							fprintf(stderr, "CINV_RESYNC: sel %d(item %d) -> %d(item %d) from stock curobjinlist\n",
							        sel, (int)cinv_entries[sel].invitem, i, (int)stock_item);
							fflush(stderr);
						}
						sel = i;
						break;
					}
				}
			}
		}
	}

	// CheatState: no input until the ring has faded back in (log 895).
	// (tomb4's selection is left alone: after the rebuild it is the item's new
	// place, set by setup_objectlist_startposition, which the resync above
	// follows on the next frame.)
	if (cinv_cheat_phase != 0) {
		NGCinvTickCheat();
		return;
	}

	// Ease the rotate animation toward rest.
	// Ring rotation eases linearly to rest over NG_CINV_ROTATE_FRAMES frames (the
	// plugin's default of 10; cinv_anim runs 1->0 or -1->0, one step per frame).
	const float rot_step = 1.0f / (float)NG_CINV_ROTATE_FRAMES;
	if (cinv_anim > 0.0f)      { cinv_anim -= rot_step; if (cinv_anim < 0.0f) cinv_anim = 0.0f; }
	else if (cinv_anim < 0.0f) { cinv_anim += rot_step; if (cinv_anim > 0.0f) cinv_anim = 0.0f; }

	// IdleState::start: the selected item's spin starts (or resumes) once the ring
	// is idle - it has opened, settled after a turn, or opened after a ring change
	// (log 959). Before it, before the next turn's input as in the plugin, so a
	// held key's next turn finds the spin just started.
	if (!cinv_spin_on && cinv_open_frame > NG_CINV_OPEN_FRAMES && cinv_rc_phase == 0 && cinv_anim == 0.0f &&
	        cinv_act_phase == CINV_ACT_NONE && !cinv_closing && cinv_count > 0)
		NGCinvIdleStartSpin(cinv_entries[sel].invitem);

	// Rotate (Left/Right) — ignored while a ring change is animating, and while a
	// previous rotation is still in flight. The plugin's ring "locks" for the whole
	// rotate animation (its RingRotateState machine); only when it has settled back
	// to rest (cinv_anim == 0) does the next step start. Without this gate a HELD
	// Left/Right advanced one item every frame once debounce_joystick's auto-repeat
	// kicked in (~30/s) — the ring span uncontrollably. With it, a held key chains
	// one step per NG_CINV_ROTATE_FRAMES (the held key re-fires the instant the ring
	// settles, so the rotation stays smooth and continuous, just paced), matching the
	// plugin and making items selectable.
	// RingRotateState::start turns the ring when `!ring_rotate_lock || item_count > 1`
	// (all five shipped builds: `cmp b[display+0x64], 0` / `cmp [state+0xc], 1; jbe`):
	// with the lock off, a ring of ONE item takes a full turn, with the sound
	// (log 956). No installed game turns the lock off.
	//
	// IdleState::input (all five builds) takes the first of: Action (a first
	// press), the inventory key (first press - read at the top of the inventory
	// loop, NGCinvTakeWaitingClose), Right, Left (while HELD), Up, Down (first
	// presses). No other ring state takes input, so nothing here runs while the
	// ring opens, turns or changes (log 961: until then Up / Down, Action and the
	// inventory key were taken mid-turn, and every key during the opening); an Up /
	// Down press made meanwhile waits while its key is held (cinv_wait_*).
	NGCinvTakeWaitingClose();
	if (cinv_closing) return;
	const bool ring_idle = NGCinvRingIdle();
	// Flipeffect 707 (log 983): IdleState::update runs before its input, and on
	// the first idle frame after the opening it goes to ItemActivateState - as an
	// Action press on the selected item.
	if (ring_idle && !go_select && NGCinvTakeActivateOnOpen()) {
		go_select = 1;
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_FLIP707: loop=%d the selected item is taken out\n", cinv_loop_frame); fflush(stderr); }
	}
	const bool turn_held = go_left || go_right || (input & (IN_LEFT | IN_RIGHT));
	if (ring_idle && !go_select && (cinv_count > 1 || (cinv_count == 1 && !NGCinvRingRotateLock(cfg)))) {
		if (go_right || go_left) NGCinvTurnLosesSelection(cinv_entries[sel].invitem);   // rotate_ring (log 959)
		if (go_right) { sel = (sel + 1) % cinv_count;              cinv_anim = 1.0f;  NGCinvPlayEventSound(3, SFX_MENU_ROTATE); }
		else if (go_left)  { sel = (sel - 1 + cinv_count) % cinv_count; cinv_anim = -1.0f; NGCinvPlayEventSound(3, SFX_MENU_ROTATE); }
	}

	// Up / Down: a ring change, once the ring is idle and Left / Right are not held
	// (they come first in IdleState::input; a one-item ring that does not turn
	// still takes them). The rings stack Items(top) -> Inventory -> Options(bottom)
	// as in the original (MatM): Up moves toward the HIGHER ring id (Items), Down
	// toward the LOWER id (Options). RingChangeState::UP looks up by the pitch, DOWN down.
	// Up is spent even when there is no ring above, and Down is then
	// tried, as command_first_press(UP) runs before the test of ring->next.
	// (RingChangeState UP / DOWN: close_ring runs from the configured radius, so
	// what the debug view changed is gone - cinv_dbg_radius, log 945.)
	if (ring_idle && !go_select && !turn_held && (cinv_wait_up || cinv_wait_down)) {
		int32_t target = cinv_active_ring, dir = 0;
		if (cinv_wait_up) {
			cinv_wait_up = false;
			target = NGCinvAdjacentRing(cfg, cinv_active_ring, 1);
			dir = 1;
		}
		if (target == cinv_active_ring && cinv_wait_down) {
			cinv_wait_down = false;
			target = NGCinvAdjacentRing(cfg, cinv_active_ring, -1);
			dir = -1;
		}
		if (target != cinv_active_ring) {
			cinv_dbg_radius = 0.0f;
			cinv_rc_phase = 1;
			cinv_rc_frame = rc_half;
			cinv_rc_target = target;
			cinv_rc_dir = dir;
			NGCinvPlayEvent(NG_CINV_SFX_RING_CHANGE, -1);
			if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_RC: loop=%d %s: ring %d -> %d\n", cinv_loop_frame, dir > 0 ? "up" : "down", cinv_active_ring, target); fflush(stderr); }
		}
	}

	// Mirror the ring selection into the engine's linear selection so the action
	// menu, the exit path (GLOBAL_lastinvitem) and use_current_item() all target
	// the right item.
	rings[RING_INVENTORY]->curobjinlist = cinv_entries[sel].linidx;

	// Select. Single-action items act on ONE press (as in the original ring); only
	// items with a choice (weapons: equip/ammo/combine, combinables, examinables)
	// open the action menu.
	if (ring_idle && go_select) {
		// (ItemActiveState takes Up / Down itself: a press still waiting is spent.)
		cinv_wait_up = cinv_wait_down = false;
		const int16_t invitem = cinv_entries[sel].invitem;
		const int32_t obj = inventry_objects_list[invitem].object_number;
		int32_t opts = NGInvOptionsGet(invitem);   // with the CombineItems= bits (log 1188)
		// CUST_CINV_EXAMINE: the level made the item examinable (log 901).
		if (NGCinvItemHasExamineRecord(invitem))
			opts |= OPT_EXAMINE;

		// Count the action-menu options this item WOULD show (mirrors the list
		// handle_inventry_menu builds), so an item with a single option acts on ONE
		// press like the original ring — Dual Pistols (EQUIP only, no ammo choice, not
		// combinable) and keys/medipacks (USE only) go straight through; a weapon with
		// CHOOSE AMMO or a currently-combinable item still opens the menu.
		int32_t nopt = 0;
		int32_t single = 0;   // 1 = use/equip, 2 = examine, 3 = choose ammo, 4 = combine, 5 = separate
		// Every action can be switched off by the level (CUST_CINV_ITEM_ACTION).
		if ((opts & OPT_EXAMINE) && NGCinvActionEnabled(invitem, NG_CINV_ACTION_EXAMINE)) { nopt++; single = 2; }
		if ((opts & OPT_USE) && NGCinvActionEnabled(invitem, NG_CINV_ACTION_USE))         { nopt++; single = 1; }
		if ((opts & OPT_EQUIP) && NGCinvActionEnabled(invitem, NG_CINV_ACTION_EQUIP))     { nopt++; single = 1; }
		// CHOOSE AMMO by the plugin's rule (setup.cpp action_enabled_ammo): the
		// weapon has an ammunition type with a quantity other than 0. That makes
		// the pistols a two-action item by default (their ammunition is unlimited)
		// - which is why the installed games disable it for them - and drops the
		// action from a weapon Lara has no ammunition for.
		const bool ammo_on = NGCinvChooseAmmoEnabled(invitem);
		const bool combine_on = NGCinvCombineOffered(invitem);
		const bool separate_on = NGCinvSeparateEnabled(invitem);
		if (ammo_on) { nopt++; single = 3; }
		if (combine_on) { nopt++; single = 4; }
		if (separate_on) { nopt++; single = 5; }
		// The actions the level's records ADD to the item (log 939; before it only
		// a STATISTICS / OPTIONS / CONTROLS / CUSTOM action that was the item's
		// single one ran - Louvre's compass, log 895). The compass carries tomb4's
		// OPT_USE, which nothing consumes, and the plugin gives it no action; a
		// plugin-made item has the records' actions only - CHOOSE AMMO among them, when
		// the level makes it a weapon (log 1261), and COMBINE / SEPARATE (log 1262).
		const bool no_stock = obj == COMPASS_ITEM || NGCinvIsNewItem(invitem);
		if (no_stock) {
			nopt = single = 0;
			if (ammo_on) { nopt++; single = 3; }
			if (combine_on) { nopt++; single = 4; }
			if (separate_on) { nopt++; single = 5; }
		}
		int32_t extra[NG_CINV_MAX_ITEM_ACTIONS];
		const int32_t nextra = cinv_extra_actions(invitem, no_stock ? 0 : opts, extra);
		const int32_t total = nopt + nextra;
		// "Confirm": a single action still shows its menu (ItemActions::confirm_single_action).
		const bool confirm = NGCinvActionsConfirm(invitem);

		// What the activation is for (ItemActiveState::start decides this once the
		// item is out; the answer does not change in between). An item with no
		// action - the compass, which the plugin registers without one, and e.g.
		// ammo - is activated all the same and just stays out until Deselect:
		// that is how the compass is read (its ACTIVE display faces the dial to the
		// player, and in Kitten its lid opens).
		if (NGCinvItemIsPassport(invitem)) {
			// ItemActivateState::update: an item with PassportData goes on to
			// PassportState once it is out and open.
			NGCinvBeginActivate(invitem, CINV_AFTER_PASSPORT);
		} else if (NGCinvItemMap(invitem)) {
			// ... and one with MapData to MapState (log 895).
			NGCinvBeginActivate(invitem, CINV_AFTER_MAP);
		} else if (nextra == 0 && (obj == MEMCARD_LOAD_INV_ITEM || obj == PC_LOAD_INV_ITEM)) {
			NGCinvBeginActivate(invitem, CINV_AFTER_LOAD);
		} else if (nextra == 0 && (obj == MEMCARD_SAVE_INV_ITEM || obj == PC_SAVE_INV_ITEM)) {
			NGCinvBeginActivate(invitem, CINV_AFTER_SAVE);
		} else if (total == 0) {
			NGCinvBeginActivate(invitem, CINV_AFTER_HOLD);
		} else if (total == 1 && !confirm && nextra == 1) {
			// The single action is one a record added: it runs when the item is out.
			const int32_t e = extra[0];
			cinv_single_entry = e;
			NGCinvBeginActivate(invitem, e == NG_CINV_ACTION_STATISTICS ? CINV_AFTER_STATS : e == NG_CINV_ACTION_OPTIONS ? CINV_AFTER_OPTIONS
			                           : e == NG_CINV_ACTION_CONTROLS ? CINV_AFTER_CONTROLS : e == NG_CINV_ACTION_LOAD_GAME ? CINV_AFTER_LOAD
			                           : e == NG_CINV_ACTION_SAVE_GAME ? CINV_AFTER_SAVE : CINV_AFTER_CUSTOM);
		} else if (total == 1 && !confirm && single == 1) {
			// Single USE/EQUIP action - it runs when the item is out.
			NGCinvBeginActivate(invitem, CINV_AFTER_USE);
		} else if (total == 1 && !confirm && single == 2) {
			// Single EXAMINE action - the item comes out like any other, then moves
			// on to its EXAMINE display.
			NGCinvBeginActivate(invitem, CINV_AFTER_EXAMINE);
		} else if (total == 1 && !confirm && single >= 3) {
			// Single CHOOSE AMMO / COMBINE / SEPARATE action (a puzzle half has
			// COMBINE alone): no one-line menu, the action runs when the item is out.
			NGCinvBeginActivate(invitem, single == 3 ? CINV_AFTER_AMMO : single == 4 ? CINV_AFTER_COMBINE : CINV_AFTER_SEPARATE);
		} else {
			NGCinvBeginActivate(invitem, CINV_AFTER_MENU);
		}
	}

	// IdleState::input, after the keys above and before the cheats: Roll opens the
	// debug view on the selected item's IDLE display (log 945). The same gate as
	// the cheats: IdleState, and nothing above started.
	if (cinv_open_frame > NG_CINV_OPEN_FRAMES &&
	        cinv_rc_phase == 0 && cinv_anim == 0.0f && cinv_act_phase == CINV_ACT_NONE && !cinv_closing && !cinv_want_close &&
	        cinv_count > 0 && NGCinvDebugRoll()) {
		NGCinvDebugEnter(cinv_entries[sel].invitem, NG_CINV_DISPLAY_IDLE, CINV_DBG_BACK_IDLE);
		return;
	}

	// IdleState::input's last test: the cheats (log 895). Only in IdleState - the
	// ring has opened (OpeningState is over) - and when nothing above started: no
	// ring change, no rotation, no item coming out, no close.
	if (cinv_open_frame > NG_CINV_OPEN_FRAMES &&
	        cinv_rc_phase == 0 && cinv_anim == 0.0f && cinv_act_phase == CINV_ACT_NONE && !cinv_closing && !cinv_want_close &&
	        cinv_count > 0 && NGCinvCheckCheats(cinv_entries[sel].invitem)) {
		cinv_cheat_item = cinv_entries[sel].invitem;
		cinv_cheat_phase = 1;
		NGCinvFadeRing(255.0f, 0.0f);   // RingChangeState(FADE, ..., play_sound = false)
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_CHEAT: loop=%d entered on item %d\n", cinv_loop_frame, (int32_t)cinv_cheat_item); fflush(stderr); }
	}
}

// Draw the active ring as a curved arc: selected item front-and-centre, neighbours
// fanning out and dimming with distance, animated on rotation. Ring title on top,
// selected item name at the bottom.
void NGCinvDrawRing() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg || cinv_count == 0) {
		return;
	}

	int32_t sel = cinv_ring_pos[cinv_active_ring];
	if (sel < 0) sel = 0;
	if (sel >= cinv_count) sel = cinv_count - 1;

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t traced = 0;
		if (traced++ < 3) {
			fprintf(stderr, "CINV_RING: ring=%d count=%d sel=%d radius=%d cam_pos=(%d,%d,%d)\n",
			        cinv_active_ring, cinv_count, sel, cfg->ring_radius,
			        cfg->cam_pos_open_x, cfg->cam_pos_open_y, cfg->cam_pos_open_z);
			fflush(stderr);
		}
	}

	const float PI = 3.14159265f;
	const float STEP_DEG = 32.0f;                     // angular spacing per item
	const float ARC_X = (float)phd_centerx * 0.55f;   // horizontal spread
	const float ARC_Y = (float)phd_centery * 0.26f;   // vertical curve (sides recede upward)
	const int32_t base_y = phd_centery - (int32_t)((float)phd_centery * 0.04f);
	const int32_t WINDOW = 3;                         // items each side of centre

	// Optional live calibration of the arc: T4P_DEBUG_CINV_GEO="arcx,arcy" (as
	// fractions of the screen half-width/height).
	float arc_x = ARC_X, arc_y = ARC_Y;
	if (const char *g = T4P_GETENV("T4P_DEBUG_CINV_GEO")) {
		float fx = 0, fy = 0;
		if (sscanf(g, "%f,%f", &fx, &fy) == 2) {
			arc_x = (float)phd_centerx * fx;
			arc_y = (float)phd_centery * fy;
		}
	}

	// Draw list: signed offsets from the selected item, painted far-to-near so
	// nearer items overlap correctly. The animation shifts every item by the same
	// fractional offset so the ring appears to rotate smoothly.
	struct DrawEntry { int32_t idx; int32_t rel; };
	static DrawEntry order[NUM_INVOBJ];
	int32_t nd = 0;
	for (int32_t i = 0; i < cinv_count; i++) {
		int32_t rel = i - sel;
		while (rel > cinv_count / 2) rel -= cinv_count;
		while (rel < -(cinv_count / 2)) rel += cinv_count;
		if (rel < -WINDOW || rel > WINDOW) continue;
		order[nd].idx = i;
		order[nd].rel = rel;
		nd++;
	}
	for (int32_t a = 1; a < nd; a++) {
		DrawEntry k = order[a];
		int32_t b = a - 1;
		while (b >= 0 && abs(order[b].rel) < abs(k.rel)) { order[b + 1] = order[b]; b--; }
		order[b + 1] = k;
	}

	for (int32_t d = 0; d < nd; d++) {
		int32_t rel = order[d].rel;
		int16_t invitem = cinv_entries[order[d].idx].invitem;
		float fpos = (float)rel + cinv_anim;                 // animated position
		float ang = fpos * STEP_DEG * PI / 180.0f;
		float cs = cosf(ang);
		int32_t sx = phd_centerx + (int32_t)(arc_x * sinf(ang));
		int32_t sy = base_y - (int32_t)(arc_y * (1.0f - cs));   // sides recede upward
		// Dim with distance from the front — the depth cue that the 2D pickup
		// drawer does support (it ignores model-matrix scale, so true per-item
		// size-by-depth needs the 3D render — see the port plan doc).
		int32_t bright = 170 - (int32_t)(fabsf(fpos) * 34.0f);
		if (bright < 40) bright = 40;
		// Spin the item nearest the centre in place.
		int16_t yrot = (rel == 0) ? (int16_t)(GnFrameCounter << 9) : 0;
		DrawThreeDeeObject2D(sx, sy, invitem, 128, 0, yrot, 0, bright, 0);
	}

	// Ring title (top) and selected item name (bottom).
	static const char *DEFAULT_RING_NAMES[NG_CINV_MAX_RING_ID + 1] = {
		"", "Options", "Documents", "Inventory", "Weapons", "Items",
		"Misc 1", "Misc 2", "Misc 3", "Misc 4", "Misc 5"
	};
	const char *ring_name = NGCinvRingName(cinv_active_ring);
	if (!ring_name)
		ring_name = (cinv_active_ring >= 1 && cinv_active_ring <= NG_CINV_MAX_RING_ID)
			? DEFAULT_RING_NAMES[cinv_active_ring] : "Inventory";
	PrintString(phd_centerx, int32_t(phd_centery - (float)(phd_winymax + 1) / 16.0F * 5.0F),
	            8, (char *)ring_name, FF_CENTER);

	const char *item_name = InvObjectName(cinv_entries[sel].invitem);
	if (item_name) {
		PrintString(phd_centerx, int32_t(phd_centery + (float)(phd_winymax + 1) / 16.0F * 4.0F),
		            8, (char *)item_name, FF_CENTER);
	}
}

// An inventory item's carried count: -1 = unlimited, 0 = no count shown,
// >0 = that many. This mirrors, one-for-one, the per-item switch inside
// draw_current_object_list (the stock ring's own drawer), which calls this
// too. The ClassicInventory ring is a SEPARATE drawer (NGCinvDrawRingText) and
// shows the count as its own small text element, the way the plugin's
// ITEM_QTY layout does - not as an "N x Name" prefix on the label.
static int32_t newinv_item_display_count(int16_t object_number) {
	switch (object_number) {
	case BIGMEDI_ITEM:           return lara.num_large_medipack;
	case SMALLMEDI_ITEM:         return lara.num_small_medipack;
	case FLARE_INV_ITEM:         return lara.num_flares;
	// Shotgun ammo is stored per-shell; the ring shows shell-boxes (6 per box).
	case SHOTGUN_AMMO1_ITEM:     return lara.num_shotgun_ammo1 == -1 ? -1 : lara.num_shotgun_ammo1 / 6;
	case SHOTGUN_AMMO2_ITEM:     return lara.num_shotgun_ammo2 == -1 ? -1 : lara.num_shotgun_ammo2 / 6;
	case GRENADE_GUN_AMMO1_ITEM: return lara.num_grenade_ammo1;
	case GRENADE_GUN_AMMO2_ITEM: return lara.num_grenade_ammo2;
	case GRENADE_GUN_AMMO3_ITEM: return lara.num_grenade_ammo3;
	case CROSSBOW_AMMO1_ITEM:    return lara.num_crossbow_ammo1;
	case CROSSBOW_AMMO2_ITEM:    return lara.num_crossbow_ammo2;
	case CROSSBOW_AMMO3_ITEM:    return lara.num_crossbow_ammo3;
	case SIXSHOOTER_AMMO_ITEM:   return lara.num_revolver_ammo;
	case UZI_AMMO_ITEM:          return lara.num_uzi_ammo;
	case PISTOLS_AMMO_ITEM:      return trep_extras.pistols_counted ? lara.num_pistols_ammo : 0;   // 0xC400B7
	default:
		if (object_number >= PUZZLE_ITEM1 && object_number <= PUZZLE_ITEM12) {
			int32_t n = lara.puzzleitems[object_number - PUZZLE_ITEM1];
			return n <= 1 ? 0 : n;   // don't show "1 x <puzzle item>"
		}
		return 0;
	}
}

// The inventory item of a weapon's CURRENTLY loaded ammo (the *_type_carried
// bits - the same selection get_current_ammo_pointer makes), or -1 when the
// item is not a weapon. This is what the ClassicInventory plugin's
// get_loaded_ammo resolves for its ammo-name and ammo-count text elements.
static int32_t NGCinvLoadedAmmoInvItem(int32_t invitem) {
	if (NGCinvAmmoIsLevels((int16_t)invitem)) {
		// The plugin asks the groups when it builds an item's texts: once for the item on
		// the ring, again when it is out, again after a load (log 1261).
		static int32_t phase, loaded;
		if (cinv_loaded_of != invitem || phase != cinv_act_phase) {
			cinv_loaded_of = (int16_t)invitem;
			phase = cinv_act_phase;
			loaded = NGCinvPairLoaded(invitem);
		}
		return loaded;
	}
	switch (invitem) {
	case INV_PISTOLS_ITEM:
		return INV_PISTOLS_AMMO_ITEM;
	case INV_UZI_ITEM:
		return INV_UZI_AMMO_ITEM;
	case INV_REVOLVER_ITEM:
	case INV_REVOLVER_LASER_ITEM:
		return INV_REVOLVER_AMMO_ITEM;
	case INV_SHOTGUN_ITEM:
		return (lara.shotgun_type_carried & W_AMMO1) ? INV_SHOTGUN_AMMO1_ITEM : INV_SHOTGUN_AMMO2_ITEM;
	case INV_GRENADEGUN_ITEM:
		if (lara.grenade_type_carried & W_AMMO1) return INV_GRENADEGUN_AMMO1_ITEM;
		if (lara.grenade_type_carried & W_AMMO2) return INV_GRENADEGUN_AMMO2_ITEM;
		return INV_GRENADEGUN_AMMO3_ITEM;
	case INV_CROSSBOW_ITEM:
	case INV_CROSSBOW_LASER_ITEM:
		if (lara.crossbow_type_carried & W_AMMO1) return INV_CROSSBOW_AMMO1_ITEM;
		if (lara.crossbow_type_carried & W_AMMO2) return INV_CROSSBOW_AMMO2_ITEM;
		return INV_CROSSBOW_AMMO3_ITEM;
	default:
		return -1;
	}
}

// The weapon key pressed again: the next kind of ammunition for the weapon in Lara's
// hands. Upstream's extra, not the original's - a DELIBERATE DEVIATION kept at the
// port's decision (log 1042). The kinds are those the inventory's own choice
// would offer (the item exists in the level, Lara has some; a ring inventory whose game
// takes CHOOSE AMMO away from the weapon takes this away too), the name is the
// inventory's. Upstream went through all three whatever she had, and wrote
// "Normal" / "Wideshot" / "Super" / "Flash" / "Poison" / "Explosive" in every game.
const char *T4PSelectNextAmmo(int32_t weapon) {
	int16_t invitem;
	int8_t *carried;

	switch (weapon) {
	case WEAPON_SHOTGUN:
		invitem = INV_SHOTGUN_ITEM;
		carried = &lara.shotgun_type_carried;
		break;
	case WEAPON_GRENADE:
		invitem = INV_GRENADEGUN_ITEM;
		carried = &lara.grenade_type_carried;
		break;
	case WEAPON_CROSSBOW:
		invitem = (lara.crossbow_type_carried & W_LASERSIGHT) ? INV_CROSSBOW_LASER_ITEM : INV_CROSSBOW_ITEM;
		carried = &lara.crossbow_type_carried;
		break;
	default:
		return nullptr;
	}

	const bool offered = !NGCinvActive() || NGCinvActionEnabled(invitem, NG_CINV_ACTION_CHOOSE_AMMO);
	int16_t list[NG_CINV_MAX_AMMO_PAIRS], types[NG_CINV_MAX_AMMO_PAIRS];
	const int32_t count = offered ? NGCinvBuildAmmoList(invitem, list) : 0;
	cinv_loaded_of = -1;
	const int32_t loaded = NGCinvLoadedAmmoInvItem(invitem);

	if (T4P_GETENV("T4P_DEBUG_WEAPON_TRACE")) {
		fprintf(stderr, "AMMOKEY: gc=%u weapon %d: the game offers the choice %d, loaded %d '%s', kinds she has:", (uint32_t)GlobalCounter, weapon,
		        (int32_t)offered, loaded, loaded >= 0 ? InvObjectName(loaded) : "");
		for (int32_t i = 0; i < count; i++)
			fprintf(stderr, " %d '%s' x%d", list[i], InvObjectName(list[i]), NGCinvItemCount(list[i]));
		fprintf(stderr, "\n");
	}

	int32_t next = 0;   // what is loaded may be used up: then the first kind there is
	for (int32_t i = 0; i < count; i++)
		if (list[i] == loaded) next = (i + 1) % count;

	if (!count || list[next] == loaded)
		return nullptr;

	if (NGCinvAmmoIsLevels(invitem)) {
		NGCinvPairLoad(invitem, list[next], true);   // the level's groups (log 1261)
		return InvObjectName(list[next]);
	}

	const int32_t n = NGCinvWeaponAmmoTypes(invitem, types);
	for (int32_t i = 0; i < n; i++)
		if (types[i] == list[next])
			*carried = (int8_t)((*carried & ~(W_AMMO1 | W_AMMO2 | W_AMMO3)) | (W_AMMO1 << i));

	return InvObjectName(list[next]);
}

// Carried count for a CINV inventory item, -1 meaning unlimited. Pistol ammo
// is the one case the stock display switch has no entry for (its count never
// shows in the stock ring), but the plugin's quantity element does show its
// "Unlimited", so read it directly.
static int32_t NGCinvItemCount(int32_t invitem) {
	// The ring shows the plugin's own quantity (text.cpp build_item_text: item_qty->get()),
	// of any item - more than one of a plugin-made item too (log 1260).
	if (NGCinvActive() && NGCinvQtyDefined(invitem))
		return NGCinvQtyGet(invitem);
	int16_t obj = inventry_objects_list[invitem].object_number;
	if (obj == PISTOLS_AMMO_ITEM)
		return lara.num_pistols_ammo;
	return newinv_item_display_count(obj);
}

// The plugin's quantity text (build_item_text): the localised "Unlimited" for
// -1; the bare number when the count is above 1, or - for a weapon's loaded
// ammo, which the plugin builds with force_qty - always, so even "0" shows
// (the reference frame's Lucille); empty otherwise.
static void NGCinvFormatQty(char *out, size_t out_size, int32_t cnt, bool force) {
	out[0] = '\0';
	if (cnt == -1) {
		// Standard string 39 is "Unlimited %s"; with no name the %s expands to
		// nothing and the trailing space is trimmed, like DrawNGAmmoCounter.
		const char *fmt = GetFixedStringForTextID(TXT_Unlimited_s);
		snprintf(out, out_size, fmt ? fmt : "Unlimited %s", "");
		for (int32_t i = (int32_t)strlen(out) - 1; i >= 0 && out[i] == ' '; i--)
			out[i] = '\0';
	} else if (cnt > 1 || (force && cnt >= 0)) {
		snprintf(out, out_size, "%d", cnt);
	}
}

// The plugin's "little always" text size (its quantity and ammo-name lines go
// through SRV_F_PrintText with FT_LITTLE_ALWAYS). Measured against the
// reference frames: those lines render at ~0.73x the item-name height
// (24/33 px and 25/35 px in the two screenshots), consistently in both.
#define NG_CINV_SMALL_TEXT_SCALE 0.73F

// ---------------------------------------------------------------------------
// The plugin's TEXT SLOTS (text.h TextType, setup.cpp setup_text, and the level's
// Customize=CUST_CINV_TEXT): every inventory text has a slot that says where it
// goes (micro units, 0..1000 of the screen), how big, what colour and how aligned.
// A text that lands exactly on an earlier one of the same screen is moved down by
// that one's line height (text.cpp add_text) - that is how the ammo name, the
// description and the count stack under an item's name.
// ---------------------------------------------------------------------------
struct CinvPlacedText { int32_t x, y, line_height; };
static CinvPlacedText cinv_placed[24];
static int32_t cinv_placed_count = 0;

static void NGCinvTextBegin() {
	cinv_placed_count = 0;
}

static void NGCinvPrintMicro(int32_t x, int32_t y, int32_t size, uint8_t colour, int32_t align, const char *text);

static void NGCinvPrintSlot(int32_t type, const char *text, int32_t colour_override = -1) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg || !text || !text[0] || type < 1 || type >= NG_CINV_TEXT_TYPE_COUNT) return;
	const NGCinvTextConfig &t = cfg->text[type];
	if (!t.enabled) return;

	int32_t x = t.x, y = t.y;
	for (bool moved = true; moved; ) {
		moved = false;
		for (int32_t k = 0; k < cinv_placed_count; k++) {
			if (cinv_placed[k].x == x && cinv_placed[k].y == y && cinv_placed[k].line_height > 0) {
				y += cinv_placed[k].line_height;
				moved = true;
				break;
			}
		}
	}
	if (cinv_placed_count < (int32_t)(sizeof(cinv_placed) / sizeof(cinv_placed[0]))) {
		cinv_placed[cinv_placed_count++] = { x, y, t.line_height };
	}

	// The plugin's arrow glyphs are the bytes 0x83 (up), 0x84 (left), 0x85
	// (down) and 0x86 (right). With a level font (FONT_GRAPHICS) those index
	// the font directly; with tomb4's own font TRNG's string conversion turns
	// them into tomb4's arrow codes 0x18..0x1B. PrintString does that for every
	// string of a TRNG game since log 760 (TrngStringForTomb4Font, text.cpp),
	// so nothing is done here.

	NGCinvPrintMicro(x, y, t.size, (uint8_t)(colour_override >= 0 ? colour_override : t.colour), t.align, text);
}

// render.cpp draw_text: the plugin's PrintText at (x, y) in micro units
// (thousandths of the screen, ConvertMicroUnits), `size` its FT byte.
static void NGCinvPrintMicro(int32_t x, int32_t y, int32_t size, uint8_t colour, int32_t align, const char *text) {
	const int32_t px = phd_winwidth * x / 1000;
	const int32_t py = (phd_winymax + 1) * y / 1000;
	const uint16_t flags = (uint16_t)(align & (FF_CENTER | FF_RJUSTIFY));
	// The plugin's FT byte goes to TRNG's size byte as it is (service 50);
	// FT_NO_BORDERS leaves the mark off an accented letter.
	PrintNoAccentMarksScope no_marks((size & NG_TEXT_SIZE_NO_BORDERS) != 0);
	if (size & 0x80) {
		// FT_SIZE_ATOMIC_CHAR, as Tomb_NextGeneration.dll draws it (log 730). The
		// plugin's PrintText is TRNG service 50 (0x10075483): it writes the FT byte
		// to the text-size flags (0x1054d37a) and calls PrintString; TRNG's glyph
		// transforms (width 0x100cd224, height 0x100cd337) then turn every glyph's
		// width and height into
		//     0x10 LITTLE_ALWAYS:  w * Lw          h * Lh
		//     0x80 ATOMIC:         w * Lw * 0.6    h * Lh
		// with (Lw, Lh) set when the level's font is set up (0x100b136e): (1.0, 0.5)
		// for tomb4's own font, and for a level with an NG font (FONT_GRAPHICS)
		// (0.8, 0.5) - the first of four rows chosen by the font block's settings
		// word, read since log 980 (NGFontLittleWidth / Height; trng_font.h).
		// Identical in the three DLL builds the installed ClassicInventory games
		// ship.
		//
		// So a description is 0.6 of the normal width and half the normal height
		// in ABC and Kitten (tomb4's font). Until this log it was drawn from the NG
		// font's third row as an absolute size, which in Kitten came out as wide
		// as normal text - too wide for the screen, and squeezed to fit.
		const float lw = NGFontLittleWidth();
		const float lh = NGFontLittleHeight();
		const float aw = ((float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width) * NGMenuSizeScaleW() * lw * 0.6f;
		const float ah = ((float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height) * NGMenuSizeScaleH() * lh;
		PrintStringScaled(px, py, colour, text, flags, aw, ah);
	} else if (size & 0x10) {
		// FT_LITTLE_ALWAYS: 0.73x, measured on the reference frames (see above).
		// NOT what the DLL's arithmetic gives for tomb4's font - full width, half
		// height (the ATOMIC comment above). The measurement was made on two
		// captures of the original ABC inventory and is kept; one of the two
		// readings is wrong, and a capture of the original settles both.
		const float small_w = ((float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width) * NG_CINV_SMALL_TEXT_SCALE * NGMenuSizeScaleW();
		const float small_h = ((float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height) * NG_CINV_SMALL_TEXT_SCALE * NGMenuSizeScaleH();
		PrintStringScaled(px, py, colour, text, flags, small_w, small_h);
	} else {
		PrintString(px, py, colour, (char *)text, flags);
	}
}

// DebugState::start / update (log 945): "Debug Mode" in yellow at (50, 100) and,
// 40 apart from 150 down, twenty small white lines (FT_SIZE_ATOMIC_CHAR) of which
// fourteen are filled - the live values with the keys the plugin names for them.
// Numbers as std::ostream prints a float (%g).
static void NGCinvDrawDebugText() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	const int16_t invitem = cinv_dbg_invitem;
	if (!cfg || invitem < 0 || invitem >= NUM_INVOBJ) return;
	char line[14][192];
	int32_t n = 0;

	// The lighting location (state.cpp DebugState): where the ring is lit from - the
	// level's CUST_CINV_LIGHTING over the default spot (log 958) -, else Lara's room
	// and position with radius 0.
	int32_t lr = 0, lx = 0, ly = 0, lz = 0, lrad = 0;
	if (!NGCinvLightingLocation(&lr, &lx, &ly, &lz, &lrad) && lara_item) {
		lr = lara_item->room_number;
		lx = lara_item->pos.x_pos; ly = lara_item->pos.y_pos; lz = lara_item->pos.z_pos;
		lrad = 0;
	}
	snprintf(line[n++], sizeof(line[0]), "Lighting Location: Room=%d, X=%d, Y=%d, Z=%d, Radius=%d", lr, lx, ly, lz, lrad);

	const float *cam = cinv_dbg_cam;
	snprintf(line[n++], sizeof(line[0]), "Camera Pos: X=%g (Left/Right), Y=%g (Home/PgUp), Z=%g (Up/Down)",
	         (double)((float)cfg->cam_pos_open_x + cam[CINV_DBG_CAM_PX]), (double)((float)cfg->cam_pos_open_y + cam[CINV_DBG_CAM_PY]),
	         (double)((float)cfg->cam_pos_open_z + cam[CINV_DBG_CAM_PZ]));
	snprintf(line[n++], sizeof(line[0]), "Camera Tgt: X=%g (Ctrl+Left/Right), Y=%g (Ctrl+Home/PgUp)",
	         (double)((float)cfg->cam_tgt_open_x + cam[CINV_DBG_CAM_TX]), (double)((float)cfg->cam_tgt_open_y + cam[CINV_DBG_CAM_TY]));
	snprintf(line[n++], sizeof(line[0]), "Camera FOV: %g (Ins/Del)", (double)((float)cfg->camera_fov + cam[CINV_DBG_CAM_FOV]));
	snprintf(line[n++], sizeof(line[0]), "Ring Radius: %g (End/PgDn)", (double)((float)cfg->ring_radius + cinv_dbg_radius));
	snprintf(line[n++], sizeof(line[0]), "Item Base Size: %g (Z/X)", (double)((float)cfg->item_base_size + *NGCinvDebugBaseSizeEdit()));

	const char *name = InvObjectName(invitem);
	snprintf(line[n++], sizeof(line[0]), "Item Name: %s", name ? name : "");

	// The model: its slot and mesh mask, `min(INT16_MAX, mesh_mask)` and its 15 bits.
	NGCinvModel model;
	NGCinvResolveModel(invitem, invitem == cinv_act_invitem ? NG_CINV_MODEL_ACTIVE : NG_CINV_MODEL_IDLE, &model);
	const int32_t slot = model.slot;
	const uint32_t mask = model.mesh_mask;
	const int32_t mask16 = mask >= 32767u ? 32767 : (int32_t)mask;
	char bits[16];
	for (int32_t b = 0; b < 15; b++) bits[b] = (mask16 & (1 << (14 - b))) ? '1' : '0';
	bits[15] = '\0';
	snprintf(line[n++], sizeof(line[0]), "Item Model: Slot=%d, Mesh-Mask=%d (%s)", slot, mask16, bits);

	static const char *const DISPLAY_NAMES[] = { "", "Idle", "Active", "Context", "Examine", "Pickup" };
	snprintf(line[n++], sizeof(line[0]), "Item Display: %s",
	         (cinv_dbg_type >= 1 && cinv_dbg_type <= 5) ? DISPLAY_NAMES[cinv_dbg_type] : "");

	// ItemDisplay: the item's display as it stands - the ring's items on their IDLE
	// one, the item that is out on the values it is drawn with.
	NGCinvDisplay d;
	if (cinv_dbg_type == NG_CINV_DISPLAY_IDLE || invitem != cinv_act_invitem) {
		NGCinvResolveDisplay(invitem, cinv_dbg_type, &d);
	} else {
		d.pos_x = cinv_disp[CD_PX]; d.pos_y = cinv_disp[CD_PY]; d.pos_z = cinv_disp[CD_PZ];
		d.orient_x = cinv_disp[CD_OX]; d.orient_y = cinv_disp[CD_OY]; d.orient_z = cinv_disp[CD_OZ];
		d.tilt = cinv_disp[CD_TILT];
		d.scale = cinv_disp[CD_SCALE];
		if (cinv_dbg_type == NG_CINV_DISPLAY_EXAMINE && cinv_examine_script_rot) {
			// Drawn with the level's Examine= rotation: show the display's own.
			NGCinvDisplay ex;
			NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_EXAMINE, &ex);
			d.orient_x = ex.orient_x; d.orient_y = ex.orient_y; d.orient_z = ex.orient_z;
		}
	}
	snprintf(line[n++], sizeof(line[0]), "Item Pos: X=%g (A/D), Y=%g (Q/E), Z=%g (W/S)",
	         (double)d.pos_x, (double)d.pos_y, (double)d.pos_z);
	snprintf(line[n++], sizeof(line[0]), "Item Orient: X=%g (Ctrl+W/S), Y=%g (Ctrl+A/D), Z=%g (Ctrl+Q/E)",
	         (double)d.orient_x, (double)d.orient_y, (double)d.orient_z);
	snprintf(line[n++], sizeof(line[0]), "Item Tilt: %g (R/F)", (double)d.tilt);
	snprintf(line[n++], sizeof(line[0]), "Item Scale: %d (T/G)", (int32_t)lroundf(d.scale * 100.0f));

	int32_t ring = 0, sort = 0, rank = 0;
	NGCinvRingPlacement(invitem, &ring, &sort, &rank);
	snprintf(line[n++], sizeof(line[0]), "Item Sort Index: %d", sort);

	NGCinvPrintMicro(50, 100, 0, 8 /* FC_YELLOW */, 0, "Debug Mode");
	for (int32_t i = 0; i < n; i++) {
		NGCinvPrintMicro(50, 150 + 40 * i, 0x80 /* FT_SIZE_ATOMIC_CHAR */, 2 /* FC_WHITE */, 0, line[i]);
	}
}

// The action menu's lines, where the plugin puts them (ACTION_MENU and
// ACTION_MENU_HIGHLIGHT, by default from 60% of the screen height downward, 7%
// apart) instead of the stock menu's mid-screen block, which sat on top of an
// item that is out. Returns false when the ring is not the active UI.
bool NGCinvPrintActionMenu(int32_t count, int32_t highlighted, const char *const *texts) {
	if (!NGCinvActive() || T4P_GETENV("T4P_DEBUG_CINV_OFF")) return false;
	NGCinvTextBegin();
	for (int32_t i = 0; i < count; i++) {
		NGCinvPrintSlot(i == highlighted ? NG_CINV_TEXT_ACTION_MENU_HIGHLIGHT : NG_CINV_TEXT_ACTION_MENU, texts[i]);
	}
	return true;
}

// The examine view's texts (ExamineState::start): which string sits in which slot
// is setup.cpp's - setup_EXAMINE2: ExamineData(201, -, 202) -> slots 1 and 3,
// setup_EXAMINE3: ExamineData(-, 203, -) -> slot 2; by default at 10%, 40% and 70%
// of the screen height (measured on the original to within a few pixels: the
// reference capture of ABC's diary has its two blocks at 10.3% and 71.4%).
//
// The level's CUST_CINV_EXAMINE record (log 901) replaces a slot's text with the
// string it names - any item, the three EXAMINE items included; a slot it leaves
// negative keeps the item's own. A string that comes out empty shows nothing in
// its slot, as add_text is never called for it.
static void NGCinvDrawExamineText(int16_t invitem) {
	NGCinvTextBegin();
	const char *text[3] = { nullptr, nullptr, nullptr };
	int32_t colour[3] = { -1, -1, -1 };
	if (invitem == INV_EXAMINE2_ITEM) {
		text[0] = GetFixedStringForTextID(TXT_RULES1);
		text[2] = GetFixedStringForTextID(TXT_RULES2);
	} else if (invitem == INV_EXAMINE3_ITEM) {
		text[1] = GetFixedStringForTextID(TXT_PETEPOO);
		colour[1] = 8;
	}
	for (int32_t k = 0; k < 3; k++) {
		const int32_t idx = NGCinvExamineTextIndex(invitem, k + 1);
		if (idx >= 0) {
			text[k] = NGCinvScriptString(idx);
			colour[k] = -1;
		}
		if (text[k]) {
			NGCinvPrintSlot(NG_CINV_TEXT_EXAMINE_1 + k, text[k], colour[k]);
		}
	}
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int16_t traced = -1;
		if (traced != invitem) {
			traced = invitem;
			fprintf(stderr, "CINV_EXAMINE_TEXT: invitem=%d [1] \"%s\" [2] \"%s\" [3] \"%s\"\n", (int32_t)invitem,
			        text[0] ? text[0] : "", text[1] ? text[1] : "", text[2] ? text[2] : "");
			fflush(stderr);
		}
	}
}

// Ring title (top) + selected item name (bottom) + the plugin's quantity and
// ammo-type elements. Shared by the arc and 3D draws.
static void NGCinvDrawRingText() {
	static const char *DEFAULT_RING_NAMES[NG_CINV_MAX_RING_ID + 1] = {
		"", "Options", "Documents", "Inventory", "Weapons", "Items",
		"Misc 1", "Misc 2", "Misc 3", "Misc 4", "Misc 5"
	};
	// While an item moves out or back the plugin shows no text and no bar at all
	// (ItemActivateState::start and ItemCancelState::start both clear_hud).
	if (cinv_act_phase == CINV_ACT_ACTIVATING || cinv_act_phase == CINV_ACT_CANCELLING) {
		return;
	}
	// RingChangeState(FADE) of a cheat: clear_hud until IdleState starts again.
	if (cinv_cheat_phase != 0) {
		return;
	}
	// OpeningState, RingChangeState (Up / Down) and ClosingState start with clear_hud in all
	// five builds (1.2.0.1 0x10058430); IdleState::start brings the texts back. Until log
	// 1263 the port showed the next ones while the ring was still on its way.
	if (cinv_closing || cinv_rc_phase != 0 || cinv_open_frame <= NGCinvOpenTotal()) {
		return;
	}
	if (cinv_stats_on) {
		// The builds the installed games ship (checked in Louvre's, 2020:
		// DLL 0x100142e1 and 0x10015667) call tomb4's own DoStatScreen here;
		// the plugin's own eleven-row screen of the cached source is in none
		// of them.
		DisplayGameStats();
		return;
	}
	if (cinv_opt_on) {
		NGCinvOptionsFrame();
		return;
	}
	if (cinv_act_phase == CINV_ACT_ACTIVE && cinv_act_after == CINV_AFTER_MAP && cinv_act_invitem >= 0) {
		// MapState: the item's name; the active marker's action and, with more
		// than one marker, the two arrows (update_map_marker).
		NGCinvTextBegin();
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_ACTIVE, InvObjectName(cinv_act_invitem));
		const NGCinvMapState *ms = NGCinvMapStateOf(cinv_act_invitem);
		const NGCinvMap *m = NGCinvItemMap(cinv_act_invitem);
		if (ms && m && ms->marker_active) {
			const char *text = NGCinvListActionName(cinv_act_invitem, NGCinvMapMarkerEntry(ms->marker));
			if (text) NGCinvPrintSlot(NG_CINV_TEXT_SPECIAL_ACTION, text);
			if (m->marker_count > 1) {
				NGCinvPrintSlot(NG_CINV_TEXT_NAV_LEFT, "\x84");
				NGCinvPrintSlot(NG_CINV_TEXT_NAV_RIGHT, "\x86");
			}
		}
		return;
	}
	if (cinv_act_phase == CINV_ACT_ACTIVE && cinv_act_after == CINV_AFTER_PASSPORT && cinv_act_invitem >= 0) {
		// PassportState::update: the item's name, the page's action and the
		// arrows that say which way a page can be turned. Nothing while it closes.
		if (cinv_pp_closing || cinv_pp_text_page < 1) return;
		int32_t types[NG_CINV_ACTION_TYPE_COUNT];
		const int32_t count = NGCinvNewItemActions(cinv_act_invitem, types, NG_CINV_ACTION_TYPE_COUNT);
		NGCinvTextBegin();
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_ACTIVE, InvObjectName(cinv_act_invitem));
		if (cinv_pp_text_page <= count) {
			const int32_t action = types[cinv_pp_text_page - 1];
			const char *text = NGCinvActionName(cinv_act_invitem, action);
			if (!text) {
				text = GetFixedStringForTextID(action == NG_CINV_ACTION_LOAD_GAME ? TXT_LOAD_GAME
				                               : action == NG_CINV_ACTION_SAVE_GAME ? TXT_SAVE_GAME : TXT_Exit_to_Title);
			}
			NGCinvPrintSlot(NG_CINV_TEXT_SPECIAL_ACTION, text);
		}
		if (cinv_pp_text_page > 1) NGCinvPrintSlot(NG_CINV_TEXT_NAV_LEFT, "\x84");
		if (cinv_pp_text_page < 3) NGCinvPrintSlot(NG_CINV_TEXT_NAV_RIGHT, "\x86");
		return;
	}
	if (cinv_ctx_phase != CINV_CTX_NONE) {
		// The context ring (AmmoContextState::start / ComboContextState::start):
		// the name of the item that is out, "Choose ammo" / "Combine with", and the
		// selected context item's name and count - an ammunition's count always,
		// another item's only above 1. A ring change shows no text (clear_hud).
		if (cinv_ctx_phase != CINV_CTX_BROWSE && cinv_ctx_phase != CINV_CTX_PICK) return;
		if (cinv_act_invitem < 0 || cinv_ctx_sel < 0 || cinv_ctx_sel >= cinv_ctx_count) return;
		// (While the ring turns: the item that was in front, as below.)
		const int32_t ctx_item = cinv_ctx_items[(cinv_ctx_sel + (cinv_ctx_anim > 0.0f ? cinv_ctx_count - 1 : cinv_ctx_anim < 0.0f ? 1 : 0)) % cinv_ctx_count];
		char ctx_qty[64];
		NGCinvFormatQty(ctx_qty, sizeof(ctx_qty), NGCinvItemCount(ctx_item), cinv_ctx_kind == CINV_CTX_AMMO);
		NGCinvTextBegin();
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_ACTIVE, InvObjectName(cinv_act_invitem));
		const char *ctx_line = NGCinvActionContext(cinv_act_invitem, cinv_ctx_kind == CINV_CTX_AMMO ? NG_CINV_ACTION_CHOOSE_AMMO : NG_CINV_ACTION_COMBINE);
		NGCinvPrintSlot(NG_CINV_TEXT_CONTEXT_ACTION,
		                ctx_line ? ctx_line : GetFixedStringForTextID(cinv_ctx_kind == CINV_CTX_AMMO ? TXT_CHOOSE_AMMO : TXT_COMBINE_WITH));
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_IDLE, InvObjectName(ctx_item));
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_QTY_IDLE, ctx_qty);
		return;
	}
	const bool item_out = cinv_menu_mode || cinv_act_phase == CINV_ACT_ACTIVE;

	int32_t sel = cinv_ring_pos[cinv_active_ring];
	if (sel < 0) sel = 0;
	if (sel >= cinv_count) sel = cinv_count - 1;
	// RingRotateState changes the item, and with it the texts and bars, when the turn is
	// over: until then they are those of the item that was in front (log 1263).
	if (cinv_anim > 0.0f) sel = (sel + cinv_count - 1) % cinv_count;
	else if (cinv_anim < 0.0f) sel = (sel + 1) % cinv_count;
	const int32_t invitem = cinv_entries[sel].invitem;
	const char *item_name = InvObjectName(invitem);

	// Health bar over the medipacks (upper left) and the level's own health items, the
	// air bar over those that change the air. The plugin draws the engine's own bars
	// whenever one is the front item - browsing and action menu alike (state.cpp:374/1085
	// add_health_bar -> draw_bars; CUST_CINV_HEALTH: log 1259). Deliberately NOT behind
	// the stock ring's tomb4.hpbar_inv option: the plugin draws unconditionally.
	bool health_bar = false, air_bar = false;
	NGCinvHealthBars(invitem, &health_bar, &air_bar);
	if (health_bar)
		S_DrawHealthBar(lara_item->hit_points / 10);
	if (air_bar)
		S_DrawAirBar(lara.air > 0 ? 100 * lara.air / NGFlepExePatches()->lara_air_max : 0);

	// The count is NOT part of the name label: the plugin's ITEM_NAME templates
	// are the bare "%name", and the number is its own ITEM_QTY text element
	// (micro-units (650,750), right-aligned, small) - both reference frames
	// show exactly that. A weapon shows its LOADED ammo's name (ITEM_AMMO, the
	// "Coal Ammo" line) and count (forced, so "0" still shows); other items
	// show their own count only above 1; unlimited prints "Unlimited".
	const int32_t ammo_invitem = NGCinvLoadedAmmoInvItem(invitem);
	const char *ammo_name = NULL;
	if (ammo_invitem >= 0) {
		ammo_name = InvObjectName(ammo_invitem);
	}
	char qty_text[64];
	NGCinvFormatQty(qty_text, sizeof(qty_text),
	                NGCinvItemCount(ammo_invitem >= 0 ? ammo_invitem : invitem),
	                ammo_invitem >= 0);

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		// The drawn ring texts, logged once per change.
		static char dbg_last[128] = "";
		char dbg_now[128];
		snprintf(dbg_now, sizeof(dbg_now), "%s|%s|%s",
		         item_name ? item_name : "", ammo_name ? ammo_name : "", qty_text);
		if (strcmp(dbg_last, dbg_now) != 0) {
			strncpy(dbg_last, dbg_now, sizeof(dbg_last) - 1);
			fprintf(stderr, "CINV_LABEL: sel=%d obj=%d name='%s' ammo='%s' qty='%s'\n", sel,
			        inventry_objects_list[invitem].object_number,
			        item_name ? item_name : "", ammo_name ? ammo_name : "", qty_text);
			fflush(stderr);
		}
	}

	// Top line. Browsing a ring shows the ring's name ("Inventory", "Weapons", ...);
	// once an item is out the original shows the ITEM's name there instead (e.g.
	// "Lucille - Coal Shooter"), with its ammo, description and count beneath
	// (ItemActiveState::start adds them in that order).
	//
	// Every position, size and colour comes from the level's text slots
	// (NGCinvPrintSlot): by default the title at 10% of the screen height, the
	// idle item name at 90% with the ammo name and the description under it, the
	// count at (65%, 75%) right-aligned.
	const char *desc = NGCinvItemDescription(invitem);
	const bool menu_texts = item_out && item_name;
	NGCinvTextBegin();
	if (menu_texts) {
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_ACTIVE, item_name);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_AMMO_ACTIVE, ammo_name);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_DESC_ACTIVE, desc);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_QTY_ACTIVE, qty_text);
	} else {
		const char *own_ring_name = NGCinvRingName(cinv_active_ring);
		NGCinvPrintSlot(NG_CINV_TEXT_RING_NAME,
		                own_ring_name ? own_ring_name
		                : (cinv_active_ring >= 1 && cinv_active_ring <= NG_CINV_MAX_RING_ID)
		                    ? DEFAULT_RING_NAMES[cinv_active_ring] : "Inventory");
	}

	// The navigation arrows (IdleState::start, "add text for navigation"): font
	// glyph 0x83 in the two upper corners while a ring lies ABOVE this one (the
	// plugin's `next`, which Up goes to), glyph 0x85 in the two lower corners
	// while one lies BELOW (`prev`, Down). Rings without items are not linked
	// (build_inventory), which is what NGCinvAdjacentRing skips. Only while
	// browsing: a ring change, an item that is out and the context ring show
	// none (clear_hud). Seen in a frame of the original Another Bloody
	// Christmas: a down arrow in each lower corner of the Inventory ring, with
	// Load and Save on the Options ring below (log 759).
	if (!item_out && cinv_rc_phase == 0) {
		const NGCinvConfig *nav_cfg = NGCinvCurrent();
		if (nav_cfg && NGCinvAdjacentRing(nav_cfg, cinv_active_ring, 1) != cinv_active_ring) {
			NGCinvPrintSlot(NG_CINV_TEXT_NAV_UP_LEFT, "\x83");
			NGCinvPrintSlot(NG_CINV_TEXT_NAV_UP_RIGHT, "\x83");
		}
		if (nav_cfg && NGCinvAdjacentRing(nav_cfg, cinv_active_ring, -1) != cinv_active_ring) {
			NGCinvPrintSlot(NG_CINV_TEXT_NAV_DOWN_LEFT, "\x85");
			NGCinvPrintSlot(NG_CINV_TEXT_NAV_DOWN_RIGHT, "\x85");
		}
	}

	// Bottom lines while browsing (IdleState::start's order: name, count, ammo
	// name, description). With an item out the bottom belongs to the action menu.
	if (!item_out && item_name) {
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_NAME_IDLE, item_name);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_QTY_IDLE, qty_text);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_AMMO_IDLE, ammo_name);
		NGCinvPrintSlot(NG_CINV_TEXT_ITEM_DESC_IDLE, desc);
	}
}

// ---------------------------------------------------------------------------
// ClassicInventory GEOMETRY, transcribed from the plugin's own source
// (resources/trng_plugin_classicinventory_src). This used to be calibrated by
// eye against reference stills; these are the plugin's actual numbers.
//
// camera.cpp `InventoryCameraSystem::update`:
//
//   eye    = (pos.x, pos.y, pos.z + ring_radius)
//   target = (tgt.x, tgt.y,          ring_radius)     <- tgt.z is IGNORED
//
// Those two `+ ring_radius` terms are what an earlier transcription missed: the
// eye sits pos.z in front of the ring's NEAR RIM and looks at that rim's plane,
// not at the ring centre. Without them the eye lands INSIDE the ring (ABC:
// z=700 against a radius of 800), which is why the camera had to be re-derived
// empirically (log 286) and why every item then came out far too large - the
// empirical eye ended up ~2x closer to the front item than the real one. Our
// phd_LookAt is that same code (phd_GetVectorAngles -> phd_GenerateW2V), so the
// eye/target transcribe directly.
//
// The eye is ABOVE the ring plane looking slightly DOWN (TR +Y is down, so the
// default eye y = -210 is 210 above it, aimed at -70). Do not "correct" that
// sign: the ring is a horizontal carousel, and the shallow downward look is what
// presents each item's upper face - it is what makes the compass dial readable.
// Mirroring Y (tried 2026-08-19 to move the examined diary down, log 366) shows
// the ring from BELOW and hides the dial, which is how it was noticed.
//
// `radius` is the ring's radius of this frame: the eye keeps its distance from the near
// rim while the ring opens, closes and changes. `way` is how far the camera is on its way
// from the closed view (0) to the open one (1): inventory.cpp open_camera / close_camera,
// seven Motions over inventory_open_frames that OpeningState and ClosingState start with
// the ring's own, in all five builds (1.2.0.1 0x1000bd10 / 0x1000bfc0) - by default the
// camera comes down from 2000 above the ring. Until log 1263 it stood in the open view
// all the time, at the full radius.
static void NGCinvCameraGeometry(const NGCinvConfig *cfg, int32_t radius, float way,
                                 int32_t *ex, int32_t *ey, int32_t *ez,
                                 int32_t *tx, int32_t *ty, int32_t *tz) {
	// CameraView is the view plus what the debug view changed (log 945).
	const auto at = [way](int32_t closed, int32_t open, float edit) -> int32_t {
		return (int32_t)lroundf((float)closed + (float)(open - closed) * way + edit);
	};
	*ex = at(cfg->cam_pos_closed_x, cfg->cam_pos_open_x, cinv_dbg_cam[CINV_DBG_CAM_PX]);
	*ey = at(cfg->cam_pos_closed_y, cfg->cam_pos_open_y, cinv_dbg_cam[CINV_DBG_CAM_PY]);
	*ez = at(cfg->cam_pos_closed_z, cfg->cam_pos_open_z, cinv_dbg_cam[CINV_DBG_CAM_PZ]) + radius;
	*tx = at(cfg->cam_tgt_closed_x, cfg->cam_tgt_open_x, cinv_dbg_cam[CINV_DBG_CAM_TX]);
	*ty = at(cfg->cam_tgt_closed_y, cfg->cam_tgt_open_y, cinv_dbg_cam[CINV_DBG_CAM_TY]);
	*tz = radius;

	if (const char *c = T4P_GETENV("T4P_DEBUG_CINV_CAM")) {
		sscanf(c, "%d,%d,%d,%d,%d,%d", ex, ey, ez, tx, ty, tz);   // calibration escape hatch
	}
}

// FOV. The plugin has its own widescreen formula (camera.cpp, credited there to
// JoeyQuint): the configured FOV is the 4:3 value, widened by the screen ratio
// (4:3 -> 80, 16:9 -> 93) and handed to AlterFOV as `fov * 192`.
//
// **But in Another Bloody Christmas the call never lands.** Its build of
// Plugin_AutomaticFov has a caller filter which REJECTS AlterFOV calls made from
// inside Plugin_ClassicInventory.dll until flipeffect 5 lets them through (6
// refuses them again; NGAutomaticFovRefusesRing, trng_automaticfov.h) - so the
// ring is seen at whatever FOV the GAME is using, not the ring's own, which is why
// its inventory items are ~1.37x larger than the plugin's own formula predicts
// (measured on the compass at the ring front against a capture of the original).
//
// Our previous note that saving and restoring the FOV around the inventory was
// "strictly stronger than the DLL's caller filter" was wrong: restoring it
// afterwards is not the same as never applying it.
// The filter is keyed on the code of the plugin's DLL in the game folder, not on a
// `Plugin=` record. Louvre Galleries declares the plugin without the DLL: since log
// 1119 its ring takes its own FOV here, as shipped (the port's ruling).
// **TRBiohazard's build has no such filter** (log 1264; from log 493 to 1263 the port
// refused the call there too): its ring, of build 1.1.0.0, asks for the plain 80
// degrees without the widescreen formula, across the window's width - while the game
// behind it is held at 98.1. So at 16:9 ring and examined note are 1.37x larger than
// the port drew them, which is the 4/3 log 493 measured against a walkthrough (the
// note 16.9 x 29.8 % of the picture; 17.0 x 30.0 % at 80 degrees across the width)
// and could not explain.
//
// The `fov * 192` below goes to the EXE's AlterFOV in the original (0x48D660; both
// shipped builds this branch serves, 1.2.0.1 and 1.1.1.0, log 1120), and which
// convention that is depends on the game's exe (log 1120):
// * FLEP's "TR2Main widescreen" (the sixteen Beyond the Basics games, Monkey King,
//   The Cursed Conundrum, Cleopatra, Kitten, Louvre): the angle is measured
//   against height * 320 / 240 - the port's own AlterFOV.
// * TRNG's AlterFOV without it (Shadow of Darkness, the Monastery; patch 0x67):
//   the angle is measured across the window's WIDTH - AlterFOVVanillaHorizontal(),
//   as for Plugin_AutomaticFov's hold. Until log 1119 this went through AlterFOV
//   too, which drew these rings 1.33x too small at 16:9 (the same at 4:3).
// At 4:3 the two agree, and there the port's Shadow of Darkness ring matched a
// frame of the original on Windows to 0.2 % of the screen height: the
// yellow item at (-0.253, -0.013) H from the centre, the original's (-0.252,
// -0.014). (The note that stood here - "calibrated in play against a reference
// capture, logs 366-371" - was about Another Bloody Christmas, whose ring never
// takes this branch since log 368.)
static bool NGCinvApplyFov(const NGCinvConfig *cfg, float way, int16_t *saved_fov) {
	// CameraView::fov, with what the debug view changed (log 945). The plugin skips
	// AlterFOV only at exactly 0 and would hand it a negative angle; here anything
	// not above 0 keeps the game's FOV. The closed view's is always the default 80: the
	// record's goes to the open view (log 1263).
	const float closed_fov = 80.0f;
	float fov_deg = closed_fov + ((float)cfg->camera_fov - closed_fov) * way + cinv_dbg_cam[CINV_DBG_CAM_FOV];
	if (const char *f = T4P_GETENV("T4P_DEBUG_CINV_FOV")) {
		fov_deg = (float)atoi(f);
	} else if (NGAutomaticFovRefusesRing()) {
		return false;   // filtered out in the original; keep the gameplay FOV
	}
	if (fov_deg <= 0.0f || phd_winheight <= 0) {
		return false;
	}

	*saved_fov = CurrentFov;
	const float ratio = (float)phd_winwidth / (float)phd_winheight;
	// Build 1.1.0.0 (TRBiohazard) has no widescreen formula yet: the angle itself, rounded
	// (0x10003760 .. 0x10003816, degrees_to_tr4_angle 0x10008c50).
	const int16_t angle = NGCinvPluginHasOldActionRecord()
	                          ? (int16_t)lroundf(fov_deg * 65536.0f / 360.0f)
	                          : (int16_t)((int32_t)(((ratio * 30.0f) + 40.0f) * (fov_deg / 80.0f)) * 192);
	if (NGFlepExePatches()->tr2main_widescreen) {
		AlterFOV(angle);
	} else {
		AlterFOVVanillaHorizontal(angle);
	}
	return true;
}

// The plugin's built-in per-item scale defaults (setup.cpp): the load/save
// books draw at 0.25, pistols and uzis at 0.8, every waterskin at 0.5, and
// everything else at 1.0. Our own code used to cap "book" items at 30% by hand
// for exactly the reason the plugin uses 0.25 - take the plugin's numbers
// instead. A level's own CUST_CINV_ITEM_DISPLAY scale still overrides this.
static int32_t NGCinvPluginItemScalePct(int16_t object_number) {
	if (object_number >= MEMCARD_LOAD_INV_ITEM && object_number <= PC_SAVE_INV_ITEM) {
		return 25;
	}
	if (object_number == PISTOLS_ITEM || object_number == UZI_ITEM) {
		return 80;
	}
	if (object_number >= WATERSKIN1_EMPTY && object_number <= WATERSKIN2_5) {
		return 50;
	}
	return 100;
}

// True 3D ring (Phase 4): items placed in world space around a wheel and drawn
// with the normal perspective renderer (phd_PutPolygons), so they genuinely
// shrink with depth — the faithful ClassicInventory look. Camera/geometry default
// to the plugin's config; env vars tune them for calibration.
void NGCinvDrawRing3D() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	// ExamineState: the ring fades out (inventory::fade_out_ring, a quarter of
	// item_activate_frames - three frames by default) and the examined item is drawn
	// after it, at the ring's front, unfaded (its alpha_enabled is off); on the way
	// back the ring fades in again (log 956 - until then it was not drawn at all).
	const bool examining = (cinv_act_phase == CINV_ACT_EXAMINE && cinv_act_invitem >= 0);
	if (!cfg || (cinv_count == 0 && !examining)) {
		// Nothing to draw - but the close is counted further down this
		// routine, and S_CallInventory2 leaves only once NGCinvCloseState()
		// says the collapse is over. With an empty ring that count never
		// moved, so Exit left the player in a blank inventory for good
		// (log 720). There is nothing to collapse: finish at once.
		if (cinv_want_close) {
			cinv_want_close = 0;
			cinv_act_phase = CINV_ACT_NONE;
			NGCinvBeginClose();
		}
		if (cinv_closing)
			cinv_close_frame = NGCinvOpenTotal() + 1;
		return;
	}

	int32_t sel = cinv_ring_pos[cinv_active_ring];
	if (sel < 0) sel = 0;
	if (sel >= cinv_count) sel = cinv_count - 1;

	// Flush the backdrop that S_DisplayMonoScreen queued into the sort list as its
	// own layer, then clear depth, so the 3D item meshes (opaque buckets, flushed
	// by S_OutputPolyList next) draw ON TOP of it instead of being painted over.
	AddBGFXDrawCommand(false, false);   // flush any pending unsorted bucket
	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);             // flush the backdrop quad
	AddBGFXDrawCommand(false, true);   // depth-only clear so items float over the backdrop
	InitialiseSortList();

	// Camera (default = plugin open view; tunable). Note TR Y is DOWN.
	int32_t radius = cfg->ring_radius;
	int32_t basesize = cfg->item_base_size;
	if (const char *r = T4P_GETENV("T4P_DEBUG_CINV_R")) radius = atoi(r);
	if (const char *s = T4P_GETENV("T4P_DEBUG_CINV_S")) basesize = atoi(s);
	// What the debug view changed (log 945): the drawn ring's radius - which the
	// camera follows - and the item base size. The item that is out behind the
	// context ring stays on its own ring, at that ring's radius.
	const int32_t own_ring_radius = radius;
	radius += (int32_t)lroundf(cinv_dbg_radius);
	basesize += (int32_t)lroundf(*NGCinvDebugBaseSizeEdit());

	// Opening/closing animation (ClassicInventory open_ring/close_ring): the radius
	// grows 0->full (open) or shrinks full->0 (close) while the whole wheel spins by
	// NG_CINV_OPEN_SPIN degrees, linearly over NG_CINV_OPEN_FRAMES. At progress 0
	// every item sits stacked at the centre; the close shrinks the radius back
	// while the wheel turns on the SAME way round (close_ring, below - not the
	// opening played backwards). `NGCinvClosing()` lets S_CallInventory2 finish the
	// exit once the collapse completes.
	int32_t open_total = NG_CINV_OPEN_FRAMES;
	if (const char *o = T4P_GETENV("T4P_DEBUG_CINV_OPEN")) open_total = atoi(o);
	float open_t;
	if (cinv_closing) {
		open_t = (open_total > 0) ? 1.0f - (float)cinv_close_frame / (float)open_total : 0.0f;
		if (open_t < 0.0f) open_t = 0.0f;
		if (cinv_close_frame <= open_total) cinv_close_frame++;
	} else {
		// First open frame: fire the swoosh here (in-loop) so it isn't flushed with
		// gameplay samples the way a pre-loop sound would be.
		if (cinv_open_frame == 0) { NGCinvPlayEventSound(1, NG_CINV_SFX_OPEN); if(T4P_GETENV("T4P_DEBUG_CINV"))fprintf(stderr,"CINV_SND: open swoosh\n"); }
		open_t = (open_total > 0) ? (float)cinv_open_frame / (float)open_total : 1.0f;
		if (open_t > 1.0f) open_t = 1.0f;
		if (cinv_open_frame <= open_total) cinv_open_frame++;
	}
	// During a ring change the radius drives the collapse (phase 1, full->0) then the
	// open (phase 2, 0->full) of the swapped ring, each over ring_change_frames, and
	// the wheel turns by ring_orient_opened.y in each half as close_ring / open_ring
	// turn it (all five shipped builds; log 960 - until then the port suppressed the
	// turn here, "a pitch, not a spin", on no evidence). close_ring runs the ring's
	// rotation from base + 180 down to base: the SAME way the open turns, so phase 1
	// goes 0 -> -180 and phase 2 continues +180 -> 0 (-180 and +180 are one pose).
	// The inventory's own close is the same close_ring (ClosingState, over
	// inventory_open_frames, all five builds), so it turns the same way: 0 -> -180.
	// Until log 961 the port ran the opening backwards here (0 -> +180).
	float open_spin_scale = cinv_closing ? -1.0f : 1.0f;
	if (cinv_rc_phase != 0) {
		const float rc_half_f = (float)NG_CINV_RING_CHANGE_FRAMES;
		open_t = (cinv_rc_phase == 1) ? (float)cinv_rc_frame / rc_half_f
		                              : 1.0f - (float)cinv_rc_frame / rc_half_f;
		open_spin_scale = (cinv_rc_phase == 1) ? -1.0f : 1.0f;
	}
	// The camera is on its way only while the inventory itself opens or closes; a ring
	// change leaves it in the open view.
	const float camera_way = cinv_rc_phase != 0 ? 1.0f : open_t;
	const int32_t eff_radius = (int32_t)lroundf((float)radius * open_t);

	// The plugin's camera (see NGCinvCameraGeometry): eye ring_radius+pos.z out,
	// looking at the near rim's plane. For ABC's defaults and radius 800 that is
	// eye=(0,-210,1500) target=(0,-70,800) - a ~11 degree downward look that puts
	// the near item low and the far item high, the reference's ellipse.
	int32_t ex, ey, ez, tx, ty, tz;
	NGCinvCameraGeometry(cfg, eff_radius, camera_way, &ex, &ey, &ez, &tx, &ty, &tz);

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t tc = 0;
		if (tc++ < 3) {
			fprintf(stderr, "CINV_3D: count=%d sel=%d cam=(%d,%d,%d)->(%d,%d,%d) radius=%d base=%d\n",
			        cinv_count, sel, ex, ey, ez, tx, ty, tz, radius, basesize);
			fflush(stderr);
		}
	}

	// Flat inventory lighting so phd_PutPolygons items aren't drawn dark.
	ResetLighting();
	ambientR = ambientG = ambientB = 170;
	pcbright = 0x808080;

	int16_t saved_fov = CurrentFov;
	const bool fov_changed = NGCinvApplyFov(cfg, camera_way, &saved_fov);

	// Ring change (Up / Down): CameraView::rotation.x runs from 0 to +-ring_change_pitch
	// while the old ring closes and from the opposite angle back to 0 while the next one
	// opens; InventoryCameraSystem adds it to the angle the camera LOOKS at (all five
	// builds; 1.2.0.1 0x10004758). So the eye stays where it is and the rings pass through
	// the picture - Up: the old one leaves below, the next comes from above, "as if the
	// rings are stacked". Until log 1263 the port turned the eye about the ring, which kept
	// both in the middle of the picture.
	float pitch_deg = 0.0f;
	if (cinv_rc_phase != 0) {
		const float left = (float)cinv_rc_frame / (float)NG_CINV_RING_CHANGE_FRAMES;   // of this half (log 960)
		pitch_deg = (float)cfg->ring_change_pitch * (float)cinv_rc_dir * (cinv_rc_phase == 1 ? 1.0f - left : -left);
	}

	// camera.cpp InventoryCameraSystem: "disable poison warp effect" - the ring does not
	// sway while Lara is poisoned, as the game's picture does (log 1259).
	const int16_t poisoned = lara.poisoned, dpoisoned = lara.dpoisoned;
	lara.poisoned = lara.dpoisoned = 0;
	phd_LookAt(ex, ey, ez, tx, ty, tz, 0);
	if (pitch_deg != 0.0f) {
		int16_t angles[2];
		phd_GetVectorAngles(tx - ex, ty - ey, tz - ez, angles);
		PHD_3DPOS view;
		view.x_pos = ex;
		view.y_pos = ey;
		view.z_pos = ez;
		view.x_rot = (int16_t)(angles[1] + NGCinvDeg2Tr(pitch_deg));
		view.y_rot = angles[0];
		view.z_rot = 0;
		phd_GenerateW2V(&view);
	}
	lara.poisoned = poisoned;
	lara.dpoisoned = dpoisoned;
	SetD3DViewMatrix();

	// Anchor the transform stack at the WORLD ORIGIN, which is where the ring is
	// centred - the plugin's own first line of business (render.cpp: "do all
	// transforms relative to world origin"). phd_GenerateW2V leaves the matrix's
	// translation holding the raw CAMERA POSITION (tomb4 subtracts it per vertex),
	// so without this every phd_TranslateRel below is measured from the eye
	// instead: each ring item ended up at the camera's own height rather than on
	// the ring plane, which is why the whole inventory sat ~10% of screen height
	// too high and why the compass dial - a near-horizontal face - was seen almost
	// edge-on instead of tilted toward the player.
	phd_TranslateAbs(0, 0, 0);

	// No room clip — items are placed manually, so give phd_PutPolygons the whole
	// window (as DrawLara/the inventory do; otherwise faces clip to a stale rect).
	phd_left = 0;
	phd_top = 0;
	phd_right = phd_winwidth;
	phd_bottom = phd_winheight;

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t pc = 0;
		if (pc++ < 3) {
			fprintf(stderr, "CINV_PROJ: CurrentFov=%d phd_persp=%d center=(%d,%d) fcenter=(%.1f,%.1f) win=(%d,%d)\n",
			        (int32_t)CurrentFov, phd_persp, phd_centerx, phd_centery,
			        (double)f_centerx, (double)f_centery, phd_winwidth, phd_winheight);
			fflush(stderr);
		}
	}

	const float sector = 360.0f / (float)(cinv_count > 0 ? cinv_count : 1);

	const float open_spin = (1.0f - open_t) * NG_CINV_OPEN_SPIN * open_spin_scale;
	// (Use/equip: the collapse starts from NGCinvTickActiveItem, once the item is
	// back on the ring.)
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t oc = 0;
		if (cinv_rc_phase != 0) {
			fprintf(stderr, "CINV_RC: loop=%d phase %d frame %d/%d t=%.2f eff_radius=%d turn=%.1f\n", cinv_loop_frame, cinv_rc_phase,
			        cinv_rc_frame, NG_CINV_RING_CHANGE_FRAMES, (double)open_t, (int32_t)((float)radius * open_t),
			        (double)((1.0f - open_t) * NG_CINV_OPEN_SPIN * open_spin_scale));
			fflush(stderr);
		}
		if (oc++ < 500) { fprintf(stderr, "CINV_OPEN: closing=%d frame=%d/%d t=%.2f eff_radius=%d spin=%.0f cam=(%d,%d,%d)->(%d,%d,%d) pitch=%.1f fov=%d\n", cinv_closing, cinv_closing?cinv_close_frame:cinv_open_frame, open_total, (double)open_t, eff_radius, (double)open_spin, ex, ey, ez, tx, ty, tz, (double)pitch_deg, (int32_t)CurrentFov); fflush(stderr); }
	}

	// Which ring is drawn. Normally the item's own; while CHOOSE AMMO / COMBINE is
	// up, the CONTEXT ring - and after it the item that is out, at the front of its
	// own ring (render.cpp draw_inventory: "draw all items on the active ring except
	// the active item which will be drawn separately - this will allow the active
	// item to be drawn even when its ring isn't active"). Both rings have the same
	// radius and put their selected item at the front, so the two share that spot:
	// the context item on its IDLE display, the item that is out on its CONTEXT one.
	const bool ctx_ring = !examining && cinv_ctx_show_ring && cinv_ctx_count > 0;
	const int32_t ring_n = ctx_ring ? cinv_ctx_count : cinv_count;
	const float ctx_sector = 360.0f / (float)(cinv_ctx_count > 0 ? cinv_ctx_count : 1);
	// While examining, the ring's items come first (render.cpp draw_inventory) and
	// the examined item last, as entry ring_n.
	const int32_t draw_count = (ctx_ring || examining) ? ring_n + 1 : ring_n;
	for (int32_t i = 0; i < draw_count; i++) {
		const bool ctx_entry = ctx_ring && i < ring_n;    // an item of the context ring
		const bool out_entry = ctx_ring && i == ring_n;   // the item that is out, behind it
		const bool exam_entry = examining && i == ring_n; // the examined item
		int16_t invitem = (exam_entry || out_entry) ? cinv_act_invitem
		                  : ctx_entry ? cinv_ctx_items[i] : cinv_entries[i].invitem;
		if (invitem < 0 || invitem >= NUM_INVOBJ) continue;
		if (examining && !exam_entry && invitem == cinv_act_invitem) continue;   // drawn as the examined item
		INVOBJ *objme = &inventry_objects_list[invitem];
		const bool is_sel = !examining && !out_entry && i == (ctx_entry ? cinv_ctx_sel : sel);
		const bool is_out = !ctx_entry && invitem == cinv_act_invitem;
		const bool is_pick = ctx_entry && cinv_pick_active && i == cinv_ctx_sel;

		// The ring's fade (RingChangeState FADE): every item but the one that is
		// out, whose alpha_enabled is off.
		const int32_t item_alpha = is_out ? 255 : (int32_t)floorf(cinv_ring_alpha + 0.5f);
		if (item_alpha <= 0) continue;

		// Selected item to the near side (toward the camera; our RotY is handed so
		// that -90 lands at +Z, the near edge). Animate the whole wheel by cinv_anim,
		// plus the open-spin so the ring twists into place as it spreads out.
		float item_angle = (exam_entry || out_entry) ? -90.0f
		                   : ctx_entry ? ((float)i - (float)cinv_ctx_sel + cinv_ctx_anim) * ctx_sector - 90.0f
		                   : ((float)i - (float)sel + cinv_anim) * sector - 90.0f + open_spin;

		phd_PushMatrix();                         // preserve the camera view (phd_LookAt set it)
		phd_RotY(NGCinvDeg2Tr(item_angle));       // around the ring axis
		phd_TranslateRel(out_entry ? (int32_t)((float)own_ring_radius * open_t) : eff_radius, 0, 0);   // out to the rim (grows during open)
		phd_RotY(NGCinvDeg2Tr(-90.0f));           // face outward

		// The item's display (render.cpp draw_ring_item + draw_item), in the
		// plugin's order: the tilt about the rim's X, the display position, the
		// spin, the orientation X-Y-Z, the scale. Until log 727 this ran spin, tilt,
		// plugin default orientation, position, then the level's orientation ON TOP
		// of the default - where the plugin has ONE orientation per display, the
		// level's record replacing the default field by field (Kitten gives its
		// small medipack orient.y 180 over the default -180: that came out as no
		// turn at all, the pack seen from behind).
		//
		// The item that is out (or moving out or back) takes the moving values;
		// every other item its IDLE display, and the selected one spins on it. The
		// compass spins like the rest: it used to be held still so its dial could be
		// read in the ring, a deviation that the active display makes unnecessary.
		const bool is_compass = (objme->object_number == COMPASS_ITEM);
		NGCinvDisplay disp;
		float spin_deg = 0.0f;
		int32_t item_anim_rel = 0, item_anim_frame = 0;
		if (is_pick) {
			// The picked context item, on its way to its CONTEXT display.
			NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_CONTEXT, &disp);
			disp.pos_x = cinv_pick[CD_PX]; disp.pos_y = cinv_pick[CD_PY]; disp.pos_z = cinv_pick[CD_PZ];
			disp.orient_x = cinv_pick[CD_OX]; disp.orient_y = cinv_pick[CD_OY]; disp.orient_z = cinv_pick[CD_OZ];
			disp.tilt = cinv_pick[CD_TILT];
			disp.scale = cinv_pick[CD_SCALE];
			spin_deg = cinv_pick[CD_SPIN];
		} else if (ctx_entry) {
			NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_IDLE, &disp);
			if (disp.spin) spin_deg = NGCinvContextSpinDegrees(i);
		} else if (is_out) {
			NGCinvResolveDisplay(invitem, cinv_act_display, &disp);   // for its "ignore anim" flags
			disp.pos_x = cinv_disp[CD_PX]; disp.pos_y = cinv_disp[CD_PY]; disp.pos_z = cinv_disp[CD_PZ];
			disp.orient_x = cinv_disp[CD_OX]; disp.orient_y = cinv_disp[CD_OY]; disp.orient_z = cinv_disp[CD_OZ];
			disp.tilt = cinv_disp[CD_TILT];
			disp.scale = cinv_disp[CD_SCALE];
			spin_deg = cinv_disp[CD_SPIN];
			if (cinv_ia_active) {
				item_anim_rel = cinv_ia_anim;
				item_anim_frame = (int32_t)floorf(cinv_ia_frame + 0.5f);
			}
		} else {
			NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_IDLE, &disp);
			// The selected item's spin; an item that lost the selection runs its spin
			// back to rest (log 959).
			if (disp.spin)
				spin_deg = (is_sel && cinv_dbg_on && cinv_dbg_back == CINV_DBG_BACK_IDLE) ? NGCinvDebugSpinDegrees()
				                                                                         : NGCinvItemSpinDegrees(invitem, is_sel);
			if (is_sel && invitem == cinv_sa_item) {
				item_anim_rel = cinv_sa_anim;
				item_anim_frame = (int32_t)floorf(cinv_sa_frame + 0.5f);
			}
		}
		if (is_compass) {
			// Tuning knobs kept from the calibration of logs 366-371.
			if (const char *t = T4P_GETENV("T4P_DEBUG_CINV_COMPASS_TILT")) disp.orient_x = (float)atoi(t);
			if (const char *y = T4P_GETENV("T4P_DEBUG_CINV_COMPASS_YAW")) disp.orient_y += (float)atoi(y);
		}

		if (disp.tilt != 0.0f) phd_RotX(NGCinvDeg2Tr(disp.tilt));
		if (disp.pos_x != 0.0f || disp.pos_y != 0.0f || disp.pos_z != 0.0f) {
			phd_TranslateRel((int32_t)floorf(disp.pos_x + 0.5f), (int32_t)floorf(disp.pos_y + 0.5f), (int32_t)floorf(disp.pos_z + 0.5f));
		}
		if (is_out && cinv_disp[CD_ROTX] != 0.0f) phd_RotX(NGCinvDeg2Tr(cinv_disp[CD_ROTX]));
		if ((spin_deg != 0.0f || is_sel) && T4P_GETENV("T4P_DEBUG_CINV_SPIN")) {
			// Every item drawn turned about its own axis, and the selected one (log 959).
			fprintf(stderr, "CINV_SPIN: loop=%d %s item %d%s spin %.1f\n", cinv_loop_frame, ctx_entry ? "context" : "ring",
			        (int32_t)invitem, is_sel ? " (selected)" : "", (double)spin_deg);
			fflush(stderr);
		}
		if (spin_deg != 0.0f) phd_RotY(NGCinvDeg2Tr(spin_deg));
		if (exam_entry && cinv_examine_script_rot) {
			// The level's own `Examine=` orientation - see NGCinvDrawExamine3D -
			// turned on by what the debug view changed in the EXAMINE orientation.
			phd_RotYXZ(objme->yrot, objme->xrot, objme->zrot);
			if (const float *e = NGCinvDebugDisplayEdit(invitem, NG_CINV_DISPLAY_EXAMINE)) {
				if (e[NG_CINV_DBG_OX] != 0.0f) phd_RotX(NGCinvDeg2Tr(e[NG_CINV_DBG_OX]));
				if (e[NG_CINV_DBG_OY] != 0.0f) phd_RotY(NGCinvDeg2Tr(e[NG_CINV_DBG_OY]));
				if (e[NG_CINV_DBG_OZ] != 0.0f) phd_RotZ(NGCinvDeg2Tr(e[NG_CINV_DBG_OZ]));
			}
		} else if (T4P_GETENV("T4P_DEBUG_CINV_SCRIPT_ROT")) {
			// The TR4 script's own inventory rotation instead of the plugin's
			// orientation, for comparison (the plugin uses it for PICKUP only).
			if (!is_compass) phd_RotYXZ(objme->yrot, objme->xrot, objme->zrot);
		} else {
			if (disp.orient_x != 0.0f) phd_RotX(NGCinvDeg2Tr(disp.orient_x));
			if (disp.orient_y != 0.0f) phd_RotY(NGCinvDeg2Tr(disp.orient_y));
			if (disp.orient_z != 0.0f) phd_RotZ(NGCinvDeg2Tr(disp.orient_z));
		}

		float scale_f = disp.scale;
		if (const char *bs = T4P_GETENV("T4P_DEBUG_CINV_BOOKSCALE")) {
			if (objme->object_number >= MEMCARD_LOAD_INV_ITEM && objme->object_number <= PC_SAVE_INV_ITEM) {
				scale_f = (float)atoi(bs) / 100.0f;
			}
		}
		int32_t s = (int32_t)floorf((float)basesize * scale_f + 0.5f);
		PHD_VECTOR sv = { s, s, s };
		ScaleCurrentMatrix(&sv);

		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			static int32_t wc = 0;
			if (wc++ < 8) {
				fprintf(stderr, "CINV_WPOS: i=%d angle=%.0f int=(%d,%d,%d) flt=(%.0f,%.0f,%.0f)\n",
				        i, item_angle,
				        phd_mxptr[M03] >> W2V_SHIFT, phd_mxptr[M13] >> W2V_SHIFT, phd_mxptr[M23] >> W2V_SHIFT,
				        (double)mMXPtr[M03], (double)mMXPtr[M13], (double)mMXPtr[M23]);
				fflush(stderr);
			}
		}

		// CUST_CINV_LIGHTING: sample the level's lighting for THIS item's place on
		// the ring (the plugin passes ring rotation + item angle; our item_angle is
		// that same net angle - see NGCinvSetupItemLighting).
		NGCinvSetupItemLighting(cfg, item_angle);

		const int32_t saved_alpha = GlobalAlpha;
		if (item_alpha < 255) GlobalAlpha = (int32_t)((uint32_t)item_alpha << 24);
		// The item's model: its own object, or what the level's CUST_CINV_ITEM_MODEL
		// gives it - another one while it is out of the ring, from the first frame of
		// its way out to the last of its way back (ItemActivateState::start,
		// ItemCancelState::end; log 1260). Nothing to draw for an item without one in
		// this level.
		NGCinvModel model;
		if (NGCinvResolveModel(invitem, is_out ? NG_CINV_MODEL_ACTIVE : NG_CINV_MODEL_IDLE, &model)) {
			NGCinvDrawItemMesh3D((int16_t)invitem, (int16_t)model.slot, model.mesh_mask & NGCinvMapMeshMask(invitem),
			                     item_anim_rel, item_anim_frame, disp.pos_ignore_anim, disp.orient_ignore_anim);
		}
		GlobalAlpha = saved_alpha;
		phd_PopMatrix();
	}

	if (fov_changed) {
		AlterFOV(saved_fov);   // restore gameplay FOV
	}

	// The ring text. (Until log 977 an additive "AkyVMix02 border" was composited over
	// the items here - the level's preloaded Image=. It is TRNG's CUST_BACKGROUND
	// picture, drawn behind the ring with the backdrop at the top of this routine.)
	if (cinv_dbg_on) {
		NGCinvDrawDebugText();   // DebugState: clear_hud, then its own lines (log 945)
	} else if (examining) {
		if (!cinv_examine_leaving) NGCinvDrawExamineText(cinv_act_invitem);
	} else {
		NGCinvDrawRingText();
	}
}

// ---------------------------------------------------------------------------
// ClassicInventory EXAMINE view. The plugin does not leave the inventory to
// examine an item: it animates the ACTIVE item's display to its per-item
// EXAMINE transform - default pos.z=-156 (pulled toward the viewer, which is
// where the enlargement comes from - the true-3D path sizes by distance) and a
// tilt (setup.cpp: examine defaults orient.x=120/40, orient.y=180) - while the
// inventory background (and so a level's CUST_BACKGROUND picture) keeps drawing. Our previous
// behaviour dropped to the STOCK do_examine_mode, whose 2D pickup-path renderer
// neither scales nor tilts and draws no border: the book stayed small and the
// Christmas frame vanished.
//
// Geometry, from the plugin's own source (setup.cpp `set_default_item_displays`
// + `setup_EXAMINE1/2/3`, drawn by render.cpp `draw_item`). The item does NOT
// leave the ring: examining only swaps its display config, so it stays at the
// ring rim, is pulled `pos.z` = -156 units toward the camera, and is drawn at
// **1.0x item_base_size**.
//
// **There is no per-item size fitting anywhere in the original.** All three
// EXAMINE slots share one pose and one scale; a big mesh simply draws big. ABC's
// "Big Chunky Book" (EXAMINE1, L1) is a 339x36x273 mesh and "Santa's Diary"
// (EXAMINE2, L5) is 181x21x131, and that 1.9x is the whole difference between
// how the two fill the screen. Our old transform enlarged the whole VIEW instead
// (calibrated to make the chunky book readable), which is exactly why the
// smaller diary then came out oversized and too high.
//
// What we do NOT take from the plugin is its per-item ORIENTATION (EXAMINE2 idle
// -90 / examine 40; EXAMINE1/3 idle 0,180 / examine 120,180) or its -45 ring
// tilt. Those were authored for the stock TR4 examine meshes; a custom level
// models its own prop in its own pose and says so in the `Examine=` script
// fields. Applying the plugin's numbers to ABC's diary renders it as an edge-on
// sliver, while the level's own xrot=90 reproduces the original's face-on book.
//
// Since log 728 the examine view is a state of the ACTIVE ITEM, drawn by the ring
// routine (ExamineState, state.cpp): the item moves from its ACTIVE display to its
// EXAMINE display over item_activate_frames, the rest of the ring is faded out,
// Left/Right/Up/Down turn the item (5 degrees a frame), Duck and Sprint enlarge and
// shrink it between 1x and 3x, and Deselect or the inventory key takes it back to
// the ACTIVE display - after which a multi-action item shows its menu again and an
// examine-only item goes back to the ring. It used to be a separate draw with its
// own move from the ring.
//
// The EXAMINE display is the plugin's (NGCinvResolveDisplay) for EXAMINE1 and
// EXAMINE3 and for any item the LEVEL gives an EXAMINE record (Kitten and Louvre
// do, for EXAMINE2). For everything else the calibration of logs 365-371 stands:
// the plugin's pull (pos.z -156) and tilt (-45) at the item's idle scale, with the
// level's own `Examine=` rotation as the orientation - see the block comment above.
void NGCinvExamineReset() {
	// The view starts itself when examine_mode is first seen (NGCinvDrawExamine3D).
}

void NGCinvDrawExamine3D() {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg) {
		return;
	}

	// The examined item is the engine's current selection - synced by the ring
	// on every browse frame and set directly by the menu path and the
	// T4P_DEBUG_FORCE_EXAMINE hook - so all three entry routes agree.
	int16_t invitem = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
	if (invitem < 0 || invitem >= NUM_INVOBJ) {
		return;
	}
	const int32_t obj = inventry_objects_list[invitem].object_number;

	if (cinv_act_phase != CINV_ACT_EXAMINE) {
		// ExamineState::start.
		if (cinv_act_invitem != invitem || cinv_act_phase == CINV_ACT_NONE) {
			// Reached without an activation (T4P_DEBUG_FORCE_EXAMINE): the item is
			// simply out, on its ACTIVE display.
			NGCinvDisplay act;
			NGCinvResolveDisplay(invitem, NG_CINV_DISPLAY_ACTIVE, &act);
			cinv_act_invitem = invitem;
			NGCinvDisplayToArray(act, cinv_disp);
			cinv_disp[CD_SPIN] = cinv_disp[CD_ROTX] = 0.0f;
			cinv_act_after = CINV_AFTER_EXAMINE;
			cinv_ia_active = false;
			cinv_ia_left = 0;
			cinv_disp_left = 0;
		}
		cinv_act_phase = CINV_ACT_EXAMINE;
		cinv_examine_leaving = false;
		cinv_examine_exit_request = false;
		cinv_act_display = NG_CINV_DISPLAY_EXAMINE;

		NGCinvDisplay ex;
		const int32_t what = NGCinvExamineTarget(invitem, &ex, &cinv_examine_script_rot);
		float to[CD_COUNT];
		NGCinvDisplayToArray(ex, to);
		NGCinvStartDisplayMotion(to, what, NGCinvItemActivateFrames());
		// inventory::fade_out_ring(ring, round(item_activate_frames * 0.25)) - in all
		// five shipped builds (log 956; 0x100539e0 in 1.2.0.0 calls 0x1000c740, the
		// routine StatisticsState::start fades with).
		NGCinvFadeRing(255.0f, 0.0f, NGCinvItemActivateFrames());
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_ACT: loop=%d EXAMINE invitem=%d obj=%d -> pos=(%g,%g,%g) orient=(%g,%g,%g)%s tilt=%g scale=%g\n",
			        cinv_loop_frame, (int32_t)invitem, obj, (double)ex.pos_x, (double)ex.pos_y, (double)ex.pos_z,
			        (double)ex.orient_x, (double)ex.orient_y, (double)ex.orient_z,
			        cinv_examine_script_rot ? " [the level's Examine= rotation instead]" : (ex.level_set ? " [level record]" : ""),
			        (double)ex.tilt, (double)ex.scale);
			fflush(stderr);
		}
	}

	// The ring is not the active UI while examine_mode is set, so the inventory
	// loop does not tick the motions; do it here. ExamineState::input waits for
	// every motion, the ring's fade included (get_entities_in_motion).
	const bool moving = cinv_disp_left > 0 || cinv_ia_left > 0 || cinv_ring_alpha_left > 0;
	if (cinv_ring_alpha_left > 0 && T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_EXAMINE: loop=%d ring alpha %.0f -> %.0f, %d frames left%s\n", cinv_loop_frame,
		        (double)cinv_ring_alpha, (double)cinv_ring_alpha_to, cinv_ring_alpha_left, cinv_examine_leaving ? " (leaving)" : "");
		fflush(stderr);
	}
	NGCinvTickActiveItem();

	if (!moving && !cinv_dbg_on) {
		if (cinv_examine_leaving) {
			// Back on the ACTIVE display: ItemActiveState(true).
			cinv_examine_leaving = false;
			cinv_examine_script_rot = false;
			examine_mode = 0;
			cinv_act_phase = CINV_ACT_ACTIVE;
			if (cinv_act_after == CINV_AFTER_MENU) {
				cinv_menu_mode = 1;      // the action menu again
				menu_active = 1;
			} else {
				cinv_menu_mode = 0;      // an examine-only item goes back to the ring
				menu_active = 0;
				NGCinvBeginCancel(true, true, true);
			}
		} else if (go_deselect || cinv_examine_exit_request) {
			NGCinvSpendDeselect();
			cinv_examine_exit_request = false;
			cinv_examine_leaving = true;
			NGCinvMoveToDisplay(NG_CINV_DISPLAY_ACTIVE, CM_ORIENT | CM_TILT | CM_ROT_TO_REST);
			NGCinvFadeRing(0.0f, 255.0f, NGCinvItemActivateFrames());   // inventory::fade_in_ring, the same length
		} else if (NGCinvDebugRoll()) {
			// ExamineState::input, before turning: the debug view on the EXAMINE display (log 945).
			NGCinvDebugEnter(invitem, NG_CINV_DISPLAY_EXAMINE, CINV_DBG_BACK_EXAMINE);
		} else {
			// Turn and zoom (ExamineState::input).
			if (input & IN_LEFT)    cinv_disp[CD_SPIN] -= 5.0f;
			if (input & IN_RIGHT)   cinv_disp[CD_SPIN] += 5.0f;
			if (input & IN_FORWARD) cinv_disp[CD_ROTX] += 5.0f;
			if (input & IN_BACK)    cinv_disp[CD_ROTX] -= 5.0f;
			if ((input & IN_DUCK) && cinv_disp[CD_SCALE] < 3.0f)   cinv_disp[CD_SCALE] += 0.05f;
			if ((input & IN_SPRINT) && cinv_disp[CD_SCALE] > 1.0f) cinv_disp[CD_SCALE] -= 0.05f;
			cinv_disp[CD_SPIN] = NGCinvWrap360(cinv_disp[CD_SPIN]);
			cinv_disp[CD_ROTX] = NGCinvWrap360(cinv_disp[CD_ROTX]);
		}
	}

	NGCinvDrawRing3D();
}

// The inventory key in the examine view (ExamineState::input).
void NGCinvRequestExamineExit() {
	cinv_examine_exit_request = true;
}

int32_t go_and_load_game() {
	return LoadGame();
}

int32_t go_and_save_game() {
	return SaveGame();
}

void insert_object_into_list_v2(int16_t num) {
	if (options_table[num] & 9) {
		if (rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem != num) {
			rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].invitem = num;
			rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].yrot = 0;
			rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].bright = 32;
			rings[RING_AMMO]->numobjectsinlist++;
		}
	}
}

void construct_combine_object_list() {
	rings[RING_AMMO]->numobjectsinlist = 0;

	for (int32_t i = 0; i < NUM_INVOBJ; i++)
		rings[RING_AMMO]->current_object_list[i].invitem = NO_ITEM;

	if (!(gfLevelFlags & GF_YOUNGLARA)) {
		if (lara.sixshooter_type_carried & W_PRESENT) {
			if (lara.sixshooter_type_carried & W_LASERSIGHT)
				insert_object_into_list_v2(INV_REVOLVER_LASER_ITEM);
			else
				insert_object_into_list_v2(INV_REVOLVER_ITEM);
		}

		if (lara.crossbow_type_carried & W_PRESENT) {
			if (lara.crossbow_type_carried & W_LASERSIGHT)
				insert_object_into_list_v2(INV_CROSSBOW_LASER_ITEM);
			else
				insert_object_into_list_v2(INV_CROSSBOW_ITEM);
		}

		if (lara.lasersight)
			insert_object_into_list_v2(INV_LASERSIGHT_ITEM);
	}

	if (lara.small_water_skin)
		insert_object_into_list_v2(lara.small_water_skin + INV_WATERSKIN1_EMPTY_ITEM - 1);

	if (lara.big_water_skin)
		insert_object_into_list_v2(lara.big_water_skin + INV_WATERSKIN2_EMPTY_ITEM - 1);

	for (int32_t i = 0; i < 16; i++) {
		if ((1 << i) & lara.puzzleitemscombo)
			insert_object_into_list_v2(i + INV_PUZZLE1_COMBO1_ITEM);
	}

	for (int32_t i = 0; i < 16; i++) {
		if ((1 << i) & lara.keyitemscombo)
			insert_object_into_list_v2(i + INV_KEY1_COMBO1_ITEM);
	}

	for (int32_t i = 0; i < 8; i++) {
		if ((1 << i) & lara.pickupitemscombo)
			insert_object_into_list_v2(i + INV_PICKUP1_COMBO1_ITEM);
	}

	if (lara.mechanical_scarab & 2)
		insert_object_into_list_v2(INV_WINDING_KEY_ITEM);

	if (lara.mechanical_scarab & 4)
		insert_object_into_list_v2(INV_MECHANICAL_SCARAB_ITEM);

	// TRNG CombineItems= halves (log 582). The pools above are the stock combo
	// slots only, and insert_object_into_list_v2 also refuses anything whose
	// options_table lacks the combine bits - so a plain PUZZLE_ITEM a rule
	// names (the manual's "(P1 + P2) + P4" chain runs through one) never
	// reached the partner ring, and a three-piece combine stopped at two.
	// Same exclusion as v2 (not the item being combined), no duplicates.
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (!NGCombineRuleNamesItem(i) || !have_i_got_item((int16_t)i))
			continue;
		if (rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem == i)
			continue;
		int32_t present = 0;
		for (int32_t j = 0; j < rings[RING_AMMO]->numobjectsinlist; j++) {
			if (rings[RING_AMMO]->current_object_list[j].invitem == i) {
				present = 1;
				break;
			}
		}
		if (present)
			continue;
		rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].invitem = (int16_t)i;
		rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].yrot = 0;
		rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->numobjectsinlist].bright = 32;
		rings[RING_AMMO]->numobjectsinlist++;
	}

	// T4P_DEBUG_INV_RING - the PARTNER ring as built, beside the main one.
	if (T4P_GETENV("T4P_DEBUG_INV_RING")) {
		const int32_t sel = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
		fprintf(stderr, "COMBINERING: for inv=%d obj=%d '%s' n=%d:", sel,
		        sel >= 0 ? (int32_t)inventry_objects_list[sel].object_number : -1,
		        sel >= 0 ? InvObjectName(sel) : "-", rings[RING_AMMO]->numobjectsinlist);
		for (int32_t j = 0; j < rings[RING_AMMO]->numobjectsinlist; j++) {
			const int32_t inv = rings[RING_AMMO]->current_object_list[j].invitem;
			fprintf(stderr, " [inv=%d obj=%d '%s']", inv, (int32_t)inventry_objects_list[inv].object_number, InvObjectName(inv));
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}

	rings[RING_AMMO]->objlistmovement = 0;
	rings[RING_AMMO]->curobjinlist = 0;
	rings[RING_AMMO]->ringactive = 0;
}

void insert_object_into_list(int16_t num) {
	rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->numobjectsinlist].invitem = num;
	rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->numobjectsinlist].yrot = 0;
	rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->numobjectsinlist].bright = 32;
	rings[RING_INVENTORY]->numobjectsinlist++;
}

static bool NGCinvAlwaysShowAmmo();

// inventory.cpp build_inventory / build_ring for the items whose quantity the level's
// CUST_CINV_ITEM_QUANTITY takes from somewhere else than the engine's own counters
// (log 1260): on their ring while that quantity is not 0 - an ammunition only while
// Lara has no weapon for it. tomb4's list, built from the counters, is right for
// every other item.
static void NGCinvApplyItemQuantities() {
	RINGME *list = rings[RING_INVENTORY];
	for (int32_t inv = 0; inv < NUM_INVOBJ; inv++) {
		bool ruled = NGCinvQtyIsLevels(inv), has_weapon = false;
		for (int32_t w = 0; w < NUM_INVOBJ; w++) {   // any item can be a weapon (log 1261)
			int16_t types[NG_CINV_MAX_AMMO_PAIRS];
			const int32_t n = NGCinvWeaponAmmoTypes((int16_t)w, types);
			for (int32_t k = 0; k < n; k++) {
				if (types[k] != inv) continue;
				ruled = ruled || NGCinvQtyIsLevels(w) || NGCinvAmmoIsLevels((int16_t)w);
				has_weapon = has_weapon || (NGCinvQtyDefined(w) && NGCinvQtyGet(w) != 0);
			}
		}
		if (!ruled) continue;
		const bool want = NGCinvQtyDefined(inv) && NGCinvQtyGet(inv) != 0 && (!has_weapon || NGCinvAlwaysShowAmmo());
		int32_t at = -1;
		for (int32_t i = 0; i < list->numobjectsinlist; i++) {
			if (list->current_object_list[i].invitem == inv) at = i;
		}
		if (want && at < 0) {
			insert_object_into_list((int16_t)inv);
		} else if (!want && at >= 0) {
			for (int32_t i = at; i + 1 < list->numobjectsinlist; i++) list->current_object_list[i] = list->current_object_list[i + 1];
			list->current_object_list[--list->numobjectsinlist].invitem = NO_ITEM;
		}
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_QTY: inv %d quantity %d by the level's record: %s\n", inv, NGCinvQtyGet(inv), want ? "on its ring" : "on no ring");
			fflush(stderr);
		}
	}
}

// ClassicInventory CUST_CINV_DISPLAY "AlwaysShowAmmo" (default off). The stock
// list below already matches the OFF behaviour - a weapon Lara owns inserts only
// the weapon, its ammo folded in (the `else if` branches). ON means also list the
// ammo box as its own entry (TR4 style), which is what Plugin_ClassicInventory's
// build_inventory() does by NOT excluding `ammos_with_weapon`. False for every
// non-ClassicInventory level, so the stock list is unchanged there.
static bool NGCinvAlwaysShowAmmo() {
	// Test hook: no shipped level sets AlwaysShowAmmo=true, so this forces the ON
	// path for verification (with T4P_DEBUG_GIVE_TESTGEAR to own every weapon).
	if (T4P_GETENV("T4P_DEBUG_CINV_ALWAYS_AMMO")) return true;
	const NGCinvConfig *c = NGCinvCurrent();
	return c && c->always_show_ammo;
}

void construct_object_list() {
	rings[RING_INVENTORY]->numobjectsinlist = 0;
	const bool cinv_show_ammo = NGCinvAlwaysShowAmmo();

	for (int32_t i = 0; i < NUM_INVOBJ; i++)
		rings[RING_INVENTORY]->current_object_list[i].invitem = NO_ITEM;

	CurrentPistolsAmmoType = 0;
	CurrentUziAmmoType = 0;
	CurrentRevolverAmmoType = 0;
	CurrentShotGunAmmoType = 0;
	CurrentGrenadeGunAmmoType = 0;
	CurrentCrossBowAmmoType = 0;

	// ClassicInventory shows the compass as a permanent item at the head of the
	// INVENTORY ring: the plugin seeds item_qty[COMPASS]=1 unconditionally for
	// every level (Plugin_ClassicInventory.cpp OnLevelStart) and registers it as
	// the FIRST inventory item (setup_items order, default sort_index 0), so it is
	// the ring's default-selected item on open. Stock TR4 has no compass ring item
	// at all - it draws draw_compass() as a 2D corner overlay - and the cinv branch
	// of S_CallInventory2 never calls that overlay, so without this insert the
	// compass simply vanishes on ClassicInventory levels.
	//
	// Inserted first so it heads RING_INVENTORY, which NGCinvBuildActiveRing keeps
	// (its fallback sort is this insertion order). Gated exactly like cinv_on so the
	// T4P_DEBUG_CINV_OFF escape hatch back to the stock linear inventory keeps stock
	// behaviour (compass overlay only, no ring item - otherwise it would draw twice).
	if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF"))
		insert_object_into_list(INV_COMPASS_ITEM);

	if (!(gfLevelFlags & GF_YOUNGLARA)) {
		// The pistols' ammunition is an item of the PLUGIN's (setup_PISTOLS_AMMO)
		// and follows the rule of every other ammunition there (build_inventory /
		// build_ring): on the ring whenever its quantity is not 0 - unlimited
		// counts - and Lara does not hold the weapon, or always with
		// AlwaysShowAmmo. tomb4's own list never has it, so outside
		// ClassicInventory nothing changes. A level that takes the pistols
		// with "disarm: weapons and ammunition" (flipeffect 96) or sets
		// `Equipment= PISTOLS_AMMO_ITEM, 0` has no such item; one that takes
		// only the weapon shows "Unlimited" pistol ammunition (log 759).
		const bool cinv_list = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF");
		if (lara.pistols_type_carried & W_PRESENT) {
			insert_object_into_list(INV_PISTOLS_ITEM);
			if (cinv_list && cinv_show_ammo && lara.num_pistols_ammo)
				insert_object_into_list(INV_PISTOLS_AMMO_ITEM);
		} else if (cinv_list ? lara.num_pistols_ammo != 0 : trep_extras.pistols_counted && lara.num_pistols_ammo >= 1)   // 0xC40087
			insert_object_into_list(INV_PISTOLS_AMMO_ITEM);

		if (lara.uzis_type_carried & W_PRESENT) {
			insert_object_into_list(INV_UZI_ITEM);
			if (cinv_show_ammo && AmountUziAmmo)
				insert_object_into_list(INV_UZI_AMMO_ITEM);
		} else if (AmountUziAmmo)
			insert_object_into_list(INV_UZI_AMMO_ITEM);

		if (lara.sixshooter_type_carried & W_PRESENT) {
			if (lara.sixshooter_type_carried & W_LASERSIGHT)
				insert_object_into_list(INV_REVOLVER_LASER_ITEM);
			else
				insert_object_into_list(INV_REVOLVER_ITEM);
			if (cinv_show_ammo && AmountRevolverAmmo)
				insert_object_into_list(INV_REVOLVER_AMMO_ITEM);
		} else if (AmountRevolverAmmo)
			insert_object_into_list(INV_REVOLVER_AMMO_ITEM);

		if (lara.shotgun_type_carried & W_PRESENT) {
			insert_object_into_list(INV_SHOTGUN_ITEM);

			if (lara.shotgun_type_carried & W_AMMO2)
				CurrentShotGunAmmoType = 1;

			if (cinv_show_ammo) {
				if (AmountShotGunAmmo1)
					insert_object_into_list(INV_SHOTGUN_AMMO1_ITEM);
				if (AmountShotGunAmmo2)
					insert_object_into_list(INV_SHOTGUN_AMMO2_ITEM);
			}
		} else {
			if (AmountShotGunAmmo1)
				insert_object_into_list(INV_SHOTGUN_AMMO1_ITEM);

			if (AmountShotGunAmmo2)
				insert_object_into_list(INV_SHOTGUN_AMMO2_ITEM);
		}

		if (lara.grenade_type_carried & W_PRESENT) {
			insert_object_into_list(INV_GRENADEGUN_ITEM);

			if (lara.grenade_type_carried & W_AMMO2)
				CurrentGrenadeGunAmmoType = 1;
			else if (lara.grenade_type_carried & W_AMMO3)
				CurrentGrenadeGunAmmoType = 2;

			if (cinv_show_ammo) {
				if (AmountGrenadeAmmo1)
					insert_object_into_list(INV_GRENADEGUN_AMMO1_ITEM);
				if (AmountGrenadeAmmo2)
					insert_object_into_list(INV_GRENADEGUN_AMMO2_ITEM);
				if (AmountGrenadeAmmo3)
					insert_object_into_list(INV_GRENADEGUN_AMMO3_ITEM);
			}
		} else {
			if (AmountGrenadeAmmo1)
				insert_object_into_list(INV_GRENADEGUN_AMMO1_ITEM);

			if (AmountGrenadeAmmo2)
				insert_object_into_list(INV_GRENADEGUN_AMMO2_ITEM);

			if (AmountGrenadeAmmo3)
				insert_object_into_list(INV_GRENADEGUN_AMMO3_ITEM);
		}

		if (lara.crossbow_type_carried & W_PRESENT) {
			if (lara.crossbow_type_carried & W_LASERSIGHT)
				insert_object_into_list(INV_CROSSBOW_LASER_ITEM);
			else
				insert_object_into_list(INV_CROSSBOW_ITEM);

			if (lara.crossbow_type_carried & W_AMMO2)
				CurrentCrossBowAmmoType = 1;
			else if (lara.crossbow_type_carried & W_AMMO3)
				CurrentCrossBowAmmoType = 2;

			if (cinv_show_ammo) {
				if (AmountCrossBowAmmo1)
					insert_object_into_list(INV_CROSSBOW_AMMO1_ITEM);
				if (AmountCrossBowAmmo2)
					insert_object_into_list(INV_CROSSBOW_AMMO2_ITEM);
				if (AmountCrossBowAmmo3)
					insert_object_into_list(INV_CROSSBOW_AMMO3_ITEM);
			}
		} else {
			if (AmountCrossBowAmmo1)
				insert_object_into_list(INV_CROSSBOW_AMMO1_ITEM);

			if (AmountCrossBowAmmo2)
				insert_object_into_list(INV_CROSSBOW_AMMO2_ITEM);

			if (AmountCrossBowAmmo3)
				insert_object_into_list(INV_CROSSBOW_AMMO3_ITEM);
		}

		if (lara.lasersight)
			insert_object_into_list(INV_LASERSIGHT_ITEM);

		if (lara.binoculars)
			insert_object_into_list(INV_BINOCULARS_ITEM);

		if (lara.num_flares)
			insert_object_into_list(INV_FLARE_INV_ITEM);
	}

	if (lara.num_small_medipack)
		insert_object_into_list(INV_SMALLMEDI_ITEM);

	if (lara.num_large_medipack)
		insert_object_into_list(INV_BIGMEDI_ITEM);

	if (lara.small_water_skin)
		insert_object_into_list(lara.small_water_skin + INV_WATERSKIN1_EMPTY_ITEM - 1);

	if (lara.big_water_skin)
		insert_object_into_list(lara.big_water_skin + INV_WATERSKIN2_EMPTY_ITEM - 1);

	if (lara.crowbar)
		insert_object_into_list(INV_CROWBAR_ITEM);

	if (lara.mechanical_scarab & 1)
		insert_object_into_list(INV_CLOCKWORK_BEETLE_ITEM);

	if (lara.mechanical_scarab & 2)
		insert_object_into_list(INV_WINDING_KEY_ITEM);

	if (lara.mechanical_scarab & 4)
		insert_object_into_list(INV_MECHANICAL_SCARAB_ITEM);

	for (int32_t i = 0; i < PUZZLE_ITEM_COUNT; i++) {
		if (lara.puzzleitems[i])
			insert_object_into_list(i + INV_PUZZLE1_ITEM);
	}

	for (int32_t i = 0; i < (sizeof(lara.puzzleitemscombo) * CHAR_BIT); i++) {
		if ((1 << i) & lara.puzzleitemscombo)
			insert_object_into_list(i + INV_PUZZLE1_COMBO1_ITEM);
	}

	for (int32_t i = 0; i < KEY_ITEM_COUNT; i++) {
		if ((1 << i) & lara.keyitems)
			insert_object_into_list(i + INV_KEY1_ITEM);
	}

	for (int32_t i = 0; i < (sizeof(lara.keyitemscombo) * CHAR_BIT); i++) {
		if ((1 << i) & lara.keyitemscombo)
			insert_object_into_list(i + INV_KEY1_COMBO1_ITEM);
	}

	for (int32_t i = 0; i < PICKUP_ITEM_COUNT; i++) {
		if ((1 << i) & lara.pickupitems)
			insert_object_into_list(i + INV_PICKUP1_ITEM);
	}

	for (int32_t i = 0; i < PICKUP_COMBO_ITEM_COUNT; i++) {
		if ((1 << i) & lara.pickupitemscombo)
			insert_object_into_list(i + INV_PICKUP1_COMBO1_ITEM);
	}

	for (int32_t i = 0; i < QUEST_ITEM_COUNT; i++) {
		if ((1 << i) & lara.questitems)
			insert_object_into_list(i + INV_QUEST1_ITEM);
	}

	if (lara.examine1)
		insert_object_into_list(INV_EXAMINE1_ITEM);

	if (lara.examine2)
		insert_object_into_list(INV_EXAMINE2_ITEM);

	if (lara.examine3)
		insert_object_into_list(INV_EXAMINE3_ITEM);

	if (Gameflow->LoadSaveEnabled) {
		// TRNG (its pointer patch at 0x43C3A7 -> 1.3.0.7 0x100c547f, PatchBloccaLoadSave): a
		// command a trigger has switched off (flipeffect 51, StandBy=) leaves the ring too.
		// ClassicInventory builds its own ring and asks nothing of the kind (log 1060).
		if (NGCinvActive() || NGValidateInputLoadgame())
			insert_object_into_list(INV_MEMCARD_LOAD_ITEM);
		if ((NGCinvActive() || NGValidateInputSavegame()) && !trep_extras.no_save_item)
			insert_object_into_list(INV_MEMCARD_SAVE_ITEM);
	}

	// ClassicInventory's plugin-made items the level defines and Lara holds
	// (quantity in the plugin's own table; Shadow of Darkness' passport).
	if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF")) {
		for (int32_t i = INV_CINV_NEW1_ITEM; i <= INV_CINV_NEW_LAST_ITEM; i++) {
			if (NGCinvNewItemDefined(i) && NGCinvGetItemQty((int16_t)i) != 0)
				insert_object_into_list((int16_t)i);
		}
	}

	if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF"))
		NGCinvApplyItemQuantities();

	// T4P_DEBUG_INV_RING - the ring exactly as built, every time it is built:
	// what the PLAYER will see, as opposed to what `lara.*` says she holds
	// (T4P_DEBUG_INV_DUMP). The two differing is itself the diagnosis.
	if (T4P_GETENV("T4P_DEBUG_INV_RING")) {
		fprintf(stderr, "INVRING: gc=%u n=%d:", (uint32_t)GlobalCounter, (int32_t)rings[RING_INVENTORY]->numobjectsinlist);
		for (int32_t i = 0; i < rings[RING_INVENTORY]->numobjectsinlist; i++) {
			int32_t inv = rings[RING_INVENTORY]->current_object_list[i].invitem;
			fprintf(stderr, " [%d inv=%d obj=%d '%s']", i, inv, (int32_t)inventry_objects_list[inv].object_number,
			        InvObjectName(inv) ? InvObjectName(inv) : "?");
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}

	rings[RING_INVENTORY]->objlistmovement = 0;
	rings[RING_INVENTORY]->curobjinlist = 0;
	rings[RING_AMMO]->objlistmovement = 0;
	rings[RING_AMMO]->curobjinlist = 0;
	handle_object_changeover(RING_INVENTORY);
	rings[RING_INVENTORY]->ringactive = 1;
	rings[RING_AMMO]->ringactive = 0;
	ammo_active = 0;
}

// How many of a weapon's ammo types this level actually ships, counting from
// the first.
//
// The selector below lists every type a weapon can take, unconditionally and
// including zero-count ones. That is faithful — the block is byte-identical to
// upstream Tomb4Plus, i.e. decompiled tomb4 — and retail TR4 never suffered for
// it because its wads always ship all of them. A TRLE level need not: Movement
// At The Monastery ships GRENADE_GUN_AMMO1 but neither AMMO2 nor AMMO3, and the
// crossbow's AMMO2/AMMO3 are missing as well. An absent slot leaves
// `objects[slot].loaded` false with `mesh_index` still 0 — and mesh 0 is Lara's
// FIRST MESH — so the selector drew Lara's hip, captioned with whatever the
// author had repurposed the unused ammo-name string slot for. (That is a
// signature worth knowing: stray hip/limb geometry means something is drawing
// an object the level does not ship.)
//
// TRUNCATE, NEVER COMPACT. `CurrentXAmmoType` is a fixed 0/1/2 index meaning
// normal/super/flash, and it is what `lara.<weapon>_type_carried`'s
// W_AMMO1/2/3 bits are derived from (see the block around `if
// (!CurrentGrenadeGunAmmoType)` below). Renumbering the list to close a gap
// would silently change which ammo the weapon FIRES — far worse than the
// cosmetic bug being fixed. Dropping a trailing run leaves every surviving
// index meaning exactly what it did before.
static int32_t NGTrimAmmoTypesToLoaded(int32_t count) {
	for (int32_t i = 0; i < count; i++) {
		const int32_t slot = inventry_objects_list[ammo_object_list[i].invitem].object_number;

		if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded) {
			return i;
		}
	}

	return count;
}

void handle_object_changeover(int32_t ringnum) {
	int32_t opts;
	int8_t num;

	current_selected_option = 0;
	menu_active = 1;

	//inlined setup_ammo_selector

	num = 0;
	opts = options_table[rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem];
	ammo_selector_flag = 0;
	num_ammo_slots = 0;

	if (rings[RING_AMMO]->ringactive)
		return;

	ammo_object_list[0].yrot = 0;
	ammo_object_list[1].yrot = 0;
	ammo_object_list[2].yrot = 0;

	if (opts & 0xFC0) {
		ammo_selector_flag = 1;
		ammo_selector_fade_dir = 1;

		if (opts & 0x200) {
			ammo_object_list[0].invitem = INV_UZI_AMMO_ITEM;
			ammo_object_list[0].amount = AmountUziAmmo;
			num = 1;
			num_ammo_slots = 1;
			current_ammo_type = &CurrentUziAmmoType;
		}

		else if (opts & 0x400) {
			ammo_object_list[0].invitem = INV_PISTOLS_AMMO_ITEM;
			ammo_object_list[0].amount = trep_extras.pistols_counted ? AmountPistolsAmmo : -1;   // 0x43D5F3
			num = 1;
			num_ammo_slots = 1;
			current_ammo_type = &CurrentPistolsAmmoType;
		}

		else if (opts & 0x800) {
			ammo_object_list[0].invitem = INV_REVOLVER_AMMO_ITEM;
			ammo_object_list[0].amount = AmountRevolverAmmo;
			num = 1;
			num_ammo_slots = 1;
			current_ammo_type = &CurrentRevolverAmmoType;
		}

		else if (opts & 0x80) {
			current_ammo_type = &CurrentCrossBowAmmoType;
			ammo_object_list[num].invitem = INV_CROSSBOW_AMMO1_ITEM;
			ammo_object_list[num].amount = AmountCrossBowAmmo1;
			num++;
			ammo_object_list[num].invitem = INV_CROSSBOW_AMMO2_ITEM;
			ammo_object_list[num].amount = AmountCrossBowAmmo2;
			num++;
			ammo_object_list[num].invitem = INV_CROSSBOW_AMMO3_ITEM;
			ammo_object_list[num].amount = AmountCrossBowAmmo3;
			num++;
			num_ammo_slots = num;
		}

		else if (opts & 0x100) {
			current_ammo_type = &CurrentGrenadeGunAmmoType;
			ammo_object_list[num].invitem = INV_GRENADEGUN_AMMO1_ITEM;
			ammo_object_list[num].amount = AmountGrenadeAmmo1;
			num++;
			ammo_object_list[num].invitem = INV_GRENADEGUN_AMMO2_ITEM;
			ammo_object_list[num].amount = AmountGrenadeAmmo2;
			num++;
			ammo_object_list[num].invitem = INV_GRENADEGUN_AMMO3_ITEM;
			ammo_object_list[num].amount = AmountGrenadeAmmo3;
			num++;
			num_ammo_slots = num;
		}

		else if (opts & 0x40) {
			current_ammo_type = &CurrentShotGunAmmoType;
			ammo_object_list[num].invitem = INV_SHOTGUN_AMMO1_ITEM;
			ammo_object_list[num].amount = AmountShotGunAmmo1;
			num++;
			ammo_object_list[num].invitem = INV_SHOTGUN_AMMO2_ITEM;
			ammo_object_list[num].amount = AmountShotGunAmmo2;
			num++;
			num_ammo_slots = num;
		}

		// Drop trailing ammo types this level does not ship, and stand the
		// selector down entirely if none survive. See NGTrimAmmoTypesToLoaded
		// for why this truncates rather than compacts.
		const int8_t offered = num_ammo_slots;
		num_ammo_slots = (int8_t)NGTrimAmmoTypesToLoaded(num_ammo_slots);

		// T4P_DEBUG_AMMO_SELECTOR - what the selector offers for each weapon
		// whose menu is opened, and which types the level is missing. Names
		// each type so a dropped one is identifiable rather than a count.
		if (T4P_GETENV("T4P_DEBUG_AMMO_SELECTOR")) {
			fprintf(stderr, "AMMO_SELECTOR: weapon_invitem=%d offered=%d kept=%d [",
			        (int32_t)rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem,
			        (int32_t)offered, (int32_t)num_ammo_slots);
			for (int32_t i = 0; i < offered; i++) {
				const int32_t slot = inventry_objects_list[ammo_object_list[i].invitem].object_number;
				const bool ok = slot >= 0 && slot < NUMBER_OBJECTS && objects[slot].loaded;
				fprintf(stderr, " %d:obj%d:%s", i, slot, ok ? "loaded" : "ABSENT");
			}
			fprintf(stderr, " ]\n");
			fflush(stderr);
		}

		if (num_ammo_slots <= 0) {
			num_ammo_slots = 0;
			ammo_selector_flag = 0;
			ammo_selector_fade_dir = 0;
			ammo_selector_fade_val = 0;
		} else if (current_ammo_type && *current_ammo_type >= num_ammo_slots) {
			// A carried-ammo flag restored from a savegame can still select a
			// type that is no longer offered. Leaving it there would point the
			// weapon at ammo whose object does not exist.
			*current_ammo_type = 0;
		}
	}
}

void fade_ammo_selector() {
	if (rings[RING_INVENTORY]->ringactive && (right_repeat >= 8 || left_repeat >= 8))
		ammo_selector_fade_val = 0;
	else if (ammo_selector_fade_dir == 1) {
		if (ammo_selector_fade_val < 128)
			ammo_selector_fade_val += 32;

		if (ammo_selector_fade_val > 128) {
			ammo_selector_fade_val = 128;
			ammo_selector_fade_dir = 0;
		}
	} else if (ammo_selector_fade_dir == 2) {
		if (ammo_selector_fade_val > 0)
			ammo_selector_fade_val -= 32;

		if (ammo_selector_fade_val < 0) {
			ammo_selector_fade_val = 0;
			ammo_selector_fade_dir = 0;
		}
	}
}

void spinback(uint16_t* cock) {
	uint16_t val, val2;

	val = *cock;

	if (val) {
		if (val <= 0x8000) {
			val2 = val;

			if (val2 < (0x400 - 2))
				val = (0x400 - 2);
			else if (val2 > 0x4000)
				val2 = 0x4000;

			val -= (val2 >> 3);

			if (val > 0x8000)
				val = 0;
		} else {
			val2 = -val;

			if (val2 < 1022)
				val = 1022;
			else if (val2 > 16384)
				val2 = 16384;

			val += (val2 >> 3);

			if (val < 0x8000)
				val = 0;
		}

		*cock = val;
	}
}

void update_laras_weapons_status() {
	// A weapon the level's CUST_CINV_AMMO rules keeps what its groups made of it (log 1261).
	if (lara.shotgun_type_carried & W_PRESENT && !NGCinvAmmoIsLevels(INV_SHOTGUN_ITEM)) {
		lara.shotgun_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);

		if (CurrentShotGunAmmoType)
			lara.shotgun_type_carried |= W_AMMO2;
		else
			lara.shotgun_type_carried |= W_AMMO1;
	}

	if (lara.grenade_type_carried & W_PRESENT && !NGCinvAmmoIsLevels(INV_GRENADEGUN_ITEM)) {
		lara.grenade_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);

		if (!CurrentGrenadeGunAmmoType)
			lara.grenade_type_carried |= W_AMMO1;
		else if (CurrentGrenadeGunAmmoType == 1)
			lara.grenade_type_carried |= W_AMMO2;
		else if (CurrentGrenadeGunAmmoType == 2)
			lara.grenade_type_carried |= W_AMMO3;
	}

	if (lara.crossbow_type_carried & W_PRESENT &&
	        !NGCinvAmmoIsLevels((lara.crossbow_type_carried & W_LASERSIGHT) ? INV_CROSSBOW_LASER_ITEM : INV_CROSSBOW_ITEM)) {
		lara.crossbow_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);

		if (!CurrentCrossBowAmmoType)
			lara.crossbow_type_carried |= W_AMMO1;
		else if (CurrentCrossBowAmmoType == 1)
			lara.crossbow_type_carried |= W_AMMO2;
		else if (CurrentCrossBowAmmoType == 2)
			lara.crossbow_type_carried |= W_AMMO3;
	}
}

int32_t have_i_got_item(int16_t obj) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (rings[RING_INVENTORY]->current_object_list[i].invitem == obj)
			return 1;
	}

	return 0;
}

// The gun in Lara's hand with or without its sight, after one was put on or taken off - if
// the gun IS in her hand. tomb4 (0x43DD71, 0x43DDD1) asks for any state but free hands, and
// busy hands are one: combined on a ladder or in a crawl, the holstered gun was in her hand
// and stayed there (the port's ruling, log 1262).
void NGShowSightInHand(int32_t weapon) {
	const bool revolver = weapon == WEAPON_REVOLVER;
	const int32_t bare = revolver ? T4PlusGetRevolverAnimSlotID() : T4PlusGetCrossbowAnimSlotID();
	const int32_t sight = revolver ? T4PlusGetLaraRevolverLaserSlotID() : T4PlusGetLaraCrossbowLaserSlotID();
	const int16_t *hand = lara.mesh_ptrs[LM_RHAND];
	if (lara.gun_type != weapon || lara.gun_status == LG_NO_ARMS || lara.gun_status == LG_HANDS_BUSY) return;
	if (hand != meshes[objects[bare].mesh_index + LM_RHAND * 2] && hand != meshes[objects[sight].mesh_index + LM_RHAND * 2]) return;
	lara.mesh_ptrs[LM_RHAND] = meshes[objects[WeaponObjectMesh(weapon)].mesh_index + LM_RHAND * 2];
}

void combine_revolver_lasersight(int32_t flag) {
	if (flag) {
		lara.lasersight = 1;
		lara.sixshooter_type_carried &= ~W_LASERSIGHT;
	} else {
		lara.lasersight = 0;
		lara.sixshooter_type_carried |= W_LASERSIGHT;
	}

	NGShowSightInHand(WEAPON_REVOLVER);
}

void combine_crossbow_lasersight(int32_t flag) {
	if (flag) {
		lara.lasersight = 1;
		lara.crossbow_type_carried &= ~W_LASERSIGHT;
	} else {
		lara.lasersight = 0;
		lara.crossbow_type_carried |= W_LASERSIGHT;
	}

	NGShowSightInHand(WEAPON_CROSSBOW);
}

// tomb4's eight routines differ only in the puzzle's number: both halves leave
// (two bits of the combo word) and the whole item's count becomes 1 - or, with
// FLEP's "Fix PuzzleCombiner" (the routine's `mov byte [..],1` made
// `add byte [..],1`, log 915), one MORE, so that a second pair of halves does
// not swallow the puzzle item Lara already holds. The add is a byte add, as
// there. ClassicInventory does not come here (combine_these_two_objects).
static void T4PCombinePuzzleItem(int32_t n) {
	uint32_t adds = NGFlepExePatches()->puzzle_combine_adds;
	// T4P_DEBUG_PUZZLE_COMBINE_ADDS=<mask>: as if the patch were on for those
	// routines (no installed game has it WITHOUT ClassicInventory).
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_PUZZLE_COMBINE_ADDS"))
		adds = (uint32_t)strtol(dbg, NULL, 0);
	lara.puzzleitemscombo &= ~(3 << (2 * n));
	if (adds & (1u << n))
		lara.puzzleitems[n] = (int8_t)(uint8_t)((uint8_t)lara.puzzleitems[n] + 1);
	else
		lara.puzzleitems[n] = 1;
}

void combine_PuzzleItem1(int32_t flag) { T4PCombinePuzzleItem(0); }
void combine_PuzzleItem2(int32_t flag) { T4PCombinePuzzleItem(1); }
void combine_PuzzleItem3(int32_t flag) { T4PCombinePuzzleItem(2); }
void combine_PuzzleItem4(int32_t flag) { T4PCombinePuzzleItem(3); }
void combine_PuzzleItem5(int32_t flag) { T4PCombinePuzzleItem(4); }
void combine_PuzzleItem6(int32_t flag) { T4PCombinePuzzleItem(5); }
void combine_PuzzleItem7(int32_t flag) { T4PCombinePuzzleItem(6); }
void combine_PuzzleItem8(int32_t flag) { T4PCombinePuzzleItem(7); }

void combine_KeyItem1(int32_t flag) {
	lara.keyitems |= 1;
	lara.keyitemscombo &= ~3;
}

void combine_KeyItem2(int32_t flag) {
	lara.keyitems |= 2;
	lara.keyitemscombo &= ~0xC;
}

void combine_KeyItem3(int32_t flag) {
	lara.keyitems |= 4;
	lara.keyitemscombo &= ~0x30;
}

void combine_KeyItem4(int32_t flag) {
	lara.keyitems |= 8;
	lara.keyitemscombo &= ~0xC0;
}

void combine_KeyItem5(int32_t flag) {
	lara.keyitems |= 0x10;
	lara.keyitemscombo &= ~0x300;
}

void combine_KeyItem6(int32_t flag) {
	lara.keyitems |= 0x20;
	lara.keyitemscombo &= ~0xC00;
}

void combine_KeyItem7(int32_t flag) {
	lara.keyitems |= 0x40;
	lara.keyitemscombo &= ~0x3000;
}

void combine_KeyItem8(int32_t flag) {
	lara.keyitems |= 0x80;
	lara.keyitemscombo &= ~0xC000;
}

void combine_PickupItem1(int32_t flag) {
	lara.pickupitems |= 1;
	lara.pickupitemscombo &= ~3;
}

void combine_PickupItem2(int32_t flag) {
	lara.pickupitems |= 2;
	lara.pickupitemscombo &= ~0xC;
}

void combine_PickupItem3(int32_t flag) {
	lara.pickupitems |= 4;
	lara.pickupitemscombo &= ~0x30;
}

void combine_PickupItem4(int32_t flag) {
	lara.pickupitems |= 8;
	lara.pickupitemscombo &= ~0xC0;
}

void combine_ClockWorkBeetle(int32_t flag) {
	lara.mechanical_scarab = 1;
}

int32_t do_special_waterskin_combine(int32_t flag) {
	int32_t lp;
	int16_t small_liters, big_liters, small_capacity, big_capacity;

	small_liters = lara.small_water_skin - 1;
	big_liters = lara.big_water_skin - 1;
	small_capacity = 3 - small_liters;
	big_capacity = 5 - big_liters;

	if (flag) {
		if (lara.big_water_skin != 1 && small_capacity) {
			for (lp = big_liters; lp; lp--) {
				if (small_capacity) {
					big_liters--;
					small_liters++;
					small_capacity--;
				}
			}

			lara.small_water_skin = small_liters + 1;
			lara.big_water_skin = big_liters + 1;
			combine_obj1 = lara.small_water_skin + INV_WATERSKIN1_EMPTY_ITEM - 1;
			return 1;
		}
	} else if (lara.small_water_skin != 1 && big_capacity) {
		for (lp = small_liters; lp; lp--) {
			if (big_capacity) {
				small_liters--;
				big_liters++;
				big_capacity--;
			}
		}

		lara.small_water_skin = small_liters + 1;
		lara.big_water_skin = big_liters + 1;
		combine_obj1 = lara.big_water_skin + INV_WATERSKIN2_EMPTY_ITEM - 1;
		return 1;
	}

	return 0;
}

void setup_objectlist_startposition(int16_t newobj) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (rings[RING_INVENTORY]->current_object_list[i].invitem == newobj) {
			rings[RING_INVENTORY]->curobjinlist = i;
			return;
		}
	}
}

void setup_objectlist_startposition2(int16_t newobj) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (inventry_objects_list[rings[RING_INVENTORY]->current_object_list[i].invitem].object_number == newobj) {
			rings[RING_INVENTORY]->curobjinlist = i;
			return;
		}
	}
}

int32_t have_i_got_object(int16_t object_number) {
	if (object_number >= PUZZLE_ITEM1_COMBO1 && object_number <= PUZZLE_ITEM8_COMBO2)
		return (lara.puzzleitemscombo >> (object_number - PUZZLE_ITEM1_COMBO1)) & 1;

	if (object_number >= PUZZLE_ITEM1 && object_number <= PUZZLE_ITEM12)
		return lara.puzzleitems[object_number - PUZZLE_ITEM1];

	if (object_number >= KEY_ITEM1_COMBO1 && object_number <= KEY_ITEM8_COMBO2)
		return (lara.keyitemscombo >> (object_number - KEY_ITEM1_COMBO1)) & 1;

	if (object_number >= KEY_ITEM1 && object_number <= KEY_ITEM12)
		return (lara.keyitems >> (object_number - KEY_ITEM1)) & 1;

	if (object_number >= PICKUP_ITEM1_COMBO1 && object_number <= PICKUP_ITEM4_COMBO2)
		return (lara.pickupitemscombo >> (object_number - PICKUP_ITEM1_COMBO1)) & 1;

	if (object_number >= PICKUP_ITEM1 && object_number <= PICKUP_ITEM4)
		return (lara.pickupitems >> (object_number - PICKUP_ITEM1)) & 1;

	if (object_number >= QUEST_ITEM1 && object_number <= QUEST_ITEM6)
		return (lara.questitems >> (object_number - QUEST_ITEM1)) & 1;

	if (object_number == CROWBAR_ITEM)
		return lara.crowbar;

	return 0;
}

void remove_inventory_item(int16_t object_number) {
	// TRNG `Customize= CUST_SET_INV_ITEM, <slot>` - the slot is INVARIABLE:
	// "items that will remain in the inventory after it is used, like the
	// Binoculars" (manual p. 286). This is the single choke point every "used
	// it up" path goes through - the key hole, the puzzle hole, the waterskin
	// pour, the quest items - which is why the property is honoured here rather
	// than at each of them, and it matches the manual's comparison: the
	// binoculars are invariable precisely because nothing ever removes them.
	//
	// Mists of Avalon's Croft Manor treasure door is the case that found this:
	// TWO KEY_HOLE2 items flank one door and both want the same "Treasure Room
	// Key" (KEY_ITEM2, slot 204), which levels 2, 3 and 4 all mark invariable.
	// Unimplemented, the first lock ate the key and the door was unopenable.
	//
	// Scope note: this also makes the NG "remove inventory item" flipeffect a
	// no-op for a marked slot. That combination is contradictory in a script and
	// no installed level writes it - checked: no MoA TriggerGroup uses
	// flipeffect 47 at all - so there is nothing to distinguish them against
	// yet. If a level ever needs the two to differ, the flipeffect is the one
	// that should win, and it should pass a flag through to here.
	if (object_number >= 0 && object_number < NUMBER_OBJECTS &&
	        get_game_mod_level_misc_info(gfCurrentLevel)->invariable_inventory_slot[object_number]) {
		if (T4P_GETENV("T4P_DEBUG_INVENTORY_TRACE")) {
			fprintf(stderr, "INVARIABLE: kept object slot %d (CUST_SET_INV_ITEM)\n", (int32_t)object_number);
			fflush(stderr);
		}
		return;
	}

	if (object_number >= PUZZLE_ITEM1_COMBO1 && object_number <= PUZZLE_ITEM8_COMBO2)
		lara.puzzleitemscombo &= ~(1 << (object_number - PUZZLE_ITEM1_COMBO1));
	else if (object_number >= PUZZLE_ITEM1 && object_number <= PUZZLE_ITEM12) {
		if (lara.puzzleitems[object_number - PUZZLE_ITEM1])
			lara.puzzleitems[object_number - PUZZLE_ITEM1] -= 1;
	} else if (object_number >= KEY_ITEM1_COMBO1 && object_number <= KEY_ITEM8_COMBO2)
		lara.keyitemscombo &= ~(1 << (object_number - KEY_ITEM1_COMBO1));
	else if (object_number >= KEY_ITEM1 && object_number <= KEY_ITEM11)	//why 11
		lara.keyitems &= ~(1 << (object_number - KEY_ITEM1));
	else if (object_number >= PICKUP_ITEM1_COMBO1 && object_number <= PICKUP_ITEM4_COMBO2)
		lara.pickupitemscombo &= ~(1 << (object_number - PICKUP_ITEM1_COMBO1));
	else if (object_number >= PICKUP_ITEM1 && object_number <= PICKUP_ITEM4)
		lara.pickupitems &= ~(1 << (object_number - PICKUP_ITEM1));
	else if (object_number >= QUEST_ITEM1 && object_number <= QUEST_ITEM6)
		lara.questitems &= ~(1 << (object_number - QUEST_ITEM1));
}

int32_t convert_obj_to_invobj(int16_t obj) {
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (inventry_objects_list[i].object_number == obj)
			return i;
	}

	return INV_MEMCARD_LOAD_ITEM;
}

void draw_compass() {
	DrawThreeDeeObject2D(int32_t((float)phd_centerx / 256.0F * 60.0F + inventry_xpos), phd_centery + inventry_ypos, INV_COMPASS_ITEM, 128, 0, 0, 0, 0, 0);
}

// The picture under the diary's panel, 0xC41966 .. 0xC419E8: the SAVE GAME item at a quarter of the width.
void TrepDrawDiaryPicture(int32_t shade) {
	int32_t y = int32_t((float)phd_centery / 120.0F * 256.0F) + inventry_ypos;
	y -= (y >> 3) + (y >> 4);
	DrawThreeDeeObject2D((phd_centerx + inventry_xpos) >> 2, y, INV_MEMCARD_SAVE_ITEM, shade, 0xA000, 0x8000, 0x7000, 96, 16);
}

void do_examine_mode() {
	INVOBJ* objme;
	int16_t saved_scale, invitem;

	static int32_t RULES_YPOS = font_height;
	static int32_t SCROLL_YPOS = font_height * 5;

	examine_mode += 8;

	if (examine_mode > 128)
		examine_mode = 128;

	invitem = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
	objme = &inventry_objects_list[invitem];
	saved_scale = objme->scale1;


	NGTextSite site(NG_TEXT_SITE_EXAMINE);
	switch (invitem) {
		case INV_EXAMINE1_ITEM:
			saved_scale = objme->scale1;
			objme->scale1 = trep_extras.examine1_own ? trep_extras.examine1_scale : 300;
			DrawThreeDeeObject2D(int32_t(((float)phd_centerx / 256) * 256 + inventry_xpos), int32_t(((float)phd_centery / 120 * 256 + inventry_ypos) / 2),
			                     INV_EXAMINE1_ITEM, examine_mode, trep_extras.examine1_own ? trep_extras.examine1_xrot : 0x8000,
			                     trep_extras.examine1_own ? trep_extras.examine1_yrot : 0x4000, trep_extras.examine1_own ? trep_extras.examine1_zrot : 0x4000, 96, 0);
			objme->scale1 = saved_scale;
			break;

		case INV_EXAMINE2_ITEM:
			saved_scale = objme->scale1;
			objme->scale1 = 300;
			DrawThreeDeeObject2D(int32_t(((float)phd_centerx / 256) * 256 + inventry_xpos), int32_t(((float)phd_centery / 120 * 256 + inventry_ypos) / 2),
			                     INV_EXAMINE2_ITEM, examine_mode, 0, 0, 0, 0, 0);
			objme->scale1 = saved_scale;
			PrintString(phd_centerx, RULES_YPOS, 5, GetFixedStringForTextID(TXT_RULES1), FF_CENTER);
			PrintString(phd_centerx, RULES_YPOS + phd_winheight / 2, 5, GetFixedStringForTextID(TXT_RULES2), FF_CENTER);
			break;

		case INV_EXAMINE3_ITEM:
			saved_scale = objme->scale1;
			objme->scale1 = 400;
			DrawThreeDeeObject2D(int32_t(((float)phd_centerx / 256) * 256 + inventry_xpos), int32_t(((float)phd_centery / 120 * 256 + inventry_ypos) / 2 - 8),
			                     INV_EXAMINE3_ITEM, examine_mode, 0x8000, 0x4000, 0x4000, 96, 0);
			objme->scale1 = saved_scale;
			PrintString(phd_centerx, SCROLL_YPOS, 8, GetFixedStringForTextID(TXT_PETEPOO), FF_CENTER);
			break;

		case INV_MEMCARD_LOAD_ITEM:
			if (trep_extras.diary_screen)
				TrepDrawDiary(examine_mode);
			break;
	}

	if (go_deselect) {
		SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
		go_deselect = 0;
		examine_mode = 0;
	}
}

void dels_give_lara_items_cheat() {
	if (objects[CROWBAR_ITEM].loaded)
		lara.crowbar = 1;

	if (objects[CLOCKWORK_BEETLE].loaded)
		lara.mechanical_scarab = 1;

	for (int32_t i = 0; i < ((PUZZLE_ITEM12 - PUZZLE_ITEM1) + 1); i++) {
		if (objects[PUZZLE_ITEM1 + i].loaded)
			lara.puzzleitems[i] = 1;
	}

	for (int32_t i = 0; i < ((KEY_ITEM12 - KEY_ITEM1) + 1); i++) {
		if (objects[KEY_ITEM1 + i].loaded)
			lara.keyitems |= 1 << i;
	}

	for (int32_t i = 0; i < ((PICKUP_ITEM4 - PICKUP_ITEM1) + 1); i++) {
		if (objects[PICKUP_ITEM1 + i].loaded)
			lara.pickupitems |= 1 << i;
	}

	for (int32_t i = 0; i < ((QUEST_ITEM6 - QUEST_ITEM1) + 1); i++) {
		if (objects[QUEST_ITEM1 + i].loaded)
			lara.questitems |= 1 << i;
	}

	if (objects[WATERSKIN1_EMPTY].loaded)
		lara.small_water_skin = 1;

	if (objects[WATERSKIN2_EMPTY].loaded)
		lara.big_water_skin = 1;

	lara.pickupitemscombo = 0;
	lara.puzzleitemscombo = 0;
	lara.keyitemscombo = 0;
}

void use_current_item() {
	int32_t OldBinocular;
	int16_t invobject, gmeobject;

	OldBinocular = BinocularRange;
	oldLaraBusy = 0;
	BinocularRange = 0;
	lara_item->mesh_bits = -1;
	invobject = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
	gmeobject = inventry_objects_list[invobject].object_number;

	// NGLE
	if (NGTestSelectedInventoryObjectAndManagementReplaced(gmeobject))
		return;

	// TRNG's Lara's Diary: the item its Diary= record names is chosen like any
	// other (the end of this routine) and opens on Lara's next stand-still frame,
	// through TRNG's patch 0x53 (NGProcessUsedInventoryItem, from
	// UseInventoryItems). Until log 1162 the port opened it from here, wherever
	// Lara was; on Windows she says "No" unless she stands (the port's ruling:
	// follow TRNG).

	// TRNG's numeric patch 0x65 (0x43E0C5): in harpoon mode the crossbow can
	// be taken out in any water (log 781).
	if (lara.water_status == LW_ABOVE_WATER || lara.water_status == LW_WADE ||
	        (gmeobject == CROSSBOW_ITEM && NGHarpoonEnabled())) {
		if (gmeobject == PISTOLS_ITEM) {
			lara.request_gun_type = WEAPON_PISTOLS;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_PISTOLS)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}

		if (gmeobject == SHOTGUN_ITEM) {
			lara.request_gun_type = WEAPON_SHOTGUN;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_SHOTGUN)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}

		if (gmeobject == UZI_ITEM) {
			lara.request_gun_type = WEAPON_UZI;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_UZI)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}

		if (gmeobject == SIXSHOOTER_ITEM) {
			lara.request_gun_type = WEAPON_REVOLVER;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_REVOLVER)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}

		if (gmeobject == GRENADE_GUN_ITEM) {
			lara.request_gun_type = WEAPON_GRENADE;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_GRENADE)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}

		if (gmeobject == CROSSBOW_ITEM) {
			lara.request_gun_type = WEAPON_CROSSBOW;

			if (lara.gun_status == LG_NO_ARMS && lara.gun_type == WEAPON_CROSSBOW)
				lara.gun_status = LG_DRAW_GUNS;

			return;
		}
	}

	if (gmeobject == FLARE_INV_ITEM) {
		if (lara.gun_status == LG_NO_ARMS && lara_item->current_anim_state != AS_ALL4S && lara_item->current_anim_state != AS_CRAWL &&
		        lara_item->current_anim_state != AS_ALL4TURNL && lara_item->current_anim_state != AS_ALL4TURNR &&
		        lara_item->current_anim_state != AS_CRAWLBACK && lara_item->current_anim_state != AS_CRAWL2HANG) {
			if (lara.gun_type != WEAPON_FLARE) {
				input = IN_FLARE;
				LaraGun();
				input = 0;
			}
		} else
			SayNo();
	} else if (invobject == INV_BINOCULARS_ITEM) {
		if ((lara_item->current_anim_state == AS_STOP && lara_item->anim_number == LARA_ANIM_BREATH || lara.IsDucked && !(input & IN_DUCK))) {
			oldLaraBusy = 1;
			BinocularRange = 128;

			if (lara.gun_status != LG_NO_ARMS)
				lara.gun_status = LG_UNDRAW_GUNS;
		}

		if (OldBinocular)
			BinocularRange = OldBinocular;
		else
			BinocularOldCamera = camera.old_type;
	} else if (invobject == INV_SMALLMEDI_ITEM) {
		if ((lara_item->hit_points <= 0 || lara_item->hit_points >= 1000) && !lara.poisoned) {
			SayNo();
			return;
		}

		if (lara.num_small_medipack != -1)
			lara.num_small_medipack--;

		lara.dpoisoned = 0;
		// FLEP "Change healing system": the exe's amount (0x43E2E8).
		lara_item->hit_points += NGFlepExePatches()->medi_small_inv_heal;

		if (lara_item->hit_points > 1000)
			lara_item->hit_points = 1000;

		SoundEffect(SFX_MENU_MEDI, 0, SFX_ALWAYS);
		savegame.Game.HealthUsed++;

		SpotCamKeepMedipack();
		NGSetUsedSmallMedipack();
	} else  if (invobject == INV_BIGMEDI_ITEM) {
		if ((lara_item->hit_points <= 0 || lara_item->hit_points >= 1000) && !lara.poisoned) {
			SayNo();
			return;
		}

		if (lara.num_large_medipack != -1)
			lara.num_large_medipack--;

		lara.dpoisoned = 0;
		lara_item->hit_points += NGFlepExePatches()->medi_large_inv_heal;   // 0x43E329

		if (lara_item->hit_points > 1000)
			lara_item->hit_points = 1000;

		SoundEffect(SFX_MENU_MEDI, 0, SFX_ALWAYS);
		savegame.Game.HealthUsed++;

		SpotCamKeepMedipack();
		NGSetUsedLargeMedipack();
	} else
		GLOBAL_inventoryitemchosen = gmeobject;
}

void DEL_picked_up_object(int16_t objnum) {	//notice fallthroughs
	int32_t lf;

	// TRNG 1.3.1.0's patch on this routine's first instruction (0x43E380, numeric
	// patch 0x166 -> 0x100dbfee, log 1246): GT_PICKED_UP_ITEM, before the item is
	// counted. Under ClassicInventory too, whose own routine would take the
	// original's hook away (the port's ruling).
	NGNotifyPickedUpItem(objnum);

	// ClassicInventory games: the plugin replaces this routine with its own
	// pickup rule, whose amounts the level can set. Done for weapons and
	// ammunition (log 730); everything else falls through to tomb4's rule.
	if (NGCinvPickedUpObject(objnum))
		return;

	// A TRNG game: every weapon's and every box's amount is the level's
	// (Customize=CUST_AMMO), with TRNG's own defaults otherwise - log 779.
	if (NGPickedUpWeaponOrAmmo(objnum))
		return;

	switch (objnum) {
		case WATERSKIN1_EMPTY:
			lara.small_water_skin = 1;
			break;

		case WATERSKIN2_EMPTY:
			lara.big_water_skin = 1;
			break;

		case UZI_ITEM:

			if (!(lara.uzis_type_carried & W_PRESENT))
				lara.uzis_type_carried = W_PRESENT | W_AMMO1;
			[[fallthrough]];
		case UZI_AMMO_ITEM:

			if (lara.num_uzi_ammo != -1)
				lara.num_uzi_ammo += NGFlepExePatches()->pickup_uzi_ammo;   // 30; AoD Redux 90 (0x43E3C4, log 785)

			break;

		case PISTOLS_ITEM:

			if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE")) {
				fprintf(stderr, "PISTOL_TRACE: DEL_picked_up_object(PISTOLS_ITEM) gc=%u\n", (uint32_t)GlobalCounter);
				fflush(stderr);
			}

			if (!(lara.pistols_type_carried & W_PRESENT))
				lara.pistols_type_carried = W_PRESENT | W_AMMO1;

			if (trep_extras.pistols_counted)
				lara.num_pistols_ammo += trep_extras.pistols_pickup;   // 0x43E3E3
			else
				lara.num_pistols_ammo = -1;
			break;

		case PISTOLS_AMMO_ITEM:   // tomb4 has no such pickup; 0x43E371 (log 1300)
			if (trep_extras.pistols_counted)
				lara.num_pistols_ammo += trep_extras.pistols_pickup;
			break;

		case SHOTGUN_ITEM:

			if (!(lara.shotgun_type_carried & W_PRESENT))
				lara.shotgun_type_carried = W_PRESENT | W_AMMO1;
			[[fallthrough]];
		case SHOTGUN_AMMO1_ITEM:

			if (lara.num_shotgun_ammo1 != -1)
				lara.num_shotgun_ammo1 += 36;

			break;

		case SHOTGUN_AMMO2_ITEM:

			if (lara.num_shotgun_ammo2 != -1)
				lara.num_shotgun_ammo2 += 36;

			break;

		case SIXSHOOTER_ITEM:

			if (!(lara.sixshooter_type_carried & W_PRESENT))
				lara.sixshooter_type_carried = W_PRESENT | W_AMMO1;
			[[fallthrough]];
		case SIXSHOOTER_AMMO_ITEM:

			if (lara.num_revolver_ammo != -1)
				lara.num_revolver_ammo += NGFlepExePatches()->pickup_revolver_ammo;   // 6; AoD Redux 12

			break;

		case CROSSBOW_ITEM:

			if (!(lara.crossbow_type_carried & W_PRESENT))
				lara.crossbow_type_carried = W_PRESENT | W_AMMO1;
			[[fallthrough]];
		case CROSSBOW_AMMO1_ITEM:

			if (lara.num_crossbow_ammo1 != -1)
				lara.num_crossbow_ammo1 += 10;

			break;

		case CROSSBOW_AMMO2_ITEM:

			if (lara.num_crossbow_ammo2 != -1)
				lara.num_crossbow_ammo2 += 10;

			break;

		case CROSSBOW_AMMO3_ITEM:

			if (lara.num_crossbow_ammo3 != -1)
				lara.num_crossbow_ammo3 += 10;

			break;

		case GRENADE_GUN_ITEM:

			if (!(lara.grenade_type_carried & W_PRESENT))
				lara.grenade_type_carried = W_PRESENT | W_AMMO1;

			// The exe gives TEN with the gun (0x43E498 `add word [...], 0Ah`)
			// and four with a box (0x43E4DC). The decompilation ran the gun
			// into the box's case - four - until log 779.
			if (lara.num_grenade_ammo1 != -1)
				lara.num_grenade_ammo1 += NGFlepExePatches()->pickup_grenade_gun;   // 10; AoD Redux 4

			break;

		case GRENADE_GUN_AMMO1_ITEM:

			if (lara.num_grenade_ammo1 != -1)
				lara.num_grenade_ammo1 += 4;

			break;

		case GRENADE_GUN_AMMO2_ITEM:

			if (lara.num_grenade_ammo2 != -1)
				lara.num_grenade_ammo2 += NGFlepExePatches()->pickup_grenade_ammo2;   // 4; AoD Redux 2

			break;

		case GRENADE_GUN_AMMO3_ITEM:

			if (lara.num_grenade_ammo3 != -1)
				lara.num_grenade_ammo3 += NGFlepExePatches()->pickup_grenade_ammo3;   // 4; AoD Redux 2

			break;

		case FLARE_INV_ITEM:

			if (lara.num_flares != -1)
				lara.num_flares += NGFlepExePatches()->flare_pickup_amount;

			break;

		case LASERSIGHT_ITEM:
			lf = (lara.pistols_type_carried | lara.uzis_type_carried | lara.shotgun_type_carried | lara.sixshooter_type_carried |
			      lara.crossbow_type_carried | lara.grenade_type_carried) & W_LASERSIGHT;

			if (!lf)
				lara.lasersight = 1;

			break;

		case BIGMEDI_ITEM:

			if (lara.num_large_medipack != -1)
				lara.num_large_medipack++;

			break;

		case SMALLMEDI_ITEM:

			if (lara.num_small_medipack != -1)
				lara.num_small_medipack++;

			break;

		case BINOCULARS_ITEM:
			lara.binoculars = 1;
			break;

		case CROWBAR_ITEM:
			lara.crowbar = 1;
			break;

		case CLOCKWORK_BEETLE:
			lara.mechanical_scarab |= 1;
			break;

		case CLOCKWORK_BEETLE_COMBO1:
			lara.mechanical_scarab |= 2;
			break;

		case CLOCKWORK_BEETLE_COMBO2:
			lara.mechanical_scarab |= 4;
			break;

		case EXAMINE1:
			lara.examine1 = 1;
			break;

		case EXAMINE2:
			lara.examine2 = 1;
			break;

		case EXAMINE3:
			lara.examine3 = 1;
			break;

		default:

			if (objnum >= PUZZLE_ITEM1_COMBO1 && objnum <= PUZZLE_ITEM8_COMBO2)
				lara.puzzleitemscombo |= 1 << (objnum - PUZZLE_ITEM1_COMBO1);
			else if (objnum >= PUZZLE_ITEM1 && objnum <= PUZZLE_ITEM12)
			{
				// A byte: at 255 one more would leave her with none (log 1246).
				if (!ng_script_is_trng || (uint8_t)lara.puzzleitems[objnum - PUZZLE_ITEM1] != 255)
					lara.puzzleitems[objnum - PUZZLE_ITEM1]++;
			}
			else if (objnum >= KEY_ITEM1_COMBO1 && objnum <= KEY_ITEM8_COMBO2)
				lara.keyitemscombo |= 1 << (objnum - KEY_ITEM1_COMBO1);
			else if (objnum >= PICKUP_ITEM1_COMBO1 && objnum <= PICKUP_ITEM4_COMBO2)
				lara.pickupitemscombo |= 1 << (objnum - PICKUP_ITEM1_COMBO1);
			else if (objnum >= KEY_ITEM1 && objnum <= KEY_ITEM12)
				lara.keyitems |= 1 << (objnum - KEY_ITEM1);
			else if (objnum >= PICKUP_ITEM1 && objnum <= PICKUP_ITEM4)
				lara.pickupitems |= 1 << (objnum - PICKUP_ITEM1);
			else if (objnum >= QUEST_ITEM1 && objnum <= QUEST_ITEM6)
				lara.questitems |= 1 << (objnum - QUEST_ITEM1);
	}
}

// --- TRNG CombineItems= rules, layered over the stock 23-row table ---------
//
// A rule names OBJECT slots; the ring works in inventory indices, so map each
// index to its object through inventry_objects_list. A rule is symmetric: the
// ring offers COMBINE on either half and the partner ring accepts the other,
// exactly as the stock table is used by handle_inventry_menu.
static int32_t NGInvIndexForObject(int32_t object_number) {
	if (object_number < 0) {
		return -1;
	}
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		if (inventry_objects_list[i].object_number == object_number) {
			return i;
		}
	}
	return -1;
}

// The CombineItems= rule joining these two inventory indices, or NULL.
static const NG_COMBINE_ITEMS *NGCombineRuleFor(int32_t inv1, int32_t inv2) {
	if (inv1 < 0 || inv1 >= NUM_INVOBJ || inv2 < 0 || inv2 >= NUM_INVOBJ) {
		return NULL;
	}
	const int32_t obj1 = inventry_objects_list[inv1].object_number;
	const int32_t obj2 = inventry_objects_list[inv2].object_number;
	if (obj1 < 0 || obj2 < 0) {
		return NULL;
	}
	for (int32_t i = 0; i < NGCombineItemsCount(gfCurrentLevel); i++) {
		const NG_COMBINE_ITEMS *r = NGGetCombineItems(gfCurrentLevel, i);
		if ((r->first_slot == obj1 && r->second_slot == obj2) ||
		    (r->first_slot == obj2 && r->second_slot == obj1)) {
			return r;
		}
	}
	return NULL;
}

// Does any CombineItems= rule name this inventory index as a half? That is
// what earns an item the COMBINE option, which the stock options_table only
// grants to the fixed combo slots and weapons.
int32_t NGCombineRuleNamesItem(int32_t inv) {
	if (inv < 0 || inv >= NUM_INVOBJ) {
		return 0;
	}
	const int32_t obj = inventry_objects_list[inv].object_number;
	if (obj < 0) {
		return 0;
	}
	for (int32_t i = 0; i < NGCombineItemsCount(gfCurrentLevel); i++) {
		const NG_COMBINE_ITEMS *r = NGGetCombineItems(gfCurrentLevel, i);
		if (r->first_slot == obj || r->second_slot == obj) {
			return 1;
		}
	}
	return 0;
}

// The CombineItems= rule whose FINAL item is this inventory index, or NULL.
// TRNG grants that final item OPT_SEPARATE exactly as it grants the two halves
// OPT_COMBINE, so a rule runs in both directions: decoded from the shipped
// 1.2.2.0 DLL's script-command 0x26 handler (0x1005beee - the three slots go
// through tomb4's convert_obj_to_invobj at 0x43E950, then `or dl, 8` on each
// half and `or al, 0x10` on the final, both written into options_table).
// Coyote Creek 2's Canyon Bridge is built on the separate direction: the Tool
// Box splits into Volcanic Pistol + Tool Box, that into Alien Ore + Empty Tool
// Box, and only the Empty Tool Box combines with the Rock (a stock row) to make
// the weight for the hook.
static const NG_COMBINE_ITEMS *NGCombineRuleMaking(int32_t inv) {
	if (inv < 0 || inv >= NUM_INVOBJ) {
		return NULL;
	}
	const int32_t obj = inventry_objects_list[inv].object_number;
	if (obj < 0) {
		return NULL;
	}
	for (int32_t i = 0; i < NGCombineItemsCount(gfCurrentLevel); i++) {
		const NG_COMBINE_ITEMS *r = NGGetCombineItems(gfCurrentLevel, i);
		if (r->final_slot == obj && !r->one_way) {
			return r;
		}
	}
	return NULL;
}

// Does any CombineItems= rule PRODUCE this inventory index? That is what earns
// an item the SEPARATE option, which the stock options_table only grants to the
// fixed combined slots (lasersight weapons, waterskins).
int32_t NGCombineRuleMakesItem(int32_t inv) {
	return NGCombineRuleMaking(inv) != NULL;
}

// Is this inventory index combinable RIGHT NOW under a CombineItems= rule,
// i.e. does Lara also hold the other half?
static int32_t NGCombineRuleCurrentlyCombinable(int32_t inv) {
	if (inv < 0 || inv >= NUM_INVOBJ) {
		return 0;
	}
	const int32_t obj = inventry_objects_list[inv].object_number;
	if (obj < 0) {
		return 0;
	}
	for (int32_t i = 0; i < NGCombineItemsCount(gfCurrentLevel); i++) {
		const NG_COMBINE_ITEMS *r = NGGetCombineItems(gfCurrentLevel, i);
		int32_t other = -1;
		if (r->first_slot == obj) {
			other = r->second_slot;
		} else if (r->second_slot == obj) {
			other = r->first_slot;
		}
		// "Does Lara hold the other half" is asked of the RING, as tomb4's own
		// loop over the combine table does (have_i_got_item on the row's
		// inventory index) - TRNG appends its rules to that table. Asking
		// have_i_got_object() instead knew puzzle / key / pickup / quest items
		// and the crowbar only, so a rule with a weapon, a medipack or an
		// examine item for a half never offered COMBINE (log 758).
		if (other >= 0) {
			const int32_t other_inv = NGInvIndexForObject(other);
			if (other_inv >= 0 && have_i_got_item((int16_t)other_inv)) {
				return 1;
			}
		}
	}
	return 0;
}

int32_t is_item_currently_combinable(int16_t obj) {
	if (NGCombineRuleCurrentlyCombinable(obj)) {
		return 1;
	}

	if (obj < INV_WATERSKIN1_EMPTY_ITEM || obj > INV_WATERSKIN2_5_ITEM) {
		for (int32_t i = 0; i < 23; i++) {
			if (dels_handy_combine_table[i].item1 == obj && have_i_got_item(dels_handy_combine_table[i].item2))
				return 1;

			if (dels_handy_combine_table[i].item2 == obj && have_i_got_item(dels_handy_combine_table[i].item1))
				return 1;
		}
	} else if (obj > INV_WATERSKIN1_3_ITEM) {
		for (int32_t i = 0; i < 4; i++) {
			if (have_i_got_item(i + INV_WATERSKIN1_EMPTY_ITEM))
				return 1;
		}
	} else {
		for (int32_t i = 0; i < 6; i++) {
			if (have_i_got_item(i + INV_WATERSKIN2_EMPTY_ITEM))
				return 1;
		}
	}

	return 0;
}

int32_t do_these_objects_combine(int32_t obj1, int32_t obj2) {
	if (NGCombineRuleFor(obj1, obj2)) {
		return 1;
	}

	for (int32_t i = 0; i < 23; i++) {
		if (dels_handy_combine_table[i].item1 == obj1 && dels_handy_combine_table[i].item2 == obj2)
			return 1;

		if (dels_handy_combine_table[i].item1 == obj2 && dels_handy_combine_table[i].item2 == obj1)
			return 1;
	}

	return 0;
}

void combine_these_two_objects(int16_t obj1, int16_t obj2) {
	int32_t i;

	// A CombineItems= rule: both halves leave the inventory, the final item
	// arrives, and the ring reopens on it - the shape of every stock
	// combine_routine, with the level's own slots instead of fixed ones.
	//
	// The combine routine TRNG puts in the rule's table row (DLL 0x1006c6fb;
	// 0x1005770c in 1.2.2.6, the same code) is three calls of its inventory
	// routine: ONE LESS of each half, ONE MORE of the final item. Until log
	// 758 this used tomb4's remove_inventory_item, which knows puzzle / key /
	// pickup / quest items only - any other half stayed in the inventory and
	// the result could be made again and again - and the final item arrived
	// through the pickup rule (a weapon with ammunition, flares by the dozen).
	// The DLL's routine also does not ask about CUST_SET_INV_ITEM: an
	// "invariable" half is consumed by a combine.
	if (const NG_COMBINE_ITEMS *rule = NGCombineRuleFor(obj1, obj2)) {
		NGInventoryItemOp(rule->first_slot, NG_INV_OP_REMOVE, 0);
		NGInventoryItemOp(rule->second_slot, NG_INV_OP_REMOVE, 0);
		NGInventoryItemOp(rule->final_slot, NG_INV_OP_ADD, 0);
		if (rule->one_way)
			NGDronesCombined();
		construct_object_list();
		int32_t final_inv = NGInvIndexForObject(rule->final_slot);
		if (final_inv >= 0) {
			setup_objectlist_startposition((int16_t)final_inv);
		}
		handle_object_changeover(RING_INVENTORY);
		return;
	}

	for (i = 0; i < 23; i++) {
		if (dels_handy_combine_table[i].item1 == obj1 &&
		        dels_handy_combine_table[i].item2 == obj2)
			break;

		if (dels_handy_combine_table[i].item1 == obj2 &&
		        dels_handy_combine_table[i].item2 == obj1)
			break;
	}

	dels_handy_combine_table[i].combine_routine(0);
	construct_object_list();
	setup_objectlist_startposition(dels_handy_combine_table[i].combined_item);
	handle_object_changeover(RING_INVENTORY);
}

void seperate_object(int16_t obj) {
	int32_t i;

	// A CombineItems= rule run backwards: the final item leaves the inventory
	// and both halves arrive - the mirror of combine_these_two_objects(), and
	// the shape of every stock combine_routine's flag=1 branch. The caller
	// (draw_inventory_item's fade-out) runs handle_object_changeover() after
	// us, as it does for the stock path.
	// The same DLL routine with its flag set: one more of each half, one less
	// of the final item. A weapon half arrives as its PRESENT bit - no
	// ammunition comes with it (log 758; before, the pickup rule gave some).
	if (const NG_COMBINE_ITEMS *rule = NGCombineRuleMaking(obj)) {
		NGInventoryItemOp(rule->first_slot, NG_INV_OP_ADD, 0);
		NGInventoryItemOp(rule->second_slot, NG_INV_OP_ADD, 0);
		NGInventoryItemOp(rule->final_slot, NG_INV_OP_REMOVE, 0);
		construct_object_list();
		int32_t first_inv = NGInvIndexForObject(rule->first_slot);
		if (first_inv >= 0) {
			setup_objectlist_startposition((int16_t)first_inv);
		}
		return;
	}

	for (i = 0; i < 23; i++) {
		if (dels_handy_combine_table[i].combined_item == obj)
			break;
	}

	dels_handy_combine_table[i].combine_routine(1);
	construct_object_list();
	setup_objectlist_startposition(dels_handy_combine_table[i].item1);
}

void draw_ammo_selector() {
	INVOBJ* objme;
	int32_t xpos;
	int16_t yrot;
	char buf[256];

	if (!ammo_selector_flag)
		return;

	xpos = (2 * phd_centerx - OBJLIST_SPACING) >> 1;

	if (num_ammo_slots == 2)
		xpos -= OBJLIST_SPACING / 2;
	else if (num_ammo_slots == 3)
		xpos -= OBJLIST_SPACING;

	for (int32_t i = 0; i < num_ammo_slots; i++) {
		objme = &inventry_objects_list[ammo_object_list[i].invitem];

		if (i == *current_ammo_type) {
			if (objme->flags & 2)
				ammo_object_list[i].yrot += NGFlepExePatches()->inv_ammo_spin;   // 1022 (0x43D89B, log 745)
		} else
			spinback(&ammo_object_list[i].yrot);

		yrot = ammo_object_list[i].yrot;

		if (i == *current_ammo_type) {
			if (ammo_object_list[i].amount == -1)
				sprintf(buf, GetFixedStringForTextID(TXT_Unlimited_s), InvObjectName((int32_t)(objme - inventry_objects_list)));
			else
				sprintf(buf, "%d x %s", ammo_object_list[i].amount, InvObjectName((int32_t)(objme - inventry_objects_list)));

			if (ammo_selector_fade_val)
				PrintString(phd_centerx, font_height + phd_centery + 2 * font_height - 9, 8, buf, FF_CENTER);

			DrawThreeDeeObject2D(int32_t((float)phd_centerx / 256.0F * 64.0F + inventry_xpos + xpos),
			                     int32_t((float)phd_centery / 120.0F * 190.0F + inventry_ypos), ammo_object_list[i].invitem, ammo_selector_fade_val, 0, yrot, 0, 0, 0);
		} else
			DrawThreeDeeObject2D(int32_t((float)phd_centerx / 256.0F * 64.0F + inventry_xpos + xpos),
			                     int32_t((float)phd_centery / 120.0F * 190.0F + inventry_ypos), ammo_object_list[i].invitem, ammo_selector_fade_val, 0, yrot, 0, 1, 0);

		xpos += OBJLIST_SPACING;
	}
}

// T4P_DEBUG_COMBINE="<objslot>,<objslot>@<inventory frame>" - run the
// combine of two OBJECT slots Lara holds through the same
// do_these_objects_combine / combine_these_two_objects the partner ring
// uses, without driving the ring. Lives here, not in the game loop,
// because the rings only exist while the inventory is open. Written for
// CombineItems= (log 573); pair it with T4P_DEBUG_INV_RING.
// Since log 915 it also runs while the ClassicInventory ring is being browsed
// (the menu handler is not called then), and prints what the combine changed.
static bool T4PDebugCombineHook() {
	static int32_t combine_frames = 0;
	static bool combine_done = false;
	if (const char* dbg_c = T4P_GETENV("T4P_DEBUG_COMBINE")) {
		combine_frames++;
		int32_t o1 = -1, o2 = -1, at = -1;
		// One slot only, "<objslot>@<frame>": select that item and build its
		// PARTNER ring, as choosing COMBINE in the menu would (log 582).
		if (!combine_done && sscanf(dbg_c, "%d@%d", &o1, &at) == 2 && !strchr(dbg_c, ',') && combine_frames >= at) {
			combine_done = true;
			int32_t i1 = NGInvIndexForObject(o1);
			for (int32_t k = 0; k < rings[RING_INVENTORY]->numobjectsinlist; k++) {
				if (rings[RING_INVENTORY]->current_object_list[k].invitem == i1)
					rings[RING_INVENTORY]->curobjinlist = k;
			}
			construct_combine_object_list();
		}
		if (!combine_done && sscanf(dbg_c, "%d,%d@%d", &o1, &o2, &at) == 3 && combine_frames >= at) {
			combine_done = true;
			int32_t i1 = NGInvIndexForObject(o1), i2 = NGInvIndexForObject(o2);
			if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF")) {   // the plugin's table (log 1262)
				int16_t result = -1;
				const bool fits = i1 >= 0 && i2 >= 0 && NGCinvComboTry(i1, i2, &result);
				fprintf(stderr, "COMBINE: obj %d(inv %d) + obj %d(inv %d) -> %s\n", o1, i1, o2, i2, fits ? "done" : "they do not fit");
				fflush(stderr);
				if (fits) NGCinvRebuildOn(result);
				return fits;
			}
			int32_t can = (i1 >= 0 && i2 >= 0) ? do_these_objects_combine(i1, i2) : -1;
			fprintf(stderr, "COMBINE: obj %d(inv %d, combinable_now=%d) + obj %d(inv %d, combinable_now=%d) -> rule=%d\n",
			        o1, i1, i1 >= 0 ? is_item_currently_combinable((int16_t)i1) : -1,
			        o2, i2, i2 >= 0 ? is_item_currently_combinable((int16_t)i2) : -1, can);
			fflush(stderr);
			if (can == 1) {
				const int32_t r = (i1 >= INV_PUZZLE1_COMBO1_ITEM && i1 <= INV_PUZZLE8_COMBO2_ITEM) ? (i1 - INV_PUZZLE1_COMBO1_ITEM) / 2 : 0;
				const int32_t before = (uint8_t)lara.puzzleitems[r];
				combine_these_two_objects((int16_t)i1, (int16_t)i2);
				fprintf(stderr, "COMBINE: done (ring inventory=%d): puzzleitems[%d] %d -> %d, puzzle combo word 0x%04X, key items 0x%04X combo 0x%04X, pickups 0x%04X combo 0x%04X\n",
				        (int32_t)NGCinvActive(), r, before, (int32_t)(uint8_t)lara.puzzleitems[r], (uint32_t)(uint16_t)lara.puzzleitemscombo,
				        (uint32_t)(uint16_t)lara.keyitems, (uint32_t)(uint16_t)lara.keyitemscombo, (uint32_t)(uint16_t)lara.pickupitems,
				        (uint32_t)(uint16_t)lara.pickupitemscombo);
				fflush(stderr);
				return true;
			}
		}
	}
	return false;
}

void handle_inventry_menu() {
	int32_t num, opts, ypos, type;
	int16_t inv_item, ammo_item;

	if (T4PDebugCombineHook())
		return;

	// T4P_DEBUG_SEPARATE="<objslot>@<inventory frame>[;<objslot>@<frame>...]" -
	// the separate half of the above: print the option bits the ring would
	// offer for that OBJECT slot and then take it apart through
	// seperate_object(), so a whole CombineItems= chain can be walked in one
	// run without driving the option menu (which is unreliable under
	// T4P_DEBUG_INPUT). Pair with T4P_DEBUG_INV_RING.
	{
		static int32_t separate_frames = 0;
		static uint32_t separate_done_mask = 0;
		if (const char* dbg_s = T4P_GETENV("T4P_DEBUG_SEPARATE")) {
			separate_frames++;
			const char* p = dbg_s;
			for (int32_t step = 0; p && *p && step < 8; step++) {
				int32_t o1 = -1, at = -1;
				if (!(separate_done_mask & (1u << step)) &&
				        sscanf(p, "%d@%d", &o1, &at) == 2 && separate_frames >= at) {
					separate_done_mask |= (1u << step);
					int32_t i1 = NGInvIndexForObject(o1);
					int32_t opts = i1 >= 0 ? options_table[i1] : 0;
					fprintf(stderr, "SEPARATE: obj %d (inv %d) options=0x%x names_half=%d makes_item=%d\n",
					        o1, i1, opts, i1 >= 0 ? NGCombineRuleNamesItem(i1) : -1,
					        i1 >= 0 ? NGCombineRuleMakesItem(i1) : -1);
					fflush(stderr);
					if (i1 >= 0 && NGCombineRuleMakesItem(i1)) {
						seperate_object((int16_t)i1);
						handle_object_changeover(RING_INVENTORY);
						return;
					}
				}
				p = strchr(p, ';');
				if (p) p++;
			}
		}
	}

	if (rings[RING_AMMO]->ringactive) {
		PrintString(phd_centerx, phd_centery, 1, GetFixedStringForTextID(optmessages[5]), FF_CENTER);

		if (rings[RING_INVENTORY]->objlistmovement || rings[RING_AMMO]->objlistmovement)
			return;

		if (go_select) {
			inv_item = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
			ammo_item = rings[RING_AMMO]->current_object_list[rings[RING_AMMO]->curobjinlist].invitem;

			if (inv_item >= INV_WATERSKIN1_EMPTY_ITEM && inv_item <= INV_WATERSKIN1_3_ITEM &&	//small one selected
			        ammo_item >= INV_WATERSKIN2_EMPTY_ITEM && ammo_item <= INV_WATERSKIN2_5_ITEM) {	//combining with big one
				if (do_special_waterskin_combine(0)) {
					combine_type_flag = 2;
					combine_ring_fade_dir = 2;
					SoundEffect(SFX_MENU_COMBINE, 0, SFX_ALWAYS);
				}
			} else if (ammo_item >= INV_WATERSKIN1_EMPTY_ITEM && ammo_item <= INV_WATERSKIN1_3_ITEM &&	//big one selected
			           inv_item >= INV_WATERSKIN2_EMPTY_ITEM && inv_item <= INV_WATERSKIN2_5_ITEM) {			//combining with small one
				if (do_special_waterskin_combine(1)) {
					combine_type_flag = 2;
					combine_ring_fade_dir = 2;
					SoundEffect(SFX_MENU_COMBINE, 0, SFX_ALWAYS);
				}
			} else if (do_these_objects_combine(inv_item, ammo_item)) {
				combine_ring_fade_dir = 2;
				combine_type_flag = 1;
				combine_obj1 = inv_item;
				combine_obj2 = ammo_item;
				SoundEffect(SFX_MENU_COMBINE, 0, SFX_ALWAYS);
			} else {
				SayNo();
				combine_ring_fade_dir = 2;
			}
		}

		if (go_deselect) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			combine_ring_fade_dir = 2;
			go_deselect = 0;
		}

		return;
	}

	inv_item = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;

	for (int32_t i = 0; i < MAX_MENU_OPTIONS; i++) {
		current_options[i].type = 0;
		current_options[i].text = 0;
		cinv_option_entry[i] = 0;
	}

	num = 0;
	auto add_option = [&](int32_t type, const char *text) {
		if (num < MAX_MENU_OPTIONS) {
			current_options[num].type = type;
			current_options[num].text = (char *)text;
			num++;
		}
	};
	// A CombineItems= half gets COMBINE whatever its stock options say, and the
	// item a rule PRODUCES gets SEPARATE - TRNG writes both bits into
	// options_table when it parses the command (NGInvOptionsGet; an entry a
	// script wrote since the level started is taken as written, log 1188).
	opts = NGInvOptionsGet(inv_item);
	// ClassicInventory: the compass and a plugin-made item have none of tomb4's
	// actions (log 939; neither reached this menu before).
	const bool cinv_no_stock = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF") &&
	    (inventry_objects_list[inv_item].object_number == COMPASS_ITEM || NGCinvIsNewItem(inv_item));
	if (cinv_no_stock)
		opts = 0;

	if (ammo_active) {
		add_option(6, (char *)InvObjectName(ammo_object_list[num].invitem));
		add_option(7, (char *)InvObjectName(ammo_object_list[num].invitem));

		if (opts & 0x80 || opts & 0x100) {
			add_option(8, (char *)InvObjectName(ammo_object_list[num].invitem));
		}

		current_selected_option = *current_ammo_type;
	} else {
		if (opts & 0x1000) {
			add_option(9, GetFixedStringForTextID(optmessages[6]));
		}

		if (opts & 0x2000) {
			add_option(10, GetFixedStringForTextID(optmessages[7]));
		}

		if (opts & 0x20) {
			// 0xC48E80: the third line of the LOAD GAME item is the diary's.
			const char *diary = inv_item == INV_MEMCARD_LOAD_ITEM && num == 2 && trep_extras.diary_label >= 0 ? TrepExtraString(trep_extras.diary_label) : NULL;
			add_option(11, diary ? diary : GetFixedStringForTextID(optmessages[8]));
		}

		if (opts & 4) {
			add_option(1, GetFixedStringForTextID(optmessages[0]));
		}

		if (opts & 2) {
			add_option(5, GetFixedStringForTextID(optmessages[4]));
		}

		// ClassicInventory offers CHOOSE AMMO by the plugin's rule - any weapon
		// with ammunition to choose from, the one-type weapons included
		// (NGCinvChooseAmmoEnabled) - and shows a ring of it, not this list.
		const bool cinv_menu = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF");
		// ItemActiveState asks the conditions when the menu comes up and at Up / Down; the
		// port builds the menu every frame, so it keeps the answers in between (log 1263).
		if (cinv_menu) {
			static int32_t kept_item = -1, kept_loop = -2;
			NGCinvKeepConditions(true, kept_item != inv_item || kept_loop + 1 != cinv_loop_frame || go_up || go_down);
			kept_item = inv_item;
			kept_loop = cinv_loop_frame;
		}
		if (cinv_menu ? NGCinvChooseAmmoEnabled(inv_item)
		              : ((opts & 0xC0 || opts & 0x100) && NGCinvWeaponHasLoadedAmmo(inv_item))) {
			add_option(2, GetFixedStringForTextID((NGFlepExePatches()->hk_gun && opts & 0x80) ? NGFlepExePatches()->hk_choose_mode_string : optmessages[1]));
		}

		// ... and COMBINE / SEPARATE by its own table (log 1262), not by tomb4's options.
		if (cinv_menu ? NGCinvCombineOffered(inv_item) : (opts & 8) && is_item_currently_combinable(inv_item)) {
			add_option(3, GetFixedStringForTextID(optmessages[2]));
		}

		if (!cinv_menu && (opts & 1)) {
			add_option(3, GetFixedStringForTextID(optmessages[2]));
		}

		if (cinv_menu ? NGCinvSeparateEnabled(inv_item) : (opts & 0x10) != 0) {
			add_option(4, GetFixedStringForTextID(optmessages[3]));
		}

		// CUST_CINV_EXAMINE (log 901): an Examine the level adds comes after the
		// item's own actions - add_item_action gives it the sort index of the
		// actions the item already has. (An item with tomb4's own Examine keeps it
		// first, above.)
		if (cinv_menu && !(opts & 0x20) && NGCinvItemHasExamineRecord(inv_item)) {
			add_option(11, GetFixedStringForTextID(optmessages[8]));
		}
	}

	// ClassicInventory: the level's CUST_CINV_ITEM_ACTION records - an action it
	// switched off is not offered, and one it renamed shows the level's text.
	if (!ammo_active && NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF")) {
		int32_t kept = 0;
		for (int32_t i = 0; i < num; i++) {
			int32_t action = 0;
			switch (current_options[i].type) {
			case 1:  action = NG_CINV_ACTION_USE; break;
			case 5:  action = NG_CINV_ACTION_EQUIP; break;
			case 2:  action = NG_CINV_ACTION_CHOOSE_AMMO; break;
			case 3:  action = NG_CINV_ACTION_COMBINE; break;
			case 4:  action = NG_CINV_ACTION_SEPARATE; break;
			case 11: action = NG_CINV_ACTION_EXAMINE; break;
			case 9:  action = NG_CINV_ACTION_LOAD_GAME; break;
			case 10: action = NG_CINV_ACTION_SAVE_GAME; break;
			default: break;
			}
			// (CHOOSE AMMO, COMBINE and SEPARATE were asked above, with their own tests.)
			const bool asked = action == NG_CINV_ACTION_CHOOSE_AMMO || action == NG_CINV_ACTION_COMBINE || action == NG_CINV_ACTION_SEPARATE;
			if (action && !asked && !NGCinvActionEnabled(inv_item, action)) continue;
			current_options[kept] = current_options[i];
			if (action) {
				if (const char *own = NGCinvActionName(inv_item, action)) current_options[kept].text = (char *)own;
			}
			kept++;
		}
		for (int32_t i = kept; i < num && i < MAX_MENU_OPTIONS; i++) {
			current_options[i].type = 0;
			current_options[i].text = 0;
		}
		num = kept;

		// The actions the level's records add to the item (log 939), each a line
		// with the record's text - an action a record does not name has NO line
		// (text::add_text drops an empty text) but is still one of the menu's
		// entries: Mystery of the Dark Pyramid's examine item has one below
		// "Examine". (The plugin restyles its texts by the action's index there,
		// so with such an entry the wrong text takes the highlight; the port
		// highlights by entry and shows none for it.)
		int32_t extra[NG_CINV_MAX_ITEM_ACTIONS];
		const int32_t nextra = cinv_extra_actions(inv_item, opts, extra);
		for (int32_t i = 0; i < nextra && num < MAX_MENU_OPTIONS; i++) {
			const char *own = NGCinvListActionName(inv_item, extra[i]);
			if (!own && extra[i] == NG_CINV_ACTION_USE && NGCinvHealthAddsUse(inv_item))
				own = GetFixedStringForTextID(optmessages[0]);   // customize_health names its action USE (log 1259)
			cinv_option_entry[num] = extra[i];
			// Load and Save run tomb4's panels, as the item's own do.
			add_option(extra[i] == NG_CINV_ACTION_LOAD_GAME ? 9 : extra[i] == NG_CINV_ACTION_SAVE_GAME ? 10 : 20, own ? own : "");
		}

		// The order: the plugin sorts an item's actions by sort index when the
		// item comes out (ItemActivateState::start) - by default the order they
		// were made in, which a record's SortIndex replaces. Only when a record
		// added a line or gave one of these lines an index; else tomb4's order.
		{
			const auto line_entry = [&](int32_t i) -> int32_t {
				if (cinv_option_entry[i]) return cinv_option_entry[i];
				switch (current_options[i].type) {
				case 1:  return NG_CINV_ACTION_USE;
				case 5:  return NG_CINV_ACTION_EQUIP;
				case 2:  return NG_CINV_ACTION_CHOOSE_AMMO;
				case 3:  return NG_CINV_ACTION_COMBINE;
				case 4:  return NG_CINV_ACTION_SEPARATE;
				case 11: return NG_CINV_ACTION_EXAMINE;
				case 9:  return NG_CINV_ACTION_LOAD_GAME;
				case 10: return NG_CINV_ACTION_SAVE_GAME;
				default: return 0;
				}
			};
			bool sort = nextra > 0;
			for (int32_t i = 0; i < num && !sort; i++) {
				const int32_t e = line_entry(i);
				if (e && NGCinvListActionSortIndex(inv_item, e) >= 0) sort = true;
			}
			if (sort) {
				int32_t list[NG_CINV_MAX_ITEM_ACTIONS], key[MAX_MENU_OPTIONS];
				const int32_t nl = NGCinvItemActionList(inv_item, list, NG_CINV_MAX_ITEM_ACTIONS);
				for (int32_t i = 0; i < num; i++) {
					const int32_t e = line_entry(i);
					int32_t k = i > 0 ? key[i - 1] : 0;   // a line the plugin's list does not know keeps its place
					for (int32_t p = 0; p < nl; p++) if (e && list[p] == e) { k = p; break; }
					if (e == NG_CINV_ACTION_USE && NGCinvHealthAddsUse(inv_item)) k = -1;   // "make it the first action"
					const int32_t own = e ? NGCinvListActionSortIndex(inv_item, e) : -1;
					key[i] = own >= 0 ? own : k;
				}
				for (int32_t i = 1; i < num; i++) {   // stable
					const MENUTHANG o = current_options[i];
					const int32_t e = cinv_option_entry[i], k = key[i];
					int32_t at = i;
					while (at > 0 && key[at - 1] > k) {
						current_options[at] = current_options[at - 1];
						cinv_option_entry[at] = cinv_option_entry[at - 1];
						key[at] = key[at - 1];
						at--;
					}
					current_options[at] = o;
					cinv_option_entry[at] = e;
					key[at] = k;
				}
			}
		}
		NGCinvKeepConditions(false, false);
		if (current_selected_option >= num) current_selected_option = num > 0 ? num - 1 : 0;
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			// CINV_MENU: the lines, when they or the highlight change.
			static int32_t last_sig = -1;
			int32_t sig = inv_item * 131 + current_selected_option * 7 + num;
			for (int32_t i = 0; i < num; i++) sig = sig * 31 + current_options[i].type * 5 + cinv_option_entry[i];
			if (sig != last_sig) {
				last_sig = sig;
				fprintf(stderr, "CINV_MENU: loop=%d item %d, %d lines, highlight %d:", NGCinvLoopFrame(), (int32_t)inv_item, num, current_selected_option);
				for (int32_t i = 0; i < num; i++) fprintf(stderr, " [%d/%d '%s']", current_options[i].type, cinv_option_entry[i], current_options[i].text ? current_options[i].text : "");
				fprintf(stderr, "\n");
				fflush(stderr);
			}
		}
	}

	ypos = phd_centery - font_height;

	if (num == 1)
		ypos += font_height;
	else if (num == 2)
		ypos += font_height >> 1;

	// ClassicInventory: the lines go where the plugin's text slots put them.
	const char *menu_texts[8];
	for (int32_t i = 0; i < num && i < 8; i++)
		menu_texts[i] = current_options[i].text;

	// (The ammo-type list of CHOOSE AMMO - option types 6..8 - is not the action
	// menu: the plugin shows a ring of ammo items there. It keeps the stock
	// mid-screen place, clear of the stock ammo strip below it.)
	const bool ammo_list = num > 0 && current_options[0].type >= 6 && current_options[0].type <= 8;

	if (ammo_list || !NGCinvPrintActionMenu(num < 8 ? num : 8, current_selected_option, menu_texts)) {
		for (int32_t i = 0; i < num; i++) {
			if (i == current_selected_option)
				PrintString(phd_centerx, ypos, 1, current_options[i].text, FF_CENTER);
			else
				PrintString(phd_centerx, ypos, 5, current_options[i].text, FF_CENTER);

			ypos += font_height;
		}
	}

	if (menu_active) {
		if (rings[RING_INVENTORY]->objlistmovement || rings[RING_AMMO]->objlistmovement)
			return;

		// ClassicInventory: the MENU_CHANGE sound, which an item can replace with
		// its own (state.cpp ItemActiveState::input); choosing an action has no
		// sound of its own there.
		const bool cinv_sounds = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF");

		if (go_up && current_selected_option) {
			current_selected_option--;
			if (cinv_sounds) NGCinvPlayEvent(NG_CINV_SFX_MENU_CHANGE, inv_item);
			else SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
		}

		if (go_down && current_selected_option < num - 1) {
			current_selected_option++;
			if (cinv_sounds) NGCinvPlayEvent(NG_CINV_SFX_MENU_CHANGE, inv_item);
			else SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
		}

		if (current_selected_option < 0)
			current_selected_option = 0;
		if (current_selected_option >= MAX_MENU_OPTIONS)
			current_selected_option = MAX_MENU_OPTIONS - 1;

		if (ammo_active) {
			if (go_left && current_selected_option > 0) {
				current_selected_option--;
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}

			if (go_right && current_selected_option < num - 1) {
				current_selected_option++;
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}

			if (current_selected_option < 0)
				current_selected_option = 0;
			if (current_selected_option >= MAX_MENU_OPTIONS)
				current_selected_option = MAX_MENU_OPTIONS - 1;

			*current_ammo_type = current_selected_option;
		}

		if (go_select) {
			type = current_options[current_selected_option].type;

			if (type != 5 && type != 1 && !cinv_sounds)
				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);

			// ClassicInventory: CHOOSE AMMO and COMBINE open the plugin's context
			// ring, SEPARATE runs its ring fade - not the stock lists (log 729).
			if (cinv_sounds && (type == 2 || type == 3 || type == 4)) {
				go_select = 0;
				if (type == 4) NGCinvBeginSeparate();
				else NGCinvBeginContext(type == 2 ? CINV_CTX_AMMO : CINV_CTX_COMBO);
				return;
			}

			switch (type) {
				case 20: {
					// An action a level's record added to the item (log 939).
					const int32_t e = cinv_option_entry[current_selected_option];
					menu_active = 0;
					const bool screen = e == NG_CINV_ACTION_STATISTICS || e == NG_CINV_ACTION_OPTIONS || e == NG_CINV_ACTION_CONTROLS;
					if (screen)
						cinv_menu_mode = 0;   // the item is out with no menu while that screen is up
					cinv_do_extra_action(e);
					cinv_screen_from_menu = screen;   // ... and comes back to it (NGCinvScreenBackToMenu)
					cinv_screen_menu_line = current_selected_option;
					break;
				}

				case 2:
					rings[RING_INVENTORY]->ringactive = 0;
					ammo_active = 1;
					Stashedcurrent_selected_option = current_selected_option;
					StashedCurrentPistolsAmmoType = CurrentPistolsAmmoType;
					StashedCurrentUziAmmoType = CurrentUziAmmoType;
					StashedCurrentRevolverAmmoType = CurrentRevolverAmmoType;
					StashedCurrentShotGunAmmoType = CurrentShotGunAmmoType;
					StashedCurrentGrenadeGunAmmoType = CurrentGrenadeGunAmmoType;
					StashedCurrentCrossBowAmmoType = CurrentCrossBowAmmoType;
					break;

				case 9:
					loading_or_saving = 1;
					break;

				case 10:
					loading_or_saving = 2;
					break;

				case 11:
					examine_mode = 1;
					stats_mode = 0;
					NGCinvExamineReset();   // ClassicInventory: replay the zoom-in
					break;

				case 6:
				case 7:
				case 8:
					ammo_active = 0;
					rings[RING_INVENTORY]->ringactive = 1;
					current_selected_option = 0;
					break;

				case 3:
					construct_combine_object_list();
					rings[RING_INVENTORY]->ringactive = 0;
					rings[RING_AMMO]->ringactive = 1;
					ammo_selector_flag = 0;
					menu_active = 0;
					combine_ring_fade_dir = 1;
					break;

				case 4:
					seperate_type_flag = 1;
					normal_ring_fade_dir = 2;
					break;

				case 5:
				case 1:
					menu_active = 0;
					cinv_used_entry = 0;   // the item's own USE / EQUIP
					use_inv_item = true;
					break;
			}
		}

		if (go_deselect) {
			if (ammo_active) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				go_deselect = 0;
				ammo_active = 0;
				rings[RING_INVENTORY]->ringactive = 1;
				CurrentPistolsAmmoType = StashedCurrentPistolsAmmoType;
				CurrentUziAmmoType = StashedCurrentUziAmmoType;
				CurrentRevolverAmmoType = StashedCurrentRevolverAmmoType;
				CurrentShotGunAmmoType = StashedCurrentShotGunAmmoType;
				CurrentGrenadeGunAmmoType = StashedCurrentGrenadeGunAmmoType;
				CurrentCrossBowAmmoType = StashedCurrentCrossBowAmmoType;
				current_selected_option = Stashedcurrent_selected_option;
			}
		}
	}
}

void draw_current_object_list(int32_t ringnum) {
	INVOBJ* objme;
	int32_t n, maxobj, xoff, shade, minobj, objmeup, nummeup, activenum;
	int16_t ymeup, yrot;
	char textbufme[128];

	if (rings[ringnum]->numobjectsinlist <= 0)
		return;

	if (ringnum == RING_AMMO) {
		ammo_selector_fade_val = 0;
		ammo_selector_fade_dir = 0;

		if (combine_ring_fade_dir == 1) {
			if (combine_ring_fade_val < 128)
				combine_ring_fade_val += 32;

			if (combine_ring_fade_val > 128) {
				combine_ring_fade_val = 128;
				combine_ring_fade_dir = 0;
			}
		} else if (combine_ring_fade_dir == 2) {
			if (combine_ring_fade_val > 0)
				combine_ring_fade_val -= 32;

			if (combine_ring_fade_val <= 0) {
				combine_ring_fade_val = 0;
				combine_ring_fade_dir = 0;

				if (combine_type_flag)
					normal_ring_fade_dir = 2;
				else {
					rings[RING_INVENTORY]->ringactive = 1;
					menu_active = 1;
					rings[RING_AMMO]->ringactive = 0;
					handle_object_changeover(0);
				}

				rings[RING_AMMO]->ringactive = 0;
			}
		}
	} else {
		if (normal_ring_fade_dir == 1) {
			if (normal_ring_fade_val < 128)
				normal_ring_fade_val += 32;

			if (normal_ring_fade_val > 128) {
				normal_ring_fade_val = 128;
				normal_ring_fade_dir = 0;
				rings[RING_INVENTORY]->ringactive = 1;
				menu_active = 1;
			}
		} else if (normal_ring_fade_dir == 2) {
			if (normal_ring_fade_val > 0)
				normal_ring_fade_val -= 32;

			if (normal_ring_fade_val <= 0) {
				normal_ring_fade_val = 0;
				normal_ring_fade_dir = 1;

				if (combine_type_flag == 1) {
					combine_type_flag = 0;
					combine_these_two_objects((int16_t)combine_obj1, (int16_t)combine_obj2);
				} else if (combine_type_flag == 2) {
					combine_type_flag = 0;
					construct_object_list();
					setup_objectlist_startposition((int16_t)combine_obj1);
				} else if (seperate_type_flag)
					seperate_object(rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem);

				handle_object_changeover(RING_INVENTORY);
			}
		}
	}

	minobj = 0;
	maxobj = 0;
	xoff = 0;
	n = 0;

	if (rings[ringnum]->numobjectsinlist != 1)
		xoff = (OBJLIST_SPACING * rings[ringnum]->objlistmovement) >> 16;

	if (rings[ringnum]->numobjectsinlist == 2) {
		minobj = -1;
		maxobj = 0;
		n = rings[ringnum]->curobjinlist - 1;
	}

	if (rings[ringnum]->numobjectsinlist == 3 || rings[ringnum]->numobjectsinlist == 4) {
		minobj = -2;
		maxobj = 1;
		n = rings[ringnum]->curobjinlist - 2;
	}

	if (rings[ringnum]->numobjectsinlist >= 5) {
		minobj = -3;
		maxobj = 2;
		n = rings[ringnum]->curobjinlist - 3;
	}

	if (n < 0)
		n += rings[ringnum]->numobjectsinlist;

	if (rings[ringnum]->objlistmovement < 0)
		maxobj++;

	for (int32_t i = minobj; i <= maxobj; i++) {
		if (minobj == i) {
			if (rings[ringnum]->objlistmovement < 0)
				shade = 0;
			else
				shade = rings[ringnum]->objlistmovement >> 9;
		} else if (i == minobj + 1 && maxobj != minobj + 1) {
			if (rings[ringnum]->objlistmovement < 0)
				shade = 128 - ((-128 * rings[ringnum]->objlistmovement) >> 16);
			else
				shade = 128;
		} else if (i == maxobj) {
			if (rings[ringnum]->objlistmovement < 0)
				shade = (-128 * rings[ringnum]->objlistmovement) >> 16;
			else
				shade = 128 - (int16_t)(rings[ringnum]->objlistmovement >> 9);
		} else
			shade = 128;

		if (!minobj && !maxobj)
			shade = 128;

		if (ringnum == RING_AMMO && combine_ring_fade_val < 128 && shade)
			shade = combine_ring_fade_val;
		else if (ringnum == RING_INVENTORY && normal_ring_fade_val < 128 && shade)
			shade = normal_ring_fade_val;

		objme = &inventry_objects_list[rings[ringnum]->current_object_list[n].invitem];

		if (!i) {
			// Single source of truth shared with the ClassicInventory ring
			// (NGCinvDrawRingText); see newinv_item_display_count above.
			nummeup = newinv_item_display_count(objme->object_number);

			const bool is_medi = objme->object_number == SMALLMEDI_ITEM || objme->object_number == BIGMEDI_ITEM;

			if (NGFlepExePatches()->inv_medipack_health_bar && nummeup > 0) {
				// The exe-carried hook on the "%d x %s" line (Quest of Gold, log 702):
				// FlashIt, then the HUD's own DrawHealthBar with gun_status forced to
				// LG_READY for the call, so the bar shows - and flashes below 251 hp.
				if (is_medi) {
					const int32_t flash = FlashIt();
					const int16_t old_gun_status = lara.gun_status;
					lara.gun_status = LG_READY;
					DrawHealthBar(flash);
					lara.gun_status = old_gun_status;
				}
			} else if (tomb4.hpbar_inv && is_medi)
				S_DrawHealthBar(lara_item->hit_points / 10);

			if (nummeup) {
				if (nummeup == -1)
					sprintf(textbufme, GetFixedStringForTextID(TXT_Unlimited_s), InvObjectName((int32_t)(objme - inventry_objects_list)));
				else
					sprintf(textbufme, "%d x %s", nummeup, InvObjectName((int32_t)(objme - inventry_objects_list)));
			} else
				sprintf(textbufme, InvObjectName((int32_t)(objme - inventry_objects_list)));

			if (ringnum == RING_INVENTORY)
				objmeup = int32_t(phd_centery - float(phd_winymax + 1) / 16.0F * 3.0F);
			else
				objmeup = int32_t(phd_centery + float(phd_winymax + 1) / 16.0F * 3.0F);

			// Stock colour 8 is the exe's "inventory title" palette pair; a
			// level can move the item name to another one with
			// Customize=CUST_SET_TEXT_COLOR, TT_ITEM_NAME, <CL_>. Mists of
			// Avalon points it at CL_METAL (5, the "inventory item" pair),
			// which its own FLEP palette paints turquoise.
			NGTextSite site(NG_TEXT_SITE_ITEM_NAME);
			PrintString(phd_centerx, objmeup, (uint16_t)NGTextTypeColor(NG_TT_ITEM_NAME, 8), textbufme, FF_CENTER);
		}

		if (!i && !rings[ringnum]->objlistmovement) {
			if (objme->flags & 2)
				rings[ringnum]->current_object_list[n].yrot += NGFlepExePatches()->inv_item_spin;   // 1022 (0x43CA9E, log 745)
		} else
			spinback(&rings[ringnum]->current_object_list[n].yrot);

		yrot = rings[ringnum]->current_object_list[n].yrot;
		ymeup = ringnum == RING_INVENTORY ? 42 : 190;

		if (rings[ringnum]->objlistmovement)
			activenum = rings[ringnum]->objlistmovement <= 0 ? 1 : -1;
		else
			activenum = 0;

		if (i == activenum) {
			if (rings[ringnum]->current_object_list[n].bright < 160)
				rings[ringnum]->current_object_list[n].bright += 16;

			if (rings[ringnum]->current_object_list[n].bright > 160)
				rings[ringnum]->current_object_list[n].bright = 160;
		} else {
			if (rings[ringnum]->current_object_list[n].bright > 32)
				rings[ringnum]->current_object_list[n].bright -= 16;

			if (rings[ringnum]->current_object_list[n].bright < 32)
				rings[ringnum]->current_object_list[n].bright = 32;
		}

		DrawThreeDeeObject2D(int32_t((((float)phd_centerx / 256.0F) * 256 + inventry_xpos) + xoff + i * OBJLIST_SPACING),
		                     int32_t((float)phd_centery / 120.0F * ymeup + inventry_ypos),
		                     rings[ringnum]->current_object_list[n].invitem,
		                     shade, 0, yrot, 0, rings[ringnum]->current_object_list[n].bright, 0);

		n++;

		if (n >= rings[ringnum]->numobjectsinlist)
			n = 0;
	}

	if (rings[ringnum]->ringactive) {
		if (rings[ringnum]->numobjectsinlist != 1) {
			if (ringnum == RING_AMMO) {
				if (combine_ring_fade_val != 128)
					return;
			}

			if (rings[ringnum]->objlistmovement > 0)
				rings[ringnum]->objlistmovement += 8192;

			if (rings[ringnum]->objlistmovement < 0)
				rings[ringnum]->objlistmovement -= 8192;

			if (go_left) {
				if (!rings[ringnum]->objlistmovement) {
					SoundEffect(SFX_MENU_ROTATE, 0, SFX_ALWAYS);
					rings[ringnum]->objlistmovement += 8192;

					if (ammo_selector_flag)
						ammo_selector_fade_dir = 2;
				}
			}

			if (go_right) {
				if (!rings[ringnum]->objlistmovement) {
					SoundEffect(SFX_MENU_ROTATE, 0, SFX_ALWAYS);
					rings[ringnum]->objlistmovement -= 8192;

					if (ammo_selector_flag)
						ammo_selector_fade_dir = 2;
				}
			}

			if (rings[ringnum]->objlistmovement >= 65536) {
				rings[ringnum]->curobjinlist--;

				if (rings[ringnum]->curobjinlist < 0)
					rings[ringnum]->curobjinlist = rings[ringnum]->numobjectsinlist - 1;

				rings[ringnum]->objlistmovement = 0;

				if (ringnum == RING_INVENTORY)
					handle_object_changeover(0);
			} else if (rings[ringnum]->objlistmovement < -65535) {
				rings[ringnum]->curobjinlist++;

				if (rings[ringnum]->curobjinlist >= rings[ringnum]->numobjectsinlist)
					rings[ringnum]->curobjinlist = 0;

				rings[ringnum]->objlistmovement = 0;

				if (ringnum == RING_INVENTORY)
					handle_object_changeover(0);
			}
		}
	}
}

// Should the paused game scene show through the inventory instead of TR4's
// background image? See the call site in S_CallInventory2 for the reasoning and
// the caveat about using plugin presence as a proxy.
bool NGInventoryShouldShowGameScene() {

	if (const char *force = T4P_GETENV("T4P_DEBUG_INVENTORY_BACKGROUND")) {
		if (strcmp(force, "scene") == 0) return true;
		if (strcmp(force, "mono") == 0) return false;   // force the flat picture
	}

	// The backdrop is now a CAPTURED STILL, not a live re-render: the world is
	// rendered once into the offscreen scene framebuffer on the first inventory
	// frame (see the S_CallInventory2 loop) and blitted every frame after. That
	// is the real engine's CreateMonoScreen -> S_DisplayMonoScreen architecture,
	// which is why the frozen scene can show through behind the ring.
	//
	// Default to the scene (authentic TR4 look). A level that declares its own
	// flat CUST_BACKGROUND inventory image gets that picture instead - unless it
	// also asks to keep the game screen, which is an explicit request for the
	// scene (and BKGDF_SEMI_TRANSPARENT then blends the picture over it). The
	// record's IGNORE flags are read as none at parse, as TRNG reads them (log 977).
	// A picture with holes shows the scene in them, and one that cannot be loaded
	// leaves the exe's backdrop (log 1216; it left a black one here).
	return NGInventoryBackgroundShowsScene();
}

void NGCaptureGameSceneToMonoFB() {
	// One-shot: render the frozen world into the offscreen scene framebuffer so
	// S_DisplayMonoScreen can blit it behind the ring / pause / load-save menus.
	// The real engine's CreateMonoScreen. Shared by every screen that freezes the
	// world (inventory, pause). No-op once captured, or when the level wants its
	// flat CUST_BACKGROUND picture instead.
	//
	// Only the FIRST frame's DrawRooms yields geometry (measured: the per-frame
	// world state the control loop maintains is not run inside these menu loops),
	// so the one good render is taken to a texture and reused every frame after.
	// Call once per menu frame, right before S_DisplayMonoScreen; the gate makes
	// every call after the first cheap.
	if (BGFXHasMonoSceneCapture() || !NGInventoryShouldShowGameScene()) {
		return;
	}

	// Matrices first: DrawRooms draws Lara as part of the room's item list and
	// reads what CalcLaraMatrices sets up.
	CalcLaraMatrices(0);
	phd_PushUnitMatrix();
	CalcLaraMatrices(1);
	phd_PopMatrix();

	// Redirect the world's draw commands into the offscreen scene FB (a lower
	// bgfx view id than the backbuffer blit, so the same present renders the
	// world first, then samples it).
	BGFXSetCommandTargetFramebuffer(BGFXGetMonoSceneFramebuffer());
	DrawRooms(camera.pos.room_number);

	// Both flushes are needed: the unsorted bucket (room geometry) and the sorted
	// list (transparencies), which early-outs on !SortCount.
	AddBGFXDrawCommand(false, false);
	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);
	InitialiseSortList();

	// Back to the backbuffer for the blit + menu, and mark the still ready.
	BGFXSetCommandTargetFramebuffer(BGFX_INVALID_HANDLE);
	BGFXMarkMonoSceneCaptured();
}

// T4P_DEBUG_CINV_KEYS="<frame>:<key>[+<n>];..." (log 728; keys select, deselect,
// up, down, left, right, option = the inventory key). One entry: its frame, its
// hold (0 = one press on that frame), its key name; `k` moves to the next entry.
static int32_t cinv_dbg_key_frame = 0;   // inventory frames, counted at the top of the loop
static const char *NGCinvDebugKeyEntry(const char *&k, int32_t &f, int32_t &hold) {
	f = atoi(k);
	const char *name = strchr(k, ':');
	if (!name) { k = nullptr; return nullptr; }
	name++;
	const char *end = strchr(name, ';');
	const char *plus = strchr(name, '+');
	hold = (plus && (!end || plus < end)) ? atoi(plus + 1) : 0;
	k = end ? end + 1 : nullptr;
	return name;
}

// The top of each inventory frame, before anything reads the keys: count the
// frame; the inventory key's one press (it is read before the per-frame block
// below - log 895's "option", one frame earlier in the frame than it was), and a
// HELD key, "<key>+<n>": its bit in `input` for n frames and in `dbinput` on the
// first, as a player holds it - tomb4's debounce then makes the presses (Up / Down
// once, Left / Right repeating, Select / Deselect on the release). Log 961.
static void NGCinvDebugKeysTop() {
	const char *dbg_keys = T4P_GETENV("T4P_DEBUG_CINV_KEYS");
	if (!dbg_keys) return;
	cinv_dbg_key_frame = NGCinvActive() ? cinv_dbg_key_frame + 1 : 0;
	for (const char *k = dbg_keys; k && *k; ) {
		int32_t f = 0, hold = 0;
		const char *name = NGCinvDebugKeyEntry(k, f, hold);
		if (!name) break;
		const bool option = !strncmp(name, "option", 6);
		if (hold <= 0 && !option) continue;
		const int32_t n = hold > 0 ? hold : 1;
		if (cinv_dbg_key_frame < f || cinv_dbg_key_frame >= f + n) continue;
		int32_t bit = 0;
		if (!strncmp(name, "select", 6)) bit = IN_SELECT;
		else if (!strncmp(name, "deselect", 8)) bit = IN_DESELECT;
		else if (!strncmp(name, "up", 2)) bit = IN_FORWARD;
		else if (!strncmp(name, "down", 4)) bit = IN_BACK;
		else if (!strncmp(name, "left", 4)) bit = IN_LEFT;
		else if (!strncmp(name, "right", 5)) bit = IN_RIGHT;
		else if (option) bit = IN_OPTION;
		input |= bit;
		if (cinv_dbg_key_frame == f) {
			dbinput |= bit;
			fprintf(stderr, "T4P_DEBUG_CINV_KEYS: frame %d key %.8s%s\n", cinv_dbg_key_frame, name, hold > 0 ? " (held)" : "");
			fflush(stderr);
		}
	}
}

int32_t S_CallInventory2() {
	int32_t val, return_value, flag;

	// T4P_DEBUG_CINV_DUMP: print the parsed ClassicInventory config for the
	// current level (Phase 2 verification), then continue with the normal
	// (still linear) inventory. Fires once per inventory open.
	// T4P_DEBUG_CINV_COMBO="first,second,final,extra,viceversa,separable,enabled,combineTG,separateTG"
	// (INV_ indices; -1 = none / IGNORE): give the current level one
	// CUST_CINV_COMBO group, as the script parser would (several, separated by ";").
	if (const char *dbg_combo = T4P_GETENV("T4P_DEBUG_CINV_COMBO")) {
		static bool combo_added = false;
		for (const char *p = combo_added ? nullptr : dbg_combo; p; p = strchr(p, ';') ? strchr(p, ';') + 1 : nullptr) {
			int32_t v[9] = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
			if (sscanf(p, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8]) < 3) continue;
			NGCinvSetCombo(gfCurrentLevel, { (int16_t)v[0], (int16_t)v[1], (int16_t)v[2], (int16_t)v[3], (int16_t)v[4],
			                                 (int16_t)v[5], (int16_t)v[6], (int16_t)v[7], (int16_t)v[8] });
			combo_added = true;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_CINV_DUMP")) {
		NGCinvDebugDump();
		if (NGCinvActive()) NGCinvDebugDumpCombos();
	}

	// T4P_DEBUG_WATER_SKINS="<small>,<big>": the skins as the inventory opens, in litres (-1 = she has none).
	if (const char *dbg_skins = T4P_GETENV("T4P_DEBUG_WATER_SKINS")) {
		int32_t s = -1, b = -1;
		if (sscanf(dbg_skins, "%d,%d", &s, &b) == 2 && s >= -1 && s <= 3 && b >= -1 && b <= 5) {
			lara.small_water_skin = (uint8_t)(s + 1);
			lara.big_water_skin = (uint8_t)(b + 1);
		}
	}

	val = 0;
	oldLaraBusy = lara.Busy;
	selection_test = (input & IN_SELECT) != 0;
	rings[RING_INVENTORY] = &pcring1;
	rings[RING_AMMO] = &pcring2;
	CreateMonoScreen();
	InventoryActive = 1;
	// Silence the minecart's looping ride SFX while the menu is up: gameplay
	// freezes, so a looping sample would otherwise keep rumbling on its channel.
	// No-op outside a minecart level; MoveCart re-triggers them when play resumes.
	NGMineCartStopLoopingSounds();
	QuadBikeStopLoopingSounds();
	SubmarineStopLoopingSounds();
	// Pause the level music stream while the inventory is open (classic TR4 let it
	// play on, but then the minecart ride music continues under the
	// paused menu). S_PauseAudio holds the stream in place; S_UnpauseAudio at the
	// close resumes it at the same position. SFX samples are unaffected, so the
	// ring's own menu sounds still play. A background with music of its own (log
	// 1216, started by CreateMonoScreen above) holds the level's by itself.
	if (S_NGBackgroundMusicOn())
		S_PluginBassPauseAll(true);
	else
		S_PauseAudio();
	init_new_inventry();
	NGCinvResetUI();   // pick a valid ClassicInventory ring for this open
	camera.number_frames = 2;
	return_value = 0;
	S_SetReverbType(1);

	// TEMP DEBUG (inventory scale repro): jump straight into examine mode
	// for a given INV_ item, bypassing ring navigation, then auto-exit
	// after a screenshot has had time to fire.
	// T4P_DEBUG_FORCE_USE_ITEM=<object slot> - "use" an inventory item without
	// driving the ring UI, which injected input cannot do reliably. Exercises the
	// real use_current_item() path, which is where the diary's inventory entry
	// point hangs. Sibling of T4P_DEBUG_FORCE_EXAMINE just below.
	if (const char *dbg_use = T4P_GETENV("T4P_DEBUG_FORCE_USE_ITEM")) {
		int16_t forced_slot = (int16_t)atoi(dbg_use);
		rings[RING_INVENTORY]->current_object_list[0].invitem = (int16_t)convert_obj_to_invobj(forced_slot);
		rings[RING_INVENTORY]->curobjinlist = 0;
		use_inv_item = true;
		fprintf(stderr, "T4P_DEBUG_FORCE_USE_ITEM: slot %d -> invitem %d\n",
		        forced_slot, (int32_t)rings[RING_INVENTORY]->current_object_list[0].invitem);
		fflush(stderr);
	}

	bool dbg_force_examine = T4P_GETENV("T4P_DEBUG_FORCE_EXAMINE") != nullptr;
	bool dbg_open_inventory = T4P_GETENV("T4P_DEBUG_OPEN_INVENTORY") != nullptr;
	if (dbg_force_examine) {
		int32_t forced_invitem = atoi(T4P_GETENV("T4P_DEBUG_FORCE_EXAMINE"));
		rings[RING_INVENTORY]->current_object_list[0].invitem = (int16_t)forced_invitem;
		rings[RING_INVENTORY]->curobjinlist = 0;
		examine_mode = 1;
	}

	int32_t trep_debug_frame = 0;
	while (!reset_flag && !val) {
		OBJLIST_SPACING = phd_centerx >> 1;

		if (dbg_force_examine || dbg_open_inventory) {
			// How long to hold it open. 40 frames (~1.3s) is too short to catch
			// with an external screenshot, so the value of the env var is used
			// as a frame count when it is numeric: T4P_DEBUG_OPEN_INVENTORY=600.
			static int32_t dbg_examine_frames = 0;
			static const int32_t dbg_hold_frames = [] {
				const char *v = T4P_GETENV("T4P_DEBUG_OPEN_INVENTORY");
				const int32_t n = v ? atoi(v) : 0;
				return n > 1 ? n : 40;
			}();

			if (++dbg_examine_frames > dbg_hold_frames) {
				val = 1;
			}
		}

		if (compass_settle_thang != BLOCK_SIZE)
			compass_settle_thang -= (QUARTER_CLICK_SIZE / 2);

		S_InitialisePolyList();
		SetDebounce = true;
		S_UpdateInput();
		input = inputBusy;
		NGCinvDebugKeysTop();   // T4P_DEBUG_CINV_KEYS: the inventory key, held keys (log 961)
		if (trep_extras.diary_screen)
			TrepDebugKeys(trep_debug_frame++);
		UpdatePulseColour();
		NGCinvPointersUpdate(GameTimer);   // the plugin's TimeSystem hands on the count before it adds this frame
		GameTimer++;

		// Is the ClassicInventory ring the active UI this frame? Active by default on
		// any level that declares the ClassicInventory plugin (NGCinvActive); set
		// T4P_DEBUG_CINV_OFF to fall back to the stock linear inventory (escape hatch
		// if a level's ring config ever misbehaves).
		const bool cinv_on = NGCinvActive() && !examine_mode && !T4P_GETENV("T4P_DEBUG_CINV_OFF");

		// (The debug view takes the inventory key itself: Escape leaves it and is
		// spent - NGCinvDebugInput, log 945.)
		if ((dbinput & IN_OPTION) && !cinv_dbg_on) {
			const bool menu_sub_state = ammo_active || rings[RING_AMMO]->ringactive;
			if (examine_mode && NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF")) {
				// The inventory key leaves the examine view back to the item
				// (ExamineState::input); it used to leave the inventory.
				NGCinvRequestExamineExit();
			} else if (cinv_on && NGCinvPassportOpen()) {
				// An open passport: the inventory key closes it, page by page.
				NGCinvPassportClose();
			} else if (cinv_on && NGCinvContextPhase() != 0) {
				// The context ring: the inventory key goes back to the item
				// (AmmoContextState / ComboContextState::input); nothing during a
				// ring change.
				NGCinvContextCancel();
			} else if (cinv_on && cinv_opt_on) {
				// The options screen takes the inventory key (draw_options decides when it ends).
			} else if (cinv_on && cinv_map_on && NGCinvActiveItemPhase() == 2 /* ACTIVE */) {
				// MapState::input: the inventory key leaves the map only if its record
				// lets it, and only once nothing moves.
				const NGCinvMap *map = NGCinvItemMap(cinv_act_invitem);
				if (map && map->cancelable && !NGCinvItemMoving()) {
					cinv_map_on = false;
					NGCinvBeginCancelFromInput();
				}
			} else if (cinv_on && !cinv_closing && (NGCinvActiveItemPhase() != 0 || cinv_want_close) && !menu_sub_state) {
				// An item is out. The inventory key sends it back to the ring
				// (state.cpp ItemActiveState::input); a second press then leaves.
				// While it is still moving the plugin takes no input at all.
				if (NGCinvActiveItemPhase() == 2 /* ACTIVE */ && !NGCinvItemMoving() && !cinv_want_close && !use_inv_item && !loading_or_saving) {
					menu_active = 0;
					cinv_menu_mode = 0;
					NGCinvBeginCancelFromInput();
				}
			} else if (cinv_on && !cinv_closing) {
				// Collapse the ring before leaving, instead of snapping shut. The exit
				// fires once NGCinvCloseState() reports done. The close itself starts in
				// NGCinvHandleInput, where IdleState::input reads the key: at once on an
				// idle ring, else once it is idle if the key is still held (log 961).
				cinv_menu_mode = 0;
				cinv_wait_close = true;
			} else if (!cinv_on) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				val = 1;
			}
		}

		if (MainThread.ended)
			return MainThread.ended;

		// The authentic TR4 backdrop is the paused game scene showing through
		// behind the ring (in the original, Plugin_ClassicInventory draws the ring
		// over TRNG's background: the exe's CreateMonoScreen, or TRNG's composite of
		// a Customize=CUST_BACKGROUND - patch 0xB6, log 977; AkyVMix02's
		// CB_INVENT_BACKGROUND_* handlers draw nothing). We
		// reproduce it without a plugin: capture the world ONCE into the offscreen
		// scene framebuffer, then blit that still every frame - the real engine's
		// CreateMonoScreen (capture) / S_DisplayMonoScreen (blit) architecture.
		//
		// T4P_DEBUG_INVENTORY_BACKGROUND=mono|scene forces the flat picture or the
		// scene; a level that declares a flat CUST_BACKGROUND image gets it.
		NGCaptureGameSceneToMonoFB();

		// T4P_DEBUG_INV_SAVE="<inventory frame>,<slot>": write a savegame with the inventory
		// open, as its save item does, without a key near the panel (log 1216). Slot >= 42.
		if (const char *dbg_save = T4P_GETENV("T4P_DEBUG_INV_SAVE")) {
			static int32_t dbg_save_frame = 0;
			int32_t at = -1, slot = -1;
			if (sscanf(dbg_save, "%d,%d", &at, &slot) == 2 && slot >= 42 && ++dbg_save_frame == at) {
				sgSaveGame();
				S_SaveGame(slot);
				fprintf(stderr, "T4P_DEBUG_INV_SAVE: saved to slot %d at inventory frame %d\n", slot, at);
				fflush(stderr);
			}
		}

		// Draw the backdrop for THIS frame: the captured scene (if available) or
		// TRNG's flat picture. On the capture frame above this blits the still
		// that was just rendered into the scene FB in the same present.
		S_DisplayMonoScreen();

		debounce_joystick();

		if (cinv_on) {
			// T4P_DEBUG_CINV_ACTIVATE="<frame>[,<frame>]": press Select at the first
			// inventory frame and Deselect at the second, so an item's activation and
			// cancel can be captured headlessly (pair with T4P_DEBUG_CINV_SELECT).
			if (const char *dbg_act = T4P_GETENV("T4P_DEBUG_CINV_ACTIVATE")) {
				int32_t f_on = -1, f_off = -1;
				sscanf(dbg_act, "%d,%d", &f_on, &f_off);
				if (NGCinvLoopFrame() == f_on) go_select = 1;
				if (NGCinvLoopFrame() == f_off) go_deselect = 1;
			}
			NGCinvTickActiveItem();
		}
		// T4P_DEBUG_CINV_KEYS="<frame>:<key>;..." - one key press at an inventory
		// frame: select, deselect, up, down, left, right. Unlike CINV_ACTIVATE it
		// also works in the action menu and in the examine view (log 728).
		// (A HELD key, "<frame>:<key>+<n>", and the inventory key are applied at the
		// top of the loop - NGCinvDebugKeysTop.)
		if (const char *dbg_keys = T4P_GETENV("T4P_DEBUG_CINV_KEYS")) {
			for (const char *k = dbg_keys; k && *k; ) {
				int32_t f = 0, hold = 0;
				const char *name = NGCinvDebugKeyEntry(k, f, hold);
				if (!name) break;
				if (f == cinv_dbg_key_frame && hold == 0 && strncmp(name, "option", 6)) {
					if (!strncmp(name, "select", 6)) go_select = 1;
					else if (!strncmp(name, "deselect", 8)) go_deselect = 1;
					else if (!strncmp(name, "up", 2)) go_up = 1;
					else if (!strncmp(name, "down", 4)) go_down = 1;
					else if (!strncmp(name, "left", 4)) go_left = 1;
					else if (!strncmp(name, "right", 5)) go_right = 1;
					fprintf(stderr, "T4P_DEBUG_CINV_KEYS: frame %d key %.8s\n", cinv_dbg_key_frame, name);
					fflush(stderr);
				}
			}
		}

		// DebugState (CUST_CINV_DEBUG, log 945): its keys, and whether this frame is
		// its - then no other state takes input, and the ring (or the examined item)
		// is drawn as it stands.
		const bool cinv_dbg_frame = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF") && NGCinvDebugInput();
		if (cinv_dbg_frame) {
			go_select = go_deselect = go_up = go_down = go_left = go_right = 0;
			if (examine_mode) NGCinvDrawExamine3D(); else NGCinvDrawRing3D();
		} else if (examine_mode) {
			// ClassicInventory levels examine inside the inventory presentation:
			// the item pulls toward the viewer (that is the enlargement) and the
			// border overlay stays up, as the plugin does. Everything else keeps
			// the stock close-up view.
			if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF"))
				NGCinvDrawExamine3D();
			else
				do_examine_mode();
		} else if (cinv_on) {
			// ClassicInventory ring (Phase 3). Two modes:
			//  - browsing: our own nav (Left/Right rotate, Up/Down switch rings),
			//    Select opens the item's action menu.
			//  - action menu: delegate to the stock handle_inventry_menu (Use/Equip/
			//    Examine/Combine/Choose-Ammo/Load/Save), drawing the ring behind it,
			//    with Deselect cancelling back to the ring.
			// Exit (IN_OPTION) is handled at the top of this loop. Active by default
			// for ClassicInventory levels; T4P_DEBUG_CINV_OFF forces the stock inventory.
			if (cinv_closing || cinv_want_close) {
				// Equip present bump or collapse in progress: just animate, no input.
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();
			}
			else if (NGCinvContextPhase() != 0) {
				// CHOOSE AMMO / COMBINE / SEPARATE: the plugin's context ring.
				NGCinvContextInput();
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();
			}
			else if (cinv_menu_mode && cinv_act_phase == CINV_ACT_ACTIVE && !NGCinvItemMoving() &&
			         !go_select && !go_deselect && !go_up && !go_down && NGCinvDebugRoll()) {
				// ItemActiveState::input, after the inventory key, Up / Down and Action:
				// Roll opens the debug view on the item's ACTIVE display (log 945).
				NGCinvDebugEnter(cinv_act_invitem, NG_CINV_DISPLAY_ACTIVE, CINV_DBG_BACK_ACTIVE);
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();
			}
			else if (cinv_menu_mode) {
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();

				// The menu takes no input while the item is still moving
				// (ItemActiveState::input waits for all motions) - it comes back
				// from the context ring to its ACTIVE display with the menu
				// already showing.
				if (NGCinvItemMoving())
					go_select = go_deselect = go_up = go_down = go_left = go_right = 0;

				// The stock strips are not drawn under this menu any more: CHOOSE
				// AMMO, COMBINE and SEPARATE run the plugin's context ring instead
				// (log 729; before that the stock lists and their fades ran here,
				// logs 719 and 728).
				handle_inventry_menu();

				// Deselect cancels the options menu back to ring browsing: the
				// item plays its CANCEL animation and goes back to its place.
				if (menu_active && cinv_menu_mode && NGCinvContextPhase() == 0 && go_deselect) {
					menu_active = 0;
					cinv_menu_mode = 0;
					go_deselect = 0;
					NGCinvBeginCancelFromInput();
				}

				// Returned to plain browsing once the menu has been left.
				if (!menu_active && !use_inv_item && !examine_mode && NGCinvContextPhase() == 0)
					cinv_menu_mode = 0;
			}
			else if (NGCinvActiveItemPhase() != 0) {
				// An item is out, or moving out or back, and no menu has the keys.
				NGCinvActiveItemInput();
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();
			}
			else {
				T4PDebugCombineHook();
				NGCinvHandleInput();
				if (T4P_GETENV("T4P_DEBUG_CINV_ARC")) NGCinvDrawRing(); else NGCinvDrawRing3D();
			}
		}
		else {
			draw_current_object_list(RING_INVENTORY);
			handle_inventry_menu();

			if (rings[RING_AMMO]->ringactive)
				draw_current_object_list(RING_AMMO);

			draw_ammo_selector();
			fade_ammo_selector();
			draw_compass();
		}

		if (use_inv_item && !input) {
			if (cinv_on) {
				// Equip/use chosen from the ring: the item goes back to its place
				// and the ring then collapses (NGCinvPresentItem). Leave once the
				// collapse is done so use_current_item() still runs on exit.
				// An INSTANT action (log 939): `if (active_action->instant) return
				// new ClosedState();` - the inventory is gone at once, the item does
				// not go back and the ring does not close (DLL 1.2.0.1 0x100507da,
				// and 0x1005077f for EXIT TO TITLE).
				const int16_t used_item = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
				if (NGCinvListActionFlags(used_item, cinv_used_action(used_item)) & NG_CINV_ACTION_FLAG_INSTANT) {
					if (T4P_GETENV("T4P_DEBUG_CINV") && !val) { fprintf(stderr, "CINV_ACTION: invitem %d action %d is INSTANT - the inventory closes at once\n", (int32_t)used_item, cinv_used_action(used_item)); fflush(stderr); }
					val = 1;
				} else if (!cinv_closing && !cinv_want_close) {
					cinv_menu_mode = 0;
					NGCinvPresentItem();
				}
			} else {
				val = 1;
			}
		}

		// The ring's exit fires when its collapse animation has finished.
		if (cinv_on && (NGCinvCloseState() == 2 || cinv_instant_exit))
			val = 1;

		// A WINDOWS FONT line with WTF_OVER_INVENTORY stays over the inventory
		// (TRNG draws them from S_OutputPolyList, here as in play - log 962).
		NGDrawWTextOverModalScreen(NG_WTEXT_SCREEN_INVENTORY);
		NGAkyVMix02ScreenFrame(examine_mode ? AKY02_SCREEN_EXAMINE : AKY02_SCREEN_INVENTORY, false);

		S_OutputPolyList();
		camera.number_frames = S_DumpScreen();

		if (loading_or_saving) {
			while (1) {
				flag = 0;
				S_InitialisePolyList();
				SetDebounce = true;
				S_UpdateInput();
				input = inputBusy;
				UpdatePulseColour();

				if (loading_or_saving == 1)
					flag = go_and_load_game();
				else if (const int32_t save_result = go_and_save_game()) {
					flag = 1;
					NGCinvNoteSaveResult(save_result);   // 1 saved, -1 left without saving (the passport closes on a save)
				}

				if (flag == 1) {
					if (loading_or_saving == flag) {
						return_value = 1;
						val = 1;
					}

					break;
				} else if (flag)
					break;
			}

			deselection_test = 1;
			selection_test = 1;
			deselect_debounce = 0;
			go_deselect = 0;
			loading_or_saving = 0;
		}

		S_AudioUpdate();
	}

	InitialisePickUpDisplay();
	GLOBAL_lastinvitem = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;

	// ClassicInventory condition 103 asks "is <item> the selected one?". The
	// plugin writes that field ONCE, when the inventory closes
	// (StateSystem::cleanup, after the inventory loop: ring id and item id of
	// what the ring highlights) - not while it is open. So a TriggerGroup run
	// from inside the inventory, and a save made from the Save item, still see
	// the selection of the PREVIOUS visit. Until log 797 this was published on
	// every inventory frame, one frame behind the ring, and its first frame
	// was tomb4's own list position. Here, not in either ring's navigation, so
	// it holds for the stock ring too (T4P_DEBUG_CINV_OFF).
	{
		const RINGME *inv_ring = rings[RING_INVENTORY];
		if (inv_ring && inv_ring->curobjinlist >= 0 && inv_ring->curobjinlist < inv_ring->numobjectsinlist) {
			NGCinvSetSelectedInvItem(inv_ring->current_object_list[inv_ring->curobjinlist].invitem);
		}
	}
	update_laras_weapons_status();

	// The background's own music ends before the item is used (log 1216): a speech that a
	// TriggerGroup of the item starts then plays. TRNG ends it after, in FreeMonoScreen, and
	// stops that speech with it.
	NGInventoryBackgroundMusicEnd();

	// T4P_DEBUG_FORCE_USE_ITEM: the item it wrote into the ring's first place when
	// the inventory opened is not what the ring has selected by the time it closes
	// - ClassicInventory's ring selects its own entry every frame (log 1162: Lara's
	// pistols were used instead) -, so the object is looked up in the ring as it
	// stands now, and ClassicInventory is told it is the item used.
	if (use_inv_item) {
		if (const char *dbg_use = T4P_GETENV("T4P_DEBUG_FORCE_USE_ITEM")) {
			setup_objectlist_startposition2((int16_t)atoi(dbg_use));
			GLOBAL_lastinvitem = rings[RING_INVENTORY]->current_object_list[rings[RING_INVENTORY]->curobjinlist].invitem;
		}
	}

	// The ring's camera at its close (InventoryCameraSystem::cleanup, 0x100038d0 in build 1.1.0.0, 0x100047d0 in 1.2.0.0:
	// AlterFOV(38E4h)), before the item's use - unless Plugin_AutomaticFov refuses the ring's calls, this one too; the exe's
	// own inventory leaves the 80 degrees of its opening. Here the angle the level chose comes back (log 1264; the port's
	// ruling), which is the 80 wherever it chose none.
	if (!NGCinvActive() || T4P_GETENV("T4P_DEBUG_CINV_OFF") || !NGAutomaticFovRefusesRing()) {
		AlterFOV(NGAutomaticFovNormal());
	}

	if (use_inv_item) {
		// ClassicInventory: an item's USE / EQUIP action can also run a
		// TriggerGroup (CUST_CINV_ITEM_ACTION; Kitten's weapons do on EQUIP).
		// The plugin runs the action when the inventory has closed, then hands
		// the item to tomb4 (state.cpp, "perform action if item used").
		bool tomb4_uses = true;
		if (NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF")) {
			const int32_t used = GLOBAL_lastinvitem;
			// The action that was chosen: a CUSTOM one, a map's marker (log 895),
			// another one a record added (log 939), else the item's own USE / EQUIP.
			const int32_t used_action = cinv_used_action(used);
			cinv_used_entry = 0;
			if (used_action == NG_CINV_ACTION_EXIT_TO_TITLE) {
				// ItemActiveState::do_action: exit_to_title() and out - nothing is used.
				tomb4_uses = false;
			} else {
				// StateSystem::cleanup, "perform action if item used": the item becomes
				// `item_id_used` (condition 104) before its action runs (log 983).
				NGCinvSetUsedInvItem((int16_t)used);
				bool own_runs = false, handed = true, binoculars_up = false;
				NGCinvListActionUse(used, used_action, &own_runs, &handed);
				// GT_SELECTED_INVENTORY_ITEM comes first, for every item used; the plugin does
				// not ask whether a record replaces the use (log 1261).
				const int32_t slot = NGCinvIsNewItem(used) ? NO_ITEM : (int32_t)inventry_objects_list[used].object_number;
				if (slot != NO_ITEM) NGTestSelectedInventoryObjectAndManagementReplaced(slot);
				// The action's function: the item's own, then the record's TriggerGroups,
				// then the health a record gives it (log 1259; until then the group came first).
				if (own_runs) NGCinvUseOwnAction(used, &binoculars_up);
				if (binoculars_up) oldLaraBusy = 1;
				NGCinvRunActionGroups(used, used_action);
				if (NGCinvItemHealthUse(used, used_action)) NGCinvUseHealth(used, false);
				// The plugin then hands the item to tomb4 (pInventoryChosenItem) unless
				// the action replaces tomb4's use - REPLACE, log 939 -: the chosen item
				// alone, tomb4's use_current_item never runs in a ring game (log 1261).
				if (handed) GLOBAL_inventoryitemchosen = slot;
				tomb4_uses = false;
				if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_ACTION: invitem %d action %d:%s tomb4 %s the item\n", used, used_action, own_runs ? " the plugin's own use;" : "", handed ? "gets" : "does not get"); fflush(stderr); }
			}
		}
		if (tomb4_uses) use_current_item();
	}

	FreeMonoScreen();
	InventoryActive = 0;
	lara.Busy = oldLaraBusy;
	S_UnpauseAudio();   // resume the level music paused on inventory open
	return return_value;
}

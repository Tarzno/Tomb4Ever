#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include "trng_akyvmix.h"
#include "trng_akyvmix02_tools.h"     // its shadows, sequences, menu triggers, screen of numbers (log 1308)
#include "trng_akyvmix02_camera.h"
#include "trng_akyvmix03_tools.h"     // its flipeffects 593, 602, 605 - 609, condition 108 (log 1309)
#include "../savegame.h"               // savegame.Level.Timer, the screen timer (log 1303)
#include "../deltapak.h"               // GLOBAL_playing_cutseq
#include "trng_akyvmix01_savedata.h"   // NGAky01PluginNumber
#include "trng_script_table.h"
#include "trng_font.h"

#include "../camera.h"
#include "../control.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../larafire.h"
#include "../newinv.h"      // the lasersight on and off (log 1302)
#include "../items.h"
#include "../sound.h"
#include "../gameflow.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_inventory.h"
#include "trng_custom_bar.h"
#include "trng_flep_patches.h"   // the squishy block's wait (log 1298)
#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "../text.h"
#include "../spotcam.h"
#include "../../specific/audio.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_ttf_font.h"
// Flipeffect 595 draws a screen-space sprite quad directly, the same way
// Draw2DSprite (specificfx.cpp) does.
#include "../../specific/specificfx.h"
#include "../../specific/polyinsert.h"
#include "../../specific/function_table.h"
#include "../../specific/function_stubs.h"
#include "../../specific/file.h"
#include "../../specific/input.h"   // input (log 1272)
#include "../../specific/gamemain.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../objects.h"
#include "../lara1gun.h"
#include "../lara2gun.h"
#include "../laraflar.h"
#include "../objects/vehicles/bike.h"
#include "../objects/vehicles/jeep.h"
#include "../objects/vehicles/kayak.h"   // flipeffect 532's exit (log 1310)
#include "trng_action.h"
#include "trng_arithmetic.h"
#include "trng_weather.h"   // NGSetLightningColour
#include "../draw.h"        // LightningRGBs
#include <cmath>
#include <cstdint>
#include <initializer_list>

// See trng_akyvmix.h for the overall approach and rationale.
//
// CORRECTED in log 807 (2026-11-22). This file once said the checkpoint had a
// camera of its own, driven by flipeffect 596 through GET_STATIC_VIEW_BOX,
// that could not be recovered and was shelved. That reading of 596 was
// wrong: the handler's `mov eax, 6` is the Parameters CATEGORY and the GET
// code is 9 (GET_MY_PARAMETER_COMMAND) - flipeffect 596 starts and stops the
// "drops on the lens" overlay further down, and the three calls that fire
// when a checkpoint is reached (timer 257, 258, 259) are its STOP form for
// records 1-3. No camera data was ever missing; the flyby seen in play
// is the idle one (see below). What the checkpoint does here: the
// checkpoint-reached detection, the narration track and the closing
// music / voice-line timing, on the normal chase camera.
//
// The "Meditation level increased! / Novice" UI card is not implemented at
// all (needs on-screen text/graphics rendering not otherwise built here).
// Lara is NOT frozen during any of this - she's under normal player control
// the whole time (confirmed in play).
//
// The actual flyby + "I feel stronger now" (094) are NOT part of this
// sequence at all: real playthrough testing (on Windows, since this
// couldn't be reproduced natively) showed the flyby is triggered by 60
// seconds of player inactivity (ENV_PLAYER_IS_SLEEPING, see
// trng_env_condition.cpp / trng.cpp's NGProcessStandby), independent of the
// checkpoint/narration - the "(press look to wake Lara)" prompt is this
// same native idle mechanism, not something checkpoint-specific. An earlier
// version of this file incorrectly played 094 here; that has been removed.

namespace {

const int32_t AKYVMIX01_CONDITION_STATIC_WHOLENESS = 216;
// "Lara. (Holds) Lara <#> is just (not) driving a vehicle" - handler
// 0x1000f585. See trng_akyvmix.h.
const int32_t AKYVMIX01_CONDITION_LARA_DRIVING = 201;
// "Enemy. The vitality percent of the enemy is <#>" - handler 0x10012428.
const int32_t AKYVMIX01_CONDITION_ENEMY_VITALITY = 224;
// "Lara. (Weapons) The weapon has the exact holstered position of <#>
// parameter" - handler 0x1000cf3d. See trng_akyvmix.h.
const int32_t AKYVMIX01_CONDITION_WEAPON_HOLSTER_POSITION = 165;
// "Sound. The <#> audio is playing in (E) mode". <#> is an audio track file
// number 0-255, or 256 for "Any"; (E) selects channel and loop state. Both
// parameter lists are spelled out in the plugin's own Plugin_AkyVMix01.trg
// (<START_CONDITION_218_O_H> and _B_H), which ships beside the DLL in Mists Of
// Avalon - see NGAkyVMix01ConditionAudioPlaying.
const int32_t AKYVMIX01_CONDITION_AUDIO_PLAYING = 218;
// Condition 227, "Enemy. <#> Enemy has (E) AI property" (log 782).
const int32_t AKYVMIX01_CONDITION_ENEMY_AI_PROPERTY = 227;
// Condition 212, "Moveable. The object (including Lara) is in <#> room" -
// handler 0x100111ab (log 783).
const int32_t AKYVMIX01_CONDITION_OBJECT_IN_ROOM = 212;
// Condition 215, "Object generally. Moveable (including Lara) or Statics
// object has <#> orientation" - handler 0x100114c4 (log 783).
const int32_t AKYVMIX01_CONDITION_ORIENTATION = 215;
// Condition 149, "Lara. (Health) Lara is <#> just burning or not" - handler
// 0x1000ba28 (log 926). <#> 1 = burning, 2 = not burning.
const int32_t AKYVMIX01_CONDITION_LARA_BURNING = 149;
// Condition 164, "Lara. (Weapons) Lara's actual weapon is <#> in (E) way" -
// handler 0x1000cc77 (log 926). <#> 0 none, 1 pistols, 2 revolver, 3 uzis,
// 4 shotgun, 5 grenade gun, 6 crossbow; (E) 1 in the hands, 2 holstered,
// 3 either.
const int32_t AKYVMIX01_CONDITION_ACTUAL_WEAPON = 164;
// Condition 230, "Enemy. <#> Baddy_1 or Baddy_2 has the required amount of Uzi
// ammunition" - handler 0x10012ab1 (log 1266).
const int32_t AKYVMIX01_CONDITION_BADDY_AMMO = 230;
// The sky's and the sun's conditions (log 1267), handlers 0x1000e95d ..
// 0x1000f0c5 and 0x10010321. (E) 1 / 2 is the layer where one is asked for.
const int32_t AKYVMIX01_CONDITION_HORIZON = 183;
const int32_t AKYVMIX01_CONDITION_LAYER = 184;
const int32_t AKYVMIX01_CONDITION_LIGHTNING = 185;
const int32_t AKYVMIX01_CONDITION_COLADD_HORIZON = 186;
const int32_t AKYVMIX01_CONDITION_LENS_FLARE = 187;
const int32_t AKYVMIX01_CONDITION_LAYER_DIRECTION = 188;
const int32_t AKYVMIX01_CONDITION_LAYER_SPEED = 189;
const int32_t AKYVMIX01_CONDITION_VOLUMETRIC_FX = 190;
const int32_t AKYVMIX01_CONDITION_SUN_MOVING = 191;
const int32_t AKYVMIX01_CONDITION_SUN_COLOUR = 192;
const int32_t AKYVMIX01_CONDITION_LAYER_COLOUR = 193;
const int32_t AKYVMIX01_CONDITION_SUN_PULSING = 194;
const int32_t AKYVMIX01_CONDITION_LAYER_PULSING = 195;
const int32_t AKYVMIX01_CONDITION_FOG_COLOUR = 210;

// The plugin's own Parameters= categories, as the handlers load them into eax
// immediately before the get-script-record service call (0x1001d190):
//   condition 224 -> 3 for its <#>, then 2 for the relation that record names
//   condition 122 -> 2 (a pure PARAM_NUMBER_RELATION trigger, which is what
//                       pins category 2 down independently)
//   flipeffect 538 -> 14
const int32_t AKYVMIX01_PARAM_WEAPON_HOLSTERS = 1;
const int32_t AKYVMIX01_PARAM_NUMBER_RELATION = 2;
const int32_t AKYVMIX01_PARAM_OBJECT_ADDITIONAL = 3;
// PARAM_LENS_FLARE: flipeffect 523 loads 4 (0x10003047). Fields after the id:
// the sun's X, Y, Z in hundreds of units and a ColorRGB= id, IGNORE = as it is.
const int32_t AKYVMIX01_PARAM_LENS_FLARE = 4;
// PARAM_SPEED_PARAMETER: flipeffect 524 loads 5 (0x1000316f), as do 526, 527
// and 530. 524 reads the first two fields after the id: the speed in units a
// frame, and the coordinate to stop at in hundreds of units. The three pulses
// read all of them: the frames from one colour to the other, the ColorRGB= id
// of the other colour, and how long - frames, or colour changes (log 1267).
const int32_t AKYVMIX01_PARAM_SPEED_PARAMETER = 5;
// PARAM_SUN_COMPLEX: flipeffect 531 loads 7 (0x10003b4e). Fields after the id:
// a flags byte (1 / 2 = X down / up, 4 / 8 = Z up / down, 0x10 / 0x20 = Y down
// / up - "down" a smaller number), the three speeds in units a frame, and the
// duration in seconds (IGNORE = until stopped).
const int32_t AKYVMIX01_PARAM_SUN_COMPLEX = 7;
// PARAM_GET_VEHICLE: flipeffects 532 / 533 load 8 (MatM build 0x10003ce5,
// 0x10003e13). Fields after the id: a flags word, a slot word, a word 533
// reads, and a LARA_START_POS OCB.
const int32_t AKYVMIX01_PARAM_GET_VEHICLE = 8;
// PARAM_ORIENTATION_CONTROL: condition 215 loads 13. Fields after the id: a
// flags byte (1 horizontal, 2 roll, 4 vertical; 8 a moveable, 0x10 a static),
// the object's NGLE id, and the two limits of the range in degrees.
const int32_t AKYVMIX01_PARAM_ORIENTATION_CONTROL = 13;
const int32_t AKYVMIX01_PARAM_EARTHQUAKE = 14;
// PARAM_OCB_CHANGE: flipeffect 556 loads 12 (0x10005b55). Fields after the id: a flags
// byte (1 set, 2 add, 4 remove; 8 a moveable, 0x10 a static), the OCB, the object's NGLE id.
const int32_t AKYVMIX01_PARAM_OCB_CHANGE = 12;
// PARAM_ROLLINGBALL_ROUTE: flipeffect 558 loads 15 (0x10005ee9). Fields after the id: the
// ball's NGLE id, a place 1 - 5 (one byte), the speed along x and along z (IGNORE = as it is).
const int32_t AKYVMIX01_PARAM_ROLLINGBALL_ROUTE = 15;
// PARAM_ITEM_INTERACTION: flipeffect 534 loads 9 (0x10003f48). PARAM_SWITCH_USAGE: 536 loads 10
// (0x10004578). Their fields stand at the two flipeffects.
const int32_t AKYVMIX01_PARAM_ITEM_INTERACTION = 9;
const int32_t AKYVMIX01_PARAM_SWITCH_USAGE = 10;
// PARAM_INVENTORY_ITEM: flipeffect 584 loads 19 (0x10008e20). Its fields stand at the flipeffect.
const int32_t AKYVMIX01_PARAM_INVENTORY_ITEM = 19;
// PARAM_SPRINKLER_SEQUENCE, PARAM_FLAME_BLOWN, PARAM_STEAM_BLOWN: flipeffects 564, 568, 569 load 16, 17, 18 (0x100067e4,
// 0x100070d9, 0x100073f0). Their fields stand at the flipeffects.
const int32_t AKYVMIX01_PARAM_SPRINKLER_SEQUENCE = 16;
const int32_t AKYVMIX01_PARAM_FLAME_BLOWN = 17;
const int32_t AKYVMIX01_PARAM_STEAM_BLOWN = 18;
// PARAM_LOAD_CAMERA: flipeffect 528 loads 6 (0x10003823). PARAM_ROOM_PROPERTIES: condition 211 loads 11 (0x10010374), sixteen
// words. Their fields stand at the two.
const int32_t AKYVMIX01_PARAM_LOAD_CAMERA = 6;
const int32_t AKYVMIX01_PARAM_ROOM_PROPERTIES = 11;

const int32_t AKYVMIX02_CONDITION_CHECKPOINT_REACHED = 112;
const int32_t AKYVMIX02_CONDITION_VARIABLE_COMPARE = 114;
const int32_t AKYVMIX02_FLIPEFFECT_VARIABLE_OP = 587;
const int32_t AKYVMIX02_FLIPEFFECT_SHOW_PANEL = 591;
// Drops on the camera lens (Parameters category 6). Taken for a camera
// keyframe until log 807.
const int32_t AKYVMIX02_FLIPEFFECT_LENS_DROPS = 596;
const int32_t AKYVMIX02_FLIPEFFECT_SET_LARA_WET = 597;
const int32_t AKYVMIX02_FLIPEFFECT_SPRITE_OVERLAY = 595;
// "Go to level <&> with Lara at LARA_START_POS OCB (E)" - the level in the
// Timer byte, the start position in the Extra byte (log 933; see the handler).
const int32_t AKYVMIX02_FLIPEFFECT_CROSS_LEVEL = 592;
// "Restore the backup savegame <&> in (E) way", two frames later (log 933).
const int32_t AKYVMIX02_FLIPEFFECT_RESTORE_BACKUP = 594;

// Variable Parameters records (flipeffect 587 / condition 114), read in
// Plugin_AkyVMix02.dll (md5 a1f36606, the one build every installed game
// ships): flipeffect 587 at 0x1000182e, condition 114 at 0x1000c816. Both
// look up a category-1 Parameters= record by id ((Extra<<8)|Timer for the
// flip, the <#> argument for the condition) and copy its 11 payload words:
//   w1  = operation (flip) or comparison mode (condition) - see
//         AkyVMix02ApplyOperation / AkyVMix02CompareRecord
//   w2  = source kind, w3 = its index / field / immediate value,
//   w4  = thousandths of an immediate (0xffff = a whole number); for
//         operation 14 the index of the upper bound,
//   w5  = the source's object / inventory item / slot (kinds 0x17, 0x18, 0x1a, 0x1c)
//   w6  = with kind 0x1c the number of the slot's animation
//   w7  = destination (condition: target) kind, w8 = its index / field,
//   w9  = the destination's object / inventory item / slot, w10 its animation
//   w11 = 1: a division also stores its remainder
// The kinds (log 918; the same list on both sides, 0x1d a source only):
//   1 / 2      the plugin's own whole numbers, 45 of this LEVEL (cleared when
//              a level starts) and 45 of the whole GAME
//   3 / 4      its decimal numbers, 5 of the level and 5 of the game
//   5..0x16    TRNG's variables: Local Alfa, Beta, Delta, then Global Alfa,
//              Beta, Delta, each as long / short 1-2 / byte 1-4
//   0x17..0x1c TRNG's memory zones: item, inventory, savegame, slot, code,
//              animation - through TRNG's own read / write service
//   0x1d       an immediate
//   0x1e..0x21 TRNG's Current Value, Local Timer, Global Timer, Last Input
//              Number
// An index the kind does not have (a 46th variable, a 3rd short) names
// nothing: as a source it reads 0, as a destination nothing is written.
const uint32_t AKYVMIX02_PARAM_RECORD_WORDS = 11;

// The four banks live in one array under the numbers the plugin itself gives
// them when it writes a result back (0x10008252: 1..0x2d the level's whole
// numbers, 0x2e..0x5a the game's, 0x5b..0x5f the level's decimals,
// 0x60..0x64 the game's). Private chunk 0x8435 saves (number, 32 bits) pairs,
// so the decimals go in as their bit patterns and the chunk's format is the
// one it always had.
const int32_t AKYVMIX02_VAR_BANK_SIZE = 128;
const int32_t AKYVMIX02_BANK_INTS = 45;
const int32_t AKYVMIX02_BANK_FLOATS = 5;
const int32_t AKYVMIX02_SLOT_LOCAL_INT = 0;     // + index 1..45
const int32_t AKYVMIX02_SLOT_GLOBAL_INT = 45;   // + index 1..45
const int32_t AKYVMIX02_SLOT_LOCAL_FLOAT = 90;  // + index 1..5
const int32_t AKYVMIX02_SLOT_GLOBAL_FLOAT = 95; // + index 1..5
const int32_t AKYVMIX02_SLOT_LAST = 100;
// A division with w11 = 1 leaves its remainder in the game's variable 40
// (0x10007aef writes 0x1003e475).
const int32_t AKYVMIX02_SLOT_REMAINDER = AKYVMIX02_SLOT_GLOBAL_INT + 40;

struct AkyVMix02ParamRecord {
	uint32_t level;
	uint16_t id;
	uint16_t words[AKYVMIX02_PARAM_RECORD_WORDS]; // w1..w11, 0xffff-padded
};

NGScriptTable<AkyVMix02ParamRecord> akyvmix02_param_records;

int32_t akyvmix02_variables[AKYVMIX02_VAR_BANK_SIZE];

// The plugin's switches (flipeffect 599 / condition 111, log 924), read in
// Plugin_AkyVMix02.dll (md5 a1f36606). The flipeffect table is 0x1000b5f0
// (number - 585, 17 entries; 587 -> 0x1000182e is the anchor), the condition
// table 0x100125a4 (number - 110, 6 entries; 114 -> 0x1000c816).
//   599 (0x1000ae36): (E) 0 writes 1, (E) 1 writes 0 into the byte
//       0x1003ea05 + <&>; any other (E) does nothing.
//   111 (0x1000b6bc): true when the byte 0x1003ea05 + <#> reads 1.
// The bytes are part of the plugin's LEVEL data - 0x74a bytes at 0x1003e637,
// cleared whenever a level is loaded (0x10001650, callback 4) and written to
// a savegame as the plugin's local block (0x100013a3). The next field starts
// at 0x1003eb05, so there are 255 switches, 1..255: the byte at index 0 is
// another field (0x100010d0 writes one of its own arguments there), which no
// installed script names. Chunk 0x8435 carries a switch that is on as the
// pair (0x100 + number, 1).
const int32_t AKYVMIX02_FLIPEFFECT_SWITCH = 599;
const int32_t AKYVMIX02_CONDITION_SWITCH_IS_ON = 111;
const int32_t AKYVMIX02_SWITCH_COUNT = 256;
const int32_t AKYVMIX02_SAVED_SWITCH_BASE = 0x100;
// Flipeffect 598's byte 0x1003e9ed, in the same block (see NGAkyVMix02CycleEnd).
const int32_t AKYVMIX02_SAVED_FLARE_ARM = 0x200;
const int32_t AKYVMIX02_SAVED_NUMBERS = 0x201;
uint8_t akyvmix02_switches[AKYVMIX02_SWITCH_COUNT];
bool akyvmix02_flare_arm_release = false;

static bool AkyVMix02SlotIsGlobal(int32_t slot) {
	return (slot > AKYVMIX02_SLOT_GLOBAL_INT && slot <= AKYVMIX02_SLOT_GLOBAL_INT + AKYVMIX02_BANK_INTS) ||
	       (slot > AKYVMIX02_SLOT_GLOBAL_FLOAT && slot <= AKYVMIX02_SLOT_GLOBAL_FLOAT + AKYVMIX02_BANK_FLOATS);
}

static bool AkyVMix02SlotIsFloat(int32_t slot) {
	return slot > AKYVMIX02_SLOT_LOCAL_FLOAT && slot <= AKYVMIX02_SLOT_LAST;
}

static float AkyVMix02SlotFloat(int32_t slot) {
	float value;
	memcpy(&value, &akyvmix02_variables[slot], sizeof(value));
	return value;
}

static void AkyVMix02SetSlotFloat(int32_t slot, float value) {
	memcpy(&akyvmix02_variables[slot], &value, sizeof(value));
}

// --- On-screen text panels (flipeffect 591, PARAM_ type 3) ----------------
// See trng_akyvmix.h for the field-by-field derivation from the plugin DLL.
const uint32_t AKYVMIX02_PANEL_RECORD_WORDS = 10;
const int32_t AKYVMIX02_PANEL_VALUE_COUNT = 3;

// Selectors 0..44 are the plugin's whole numbers of the GAME (variable
// records' kind 2), selectors 45..89 those of the LEVEL (kind 1), offset by
// this.
const int32_t AKYVMIX02_PANEL_VAR_SELECTOR_BASE = 44;
const int32_t AKYVMIX02_PANEL_FIRST_BANK_LIMIT = 45;
const int32_t AKYVMIX02_PANEL_ENGINE_SELECTOR_BASE = 90;

// The smooth face's size for a HALF-SIZE panel (style 2), in thousandths of the
// screen height, as the em box NGPrintTrueTypeString takes. Measured (log 148) on
// a frame of the original: the line "Meet with Yeshe the monk.", a style 2 panel,
// is as wide as this face draws it at 53.9. The other styles follow from TRNG's
// size byte (AkyVMix02PanelSizeByte; log 1255) - until then every panel was drawn
// at this one size, the normal-size "Bells 1/9" counter too.
const int32_t AKYVMIX02_PANEL_HALF_SIZE_PERMILLE = 54;
struct AkyVMix02PanelRecord {
	uint32_t level = 0;
	uint16_t id = 0;
	uint16_t words[AKYVMIX02_PANEL_RECORD_WORDS] = {}; // as documented in the header
};

NGScriptTable<AkyVMix02PanelRecord> akyvmix02_panel_records;

// The five slots as the plugin keeps them (log 1104): flipeffect 591 COPIES the
// record's values into per-slot arrays of its GAME data (0x1003e5e6..0x1003e630)
// and draws from those, so a slot outlives its level and is what TRNG's savegame
// carries. record_id is the port's own: the record last copied in (0 = none).
static AkyVMix02PanelCopy akyvmix02_panel_slots[AKYVMIX02_PANEL_SLOTS] = {};
static uint16_t akyvmix02_panel_slot_record[AKYVMIX02_PANEL_SLOTS] = {};
static uint8_t akyvmix02_panel_last_slot = 0;   // 0x1003e631: the slot 591 wrote last

// --- flipeffect 595: fading 2D sprite overlays (see the header for the
// record layout and how it was recovered). ------------------------------
struct AkyVMix02OverlayRecord {
	uint32_t level;
	uint16_t id;
	uint16_t slot;          // 1-based as authored
	uint16_t sprite_object;
	uint16_t sprite_index;
	uint16_t x, y, w, h;    // thousandths of the screen; x/y are the TOP-LEFT
	uint16_t opacity;
	uint16_t fade_in;
	uint16_t fade_out;
	int16_t hold;
};

NGScriptTable<AkyVMix02OverlayRecord> akyvmix02_overlay_records;
// The five channels as the plugin keeps them (log 1104; until then the port ran
// a fade of its own over a record id, a phase and a tick).
static AkyVMix02OverlayChannel akyvmix02_overlay_channels[AKYVMIX02_OVERLAY_SLOTS] = {};
static uint16_t akyvmix02_overlay_channel_record[AKYVMIX02_OVERLAY_SLOTS] = {};   // the port's: debug lines
static uint8_t akyvmix02_overlay_last_channel = 0;   // 0x1003e76b

// Condition 112's records (Parameters category 7): type, a word of room-flag
// tests, a room.
struct AkyVMix02RoomTestRecord {
	uint32_t level;
	uint16_t id;
	uint8_t type;
	uint16_t flags;
	int16_t room;         // types 3 .. 13: V1
	int16_t v2;
};
static NGScriptTable<AkyVMix02RoomTestRecord> akyvmix02_room_tests;

// Flipeffect 596's records (Parameters category 6) - see the block above
// NGAkyVMix02LensDropsFlip.
struct AkyVMix02LensRecord {
	uint32_t level;
	uint16_t id;
	uint16_t flags;
	int16_t static_slot;
	int16_t static_distance;
	int16_t lara_distance;
	uint16_t sprite_object;
	int16_t sprite_index;
	int16_t w, h;
	uint16_t opacity;
	int16_t x0, y0, x_range, y_range;
	uint8_t chance_new, chance_old;
	int16_t fade_in, fade_out;
	int16_t count;
	uint8_t stop_mode;
};

#define AKYVMIX02_LENS_MAX_DROPS 100

static NGScriptTable<AkyVMix02LensRecord> akyvmix02_lens_records;


const AkyVMix02OverlayRecord* AkyVMix02FindOverlayRecord(uint16_t id) {
	for (int32_t i = 0; i < akyvmix02_overlay_records.Count(); i++) {
		if (akyvmix02_overlay_records[i].id == id && akyvmix02_overlay_records[i].level == (uint32_t)gfCurrentLevel) {
			return &akyvmix02_overlay_records[i];
		}
	}
	return NULL;
}

const AkyVMix02PanelRecord* AkyVMix02FindPanelRecord(uint16_t id) {
	for (int32_t i = 0; i < akyvmix02_panel_records.Count(); i++) {
		if (akyvmix02_panel_records[i].id == id && akyvmix02_panel_records[i].level == (uint32_t)gfCurrentLevel) {
			return &akyvmix02_panel_records[i];
		}
	}
	return NULL;
}

const AkyVMix02ParamRecord* AkyVMix02FindParamRecord(uint16_t id) {
	for (int32_t i = 0; i < akyvmix02_param_records.Count(); i++) {
		if (akyvmix02_param_records[i].id == id && akyvmix02_param_records[i].level == (uint32_t)gfCurrentLevel) {
			return &akyvmix02_param_records[i];
		}
	}
	return NULL;
}

// --- variable records: operands and operations (logs 917, 918) --------------

// The memory zones. The plugin first makes the record's object (inventory
// item, slot) TRNG's selected one and then asks TRNG for MEMT_<zone> | field:
// SRV_F_ReadMemVariable (0x3d) for a source and for a destination's present
// value, SRV_F_WriteMemVariable for the result. It tests the field numbers one
// by one, so a field above the zone's last reads as 0 and is never written.
// The selection STAYS on what the record named, as on the original.
//   0x17 item       *pItemSelected = VetRemapObjects[w5 / w9], fields 0..0x27
//                   (flipeffect 0x10002425 / 0x10005266 / 0x10008cea,
//                   condition 0x1000d3fc / 0x10010263; log 917)
//   0x18 inventory  *pIventorySelected = w5 / w9, fields 0..9   (0x10002a43)
//   0x19 savegame   fields 0..93                                (0x10002be4)
//   0x1a slot       *pSlotSelected = w5 / w9, fields 0..18      (0x100039e2)
//   0x1b code       fields 0..23                                (0x10003cd8)
//   0x1c animation  the slot w5 / w9 and the number w6 / w10 of one of its
//                   animations, selected by TRNG's flipeffect 307; fields
//                   0..18 (0x10004073; log 1310)
const uint16_t AKYVMIX02_KIND_ITEM_MEMORY = 0x17;
const uint16_t AKYVMIX02_KIND_INVENTORY_MEMORY = 0x18;
const uint16_t AKYVMIX02_KIND_SAVEGAME_MEMORY = 0x19;
const uint16_t AKYVMIX02_KIND_SLOT_MEMORY = 0x1a;
const uint16_t AKYVMIX02_KIND_CODE_MEMORY = 0x1b;
const uint16_t AKYVMIX02_KIND_ANIMATION_MEMORY = 0x1c;
const uint16_t AKYVMIX02_KIND_IMMEDIATE = 0x1d;
const uint16_t AKYVMIX02_ITEM_MEMORY_LAST_FIELD = 0x27;
const uint16_t AKYVMIX02_INVENTORY_MEMORY_LAST_FIELD = 9;
const uint16_t AKYVMIX02_SAVEGAME_MEMORY_LAST_FIELD = 93;
const uint16_t AKYVMIX02_SLOT_MEMORY_LAST_FIELD = 18;
const uint16_t AKYVMIX02_CODE_MEMORY_LAST_FIELD = 23;
const uint16_t AKYVMIX02_ANIMATION_MEMORY_LAST_FIELD = 18;

// A value is a whole number or a decimal one (the plugin keeps a flag per
// side: kinds 3 and 4 and an immediate with thousandths are decimal).
struct AkyVMix02Value {
	bool is_float;
	int32_t i;
	float f;
};

enum AkyVMix02Access {
	AKYVMIX02_ACCESS_OK,
	AKYVMIX02_ACCESS_NOTHING, // the record names nothing: reads 0, is not written
	AKYVMIX02_ACCESS_ABORT    // reported; the record is left out
};

// A record can run every frame; one complaint per record in a row is enough.
static bool AkyVMix02ReportOnce(int32_t record_id) {
	static int32_t last_reported = INT32_MIN;
	if (record_id == last_reported) {
		return false;
	}
	last_reported = record_id;
	return true;
}

// The original indexes its table with whatever the record holds; an id this
// level has no object for is reported and the operation left out.
static bool AkyVMix02SelectRecordItem(uint16_t ngle_item) {
	int32_t index = NGScriptItemIndex(ngle_item);
	if (index < 0 || index >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record: object %u is not in this level", ngle_item);
		return false;
	}
	ng_selected_item_index = index;
	return true;
}

// Kinds 5..0x16: three kinds per TRNG variable (long, shorts, bytes), in the
// order of the offsets the plugin reads from TRNG's variable block
// (pTrngVars, [0x1004363c]): +0x378 / +0x37c / +0x380 the Locals, +0 / +4 /
// +8 the Globals.
static int32_t* AkyVMix02TrngVariable(uint16_t kind) {
	switch ((kind - 0x05) / 3) {
		case 0: return &ng_local_alfa;
		case 1: return &ng_local_beta;
		case 2: return &ng_local_delta;
		case 3: return &ng_global_alfa;
		case 4: return &ng_global_beta;
		default: return &ng_global_delta;
	}
}

// Kinds 0x1e..0x21 (+0x1e4, +0x384, +0xc, +0x1e0 of the same block).
static int32_t* AkyVMix02TrngSpecial(uint16_t kind) {
	switch (kind) {
		case 0x1e: return &ng_current_value;
		case 0x1f: return &ng_local_timer;
		case 0x20: return &ng_global_timer;
		case 0x21: return &ng_last_input_number;
		default: return NULL;
	}
}

static int32_t AkyVMix02BankSlot(uint16_t kind, uint16_t index) {
	const bool is_float = kind == 3 || kind == 4;
	if (index < 1 || index > (is_float ? AKYVMIX02_BANK_FLOATS : AKYVMIX02_BANK_INTS)) {
		return -1;
	}
	switch (kind) {
		case 1: return AKYVMIX02_SLOT_LOCAL_INT + index;
		case 2: return AKYVMIX02_SLOT_GLOBAL_INT + index;
		case 3: return AKYVMIX02_SLOT_LOCAL_FLOAT + index;
		default: return AKYVMIX02_SLOT_GLOBAL_FLOAT + index;
	}
}

// Reads one side of a record. `selector` is w5 (source) or w9 (destination),
// `number` w6 / w10, `fraction` w4 for a source. For a destination this is its PRESENT value,
// which the operation starts from.
static AkyVMix02Access AkyVMix02ReadOperand(uint16_t kind, uint16_t index, uint16_t fraction, uint16_t selector,
                                            uint16_t number, bool is_source, int32_t record_id, AkyVMix02Value* out) {
	out->is_float = false;
	out->i = 0;
	out->f = 0.0f;

	if (kind >= 1 && kind <= 4) {
		out->is_float = kind >= 3;
		const int32_t slot = AkyVMix02BankSlot(kind, index);
		if (slot < 0) {
			return AKYVMIX02_ACCESS_NOTHING;
		}
		if (out->is_float) {
			out->f = AkyVMix02SlotFloat(slot);
		} else {
			out->i = akyvmix02_variables[slot];
		}
		return AKYVMIX02_ACCESS_OK;
	}

	if (kind >= 0x05 && kind <= 0x16) {
		const uint32_t value = (uint32_t)*AkyVMix02TrngVariable(kind);
		switch ((kind - 0x05) % 3) {
			case 0:
				out->i = (int32_t)value;
				return AKYVMIX02_ACCESS_OK;
			case 1: // movsx: a short reads signed
				if (index < 1 || index > 2) {
					return AKYVMIX02_ACCESS_NOTHING;
				}
				out->i = (int16_t)(value >> (16 * (index - 1)));
				return AKYVMIX02_ACCESS_OK;
			default: // movzx: a byte reads unsigned
				if (index < 1 || index > 4) {
					return AKYVMIX02_ACCESS_NOTHING;
				}
				out->i = (uint8_t)(value >> (8 * (index - 1)));
				return AKYVMIX02_ACCESS_OK;
		}
	}

	switch (kind) {
		case AKYVMIX02_KIND_ITEM_MEMORY:
			if (!AkyVMix02SelectRecordItem(selector)) {
				return AKYVMIX02_ACCESS_ABORT;
			}
			if (index > AKYVMIX02_ITEM_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGGetSelectedItemMemory(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_INVENTORY_MEMORY:
			ng_selected_inventory_item_memory = (uint8_t)(selector > 0xff ? 0xff : selector);
			if (index > AKYVMIX02_INVENTORY_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGGetInventoryMemory(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_SAVEGAME_MEMORY:
			if (index > AKYVMIX02_SAVEGAME_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGNumericGetSavegameValue(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_SLOT_MEMORY:
			ng_selected_slot_index = selector;
			if (index > AKYVMIX02_SLOT_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGGetSelectedSlotMemory(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_CODE_MEMORY:
			if (index > AKYVMIX02_CODE_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGGetCodeMemory(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_ANIMATION_MEMORY:
			// A slot the level does not have, or an animation outside its table: the plugin reads whatever lies there.
			if (selector >= NUMBER_OBJECTS || !objects[selector].loaded || objects[selector].anim_index < 0) {
				if (AkyVMix02ReportOnce(record_id)) {
					NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record %d: slot %u, whose animation %u it names, is not in this level",
					      record_id, selector, number);
				}
				return AKYVMIX02_ACCESS_ABORT;
			}
			ng_selected_animation_index = objects[selector].anim_index + (number == 0xffff ? 0 : (int16_t)number);
			if (ng_selected_animation_index < 0 || ng_selected_animation_index >= num_anims || index > AKYVMIX02_ANIMATION_MEMORY_LAST_FIELD) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = NGGetSelectedAnimationMemory(index);
			return AKYVMIX02_ACCESS_OK;

		case AKYVMIX02_KIND_IMMEDIATE:
			if (!is_source) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			// 0x10004394: w4 = -1 is a whole number, otherwise the value is
			// w3 + w4 / 1000 (the double at 0x1003cae0) and decimal.
			if (fraction == 0xffff) {
				out->i = (int16_t)index;
			} else {
				out->is_float = true;
				out->f = (float)((double)(int16_t)fraction / 1000.0 + (double)(int16_t)index);
			}
			return AKYVMIX02_ACCESS_OK;

		default: {
			const int32_t* special = AkyVMix02TrngSpecial(kind);
			if (!special) {
				return AKYVMIX02_ACCESS_NOTHING;
			}
			out->i = *special;
			return AKYVMIX02_ACCESS_OK;
		}
	}
}

// Writes a result where AkyVMix02ReadOperand found the destination. A whole
// number goes in at the destination's width (a short takes 16 bits, a byte 8).
static void AkyVMix02WriteOperand(uint16_t kind, uint16_t index, const AkyVMix02Value& value) {
	if (kind >= 1 && kind <= 4) {
		const int32_t slot = AkyVMix02BankSlot(kind, index);
		if (slot < 0) {
			return;
		}
		if (kind >= 3) {
			AkyVMix02SetSlotFloat(slot, value.f);
		} else {
			akyvmix02_variables[slot] = value.i;
		}
		return;
	}

	if (kind >= 0x05 && kind <= 0x16) {
		int32_t* variable = AkyVMix02TrngVariable(kind);
		uint32_t whole = (uint32_t)*variable;
		switch ((kind - 0x05) % 3) {
			case 0:
				whole = (uint32_t)value.i;
				break;
			case 1: {
				const uint32_t shift = 16 * (index - 1);
				whole = (whole & ~(0xffffu << shift)) | (((uint32_t)value.i & 0xffffu) << shift);
				break;
			}
			default: {
				const uint32_t shift = 8 * (index - 1);
				whole = (whole & ~(0xffu << shift)) | (((uint32_t)value.i & 0xffu) << shift);
				break;
			}
		}
		*variable = (int32_t)whole;
		return;
	}

	switch (kind) {
		case AKYVMIX02_KIND_ITEM_MEMORY:
			NGSetSelectedItemMemory(index, value.i);
			return;
		case AKYVMIX02_KIND_INVENTORY_MEMORY:
			NGSetInventoryMemory(index, value.i);
			return;
		case AKYVMIX02_KIND_SAVEGAME_MEMORY:
			NGNumericSetSavegameValue(index, value.i);
			return;
		case AKYVMIX02_KIND_SLOT_MEMORY:
			NGSetSelectedSlotMemory(index, value.i);
			return;
		case AKYVMIX02_KIND_ANIMATION_MEMORY:
			NGSetSelectedAnimationMemory(index, value.i);
			return;
		case AKYVMIX02_KIND_CODE_MEMORY:
			NGSetCodeMemory(index, value.i);
			return;
		default: {
			int32_t* special = AkyVMix02TrngSpecial(kind);
			if (special) {
				*special = value.i;
			}
			return;
		}
	}
}

// The plugin turns a decimal into a whole number with cvttsd2si (0x100369c0):
// toward zero, and 0x80000000 for a value that does not fit.
static int32_t AkyVMix02Truncate(double value) {
	if (!(value > -2147483649.0 && value < 2147483648.0)) {
		return INT32_MIN;
	}
	return (int32_t)value;
}

// Flipeffect 587's operations (0x100078cc..0x10008252). `dst` holds the
// destination's present value and receives the result; false = nothing is
// written. With a whole number on one side and a decimal on the other the
// plugin computes in decimals and truncates only into a whole destination.
//   1 set, 2 add, 3 subtract, 4 multiply
//   5 divide; with w11 = 1 the remainder of (destination before / source, both
//     as whole numbers) goes to the game's variable 40
//   6 destination to the power of the source, 7 square root of the destination
//   13 source 0..99: set that bit of the destination; 100..199: clear bit
//      (source - 100); only whole numbers, and not on a negative destination
//   14 a random whole number between the game's variables w3 and w4
// Three things the original gets wrong are corrected here, not copied:
//  - a whole-number division by zero stops the original with a divide error
//    (idiv at 0x10007ad4, 0x10007aed, 0x10008245): the record is reported and
//    left out;
//  - operation 6 on a whole-number destination raises 0, not the destination,
//    to the power (0x10007b59 loads the decimal slot, which only a decimal
//    destination fills): here the destination itself is the base;
//  - operation 14 with a bound outside 1..45 reads whatever the stack holds
//    (0x10007f4c, 0x10008236): reported and left out.
static bool AkyVMix02ApplyOperation(const uint16_t* w, int32_t record_id, const AkyVMix02Value& src, AkyVMix02Value* dst) {
	const uint16_t op = w[0];
	const double src_number = src.is_float ? (double)src.f : (double)src.i;
	const double dst_number = dst->is_float ? (double)dst->f : (double)dst->i;

	switch (op) {
		case 1:
		case 2:
		case 3:
		case 4:
			if (!src.is_float && !dst->is_float) {
				const uint32_t a = (uint32_t)dst->i;
				const uint32_t b = (uint32_t)src.i;
				dst->i = (int32_t)(op == 1 ? b : op == 2 ? a + b : op == 3 ? a - b : a * b);
			} else {
				const double result = op == 1 ? src_number
				                      : op == 2 ? dst_number + src_number
				                      : op == 3 ? dst_number - src_number
				                      : dst_number * src_number;
				if (dst->is_float) {
					dst->f = (float)result;
				} else {
					dst->i = AkyVMix02Truncate(result);
				}
			}
			return true;

		case 5: {
			int32_t dividend = dst->i;
			if (dst->f != 0.0f) {
				dividend = AkyVMix02Truncate(dst->f);
			}
			const int32_t divisor = src.is_float ? AkyVMix02Truncate(src.f) : src.i;
			if (!src.is_float && !dst->is_float) {
				if (divisor == 0 || (dst->i == INT32_MIN && divisor == -1)) {
					if (AkyVMix02ReportOnce(record_id)) {
						NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record %d: division by zero - left out (the original stops with a divide error)", record_id);
					}
					return false;
				}
				dst->i /= divisor;
			} else if (dst->is_float) {
				dst->f = (float)(dst_number / src_number);
			} else {
				dst->i = AkyVMix02Truncate(dst_number / src_number);
			}
			if (w[10] == 1) {
				if (divisor == 0 || (dividend == INT32_MIN && divisor == -1)) {
					if (AkyVMix02ReportOnce(record_id)) {
						NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record %d: remainder of a division by zero - not stored", record_id);
					}
				} else {
					akyvmix02_variables[AKYVMIX02_SLOT_REMAINDER] = dividend % divisor;
				}
			}
			return true;
		}

		case 6: {
			const double result = pow(dst_number, src_number);
			if (dst->is_float) {
				dst->f = (float)result;
			} else {
				dst->i = AkyVMix02Truncate(result);
			}
			return true;
		}

		case 7: {
			const double result = sqrt(dst_number);
			if (dst->is_float) {
				dst->f = (float)result;
			} else {
				dst->i = AkyVMix02Truncate(result);
			}
			return true;
		}

		case 0x0d:
			if (!src.is_float && !dst->is_float && dst->i >= 0) {
				if (src.i < 100) {
					const uint32_t bit = 1u << (src.i & 31);
					if (!((uint32_t)dst->i & bit)) {
						dst->i = (int32_t)((uint32_t)dst->i + bit);
					}
				} else if (src.i < 200) {
					const uint32_t bit = 1u << ((src.i - 100) & 31);
					if ((uint32_t)dst->i & bit) {
						dst->i = (int32_t)((uint32_t)dst->i - bit);
					}
				}
			}
			return true;

		case 0x0e: {
			const int32_t low_slot = AkyVMix02BankSlot(2, w[2]);
			const int32_t high_slot = AkyVMix02BankSlot(2, w[3]);
			if (low_slot < 0 || high_slot < 0) {
				if (AkyVMix02ReportOnce(record_id)) {
					NGLog(NG_LOG_TYPE_ERROR,
					      "AkyVMix02 variable record %d: a random number needs two of the game's variables 1..45 as bounds (has %u and %u) - left out",
					      record_id, w[2], w[3]);
				}
				return false;
			}
			const int32_t low = akyvmix02_variables[low_slot];
			const int32_t range = (int32_t)((uint32_t)akyvmix02_variables[high_slot] - (uint32_t)low + 1u);
			if (range == 0) {
				if (AkyVMix02ReportOnce(record_id)) {
					NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record %d: a random number over an empty range - left out", record_id);
				}
				return false;
			}
			// The result travels as a whole number; a decimal destination is
			// written back unchanged.
			if (!dst->is_float) {
				dst->i = (int32_t)((uint32_t)low + (uint32_t)((int32_t)GetRandomControl() % range));
			}
			return true;
		}

		default:
			if (AkyVMix02ReportOnce(record_id)) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 variable record %d: operation %u is none the plugin has - nothing changes", record_id, op);
			}
			return false;
	}
}

static void AkyVMix02FormatValue(const AkyVMix02Value& value, char* text, size_t size) {
	if (value.is_float) {
		snprintf(text, size, "%g (decimal)", (double)value.f);
	} else {
		snprintf(text, size, "%d", value.i);
	}
}

// Flipeffect 587 on one record's words.
static void AkyVMix02RunVariableRecord(const uint16_t* w, int32_t record_id) {
	AkyVMix02Value source;
	AkyVMix02Value dest;
	if (AkyVMix02ReadOperand(w[1], w[2], w[3], w[4], w[5], true, record_id, &source) == AKYVMIX02_ACCESS_ABORT) {
		return;
	}
	// The destination's present value is read AFTER the source (the plugin's
	// order; with a memory zone on both sides the selection ends on the
	// destination's object), the operation applied, the result written back.
	const AkyVMix02Access dest_access = AkyVMix02ReadOperand(w[6], w[7], 0xffff, w[8], w[9], false, record_id, &dest);
	if (dest_access == AKYVMIX02_ACCESS_ABORT) {
		return;
	}
	if (!AkyVMix02ApplyOperation(w, record_id, source, &dest)) {
		return;
	}
	if (dest_access == AKYVMIX02_ACCESS_OK) {
		AkyVMix02WriteOperand(w[6], w[7], dest);
	} else if (AkyVMix02ReportOnce(record_id)) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix02 variable record %d: its destination (kind %u, index %u) names nothing - nothing is written, as on the original",
		      record_id, w[6], w[7]);
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		char source_text[48];
		char dest_text[48];
		AkyVMix02FormatValue(source, source_text, sizeof(source_text));
		AkyVMix02FormatValue(dest, dest_text, sizeof(dest_text));
		if (w[6] == AKYVMIX02_KIND_ITEM_MEMORY) {
			fprintf(stderr, "AKYVMIX02_VAR_OP: gc=%d record=%d op=%u source=%s item %d (NGLE %u) field %u=%s\n",
			        (int32_t)GlobalCounter, record_id, w[0], source_text, ng_selected_item_index, w[8], w[7], dest_text);
		} else {
			fprintf(stderr, "AKYVMIX02_VAR_OP: gc=%d record=%d op=%u source=%s kind %u [%u]=%s%s\n",
			        (int32_t)GlobalCounter, record_id, w[0], source_text, w[6], w[7], dest_text,
			        dest_access == AKYVMIX02_ACCESS_OK ? "" : " (not written)");
		}
		fflush(stderr);
	}
}

// Condition 114 on one record's words (0x100121d2..): the TARGET (w7..w9)
// against the source. Modes 8 '>', 9 '>=', 10 '<', 11 '<=', 12 '=='; with a
// decimal on either side the comparison is made in decimals. Mode 13: bit
// (source - 200) of the target is set - whole numbers only, never true for a
// negative target or a source below 200.
static bool AkyVMix02CompareRecord(const uint16_t* w, int32_t record_id) {
	AkyVMix02Value source;
	AkyVMix02Value target;
	if (AkyVMix02ReadOperand(w[1], w[2], w[3], w[4], w[5], true, record_id, &source) == AKYVMIX02_ACCESS_ABORT ||
	        AkyVMix02ReadOperand(w[6], w[7], 0xffff, w[8], w[9], false, record_id, &target) == AKYVMIX02_ACCESS_ABORT) {
		return false;
	}

	const bool decimal = source.is_float || target.is_float;
	const double s = source.is_float ? (double)source.f : (double)source.i;
	const double t = target.is_float ? (double)target.f : (double)target.i;
	const uint16_t mode = w[0];
	bool result;
	switch (mode) {
		case 0x08: result = decimal ? t > s : target.i > source.i; break;
		case 0x09: result = decimal ? t >= s : target.i >= source.i; break;
		case 0x0a: result = decimal ? t < s : target.i < source.i; break;
		case 0x0b: result = decimal ? t <= s : target.i <= source.i; break;
		case 0x0c: result = decimal ? t == s : target.i == source.i; break;
		case 0x0d:
			result = !decimal && target.i >= 0 && source.i >= 200 &&
			         ((uint32_t)target.i & (1u << ((source.i - 200) & 31))) != 0;
			break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix02 condition 114 record %d: unimplemented compare mode %u", record_id, mode);
			return false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		char source_text[48];
		char target_text[48];
		AkyVMix02FormatValue(source, source_text, sizeof(source_text));
		AkyVMix02FormatValue(target, target_text, sizeof(target_text));
		fprintf(stderr, "AKYVMIX02_COND114: record=%d mode=%u target=%s source=%s -> %d\n",
		        record_id, mode, target_text, source_text, (int32_t)result);
		fflush(stderr);
	}

	return result;
}

// T4P_DEBUG_AKYVMIX_SELFTEST=1 - no installed game has a record for most of
// the kinds and operations above, so this runs made-up records through the
// same two routines once, a second into the level, and prints what came out
// beside what the plugin's code gives. It overwrites the plugin's and TRNG's
// variables: a debugging run only.
static void AkyVMix02SelfTest() {
	int32_t failures = 0;
	auto run = [](uint16_t op, uint16_t sk, uint16_t w3, uint16_t w4, uint16_t dk, uint16_t w8, uint16_t w11 = 0xffff,
	              uint16_t w5 = 0xffff, uint16_t w9 = 0xffff, uint16_t w6 = 0xffff, uint16_t w10 = 0xffff) {
		const uint16_t w[AKYVMIX02_PARAM_RECORD_WORDS] = { op, sk, w3, w4, w5, w6, dk, w8, w9, w10, w11 };
		AkyVMix02RunVariableRecord(w, -1);
	};
	auto read = [](uint16_t kind, uint16_t index) {
		AkyVMix02Value v;
		AkyVMix02ReadOperand(kind, index, 0xffff, 0xffff, 0xffff, false, -1, &v);
		return v.is_float ? (double)v.f : (double)v.i;
	};
	auto expect = [&failures, &read](const char* what, uint16_t kind, uint16_t index, double want) {
		const double got = read(kind, index);
		if (got != want) {
			failures++;
		}
		fprintf(stderr, "AKYVMIX02_SELFTEST: %-52s want %g got %g %s\n", what, want, got, got == want ? "ok" : "FAIL");
	};
	auto compare = [&failures](const char* what, uint16_t mode, uint16_t sk, uint16_t w3, uint16_t w4, uint16_t dk, uint16_t w8, bool want) {
		const uint16_t w[AKYVMIX02_PARAM_RECORD_WORDS] = { mode, sk, w3, w4, 0xffff, 0xffff, dk, w8, 0xffff, 0xffff, 0xffff };
		const bool got = AkyVMix02CompareRecord(w, -1);
		if (got != want) {
			failures++;
		}
		fprintf(stderr, "AKYVMIX02_SELFTEST: %-52s want %d got %d %s\n", what, (int32_t)want, (int32_t)got, got == want ? "ok" : "FAIL");
	};
	const uint16_t NONE = 0xffff;
	const uint16_t IMM = AKYVMIX02_KIND_IMMEDIATE;

	run(1, IMM, 7, NONE, 1, 1);
	expect("level 1 = 7", 1, 1, 7);
	run(2, IMM, 5, NONE, 1, 1);
	expect("level 1 += 5", 1, 1, 12);
	run(4, IMM, 3, NONE, 1, 1);
	expect("level 1 *= 3", 1, 1, 36);
	run(3, IMM, 6, NONE, 1, 1);
	expect("level 1 -= 6", 1, 1, 30);
	run(5, IMM, 7, NONE, 1, 1, 1);
	expect("level 1 /= 7", 1, 1, 4);
	expect("  its remainder in game 40", 2, 40, 2);
	run(1, 1, 1, NONE, 2, 3);
	expect("game 3 = level 1", 2, 3, 4);
	run(1, IMM, 2, 500, 3, 2);
	expect("level decimal 2 = 2.5", 3, 2, 2.5);
	run(4, 1, 1, NONE, 3, 2);
	expect("level decimal 2 *= level 1", 3, 2, 10);
	run(1, 3, 2, NONE, 1, 5);
	expect("level 5 = level decimal 2", 1, 5, 10);
	run(2, IMM, 1, 900, 1, 5);
	expect("level 5 += 1.9 (truncated)", 1, 5, 11);
	run(3, IMM, 1, NONE, 1, 5);
	run(6, IMM, 2, NONE, 1, 5);
	expect("level 5 (10) to the power of 2", 1, 5, 100);
	run(7, IMM, 0, NONE, 1, 5);
	expect("square root of level 5", 1, 5, 10);
	run(1, IMM, 0, NONE, 1, 6);
	run(13, IMM, 3, NONE, 1, 6);
	run(13, IMM, 0, NONE, 1, 6);
	expect("level 6: bits 3 and 0 set", 1, 6, 9);
	run(13, IMM, 103, NONE, 1, 6);
	expect("level 6: bit 3 cleared", 1, 6, 1);
	run(1, IMM, 4660, NONE, 0x05, 0);
	expect("Local Alfa long = 4660", 0x05, 0, 4660);
	expect("  its byte 2", 0x07, 2, 18);
	run(1, IMM, (uint16_t)-2, NONE, 0x08, 0);
	expect("Local Beta long = -2: short 1", 0x09, 1, -2);
	expect("  its byte 4", 0x0a, 4, 255);
	run(1, IMM, 0, NONE, 0x11, 0);
	run(1, IMM, 200, NONE, 0x13, 3);
	expect("Global Beta byte 3 = 200: the long", 0x11, 0, 13107200);
	run(1, IMM, 77, NONE, 0x1e, 0);
	run(1, 0x1e, 0, NONE, 1, 9);
	expect("level 9 = Current Value (77)", 1, 9, 77);
	run(1, AKYVMIX02_KIND_CODE_MEMORY, 3, NONE, 1, 12);
	expect("level 12 = code memory 3 (level number)", 1, 12, gfCurrentLevel);
	run(1, AKYVMIX02_KIND_INVENTORY_MEMORY, 0, NONE, 1, 13, NONE, 0);
	expect("level 13 = inventory item 0, field 0", 1, 13, NGGetInventoryMemory(0));
	{   // slot and animation memory, both ways, and an object's light (log 1310): Lara's slot, its animation 103, item 0
		const uint16_t SLOT = AKYVMIX02_KIND_SLOT_MEMORY, ANIM = AKYVMIX02_KIND_ANIMATION_MEMORY, ITEM = AKYVMIX02_KIND_ITEM_MEMORY;
		const int16_t hp = objects[LARA].hit_points, end = anims[objects[LARA].anim_index + 103].frame_end;
		run(1, IMM, 77, NONE, SLOT, 9, NONE, NONE, LARA);
		run(1, SLOT, 9, NONE, 1, 14, NONE, LARA);
		expect("Lara's slot: HP = 77, read back", 1, 14, 77);
		run(1, IMM, (uint16_t)hp, NONE, SLOT, 9, NONE, NONE, LARA);
		run(1, ANIM, 12, NONE, 1, 15, NONE, LARA, NONE, 103);
		expect("animation 103 of Lara's slot: last frame", 1, 15, end);
		run(2, IMM, 3, NONE, ANIM, 12, NONE, NONE, LARA, NONE, 103);
		run(1, ANIM, 12, NONE, 1, 15, NONE, LARA, NONE, 103);
		expect("  three more", 1, 15, end + 3);
		run(1, IMM, (uint16_t)end, NONE, ANIM, 12, NONE, NONE, LARA, NONE, 103);
		uint16_t ngle = 0;
		while (ngle < 4000 && NGScriptItemIndex(ngle) != lara.item_number)
			ngle++;
		const int32_t ambient = lara_item->il.ambient;
		run(1, ITEM, 34, NONE, 1, 16, NONE, ngle);
		expect("Lara's light, the room's colour", 1, 16, ambient);
		run(1, IMM, 255, NONE, ITEM, 33, NONE, NONE, ngle);
		run(1, ITEM, 33, NONE, 1, 16, NONE, ngle);
		expect("Lara's light, blue = 255", 1, 16, 255);
		compare("an immediate as the target counts as 0", 12, IMM, 0, NONE, IMM, 7, true);
	}
	run(1, IMM, 10, NONE, 2, 1);
	run(1, IMM, 12, NONE, 2, 2);
	run(14, IMM, 1, 2, 1, 10);
	{
		const double got = read(1, 10);
		const bool ok = got >= 10 && got <= 12;
		if (!ok) {
			failures++;
		}
		fprintf(stderr, "AKYVMIX02_SELFTEST: %-52s want 10..12 got %g %s\n", "level 10 = random between game 1 and game 2", got, ok ? "ok" : "FAIL");
	}
	run(2, IMM, 1, NONE, 1, 80);
	expect("level 80 does not exist: reads", 1, 80, 0);
	run(5, IMM, 0, NONE, 1, 1);
	expect("level 1 / 0 is left out", 1, 1, 4);
	compare("level 1 (4) > 3", 8, IMM, 3, NONE, 1, 1, true);
	compare("level 1 (4) < 3", 10, IMM, 3, NONE, 1, 1, false);
	compare("level decimal 2 (10) == 10", 12, IMM, 10, NONE, 3, 2, true);
	compare("level 1 (4) <= 4.5", 11, IMM, 4, 500, 1, 1, true);
	compare("level 6 (1) has bit 0", 13, IMM, 200, NONE, 1, 6, true);
	compare("level 6 (1) has bit 1", 13, IMM, 201, NONE, 1, 6, false);

	fprintf(stderr, "AKYVMIX02_SELFTEST: %d failure(s)\n", failures);
	fflush(stderr);
}

// "Set current objective" - confirmed real via this level's own string
// table: ng_strings[312..323] is a coherent 12-entry quest-objective list
// ("Meet with Yeshe the monk." through "Save the world!"), and
// trigger_group 833 (the same group whose flip 203 call shows the
// "Current Objective:" label) fires flip 591 with timer values 30-34,
// which line up exactly with a 312 + (timer - OBJECTIVE_TIMER_BASE)
// mapping. Unlike script-authored TEXT_PRINT_* flip calls, this reaches
// the engine via the plugin's own internal PerformFlipeffect() with
// Arg2==0 - confirmed via TRNG's own SDK source (trng.cpp) that this path
// forwards Arg1 as a full, un-split value instead of packing it into a
// single timer byte, which is exactly why the target string (312) could
// never be found anywhere in the compiled script data.
const int32_t AKYVMIX02_FLIPEFFECT_SET_OBJECTIVE = 591;
const int32_t OBJECTIVE_TIMER_BASE = 30;
const int32_t OBJECTIVE_STRING_BASE = 312;
const int32_t OBJECTIVE_COUNT = 12; // ng_strings[312..323]; ng_strings[324] is a sentinel ("ERROR_...")

// Synthetic PARAM_PRINT_TEXT slot for the objective VALUE line - index 0 is
// never populated by any real script data (ids are 1-based, matching this
// file's own CHECKPOINTS[] convention), so it's safe to claim at runtime.
// The plugin's flip 591 call carries no print_text_id of its own (Extra is
// always 0 from the script-trigger dispatch - see trng_triggergroup.cpp),
// so there's no authored formatting record to reuse; this mirrors
// print_text_id 25 (the "Current Objective:" label's own record) but one
// line lower, matching the 20-unit line spacing this level's other paired
// two-line texts use (e.g. ids 1/4, both x=100, 20 apart in y).
const int32_t OBJECTIVE_VALUE_PRINT_TEXT_ID = 0;
bool objective_value_print_text_initialized = false;

// Audio track numbers (Engine/audio/<N>_description.ogg). 242_Tao2
// begining.ogg - the CORRECT narration, confirmed in play (Ursula K. Le Guin's
// translation of Tao Te Ching 52 - "In the beginning was the Dao...
// Knowing how to yield is strength"), and it already has its own gong hit
// baked in at both the start and the end, so no separate gong track is
// played here (070_gong.ogg was tried separately and was wrong AND
// redundant - an unrelated TR2 track that happens to also open with a
// gong-like hit). 109_meditativelow.ogg is the correct
// closing-music track (two earlier guesses, 003 and 112, were both wrong),
// and it plays DURING the pause, not after it. (094 - "I
// feel stronger now" - is NOT here; see file comment above.)
const int32_t TRACK_NARRATION_CHECKPOINT_1 = 242;
const int32_t TRACK_CLOSING_MUSIC = 109;
// 094_lara stronger.ogg ("I feel stronger now") is NOT played from here -
// a real playthrough showed that this line belongs to the
// idle-triggered flyby (ENV_PLAYER_IS_SLEEPING, see trng_env_condition.cpp),
// not to the checkpoint/narration sequence. It was wrongly played here in an
// earlier version, before the real trigger was known.

const int32_t FPS = 30;
// Safety cap in case the narration channel's "active" flag never clears
// (e.g. a bad track number) — don't hang the sequencer forever.
const int32_t NARRATION_MAX_FRAMES = 90 * FPS;
// Stands in for the real flyby's duration, which isn't known (no working
// camera reproduction - see file comment) - just long enough for the
// closing music to establish a mood shift before the voice line, not a
// measured match to the real cutscene's length.
const int32_t PAUSE_HOLD_FRAMES = 10 * FPS;

struct AkyVMix02Checkpoint {
	int32_t x, y, z;
	int16_t room_number;
	int32_t radius;
	int32_t narration_track;
};

// Position is Lara's exact in-game position when parked directly in front
// of the book by the level's own savegame (verified, not guessed). Radius
// is a generous single sector.
const AkyVMix02Checkpoint CHECKPOINTS[] = {
	{}, // index 0 unused (checkpoint ids are 1-based in the script)
	{65590, -25344, 45754, 174, 1024, TRACK_NARRATION_CHECKPOINT_1},
};
const int32_t CHECKPOINT_COUNT = sizeof(CHECKPOINTS) / sizeof(CHECKPOINTS[0]);

bool checkpoint_reached[CHECKPOINT_COUNT];

// Audio channels: only 2 exist total. Channel 0 is normally the level's
// ambient loop; commandeered here for the closing music (a brief
// interruption). Channel 1 is used for one-shot narration/VO throughout
// this engine, so the narration goes there.
const uint8_t CHANNEL_AMBIENT = 0;
const uint8_t CHANNEL_VOICE = 1;

enum class SequencePhase {
	NARRATION,
	PAUSE,
	DONE
};

bool sequence_active = false;
int32_t sequence_checkpoint_id = 0;
SequencePhase sequence_phase = SequencePhase::NARRATION;
int32_t sequence_phase_frame = 0;

int64_t SquaredDistance(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2) {
	int64_t dx = x1 - x2, dy = y1 - y2, dz = z1 - z2;
	return dx * dx + dy * dy + dz * dz;
}

void AdvancePhase(SequencePhase next) {
	sequence_phase = next;
	sequence_phase_frame = 0;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_PHASE: GlobalCounter=%u phase=%d\n", (uint32_t)GlobalCounter, (int32_t)next);
		fflush(stderr);
	}
}

} // namespace

bool NGAkyVMix02RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count) {
	// Categories 2, 4 and 8 (log 1308).
	if (NGAkyVMix02ToolsRecord(level, param_category, words, word_count)) {
		return true;
	}

	// Category 3: an on-screen text panel definition (flipeffect 591).
	if (param_category == 3 && word_count >= 2) {
		uint16_t panel_id = words[0];

		AkyVMix02PanelRecord* panel = NULL;
		for (int32_t i = 0; i < akyvmix02_panel_records.Count(); i++) {
			if (akyvmix02_panel_records[i].id == panel_id && akyvmix02_panel_records[i].level == level) {
				panel = &akyvmix02_panel_records[i]; // re-parse: overwrite in place
				break;
			}
		}
		if (!panel) {
			panel = &akyvmix02_panel_records.Add();
		}

		panel->level = level;
		panel->id = panel_id;
		for (uint32_t i = 0; i < AKYVMIX02_PANEL_RECORD_WORDS; i++) {
			panel->words[i] = (i < word_count) ? words[i] : 0xffff;
		}

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_PANEL_DEF: level=%u id=%u slot=%u x=%u y=%u style=%u color_rgb=%u string=%u selectors=[%u %u %u]\n",
			        level, panel_id, panel->words[1], panel->words[2], panel->words[3],
			        panel->words[4] & 0xff, panel->words[5] & 0xff, panel->words[6],
			        panel->words[7], panel->words[8], panel->words[9]);
			fflush(stderr);
		}

		return true;
	}

	// Category 5: a fading 2D sprite overlay definition (flipeffect 595).
	if (param_category == 5 && word_count >= 12) {
		uint16_t overlay_id = words[0];

		AkyVMix02OverlayRecord* rec = NULL;
		for (int32_t i = 0; i < akyvmix02_overlay_records.Count(); i++) {
			if (akyvmix02_overlay_records[i].id == overlay_id && akyvmix02_overlay_records[i].level == level) {
				rec = &akyvmix02_overlay_records[i]; // re-parse: overwrite in place
				break;
			}
		}
		if (!rec) {
			rec = &akyvmix02_overlay_records.Add();
		}

		rec->level = level;
		rec->id = overlay_id;
		rec->slot = words[1];
		rec->sprite_object = words[2];
		rec->sprite_index = words[3];
		rec->x = words[4];
		rec->y = words[5];
		rec->w = words[6];
		rec->h = words[7];
		rec->opacity = words[8];
		rec->fade_in = words[9];
		rec->fade_out = words[10];
		rec->hold = (int16_t)words[11];

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_OVERLAY_DEF: level=%u id=%u slot=%u obj=%u sprite=%u rect=(%u,%u %ux%u) opacity=%u fade=%u/%u hold=%d\n",
			        level, overlay_id, rec->slot, rec->sprite_object, rec->sprite_index,
			        rec->x, rec->y, rec->w, rec->h, rec->opacity, rec->fade_in, rec->fade_out, (int32_t)rec->hold);
			fflush(stderr);
		}

		return true;
	}

	// Category 7: a room test for condition 112 (see AkyVMix02RoomCondition).
	if (param_category == 7 && word_count >= 4) {
		AkyVMix02RoomTestRecord* rec = NULL;
		for (int32_t i = 0; i < akyvmix02_room_tests.Count(); i++) {
			if (akyvmix02_room_tests[i].id == words[0] && akyvmix02_room_tests[i].level == level) {
				rec = &akyvmix02_room_tests[i];
				break;
			}
		}
		if (!rec) {
			rec = &akyvmix02_room_tests.Add();
		}
		rec->level = level;
		rec->id = words[0];
		rec->type = (uint8_t)words[1];
		rec->flags = words[2];
		rec->room = (int16_t)words[3];
		rec->v2 = word_count >= 5 ? (int16_t)words[4] : (int16_t)-1;
		return true;
	}

	// Category 6: a "drops on the lens" definition (flipeffect 596). The
	// handler (0x1000aa89) copies twenty arguments of the record into the
	// plugin's globals 0x1003e834..0x1003e85b; see the block above
	// NGAkyVMix02LensDropsFlip for what each one does.
	if (param_category == 6 && word_count >= 20) {
		uint16_t lens_id = words[0];
		AkyVMix02LensRecord* rec = NULL;
		for (int32_t i = 0; i < akyvmix02_lens_records.Count(); i++) {
			if (akyvmix02_lens_records[i].id == lens_id && akyvmix02_lens_records[i].level == level) {
				rec = &akyvmix02_lens_records[i];
				break;
			}
		}
		if (!rec) {
			rec = &akyvmix02_lens_records.Add();
		}
		rec->level = level;
		rec->id = lens_id;
		rec->flags = words[1];
		rec->static_slot = (int16_t)words[2];
		rec->static_distance = (int16_t)words[3];
		rec->lara_distance = (int16_t)words[4];
		rec->sprite_object = words[5];
		rec->sprite_index = (int16_t)words[6];
		rec->w = (int16_t)words[7];
		rec->h = (int16_t)words[8];
		rec->opacity = words[9];
		rec->x0 = (int16_t)words[10];
		rec->y0 = (int16_t)words[11];
		rec->x_range = (int16_t)words[12];
		rec->y_range = (int16_t)words[13];
		rec->chance_new = (uint8_t)words[14];
		rec->chance_old = (uint8_t)words[15];
		rec->fade_in = (int16_t)words[16];
		rec->fade_out = (int16_t)words[17];
		rec->count = (int16_t)words[18];
		rec->stop_mode = (uint8_t)words[19];
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_LENS_DEF: level=%u id=%u flags=0x%x static=%d within %d sprite=%u/%d size=%dx%d area=(%d,%d +%d,+%d) chance=%u/%u fade=%d/%d count=%d stop_mode=%u\n",
			        level, lens_id, rec->flags, rec->static_slot, rec->static_distance, rec->sprite_object, rec->sprite_index,
			        rec->w, rec->h, rec->x0, rec->y0, rec->x_range, rec->y_range, rec->chance_new, rec->chance_old,
			        rec->fade_in, rec->fade_out, rec->count, rec->stop_mode);
			fflush(stderr);
		}
		return true;
	}

	if (param_category != 1 || word_count < 2) {
		return false;
	}

	uint16_t id = words[0];

	AkyVMix02ParamRecord* record = NULL;
	for (int32_t i = 0; i < akyvmix02_param_records.Count(); i++) {
		if (akyvmix02_param_records[i].id == id && akyvmix02_param_records[i].level == level) {
			record = &akyvmix02_param_records[i]; // re-parse: overwrite in place
			break;
		}
	}
	if (!record) {
		record = &akyvmix02_param_records.Add();
	}

	record->level = level;
	record->id = id;
	for (uint32_t i = 0; i < AKYVMIX02_PARAM_RECORD_WORDS; i++) {
		record->words[i] = (i + 1 < word_count) ? words[i + 1] : 0xffff;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_PARAM: level=%u id=%u words=[%u %u %u %u %u %u %u %u %u %u %u]\n",
		        level, id, record->words[0], record->words[1], record->words[2], record->words[3],
		        record->words[4], record->words[5], record->words[6], record->words[7],
		        record->words[8], record->words[9], record->words[10]);
		fflush(stderr);
	}

	return true;
}

// Level setup. The plugin clears its level data before every level is loaded
// (callback 4, 0x10001650: 0x74a bytes at 0x1003e637); the hub's level block or
// a savegame brings it back afterwards. Its game data it clears in cbInitLevel
// (callback 16, 0x10001122..0x10001234) when TRNG's flags say the level starts
// "from a new game, or by a level jump with resethub" (FIL_FROM_NEW_LEVEL: no
// savegame, no hub block) - whole numbers 1..40 and decimals 1..3 of it, which
// is the author's slip: the port clears all 45 and 5. The Reset-Hub half is
// sgInitialiseHub's call (log 1026; "only once", as this said until then, was
// wrong).
void NGAkyVMix02ResetVariables() {
	for (int32_t slot = 0; slot < AKYVMIX02_VAR_BANK_SIZE; slot++) {
		if (gfInitialiseGame || !AkyVMix02SlotIsGlobal(slot)) {
			akyvmix02_variables[slot] = 0;
		}
	}
	// the same block: the switches of flipeffect 599 and 598's flag (log 924)
	memset(akyvmix02_switches, 0, sizeof(akyvmix02_switches));
	akyvmix02_flare_arm_release = false;
}

// Before a savegame FILE is read: chunk 0x8435 names only the variables that
// are not zero, so the game's ones it leaves out must not keep the value of
// the session that is being thrown away.
void NGAkyVMix02ResetGlobalVariables() {
	for (int32_t slot = 0; slot < AKYVMIX02_VAR_BANK_SIZE; slot++) {
		if (AkyVMix02SlotIsGlobal(slot)) {
			akyvmix02_variables[slot] = 0;
		}
	}
}

bool NGAkyVMix02VariableIsGlobal(int32_t index) {
	return index < AKYVMIX02_VAR_BANK_SIZE && AkyVMix02SlotIsGlobal(index);
}

// --- panels ---------------------------------------------------------------

// The slots are the plugin's GAME data: nothing in it clears them when a level
// starts, a level jump keeps them on screen and a savegame brings its own. The
// port clears them for the title level (every new game passes through it) and
// before a savegame is restored - the plugin never does, so a panel left on
// screen showed over the title and into the next new game (log 1104; [port]).
void NGAkyVMix02ResetPanels() {
	memset(akyvmix02_panel_slots, 0, sizeof(akyvmix02_panel_slots));
	memset(akyvmix02_panel_slot_record, 0, sizeof(akyvmix02_panel_slot_record));
	akyvmix02_panel_last_slot = 0;
	NGAkyVMix02ToolsGameStart();   // the screen of numbers is GAME data as well (log 1308)
	NGAkyVMix03ToolsGameStart();   // and which clips are begun (log 1309)
}

static void AkyVMix02CopyPanelRecord(int32_t slot, const AkyVMix02PanelRecord* panel) {
	// 0x1000a62a: words 2, 3, 6, 7-9 whole, the style and the colour as bytes.
	AkyVMix02PanelCopy& c = akyvmix02_panel_slots[slot];
	c.x = panel->words[2];
	c.y = panel->words[3];
	c.style = (uint8_t)(panel->words[4] & 0xff);
	c.color = (uint8_t)(panel->words[5] & 0xff);
	c.string_id = panel->words[6];
	for (int32_t i = 0; i < 3; i++) {
		c.sel[i] = panel->words[7 + i];
	}
	akyvmix02_panel_slot_record[slot] = panel->id;
	akyvmix02_panel_last_slot = (uint8_t)slot;
}

uint16_t NGAkyVMix02GetPanelSlotRecord(int32_t slot) {
	if (slot < 0 || slot >= AKYVMIX02_PANEL_SLOTS || akyvmix02_panel_slots[slot].visible != 1) {
		return 0;
	}
	return akyvmix02_panel_slot_record[slot];
}

// The port's own chunk 0x8438 (saves before log 1104): a shown record per slot.
void NGAkyVMix02SetPanelSlotRecord(int32_t slot, uint16_t record_id) {
	if (slot < 0 || slot >= AKYVMIX02_PANEL_SLOTS) {
		return;
	}
	const AkyVMix02PanelRecord* panel = AkyVMix02FindPanelRecord(record_id);
	if (!panel) {
		return;
	}
	AkyVMix02CopyPanelRecord(slot, panel);
	akyvmix02_panel_slots[slot].visible = 1;
}

void NGAkyVMix02GetPanelState(AkyVMix02PanelCopy* slots, uint8_t* last_slot) {
	memcpy(slots, akyvmix02_panel_slots, sizeof(akyvmix02_panel_slots));
	*last_slot = akyvmix02_panel_last_slot;
}

// From TRNG's savegame (the plugin's GLOBAL block): the copies as they were.
// The record each came from is looked up for the port's debug lines only.
void NGAkyVMix02SetPanelState(const AkyVMix02PanelCopy* slots, uint8_t last_slot) {
	memcpy(akyvmix02_panel_slots, slots, sizeof(akyvmix02_panel_slots));
	akyvmix02_panel_last_slot = last_slot;
	for (int32_t s = 0; s < AKYVMIX02_PANEL_SLOTS; s++) {
		akyvmix02_panel_slot_record[s] = 0;
		for (int32_t i = 0; i < akyvmix02_panel_records.Count(); i++) {
			const AkyVMix02PanelRecord& r = akyvmix02_panel_records[i];
			const AkyVMix02PanelCopy& c = slots[s];
			if (r.level == (uint32_t)gfCurrentLevel && (int32_t)(r.words[1] & 0xff) - 1 == s && r.words[2] == c.x &&
			    r.words[3] == c.y && r.words[6] == c.string_id && r.words[7] == c.sel[0]) {
				akyvmix02_panel_slot_record[s] = r.id;
				break;
			}
		}
	}
}

// Flipeffect 591, 0x1000a62a: <&> the record, (E) 0 show, 1 hide, any other
// value copies the record and changes nothing else. Showing or hiding copies the
// record's values into its slot; hiding hides the SLOT, whichever record it
// shows (log 1104 - until then the port hid it only when it showed this record,
// a rule of July 2026 that was never read in the DLL).
bool NGAkyVMix02PanelFlip(uint16_t record_id, uint16_t mode) {
	const AkyVMix02PanelRecord* panel = AkyVMix02FindPanelRecord(record_id);
	if (!panel) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix02 flip 591: no category-3 Parameters record %u", record_id);
		return true;
	}

	// The plugin stores the slot 1-based and subtracts one (`mov cl,[rec+2];
	// dec cl`). A record with slot 0 would index -1 there, so treat it as
	// malformed rather than reproducing an out-of-bounds write.
	int32_t slot = (int32_t)(panel->words[1] & 0xff) - 1;
	if (slot < 0 || slot >= AKYVMIX02_PANEL_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flip 591: record %u has out-of-range slot %u", record_id, panel->words[1]);
		return true;
	}

	AkyVMix02CopyPanelRecord(slot, panel);
	if (mode == 0) {
		akyvmix02_panel_slots[slot].visible = 1;
	} else if (mode == 1) {
		akyvmix02_panel_slots[slot].visible = 0;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_FLIP591: record=%u slot=%d %s\n", record_id, slot,
		        mode == 0 ? "SHOW" : mode == 1 ? "hide" : "copy only");
		fflush(stderr);
	}

	return true;
}

// One of a panel record's three value selectors, as the plugin's draw loop reads it (a chain of comparisons,
// 0x10023bb0..0x10025b..; the same three times). False for a selector it does not know - 0xffff, "unused", among them.
//   0..44     whole number 1..45 of the GAME (0x1003e3d9)     45..89    whole number 1..45 of the LEVEL (0x1003e652)
//   90..183   TRNG's savegame memory, field 0..0x5d           184..223  the Selected Item's memory, field 0..0x27
//   224..228  decimal number 1..5 of the GAME (0x1003e48d)    229..233  decimal number 1..5 of the LEVEL (0x1003e706)
//   234..243  the selected inventory item, field 0..9         244..267  TRNG's code memory, field 0..0x17
//   268..286  the Selected Slot, field 0..0x12                287..305  the Selected Animation, field 0..0x12
// The memory zones are read through TRNG's service 61 (LeggiVariabileMem) with the zone's type word (0x10043354.. = 0x100,
// 0x200, 0x400, 0x800, 0x1000, 0x2000, set at 0x10033740) and the field.
struct AkyVMix02PanelValue {
	bool is_float = false;
	int32_t i = 0;
	double f = 0.0;
};

// A panel is drawn every frame: what a memory reader has to complain about (nothing selected, a field with no counterpart)
// is written the first time the selector is read in a level.
static uint8_t akyvmix02_panel_selector_read[306];

static bool AkyVMix02ResolvePanelValue(uint16_t selector, AkyVMix02PanelValue* out) {
	*out = AkyVMix02PanelValue();

	if (selector < AKYVMIX02_PANEL_FIRST_BANK_LIMIT) {
		out->i = NGAkyVMix02GetVariable(AKYVMIX02_SLOT_GLOBAL_INT + 1 + (int32_t)selector);
		return true;
	}
	if (selector < AKYVMIX02_PANEL_ENGINE_SELECTOR_BASE) {
		out->i = NGAkyVMix02GetVariable((int32_t)selector - AKYVMIX02_PANEL_VAR_SELECTOR_BASE);
		return true;
	}
	if (selector >= sizeof(akyvmix02_panel_selector_read)) {
		return false;
	}
	if (selector >= 224 && selector <= 233) {
		out->is_float = true;
		out->f = selector <= 228 ? AkyVMix02SlotFloat(AKYVMIX02_SLOT_GLOBAL_FLOAT + 1 + (selector - 224))
		                         : AkyVMix02SlotFloat(AKYVMIX02_SLOT_LOCAL_FLOAT + 1 + (selector - 229));
		return true;
	}

	ng_log_silent = akyvmix02_panel_selector_read[selector] != 0;
	akyvmix02_panel_selector_read[selector] = 1;
	if (selector <= 183) {
		out->i = NGNumericGetSavegameValue(selector - 90);
	} else if (selector <= 223) {
		out->i = NGGetSelectedItemMemory(selector - 184);
	} else if (selector <= 243) {
		out->i = NGGetInventoryMemory(selector - 234);
	} else if (selector <= 267) {
		out->i = NGGetCodeMemory(selector - 244);
	} else if (selector <= 286) {
		out->i = NGGetSelectedSlotMemory(selector - 268);
	} else {
		out->i = NGGetSelectedAnimationMemory(selector - 287);
	}
	ng_log_silent = false;
	return true;
}

bool NGAkyVMix02ReadSelector(uint16_t selector, bool* decimal, int32_t* whole, double* real) {
	AkyVMix02PanelValue value;
	const bool known = AkyVMix02ResolvePanelValue(selector, &value);
	*decimal = value.is_float;
	*whole = value.i;
	*real = value.f;
	return known;
}

// Substitute the panel's values into its level-authored string.
//
// The plugin hands the string to vsprintf with up to three arguments: a whole number as it is, a decimal one as a double
// (0x1002bae4..0x1002bd87). The string is LEVEL DATA and it contains printf conversions ("Bells %d/9"), so here it must
// never be handed to a printf-family function as a format - that is exactly the hole just fixed in Log() (see
// specific/function_stubs.cpp). This walks it: a conversion takes the next value, with its own flags, width and precision
// ("%02d", "%.1f"), %% is a literal %, and anything else is copied as it stands, so a surprising string shows up as itself.
// A whole number asked for as a decimal one, or the other way round, is converted; vsprintf would read the stack askew.
static void AkyVMix02FormatPanelText(const char* format, const AkyVMix02PanelValue* values, int32_t value_count, char* out, size_t out_size) {
	size_t o = 0;
	int32_t next_value = 0;

	for (const char* p = format; *p && o + 1 < out_size; p++) {
		if (*p != '%') {
			out[o++] = *p;
			continue;
		}

		const char* spec = p + 1;
		while (*spec && (strchr("-+ #0123456789.", *spec) != NULL)) {
			spec++;
		}
		const size_t options = (size_t)(spec - (p + 1));
		while (*spec == 'l' || *spec == 'h') {
			spec++;
		}

		if (*spec == '%') {
			out[o++] = '%';
			p = spec;
			continue;
		}

		const bool whole = *spec && strchr("diuxXoc", *spec) != NULL;
		const bool decimal = *spec && strchr("fFeEgG", *spec) != NULL;
		if ((whole || decimal) && options <= 8) {
			char number[128];
			if (next_value < value_count) {
				const AkyVMix02PanelValue& value = values[next_value];
				char one[16];
				snprintf(one, sizeof(one), "%%%.*s%c", (int)options, p + 1, *spec);
				if (decimal) {
					snprintf(number, sizeof(number), one, value.is_float ? value.f : (double)value.i);
				} else {
					snprintf(number, sizeof(number), one, value.is_float ? (int32_t)value.f : value.i);
				}
			} else {
				// A string wanting more values than the record supplies: show that rather than inventing a 0.
				snprintf(number, sizeof(number), "?");
			}
			next_value++;
			for (const char* n = number; *n && o + 1 < out_size; n++) {
				out[o++] = *n;
			}
			p = spec;
			continue;
		}

		// Not a conversion we handle - copy the '%' through untouched.
		out[o++] = '%';
	}

	out[o] = 0;
}

// --- flipeffect 596: drops on the camera lens --------------------------
//
// Until log 807 this effect was taken for a "checkpoint camera" (its number
// was read as GET_STATIC_VIEW_BOX with the timer as an index) and shelved.
// The handler at 0x1000aa89 really does Get(GET_MY_PARAMETER_COMMAND, 6,
// <timer low byte>): `ecx` holds the GET code 9, `eax` the Parameters
// category 6 and `edx` the record id. It copies the record into ONE set of
// globals (there is a single effect, not a channel per record) and then:
//   (E) = 0  start: state 1, every counter cleared
//   (E) = 1  stop, in the way the record's own last byte names: 0xff at once,
//            1 "when the condition ends", 2 "let the drops fade one by one",
//            3 "fade once the condition ends".
// The per-frame half (0x1002f351..0x1002fc2d) scatters up to `count` sprites
// over a rectangle of the screen while a condition named by the flags holds:
//   flags 0x01  the camera's room is an outside room with rain or snow
//   flags 0x02  a static of slot `static_slot` stands within
//               `static_distance` of the camera, in the camera's room
//   flags 0x04  always
//   flags 0x08  the record is enabled at all
//   flags 0x10  Lara drips meanwhile, 0x20 she drips afterwards (log 1310)
//   flags 0x40  a full set of drops is kept instead of being renewed
// A drop appears with `chance_new` percent a frame; with the set full the
// oldest one is replaced at the same rate. When the condition ends (or a stop
// was asked for) the drops go one after the other, each fading over
// `fade_out` frames. Under water nothing is drawn.
//
// Record words after the id: flags, static slot, static distance, a distance
// for the dripping half (how near Lara the static has to be), sprite object, sprite index, width,
// height, opacity (0 -> 254, 1 -> 255), x, y, x range, y range (thousandths
// of the screen, as flipeffect 595's), chance of a new drop, chance of a
// fade step, fade-in frames, fade-out frames, count, stop mode.
//
// The half that draws nothing - the first-person test, the statics in reach,
// the dripping - is trng_akyvmix02_lens.h, run once a frame by
// NGAkyVMix02LensCycle as the plugin's cbCycleBegin does.
//
// NOT transcribed: the plugin's test of seven of its own state bytes
// (0x1003ed9f.. - other things it has on screen) before it draws.
struct AkyVMix02LensState {
	uint16_t record_id = 0;   // the record whose values are loaded (0x1003e85b)
	uint8_t active = 0;       // 0x1003e857: 0 off, 1 started, 2 drawing, 3 under water
	uint8_t mode = 0;         // 0x1003e858
	int16_t shown = 0;        // 0x1003e859
	uint16_t first = 0;       // 0x1003e9ee
	uint8_t new_latch = 0;    // 0x1003e9f0
	uint8_t lost = 0;         // 0x1003e9f1
	int16_t out_tick = 0;     // 0x1003e9f2
	int16_t in_tick = 0;      // 0x1003e9f4
	uint8_t replace = 0;      // 0x1003e9f6
	aky02::LensState rules = {};
	bool restart = false;     // the player's eyes changed since the drops were drawn last
	int32_t col_in = 0, col_out = 0;
	uint16_t xs[AKYVMIX02_LENS_MAX_DROPS + 2] = {};
	uint16_t ys[AKYVMIX02_LENS_MAX_DROPS + 2] = {};
};
static AkyVMix02LensState akyvmix02_lens;

static const AkyVMix02LensRecord* AkyVMix02FindLensRecord(uint16_t id) {
	for (int32_t i = 0; i < akyvmix02_lens_records.Count(); i++) {
		if (akyvmix02_lens_records[i].id == id && akyvmix02_lens_records[i].level == (uint32_t)gfCurrentLevel) {
			return &akyvmix02_lens_records[i];
		}
	}
	return NULL;
}

void NGAkyVMix02ResetLensDrops() {
	akyvmix02_lens = AkyVMix02LensState();
}

// The drops begin anew: after a change between the camera's view and Lara's eyes, and out of the water. The plugin performs its own 596
// for it, which forgets a stop that is under way: the drops are there for good again. Here the stop stands (log 1310).
static void AkyVMix02LensDropsAnew() {
	AkyVMix02LensState& s = akyvmix02_lens;
	s.restart = false;
	s.active = 1;
	s.shown = 0;
	s.first = 0;
	s.lost = 0;
	s.new_latch = 0;
	s.replace = 0;
	s.out_tick = 0;
	s.in_tick = 0;
}

static void AkyVMix02LensStart(uint16_t record_id) {
	AkyVMix02LensState& s = akyvmix02_lens;
	AkyVMix02LensDropsAnew();
	s.record_id = record_id;
	s.mode = 0;
	s.rules.meanwhile = 1;
	s.rules.afterwards = 1;
}

static bool akyvmix02_lens_debug_hold = false;

bool NGAkyVMix02LensDropsFlip(uint16_t record_id, uint16_t extra) {
	if (akyvmix02_lens_debug_hold) {
		return true;
	}
	const AkyVMix02LensRecord* rec = AkyVMix02FindLensRecord(record_id);
	if (!rec) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flip 596: no category-6 Parameters record %u in this level", record_id);
		return true;
	}
	AkyVMix02LensState& s = akyvmix02_lens;
	// Either form loads the record first - a "stop" naming another record than
	// the running one swaps its values in, there as here.
	s.record_id = record_id;
	if (extra == 0) {
		AkyVMix02LensStart(record_id);
	} else if (extra == 1) {
		if (rec->stop_mode == 0xff) {
			s.active = 0;
			aky02::LensStopAtOnce(s.rules, (uint8_t)rec->flags);
		} else if (rec->stop_mode >= 1 && rec->stop_mode <= 3) {
			s.mode = rec->stop_mode;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_FLIP596: GlobalCounter=%u record %u %s -> active=%u mode=%u\n",
		        (uint32_t)GlobalCounter, record_id, extra == 0 ? "start" : "stop", s.active, s.mode);
		fflush(stderr);
	}
	return true;
}

// The record's fields in the order flipeffect 596 copies them (log 1104).
bool NGAkyVMix02GetLensRecordWords(uint16_t record_id, uint16_t* words) {
	const AkyVMix02LensRecord* r = AkyVMix02FindLensRecord(record_id);
	if (!r) {
		return false;
	}
	const uint16_t v[19] = {r->flags, (uint16_t)r->static_slot, (uint16_t)r->static_distance, (uint16_t)r->lara_distance,
	                        r->sprite_object, (uint16_t)r->sprite_index, (uint16_t)r->w, (uint16_t)r->h, r->opacity,
	                        (uint16_t)r->x0, (uint16_t)r->y0, (uint16_t)r->x_range, (uint16_t)r->y_range, r->chance_new,
	                        r->chance_old, (uint16_t)r->fade_in, (uint16_t)r->fade_out, (uint16_t)r->count, r->stop_mode};
	memcpy(words, v, sizeof(v));
	return true;
}

bool NGAkyVMix02GetLensDropsState(uint16_t* out_record, uint16_t* out_active, uint16_t* out_mode) {
	if (!akyvmix02_lens.active) {
		return false;
	}
	if (out_record) *out_record = akyvmix02_lens.record_id;
	if (out_active) *out_active = akyvmix02_lens.active;
	if (out_mode) *out_mode = akyvmix02_lens.mode;
	return true;
}

void NGAkyVMix02SetLensDropsState(uint16_t record, uint16_t active, uint16_t mode) {
	if (active > 3 || mode > 4) {
		return;
	}
	// The drops themselves are not saved: the set builds up again.
	akyvmix02_lens = AkyVMix02LensState();
	akyvmix02_lens.record_id = record;
	akyvmix02_lens.active = (uint8_t)active;
	akyvmix02_lens.mode = (uint8_t)mode;
}

void NGAkyVMix02GetLensSaved(AkyVMix02LensSaved* out) {
	const AkyVMix02LensState& s = akyvmix02_lens;
	memset(out, 0, sizeof(*out));
	out->record_id = s.record_id;
	out->active = s.active;
	out->mode = s.mode;
	out->shown = s.shown;
	memcpy(out->xs, s.xs, sizeof(out->xs));
	memcpy(out->ys, s.ys, sizeof(out->ys));
	out->first = s.first;
	out->new_latch = s.new_latch;
	out->lost = s.lost;
	out->out_tick = s.out_tick;
	out->in_tick = s.in_tick;
	out->replace = s.replace;
	out->rules = s.rules;
}

void NGAkyVMix02SetLensSaved(const AkyVMix02LensSaved* in) {
	AkyVMix02LensState& s = akyvmix02_lens;
	s = AkyVMix02LensState();
	s.record_id = in->record_id;
	s.active = in->active;
	s.mode = in->mode;
	s.shown = in->shown;
	memcpy(s.xs, in->xs, sizeof(in->xs));
	memcpy(s.ys, in->ys, sizeof(in->ys));
	s.first = in->first;
	s.new_latch = in->new_latch;
	s.lost = in->lost;
	s.out_tick = in->out_tick;
	s.in_tick = in->in_tick;
	s.replace = in->replace;
	s.rules = in->rules;
	if (s.active && !AkyVMix02FindLensRecord(s.record_id)) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flip 596: the savegame's lens-drop record %u is not in this level - the drops stop",
		      s.record_id);
		s.active = 0;
	}
}

static void AkyVMix02LensDrawDrop(const AkyVMix02LensRecord* rec, uint16_t x, uint16_t y, int32_t grey) {
	if (grey <= 0) {
		return;
	}
	if (grey > 255) {
		grey = 255;
	}
	int32_t object_slot = (rec->sprite_object == 463) ? T4PlusGetDefaultSpritesSlotID() : (int32_t)rec->sprite_object;
	if (object_slot < 0 || object_slot >= NUMBER_OBJECTS || !objects[object_slot].loaded) {
		return;
	}
	int32_t sprite_count = -objects[object_slot].nmeshes;
	if (rec->sprite_index < 0 || (int32_t)rec->sprite_index >= sprite_count) {
		return;
	}
	SPRITESTRUCT* sprite = &spriteinfo[objects[object_slot].mesh_index + rec->sprite_index];

	int32_t x0 = (int32_t)((int64_t)x * phd_winwidth / 1000);
	int32_t y0 = (int32_t)((int64_t)y * phd_winheight / 1000);
	int32_t x1 = x0 + (int32_t)((int64_t)rec->w * phd_winwidth / 1000);
	int32_t y1 = y0 + (int32_t)((int64_t)rec->h * phd_winheight / 1000);

	GFXTLVERTEX* v = MyVertexBuffer;
	setXY4(v, x0, y0, x1, y0, x1, y1, x0, y1, (int32_t)f_mznear, clipflags);

	// Drawn like flipeffect 595's overlays (the same DrawSprite2D service):
	// additive, the grey being the brightness.
	uint32_t color = 0xFF000000 | ((uint32_t)grey << 16) | ((uint32_t)grey << 8) | (uint32_t)grey;
	for (int32_t j = 0; j < 4; j++) {
		v[j].color = color;
		v[j].specular = 0xFF000000;
	}

	TEXTURESTRUCT tex = {};
	tex.drawtype = 2;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1; tex.v1 = sprite->y1;
	tex.u2 = sprite->x2; tex.v2 = sprite->y1;
	tex.u3 = sprite->x2; tex.v3 = sprite->y2;
	tex.u4 = sprite->x1; tex.v4 = sprite->y2;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

// TRNG's savegame memory 0x11, "Lara. Special Status of Lara": the low byte
// of the flags word after lara.wet[]. 1 = flare_control_left and nothing else.
static bool AkyVMix02LaraSpecialStatusIsFlareOnly() {
	return lara.flare_control_left && !lara.Unused1 && !lara.look && !lara.burn &&
	       !lara.keep_ducked && !lara.IsMoving && !lara.CanMonkeySwing && !lara.Unused2;
}

// Flipeffect 598 (handler 0x1000ae0f): timer 0 arms, 1 disarms the plugin's
// CB_CYCLE_END routine 0x10018e80 (registered at 0x10030480, callback 0xb).
// At the end of every game cycle, while armed and Lara's special-status byte
// reads exactly 1 - her left arm under flare control and none of the other
// seven bits, `look` among them - the routine writes the byte back to 0. So in
// the states that switch `look` off (side steps, pick-ups, switches, pushing,
// keys and puzzles ...) Lara's left arm is DRAWN with her body's animation
// instead of the flare-holding pose, and her control sets the pose up again
// from frame 95 on the next cycle. The flag byte 0x1003e9ed has no other
// reader or writer by its own address, but it lies inside the plugin's level
// data (0x74a bytes at 0x1003e637): cleared when a level is loaded, saved and
// brought back with a savegame. Until log 924 this comment said "neither saved
// nor cleared" and the port kept the flag for the whole process; it is now
// cleared with the level's variables and saved in chunk 0x8435 (pair 0x200, 1).
// T4P_DEBUG_AKYVMIX_598=1 arms it without the script.
// The routine's latch 0x1003e9f7: "released this cycle". The lens drops' hands
// test (0x10016686) takes the status byte reading 1 OR this latch.
static bool akyvmix02_flare_arm_latch = false;

void NGAkyVMix02CycleEnd() {
	static int32_t dbg_force = -1;
	if (dbg_force < 0) {
		dbg_force = T4P_GETENV("T4P_DEBUG_AKYVMIX_598") ? 1 : 0;
	}

	akyvmix02_flare_arm_latch = false;

	if (!akyvmix02_flare_arm_release && !dbg_force) {
		return;
	}

	if (AkyVMix02LaraSpecialStatusIsFlareOnly()) {
		lara.flare_control_left = 0;
		akyvmix02_flare_arm_latch = true;

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_FLIP598: gc=%u flare arm released (state %d anim %d arm frame %d)\n",
			        (uint32_t)GlobalCounter, (int32_t)lara_item->current_anim_state, (int32_t)lara_item->anim_number,
			        (int32_t)lara.left_arm.frame_number);
			fflush(stderr);
		}
	}
}

static inline int32_t AkyVMix02LensRandomPercent() {
	return (GetRandomControl() % 100) + 1;
}

// The statics of a room within a distance: 0 none, 1 others only, 2 one of the slot (0x100167e0, and the SDK's FIND_STATICS_NEARBY).
static int32_t AkyVMix02StaticsInReach(int32_t room_number, int32_t x, int32_t y, int32_t z, int32_t distance, int32_t slot) {
	if (room_number < 0 || room_number >= number_rooms)
		return 0;
	const ROOM_INFO *r = &room[room_number];
	int32_t found = 0;
	for (int32_t i = 0; i < r->num_meshes; i++) {
		const MESH_INFO *m = &r->mesh[i];
		const double dx = (double)x - m->x, dy = (double)y - m->y, dz = (double)z - m->z;
		if ((int32_t)sqrt(dx * dx + dy * dy + dz * dz) <= distance)
			found = std::max(found, (int32_t)(uint16_t)m->static_number == slot ? 2 : 1);
	}
	return found;
}

// The half of flipeffect 596 that draws nothing, once a frame of the game (log 1310).
void NGAkyVMix02LensCycle() {
	AkyVMix02LensState &s = akyvmix02_lens;
	const AkyVMix02LensRecord *rec = s.record_id ? AkyVMix02FindLensRecord(s.record_id) : NULL;
	if (!rec || !lara_item)
		return;
	aky02::LensView v = {};
	v.special = (uint8_t)(lara.flare_control_left | lara.Unused1 << 1 | lara.look << 2 | lara.burn << 3 | lara.keep_ducked << 4 |
	                      lara.IsMoving << 5 | lara.CanMonkeySwing << 6 | lara.Unused2 << 7);
	v.special2 = (uint8_t)(lara.OnBeetleFloor | lara.BurnGreen << 1 | lara.IsDucked << 2 | lara.has_fired << 3 | lara.Busy << 4 |
	                       lara.LitTorch << 5 | lara.IsClimbing << 6 | lara.Fired << 7);
	v.arm_released = akyvmix02_flare_arm_latch;
	v.weapon_item = lara.weapon_item;
	v.holds_revolver = NGIsLaraHolding(2);
	v.holds_crossbow = NGIsLaraHolding(6);
	v.binoculars = BinocularRange != 0 && !LaserSight;
	int16_t lara_room = lara_item->room_number;
	const int32_t lara_flags = room[lara_room].flags;
	v.lara_rain = (lara_flags & ROOM_NOT_INSIDE) && (lara_flags & (ROOM_SNOW | ROOM_RAIN));
	if (rec->flags & aky02::NEAR_STATIC) {
		v.camera_statics = AkyVMix02StaticsInReach(camera.pos.room_number, camera.pos.x, camera.pos.y, camera.pos.z, rec->static_distance,
		                                           (uint16_t)rec->static_slot);
		GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, &lara_room);
		v.lara_statics = AkyVMix02StaticsInReach(lara_room, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		                                         rec->lara_distance, (uint16_t)rec->static_slot);
	}
	const aky02::LensState before = s.rules;
	aky02::LensCycle(s.rules, (uint8_t)rec->flags, s.active, s.mode, v, [](bool wet) { memset(lara.wet, wet ? 252 : 0, sizeof(lara.wet)); });
	if (s.rules.own_eyes == 1 || s.rules.not_own_eyes == 1)
		s.restart = true;
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX") && (before.meanwhile != s.rules.meanwhile || before.afterwards != s.rules.afterwards ||
	                                         before.near_camera != s.rules.near_camera || before.near_lara != s.rules.near_lara ||
	                                         s.rules.own_eyes == 1 || s.rules.not_own_eyes == 1)) {
		fprintf(stderr, "AKYVMIX02_LENS_RULES: gc=%u record %u flags %#x mode %u: eyes %u / %u, near camera %u Lara %u, drips meanwhile %u "
		        "afterwards %u, rain %d, wet %u\n", (uint32_t)GlobalCounter, s.record_id, rec->flags, s.mode, s.rules.own_eyes,
		        s.rules.not_own_eyes, s.rules.near_camera, s.rules.near_lara, s.rules.meanwhile, s.rules.afterwards, (int32_t)v.lara_rain,
		        lara.wet[0]);
	}
}

// The draw half (0x1002f351..0x1002fc2d), in the plugin's order.
void NGAkyVMix02DrawLensDrops() {
	AkyVMix02LensState& s = akyvmix02_lens;

	// T4P_DEBUG_FORCE_AKYVMIX_LENS=<record id>: start this record and ignore
	// the script's own 596 calls, so the drops can be looked at anywhere.
	if (const char* dbg_force = T4P_GETENV("T4P_DEBUG_FORCE_AKYVMIX_LENS")) {
		static bool forced = false;
		if (!forced) {
			forced = true;
			akyvmix02_lens_debug_hold = false;
			NGAkyVMix02LensDropsFlip((uint16_t)atoi(dbg_force), 0);
			akyvmix02_lens_debug_hold = true;
		}
	}

	if (!s.record_id) {
		return;
	}
	const AkyVMix02LensRecord* rec = AkyVMix02FindLensRecord(s.record_id);
	if (!rec) {
		return;
	}
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	const uint16_t flags = rec->flags;
	int32_t count = rec->count;
	if (count > AKYVMIX02_LENS_MAX_DROPS) {
		count = AKYVMIX02_LENS_MAX_DROPS; // the plugin's arrays hold 100
	}

	int32_t camera_room = camera.pos.room_number;
	if (camera_room < 0 || camera_room >= number_rooms) {
		return;
	}
	ROOM_INFO* r = &room[camera_room];
	const int32_t rf = r->flags;
	const bool weather = (rf & ROOM_NOT_INSIDE) && (rf & (ROOM_SNOW | ROOM_RAIN));

	if (s.mode == 1 && (flags & 8)) {
		if (!weather && !((flags & 2) && s.rules.near_camera)) {
			s.active = 0;
		}
		if (weather && !(flags & 1) && (flags & 2) && !s.rules.near_camera) {
			s.active = 0;
		}
	}
	if (s.mode >= 2 && s.mode <= 4 && (flags & 8) && (int32_t)s.first > (int32_t)s.shown) {
		s.active = 0;
		return;
	}

	const bool condition = ((flags & 1) && weather) || ((flags & 2) && s.rules.near_camera) || (flags & 4);

	if ((s.active == 1 || s.active == 2) && (flags & 8)) {
		if (s.restart) {
			AkyVMix02LensDropsAnew();
		}

		bool fading = false;
		bool draw = true;
		if (condition) {
			s.active = 2;
			fading = (s.mode == 2) || (s.mode == 4);
			if (s.lost == 1) {
				if ((int32_t)s.first > (int32_t)s.shown) {
					s.shown = 0;
					s.first = 0;
					s.lost = 0;
				} else {
					s.lost = 0;
					int32_t left = s.shown;
					if (left == rec->count) {
						left--;
					}
					left -= s.first;
					if (left < 0) {
						left = 0;
					}
					s.shown = (int16_t)left;
					for (int32_t i = 0; i < left + 1 && s.first + i < AKYVMIX02_LENS_MAX_DROPS + 2; i++) {
						s.xs[i] = s.xs[s.first + i];
						s.ys[i] = s.ys[s.first + i];
					}
					s.first = 0;
				}
			}
		} else if (!(rf & (ROOM_UNDERWATER | ROOM_SWAMP))) {
			fading = true;
			if (s.mode == 3) {
				s.mode = 4;
			}
			s.lost = 1;
			if (s.active != 2) {
				draw = false;
			}
		} else {
			if (s.mode >= 2 && s.mode <= 4) {
				s.active = 0;
				return;
			}
			s.active = 3;
			draw = false;
		}

		if (draw) {
			const int32_t grey_full = (rec->opacity == 1) ? 255 : (rec->opacity == 0 ? 254 : (int32_t)(rec->opacity & 0xff));
			const int32_t chance_new = rec->chance_new ? rec->chance_new : AkyVMix02LensRandomPercent();
			const int32_t chance_old = rec->chance_old ? rec->chance_old : AkyVMix02LensRandomPercent();
			bool add_ok = false;

			if (!fading) {
				add_ok = AkyVMix02LensRandomPercent() <= chance_new;
				s.out_tick = 0;
			} else {
				const bool step_ok = AkyVMix02LensRandomPercent() <= chance_old;
				if (!((int32_t)s.first > (int32_t)s.shown) && s.shown != 0) {
					if (rec->fade_out > 0) {
						if (step_ok) {
							s.out_tick++;
						}
						int32_t step = (uint16_t)(25500 / rec->fade_out);
						s.col_out = (int16_t)((25500 - s.out_tick * step) / 100);
						if (s.col_out == 0) {
							s.first++;
							s.out_tick = 0;
						}
					} else if (rec->fade_out == 0 && step_ok) {
						s.first++;
					}
				}
				s.in_tick = 0;
			}

			if (s.shown == rec->count && !fading && !(flags & 0x40)) {
				bool shift = false;
				if (rec->fade_in > 0) {
					if (add_ok) {
						s.in_tick++;
					}
					int32_t step = (uint16_t)(25500 / rec->fade_in);
					s.col_in = (int16_t)((25500 - s.in_tick * step) / 100);
					if (s.col_in == 0) {
						s.in_tick = 0;
						s.replace = 1;
					}
				}
				if (rec->fade_in == 0 && add_ok) {
					shift = true;
				} else if (s.replace == 1 && add_ok) {
					shift = true;
				}
				if (shift && count > 0) {
					for (int32_t i = 0; i < count; i++) {
						s.xs[i] = s.xs[i + 1];
						s.ys[i] = s.ys[i + 1];
					}
					s.xs[count - 1] = (uint16_t)((GetRandomControl() % (rec->x_range + 1)) + rec->x0);
					s.ys[count - 1] = (uint16_t)((GetRandomControl() % (rec->y_range + 1)) + rec->y0);
					s.replace = 0;
				}
			}

			for (int32_t i = s.first; i < count; i++) {
				if ((int32_t)s.shown < i) {
					continue;
				}
				if ((int32_t)s.shown == i && !fading) {
					s.new_latch++;
					if (s.new_latch == 1) {
						s.xs[i] = (uint16_t)((GetRandomControl() % (rec->x_range + 1)) + rec->x0);
						s.ys[i] = (uint16_t)((GetRandomControl() % (rec->y_range + 1)) + rec->y0);
					}
				}

				const int32_t fade = fading ? rec->fade_out : rec->fade_in;
				const int32_t tick = fading ? s.out_tick : s.in_tick;
				const bool is_fader = fading ? (i == (int32_t)s.first) : (i == 0);
				if (fade < 0) {
					continue;
				}
				bool full = true;
				if (fade > 0 && tick != 0) {
					full = (tick > 0) && !is_fader;
				}
				if (full) {
					AkyVMix02LensDrawDrop(rec, s.xs[i], s.ys[i], grey_full);
				}
				if (fade > 0 && tick > 0 && is_fader) {
					AkyVMix02LensDrawDrop(rec, s.xs[i], s.ys[i], (fading ? s.col_out : s.col_in) * grey_full / 255);
				}
			}

			if ((int32_t)s.shown < (int32_t)rec->count && add_ok) {
				s.shown++;
				s.new_latch = 0;
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX_LENS") && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "AKYVMIX02_LENS: gc=%u record=%u flags=0x%x active=%u mode=%u shown=%d first=%u cond=%d near=%u room=%d rf=0x%x\n",
		        (uint32_t)GlobalCounter, s.record_id, flags, s.active, s.mode, s.shown, s.first, (int32_t)condition, s.rules.near_camera, camera_room, rf);
		fflush(stderr);
	}

	// Left the water.
	if (s.active == 3 && (flags & 8) && condition) {
		AkyVMix02LensDropsAnew();
	}
}

void NGAkyVMix02ResetSpriteOverlays() {
	memset(akyvmix02_overlay_channels, 0, sizeof(akyvmix02_overlay_channels));
	memset(akyvmix02_overlay_channel_record, 0, sizeof(akyvmix02_overlay_channel_record));
	akyvmix02_overlay_last_channel = 0;
}

// Flipeffect 595's copy (0x1000a835): words 2-7 whole, the opacity as a byte, 9, 10, 11.
static void AkyVMix02CopyOverlayRecord(int32_t c, const AkyVMix02OverlayRecord* rec) {
	AkyVMix02OverlayChannel& ch = akyvmix02_overlay_channels[c];
	ch.sprite_object = rec->sprite_object;
	ch.sprite_index = rec->sprite_index;
	ch.x = (int16_t)rec->x;
	ch.y = (int16_t)rec->y;
	ch.w = (int16_t)rec->w;
	ch.h = (int16_t)rec->h;
	ch.opacity = (uint8_t)(rec->opacity & 0xff);
	ch.fade_in = (int16_t)rec->fade_in;
	ch.fade_out = (int16_t)rec->fade_out;
	ch.hold = rec->hold;
	akyvmix02_overlay_channel_record[c] = rec->id;
	akyvmix02_overlay_last_channel = (uint8_t)c;
}

// (E) 0 starts the record in its channel, 1 stops the channel; any other value
// only copies the record (as the plugin does).
bool NGAkyVMix02OverlayFlip(uint16_t record_id, uint16_t mode) {
	const AkyVMix02OverlayRecord* rec = AkyVMix02FindOverlayRecord(record_id);
	if (!rec) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix02 flip 595: no category-5 Parameters record %u", record_id);
		return true;
	}

	const int32_t c = (int32_t)(rec->slot & 0xff) - 1; // authored 1-based; the plugin takes the byte
	if (c < 0 || c >= AKYVMIX02_OVERLAY_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flip 595: record %u names channel %u, outside 1-%d",
		      record_id, rec->slot, AKYVMIX02_OVERLAY_SLOTS);
		return true;
	}

	AkyVMix02CopyOverlayRecord(c, rec);
	AkyVMix02OverlayChannel& ch = akyvmix02_overlay_channels[c];
	if (mode == 0) {
		// Everything of the last run but the "has been at full" byte.
		ch.state = 1;
		ch.tick = 0;
		ch.hold_count = 0;
		ch.fade_in_saved = 0;
		ch.r = ch.g = ch.b = 0;
		ch.step = 0;
		ch.colour = 0;
		ch.stop = 0;
	} else if (mode == 1) {
		ch.state = 2;
		// A channel that is fading in or counting its hold is cut at its next
		// fade-out instead of fading. The plugin tests and flags all five channels
		// here (0x1000a9e1..0x1000aa7d), so a stop of one overlay also cut every
		// other one still pulsing; the port flags the channel it stops (log 1104,
		// decided, the plugin's way taken as a slip: the
		// Monastery's group 148 stops overlays 1 and 4 and leaves 5).
		if (ch.tick > 0 || ch.hold_count != 0) {
			ch.stop = 1;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_FLIP595: GlobalCounter=%u %s record %u in channel %d\n", (uint32_t)GlobalCounter,
		        mode == 0 ? "start" : mode == 1 ? "stop" : "copy only", record_id, c + 1);
		fflush(stderr);
	}
	return true;
}

bool NGAkyVMix02GetOverlayRect(uint16_t record_id, float* out_center_x, float* out_center_y, float* out_width, float* out_height) {
	const AkyVMix02OverlayRecord* rec = AkyVMix02FindOverlayRecord(record_id);
	if (!rec) {
		return false;
	}
	if (out_width) *out_width = (float)rec->w / 1000.0F;
	if (out_height) *out_height = (float)rec->h / 1000.0F;
	if (out_center_x) *out_center_x = ((float)rec->x + (float)rec->w / 2.0F) / 1000.0F;
	if (out_center_y) *out_center_y = ((float)rec->y + (float)rec->h / 2.0F) / 1000.0F;
	return true;
}

void NGAkyVMix02GetOverlayState(AkyVMix02OverlayChannel* channels, uint8_t* last_channel) {
	memcpy(channels, akyvmix02_overlay_channels, sizeof(akyvmix02_overlay_channels));
	*last_channel = akyvmix02_overlay_last_channel;
}

// From TRNG's savegame. The record each channel came from is looked up for the
// debug lines only (by channel, sprite and place).
void NGAkyVMix02SetOverlayState(const AkyVMix02OverlayChannel* channels, uint8_t last_channel) {
	memcpy(akyvmix02_overlay_channels, channels, sizeof(akyvmix02_overlay_channels));
	akyvmix02_overlay_last_channel = last_channel;
	for (int32_t c = 0; c < AKYVMIX02_OVERLAY_SLOTS; c++) {
		akyvmix02_overlay_channel_record[c] = 0;
		for (int32_t i = 0; i < akyvmix02_overlay_records.Count(); i++) {
			const AkyVMix02OverlayRecord& r = akyvmix02_overlay_records[i];
			if (r.level == (uint32_t)gfCurrentLevel && (int32_t)(r.slot & 0xff) - 1 == c &&
			    r.sprite_object == channels[c].sprite_object && r.sprite_index == channels[c].sprite_index &&
			    (int16_t)r.x == channels[c].x && (int16_t)r.y == channels[c].y) {
				akyvmix02_overlay_channel_record[c] = r.id;
				break;
			}
		}
	}
}

// The port's chunk 0x843B: phase 1 fading in, 2 at full, 3 fading out.
bool NGAkyVMix02GetOverlaySlotState(int32_t slot, uint16_t* out_record, uint16_t* out_phase, uint16_t* out_tick) {
	if (slot < 0 || slot >= AKYVMIX02_OVERLAY_SLOTS || !akyvmix02_overlay_channel_record[slot]) {
		return false;
	}
	const AkyVMix02OverlayChannel& ch = akyvmix02_overlay_channels[slot];
	uint16_t phase, tick;
	if (ch.state == 1 && ch.fade_in != -1) {
		phase = 1;
		tick = ch.tick;
	} else if (ch.state == 1) {
		phase = 2;
		tick = ch.hold_count;
	} else if ((ch.state == 2 || ch.state == 3) && ch.fade_out != -1 && ch.full == 1) {
		phase = 3;
		tick = ch.tick;
	} else {
		return false;
	}
	if (out_record) *out_record = akyvmix02_overlay_channel_record[slot];
	if (out_phase) *out_phase = phase;
	if (out_tick) *out_tick = tick;
	return true;
}

void NGAkyVMix02SetOverlaySlotState(int32_t slot, uint16_t record, uint16_t phase, uint16_t tick) {
	if (slot < 0 || slot >= AKYVMIX02_OVERLAY_SLOTS || phase < 1 || phase > 3) {
		return;
	}
	const AkyVMix02OverlayRecord* rec = AkyVMix02FindOverlayRecord(record);
	if (!rec) {
		return;
	}
	AkyVMix02CopyOverlayRecord(slot, rec);
	AkyVMix02OverlayChannel& ch = akyvmix02_overlay_channels[slot];
	ch.tick = 0;
	ch.hold_count = 0;
	ch.stop = 0;
	ch.fade_in_saved = ch.fade_in;
	if (phase == 1) {
		ch.state = 1;
		ch.tick = tick;
	} else if (phase == 2) {
		ch.state = 1;
		ch.fade_in = -1;
		ch.r = ch.g = ch.b = 255;
		ch.colour = 0xffffff;
		ch.full = 1;
		ch.hold_count = tick;
	} else {
		ch.state = 2;
		ch.full = 1;
		ch.tick = tick;
	}
}

// x, y, w or h of a channel (and x, y of a text panel): below 0 one of the plugin's whole numbers
// (0x1002d169..0x1002eee0) - -90 the game's 1, -1..-44 the game's 2..45,
// -45..-89 the level's 1..45; the panel selectors' numbering, mod 90.
static int32_t AkyVMix02OverlayCoordinate(int16_t v) {
	if (v >= 0) {
		return v;
	}
	if (v < -90) {
		return 0; // the plugin's chain names nothing: its stack slot keeps an old value
	}
	const int32_t selector = (-(int32_t)v) % 90;
	if (selector < AKYVMIX02_PANEL_FIRST_BANK_LIMIT) {
		return NGAkyVMix02GetVariable(AKYVMIX02_SLOT_GLOBAL_INT + 1 + selector);
	}
	return NGAkyVMix02GetVariable(AKYVMIX02_SLOT_LOCAL_INT + 1 + (selector - AKYVMIX02_PANEL_FIRST_BANK_LIMIT));
}

static void AkyVMix02DrawOverlayChannel(int32_t c, const AkyVMix02OverlayChannel& ch) {
	const uint32_t colour = ch.colour;
	if ((colour & 0xffffff) == 0) {
		return; // fully black adds nothing; skip the draw entirely
	}

	// The record names an object slot (463 = DEFAULT_SPRITES) and an index
	// within it. Resolve through objects[] rather than assuming the sprite
	// object, and bounds-check: a record naming a sprite this level does
	// not load would otherwise read past the sprite table.
	const int32_t object_slot = (ch.sprite_object == 463) ? T4PlusGetDefaultSpritesSlotID() : (int32_t)ch.sprite_object;
	if (object_slot < 0 || object_slot >= NUMBER_OBJECTS || !objects[object_slot].loaded) {
		return;
	}
	const int32_t sprite_count = -objects[object_slot].nmeshes; // sprite objects store a negative count
	if (sprite_count <= 0 || (int32_t)ch.sprite_index >= sprite_count) {
		static bool reported = false;
		if (!reported) {
			reported = true;
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flip 595: channel %d wants sprite %u of object %d, which has %d (reported once)",
			      c + 1, ch.sprite_index, object_slot, sprite_count);
		}
		return;
	}

	SPRITESTRUCT* sprite = &spriteinfo[objects[object_slot].mesh_index + ch.sprite_index];

	// Thousandths of the screen, x/y being the top-left corner - the same
	// unit the panel records use, and TRNG's own "microunits" that the
	// plugin passes through service 42 ConvertMicroUnits before drawing.
	const int32_t x0 = (int32_t)((int64_t)AkyVMix02OverlayCoordinate(ch.x) * phd_winwidth / 1000);
	const int32_t y0 = (int32_t)((int64_t)AkyVMix02OverlayCoordinate(ch.y) * phd_winheight / 1000);
	const int32_t x1 = x0 + (int32_t)((int64_t)AkyVMix02OverlayCoordinate(ch.w) * phd_winwidth / 1000);
	const int32_t y1 = y0 + (int32_t)((int64_t)AkyVMix02OverlayCoordinate(ch.h) * phd_winheight / 1000);

	GFXTLVERTEX* v = MyVertexBuffer;
	setXY4(v, x0, y0, x1, y0, x1, y1, x0, y1, (int32_t)f_mznear, clipflags);

	// The plugin ramps a GREY value from 0 to 255 and hands it over as the
	// sprite's colour (0x00RRGGBB). A ramp that starts at black only reads as a
	// fade-in under ADDITIVE blending - with alpha blending it would appear as a
	// black rectangle dissolving into the image, which is plainly not what
	// the reference shows. drawtype 2 is BGFX_STATE_BLEND_ADD.
	const uint32_t vc = 0xFF000000 | (colour & 0xffffff);
	for (int32_t j = 0; j < 4; j++) {
		v[j].color = vc;
		v[j].specular = 0xFF000000;
	}

	TEXTURESTRUCT tex = {};
	tex.drawtype = 2;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1; tex.v1 = sprite->y1;
	tex.u2 = sprite->x2; tex.v2 = sprite->y1;
	tex.u3 = sprite->x2; tex.v3 = sprite->y2;
	tex.u4 = sprite->x1; tex.v4 = sprite->y2;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

static uint32_t AkyVMix02OverlayColour(const AkyVMix02OverlayChannel& ch) {
	return (((((uint32_t)ch.r << 8) + ch.g) << 8) + ch.b);
}

// The plugin's per-frame manager, channel by channel (0x1002d143..0x1002f33f,
// read in log 1104): the fade in over `fade_in` frames, the hold (-1 for ever,
// -2 turning straight back), the fade out over `fade_out` frames, the pulse's
// return to the fade in. A frame that completes the fade in draws twice, the
// last step and then full, as the plugin's does.
void NGAkyVMix02DrawSpriteOverlays() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	// T4P_DEBUG_FORCE_AKYVMIX_OVERLAY="<record id>[,<id>...]" - start these
	// overlays without reaching the trigger that starts them, so placement and
	// appearance can be checked headlessly against a reference frame.
	if (const char* dbg_force = T4P_GETENV("T4P_DEBUG_FORCE_AKYVMIX_OVERLAY")) {
		static bool forced = false;
		if (!forced) {
			forced = true;
			char spec[128];
			strncpy(spec, dbg_force, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
				NGAkyVMix02OverlayFlip((uint16_t)atoi(tok), 0);
			}
		}
	}

	for (int32_t c = 0; c < AKYVMIX02_OVERLAY_SLOTS; c++) {
		AkyVMix02OverlayChannel& ch = akyvmix02_overlay_channels[c];

		// The place and the opacity byte are worked out only on the drawing path.
		if (ch.state == 1 || (ch.state == 2 && ch.fade_out != -1)) {
			if (ch.opacity == 1) {
				ch.opacity = 0xff;
			}
			if (ch.opacity == 0) {
				ch.opacity = 0xfe;
			}
		}

		if (ch.state == 1) {
			// A fade of 0 frames would divide by zero in the plugin (a crash on
			// Windows); here it is no fade at all ([port], log 1104).
			if (ch.fade_in == 0) {
				ch.fade_in = -1;
			}
			if (ch.fade_in != -1) {
				ch.fade_in_saved = ch.fade_in;
				ch.tick++;
				ch.step = (uint16_t)(25500 / (int32_t)ch.fade_in);
				const uint16_t v = (uint16_t)((int32_t)((uint32_t)ch.step * ch.tick) / 100);
				ch.r = ch.g = ch.b = v;
				ch.colour = AkyVMix02OverlayColour(ch);
				AkyVMix02DrawOverlayChannel(c, ch);
				if (ch.r >= 255 || ch.g >= 255 || ch.b >= 255) {
					ch.tick = 0;
					ch.fade_in = -1;
				}
			}
			if (ch.fade_in == -1) {
				ch.r = ch.g = ch.b = 255;
				ch.colour = AkyVMix02OverlayColour(ch);
				AkyVMix02DrawOverlayChannel(c, ch);
				ch.full = 1;
				if (ch.hold != -1) {
					if (ch.hold_count == (uint16_t)ch.hold || ch.hold == -2) {
						ch.state = 3;
					} else {
						ch.hold_count++;
					}
				}
			}
		}

		if (ch.state == 2 && ch.fade_out != -1 && ch.full == 1) {
			if (ch.fade_out == 0) {
				ch.fade_out = 1; // [port]: see the fade in
			}
			ch.tick++;
			ch.step = (uint16_t)(25500 / (int32_t)ch.fade_out);
			const int32_t v = (25500 - (int32_t)((uint32_t)ch.step * ch.tick)) / 100;
			ch.r = ch.g = ch.b = (uint16_t)v;
			ch.colour = AkyVMix02OverlayColour(ch);
			AkyVMix02DrawOverlayChannel(c, ch);
			// The plugin tests the words unsigned (`jbe 0`), so a fade out of 101-127
			// frames that steps past zero never ended there; the port ends it at or
			// below zero ([port], log 1104).
			if (v <= 0) {
				ch.r = ch.g = ch.b = 0;
				ch.full = 0;
				if (ch.hold != -2) {
					ch.fade_out = -1;
				} else {
					ch.state = 1;
					ch.fade_in = ch.fade_in_saved;
					ch.tick = 0;
					ch.hold_count = 0;
				}
			}
		}

		if (ch.state == 3) {
			ch.state = 2;
		}

		if (ch.stop == 1 && ch.state == 2) {
			ch.hold_count = 0;
			ch.tick = 0;
			ch.fade_out = -1;
			ch.r = ch.g = ch.b = 0;
			ch.full = 0;
		}
	}
}

// The plugin's style byte is TRNG's text-size byte in disguise (0x10023ac4..): 1
// little, 2 half size, 3 normal, 4 double. Its colour byte is the CL_ number 1..8
// (0x10023b2a..). For any other value the plugin prints with what lay on its
// stack; here normal size, and shade 0, which is drawn like white.
static uint8_t AkyVMix02PanelSizeByte(uint8_t style) {
	switch (style) {
		case 1: return 0x10;
		case 2: return 0x03;
		case 4: return 0x0c;
		default: return 0x00;
	}
}

static uint8_t AkyVMix02PanelColour(uint8_t color) {
	return color <= 8 ? color : 0;
}

// One panel's text. The plugin prints it through TRNG's service 50 (0x1002bdb7 ->
// PrintString with that size byte, left aligned): the level's OWN letters, y the
// first line's BASELINE. Here it takes the letters the game's narration has
// (NGNarrationUsesClassicFont: own letters where the game uses them, the smooth
// face where the player or a ruling wants it - the Monastery's banners, log 822).
static void AkyVMix02PrintPanel(int32_t x, int32_t y, uint8_t style, uint8_t color, const char* text) {
	const uint8_t size_byte = AkyVMix02PanelSizeByte(style);
	const uint8_t cl = AkyVMix02PanelColour(color);
	float scale_w, scale_h;
	NGPrintStringClassicScale(size_byte, &scale_w, &scale_h);

	if (!NGNarrationUsesClassicFont()) {
		// Half size is the measured one; normal is twice, double four times that.
		// Little letters are half as high as normal ones and Lw times as wide.
		int32_t permille = AKYVMIX02_PANEL_HALF_SIZE_PERMILLE;
		if (size_byte == 0x00) {
			permille *= 2;
		} else if (size_byte == 0x0c) {
			permille *= 4;
		}
		const int32_t size = phd_winheight * permille / 1000;
		NGSetTrueTypeStyle(false, false, true, true, 0.0F);
		if (size_byte == 0x10) {
			NGSetTrueTypeWidthFactor(NGFontLittleWidth() / 0.5F);
		}
		if (NGPrintTrueTypeString(x, y, NGTextColourRGB(cl), size < 8 ? 8 : size, text, NG_TTF_FLAG_BASELINE_Y)) {
			return;
		}
		// A character the smooth face lacks: the level's own letters.
	}
	PrintStringScaled(x, y, cl, text, 0, scale_w, scale_h);
}

void NGAkyVMix02DrawPanels() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	// Not over a flyby. The level shows its objective banner from a level-start
	// trigger group, which lands while the intro flyby is meant to be running,
	// and HUD text sitting on top of a cinematic camera tour looks wrong.
	// JUDGEMENT CALL, not decoded behaviour: the plugin's own draw loop has no
	// such check, but it also runs in an engine where the flyby covers this
	// moment. Revisit if a level is found that deliberately captions a flyby.
	if (bUseSpotCam) {
		return;
	}

	// T4P_DEBUG_FORCE_AKYVMIX_PANEL="<record id>[,<record id>...]" - show these
	// panels without having to reach the trigger that shows them, so a panel's
	// position/colour/value can be checked against a reference frame headlessly.
	if (const char* dbg_force = T4P_GETENV("T4P_DEBUG_FORCE_AKYVMIX_PANEL")) {
		static bool forced = false;
		if (!forced) {
			forced = true;
			char spec[128];
			strncpy(spec, dbg_force, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
				NGAkyVMix02PanelFlip((uint16_t)atoi(tok), 0);
			}
		}
	}

	// The plugin's loop: `if (enabled[slot] != 1) skip`, then the slot's copy.
	for (int32_t slot = 0; slot < AKYVMIX02_PANEL_SLOTS; slot++) {
		const AkyVMix02PanelCopy& copy = akyvmix02_panel_slots[slot];
		if (copy.visible != 1) {
			continue;
		}
		const uint16_t record_id = akyvmix02_panel_slot_record[slot];
		// The copy in the record's word order, for the code below.
		struct {
			uint16_t words[AKYVMIX02_PANEL_RECORD_WORDS];
		} copied = {{0, (uint16_t)(slot + 1), copy.x, copy.y, copy.style, copy.color, copy.string_id, copy.sel[0], copy.sel[1],
		             copy.sel[2]}};
		const auto* panel = &copied;

		// The record's string id addresses the NG EXTRA string table (the
		// plugin fetches it through the engine's "get NG string" service), not
		// the standard string table - NGGetString selects that table when the
		// id has 0x8000 set. Getting this wrong is not a subtle failure: id 302
		// is "Bells %d/9" in the extra table and "Old Parchment" in the
		// standard one, which is exactly what the first screenshot showed.
		const char* format = NGGetString((int16_t)(panel->words[6] | 0x8000));
		if (!format || !format[0]) {
			continue;
		}

		AkyVMix02PanelValue values[AKYVMIX02_PANEL_VALUE_COUNT];
		int32_t value_count = 0;
		for (int32_t i = 0; i < AKYVMIX02_PANEL_VALUE_COUNT; i++) {
			if (AkyVMix02ResolvePanelValue(panel->words[7 + i], &values[value_count])) {
				value_count++;
			}
		}

		char text[256];
		AkyVMix02FormatPanelText(format, values, value_count, text, sizeof(text));

		// x/y are thousandths of the screen, exactly as the plugin's draw loop
		// computes them (`x_field * screen_width / 1000`); below 0 they name the
		// whole number that holds them (0x10021e92.., 0x10022b50..; log 1254).
		int32_t x = (int32_t)((int64_t)AkyVMix02OverlayCoordinate((int16_t)panel->words[2]) * phd_winwidth / 1000);
		int32_t y = (int32_t)((int64_t)AkyVMix02OverlayCoordinate((int16_t)panel->words[3]) * phd_winheight / 1000);

		// Which record actually produced a given line on screen. The parse-time
		// dump above cannot resolve the string (the level's string table is not
		// published yet), and matching a line to a record by eye across ~22
		// records with near-identical x/y is how the wrong one gets "fixed".
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			static uint32_t last_reported = 0xffffffff;
			if (last_reported != (uint32_t)GlobalCounter) {
				last_reported = (uint32_t)GlobalCounter;
				fprintf(stderr, "AKYVMIX02_PANEL_DRAW: --- frame %u ---\n", (uint32_t)GlobalCounter);
			}
			float sw, sh;
			NGPrintStringClassicScale(AkyVMix02PanelSizeByte((uint8_t)panel->words[4]), &sw, &sh);
			int32_t top = 0, bottom = 0;
			const int32_t width = GetStringLengthScaled(text, &top, &bottom, sw, sh);
			// x + half the width is the line's middle in the original's letters: an
			// author centres a panel by choosing x.
			fprintf(stderr, "AKYVMIX02_PANEL_DRAW: id=%u x=%d y=%d (%d/1000, %d/1000) style=%u cl=%u %s own letters: width=%d top=%d bottom=%d middle=%.1f/1000 text=\"%.48s\"\n",
			        record_id, x, y, (int16_t)panel->words[2], (int16_t)panel->words[3], panel->words[4], panel->words[5],
			        NGNarrationUsesClassicFont() ? "classic" : "smooth", width, top, bottom,
			        ((double)x + width / 2.0) * 1000.0 / phd_winwidth, text);
			fflush(stderr);
		}

		AkyVMix02PrintPanel(x, y, (uint8_t)panel->words[4], (uint8_t)panel->words[5], text);
	}
}

// The numbers of chunk 0x8435: 0..127 the variables, 0x100 + n switch n,
// 0x200 flipeffect 598's flag (log 924). A build older than that takes the
// variables and passes over the rest.
int32_t NGAkyVMix02GetVariableBankSize() {
	return AKYVMIX02_SAVED_NUMBERS;
}

int32_t NGAkyVMix02GetVariable(int32_t index) {
	if (index >= AKYVMIX02_SAVED_SWITCH_BASE && index < AKYVMIX02_SAVED_SWITCH_BASE + AKYVMIX02_SWITCH_COUNT) {
		return akyvmix02_switches[index - AKYVMIX02_SAVED_SWITCH_BASE] == 1;
	}
	if (index == AKYVMIX02_SAVED_FLARE_ARM) {
		return akyvmix02_flare_arm_release;
	}
	if (index < 0 || index >= AKYVMIX02_VAR_BANK_SIZE) {
		return 0;
	}
	return akyvmix02_variables[index];
}

// T4P_DEBUG_DUMP_AKYVMIX_VARS - one line listing every non-zero variable in
// the bank, printed once per second. This bank is not just puzzle bookkeeping:
// AkyVMix02's on-screen panel feature (flipeffect 591, PARAM type 3) takes the
// number it substitutes into a level string straight out of it, so these values
// ARE the "Bells n/9"-style counters. See trng_akyvmix.h.
void NGAkyVMix02DebugDumpVariables() {
	static const char* enabled = nullptr;
	static bool checked = false;
	if (!checked) {
		checked = true;
		enabled = T4P_GETENV("T4P_DEBUG_DUMP_AKYVMIX_VARS");
	}
	if (!enabled || (GlobalCounter % 30) != 0) {
		return;
	}

	char line[1024];
	int32_t used = 0;
	line[0] = 0;
	for (int32_t i = 0; i < AKYVMIX02_VAR_BANK_SIZE; i++) {
		if (akyvmix02_variables[i] == 0) {
			continue;
		}
		int32_t written = AkyVMix02SlotIsFloat(i)
		                  ? snprintf(line + used, sizeof(line) - used, " [%d]=%g", i, (double)AkyVMix02SlotFloat(i))
		                  : snprintf(line + used, sizeof(line) - used, " [%d]=%d", i, akyvmix02_variables[i]);
		if (written <= 0 || used + written >= (int32_t)sizeof(line)) {
			break;
		}
		used += written;
	}

	fprintf(stderr, "AKYVMIX02_VARS: gc=%u%s\n", (uint32_t)GlobalCounter, used ? line : " (all zero)");
	fflush(stderr);
}

void NGAkyVMix02DebugSelfTest() {
	static bool done = false;
	if (done || GlobalCounter < 30) {
		return;
	}
	done = true;
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX_SELFTEST")) {
		AkyVMix02SelfTest();
	}
}

void NGAkyVMix02SetVariable(int32_t index, int32_t value) {
	if (index >= AKYVMIX02_SAVED_SWITCH_BASE && index < AKYVMIX02_SAVED_SWITCH_BASE + AKYVMIX02_SWITCH_COUNT) {
		akyvmix02_switches[index - AKYVMIX02_SAVED_SWITCH_BASE] = value ? 1 : 0;
		return;
	}
	if (index == AKYVMIX02_SAVED_FLARE_ARM) {
		akyvmix02_flare_arm_release = value != 0;
		return;
	}
	if (index < 0 || index >= AKYVMIX02_VAR_BANK_SIZE) {
		return;
	}
	akyvmix02_variables[index] = value;
}

// --- TRNG's savegame (log 1104): the pieces of the plugin's blocks kept above ---

void NGAkyVMix02GetFlareArm(uint8_t* armed, uint8_t* latch) {
	*armed = akyvmix02_flare_arm_release ? 1 : 0;
	*latch = akyvmix02_flare_arm_latch ? 1 : 0;
}

void NGAkyVMix02SetFlareArm(uint8_t armed, uint8_t latch) {
	akyvmix02_flare_arm_release = armed != 0;
	akyvmix02_flare_arm_latch = latch != 0;
}

uint8_t NGAkyVMix02GetSwitchByte(int32_t n) {
	return (n >= 0 && n < AKYVMIX02_SWITCH_COUNT) ? akyvmix02_switches[n] : 0;
}

void NGAkyVMix02SetSwitchByte(int32_t n, uint8_t value) {
	if (n >= 0 && n < AKYVMIX02_SWITCH_COUNT) {
		akyvmix02_switches[n] = value;
	}
}

// cbInitLevel (0x100010d0) writes its LevelNow into the switch bytes' first
// (0x1003ea05) and, unless TRNG's flags are 0x3d (a savegame), its LevelOld into
// the byte before (0x1003ea04); both lie in the LEVEL data, cleared before.
static uint8_t akyvmix02_level_old = 0;
static int32_t akyvmix02_level_last_seen = 0;

uint8_t NGAkyVMix02GetLevelOld() {
	return akyvmix02_level_old;
}

void NGAkyVMix02SetLevelOld(uint8_t level) {
	akyvmix02_level_old = level;
}

void NGAkyVMix02InitLevel(bool from_savegame) {
	memset(akyvmix02_panel_selector_read, 0, sizeof(akyvmix02_panel_selector_read));
	NGAkyVMix02ToolsLevelStart();
	akyvmix02_level_old = from_savegame ? 0 : (uint8_t)akyvmix02_level_last_seen;
	akyvmix02_level_last_seen = gfCurrentLevel;
	akyvmix02_switches[0] = (uint8_t)gfCurrentLevel;
}

int32_t NGAkyVMix02GetBankInt(bool game, int32_t index) {
	if (index < 1 || index > AKYVMIX02_BANK_INTS) {
		return 0;
	}
	return akyvmix02_variables[(game ? AKYVMIX02_SLOT_GLOBAL_INT : AKYVMIX02_SLOT_LOCAL_INT) + index];
}

void NGAkyVMix02SetBankInt(bool game, int32_t index, int32_t value) {
	if (index >= 1 && index <= AKYVMIX02_BANK_INTS) {
		akyvmix02_variables[(game ? AKYVMIX02_SLOT_GLOBAL_INT : AKYVMIX02_SLOT_LOCAL_INT) + index] = value;
	}
}

uint32_t NGAkyVMix02GetBankFloatBits(bool game, int32_t index) {
	if (index < 1 || index > AKYVMIX02_BANK_FLOATS) {
		return 0;
	}
	return (uint32_t)akyvmix02_variables[(game ? AKYVMIX02_SLOT_GLOBAL_FLOAT : AKYVMIX02_SLOT_LOCAL_FLOAT) + index];
}

void NGAkyVMix02SetBankFloatBits(bool game, int32_t index, uint32_t bits) {
	if (index >= 1 && index <= AKYVMIX02_BANK_FLOATS) {
		akyvmix02_variables[(game ? AKYVMIX02_SLOT_GLOBAL_FLOAT : AKYVMIX02_SLOT_LOCAL_FLOAT) + index] = (int32_t)bits;
	}
}

bool NGAkyVMix02IsCheckpointReached(int32_t checkpoint_id) {
	if (checkpoint_id <= 0 || checkpoint_id >= CHECKPOINT_COUNT) {
		return false;
	}
	return checkpoint_reached[checkpoint_id];
}

bool NGAkyVMix02IsSequenceActive() {
	return sequence_active;
}

namespace {

const int32_t AKYVMIX01_FLIPEFFECT_EARTHQUAKE = 538;
const int32_t AKYVMIX01_FLIPEFFECT_ENABLE_FLYCHEAT = 519;
const int32_t AKYVMIX01_FLIPEFFECT_ALL_WALLS_CLIMBABLE = 529;
const int32_t AKYVMIX01_FLIPEFFECT_GET_OUT_OF_VEHICLE = 532;
// "Lara. (Holds) Make Lara get in/on jeep or motorbike in <&> way (just after
// leveljump/cutscene end)" - handler 0x10003e09, log 888.
const int32_t AKYVMIX01_FLIPEFFECT_GET_ON_VEHICLE = 533;
// "Lara. (Weapons) Load <&> ammo in the grenade gun" — the plugin's own .trg
// (MistsOfAvalon ships it in plain text) documents <&>: 1 Normal, 2 Super,
// 3 Flash, and "no effect if the weapon is not in the inventory".
const int32_t AKYVMIX01_FLIPEFFECT_LOAD_GRENADE_AMMO = 507;
const int32_t AKYVMIX01_FLIPEFFECT_EXTRACT_WEAPON = 509;
// "Enemy. Start/stop making <&> enemy invulnerable (remaining aimable)" and
// "Enemy. Start/stop making <&> enemy poisoned" - handlers 0x10004c32 and
// 0x10004d20 (log 783). <&> names a PARAM_OBJECT_ADDITIONAL record.
const int32_t AKYVMIX01_FLIPEFFECT_ENEMY_INVULNERABLE = 542;
const int32_t AKYVMIX01_FLIPEFFECT_ENEMY_POISONED = 543;
const int32_t AKYVMIX01_FLIPEFFECT_BADDY_AMMO = 548;
const int32_t AKYVMIX01_FLIPEFFECT_MUTANT_RAGE = 554;
// Log 926, each read in the plugin's DLL (one build in every installed game):
// 500 "Inventory-Item. Set infinite amount for <&> inventory-item" (0x10001bbb)
// 501 "Inventory-Item. Set (E) big number of <&> inventory-item"   (0x10001bda)
// 508 "Lara. (Weapons) Load <&> ammo in the crossbow"              (0x1000250b)
// 531 "Weather. Sun. Move the sun in more than one direction at the same time,
//      in <&> way"                                                  (0x10003b30)
// 565 "Moveable. Start/stop forcing the required pulsing color on <&> object"
//                                                                   (0x10006c43)
// Log 1266: 524 "Weather. Sun. Move the sun in <E> direction in <&> way"
//                                                                   (0x10003130)
const int32_t AKYVMIX01_FLIPEFFECT_HORIZON = 520;
const int32_t AKYVMIX01_FLIPEFFECT_COLADD_HORIZON = 521;
const int32_t AKYVMIX01_FLIPEFFECT_LENS_FLARE = 522;
const int32_t AKYVMIX01_FLIPEFFECT_LENS_FLARE_DATA = 523;
const int32_t AKYVMIX01_FLIPEFFECT_SUN_AXIS = 524;
const int32_t AKYVMIX01_FLIPEFFECT_SUN_FADE = 525;
const int32_t AKYVMIX01_FLIPEFFECT_SUN_PULSE = 526;
const int32_t AKYVMIX01_FLIPEFFECT_LAYER1_PULSE = 527;
const int32_t AKYVMIX01_FLIPEFFECT_LAYER2_PULSE = 530;
const int32_t AKYVMIX01_FLIPEFFECT_INFINITE_ITEM = 500;
const int32_t AKYVMIX01_FLIPEFFECT_BIG_ITEM_AMOUNT = 501;
const int32_t AKYVMIX01_FLIPEFFECT_LOAD_CROSSBOW_AMMO = 508;
const int32_t AKYVMIX01_FLIPEFFECT_SUN_COMPLEX = 531;
const int32_t AKYVMIX01_FLIPEFFECT_PULSING_COLOUR = 565;
// 531's <&> is a PARAM_SUN_COMPLEX record id 1..1024, or this:
const int32_t AKYVMIX01_SUN_IMMEDIATE_STOP = 1025;
// 524's <&> is a PARAM_SPEED_PARAMETER record id 1..254, or this, which only
// means something together with the direction "Immediate stop":
const int32_t AKYVMIX01_SUN_AXIS_STOP_RECORD = 255;
const int32_t AKYVMIX01_SUN_AXIS_STOP_DIRECTION = 7;
// The pulses' <&> is a PARAM_SPEED_PARAMETER record id 1..254, or this with one
// of the five ways to stop:
const int32_t AKYVMIX01_PULSE_STOP_RECORD = 255;
// 500 / 501 name the item by its index in TRNG's Savegame Memory zone (the
// plugin writes through that table, `[StrGlob + 0x215e7b] + index * 9`): 58
// small medipack, 59 large, 60 flares, 61 pistol, 62 uzi, 63 revolver ammo,
// 64 / 65 shotgun, 66-68 grenades, 69-71 crossbow - what its .trg offers.
const int32_t AKYVMIX01_ITEM_MEMORY_FIRST = 58;
const int32_t AKYVMIX01_ITEM_MEMORY_LAST = 71;
const int32_t AKYVMIX01_ITEM_MEMORY_SHOTGUN1 = 64;
const int32_t AKYVMIX01_ITEM_MEMORY_SHOTGUN2 = 65;
// The flags word of a PARAM_GET_VEHICLE record, as flipeffect 532 reads its
// low byte (MatM build 0x10003d1c .. 0x10003dd4): EXACTLY 1 is the immediate
// exit; bit 2 is the animated one, with bits 4 / 8 naming the side Lara gets
// off on.
const int32_t AKYVMIX01_GET_VEHICLE_SUDDEN = 1;
const int32_t AKYVMIX01_GET_VEHICLE_ANIMATED = 2;

bool akyvmix01_all_walls_climbable = false;
// Flipeffect 532's animated exit (log 1310).
static AkyVMix01VehicleExit akyvmix01_vehicle_exit = {};
static bool akyvmix01_exit_any_side = false;
static int32_t akyvmix01_exit_tries = 0;    // frames in which the keys to get off were pressed in vain
static int32_t akyvmix01_exit_frames = 0;   // since the start of it

// Enabled unless the level says otherwise - matching stock TR4, where DOZY
// always works.
bool akyvmix01_flycheat_enabled = true;
uint8_t akyvmix01_flycheat_switched = 0;   // 519's last <&> in this level, 0 none: what condition 182 asks (log 1307)

struct AkyVMix01EarthquakeRecord {
	uint32_t level;
	uint16_t id;
	int16_t type;
	int16_t intensity;
	int16_t duration_seconds;
	int16_t sound_id;
};

NGScriptTable<AkyVMix01EarthquakeRecord> akyvmix01_earthquake_records;

// Raw storage for the plugin's other Parameters= categories, kept verbatim so
// the consumer reads the same word offsets the DLL does (words[0] is the
// record id, i.e. the DLL's `body[0]`).
const uint32_t AKYVMIX01_PARAM_RECORD_WORDS = 16;   // PARAM_ROOM_PROPERTIES' (log 1307)
const int32_t AKYVMIX01_TRACE_SLOTS = 64;   // the debug traces below, "said already" per record id

struct AkyVMix01ParamRecord {
	uint32_t level;
	uint16_t category;
	uint16_t words[AKYVMIX01_PARAM_RECORD_WORDS]; // 0xffff-padded (NGLE's IGNORE)
};

NGScriptTable<AkyVMix01ParamRecord> akyvmix01_param_records;

const AkyVMix01ParamRecord* AkyVMix01FindParamRecord(uint16_t category, uint16_t id) {
	// T4P_DEBUG_AKYVMIX01_PARAM="<category>:<id>,<word1>,<word2>...[;<category>:<id>,...]"
	// - records of the plugin's Parameters= command, found before the level's
	// own (log 888: no installed script has a record for flipeffect 533; several
	// records since log 934). Words as the script stores them after the
	// category; -1 = IGNORE.
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_AKYVMIX01_PARAM")) {
		static AkyVMix01ParamRecord debug_record;
		const char* p = dbg;
		while (*p) {
			char* end = NULL;
			const long dbg_category = strtol(p, &end, 10);
			if (!end || *end != ':')
				break;
			AkyVMix01ParamRecord candidate;
			for (uint32_t w = 0; w < AKYVMIX01_PARAM_RECORD_WORDS; w++)
				candidate.words[w] = 0xffff;
			p = end + 1;
			for (uint32_t w = 0; *p && *p != ';'; w++) {
				const long value = strtol(p, &end, 10);
				if (end == p)
					break;
				if (w < AKYVMIX01_PARAM_RECORD_WORDS)
					candidate.words[w] = (uint16_t)value;
				p = (*end == ',') ? end + 1 : end;
			}
			if (dbg_category == category && candidate.words[0] == id) {
				candidate.category = category;
				candidate.level = (uint32_t)gfCurrentLevel;
				debug_record = candidate;
				return &debug_record;
			}
			while (*p && *p != ';')
				p++;
			if (*p == ';')
				p++;
		}
	}
	for (int32_t i = 0; i < akyvmix01_param_records.Count(); i++) {
		const AkyVMix01ParamRecord& record = akyvmix01_param_records[i];
		if (record.category == category && record.words[0] == id &&
		        record.level == (uint32_t)gfCurrentLevel) {
			return &record;
		}
	}
	return NULL;
}

// The plugin's earthquake state (flipeffect 538, handler 0x10004835 in
// Movement At The Monastery's build):
//   running       its progressive action (type 12, 0x100191ac) exists
//   active        the "keep shaking" flag (0x100224f3); a stop clears it and
//                 the action ends itself on its next tick
//   frames_left   the action's counter; -1 = no duration, until stopped
//   sound         the record's sound, -1 none
//   stop_sound    the sound is to be stopped once the shaking has died down
//                 (0x100224f8, consumed at 0x1001650c)
//   ended         the action has ended (0x100224fd: set by it, cleared by the
//                 next 538) - kept for TRNG's chunk 0x8046 (log 1106)
//   duration      the record's seconds as the last 538 read them (0x100224fb,
//                 0xffff none) - only for the chunk as well
//   sound_word    the sound as the plugin keeps it (0x100224f9): 0 before any
//                 538 of the level, 0xffff none - only for the chunk
struct {
	bool running;
	bool active;
	bool stop_sound;
	bool ended;
	int16_t type;
	int32_t intensity;
	int32_t frames_left;
	int32_t sound;
	uint16_t sound_word;
	uint16_t duration;
} akyvmix01_quake;

// Flipeffect 531's sun mover (log 926). The plugin keeps a flag (0x10022421)
// and a progressive action of its own (type 9, 0x10018d6f) that adds three
// speeds to the exe's LensFlare_Org X / Y / Z (0x7fd180..) once a frame:
//   active   the flag: a second 531 is refused while it is set; "Immediate
//            stop" clears it and the action ends itself on its next tick
//   running  the action exists
//   frames   the action's counter; 0xffff = no end
//   moved    the sun is no longer where the script put it (so a save carries
//            it - the plugin saves the position with every game)
struct {
	bool active;
	bool running;
	bool moved;
	uint16_t frames;
	int16_t dx, dy, dz;
} akyvmix01_sun;

// Flipeffect 524's sun mover (log 1266): one axis, to a coordinate. Again a
// flag (0x10022420) and a progressive action of the plugin's own (type 6,
// 0x1001893d).
//   active     the flag: neither 524 nor 531 starts a move while it is set.
//              Arriving clears it, and so does "Immediate stop"
//   running    the action exists. It ends on the tick that finds the flag
//              clear and moves the sun on that tick too, so the sun comes to
//              rest one step behind the place where it arrived
//   direction  1 north (X down), 2 south (X up), 3 up (Y down), 4 down (Y up),
//              5 east (Z up), 6 west (Z down); it outlives the move, as the
//              plugin's byte does (0x10022424)
//   speed      the record's speed while the move is on, 0 from the arrival or
//              the stop (0x10022422; the plugin's condition 191 reads it)
//   step       the speed the action itself keeps
//   target     where the move ends (0x10022425), 0 like the speed
struct {
	bool active;
	bool running;
	uint8_t direction;
	uint16_t speed;
	uint16_t step;
	int32_t target;
} akyvmix01_sun_axis;

// The colour cycles of log 1267: flipeffect 526 (the sun), 527 and 530 (sky
// layer 1 and 2). Each is a block of the plugin's LOCAL data (0x10022443,
// 0x10022465, 0x1002248e) and a progressive action of its own (types 8, 10, 11:
// 0x10018b7c, 0x10018dc6, 0x10018fb9); 525, the sun's one slow change (type 7,
// 0x10018a74), keeps its colours in the sun's block - the two exclude each
// other - and has a flag and a length of its own.
//   flag     0 nothing, 1 it runs, 2 the action has ended: the head of the next
//            cycle (0x10015395) sets the colour that is to stay and clears the
//            block. Nothing starts while it is not 0
//   mode     2 without an end, 3 for a time, 8 / 9 for an even / odd number of
//            colour changes; asked to stop: 1 keep the colour, 6 the first
//            colour, 7 the other one, 4 / 5 when the cycle gets to the first /
//            the other one
//   running  the action exists
//   phase    0 on the way to the other colour, 1 on the way back
//   from/to  the two colours (r, g, b); now is the colour of the moment in
//            hundredths, as the plugin counts it
//   speed    frames from one colour to the other, step those done of this way
//   counter  the action's, 0xffff no end; total what it began with
enum {
	AKYVMIX01_CYCLE_SUN,
	AKYVMIX01_CYCLE_LAYER1,
	AKYVMIX01_CYCLE_LAYER2,
};
AkyVMix01ColourCycle akyvmix01_cycles[AKYVMIX01_COLOUR_CYCLES];
AkyVMix01SunFade akyvmix01_sun_fade;
// 523, 525 or 526 gave the sun a colour: the port's private chunk carries it.
bool akyvmix01_sun_coloured = false;

// Flipeffect 565's five places (the plugin's 0x100225df.., seven bytes each:
// a flag, the item, the colour). While a place is on, the per-cycle code
// (0x100178b3) writes the colour into the item's ambient light every frame;
// the engine's own fade back to the room's light (CalcAmbientLight, eight
// draws) is the pulse.
struct AkyVMix01PulseSlot {
	bool active;
	int16_t item;
	uint32_t colour; // 0xRRGGBB, as ITEMLIGHT::ambient
};
const int32_t AKYVMIX01_PULSE_SLOTS = 5;
AkyVMix01PulseSlot akyvmix01_pulse[AKYVMIX01_PULSE_SLOTS];

} // namespace

bool NGAkyVMix01RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count) {
	if ((param_category == (uint32_t)AKYVMIX01_PARAM_NUMBER_RELATION ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_WEAPON_HOLSTERS ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_ORIENTATION_CONTROL ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_LENS_FLARE ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_SPEED_PARAMETER ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_SUN_COMPLEX ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_GET_VEHICLE ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_OCB_CHANGE ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_ITEM_INTERACTION ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_SWITCH_USAGE ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_INVENTORY_ITEM ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_SPRINKLER_SEQUENCE ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_FLAME_BLOWN ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_STEAM_BLOWN ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_LOAD_CAMERA ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_ROOM_PROPERTIES ||
	        param_category == (uint32_t)AKYVMIX01_PARAM_ROLLINGBALL_ROUTE) && word_count >= 2) {

		AkyVMix01ParamRecord& record = akyvmix01_param_records.Add();
		record.level = level;
		record.category = (uint16_t)param_category;
		for (uint32_t i = 0; i < AKYVMIX01_PARAM_RECORD_WORDS; i++) {
			record.words[i] = (i < word_count) ? words[i] : 0xffff;
		}

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_PARAM: level=%u category=%u id=%u words=[%u %u %u %u %u %u %u]\n",
			        level, param_category, record.words[0], record.words[1], record.words[2],
			        record.words[3], record.words[4], record.words[5], record.words[6], record.words[7]);
			fflush(stderr);
		}

		return true;
	}

	if (param_category != (uint32_t)AKYVMIX01_PARAM_EARTHQUAKE || word_count < 3) {
		return false;
	}


	AkyVMix01EarthquakeRecord& record = akyvmix01_earthquake_records.Add();
	record.level = level;
	record.id = words[0];
	record.type = (int16_t)(words[1] & 0xff); // the plugin reads one byte (0x10004865)
	record.intensity = (int16_t)words[2];
	record.duration_seconds = (word_count > 3) ? (int16_t)words[3] : -1;
	record.sound_id = (word_count > 4) ? (int16_t)words[4] : -1;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_QUAKE_PARAM: level=%u id=%u type=%d intensity=%d duration=%d sound=%d\n",
		        level, record.id, record.type, record.intensity, record.duration_seconds, record.sound_id);
		fflush(stderr);
	}

	return true;
}

bool NGAkyVMix01IsFlyCheatEnabled() {
	return akyvmix01_flycheat_enabled;
}

void NGAkyVMix01ResetFlyCheat() {
	// The plugin's own documentation warns the author to restore this before a
	// level jump, which means the DLL does NOT reset it per level. We do reset
	// it, because a level that disabled the cheat and then jumped would
	// otherwise leave DOZY dead for the rest of the game with nothing on screen
	// to explain it - and every level that cares sets it explicitly anyway.
	akyvmix01_flycheat_enabled = true;
	akyvmix01_flycheat_switched = 0;
}

bool NGAkyVMix01AreAllWallsClimbable() {
	return akyvmix01_all_walls_climbable;
}

// TRNG's keyboard commands (flipeffects 51 - 53): their numbers in its list, and the times of 53 used here.
enum { AKYVMIX01_KEY_LEFT = 3, AKYVMIX01_KEY_RIGHT = 4, AKYVMIX01_KEY_JUMP = 8, AKYVMIX01_KEY_WALK_LEFT = 15, AKYVMIX01_KEY_WALK_RIGHT = 16,
       AKYVMIX01_KEY_ONE_FRAME = 0, AKYVMIX01_KEY_700MS = 6, AKYVMIX01_KEY_2S = 8 };

static void AkyVMix01PressKey(int32_t key, int32_t time) {
	NGPerformTRNGFlipEffect(53, (int16_t)(key | time << 8), 0);
}

void NGAkyVMix01StartVehicleExit(int16_t slot, uint8_t flags) {
	NGPerformTRNGFlipEffect(51, 0, 0);   // every key taken away
	AkyVMix01PressKey(AKYVMIX01_KEY_JUMP, AKYVMIX01_KEY_2S);
	akyvmix01_vehicle_exit.leaving = 1;
	akyvmix01_vehicle_exit.slot = slot;
	// Both sides named is the right one, none is either (the plugin: its frame counter odd or even).
	akyvmix01_exit_any_side = !(flags & 0xc);
	akyvmix01_vehicle_exit.side = (flags & 8) ? 2 : (flags & 4) ? 1 : (GlobalCounter & 1) ? 1 : 2;
	akyvmix01_exit_tries = akyvmix01_exit_frames = 0;
}

const AkyVMix01VehicleExit& NGAkyVMix01GetVehicleExit() {
	return akyvmix01_vehicle_exit;
}

void NGAkyVMix01SetVehicleExit(const AkyVMix01VehicleExit& state) {
	akyvmix01_vehicle_exit = state;
	akyvmix01_exit_any_side = false;
	akyvmix01_exit_tries = akyvmix01_exit_frames = 0;
}

// The plugin's frame code 0x10015798..0x10015944. Its numbers are Lara's animation "at rest" in the vehicle's set: 18 on the motorbike,
// 14 in the jeep, 1 in the boats, 16 in the kayak.
static void AkyVMix01VehicleExitCycleBegin() {
	AkyVMix01VehicleExit& e = akyvmix01_vehicle_exit;
	if (e.leaving != 1)
		return;
	bool pressed = false, given_up = false;
	if (lara.vehicle != NO_ITEM) {
		const ITEM_INFO* vehicle = &items[lara.vehicle];
		const int16_t kind = vehicle->object_number;
		const bool bike = kind == T4PlusGetMotorbikeSlotID(), jeep = kind == T4PlusGetJeepSlotID();
		const bool boat = kind == T4PlusGetMotorBoatSlotID() || kind == T4PlusGetRubberBoatSlotID(), kayak = kind == NGKayakSlot();
		// The record's slot; left out or not in the level, the vehicle's own.
		int16_t set = e.slot;
		if (set < 0 || set >= NUMBER_OBJECTS || !objects[set].loaded) {
			set = bike ? T4PlusGetMotorbikeExtraSlotID() : jeep ? T4PlusGetJeepExtraSlotID() : kayak ? NGKayakLaraSlot() :
			      kind == T4PlusGetMotorBoatSlotID() ? T4PlusGetMotorBoatExtraSlotID() : T4PlusGetRubberBoatExtraSlotID();
		}
		const int32_t at = (set >= 0 && set < NUMBER_OBJECTS) ? lara_item->anim_number - objects[set].anim_index : -1;
		// A jeep in reverse gear rests in state 17, which the plugin does not know: she stayed aboard without keys.
		if ((bike && at == 18) || (jeep && (at == 14 || lara_item->current_anim_state == 17))) {
			AkyVMix01PressKey(bike ? AKYVMIX01_KEY_RIGHT : AKYVMIX01_KEY_LEFT, AKYVMIX01_KEY_700MS);
			AkyVMix01PressKey(AKYVMIX01_KEY_JUMP, AKYVMIX01_KEY_ONE_FRAME);
			pressed = true;
		} else if ((boat && at == 1 && !(input & IN_JUMP)) || (kayak && at == 16 && !vehicle->speed)) {
			AkyVMix01PressKey(e.side == 1 ? AKYVMIX01_KEY_WALK_LEFT : AKYVMIX01_KEY_WALK_RIGHT, AKYVMIX01_KEY_ONE_FRAME);
			pressed = true;
		}
		// Port: no room to get off, or a vehicle that does not come to rest. The plugin goes on for good, and the player has no keys. Here
		// the other side is tried when the record names none, and after five seconds of trying, or twenty in all, she stays aboard with her
		// keys back.
		if ((pressed && ++akyvmix01_exit_tries >= 150) || ++akyvmix01_exit_frames >= 600)
			given_up = true;
		else if (pressed && akyvmix01_exit_any_side && akyvmix01_exit_tries % 30 == 0)
			e.side = 3 - e.side;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX") && (pressed || given_up || lara.vehicle == NO_ITEM)) {
		fprintf(stderr, "AKYVMIX01_VEHICLE_EXIT: gc=%u vehicle %d side %u try %d: %s\n", (uint32_t)GlobalCounter, (int32_t)lara.vehicle, e.side,
		        akyvmix01_exit_tries, given_up ? "given up, the keys are the player's again" : pressed ? "keys pressed" : "she is off it");
	}
	if (lara.vehicle == NO_ITEM || given_up) {
		NGPerformTRNGFlipEffect(52, 0, 0);
		memset(&e, 0, sizeof(e));
	}
}

void NGAkyVMix01ResetVehicleExit() {
	akyvmix01_all_walls_climbable = false;
	NGAkyVMix01SetVehicleExit(AkyVMix01VehicleExit());
}

void NGAkyVMix01ResetEarthquake() {
	memset(&akyvmix01_quake, 0, sizeof(akyvmix01_quake));
	akyvmix01_quake.sound = -1;
}

// Flipeffect 542's enemy (the plugin's flag 0x10022503 and item index
// 0x10022504 - one enemy at a time). While it is set, the plugin's per-cycle
// code (0x100165a0) writes 1 into the enemy's hit points every frame: a shot
// still lands and is still aimed, and the creature never sees itself at zero.
static int32_t akyvmix01_invulnerable_item = -1;

void NGAkyVMix01ResetInvulnerableEnemy() {
	akyvmix01_invulnerable_item = -1;
}

void NGAkyVMix01RestoreInvulnerableEnemy(int32_t item_index) {
	akyvmix01_invulnerable_item = item_index;
}

// Flipeffect 548's Baddy with infinite ammunition (the plugin's flag
// 0x10022516 and item index 0x10022514 - ONE Baddy at a time; both lie in the
// level data the plugin saves, 0x275 bytes from 0x10022410, and clears at a
// level start, 0x10001a70). While it is set, the plugin's per-cycle code
// (0x1001667b) writes 1 into that Baddy's bullet count (item_flags[2]) every
// frame: he always has a round to fire and never comes to the end of it.
static int32_t akyvmix01_infinite_ammo_item = -1;

void NGAkyVMix01ResetInfiniteAmmoBaddy() {
	akyvmix01_infinite_ammo_item = -1;
}

void NGAkyVMix01RestoreInfiniteAmmoBaddy(int32_t item_index) {
	akyvmix01_infinite_ammo_item = item_index;
}

int32_t NGAkyVMix01GetInfiniteAmmoBaddy() {
	return akyvmix01_infinite_ammo_item;
}

void NGAkyVMix01UpdateInfiniteAmmoBaddy() {
	if (akyvmix01_infinite_ammo_item < 0) {
		return;
	}

	ITEM_INFO* item = T4PlusGetItemInfoForID(akyvmix01_infinite_ammo_item);
	if (item) {
		item->item_flags[2] = 1;
	}
}

// Flipeffect 554's mutant (log 935). The engine's MUTANT counts item_flags[2]
// up to 600 while he rages with his collars open (20 seconds) and only then
// notices Lara (999). The plugin holds that count back for ONE mutant at a
// time: mode 1 = for ever (the count is written to 30 every frame), mode 2 =
// for a time above 20 seconds (the count is written to 1 while the plugin's
// own counter runs, the engine's last 20 seconds follow). Mode byte
// 0x10022554, item index 0x10022552, the time LAST ASKED FOR 0x10022555, the
// counter 0x10022557 - all in the level data the plugin saves and clears at a
// level start. Per-cycle code 0x100167aa (in cbCycleBegin 0x100150b0).
static struct {
	int32_t mode;    // 0 none, 1 for ever, 2 a time above 20 seconds
	int32_t item;    // the mutant's item index, meaningful while mode != 0
	int16_t time;    // seconds: the time the held mutant was given (see the correction at the handler)
	int32_t counter; // frames mode 2 has held the count
} akyvmix01_mutant_rage = { 0, -1, 0, 0 };
// T4P_DEBUG_AKYVMIX: the item the last 554 named, for the once-a-second line.
static int32_t akyvmix01_mutant_rage_traced_item = -1;

void NGAkyVMix01ResetMutantRage() {
	akyvmix01_mutant_rage_traced_item = -1;
	akyvmix01_mutant_rage.mode = 0;
	akyvmix01_mutant_rage.item = -1;
	akyvmix01_mutant_rage.time = 0;
	akyvmix01_mutant_rage.counter = 0;
}

void NGAkyVMix01GetMutantRage(int32_t* mode, int32_t* item, int16_t* time, int32_t* counter) {
	*mode = akyvmix01_mutant_rage.mode;
	*item = akyvmix01_mutant_rage.item;
	*time = akyvmix01_mutant_rage.time;
	*counter = akyvmix01_mutant_rage.counter;
}

void NGAkyVMix01RestoreMutantRage(int32_t mode, int32_t item, int16_t time, int32_t counter) {
	akyvmix01_mutant_rage_traced_item = item;
	akyvmix01_mutant_rage.mode = mode;
	akyvmix01_mutant_rage.item = item;
	akyvmix01_mutant_rage.time = time;
	akyvmix01_mutant_rage.counter = counter;
}

void NGAkyVMix01UpdateMutantRage() {
	if (akyvmix01_mutant_rage.mode == 1) {
		ITEM_INFO* item = T4PlusGetItemInfoForID(akyvmix01_mutant_rage.item);
		if (item)
			item->item_flags[2] = 30;
	}

	// Not an else: the DLL tests the two modes one after the other.
	if (akyvmix01_mutant_rage.mode == 2) {
		ITEM_INFO* item = T4PlusGetItemInfoForID(akyvmix01_mutant_rage.item);
		const int32_t total = (int32_t)akyvmix01_mutant_rage.time * 30;

		// CORRECTED: the DLL tests `== 599`, which a
		// shorter time given to the held mutant steps over - the mode then
		// stands for ever, holds nothing and refuses every later hold. `<=`
		// is the same in every case the DLL gets right.
		if (total - akyvmix01_mutant_rage.counter <= 599) {
			akyvmix01_mutant_rage.counter = 0;
			akyvmix01_mutant_rage.mode = 0;
		}

		// As the DLL has it, this follows the reset above in the same frame:
		// the count is 1 once more and the engine's own 20 seconds start.
		if (total - akyvmix01_mutant_rage.counter > 599) {
			akyvmix01_mutant_rage.counter++;
			if (item)
				item->item_flags[2] = 1;
		}
	}

	if (akyvmix01_mutant_rage_traced_item >= 0 && T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t last_mode = 0;
		static int16_t last_count = 0;
		ITEM_INFO* traced = T4PlusGetItemInfoForID(akyvmix01_mutant_rage_traced_item);
		if (traced && (GlobalCounter % 30 == 0 || last_mode != akyvmix01_mutant_rage.mode ||
		        (traced->item_flags[2] == 999) != (last_count == 999))) {
			fprintf(stderr, "AKYVMIX01_RAGE: gc=%u item %d count %d state %d goal %d, mode %d, held item %d, counter %d of %d s\n",
			        (uint32_t)GlobalCounter, akyvmix01_mutant_rage_traced_item, (int32_t)traced->item_flags[2],
			        (int32_t)traced->current_anim_state, (int32_t)traced->goal_anim_state, akyvmix01_mutant_rage.mode,
			        akyvmix01_mutant_rage.item, akyvmix01_mutant_rage.counter, (int32_t)akyvmix01_mutant_rage.time);
			fflush(stderr);
		}
		if (traced)
			last_count = traced->item_flags[2];
		last_mode = akyvmix01_mutant_rage.mode;
	}
}

void NGAkyVMix01UpdateInvulnerableEnemy() {
	if (akyvmix01_invulnerable_item < 0) {
		return;
	}

	ITEM_INFO* item = T4PlusGetItemInfoForID(akyvmix01_invulnerable_item);
	if (item) {
		item->hit_points = 1;
	}
}

// Once a game frame. The first half is the plugin's progressive action 12
// (0x100191ac): it writes the SAME strength every tick - a type-2 quake does
// not fade while it runs; what fades it afterwards is the engine's own decay
// of camera.bounce - and it writes once more on the tick it ends. The second
// half is the plugin's per-cycle code (0x1001650c): when the quake's sound is
// marked and the shaking has reached zero, stop it (TRNG flipeffect 72).
//
// Until review round 2 (entry 13) a type-2 quake here was called "decaying"
// and scaled by frames_left / (frames_left + 1), which is 1 for all but the
// last few ticks; the sound was started once and never stopped.
void NGAkyVMix01UpdateEarthquake() {
	if (akyvmix01_quake.running) {
		if (akyvmix01_quake.frames_left == 0 || !akyvmix01_quake.active) {
			akyvmix01_quake.running = false;
			akyvmix01_quake.active = false;
			akyvmix01_quake.ended = true;
			if (akyvmix01_quake.sound >= 0) {
				akyvmix01_quake.stop_sound = true;
			}
		}
		if (akyvmix01_quake.frames_left > 0) {
			akyvmix01_quake.frames_left--;
		}
		camera.bounce = -akyvmix01_quake.intensity;
	}

	if (akyvmix01_quake.stop_sound && camera.bounce != 0 && (GlobalCounter % 30) == 0 && T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		// The shake is consumed by the camera routines only - not during a
		// flyby, where it (and so the sound) waits, as on the original.
		fprintf(stderr, "AKYVMIX01_QUAKE: GlobalCounter=%u sound %d waits for the shaking to end (camera.bounce %d, flyby %d)\n",
		        (uint32_t)GlobalCounter, akyvmix01_quake.sound, (int32_t)camera.bounce, (int32_t)bUseSpotCam);
		fflush(stderr);
	}

	if (akyvmix01_quake.stop_sound && camera.bounce == 0) {
		NGPerformTRNGFlipEffect(72, (int16_t)(akyvmix01_quake.sound & 0xff), 0);
		akyvmix01_quake.stop_sound = false;
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_QUAKE: GlobalCounter=%u the shaking is over, sound %d stopped\n",
			        (uint32_t)GlobalCounter, akyvmix01_quake.sound);
			fflush(stderr);
		}
	}
}

// --- flipeffects 524 / 531 (the sun) and 565 (pulsing colour), logs 1266, 926 -

void NGAkyVMix01ResetLights() {
	// All of it lives in the plugin's LOCAL data (0x10022410, 0x275 bytes), which
	// is cleared at every level start (0x10001a70) and saved with the game.
	memset(&akyvmix01_sun, 0, sizeof(akyvmix01_sun));
	memset(&akyvmix01_sun_axis, 0, sizeof(akyvmix01_sun_axis));
	memset(akyvmix01_pulse, 0, sizeof(akyvmix01_pulse));
	memset(akyvmix01_cycles, 0, sizeof(akyvmix01_cycles));
	memset(&akyvmix01_sun_fade, 0, sizeof(akyvmix01_sun_fade));
	akyvmix01_sun_coloured = false;
}

// The colour a cycle turns: the exe's dwords LensFlare_Colore 0x7fd194,
// Layer1_Color 0x7fd144 and Layer2_Color 0x7fd13c, 0x00RRGGBB.
static CVECTOR& AkyVMix01CycleColour(int32_t which) {
	return which == AKYVMIX01_CYCLE_SUN ? gfLensFlareColour : which == AKYVMIX01_CYCLE_LAYER1 ? gfLayer1Col : gfLayer2Col;
}

static uint32_t AkyVMix01Packed(const CVECTOR& c) {
	return ((uint32_t)(uint8_t)c.r << 16) | ((uint32_t)(uint8_t)c.g << 8) | (uint32_t)(uint8_t)c.b;
}

static void AkyVMix01SetCycleColour(int32_t which, uint8_t r, uint8_t g, uint8_t b) {
	CVECTOR& c = AkyVMix01CycleColour(which);
	c.r = (int8_t)r;
	c.g = (int8_t)g;
	c.b = (int8_t)b;
	c.a = 0;   // the plugin writes the whole dword
	if (which == AKYVMIX01_CYCLE_SUN)
		akyvmix01_sun_coloured = true;
	// CORRECTED (the port's ruling, log 1267): with lightning on, the first
	// layer is drawn in the lightning colour, which the plugin leaves alone, so
	// that on Windows its pulse is not seen there. As with TRNG's own fade
	// (flipeffect 154, log 1194) the lightning colour follows the layer.
	if (which == AKYVMIX01_CYCLE_LAYER1)
		NGSetLightningColour(r, g, b);
}

static void AkyVMix01TraceColour(const char* what, int32_t which) {
	static int32_t on = -1;
	if (on < 0)
		on = T4P_GETENV("T4P_DEBUG_AKYVMIX_COLOUR") ? 1 : 0;
	if (!on)
		return;
	const AkyVMix01ColourCycle& c = akyvmix01_cycles[which];
	fprintf(stderr, "AKYVMIX01_COLOUR: gc=%u %s %s flag %u mode %u phase %u step %u of %d counter %u fade %u/%u now (%d, %d, %d) -> %06x, lightning %02x%02x%02x\n",
	        (uint32_t)GlobalCounter, which == 0 ? "sun" : which == 1 ? "layer1" : "layer2", what, (uint32_t)c.flag,
	        (uint32_t)c.mode, (uint32_t)c.phase, (uint32_t)c.step, (int32_t)c.speed, (uint32_t)c.counter,
	        (uint32_t)akyvmix01_sun_fade.flag, (uint32_t)akyvmix01_sun_fade.counter, (int32_t)c.now[0], (int32_t)c.now[1],
	        (int32_t)c.now[2], AkyVMix01Packed(AkyVMix01CycleColour(which)), (uint32_t)LightningRGBs[0],
	        (uint32_t)LightningRGBs[1], (uint32_t)LightningRGBs[2]);
	fflush(stderr);
}

// The head of a cycle (cbCycleBegin, 0x10015395 .. 0x100156b7): what has ended
// in the last frame gets the colour it is to keep, and its block is cleared.
static void AkyVMix01LastCycleBegin();

void NGAkyVMix01CycleBegin() {
	if (akyvmix01_sun_fade.flag == 2) {
		AkyVMix01ColourCycle& c = akyvmix01_cycles[AKYVMIX01_CYCLE_SUN];
		AkyVMix01SetCycleColour(AKYVMIX01_CYCLE_SUN, c.to[0], c.to[1], c.to[2]);
		AkyVMix01TraceColour("the change is over:", AKYVMIX01_CYCLE_SUN);
		memset(&c, 0, sizeof(c));
		memset(&akyvmix01_sun_fade, 0, sizeof(akyvmix01_sun_fade));
	}
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++) {
		AkyVMix01ColourCycle& c = akyvmix01_cycles[i];
		if (c.flag != 2)
			continue;
		if (c.mode == 6 || c.mode == 8)
			AkyVMix01SetCycleColour(i, c.from[0], c.from[1], c.from[2]);
		else if (c.mode == 7 || c.mode == 9)
			AkyVMix01SetCycleColour(i, c.to[0], c.to[1], c.to[2]);
		AkyVMix01TraceColour("the pulse is over:", i);
		memset(&c, 0, sizeof(c));
	}
	NGAkyVMix01ObjectsCycleBegin();   // 555's falling blocks, 570's platforms (log 1271)
	AkyVMix01LastCycleBegin();        // 583's look camera (log 1307)
	AkyVMix01VehicleExitCycleBegin();   // 532's animated exit (log 1310)
}

static int16_t AkyVMix01ColourStep(const AkyVMix01ColourCycle& c, int32_t i, int32_t frames) {
	return (int16_t)(((int32_t)c.to[i] - (int32_t)c.from[i]) * 100 / frames);
}

static void AkyVMix01ShowCycle(int32_t which) {
	const AkyVMix01ColourCycle& c = akyvmix01_cycles[which];
	AkyVMix01SetCycleColour(which, (uint8_t)(c.now[0] / 100), (uint8_t)(c.now[1] / 100), (uint8_t)(c.now[2] / 100));
}

// Progressive action 7 (0x10018a74), the sun's one slow change.
static void AkyVMix01UpdateSunFade() {
	if (!akyvmix01_sun_fade.running)
		return;
	if (akyvmix01_sun_fade.counter == 1) {
		akyvmix01_sun_fade.flag = 2;
		akyvmix01_sun_fade.running = false;
	}
	AkyVMix01ColourCycle& c = akyvmix01_cycles[AKYVMIX01_CYCLE_SUN];
	akyvmix01_sun_fade.counter--;
	if (akyvmix01_sun_fade.frames == 0)   // a broken savegame's: the plugin would divide by it
		return;
	for (int32_t i = 0; i < 3; i++)
		c.now[i] = (int16_t)(c.now[i] + AkyVMix01ColourStep(c, i, akyvmix01_sun_fade.frames));
	AkyVMix01ShowCycle(AKYVMIX01_CYCLE_SUN);
	AkyVMix01TraceColour("changes", AKYVMIX01_CYCLE_SUN);
}

// Progressive actions 8, 10 and 11: one frame of a pulse.
static void AkyVMix01UpdateCycle(int32_t which) {
	AkyVMix01ColourCycle& c = akyvmix01_cycles[which];
	if (!c.running)
		return;
	if (c.speed < 1) {   // a broken savegame's: the plugin would divide by it
		c.running = false;
		c.flag = 2;
		return;
	}
	if (c.counter == 0 || c.mode == 1 || c.mode == 6 || c.mode == 7) {
		c.flag = 2;   // the last tick, which turns the colour once more
		c.running = false;
	}
	if (c.step == (uint16_t)c.speed) {
		// A colour is reached: its exact value, and the way back.
		c.step = 0;
		c.phase++;
		const bool at_to = c.phase == 1;
		const uint8_t* reached = at_to ? c.to : c.from;
		for (int32_t i = 0; i < 3; i++)
			c.now[i] = (int16_t)(reached[i] * 100);
		if (!at_to)
			c.phase = 0;
		if (c.mode == (at_to ? 5 : 4)) {
			// CORRECTED (the port's ruling, log 1267): the plugin sets mode 1,
			// "stop and keep the colour", here and turns the colour on in this
			// frame and the next, so that the pulse asked to stop at a colour
			// stops two steps behind it. Here it stops on it.
			c.mode = at_to ? 7 : 6;
			c.flag = 2;
			c.running = false;
			AkyVMix01ShowCycle(which);
			AkyVMix01TraceColour("stops", which);
			return;
		}
	}
	c.step++;
	if (c.counter != 0xffff)
		c.counter--;
	for (int32_t i = 0; i < 3; i++) {
		const int16_t step = AkyVMix01ColourStep(c, i, c.speed);
		c.now[i] = (int16_t)(c.phase ? c.now[i] - step : c.now[i] + step);
	}
	AkyVMix01ShowCycle(which);
	AkyVMix01TraceColour("pulses", which);
}

// The plugin's progressive action 6 (0x1001893d), flipeffect 524's move. It looks
// at the flag first, then moves the sun and compares - so the arrival clears the
// flag, and the next tick, finding it clear, moves the sun once more and is the last.
static void AkyVMix01UpdateSunAxis() {
	if (!akyvmix01_sun_axis.running) {
		return;
	}
	if (!akyvmix01_sun_axis.active) {
		akyvmix01_sun_axis.running = false;
	}

	const int32_t step = akyvmix01_sun_axis.step;
	bool arrived = false;
	switch (akyvmix01_sun_axis.direction) {
		case 1: gfLensFlare.x -= step; arrived = gfLensFlare.x <= akyvmix01_sun_axis.target; break;
		case 2: gfLensFlare.x += step; arrived = gfLensFlare.x >= akyvmix01_sun_axis.target; break;
		case 3: gfLensFlare.y -= step; arrived = gfLensFlare.y <= akyvmix01_sun_axis.target; break;
		case 4: gfLensFlare.y += step; arrived = gfLensFlare.y >= akyvmix01_sun_axis.target; break;
		case 5: gfLensFlare.z += step; arrived = gfLensFlare.z >= akyvmix01_sun_axis.target; break;
		case 6: gfLensFlare.z -= step; arrived = gfLensFlare.z <= akyvmix01_sun_axis.target; break;
		default: break;   // a level without a move yet, see NGAkyVMix01MoveSunAxis
	}
	akyvmix01_sun.moved = true;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX") && (!akyvmix01_sun_axis.running || (arrived && akyvmix01_sun_axis.active))) {
		fprintf(stderr, "AKYVMIX01_SUNAXIS: GlobalCounter=%u %s, sun at (%d, %d, %d)\n", (uint32_t)GlobalCounter,
		        akyvmix01_sun_axis.running ? "arrived" : "the move has ended", gfLensFlare.x, gfLensFlare.y, gfLensFlare.z);
		fflush(stderr);
	}
	if (arrived) {
		akyvmix01_sun_axis.active = false;
		akyvmix01_sun_axis.speed = 0;
		akyvmix01_sun_axis.target = 0;
	}
}

static void AkyVMix01LaraEffectsFrameEnd();   // the flipeffects on Lara (log 1302)
static void AkyVMix01TimerFrameEnd();         // the screen timer (log 1303)

// Once a game frame, before the frame is drawn.
void NGAkyVMix01UpdateLights() {
	AkyVMix01LaraEffectsFrameEnd();   // the plugin's actions 1, 4 and 5 (log 1302)
	AkyVMix01TimerFrameEnd();         // and 2 and 3 (log 1303)
	AkyVMix01UpdateSunAxis();
	AkyVMix01UpdateSunFade();
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++)
		AkyVMix01UpdateCycle(i);

	// The sun: the plugin's progressive action 9 (0x10018d6f). It ends when its
	// counter is at 0 or the flag has been cleared - and moves the sun on that
	// last tick too, so a move of n frames is n + 1 steps.
	if (akyvmix01_sun.running) {
		if (akyvmix01_sun.frames == 0 || !akyvmix01_sun.active) {
			akyvmix01_sun.running = false;
			// CORRECTED (log 926): the plugin leaves its flag set when the
			// time has run out, so every later 531 of the level is refused
			// until an "Immediate stop" is performed - its one-direction
			// sibling 524 clears its own flag on arrival (0x10018972).
			akyvmix01_sun.active = false;
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX01_SUN: GlobalCounter=%u the move has ended, sun at (%d, %d, %d)\n",
				        (uint32_t)GlobalCounter, gfLensFlare.x + akyvmix01_sun.dx, gfLensFlare.y + akyvmix01_sun.dy,
				        gfLensFlare.z + akyvmix01_sun.dz);
				fflush(stderr);
			}
		} else if (akyvmix01_sun.frames != 0xffff) {
			akyvmix01_sun.frames--;
		}
		gfLensFlare.x += akyvmix01_sun.dx;
		gfLensFlare.y += akyvmix01_sun.dy;
		gfLensFlare.z += akyvmix01_sun.dz;
		akyvmix01_sun.moved = true;
	}

	// The pulsing colour: one write per place and frame (0x100178b3..0x10017989).
	for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
		const AkyVMix01PulseSlot& slot = akyvmix01_pulse[i];
		// The file's or the script's item: tested, where the plugin would
		// write through whatever the number names.
		if (slot.active && slot.item >= 0 && slot.item < level_items) {
			// T4P_DEBUG_AKYVMIX_PULSE=1: the light the last draw left on the
			// item (what was on screen), before it is forced again.
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX_PULSE")) {
				fprintf(stderr, "AKYVMIX01_PULSE: gc=%u place %d item %d drawn %06x fcnt %d -> %06x\n",
				        (uint32_t)GlobalCounter, i + 1, (int32_t)slot.item,
				        (uint32_t)items[slot.item].il.ambient & 0xffffff, (int32_t)items[slot.item].il.fcnt, slot.colour);
			}
			items[slot.item].il.ambient = (int32_t)slot.colour;
		}
	}
}

bool NGAkyVMix01GetLightState(NGAkyVMix01LightState* out) {
	memset(out, 0, sizeof(*out));
	bool any = akyvmix01_sun.active || akyvmix01_sun.running || akyvmix01_sun.moved;
	if (akyvmix01_sun.active)
		out->sun_flags |= 1;
	if (akyvmix01_sun.running)
		out->sun_flags |= 2;
	if (akyvmix01_sun.moved)
		out->sun_flags |= 4;
	any = any || akyvmix01_sun_axis.running || akyvmix01_sun_axis.direction != 0;
	out->axis_flags = (uint16_t)((akyvmix01_sun_axis.active ? 1 : 0) | (akyvmix01_sun_axis.running ? 2 : 0) |
	                             (akyvmix01_sun_axis.direction << 8));
	out->axis_speed = akyvmix01_sun_axis.speed;
	out->axis_step = akyvmix01_sun_axis.step;
	out->axis_target = akyvmix01_sun_axis.target;
	out->sun_frames = akyvmix01_sun.frames;
	out->sun_speed[0] = akyvmix01_sun.dx;
	out->sun_speed[1] = akyvmix01_sun.dy;
	out->sun_speed[2] = akyvmix01_sun.dz;
	out->sun_pos[0] = gfLensFlare.x;
	out->sun_pos[1] = gfLensFlare.y;
	out->sun_pos[2] = gfLensFlare.z;
	for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
		out->pulse_active[i] = akyvmix01_pulse[i].active ? 1 : 0;
		out->pulse_item[i] = akyvmix01_pulse[i].item;
		out->pulse_colour[i] = akyvmix01_pulse[i].colour;
		any = any || akyvmix01_pulse[i].active;
	}
	// Log 1267's part, a longer chunk: only when there is something in it.
	out->colours = akyvmix01_sun_coloured || akyvmix01_sun_fade.flag != 0;
	out->sun_coloured = akyvmix01_sun_coloured ? 1 : 0;
	out->sun_colour = AkyVMix01Packed(gfLensFlareColour);
	out->fade = akyvmix01_sun_fade;
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++) {
		out->cycles[i] = akyvmix01_cycles[i];
		out->colours = out->colours || akyvmix01_cycles[i].flag != 0;
	}
	return any || out->colours;
}

// What a savegame's numbers may be (a cycle's flag without its action would
// keep the next one from starting for the rest of the level).
static void AkyVMix01TakeCycles(const AkyVMix01ColourCycle* cycles, const AkyVMix01SunFade& fade) {
	akyvmix01_sun_fade = fade;
	if (akyvmix01_sun_fade.flag == 1 && !akyvmix01_sun_fade.running)
		akyvmix01_sun_fade.flag = 0;
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++) {
		akyvmix01_cycles[i] = cycles[i];
		if (akyvmix01_cycles[i].flag == 1 && !akyvmix01_cycles[i].running)
			akyvmix01_cycles[i].flag = 0;
		akyvmix01_cycles[i].phase = akyvmix01_cycles[i].phase ? 1 : 0;
	}
}

void NGAkyVMix01SetLightState(const NGAkyVMix01LightState* in) {
	akyvmix01_sun.active = (in->sun_flags & 1) != 0;
	akyvmix01_sun.running = (in->sun_flags & 2) != 0;
	akyvmix01_sun.moved = (in->sun_flags & 4) != 0;
	akyvmix01_sun_axis.active = (in->axis_flags & 1) != 0;
	akyvmix01_sun_axis.running = (in->axis_flags & 2) != 0;
	akyvmix01_sun_axis.direction = (uint8_t)(in->axis_flags >> 8);
	akyvmix01_sun_axis.speed = in->axis_speed;
	akyvmix01_sun_axis.step = in->axis_step;
	akyvmix01_sun_axis.target = in->axis_target;
	akyvmix01_sun.frames = in->sun_frames;
	akyvmix01_sun.dx = in->sun_speed[0];
	akyvmix01_sun.dy = in->sun_speed[1];
	akyvmix01_sun.dz = in->sun_speed[2];
	if (akyvmix01_sun.moved) {
		gfLensFlare.x = in->sun_pos[0];
		gfLensFlare.y = in->sun_pos[1];
		gfLensFlare.z = in->sun_pos[2];
	}
	for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
		akyvmix01_pulse[i].active = in->pulse_active[i] != 0;
		akyvmix01_pulse[i].item = in->pulse_item[i];
		akyvmix01_pulse[i].colour = in->pulse_colour[i] & 0xffffff;
	}
	AkyVMix01TakeCycles(in->cycles, in->fade);
	akyvmix01_sun_coloured = in->sun_coloured != 0;
	if (akyvmix01_sun_coloured) {
		gfLensFlareColour.r = (int8_t)(in->sun_colour >> 16);
		gfLensFlareColour.g = (int8_t)(in->sun_colour >> 8);
		gfLensFlareColour.b = (int8_t)in->sun_colour;
	}
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++)
		AkyVMix01TraceColour("restored (0x8473)", i);
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_LIGHTS: restored - sun flags %u frames %u speed (%d, %d, %d) at (%d, %d, %d); places",
		        (uint32_t)in->sun_flags, (uint32_t)akyvmix01_sun.frames, akyvmix01_sun.dx, akyvmix01_sun.dy,
		        akyvmix01_sun.dz, gfLensFlare.x, gfLensFlare.y, gfLensFlare.z);
		fprintf(stderr, " (524: flags %#x speed %u step %u target %d)", (uint32_t)in->axis_flags,
		        (uint32_t)akyvmix01_sun_axis.speed, (uint32_t)akyvmix01_sun_axis.step, akyvmix01_sun_axis.target);
		for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
			fprintf(stderr, " %d:%s item %d %06x", i + 1, akyvmix01_pulse[i].active ? "ON" : "off",
			        (int32_t)akyvmix01_pulse[i].item, akyvmix01_pulse[i].colour);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}
}

// --- the plugin's own form, for TRNG's chunk 0x8046 (log 1106) ---------------

void NGAkyVMix01GetPluginState(AkyVMix01PluginState* out) {
	memset(out, 0, sizeof(*out));
	out->all_walls_climbable = akyvmix01_all_walls_climbable;
	out->sun_active = akyvmix01_sun.active;
	out->sun_running = akyvmix01_sun.running;
	out->sun_frames = akyvmix01_sun.frames;
	out->sun_dx = akyvmix01_sun.dx;
	out->sun_dy = akyvmix01_sun.dy;
	out->sun_dz = akyvmix01_sun.dz;
	out->axis_active = akyvmix01_sun_axis.active;
	out->axis_running = akyvmix01_sun_axis.running;
	out->axis_direction = akyvmix01_sun_axis.direction;
	out->axis_speed = akyvmix01_sun_axis.speed;
	out->axis_step = akyvmix01_sun_axis.step;
	out->axis_target = akyvmix01_sun_axis.target;
	out->quake_running = akyvmix01_quake.running;
	out->quake_active = akyvmix01_quake.active;
	out->quake_stop_sound = akyvmix01_quake.stop_sound;
	out->quake_ended = akyvmix01_quake.ended;
	out->quake_intensity = akyvmix01_quake.intensity;
	out->quake_frames_left = akyvmix01_quake.frames_left;
	out->quake_sound_word = akyvmix01_quake.sound_word;
	out->quake_duration = akyvmix01_quake.duration;
	out->invulnerable_item = akyvmix01_invulnerable_item;
	out->infinite_ammo_item = akyvmix01_infinite_ammo_item;
	out->rage_mode = akyvmix01_mutant_rage.mode;
	out->rage_item = akyvmix01_mutant_rage.item;
	out->rage_time = akyvmix01_mutant_rage.time;
	out->rage_counter = akyvmix01_mutant_rage.counter;
	for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
		out->pulse_active[i] = akyvmix01_pulse[i].active;
		out->pulse_item[i] = akyvmix01_pulse[i].item;
		out->pulse_colour[i] = akyvmix01_pulse[i].colour;
	}
	out->fade = akyvmix01_sun_fade;
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++)
		out->cycles[i] = akyvmix01_cycles[i];
}

void NGAkyVMix01SetPluginState(const AkyVMix01PluginState* in) {
	akyvmix01_all_walls_climbable = in->all_walls_climbable;
	akyvmix01_sun.active = in->sun_active;
	akyvmix01_sun.running = in->sun_running;
	akyvmix01_sun.frames = in->sun_frames;
	akyvmix01_sun.dx = in->sun_dx;
	akyvmix01_sun.dy = in->sun_dy;
	akyvmix01_sun.dz = in->sun_dz;
	akyvmix01_sun_axis.active = in->axis_active;
	akyvmix01_sun_axis.running = in->axis_running;
	akyvmix01_sun_axis.direction = in->axis_direction;
	akyvmix01_sun_axis.speed = in->axis_speed;
	akyvmix01_sun_axis.step = in->axis_step;
	akyvmix01_sun_axis.target = in->axis_target;
	// The sun's place is the lens flare's, which the plugin's block carries whole (the reader
	// puts it back); `moved` only decides whether the old private chunk 0x8473 is written.
	NGAkyVMix01ResetEarthquake();
	akyvmix01_quake.running = in->quake_running;
	akyvmix01_quake.active = in->quake_active;
	akyvmix01_quake.stop_sound = in->quake_stop_sound;
	akyvmix01_quake.ended = in->quake_ended;
	akyvmix01_quake.type = in->quake_running ? 2 : 0;   // only a type-2 quake runs on
	akyvmix01_quake.intensity = in->quake_intensity;
	akyvmix01_quake.frames_left = in->quake_frames_left;
	akyvmix01_quake.sound_word = in->quake_sound_word;
	akyvmix01_quake.sound = in->quake_sound_word == 0xffff ? -1 : (int16_t)in->quake_sound_word;
	akyvmix01_quake.duration = in->quake_duration;
	akyvmix01_invulnerable_item = in->invulnerable_item;
	akyvmix01_infinite_ammo_item = in->infinite_ammo_item;
	akyvmix01_mutant_rage.mode = in->rage_mode;
	akyvmix01_mutant_rage.item = in->rage_mode ? in->rage_item : -1;
	akyvmix01_mutant_rage.time = in->rage_time;
	akyvmix01_mutant_rage.counter = in->rage_counter;
	akyvmix01_mutant_rage_traced_item = akyvmix01_mutant_rage.item;
	for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
		akyvmix01_pulse[i].active = in->pulse_active[i];
		akyvmix01_pulse[i].item = in->pulse_item[i];
		akyvmix01_pulse[i].colour = in->pulse_colour[i] & 0xffffff;
	}
	AkyVMix01TakeCycles(in->cycles, in->fade);
	for (int32_t i = 0; i < AKYVMIX01_COLOUR_CYCLES; i++)
		AkyVMix01TraceColour("restored", i);
}

// --- what of this file's state a savegame carries (chunk 0x8464, log 723) ----
//
// Review round 2, entry 7: the fly-cheat switch (flip 519), "all walls
// climbable" (529) and a running earthquake (538) are reset at every level load
// - a savegame load is a level load - and nothing put them back; AkyVMix02's
// checkpoint flags were never reset at all, so the narration at Monastery's
// book could not play twice in one session, New Game included.
void NGAkyVMix02ResetCheckpoints() {
	memset(checkpoint_reached, 0, sizeof(checkpoint_reached));
	sequence_active = false;
	sequence_checkpoint_id = 0;
	sequence_phase = SequencePhase::NARRATION;
	sequence_phase_frame = 0;
}

void NGAkyVMixGetSavedState(NGAkyVMixSavedState *out) {
	memset(out, 0, sizeof(*out));
	if (!akyvmix01_flycheat_enabled)
		out->flags |= 1;
	if (akyvmix01_all_walls_climbable)
		out->flags |= 2;
	if (akyvmix01_quake.running || akyvmix01_quake.stop_sound) {
		// 0x20 marks the form written since review round 2, entry 13: the
		// field that held the "start intensity" (no longer a thing) carries
		// the sound and whether it still has to be stopped.
		out->flags |= 0x20;
		if (akyvmix01_quake.running)
			out->flags |= 4;
		if (akyvmix01_quake.active)
			out->flags |= 0x10;
		out->quake_type = akyvmix01_quake.type;
		out->quake_intensity = akyvmix01_quake.intensity;
		out->quake_start_intensity = (akyvmix01_quake.sound & 0xffff) | (akyvmix01_quake.stop_sound ? 0x10000 : 0);
		out->quake_frames_left = akyvmix01_quake.frames_left;
	}
	for (int32_t i = 1; i < CHECKPOINT_COUNT && i < 16; i++) {
		if (checkpoint_reached[i])
			out->checkpoint_mask |= (uint16_t)(1 << i);
	}
	out->invulnerable_item = (int16_t)akyvmix01_invulnerable_item;
	out->infinite_ammo_item = (int16_t)akyvmix01_infinite_ammo_item;
}

void NGAkyVMixRestoreSavedState(const NGAkyVMixSavedState *in) {
	akyvmix01_flycheat_enabled = !(in->flags & 1);
	if (!akyvmix01_flycheat_enabled)
		akyvmix01_flycheat_switched = 2;
	if (in->flags & 0x40) {
		// Log 1106: written by a build that keeps AkyVMix01's walls, earthquake and enemies in
		// TRNG's chunk 0x8046, which the reader has met first (it is written before this one) -
		// this chunk's fields for them are empty and must not undo what that chunk restored.
		for (int32_t i = 1; i < CHECKPOINT_COUNT && i < 16; i++)
			checkpoint_reached[i] = (in->checkpoint_mask & (1 << i)) != 0;
		return;
	}
	akyvmix01_all_walls_climbable = (in->flags & 2) != 0;
	NGAkyVMix01ResetEarthquake();
	if (in->flags & (4 | 0x20)) {
		akyvmix01_quake.running = (in->flags & 4) != 0;
		akyvmix01_quake.type = in->quake_type;
		akyvmix01_quake.intensity = in->quake_intensity;
		akyvmix01_quake.frames_left = in->quake_frames_left;
		if (in->flags & 0x20) {
			akyvmix01_quake.active = (in->flags & 0x10) != 0;
			akyvmix01_quake.sound = (int16_t)(in->quake_start_intensity & 0xffff);
			akyvmix01_quake.stop_sound = (in->quake_start_intensity & 0x10000) != 0;
		} else {
#if T4P_LEGACY_SAVES
			// A save from before that: a running quake was an active one,
			// with a frames_left of 0 or less meaning "until stopped".
			akyvmix01_quake.active = true;
			if (akyvmix01_quake.frames_left <= 0)
				akyvmix01_quake.frames_left = -1;
#else
			T4POldSaveForm("AkyVMix01's earthquake in the form of before 2026-11-20");
#endif
		}
		// Log 1106: the plugin's words for TRNG's 0x8046, which this chunk never carried. The sound
		// is the one the 538 read; the record's seconds only the 538 itself reads again - an endless
		// quake had none, a timed one's are not recoverable (0).
		akyvmix01_quake.sound_word = akyvmix01_quake.sound < 0 ? 0xffff : (uint16_t)akyvmix01_quake.sound;
		akyvmix01_quake.duration = akyvmix01_quake.frames_left < 0 ? 0xffff : 0;
	}
	akyvmix01_invulnerable_item = in->invulnerable_item;
	akyvmix01_infinite_ammo_item = in->infinite_ammo_item;
	// A checkpoint that was reached stays reached; the narration that was
	// playing at the time of the save is not resumed.
	for (int32_t i = 1; i < CHECKPOINT_COUNT && i < 16; i++)
		checkpoint_reached[i] = (in->checkpoint_mask & (1 << i)) != 0;
}

// AkyVMix01 flipeffect 509, "Lara. (Weapons) Make Lara extract <&> weapon
// immediately" (handler 0x10002596). See trng_akyvmix.h for the derivation;
// this is a line-for-line transcription of one of its six identical cases.
// Every exit path reports itself: this trigger has four of them and three are
// silent no-ops, so "nothing happened" has to say WHICH nothing.
static void NGAkyVMix01TraceExtractWeapon(int16_t weapon, const char *what) {
	if (!T4P_GETENV("T4P_DEBUG_AKYVMIX"))
		return;

	fprintf(stderr, "AKYVMIX01_FLIP509: gc=%u weapon=%d -> %s (gun_type=%d request=%d last=%d status=%d)\n",
	        (uint32_t)GlobalCounter, (int32_t)weapon, what, (int32_t)lara.gun_type,
	        (int32_t)lara.request_gun_type, (int32_t)lara.last_gun_type, (int32_t)lara.gun_status);
	fflush(stderr);
}

static bool NGAkyVMix01ExtractWeapon(int16_t weapon) {
	// <&> is the weapon number itself: the .trg's list is Pistols, Revolver,
	// Uzis, Shotgun, Grenade gun, Crossbow - the same 1..6 order as tomb4's
	// WEAPON_ enum. Each case also names the inventory item to gate on, and all
	// six match our own slot numbers exactly (349/366/351/353/361/356).
	static const struct {
		int32_t weapon;
		int32_t inventory_item;
	} weapons[] = {
		{ WEAPON_PISTOLS,  PISTOLS_ITEM },
		{ WEAPON_REVOLVER, SIXSHOOTER_ITEM },
		{ WEAPON_UZI,      UZI_ITEM },
		{ WEAPON_SHOTGUN,  SHOTGUN_ITEM },
		{ WEAPON_GRENADE,  GRENADE_GUN_ITEM },
		{ WEAPON_CROSSBOW, CROSSBOW_ITEM },
	};

	if (weapon < 1 || weapon > (int16_t)(sizeof(weapons) / sizeof(weapons[0]))) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix01 flipeffect 509: unknown weapon %d", (int32_t)weapon);
		return false;
	}

	const int32_t requested = weapons[weapon - 1].weapon;
	const int32_t inventory_item = weapons[weapon - 1].inventory_item;

	// The plugin runs stock condition 2 first: no weapon, no effect. Its own
	// notes say the same ("no effect if the required weapon is ... not in the
	// inventory").
	// Condition 2 is TRNG's inventory routine: a weapon is the PRESENT bit of
	// its byte, not the byte (log 759 - a weapon taken away keeps its
	// ammunition-type bits, which read as "there" through the old helper).
	if (NGInventoryItemOp(inventory_item, NG_INV_OP_GET, 0) == 0) {
		NGAkyVMix01TraceExtractWeapon(weapon, "not in the inventory");
		return true;
	}

	// This is the whole trigger: asking for the weapon. `LaraGun` draws
	// whatever `request_gun_type` names as soon as her hands are free, and
	// holsters or drops what is in them first - which is exactly the behaviour
	// the .trg promises, done by the engine rather than by the plugin.
	lara.request_gun_type = (int16_t)requested;

	// Stock condition 35 with the same argument: already holding it, nothing
	// left to do.
	if (NGIsLaraHolding(weapon)) {
		NGAkyVMix01TraceExtractWeapon(weapon, "already in her hands");
		return true;
	}

	// ...and then stock flipeffect 53, a ONE-FRAME simulated Draw key, but
	// ONLY when `last_gun_type` already names this weapon.
	//
	// That guard looks arbitrary until you read `LaraGun`: with empty hands the
	// Draw key does `lara.request_gun_type = lara.last_gun_type`, so pressing
	// it when the two disagree would immediately overwrite the request this
	// trigger just made. Where they agree the request alone changes nothing
	// (`request_gun_type != gun_type` is what normally starts the draw, and
	// here it may already be equal), so the key press is what gets her moving.
	// Two halves of one mechanism, each covering the case the other cannot.
	if (lara.last_gun_type != (int16_t)requested) {
		NGAkyVMix01TraceExtractWeapon(weapon, "requested only (Draw would clobber it)");
		return true;
	}

	keyboard_simulate_receivement_of_keyboard_command(10, 0);   // NG_INPUT_CODES[10] = IN_DRAW
	NGAkyVMix01TraceExtractWeapon(weapon, "requested + simulated Draw");
	return true;
}

// Flipeffects 542 and 543. Both read a PARAM_OBJECT_ADDITIONAL record: word 1
// the enemy's NGLE id, word 2 a percentage (542 only), word 3 the mode - 3
// starts, 4 stops.
//
// 542, start: the enemy becomes THE invulnerable one (see
// NGAkyVMix01UpdateInvulnerableEnemy). Stop: nobody is, and the enemy named
// gets the given percentage of its slot's hit points - without it the enemy
// would come out of the protection with one point left.
//
// 543: sets / clears the item's poisoned flag, each only on a creature that is
// alive (TRNG condition 14, (E) 2) and only when it changes something.
extern bool NGIsCreatureActive(int16_t item_num); // trng_condition.cpp
static bool NGAkyVMix01EnemyStateFlipEffect(uint16_t flip_number, int16_t timer) {
	const AkyVMix01ParamRecord* record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)timer);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no PARAM_OBJECT_ADDITIONAL record %d in this level", flip_number, (int32_t)timer);
		return true;
	}

	const int32_t ngle_id = record->words[1];
	const int32_t percent = (int16_t)record->words[2];
	const int32_t mode = record->words[3];
	const int32_t item_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	// An id the level does not define (log 1133): the plugin (542 at
	// 0x10004c32, 543 beside it) hands TRNG's -1 to the SDK's Get(GET_ITEM),
	// which logs an error and leaves GET.pItem NULL; the handler does not test
	// the result and reads the item's slot through NULL - a crash. No installed
	// game runs such a record (Cleopatra level 2's are in Organizer 5's groups,
	// which nothing enables), so the port refuses with this line instead.
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: record %d names moveable id %d, which this level does not define",
		      flip_number, (int32_t)timer, ngle_id);
		return true;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_ENEMY_INVULNERABLE) {
		if (mode == 3) {
			akyvmix01_invulnerable_item = item_index;
		} else if (mode == 4) {
			akyvmix01_invulnerable_item = -1;
			item->hit_points = (int16_t)(objects[item->object_number].hit_points * percent / 100);
		}
	} else {
		if (mode == 3 && NGIsCreatureActive((int16_t)item_index) && !item->poisoned) {
			item->poisoned = 1;
		} else if (mode == 4 && NGIsCreatureActive((int16_t)item_index) && item->poisoned) {
			item->poisoned = 0;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP%u: gc=%u record %d moveable %d (item %d) mode %d percent %d -> hp %d poisoned %d invulnerable item %d\n",
		        flip_number, (uint32_t)GlobalCounter, (int32_t)timer, ngle_id, item_index, mode, percent,
		        (int32_t)item->hit_points, (int32_t)item->poisoned, akyvmix01_invulnerable_item);
		fflush(stderr);
	}

	return true;
}

// Flipeffect 548 (log 934) - "Enemy. Set the ammo amount of <&> Baddy_1 or
// Baddy_2 to the required bullets" (handler 0x10005075 in the build every
// Beyond the Basics game ships, md5 60237a01). <&> names a
// PARAM_OBJECT_ADDITIONAL record: word 1 the Baddy's NGLE id, word 2 a number
// of bullets, word 3 the operation - 5 set, 6 add, 7 subtract, 10 infinite.
// The bullets are the engine's own count, item_flags[2] (24 for a Baddy_1, 0
// for a Baddy_2 without OCB 10, + 24 for an Uzi clip he picks up; one off per
// shot of a round of seven).
//
//   * Any other slot than BADDY_1 / BADDY_2: nothing.
//   * Infinite: this Baddy becomes THE one (see
//     NGAkyVMix01UpdateInfiniteAmmoBaddy) - a second "infinite" takes it from
//     the first.
//   * While a Baddy is the infinite one, an add or subtract on him does
//     nothing; a SET ends it and sets the count. The other Baddies are
//     counted as ever.
//   * Set: a negative number (IGNORE) becomes 32767. Add: stops at 32767 (no
//     floor for a negative amount - the DLL has none). Subtract: stops at 0.
static bool NGAkyVMix01BaddyAmmoFlipEffect(int16_t timer) {
	const AkyVMix01ParamRecord* record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)timer);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 548: no PARAM_OBJECT_ADDITIONAL record %d in this level", (int32_t)timer);
		return true;
	}

	const int32_t ngle_id = record->words[1];
	const int16_t amount = (int16_t)record->words[2];
	const int32_t operation = record->words[3];
	const int32_t item_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 548: record %d names moveable id %d, which this level does not define",
		      (int32_t)timer, ngle_id);
		return true;
	}

	const int16_t before = item->item_flags[2];
	const char* what = "nothing (not a Baddy_1 / Baddy_2)";

	if (item->object_number == BADDY_1 || item->object_number == BADDY_2) {
		bool perform = true;
		bool infinite_ended = false;

		if (operation == 10) {
			akyvmix01_infinite_ammo_item = item_index;
			perform = false;
			what = "infinite";
		} else if (akyvmix01_infinite_ammo_item == item_index) {
			if (operation == 5) {
				akyvmix01_infinite_ammo_item = -1;
				infinite_ended = true;
				what = "set, infinite ended";
			} else {
				perform = false;
				what = "nothing (he has infinite ammunition)";
			}
		}

		if (perform) {
			if (operation == 5) {
				item->item_flags[2] = amount < 0 ? 0x7fff : amount;
				if (!infinite_ended)
					what = "set";
			} else if (operation == 6) {
				if ((int32_t)item->item_flags[2] + amount > 0x7fff)
					item->item_flags[2] = 0x7fff;
				else
					item->item_flags[2] = (int16_t)(item->item_flags[2] + amount);
				what = "add";
			} else if (operation == 7) {
				if ((int32_t)item->item_flags[2] - amount < 0)
					item->item_flags[2] = 0;
				else
					item->item_flags[2] = (int16_t)(item->item_flags[2] - amount);
				what = "subtract";
			} else {
				what = "nothing (operation not 5, 6, 7 or 10)";
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP548: gc=%u record %d moveable %d (item %d, slot %d) operation %d amount %d: %s - bullets %d -> %d, infinite item %d\n",
		        (uint32_t)GlobalCounter, (int32_t)timer, ngle_id, item_index, (int32_t)item->object_number, operation,
		        (int32_t)amount, what, (int32_t)before, (int32_t)item->item_flags[2], akyvmix01_infinite_ammo_item);
		fflush(stderr);
	}

	return true;
}

// Flipeffect 554 (log 935) - "Enemy. Start/stop <&> Mutant performing the
// harmless rage for the required time" (handler 0x1000566d in the build every
// Beyond the Basics game ships, md5 60237a01). <&> names a
// PARAM_OBJECT_ADDITIONAL record: word 1 the mutant's NGLE id, word 2 a time
// in seconds (IGNORE = for ever). See akyvmix01_mutant_rage for what the
// engine counts.
//
//   * CORRECTED (a slip of the plugin's,
//     a deliberate change): the DLL stores the record's time
//     (0x10022555, what mode 2's counter runs against) BEFORE it looks at the
//     slot, for every step - one that names another mutant, an object that is
//     no mutant, or IGNORE on the mutant held for a time (a step its own
//     branches answer with "nothing"). Each of those changed how long the
//     held mutant is held, or left the mode standing with nothing held. Here
//     the time is stored only where the step is about the timed hold: when it
//     starts one, and when the mutant held for a time is given another time
//     above 20 seconds.
//   * Any other slot than MUTANT: nothing more.
//   * No mutant held yet: IGNORE makes this one the one held for ever, a time
//     above 20 the one held for that time.
//   * A time of 0..20 (on the held mutant in mode 2, on any other mutant, or
//     with none held): the engine's count is set to (20 - time) x 30, so the
//     engine's own counting leaves him that many seconds. On the mutant held
//     in mode 2 this also ends the holding.
//   * The mutant held for ever: only a time of 0 ends it (the count becomes
//     600, he notices Lara at once); any other time does nothing.
//   * While one mutant is held, IGNORE or a time above 20 for another does
//     nothing: one at a time.
static bool NGAkyVMix01MutantRageFlipEffect(int16_t timer) {
	const AkyVMix01ParamRecord* record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)timer);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 554: no PARAM_OBJECT_ADDITIONAL record %d in this level", (int32_t)timer);
		return true;
	}

	const int32_t ngle_id = record->words[1];
	const int16_t time = (int16_t)record->words[2];
	const int32_t item_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;

	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 554: record %d names moveable id %d, which this level does not define",
		      (int32_t)timer, ngle_id);
		return true;
	}

	const int16_t before = item->item_flags[2];
	const int32_t mode_before = akyvmix01_mutant_rage.mode;

	if (item->object_number == MUTANT) {
		akyvmix01_mutant_rage_traced_item = item_index;
		// (20 - time) x 30 in the DLL's 16-bit arithmetic.
		const int16_t count = (int16_t)((int16_t)(20 - time) * 30);
		bool set_count;

		if (akyvmix01_mutant_rage.mode == 0) {
			if (time == -1) {
				akyvmix01_mutant_rage.mode = 1;
				akyvmix01_mutant_rage.item = item_index;
				set_count = false;
			} else if (time > 20) {
				akyvmix01_mutant_rage.counter = 0;
				akyvmix01_mutant_rage.mode = 2;
				akyvmix01_mutant_rage.item = item_index;
				akyvmix01_mutant_rage.time = time;
				set_count = false;
			} else {
				set_count = true;
			}
		} else {
			set_count = akyvmix01_mutant_rage.item != item_index && time <= 20 && time != -1;
			// "Set another time" for the mutant held for a time: the DLL's
			// only effect of this step, kept.
			if (akyvmix01_mutant_rage.mode == 2 && akyvmix01_mutant_rage.item == item_index && time > 20)
				akyvmix01_mutant_rage.time = time;
		}

		if (set_count)
			item->item_flags[2] = count;

		if (akyvmix01_mutant_rage.mode == 1) {
			if (time == 0 && akyvmix01_mutant_rage.item == item_index) {
				akyvmix01_mutant_rage.mode = 0;
				item->item_flags[2] = 600;
			}
		} else if (akyvmix01_mutant_rage.mode == 2) {
			if (time <= 20 && time != -1 && akyvmix01_mutant_rage.item == item_index) {
				item->item_flags[2] = count;
				akyvmix01_mutant_rage.counter = 0;
				akyvmix01_mutant_rage.mode = 0;
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP554: gc=%u record %d moveable %d (item %d, slot %d) time %d: count %d -> %d, mode %d -> %d, held item %d, counter %d of %d s\n",
		        (uint32_t)GlobalCounter, (int32_t)timer, ngle_id, item_index, (int32_t)item->object_number, (int32_t)time,
		        (int32_t)before, (int32_t)item->item_flags[2], mode_before, akyvmix01_mutant_rage.mode,
		        akyvmix01_mutant_rage.item, akyvmix01_mutant_rage.counter, (int32_t)akyvmix01_mutant_rage.time);
		fflush(stderr);
	}

	return true;
}

// Flipeffect 533 (log 888) - "Lara. (Holds) Make Lara get in/on jeep or
// motorbike in <&> way (just after leveljump/cutscene end)"; the plugin's own
// help: "No getting in/on animation being performed ever ... recommended only
// for cutscene/level starts/ends". <&> names a PARAM_GET_VEHICLE record, the
// same category as flipeffect 532's. Handler 0x10003e09 (the one build every
// installed game ships):
//
//     record = Get(GET_MY_PARAMETER_COMMAND, 8, <&>)    ; no test that one exists
//     slot = field 2, vehicle = field 3 (an NGLE id), ocb = field 4
//     lara.vehicle = the vehicle's item index           ; no test that it is one
//     sit = 18 on a MOTORBIKE, 14 on a JEEP, 0 on anything else
//     Lara: anim = objects[slot].anim_index + sit, its first frame
//     action 60 on the vehicle ("save the coordinates and facing in savegame")
//     flipeffect 79 with ocb                            ; see below
//
// 18 and 14 are the idle sit BikeStart (exe 0x4696B0) / JeepStart (0x466120)
// pick - the exe's own seat for Lara arriving at a level on a vehicle. The
// plugin stops at the animation: Lara's state number, her hands, her fall and
// her room stay as they were. Her POSITION follows on the next frame, when the
// vehicle's control (called through lara.vehicle) puts her on it; her ROOM
// only when the vehicle drives into another one - until then she can be
// listed in a room the camera does not draw. The port's ruling:
// she is seated fully, as the engine seats her (BikeStart / JeepStart, at the
// vehicle, in its room, not falling, above water), and whatever is in her
// hands goes at once - a weapon back to its holster or her back, a flare or a
// burning torch dropped (both vehicles' own get-in drops a flare; a drawn
// weapon makes their get-in refuse).
//
// Kept as the plugin has it: the ANIMATION comes from the record's slot. When
// that slot is not this vehicle's rider set, the vehicle's control finds her
// outside it on the next frame and puts her off (the guard of log 762, with a
// log line) - the original would ride on in a foreign animation.
//
// The OCB: `movzx eax, word [ocb]; cmp eax, -1` can never be equal, so the
// plugin's "skip IGNORE" test never holds and an empty field runs flipeffect
// 79 with 0xffff - OCB 255 in way 255. Skipped here, as the test means (532
// has the same test, and the port's 532 has always skipped). The word goes to
// flipeffect 79 whole, the high byte its (E), as the plugin's service call
// passes it. 79 moves Lara alone and initialises the camera where it put her;
// she is then put back on the vehicle, in its room (the vehicle's control
// would move her back on the next frame, but leave her in 79's room).
//
// Refused with a log line where the plugin would go on regardless: no record,
// an id this level does not have, a moveable that is not a motorbike or a
// jeep (the trigger's name says "jeep or motorbike"), a slot with no
// animation at that offset.
static void AkyVMix01EmptyLarasHands() {
	if (lara.gun_type == WEAPON_FLARE) {
		// BikeCollision / JeepCollision, as they mount.
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
		lara.flare_age = 0;
		lara.gun_status = LG_NO_ARMS;
	} else if (lara.gun_type == WEAPON_TORCH) {
		// DoFlameTorch's "dropping it": the hand at frame 36 (CreateFlare
		// reads LitTorch, so it is cleared after), the rest at frame 41.
		lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
		CreateFlare(BURNING_TORCH_ITEM, 0);
		lara.flare_control_left = 0;
		lara.LitTorch = 0;
		lara.left_arm.lock = 0;
		lara.last_gun_type = WEAPON_NONE;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
		lara.gun_status = LG_NO_ARMS;
	} else if (lara.gun_type >= WEAPON_PISTOLS && lara.gun_type <= WEAPON_CROSSBOW &&
	           (lara.gun_status == LG_DRAW_GUNS || lara.gun_status == LG_UNDRAW_GUNS || lara.gun_status == LG_READY)) {
		// Where the end of an undraw leaves her (undraw_pistols /
		// undraw_shotgun), whatever frame of a draw or an undraw she was in.
		if (lara.gun_type == WEAPON_PISTOLS || lara.gun_type == WEAPON_UZI || lara.gun_type == WEAPON_REVOLVER) {
			undraw_pistol_mesh_left(lara.gun_type);
			undraw_pistol_mesh_right(lara.gun_type);
		} else {
			undraw_shotgun_meshes(lara.gun_type);
		}
		if (lara.weapon_item != NO_ITEM) {
			KillItem(lara.weapon_item);
			lara.weapon_item = NO_ITEM;
		}
		// A weapon switch under way is dropped with it: she gets off with
		// empty hands, not into a draw.
		lara.request_gun_type = lara.gun_type;
		lara.gun_status = LG_NO_ARMS;
		lara.target = NULL;
		lara.left_arm.lock = 0;
		lara.right_arm.lock = 0;
		lara.left_arm.frame_number = 0;
		lara.right_arm.frame_number = 0;
	}
}

static void AkyVMix01PutLaraOnVehicle(int16_t vehicle_index) {
	ITEM_INFO* vehicle = &items[vehicle_index];
	lara_item->pos.x_pos = vehicle->pos.x_pos;
	lara_item->pos.y_pos = vehicle->pos.y_pos;
	lara_item->pos.z_pos = vehicle->pos.z_pos;
	lara_item->pos.x_rot = vehicle->pos.x_rot;
	lara_item->pos.y_rot = vehicle->pos.y_rot;
	lara_item->pos.z_rot = vehicle->pos.z_rot;
	if (lara_item->room_number != vehicle->room_number)
		ItemNewRoom(lara.item_number, vehicle->room_number);
}

static bool NGAkyVMix01GetOnVehicle(uint16_t record_id) {
	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_GET_VEHICLE, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect 533: no Parameters=PARAM_GET_VEHICLE record with id %d on this level - nothing done",
		      (int32_t)record_id);
		return true;
	}
	const int32_t anim_slot = (int16_t)record->words[2];
	const int32_t ngle_id = record->words[3];
	const uint16_t start_pos_ocb = record->words[4];

	const int32_t vehicle_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* vehicle = vehicle_index >= 0 ? T4PlusGetItemInfoForID(vehicle_index) : NULL;
	if (!vehicle) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 533: record %d names moveable id %d, which this level does not define - nothing done",
		      (int32_t)record_id, ngle_id);
		return true;
	}
	const bool bike = vehicle->object_number == T4PlusGetMotorbikeSlotID();
	const bool jeep = vehicle->object_number == T4PlusGetJeepSlotID();
	if ((!bike && !jeep) || !vehicle->data) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 533: record %d names item %d (slot %d), which is not a motorbike or a jeep - nothing done",
		      (int32_t)record_id, vehicle_index, (int32_t)vehicle->object_number);
		return true;
	}
	const int32_t sit = bike ? 18 : 14;
	if (anim_slot < 0 || anim_slot >= NUMBER_OBJECTS || T4PlusObjectAnimCount(anim_slot) <= sit) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 533: record %d names slot %d for Lara's animations, which has no animation %d - nothing done",
		      (int32_t)record_id, anim_slot, sit);
		return true;
	}
	const int32_t rider_slot = bike ? T4PlusGetMotorbikeExtraSlotID() : T4PlusGetJeepExtraSlotID();
	if (anim_slot != rider_slot) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 533: record %d names slot %d for Lara's animations; this level's %s rides on slot %d",
		      (int32_t)record_id, anim_slot, bike ? "motorbike" : "jeep", rider_slot);
	}

	const int32_t had_gun_type = lara.gun_type;
	const int32_t had_gun_status = lara.gun_status;

	// T4P_DEBUG_AKYVMIX01_533_DLL=1 - the plugin's own body, for an A/B: the
	// vehicle, the animation and its first frame, action 60, flipeffect 79 with
	// whatever the OCB field holds (0xffff too). The refusals above stay.
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX01_533_DLL")) {
		lara.vehicle = (int16_t)vehicle_index;
		lara_item->anim_number = (int16_t)(objects[anim_slot].anim_index + sit);
		lara_item->frame_number = anims[lara_item->anim_number].frame_base;
		NGPerformTRNGAction((uint16_t)ENEMY_SAVE_THE_COORDINATES_AND_FACING_OF_X_MOVEABLE_IN_SAVEGAME, (uint16_t)vehicle_index, 0);
		NGPerformTRNGFlipEffect(79, (int16_t)start_pos_ocb, 0);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_FLIP533: GlobalCounter=%u record id %d: AS THE DLL - lara.vehicle %d, anim %d, state %d, room %d at (%d,%d,%d), gun status %d\n",
			        (uint32_t)GlobalCounter, (int32_t)record_id, vehicle_index, (int32_t)lara_item->anim_number,
			        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->room_number,
			        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, (int32_t)lara.gun_status);
			fflush(stderr);
		}
		return true;
	}

	AkyVMix01EmptyLarasHands();

	lara.vehicle = (int16_t)vehicle_index;
	if (bike)
		BikeStart(vehicle, lara_item);
	else
		JeepStart(vehicle, lara_item);
	lara_item->anim_number = (int16_t)(objects[anim_slot].anim_index + sit);
	lara_item->frame_number = anims[lara_item->anim_number].frame_base;
	lara_item->gravity_status = 0;
	lara_item->fallspeed = 0;
	lara_item->speed = 0;
	lara.water_status = LW_ABOVE_WATER;
	lara.head_x_rot = 0;
	lara.head_y_rot = 0;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;
	AkyVMix01PutLaraOnVehicle((int16_t)vehicle_index);

	NGPerformTRNGAction((uint16_t)ENEMY_SAVE_THE_COORDINATES_AND_FACING_OF_X_MOVEABLE_IN_SAVEGAME, (uint16_t)vehicle_index, 0);

	if (start_pos_ocb != 0xffff) {
		NGPerformTRNGFlipEffect(79, (int16_t)start_pos_ocb, 0);
		AkyVMix01PutLaraOnVehicle((int16_t)vehicle_index);
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP533: GlobalCounter=%u record id %d: Lara on %s item %d (room %d) at (%d,%d,%d), "
		        "anim %d (slot %d + %d) state %d, hands: gun_type %d status %d -> %d status %d (holster %d, back gun %d, request %d), ocb %d\n",
		        (uint32_t)GlobalCounter, (int32_t)record_id, bike ? "motorbike" : "jeep", vehicle_index,
		        (int32_t)lara_item->room_number, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		        (int32_t)lara_item->anim_number, anim_slot, sit, (int32_t)lara_item->current_anim_state,
		        had_gun_type, had_gun_status, (int32_t)lara.gun_type, (int32_t)lara.gun_status,
		        (int32_t)lara.holster, (int32_t)lara.back_gun, (int32_t)lara.request_gun_type,
		        start_pos_ocb == 0xffff ? -1 : (int32_t)start_pos_ocb);
		fflush(stderr);
	}
	return true;
}

// Flipeffects 500 / 501 (log 926): an amount written straight into Lara's
// inventory counter. 500 writes -1, the engine's "unlimited". 501 writes the
// level's big number (E): at most 32767, and for the two shotgun counters -
// which the engine keeps in sixths of a shell - six times the number, 32766
// when it is above 5461.
static bool NGAkyVMix01SetItemAmount(uint16_t flip_number, int16_t item, int16_t big_number_index) {
	if (item < AKYVMIX01_ITEM_MEMORY_FIRST || item > AKYVMIX01_ITEM_MEMORY_LAST) {
		// The plugin writes a word through whatever entry of the zone the
		// number names; its editor list offers these fourteen only.
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %d: %d is not one of the inventory counters 58..71 - nothing done",
		      (int32_t)flip_number, (int32_t)item);
		return true;
	}

	int32_t amount = -1;
	if (flip_number == AKYVMIX01_FLIPEFFECT_BIG_ITEM_AMOUNT) {
		const int32_t index = big_number_index & 0xff;
		const int32_t number = (index < MAX_NG_BIG_NUMBERS) ? (int32_t)current_big_numbers[index].big_number : 0;
		if (item == AKYVMIX01_ITEM_MEMORY_SHOTGUN1 || item == AKYVMIX01_ITEM_MEMORY_SHOTGUN2) {
			amount = (number > 0x1555) ? 0x7ffe : number * 6;
		} else {
			amount = (number > 0x7fff) ? 0x7fff : number;
		}
	}
	NGNumericSetSavegameValue((uint32_t)item, amount);
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP%d: GlobalCounter=%u inventory counter %d set to %d\n",
		        (int32_t)flip_number, (uint32_t)GlobalCounter, (int32_t)item, amount);
		fflush(stderr);
	}
	return true;
}

// A ColorRGB= id as the plugin packs it for an item's light (0x10006cb5: the
// three bytes of Get(GET_COLOR_RGB, id, 0) turned round): 0xRRGGBB. An id the
// level does not define is black.
static uint32_t AkyVMix01ColorRGB(uint16_t id) {
	if (id >= MAX_NG_COLOR_RGB) {
		return 0;
	}
	const NG_COLOR_RGB& c = current_color_rgbs[id];
	return ((uint32_t)(c.r & 0xff) << 16) | ((uint32_t)(c.g & 0xff) << 8) | (uint32_t)(c.b & 0xff);
}

// Flipeffect 565 (log 926). The record's third field is the PLACE 1..5 the
// object and its colour are put into; 4 is at the same time "stop": after the
// write, every place that holds this object is switched off - so place 4 never
// stays on, and a record with 4 ends the pulse of its object wherever it runs.
static bool NGAkyVMix01PulsingColour(uint16_t record_id) {
	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect 565: no Parameters=PARAM_OBJECT_ADDITIONAL record with id %d on this level - nothing done",
		      (int32_t)record_id);
		return true;
	}

	const int16_t item = (int16_t)NGScriptItemIndex(record->words[1]);
	const int32_t place = (int16_t)record->words[3];
	if (place >= 1 && place <= AKYVMIX01_PULSE_SLOTS) {
		AkyVMix01PulseSlot& slot = akyvmix01_pulse[place - 1];
		slot.active = true;
		slot.item = item;
		slot.colour = AkyVMix01ColorRGB(record->words[2]);
	}
	if (place == 4) {
		for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
			if (akyvmix01_pulse[i].item == item) {
				akyvmix01_pulse[i].active = false;
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP565: GlobalCounter=%u record %d: object %d (item %d) colour id %d place %d ->",
		        (uint32_t)GlobalCounter, (int32_t)record_id, (int32_t)record->words[1], (int32_t)item,
		        (int32_t)record->words[2], place);
		for (int32_t i = 0; i < AKYVMIX01_PULSE_SLOTS; i++) {
			fprintf(stderr, " %d:%s item %d %06x", i + 1, akyvmix01_pulse[i].active ? "ON" : "off",
			        (int32_t)akyvmix01_pulse[i].item, akyvmix01_pulse[i].colour);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return true;
}

// Flipeffect 524 (log 1266), handler 0x10003130. <&> is one byte, (E) the direction.
//
//   * "Immediate stop" is the pair <&> 255, (E) 7: the flag, the speed and the
//     target go to 0, the running action moves the sun once more and ends. 255
//     with another direction does nothing. 7 with a RECORD is no stop: while a
//     move is on it is refused as any other start, and otherwise it starts a move
//     in the direction and to the target the last one left (none yet: the sun
//     stands, and the move is "on" until it is stopped).
//   * Nothing starts while a move of 524 or of 531 is on.
//   * The target is the record's second number x 100, signed; IGNORE is the end
//     of the world the plugin's list names: X and Z 0 and 256000, up -128000,
//     down 0. The speed is read without a sign.
static bool NGAkyVMix01MoveSunAxis(uint16_t record_id, uint16_t direction) {
	if (record_id == AKYVMIX01_SUN_AXIS_STOP_RECORD) {
		if (direction == AKYVMIX01_SUN_AXIS_STOP_DIRECTION) {
			akyvmix01_sun_axis.active = false;
			akyvmix01_sun_axis.speed = 0;
			akyvmix01_sun_axis.target = 0;
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX01_SUNAXIS: GlobalCounter=%u immediate stop\n", (uint32_t)GlobalCounter);
				fflush(stderr);
			}
		}
		return true;
	}

	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_SPEED_PARAMETER, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect 524: no Parameters=PARAM_SPEED_PARAMETER record with id %d on this level - nothing done",
		      (int32_t)record_id);
		return true;
	}
	if (akyvmix01_sun_axis.active || akyvmix01_sun.active) {
		return true;
	}

	const int16_t target = (int16_t)record->words[2];
	static const int32_t ends[7] = {0, 0, 256000, -128000, 0, 256000, 0};
	if (direction >= 1 && direction <= 6) {
		akyvmix01_sun_axis.direction = (uint8_t)direction;
		akyvmix01_sun_axis.target = target == -1 ? ends[direction] : (int32_t)target * 100;
	}
	akyvmix01_sun_axis.speed = record->words[1];
	akyvmix01_sun_axis.step = record->words[1];
	// CORRECTED, as 531's below: the plugin makes a NEW action here. Were the next
	// move started in the one frame between an arrival and the old action's last
	// tick - what a script that waits for the sun to stand still does - the old
	// action would find the flag set again and run on beside the new one, the sun
	// moving by both steps. Here the one action is restarted.
	akyvmix01_sun_axis.active = true;
	akyvmix01_sun_axis.running = true;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_SUNAXIS: GlobalCounter=%u record %d direction %d: %u a frame to %d (direction kept %d), sun at (%d, %d, %d)\n",
		        (uint32_t)GlobalCounter, (int32_t)record_id, (int32_t)direction, (uint32_t)akyvmix01_sun_axis.step,
		        akyvmix01_sun_axis.target, (int32_t)akyvmix01_sun_axis.direction, gfLensFlare.x, gfLensFlare.y, gfLensFlare.z);
		fflush(stderr);
	}
	return true;
}

// Flipeffects 520 / 521 / 522 (log 1267): the horizon, its colour addition and
// the lens flare, bits 4, 0x200 and 0x800 of the exe's level flags; <&> 1 on, 2
// off. The plugin's list says of 521 "Enable (also enabling horizon)": its code
// (0x10002f6b) sets the one bit, and the exe draws no horizon without the other.
static bool NGAkyVMix01LevelFlag(uint16_t flip_number, uint16_t flag, int32_t way) {
	if (way == 1)
		gfLevelFlags |= flag;
	else if (way == 2)
		gfLevelFlags &= (uint16_t)~flag;
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP%d: GlobalCounter=%u way %d -> level flags %#06x\n", (int32_t)flip_number,
		        (uint32_t)GlobalCounter, way, (uint32_t)gfLevelFlags);
		fflush(stderr);
	}
	return true;
}

// Flipeffect 523 (log 1267), handler 0x10003039: the sun's place and colour at
// once. A change or a pulse of the colour that is running paints over the colour.
static bool NGAkyVMix01SetLensFlare(uint16_t record_id) {
	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_LENS_FLARE, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect 523: no Parameters=PARAM_LENS_FLARE record with id %d on this level - nothing done",
		      (int32_t)record_id);
		return true;
	}
	int32_t* const place[3] = {(int32_t*)&gfLensFlare.x, (int32_t*)&gfLensFlare.y, (int32_t*)&gfLensFlare.z};
	for (int32_t i = 0; i < 3; i++) {
		if (record->words[1 + i] != 0xffff) {
			*place[i] = (int32_t)(int16_t)record->words[1 + i] * 100;
			akyvmix01_sun.moved = true;
		}
	}
	if (record->words[4] != 0xffff) {
		const uint32_t colour = AkyVMix01ColorRGB(record->words[4]);
		AkyVMix01SetCycleColour(AKYVMIX01_CYCLE_SUN, (uint8_t)(colour >> 16), (uint8_t)(colour >> 8), (uint8_t)colour);
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP523: GlobalCounter=%u record %d: sun at (%d, %d, %d), colour %06x\n",
		        (uint32_t)GlobalCounter, (int32_t)record_id, gfLensFlare.x, gfLensFlare.y, gfLensFlare.z,
		        AkyVMix01Packed(gfLensFlareColour));
		fflush(stderr);
	}
	return true;
}

static void AkyVMix01StartColours(int32_t which, uint16_t color_rgb_id) {
	AkyVMix01ColourCycle& c = akyvmix01_cycles[which];
	const uint32_t now = AkyVMix01Packed(AkyVMix01CycleColour(which));
	const uint32_t to = AkyVMix01ColorRGB(color_rgb_id);
	for (int32_t i = 0; i < 3; i++) {
		c.from[i] = (uint8_t)(now >> (16 - 8 * i));
		c.to[i] = (uint8_t)(to >> (16 - 8 * i));
		c.now[i] = (int16_t)(c.from[i] * 100);
	}
}

// Flipeffect 525 (log 1267), handler 0x100032d1: <&> a ColorRGB= id, (E) the
// seconds. Nothing while it or the sun's pulse runs.
static bool NGAkyVMix01FadeSun(uint16_t color_rgb_id, uint16_t seconds) {
	AkyVMix01ColourCycle& c = akyvmix01_cycles[AKYVMIX01_CYCLE_SUN];
	if (akyvmix01_sun_fade.flag != 0 || c.flag != 0)
		return true;
	AkyVMix01StartColours(AKYVMIX01_CYCLE_SUN, color_rgb_id);
	akyvmix01_sun_fade.flag = 1;
	akyvmix01_sun_fade.running = true;
	akyvmix01_sun_fade.frames = (uint16_t)(seconds * 30);
	akyvmix01_sun_fade.counter = akyvmix01_sun_fade.frames;
	if (akyvmix01_sun_fade.frames == 0) {
		// The plugin divides by the 0 frames (its list offers 1 - 127 seconds): the colour at once.
		akyvmix01_sun_fade.flag = 2;
		akyvmix01_sun_fade.running = false;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP525: GlobalCounter=%u the sun from %02x%02x%02x to %02x%02x%02x in %u frames\n",
		        (uint32_t)GlobalCounter, c.from[0], c.from[1], c.from[2], c.to[0], c.to[1], c.to[2],
		        (uint32_t)akyvmix01_sun_fade.frames);
		fflush(stderr);
	}
	return true;
}

// Flipeffects 526 / 527 / 530 (log 1267), handlers 0x100033dc, 0x1000360e,
// 0x10003921: a colour pulses between the one it has and the record's.
// (E) 1 without an end, 2 for the record's last field in frames, 3 for that many
// changes from one colour to the other; 4 .. 8, with <&> 255, stop a pulse that
// has no end: at once with the colour of the moment (4), the first (5) or the
// other colour (6), or when the cycle next gets to the first (7) or the other
// one (8). A pulse with an end cannot be stopped.
static bool NGAkyVMix01Pulse(uint16_t flip_number, int32_t which, uint16_t record_id, uint16_t way) {
	if (which == AKYVMIX01_CYCLE_SUN && akyvmix01_sun_fade.flag != 0)
		return true;
	AkyVMix01ColourCycle& c = akyvmix01_cycles[which];
	if (way >= 4) {
		static const uint8_t stops[5] = {1, 6, 7, 4, 5};
		if (record_id == AKYVMIX01_PULSE_STOP_RECORD && c.mode == 2 && way <= 8)
			c.mode = stops[way - 4];
		AkyVMix01TraceColour("asked to stop:", which);
		return true;
	}
	if (record_id == AKYVMIX01_PULSE_STOP_RECORD || c.flag != 0)
		return true;

	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_SPEED_PARAMETER, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect %d: no Parameters=PARAM_SPEED_PARAMETER record with id %d on this level - nothing done",
		      (int32_t)flip_number, (int32_t)record_id);
		return true;
	}
	const int16_t speed = (int16_t)record->words[1];
	if (speed < 1) {
		// 0 is a division by zero in the plugin, a number below it a colour that never arrives.
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect %d: PARAM_SPEED_PARAMETER record %d has no number of frames for the change of colour - nothing done",
		      (int32_t)flip_number, (int32_t)record_id);
		return true;
	}

	memset(&c, 0, sizeof(c));
	AkyVMix01StartColours(which, record->words[2]);
	c.colour_id = (int16_t)record->words[2];
	c.speed = speed;
	c.flag = 1;
	c.running = true;
	const int16_t length = (int16_t)record->words[3];
	if (way == 1) {
		c.total = 0xffff;
		c.mode = 2;
	} else if (way == 2) {
		c.total = (uint16_t)length;
		c.mode = 3;
	} else if (way == 3) {
		c.total = (uint16_t)(length * speed);
		c.mode = (length & 1) ? 9 : 8;
	}
	c.counter = c.total;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_FLIP%d: GlobalCounter=%u record %d way %d: %02x%02x%02x <-> %02x%02x%02x, %d frames a change, counter %u, mode %u\n",
		        (int32_t)flip_number, (uint32_t)GlobalCounter, (int32_t)record_id, (int32_t)way, c.from[0], c.from[1],
		        c.from[2], c.to[0], c.to[1], c.to[2], (int32_t)c.speed, (uint32_t)c.counter, (uint32_t)c.mode);
		fflush(stderr);
	}
	return true;
}

// Flipeffect 531 (log 926), handler 0x10003b30.
static bool NGAkyVMix01MoveSun(uint16_t record_id) {
	if (record_id == AKYVMIX01_SUN_IMMEDIATE_STOP) {
		// Only the flag: the running action sees it on its next tick, moves
		// the sun once more and ends.
		akyvmix01_sun.active = false;
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_SUN: GlobalCounter=%u immediate stop\n", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
		return true;
	}

	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_SUN_COMPLEX, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "AkyVMix01 flipeffect 531: no Parameters=PARAM_SUN_COMPLEX record with id %d on this level - nothing done",
		      (int32_t)record_id);
		return true;
	}
	// A move that is under way is not replaced, nor one of flipeffect 524
	// (0x10003b5a).
	if (akyvmix01_sun.active || akyvmix01_sun_axis.active) {
		return true;
	}

	// The flag pairs are not exclusive in the plugin either: of two set bits
	// of one axis the later test wins.
	const int32_t flags = record->words[1] & 0xff;
	akyvmix01_sun.dx = 0;
	akyvmix01_sun.dy = 0;
	akyvmix01_sun.dz = 0;
	if (flags & 1)
		akyvmix01_sun.dx = (int16_t)(-(int32_t)(int16_t)record->words[2]);
	if (flags & 2)
		akyvmix01_sun.dx = (int16_t)record->words[2];
	if (flags & 4)
		akyvmix01_sun.dz = (int16_t)record->words[3];
	if (flags & 8)
		akyvmix01_sun.dz = (int16_t)(-(int32_t)(int16_t)record->words[3]);
	if (flags & 0x10)
		akyvmix01_sun.dy = (int16_t)(-(int32_t)(int16_t)record->words[4]);
	if (flags & 0x20)
		akyvmix01_sun.dy = (int16_t)record->words[4];
	// Seconds to frames in 16 bits, as the plugin (0x10003c2e); IGNORE = no end.
	akyvmix01_sun.frames = (record->words[5] == 0xffff) ? 0xffff : (uint16_t)(record->words[5] * 30);
	// The plugin makes a NEW action here. Had an "Immediate stop" and this
	// start come in one frame, its old action would run on beside the new one
	// and the sun move twice as fast; here the one action is restarted.
	akyvmix01_sun.active = true;
	akyvmix01_sun.running = true;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_SUN: GlobalCounter=%u record %d flags %#x: speed (%d, %d, %d) a frame for %u frames, sun at (%d, %d, %d)\n",
		        (uint32_t)GlobalCounter, (int32_t)record_id, (uint32_t)flags, akyvmix01_sun.dx, akyvmix01_sun.dy,
		        akyvmix01_sun.dz, (uint32_t)akyvmix01_sun.frames, gfLensFlare.x, gfLensFlare.y, gfLensFlare.z);
		fflush(stderr);
	}
	return true;
}

// --- the eight flipeffects on objects (log 1271) ------------------------------
//
// 539 0x100049ec, 555 0x1000582f, 556 0x10005b4d, 570 0x100076ba, 573 0x10007956,
// 574 0x100079ec, 575 0x10007c0f, 576 0x10008493 (table 0x10009010 + 4 x (n - 500));
// what 555 and 570 do every frame is in cbCycleBegin (0x10016820.., 0x1001812c..).
// <&> is the whole word, (E) << 8 | timer (0x10001b94), and names a
// PARAM_OBJECT_ADDITIONAL record {id, object, additional1, additional2, ...}, for 556
// a PARAM_OCB_CHANGE one.
//
// CORRECTED, six slips (the port's ruling, log 1271):
//  1. 556 adds a flag only when none of the asked ones is there yet, and takes the
//     number away when any one is (`test` / `add`, `test` / `sub`): here OR / AND NOT.
//  2. 556 on a static keeps only one of its two state bits (bit 0 "there", bit 1
//     "saved by TRNG") - one with both vanished. Here both stay.
//  3. 574 writes the whole high byte of the item's flags (1 / 0x3f / 0 / 0x3e), so
//     the code buttons already pressed, the "active from the start" mark and the
//     clear-body flag went with the One Shot bit. Here only the One Shot bit.
//  4. 573 writes 0x3e / 0x3f there - a destroyed object lost its clear-body flag and
//     stood in its place again after a load. Here the flag stays.
//  5. 570 watches one platform; a second 570 before the first one's arrival let that
//     one sink half a click too deep under Lara. Here every platform it named.
//  6. A load forgot 539's MIP distance (the slot table is the level file's), a
//     changed OCB of an object the classic save area holds no flags for, a static's
//     OCB (556 does not mark it for TRNG's chunk 0x8022), and every 576 slot but the
//     last. Here the static is marked as TRNG's own triggers mark one, and the rest
//     goes into the port's chunk 0x847B.

static void AkyVMix01LaraCycleBegin();   // the conditions on Lara (log 1272)
static void AkyVMix01ResetLara();
static void AkyVMix01TrapsCycleBegin();  // the flipeffects on traps (log 1298)
static void AkyVMix01ResetTraps();
static void AkyVMix01EffectsCycleBegin();   // the flipeffects on effects (log 1306)
static void AkyVMix01ResetEffects();
static int32_t AkyVMix01EffectWords(uint16_t* out, int32_t at, int32_t max_words);
static void AkyVMix01ResetLast();   // the last flipeffects (log 1307)
static bool AkyVMix01IsLastFlipEffect(uint16_t flip_number);
static bool NGAkyVMix01LastFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);
static int32_t AkyVMix01LastWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub);
static bool AkyVMix01ReadLastWords(const uint16_t* w);
static bool AkyVMix01ReadEffectWords(const uint16_t* w);
static void AkyVMix01EnemiesCycleBegin();  // the flipeffects on enemies (log 1301)
static void AkyVMix01ResetEnemies();
static void AkyVMix01LaraEffectsCycleBegin();   // the flipeffects on Lara (log 1302)
static void AkyVMix01ResetLaraEffects();
static void AkyVMix01TimerCycleBegin();        // the triggers on timers (log 1303)
static void AkyVMix01ResetTimer();
static bool AkyVMix01IsTimerFlipEffect(uint16_t flip_number);
static bool NGAkyVMix01TimerFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);
static void AkyVMix01InventoryCycleBegin();    // the triggers on items and the inventory (log 1304)
static void AkyVMix01ResetInventory();
static void AkyVMix01StatisticsCycleBegin();   // the triggers on statistics (log 1305)
static void AkyVMix01ResetStatistics();
static bool AkyVMix01IsStatisticsFlipEffect(uint16_t flip_number);
static bool NGAkyVMix01StatisticsFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);
static bool AkyVMix01IsInventoryFlipEffect(uint16_t flip_number);
static bool NGAkyVMix01InventoryFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);
static int32_t AkyVMix01InventoryWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub);
static void AkyVMix01ReadInventoryWords(const uint16_t* w);
static int32_t AkyVMix01LaraEffectWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub);
static void AkyVMix01ReadLaraEffectWords(const uint16_t* w);
static bool AkyVMix01IsLaraFlipEffect(uint16_t flip_number);
static bool NGAkyVMix01LaraFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);
static bool AkyVMix01TrapWorks(const ITEM_INFO* item);   // "active" as the object itself asks it (log 1298)
extern bool NGIsCreatureActive(int16_t item_num);   // trng_condition.cpp: condition 14 E2

static AkyVMix01BlockPlace akyvmix01_blocks[AKYVMIX01_BLOCK_PLACES];
static int16_t akyvmix01_platform_last = 0;       // 570: LOCAL +0x23f, kept after the arrival
static bool akyvmix01_platform_last_running = false;   // +0x23e
static int16_t akyvmix01_platforms[64];           // every platform on its way down
static int32_t akyvmix01_platform_count = 0;
static bool akyvmix01_mip_changed[NUMBER_OBJECTS];
static bool akyvmix01_shatter_changed[NUMBER_OBJECTS];
static int16_t akyvmix01_shatter_slot = 0;        // 576: LOCAL +0x24d, 0 = none
static int16_t akyvmix01_flagged_items[256];      // 556 / 573 - 575: OCB or flags changed
static int32_t akyvmix01_flagged_count = 0;

void NGAkyVMix01ResetObjects() {
	// LOCAL is cleared at every level start (0x10001a70), the slot table rebuilt from the file.
	memset(akyvmix01_blocks, 0, sizeof(akyvmix01_blocks));
	akyvmix01_platform_last = 0;
	akyvmix01_platform_last_running = false;
	akyvmix01_platform_count = 0;
	memset(akyvmix01_mip_changed, 0, sizeof(akyvmix01_mip_changed));
	memset(akyvmix01_shatter_changed, 0, sizeof(akyvmix01_shatter_changed));
	akyvmix01_shatter_slot = 0;
	akyvmix01_flagged_count = 0;
	AkyVMix01ResetLara();
	AkyVMix01ResetTraps();
	AkyVMix01ResetEffects();
	AkyVMix01ResetEnemies();
	AkyVMix01ResetLaraEffects();
	AkyVMix01ResetTimer();
	AkyVMix01ResetInventory();
	AkyVMix01ResetStatistics();
	AkyVMix01ResetLast();
}

static void AkyVMix01NoteFlaggedItem(int32_t item_index) {
	for (int32_t i = 0; i < akyvmix01_flagged_count; i++) {
		if (akyvmix01_flagged_items[i] == item_index)
			return;
	}
	if (akyvmix01_flagged_count < (int32_t)(sizeof(akyvmix01_flagged_items) / sizeof(akyvmix01_flagged_items[0])))
		akyvmix01_flagged_items[akyvmix01_flagged_count++] = (int16_t)item_index;
}

static void AkyVMix01AddPlatform(int32_t item_index) {
	for (int32_t i = 0; i < akyvmix01_platform_count; i++) {
		if (akyvmix01_platforms[i] == item_index)
			return;
	}
	if (akyvmix01_platform_count < (int32_t)(sizeof(akyvmix01_platforms) / sizeof(akyvmix01_platforms[0])))
		akyvmix01_platforms[akyvmix01_platform_count++] = (int16_t)item_index;
}

static void AkyVMix01ObjectTrace(uint16_t flip_number, uint16_t record_id, const char* what, int32_t a, int32_t b) {
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_OBJFLIP: gc=%u flipeffect %u record %u: %s %d %d\n", (uint32_t)GlobalCounter, (uint32_t)flip_number,
		        (uint32_t)record_id, what, a, b);
		fflush(stderr);
	}
}

// The item a record names, or NULL with one line. The plugin reads through what
// Get(GET_ITEM) leaves for an id the level lacks (see NGAkyVMix01EnemyStateFlipEffect).
static ITEM_INFO* AkyVMix01RecordItem(uint16_t flip_number, uint16_t record_id, uint16_t ngle_id, int32_t* item_index) {
	*item_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* item = *item_index >= 0 ? T4PlusGetItemInfoForID(*item_index) : NULL;
	if (!item)
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: record %u names moveable id %u, which this level does not define",
		      (uint32_t)flip_number, (uint32_t)record_id, (uint32_t)ngle_id);
	return item;
}

// The One Shot bit and the code buttons, as 573 - 575 write them: TRNG's item memory
// field 15, the high byte of the flags.
static void AkyVMix01SetFlagsHigh(ITEM_INFO* item, uint32_t keep_mask, uint32_t high) {
	item->flags = (int16_t)(((uint32_t)(uint16_t)item->flags & keep_mask) | ((high << 8) & ~keep_mask));
}

static bool NGAkyVMix01ObjectFlipEffect(uint16_t flip_number, uint16_t record_id) {
	if (flip_number == 556) {
		const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OCB_CHANGE, record_id);
		if (!record) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 556: no PARAM_OCB_CHANGE record %u in this level", (uint32_t)record_id);
			return true;
		}
		const uint32_t how = record->words[1] & 0xff;
		const uint16_t value = record->words[2];
		const uint16_t object = record->words[3];
		if (how & 8) {
			int32_t item_index;
			ITEM_INFO* item = AkyVMix01RecordItem(556, record_id, object, &item_index);
			if (item) {
				uint16_t ocb = (uint16_t)item->trigger_flags;
				if (how & 1)
					ocb = value;
				if (how & 2)
					ocb |= value;   // CORRECTED (1): the plugin adds only when no asked bit is set
				if (how & 4)
					ocb &= (uint16_t)~value;   // CORRECTED (1): it subtracts when any one is
				AkyVMix01ObjectTrace(556, record_id, "moveable OCB", (uint16_t)item->trigger_flags, ocb);
				item->trigger_flags = (int16_t)ocb;
				AkyVMix01NoteFlaggedItem(item_index);
			}
		}
		if (how & 0x10) {
			int32_t room_number = -1;
			MESH_INFO* mesh = NGResolveStaticMesh(object, &room_number);
			if (!mesh) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 556: record %u names static id %u, which resolves to no static",
				      (uint32_t)record_id, (uint32_t)object);
			} else {
				const uint16_t was = (uint16_t)mesh->Flags;
				uint16_t flags = was;
				// The plugin: 1 or 2, whichever of the two state bits is set (2 when both) - plus
				// the number. CORRECTED (2): both bits stay.
				if (how & 1)
					flags = (uint16_t)((value & ~3) | (was & 3));
				if (how & 2)
					flags |= value;
				if (how & 4)
					flags &= (uint16_t)~value;
				// CORRECTED (6): OCBS_SALVARE, as TRNG's own static triggers set it, so that its
				// chunk 0x8022 carries the change.
				flags |= NG_STATIC_OCB_SAVE;
				mesh->Flags = (int16_t)flags;
				AkyVMix01ObjectTrace(556, record_id, "static OCB", was, flags);
			}
		}
		return true;
	}

	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no PARAM_OBJECT_ADDITIONAL record %u in this level", (uint32_t)flip_number,
		      (uint32_t)record_id);
		return true;
	}
	const uint16_t object = record->words[1];
	const int16_t add1 = (int16_t)record->words[2];
	const int16_t add2 = (int16_t)record->words[3];

	// 539 and 576 name a SLOT.
	if (flip_number == 539 || flip_number == 576) {
		if (object >= NUMBER_OBJECTS) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: record %u names slot %u, which does not exist", (uint32_t)flip_number,
			      (uint32_t)record_id, (uint32_t)object);
			return true;
		}
		OBJECT_INFO* obj = &objects[object];
		if (flip_number == 539) {
			// From so many sectors on, the slot is drawn as the next one (draw.cpp: depth / 4 >
			// object_mip). In 16 bits as the plugin's `imul cx`: 128 and more, and IGNORE, come out
			// negative - drawn as the MIP slot at any distance, there as here.
			obj->object_mip = (int16_t)(add1 * 256);
			akyvmix01_mip_changed[object] = true;
			AkyVMix01ObjectTrace(539, record_id, "slot / object_mip", object, obj->object_mip);
			return true;
		}
		// Meshes 0 - 14 in additional1, from 15 on in additional2; both IGNORE: every mesh.
		uint32_t mask;
		if (add1 != -1 && add2 != -1)
			mask = (uint32_t)(((int32_t)add2 << 15) + add1);
		else if (add1 != -1)
			mask = (uint32_t)(int32_t)add1;
		else if (add2 != -1)
			mask = (uint32_t)((int32_t)add2 << 15);
		else
			mask = 0xffffffffU;
		obj->explodable_meshbits = mask;
		akyvmix01_shatter_changed[object] = true;   // CORRECTED (6): the plugin saves the last slot only
		akyvmix01_shatter_slot = (int16_t)object;
		AkyVMix01ObjectTrace(576, record_id, "slot / shatterable", object, (int32_t)mask);
		return true;
	}

	int32_t item_index;
	ITEM_INFO* item = AkyVMix01RecordItem(flip_number, record_id, object, &item_index);
	if (!item)
		return true;

	switch (flip_number) {
		case 555: {
			if (item->object_number != FALLING_BLOCK && item->object_number != FALLING_BLOCK2)
				return true;
			// Additional2: the place 1 - 5. 4 is also the STOP: the handler fills place 4 and
			// then empties every place that holds the block - place 4 too - and a block that
			// is shivering falls (item_flags[0] 0: FallingBlock's next frame).
			const int32_t place = add2 >= 1 && add2 <= 5 ? add2 - 1 : -1;
			if (place < 0)
				return true;
			AkyVMix01BlockPlace& p = akyvmix01_blocks[place];
			p.on = 1;
			p.item = (int16_t)item_index;
			p.seconds = add1;
			if (item->item_flags[0] >= 1)
				p.armed = 1;   // already shivering: the time starts now
			if (add2 == 4) {
				for (AkyVMix01BlockPlace& q : akyvmix01_blocks) {
					if (q.item != item_index)
						continue;
					q.on = 0;
					q.armed = 0;
					if (item->item_flags[0] >= 1)
						item->item_flags[0] = 0;
				}
			}
			AkyVMix01ObjectTrace(555, record_id, add2 == 4 ? "STOP, item" : "place / item", add2 == 4 ? item_index : add2, item_index);
			return true;
		}

		case 570: {
			// The plugin names the item first and performs TRNG's action 43 on it, whatever it is;
			// only a platform of OCB 0 then gets its destination. CORRECTED (5): every one is
			// watched, and only platforms.
			NGPerformTRNGAction((uint16_t)TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_index, SCANF_DIRECT_CALL);
			if (item->object_number != TWOBLOCK_PLATFORM || item->trigger_flags)
				return true;
			item->item_flags[0] = add1 ? (int16_t)(add1 * -256) : 0;   // the height, in clicks (negative = up)
			akyvmix01_platform_last = (int16_t)item_index;
			akyvmix01_platform_last_running = true;
			AkyVMix01AddPlatform(item_index);
			AkyVMix01ObjectTrace(570, record_id, "platform / to y", item_index, item->item_flags[0]);
			return true;
		}

		case 573:
		case 574:
		case 575: {
			ng_selected_item_index = item_index;   // the plugin's `*pSelectedItem` (0x10026f78)
			const uint32_t was = (uint16_t)item->flags;
			if (flip_number == 573) {
				// Additional2 1: activate, 2: and One Shot - all code buttons, no "reverse".
				// CORRECTED (4): the clear-body flag stays.
				if (add2 == 1 || add2 == 2)
					AkyVMix01SetFlagsHigh(item, 0x00ff | IFL_CLEARBODY, add2 == 1 ? 0x3e : 0x3f);
			} else if (flip_number == 574) {
				// TRNG's condition 14, (E) 3 "is active" (0x1001cbc0 (item, 14, 3)): modes 1 / 4
				// for an inactive object, 2 / 5 for an active one, 3 / 6 for either - 1 - 3 add
				// the One Shot bit, 4 - 6 take it away. CORRECTED (3): only that bit; and (log 1301) an object that
				// works from the level's start, with no code button pressed, is active too.
				const bool active = NGIsCreatureActive((int16_t)item_index) && AkyVMix01TrapWorks(item);
				const bool applies = add2 == 3 || add2 == 6 || (active ? add2 == 2 || add2 == 5 : add2 == 1 || add2 == 4);
				if (applies && add2 >= 1 && add2 <= 3)
					item->flags |= IFL_INVISIBLE;
				else if (applies && add2 >= 4 && add2 <= 6)
					item->flags &= ~IFL_INVISIBLE;
			} else if (add2 >= 0 && add2 <= 31) {
				// The five code buttons as a number, button 1 the lowest; the rest stays.
				item->flags = (int16_t)(((uint32_t)(uint16_t)item->flags & ~(uint32_t)IFL_CODEBITS) | ((uint32_t)add2 << 9));
			}
			if ((uint16_t)item->flags != was)
				AkyVMix01NoteFlaggedItem(item_index);
			AkyVMix01ObjectTrace(flip_number, record_id, "flags", (int32_t)was, (int32_t)(uint16_t)item->flags);
			return true;
		}

		default:
			return false;
	}
}

// cbCycleBegin's part (0x1001683f .. 0x10016aea, 0x1001812c .. 0x1001818c), before the
// items' control: a shiver that has just begun on a block in one of 555's places gets
// the place's time - a shiver for ever is held at 3 frames to go; a platform at its
// destination is antitriggered (TRNG's action 44).
// T4P_DEBUG_AKYVMIX01_WATCH="<item>,s<static id>,o<slot>,..." (log 1271): one line whenever
// what the eight flipeffects touch changes - an item's place, item_flags, flags, OCB and
// activity, a static's OCB, a slot's MIP distance and shatterable meshes - at the top of
// the frame, before the items' control.
static void AkyVMix01Watch() {
	const char* spec = T4P_GETENV("T4P_DEBUG_AKYVMIX01_WATCH");
	if (!spec)
		return;
	static char last[24][160];
	char line[160];
	int32_t k = 0;
	for (const char* p = spec; *p && k < 24; k++) {
		const char kind = (*p == 's' || *p == 'o') ? *p++ : 'i';
		char* end = NULL;
		const long n = strtol(p, &end, 10);
		if (end == p)
			break;
		p = *end == ',' ? end + 1 : end;
		if (kind == 'i' && n >= 0 && n < level_items) {
			const ITEM_INFO* item = &items[n];
			snprintf(line, sizeof(line), "item %ld slot %d room %d y %d if %d %d %d %d flags %#x ocb %d status %d active %d trigger %d meshes %#x",
			         n, (int32_t)item->object_number, (int32_t)item->room_number, item->pos.y_pos, (int32_t)item->item_flags[0],
			         (int32_t)item->item_flags[1], (int32_t)item->item_flags[2], (int32_t)item->item_flags[3], (uint32_t)(uint16_t)item->flags,
			         (int32_t)item->trigger_flags, (int32_t)item->status, (int32_t)item->active,
			         (int32_t)TriggerActive(const_cast<ITEM_INFO*>(item)), (uint32_t)item->mesh_bits);
		} else if (kind == 's') {
			int32_t room_number = -1;
			const MESH_INFO* mesh = NGResolveStaticMesh((uint32_t)n, &room_number);
			snprintf(line, sizeof(line), "static %ld room %d OCB %#x", n, room_number, mesh ? (uint32_t)(uint16_t)mesh->Flags : 0xffffffffU);
		} else if (kind == 'o' && n >= 0 && n < NUMBER_OBJECTS) {
			snprintf(line, sizeof(line), "slot %ld mip %d shatterable %#x", n, (int32_t)objects[n].object_mip, objects[n].explodable_meshbits);
		} else {
			continue;
		}
		if (strcmp(line, last[k])) {
			strcpy(last[k], line);
			fprintf(stderr, "AKYVMIX01_WATCH: gc=%u %s\n", (uint32_t)GlobalCounter, line);
		}
	}
	fflush(stderr);
}

void NGAkyVMix01ObjectsCycleBegin() {
	AkyVMix01Watch();
	AkyVMix01LaraEffectsCycleBegin();
	AkyVMix01TimerCycleBegin();
	AkyVMix01StatisticsCycleBegin();
	AkyVMix01InventoryCycleBegin();
	AkyVMix01LaraCycleBegin();
	for (AkyVMix01BlockPlace& p : akyvmix01_blocks) {
		if (p.on != 1 || p.item < 0 || p.item >= level_items)
			continue;
		ITEM_INFO* item = &items[p.item];
		if (item->flags & IFL_CLEARBODY)
			continue;   // fallen (the plugin goes on writing to it - nothing reads it then)
		if (item->item_flags[0] <= 1)
			p.armed = 1;
		if (item->item_flags[0] >= 1 && p.armed == 1 && p.seconds == -1)
			item->item_flags[0] = 3;
		if (item->item_flags[0] > 1 && p.armed == 1 && p.seconds != -1) {
			item->item_flags[0] = (int16_t)(p.seconds * 30);
			p.armed = 0;
			AkyVMix01ObjectTrace(555, 0, "shivers: item / frames", p.item, item->item_flags[0]);
		}
	}

	AkyVMix01EnemiesCycleBegin();
	AkyVMix01TrapsCycleBegin();
	AkyVMix01EffectsCycleBegin();

	for (int32_t i = 0; i < akyvmix01_platform_count;) {
		const int32_t n = akyvmix01_platforms[i];
		ITEM_INFO* item = n < level_items ? &items[n] : NULL;
		if (item && item->pos.y_pos != item->item_flags[0]) {
			i++;
			continue;
		}
		akyvmix01_platforms[i] = akyvmix01_platforms[--akyvmix01_platform_count];
		if (n == akyvmix01_platform_last)
			akyvmix01_platform_last_running = false;
		if (item) {
			NGPerformTRNGAction((uint16_t)UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)n, SCANF_DIRECT_CALL);
			AkyVMix01ObjectTrace(570, 0, "arrived: platform / y", n, item->pos.y_pos);
		}
	}
}

void NGAkyVMix01GetBlockPlaces(AkyVMix01BlockPlace* out) {
	memcpy(out, akyvmix01_blocks, sizeof(akyvmix01_blocks));
}

void NGAkyVMix01SetBlockPlaces(const AkyVMix01BlockPlace* in) {
	memcpy(akyvmix01_blocks, in, sizeof(akyvmix01_blocks));
	for (AkyVMix01BlockPlace& p : akyvmix01_blocks) {
		if (p.item < 0 || p.item >= level_items)
			p.on = 0;
	}
}

int16_t NGAkyVMix01GetPlatform(bool* running) {
	*running = akyvmix01_platform_last_running;
	return akyvmix01_platform_last;
}

void NGAkyVMix01SetPlatform(int16_t item, bool running) {
	akyvmix01_platform_last = item;
	akyvmix01_platform_last_running = running && item >= 0 && item < level_items;
	if (akyvmix01_platform_last_running)
		AkyVMix01AddPlatform(item);
}

int16_t NGAkyVMix01GetShatterSlot() {
	return akyvmix01_shatter_slot;
}

// cbCycleBegin's first frame after a load writes the slot's field back whatever it is
// (0x100182aa) - slot 0's 0 in a save that no 576 made.
void NGAkyVMix01SetShatterSlot(int16_t slot, uint32_t mask) {
	if (slot < 0 || slot >= NUMBER_OBJECTS)
		return;
	objects[slot].explodable_meshbits = mask;
	akyvmix01_shatter_slot = slot;
	if (slot != 0 || mask != 0)
		akyvmix01_shatter_changed[slot] = true;
}

// --- the six flipeffects on traps (log 1298) ------------------------------------
//
// 558 0x10005edf, 559 0x10006256, 560 0x100064c4, 561 0x100065d5, 562 0x100066a5,
// 563 0x1000671a (table 0x10009010 + 4 x (n - 500)); what they do every frame, before
// the items' control, is in cbCycleBegin (0x10016b43 .. 0x10016f61).
// 558's <&> is a PARAM_ROLLINGBALL_ROUTE record and (E) 1 / 2 starts / stops it; the
// others' <&> is the whole word, a PARAM_OBJECT_ADDITIONAL record.
//
//   558  the ball is activated (TRNG's action 43) and its speed along x (item_flags[0])
//        and z ([1]) written every frame; stopped, it is antitriggered (action 44).
//   559  teeth spikes: at 50 in the ground - the frame they are back in it, 64 less the
//        14 frames of drawing back - the wait (item_flags[2]) becomes additional1.
//        Additional2: a place 1 - 5, 9 ends it wherever these spikes are.
//   560  a Joby spike's turn a frame (item_flags[0]), in the direction it turns:
//        additional2 1 once, 2 held, 3 no longer held. A spike that does not turn yet
//        (0) is left alone, as in the plugin.
//   561  its length (item_flags[1]), 1 / 2 / 3 as 560.
//   562  its full length (item_flags[3]).
//   563  a squishy block 2 is activated and falls after additional1 seconds: its own
//        wait starts again until then. One block at a time, as the plugin's help says.
//
// CORRECTED (see also the conditions on traps below):
//  1. 559's end clears place 2's "done" byte at 0x1002254e, which is not it (0x1002258f)
//     but flipeffect 555's place 2: a falling block given a time there lost it.
//  2. 560 and 561 hold ONE spike each, so that naming a second one let the first go, and a
//     held 0 is "nothing held". Here every spike keeps its own, and 0 can be held. (The
//     plugin's block in a savegame carries one of them: a Windows load goes on with that.)
//  3. 563 counts on the exe's wait of 60 frames; a game whose FLEP patch changes that wait
//     (squishy2_wait_frames) gets its own.
//  4. (log 1306) 558 and 563 switched off a ball or block that works from the level's start (AkyVMix01SwitchOn).

struct AkyVMix01JobyHold {
	int16_t item;
	uint8_t speed_held, length_held;
	int16_t speed, length;
};
static AkyVMix01BallPlace akyvmix01_balls[AKYVMIX01_TRAP_PLACES];
static AkyVMix01SpikePlace akyvmix01_spikes[AKYVMIX01_TRAP_PLACES];
static AkyVMix01SquishyTime akyvmix01_squishy;
static AkyVMix01JobyHold akyvmix01_joby[64];
static int32_t akyvmix01_joby_count = 0;
static int16_t akyvmix01_joby_speed_item = 0;    // the spike 560 / 561 named last
static int16_t akyvmix01_joby_length_item = 0;

static void AkyVMix01ResetTraps() {
	memset(akyvmix01_balls, 0, sizeof(akyvmix01_balls));
	memset(akyvmix01_spikes, 0, sizeof(akyvmix01_spikes));
	memset(&akyvmix01_squishy, 0, sizeof(akyvmix01_squishy));
	akyvmix01_joby_count = 0;
	akyvmix01_joby_speed_item = 0;
	akyvmix01_joby_length_item = 0;
}

// The frames a squishy block 2 waits (ControlFallingSquishyBlock).
static int32_t AkyVMix01SquishyWait() {
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	return flep->squishy2_timer_patched ? flep->squishy2_wait_frames : 60;
}

static AkyVMix01JobyHold* AkyVMix01FindJobyHold(int32_t item_index, bool make) {
	for (int32_t i = 0; i < akyvmix01_joby_count; i++) {
		if (akyvmix01_joby[i].item == item_index)
			return &akyvmix01_joby[i];
	}
	if (!make || akyvmix01_joby_count >= (int32_t)(sizeof(akyvmix01_joby) / sizeof(akyvmix01_joby[0])))
		return NULL;
	AkyVMix01JobyHold& h = akyvmix01_joby[akyvmix01_joby_count++];
	memset(&h, 0, sizeof(h));
	h.item = (int16_t)item_index;
	return &h;
}

static void AkyVMix01HoldJoby(int32_t item_index, bool length, bool on, int16_t value) {
	AkyVMix01JobyHold* h = AkyVMix01FindJobyHold(item_index, on);
	if (!h)
		return;
	(length ? h->length_held : h->speed_held) = on ? 1 : 0;
	(length ? h->length : h->speed) = on ? value : 0;
	if (!h->speed_held && !h->length_held)
		*h = akyvmix01_joby[--akyvmix01_joby_count];
}

// TRNG's action 43 as 558, 563 (log 1298), 564, 568, 569, 571 and 572 use it: "also activates the object if it is still not
// active". CORRECTED (log 1306): one that works from the level's start (the "reverse" bit) is switched OFF by it - a ball, a
// flame, a steam emitter stood still from then on. Here it stays on, or comes on if a trigger has switched it off.
static void AkyVMix01SwitchOn(int32_t item_index) {
	const ITEM_INFO* item = &items[item_index];
	if (item->flags & IFL_REVERSE) {
		const bool pressed = (item->flags & IFL_CODEBITS) == IFL_CODEBITS;
		if ((item->active && !pressed && !item->timer) || (item->flags & IFL_INVISIBLE))
			return;
		NGPerformTRNGAction((uint16_t)UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_index, SCANF_DIRECT_CALL);
	}
	NGPerformTRNGAction((uint16_t)TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_index, SCANF_DIRECT_CALL);
}

static bool NGAkyVMix01TrapFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	const bool ball = flip_number == 558;
	const uint16_t record_id = ball ? (uint16_t)(timer & 0xff) : (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff));
	const AkyVMix01ParamRecord* record =
	    AkyVMix01FindParamRecord((uint16_t)(ball ? AKYVMIX01_PARAM_ROLLINGBALL_ROUTE : AKYVMIX01_PARAM_OBJECT_ADDITIONAL), record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no %s record %u in this level", (uint32_t)flip_number,
		      ball ? "PARAM_ROLLINGBALL_ROUTE" : "PARAM_OBJECT_ADDITIONAL", (uint32_t)record_id);
		return true;
	}
	const uint16_t object = record->words[1];
	const int16_t add1 = (int16_t)record->words[2];
	const int16_t add2 = (int16_t)record->words[3];
	const int16_t add3 = (int16_t)record->words[4];
	int32_t item_index;
	ITEM_INFO* item = AkyVMix01RecordItem(flip_number, record_id, object, &item_index);
	if (!item)
		return true;

	switch (flip_number) {
		case 558: {
			const int32_t place = (add1 & 0xff) - 1;
			const int32_t what = extra & 0xff;
			if (item->object_number != ROLLINGBALL || place < 0 || place >= AKYVMIX01_TRAP_PLACES || (what != 1 && what != 2))
				return true;
			AkyVMix01BallPlace& p = akyvmix01_balls[place];
			if (what == 1)
				AkyVMix01SwitchOn(item_index);
			else
				NGPerformTRNGAction((uint16_t)UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_index, SCANF_DIRECT_CALL);
			p.on = what == 1;
			if (what == 1) {
				p.item = (int16_t)item_index;
				p.x = add2;
				p.z = add3;
			}
			AkyVMix01ObjectTrace(558, record_id, what == 1 ? "ball / place" : "STOP, ball / place", item_index, place + 1);
			return true;
		}

		case 559:
			if (item->object_number != TEETH_SPIKES)
				return true;
			if (add2 >= 1 && add2 <= AKYVMIX01_TRAP_PLACES) {
				AkyVMix01SpikePlace& p = akyvmix01_spikes[add2 - 1];
				p.on = 1;
				p.item = (int16_t)item_index;
				p.ticks = add1;
				p.done = 0;
			} else if (add2 == 9) {
				for (AkyVMix01SpikePlace& p : akyvmix01_spikes) {
					if (p.item != item_index)
						continue;
					p.on = 0;
					p.done = 0;   // CORRECTED (1): place 2's, not 555's
				}
			}
			AkyVMix01ObjectTrace(559, record_id, add2 == 9 ? "STOP, spikes / ticks" : "spikes / ticks", item_index, add1);
			return true;

		case 560:
			if (item->object_number != JOBY_SPIKES)
				return true;
			akyvmix01_joby_speed_item = (int16_t)item_index;
			AkyVMix01HoldJoby(item_index, false, false, 0);   // whatever the mode: a hold ends
			if (add2 == 1) {
				// The plugin's two tests one after the other: a negative number turns round twice.
				if (item->item_flags[0] > 0)
					item->item_flags[0] = add1;
				if (item->item_flags[0] < 0)
					item->item_flags[0] = (int16_t)-add1;
			} else if (add2 == 2 && item->item_flags[0]) {
				AkyVMix01HoldJoby(item_index, false, true, (int16_t)(item->item_flags[0] > 0 ? add1 : -add1));   // CORRECTED (2)
			}
			AkyVMix01ObjectTrace(560, record_id, add2 == 2 ? "HOLD, Joby spike / turn" : "Joby spike / turn", item_index, item->item_flags[0]);
			return true;

		case 561:
			if (item->object_number != JOBY_SPIKES)
				return true;
			akyvmix01_joby_length_item = (int16_t)item_index;
			AkyVMix01HoldJoby(item_index, true, false, 0);
			if (add2 == 1)
				item->item_flags[1] = add1;
			else if (add2 == 2)
				AkyVMix01HoldJoby(item_index, true, true, add1);   // CORRECTED (2)
			AkyVMix01ObjectTrace(561, record_id, add2 == 2 ? "HOLD, Joby spike / length" : "Joby spike / length", item_index, add1);
			return true;

		case 562:
			if (item->object_number != JOBY_SPIKES)
				return true;
			item->item_flags[3] = add1;
			AkyVMix01ObjectTrace(562, record_id, "Joby spike / full length", item_index, add1);
			return true;

		case 563:
			if (item->object_number != SQUISHY_BLOCK2)
				return true;
			AkyVMix01SwitchOn(item_index);
			akyvmix01_squishy.on = 1;
			akyvmix01_squishy.item = (int16_t)item_index;
			akyvmix01_squishy.seconds = add1;
			akyvmix01_squishy.counter = 0;
			AkyVMix01ObjectTrace(563, record_id, "squishy block / seconds", item_index, add1);
			return true;

		default:
			return false;
	}
}

static ITEM_INFO* AkyVMix01TrapItem(int32_t item_index) {
	return item_index >= 0 && item_index < level_items ? &items[item_index] : NULL;
}

// cbCycleBegin, 0x10016b43 .. 0x10016f61.
static void AkyVMix01TrapsCycleBegin() {
	ITEM_INFO* item;

	for (const AkyVMix01BallPlace& p : akyvmix01_balls) {
		if (p.on != 1 || (item = AkyVMix01TrapItem(p.item)) == NULL)
			continue;
		if (p.x != -1)
			item->item_flags[0] = p.x;
		if (p.z != -1)
			item->item_flags[1] = p.z;
	}

	for (AkyVMix01SpikePlace& p : akyvmix01_spikes) {
		if (p.on != 1 || (item = AkyVMix01TrapItem(p.item)) == NULL)
			continue;
		if (item->item_flags[0] == 1024 && item->item_flags[2] == 50 && !p.done) {
			item->item_flags[2] = p.ticks;
			p.done = 1;
			AkyVMix01ObjectTrace(559, 0, "in the ground: spikes / ticks", p.item, p.ticks);
		}
		if (!item->item_flags[2])
			p.done = 0;
	}

	for (int32_t i = 0; i < akyvmix01_joby_count; i++) {
		const AkyVMix01JobyHold& h = akyvmix01_joby[i];
		if ((item = AkyVMix01TrapItem(h.item)) == NULL)
			continue;
		if (h.speed_held)
			item->item_flags[0] = h.speed;
		if (h.length_held)
			item->item_flags[1] = h.length;
	}

	AkyVMix01SquishyTime& s = akyvmix01_squishy;
	if (s.on == 1 && (item = AkyVMix01TrapItem(s.item)) != NULL) {
		const int32_t wait = AkyVMix01SquishyWait();   // CORRECTED (3): the plugin's 60 / 59
		s.counter++;
		if (s.counter >= s.seconds * 30) {
			item->item_flags[0] = (int16_t)wait;   // it falls this frame
			s.counter = 0;
			s.on = 0;
			AkyVMix01ObjectTrace(563, 0, "falls: squishy block / seconds", s.item, s.seconds);
		} else if (item->item_flags[0] == wait - 1) {
			item->item_flags[0] = 0;
		}
	}
}

void NGAkyVMix01GetTraps(AkyVMix01TrapState* out) {
	memset(out, 0, sizeof(*out));
	memcpy(out->balls, akyvmix01_balls, sizeof(akyvmix01_balls));
	memcpy(out->spikes, akyvmix01_spikes, sizeof(akyvmix01_spikes));
	out->squishy = akyvmix01_squishy;
	// One hold each: the spike's that was named last, else the newest.
	out->joby_speed_item = akyvmix01_joby_speed_item;
	out->joby_length_item = akyvmix01_joby_length_item;
	for (int32_t i = 0; i < akyvmix01_joby_count; i++) {
		const AkyVMix01JobyHold& h = akyvmix01_joby[i];
		if (h.speed_held && h.speed && !(out->joby_speed && out->joby_speed_item == akyvmix01_joby_speed_item)) {
			out->joby_speed = h.speed;
			out->joby_speed_item = h.item;
		}
		if (h.length_held && h.length && !(out->joby_length && out->joby_length_item == akyvmix01_joby_length_item)) {
			out->joby_length = h.length;
			out->joby_length_item = h.item;
		}
	}
}

void NGAkyVMix01SetTraps(const AkyVMix01TrapState* in) {
	AkyVMix01ResetTraps();
	memcpy(akyvmix01_balls, in->balls, sizeof(akyvmix01_balls));
	memcpy(akyvmix01_spikes, in->spikes, sizeof(akyvmix01_spikes));
	akyvmix01_squishy = in->squishy;
	for (AkyVMix01BallPlace& p : akyvmix01_balls) {
		if (!AkyVMix01TrapItem(p.item))
			p.on = 0;
	}
	for (AkyVMix01SpikePlace& p : akyvmix01_spikes) {
		if (!AkyVMix01TrapItem(p.item))
			p.on = 0;
	}
	if (!AkyVMix01TrapItem(akyvmix01_squishy.item))
		akyvmix01_squishy.on = 0;
	akyvmix01_joby_speed_item = in->joby_speed_item;
	akyvmix01_joby_length_item = in->joby_length_item;
	if (in->joby_speed && AkyVMix01TrapItem(in->joby_speed_item))
		AkyVMix01HoldJoby(in->joby_speed_item, false, true, in->joby_speed);
	if (in->joby_length && AkyVMix01TrapItem(in->joby_length_item))
		AkyVMix01HoldJoby(in->joby_length_item, true, true, in->joby_length);
}

// --- the seven flipeffects on effects (log 1306) -----------------------------------
//
// 564 0x100067db, 566 0x10006f27, 567 0x10006fc1, 568 0x100070d0, 569 0x100073e7, 571 0x10007783, 572 0x1000784c
// (table 0x10009010 + 4 x (n - 500)); what they do every frame, before the items' control, is in cbCycleBegin
// (0x100170ba .. 0x100178b3, 0x1001798c .. 0x1001812d, 0x10018190 .. 0x100182aa). They write the counters of the
// objects' own control routines (item_flags[0 .. 3]).
// 564's <&> is a PARAM_SPRINKLER_SEQUENCE record {id, object, place, shower, drip}, 568's PARAM_FLAME_BLOWN {id, object,
// place, pause, blow, length}, 569's PARAM_STEAM_BLOWN {id, object, place, pause, length}, places 1 - 5, (E) 1 / 2 starts /
// stops; the others' <&> is the whole word, a PARAM_OBJECT_ADDITIONAL record.
//
//   564  a sprinkler showers <shower> seconds and drips <drip>, -1 for ever, 0 not at all; it is activated, however often.
//        Its own count: 1 .. 615 the shower (586 .. 615 its last second), 616 .. 1199 the drops, 1200 over. (E) 2 ends what
//        goes on for ever.
//   566  a fire rope burns additional1 seconds from the moment Lara lights it, -1 for ever, 0 crumbles. One rope at a time
//        (its help says so).
//   567  a burning floor, additional2: 1 is put out, 2 burns out, 3 is kept from burning, 4 no longer.
//   568  a flame emitter that blows (OCB below 0): pause 3 = it never blows, blow 3 = it never stops, the length of the
//        flame in percent. 569 the same for steam (OCB with 8), its length one of six.
//   571  a mine of OCB 1 goes off after additional1 seconds. One at a time, as its help says.
//   572  a grenade placed in the map goes on exploding for additional1 seconds, -1 for ever (one at a time, as its help says).
//
// CORRECTED (the port's ruling, log 1306; see also the conditions on effects below):
//  1. 571 after a load: a mine is in no savegame, so the plugin puts its count back and activates it again - but the object of
//     the record that was read last (0x100226a4), in a new process the one of NGLE's id 0. And cbSave marks that "put it
//     back" in every savegame, so that the first mine named after any load got a count of item 0's.
//  2. 566: "crumble" did nothing to a rope that burns with its own time (its help: "that happens at once"); one it did crumble
//     lost its "active" bit - "crumbled" at once, and still for ever after a load - and fell to pieces from the wrong end. Here its
//     time is over. A rope named while another burns for ever burnt for ever too.
//  3. 566 / 572: a number of seconds for a rope that burns, a grenade that explodes for ever was nothing. Here it ends that.
//  4. 572 after a load: a grenade is in no savegame either and nothing put it back. Here it goes on (chunk 0x847B).
//  5. 567 kept ONE floor from burning, naming a second one let the first go, 4 ended whichever it was. Here each its own.
//     And 1 left two of the three flames' sizes: lit again, or told to burn out, it stood in full flames at once.
//  6. Seconds: above 1092 they were below 0 - a sprinkler and a mine never came to their end. Here they do; a rope and a
//     grenade count in the exe's own word, 65535 frames (36 minutes) at the most.
//  7. 569's sixth length, 8 times the steam's own, is -32768: it blew backwards. Here it is 0x7f00.
//  8. 564 in a game whose FLEP patch lets sprinklers run for ever (sprinkler_runs_forever): the count it steers stood still.
//  9. 564's (E) 2 went by the place alone: a record of another sprinkler put that one's count to the shower's end.
// 10. "Start" switched off an emitter that works from the level's start (AkyVMix01SwitchOn).
// KEPT: an emitter with a length of its own blows without a pause (the length is written every frame; 143's help warns).

static AkyVMix01SprinklerPlace akyvmix01_sprinklers[AKYVMIX01_EFFECT_PLACES];
static AkyVMix01EmitterPlace akyvmix01_flames[AKYVMIX01_EFFECT_PLACES];
static AkyVMix01EmitterPlace akyvmix01_steams[AKYVMIX01_EFFECT_PLACES];
static AkyVMix01RopeTime akyvmix01_rope;
static AkyVMix01MineTime akyvmix01_mine;
static int16_t akyvmix01_floors[64];             // 567: every floor kept from burning
static int32_t akyvmix01_floor_count = 0;
static AkyVMix01GrenadeTime akyvmix01_grenades[32];   // 572: every grenade it named
static int32_t akyvmix01_grenade_count = 0;

static void AkyVMix01ResetEffects() {
	memset(akyvmix01_sprinklers, 0, sizeof(akyvmix01_sprinklers));
	memset(akyvmix01_flames, 0, sizeof(akyvmix01_flames));
	memset(akyvmix01_steams, 0, sizeof(akyvmix01_steams));
	memset(&akyvmix01_rope, 0, sizeof(akyvmix01_rope));
	memset(&akyvmix01_mine, 0, sizeof(akyvmix01_mine));
	akyvmix01_floor_count = 0;
	akyvmix01_grenade_count = 0;
}

static bool AkyVMix01IsEffectFlipEffect(uint16_t flip_number) {
	return flip_number == 564 || (flip_number >= 566 && flip_number <= 569) || flip_number == 571 || flip_number == 572;
}

// Seconds as the exe's word of frames. CORRECTED (6).
static int16_t AkyVMix01FrameWord(int16_t seconds) {
	const int32_t frames = (int32_t)(uint16_t)seconds * 30;
	return (int16_t)(uint16_t)(frames > 0xffff ? 0xffff : frames);
}

static void AkyVMix01KeepFloor(int32_t item_index, bool on) {
	for (int32_t i = 0; i < akyvmix01_floor_count; i++) {
		if (akyvmix01_floors[i] == item_index)
			akyvmix01_floors[i--] = akyvmix01_floors[--akyvmix01_floor_count];
	}
	if (on && akyvmix01_floor_count < (int32_t)(sizeof(akyvmix01_floors) / sizeof(akyvmix01_floors[0])))
		akyvmix01_floors[akyvmix01_floor_count++] = (int16_t)item_index;
}

static AkyVMix01GrenadeTime* AkyVMix01FindGrenade(int32_t item_index, bool make) {
	for (int32_t i = 0; i < akyvmix01_grenade_count; i++) {
		if (akyvmix01_grenades[i].item == item_index)
			return &akyvmix01_grenades[i];
	}
	if (!make || akyvmix01_grenade_count >= (int32_t)(sizeof(akyvmix01_grenades) / sizeof(akyvmix01_grenades[0])))
		return NULL;
	AkyVMix01GrenadeTime& g = akyvmix01_grenades[akyvmix01_grenade_count++];
	memset(&g, 0, sizeof(g));
	g.item = (int16_t)item_index;
	return &g;
}

static bool NGAkyVMix01EffectFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	const bool placed = flip_number == 564 || flip_number == 568 || flip_number == 569;
	const uint16_t record_id = placed ? (uint16_t)(timer & 0xff) : (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff));
	const int32_t what = extra & 0xff;
	const int32_t category = flip_number == 564 ? AKYVMIX01_PARAM_SPRINKLER_SEQUENCE : flip_number == 568 ? AKYVMIX01_PARAM_FLAME_BLOWN :
	                         flip_number == 569 ? AKYVMIX01_PARAM_STEAM_BLOWN : AKYVMIX01_PARAM_OBJECT_ADDITIONAL;
	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)category, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no Parameters record %u of its category (%d) in this level", (uint32_t)flip_number,
		      (uint32_t)record_id, category);
		return true;
	}
	const int16_t w2 = (int16_t)record->words[2], w3 = (int16_t)record->words[3], w4 = (int16_t)record->words[4], w5 = (int16_t)record->words[5];
	const int32_t place = (w2 & 0xff) - 1;
	int32_t item_index;
	ITEM_INFO* item = AkyVMix01RecordItem(flip_number, record_id, record->words[1], &item_index);
	if (!item)
		return true;
	if (placed && (place < 0 || place >= AKYVMIX01_EFFECT_PLACES || (what != 1 && what != 2)))
		return true;

	switch (flip_number) {
		case 564: {
			if (item->object_number != SPRINKLER)
				return true;
			AkyVMix01SprinklerPlace& p = akyvmix01_sprinklers[place];
			if (what == 1) {
				AkyVMix01SwitchOn(item_index);
				item->item_flags[0] = 1;
				p.on = 1;
				p.item = (int16_t)item_index;
				p.shower = w3;
				p.drip = w4;
				p.counter = 0;
			} else if (p.item == item_index) {   // CORRECTED (9)
				if (p.shower == -1 && item->item_flags[0] <= 615)
					item->item_flags[0] = 586;
				if (p.drip == -1 && item->item_flags[0] >= 616)
					p.drip = 0;
			}
			AkyVMix01ObjectTrace(564, record_id, what == 1 ? "sprinkler / place" : "STOP, sprinkler / place", item_index, place + 1);
			return true;
		}

		case 566: {
			if (item->object_number != FIREROPE)
				return true;
			AkyVMix01RopeTime& r = akyvmix01_rope;
			const bool same = r.on && r.item == item_index;
			const bool burning = item->item_flags[3] != 0;
			if (!w2 && burning) {   // CORRECTED (2): over in this frame's control, as a time that has run out
				item->item_flags[3] = 1;
				if (same)
					r.on = r.state = 0;
			} else {
				// 1 not lit, or only now; 3 its time runs (the own one or an earlier record's). CORRECTED (2, 3)
				r.state = !burning ? 1 : same && r.state == 3 ? 3 : item->item_flags[3] == 150 || (same && r.state == 2) ? 1 : 3;
				r.on = 1;
				r.item = (int16_t)item_index;
				r.seconds = w2;
			}
			AkyVMix01ObjectTrace(566, record_id, "fire rope / seconds", item_index, w2);
			return true;
		}

		case 567:
			if (item->object_number != BURNING_FLOOR)
				return true;
			if (w3 == 1 && item->item_flags[3]) {
				memset(item->item_flags, 0, sizeof(item->item_flags));   // CORRECTED (5): the plugin [2] and [3]
			} else if (w3 == 2 && !item->item_flags[3]) {
				item->item_flags[3] = 450;
			} else if (w3 == 3 && !item->item_flags[3]) {
				AkyVMix01KeepFloor(item_index, true);   // CORRECTED (5)
			} else if (w3 == 4) {
				AkyVMix01KeepFloor(item_index, false);
			}
			AkyVMix01ObjectTrace(567, record_id, "burning floor / what", item_index, w3);
			return true;

		case 568:
		case 569: {
			const bool flame = flip_number == 568;
			if (item->object_number != (flame ? FLAME_EMITTER : STEAM_EMITTER))
				return true;
			AkyVMix01EmitterPlace& p = (flame ? akyvmix01_flames : akyvmix01_steams)[place];
			p.on = what == 1;
			if (what == 1) {
				AkyVMix01SwitchOn(item_index);
				p.item = (int16_t)item_index;
				p.pause = (uint8_t)w3;
				p.blow = flame ? (uint8_t)w4 : 0;
				p.size = flame ? w5 : w4;
			}
			AkyVMix01ObjectTrace(flip_number, record_id, what == 1 ? "emitter / place" : "STOP, emitter / place", item_index, place + 1);
			return true;
		}

		case 571:
			if (item->object_number != MINE || item->trigger_flags != 1)
				return true;
			AkyVMix01SwitchOn(item_index);
			akyvmix01_mine.on = 1;
			akyvmix01_mine.item = (int16_t)item_index;
			akyvmix01_mine.seconds = w2;
			akyvmix01_mine.counter = 0;
			akyvmix01_mine.put_back = false;
			AkyVMix01ObjectTrace(571, record_id, "mine / seconds", item_index, w2);
			return true;

		case 572: {
			if (item->object_number != GRENADE)
				return true;
			AkyVMix01SwitchOn(item_index);
			AkyVMix01GrenadeTime* g = AkyVMix01FindGrenade(item_index, true);
			if (w2 == -1) {
				for (int32_t i = 0; i < akyvmix01_grenade_count; i++)
					akyvmix01_grenades[i].endless = 0;
				if (g)
					g->endless = 1;
			} else {
				item->item_flags[1] = AkyVMix01FrameWord(w2);
				if (g)
					g->endless = 0;   // CORRECTED (3): the plugin only for 0
			}
			if (g)
				g->put_back = false;
			AkyVMix01ObjectTrace(572, record_id, "grenade / seconds", item_index, w2);
			return true;
		}

		default:
			return false;
	}
}

// A sprinkler 564 steers counts even where a FLEP patch stops the count. CORRECTED (8)
bool NGAkyVMix01SprinklerSteered(int32_t item_index) {
	for (const AkyVMix01SprinklerPlace& p : akyvmix01_sprinklers) {
		if (p.on == 1 && p.item == item_index)
			return true;
	}
	return false;
}

// cbCycleBegin, 0x100170ba .. 0x100182aa.
static void AkyVMix01EffectsCycleBegin() {
	static const int16_t steam_sizes[6] = {0x200, 0x400, 0x800, 0x2000, 0x4000, 0x7f00};   // CORRECTED (7): the last -0x8000
	ITEM_INFO* item;

	for (AkyVMix01SprinklerPlace& p : akyvmix01_sprinklers) {
		if (p.on != 1 || (item = AkyVMix01TrapItem(p.item)) == NULL)
			continue;
		int16_t& count = item->item_flags[0];
		if (!p.shower && count <= 615)
			count = 616;
		if (p.shower == -1 && count == 585)
			count = 1;
		if (p.shower > 0 && count <= 615) {
			p.counter++;
			if (count == 585)
				count = 1;
			if (p.counter == p.shower * 30)
				count = 586;
		}
		if (count == 615) {
			p.shower = 0;
			p.counter = 0;
		}
		if (!p.drip && count >= 616)
			count = 1200;
		if (p.drip == -1 && count == 1199)
			count = 616;
		if (p.drip > 0 && count >= 616) {
			p.counter++;
			if (count == 1199)
				count = 616;
			if (p.counter == p.drip * 30)
				p.drip = 0;
		}
		if (count == 1200)
			p.on = 0;
	}

	AkyVMix01RopeTime& r = akyvmix01_rope;
	if (r.on == 1 && (item = AkyVMix01TrapItem(r.item)) != NULL) {
		int16_t& left = item->item_flags[3];
		if (!left)
			r.state = 1;
		if (r.state == 1 && left) {   // Lara has just lit it (150)
			if (!r.seconds) {
				left = 1;   // CORRECTED (2)
			} else if (r.seconds != -1) {
				left = AkyVMix01FrameWord(r.seconds);
				r.state = 3;
			} else {
				r.state = 2;
			}
		}
		if (r.state == 2)
			left = 150;
		if ((item->flags & IFL_CLEARBODY) || (r.state == 1 && left == 1 && !r.seconds))
			r.on = r.state = 0;
	}

	for (int32_t i = 0; i < akyvmix01_floor_count; i++) {
		if ((item = AkyVMix01TrapItem(akyvmix01_floors[i])) != NULL)
			item->item_flags[3] = 0;
	}

	for (const AkyVMix01EmitterPlace& p : akyvmix01_flames) {
		if (p.on != 1 || (item = AkyVMix01TrapItem(p.item)) == NULL)
			continue;
		if (p.pause == 3)
			item->item_flags[0] = 1;
		if (p.blow == 3) {
			item->item_flags[0] = 0;
			item->item_flags[3] = 1;
		}
		if (p.size != -1)
			item->item_flags[1] = (int16_t)(p.size * -81);
	}
	for (const AkyVMix01EmitterPlace& p : akyvmix01_steams) {
		if (p.on != 1 || (item = AkyVMix01TrapItem(p.item)) == NULL)
			continue;
		if (p.pause == 3)
			item->item_flags[0] = 1;
		if (p.size >= 1 && p.size <= 6)
			item->item_flags[2] = steam_sizes[p.size - 1];
	}

	AkyVMix01MineTime& m = akyvmix01_mine;
	if (m.on == 1 && (item = AkyVMix01TrapItem(m.item)) != NULL) {
		m.counter++;
		if (m.put_back) {   // CORRECTED (1): this mine, and only when a savegame had it on
			item->item_flags[0] = m.flag;
			AkyVMix01SwitchOn(m.item);
			m.put_back = false;
			AkyVMix01ObjectTrace(571, 0, "after a load: mine / its count", m.item, m.flag);
		}
		if (m.counter >= m.seconds * 30) {
			item->item_flags[0] = 150;   // it goes off this frame
			m.counter = 0;
			m.on = 0;
			AkyVMix01ObjectTrace(571, 0, "goes off: mine / seconds", m.item, m.seconds);
		} else if (item->item_flags[0] == 149) {
			item->item_flags[0] = 60;
		}
	}

	for (int32_t i = 0; i < akyvmix01_grenade_count; i++) {
		AkyVMix01GrenadeTime& g = akyvmix01_grenades[i];
		if ((item = AkyVMix01TrapItem(g.item)) == NULL || (item->flags & IFL_CLEARBODY)) {
			akyvmix01_grenades[i--] = akyvmix01_grenades[--akyvmix01_grenade_count];
			continue;
		}
		if (g.put_back) {   // CORRECTED (4)
			AkyVMix01SwitchOn(g.item);
			item->item_flags[1] = g.left;
			if (g.hidden)
				item->mesh_bits = 0;
			g.put_back = false;
			AkyVMix01ObjectTrace(572, 0, "after a load: grenade / frames", g.item, (uint16_t)g.left);
		}
		if (g.endless == 1)
			item->item_flags[1] = 16;
	}
}

void NGAkyVMix01GetEffects(AkyVMix01EffectState* out) {
	memset(out, 0, sizeof(*out));
	memcpy(out->sprinklers, akyvmix01_sprinklers, sizeof(akyvmix01_sprinklers));
	memcpy(out->flames, akyvmix01_flames, sizeof(akyvmix01_flames));
	memcpy(out->steams, akyvmix01_steams, sizeof(akyvmix01_steams));
	out->rope = akyvmix01_rope;
	out->mine = akyvmix01_mine;
	const ITEM_INFO* mine = AkyVMix01TrapItem(akyvmix01_mine.item);
	if (mine && !akyvmix01_mine.put_back)
		out->mine.flag = (uint8_t)mine->item_flags[0];
	if (akyvmix01_floor_count) {   // the one named last
		out->floor_on = 1;
		out->floor_item = akyvmix01_floors[akyvmix01_floor_count - 1];
	}
	for (int32_t i = 0; i < akyvmix01_grenade_count; i++) {
		if (akyvmix01_grenades[i].endless)
			out->grenade = akyvmix01_grenades[i];
	}
}

void NGAkyVMix01SetEffects(const AkyVMix01EffectState* in) {
	AkyVMix01ResetEffects();
	memcpy(akyvmix01_sprinklers, in->sprinklers, sizeof(akyvmix01_sprinklers));
	memcpy(akyvmix01_flames, in->flames, sizeof(akyvmix01_flames));
	memcpy(akyvmix01_steams, in->steams, sizeof(akyvmix01_steams));
	akyvmix01_rope = in->rope;
	akyvmix01_mine = in->mine;
	akyvmix01_mine.put_back = akyvmix01_mine.on == 1;
	if (in->floor_on == 1 && AkyVMix01TrapItem(in->floor_item))
		AkyVMix01KeepFloor(in->floor_item, true);
	if (in->grenade.endless == 1 && AkyVMix01TrapItem(in->grenade.item)) {
		AkyVMix01GrenadeTime* g = AkyVMix01FindGrenade(in->grenade.item, true);
		g->endless = 1;
		g->left = 16;
		g->put_back = true;
	}
}

// Chunk 0x847B's records 18 - 25 (NGAkyVMix01ObjectWords).
static int32_t AkyVMix01EffectWords(uint16_t* out, int32_t at, int32_t max_words) {
	auto add = [&](uint16_t kind, uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
		if (at + 5 > max_words)
			return;
		out[at++] = kind;
		out[at++] = a;
		out[at++] = b;
		out[at++] = c;
		out[at++] = d;
	};
	for (int32_t i = 0; i < AKYVMIX01_EFFECT_PLACES; i++) {
		const AkyVMix01SprinklerPlace& p = akyvmix01_sprinklers[i];
		if (p.on) {
			add(18, (uint16_t)(i | (p.on << 8)), (uint16_t)p.item, (uint16_t)p.shower, (uint16_t)p.drip);
			add(19, (uint16_t)i, (uint16_t)(p.counter & 0xffff), (uint16_t)(p.counter >> 16), 0);
		}
		const AkyVMix01EmitterPlace& f = akyvmix01_flames[i];
		if (f.on)
			add(20, (uint16_t)(i | (f.on << 8)), (uint16_t)f.item, (uint16_t)(f.pause | (f.blow << 8)), (uint16_t)f.size);
		const AkyVMix01EmitterPlace& s = akyvmix01_steams[i];
		if (s.on)
			add(21, (uint16_t)(i | (s.on << 8)), (uint16_t)s.item, s.pause, (uint16_t)s.size);
	}
	if (akyvmix01_rope.on)
		add(22, (uint16_t)akyvmix01_rope.item, (uint16_t)akyvmix01_rope.seconds, akyvmix01_rope.state, 0);
	for (int32_t i = 0; i < akyvmix01_floor_count; i++)
		add(23, (uint16_t)akyvmix01_floors[i], 0, 0, 0);
	const AkyVMix01MineTime& m = akyvmix01_mine;
	const ITEM_INFO* mine = AkyVMix01TrapItem(m.item);
	if (m.on && mine)
		add(24, (uint16_t)m.item, (uint16_t)m.seconds, (uint16_t)(m.counter & 0xffff),
		    (uint16_t)((m.counter >> 16) | ((m.put_back ? m.flag : (uint8_t)mine->item_flags[0]) << 8)));
	for (int32_t i = 0; i < akyvmix01_grenade_count; i++) {
		const AkyVMix01GrenadeTime& g = akyvmix01_grenades[i];
		const ITEM_INFO* item = AkyVMix01TrapItem(g.item);
		if (!item || (item->flags & IFL_CLEARBODY) || (!g.endless && !g.put_back && !item->item_flags[1]))
			continue;
		add(25, (uint16_t)g.item, (uint16_t)(g.put_back ? g.left : item->item_flags[1]), g.endless, g.put_back ? g.hidden : !item->mesh_bits);
	}
	return at;
}

static bool AkyVMix01ReadEffectWords(const uint16_t* w) {
	const int32_t i = w[1] & 0xff;
	switch (w[0]) {
		case 18:
			if (i < AKYVMIX01_EFFECT_PLACES && w[2] < (uint16_t)level_items) {
				AkyVMix01SprinklerPlace& p = akyvmix01_sprinklers[i];
				p.on = (uint8_t)(w[1] >> 8);
				p.item = (int16_t)w[2];
				p.shower = (int16_t)w[3];
				p.drip = (int16_t)w[4];
			}
			return true;
		case 19:
			if (i < AKYVMIX01_EFFECT_PLACES)
				akyvmix01_sprinklers[i].counter = (int32_t)((uint32_t)w[2] | ((uint32_t)w[3] << 16));
			return true;
		case 20:
		case 21:
			if (i < AKYVMIX01_EFFECT_PLACES && w[2] < (uint16_t)level_items) {
				AkyVMix01EmitterPlace& p = (w[0] == 20 ? akyvmix01_flames : akyvmix01_steams)[i];
				p.on = (uint8_t)(w[1] >> 8);
				p.item = (int16_t)w[2];
				p.pause = (uint8_t)w[3];
				p.blow = (uint8_t)(w[3] >> 8);
				p.size = (int16_t)w[4];
			}
			return true;
		case 22:
			if (w[1] < (uint16_t)level_items) {
				akyvmix01_rope.on = 1;
				akyvmix01_rope.item = (int16_t)w[1];
				akyvmix01_rope.seconds = (int16_t)w[2];
				akyvmix01_rope.state = (uint8_t)w[3];
			}
			return true;
		case 23:
			if (w[1] < (uint16_t)level_items)
				AkyVMix01KeepFloor(w[1], true);
			return true;
		case 24:
			if (w[1] < (uint16_t)level_items) {
				AkyVMix01MineTime& m = akyvmix01_mine;
				m.on = 1;
				m.item = (int16_t)w[1];
				m.seconds = (int16_t)w[2];
				m.counter = (int32_t)w[3] | ((w[4] & 0xff) << 16);
				m.flag = (uint8_t)(w[4] >> 8);
				m.put_back = true;
			}
			return true;
		case 25:
			if (w[1] < (uint16_t)level_items) {
				if (AkyVMix01GrenadeTime* g = AkyVMix01FindGrenade(w[1], true)) {
					g->left = (int16_t)w[2];
					g->endless = (uint8_t)w[3];
					g->hidden = w[4] != 0;
					g->put_back = true;
				}
			}
			return true;
		default:
			return false;
	}
}

// --- the twelve flipeffects on enemies (log 1301) ---------------------------------
//
// 535 0x100044dc, 541 0x10004abc, 544 0x10004e0e, 545 0x10004eb8, 546 0x10004f62,
// 547 0x10004fe0, 549 0x1000523e, 550 0x10005341, 551 0x100053ea, 552 0x100054c1,
// 553 0x100055aa, 557 0x10005cc8 (table 0x10009010 + 4 x (n - 500)); what they do every
// frame, before the items' control, is in cbCycleBegin (0x100165c7 .. 0x100167aa and
// 0x10016aea .. 0x10016b43). <&> is the whole word, a PARAM_OBJECT_ADDITIONAL record
// {id, moveable, additional1, additional2}. All but 535, 541 and 546 HOLD one of the
// creature's item_flags - its control routine's own counters - until they are ended:
//
//   535  Ahmet's place when the scales reset: sector x / z = additional1 / 2 + 1.
//   541  vitality in percent of the slot's: additional2 5 set, 6 add (to the full), 7 take.
//   544  the enemy jeep's speed ([0]) = additional1; additional2 8 on, 9 off.
//   545  its seconds between two grenades: at 149 in [2], the frame after a shot; 8 / 9.
//   546  its next grenade in additional1 seconds ([2]), once.
//   547  no grenades ([2] held at 1): 3 on, 4 off.
//   549  the fire wraith ([1]): additional1 1 ignites at every touch, 2 never, both unhurt by
//        water, 3 never and hurt by water; 8 / 9.
//   550  the ice wraith unhurt by water ([1] held at 1); 8 / 9.
//   551  a wraith's own way ([3], its pitch's turn): additional1 < 0 up, > 0 down, 0 level; 8 / 9.
//   552  beetles out of a wall ([2]): additional1 1 fast, 2 slow; 8 on, 4 (not 9) off.
//   553  the fish emitter's seconds between two fish ([1]); 8 / 9.
//   557  the laser head, additional2: 1 / 3 / 6 rise, search, attack once, 4 / 7 search, attack
//        held (none of them on a head whose eyes are shot), 2 / 5 / 8 the three held on such a
//        head, 9 its end; 10 its charge ([3]) held at additional1, 11 at 91 (it shoots); 12 off.
//
// CORRECTED:
//  1. Each keeps ONE creature: naming a second one let the first go, and a record that ends
//     (or names the wrong kind) moves the hold to its own creature. Here every creature keeps
//     its own. (The plugin's block in a savegame carries the one named last.)
//  2. 544 also drives a PARKED jeep: it rolls out of its place and is put back, over and
//     over. Here it is held while the jeep drives.
//  3. 546 with 545 on: a wait of five seconds or more passes 149 on its way down and was taken
//     for a shot just fired - 545's pause started over. Here not.
//  4. 549's end leaves its 10000 in the wraith's contact counter, which sinks by one a frame: each
//     touch went on igniting her for more than a minute. Here the counter is 0 again.
//  5. Seconds x 30 in 16 bits turn negative from 1093 s on. Here 32767 frames are the most.
// Also: 541 leaves alone what has no vitality - a wraith's hit points are the item it hunts.

enum {
	AKYVMIX01_HOLD_JEEP_SPEED,     // 544
	AKYVMIX01_HOLD_JEEP_PAUSE,     // 545
	AKYVMIX01_HOLD_JEEP_FRIEND,    // 547
	AKYVMIX01_HOLD_FIRE_WRAITH,    // 549
	AKYVMIX01_HOLD_ICE_WRAITH,     // 550
	AKYVMIX01_HOLD_WRAITH_WAY,     // 551
	AKYVMIX01_HOLD_BEETLES,        // 552
	AKYVMIX01_HOLD_FISH_PAUSE,     // 553
	AKYVMIX01_HOLD_LASER_HEAD,     // 557
	AKYVMIX01_HOLD_NO_TOUCH,       // 540, a flipeffect on Lara (log 1302)
};
static_assert(AKYVMIX01_HOLD_NO_TOUCH + 1 == AKYVMIX01_ENEMY_HOLDS, "one place in the plugin's block each");

static AkyVMix01EnemyHold akyvmix01_enemy_holds[128];   // in the order they were named
static int32_t akyvmix01_enemy_hold_count = 0;

static void AkyVMix01ResetEnemies() {
	akyvmix01_enemy_hold_count = 0;
}

static AkyVMix01EnemyHold* AkyVMix01FindEnemyHold(int32_t kind, int32_t item_index) {
	for (int32_t i = 0; i < akyvmix01_enemy_hold_count; i++) {
		if (akyvmix01_enemy_holds[i].kind == kind && akyvmix01_enemy_holds[i].item == item_index)
			return &akyvmix01_enemy_holds[i];
	}
	return NULL;
}

// `on` 0 ends it. The newest is the last in the list: the one the plugin's block carries.
static void AkyVMix01HoldEnemy(int32_t kind, int32_t item_index, uint8_t on, int16_t value) {
	AkyVMix01EnemyHold h = {};
	if (AkyVMix01EnemyHold* old = AkyVMix01FindEnemyHold(kind, item_index)) {
		h.armed = old->armed;
		const int32_t at = (int32_t)(old - akyvmix01_enemy_holds);
		memmove(old, old + 1, (size_t)(akyvmix01_enemy_hold_count - at - 1) * sizeof(*old));
		akyvmix01_enemy_hold_count--;
	}
	if (!on)
		return;
	if (akyvmix01_enemy_hold_count >= (int32_t)(sizeof(akyvmix01_enemy_holds) / sizeof(akyvmix01_enemy_holds[0]))) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01: more than %d creatures held by its flipeffects at once - item %d is not", akyvmix01_enemy_hold_count, item_index);
		return;
	}
	h.kind = (uint8_t)kind;
	h.on = on;
	h.item = (int16_t)item_index;
	h.value = value;
	akyvmix01_enemy_holds[akyvmix01_enemy_hold_count++] = h;
}

static int16_t AkyVMix01Frames(int32_t seconds) {
	const int32_t frames = seconds * 30;   // CORRECTED (5)
	return (int16_t)(frames > 32767 ? 32767 : frames < -32768 ? -32768 : frames);
}

static bool AkyVMix01IsEnemyFlipEffect(uint16_t flip_number) {
	switch (flip_number) {
		case 535: case 541: case 544: case 545: case 546: case 547: case 549: case 550: case 551: case 552: case 553: case 557:
			return true;
		default:
			return false;
	}
}

static bool NGAkyVMix01EnemyFlipEffect(uint16_t flip_number, uint16_t record_id) {
	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no PARAM_OBJECT_ADDITIONAL record %u in this level", (uint32_t)flip_number,
		      (uint32_t)record_id);
		return true;
	}
	const uint16_t object = record->words[1];
	const int16_t add1 = (int16_t)record->words[2];
	const int16_t add2 = (int16_t)record->words[3];
	int32_t item_index;
	ITEM_INFO* item = AkyVMix01RecordItem(flip_number, record_id, object, &item_index);
	if (!item)
		return true;
	const int16_t slot = item->object_number;
	const bool on = add2 == 8, off = add2 == 9;

	switch (flip_number) {
		case 535:
			if (slot != AHMET)
				return true;
			item->item_flags[0] = (int16_t)(add1 + 1);
			item->item_flags[2] = (int16_t)(add2 + 1);
			AkyVMix01ObjectTrace(535, record_id, "Ahmet's next place, sector", item->item_flags[0], item->item_flags[2]);
			return true;

		case 541: {
			const int32_t full = objects[slot].hit_points;
			if (full <= 0 || (slot >= WRAITH1 && slot <= WRAITH4)) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 541: record %u names moveable id %u (slot %d), which has no vitality", (uint32_t)record_id,
				      (uint32_t)object, (int32_t)slot);
				return true;
			}
			const int32_t part = full * add1 / 100;
			const int16_t was = item->hit_points;
			if (add2 == 5)
				item->hit_points = (int16_t)part;
			else if (add2 == 6)
				item->hit_points = (int16_t)(was + part > full ? full : was + part);
			else if (add2 == 7)
				item->hit_points = (int16_t)(was - part < 0 ? 0 : was - part);
			AkyVMix01ObjectTrace(541, record_id, "vitality from / to", was, item->hit_points);
			return true;
		}

		case 544:
			if (slot != ENEMY_JEEP || (!on && !off))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_JEEP_SPEED, item_index, on, add1);
			break;

		case 545:
			if (slot != ENEMY_JEEP || (!on && !off))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_JEEP_PAUSE, item_index, on, add1);
			break;

		case 546:
			if (slot != ENEMY_JEEP)
				return true;
			item->item_flags[2] = AkyVMix01Frames(add1);
			if (AkyVMix01EnemyHold* pause = AkyVMix01FindEnemyHold(AKYVMIX01_HOLD_JEEP_PAUSE, item_index))
				pause->armed = 0;   // CORRECTED (3)
			AkyVMix01ObjectTrace(546, record_id, "next grenade: jeep / frames", item_index, item->item_flags[2]);
			return true;

		case 547:
			if (slot != ENEMY_JEEP || (add2 != 3 && add2 != 4))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_JEEP_FRIEND, item_index, add2 == 3, 1);
			break;

		case 549:
			if (slot != WRAITH1 || (!on && !off) || (on && (add1 < 1 || add1 > 3)))
				return true;
			if (off && AkyVMix01FindEnemyHold(AKYVMIX01_HOLD_FIRE_WRAITH, item_index))
				item->item_flags[1] = 0;   // CORRECTED (4)
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_FIRE_WRAITH, item_index, on, add1 == 1 ? 10000 : add1 == 2 ? 1 : -2);
			break;

		case 550:
			if (slot != WRAITH2 || (!on && !off))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_ICE_WRAITH, item_index, on, 1);
			break;

		case 551:
			if (slot < WRAITH1 || slot > WRAITH4 || (!on && !off))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_WRAITH_WAY, item_index, on, add1);
			break;

		case 552:
			if (slot != LITTLE_BEETLE || (!on && add2 != 4) || (on && add1 != 1 && add1 != 2))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_BEETLES, item_index, on, add1 == 2 ? 1 : 0);
			break;

		case 553:
			if (slot != FISH_EMITTER || (!on && !off))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_FISH_PAUSE, item_index, on, add1);
			break;

		case 557: {
			if (slot != LASER_HEAD)
				return true;
			const bool shot = item->item_flags[0] == 3;
			switch (add2) {
				case 1: case 3: case 6:
					if (!shot)
						item->item_flags[0] = (int16_t)(add2 == 1 ? 0 : add2 == 3 ? 1 : 2);
					break;
				case 4: case 7:
					if (!shot)
						AkyVMix01HoldEnemy(AKYVMIX01_HOLD_LASER_HEAD, item_index, 1, add2 == 4 ? 1 : 2);
					break;
				case 2: case 5: case 8:
					if (shot)
						AkyVMix01HoldEnemy(AKYVMIX01_HOLD_LASER_HEAD, item_index, 1, add2 == 2 ? 0 : add2 == 5 ? 1 : 2);
					break;
				case 9:
					item->item_flags[0] = 3;
					break;
				case 10: case 11:
					AkyVMix01HoldEnemy(AKYVMIX01_HOLD_LASER_HEAD, item_index, 2, add2 == 10 ? add1 : 91);
					break;
				case 12:
					AkyVMix01HoldEnemy(AKYVMIX01_HOLD_LASER_HEAD, item_index, 0, 0);
					break;
				default:
					break;
			}
			AkyVMix01ObjectTrace(557, record_id, "laser head / status", item_index, add2);
			return true;
		}

		default:
			return false;
	}
	AkyVMix01ObjectTrace(flip_number, record_id, on || add2 == 3 ? "HOLD, creature / value" : "END, creature / value", item_index, add1);
	return true;
}

// cbCycleBegin, 0x100165c7 .. 0x100167aa and 0x10016aea .. 0x10016b43, in its order.
static void AkyVMix01EnemiesCycleBegin() {
	for (int32_t kind = 0; akyvmix01_enemy_hold_count && kind < AKYVMIX01_ENEMY_HOLDS; kind++) {
		for (int32_t i = 0; i < akyvmix01_enemy_hold_count; i++) {
			AkyVMix01EnemyHold& h = akyvmix01_enemy_holds[i];
			ITEM_INFO* item;
			if (h.kind != kind || (item = AkyVMix01TrapItem(h.item)) == NULL)
				continue;
			int16_t* const f = item->item_flags;
			switch (kind) {
				case AKYVMIX01_HOLD_JEEP_SPEED:
					// CORRECTED (2): 0 and 2 are the jeep standing.
					if (item->current_anim_state != 0 && item->current_anim_state != 2)
						f[0] = h.value;
					break;
				case AKYVMIX01_HOLD_JEEP_PAUSE:
					if (!f[2])
						h.armed = 1;
					if (f[2] == 149 && h.armed) {
						f[2] = AkyVMix01Frames(h.value);
						h.armed = 0;
						AkyVMix01ObjectTrace(545, 0, "has shot: jeep / frames", h.item, f[2]);
					}
					break;
				case AKYVMIX01_HOLD_JEEP_FRIEND:
					f[2] = 1;
					break;
				case AKYVMIX01_HOLD_FIRE_WRAITH:
				case AKYVMIX01_HOLD_ICE_WRAITH:
					f[1] = h.value;
					break;
				case AKYVMIX01_HOLD_WRAITH_WAY:
					f[3] = h.value;
					break;
				case AKYVMIX01_HOLD_BEETLES:
					f[2] = h.value;
					break;
				case AKYVMIX01_HOLD_FISH_PAUSE:
					if (!f[1])
						h.armed = 1;
					else if (h.armed) {
						f[1] = AkyVMix01Frames(h.value);
						h.armed = 0;
						AkyVMix01ObjectTrace(553, 0, "a fish: emitter / frames", h.item, f[1]);
					}
					break;
				case AKYVMIX01_HOLD_LASER_HEAD:
					f[h.on == 2 ? 3 : 0] = h.value;
					break;
				case AKYVMIX01_HOLD_NO_TOUCH:
					item->touch_bits = 0;
					break;
			}
		}
	}
}

// The plugin's block: one creature each, the newest.
void NGAkyVMix01GetEnemyHolds(AkyVMix01EnemyHold* out) {
	memset(out, 0, AKYVMIX01_ENEMY_HOLDS * sizeof(*out));
	for (int32_t i = 0; i < akyvmix01_enemy_hold_count; i++)
		out[akyvmix01_enemy_holds[i].kind] = akyvmix01_enemy_holds[i];
}

void NGAkyVMix01SetEnemyHolds(const AkyVMix01EnemyHold* in) {
	AkyVMix01ResetEnemies();
	for (int32_t kind = 0; kind < AKYVMIX01_ENEMY_HOLDS; kind++) {
		if (!in[kind].on || !AkyVMix01TrapItem(in[kind].item))
			continue;
		AkyVMix01HoldEnemy(kind, in[kind].item, in[kind].on, in[kind].value);
		akyvmix01_enemy_holds[akyvmix01_enemy_hold_count - 1].armed = in[kind].armed;
	}
}

// --- the four actions (log 1301) ---------------------------------------------------
//
// 150 0x10009194, 151 0x100091ea, 152 0x1000928c, 153 0x100092b0 (cbActionMine 0x10009170,
// table 0x1000930c): 150 / 151 give a living creature AI_GUARD / take GUARD, MODIFY and PATROL1 from
// it, 152 puts the Guide's torch out (item_flags[1] 1: he lights it again), 153 sends the Horseman to
// the AI_FOLLOW objects. Returned as the SDK's TRET: 1 not again while Lara stays, 2 never again.
//
// CORRECTED: 152 on a Guide with no torch in his hand (0) made him light one he does not hold.
int32_t NGAkyVMix01Action(uint16_t action_number, int32_t item_index, uint32_t flags) {
	if (action_number < 150 || action_number > 153)
		return 0;   // the plugin's own warning (0x100092e6)
	const int32_t answer = (flags & SCANF_BUTTON_ONE_SHOT) ? 2 : 1;
	ITEM_INFO* item = AkyVMix01TrapItem(item_index);
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 action %u: its moveable is not defined in this level", (uint32_t)action_number);
		return answer;
	}
	const int32_t ai_was = item->ai_bits, torch_was = item->item_flags[1];
	switch (action_number) {
		case 150:
			if (NGIsCreatureActive((int16_t)item_index))
				item->ai_bits |= GUARD;
			break;
		case 151:
			if (NGIsCreatureActive((int16_t)item_index))
				item->ai_bits &= ~(GUARD | MODIFY | PATROL1);
			break;
		case 152:
			if (item->object_number == GUIDE && item->item_flags[1] == 2)
				item->item_flags[1] = 1;
			break;
		case 153:
			if (item->object_number == HORSEMAN)
				item->ai_bits |= FOLLOW;
			break;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_ACTION: gc=%u action %u on item %d (slot %d): AI bits %#x -> %#x, item_flags[1] %d -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)action_number, item_index, (int32_t)item->object_number, (uint32_t)ai_was,
		        (uint32_t)item->ai_bits, torch_was, (int32_t)item->item_flags[1]);
		fflush(stderr);
	}
	return answer;
}

// --- the last five flipeffects (log 1307) ----------------------------------------
//
//   528  (0x1000381a) the load camera - what the loading picture shows when Lara leaves the level -, from
//        PARAM_LOAD_CAMERA (category 6) {id, source x, y, z, target x, y, z in tens of units, room}. No IGNORE in it.
//   537  (0x100047f5) the options' volume: (E) 1 the music's, 2 the sounds', <&> 0 - 100: TRNG's code memory 15 / 16.
//        Its place in the player's settings: NGSetCodeMemory.
//   581  (0x10008d0f) <&> 1 / 2: the level flag "train" on / off. What only a level's loading reads - the boxes, the enemy
//        jeep's routine - stays, as in the exe.
//   582  (0x10008d6e) <&> 1: Reset-Hub on for level (E) - only while none is on (its help: not with a second one) -, 2 with
//        (E) 0: off, whichever it is.
//   583  (0x10008def) <&> 1 / 2: the look camera without the look key. cbCycleBegin's end (0x100184b9) writes camera.type
//        = LOOK every frame, so Lara's head stays where the keys left it (ResetLook).
//
// CORRECTED (of six slips these two; 3: the player's own volume is kept):
//  1. 582 after a load: TRNG saves the level flags, nobody saves the level (0x7fd168) - in a new process Reset-Hub was on for
//     level 0 or the script's, so the jump kept the hub and 119 answered for the wrong level. Here: chunk 0x847B, record 27.
//  2. 528 after a load: cbLoadMyData leaves a word of 0 out (trng_akyvmix01_savedata.cpp).
//  3. 537: the volume of a level became the player's own - saved when the game is quit, for every game after it.
static uint8_t akyvmix01_look_forced = 0;     // LOCAL +0x274
static uint8_t akyvmix01_hub_level = 0;       // 582's level, 0 = none named in this level

static bool AkyVMix01IsLastFlipEffect(uint16_t flip_number) {
	return flip_number == 528 || flip_number == 537 || (flip_number >= 581 && flip_number <= 583);
}

static void AkyVMix01ResetLast() {
	akyvmix01_look_forced = 0;
	akyvmix01_hub_level = 0;
	// The title is nobody's level, and a savegame brings its own (record 28).
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME)
		NGGiveBackVolumes();
}

bool NGAkyVMix01GetLookForced() {
	return akyvmix01_look_forced != 0;
}

void NGAkyVMix01SetLookForced(bool on) {
	akyvmix01_look_forced = on ? 1 : 0;
}

static void AkyVMix01LastCycleBegin() {
	if (akyvmix01_look_forced)
		camera.type = LOOK_CAMERA;
}

static bool NGAkyVMix01LastFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	const int32_t way = timer & 0xff, e = extra & 0xff;
	switch (flip_number) {
		case 528: {
			const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_LOAD_CAMERA, (uint16_t)way);
			if (!record) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 528: no PARAM_LOAD_CAMERA record %d in this level", way);
				return true;
			}
			const uint16_t* w = record->words;
			gfLoadCam.x = 10 * (int16_t)w[1];
			gfLoadCam.y = 10 * (int16_t)w[2];
			gfLoadCam.z = 10 * (int16_t)w[3];
			gfLoadTarget.x = 10 * (int16_t)w[4];
			gfLoadTarget.y = 10 * (int16_t)w[5];
			gfLoadTarget.z = 10 * (int16_t)w[6];
			gfLoadRoom = (uint8_t)w[7];
			break;
		}
		case 537:
			if (e == 1 || e == 2)
				NGSetCodeMemory(e == 1 ? 15 : 16, way);
			break;
		case 581:
			if (way == 1)
				gfLevelFlags |= GF_TRAIN;
			else if (way == 2)
				gfLevelFlags &= (uint16_t)~GF_TRAIN;
			break;
		case 582:
			if (gfLevelFlags & GF_RESETHUB) {
				if (way == 2 && e == 0) {
					gfLevelFlags &= (uint16_t)~GF_RESETHUB;
					akyvmix01_hub_level = 0;
				}
			} else if (way == 1 && e >= 1) {
				gfLevelFlags |= GF_RESETHUB;
				gfResetHubDest = (uint8_t)e;
				akyvmix01_hub_level = (uint8_t)e;
			}
			break;
		case 583:
			if (way == 1 || way == 2)
				akyvmix01_look_forced = way == 1 ? 1 : 0;
			break;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_LASTFLIP: gc=%u flipeffect %u <&> %d (E) %d; load camera (%d, %d, %d) -> (%d, %d, %d) room %d, volumes %d %d, level flags %#x, Reset-Hub for %d, look %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)flip_number, way, e, gfLoadCam.x, gfLoadCam.y, gfLoadCam.z, gfLoadTarget.x,
		        gfLoadTarget.y, gfLoadTarget.z, (int32_t)gfLoadRoom, NGGetCodeMemory(15), NGGetCodeMemory(16),
		        (uint32_t)gfLevelFlags, (int32_t)gfResetHubDest, (int32_t)akyvmix01_look_forced);
		fflush(stderr);
	}
	return true;
}

// Chunk 0x847B's records 26 - 29 (NGAkyVMix01ObjectWords).
static int32_t AkyVMix01LastWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub) {
	auto add = [&](uint16_t kind, uint16_t a, uint16_t b) {
		if (at + 5 > max_words)
			return;
		out[at++] = kind;
		out[at++] = a;
		out[at++] = b;
		out[at++] = 0;
		out[at++] = 0;
	};
	if (akyvmix01_look_forced)
		add(26, 1, 0);
	if (akyvmix01_hub_level && gfLevelFlags & GF_RESETHUB)
		add(27, akyvmix01_hub_level, 0);
	if (!for_hub) {
		const int32_t music = NGGetLevelVolume(0), sounds = NGGetLevelVolume(1);
		if (music >= 0 || sounds >= 0)
			add(28, (uint16_t)(music + 1), (uint16_t)(sounds + 1));
		if (akyvmix01_flycheat_switched == 1)   // off is in 0x8464
			add(29, 1, 0);
	}
	return at;
}

static bool AkyVMix01ReadLastWords(const uint16_t* w) {
	switch (w[0]) {
		case 26:
			akyvmix01_look_forced = 1;
			return true;
		case 27:
			if (w[1] >= 1 && w[1] <= 0xff && gfLevelFlags & GF_RESETHUB) {
				akyvmix01_hub_level = (uint8_t)w[1];
				gfResetHubDest = (uint8_t)w[1];
			}
			return true;
		case 28:
			for (int32_t which = 0; which < 2; which++) {
				if (w[1 + which] >= 1 && w[1 + which] <= 101)
					NGSetCodeMemory(15 + which, w[1 + which] - 1);
			}
			return true;
		case 29:
			akyvmix01_flycheat_switched = 1;
			return true;
		default:
			return false;
	}
}

// Chunk 0x847B (log 1271): a count, then five words a record - kind, then:
//   1 a place of 555: place, seconds, item, on | armed << 8
//   2 a platform of 570 on its way: item, 1 when it is the one the plugin's block names
//   3 a slot's MIP distance (539): slot, object_mip
//   4 a slot's shatterable meshes (576): slot, mask (2), 1 when it is the plugin's
//   5 an item's OCB and flags (556, 573 - 575): item, OCB, flags
//   6 a place of 558 (log 1298): place | on << 8, item, speed x, speed z
//   7 a place of 559: place | on << 8, item, ticks, done
//   8 a Joby spike 560 / 561 hold: item, speed held | length held << 8, speed, length
//   9 563's block: item, seconds, counter, on
//  10 a creature 544 - 557 and 540 hold (log 1301, 1302): kind | on << 8, item, value, armed - in the order named
//  11 516 and 518 (log 1302): 1 on, 2 held, 4 saved, 8 the level before's, 0x10 endless dash; the tank's air, the
//     saved air, the level before's
//  12 510's flare: the frames its age is still held
//  13 515: asked for | running << 8, the way running, tick
//  14 a switch 536 counts: set | at the last frame << 8, item, animation on | off << 8, times
//  15 an object 534 gave another slot: set, item, slot
//  16 an object 534's mark is on: item, the OCB it had
//  17 a field 584 changed (log 1304): item of the inventory, field 0 - 6, the record's word
//  18 a sprinkler of 564 (log 1306): place | on << 8, item, shower, drip; 19 its counter: place, low word, high word
//  20 a flame emitter of 568: place | on << 8, item, pause | blow << 8, length; 21 a steam emitter of 569, the same
//  22 566's fire rope: item, seconds, state; 23 a floor 567 keeps from burning: item
//  24 571's mine: item, seconds, counter's low word, its high word | item_flags[0] << 8
//  25 a grenade of 572: item, frames left, for ever, its mesh is gone
//  26 583's look camera is on (log 1307); 27 582's level; 28 the volumes a trigger set: music + 1, sounds + 1 (0 the
//     player's own); 29 519 switched the fly cheat on
// 11, 12, 17, 28 and 29 are the game's, not a level's: not in a hub's level block.
// The plugin's own block carries the first two, one slot of the fourth, one spike of the
// eighth, one creature a kind of the tenth, one floor of 23, the endless one of 25 and all of 6, 7, 9, 18 - 24 and 26 too.
int32_t NGAkyVMix01ObjectWords(uint16_t* out, int32_t max_words, bool for_hub) {
	int32_t n = 0;
	int32_t at = 1;
	auto add = [&](uint16_t kind, uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
		if (at + 5 > max_words)
			return;
		out[at++] = kind;
		out[at++] = a;
		out[at++] = b;
		out[at++] = c;
		out[at++] = d;
		n++;
	};
	for (int32_t i = 0; i < AKYVMIX01_BLOCK_PLACES; i++) {
		const AkyVMix01BlockPlace& p = akyvmix01_blocks[i];
		if (p.on || p.item || p.seconds || p.armed)
			add(1, (uint16_t)i, (uint16_t)p.seconds, (uint16_t)p.item, (uint16_t)(p.on | (p.armed << 8)));
	}
	for (int32_t i = 0; i < akyvmix01_platform_count; i++)
		add(2, (uint16_t)akyvmix01_platforms[i], akyvmix01_platforms[i] == akyvmix01_platform_last, 0, 0);
	for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
		if (akyvmix01_mip_changed[s])
			add(3, (uint16_t)s, (uint16_t)objects[s].object_mip, 0, 0);
		if (akyvmix01_shatter_changed[s])
			add(4, (uint16_t)s, (uint16_t)(objects[s].explodable_meshbits & 0xffff), (uint16_t)(objects[s].explodable_meshbits >> 16),
			    s == akyvmix01_shatter_slot);
	}
	for (int32_t i = 0; i < akyvmix01_flagged_count; i++) {
		const int32_t k = akyvmix01_flagged_items[i];
		if (k < 0 || k >= level_items || (items[k].flags & IFL_CLEARBODY))
			continue;
		add(5, (uint16_t)k, (uint16_t)items[k].trigger_flags, (uint16_t)items[k].flags, 0);
	}
	for (int32_t i = 0; i < AKYVMIX01_TRAP_PLACES; i++) {
		const AkyVMix01BallPlace& b = akyvmix01_balls[i];
		if (b.on)
			add(6, (uint16_t)(i | (b.on << 8)), (uint16_t)b.item, (uint16_t)b.x, (uint16_t)b.z);
		const AkyVMix01SpikePlace& p = akyvmix01_spikes[i];
		if (p.on)
			add(7, (uint16_t)(i | (p.on << 8)), (uint16_t)p.item, (uint16_t)p.ticks, p.done);
	}
	for (int32_t i = 0; i < akyvmix01_joby_count; i++) {
		const AkyVMix01JobyHold& h = akyvmix01_joby[i];
		add(8, (uint16_t)h.item, (uint16_t)(h.speed_held | (h.length_held << 8)), (uint16_t)h.speed, (uint16_t)h.length);
	}
	if (akyvmix01_squishy.on)
		add(9, (uint16_t)akyvmix01_squishy.item, (uint16_t)akyvmix01_squishy.seconds, (uint16_t)akyvmix01_squishy.counter, akyvmix01_squishy.on);
	for (int32_t i = 0; i < akyvmix01_enemy_hold_count; i++) {
		const AkyVMix01EnemyHold& h = akyvmix01_enemy_holds[i];
		add(10, (uint16_t)(h.kind | (h.on << 8)), (uint16_t)h.item, (uint16_t)h.value, h.armed);
	}
	const int32_t at_lara = at;
	at = AkyVMix01LaraEffectWords(out, at, max_words, for_hub);
	at = AkyVMix01InventoryWords(out, at, max_words, for_hub);
	at = AkyVMix01EffectWords(out, at, max_words);
	at = AkyVMix01LastWords(out, at, max_words, for_hub);
	n += (at - at_lara) / 5;
	if (!n || max_words < 1)
		return 0;
	out[0] = (uint16_t)n;
	return at;
}

// After the classic area (sgRestoreGame / sgRestoreLevel): the items are where it left them.
void NGAkyVMix01ReadObjectWords(const uint16_t* words, int32_t count) {
	const int32_t n = count >= 1 ? words[0] : 0;
	for (int32_t r = 0; r < n && 1 + (r + 1) * 5 <= count; r++) {
		const uint16_t* w = words + 1 + r * 5;
		switch (w[0]) {
			case 1:
				if (w[1] < AKYVMIX01_BLOCK_PLACES && w[3] < (uint16_t)level_items) {
					AkyVMix01BlockPlace& p = akyvmix01_blocks[w[1]];
					p.seconds = (int16_t)w[2];
					p.item = (int16_t)w[3];
					p.on = w[4] & 0xff;
					p.armed = (uint8_t)(w[4] >> 8);
				}
				break;
			case 2:
				if (w[1] < (uint16_t)level_items) {
					AkyVMix01AddPlatform(w[1]);
					if (w[2]) {
						akyvmix01_platform_last = (int16_t)w[1];
						akyvmix01_platform_last_running = true;
					}
				}
				break;
			case 3:
				if (w[1] < NUMBER_OBJECTS) {
					objects[w[1]].object_mip = (int16_t)w[2];
					akyvmix01_mip_changed[w[1]] = true;
				}
				break;
			case 4:
				if (w[1] < NUMBER_OBJECTS) {
					objects[w[1]].explodable_meshbits = (uint32_t)w[2] | ((uint32_t)w[3] << 16);
					akyvmix01_shatter_changed[w[1]] = true;
					if (w[4])
						akyvmix01_shatter_slot = (int16_t)w[1];
				}
				break;
			case 5:
				if (w[1] < (uint16_t)level_items && !(items[w[1]].flags & IFL_CLEARBODY)) {
					items[w[1]].trigger_flags = (int16_t)w[2];
					items[w[1]].flags = (int16_t)w[3];
					AkyVMix01NoteFlaggedItem(w[1]);
				}
				break;
			case 6:
				if ((w[1] & 0xff) < AKYVMIX01_TRAP_PLACES && w[2] < (uint16_t)level_items) {
					AkyVMix01BallPlace& b = akyvmix01_balls[w[1] & 0xff];
					b.on = (uint8_t)(w[1] >> 8);
					b.item = (int16_t)w[2];
					b.x = (int16_t)w[3];
					b.z = (int16_t)w[4];
				}
				break;
			case 7:
				if ((w[1] & 0xff) < AKYVMIX01_TRAP_PLACES && w[2] < (uint16_t)level_items) {
					AkyVMix01SpikePlace& p = akyvmix01_spikes[w[1] & 0xff];
					p.on = (uint8_t)(w[1] >> 8);
					p.item = (int16_t)w[2];
					p.ticks = (int16_t)w[3];
					p.done = (uint8_t)w[4];
				}
				break;
			case 8:
				if (w[1] < (uint16_t)level_items) {
					if (w[2] & 0xff)
						AkyVMix01HoldJoby(w[1], false, true, (int16_t)w[3]);
					if (w[2] >> 8)
						AkyVMix01HoldJoby(w[1], true, true, (int16_t)w[4]);
				}
				break;
			case 9:
				if (w[1] < (uint16_t)level_items) {
					akyvmix01_squishy.item = (int16_t)w[1];
					akyvmix01_squishy.seconds = (int16_t)w[2];
					akyvmix01_squishy.counter = (int16_t)w[3];
					akyvmix01_squishy.on = (uint8_t)w[4];
				}
				break;
			case 10:
				if ((w[1] & 0xff) < AKYVMIX01_ENEMY_HOLDS && (w[1] >> 8) && w[2] < (uint16_t)level_items) {
					AkyVMix01HoldEnemy(w[1] & 0xff, w[2], (uint8_t)(w[1] >> 8), (int16_t)w[3]);
					if (AkyVMix01EnemyHold* h = AkyVMix01FindEnemyHold(w[1] & 0xff, w[2]))
						h->armed = (uint8_t)w[4];
				}
				break;
			case 17:
				AkyVMix01ReadInventoryWords(w);
				break;
			default:
				if (!AkyVMix01ReadEffectWords(w) && !AkyVMix01ReadLastWords(w))
					AkyVMix01ReadLaraEffectWords(w);
				break;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_OBJFLIP: restored %d record(s) of chunk 0x847B\n", n);
		fflush(stderr);
	}
}

bool NGAkyVMix01FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	if (flip_number == 539 || flip_number == 555 || flip_number == 556 || flip_number == 570 ||
	        (flip_number >= 573 && flip_number <= 576)) {
		return NGAkyVMix01ObjectFlipEffect(flip_number, (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff)));
	}

	if (flip_number >= 558 && flip_number <= 563)
		return NGAkyVMix01TrapFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsEffectFlipEffect(flip_number))
		return NGAkyVMix01EffectFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsLastFlipEffect(flip_number))
		return NGAkyVMix01LastFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsLaraFlipEffect(flip_number))
		return NGAkyVMix01LaraFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsTimerFlipEffect(flip_number))
		return NGAkyVMix01TimerFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsInventoryFlipEffect(flip_number))
		return NGAkyVMix01InventoryFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsStatisticsFlipEffect(flip_number))
		return NGAkyVMix01StatisticsFlipEffect(flip_number, timer, extra);

	if (AkyVMix01IsEnemyFlipEffect(flip_number))
		return NGAkyVMix01EnemyFlipEffect(flip_number, (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff)));

	if (flip_number == AKYVMIX01_FLIPEFFECT_INFINITE_ITEM || flip_number == AKYVMIX01_FLIPEFFECT_BIG_ITEM_AMOUNT) {
		return NGAkyVMix01SetItemAmount(flip_number, (int16_t)(timer & 0xff), extra);
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_PULSING_COLOUR) {
		// The record id is the whole <&> word, as for 532.
		return NGAkyVMix01PulsingColour((uint16_t)(((extra & 0xff) << 8) | (timer & 0xff)));
	}

	switch (flip_number) {
		case AKYVMIX01_FLIPEFFECT_HORIZON:
			return NGAkyVMix01LevelFlag(flip_number, GF_HORIZON, timer & 0xff);
		case AKYVMIX01_FLIPEFFECT_COLADD_HORIZON:
			return NGAkyVMix01LevelFlag(flip_number, GF_HORIZONCOLADD, timer & 0xff);
		case AKYVMIX01_FLIPEFFECT_LENS_FLARE:
			return NGAkyVMix01LevelFlag(flip_number, GF_LENSFLARE, timer & 0xff);
		case AKYVMIX01_FLIPEFFECT_LENS_FLARE_DATA:
			return NGAkyVMix01SetLensFlare((uint16_t)(timer & 0xff));
		case AKYVMIX01_FLIPEFFECT_SUN_FADE:
			return NGAkyVMix01FadeSun((uint16_t)(timer & 0xff), (uint16_t)(extra & 0xff));
		case AKYVMIX01_FLIPEFFECT_SUN_PULSE:
			return NGAkyVMix01Pulse(flip_number, AKYVMIX01_CYCLE_SUN, (uint16_t)(timer & 0xff), (uint16_t)(extra & 0xff));
		case AKYVMIX01_FLIPEFFECT_LAYER1_PULSE:
			return NGAkyVMix01Pulse(flip_number, AKYVMIX01_CYCLE_LAYER1, (uint16_t)(timer & 0xff), (uint16_t)(extra & 0xff));
		case AKYVMIX01_FLIPEFFECT_LAYER2_PULSE:
			return NGAkyVMix01Pulse(flip_number, AKYVMIX01_CYCLE_LAYER2, (uint16_t)(timer & 0xff), (uint16_t)(extra & 0xff));
		default:
			break;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_SUN_AXIS) {
		return NGAkyVMix01MoveSunAxis((uint16_t)(timer & 0xff), (uint16_t)(extra & 0xff));
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_SUN_COMPLEX) {
		return NGAkyVMix01MoveSun((uint16_t)(((extra & 0xff) << 8) | (timer & 0xff)));
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_LOAD_CROSSBOW_AMMO) {
		// <&> 1 / 2 / 3 = normal / poisoned / explosive. The plugin replaces
		// the whole byte, and only when it is one of six values: the crossbow
		// present with ONE ammunition chosen, with or without the lasersight
		// (9, 0x11, 0x21; 0xd, 0x15, 0x25). Without the weapon it does nothing.
		const int32_t carried = lara.crossbow_type_carried & 0xff;
		const int32_t sight = carried & W_LASERSIGHT;
		const int32_t rest = carried & ~W_LASERSIGHT;
		if (timer >= 1 && timer <= 3 &&
		        (rest == (W_PRESENT | W_AMMO1) || rest == (W_PRESENT | W_AMMO2) || rest == (W_PRESENT | W_AMMO3))) {
			lara.crossbow_type_carried =
			    (int8_t)(W_PRESENT | sight | ((timer == 1) ? W_AMMO1 : (timer == 2) ? W_AMMO2 : W_AMMO3));
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_FLIP508: GlobalCounter=%u ammo type %d asked, crossbow byte %#x -> %#x\n",
			        (uint32_t)GlobalCounter, (int32_t)timer, (uint32_t)carried,
			        (uint32_t)(lara.crossbow_type_carried & 0xff));
			fflush(stderr);
		}
		return true;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_GET_ON_VEHICLE) {
		// The record id is the whole <&> word, as for 532.
		return NGAkyVMix01GetOnVehicle((uint16_t)(((extra & 0xff) << 8) | (timer & 0xff)));
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_ENEMY_INVULNERABLE || flip_number == AKYVMIX01_FLIPEFFECT_ENEMY_POISONED) {
		return NGAkyVMix01EnemyStateFlipEffect(flip_number, timer);
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_BADDY_AMMO) {
		return NGAkyVMix01BaddyAmmoFlipEffect(timer);
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_MUTANT_RAGE) {
		return NGAkyVMix01MutantRageFlipEffect(timer);
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_EXTRACT_WEAPON) {
		return NGAkyVMix01ExtractWeapon(timer);
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_LOAD_GRENADE_AMMO) {
		// <&> 1/2/3 = Normal/Super/Flash. Selecting an ammo type mid-game,
		// even with the weapon in hand — exactly what the choose-ammo menu
		// sets. No effect without the weapon (the .trg's own note).
		if (timer >= 1 && timer <= 3 && (lara.grenade_type_carried & W_PRESENT)) {
			lara.grenade_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);
			lara.grenade_type_carried |= (timer == 1) ? W_AMMO1 : (timer == 2) ? W_AMMO2 : W_AMMO3;
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX01_FLIP507: grenade gun loaded with ammo type %d\n", (int32_t)timer);
				fflush(stderr);
			}
		}
		return true;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_ENABLE_FLYCHEAT) {
		// <&> 1 = Enable, 2 = Disable. Anything else is left alone rather than
		// guessed at.
		if (timer == 1 || timer == 2) {
			akyvmix01_flycheat_enabled = (timer == 1);
			akyvmix01_flycheat_switched = (uint8_t)timer;
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX01_FLIP519: GlobalCounter=%u flycheat (DOZY) %s\n",
				        (uint32_t)GlobalCounter, akyvmix01_flycheat_enabled ? "ENABLED" : "DISABLED");
				fflush(stderr);
			}
		}
		return true;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_ALL_WALLS_CLIMBABLE) {
		if (timer == 1 || timer == 2) {
			akyvmix01_all_walls_climbable = (timer == 1);
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX01_FLIP529: GlobalCounter=%u all walls climbable %s\n",
				        (uint32_t)GlobalCounter, akyvmix01_all_walls_climbable ? "ENABLED" : "DISABLED");
				fflush(stderr);
			}
		}
		return true;
	}

	if (flip_number == AKYVMIX01_FLIPEFFECT_GET_OUT_OF_VEHICLE) {
		// <&> is the ID of a Parameters=PARAM_GET_VEHICLE record (the plugin's
		// .trg: "#REPEAT#Parameters=PARAM_GET_VEHICLE,#1#1024"), and the WAY
		// Lara leaves the vehicle is that record's flags word - handler
		// 0x10003caa in Movement At The Monastery's build:
		//
		//     Get(GET_INFO_LARA); Get(GET_SLOT, vehicle slot); Get(GET_ITEM, vehicle)
		//     record = Get(GET_MY_PARAMETER_COMMAND, 8, <&>)
		//     flags = low byte of field 1,  ocb = field 4
		//     if (flags == 1 && Lara drives a vehicle)        ; the sudden exit
		//         vehicle->speed = 0;  lara.vehicle = -1
		//         flipeffect 169 (force animation 103)
		//         if (ocb != IGNORE) flipeffect 79 (move Lara to that LARA_START_POS)
		//     if ((flags & 2) && Lara drives a vehicle)       ; the animated exit
		//         keyboard off, the dismount key simulated; bits 4 / 8 = the side
		//
		// Until review round 2 (entry 13) the port read the way out of <&>
		// itself ("1 = sudden"). Movement At The Monastery's only record is
		// id 1 with flags 1 and no OCB, so that game sees no change.
		//
		// The body of the sudden exit below is the port's (log of 2026-08-06,
		// confirmed in play): it also clears the goal state, the hands and the
		// fall speed, which the plugin leaves to its forced animation. Its
		// per-frame follow-up (0x10015704) holds the vehicle's speed at 0 until
		// the player gives gas again: here the vehicle stands (log 1310).
		// The record id is the plugin's whole <&> word, (E) << 8 | timer
		// (0x10001b94: `shl ecx,8 / or ecx,esi`; the .trg lists ids 1-1024).
		// Until log 888 only the timer byte was read; MatM's one use is id 1.
		const uint16_t record_id = (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff));
		const AkyVMix01ParamRecord* record =
		    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_GET_VEHICLE, record_id);
		if (!record) {
			NGLog(NG_LOG_TYPE_ERROR,
			      "AkyVMix01 flipeffect 532: no Parameters=PARAM_GET_VEHICLE record with id %d on this level - nothing done",
			      (int32_t)record_id);
			return true;
		}
		const int32_t way = record->words[1] & 0xff;
		const uint16_t start_pos_ocb = record->words[4];
		const bool driving = lara.vehicle != NO_ITEM;

		if (way == AKYVMIX01_GET_VEHICLE_SUDDEN && driving) {
			items[lara.vehicle].speed = 0;
			if (items[lara.vehicle].object_number == T4PlusGetMotorbikeSlotID())
				BikeStandStill(&items[lara.vehicle]);
			else if (items[lara.vehicle].object_number == T4PlusGetJeepSlotID())
				JeepStandStill(&items[lara.vehicle]);
			lara.vehicle = NO_ITEM;
			lara.gun_status = LG_NO_ARMS;
			lara_item->anim_number = LARA_ANIM_BREATH;
			lara_item->frame_number = anims[LARA_ANIM_BREATH].frame_base;
			lara_item->current_anim_state = AS_STOP;
			lara_item->goal_anim_state = AS_STOP;
			lara_item->required_anim_state = 0;
			lara_item->pos.x_rot = 0;
			lara_item->pos.z_rot = 0;
			lara_item->speed = 0;
			lara_item->fallspeed = 0;
			// The whole word, as the plugin's service call passes it: the
			// high byte is 79's (E). Until log 888 it was cut to the low
			// byte. The IGNORE test is the one the plugin means but cannot
			// make (see NGAkyVMix01GetOnVehicle).
			if (start_pos_ocb != 0xffff) {
				NGPerformTRNGFlipEffect(79, (int16_t)start_pos_ocb, 0);
			}
		} else if ((way & AKYVMIX01_GET_VEHICLE_ANIMATED) && driving) {
			NGAkyVMix01StartVehicleExit((int16_t)record->words[2], (uint8_t)way);
		}

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_FLIP532: GlobalCounter=%u record id %d flags %#x ocb %d: %s, lara.vehicle now %d\n",
			        (uint32_t)GlobalCounter, (int32_t)record_id, (uint32_t)way,
			        start_pos_ocb == 0xffff ? -1 : (int32_t)start_pos_ocb,
			        !driving ? "Lara drives nothing" :
			        way == AKYVMIX01_GET_VEHICLE_SUDDEN ? "IMMEDIATE" :
			        (way & AKYVMIX01_GET_VEHICLE_ANIMATED) ? "animated" : "no way named",
			        (int32_t)lara.vehicle);
			fflush(stderr);
		}
		return true;
	}

	if (flip_number != AKYVMIX01_FLIPEFFECT_EARTHQUAKE) {
		return false;
	}

	const AkyVMix01EarthquakeRecord* record = NULL;
	for (int32_t i = 0; i < akyvmix01_earthquake_records.Count(); i++) {
		if (akyvmix01_earthquake_records[i].id == (uint16_t)timer &&
		        akyvmix01_earthquake_records[i].level == (uint32_t)gfCurrentLevel) {
			record = &akyvmix01_earthquake_records[i];
			break;
		}
	}

	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flip 538: no earthquake Parameters record %d", (int32_t)timer);
		return true;
	}

	// 0x10004843: every call first clears "keep shaking" and the sound mark,
	// then acts on the record's type and on (E) - 1 start, 2 stop:
	//   type 1  start: one jolt of -intensity, which the engine lets die away;
	//           the sound is marked to stop when it has
	//   type 2  start: the timed action above (duration x 30 ticks, or until
	//           stopped when the record names no duration); stop: nothing more
	//           than the cleared flag - the action ends itself
	//   type 3  start: ONE write of +intensity (a positive camera.bounce is
	//           tomb4's single vertical kick) and the sound with (E) 31
	// The sound is TRNG's flipeffect 70, a looping playback that lasts until
	// flipeffect 72 stops it.
	akyvmix01_quake.active = false;
	akyvmix01_quake.stop_sound = false;
	akyvmix01_quake.ended = false;
	akyvmix01_quake.type = record->type;
	akyvmix01_quake.intensity = record->intensity;
	akyvmix01_quake.sound = record->sound_id;
	akyvmix01_quake.duration = (uint16_t)record->duration_seconds;
	akyvmix01_quake.sound_word = record->sound_id < 0 ? 0xffff : (uint16_t)record->sound_id;

	if (extra == 1) {
		switch (record->type) {
			case 1:
				if (record->sound_id >= 0) {
					akyvmix01_quake.stop_sound = true;
					NGPerformTRNGFlipEffect(70, (int16_t)(record->sound_id & 0xff), 0);
				}
				camera.bounce = -record->intensity;
				break;
			case 2:
				akyvmix01_quake.active = true;
				akyvmix01_quake.running = true;
				if (record->sound_id >= 0) {
					NGPerformTRNGFlipEffect(70, (int16_t)(record->sound_id & 0xff), 0);
				}
				akyvmix01_quake.frames_left =
				    (record->duration_seconds != -1) ? (uint16_t)(record->duration_seconds * 30) : -1;
				break;
			case 3:
				if (record->sound_id >= 0) {
					NGPerformTRNGFlipEffect(70, (int16_t)((record->sound_id & 0xff) | 0x1f00), 0);
				}
				camera.bounce = record->intensity;
				break;
			default:
				break;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_QUAKE: GlobalCounter=%u flip 538 record %d (E)=%d: type=%d intensity=%d frames_left=%d sound=%d running=%d active=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)timer, (int32_t)extra, akyvmix01_quake.type, akyvmix01_quake.intensity,
		        akyvmix01_quake.frames_left, akyvmix01_quake.sound, akyvmix01_quake.running ? 1 : 0,
		        akyvmix01_quake.active ? 1 : 0);
		fflush(stderr);
	}

	return true;
}

static bool AkyVMix01IsObjectCondition(uint16_t condition_code);
static bool AkyVMix01IsLaraCondition(uint16_t condition_code);
static bool AkyVMix01IsEnemyCondition(uint16_t condition_code);
static bool AkyVMix01IsTrapCondition(uint16_t condition_code);
static bool AkyVMix01IsTimerCondition(uint16_t condition_code);
static bool AkyVMix01IsInventoryCondition(uint16_t condition_code);
static bool AkyVMix01IsStatisticsCondition(uint16_t condition_code);
static bool AkyVMix01IsEffectCondition(uint16_t condition_code);
static bool AkyVMix01IsLastCondition(uint16_t condition_code);

bool NGAkyVMix01IsConditionImplemented(uint16_t condition_code) {
	return AkyVMix01IsObjectCondition(condition_code) || AkyVMix01IsLaraCondition(condition_code) ||
	       AkyVMix01IsEnemyCondition(condition_code) || AkyVMix01IsTrapCondition(condition_code) ||
	       AkyVMix01IsTimerCondition(condition_code) || AkyVMix01IsInventoryCondition(condition_code) ||
	       AkyVMix01IsStatisticsCondition(condition_code) || AkyVMix01IsEffectCondition(condition_code) ||
	       AkyVMix01IsLastCondition(condition_code) ||
	       condition_code == AKYVMIX01_CONDITION_STATIC_WHOLENESS ||
	       condition_code == AKYVMIX01_CONDITION_LARA_DRIVING ||
	       condition_code == AKYVMIX01_CONDITION_ENEMY_VITALITY ||
	       condition_code == AKYVMIX01_CONDITION_WEAPON_HOLSTER_POSITION ||
	       condition_code == AKYVMIX01_CONDITION_AUDIO_PLAYING ||
	       condition_code == AKYVMIX01_CONDITION_ENEMY_AI_PROPERTY ||
	       condition_code == AKYVMIX01_CONDITION_OBJECT_IN_ROOM ||
	       condition_code == AKYVMIX01_CONDITION_ORIENTATION ||
	       condition_code == AKYVMIX01_CONDITION_LARA_BURNING ||
	       condition_code == AKYVMIX01_CONDITION_ACTUAL_WEAPON ||
	       condition_code == AKYVMIX01_CONDITION_BADDY_AMMO ||
	       (condition_code >= AKYVMIX01_CONDITION_HORIZON && condition_code <= AKYVMIX01_CONDITION_LAYER_PULSING) ||
	       condition_code == AKYVMIX01_CONDITION_FOG_COLOUR;
}

// PARAM_NUMBER_RELATION as the object conditions apply it: 1 equal, 2 more,
// 3 at least, 4 less, 5 at most; anything else is false.
static bool AkyVMix01NumberRelation(int32_t relation, int32_t value, int32_t number) {
	switch (relation) {
		case 1: return value == number;
		case 2: return value > number;
		case 3: return value >= number;
		case 4: return value < number;
		case 5: return value <= number;
		default: return false;
	}
}

static void AkyVMix01ReportOnce(int32_t condition, int32_t record, const char* what) {
	static int32_t reported_condition = -1, reported_record = -1;
	if (reported_condition != condition || reported_record != record) {
		reported_condition = condition;
		reported_record = record;
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition %d, record %d: %s", condition, record, what);
	}
}

// Condition 212: <#> names a PARAM_OBJECT_ADDITIONAL record - word 1 the
// moveable's NGLE id (Lara's too), word 4 a PARAM_NUMBER_RELATION record whose
// number is the room as NGLE numbers it. The plugin converts that number with
// the level's room table (an unlisted number stands for itself) and compares
// the item's room with it. Cleopatra's Tomb asks it for Lara and for three
// pushable blocks.
static bool NGAkyVMix01ConditionObjectInRoom(int32_t object) {
	const AkyVMix01ParamRecord* additional =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
	if (!additional) {
		AkyVMix01ReportOnce(212, object, "no such PARAM_OBJECT_ADDITIONAL record in this level");
		return false;
	}

	const int32_t item_index = NGScriptItemIndex(additional->words[1]);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(212, object, "its moveable is not defined in this level");
		return false;
	}

	const AkyVMix01ParamRecord* relation_record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, additional->words[4]);
	if (!relation_record) {
		AkyVMix01ReportOnce(212, object, "its PARAM_NUMBER_RELATION record does not exist");
		return false;
	}

	const int32_t relation = (int16_t)relation_record->words[1];
	const int32_t ngle_room = (int16_t)relation_record->words[2];
	int32_t room_number = ngle_room;
	if (ngle_room >= 0 && ngle_room < NG_ROOM_REMAP_TABLE_SIZE && ng_room_remap_table[ngle_room].room_index != -1) {
		room_number = ng_room_remap_table[ngle_room].room_index;
	}

	const bool result = AkyVMix01NumberRelation(relation, item->room_number, room_number);

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last_reported[AKYVMIX01_TRACE_SLOTS] = {};
		const int32_t slot = object % AKYVMIX01_TRACE_SLOTS;
		const int32_t packed = (item->room_number << 1) + (int32_t)result + 1;
		if (dbg_last_reported[slot] != packed) {
			dbg_last_reported[slot] = packed;
			fprintf(stderr, "AKYVMIX01_COND212: gc=%u record=%d item=%d in room %d, relation %d with room %d (NGLE %d) -> %d\n",
			        (uint32_t)GlobalCounter, object, item_index, (int32_t)item->room_number, relation, room_number,
			        ngle_room, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

// Condition 215: <#> names a PARAM_ORIENTATION_CONTROL record. The angle is
// turned into whole degrees - 0..359 for the horizontal one and the roll,
// and for the vertical one 0..90 looking down and 359..270 looking up - and
// tested against the record's range, which may wrap through 0 (upper limit
// below the lower). A static has a horizontal angle only. Cleopatra's Tomb
// asks it for three objects the player turns.
static bool NGAkyVMix01ConditionOrientation(int32_t object) {
	const AkyVMix01ParamRecord* record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_ORIENTATION_CONTROL, (uint16_t)object);
	if (!record) {
		AkyVMix01ReportOnce(215, object, "no such PARAM_ORIENTATION_CONTROL record in this level");
		return false;
	}

	const int32_t flags = record->words[1] & 0xff;
	const int32_t lower = (int16_t)record->words[3];
	const int32_t upper = (int16_t)record->words[4];
	int32_t degrees;

	if (flags & 8) {
		const int32_t item_index = NGScriptItemIndex(record->words[2]);
		ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
		if (!item) {
			AkyVMix01ReportOnce(215, object, "its moveable is not defined in this level");
			return false;
		}

		if (flags & 3) {
			const int32_t angle = (flags & 1) ? item->pos.y_rot : item->pos.z_rot;
			degrees = angle * 180 / 32768;
			if (angle < 0) {
				degrees += 360;
			}
		} else if (flags & 4) {
			const int32_t angle = item->pos.x_rot;
			degrees = angle > 0 ? 360 - angle * 180 / 32768 : -(angle * 180 / 32768);
		} else {
			return false;
		}
	} else if (flags & 0x10) {
		MESH_INFO* mesh = NGResolveStaticMesh(record->words[2], NULL);
		if (!mesh) {
			AkyVMix01ReportOnce(215, object, "its static is not defined in this level");
			return false;
		}
		if (!(flags & 1)) {
			return false;
		}
		degrees = (int32_t)(uint16_t)mesh->y_rot * 180 / 32768;
	} else {
		return false;
	}

	const bool result = upper < lower ? (degrees >= lower || degrees <= upper) : (degrees >= lower && degrees <= upper);

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last_reported[AKYVMIX01_TRACE_SLOTS] = {};
		const int32_t slot = object % AKYVMIX01_TRACE_SLOTS;
		const int32_t packed = (degrees << 1) + (int32_t)result + 1;
		if (dbg_last_reported[slot] != packed) {
			dbg_last_reported[slot] = packed;
			fprintf(stderr, "AKYVMIX01_COND215: gc=%u record=%d flags %#x object %d at %d degrees, range %d..%d -> %d\n",
			        (uint32_t)GlobalCounter, object, flags, (int32_t)record->words[2], degrees, lower, upper, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

// Condition 227, "Enemy. <#> Enemy has (E) AI property" - Shadow of Darkness
// asks it from GlobalTriggers in its first two levels, every frame.
//
// The handler (0x10012706, the same code in every installed copy of the DLL)
// is six cases of one shape: TRNG's own condition 14 with (E) 2 on the item
// ("the creature is living" - PerformConditionTrigger, 0x1001cbc0), its hit
// points above 0, and then the AI bits of the item's flag word:
//
//   1  none of GUARD, AMBUSH, PATROL1, MODIFY
//   2  GUARD and not MODIFY
//   3  AMBUSH
//   4  PATROL1
//   5  MODIFY and not GUARD
//   6  MODIFY and GUARD
//
// FOLLOW is not looked at. The (E) names are the plugin's own (.trg). Since log 1270
// the moveable is the one the group's item flags chose, if they chose one.
extern bool NGIsCreatureActive(int16_t item_num); // trng_condition.cpp: TRNG condition 14, (E) 2
static bool NGAkyVMix01ConditionEnemyAIProperty(int32_t object, uint16_t extra, int32_t item_index) {
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		static int32_t reported = -1;
		if (reported != object) {
			reported = object;
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 227: moveable id %d is not defined in this level", object);
		}
		return false;
	}

	bool result = false;
	if (NGIsCreatureActive((int16_t)item_index) && item->hit_points > 0) {
		const bool guard = (item->ai_bits & GUARD) != 0;
		const bool ambush = (item->ai_bits & AMBUSH) != 0;
		const bool patrol = (item->ai_bits & PATROL1) != 0;
		const bool modify = (item->ai_bits & MODIFY) != 0;
		switch (extra) {
			case 1: result = !guard && !modify && !patrol && !ambush; break;
			case 2: result = guard && !modify; break;
			case 3: result = ambush; break;
			case 4: result = patrol; break;
			case 5: result = modify && !guard; break;
			case 6: result = modify && guard; break;
			default: break;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t last = -1;
		const int32_t packed = (object << 8) | (extra << 1) | (result ? 1 : 0);
		if (packed != last) {
			last = packed;
			fprintf(stderr, "AKYVMIX01_COND227: moveable %d (item %d, status %d, hp %d, ai bits %#x) property %u -> %d\n", object,
			        item_index, (int32_t)item->status, (int32_t)item->hit_points, (uint32_t)item->ai_bits, (uint32_t)extra,
			        (int32_t)result);
		}
	}
	return result;
}

// Condition 218, "Sound. The <#> audio is playing in (E) mode".
//
// This is the condition Mists Of Avalon leans on: every one of its fifteen
// AkyVMix01 uses is this one, always in mode 4, asking about a different music
// track. It is how that game knows a piece of music is still running - a
// GlobalTrigger polls it and, while the track plays, keeps an Organizer armed
// that stops and replaces the track when it ends.
//
// The two parameter lists come from the plugin's own .trg, which ships beside
// the DLL (read it as latin-1):
//
//   <#>  an audio track number 0-255, or 256 = "Any"
//   (E)  1 Channel1 (loop)     2 Channel2 (loop)      3 Channel1 (single)
//        4 Channel2 (single)   5 Channel1 (any)       6 Channel2 (any)
//        7 Channel1 (none)     8 Channel2 (none)      9 Any channel (loop)
//       10 Any channel (single) 11 Any channel (any)  12 Any channel (none)
//
// "Channel1"/"Channel2" are TRNG's two audio channels, and the plugin numbers
// them the way TRNG's own flipeffects do: our channel index 0 is Channel1
// (flipeffect 68, PLAY_CD_TRACK_ON_CHANNEL_1) and index 1 is Channel2
// (flipeffect 129). "loop" and "single" are the looping flag the track was
// started with - S_CDPlayExt's own argument.
//
// "(none)" is the one reading the .trg does not spell out; it is implemented as
// the negation of the matching "(any)", which is the only sense consistent with
// the other three and makes "<#> = Any, mode 12" mean "nothing is playing at
// all". No installed level uses a "none" mode, so nothing here rests on it.
static bool NGAkyVMix01ConditionAudioPlaying(int32_t track, uint16_t mode) {
	const int32_t AKYVMIX01_AUDIO_ANY_TRACK = 256;

	// Is the requested track (or any track) running on this channel, and is it
	// looping? An inactive channel answers "no" to everything.
	auto channel_state = [&](uint8_t channel, bool *out_looping) -> bool {
		if (!S_CDGetChannelIsActive(channel)) {
			return false;
		}
		if (track != AKYVMIX01_AUDIO_ANY_TRACK && S_CDGetTrackID(channel) != track) {
			return false;
		}
		*out_looping = S_CDGetChannelIsLooping(channel);
		return true;
	};

	bool looping[2] = { false, false };
	const bool playing[2] = { channel_state(0, &looping[0]), channel_state(1, &looping[1]) };

	bool result;
	switch (mode) {
		case 1:  result = playing[0] && looping[0]; break;
		case 2:  result = playing[1] && looping[1]; break;
		case 3:  result = playing[0] && !looping[0]; break;
		case 4:  result = playing[1] && !looping[1]; break;
		case 5:  result = playing[0]; break;
		case 6:  result = playing[1]; break;
		case 7:  result = !playing[0]; break;
		case 8:  result = !playing[1]; break;
		case 9:  result = (playing[0] && looping[0]) || (playing[1] && looping[1]); break;
		case 10: result = (playing[0] && !looping[0]) || (playing[1] && !looping[1]); break;
		case 11: result = playing[0] || playing[1]; break;
		case 12: result = !playing[0] && !playing[1]; break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "AkyVMix01 condition 218: unknown playing mode %u (track %d); the plugin defines 1-12",
			      mode, track);
			return false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		// Keyed on the answer, not the frame: this condition is polled every
		// frame by a GlobalTrigger, so an unconditional print buries the log.
		static int32_t dbg_last_reported = -1;
		const int32_t packed = (track << 8) | (mode << 1) | (result ? 1 : 0);
		if (dbg_last_reported != packed) {
			dbg_last_reported = packed;
			fprintf(stderr, "AKYVMIX01_COND218: track=%d mode=%u ch0(active=%d track=%d loop=%d) ch1(active=%d track=%d loop=%d) -> %d\n",
			        track, mode,
			        (int32_t)S_CDGetChannelIsActive(0), (int32_t)S_CDGetTrackID(0), (int32_t)looping[0],
			        (int32_t)S_CDGetChannelIsActive(1), (int32_t)S_CDGetTrackID(1), (int32_t)looping[1],
			        (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

// Condition 165, "the weapon has the exact holstered position of <#>".
//
// <#> names a PARAM_WEAPON_HOLSTERS record (the plugin's Parameters= CATEGORY
// 1). The handler reads three of its words and answers a very precise
// question: is Lara's weapon-arm animation exactly THIS animation at exactly
// THIS frame, while drawing or while holstering. The trigger's own remark says
// as much - it exists because conditions 164 and 167 are "not precise enough".
//
//   word[2]  the weapon, as an inventory slot (349/366/351/353/361/356)
//   word[3]  frame within the DRAW animation, or IGNORE
//   word[4]  frame within the HOLSTER animation, or IGNORE
//
// Per weapon the handler fetches the weapon's ANIM object slot and adds a fixed
// offset to its anim_index - which is the same arithmetic `set_arm_info` does
// here (lara2gun.cpp: anim_base, +1, +2, +3) and `draw_shotgun` for the big
// guns (`objects[...].anim_index + 1`). The offsets are transcribed exactly,
// including the grenade gun's asymmetric pair:
//
//   pistols / revolver / uzi   draw +2   holster +2
//   shotgun / crossbow         draw +1   holster +3
//   grenade gun                draw +0   holster +5
//
// It then compares against TRNG's "current animation / current frame of the
// weapon animation" globals (0x80df78 / 0x80df76, adjacent int16s named by the
// DLL's own savegame-zone table) - our `lara.right_arm.anim_number` and
// `.frame_number`, which `set_arm_info` writes for the small guns and
// lara1gun.cpp maintains for the big ones - plus `gun_status`.
static bool NGAkyVMix01ConditionWeaponHolsterPosition(int32_t object) {
	const AkyVMix01ParamRecord *record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_WEAPON_HOLSTERS, (uint16_t)object);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 165: no PARAM_WEAPON_HOLSTERS record %d in this level", object);
		return false;
	}

	const int32_t weapon_item = (int32_t)record->words[2];
	const int32_t draw_frame = (int16_t)record->words[3];
	const int32_t holster_frame = (int16_t)record->words[4];

	int32_t weapon_type;
	int32_t draw_offset;
	int32_t holster_offset;
	switch (weapon_item) {
		case PISTOLS_ITEM:      weapon_type = WEAPON_PISTOLS;  draw_offset = 2; holster_offset = 2; break;
		case SIXSHOOTER_ITEM:   weapon_type = WEAPON_REVOLVER; draw_offset = 2; holster_offset = 2; break;
		case UZI_ITEM:          weapon_type = WEAPON_UZI;      draw_offset = 2; holster_offset = 2; break;
		case SHOTGUN_ITEM:      weapon_type = WEAPON_SHOTGUN;  draw_offset = 1; holster_offset = 3; break;
		case CROSSBOW_ITEM:     weapon_type = WEAPON_CROSSBOW; draw_offset = 1; holster_offset = 3; break;
		case GRENADE_GUN_ITEM:  weapon_type = WEAPON_GRENADE;  draw_offset = 0; holster_offset = 5; break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "AkyVMix01 condition 165: record %d names inventory item %d, which is not a weapon", object, weapon_item);
			return false;
	}

	// WeaponObject() honours this mod's slot remapping, so the anim_index is
	// the one the engine will actually play.
	const int32_t anim_base = objects[WeaponObject(weapon_type)].anim_index;
	const int32_t current_anim = lara.right_arm.anim_number;
	const int32_t current_frame = lara.right_arm.frame_number;

	bool result;
	if (holster_frame == -1 && draw_frame != -1) {
		result = (current_anim == anim_base + draw_offset) &&
		         (current_frame == draw_frame) &&
		         (lara.gun_status == LG_DRAW_GUNS);
	} else if (draw_frame == -1 && holster_frame != -1) {
		result = (current_anim == anim_base + holster_offset) &&
		         (current_frame == holster_frame) &&
		         (lara.gun_status == LG_UNDRAW_GUNS);
	} else if (draw_frame != -1 && holster_frame != -1) {
		// The handler's third branch (0x1000d297) - either phase satisfies it.
		result = ((current_anim == anim_base + draw_offset) && (current_frame == draw_frame) &&
		          (lara.gun_status == LG_DRAW_GUNS)) ||
		         ((current_anim == anim_base + holster_offset) && (current_frame == holster_frame) &&
		          (lara.gun_status == LG_UNDRAW_GUNS));
	} else {
		// Both IGNORE: the handler falls into a different path entirely
		// (0x1000d10e), which re-runs the inventory/holding checks rather than
		// looking at an animation. No installed record does this, so rather
		// than guess at it, say so.
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix01 condition 165: record %d gives neither a draw nor a holster frame", object);
		return false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last = -2;
		const int32_t packed = (int32_t)result + 1;
		if (dbg_last != packed) {
			dbg_last = packed;
			fprintf(stderr, "AKYVMIX01_COND165: record=%d weapon_item=%d draw_frame=%d holster_frame=%d | "
			        "anim_base=%d arm_anim=%d arm_frame=%d gun_status=%d -> %d\n",
			        object, weapon_item, draw_frame, holster_frame, anim_base,
			        current_anim, current_frame, (int32_t)lara.gun_status, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

// Condition 224, "Enemy. The vitality percent of the enemy is <#>".
//
// <#> names a PARAM_OBJECT_ADDITIONAL record (category 3); its word[1] is the
// NGLE moveable id of the enemy and its word[4] names a PARAM_NUMBER_RELATION
// record (category 2), whose word[1] is the relation and word[2] the percent.
// The threshold is the SLOT's default vitality (objects[].hit_points, i.e. the
// value the script's Enemy= command may have customized) scaled by that
// percent - so the condition really asks "is this enemy below/above N% of a
// fresh one of its kind".
static bool NGAkyVMix01ConditionEnemyVitality(int32_t object) {
	const AkyVMix01ParamRecord* additional =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
	if (!additional) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 224: no PARAM_OBJECT_ADDITIONAL record %d in this level", object);
		return false;
	}

	int32_t ngle_id = (int32_t)additional->words[1];
	if (ngle_id < 0 || ngle_id >= NG_SCRIPT_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 224: record %d names moveable id %d, out of range", object, ngle_id);
		return false;
	}

	int16_t item_index = ng_script_id_table[ngle_id].script_index;
	ITEM_INFO* item = (item_index >= 0) ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 224: record %d names moveable id %d, which this level does not define", object, ngle_id);
		return false;
	}

	const AkyVMix01ParamRecord* relation_record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, additional->words[4]);
	if (!relation_record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 224: record %d names PARAM_NUMBER_RELATION %u, which does not exist",
		      object, additional->words[4]);
		return false;
	}

	int32_t relation = (int16_t)relation_record->words[1];
	int32_t percent = (int16_t)relation_record->words[2];
	int32_t full_hit_points = objects[item->object_number].hit_points;
	int32_t threshold = full_hit_points * percent / 100;
	int32_t hit_points = item->hit_points;

	bool result;
	switch (relation) {
		case 1: result = hit_points == threshold; break;
		case 2: result = hit_points > threshold; break;
		case 3: result = hit_points >= threshold; break;
		// The plugin gates both "less than" forms on the enemy still being
		// alive, which is exactly what its own documentation warns about:
		// "If the enemy is dead then 'less than X' conditions will never be
		// true." Without the gate a corpse would satisfy every stage at once.
		case 4: result = hit_points > 0 && hit_points < threshold; break;
		case 5: result = hit_points > 0 && hit_points <= threshold; break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix01 condition 224: unknown number relation %d (record %d)", relation, object);
			return false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last_reported[AKYVMIX01_TRACE_SLOTS] = {};
		int32_t slot = object % AKYVMIX01_TRACE_SLOTS;
		int32_t packed = (int32_t)result + 1;
		if (dbg_last_reported[slot] != packed) {
			dbg_last_reported[slot] = packed;
			fprintf(stderr, "AKYVMIX01_COND224: record=%d ngle=%d item=%d hp=%d full=%d rel=%d pct=%d thr=%d -> %d\n",
			        object, ngle_id, (int32_t)item_index, hit_points, full_hit_points,
			        relation, percent, threshold, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

// Condition 230 (log 1266), handler 0x10012ab1: <#> names a
// PARAM_OBJECT_ADDITIONAL record - word 1 the Baddy's NGLE id, word 4 a
// PARAM_NUMBER_RELATION record with the number of bullets. The count is the
// engine's own, item_flags[2] (see flipeffect 548).
//
//   * Only a living BADDY_1 / BADDY_2: TRNG's condition 14 ("the creature is
//     living") and hit points above 0; anything else is false.
//   * The number -1 means "endless" (548's Baddy): "equal" is true for that one,
//     "less" for every other, the other three relations never.
//   * Any other number: the Baddy with endless ammunition has "more" and "more
//     or equal" of it whatever it is, never the other three. For the rest the
//     count is compared as it stands - a Baddy fires in rounds of seven, so his
//     last one can leave him below 0.
static bool NGAkyVMix01ConditionBaddyAmmo(int32_t object) {
	const AkyVMix01ParamRecord* additional =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
	if (!additional) {
		AkyVMix01ReportOnce(230, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
		return false;
	}
	const int32_t ngle_id = additional->words[1];
	// The debug hook's record is one buffer: the number is read before the next search.
	const uint16_t relation_id = additional->words[4];
	const int32_t item_index = NGScriptItemIndex(ngle_id);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(230, object, "its moveable is not defined in this level");
		return false;
	}
	const AkyVMix01ParamRecord* relation_record =
	        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, relation_id);
	if (!relation_record) {
		AkyVMix01ReportOnce(230, object, "its PARAM_NUMBER_RELATION record does not exist in this level");
		return false;
	}

	const int32_t relation = (int16_t)relation_record->words[1];
	const int32_t number = (int16_t)relation_record->words[2];
	const bool baddy = item->object_number == BADDY_1 || item->object_number == BADDY_2;
	const bool living = NGIsCreatureActive((int16_t)item_index) && item->hit_points > 0;
	const bool endless = akyvmix01_infinite_ammo_item == item_index;
	const int32_t bullets = item->item_flags[2];

	bool result = false;
	if (baddy && living) {
		if (number == -1) {
			result = (relation == 1 && endless) || (relation == 4 && !endless);
		} else if (endless) {
			result = relation == 2 || relation == 3;
		} else {
			result = AkyVMix01NumberRelation(relation, bullets, number);
		}
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last_reported[AKYVMIX01_TRACE_SLOTS] = {};
		const int32_t slot = object % AKYVMIX01_TRACE_SLOTS;
		const int32_t packed = ((bullets & 0xffff) << 8) | (living ? 8 : 0) | 4 | (endless ? 2 : 0) | (result ? 1 : 0);
		if (dbg_last_reported[slot] != packed) {
			dbg_last_reported[slot] = packed;
			fprintf(stderr, "AKYVMIX01_COND230: gc=%u record %d moveable %d (item %d, slot %d, hp %d%s): bullets %d%s, relation %d to %d -> %d\n",
			        (uint32_t)GlobalCounter, object, ngle_id, item_index, (int32_t)item->object_number,
			        (int32_t)item->hit_points, living ? "" : ", not living", bullets, endless ? " (endless)" : "", relation,
			        number, result ? 1 : 0);
			fflush(stderr);
		}
	}
	return result;
}

// The sky's and the sun's conditions 183 .. 195 and 210 (log 1267). <#> is 1
// "is" / 2 "is not" in most; a ColorRGB= id in 192, 193 and 210; 188 asks 1 no
// movement, 2 north, 3 south, and 189 names a PARAM_NUMBER_RELATION record. (E)
// is the layer, 1 or 2; a layer that is switched off is nothing but that.
static bool AkyVMix01SkyCondition(uint16_t condition_code, int32_t object, uint16_t extra) {
	const bool layer1 = (gfLevelFlags & GF_LAYER1) != 0;
	const bool layer2 = (gfLevelFlags & GF_LAYER2) != 0;
	const bool layer = extra == 1 ? layer1 : extra == 2 ? layer2 : false;
	const bool sun = (gfLevelFlags & GF_LENSFLARE) != 0;
	const uint8_t speed = (uint8_t)(extra == 1 ? gfLayer1Vel : gfLayer2Vel);
	auto asked = [object](bool state) { return object == 1 ? state : object == 2 ? !state : false; };

	switch (condition_code) {
		case AKYVMIX01_CONDITION_HORIZON: return asked((gfLevelFlags & GF_HORIZON) != 0);
		case AKYVMIX01_CONDITION_LIGHTNING: return asked((gfLevelFlags & GF_LIGHTNING) != 0);
		case AKYVMIX01_CONDITION_COLADD_HORIZON: return asked((gfLevelFlags & GF_HORIZONCOLADD) != 0);
		case AKYVMIX01_CONDITION_LENS_FLARE: return asked(sun);
		case AKYVMIX01_CONDITION_VOLUMETRIC_FX: return asked(IsVolumetric());
		case AKYVMIX01_CONDITION_LAYER: return (extra == 1 || extra == 2) && asked(layer);

		case AKYVMIX01_CONDITION_LAYER_DIRECTION: {
			// The speed byte is 1 .. 127 one way and 128 .. 255 the other. The
			// first layer is drawn turned half round, and the second with it
			// when both are on (exe 0x44e4c5): alone, its ways are exchanged.
			if (!layer)
				return false;
			if (object == 1)
				return speed == 0;
			const bool turned = layer1;
			if (object == 2)
				return turned ? (speed >= 1 && speed <= 127) : speed >= 128;
			if (object == 3)
				return turned ? speed >= 128 : (speed >= 1 && speed <= 127);
			return false;
		}

		case AKYVMIX01_CONDITION_LAYER_SPEED: {
			const AkyVMix01ParamRecord* record =
			    AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, (uint16_t)object);
			if (!record) {
				AkyVMix01ReportOnce(condition_code, object, "no Parameters=PARAM_NUMBER_RELATION record with this id on this level");
				return false;
			}
			return layer && AkyVMix01NumberRelation((int16_t)record->words[1], speed > 128 ? 256 - speed : speed,
			                                        (int16_t)record->words[2]);
		}

		case AKYVMIX01_CONDITION_SUN_MOVING: {
			// CORRECTED (the port's ruling, log 1267): the plugin asks for
			// speeds ABOVE 0 (0x1000eeab ..), so a move of flipeffect 531 that
			// goes only north, up or west - numbers below 0 - is neither
			// "moving" nor "not moving" to it.
			const bool moving = akyvmix01_sun_axis.speed != 0 ||
			                    (akyvmix01_sun.running && (akyvmix01_sun.dx || akyvmix01_sun.dy || akyvmix01_sun.dz));
			return object == 1 ? moving : object == 2 ? sun && !moving : false;
		}
		case AKYVMIX01_CONDITION_SUN_COLOUR:
			return sun && AkyVMix01Packed(gfLensFlareColour) == AkyVMix01ColorRGB((uint16_t)object);
		case AKYVMIX01_CONDITION_LAYER_COLOUR:
			// CORRECTED (the port's ruling, log 1267): the plugin compares with
			// the copy in TRNG's "variable data" (+0x18 / +0x1c), which only a
			// save or a load fills (1.3.0.7 0x10066769) - the colour the layer
			// had then, black before the first one. Here it is the sky's.
			return layer && AkyVMix01Packed(extra == 1 ? gfLayer1Col : gfLayer2Col) == AkyVMix01ColorRGB((uint16_t)object);
		case AKYVMIX01_CONDITION_SUN_PULSING:
			return sun && asked(akyvmix01_cycles[AKYVMIX01_CYCLE_SUN].flag == 1);
		case AKYVMIX01_CONDITION_LAYER_PULSING:
			return layer && asked(akyvmix01_cycles[extra == 1 ? AKYVMIX01_CYCLE_LAYER1 : AKYVMIX01_CYCLE_LAYER2].flag == 1);
		case AKYVMIX01_CONDITION_FOG_COLOUR:
			// Savegame memory 0x51, the colour the last fog trigger (28, 224) set.
			return ((uint32_t)NGNumericGetSavegameValue(0x51) & 0xffffff) == AkyVMix01ColorRGB((uint16_t)object);
		default:
			return false;
	}
}

// The conditions on objects (log 1270): 116 - 118, 128 - 132, 134, 138 - 140, 199,
// 200, 205, 217, 221, 222. Handlers in the plugin's table 0x10014dc0 (number - 116).
//
// Two kinds of <#>: a moveable - 116, 118, 128, 130 - 132, 134, 140, 200, 222 - which
// TRNG has turned into the item before it calls the plugin (item_index: the one the
// group's item flags chose, else the entry's own), or a PARAM_OBJECT_ADDITIONAL
// record {id, object, additional1, additional2, PARAM_NUMBER_RELATION id}. The
// object is a moveable's NGLE id, in 129 and 221 a SLOT.
//
// CORRECTED, eight of them (the port's ruling, log 1270) - "the plugin:" below
// says what it does instead.
static_assert(FALLING_BLOCK == 0x76 && FALLING_BLOCK2 == 0x77 && TWOBLOCK_PLATFORM == 0x96 && RAISING_BLOCK1 == 0x97 &&
              RAISING_BLOCK2 == 0x98 && EXPANDING_PLATFORM == 0x99 && ELEMENT_PUZZLE == 0xae && DOOR_TYPE1 == 0x142 &&
              DOOR_TYPE8 == 0x149, "the slots as AkyVMix01's conditions name them");

static bool AkyVMix01IsObjectCondition(uint16_t condition_code) {
	switch (condition_code) {
		case 116: case 117: case 118: case 128: case 129: case 130: case 131: case 132: case 134:
		case 138: case 139: case 140: case 199: case 200: case 205: case 217: case 221: case 222:
			return true;
		default:
			return false;
	}
}

// The record's number relation; false (and one line) when the level has none of that id.
static bool AkyVMix01RecordRelation(uint16_t condition_code, int32_t record_id, uint16_t relation_id, int32_t* relation, int32_t* number) {
	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, relation_id);
	if (!record) {
		AkyVMix01ReportOnce(condition_code, record_id, "its PARAM_NUMBER_RELATION record does not exist in this level");
		return false;
	}
	*relation = (int16_t)record->words[1];
	*number = (int16_t)record->words[2];
	return true;
}

// 117: does the object play animation <additional1> of its slot, at this frame of it?
static bool AkyVMix01AnimationFrame(int32_t record_id, const ITEM_INFO* item, int32_t animation, int32_t slot, uint16_t relation_id) {
	int32_t anim_number, frame;

	if (slot == -1) {
		anim_number = objects[item->object_number].anim_index + animation;
		if (item->anim_number != anim_number || anim_number < 0 || anim_number >= num_anims)
			return false;
		frame = item->frame_number - anims[anim_number].frame_base;
	} else {
		// A slot of Lara's extra animations. The plugin: Savegame Memory 0x5b and
		// 0x5a, her left arm's animation and frame, and nothing else - so an
		// animation she plays with her whole body (VEHICLE_EXTRA, which its help
		// names) was never found. And it counts every arm's frame from the slot's
		// first: right for the pistols, the uzis, the revolver, the flare and the
		// torch, but a weapon held in both hands counts from the animation's own.
		// (A first animation of 0 is Lara's: a slot the level has no data for.)
		if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded || (slot != LARA && !objects[slot].anim_index)) {
			AkyVMix01ReportOnce(117, record_id, "its slot of extra animations is not in this level");
			return false;
		}
		anim_number = objects[slot].anim_index + animation;
		if (anim_number < 0 || anim_number >= num_anims)
			return false;
		if (lara.left_arm.anim_number == anim_number) {
			const bool both_hands = slot == SHOTGUN_ANIM || slot == CROSSBOW_ANIM || slot == GRENADE_GUN_ANIM;
			frame = lara.left_arm.frame_number - (both_hands ? 0 : anims[anim_number].frame_base);
		} else if (item->anim_number == anim_number) {
			frame = item->frame_number - anims[anim_number].frame_base;
		} else {
			return false;
		}
	}

	int32_t relation, number;
	return AkyVMix01RecordRelation(117, record_id, relation_id, &relation, &number) && AkyVMix01NumberRelation(relation, frame, number);
}

// 217: the floor under the object. The plugin: ITEM_INFO::floor - which the engine
// keeps for Lara, for creatures and for what falls, while an object that stands still
// has the one InitialiseItem gave it: its sector's own height at the level's start,
// whatever a flipeffect, a flipped room or a falling block has made of it since. That
// value stays (on a slope too) as long as it can be the floor; it is measured anew
// when the sector's height is another, when the sector opens into a room below, when
// an object makes the floor here, or when the value lies above the object.
//
// An object that is itself a floor, or that raises the one it stands on, keeps the
// engine's value: measured, it would find itself. So does one that is in no room
// (255), as the weapon in Lara's hands.
static int32_t AkyVMix01FloorUnder(const ITEM_INFO* item) {
	const int16_t slot = item->object_number;
	if (item == lara_item || objects[slot].floor || item->room_number < 0 || item->room_number == 255 || item->room_number >= number_rooms ||
	        (slot >= PUSHABLE_OBJECT1 && slot <= PUSHABLE_OBJECT5) || (slot >= RAISING_BLOCK1 && slot <= EXPANDING_PLATFORM))
		return item->floor;

	const ROOM_INFO* r = &room[item->room_number];
	const int32_t sx = (item->pos.x_pos - r->x) >> WALL_SHIFT, sz = (item->pos.z_pos - r->z) >> WALL_SHIFT;
	const FLOOR_INFO* sector = sx >= 0 && sx < r->y_size && sz >= 0 && sz < r->x_size ? &r->floor[sz + sx * r->x_size] : NULL;

	int16_t* const kept_trigger = trigger_index;
	const int32_t kept[5] = {tiltxoff, tiltyoff, OnObject, height_type, NGBridgeSlide};
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t height = floor ? GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) : NO_HEIGHT;
	if (height == NO_HEIGHT || (!OnObject && sector && sector->pit_room == 0xff && sector->floor << 8 == item->floor && item->floor >= item->pos.y_pos))
		height = item->floor;
	trigger_index = kept_trigger;
	tiltxoff = kept[0];
	tiltyoff = kept[1];
	OnObject = kept[2];
	height_type = kept[3];
	NGBridgeSlide = kept[4];
	return height;
}

// 222: "died / ruined". The plugin: bit 0x100 of the item's flags - which a death, a
// smashed object and flipeffect 46 set, but so does a trigger with the One Shot
// button, the moment it activates the object (its own condition 131 reads the same
// bit as "One Shot"). So the bit counts only for an object that is out of the game.
// And one that KillItem took away - a falling block that fell, what action 14 blew up,
// which the plugin's help names - has only the clear-body flag until a load adds the
// bit (TRNG source 6300 ..; sgRestoreGame): here it is ruined at once.
static bool AkyVMix01IsRuined(const ITEM_INFO* item) {
	if (item->flags & IFL_CLEARBODY)
		return true;
	if (!(item->flags & IFL_INVISIBLE))
		return false;
	if (item->object_number >= SMASH_OBJECT1 && item->object_number <= SMASH_OBJECT8)
		return item->status == ITEM_DEACTIVATED;
	if (objects[item->object_number].intelligent && item->hit_points == INFINITE_HEALTH)
		return true;   // FLEP's "Keep dead enemies": a death without the clear-body flag
	if (item == lara_item)
		return item->hit_points <= 0;
	if (item->active)
		return false;
	// Flipeffect 46 makes a creature invisible; one that was never triggered is so too.
	return item->status == ITEM_INVISIBLE ? (item->flags & IFL_TRIGGERED) != 0 : item->status == ITEM_DEACTIVATED && !item->collidable;
}

static bool AkyVMix01ObjectCondition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	const bool by_record = condition_code == 117 || condition_code == 129 || condition_code == 138 || condition_code == 139 ||
	                       condition_code == 199 || condition_code == 205 || condition_code == 217 || condition_code == 221;
	int32_t named = 0, add1 = 0, add2 = 0;
	uint16_t relation_id = 0;

	if (by_record) {
		const AkyVMix01ParamRecord* record =
		        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
		if (!record) {
			AkyVMix01ReportOnce(condition_code, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
			return false;
		}
		// Read before the next search: the debug hook's record is one buffer.
		named = record->words[1];
		add1 = (int16_t)record->words[2];
		add2 = (int16_t)record->words[3];
		relation_id = record->words[4];
	}

	// 129 and 221 name a slot.
	if (condition_code == 129 || condition_code == 221) {
		if (named >= NUMBER_OBJECTS) {
			AkyVMix01ReportOnce(condition_code, object, "its slot does not exist");
			return false;
		}
		if (condition_code == 221) {
			// The distance from which the slot is drawn as its MIP slot, in sectors (the
			// field is depth / 4, so 256 of it are 1024 units; log 1271 - "clicks" until then).
			int32_t relation, number;
			return AkyVMix01RecordRelation(221, object, relation_id, &relation, &number) &&
			       AkyVMix01NumberRelation(relation, (uint16_t)objects[named].object_mip, number * CLICK_SIZE);
		}
		// Two halves of a mesh mask, the second from mesh 15 on (as flipeffect 576
		// builds it). The plugin: equal to the slot's WHOLE mask, so that a skeleton's
		// head was not "shatterable" because its shield is too. Nothing asked for is
		// still "no mesh at all".
		const uint32_t mask = objects[named].explodable_meshbits;
		const uint32_t asked = add1 == -1 && add2 == -1 ? 0xffffffffU
		                       : (uint32_t)((add1 == -1 ? 0 : add1) + (add2 == -1 ? 0 : add2 * 0x8000));
		return asked ? (mask & asked) == asked : mask == 0;
	}

	if (by_record)
		item_index = NGScriptItemIndex(named);
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(condition_code, object, "its moveable is not defined in this level");
		return false;
	}

	int32_t relation, number;
	switch (condition_code) {
		// Savegame Memory 0x5d, "Index of last item to have enabled a trigger".
		case 116: return NGGetItemIndexEnabledTrigger() == item_index;
		// Savegame Memory 0x00, "Index of last item found with testposition or condition".
		case 118: return NGGetItemIndexConditional() == item_index;
		case 117: return AkyVMix01AnimationFrame(object, item, add1, add2, relation_id);

		case 128: return !(item->mesh_bits & (1U << (extra & 31)));

		// The five code bits, as a number: button 1 is the lowest. Both 130 and 131
		// leave the object as TRNG's Selected Item.
		case 130:
			ng_selected_item_index = item_index;
			return ((item->flags & IFL_CODEBITS) >> 9) == extra;

		case 131: {
			ng_selected_item_index = item_index;
			const bool one_shot = (item->flags & IFL_INVISIBLE) != 0;
			const bool active = NGIsCreatureActive((int16_t)item_index) && (item->flags & IFL_CODEBITS) == IFL_CODEBITS;
			switch (extra) {
				case 1: return !active && !one_shot;
				case 2: return !active && one_shot;
				case 3: return active && !one_shot;
				case 4: return active && one_shot;
				case 5: return !one_shot;
				case 6: return one_shot;
				default: return false;
			}
		}

		// A door of OCB 1, which a cog switch lifts. The plugin: against the floor
		// below it (its help: "may fail if you don't place the door on the floor").
		// Here against the door's own closed height, which the switch notes when it
		// is first used (DoorControl).
		case 132: {
			if (item->object_number < DOOR_TYPE1 || item->object_number > DOOR_TYPE8 || item->trigger_flags != 1)
				return false;
			const bool used = item->active || item->item_flags[2] || item->item_flags[3];
			const int32_t closed_y = used ? *(int32_t*)&item->item_flags[2] : item->pos.y_pos;
			const int32_t open_y = closed_y + GetBestFrame(item)[2] - CLICK_SIZE;
			switch (extra) {
				case 0: return !item->item_flags[0] && item->pos.y_pos == closed_y;
				case 1: return item->item_flags[0] >= 1 && item->pos.y_pos > open_y;
				case 2: return item->pos.y_pos == open_y;
				case 3: return !item->item_flags[0] && item->pos.y_pos < closed_y;
				default: return false;
			}
		}

		case 134: return item->object_number == ELEMENT_PUZZLE && extra <= 3 && item->item_flags[0] == extra;

		// Percent of the 4096 the block's control counts up to, in steps of 64. The
		// plugin: number x 40, so that a block fully up is at 102.4 % and "equal to
		// 100" is never true, nor any number that is not a multiple of 8. Here the
		// number is the step that is nearest to it.
		case 138:
		case 139: {
			const bool right_slot = condition_code == 138 ? item->object_number == EXPANDING_PLATFORM
			                                              : item->object_number == RAISING_BLOCK1 || item->object_number == RAISING_BLOCK2;
			if (!right_slot || !AkyVMix01RecordRelation(condition_code, object, relation_id, &relation, &number))
				return false;
			const int32_t step = (int32_t)floorf((number * 64 + 50) / 100.0F);
			return AkyVMix01NumberRelation(relation, item->item_flags[1], step * 64);
		}

		// OCB 0 only: half a click down under Lara and up again.
		case 140: {
			if (item->object_number != TWOBLOCK_PLATFORM || item->trigger_flags)
				return false;
			const int32_t upper = item->item_flags[0];
			switch (extra) {
				case 1: return item->pos.y_pos == upper;
				case 2: return item->item_flags[1] == 1 && item->pos.y_pos != upper;
				case 3: return item->pos.y_pos == upper + 128;
				case 4: return item->item_flags[1] == -1 && item->pos.y_pos != upper && item->pos.y_pos != upper + 128;
				default: return false;
			}
		}

		// Additional2 is 1 "the object has it" or 0 "has it not", for "equal" alone.
		// The plugin: the OCB as 0 .. 65535 against the number as -32768 .. 32767, so
		// that the upper half was never equal. Here both are 0 .. 65535.
		case 199: {
			if (!AkyVMix01RecordRelation(199, object, relation_id, &relation, &number))
				return false;
			const int32_t ocb = (uint16_t)item->trigger_flags;
			number = (uint16_t)number;
			if (relation == 1)
				return ocb == number ? add2 == 1 : add2 == 0;
			return AkyVMix01NumberRelation(relation, ocb, number);
		}

		case 200: return ((uint16_t)item->trigger_flags & (1U << (extra & 31))) != 0;

		// A block that shivers has the frames it still stands in item_flags[0] and
		// falls at 1. Additional2 is 9 "in so many seconds" or 10 "never", and
		// "never" is a block that flipeffect 555 holds for ever (log 1271).
		// The plugin: "less" and "at most" only for a block with a time of 555's
		// (meant to leave out the endless ones, whose count is held at 3), so never
		// for an ordinary one; and "never" for a block in any place whose time is
		// "for ever", a place 555's STOP has emptied too. Here "never" is a place
		// that holds it, and only such a block is never "less" or "at most".
		case 205: {
			if ((item->object_number != FALLING_BLOCK && item->object_number != FALLING_BLOCK2) || item->item_flags[0] < 2)
				return false;
			bool held = false;
			for (const AkyVMix01BlockPlace& p : akyvmix01_blocks)
				held = held || (p.on == 1 && p.item == item_index && p.seconds == -1);
			if (add2 == 10)
				return held;
			if (add2 != 9 || !AkyVMix01RecordRelation(205, object, relation_id, &relation, &number))
				return false;
			if (held && (relation == 4 || relation == 5))
				return false;
			return AkyVMix01NumberRelation(relation, item->item_flags[0], number * 30 + 1);
		}

		// Half clicks above the floor.
		case 217:
			return AkyVMix01RecordRelation(217, object, relation_id, &relation, &number) &&
			       AkyVMix01NumberRelation(relation, AkyVMix01FloorUnder(item) - item->pos.y_pos, number * (CLICK_SIZE / 2));

		case 222: return AkyVMix01IsRuined(item);
		default: return false;
	}
}

// T4P_DEBUG_AKYVMIX=1: one line per question and answer, with all it was answered from.
static void AkyVMix01ObjectConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index, bool result) {
	const AkyVMix01ParamRecord* record = NULL;
	int32_t w[4] = {-1, -1, -1, -1}, relation = 0, number = 0;
	const bool by_record = condition_code == 117 || condition_code == 129 || condition_code == 138 || condition_code == 139 ||
	                       condition_code == 199 || condition_code == 205 || condition_code == 217 || condition_code == 221;

	if (by_record && (record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object)) != NULL) {
		for (int32_t i = 0; i < 4; i++)
			w[i] = (int16_t)record->words[i + 1];
		item_index = condition_code == 129 || condition_code == 221 ? -1 : NGScriptItemIndex(record->words[1]);
		if ((record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, (uint16_t)w[3])) != NULL) {
			relation = (int16_t)record->words[1];
			number = (int16_t)record->words[2];
		}
	}
	fprintf(stderr, "AKYVMIX01_OBJCOND: gc=%u condition %d <#> %d (E) %d -> %d; record %d %d %d %d relation %d %d", (uint32_t)GlobalCounter,
	        (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0, w[0], w[1], w[2], w[3], relation, number);
	const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (item) {
		fprintf(stderr, "; item %d slot %d y %d floor %d under %d anim %d frame %d first %d meshes %#x flags %#x ocb %d status %d active %d solid %d hp %d if %d %d %d %d miny %d",
		        item_index, (int32_t)item->object_number, item->pos.y_pos, item->floor, AkyVMix01FloorUnder(item), (int32_t)item->anim_number,
		        (int32_t)item->frame_number, (int32_t)objects[item->object_number].anim_index, (uint32_t)item->mesh_bits, (uint32_t)(uint16_t)item->flags,
		        (int32_t)item->trigger_flags, (int32_t)item->status, (int32_t)item->active, (int32_t)item->collidable, (int32_t)item->hit_points,
		        (int32_t)item->item_flags[0], (int32_t)item->item_flags[1], (int32_t)item->item_flags[2], (int32_t)item->item_flags[3],
		        objects[item->object_number].nmeshes ? (int32_t)GetBestFrame(const_cast<ITEM_INFO*>(item))[2] : 0);
	} else if (w[0] >= 0 && w[0] < NUMBER_OBJECTS) {
		fprintf(stderr, "; slot %d shatterable %#x mip %d", w[0], objects[w[0]].explodable_meshbits, (int32_t)objects[w[0]].object_mip);
	}
	fprintf(stderr, "; arm %d %d enabler %d found %d\n", (int32_t)lara.left_arm.anim_number, (int32_t)lara.left_arm.frame_number,
	        (int32_t)NGGetItemIndexEnabledTrigger(), (int32_t)NGGetItemIndexConditional());
	fflush(stderr);
}

// --- the eleven flipeffects on Lara (log 1302) ------------------------------------
//
// 504 0x10001e01, 505 0x1000217e, 506 0x10002436, 510 0x1000286a, 514 0x10002b1d, 515 0x10002bcb,
// 516 0x10002d00, 518 0x10002e8f, 534 0x10003f3f, 536 0x1000456f, 540 0x10004a4a (table 0x10009010 +
// 4 x (n - 500)); their frame code in cbCycleBegin (0x10015188 .. 0x10015348, 0x10015944 .. 0x1001650c,
// 0x1001657b) and the plugin's progressive actions 1, 4 and 5 (0x100184f9, 0x10018643, 0x100188c1),
// which run behind the control phase:
//
//   504  the lasersight onto the revolver (1) / the crossbow (2), from the other or the inventory.
//   505  off the revolver (1), the crossbow (2), either (3) - into the inventory.
//   506  the shotgun loaded with normal (1) / wideshot (2) ammunition.
//   510  the flare in her hand goes out in <&> seconds; 1001 at once. More than it has left: its age
//        is held at 30 frames for so long.
//   514  her air <&> percent: under water, or in the tank 516 keeps.
//   515  how long her air lasts, 17 lengths from 5 seconds to an hour (7 = a minute, the engine's):
//        an own step of the air every frame, or 2 of 3, 1 of 2 .. 59 of 60.
//   516  the scuba tank: 1 her air is kept out of the water, 2 no more; 3 / 4 a second value, saved
//        and put back; 5 the tank of the level before.
//   518  endless dash, 1 on, 2 off: DashTimer full every frame (the motorbike's nitro too).
//   534  (E) 1 / 2 an object can / cannot be used, PARAM_ITEM_INTERACTION {id, moveable, word 2,
//        word 3, set}: set IGNORE - by a mark in the OCB, 1111, or -2 for SWITCH_TYPE1 - 6 (word 2
//        its OCB when it works again); set 1 - 5 - by another slot (word 2 / word 3).
//   536  (E) 1 / 2 count the uses of a switch, PARAM_SWITCH_USAGE {id, moveable, animation on,
//        animation off, set 1 - 5}: the last frame of either. Condition 203 compares.
//   540  a creature that does not hurt Lara by touch: its touch bits 0 every frame; additional2 3 / 4.
//
// CORRECTED:
//  1. 516 and 514 took her for under water by her state and her room, so waist-deep water filled the
//     tank (its help: "known bug, I cannot fix it") and leaving a dive without swimming on the surface
//     lost it; 514 did nothing in the first frames of a dive. Here the engine's own water status.
//  2. The tank existed only after she had swum on the surface: until then 514 did not fill it and 151 said
//     no. Here from way 1 on.
//  3. 516 way 2 out of the water did not stop it: the answers went on, and a dive in the same frame
//     took it up again. Way 5 after way 2 gave her the empty tank. A tank saved empty was not put back.
//  4. 151's question about the tank answered on land from the air way 3 had saved, once there was any.
//  5. 515 under water changed the rhythm at once and the step not (a minute after an hour: endless
//     air); 7 in the frame she comes up was undone - half a minute at the next dive. Its help: no effect
//     under water but from the default. So here. And it did not end with its level when she left that on
//     land, though its help says so.
//  6. Condition 174 worked its answer out in 510's own counter: asking put the held flare out at another
//     time. And it left out the time 510 holds the flare for.
//  7. 510 twice counted double. A flare in its last second went out all the same. Without a flare in her
//     hand it wrote an age of none.
//  8. A savegame carried neither 515's length nor 510's seconds.
//  9. 518 and 516 outlived the game: a new one began with them.
// 10. 534 held "cannot be used" by writing the object's status, state or counters every frame: a door
//     a trigger opened was put into the list of active objects twice (0x453C10 asks the active bit alone:
//     the game stops), a switch just used was read as in the other position or never worked again, a
//     shaking block fell at once. Here Lara's own hand is asked (NGAkyVMix01UseDisabled), nothing else changes.
// 11. 534's "can be used" gave every object the OCB 0 and the state of a new one, disabled or not. Here
//     its own OCB again, and nothing for one that was not disabled.
// 12. 203 for a switch nobody counts gave the number asked for last; here 0. A switch that rests on an
//     animation's last frame was counted every frame.
// 13. 540 kept one creature; here each its own (as the other holds on creatures, log 1301).
// Kept: a flare thrown away while it is held has the ordinary time left; 534 leaves a falling block or a
// crowbar switch with an OCB alone, and a pulley with one other than 1. The tank gives back up to 20 of 1800
// units more or less than the plugin's (it stored 20 too few and gave 10 back).

const int16_t AKYVMIX01_USE_MARK = 0x457;

// 515: the step added to her air (the engine takes 1 a frame), on the frames `from` .. `of` of each `of`.
static const struct {
	int8_t step;
	uint8_t from, of;
} AKYVMIX01_AIR_WAYS[18] = {
	{0, 0, 0}, {-11, 1, 1}, {-5, 1, 1}, {-3, 1, 1}, {-2, 1, 1}, {-1, 1, 1}, {-1, 3, 3}, {0, 0, 0}, {1, 3, 3}, {1, 2, 2},
	{1, 2, 3}, {1, 2, 5}, {1, 2, 10}, {1, 2, 15}, {1, 2, 20}, {1, 2, 30}, {1, 2, 45}, {1, 2, 60},
};

int16_t NGAkyVMix01AirStep(uint8_t way) {
	return way < 18 ? AKYVMIX01_AIR_WAYS[way].step : 0;
}

static AkyVMix01LaraState akyvmix01_lara;
static AkyVMix01SwitchCount akyvmix01_counts[AKYVMIX01_LARA_SETS];   // 536
static AkyVMix01SlotChange akyvmix01_slots[AKYVMIX01_LARA_SETS];     // 534 with a set
static struct {
	int16_t item, ocb;
} akyvmix01_disabled[128];   // 534 without: the OCB an object had
static int32_t akyvmix01_disabled_count = 0;
static bool akyvmix01_heal_disabled = false;   // a Windows save's: what the plugin's frame code wrote is taken back

static bool AkyVMix01UnderWater() {
	return lara.water_status == LW_UNDERWATER;
}

static int32_t AkyVMix01FlareLifetime() {
	const int32_t lifetime = get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks;
	return lifetime == 0xffff ? 900 : lifetime;
}

// 534's mark for an object of this slot: 1111, -2, or 0 - it has none.
static int16_t AkyVMix01MarkOf(int16_t slot) {
	if ((slot >= FLOOR_TRAPDOOR1 && slot <= CEILING_TRAPDOOR2) || (slot >= PUSHPULL_DOOR1 && slot <= DOUBLE_DOORS) ||
	        slot == SARCOPHAGUS || slot == DEATH_SLIDE || slot == FALLING_BLOCK || slot == FALLING_BLOCK2 ||
	        slot == CROWBAR_SWITCH || slot == UNDERWATER_SWITCH1 || slot == UNDERWATER_SWITCH2 || slot == LEVER_SWITCH ||
	        slot == JUMP_SWITCH || slot == PULLEY)
		return AKYVMIX01_USE_MARK;
	return slot >= SWITCH_TYPE1 && slot <= SWITCH_TYPE6 ? -2 : 0;
}

// Asked by the objects' collision routines before Lara uses one. The plugin's frame code holds every object
// with the mark, whether 534 or the level's author wrote it. (A falling block with any OCB and a
// SWITCH_TYPE with one below 0 are refused by the engine itself.)
bool NGAkyVMix01UseDisabled(const ITEM_INFO* item) {
	return item->trigger_flags == AKYVMIX01_USE_MARK && AkyVMix01MarkOf(item->object_number) == AKYVMIX01_USE_MARK && NGAky01PluginNumber() > 0;
}

static void AkyVMix01ResetLaraEffects() {
	AkyVMix01LaraState& s = akyvmix01_lara;
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME || gfInitialiseGame) {
		s = {};   // CORRECTED (7); a savegame brings its own
	} else {
		// The next level: 516 goes on (its help: "break it before leaving the level") with the full air
		// she starts with; the old tank waits for way 5.
		s.tank_last_set = s.tank_on;
		s.tank_last = s.tank_air;
		s.tank_air = NGFlepExePatches()->lara_air_max;
		s.tank_held = false;
		s.tank_saved_set = false;
		s.tank_saved = 0;
		s.air_wanted = s.air_now = s.air_tick = 0;
		s.air_running = false;
	}
	memset(akyvmix01_counts, 0, sizeof(akyvmix01_counts));
	memset(akyvmix01_slots, 0, sizeof(akyvmix01_slots));
	akyvmix01_disabled_count = 0;
	akyvmix01_heal_disabled = false;
}

static bool AkyVMix01IsLaraFlipEffect(uint16_t flip_number) {
	switch (flip_number) {
		case 504: case 505: case 506: case 510: case 514: case 515: case 516: case 518: case 534: case 536: case 540:
			return true;
		default:
			return false;
	}
}

static int32_t AkyVMix01FindDisabled(int32_t item_index) {
	for (int32_t i = 0; i < akyvmix01_disabled_count; i++) {
		if (akyvmix01_disabled[i].item == item_index)
			return i;
	}
	return -1;
}

static void AkyVMix01NoteDisabled(int32_t item_index, int16_t ocb) {
	int32_t i = AkyVMix01FindDisabled(item_index);
	if (i < 0) {
		if (akyvmix01_disabled_count >= (int32_t)(sizeof(akyvmix01_disabled) / sizeof(akyvmix01_disabled[0]))) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 534: more than %d objects disabled at once - item %d gets the OCB 0 when it works again",
			      akyvmix01_disabled_count, item_index);
			return;
		}
		i = akyvmix01_disabled_count++;
	}
	akyvmix01_disabled[i].item = (int16_t)item_index;
	akyvmix01_disabled[i].ocb = ocb;
}

static void AkyVMix01SetUsable(uint16_t record_id, const AkyVMix01ParamRecord* record, bool usable, bool unusable) {
	int32_t item_index;
	ITEM_INFO* item = AkyVMix01RecordItem(534, record_id, record->words[1], &item_index);
	if (!item)
		return;
	const int32_t set = record->words[4] & 0xff;

	if (set != 0xff) {
		if (set < 1 || set > AKYVMIX01_LARA_SETS)
			return;
		AkyVMix01SlotChange& c = akyvmix01_slots[set - 1];
		const int16_t works = (int16_t)record->words[2], rests = (int16_t)record->words[3];
		const int16_t to = usable ? works : rests;
		if (!(usable && c.on == 1) && !(unusable && item->object_number == works))
			return;
		if (to < 0 || to >= NUMBER_OBJECTS || !objects[to].loaded) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 534: record %u gives item %d the slot %d, which this level does not have", (uint32_t)record_id,
			      item_index, (int32_t)to);
			return;
		}
		item->object_number = to;
		c = {};
		if (unusable) {
			c.on = 1;
			c.item = (int16_t)item_index;
			c.slot = to;
		}
		AkyVMix01ObjectTrace(534, record_id, usable ? "works again, item / slot" : "no use, item / slot", item_index, to);
		return;
	}

	const int16_t slot = item->object_number, mark = AkyVMix01MarkOf(slot);
	if (!mark)
		return;
	const int32_t noted = AkyVMix01FindDisabled(item_index);
	if (unusable && item->trigger_flags != mark) {
		if ((slot == FALLING_BLOCK || slot == FALLING_BLOCK2 || slot == CROWBAR_SWITCH) && item->trigger_flags)
			return;
		if (slot == PULLEY && item->trigger_flags != 1)
			return;
		AkyVMix01NoteDisabled(item_index, item->trigger_flags);
		item->trigger_flags = mark;
	} else if (usable && mark == -2) {
		// The record names the OCB; IGNORE (which the plugin wrote as it is: no use) - its own.
		if (record->words[2] != 0xffff)
			item->trigger_flags = (int16_t)record->words[2];
		else if (item->trigger_flags == mark)
			item->trigger_flags = noted >= 0 ? akyvmix01_disabled[noted].ocb : 0;
	} else if (usable && item->trigger_flags == mark) {
		item->trigger_flags = noted >= 0 ? akyvmix01_disabled[noted].ocb : slot == PULLEY ? 1 : 0;
	}
	if (usable && noted >= 0)
		akyvmix01_disabled[noted] = akyvmix01_disabled[--akyvmix01_disabled_count];
	AkyVMix01ObjectTrace(534, record_id, usable ? "works again, item / OCB" : "no use, item / OCB", item_index, item->trigger_flags);
}

static bool AkyVMix01AtLastFrame(const ITEM_INFO* item, int32_t a, int32_t b) {
	const int32_t anim = item->anim_number, first = objects[item->object_number].anim_index;
	return (anim == first + a || anim == first + b) && anim >= 0 && anim < num_anims && item->frame_number == anims[anim].frame_end;
}

static bool NGAkyVMix01LaraFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	AkyVMix01LaraState& s = akyvmix01_lara;
	const uint16_t word = (uint16_t)(((extra & 0xff) << 8) | (timer & 0xff));
	const int32_t way = timer & 0xff;

	switch (flip_number) {
		case 504: {
			// The engine's own routines (the inventory's "combine" / "separate"): 0 on, 1 off.
			const bool revolver = way == 1;
			if ((way != 1 && way != 2) || !((revolver ? lara.sixshooter_type_carried : lara.crossbow_type_carried) & W_PRESENT))
				return true;
			if ((revolver ? lara.crossbow_type_carried : lara.sixshooter_type_carried) & W_LASERSIGHT) {
				if (revolver)
					combine_crossbow_lasersight(1);
				else
					combine_revolver_lasersight(1);
			}
			if (lara.lasersight) {
				if (revolver)
					combine_revolver_lasersight(0);
				else
					combine_crossbow_lasersight(0);
			}
			break;
		}
		case 505:
			if ((way == 1 || way == 3) && (lara.sixshooter_type_carried & W_LASERSIGHT))
				combine_revolver_lasersight(1);
			if ((way == 2 || way == 3) && (lara.crossbow_type_carried & W_LASERSIGHT))
				combine_crossbow_lasersight(1);
			break;
		case 506:
			if ((lara.shotgun_type_carried & W_PRESENT) && (way == 1 || way == 2))
				lara.shotgun_type_carried = (int8_t)(W_PRESENT | (way == 1 ? W_AMMO1 : W_AMMO2));
			break;
		case 510: {
			if (!NGIsLaraHolding(7))
				return true;
			const int32_t lifetime = AkyVMix01FlareLifetime(), frames = (int16_t)word * 30;
			s.flare_wait = 0;
			if (word == 1001)
				lara.flare_age = (int16_t)lifetime;
			else if (frames <= lifetime - 30)
				lara.flare_age = (int16_t)(lifetime - frames);
			else
				s.flare_wait = (int16_t)(frames - (lifetime - 30) > 32767 ? 32767 : frames - (lifetime - 30));
			AkyVMix01ObjectTrace(510, word, "flare's age / frames it is held", lara.flare_age, s.flare_wait);
			return true;
		}
		case 514: {
			const int16_t air = (int16_t)(18 * (way > 100 ? 100 : way));
			if (AkyVMix01UnderWater()) {
				lara.air = air;
				if (s.tank_on)
					s.tank_air = air;
			} else if (s.tank_on) {
				s.tank_air = lara.air = air;
				if (s.tank_saved_set && lara.water_status != LW_SURFACE)
					s.tank_saved = air;
			}
			break;
		}
		case 515:
			if (way < 1 || way > 17)
				return true;
			s.air_wanted = (uint8_t)(way == 7 ? 0 : way);
			break;
		case 516:
			switch (way) {
				case 1:
				case 5:
					if (!s.tank_on)   // on land her air is full, whatever the frame she climbed out in left
						s.tank_air = AkyVMix01UnderWater() || lara.water_status == LW_SURFACE ? lara.air : NGFlepExePatches()->lara_air_max;
					s.tank_on = true;
					if (way == 5 && s.tank_last_set) {
						s.tank_air = lara.air = s.tank_last;
						s.tank_last_set = false;
					}
					break;
				case 2:
					s.tank_on = s.tank_held = s.tank_saved_set = s.tank_last_set = false;
					s.tank_air = s.tank_saved = s.tank_last = 0;
					break;
				case 3:
					if (s.tank_held) {
						s.tank_saved = s.tank_air;
						s.tank_saved_set = true;
					}
					break;
				case 4:
					if (s.tank_on && s.tank_saved_set)
						s.tank_air = lara.air = s.tank_saved;
					break;
				default:
					return true;
			}
			break;
		case 518:
			if (way == 1 || way == 2)
				s.endless_dash = way == 1;
			break;
		case 534:
		case 536: {
			const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord(
			    (uint16_t)(flip_number == 534 ? AKYVMIX01_PARAM_ITEM_INTERACTION : AKYVMIX01_PARAM_SWITCH_USAGE), (uint16_t)way);
			const int32_t e = extra & 0xff;
			if (!record) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %u: no %s record %d in this level", (uint32_t)flip_number,
				      flip_number == 534 ? "PARAM_ITEM_INTERACTION" : "PARAM_SWITCH_USAGE", way);
				return true;
			}
			if (e != 1 && e != 2)
				return true;
			if (flip_number == 534) {
				AkyVMix01SetUsable((uint16_t)way, record, e == 1, e == 2);
				return true;
			}
			const int32_t set = (int16_t)record->words[4];
			if (set < 1 || set > AKYVMIX01_LARA_SETS)
				return true;
			AkyVMix01SwitchCount& c = akyvmix01_counts[set - 1];
			c = {};
			if (e == 1) {
				int32_t item_index;
				const ITEM_INFO* item = AkyVMix01RecordItem(536, (uint16_t)way, record->words[1], &item_index);
				if (!item)
					return true;
				c.on = 1;
				c.item = (int16_t)item_index;
				c.anim_on = (uint8_t)record->words[2];
				c.anim_off = (uint8_t)record->words[3];
				c.at_end = AkyVMix01AtLastFrame(item, c.anim_on, c.anim_off);
			}
			AkyVMix01ObjectTrace(536, (uint16_t)way, e == 1 ? "counts, set / switch" : "counts no more, set / switch", set, c.item);
			return true;
		}
		case 540: {
			const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, word);
			if (!record) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 540: no PARAM_OBJECT_ADDITIONAL record %u in this level", (uint32_t)word);
				return true;
			}
			const int16_t how = (int16_t)record->words[3];
			int32_t item_index;
			if ((how != 3 && how != 4) || !AkyVMix01RecordItem(540, word, record->words[1], &item_index))
				return true;
			AkyVMix01HoldEnemy(AKYVMIX01_HOLD_NO_TOUCH, item_index, how == 3 ? 1 : 0, 0);
			AkyVMix01ObjectTrace(540, word, how == 3 ? "does not hurt by touch, item" : "hurts again, item", item_index, how);
			return true;
		}
		default:
			return false;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_LARAFLIP: gc=%u flipeffect %u <&> %d; revolver %#x crossbow %#x shotgun %#x lasersight %d air %d water %d "
		        "515 %d tank %d %d saved %d %d last %d %d dash %d\n", (uint32_t)GlobalCounter, (uint32_t)flip_number, way,
		        (uint32_t)(uint8_t)lara.sixshooter_type_carried, (uint32_t)(uint8_t)lara.crossbow_type_carried, (uint32_t)(uint8_t)lara.shotgun_type_carried,
		        (int32_t)lara.lasersight, (int32_t)lara.air, (int32_t)lara.water_status, (int32_t)s.air_wanted, s.tank_on ? 1 : 0, (int32_t)s.tank_air,
		        s.tank_saved_set ? 1 : 0, (int32_t)s.tank_saved, s.tank_last_set ? 1 : 0, (int32_t)s.tank_last, s.endless_dash ? 1 : 0);
		fflush(stderr);
	}
	return true;
}

// The head of a cycle, before the items' control.
static void AkyVMix01LaraEffectsCycleBegin() {
	AkyVMix01LaraState& s = akyvmix01_lara;

	if (akyvmix01_heal_disabled) {
		akyvmix01_heal_disabled = false;
		for (int32_t i = 0; i < level_items; i++) {
			ITEM_INFO* item = &items[i];
			if (item->object_number < 0 || item->object_number >= NUMBER_OBJECTS || !NGAkyVMix01UseDisabled(item) || AkyVMix01FindDisabled(i) >= 0)
				continue;
			const int16_t slot = item->object_number;
			if (slot == PULLEY) {
				if (item->item_flags[1] == 1)
					item->item_flags[1] = 0;
			} else if (slot == FALLING_BLOCK || slot == FALLING_BLOCK2 || slot == CROWBAR_SWITCH) {
				if (item->item_flags[0] == 1)
					item->item_flags[0] = 0;
			} else if (slot >= UNDERWATER_SWITCH1 && slot <= JUMP_SWITCH) {
				if (item->current_anim_state == 3 && item->anim_number >= 0 && item->anim_number < num_anims)
					item->current_anim_state = anims[item->anim_number].current_anim_state;
			} else if (item->status == ITEM_ACTIVE && !item->active) {
				item->status = ITEM_INACTIVE;
			}
		}
	}

	if (s.air_wanted && !s.air_running && AkyVMix01UnderWater()) {
		s.air_running = true;
		s.air_now = s.air_wanted;
		s.air_tick = 0;
	}
	if (s.endless_dash)
		DashTimer = 120;

	for (const AkyVMix01SlotChange& c : akyvmix01_slots) {
		ITEM_INFO* item = c.on == 1 ? AkyVMix01TrapItem(c.item) : NULL;
		if (item)
			item->object_number = c.slot;
	}
	for (AkyVMix01SwitchCount& c : akyvmix01_counts) {
		const ITEM_INFO* item = c.on == 1 ? AkyVMix01TrapItem(c.item) : NULL;
		if (!item)
			continue;
		const bool at_end = AkyVMix01AtLastFrame(item, c.anim_on, c.anim_off);
		if (at_end && !c.at_end) {
			c.count++;
			AkyVMix01ObjectTrace(536, 0, "used: switch / times", c.item, c.count);
		}
		c.at_end = at_end;
	}
}

// Behind the control phase, where TRNG runs the plugin's progressive actions.
static void AkyVMix01LaraEffectsFrameEnd() {
	AkyVMix01LaraState& s = akyvmix01_lara;

	if (s.flare_wait) {
		if (!NGIsLaraHolding(7)) {
			s.flare_wait = 0;
		} else {
			s.flare_wait--;
			if (lara.flare_age > 30 || !s.flare_wait)
				lara.flare_age = 30;
		}
	}

	if (s.air_running) {
		if (!AkyVMix01UnderWater() || lara.air < 1) {
			s.air_running = false;
		} else {
			const auto& w = AKYVMIX01_AIR_WAYS[s.air_now];
			s.air_tick++;
			// (Not where TRNG's endless air holds it still: the plugin counted it up or down there.)
			if (s.air_tick >= w.from && !NGLaraHasInfiniteAir() && !(gfLevelFlags & NGFlepExePatches()->lara_air_exempt_level_flag))
				lara.air += w.step;
			if (s.air_tick >= w.of)
				s.air_tick = 0;
		}
	}

	if (s.tank_on) {
		const bool dive = s.tank_held && AkyVMix01UnderWater();
		s.tank_held = !AkyVMix01UnderWater();
		// The engine fills her air as she dives in from land, and adds 10 as she leaves the surface.
		if (s.tank_held || (dive && lara.air > s.tank_air))
			lara.air = s.tank_air;
		else
			s.tank_air = lara.air;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX_AIR")) {
		fprintf(stderr, "AKYVMIX01_AIR: gc=%u air %d water %d state %d room %d%s hp %d; 515 %d now %d tick %d run %d; tank %d %d held %d; flare %d %d wait %d; dash %d\n",
		        (uint32_t)GlobalCounter, (int32_t)lara.air, (int32_t)lara.water_status, (int32_t)lara_item->current_anim_state,
		        (int32_t)lara_item->room_number, (room[lara_item->room_number].flags & ROOM_UNDERWATER) ? "w" : "", (int32_t)lara_item->hit_points,
		        (int32_t)s.air_wanted, (int32_t)s.air_now, (int32_t)s.air_tick, s.air_running ? 1 : 0, s.tank_on ? 1 : 0, (int32_t)s.tank_air,
		        s.tank_held ? 1 : 0, NGIsLaraHolding(7) ? 1 : 0, (int32_t)lara.flare_age, (int32_t)s.flare_wait, (int32_t)DashTimer);
		fflush(stderr);
	}
}

void NGAkyVMix01GetLaraEffects(AkyVMix01LaraState* state, AkyVMix01SwitchCount* counts, AkyVMix01SlotChange* slots) {
	*state = akyvmix01_lara;
	memcpy(counts, akyvmix01_counts, sizeof(akyvmix01_counts));
	memcpy(slots, akyvmix01_slots, sizeof(akyvmix01_slots));
}

void NGAkyVMix01SetLaraGameState(const AkyVMix01LaraState* state) {
	akyvmix01_lara = *state;
}

void NGAkyVMix01SetLaraLevelState(const AkyVMix01SwitchCount* counts, const AkyVMix01SlotChange* slots) {
	memset(akyvmix01_counts, 0, sizeof(akyvmix01_counts));
	memset(akyvmix01_slots, 0, sizeof(akyvmix01_slots));
	for (int32_t i = 0; i < AKYVMIX01_LARA_SETS; i++) {
		if (counts[i].on == 1 && AkyVMix01TrapItem(counts[i].item))
			akyvmix01_counts[i] = counts[i];
		if (slots[i].on == 1 && AkyVMix01TrapItem(slots[i].item) && slots[i].slot >= 0 && slots[i].slot < NUMBER_OBJECTS &&
		        objects[slots[i].slot].loaded) {
			akyvmix01_slots[i] = slots[i];
			items[slots[i].item].object_number = slots[i].slot;
		}
	}
	akyvmix01_heal_disabled = true;
}

// Chunk 0x847B, kinds 11 - 16 (their fields: above NGAkyVMix01ObjectWords).
static int32_t AkyVMix01LaraEffectWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub) {
	const AkyVMix01LaraState& s = akyvmix01_lara;
	auto add = [&](uint16_t kind, uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
		if (at + 5 > max_words)
			return;
		out[at++] = kind;
		out[at++] = a;
		out[at++] = b;
		out[at++] = c;
		out[at++] = d;
	};
	const uint16_t flags = (uint16_t)((s.tank_on ? 1 : 0) | (s.tank_held ? 2 : 0) | (s.tank_saved_set ? 4 : 0) | (s.tank_last_set ? 8 : 0) |
	                                  (s.endless_dash ? 0x10 : 0));
	if (!for_hub && flags)
		add(11, flags, (uint16_t)s.tank_air, (uint16_t)s.tank_saved, (uint16_t)s.tank_last);
	if (!for_hub && s.flare_wait)
		add(12, (uint16_t)s.flare_wait, 0, 0, 0);
	if (s.air_wanted || s.air_running)
		add(13, (uint16_t)(s.air_wanted | (s.air_running ? 0x100 : 0)), s.air_now, s.air_tick, 0);
	for (int32_t i = 0; i < AKYVMIX01_LARA_SETS; i++) {
		const AkyVMix01SwitchCount& c = akyvmix01_counts[i];
		if (c.on)
			add(14, (uint16_t)(i | (c.at_end ? 0x100 : 0)), (uint16_t)c.item, (uint16_t)(c.anim_on | (c.anim_off << 8)), (uint16_t)c.count);
		if (akyvmix01_slots[i].on)
			add(15, (uint16_t)i, (uint16_t)akyvmix01_slots[i].item, (uint16_t)akyvmix01_slots[i].slot, 0);
	}
	for (int32_t i = 0; i < akyvmix01_disabled_count; i++) {
		const ITEM_INFO* item = AkyVMix01TrapItem(akyvmix01_disabled[i].item);
		if (item && item->trigger_flags == AkyVMix01MarkOf(item->object_number))
			add(16, (uint16_t)akyvmix01_disabled[i].item, (uint16_t)akyvmix01_disabled[i].ocb, 0, 0);
	}
	return at;
}

static void AkyVMix01ReadLaraEffectWords(const uint16_t* w) {
	AkyVMix01LaraState& s = akyvmix01_lara;
	ITEM_INFO* item;
	switch (w[0]) {
		case 11:
			s.tank_on = w[1] & 1;
			s.tank_held = (w[1] & 2) != 0;
			s.tank_saved_set = (w[1] & 4) != 0;
			s.tank_last_set = (w[1] & 8) != 0;
			s.endless_dash = (w[1] & 0x10) != 0;
			s.tank_air = (int16_t)w[2];
			s.tank_saved = (int16_t)w[3];
			s.tank_last = (int16_t)w[4];
			break;
		case 12:
			s.flare_wait = (int16_t)w[1];
			break;
		case 13:
			if ((w[1] & 0xff) <= 17 && w[2] <= 17) {
				s.air_wanted = (uint8_t)(w[1] & 0xff);
				s.air_running = (w[1] & 0x100) != 0;
				s.air_now = (uint8_t)w[2];
				s.air_tick = (uint8_t)w[3];
			}
			break;
		case 14:
			if ((w[1] & 0xff) < AKYVMIX01_LARA_SETS && w[2] < (uint16_t)level_items) {
				AkyVMix01SwitchCount& c = akyvmix01_counts[w[1] & 0xff];
				c.on = 1;
				c.at_end = (w[1] & 0x100) != 0;
				c.item = (int16_t)w[2];
				c.anim_on = (uint8_t)w[3];
				c.anim_off = (uint8_t)(w[3] >> 8);
				c.count = (int16_t)w[4];
			}
			break;
		case 15:
			if (w[1] < AKYVMIX01_LARA_SETS && w[3] < NUMBER_OBJECTS && objects[w[3]].loaded && (item = AkyVMix01TrapItem(w[2])) != NULL) {
				akyvmix01_slots[w[1]].on = 1;
				akyvmix01_slots[w[1]].item = (int16_t)w[2];
				akyvmix01_slots[w[1]].slot = (int16_t)w[3];
				item->object_number = (int16_t)w[3];
			}
			break;
		case 16:
			if (AkyVMix01TrapItem(w[1]))
				AkyVMix01NoteDisabled(w[1], (int16_t)w[2]);
			break;
		default:
			break;
	}
}

extern uint32_t NGItemStatusDwordOf(const ITEM_INFO* item);   // trng_condition.cpp
// --- the conditions on Lara (log 1272) ----------------------------------------
//
// 151 - 158, 160 - 163, 166 - 174, 179, 180, 196 - 198, 202, 204, 206 - 209, handlers in
// the table 0x10014dc0 (number - 116). They read Lara through TRNG's Savegame Memory
// (air, gun type and status, the weapons' bytes, the left arm, flare_age, the status
// byte of field 18, RopePtr / RopeLastX, death_count, the item she uses) and TRNG's own
// conditions 1 / 2 (inventory), 5 (an action), 13 (a game command), 25 (on the floor),
// 30 (an animation), 31 (a state), 35 (what she holds), 81 (the room), 85 (a sound).
// 203, 151's way 2 and 204's other objects read what flipeffects 536, 516 and 534 keep (log
// 1302, the section above).
//
// CORRECTED, six slips (the port's ruling, log 1272):
//  1. 151 out of the water: "equal", "more" and "at least" compared the condition's
//     own number (151 / 18 = 8 %), and full air (1799 and up) counted as out of the
//     water. Here false out of the water (the engine's water status since log 1302: not
//     wading waist-deep either), and full air is 100 %.
//  2. 152: the percentage as a float (DashTimer / 1.2), so "equal" held only at
//     multiples of 5; here the nearest whole percent. And the motorbike's nitro, which
//     its help names, was never seen (her state there is the bike's); here it is.
//  3. 161 without a target wrote a number that names no object into TRNG's Selected
//     Item and answered from whatever object was looked up last. Here false, and the
//     Selected Item stays.
//  4. 163 / 179 compared the whole status byte with a list: crouched with the scope (in
//     the narrow places where it works crouched), a revolver shot of the last seconds,
//     burning green made them false. Here the bits they mean. 163's "either weapon,
//     shooting or not" also missed the crossbow while its bolt flies.
//  5. 167 "no weapon, not drawing or holstering": with a flare in her hand the plugin
//     answered "drawing or holstering" instead. Here a flare is no weapon.
//  6. 198 wrote the distance's absolute value back into the rope position 197 reads
//     (and the next frame takes as "before"). Here it is worked out aside.

static_assert(SFX_DESERT_EAGLE_FIRE == 121 && LASERSIGHT_ITEM == 0x172 && PUSHABLE_OBJECT1 == 0x9c && PUSHABLE_OBJECT5 == 0xa0 &&
              ROLLINGBALL == 0x82 && ROPE == 0x92 && PARALLEL_BARS == 0x1d7 && TIGHT_ROPE == 0x1e0 && SWITCH_TYPE1 == 0x132 &&
              SWITCH_TYPE6 == 0x137 && FLOOR_TRAPDOOR1 == 0x7d && CEILING_TRAPDOOR2 == 0x80 && PUSHPULL_DOOR1 == 0x14a &&
              DOUBLE_DOORS == 0x14f && SARCOPHAGUS == 0x153 && DEATH_SLIDE == 0x1a4 && CROWBAR_SWITCH == 0x140 &&
              UNDERWATER_SWITCH1 == 0x13a && UNDERWATER_SWITCH2 == 0x13b && LEVER_SWITCH == 0x13e && JUMP_SWITCH == 0x13f &&
              PULLEY == 0x141 && SHOTGUN_ANIM == 3 && CROSSBOW_ANIM == 4 && GRENADE_GUN_ANIM == 5 && FLARE_ANIM == 7 &&
              AS_DASH == 73 && AS_DASHDIVE == 74 && AS_PICKUP == 39 && AS_FLAREPICKUP == 67 && LARA_ANIM_ROPEKICK == 387 &&
              LARA_ANIM_SWINGFWD == 394 && LARA_ANIM_LIGHT_TORCH1 == 427, "the numbers AkyVMix01's conditions on Lara name");

static int16_t akyvmix01_rope_x = 0;          // 0x100226b5: RopeLastX, taken while she swings
static int16_t akyvmix01_rope_x_before = 0;   // 0x100226b7: the frame before's
static bool akyvmix01_flare_held = false;     // 0x10022699: she held a flare at the top of the frame

static bool AkyVMix01LaraAnim(int32_t n) {
	return lara_item->anim_number - objects[T4PlusGetLaraSlotID()].anim_index == n;
}

// cbCycleBegin's part (0x10015167, 0x10015340).
static void AkyVMix01LaraCycleBegin() {
	if (!lara_item)
		return;
	akyvmix01_flare_held = NGIsLaraHolding(7);
	if (AkyVMix01LaraAnim(LARA_ANIM_ROPEKICK) || AkyVMix01LaraAnim(LARA_ANIM_SWINGFWD)) {
		akyvmix01_rope_x_before = akyvmix01_rope_x;
		akyvmix01_rope_x = (int16_t)lara.RopeLastX;
	}
}

static void AkyVMix01ResetLara() {
	akyvmix01_rope_x = 0;
	akyvmix01_rope_x_before = 0;
	akyvmix01_flare_held = false;
}

static bool AkyVMix01IsLaraCondition(uint16_t condition_code) {
	switch (condition_code) {
		case 151: case 152: case 153: case 154: case 155: case 156: case 157: case 158:
		case 160: case 161: case 162: case 163:
		case 166: case 167: case 168: case 169: case 170: case 171: case 172: case 173: case 174:
		case 179: case 180: case 196: case 197: case 198: case 202: case 203: case 204:
		case 206: case 207: case 208: case 209:
			return true;
		default:
			return false;
	}
}

// TRNG's condition 13: a game command, every bit of its mask in the input word.
static bool AkyVMix01Command(int32_t n) {
	static const uint32_t masks[] = {IN_FORWARD, IN_BACK, IN_LEFT, IN_RIGHT, IN_DUCK, IN_SPRINT, IN_WALK,
	                                 IN_JUMP, IN_ACTION | IN_SELECT, IN_DRAW, IN_FLARE};
	return n >= 0 && n < (int32_t)(sizeof(masks) / sizeof(masks[0])) && ((uint32_t)input & masks[n]) == masks[n];
}

static bool AkyVMix01ByteIs(uint8_t value, std::initializer_list<uint8_t> list) {
	for (uint8_t v : list) {
		if (value == v)
			return true;
	}
	return false;
}

// The motorbike's nitro burns (bike.cpp: Dash and Action, DashTimer, the booster - flag 0x100).
static bool AkyVMix01BikeNitro() {
	if (lara.vehicle == NO_ITEM)
		return false;
	const ITEM_INFO* vehicle = T4PlusGetItemInfoForID(lara.vehicle);
	return vehicle && vehicle->object_number == T4PlusGetMotorbikeSlotID() && vehicle->data &&
	       (((const BIKEINFO*)vehicle->data)->flags & 0x100);
}

// 163: Lara looks through the scope (lara.Busy, bit 0x10 of the status byte).
static bool AkyVMix01ScopeLook(int32_t holding) {
	return NGIsLaraHolding(holding) && lara.Busy;
}

static bool AkyVMix01LaraCondition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	int32_t relation = 0, number = 0;
	switch (condition_code) {
		case 151: {
			// (E) 1 her air under water, 2 the tank's (flipeffect 516), out of it.
			if (!AkyVMix01RecordRelation(151, object, (uint16_t)object, &relation, &number) || (extra != 1 && extra != 2))
				return false;
			if (extra == 2)
				return akyvmix01_lara.tank_on && !AkyVMix01UnderWater() && AkyVMix01NumberRelation(relation, akyvmix01_lara.tank_air / 18, number);
			return AkyVMix01UnderWater() && AkyVMix01NumberRelation(relation, (int16_t)lara.air / 18, number);
		}
		case 152: {
			if (!AkyVMix01RecordRelation(152, object, (uint16_t)object, &relation, &number))
				return false;
			const int16_t s = lara_item->current_anim_state;
			if (s != AS_DASH && s != AS_DASHDIVE && !AkyVMix01BikeNitro())
				return false;
			const double percent = DashTimer / 1.2;
			switch (relation) {
				case 1: return (int32_t)floor(percent + 0.5) == number;
				case 2: return percent > number;
				case 3: return percent >= number;
				case 4: return percent < number;
				case 5: return percent <= number;
				default: return false;
			}
		}
		// The weapons' bytes against the plugin's lists: 1 present, 4 lasersight, 8 / 0x10 / 0x20 the ammunition.
		case 153: {
			const uint8_t b = (uint8_t)lara.shotgun_type_carried;
			return object == 1 ? b == 0 : object == 2 ? AkyVMix01ByteIs(b, {8, 0x10}) : object == 3 ? b == 9 : object == 4 ? b == 0x11 : false;
		}
		case 154: {
			const uint8_t b = (uint8_t)lara.uzis_type_carried;
			return object == 1 ? b == 0 : object == 2 ? b == 8 : object == 3 ? b == 9 : false;
		}
		case 155: {
			const uint8_t b = (uint8_t)lara.sixshooter_type_carried;
			return object == 1 ? b == 0 : object == 2 ? AkyVMix01ByteIs(b, {8, 0xc}) : object == 3 ? b == 9 : object == 4 ? b == 0xd : false;
		}
		case 156: {
			const uint8_t b = (uint8_t)lara.grenade_type_carried;
			switch (object) {
				case 1: return b == 0;
				case 2: return AkyVMix01ByteIs(b, {8, 0x10, 0x20});
				case 3: return b == 9;
				case 4: return b == 0x11;
				case 5: return b == 0x21;
				default: return false;
			}
		}
		case 157: {
			const uint8_t b = (uint8_t)lara.crossbow_type_carried;
			switch (object) {
				case 1: return b == 0;
				case 2: return AkyVMix01ByteIs(b, {8, 0x10, 0x20, 0xc, 0x14, 0x24});
				case 3: return AkyVMix01ByteIs(b, {9, 0xd});
				case 4: return AkyVMix01ByteIs(b, {0x11, 0x15});
				case 5: return AkyVMix01ByteIs(b, {0x21, 0x25});
				case 6: return AkyVMix01ByteIs(b, {9, 0x11, 0x21});
				case 7: return AkyVMix01ByteIs(b, {0xd, 0x15, 0x25});
				default: return false;
			}
		}
		case 158: {
			// "On a weapon": the revolver's byte 0xd, the crossbow's 0xd / 0x15 / 0x25; else
			// TRNG's conditions 1 / 2 on the lasersight in the inventory.
			const bool on_weapon = (uint8_t)lara.sixshooter_type_carried == 0xd ||
			                       AkyVMix01ByteIs((uint8_t)lara.crossbow_type_carried, {0xd, 0x15, 0x25});
			const bool in_inventory = NGInventoryItemOp(LASERSIGHT_ITEM, NG_INV_OP_GET, 0) != 0;
			switch (object) {
				case 1: return !on_weapon && !in_inventory;
				case 2: return in_inventory;
				case 3: return on_weapon;
				case 4: return on_weapon || in_inventory;
				default: return false;
			}
		}
		// lara.target: what the automatic aim has picked. 161 leaves it as TRNG's
		// Selected Item (Savegame Memory 2).
		case 160:
			return lara.target != NULL;
		case 161: {
			if (!lara.target)
				return false;   // CORRECTED (3)
			const int32_t target = (int32_t)(lara.target - items);
			ng_selected_item_index = target;
			return lara.target->object_number == object;
		}
		case 162:
			return lara.target != NULL && (int32_t)(lara.target - items) == item_index;
		case 163: {
			// <#> 1 revolver, 2 crossbow, 3 either; (E) 1 shooting, 2 not, 3 either. The revolver
			// shoots while its sound (121, DESERT_EAGLE_FIRE) plays, the crossbow from its
			// shot until has_fired goes (AlertNearbyGuards, at the next 128-frame step).
			const bool revolver = (object == 1 || object == 3) && AkyVMix01ScopeLook(2);
			const bool crossbow = (object == 2 || object == 3) && AkyVMix01ScopeLook(6);
			const bool revolver_shoots = SoundEffectIsPlaying(SFX_DESERT_EAGLE_FIRE);
			switch (extra) {
				case 1: return (revolver && revolver_shoots) || (crossbow && lara.has_fired);
				case 2: return (revolver && !revolver_shoots) || (crossbow && !lara.has_fired);
				case 3: return revolver || crossbow;
				default: return false;
			}
		}
		case 166: {
			const int16_t back = lara.back_gun;
			return object == 1 ? back == SHOTGUN_ANIM || back == CROSSBOW_ANIM || back == GRENADE_GUN_ANIM : back == object;
		}
		case 167: {
			bool weapon = false;
			for (int32_t w = 1; w <= 6; w++)
				weapon = weapon || NGIsLaraHolding(w);
			const bool flare = NGIsLaraHolding(7);
			const bool moving = !flare && (lara.gun_status == LG_DRAW_GUNS || lara.gun_status == LG_UNDRAW_GUNS);
			switch (object) {
				case 1: return !weapon;
				case 2: return !weapon && !moving;   // CORRECTED (5): the plugin with a flare: `moving` without `!flare`
				case 3: return !flare && lara.gun_status == LG_DRAW_GUNS;
				case 4: return !flare && lara.gun_status == LG_UNDRAW_GUNS;
				case 5: return moving;
				case 6: return weapon;
				case 7: return weapon && AkyVMix01Command(8);
				case 8: return weapon && !AkyVMix01Command(8);
				default: return false;
			}
		}
		case 168: {
			// <#> 1 picking up (state 39 with the torch in her hand), 2 throwing, 3 dropping
			// (Savegame Memory 20: left_arm.lock 1 / 2), 4 either; (E) 1 out, 2 lit, 3 any.
			const int32_t lock = lara.left_arm.lock;
			const bool action = object == 1 ? lara_item->current_anim_state == AS_PICKUP : object == 2 ? lock == 1 :
			                    object == 3 ? lock == 2 : object == 4 ? lock == 1 || lock == 2 : false;
			return action && (extra == 1 ? NGIsLaraHolding(8) : extra == 2 ? NGIsLaraHolding(9) : extra == 3 ? NGIsLaraHolding(16) : false);
		}
		case 169: {
			// (E) 1 - 6 the torch lit at a flame, 7 - 12 a flame lit with the torch, 13 - 18
			// either: the first of each six any lighting (left_arm.lock 3), the others
			// Lara's animations 427 - 431; <#> a PARAM_NUMBER_RELATION on the frame, or
			// 1001 the whole animation (and the only one for "any").
			const int32_t way = extra;
			if (way < 1 || way > 18)
				return false;
			const int32_t group = (way - 1) / 6, k = (way - 1) % 6;
			if (!NGIsLaraHolding(group == 0 ? 8 : group == 1 ? 9 : 16))
				return false;
			int32_t frame_base = 0;
			if (k == 0) {
				if (lara.left_arm.lock != 3)
					return false;
			} else {
				const int32_t anim = LARA_ANIM_LIGHT_TORCH1 + k - 1;
				if (!AkyVMix01LaraAnim(anim))
					return false;
				frame_base = anims[objects[T4PlusGetLaraSlotID()].anim_index + anim].frame_base;
			}
			if (object == 1001)
				return true;
			if (object > 1001 || k == 0)
				return false;
			return AkyVMix01RecordRelation(169, object, (uint16_t)object, &relation, &number) &&
			       AkyVMix01NumberRelation(relation, lara_item->frame_number, frame_base + number);
		}
		// The flare in her left arm: FLARE_ANIM's animations (Savegame Memory 91 / 90, its
		// animation and frame) - + 0 holding, + 1 throwing (frame 1 its start), + 3 lighting.
		case 170:
			return lara.left_arm.anim_number == objects[FLARE_ANIM].anim_index + 3;
		case 171: {
			const bool picking = lara_item->current_anim_state == AS_FLAREPICKUP;
			return object == 1 ? picking && !NGIsLaraHolding(7) : object == 2 ? picking && NGIsLaraHolding(7) : object == 3 ? picking : false;
		}
		case 172: {
			const bool throw_start = lara.left_arm.anim_number == objects[FLARE_ANIM].anim_index + 1 && lara.left_arm.frame_number == 1;
			const bool drop = akyvmix01_flare_held && AkyVMix01Command(9);   // she drew a weapon
			switch (object) {
				case 1: return throw_start;
				case 2: return throw_start && AkyVMix01Command(10);
				case 3: return throw_start && !AkyVMix01Command(10);
				case 4: return drop;
				case 5: return throw_start || drop;
				default: return false;
			}
		}
		case 173:
			return lara.left_arm.anim_number == objects[FLARE_ANIM].anim_index && !lara.left_arm.flash_gun;
		case 174: {
			// <#> seconds; (E) 1 equal, 2 more, 3 less - of the time the flare in her hand has left.
			// CORRECTED (log 1302): the time 510 holds it for counts too.
			if (!NGIsLaraHolding(7))
				return false;
			const int32_t age = (int16_t)lara.flare_age, wait = akyvmix01_lara.flare_wait;
			const int32_t left = AkyVMix01FlareLifetime() - (wait ? 30 - wait : age), asked = object * 30;
			return extra == 1 ? left == asked : extra == 2 ? left > asked && age > 0 : extra == 3 ? left < asked : false;
		}
		case 179:
			// The scarab's square (lara.OnBeetleFloor), and TRNG's condition 25, (E) 1: on the floor.
			// CORRECTED (4): the bit, not the byte's fourteen values.
			return lara.OnBeetleFloor && lara_item->pos.y_pos == lara_item->floor;
		case 180: {
			const int32_t count = (int16_t)lara.death_count;
			return extra == 1 ? count == object : extra == 2 ? count > object : extra == 3 ? count < object && count >= 1 : false;
		}
		case 196:
			// RopePtr is a uint32_t here (-1 = none); the plugin's test is a signed dword's.
			return object == 1 ? (int32_t)lara.RopePtr >= 0 : object == 2 ? (int32_t)lara.RopePtr < 0 : false;
		case 197: {
			// <#> 1 any, 2 idly (no Dash), 3 with Dash; (E) the swing (1 - 3 forwards, 4 - 6
			// backwards, 7 - 9 either) and the lean (first of three any, second in front of
			// the rope, third behind it).
			if (object < 1 || object > 3 || (object == 2 && AkyVMix01Command(5)) || (object == 3 && !AkyVMix01Command(5)))
				return false;
			if (!AkyVMix01LaraAnim(LARA_ANIM_ROPEKICK) && !AkyVMix01LaraAnim(LARA_ANIM_SWINGFWD))
				return false;
			const int32_t way = extra;
			if (way < 1 || way > 9)
				return false;
			const int16_t x = akyvmix01_rope_x, before = akyvmix01_rope_x_before;
			if (way <= 3 && !(before < x))
				return false;
			if (way >= 4 && way <= 6 && !(before > x))
				return false;
			const int32_t lean = (way - 1) % 3;
			return lean == 0 ? true : lean == 1 ? x >= 1 : x < 0;
		}
		case 198: {
			if (!AkyVMix01RecordRelation(198, object, (uint16_t)object, &relation, &number))
				return false;
			if (!AkyVMix01LaraAnim(LARA_ANIM_ROPEKICK) && !AkyVMix01LaraAnim(LARA_ANIM_SWINGFWD))
				return false;
			// CORRECTED (6): the plugin writes this back into the rope position.
			return AkyVMix01NumberRelation(relation, (int16_t)abs(akyvmix01_rope_x), number);
		}
		case 202:
			return lara.vehicle != NO_ITEM && lara.vehicle == item_index;
		case 203: {
			// PARAM_OBJECT_ADDITIONAL {id, moveable, -, -, relation}: the uses flipeffect 536 has counted.
			const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
			if (!record) {
				AkyVMix01ReportOnce(203, object, "its PARAM_OBJECT_ADDITIONAL record does not exist in this level");
				return false;
			}
			if (!AkyVMix01RecordRelation(203, object, record->words[4], &relation, &number))
				return false;
			const int32_t index = NGScriptItemIndex(record->words[1]);
			if (index < 0) {
				AkyVMix01ReportOnce(203, object, "its moveable is not defined in this level");
				return false;
			}
			int32_t uses = 0;
			for (const AkyVMix01SwitchCount& c : akyvmix01_counts) {
				if (c.on == 1 && c.item == index)
					uses = c.count;
			}
			return AkyVMix01NumberRelation(relation, uses, number);
		}
		case 204: {
			// (E) 1 enabled, 2 disabled. Trapdoors, switches, doors, the sarcophagus, the death
			// slide and falling blocks by OCB 1111 (flipeffect 534's mark), SWITCH_TYPE1 - 6 by OCB
			// -2, the tightrope by TRNG's status dword (action 77: 0x22, else 0x20); the rest by
			// 534's five sets.
			ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			if (!item || (extra != 1 && extra != 2))
				return false;
			const int16_t slot = item->object_number;
			bool enabled = true;
			if (const int16_t mark = AkyVMix01MarkOf(slot)) {
				enabled = item->trigger_flags != mark;
			} else if (slot == TIGHT_ROPE) {
				const uint32_t dword = NGItemStatusDwordOf(item);
				return extra == 1 ? dword == 0x20 : dword == 0x22;
			} else {
				for (const AkyVMix01SlotChange& c : akyvmix01_slots)
					enabled = enabled && !(c.on == 1 && c.item == item_index);
			}
			return extra == 1 ? enabled : !enabled;
		}
		// Savegame Memory 87, the item Lara uses (rope, pole, pushable, bars, rolling ball - log
		// 1206), and her animation.
		case 206: {
			ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			if (!item || item->object_number < PUSHABLE_OBJECT1 || item->object_number > PUSHABLE_OBJECT5 || NGGetItemIndexUsedByLara() != item_index)
				return false;
			const bool ready = AkyVMix01LaraAnim(120), release = AkyVMix01LaraAnim(121), pull = AkyVMix01LaraAnim(122),
			           push = AkyVMix01LaraAnim(123);
			switch (extra) {
				case 1: return ready || release || pull || push;
				case 2: return ready;
				case 3: return release;
				case 4: return push;
				case 5: return pull;
				case 6: return push || pull;
				default: return false;
			}
		}
		case 207: {
			ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			return item && item->object_number == ROLLINGBALL && NGGetItemIndexUsedByLara() == item_index && AkyVMix01LaraAnim(316);
		}
		case 208: {
			ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			if (!item || item->object_number != ROPE || NGGetItemIndexUsedByLara() != item_index)
				return false;
			static const int16_t way_anims[15][6] = {
				{0}, {392, 393}, {392}, {393}, {374}, {376}, {375}, {384}, {385}, {387}, {394}, {371, 373, 379}, {379}, {371, 373},
				{386, 406, 407, 409, 410, 411}};
			if (extra < 1 || extra > 14)
				return false;
			for (int16_t anim : way_anims[extra]) {
				if (anim && AkyVMix01LaraAnim(anim))
					return true;
			}
			return false;
		}
		case 209: {
			ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			if (!item || item->object_number != PARALLEL_BARS || NGGetItemIndexUsedByLara() != item_index || extra < 1 || extra > 3)
				return false;
			return AkyVMix01LaraAnim(460 + extra);
		}
		default:
			return false;
	}
}

// T4P_DEBUG_AKYVMIX=1: one line per question, with what it was answered from.
static void AkyVMix01LaraConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index, bool result) {
	const ITEM_INFO* item = item_index >= 0 && item_index < level_items ? &items[item_index] : NULL;
	fprintf(stderr, "AKYVMIX01_LARACOND: gc=%u condition %d <#> %d (E) %d item %d -> %d; state %d anim %d frame %d air %d room %d dash %d "
	        "gun %d status %d back %d arm %d %d lock %d flash %d flare_age %d busy %d fired %d ducked %d beetle %d target %d vehicle %d "
	        "nitro %d rope %d x %d before %d deaths %d used %d input %#x sixshooter %#x crossbow %#x shotgun %#x uzis %#x grenade %#x "
	        "lasersight %d water %d lit %d onfloor %d snd %d tslot %d iob %d iocb %d idw %#x life %d held %d flarebase %d sel %d sb %#x\n",
	        (uint32_t)GlobalCounter, (int32_t)condition_code, object, (int32_t)extra, item_index, result ? 1 : 0,
	        (int32_t)lara_item->current_anim_state, (int32_t)(lara_item->anim_number - objects[T4PlusGetLaraSlotID()].anim_index),
	        (int32_t)(lara_item->frame_number - anims[lara_item->anim_number].frame_base), (int32_t)lara.air, (int32_t)lara_item->room_number,
	        (int32_t)DashTimer, (int32_t)lara.gun_type, (int32_t)lara.gun_status, (int32_t)lara.back_gun, (int32_t)lara.left_arm.anim_number,
	        (int32_t)lara.left_arm.frame_number, (int32_t)lara.left_arm.lock, (int32_t)lara.left_arm.flash_gun, (int32_t)lara.flare_age,
	        (int32_t)lara.Busy, (int32_t)lara.has_fired, (int32_t)lara.IsDucked, (int32_t)lara.OnBeetleFloor,
	        lara.target ? (int32_t)(lara.target - items) : -1, (int32_t)lara.vehicle, AkyVMix01BikeNitro() ? 1 : 0, (int32_t)lara.RopePtr,
	        (int32_t)akyvmix01_rope_x, (int32_t)akyvmix01_rope_x_before, (int32_t)lara.death_count, (int32_t)NGGetItemIndexUsedByLara(),
	        (uint32_t)input, (uint32_t)(uint8_t)lara.sixshooter_type_carried, (uint32_t)(uint8_t)lara.crossbow_type_carried,
	        (uint32_t)(uint8_t)lara.shotgun_type_carried, (uint32_t)(uint8_t)lara.uzis_type_carried, (uint32_t)(uint8_t)lara.grenade_type_carried,
	        NGInventoryItemOp(LASERSIGHT_ITEM, NG_INV_OP_GET, 0), (room[lara_item->room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
	        (int32_t)lara.LitTorch, lara_item->pos.y_pos == lara_item->floor ? 1 : 0, SoundEffectIsPlaying(SFX_DESERT_EAGLE_FIRE) ? 1 : 0,
	        lara.target ? (int32_t)lara.target->object_number : -1, item ? (int32_t)item->object_number : -1, item ? (int32_t)item->trigger_flags : 0,
	        item ? NGItemStatusDwordOf(item) : 0, get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks,
	        akyvmix01_flare_held ? 1 : 0, (int32_t)objects[FLARE_ANIM].anim_index, (int32_t)ng_selected_item_index,
	        (uint32_t)(lara.OnBeetleFloor | lara.BurnGreen << 1 | lara.IsDucked << 2 | lara.has_fired << 3 | lara.Busy << 4 | lara.LitTorch << 5 |
	                   lara.IsClimbing << 6 | lara.Fired << 7));
	fflush(stderr);
}
// --- the triggers on timers (log 1303) -----------------------------------------
//
// Flipeffects 511 - 513 and 517, conditions 175 - 178: handlers 0x1000293a, 0x1000299f, 0x10002a41, 0x10002dcc and
// 0x1000e253, 0x1000e2ab, 0x1000e441, 0x1000e607; its progressive actions 2 (0x100185b7) and 3 (0x100185ef), and
// cbCycleBegin at 0x100152fb. "The screen timer" is the exe's own (savegame.Level.Timer, 0x7F7746): the engine adds
// 1 a frame while it is not 0, flipeffect 86 sets it to 1 or 0, the level flag GF_TIMER decides whether it is seen.
//   511  the timer seen (1) or not (2): the level flag. TRNG saves the word, NGRestoreLevelFlags takes the bit.
//   512  counts down from big number <&> (seconds), when it stands at 0. Its action takes 2 a frame.
//   513  2 shows the time of this moment, the timer runs on unseen; 1 shows the timer again.
//   517  2 / 3: from now on / no more, the timer is kept for the next level; 1 takes it up there.
//   175  seen / not seen; 176 its seconds, the unseen time while 513 shows another: (E) 1 to the frame, 2 whole seconds
//   177  the seconds an object's timer still has, PARAM_OBJECT_ADDITIONAL {id, moveable, the trigger's seconds, 1 positive
//        / 2 negative timer, PARAM_NUMBER_RELATION}; 178 (E) 1 it stands at the trigger's time (Lara on the trigger),
//        2 / 3 it runs, positive / negative, 4 it does not run
//
// CORRECTED:
//  1. 512 while the timer runs starts nothing, as its help says - but noted "a countdown runs", and nothing took that
//     back: 513 did nothing from then on (a time it was just showing stood for good), and 517 carried an ordinary
//     timer into the next level as a countdown.
//  2. 512 counted its frames in a word: from 2185 seconds (36:25) on it stopped after the rest of a division by 65536
//     frames, and the timer went upwards from there.
//  3. In a cutscene the engine's timer stands still; a countdown went twice as fast there, and the time 513 keeps
//     unseen ran on. (The same while TRNG's flipeffect 347 stops the clocks.)
//  4. Both outlived their level: after a countdown that was still running 513 did nothing in the next one, and after
//     513's second way 176 answered from the old level's time, until a restore that nobody needs there.
//  5. 178 (E) 3 and 177 for a negative timer took -1 for the last frame of one: it is the
//     engine's mark of a positive one that has run out (TriggerActive), and (E) 4 says so in the same frame.
//  6. 517 kept the time 513 shows, not the timer's.
//  7. A countdown started again in the frame after its end was not known as one. One begun by a GlobalTrigger lost
//     two frames at once, a time shown from there gained one: they come behind the frame's count.
// Kept: 176's "less" and "at most" are false while the timer stands at 0; 517 gives back the last time the timer had,
// also one the level itself had stopped (its help: not to use it then).

static struct {
	uint8_t mode;        // 0 the engine's own way, 1 counting down (512), 2 another time is shown (513)
	uint32_t head;       // GameTimer as this frame found it: it differs once the engine has counted
	bool fresh;          // begun behind this frame's count, by a GlobalTrigger or an organizer
	int32_t shown;       // 2: the time on the screen
	int32_t running;     // 2: the timer's own
	bool keep;           // 517: the timer is being kept for the next level
	bool kept_down;      // it was a countdown
	int32_t kept;
} akyvmix01_timer;

static bool AkyVMix01IsTimerFlipEffect(uint16_t flip_number) {
	return (flip_number >= 511 && flip_number <= 513) || flip_number == 517;
}

extern bool NGFreezeAllStopsClocks();   // trng_progressive_action.cpp

// The engine has counted the timer on in this frame, or would have.
static bool AkyVMix01TimerCounted() {
	return GameTimer != akyvmix01_timer.head && !akyvmix01_timer.fresh && !GLOBAL_playing_cutseq && !NGFreezeAllStopsClocks();
}

static int32_t AkyVMix01ScreenTimer() {
	return akyvmix01_timer.mode == 2 ? akyvmix01_timer.running : (int32_t)savegame.Level.Timer;
}

static void AkyVMix01ResetTimer() {
	auto& t = akyvmix01_timer;
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME || gfInitialiseGame)
		t = {};   // a savegame brings its own
	t.mode = 0;
	t.shown = t.running = 0;
}

static bool NGAkyVMix01TimerFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	auto& t = akyvmix01_timer;
	const int32_t way = timer & 0xff, word = ((extra & 0xff) << 8) | way;
	const bool late = GameTimer != t.head;
	switch (flip_number) {
		case 511:
			return NGAkyVMix01LevelFlag(511, GF_TIMER, way);
		case 512: {
			if ((int32_t)savegame.Level.Timer != 0)
				break;
			const int32_t seconds = word < MAX_NG_BIG_NUMBERS ? (int32_t)current_big_numbers[word].big_number : 0;
			savegame.Level.Timer = (uint32_t)(seconds * 30);
			t.mode = seconds ? 1 : 0;
			t.fresh = late;
			break;
		}
		case 513:
			if (way == 2 && !t.mode && (int32_t)savegame.Level.Timer != 0) {
				t.mode = 2;
				t.shown = t.running = (int32_t)savegame.Level.Timer;
				t.fresh = late;
			} else if (way == 1 && t.mode == 2 && (int32_t)savegame.Level.Timer != 0) {   // (not in the frame 86 stops it)
				savegame.Level.Timer = (uint32_t)(t.running + (AkyVMix01TimerCounted() ? 1 : 0));
				t.mode = 0;
				t.shown = t.running = 0;
			}
			break;
		case 517:
			if (way == 1 && t.keep) {
				savegame.Level.Timer = (uint32_t)t.kept;
				t.mode = t.kept_down && t.kept > 0 ? 1 : 0;
				t.fresh = late;
				t.keep = false;
			} else if (way == 2 || way == 3) {
				t.keep = way == 2;
			}
			break;
		default:
			return false;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_TIMERFLIP: gc=%u flipeffect %u <&> %d: timer %d, mode %d, shown %d, unseen %d, kept %d%s%s\n",
		        (uint32_t)GlobalCounter, (uint32_t)flip_number, word, (int32_t)savegame.Level.Timer, (int32_t)t.mode, t.shown, t.running,
		        t.kept, t.kept_down ? " down" : "", t.keep ? ", being kept" : "");
		fflush(stderr);
	}
	return true;
}

// The head of a cycle (0x100152fb).
static void AkyVMix01TimerCycleBegin() {
	auto& t = akyvmix01_timer;
	t.head = GameTimer;
	t.fresh = false;
	if (t.keep && (int32_t)savegame.Level.Timer != 0) {
		t.kept = AkyVMix01ScreenTimer();
		t.kept_down = t.mode == 1;
	}
}

// Behind the control phase and the GlobalTriggers: the plugin's actions 2 and 3.
static void AkyVMix01TimerFrameEnd() {
	auto& t = akyvmix01_timer;
	const int32_t now = (int32_t)savegame.Level.Timer;
	if (t.mode == 1) {
		if (AkyVMix01TimerCounted())
			savegame.Level.Timer = (uint32_t)(now > 2 ? now - 2 : 0);
		if ((int32_t)savegame.Level.Timer <= 0)
			t.mode = 0;
	} else if (t.mode == 2) {
		if (AkyVMix01TimerCounted())
			t.running++;
		savegame.Level.Timer = (uint32_t)t.shown;
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX_TIMER")) {
		fprintf(stderr, "AKYVMIX01_TIMER: gc=%u timer %d -> %d mode %d unseen %d kept %d%s keep %d seen on screen %d cutscene %d\n",
		        (uint32_t)GlobalCounter, now, (int32_t)savegame.Level.Timer, (int32_t)t.mode, t.running, t.kept,
		        t.kept_down ? " down" : "", t.keep ? 1 : 0, (gfLevelFlags & GF_TIMER) ? 1 : 0, (int32_t)GLOBAL_playing_cutseq);
		fflush(stderr);
	}
}

void NGAkyVMix01GetTimer(AkyVMix01TimerState* out) {
	const auto& t = akyvmix01_timer;
	*out = {t.mode, t.keep, t.kept_down, t.shown, t.running, t.kept};
}

void NGAkyVMix01SetTimer(const AkyVMix01TimerState* in) {
	auto& t = akyvmix01_timer;
	t = {};
	t.mode = in->mode;
	t.head = GameTimer;
	t.keep = in->keep;
	t.kept_down = in->kept_down;
	t.kept = in->kept;
	if (t.mode == 2) {
		t.shown = in->shown;
		t.running = in->running;
	}
}

static bool AkyVMix01IsTimerCondition(uint16_t condition_code) {
	return condition_code >= 175 && condition_code <= 178;
}

static bool AkyVMix01TimerCondition(uint16_t condition_code, int32_t object, uint16_t extra) {
	int32_t relation, number;
	if (condition_code == 175) {
		const bool seen = (gfLevelFlags & GF_TIMER) != 0;
		return object == 1 ? seen : object == 2 && !seen;
	}
	if (condition_code == 176) {
		if (!AkyVMix01RecordRelation(176, object, (uint16_t)object, &relation, &number))
			return false;
		const int32_t now = AkyVMix01ScreenTimer(), from = number * 30, next = from + 30;
		const bool on = (int32_t)savegame.Level.Timer > 0, whole = extra == 2;
		switch (relation) {
			case 1: return whole ? now >= from && now < next : extra == 1 && now == from;
			case 2: return whole ? now >= next : extra == 1 && now > from;
			case 3: return now >= from;
			case 4: return now < from && on;
			case 5: return (whole ? now < next : extra == 1 && now <= from) && on;
			default: return false;
		}
	}

	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
	if (!record) {
		AkyVMix01ReportOnce(condition_code, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
		return false;
	}
	// Read before the next search: the debug hook's record is one buffer.
	const int32_t item_index = NGScriptItemIndex(record->words[1]);
	const int32_t whole = (int16_t)record->words[2] * 30, sign = record->words[3];
	const uint16_t relation_id = record->words[4];
	const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(condition_code, object, "its moveable is not defined in this level");
		return false;
	}
	const int32_t left = abs((int32_t)item->timer);
	const bool positive = item->timer > 0, negative = item->timer < -1;   // CORRECTED (5): -1, run out
	if (condition_code == 178) {
		switch (extra) {
			case 1: return left == whole;
			case 2: return positive && left < whole;
			case 3: return negative && left < whole;
			case 4: return !positive && !negative;
			default: return false;
		}
	}
	if (!((positive && sign == 1) || (negative && sign == 2)) || !AkyVMix01RecordRelation(177, object, relation_id, &relation, &number))
		return false;
	// "More" and "at least" leave out the time while Lara stands on the trigger.
	return AkyVMix01NumberRelation(relation, left, number * 30) && ((relation != 2 && relation != 3) || left < whole);
}

// T4P_DEBUG_AKYVMIX=1: one line per question, with what it was answered from.
static void AkyVMix01TimerConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, bool result) {
	int32_t left = 0, item_index = -1;
	if (condition_code >= 177) {
		const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
		item_index = record ? NGScriptItemIndex(record->words[1]) : -1;
		const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
		left = item ? item->timer : 0;
	}
	fprintf(stderr, "AKYVMIX01_TIMERCOND: gc=%u condition %u <#> %d (E) %u -> %d; timer %d mode %d unseen %d flag %d; item %d timer %d\n",
	        (uint32_t)GlobalCounter, (uint32_t)condition_code, object, (uint32_t)extra, result ? 1 : 0, (int32_t)savegame.Level.Timer,
	        (int32_t)akyvmix01_timer.mode, akyvmix01_timer.running, (gfLevelFlags & GF_TIMER) ? 1 : 0, item_index, left);
	fflush(stderr);
}

// --- the triggers on items and the inventory (log 1304) ------------------------
//
// Flipeffects 502, 503, 580 and 584, conditions 121, 122 and 150: handlers 0x10001c91, 0x10001d4e, 0x10008c99,
// 0x10008e17 and 0x10009841, 0x10009881, 0x1000bc65; 580's "for ever" at the end of cbCycleBegin (0x1001849a). They
// go through TRNG's table of the savegame memory, as 500 / 501 do: 40 - 51 the twelve puzzle items, 58 - 71 what is
// counted in words, 72 the scarab's uses, 83 the item the inventory was closed at.
//   502 / 503  the counter <&> plus / minus big number (E): at most 32767, 5461 shells of the shotgun (kept in
//              sixths), at least 0
//   580  the mechanical scarab lasts <&> uses; 255 for ever, which only 0 ends (the next use breaks it)
//   584  how the inventory shows item (E): the PARAM_INVENTORY_ITEM record <&> {id, name, place, size, three angles
//        in degrees, the flags}, IGNORE = as it is
//   121  the inventory was last closed at item <#>; 119 it has not been open in this game (the title clears it)
//   122  the scarab's uses against a PARAM_NUMBER_RELATION, whose number -1 is "for ever"
//   150  how many Lara has of (E), 1 - 12 puzzle items, 13 - 26 the counters: a PARAM_NUMBER_RELATION, 1001
//        unlimited, 1002 not
//
// CORRECTED (the port's ruling: all six):
//  1. 150 asked a shotgun counter for -6 to call it unlimited. The engine's mark is -1 there too - and what the
//     plugin's own 500 writes: 1001 was never true, and unlimited shells were fewer than any number.
//  2. 150 read a puzzle item's byte as a word: the next item's number was in it, 256 for each piece of it.
//  3. 122 read the scarab's byte as a word as well, and with it the time the soldiers stay blind after a flash grenade.
//     580 wrote it: a number ended their blindness, and "for ever" did so every frame - a flash grenade blinded only the
//     soldiers that moved behind it in the frame it went off, and not for long.
//  4. 502 for the shotgun compared sixths with shells: from 911 shells on any addition made it 5461.
//  5. 502 on an unlimited counter made it limited (-1 plus the number), 503 took it all away.
//  6. 584 was not in a savegame - after a load the item had its old name and place - and outlived the game it was made
//     in: it stayed for a new game or another savegame until the program was closed.
// Kept: a script line of the next level (Puzzle=, Key=, ...) takes the item over from 584 again; 580 with a number
// changes nothing while "for ever" is on (its help).

const int32_t AKYVMIX01_VIEW_ITEMS = 119;    // the exe's table, 0x4AC068
const int32_t AKYVMIX01_VIEW_FIELDS = 7;     // the record's words 1 - 7
const int32_t AKYVMIX01_ITEM_NEVER_OPENED = 119;

struct AkyVMix01ItemView {
	uint8_t set;                             // bit f: field f + 1 is 584's
	int16_t word[AKYVMIX01_VIEW_FIELDS];     // as the record has it
	int16_t was[AKYVMIX01_VIEW_FIELDS];      // as the inventory had it
};
static AkyVMix01ItemView akyvmix01_views[AKYVMIX01_VIEW_ITEMS];
static bool akyvmix01_scarab_endless = false;

static bool AkyVMix01IsInventoryFlipEffect(uint16_t flip_number) {
	return flip_number == 502 || flip_number == 503 || flip_number == 580 || flip_number == 584;
}

static int16_t* AkyVMix01ViewField(int32_t index, int32_t field) {
	INVOBJ& o = inventry_objects_list[index];
	switch (field) {
		case 0: return &o.objname;
		case 1: return &o.yoff;
		case 2: return &o.scale1;
		case 3: return &o.yrot;
		case 4: return &o.xrot;
		case 5: return &o.zrot;
		default: return &o.flags;
	}
}

// What the plugin makes of a record's word (0x10008e92 ..): the place upside down, the angles from degrees.
static int16_t AkyVMix01ViewValue(int32_t field, int16_t word) {
	switch (field) {
		case 0: return word < 0 ? word : (int16_t)CalculateTextIDForPuzzleItemName(word);   // below 0: an Extra NG string
		case 1: return (int16_t)-word;
		case 3: case 5: return (int16_t)((word * 32768) / 180);
		case 4: return (int16_t)(((360 - word) * 32768) / 180);
		default: return word;
	}
}

static void AkyVMix01SetView(int32_t index, int32_t field, int16_t word) {
	AkyVMix01ItemView& v = akyvmix01_views[index];
	int16_t* now = AkyVMix01ViewField(index, field);
	if (!(v.set & (1 << field)))
		v.was[field] = *now;
	v.set |= (uint8_t)(1 << field);
	v.word[field] = word;
	*now = AkyVMix01ViewValue(field, word);
}

// Still as 584 left it? TRNG's flipeffects on the inventory memory and a harpoon level write there too.
static bool AkyVMix01ViewHolds(int32_t index, int32_t field) {
	const AkyVMix01ItemView& v = akyvmix01_views[index];
	return (v.set & (1 << field)) && *AkyVMix01ViewField(index, field) == AkyVMix01ViewValue(field, v.word[field]);
}

void NGAkyVMix01InventoryScripted(int32_t index) {
	if (index >= 0 && index < AKYVMIX01_VIEW_ITEMS)
		akyvmix01_views[index].set = 0;
}

static void AkyVMix01ResetInventory() {
	if (gfCurrentLevel != 0 && gfGameMode != GF_GAME_MODE_SAVEGAME && !gfInitialiseGame)
		return;   // into the next level both go along
	for (int32_t i = 0; i < AKYVMIX01_VIEW_ITEMS; i++) {
		for (int32_t f = 0; f < AKYVMIX01_VIEW_FIELDS; f++) {
			if (AkyVMix01ViewHolds(i, f))
				*AkyVMix01ViewField(i, f) = akyvmix01_views[i].was[f];
		}
		akyvmix01_views[i].set = 0;
	}
	akyvmix01_scarab_endless = false;   // a savegame brings its own
}

bool NGAkyVMix01GetScarabEndless() {
	return akyvmix01_scarab_endless;
}

void NGAkyVMix01SetScarabEndless(bool endless) {
	akyvmix01_scarab_endless = endless;
}

// The end of the plugin's cbCycleBegin.
static void AkyVMix01InventoryCycleBegin() {
	if (akyvmix01_scarab_endless)
		lara.beetle_uses = 1;
}

// Chunk 0x847B, kind 17 (its fields: above NGAkyVMix01ObjectWords).
static int32_t AkyVMix01InventoryWords(uint16_t* out, int32_t at, int32_t max_words, bool for_hub) {
	for (int32_t i = 0; i < AKYVMIX01_VIEW_ITEMS && !for_hub; i++) {
		for (int32_t f = 0; f < AKYVMIX01_VIEW_FIELDS; f++) {
			if (!AkyVMix01ViewHolds(i, f) || at + 5 > max_words)
				continue;
			const uint16_t w[5] = {17, (uint16_t)i, (uint16_t)f, (uint16_t)akyvmix01_views[i].word[f], 0};
			memcpy(out + at, w, sizeof(w));
			at += 5;
		}
	}
	return at;
}

static void AkyVMix01ReadInventoryWords(const uint16_t* w) {
	if (w[1] < AKYVMIX01_VIEW_ITEMS && w[2] < AKYVMIX01_VIEW_FIELDS)
		AkyVMix01SetView(w[1], w[2], (int16_t)w[3]);
}

static bool NGAkyVMix01InventoryFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	const int32_t way = timer & 0xff, index = extra & 0xff;
	const bool trace = T4P_GETENV("T4P_DEBUG_AKYVMIX") != NULL;
	if (flip_number == 502 || flip_number == 503) {
		if (way < AKYVMIX01_ITEM_MEMORY_FIRST || way > AKYVMIX01_ITEM_MEMORY_LAST) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %d: %d is not one of the inventory counters 58..71 - nothing done",
			      (int32_t)flip_number, way);
			return true;
		}
		const int32_t had = (int16_t)NGNumericGetSavegameValue((uint32_t)way);
		const int32_t number = index < MAX_NG_BIG_NUMBERS ? (int32_t)current_big_numbers[index].big_number : 0;
		const bool shells = way == AKYVMIX01_ITEM_MEMORY_SHOTGUN1 || way == AKYVMIX01_ITEM_MEMORY_SHOTGUN2;
		const int32_t most = shells ? 0x7ffe : 0x7fff;
		int32_t amount = had;
		if (had != -1) {
			amount = had + (flip_number == 502 ? number : -number) * (shells ? 6 : 1);
			amount = flip_number == 502 && amount > most ? most : amount < 0 ? 0 : amount;
			NGNumericSetSavegameValue((uint32_t)way, amount);
		}
		if (trace)
			fprintf(stderr, "AKYVMIX01_INVFLIP: gc=%u flipeffect %u counter %d number %d: %d -> %d\n", (uint32_t)GlobalCounter,
			        (uint32_t)flip_number, way, number, had, amount);
	} else if (flip_number == 580) {
		if (way == 255) {
			akyvmix01_scarab_endless = true;
		} else {
			lara.beetle_uses = (int8_t)way;
			if (way == 0)
				akyvmix01_scarab_endless = false;
		}
		if (trace)
			fprintf(stderr, "AKYVMIX01_INVFLIP: gc=%u flipeffect 580 <&> %d: the scarab has %d uses%s\n", (uint32_t)GlobalCounter, way,
			        (int32_t)(uint8_t)lara.beetle_uses, akyvmix01_scarab_endless ? ", for ever" : "");
	} else {
		const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_INVENTORY_ITEM, (uint16_t)way);
		if (!record || index >= AKYVMIX01_VIEW_ITEMS) {
			NGLog(NG_LOG_TYPE_ERROR, !record ? "AkyVMix01 flipeffect 584: no Parameters=PARAM_INVENTORY_ITEM record with id %d on this level (item %d) - nothing done"
			                                 : "AkyVMix01 flipeffect 584, record %d: %d is no item of the inventory - nothing done", way, index);
			return true;
		}
		for (int32_t f = 0; f < AKYVMIX01_VIEW_FIELDS; f++) {
			const int16_t word = (int16_t)record->words[1 + f];
			if (word == -1)
				continue;
			if (f == 0 && word >= gfNumStrings)
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect 584, record %d: the game has no text %d - the item keeps its name", way, (int32_t)word);
			else
				AkyVMix01SetView(index, f, word);
		}
		if (trace) {
			const INVOBJ& o = inventry_objects_list[index];
			const char* name = GetFixedStringForTextID(o.objname);
			fprintf(stderr, "AKYVMIX01_INVFLIP: gc=%u flipeffect 584 record %d item %d: name %d \"%s\" place %d size %d angles %d %d %d flags %d\n",
			        (uint32_t)GlobalCounter, way, index, (int32_t)o.objname, name ? name : "", (int32_t)o.yoff, (int32_t)o.scale1, (int32_t)o.yrot,
			        (int32_t)o.xrot, (int32_t)o.zrot, (int32_t)o.flags);
		}
	}
	if (trace)
		fflush(stderr);
	return true;
}

static bool AkyVMix01IsInventoryCondition(uint16_t condition_code) {
	return condition_code == 121 || condition_code == 122 || condition_code == 150;
}

static bool AkyVMix01InventoryCondition(uint16_t condition_code, int32_t object, uint16_t extra) {
	int32_t relation, number;
	if (condition_code == 121)
		return object == AKYVMIX01_ITEM_NEVER_OPENED ? GLOBAL_lastinvitem < 0 : GLOBAL_lastinvitem == object;

	if (condition_code == 122) {
		if (!AkyVMix01RecordRelation(122, object, (uint16_t)object, &relation, &number))
			return false;
		if (number == -1)
			return relation == 1 ? akyvmix01_scarab_endless : relation == 4 && !akyvmix01_scarab_endless;
		if (akyvmix01_scarab_endless)
			return relation == 2 || relation == 3;
		return AkyVMix01NumberRelation(relation, (uint8_t)lara.beetle_uses, number);
	}

	if (extra < 1 || extra > 26) {
		AkyVMix01ReportOnce(150, extra, "(E) is none of its items 1..26");
		return false;
	}
	const bool puzzle = extra <= 12, shells = extra == 19 || extra == 20;
	const int32_t have = puzzle ? (int32_t)(uint8_t)lara.puzzleitems[extra - 1] : (int32_t)(int16_t)NGNumericGetSavegameValue(extra + 0x2d);
	const bool unlimited = !puzzle && have == -1;
	if (object == 1001 || object == 1002)
		return unlimited == (object == 1001);
	if (object > 1002 || !AkyVMix01RecordRelation(150, object, (uint16_t)object, &relation, &number))
		return false;
	if (unlimited)
		return relation == 2 || relation == 3;
	return AkyVMix01NumberRelation(relation, have, number * (shells ? 6 : 1));
}

// T4P_DEBUG_AKYVMIX=1: one line per question, with what it was answered from.
static void AkyVMix01InventoryConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, bool result) {
	const int32_t have = condition_code != 150 || extra < 1 || extra > 26 ? 0
	                   : extra <= 12 ? (int32_t)(uint8_t)lara.puzzleitems[extra - 1] : (int32_t)(int16_t)NGNumericGetSavegameValue(extra + 0x2d);
	fprintf(stderr, "AKYVMIX01_INVCOND: gc=%u condition %u <#> %d (E) %u -> %d; closed at %d, scarab %d%s blind %d, count %d\n",
	        (uint32_t)GlobalCounter, (uint32_t)condition_code, object, (uint32_t)extra, result ? 1 : 0, GLOBAL_lastinvitem,
	        (int32_t)(uint8_t)lara.beetle_uses, akyvmix01_scarab_endless ? " for ever" : "", (int32_t)lara.blindTimer, have);
	fflush(stderr);
}

// --- the triggers on statistics (log 1305) ---------------------------------------
//
// Flipeffects 577 - 579 and conditions 123 - 127: handlers 0x1000855a, 0x100085e6, 0x10008768 and 0x10009a1b, 0x10009af7,
// 0x10009bc7, 0x10009cb6, 0x10009d56. cbCycleBegin (0x100182dc .. 0x10018446) copies four counters every frame - the exe's
// distance / 419 (metres), secrets and ammunition of the game, TRNG's game clock / 30 (seconds; it stands still in the menus,
// the exe's own does not) - and adds a medipack for each of TRNG's two "she has used one" marks (GlobalTriggers 6 and 7);
// cbInitLevel (0x10001485 .. 0x100015b1) works out where the level began: the game's count less what the level had when
// Lara left it, 0 the first time. Each count is kept three times: this level's, the game's, a phase 578 starts and stops.
//   577  one more medipack: <&> 1 big, 2 small, 3 "special" (a health crystal of the author's own)
//   578  the phase of <&> (1 - 3 the packs, 4 distance, 5 secrets, 6 ammunition, 7 time): (E) 1 start, from 0; 2 stop, the
//        count stands
//   579  the count (E) (1 - 9 packs: level, game, phase; then distance, secrets, ammunition, time, three each) into the
//        TRNG variable <&>
//   123 time, 124 ammunition, 125 secrets, 126 distance: (E) 1 level, 2 game, 3 phase; 127 packs: (E) as 579's 1 - 9. <#> a
//        PARAM_NUMBER_RELATION
//
// CORRECTED (the port's ruling: all seven):
//  1. TRNG's clock starts at 0 again after a jump that resets the hub. The game's time was 0 again with it, and the time of
//     the level and of a phase, counted from the old clock, below 0 - read without its sign, more than any number - until
//     the new clock had come as far as the old. Here the clock's part from before the jump is kept (time_base).
//  2. At the title after a game the level's four counts were below 0 in the same way, and the packs still the last game's.
//  3. 579 wrote Local Long Alfa, Beta and Delta (0x70 - 0x72) into the Global ones (0x30 - 0x32).
//  4. A medipack out of an unlimited supply was not counted (its help calls that a known bug), nor one ClassicInventory
//     hands out, and several used with the keys while the inventory is open counted as one: TRNG's mark is set where the
//     exe takes one away, once a frame. Here each use counts.
//  5. The ammunition is a dword of the exe, read as a word: from 32768 shots on the count was below 0.
//  6. So is the record's number above 32767 (40000 metres): "more" was never true for time and distance, always for the rest.
//  7. A counter that a script has set back left the counts from it below 0; they are 0 at least here.

enum { AKYVMIX01_STAT_DISTANCE, AKYVMIX01_STAT_SECRETS, AKYVMIX01_STAT_AMMO, AKYVMIX01_STAT_TIME, AKYVMIX01_STATS };
static_assert(AKYVMIX01_STATS == AKYVMIX01_STATISTICS, "AkyVMix01Statistics' arrays");

static AkyVMix01Statistics akyvmix01_stats;
static int32_t akyvmix01_packs_used[2];     // big, small: since the last cbCycleBegin
static bool akyvmix01_stats_loaded = false; // the game's counts are a savegame's or the hub's: the clock's base is in them

static bool AkyVMix01IsStatisticsFlipEffect(uint16_t flip_number) {
	return flip_number >= 577 && flip_number <= 579;
}

static bool AkyVMix01IsStatisticsCondition(uint16_t condition_code) {
	return condition_code >= 123 && condition_code <= 127;
}

void NGAkyVMix01NoteMedipack(bool large) {
	akyvmix01_packs_used[large ? 0 : 1]++;
}

static void AkyVMix01AddPacks(int32_t kind, int32_t n) {
	AkyVMix01Statistics& s = akyvmix01_stats;
	s.level_packs[kind] = (int16_t)(s.level_packs[kind] + n);
	s.game_packs[kind] = (int16_t)(s.game_packs[kind] + n);
	if (s.packs_on[kind])
		s.phase_packs[kind] = (int16_t)(s.phase_packs[kind] + n);
}

// What cbCycleBegin does; before a savegame and a hub block are written too, so that both have the counts of that moment.
static void AkyVMix01RefreshStatistics() {
	AkyVMix01Statistics& s = akyvmix01_stats;
	for (int32_t i = 0; i < 2; i++) {
		if (akyvmix01_packs_used[i])
			AkyVMix01AddPacks(i, akyvmix01_packs_used[i]);
		akyvmix01_packs_used[i] = 0;
	}
	s.game[AKYVMIX01_STAT_DISTANCE] = (int32_t)savegame.Game.Distance / 419;
	s.game[AKYVMIX01_STAT_SECRETS] = savegame.Game.Secrets;
	s.game[AKYVMIX01_STAT_AMMO] = (int32_t)savegame.Game.AmmoUsed;
	s.game[AKYVMIX01_STAT_TIME] = s.time_base + (int32_t)ng_game_counter / 30;
	for (int32_t i = 0; i < AKYVMIX01_STATS; i++) {
		s.level[i] = s.game[i] > s.level_start[i] ? s.game[i] - s.level_start[i] : 0;
		if (s.phase_on[i])
			s.phase[i] = s.game[i] > s.phase_start[i] ? s.game[i] - s.phase_start[i] : 0;
	}
}

static void AkyVMix01StatisticsCycleBegin() {
	AkyVMix01RefreshStatistics();
}

// Every level's setup. LOCAL is cleared (0x10001a70); a savegame brings everything, the title and a new game begin anew.
static void AkyVMix01ResetStatistics() {
	AkyVMix01Statistics& s = akyvmix01_stats;
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME || gfInitialiseGame) {
		memset(&s, 0, sizeof(s));
		akyvmix01_packs_used[0] = akyvmix01_packs_used[1] = 0;
	}
	memset(s.level_packs, 0, sizeof(s.level_packs));
	memset(s.level, 0, sizeof(s.level));
	memset(s.level_start, 0, sizeof(s.level_start));
	akyvmix01_stats_loaded = false;
}

// cbInitLevel's part, once the savegame or the hub is back. In a file the starts of the time are the clock's own (below).
void NGAkyVMix01StatisticsInitLevel(bool from_savegame) {
	AkyVMix01Statistics& s = akyvmix01_stats;
	const int32_t clock = (int32_t)ng_game_counter / 30, T = AKYVMIX01_STAT_TIME;
	if (akyvmix01_stats_loaded) {
		// The game's time in the file is the base and the clock; the Windows engine knows no base, and writes the time of
		// the frame's beginning, a second less at most.
		s.time_base = s.game[T] > clock ? s.game[T] - clock : 0;
		s.level_start[T] += s.time_base;
		s.phase_start[T] += s.time_base;
		// The secrets' start is a byte there: one below 0 - a script has taken secrets away in another level - comes back
		// 256 more; the count beside it tells.
		const int32_t S = AKYVMIX01_STAT_SECRETS;
		if (s.level_start[S] > s.game[S] && s.level[S] < 128)
			s.level_start[S] = s.level[S] > 0 ? s.game[S] - s.level[S] : s.level_start[S];
	} else if (s.time_base + clock < s.game[T]) {
		s.time_base = s.game[T] - clock;   // the hub is reset, the clock at 0 again
	}
	if (!from_savegame) {
		for (int32_t i = 0; i < AKYVMIX01_STATS; i++)
			s.level_start[i] = s.game[i] - (s.level[i] > 0 ? s.level[i] : 0);
	}
	akyvmix01_stats_loaded = false;
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_STATINIT: level %d%s: distance %d secrets %d ammunition %d time %d, the level's from %d %d %d %d; clock %d + %d\n",
		        (int32_t)gfCurrentLevel, from_savegame ? " (savegame)" : "", s.game[0], s.game[1], s.game[2], s.game[3],
		        s.level_start[0], s.level_start[1], s.level_start[2], s.level_start[3], s.time_base, clock);
		fflush(stderr);
	}
}

// For chunk 0x8046. The time's starts go out as the clock's own numbers, below 0 where the clock was younger then: the
// original takes them from its clock and gets the right time, after a reset hub too.
void NGAkyVMix01GetStatistics(AkyVMix01Statistics* out) {
	AkyVMix01RefreshStatistics();
	*out = akyvmix01_stats;
	out->level_start[AKYVMIX01_STAT_TIME] -= out->time_base;
	out->phase_start[AKYVMIX01_STAT_TIME] -= out->time_base;
}

void NGAkyVMix01SetLevelStatistics(const AkyVMix01Statistics* in) {
	AkyVMix01Statistics& s = akyvmix01_stats;
	memcpy(s.level_packs, in->level_packs, sizeof(s.level_packs));
	memcpy(s.level, in->level, sizeof(s.level));
	memcpy(s.level_start, in->level_start, sizeof(s.level_start));
	if (s.level[AKYVMIX01_STAT_TIME] < 0)
		s.level_start[AKYVMIX01_STAT_TIME] = 0;   // (1) in a savegame of the original: the clock is as old as the level
}

void NGAkyVMix01SetGameStatistics(const AkyVMix01Statistics* in) {
	AkyVMix01Statistics& s = akyvmix01_stats;
	memcpy(s.game_packs, in->game_packs, sizeof(s.game_packs));
	memcpy(s.phase_packs, in->phase_packs, sizeof(s.phase_packs));
	memcpy(s.packs_on, in->packs_on, sizeof(s.packs_on));
	memcpy(s.game, in->game, sizeof(s.game));
	memcpy(s.phase_on, in->phase_on, sizeof(s.phase_on));
	memcpy(s.phase_start, in->phase_start, sizeof(s.phase_start));
	if (in->phase[AKYVMIX01_STAT_TIME] < 0)
		s.phase_start[AKYVMIX01_STAT_TIME] = 0;
	for (int32_t i = 0; i < AKYVMIX01_STATS; i++)
		s.phase[i] = in->phase[i] > 0 ? in->phase[i] : 0;
	akyvmix01_stats_loaded = true;
}

// 579's (E); 127's are its first nine.
static bool AkyVMix01StatisticsCount(int32_t which, int32_t* value) {
	const AkyVMix01Statistics& s = akyvmix01_stats;
	if (which >= 1 && which <= 9) {
		const int32_t kind = (which - 1) % 3;
		*value = which <= 3 ? s.level_packs[kind] : which <= 6 ? s.game_packs[kind] : s.phase_packs[kind];
		return true;
	}
	if (which >= 10 && which <= 21) {
		const int32_t i = (which - 10) / 3, of = (which - 10) % 3;
		*value = of == 0 ? s.level[i] : of == 1 ? s.game[i] : s.phase[i];
		return true;
	}
	return false;
}

static bool NGAkyVMix01StatisticsFlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	const int32_t way = timer & 0xff, what = extra & 0xff;
	AkyVMix01Statistics& s = akyvmix01_stats;
	int32_t value = 0;
	bool done = true;
	if (flip_number == 577) {
		done = way >= 1 && way <= 3;
		if (done)
			AkyVMix01AddPacks(way - 1, 1);
	} else if (flip_number == 578) {
		done = way >= 1 && way <= 7 && (what == 1 || what == 2);
		if (done && way <= 3) {
			s.packs_on[way - 1] = what == 1;
			if (what == 1)
				s.phase_packs[way - 1] = 0;
		} else if (done) {
			s.phase_on[way - 4] = what == 1;
			if (what == 1) {
				s.phase[way - 4] = 0;
				s.phase_start[way - 4] = s.game[way - 4];
			}
		}
	} else {
		done = AkyVMix01StatisticsCount(what, &value) && NGNumericVariableIsPrintable((uint32_t)way);
		if (done)
			NGNumericOperation(NG_SET, (uint32_t)way, (uint32_t)value);
	}
	if (!done)
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 flipeffect %d: <&> %d, (E) %d is none of its choices - nothing done", (int32_t)flip_number, way, what);
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX01_STATFLIP: gc=%u flipeffect %u <&> %d (E) %d: %d%s\n", (uint32_t)GlobalCounter, (uint32_t)flip_number, way, what,
		        value, done ? "" : " - nothing done");
		fflush(stderr);
	}
	return true;
}

static bool AkyVMix01StatisticsCondition(uint16_t condition_code, int32_t object, uint16_t extra) {
	static const int32_t first[5] = {19, 16, 13, 10, 1};   // of 579's (E)
	int32_t relation, number, value;
	if (extra < 1 || extra > (condition_code == 127 ? 9 : 3) || !AkyVMix01StatisticsCount(first[condition_code - 123] + extra - 1, &value)) {
		AkyVMix01ReportOnce(condition_code, extra, "(E) is none of its choices");
		return false;
	}
	if (!AkyVMix01RecordRelation(condition_code, object, (uint16_t)object, &relation, &number))
		return false;
	return AkyVMix01NumberRelation(relation, value, (int32_t)(uint16_t)number);
}

// T4P_DEBUG_AKYVMIX=1: one line per question, with what it was answered from.
static void AkyVMix01StatisticsConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, bool result) {
	const AkyVMix01Statistics& s = akyvmix01_stats;
	fprintf(stderr, "AKYVMIX01_STATCOND: gc=%u condition %u <#> %d (E) %u -> %d; level %d m %d secrets %d shots %d s, packs %d %d %d; game %d %d %d %d, %d %d %d; phase %d %d %d %d, %d %d %d\n",
	        (uint32_t)GlobalCounter, (uint32_t)condition_code, object, (uint32_t)extra, result ? 1 : 0, s.level[0], s.level[1], s.level[2], s.level[3],
	        (int32_t)s.level_packs[0], (int32_t)s.level_packs[1], (int32_t)s.level_packs[2], s.game[0], s.game[1], s.game[2], s.game[3],
	        (int32_t)s.game_packs[0], (int32_t)s.game_packs[1], (int32_t)s.game_packs[2], s.phase[0], s.phase[1], s.phase[2], s.phase[3],
	        (int32_t)s.phase_packs[0], (int32_t)s.phase_packs[1], (int32_t)s.phase_packs[2]);
	fflush(stderr);
}

// --- the conditions on enemies (log 1273) ---------------------------------------
//
// 225, 226, 228, 231, 232, 235, 237 - 245, handlers in the table 0x10014dc0 (number - 116).
// They read the enemy's own fields - TRNG's status dword (+0x15ea: FITEM_ITEM_HAS_BEEN_HIT
// 0x10, FITEM_POISONED 0x100, FITEM_AI_FOLLOW 0x2000; the plugin keeps the FITEM_ codes in
// variables, 0x100272c8..), hit points, item_flags, the OCB, the animation and frame - and
// TRNG's own conditions 14 (E2 living, E3 active: an enemy living with all five code bits)
// and 21 / 23 (an animation of its slot, 0-31 / 32-63). 228, 237, 238, 243 and 245 name
// their enemy by a PARAM_OBJECT_ADDITIONAL record (additional 1 / 2, then a
// PARAM_NUMBER_RELATION record's id), the others by the moveable.
// The plugin reads an undefined moveable through NULL (its GET_ITEM returns false, unread,
// as in log 1133); here false and one line.
// 229, 233, 234 and 236 (log 1301: 0x10012a77, 0x10012f47, 0x1001305b, 0x10013162) read what
// flipeffects 547, 549, 550 and 551 hold - the jeep made friendly, the wraiths' modes.
//
// CORRECTED, two slips (the port's ruling, log 1273):
//  1. 228 keeps the seconds x 30 in one byte, so from 9 seconds on it wraps (9 s = 14
//     frames, 10 s = 44). Here the whole number of frames.
//  2. 240 "harmless": the plugin, while he spawns (animation 0) or rages (3) with his
//     count short of 999; standing between two harmless rages (1) was neither harmful nor
//     harmless. Here animation 1 counts too.
// And with log 1301:
//  3. 236's "keeping its vertical position" reads 233's word (0x1002251a), not its own
//     (0x1002251f): true for a wraith on any way unless a fire wraith is held.
//  4. The four know one creature each (as the flipeffects do), and 229 none at all: it answered
//     for the jeep that was named last whichever jeep it is asked about.
//  5. 237 - 239, 244 and 245 ask "active" by five pressed code buttons; an emitter, laser head or Hydra that
//     works from the level's start has none (as the traps of log 1298).

extern bool NGIsCreatureActive(int16_t item_num);   // trng_condition.cpp: condition 14 E2

static_assert(ENEMY_JEEP == 0x22 && GUIDE == 0x25 && SETHA == 0x2d && HORSEMAN == 0x35 && MUTANT == 0x3f && HARPY == 0x4b &&
              LITTLE_BEETLE == 0x53 && WRAITH1 == 0x56 && WRAITH4 == 0x59 && AHMET == 0x66 && LASER_HEAD == 0x1e1 &&
              HYDRA == 0x1e4 && FISH_EMITTER == 0x1eb, "the slots AkyVMix01's conditions on enemies name");

static bool AkyVMix01IsEnemyCondition(uint16_t condition_code) {
	switch (condition_code) {
		case 225: case 226: case 228: case 231: case 232: case 235: case 237: case 238: case 239: case 240: case 241:
		case 242: case 243: case 244: case 245:
		case 229: case 233: case 234: case 236:
			return true;
		default:
			return false;
	}
}

static bool AkyVMix01EnemyByRecord(uint16_t condition_code) {
	return condition_code == 228 || condition_code == 237 || condition_code == 238 || condition_code == 243 || condition_code == 245;
}

// TRNG's condition 14: E2 "living", E3 "active" - the plugin's by five pressed code buttons, here as the
// object itself asks it (CORRECTED (5)).
static bool AkyVMix01Living(int32_t item_index) {
	return NGIsCreatureActive((int16_t)item_index);
}

static bool AkyVMix01Active(int32_t item_index) {
	return NGIsCreatureActive((int16_t)item_index) && AkyVMix01TrapWorks(&items[item_index]);
}

// TRNG's conditions 21 / 23: animation <n> of the enemy's own slot.
static bool AkyVMix01EnemyAnim(const ITEM_INFO* item, int32_t n) {
	return item->anim_number - objects[item->object_number].anim_index == n;
}

// The first frame of animation <n> of the slot (the plugin's GET_ANIMATION).
static int32_t AkyVMix01SlotFrameBase(int32_t slot, int32_t n) {
	const int32_t a = objects[slot].anim_index + n;
	return a >= 0 && a < num_anims ? (int32_t)(uint16_t)anims[a].frame_base : -1;
}

static bool AkyVMix01EnemyCondition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	int32_t relation_id = 0, add1 = 0, add2 = 0;

	if (AkyVMix01EnemyByRecord(condition_code)) {
		const AkyVMix01ParamRecord* record =
		        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
		if (!record) {
			AkyVMix01ReportOnce(condition_code, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
			return false;
		}
		// Read before the next search: the debug hook's record is one buffer.
		item_index = NGScriptItemIndex(record->words[1]);
		add1 = (int16_t)record->words[2];
		add2 = (int16_t)record->words[3];
		relation_id = record->words[4];
	}

	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(condition_code, object, "its moveable is not defined in this level");
		return false;
	}

	const uint32_t dword = NGItemStatusDwordOf(item);
	const int16_t slot = item->object_number;
	int32_t relation, number;

	switch (condition_code) {
		// Hit by a bullet, by Lara or anyone (FITEM_ITEM_HAS_BEEN_HIT).
		case 225: return (dword & 0x10) != 0;

		// Poisoned (1) or not (2), and living with hit points.
		case 226:
			if (extra != 1 && extra != 2)
				return false;
			return ((dword & 0x100) != 0) == (extra == 1) && AkyVMix01Living(item_index) && item->hit_points > 0;

		// The enemy jeep's next grenade: item_flags[2] counts the frames down from 150.
		// 0 seconds is the last frame. (Corrected: the plugin's byte.)
		case 228: {
			if (slot != ENEMY_JEEP || item->item_flags[2] <= 0 || !AkyVMix01RecordRelation(228, object, (uint16_t)relation_id, &relation, &number))
				return false;
			return AkyVMix01NumberRelation(relation, item->item_flags[2], number ? number * 30 : 1);
		}

		// The jeep friendly (1) or not (2), by 547.
		case 229: {
			const bool friendly = AkyVMix01FindEnemyHold(AKYVMIX01_HOLD_JEEP_FRIEND, item_index) != NULL;
			return extra == 1 ? friendly : extra == 2 && !friendly;
		}

		// A wraith's mode: (E) of 233 is 549's additional1, 0 none; of 234 1 none, 2 held by 550;
		// of 236 1 / 2 / 3 up, down, level by 551, 0 none.
		case 233:
		case 234:
		case 236: {
			if (!AkyVMix01Living(item_index))
				return false;
			const AkyVMix01EnemyHold* h = AkyVMix01FindEnemyHold(condition_code == 233 ? AKYVMIX01_HOLD_FIRE_WRAITH :
			                              condition_code == 234 ? AKYVMIX01_HOLD_ICE_WRAITH : AKYVMIX01_HOLD_WRAITH_WAY, item_index);
			if (extra == (condition_code == 234 ? 1 : 0))
				return !h && slot >= WRAITH1 && slot <= WRAITH4;
			if (!h)
				return false;
			if (condition_code == 234)
				return extra == 2;
			if (condition_code == 233)
				return extra == 1 ? h->value == 10000 : extra == 2 ? h->value == 1 : extra == 3 && h->value == -2;
			return extra == 1 ? h->value < 0 : extra == 2 ? h->value > 0 : extra == 3 && h->value == 0;
		}

		// The Guide's torch: item_flags[1] 0 none, 1 unlit, 2 lit; animation 60 takes it
		// from the wall, 30 lights it.
		case 231: {
			if (!AkyVMix01Living(item_index) || slot != GUIDE)
				return false;
			const int16_t torch = item->item_flags[1];
			const bool takes = AkyVMix01EnemyAnim(item, 60), lights = AkyVMix01EnemyAnim(item, 30);
			switch (extra) {
				case 1: return torch == 0;
				case 2: return torch == 1 && takes;
				case 3: return torch == 1 && !takes && !lights;
				case 4: return torch == 1 && lights;
				case 5: return torch == 2 && lights;
				case 6: return torch == 2 && !lights;
				default: return false;
			}
		}

		// The Horseman: item_flags[1] 1 on the horse, AI_FOLLOW while he patrols (or
		// walks to his horse), animation 14 mounts, 3 falls off.
		case 232: {
			if (!AkyVMix01Living(item_index) || slot != HORSEMAN || item->hit_points <= 0)
				return false;
			const bool riding = item->item_flags[1] == 1, unhorsed = item->item_flags[1] == 0;
			const bool follow = (dword & 0x2000) != 0;
			switch (extra) {
				case 1: return unhorsed && follow;
				case 2: return AkyVMix01EnemyAnim(item, 14);
				case 3: return riding && follow;
				case 4: return riding && !follow && !AkyVMix01EnemyAnim(item, 14);
				case 5: return riding && !AkyVMix01EnemyAnim(item, 14);
				case 6: return AkyVMix01EnemyAnim(item, 3);
				case 7: return unhorsed && !follow && !AkyVMix01EnemyAnim(item, 3);
				default: return false;
			}
		}

		// A wraith's turn: item_flags[2] is what it turns by each frame.
		case 235:
			if (!AkyVMix01Living(item_index) || slot < WRAITH1 || slot > WRAITH4)
				return false;
			return extra == 1 ? item->item_flags[2] >= 1 : extra == 2 && item->item_flags[2] < 0;

		// The beetles still to come (the emitter's OCB) and the fish still to come
		// (item_flags[0]); "less" and "at most" only while some are.
		case 237:
		case 238: {
			const bool beetles = condition_code == 237;
			if (!AkyVMix01Active(item_index) || slot != (beetles ? LITTLE_BEETLE : FISH_EMITTER) ||
			        !AkyVMix01RecordRelation(condition_code, object, (uint16_t)relation_id, &relation, &number))
				return false;
			const int32_t left = beetles ? (int32_t)(uint16_t)item->trigger_flags : (int32_t)item->item_flags[0];
			return AkyVMix01NumberRelation(relation, left, number) && (relation < 4 || left > 0);
		}

		// The fish emitter's pause has run out: the next fish this frame.
		case 239:
			return AkyVMix01Active(item_index) && slot == FISH_EMITTER && item->item_flags[0] > 0 && item->item_flags[1] == 0;

		// The Mutant: item_flags[2] counts to 600, then 999 - only then does he attack.
		case 240:
			if (slot != MUTANT)
				return false;
			if (extra == 1)
				return item->item_flags[2] == 999;
			return extra == 2 && item->item_flags[2] != 999 && AkyVMix01Living(item_index) &&
			       (AkyVMix01EnemyAnim(item, 0) || AkyVMix01EnemyAnim(item, 1) || AkyVMix01EnemyAnim(item, 3));

		// Setha: animation 0 the little missiles standing (energy to frame 80, then the
		// shots), 4 floating (frames 37 - 142), 5 the big ball's energy, 6 and 7 its shot.
		case 241: {
			if (slot != SETHA)
				return false;
			// As the plugin reads them: unsigned words.
			const int32_t a = (uint16_t)item->anim_number - (uint16_t)objects[SETHA].anim_index, f = (uint16_t)item->frame_number;
			const int32_t base0 = AkyVMix01SlotFrameBase(SETHA, 0), base4 = AkyVMix01SlotFrameBase(SETHA, 4);
			const bool floating = a == 4 && f >= base4 + 37 && f <= base4 + 142;
			switch (extra) {
				case 1: return a == 5;
				case 2: return a == 6 || a == 7;
				case 3: return a >= 5 && a <= 7;
				case 4: return a == 0 && f <= base0 + 80;
				case 5: return a == 0 && f >= base0 + 81;
				case 6: return a == 0;
				case 7: return floating;
				case 8: return (a >= 5 && a <= 7) || a == 0 || floating;
				default: return false;
			}
		}

		// The Harpy: animation 1 gathers the energy, 2 and 3 shoot it.
		case 242: {
			if (slot != HARPY)
				return false;
			const int32_t a = item->anim_number - objects[HARPY].anim_index;
			return extra == 1 ? a == 1 : extra == 2 ? a == 2 || a == 3 : extra == 3 && a >= 1 && a <= 3;
		}

		// Ahmet's next place when the scales reset: item_flags[0] / [2], the sector's x / z,
		// which flipeffect 535 writes as additional 1 / 2 + 1 (and his first place sets).
		case 243:
			return slot == AHMET && item->item_flags[0] == add1 + 1 && item->item_flags[2] == add2 + 1;

		// The laser head: item_flags[0] 0 rising, 1 searching, 2 attacking (item_flags[3]
		// the charge, 91 when it shoots), 3 its eyes shot.
		case 244:
			if (slot != LASER_HEAD)
				return false;
			switch (extra) {
				case 0: return item->item_flags[0] == 0 && AkyVMix01Active(item_index);
				case 1: return item->item_flags[0] == 1;
				case 2: return item->item_flags[0] == 2;
				case 3: return item->item_flags[0] == 2 && item->item_flags[3] < 91;
				case 4: return item->item_flags[0] == 2 && item->item_flags[3] == 91;
				case 5: return item->item_flags[0] == 3 && AkyVMix01Active(item_index);
				default: return false;
			}

		// The Hydra's parts still to shatter: 12 less item_flags[3], the parts gone.
		case 245:
			if (!AkyVMix01Active(item_index) || slot != HYDRA ||
			        !AkyVMix01RecordRelation(245, object, (uint16_t)relation_id, &relation, &number))
				return false;
			return AkyVMix01NumberRelation(relation, 12 - item->item_flags[3], number);

		default:
			return false;
	}
}

// T4P_DEBUG_AKYVMIX: one line per answer, with every field the answer read.
static void AkyVMix01EnemyConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index, bool result) {
	int32_t w[4] = {-1, -1, -1, -1}, relation = 0, number = 0;
	const AkyVMix01ParamRecord* record;

	if (AkyVMix01EnemyByRecord(condition_code) &&
	        (record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object)) != NULL) {
		for (int32_t i = 0; i < 4; i++)
			w[i] = (int16_t)record->words[i + 1];
		item_index = NGScriptItemIndex(record->words[1]);
		if ((record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, (uint16_t)w[3])) != NULL) {
			relation = (int16_t)record->words[1];
			number = (int16_t)record->words[2];
		}
	}
	fprintf(stderr, "AKYVMIX01_ENEMYCOND: gc=%u condition %d <#> %d (E) %d -> %d; record %d %d %d %d relation %d %d", (uint32_t)GlobalCounter,
	        (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0, w[0], w[1], w[2], w[3], relation, number);
	const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (item) {
		const int32_t slot = item->object_number;
		fprintf(stderr, "; item %d slot %d hp %d dword %#x living %d active %d if %d %d %d %d ocb %d anim %d first %d frame %d base0 %d base4 %d",
		        item_index, slot, (int32_t)item->hit_points, NGItemStatusDwordOf(item), AkyVMix01Living(item_index) ? 1 : 0,
		        AkyVMix01Active(item_index) ? 1 : 0, (int32_t)item->item_flags[0], (int32_t)item->item_flags[1], (int32_t)item->item_flags[2],
		        (int32_t)item->item_flags[3], (int32_t)item->trigger_flags, (int32_t)item->anim_number, (int32_t)objects[slot].anim_index,
		        (int32_t)item->frame_number, AkyVMix01SlotFrameBase(slot, 0), AkyVMix01SlotFrameBase(slot, 4));
		for (int32_t i = 0; i < akyvmix01_enemy_hold_count; i++) {
			if (akyvmix01_enemy_holds[i].item == item_index)
				fprintf(stderr, " hold %d:%d:%d", (int32_t)akyvmix01_enemy_holds[i].kind, (int32_t)akyvmix01_enemy_holds[i].on, (int32_t)akyvmix01_enemy_holds[i].value);
		}
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

// --- the conditions on traps (log 1298) -------------------------------------------
//
// 137, 159, 246 - 254, handlers in the table 0x10014dc0 (number - 116): 0x1000ac0b,
// 0x1000c8e6, 0x10013c99, 0x10014029, 0x10014159, 0x100142bc, 0x100144b0, 0x1001453c,
// 0x10014623, 0x10014790, 0x10014acc. They read the trap's own item_flags, which are the
// counters of its control routine. 137, 159, 247 and 250 name the trap by the moveable
// (with (E)), the others by a PARAM_OBJECT_ADDITIONAL record: a PARAM_NUMBER_RELATION
// record's id in its last word, for 246 the direction (0 north, 1 east, 2 south, 3 west)
// in additional2.
//
// CORRECTED:
//  1. 247 asks the spikes' SPEED (item_flags[0]) where it means their height ([1], 5120
//     when all out): "totally expanded" was true at the lowest point of their bounce and
//     false when they first reach the top; "in the ground" after a switch-off was a guess
//     from a number that goes on growing. Here the height - "the spikes are bouncing so
//     they reach the top position twice", as its help says.
//  2. "Active" was five pressed code buttons (TRNG's condition 14; for 247 and 248 the
//     flags' high byte being 0x3e or 0x3f). A trap that works from the level's start has
//     none of them pressed (InitialiseItem turns them into the "reverse" bit), so half of
//     all teeth spikes were "not active yet" while they moved. Here the trap's own test
//     (TriggerActive), which also knows a time that has run out.
//  3. 248 on spikes that come out once (OCB 32): their wait stays at 1 for ever, "the next
//     extension in 1 frame". Here they have no next one.
//  4. 253 counts from the exe's 60 frames; with FLEP's timer patch from the game's own.
//  5. 249: a turn of 0 had no speed at all - not even "= 0" or "less than". Here it is 0.

static_assert(ROLLINGBALL == 0x82 && TEETH_SPIKES == 0x84 && JOBY_SPIKES == 0x85 && SQUISHY_BLOCK2 == 0x9b && SENTRY_GUN == 0xa2 &&
              SETH_BLADE == 0xac, "the slots AkyVMix01's conditions on traps name");

static bool AkyVMix01IsTrapCondition(uint16_t condition_code) {
	return condition_code == 137 || condition_code == 159 || (condition_code >= 246 && condition_code <= 254);
}

static bool AkyVMix01TrapByRecord(uint16_t condition_code) {
	return condition_code >= 246 && condition_code != 247 && condition_code != 250;
}

// TriggerActive (control.cpp), without its count of the timer. CORRECTED (2).
static bool AkyVMix01TrapWorks(const ITEM_INFO* item) {
	const bool reverse = (item->flags & IFL_REVERSE) != 0;
	if ((item->flags & IFL_CODEBITS) != IFL_CODEBITS || item->timer < 0)
		return reverse;
	return !reverse;
}

static bool AkyVMix01TrapCondition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	int32_t relation = 0, number = 0, relation_id = 0, direction = 0;
	const bool by_record = AkyVMix01TrapByRecord(condition_code);

	if (by_record) {
		const AkyVMix01ParamRecord* record =
		        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
		if (!record) {
			AkyVMix01ReportOnce(condition_code, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
			return false;
		}
		// Read before the next search: the debug hook's record is one buffer.
		item_index = NGScriptItemIndex(record->words[1]);
		direction = record->words[3];
		relation_id = record->words[4];
	}

	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(condition_code, object, "its moveable is not defined in this level");
		return false;
	}

	const int16_t slot = item->object_number;
	const bool works = AkyVMix01TrapWorks(item);
	const bool living = AkyVMix01Living(item_index);   // TRNG's condition 14, E2

	// The slot and the state first: the relation is read last, as in the plugin.
	int32_t value = 0;
	switch (condition_code) {
		// The radar of a sentry gun turns by item_flags[1] = +-768 a frame.
		case 137:
			if (slot != SENTRY_GUN || !living || !works)
				return false;
			return extra == 1 ? item->item_flags[1] == 768 : extra == 2 && item->item_flags[1] == -768;

		// item_flags[0]: 2 at a shot, counted down before the next.
		case 159:
			if (slot != SENTRY_GUN || !living || !works)
				return false;
			return extra == 1 ? item->item_flags[0] == 0 : extra == 2 && item->item_flags[0] != 0;

		// The ball's speed: item_flags[0] along x (south), [1] along z (east).
		case 246:
			if (slot != ROLLINGBALL || !living || !works)
				return false;
			switch (direction) {
				case 0: value = -(int32_t)item->item_flags[0]; break;
				case 1: value = item->item_flags[1]; break;
				case 2: value = item->item_flags[0]; break;
				case 3: value = -(int32_t)item->item_flags[1]; break;
				default: return false;
			}
			break;

		case 247: {
			if (slot != TEETH_SPIKES)
				return false;
			const int32_t height = item->item_flags[1];   // CORRECTED (1)
			switch (extra) {
				case 1: return works && height >= 5120;
				case 2: return works && height > 0 && height < 5120;
				case 3: return works && height > 0;
				case 4: return works && height <= 0;
				case 5: return !works && height <= 0;
				case 6: return height <= 0;
				default: return false;
			}
		}

		// item_flags[2] counts the frames down to the next extension.
		case 248:
			if (slot != TEETH_SPIKES || !works || item->item_flags[1] > 0)
				return false;
			if ((item->trigger_flags & 32) && item->item_flags[2])
				return false;   // CORRECTED (3)
			value = item->item_flags[2];
			break;

		// item_flags[0] the turn a frame, [1] the length, [3] the full length.
		case 249:
		case 251:
		case 252:
			if (slot != JOBY_SPIKES || !living || !works)
				return false;
			value = condition_code == 249 ? abs((int32_t)item->item_flags[0]) : item->item_flags[condition_code == 251 ? 1 : 3];
			break;

		// As it is seen from below: a turn below 0 is clockwise.
		case 250:
			if (slot != JOBY_SPIKES || !living || !works)
				return false;
			return extra == 1 ? item->item_flags[0] < 0 : extra == 2 && item->item_flags[0] > 0;

		// Frames until it falls, with 563's time or its own wait; until its fifth falling frame.
		case 253: {
			if (slot != SQUISHY_BLOCK2 || !living || !works || item->anim_number != objects[slot].anim_index ||
			        (int32_t)(uint16_t)item->frame_number >= AkyVMix01SlotFrameBase(slot, 0) + 5)
				return false;
			const AkyVMix01SquishyTime& s = akyvmix01_squishy;
			value = s.on == 1 && s.item == item_index ? s.seconds * 30 - s.counter : AkyVMix01SquishyWait() - item->item_flags[0];
			break;
		}

		// item_flags[2] counts to the next strike; 0 is one only on the strike's first frame.
		case 254:
			if (slot != SETH_BLADE || !living || !works)
				return false;
			if (!item->item_flags[2] && !(item->anim_number == objects[slot].anim_index &&
			                              (int32_t)(uint16_t)item->frame_number == AkyVMix01SlotFrameBase(slot, 0)))
				return false;
			value = item->item_flags[2];
			break;

		default:
			return false;
	}

	if (!AkyVMix01RecordRelation(condition_code, object, (uint16_t)relation_id, &relation, &number))
		return false;
	if (condition_code == 253 || condition_code == 254)
		number *= 30;   // seconds
	return AkyVMix01NumberRelation(relation, value, number);
}

// T4P_DEBUG_AKYVMIX: one line per answer, with every field the answer read.
static void AkyVMix01TrapConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index, bool result) {
	int32_t w[4] = {-1, -1, -1, -1}, relation = 0, number = 0;
	const AkyVMix01ParamRecord* record;

	if (AkyVMix01TrapByRecord(condition_code) &&
	        (record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object)) != NULL) {
		for (int32_t i = 0; i < 4; i++)
			w[i] = (int16_t)record->words[i + 1];
		item_index = NGScriptItemIndex(record->words[1]);
		if ((record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, (uint16_t)w[3])) != NULL) {
			relation = (int16_t)record->words[1];
			number = (int16_t)record->words[2];
		}
	}
	fprintf(stderr, "AKYVMIX01_TRAPCOND: gc=%u condition %d <#> %d (E) %d -> %d; record %d %d %d %d relation %d %d", (uint32_t)GlobalCounter,
	        (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0, w[0], w[1], w[2], w[3], relation, number);
	const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (item) {
		const int32_t slot = item->object_number;
		fprintf(stderr, "; item %d slot %d flags %#x timer %d living %d if %d %d %d %d ocb %d anim %d first %d frame %d base0 %d squishy %d %d %d %d wait %d",
		        item_index, slot, (uint32_t)(uint16_t)item->flags, (int32_t)item->timer, AkyVMix01Living(item_index) ? 1 : 0,
		        (int32_t)item->item_flags[0], (int32_t)item->item_flags[1], (int32_t)item->item_flags[2], (int32_t)item->item_flags[3],
		        (int32_t)item->trigger_flags, (int32_t)item->anim_number, (int32_t)objects[slot].anim_index, (int32_t)item->frame_number,
		        AkyVMix01SlotFrameBase(slot, 0), (int32_t)akyvmix01_squishy.on, (int32_t)akyvmix01_squishy.item,
		        (int32_t)akyvmix01_squishy.seconds, (int32_t)akyvmix01_squishy.counter, AkyVMix01SquishyWait());
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

// --- the conditions on effects (log 1306) -----------------------------------------
//
// 133, 135, 136, 141 - 148, 255, handlers in the table 0x10014dc0 (number - 116): 0x1000a57c, 0x1000a662, 0x1000a8e0,
// 0x1000af7b, 0x1000afef, 0x1000b219, 0x1000b35b, 0x1000b4f4, 0x1000b5ce, 0x1000b6e2, 0x1000b933, 0x10014ccd. They read the
// counters of the object's own control routine. 135, 136, 142, 144 and 147 name it by a PARAM_OBJECT_ADDITIONAL record (a
// PARAM_NUMBER_RELATION record's id in its last word; for 142 / 144 additional2: 1 until it blows, 2 until it stops), the
// others by the moveable, with (E).
//
// CORRECTED:
//  1. "Active" (133, 135, 136, 141 - 145) was five pressed code buttons, as with the traps (log 1298): false for one that works
//     from the level's start.
//  2. 148 "has just started crumbling" was true only for a rope lit at its top node or crumbled by a trigger; "is crumbling" was
//     over when its lower end was gone; for up to three frames a rope lit at the top was in no state at all.
//  3. 146 / 148 after a load: what has burnt away is restored without its counters - "not burning", "has just started crumbling"
//     beside "crumbled". And "crumbled" was one value of the whole status dword. Here: KillItem's flag.
//  4. 135 / 147 "in 0 seconds" was never true (the last frame has 1 left; 136 knows it, 135's help promises it).
//  5. Seconds above 1092 were below 0.

static_assert(FLAME_EMITTER == 0x8f && BURNING_FLOOR == 0x8b && FIREROPE == 0x93 && MINE == 0xa3 && LIGHTNING_CONDUCTOR == 0xad && GRENADE == 0x16d &&
              STEAM_EMITTER == 0x17e && WATERFALLMIST == 0x181 && SPRINKLER == 0x186, "the slots AkyVMix01's triggers on effects name");

static bool AkyVMix01IsEffectCondition(uint16_t condition_code) {
	return condition_code == 133 || condition_code == 135 || condition_code == 136 || (condition_code >= 141 && condition_code <= 148) ||
	       condition_code == 255;
}

static bool AkyVMix01EffectByRecord(uint16_t condition_code) {
	return condition_code == 135 || condition_code == 136 || condition_code == 142 || condition_code == 144 || condition_code == 147;
}

// Frames against a record's seconds. The last frame before the end is "in 0 seconds" as well where the end itself is never
// seen (CORRECTED (4)).
static bool AkyVMix01TimeLeft(int32_t relation, int32_t frames, int32_t seconds, bool last_is_end) {
	return AkyVMix01NumberRelation(relation, frames, seconds * 30) ||
	       (last_is_end && !seconds && frames == 1 && AkyVMix01NumberRelation(relation, 0, 0));
}

// A time that may be "for ever", the record's -1: 1 equal, 4 less; for ever is more than any number.
static bool AkyVMix01TimeOrEndless(int32_t relation, bool endless, int32_t frames, int32_t seconds) {
	if (seconds == -1)
		return relation == 1 ? endless : relation == 4 && !endless;
	if (endless)
		return relation == 2 || relation == 3;
	return frames != 0 && AkyVMix01TimeLeft(relation, frames, seconds, true);
}

// The five states of a steam (142 / 143) or flame emitter (144 / 145): `pause` counts to the next blow, `size` runs from the
// harmless one to the full one.
static bool AkyVMix01BlowState(int32_t state, bool harmless, bool between, bool full, bool pause) {
	switch (state) {
		case 1: return harmless;
		case 2: return between && !pause;
		case 3: return full;
		case 4: return between && pause;
		case 5: return between || full;
		default: return false;
	}
}

static bool AkyVMix01EffectCondition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	int32_t relation = 0, number = 0, relation_id = 0, mode = 0;
	const bool by_record = AkyVMix01EffectByRecord(condition_code);

	if (by_record) {
		const AkyVMix01ParamRecord* record =
		        AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
		if (!record) {
			AkyVMix01ReportOnce(condition_code, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
			return false;
		}
		// Read before the next search: the debug hook's record is one buffer.
		item_index = NGScriptItemIndex(record->words[1]);
		mode = record->words[3];
		relation_id = record->words[4];
	}
	ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (!item) {
		AkyVMix01ReportOnce(condition_code, object, "its moveable is not defined in this level");
		return false;
	}

	const int16_t slot = item->object_number;
	const int16_t* f = item->item_flags;
	const bool active = AkyVMix01Active(item_index);   // CORRECTED (1)
	const bool gone = (item->flags & IFL_CLEARBODY) != 0;
	const bool steam_between = f[2] > 0 && f[2] < 0x1000, flame_between = f[2] > 0 && f[2] < 0x100;

	switch (condition_code) {
		case 133:   // item_flags[0]: the frames the lightning goes on
			if (slot != LIGHTNING_CONDUCTOR || !active)
				return false;
			return extra == 1 ? f[0] > 0 : extra == 2 && !f[0];

		case 141:   // item_flags[1]: the phase of TRNG's mist emitter
			if (slot != WATERFALLMIST || !active)
				return false;
			return extra == 1 ? f[1] != 0 : extra == 2 && !f[1];

		case 143:
			return slot == STEAM_EMITTER && active && AkyVMix01BlowState(extra, !f[2], steam_between, f[2] == 0x1000, f[0] != 0);

		case 145:   // the small flame shrinks while the big one grows
			return slot == FLAME_EMITTER && item->trigger_flags < 0 && active &&
			       AkyVMix01BlowState(extra, f[2] == 0x100, flame_between, !f[2], f[0] != 0);

		// item_flags[3] 1 .. 450 while it catches fire and burns, [2] its largest flames.
		case 146: {
			if (slot != BURNING_FLOOR)
				return false;
			if (gone || extra == 6)   // CORRECTED (3)
				return gone && extra == 6;
			const bool growing = f[2] < 255 && f[3] > 0 && f[3] < 450, full = f[2] == 255, shrinking = f[2] > 2 && f[2] < 255 && f[3] == 450;
			switch (extra) {
				case 1: return !f[3];
				case 2: return growing;
				case 3: return full;
				case 4: return shrinking;
				case 5: return growing || full || shrinking;
				default: return false;
			}
		}

		// item_flags[3] the frames it burns, [2] the node Lara lit, [0] / [1] how far up and down it has crumbled.
		case 148: {
			if (slot != FIREROPE)
				return false;
			if (gone || extra == 5)   // CORRECTED (3)
				return gone && extra == 5;
			const bool untouched = !item->active && item->status == ITEM_INACTIVE;
			switch (extra) {   // CORRECTED (2)
				case 1: return !f[1] && !f[3] && untouched;
				case 2: return f[3] != 0;
				case 3: return !f[3] && !untouched && f[0] == f[2] && f[1] == f[2];
				case 4: return !f[3] && !untouched && f[1] >= 1;
				default: return false;
			}
		}

		case 255:
			if (slot != SPRINKLER)
				return false;
			switch (extra) {
				case 1: return f[0] > 0 && f[0] <= 615;
				case 2: return f[0] >= 616 && f[0] < 1200;
				case 3: return f[0] > 0 && f[0] < 1200;
				case 4: return !f[0] || f[0] >= 1200;
				default: return false;
			}

		// The slot and the state first: the relation is read last, as in the plugin.
		case 135:
			if (slot != GRENADE || !active)
				return false;
			break;
		case 136:
			if (slot != MINE || item->trigger_flags != 1 || !active)
				return false;
			break;
		case 142:
			if (slot != STEAM_EMITTER || !active || !(mode == 1 ? !f[2] : mode == 2 && ((steam_between && !f[0]) || f[2] == 0x1000)))
				return false;
			break;
		case 144:
			if (slot != FLAME_EMITTER || item->trigger_flags >= 0 || !active ||
			        !(mode == 1 ? f[2] == 0x100 : mode == 2 && ((flame_between && !f[0]) || !f[2])))
				return false;
			break;
		case 147:
			if (slot != FIREROPE || !f[3])
				return false;
			break;
		default:
			return false;
	}

	if (!AkyVMix01RecordRelation(condition_code, object, (uint16_t)relation_id, &relation, &number))
		return false;
	switch (condition_code) {
		case 135: {
			const AkyVMix01GrenadeTime* g = AkyVMix01FindGrenade(item_index, false);
			return AkyVMix01TimeOrEndless(relation, g && g->endless, (uint16_t)f[1], number);
		}
		case 147:
			return AkyVMix01TimeOrEndless(relation, akyvmix01_rope.on == 1 && akyvmix01_rope.state == 2 && akyvmix01_rope.item == item_index,
			                              (uint16_t)f[3], number);
		case 136:   // 571's time, or the mine's own 150 frames
			if (akyvmix01_mine.on == 1 && akyvmix01_mine.item == item_index)
				return AkyVMix01TimeLeft(relation, akyvmix01_mine.seconds * 30 - akyvmix01_mine.counter, number, true);
			return AkyVMix01TimeLeft(relation, 150 - f[0], number, false);
		case 142:
			return AkyVMix01TimeLeft(relation, f[mode == 1 ? 0 : 1], number, false);
		default:
			return AkyVMix01TimeLeft(relation, f[mode == 1 ? 0 : 3], number, false);
	}
}

// T4P_DEBUG_AKYVMIX: one line per answer, with every field the answer read.
static void AkyVMix01EffectConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index, bool result) {
	const AkyVMix01ParamRecord* record = AkyVMix01EffectByRecord(condition_code)
	                                     ? AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object) : NULL;
	int32_t mode = 0, relation = 0, number = 0;
	if (record) {
		item_index = NGScriptItemIndex(record->words[1]);
		mode = record->words[3];
		if ((record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, record->words[4])) != NULL) {
			relation = (int16_t)record->words[1];
			number = (int16_t)record->words[2];
		}
	}
	fprintf(stderr, "AKYVMIX01_EFFECTCOND: gc=%u condition %d <#> %d (E) %d -> %d; mode %d relation %d %d", (uint32_t)GlobalCounter,
	        (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0, mode, relation, number);
	const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
	if (item)
		fprintf(stderr, "; item %d slot %d flags %#x status %d active %d if %d %d %d %d ocb %d", item_index, (int32_t)item->object_number,
		        (uint32_t)(uint16_t)item->flags, (int32_t)item->status, (int32_t)item->active, (int32_t)item->item_flags[0], (int32_t)item->item_flags[1],
		        (int32_t)item->item_flags[2], (int32_t)item->item_flags[3], (int32_t)item->trigger_flags);
	fprintf(stderr, "\n");
	fflush(stderr);
}

// --- the last ten conditions (log 1307) --------------------------------------------
//
//   119 (0x10009783) Reset-Hub: <#> 1 - 99 on for that level, 100 on, 0 off      120 (0x100097ef) the train flag: 1 on, 2 off
//   181 (0x1000e8b1) Lara flies (DOZY): 1 yes, 2 no                              182 (0x1000e90c) the fly cheat: 1 allowed, 2 not
//   211 (0x1001036b) PARAM_ROOM_PROPERTIES (category 11), everything asked for has to be so (IGNORE: not asked): the room - 1
//       by its NGLE number, 2 Lara's, 4 a moveable's -, its number / the moveable; the types (ROOM_TYPES; 0x800: none of
//       them), the flip room, then PARAM_NUMBER_RELATION ids for the ambient red, green, blue, the place along NGLE's X
//       (tomb4's z) and Z in blocks, floor and ceiling in clicks (up is more), the size without the walls, lights, statics
//   213 (0x10011315) a static's OCB against a PARAM_NUMBER_RELATION record (PARAM_OBJECT_ADDITIONAL; additional1 1 "is",
//       0 "is not", for "equal" only)                                            214 (0x1001147f) bit (E) of it
//   219 (0x10011fab) the options' volume, (E) 1 music, 2 sounds                  220 (0x100120af) the quake's strength
//   223 (0x10012371) the camera of this frame, camera.old_type: 0 chase, 1 static, 2 look, 3 combat - none of them in a
//       fly-by, 4 -
//
// CORRECTED (six slips):
//  1. 220: with an EARTHQUAKE object in the level the plugin answers with that object's own number (item_flags[0]) whatever it
//     does: every other quake - the effects 1, 7, 11, blocks, flipeffect 538 - is "0" there, a quake that is over goes on
//     for good, one with OCB 888 or 333 answers a number that is no strength. Here only one that runs and has a strength.
//  2. 223: a camera a HEAVY trigger switched on (tomb4's type 5) was none of the five. It is a static one.
//  3. 213: the two state bits of a static are 1 whole and 2 "to be saved", which TRNG sets when a trigger moves, turns or
//     colours one: with both, the plugin takes off 2 instead of 3 - after that no OCB was the static's. And an OCB from 32768
//     on was compared with a number below 0.
//  4. A record that names nothing (or a room, a static or a moveable that is not there) left the plugin with what it had
//     looked at last. Here: false. And 211 compared the ambient colour without a sign: "more than -1" was false.

static_assert(EARTHQUAKE == 0x17f, "the slot AkyVMix01's condition 220 looks for");

static bool AkyVMix01IsLastCondition(uint16_t condition_code) {
	return condition_code == 119 || condition_code == 120 || condition_code == 181 || condition_code == 182 || condition_code == 211 ||
	       condition_code == 213 || condition_code == 214 || condition_code == 219 || condition_code == 220 || condition_code == 223;
}

// The bits of 211's types word, in its order, as tomb4 has them in ROOM_INFO::flags.
static const uint16_t AKYVMIX01_ROOM_TYPES[11] = {0x1000, 0x0010, 0x0100, 0x0020, 0x0004, 0x0800, 0x0200, 0x0400, 0x0001, 0x0080, 0x0008};

static bool AkyVMix01RelationHolds(int32_t condition, uint16_t record_id, int32_t value, int32_t unit = 1) {
	const AkyVMix01ParamRecord* record = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, record_id);
	if (!record) {
		AkyVMix01ReportOnce(condition, (int32_t)record_id, "no PARAM_NUMBER_RELATION record of this id in this level");
		return false;
	}
	return AkyVMix01NumberRelation((int16_t)record->words[1], value, (int16_t)record->words[2] * unit);
}

static bool AkyVMix01RoomIs(int32_t record_id) {
	const AkyVMix01ParamRecord* found = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_ROOM_PROPERTIES, (uint16_t)record_id);
	if (!found) {
		AkyVMix01ReportOnce(211, record_id, "no PARAM_ROOM_PROPERTIES record of this id in this level");
		return false;
	}
	const AkyVMix01ParamRecord record = *found;   // the debug hook has one buffer
	const uint16_t* w = record.words;
	int32_t room_number = -1;
	switch (w[1] & 0xff) {
		case 1:
			room_number = (int16_t)w[2];
			if (room_number >= 0 && room_number < NG_ROOM_REMAP_TABLE_SIZE && ng_room_remap_table[room_number].room_index != -1)
				room_number = ng_room_remap_table[room_number].room_index;
			break;
		case 2:
			room_number = lara_item->room_number;
			break;
		case 4: {
			const int32_t item_index = NGScriptItemIndex(w[2]);
			const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
			if (item)
				room_number = item->room_number;
			break;
		}
	}
	if (room_number < 0 || room_number >= number_rooms) {
		AkyVMix01ReportOnce(211, record_id, "names no room of this level");
		return false;
	}
	const ROOM_INFO* r = &room[room_number];
	bool holds = true;
	if (w[3] != 0xffff) {
		for (int32_t i = 0; i < 11; i++) {
			if (w[3] >> i & 1 && ((r->flags & AKYVMIX01_ROOM_TYPES[i]) != 0) == ((w[3] & 0x800) != 0))
				holds = false;
		}
	}
	if (w[4] != 0xffff) {
		// 1111 none, 2222 / 3333 one that is not / is flipped, 4000 / 5000 + n the same of the flip map n.
		const bool has = r->flipped_room != -1;
		const int32_t n = (int8_t)r->FlipNumber, v = (int16_t)w[4], state = n >= 0 && n < MAX_FLIPMAPS ? flip_stats[n] : -1;
		holds = holds && ((v == 1111 && !has) || (has && (((v == 2222 || v == 4000 + n) && state == 0) || ((v == 3333 || v == 5000 + n) && state == 1))));
	}
	const int32_t value[11] = {(r->ambient >> 16) & 0xff, (r->ambient >> 8) & 0xff, r->ambient & 0xff, r->z, r->x,
	                           -r->minfloor, -r->maxceiling, r->x_size - 2, r->y_size - 2, r->num_lights, r->num_meshes};
	static const int32_t unit[11] = {1, 1, 1, BLOCK_SIZE, BLOCK_SIZE, CLICK_SIZE, CLICK_SIZE, 1, 1, 1, 1};
	for (int32_t i = 0; i < 11; i++) {
		if (w[5 + i] != 0xffff && !AkyVMix01RelationHolds(211, w[5 + i], value[i], unit[i]))
			holds = false;
	}
	return holds;
}

// The strength of the quake that shakes the view in this frame.
static int32_t AkyVMix01QuakeStrength() {
	int32_t strength = abs(akyvmix01_quake.active ? akyvmix01_quake.intensity : camera.bounce);
	for (int32_t i = 0; i < level_items; i++) {
		const ITEM_INFO* item = &items[i];
		if (item->object_number == EARTHQUAKE && item->active && AkyVMix01TrapWorks(item) && item->trigger_flags != 888 && item->trigger_flags != 333 &&
		        item->item_flags[0])
			strength = abs(item->item_flags[0]);
	}
	return strength;
}

static bool AkyVMix01LastCondition(uint16_t condition_code, int32_t object, uint16_t extra) {
	auto asked = [object](bool state) { return object == 1 ? state : object == 2 ? !state : false; };
	switch (condition_code) {
		case 119: {
			const bool on = (gfLevelFlags & GF_RESETHUB) != 0;
			return object == 0 ? !on : on && (object == 100 || (object >= 1 && object <= 99 && object == (int32_t)gfResetHubDest));
		}
		case 120: return asked((gfLevelFlags & GF_TRAIN) != 0);
		case 181: return asked(lara.water_status == LW_FLYCHEAT);
		case 182: return asked(akyvmix01_flycheat_switched ? akyvmix01_flycheat_switched == 1 : Gameflow->CheatEnabled);
		case 211: return AkyVMix01RoomIs(object);
		case 213: {
			const AkyVMix01ParamRecord* additional = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_OBJECT_ADDITIONAL, (uint16_t)object);
			if (!additional) {
				AkyVMix01ReportOnce(213, object, "no PARAM_OBJECT_ADDITIONAL record of this id in this level");
				return false;
			}
			const uint16_t is = additional->words[3], relation_id = additional->words[4];
			const MESH_INFO* mesh = NGResolveStaticMesh(additional->words[1], NULL);
			const AkyVMix01ParamRecord* relation = AkyVMix01FindParamRecord((uint16_t)AKYVMIX01_PARAM_NUMBER_RELATION, relation_id);
			if (!mesh || !relation) {
				AkyVMix01ReportOnce(213, object, !mesh ? "its static is not defined in this level" : "its PARAM_NUMBER_RELATION record does not exist in this level");
				return false;
			}
			const int32_t ocb = (uint16_t)mesh->Flags & ~3, number = (uint16_t)relation->words[2];
			if (relation->words[1] == 1)
				return ocb == number ? is == 1 : is == 0;
			return AkyVMix01NumberRelation((int16_t)relation->words[1], ocb, number);
		}
		case 214: {
			const MESH_INFO* mesh = NGResolveStaticMesh((uint32_t)object, NULL);
			if (!mesh)
				AkyVMix01ReportOnce(214, object, "this static is not defined in this level");
			return mesh && extra < 16 && (uint16_t)mesh->Flags >> extra & 1;
		}
		case 219: return (extra == 1 || extra == 2) && AkyVMix01RelationHolds(219, (uint16_t)object, NGGetCodeMemory(extra == 1 ? 15 : 16));
		case 220: return AkyVMix01RelationHolds(220, (uint16_t)object, AkyVMix01QuakeStrength());
		case 223: {
			const int32_t type = camera.old_type == HEAVY_CAMERA ? FIXED_CAMERA : camera.old_type;
			return object == 4 ? bUseSpotCam != 0 : object >= 0 && object <= 3 && !bUseSpotCam && type == object;
		}
		default: return false;
	}
}

// T4P_DEBUG_AKYVMIX: one line per answer, with what these questions are about.
static void AkyVMix01LastConditionTrace(uint16_t condition_code, int32_t object, uint16_t extra, bool result) {
	fprintf(stderr, "AKYVMIX01_LASTCOND: gc=%u condition %d <#> %d (E) %d -> %d; level flags %#x, Reset-Hub for %d, water %d, fly cheat %d / %d, volumes %d %d, quake %d (camera %d), camera %d fly-by %d\n",
	        (uint32_t)GlobalCounter, (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0, (uint32_t)gfLevelFlags,
	        (int32_t)gfResetHubDest, (int32_t)lara.water_status, (int32_t)akyvmix01_flycheat_switched, (int32_t)Gameflow->CheatEnabled,
	        NGGetCodeMemory(15), NGGetCodeMemory(16), AkyVMix01QuakeStrength(), camera.bounce, (int32_t)camera.old_type, bUseSpotCam ? 1 : 0);
	fflush(stderr);
}

bool NGAkyVMix01Condition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index) {
	if (AkyVMix01IsEffectCondition(condition_code)) {
		const bool result = AkyVMix01EffectCondition(condition_code, object, extra, item_index);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01EffectConditionTrace(condition_code, object, extra, item_index, result);
		return result;
	}

	if (AkyVMix01IsLastCondition(condition_code)) {
		const bool result = AkyVMix01LastCondition(condition_code, object, extra);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01LastConditionTrace(condition_code, object, extra, result);
		return result;
	}

	if (AkyVMix01IsLaraCondition(condition_code)) {
		const bool result = AkyVMix01LaraCondition(condition_code, object, extra, item_index);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01LaraConditionTrace(condition_code, object, extra, item_index, result);
		return result;
	}

	if (AkyVMix01IsTimerCondition(condition_code)) {
		const bool result = AkyVMix01TimerCondition(condition_code, object, extra);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01TimerConditionTrace(condition_code, object, extra, result);
		return result;
	}

	if (AkyVMix01IsInventoryCondition(condition_code)) {
		const bool result = AkyVMix01InventoryCondition(condition_code, object, extra);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01InventoryConditionTrace(condition_code, object, extra, result);
		return result;
	}

	if (AkyVMix01IsStatisticsCondition(condition_code)) {
		const bool result = AkyVMix01StatisticsCondition(condition_code, object, extra);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01StatisticsConditionTrace(condition_code, object, extra, result);
		return result;
	}

	if (AkyVMix01IsEnemyCondition(condition_code)) {
		const bool result = AkyVMix01EnemyCondition(condition_code, object, extra, item_index);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01EnemyConditionTrace(condition_code, object, extra, item_index, result);
		return result;
	}

	if (AkyVMix01IsTrapCondition(condition_code)) {
		const bool result = AkyVMix01TrapCondition(condition_code, object, extra, item_index);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01TrapConditionTrace(condition_code, object, extra, item_index, result);
		return result;
	}

	if (AkyVMix01IsObjectCondition(condition_code)) {
		const bool result = AkyVMix01ObjectCondition(condition_code, object, extra, item_index);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX"))
			AkyVMix01ObjectConditionTrace(condition_code, object, extra, item_index, result);
		return result;
	}

	if ((condition_code >= AKYVMIX01_CONDITION_HORIZON && condition_code <= AKYVMIX01_CONDITION_LAYER_PULSING) ||
	        condition_code == AKYVMIX01_CONDITION_FOG_COLOUR) {
		const bool result = AkyVMix01SkyCondition(condition_code, object, extra);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX01_SKYCOND: gc=%u condition %d <#> %d (E) %d -> %d; flags %#06x speeds %d %d colours %06x %06x sun %06x fog %06x moving %u %d %d %d%s pulsing %u %u %u volumetric %d\n",
			        (uint32_t)GlobalCounter, (int32_t)condition_code, object, (int32_t)extra, result ? 1 : 0,
			        (uint32_t)gfLevelFlags, (int32_t)gfLayer1Vel, (int32_t)gfLayer2Vel, AkyVMix01Packed(gfLayer1Col),
			        AkyVMix01Packed(gfLayer2Col), AkyVMix01Packed(gfLensFlareColour),
			        (uint32_t)NGNumericGetSavegameValue(0x51), (uint32_t)akyvmix01_sun_axis.speed,
			        (int32_t)akyvmix01_sun.dx, (int32_t)akyvmix01_sun.dy, (int32_t)akyvmix01_sun.dz,
			        akyvmix01_sun.running ? "" : " (over)", (uint32_t)akyvmix01_cycles[0].flag,
			        (uint32_t)akyvmix01_cycles[1].flag, (uint32_t)akyvmix01_cycles[2].flag, IsVolumetric() ? 1 : 0);
			fflush(stderr);
		}
		return result;
	}

	// Condition 149 (log 926, handler 0x1000ba28): the plugin reads the low
	// byte of Lara's flags (Savegame Memory field 17, exe 0x80df04) and calls
	// her burning when it is one of 32 values - the burn bit set, the two bits
	// the game has no name for (2 and 0x80) clear, the other five free.
	//
	// TRNG's invulnerability (flipeffect 91) works THROUGH that bit: its record
	// (type 0x10, tick 0x1004f948) sets it every frame - so that no flame sets
	// Lara alight - and clears it when it ends. The plugin's own remark, "the
	// condition will fail while you force invulnerability on Lara, with F91",
	// is that: an invulnerable Lara counts as burning. Since log 949 the port's
	// flipeffect 91 sets the bit as TRNG's record does, so the bit alone is the
	// plugin's test again (log 926 had added NGIsLaraInvulnerable() for it).
	if (condition_code == AKYVMIX01_CONDITION_LARA_BURNING) {
		const bool burning = lara.burn && !lara.Unused1 && !lara.Unused2;
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			static int32_t last_reported = -1;
			const int32_t key = (lara.burn ? 1 : 0) | (NGIsLaraInvulnerable() ? 2 : 0);
			if (key != last_reported) {
				last_reported = key;
				fprintf(stderr, "AKYVMIX01_COND149: GlobalCounter=%u burn flag %d, invulnerable %d -> burning %d\n",
				        (uint32_t)GlobalCounter, (int32_t)lara.burn, NGIsLaraInvulnerable() ? 1 : 0, burning ? 1 : 0);
				fflush(stderr);
			}
		}
		return (object == 1) ? burning : (object == 2) ? !burning : false;
	}

	// Condition 164 (log 926, handler 0x1000cc77): the "actual" weapon is
	// lara.last_gun_type (Savegame Memory field 7) - the one in her hands or
	// the one the draw key would bring out. "In the hands" is TRNG's own
	// condition 35, which the plugin calls.
	if (condition_code == AKYVMIX01_CONDITION_ACTUAL_WEAPON) {
		bool result = false;
		if (object == 0 && lara.last_gun_type == 0) {
			result = true; // no weapon: true in any of the three ways
		} else if (object >= 1 && object <= 6 && lara.last_gun_type == object) {
			if (extra == 1)
				result = NGIsLaraHolding(object);
			else if (extra == 2)
				result = !NGIsLaraHolding(object);
			else if (extra == 3)
				result = true;
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			static int32_t last_reported = -1;
			const int32_t key = (object << 16) | (extra << 8) | (result ? 1 : 0);
			if (key != last_reported) {
				last_reported = key;
				fprintf(stderr, "AKYVMIX01_COND164: GlobalCounter=%u weapon %d way %d: actual weapon %d, gun_type %d, gun_status %d -> %d\n",
				        (uint32_t)GlobalCounter, object, (int32_t)extra, (int32_t)lara.last_gun_type,
				        (int32_t)lara.gun_type, (int32_t)lara.gun_status, result ? 1 : 0);
				fflush(stderr);
			}
		}
		return result;
	}

	// Condition 201, "Lara <#> is just (not) driving a vehicle": <#> is 1 for
	// "driving" and 2 for "not driving". The plugin keeps a byte flag it sets
	// from TRNG's pointer to Lara's vehicle item index (0x1001d83a: read the
	// index, and if it is not -1 raise the flag), which is our lara.vehicle.
	// Note this is ANY vehicle - the plugin's own remark says condition 35 is
	// the one that checks for a required vehicle type.
	if (condition_code == AKYVMIX01_CONDITION_LARA_DRIVING) {
		bool driving = lara.vehicle != NO_ITEM;

		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			static int32_t dbg_last_reported = 0;
			int32_t packed = (int32_t)driving + 1;
			if (dbg_last_reported != packed) {
				dbg_last_reported = packed;
				fprintf(stderr, "AKYVMIX01_COND201: lara.vehicle=%d -> driving=%d\n",
				        (int32_t)lara.vehicle, (int32_t)driving);
				fflush(stderr);
			}
		}

		switch (object) {
			case 1: return driving;
			case 2: return !driving;
			default:
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix01 condition 201: unknown driving status %d", object);
				return false;
		}
	}

	if (condition_code == AKYVMIX01_CONDITION_ENEMY_VITALITY) {
		return NGAkyVMix01ConditionEnemyVitality(object);
	}

	if (condition_code == AKYVMIX01_CONDITION_BADDY_AMMO) {
		return NGAkyVMix01ConditionBaddyAmmo(object);
	}

	if (condition_code == AKYVMIX01_CONDITION_WEAPON_HOLSTER_POSITION) {
		return NGAkyVMix01ConditionWeaponHolsterPosition(object);
	}

	if (condition_code == AKYVMIX01_CONDITION_AUDIO_PLAYING) {
		return NGAkyVMix01ConditionAudioPlaying(object, extra);
	}

	if (condition_code == AKYVMIX01_CONDITION_ENEMY_AI_PROPERTY) {
		return NGAkyVMix01ConditionEnemyAIProperty(object, extra, item_index);
	}

	if (condition_code == AKYVMIX01_CONDITION_OBJECT_IN_ROOM) {
		return NGAkyVMix01ConditionObjectInRoom(object);
	}

	if (condition_code == AKYVMIX01_CONDITION_ORIENTATION) {
		return NGAkyVMix01ConditionOrientation(object);
	}

	if (condition_code != AKYVMIX01_CONDITION_STATIC_WHOLENESS) {
		return false;
	}

	if (object < 0 || object >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 216: static id %d out of range", object);
		return false;
	}

	const NGStaticTableEntry* entry = &ng_static_id_table[object];
	if (entry->remapped_room_index < 0 || entry->remapped_room_index >= NG_ROOM_REMAP_TABLE_SIZE) {
		return false;   // the index is an int16 straight out of level chunk 0x8021
	}
	int32_t room_number = ng_room_remap_table[entry->remapped_room_index].room_index;
	if (room_number < 0 || room_number >= number_rooms || entry->mesh_id < 0 ||
	        entry->mesh_id >= room[room_number].num_meshes) {
		// The real plugin doesn't check either and would read through a bad
		// pointer; refusing is the only sane option here.
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix01 condition 216: static id %d maps to invalid room/mesh (%d/%d)",
		      object, room_number, (int32_t)entry->mesh_id);
		return false;
	}

	int16_t flags = room[room_number].mesh[entry->mesh_id].Flags;

	bool result;
	switch (extra) {
		case 0: result = (flags & 3) == 0; break;  // shattered by gunfire/sword
		case 1: result = (flags & 1) != 0; break;  // still whole
		case 2: result = (flags & 2) != 0; break;  // shattered by a flipeffect
		case 3: result = (flags & 1) == 0; break;  // shattered by any means
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix01 condition 216: unknown wholeness status %u", extra);
			return false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t dbg_last_reported[NG_STATIC_ID_TABLE_SIZE] = {};
		int32_t packed = (int32_t)result + 1;
		if (dbg_last_reported[object] != packed) {
			dbg_last_reported[object] = packed;
			fprintf(stderr, "AKYVMIX01_COND216: static=%d room=%d mesh=%d flags=%#x status=%u -> %d\n",
			        object, room_number, (int32_t)entry->mesh_id, flags, extra, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

static bool AkyVMix02RoomCondition(int32_t object);
static bool AkyVMix02CheckpointProbe(int32_t object);

bool NGAkyVMix02Condition(uint16_t condition_code, int32_t object, uint16_t extra) {
	if (NGAkyVMix02ToolsHasCondition(condition_code)) {   // 110, 113, 115 (log 1308)
		return NGAkyVMix02ToolsCondition(condition_code, object, extra);
	}

	if (condition_code == AKYVMIX02_CONDITION_VARIABLE_COMPARE) {
		const AkyVMix02ParamRecord* record = AkyVMix02FindParamRecord((uint16_t)object);
		if (!record) {
			// Real plugin behavior for a missing record is undefined; several
			// of this level's trigger groups reference ids with no record at
			// all (leftovers). False keeps those inert.
			return false;
		}

		return AkyVMix02CompareRecord(record->words, object);
	}

	if (condition_code == AKYVMIX02_CONDITION_SWITCH_IS_ON) {
		// 0x1000b6bc: `cmp byte [0x1003ea05 + <#>], 1`. The plugin does not
		// test the number; behind 255 it reads other fields of its data.
		if (object < 1 || object >= AKYVMIX02_SWITCH_COUNT) {
			static bool reported = false;
			if (!reported) {
				reported = true;
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 condition 111: %d is not one of the plugin's switches (1..255) - false (reported once)", object);
			}
			return false;
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_SWITCH: gc=%u condition 111 switch %d is %s\n", (uint32_t)GlobalCounter, object,
			        akyvmix02_switches[object] == 1 ? "on" : "off");
			fflush(stderr);
		}
		return akyvmix02_switches[object] == 1;
	}

	if (condition_code != AKYVMIX02_CONDITION_CHECKPOINT_REACHED) {
		return false;
	}

	// Condition 112 is a ROOM TEST (log 807), not "checkpoint reached". The
	// narration sequence below was built on the old reading and is confirmed
	// in play, so it stays as a side effect of the same evaluation; what the
	// condition RETURNS is now what the plugin returns.
	AkyVMix02CheckpointProbe(object);
	return AkyVMix02RoomCondition(object);
}

// Condition 112 (handler 0x1000b6d5): the category-7 record named by the
// object word says which room to look at (1 the camera's, 2 the camera
// target's) and what to ask of it. With a flags word, each of its bits names
// a room flag and bit 0x800 the wanted state (set = the flag is there, clear
// = it is not); the condition is true when ANY named flag is in that state.
// Without one (IGNORE) the room itself is compared with the record's room
// (an NGLE room number); a value below 0 asks for its flipmap: -1111 it has
// none, -2222 / -3333 it is off / on, -4000 - n / -5000 - n: number n and off /
// on (0x1000b7d6, log 1309). Types 3-13 are the camera's view (log 1309,
// trng_akyvmix02_camera.h).
static bool AkyVMix02RoomHasFlipmap(int32_t room_number, int32_t wanted) {
	const ROOM_INFO& r = room[room_number];
	if (r.flipped_room == -1)
		return wanted == 1111;
	const bool on = flip_stats[r.FlipNumber] != 0;
	return wanted == 2222 || wanted == 4000 + r.FlipNumber ? !on : (wanted == 3333 || wanted == 5000 + r.FlipNumber) && on;
}

static bool AkyVMix02CameraCondition(const AkyVMix02RoomTestRecord& rec) {
	AkyVMix02CameraView v = {{camera.pos.x, camera.pos.y, camera.pos.z}, {camera.target.x, camera.target.y, camera.target.z},
	                         {lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos}, camera.type == LOOK_CAMERA, false, 0, 0, false, 0};
	if (rec.type >= 7 && rec.type <= 10) {
		int16_t room_number = camera.pos.room_number;
		FLOOR_INFO* floor = GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &room_number);
		v.floor = GetHeight(floor, camera.pos.x, camera.pos.y, camera.pos.z);
		v.in_wall = v.floor == NO_HEIGHT;
		v.ceiling = GetCeiling(floor, camera.pos.x, camera.pos.y, camera.pos.z);
		v.water = GetWaterHeight(camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number);
		v.has_water = v.water != NO_HEIGHT;
	}
	const bool result = AkyVMix02CameraTest(rec.type, rec.room, rec.v2, v);
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t last[16];
		const int32_t now = result ? 2 : 1;
		if (last[rec.type & 15] != now)
			fprintf(stderr, "AKYVMIX02_CAMERA: gc=%u record %u type %u (%d, %d): %d - camera %d %d %d looks at %d %d %d%s, floor %d ceiling %d water %d\n",
			        (uint32_t)GlobalCounter, (uint32_t)rec.id, (uint32_t)rec.type, rec.room, rec.v2, result ? 1 : 0, v.source[0], v.source[1], v.source[2],
			        v.target[0], v.target[1], v.target[2], v.looks ? " (Lara)" : "", v.floor, v.ceiling, v.has_water ? v.water : 0);
		last[rec.type & 15] = now;
	}
	return result;
}

static bool AkyVMix02RoomCondition(int32_t object) {
	const AkyVMix02RoomTestRecord* rec = NULL;
	for (int32_t i = 0; i < akyvmix02_room_tests.Count(); i++) {
		if (akyvmix02_room_tests[i].id == (uint16_t)object && akyvmix02_room_tests[i].level == (uint32_t)gfCurrentLevel) {
			rec = &akyvmix02_room_tests[i];
			break;
		}
	}
	if (rec && rec->type >= 3 && rec->type <= 13)
		return AkyVMix02CameraCondition(*rec);
	if (!rec || (rec->type != 1 && rec->type != 2)) {
		return false;
	}
	int32_t room_number = (rec->type == 1) ? camera.pos.room_number : camera.target.room_number;
	if (room_number < 0 || room_number >= number_rooms) {
		return false;
	}
	if (rec->flags == 0xffff) {
		if (rec->room < 0)
			return AkyVMix02RoomHasFlipmap(room_number, -(int32_t)rec->room);
		if (rec->room >= NG_ROOM_REMAP_TABLE_SIZE) {
			return false;
		}
		return ng_room_remap_table[rec->room].room_index == room_number;
	}
	static const struct { uint16_t bit; uint16_t room_flag; } tests[] = {
		{0x001, ROOM_COLD}, {0x002, ROOM_DAMAGE}, {0x004, ROOM_CAUSTICS}, {0x008, ROOM_NOT_INSIDE},
		{0x010, ROOM_SWAMP}, {0x020, ROOM_RAIN}, {0x040, ROOM_REFLECTIONS}, {0x080, ROOM_SNOW},
		{0x100, ROOM_UNDERWATER}, {0x200, ROOM_NO_LENSFLARE}, {0x400, ROOM_OUTSIDE},
	};
	const bool wanted = (rec->flags & 0x800) != 0;
	const int32_t rf = room[room_number].flags;
	for (const auto& t : tests) {
		if ((rec->flags & t.bit) && (((rf & t.room_flag) != 0) == wanted)) {
			return true;
		}
	}
	return false;
}

// The hand-built "strength checkpoint" narration, started when Lara stands at
// the book while the level asks condition 112 about record 1.
static bool AkyVMix02CheckpointProbe(int32_t object) {
	int32_t checkpoint_id = object;
	if (checkpoint_id <= 0 || checkpoint_id >= CHECKPOINT_COUNT) {
		return false;
	}

	if (checkpoint_reached[checkpoint_id]) {
		return false;
	}

	const AkyVMix02Checkpoint& cp = CHECKPOINTS[checkpoint_id];
	int64_t dist_sq = SquaredDistance(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, cp.x, cp.y, cp.z);
	if (dist_sq > (int64_t)cp.radius * cp.radius) {
		return false;
	}

	checkpoint_reached[checkpoint_id] = true;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_SEQUENCE_START: GlobalCounter=%u\n", (uint32_t)GlobalCounter);
		fflush(stderr);
	}

	S_CDPlayExt((uint8_t)cp.narration_track, CHANNEL_VOICE, false, false);

	sequence_active = true;
	sequence_checkpoint_id = checkpoint_id;
	AdvancePhase(SequencePhase::NARRATION);

	return true;
}

// AkyVMix02 flipeffects 592 and 594: a stock flipeffect performed two frames
// later. Plugin_AkyVMix02.dll (md5 a1f36606..., the one build every installed
// game ships), read again in log 933:
//
//   * the dispatcher (0x10001730) keeps EXTRA in ecx and TIMER in ebx - the
//     other way round from Plugin_AkyVMix03's (0x100017b0) - and TRNG hands a
//     script flipeffect to a plugin as Timer = word & 0xff, Extra = (word >> 8)
//     & 0x7f (0x1007e99f).
//   * 592 (0x1000a72f): byte 0x1003edb0 = Extra, 0x1003edb3 = Timer,
//     0x1003edb1 = 1. 594 (0x1000a81d): 0x1003edb4 = Extra, 0x1003edb5 = Timer,
//     0x1003edb6 = 1. Neither resets the counter beside it.
//   * cbCycleBegin (0x100164c0, at 0x100165c8): while 0x1003edb1 is 1 the
//     counter 0x1003edb2 goes up; at 2 the STOCK flipeffect 82 "load level" with
//     the TIMER byte (no seconds); at 3 flipeffect 79 "Lara to the
//     LARA_START_POS with OCB" with the EXTRA byte when that is 1 or more, and
//     both bytes back to 0. The same for 594 with flipeffect 98 "restore the
//     backup savegame <&> in (E) way" at 2 (Timer | Extra << 8).
//
// So 592 is "load level <&>, Lara to the start position (E)". Until log 933
// the port had the two bytes exchanged and took one off the "level" - a
// reading built on one coincidence (Another Bloody Christmas's door
// word 0x0608: start position 8 exists only in the hub level, and the hub is
// level 6 - 1). The DLL says level 8, start position 6: level 8 is that
// game's sleigh flight, and its only LARA_START_POS has OCB 6. That was the
// "sleigh ending" shelved in logs 383-391.
//
// The level number goes to flipeffect 82 as it is: 0 changes no level (the
// exe leaves a level when the number is not 0), so "level 0, start position
// N" is a move within the level; a game of one level goes to its title from
// any number (the exe's own rule, gameflow.cpp).
//
// The order within the frames is the original's too: cbCycleBegin runs at the
// top of a frame, flipeffect 82's delayed action (0 seconds) fires in the
// middle of that frame, and the exe tests the new level number at the top of
// the next one - AFTER cbCycleBegin, i.e. after the counter's third step. So
// flipeffect 79 still runs in the level that is being left, one frame before
// the change; a start position that only the new level has is not found, and
// Lara starts the new level where the level puts her. NGAkyVMix02CycleBegin
// is therefore called from NGFrameStart, after the pending level load of the
// frame before has been handed to the engine and before the engine tests it.
static bool akyvmix02_door_armed = false;      // 0x1003edb1
static uint8_t akyvmix02_door_tick = 0;        // 0x1003edb2
static uint8_t akyvmix02_door_level = 0;       // 0x1003edb3, the Timer byte
static uint8_t akyvmix02_door_ocb = 0;         // 0x1003edb0, the Extra byte
static bool akyvmix02_backup_armed = false;    // 0x1003edb6
static uint8_t akyvmix02_backup_tick = 0;      // 0x1003edb7
static uint8_t akyvmix02_backup_file = 0;      // 0x1003edb5, the Timer byte
static uint8_t akyvmix02_backup_way = 0;       // 0x1003edb4, the Extra byte

void NGAkyVMix02CycleBegin() {
	if (akyvmix02_door_armed) {
		akyvmix02_door_tick++;
	}
	if (akyvmix02_door_tick == 2) {
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_FLIP592: gc=%u flipeffect 82, level %u (this is level %d)\n", (uint32_t)GlobalCounter,
			        (uint32_t)akyvmix02_door_level, gfCurrentLevel);
			fflush(stderr);
		}
		NGExecuteFlipEffect(0, 82, (int16_t)akyvmix02_door_level, SCANF_SCRIPT_TRIGGER);
	}
	if (akyvmix02_door_tick == 3) {
		if (akyvmix02_door_ocb >= 1) {
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX02_FLIP592: gc=%u flipeffect 79, LARA_START_POS OCB %u (this is level %d)\n", (uint32_t)GlobalCounter,
				        (uint32_t)akyvmix02_door_ocb, gfCurrentLevel);
				fflush(stderr);
			}
			NGExecuteFlipEffect(0, 79, (int16_t)akyvmix02_door_ocb, SCANF_SCRIPT_TRIGGER);
		}
		akyvmix02_door_armed = false;
		akyvmix02_door_tick = 0;
	}

	if (akyvmix02_backup_armed) {
		akyvmix02_backup_tick++;
	}
	if (akyvmix02_backup_tick == 2) {
		const int16_t packed = (int16_t)(((uint16_t)akyvmix02_backup_way << 8) | akyvmix02_backup_file);
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_FLIP594: gc=%u flipeffect 98, backup file %u way %u\n", (uint32_t)GlobalCounter,
			        (uint32_t)akyvmix02_backup_file, (uint32_t)akyvmix02_backup_way);
			fflush(stderr);
		}
		NGExecuteFlipEffect(0, 98, packed, SCANF_SCRIPT_TRIGGER);
	}
	if (akyvmix02_backup_tick == 3) {
		akyvmix02_backup_armed = false;
		akyvmix02_backup_tick = 0;
	}
	NGAkyVMix02ToolsCycleBegin(akyvmix02_backup_tick, akyvmix02_door_tick, akyvmix02_door_level);
}

bool NGAkyVMix02FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	// TEMP DEBUG: log EVERY AkyVMix02 flipeffect number seen (not just 596)
	// with its real level-authored timer/extra params + GlobalCounter - kept
	// for future checkpoints' own keyframe discovery (see trng_akyvmix.h).
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX02_FLIP: GlobalCounter=%u flip=%u timer=%d extra=%d\n", (uint32_t)GlobalCounter, (uint32_t)flip_number, (int32_t)timer, (int32_t)extra);
		fflush(stderr);
	}
	if (NGAkyVMix02ToolsHasFlipEffect(flip_number)) {   // 585, 586, 588 - 590, 593, 600, 601 (log 1308)
		const uint16_t word = (uint16_t)(timer & 0x7fff);
		return NGAkyVMix02ToolsFlipEffect(flip_number, (uint16_t)(word & 0xff), extra ? (uint16_t)(extra & 0x7f) : (uint16_t)(word >> 8));
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_CROSS_LEVEL || flip_number == AKYVMIX02_FLIPEFFECT_RESTORE_BACKUP) {
		// The script-trigger dispatch delivers the whole word in timer with
		// extra 0 (the same convention as 587/591/595); TRNG's split is
		// Timer = low byte, Extra = the seven bits above it.
		const uint16_t packed = (uint16_t)(timer & 0x7fff);
		const uint8_t t = (uint8_t)(packed & 0xff);
		const uint8_t e = extra ? (uint8_t)(extra & 0x7f) : (uint8_t)((packed >> 8) & 0x7f);
		if (flip_number == AKYVMIX02_FLIPEFFECT_CROSS_LEVEL) {
			akyvmix02_door_level = t;
			akyvmix02_door_ocb = e;
			akyvmix02_door_armed = true;
		} else {
			akyvmix02_backup_file = t;
			akyvmix02_backup_way = e;
			akyvmix02_backup_armed = true;
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			if (flip_number == AKYVMIX02_FLIPEFFECT_CROSS_LEVEL) {
				fprintf(stderr, "AKYVMIX02_FLIP592: gc=%u armed - level %u, LARA_START_POS OCB %u\n", (uint32_t)GlobalCounter, (uint32_t)t, (uint32_t)e);
			} else {
				fprintf(stderr, "AKYVMIX02_FLIP594: gc=%u armed - backup file %u, way %u\n", (uint32_t)GlobalCounter, (uint32_t)t, (uint32_t)e);
			}
			fflush(stderr);
		}
		return true;
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_SET_LARA_WET) {
		// Recovered from the plugin's handler at 0x1000ac62: it writes 252 (or
		// 0) into all 15 bytes of TRNG's pVetDrip, which is exactly this
		// engine's lara.wet[] per-mesh wetness array (tomb4fx.cpp spawns drips
		// while a byte is non-zero and decays it by 4 a frame, so 252 is ~2.1
		// seconds of dripping from every body part - "Lara just climbed out of
		// the water"). Extra is unused.
		if (timer == 0 || timer == 1) {
			memset(lara.wet, timer == 0 ? 252 : 0, sizeof(lara.wet));
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				fprintf(stderr, "AKYVMIX02_FLIP597: lara %s\n", timer == 0 ? "wet/dripping" : "dry");
				fflush(stderr);
			}
		}
		return true;
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_SPRITE_OVERLAY) {
		// Same packed-<&> convention as flips 587/591: the whole
		// `(mode << 8) | record_id` value arrives in timer with extra 0.
		// The level emits 1-5 (start) and 257-261 = (1<<8)|1..5 (stop).
		uint16_t packed = (uint16_t)(timer & 0x7fff);
		uint16_t record_id = packed & 0xff;
		uint16_t mode = extra ? (uint16_t)(extra & 0xff) : (uint16_t)((packed >> 8) & 0x7f);
		return NGAkyVMix02OverlayFlip(record_id, mode);   // another mode copies the record only
	}

	if (flip_number == 598) {
		// Timer 0 arms, 1 disarms NGAkyVMix02CycleEnd (log 831); any other
		// value does nothing, as in the handler.
		if (timer == 0) {
			akyvmix02_flare_arm_release = true;
		} else if (timer == 1) {
			akyvmix02_flare_arm_release = false;
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_FLIP598: timer=%d -> flare-arm release %s\n", (int32_t)timer,
			        akyvmix02_flare_arm_release ? "armed" : "off");
			fflush(stderr);
		}
		return true;
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_LENS_DROPS) {
		// The packed (E << 8) | record value arrives in timer, as for 595.
		uint16_t packed = (uint16_t)(timer & 0x7fff);
		uint16_t record_id = packed & 0xff;
		uint16_t mode = extra ? (uint16_t)(extra & 0xff) : (uint16_t)((packed >> 8) & 0x7f);
		return NGAkyVMix02LensDropsFlip(record_id, mode);
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_SHOW_PANEL) {
		// <&> = the category-3 Parameters record, (E) = 0 show / 1 hide (plugin
		// handler 0x1000a62a's tail).
		//
		// The script-trigger dispatch delivers the WHOLE packed (E<<8)|record
		// value in timer with extra hardcoded to 0 (see trng_triggergroup.cpp),
		// the same convention flip 587 documents above - so the mode has to be
		// unpacked from timer, not read from extra. Testing `extra == 0` meant
		// "always show": nothing was ever hidden, which left the statistics
		// line on screen during the bells challenge and the bell counter on
		// screen after it. The level's own data is unambiguously paired -
		// 0x001/0x101 show/hide record 1, 0x014/0x114 record 20, 0x01e/0x11e
		// record 30, and so on for every panel.
		uint16_t packed = (uint16_t)(timer & 0x7fff);
		uint16_t record_id = packed & 0xff;
		uint16_t mode = extra ? (uint16_t)(extra & 0xff) : (uint16_t)((packed >> 8) & 0x7f);
		return NGAkyVMix02PanelFlip(record_id, mode);
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_SWITCH) {
		// 0x1000ae36. The script-trigger dispatch delivers (E << 8) | <&> in
		// `timer` with extra 0; a caller that splits them passes both.
		const uint16_t packed = (uint16_t)(timer & 0x7fff);
		const int32_t number = extra ? (int32_t)(uint16_t)timer : (packed & 0xff);
		const int32_t mode = extra ? (extra & 0xff) : ((packed >> 8) & 0x7f);
		if (number < 1 || number >= AKYVMIX02_SWITCH_COUNT) {
			static bool reported = false;
			if (!reported) {
				reported = true;
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flipeffect 599: %d is not one of the plugin's switches (1..255) - nothing done (reported once)", number);
			}
			return true;
		}
		if (mode == 0) {
			akyvmix02_switches[number] = 1;
		} else if (mode == 1) {
			akyvmix02_switches[number] = 0;
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX02_SWITCH: gc=%u flipeffect 599 switch %d (E)=%d -> %s\n", (uint32_t)GlobalCounter, number, mode,
			        akyvmix02_switches[number] == 1 ? "on" : "off");
			fflush(stderr);
		}
		return true;
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_VARIABLE_OP) {
		// Record id is (Extra<<8)|Timer in the real plugin; the script-trigger
		// dispatch here delivers the whole packed value in timer with extra 0.
		uint16_t record_id = (uint16_t)(timer & 0x7fff);
		if (extra) {
			record_id = (uint16_t)(((extra & 0xff) << 8) | (record_id & 0xff));
		}

		const AkyVMix02ParamRecord* record = AkyVMix02FindParamRecord(record_id);
		if (!record) {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix02 flip 587: no Parameters record %u", record_id);
			return true;
		}

		AkyVMix02RunVariableRecord(record->words, record_id);
		return true;
	}

	if (flip_number == AKYVMIX02_FLIPEFFECT_SET_OBJECTIVE) {
		int32_t offset = (int32_t)timer - OBJECTIVE_TIMER_BASE;
		if (offset >= 0 && offset < OBJECTIVE_COUNT) {
			if (!objective_value_print_text_initialized) {
				objective_value_print_text_initialized = true;
				const NG_PRINT_TEXT &label = current_print_texts[25];
				NG_PRINT_TEXT &value = current_print_texts[OBJECTIVE_VALUE_PRINT_TEXT_ID];
				// Styled as record 25 is - or, if the level has none, as a print
				// without a record (log 1220).
				value.defined = label.defined;
				value.color_cl = label.color_cl;
				value.font_type_ft = label.font_type_ft;
				value.blink_time = -1;
				value.duration_seconds = -1;
				value.x_position = label.x_position;
				value.y_position = (label.y_position >= 0) ? (label.y_position + 20) : -1;
			}
			NGShowSubtitle((uint16_t)(OBJECTIVE_STRING_BASE + offset), OBJECTIVE_VALUE_PRINT_TEXT_ID, NG_SUBTITLE_SOURCE_NG_EXTRA);
			return true;
		}
		// Timer values seen outside the confirmed objective range (e.g. 52,
		// 53 in trigger_group 833) are some other AkyVMix02 sub-feature this
		// level uses flip 591 for - not yet understood, left unhandled.
	}

	return false;
}

void NGAkyVMix02Update() {
	// (Flipeffects 592 / 594 are staged by NGAkyVMix02CycleBegin, at the top of
	// the frame - log 933.)
	if (!sequence_active) {
		return;
	}

	sequence_phase_frame++;

	switch (sequence_phase) {
		case SequencePhase::NARRATION:
			// Poll for the real track to finish rather than guessing its
			// duration — avoids compounding a wrong track pick with a
			// wrong length guess too.
			if ((!S_CDGetChannelIsActive(CHANNEL_VOICE) && sequence_phase_frame > FPS) ||
			        sequence_phase_frame >= NARRATION_MAX_FRAMES) {
				// No camera manipulation here (see file comment) - Lara stays
				// on the normal chase camera. Music plays during the pause,
				// not after it (corrected: an earlier version started
				// it only once the pause ended).
				S_CDPlayExt((uint8_t)TRACK_CLOSING_MUSIC, CHANNEL_AMBIENT, false, true);
				AdvancePhase(SequencePhase::PAUSE);
			}
			break;
		case SequencePhase::PAUSE:
			if (sequence_phase_frame >= PAUSE_HOLD_FRAMES) {
				sequence_active = false;
				AdvancePhase(SequencePhase::DONE);
			}
			break;
		case SequencePhase::DONE:
			break;
	}
}

// ===========================================================================
// Plugin_AkyVMix03 flipeffect 603 - the sound sample editor.
// See trng_akyvmix.h for the full decode and for the correction to the older
// "603 writes room flags" note (that was flipeffect 609).
// ===========================================================================

namespace {

const int32_t AKYVMIX03_PARAM_CATEGORY_SOUND = 3;
const uint32_t AKYVMIX03_SOUND_RECORD_WORDS = 9;   // id, slot, target, source, vol, radius, rnd, pitch, flags

struct AkyVMix03SoundRecord {
	uint32_t level = 0;
	uint16_t id = 0;
	uint16_t words[AKYVMIX03_SOUND_RECORD_WORDS] = {};
};

NGScriptTable<AkyVMix03SoundRecord> akyvmix03_sound_records;

// Each slot as the plugin keeps it (log 1105): a COPY of the record's words
// (target, source, volume, radius, randomness, pitch, flags - the handler's
// arrays 0x100205bd..0x10020847; words[0] here is the record's id, 0 for "never
// configured", words[1] its slot), the flags as last applied (0x10020847: only
// a record with a flags value writes it) and "enabled" (0x100208ab). The copy,
// not the record, is what a savegame load re-applies, so a Windows save whose
// script differs from this one still restores what was applied there.
uint16_t akyvmix03_sound_slot_words[AKYVMIX03_SOUND_SLOT_COUNT][AKYVMIX03_SOUND_RECORD_WORDS] = {};
uint16_t akyvmix03_sound_slot_flags_applied[AKYVMIX03_SOUND_SLOT_COUNT] = {};
bool akyvmix03_sound_slot_enabled[AKYVMIX03_SOUND_SLOT_COUNT] = {};
uint8_t akyvmix03_sound_last_slot = 0;   // 0x100205bc: the slot the last 603 named, minus 1 (a byte)

// 0xffff is NGLE's IGNORE ("leave this field alone"), NOT a value.
inline bool AkyVMix03FieldSet(uint16_t word) { return word != 0xffff; }

// The plugin's own percentage conversions: `v * scale / 100`, compiled as an
// imul by 255 (or 127) and the standard magic-number divide by 100.
inline uint8_t AkyVMix03Percent(uint16_t word, int32_t scale) {
	int32_t v = (int16_t)word;
	int32_t out = (v * scale) / 100;
	if (out < 0) out = 0;
	if (out > scale) out = scale;
	return (uint8_t)out;
}

// The record's flags word is re-encoded onto SAMPLE_INFO.flags bit by bit
// (handler 0x10001c86 onward). Bits 0x01/0x02/0x04/0x08 pick the sample count
// (tomb4 reads it as `(flags >> 2) & 0xF`), 0x10/0x20/0x40 the play mode in
// bits 0-1, 0x80 sets 0x1000, 0x100 0x2000 and 0x200 0x4000 (the last two
// were missing here until log 1105). Nothing in the installed corpus uses this
// - every record here leaves the field IGNORE - so it is transcribed rather
// than verified, and says so.
int16_t AkyVMix03EncodeSampleFlags(uint16_t record_flags) {
	int16_t out = 0;
	if (record_flags & 0x0001) out  = 4;
	if (record_flags & 0x0002) out += 8;
	if (record_flags & 0x0004) out += 0xc;
	if (record_flags & 0x0008) out += 0x10;
	if (record_flags & 0x0010) out += 1;
	if (record_flags & 0x0020) out += 2;
	if (record_flags & 0x0040) out += 3;
	if (record_flags & 0x0080) out += 0x1000;
	if (record_flags & 0x0100) out += 0x2000;
	if (record_flags & 0x0200) out += 0x4000;
	return out;
}

// Resolve an SFX id to its SAMPLE_INFO, exactly as the plugin does:
// sample_infos[sample_lut[sfx]]. Bounds-checked (the plugin is not).
SAMPLE_INFO* AkyVMix03ResolveSample(int32_t sfx) {
	if (!sample_lut || !sample_infos || sfx < 0 || sfx >= sample_lut_size)
		return NULL;

	int32_t lut = sample_lut[sfx];
	if (lut < 0 || lut >= sample_info_count)
		return NULL;

	return &sample_infos[lut];
}

const AkyVMix03SoundRecord* AkyVMix03FindRecord(uint16_t id) {
	for (int32_t i = 0; i < akyvmix03_sound_records.Count(); i++) {
		if (akyvmix03_sound_records[i].id == id &&
		    akyvmix03_sound_records[i].level == (uint32_t)gfCurrentLevel) {
			return &akyvmix03_sound_records[i];
		}
	}
	return NULL;
}

// Apply one slot's words (a record's, or the slot's copy of one) to the sample
// table. Mirrors handler 0x10001b68 onward. A savegame load re-applies the
// copies in the same order (source first, then the fields); the plugin's own
// re-apply after a load (cbCycleBegin 0x10004c10) applies the fields first and
// then copies the source over them all - a slot with a source and other fields
// would come back from a load as the bare source. Not followed (log 1105, no
// installed record names a source).
void AkyVMix03ApplyWords(const uint16_t* words) {
	SAMPLE_INFO* target = AkyVMix03ResolveSample((int16_t)words[2]);
	if (!target) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flip 603: record %u names sound effect %d, which this level has no sample for",
		      words[0], (int16_t)words[2]);
		return;
	}

	// source_sfx: clone the whole 8-byte SAMPLE_INFO first, then let the
	// individual fields below override parts of it.
	if (AkyVMix03FieldSet(words[3])) {
		SAMPLE_INFO* source = AkyVMix03ResolveSample((int16_t)words[3]);
		if (source)
			*target = *source;
	}

	if (AkyVMix03FieldSet(words[4]))
		target->volume = AkyVMix03Percent(words[4], 255);
	if (AkyVMix03FieldSet(words[5]))
		target->radius = (uint8_t)(words[5] & 0xff);
	if (AkyVMix03FieldSet(words[6]))
		target->randomness = AkyVMix03Percent(words[6], 255);
	if (AkyVMix03FieldSet(words[7]))
		target->pitch = (int8_t)AkyVMix03Percent(words[7], 127);
	if (AkyVMix03FieldSet(words[8]))
		target->flags = AkyVMix03EncodeSampleFlags(words[8]);

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_SOUND_APPLY: record=%u slot=%u sfx=%d -> volume=%u radius=%u randomness=%u pitch=%d flags=%#06x\n",
		        words[0], words[1], (int16_t)words[2],
		        target->volume, target->radius, target->randomness, target->pitch,
		        (uint16_t)target->flags);
		fflush(stderr);
	}
}


} // namespace

// ===========================================================================
// Plugin_AkyVMix03 condition 109 - the distance between two objects (log 782).
//
// Shadow of Darkness asks it three times in its second level (TriggerGroups
// 361 / 363 / 365). The plugin ships no .trg; decoded from its DLL (one build,
// the same file in all four games that have it): cbConditionMine 0x10004070
// handles 108 and 109, and 109 (0x1000409d) reads the plugin's own
// `Parameters=` record of category 2 named by the trigger's object word:
//
//   word 1  flags: what to measure
//             0x01 the distance in space      0x02 the distance on the map
//             0x04 along X   0x08 along Y   0x10 along Z
//             0x20 with one of the three axes: ... and the FIRST object must
//                  not be beyond the second (A <= B)
//   word 2  the first object:  a moveable's NGLE index, or MINUS a static's
//   word 3  the second object, the same way
//   word 4  V1,  word 5  V2 - the comparison:
//             V2 == V1      the measure is exactly V1
//             V2 == V1 - 1  ... is V1 or less
//             V2 == V1 + 1  ... is V1 or more
//             otherwise     ... lies between the two, ends included
//
// The first flag that is set, in the order above, decides. The two distances
// are the SDK's GetDistanceXYZ / GetDistanceXZ: a float square root rounded
// half up.
namespace {

const int32_t AKYVMIX03_PARAM_CATEGORY_DISTANCE = 2;

struct AkyVMix03DistanceRecord {
	uint32_t level = 0;
	uint16_t id = 0;
	uint16_t words[6] = {};   // id, flags, A, B, V1, V2
};

NGScriptTable<AkyVMix03DistanceRecord> akyvmix03_distance_records;

bool AkyVMix03ObjectPosition(int16_t object, int32_t* x, int32_t* y, int32_t* z) {
	if (object >= 0) {
		const int32_t item_index = NGScriptItemIndex(object);
		const ITEM_INFO* item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : NULL;
		if (!item) {
			return false;
		}
		*x = item->pos.x_pos;
		*y = item->pos.y_pos;
		*z = item->pos.z_pos;
		return true;
	}
	const MESH_INFO* mesh = NGResolveStaticMesh((uint32_t)(-(int32_t)object), NULL);
	if (!mesh) {
		return false;
	}
	*x = mesh->x;
	*y = mesh->y;
	*z = mesh->z;
	return true;
}

int32_t AkyVMix03RoundedRoot(double sum_of_squares) {
	const float root = (float)sqrt(sum_of_squares);
	return (int32_t)(root > 0.0f ? root + 0.5f : root - 0.5f);
}

} // namespace

bool NGAkyVMix03IsConditionImplemented(uint16_t condition_code) {
	return condition_code == 108 || condition_code == 109;
}

bool NGAkyVMix03Condition(uint16_t condition_code, int32_t object, uint16_t extra) {
	if (condition_code == 108)
		return NGAkyVMix03ToolsCondition(object, extra);
	if (condition_code != 109) {
		return false;
	}

	const AkyVMix03DistanceRecord* record = NULL;
	for (int32_t i = 0; i < akyvmix03_distance_records.Count(); i++) {
		if (akyvmix03_distance_records[i].id == (uint16_t)object && akyvmix03_distance_records[i].level == (uint32_t)gfCurrentLevel) {
			record = &akyvmix03_distance_records[i];
			break;
		}
	}
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 condition 109: no Parameters record %d of category 2 in this level", object);
		return false;
	}

	const uint16_t flags = record->words[1];
	int32_t ax, ay, az, bx, by, bz;
	if (!AkyVMix03ObjectPosition((int16_t)record->words[2], &ax, &ay, &az) ||
	        !AkyVMix03ObjectPosition((int16_t)record->words[3], &bx, &by, &bz)) {
		static int32_t reported = -1;
		if (reported != object) {
			reported = object;
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 condition 109: record %d names an object (%d / %d) this level does not have", object,
			      (int32_t)(int16_t)record->words[2], (int32_t)(int16_t)record->words[3]);
		}
		return false;
	}

	int32_t measure;
	bool ordered = true;
	if (flags & 0x01) {
		const double dx = (double)((float)ax - (float)bx), dy = (double)((float)ay - (float)by), dz = (double)((float)az - (float)bz);
		measure = AkyVMix03RoundedRoot(dx * dx + dz * dz + dy * dy);
	} else if (flags & 0x02) {
		const double dx = (double)((float)ax - (float)bx), dz = (double)((float)az - (float)bz);
		measure = AkyVMix03RoundedRoot(dx * dx + dz * dz);
	} else if (flags & 0x04) {
		measure = abs(ax - bx);
		if (flags & 0x20) ordered = (uint32_t)ax <= (uint32_t)bx;
	} else if (flags & 0x08) {
		measure = abs(ay - by);
		if (flags & 0x20) ordered = ay <= by;
	} else if (flags & 0x10) {
		measure = abs(az - bz);
		if (flags & 0x20) ordered = (uint32_t)az <= (uint32_t)bz;
	} else {
		return false;
	}

	const int32_t v1 = (int16_t)record->words[4];
	const int32_t v2 = (int16_t)record->words[5];
	bool result;
	if (v2 == v1) {
		result = measure == v1;
	} else if (v2 == v1 - 1) {
		result = measure <= v1;
	} else if (v2 == v1 + 1) {
		result = measure >= v1;
	} else if (v1 > v2) {
		result = measure >= v2 && measure <= v1;
	} else {
		result = measure >= v1 && measure <= v2;
	}
	result = result && ordered;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static int32_t last[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
		const int32_t slot = object & 7;
		const int32_t packed = (measure << 1) | (result ? 1 : 0);
		if (last[slot] != packed) {
			last[slot] = packed;
			fprintf(stderr, "AKYVMIX03_COND109: record %d flags %#x A (%d,%d,%d) B (%d,%d,%d) measure %d against %d / %d -> %d\n", object,
			        (uint32_t)flags, ax, ay, az, bx, by, bz, measure, v1, v2, (int32_t)result);
		}
	}
	return result;
}

bool NGAkyVMix03RegisterBarRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count);
static bool NGAkyVMix03EnemyBarFlipEffect(int16_t timer, int16_t extra);

bool NGAkyVMix03RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count) {
	if (NGAkyVMix03ToolsRecord(level, param_category, words, word_count))   // 1, 10 .. 14; 4 goes on (log 1309)
		return true;
	if (param_category >= 4 && param_category <= 10) {
		// The enemy health bars of flipeffect 604 (log 783).
		return NGAkyVMix03RegisterBarRecord(level, param_category, words, word_count);
	}

	if (param_category == AKYVMIX03_PARAM_CATEGORY_DISTANCE && word_count >= 6) {
		AkyVMix03DistanceRecord* slot = NULL;
		for (int32_t i = 0; i < akyvmix03_distance_records.Count(); i++) {
			if (akyvmix03_distance_records[i].id == words[0] && akyvmix03_distance_records[i].level == level) {
				slot = &akyvmix03_distance_records[i];
				break;
			}
		}
		if (!slot) {
			slot = &akyvmix03_distance_records.Add();
		}
		slot->level = level;
		slot->id = words[0];
		for (int32_t i = 0; i < 6; i++) {
			slot->words[i] = words[i];
		}
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX03_DISTANCE_DEF: level=%u id=%u flags=%#x A=%d B=%d V1=%d V2=%d\n", level, (uint32_t)words[0],
			        (uint32_t)words[1], (int32_t)(int16_t)words[2], (int32_t)(int16_t)words[3], (int32_t)(int16_t)words[4],
			        (int32_t)(int16_t)words[5]);
		}
		return true;
	}

	if (param_category != AKYVMIX03_PARAM_CATEGORY_SOUND || word_count < 3)
		return false;

	uint16_t record_id = words[0];

	AkyVMix03SoundRecord* record = NULL;
	for (int32_t i = 0; i < akyvmix03_sound_records.Count(); i++) {
		if (akyvmix03_sound_records[i].id == record_id && akyvmix03_sound_records[i].level == level) {
			record = &akyvmix03_sound_records[i]; // re-parse: overwrite in place
			break;
		}
	}
	if (!record) {
		record = &akyvmix03_sound_records.Add();
	}

	record->level = level;
	record->id = record_id;
	for (uint32_t i = 0; i < AKYVMIX03_SOUND_RECORD_WORDS; i++)
		record->words[i] = (i < word_count) ? words[i] : 0xffff;

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_SOUND_DEF: level=%u id=%u slot=%u sfx=%d source=%d vol=%d radius=%d rnd=%d pitch=%d flags=%#06x\n",
		        level, record_id, record->words[1], (int16_t)record->words[2], (int16_t)record->words[3],
		        (int16_t)record->words[4], (int16_t)record->words[5], (int16_t)record->words[6],
		        (int16_t)record->words[7], record->words[8]);
		fflush(stderr);
	}
	return true;
}

// Flipeffects 592 and 594 of Plugin_AkyVMix03 (handlers 0x100017e9 /
// 0x100018e3, log 933): the SDK's PerformFlipeffect("Plugin_AkyVMix02", the same
// number, Timer, Extra) - AkyVMix02's "load level <&>, Lara to start position
// (E)" resp. "restore backup savegame <&> in (E) way" - and then a flag of its
// own, 0x1002144a resp. 0x1002144d. While a flag is set cbCycleBegin
// (0x100047a7 / 0x100047b7) counts frames in the word beside it (0x1002144b /
// 0x1002144e), and with either count at 2 or more the enemy bars' texts and
// pictures are not drawn (the four tests in the bar routine beside the gray
// screen's) and a record that only plays the set's sound plays it (0x10005cbb).
// cbInitLevel (0x100011ab) clears flags and counts; they are outside the 417
// bytes the plugin saves. So after a 592 with level 0 - a move within the
// level - the texts and pictures stay off until the level is left or a
// savegame is loaded: followed, no installed level does that.
//
// Without Plugin_AkyVMix02 in the game's folder the SDK routine finds no
// plugin of that name and performs nothing; the flag is set all the same.
// Not followed: the count is a 16-bit word that wraps after 36 minutes, which
// would bring the texts back for two frames - it stops at its top here.
// The same two counts are tested by three other draw routines of the plugin
// (0x10010db6, 0x10013e73, 0x10014770 - displays of flipeffects 605..609, not
// built here).
static bool akyvmix03_stop_armed[2];
static uint16_t akyvmix03_stop_frames[2];

static bool AkyVMix03TextsStopped() {
	return akyvmix03_stop_frames[0] >= 2 || akyvmix03_stop_frames[1] >= 2;
}

static void AkyVMix03CountStopFrames() {
	for (int32_t i = 0; i < 2; i++) {
		if (akyvmix03_stop_armed[i] && akyvmix03_stop_frames[i] != 0xffff) {
			akyvmix03_stop_frames[i]++;
		}
	}
}

bool NGAkyVMix03FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra) {
	if (NGAkyVMix03ToolsFlipEffect(flip_number, (uint16_t)timer, (uint16_t)extra))   // 593, 602, 605 - 609 (log 1309)
		return true;
	if (flip_number == 604)
		return NGAkyVMix03EnemyBarFlipEffect(timer, extra);

	if (flip_number == 592 || flip_number == 594) {
		const bool forwarded = NGLevelPluginIsLoaded("Plugin_AkyVMix02");
		if (forwarded) {
			NGAkyVMix02FlipEffect(flip_number, (int16_t)((((uint16_t)extra & 0x7f) << 8) | ((uint16_t)timer & 0xff)), 0);
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flipeffect %u: Plugin_AkyVMix02 is not in the game's folder - nothing performed", (uint32_t)flip_number);
		}
		akyvmix03_stop_armed[flip_number == 594 ? 1 : 0] = true;
		if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
			fprintf(stderr, "AKYVMIX03_FLIP%u: gc=%u <&>=%d (E)=%d - %s; the enemy bars' texts and pictures stop in two frames\n",
			        (uint32_t)flip_number, (uint32_t)GlobalCounter, (int32_t)timer, (int32_t)extra,
			        forwarded ? "handed to AkyVMix02" : "AkyVMix02 missing");
			fflush(stderr);
		}
		return true;
	}

	if (flip_number != 603)
		return false;

	const AkyVMix03SoundRecord* record = AkyVMix03FindRecord((uint16_t)timer);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flip 603: no category-3 Parameters record with id %d (level %d)",
		      timer, gfCurrentLevel);
		return true; // handled - the plugin would also do nothing
	}

	// `slot` is 1-based in the script (the handler decrements its low byte at
	// 0x10001a95 and keeps it, 0x100205bc, before anything else).
	akyvmix03_sound_last_slot = (uint8_t)((record->words[1] & 0xff) - 1);
	int32_t slot = (int32_t)record->words[1] - 1;
	if (slot < 0 || slot >= AKYVMIX03_SOUND_SLOT_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flip 603: record %u names slot %u, outside 1..%d",
		      record->id, record->words[1], AKYVMIX03_SOUND_SLOT_COUNT);
		return true;
	}

	// The handler copies the record into the slot whatever Extra is
	// (0x10001aa7..0x10001b29). Extra == 0 arms the slot; anything else
	// disarms it, skipping the apply (0x10001b31) - and with it the copy of the
	// flags as applied (0x10001c79).
	memcpy(akyvmix03_sound_slot_words[slot], record->words, sizeof(akyvmix03_sound_slot_words[slot]));
	akyvmix03_sound_slot_words[slot][0] = record->id;
	akyvmix03_sound_slot_enabled[slot] = (extra == 0);

	if (akyvmix03_sound_slot_enabled[slot]) {
		if (AkyVMix03FieldSet(record->words[8]))
			akyvmix03_sound_slot_flags_applied[slot] = record->words[8];
		AkyVMix03ApplyWords(akyvmix03_sound_slot_words[slot]);
	}

	return true;
}

void NGAkyVMix03ResetSoundSlots() {
	memset(akyvmix03_sound_slot_words, 0, sizeof(akyvmix03_sound_slot_words));
	memset(akyvmix03_sound_slot_flags_applied, 0, sizeof(akyvmix03_sound_slot_flags_applied));
	memset(akyvmix03_sound_slot_enabled, 0, sizeof(akyvmix03_sound_slot_enabled));
	akyvmix03_sound_last_slot = 0;
}

void NGAkyVMix03ReapplySoundSlots() {
	// LoadSamples re-reads sample_infos from the level file on every load, so a
	// restored savegame starts from the AUTHORED volumes. Anything 603 had
	// changed has to be re-applied or a reloaded save quietly un-mutes whatever
	// the level had ducked. ("Ask 'is this state saved?' while implementing
	// anything with a duration or a toggle.") From each slot's copy, as the
	// plugin does after a load (its flag 0x10021449, cbCycleBegin 0x10004bd7).
	for (int32_t slot = 0; slot < AKYVMIX03_SOUND_SLOT_COUNT; slot++) {
		if (!akyvmix03_sound_slot_enabled[slot] || !akyvmix03_sound_slot_words[slot][1])
			continue;
		AkyVMix03ApplyWords(akyvmix03_sound_slot_words[slot]);
	}
}

int32_t NGAkyVMix03GetSoundSlotCount() {
	return AKYVMIX03_SOUND_SLOT_COUNT;
}

bool NGAkyVMix03GetSoundSlot(int32_t slot, uint16_t* record_id_out) {
	if (slot < 0 || slot >= AKYVMIX03_SOUND_SLOT_COUNT || !akyvmix03_sound_slot_enabled[slot])
		return false;
	if (record_id_out)
		*record_id_out = akyvmix03_sound_slot_words[slot][0];
	return true;
}

// Chunk 0x8457 (the port's older saves): a slot armed with a record of this script.
void NGAkyVMix03SetSoundSlot(int32_t slot, uint16_t record_id) {
	if (slot < 0 || slot >= AKYVMIX03_SOUND_SLOT_COUNT)
		return;
	const AkyVMix03SoundRecord* record = AkyVMix03FindRecord(record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03: the savegame arms sound slot %d with record %u, which this level does not have",
		      slot + 1, record_id);
		return;
	}
	memcpy(akyvmix03_sound_slot_words[slot], record->words, sizeof(akyvmix03_sound_slot_words[slot]));
	akyvmix03_sound_slot_words[slot][0] = record_id;
	akyvmix03_sound_slot_words[slot][1] = (uint16_t)(slot + 1);
	if (AkyVMix03FieldSet(record->words[8]))
		akyvmix03_sound_slot_flags_applied[slot] = record->words[8];
	akyvmix03_sound_slot_enabled[slot] = true;
}

// Chunk 0x8046 (log 1105): a slot as the plugin saves it.
bool NGAkyVMix03GetSoundSlotCopy(int32_t slot, AkyVMix03SoundSlotCopy* out) {
	memset(out, 0, sizeof(*out));
	if (slot < 0 || slot >= AKYVMIX03_SOUND_SLOT_COUNT || !akyvmix03_sound_slot_words[slot][1])
		return false;
	memcpy(out->words, akyvmix03_sound_slot_words[slot], sizeof(out->words));
	out->flags_applied = akyvmix03_sound_slot_flags_applied[slot];
	out->enabled = akyvmix03_sound_slot_enabled[slot];
	return true;
}

void NGAkyVMix03SetSoundSlotCopy(int32_t slot, const AkyVMix03SoundSlotCopy* in) {
	if (slot < 0 || slot >= AKYVMIX03_SOUND_SLOT_COUNT)
		return;
	memcpy(akyvmix03_sound_slot_words[slot], in->words, sizeof(akyvmix03_sound_slot_words[slot]));
	akyvmix03_sound_slot_words[slot][1] = (uint16_t)(slot + 1);
	akyvmix03_sound_slot_flags_applied[slot] = in->flags_applied;
	akyvmix03_sound_slot_enabled[slot] = in->enabled;
	// The record id is not in the plugin's block: the first record of this level
	// for this slot with the same values, else 0 (only logs and chunk 0x8457 use it).
	akyvmix03_sound_slot_words[slot][0] = 0;
	for (int32_t i = 0; i < akyvmix03_sound_records.Count(); i++) {
		const AkyVMix03SoundRecord& r = akyvmix03_sound_records[i];
		if (r.level != (uint32_t)gfCurrentLevel || r.words[1] != (uint16_t)(slot + 1))
			continue;
		if (!memcmp(&r.words[2], &in->words[2], sizeof(uint16_t) * (AKYVMIX03_SOUND_RECORD_WORDS - 2))) {
			akyvmix03_sound_slot_words[slot][0] = r.id;
			break;
		}
	}
}

uint8_t NGAkyVMix03GetSoundLastSlot() {
	return akyvmix03_sound_last_slot;
}

void NGAkyVMix03SetSoundLastSlot(uint8_t slot) {
	akyvmix03_sound_last_slot = slot;
}

// ---------------------------------------------------------------------------
// Plugin_AkyVMix03 flipeffect 604 - ENEMY HEALTH BARS (logs 783, 896).
//
// Decoded from the DLL (no .trg ships, one build installed): the handler is
// 0x10001d8d, the candidates are gathered in the plugin's CB_CYCLE_BEGIN
// (0x10004d9d) and everything else is the first part of its CB 15 draw
// routine 0x100055e0 (0x100055e0..0x1000ddeb). The plugin draws its bars as
// TRNG custom bars - it fills in TRNG's 25-byte bar records for bar ids 11..23
// and shows them with flipeffect 331 (NGCustomBarPluginShow here) - its texts
// with TRNG's PrintText service (50) and its pictures with DrawSprite2D (47).
//
// THE SCRIPT SIDE
//   Customize 1        word 0 = how many category-5 records to look at (at most
//                      20), words 1..10 = the object slots whose items can be
//                      in the LIST at all.
//   Parameters cat. 4  one BAR SET, loaded by the flipeffect: id, set slot
//                      1..5, the category-6 (bar), -7 (texts) and -8 (pictures)
//                      records, the largest distance in sectors for the list
//                      (0 = any, IGNORE = no list), how many enemies the list
//                      shows, the first bar code, "the aimed enemy may be in
//                      the list too" (1), the COLOUR MODE (word 9: IGNORE =
//                      steps, 0 = gradient, 1 = pulse, 2 / 3 / 4 = blink below
//                      threshold 1 / 2 / 3) and three health thresholds in
//                      percent (words 10..12).
//   Parameters cat. 5  one per kind of enemy: the set's id, an object slot (or
//                      minus an NGLE id), the NG string of its name for the
//                      aimed text (3) and for the list (4), sprite slot and
//                      sprite for the aimed picture (5, 6) and the list (7, 8),
//                      five NGLE ids that are left out (9..13), a category-9
//                      record of sprites by health (14), and word 15: IGNORE
//                      = shown; anything else stops the set's sounds instead.
//   Parameters cat. 6  the bars. Words 1..10 the bar of the enemy Lara AIMS at
//                      (x, y, width, height in thousandths of 640 x 480, the
//                      background and the fill colour as R, G, B), 11..21 the
//                      LIST (x, y of the first bar, the step to the next one,
//                      width, height, background, fill), 22 a category-9 record
//                      (colours by health, and a sound).
//   Parameters cat. 7  the texts: 1..5 for the aimed enemy (x, y in thousandths
//                      of the screen, size, colour, kind), 6..11 for the list
//                      (x, y, step, size, colour, kind), 12 a category-9 record
//                      of colours by health. With the bar shown, x and y are
//                      measured from the bar.
//   Parameters cat. 8  the pictures: 1..5 aimed (x, y, width, height in
//                      thousandths of the screen, 1 = solid / 0 = additive),
//                      6..11 list (x, y, step, width, height, solid). Measured
//                      from the bar, else from the text, else from the screen.
//   Parameters cat. 9  per health band (below threshold 1 / 2 / 3): words 1..3
//                      for the aimed enemy and 4..6 for the list - background
//                      colours (ColorRGB ids) in a bar record, text colours in a
//                      text record, sprites in a picture record - 7..9 and
//                      10..12 the fill colours of the aimed bar and the list
//                      bars, 13 the bar's sound. In pulse and blink mode words
//                      3, 6, 9, 12 are the period in frames.
//   Flipeffect 604     Timer = the category-4 id, Extra 0 switches the set on,
//                      1 off; any other Extra only reloads the records.
//
// The text kinds: 0 the name, 1 "%d %%", 2 "%d/%d" (hit points / of), 3 "%d
// sectors", 4..7 two of these joined; 10 * kind uses the NG string itself as
// the format with kind's values.
//
// EVERY FRAME, per set that is on: when Lara aims at an enemy holding a weapon
// (TRNG condition 35, 1..6), the aimed bar, its texts and its pictures for the
// category-5 records of the set that match it; else that bar is hidden and its
// sound stopped. Then the list: the candidates nearest first, each position
// the nearest one that belongs to the set, is a living enemy with hit points
// left and is not shown yet (nor the aimed one, unless word 8 is 1), within
// the distance; its bar, text and picture.
//
// FOLLOWED NOT (none of it is reachable from an installed script):
//   * errors of the original, corrected: the aimed half compares exclusion
//     word 11 with word 10's item (0x10005aab, 0x1000866d, 0x1000986e) - here
//     with its own; a byte[5] array indexed by the record number (0x10005a09)
//     overwrites the pulse counters of sets 1..4 for records 6..20 - left out;
//     a negative selector also compares an index BEFORE the remap table - left
//     out; the list picture "from the screen" is converted to pixels twice
//     (0x1000d8f4) - once here; the list sprites by health read the copy of
//     category-5 word 14 that only the aimed pictures write (0x10020e7f) - the
//     record's own word here; a missing record (NULL pointer), a slot with no
//     hit points or a period of 0 (divisions by zero) crash the original - here
//     logged once and skipped, resp. no animation; a list longer than 5 and the
//     bar codes 19..22, whose rows are shorter, make the original write bars it
//     never set up - here no bar there.
//   * a size, colour or kind of text the original does not know leaves its
//     value from an earlier frame (stack garbage) - here the slot's last value,
//     no text for an unknown kind; logged once.
//   * the TRNG variables 0x74..0x7f (local longs 4..15, past TRNG's four and
//     not in its savegame) the plugin writes each bar's percentage to with
//     flipeffect 232 so that the bar reads it back: the value goes to the bar
//     directly; no script can name those variables through NG_Center.
//   * the gray screen (pause, inventory) and the plugin's title-menu state:
//     this pass is not run on the gray screen. (Flipeffects 592 / 594, which
//     stop the texts and pictures two frames after they run, are in since log
//     933 - AkyVMix03TextsStopped.)
//   * the original writes the aimed item into TRNG's selected item (savegame
//     memory field 2) wherever it looks the item up - followed, as a script can
//     see it; the picture loop's writes for records of OTHER sets (stale
//     copies, 0x10009959) are not.
//   * like the plugin's other pictures and texts, they are not drawn during a
//     flyby (the port's HUD pass is off there).
//
// Saved: the plugin saves its whole state (its Local block); here savegame
// chunk 0x8471 keeps what is not script data, and 0x8464 the five set ids as
// before (older saves).
//
// Secrets of Cleopatra's Tomb shows one bar of the list kind for the DEMIGOD2
// of its last level, at 160 / 940, 680 x 32 - nothing else of this is used by
// an installed game.

namespace {

const int32_t AKYVMIX03_BAR_SET_COUNT = 5;
const int32_t AKYVMIX03_BAR_LIST_LENGTH = 5;
const int32_t AKYVMIX03_BAR_CANDIDATES = 50;
const uint32_t AKYVMIX03_BAR_RECORD_WORDS = 26;
const int32_t AKYVMIX03_MAX_BAR_TEXTS = 64;
const int32_t AKYVMIX03_MAX_BAR_PICTURES = 64;
const uint16_t AKYVMIX03_NONE = 0xffff;

struct AkyVMix03BarRecord {
	uint32_t level = 0;
	uint16_t category = 0;
	uint16_t words[AKYVMIX03_BAR_RECORD_WORDS] = {};   // words[0] = id, 0xffff-padded
};

NGScriptTable<AkyVMix03BarRecord> akyvmix03_bar_records;

struct AkyVMix03BarCustomize {
	bool set = false;
	uint16_t words[11] = {};
};

T4PLevelTable<AkyVMix03BarCustomize> akyvmix03_bar_customize;

// One set slot, as the handler copies it (0x10001d8d) and the frame routine
// keeps it. The copies of categories 6..8 are only replaced when the set
// record names one, so a set re-armed with an IGNORE keeps the earlier look.
struct AkyVMix03BarSet {
	bool loaded;              // a set record has been copied into the slot
	bool on;                  // 0x100209f2
	bool reload;              // restored from a savegame: copy the records again
	bool old_save;            // from an older save (chunk 0x8464 only): load as the flipeffect would
	uint16_t set_words[13];   // category 4, words 6..12 their low byte
	uint16_t look[23];        // category 6
	uint16_t text[13];        // category 7
	uint16_t picture[12];     // category 8
	uint16_t look_id, text_id, picture_id;   // where the copies came from
	uint8_t barcode;          // 0x10020a01: the aimed bar, and where the list's start
	bool look_aimed, look_list, text_aimed, text_list, picture_aimed, picture_list;
	int16_t sound;            // category 9 word 13 (0x1002105f)
	bool sound_armed;         // 0x10021073: the pre-pass asks condition 85
	bool sound_playing;       // 0x10021069: its answer this frame
	bool sound_started;       // 0x100210e6: the plugin started the sound
	bool aimed_matched;       // 0x1002107d: a record of the set matched the aimed enemy
	int32_t counter[4];       // pulse / blink: aimed background, aimed fill, list background, list fill
	uint8_t phase[4];
	// Not the plugin's: the last value of what it keeps on the stack.
	uint8_t aimed_text_size, aimed_text_colour;
	uint8_t list_text_size[AKYVMIX03_BAR_LIST_LENGTH], list_text_colour[AKYVMIX03_BAR_LIST_LENGTH];
	int32_t list_text_y[AKYVMIX03_BAR_LIST_LENGTH], list_picture_y[AKYVMIX03_BAR_LIST_LENGTH];
};

AkyVMix03BarSet akyvmix03_sets[AKYVMIX03_BAR_SET_COUNT];

// Two bytes every 604 writes (log 1105): the set it named, minus 1
// (0x100208e7), and Customize word 0 capped at 20 (0x100208e8) - the number of
// category-5 records the frame code looks at. The frame code here asks the
// Customize record itself (AkyVMix03RecordCount, the same value once a set is
// on; an older save of the port has no latch); these are kept for TRNG's
// chunk 0x8046.
uint8_t akyvmix03_last_set = 0;
uint8_t akyvmix03_record_count_latch = 0;

// A bar's two colours as last written (the record keeps them when a mode
// writes none), by plugin bar id.
uint32_t akyvmix03_bar_fill[NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT];
uint32_t akyvmix03_bar_back[NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT];

// This frame's texts and pictures, drawn by the HUD pass.
struct AkyVMix03BarText {
	int32_t x, y;
	uint8_t size, colour;
	char text[160];
};
struct AkyVMix03BarPicture {
	int32_t x, y, width, height;
	int32_t slot, sprite;
	uint8_t opacity;
};
AkyVMix03BarText akyvmix03_bar_texts[AKYVMIX03_MAX_BAR_TEXTS];
int32_t akyvmix03_bar_text_count = 0;
AkyVMix03BarPicture akyvmix03_bar_pictures[AKYVMIX03_MAX_BAR_PICTURES];
int32_t akyvmix03_bar_picture_count = 0;

// A set's first bar code (11, 12, 15..22) picks where in these two rows its
// list starts (0x1000a11c): the list's bars and, in the original, the TRNG
// variables that carry their values (0x75..0x7c, 0x7e, 0x7f; 0x74 is the aimed
// bar's of code 11).
const uint8_t akyvmix03_bar_codes[10] = { 11, 12, 15, 16, 17, 18, 19, 20, 21, 22 };
const uint8_t akyvmix03_bar_ids[10] = { 12, 15, 16, 17, 18, 19, 20, 21, 22, 23 };

const AkyVMix03BarRecord* AkyVMix03FindBarRecord(uint16_t category, uint16_t id) {
	for (int32_t i = 0; i < akyvmix03_bar_records.Count(); i++) {
		const AkyVMix03BarRecord& record = akyvmix03_bar_records[i];
		if (record.category == category && record.words[0] == id && record.level == (uint32_t)gfCurrentLevel) {
			return &record;
		}
	}
	return NULL;
}

// The SDK's Get() with the id IGNORE takes the first record of the category.
const AkyVMix03BarRecord* AkyVMix03FindBarRecordOrFirst(uint16_t category, uint16_t id) {
	if (id != AKYVMIX03_NONE) {
		return AkyVMix03FindBarRecord(category, id);
	}
	for (int32_t i = 0; i < akyvmix03_bar_records.Count(); i++) {
		const AkyVMix03BarRecord& record = akyvmix03_bar_records[i];
		if (record.category == category && record.level == (uint32_t)gfCurrentLevel) {
			return &record;
		}
	}
	return NULL;
}

// "Record missing" is a crash in the original; here a line in the log, once
// per category and id.
const AkyVMix03BarRecord* AkyVMix03NeedBarRecord(uint16_t category, uint16_t id, const char* what) {
	const AkyVMix03BarRecord* record = AkyVMix03FindBarRecord(category, id);
	if (!record) {
		static uint32_t reported[64];
		static int32_t reported_count = 0;
		const uint32_t key = ((uint32_t)gfCurrentLevel << 24) | ((uint32_t)category << 16) | id;
		bool seen = false;
		for (int32_t i = 0; i < reported_count; i++) {
			seen = seen || reported[i] == key;
		}
		if (!seen) {
			if (reported_count < 64) {
				reported[reported_count++] = key;
			}
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 enemy bars: %s names Parameters record %u of category %u, which this level lacks",
			      what, (uint32_t)id, (uint32_t)category);
		}
	}
	return record;
}

void AkyVMix03ReportOnce(uint32_t key, const char* format, int32_t value) {
	static uint32_t reported[64];
	static int32_t reported_count = 0;
	for (int32_t i = 0; i < reported_count; i++) {
		if (reported[i] == key) {
			return;
		}
	}
	if (reported_count < 64) {
		reported[reported_count++] = key;
	}
	NGLog(NG_LOG_TYPE_ERROR, format, value);
}

bool AkyVMix03AllSet(const uint16_t* words, int32_t first, int32_t last) {
	for (int32_t i = first; i <= last; i++) {
		if (words[i] == AKYVMIX03_NONE) {
			return false;
		}
	}
	return true;
}

// The handler's copy of the set record and the three it names (0x10001d8d).
void AkyVMix03LoadSet(AkyVMix03BarSet& set, const AkyVMix03BarRecord* record) {
	set.loaded = true;
	for (int32_t i = 0; i < 13; i++) {
		set.set_words[i] = i >= 6 ? (uint16_t)(record->words[i] & 0xff) : record->words[i];
	}
	memset(set.counter, 0, sizeof(set.counter));
	memset(set.phase, 0, sizeof(set.phase));
	set.sound_started = false;

	// 1 and 2 give 11 and 12, anything from 3 up is taken plus 12 as a byte -
	// which makes IGNORE an 11; 0 leaves the code as it was (0x10001f28).
	const uint8_t code = (uint8_t)set.set_words[7];
	if (code == 1 || code == 2) {
		set.barcode = (uint8_t)(code + 10);
	} else if (code >= 3) {
		set.barcode = (uint8_t)(code + 12);
	}

	if (set.set_words[2] != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* look = AkyVMix03NeedBarRecord(6, set.set_words[2], "a bar set")) {
			memcpy(set.look, look->words, sizeof(set.look));
			set.look_id = set.set_words[2];
			set.look_aimed = AkyVMix03AllSet(set.look, 1, 10);
			set.look_list = AkyVMix03AllSet(set.look, 11, 21);
		}
	}
	if (set.set_words[3] != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* text = AkyVMix03NeedBarRecord(7, set.set_words[3], "a bar set")) {
			memcpy(set.text, text->words, sizeof(set.text));
			set.text_id = set.set_words[3];
			set.text_aimed = AkyVMix03AllSet(set.text, 1, 5);
			set.text_list = AkyVMix03AllSet(set.text, 6, 11);
		}
	}
	if (set.set_words[4] != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* picture = AkyVMix03NeedBarRecord(8, set.set_words[4], "a bar set")) {
			memcpy(set.picture, picture->words, sizeof(set.picture));
			set.picture_id = set.set_words[4];
			set.picture_aimed = AkyVMix03AllSet(set.picture, 1, 5);
			set.picture_list = AkyVMix03AllSet(set.picture, 6, 11);
		}
	}
}

// The thresholds part of the set record: all four IGNORE = no category-9 sound.
bool AkyVMix03SetHasModeOrThresholds(const AkyVMix03BarSet& set) {
	return set.set_words[9] != 0xff || set.set_words[10] != 0xff || set.set_words[11] != 0xff || set.set_words[12] != 0xff;
}

// A set restored from a savegame copies its records again once the level's
// records are there (the copies are script data).
void AkyVMix03Materialize(AkyVMix03BarSet& set) {
	if (!set.reload) {
		return;
	}
	set.reload = false;

	const uint16_t look_id = set.look_id, text_id = set.text_id, picture_id = set.picture_id;
	const AkyVMix03BarRecord* record = AkyVMix03FindBarRecord(4, set.set_words[0]);
	if (record) {
		for (int32_t i = 0; i < 13; i++) {
			set.set_words[i] = i >= 6 ? (uint16_t)(record->words[i] & 0xff) : record->words[i];
		}
	}
	if (const AkyVMix03BarRecord* look = look_id != AKYVMIX03_NONE ? AkyVMix03FindBarRecord(6, look_id) : NULL) {
		memcpy(set.look, look->words, sizeof(set.look));
		set.look_aimed = AkyVMix03AllSet(set.look, 1, 10);
		set.look_list = AkyVMix03AllSet(set.look, 11, 21);
	}
	if (const AkyVMix03BarRecord* text = text_id != AKYVMIX03_NONE ? AkyVMix03FindBarRecord(7, text_id) : NULL) {
		memcpy(set.text, text->words, sizeof(set.text));
		set.text_aimed = AkyVMix03AllSet(set.text, 1, 5);
		set.text_list = AkyVMix03AllSet(set.text, 6, 11);
	}
	if (const AkyVMix03BarRecord* picture = picture_id != AKYVMIX03_NONE ? AkyVMix03FindBarRecord(8, picture_id) : NULL) {
		memcpy(set.picture, picture->words, sizeof(set.picture));
		set.picture_aimed = AkyVMix03AllSet(set.picture, 1, 5);
		set.picture_list = AkyVMix03AllSet(set.picture, 6, 11);
	}
	// The off branch clears the six flags (0x100026fc..0x10002750).
	if (!set.on) {
		set.look_aimed = set.look_list = set.text_aimed = set.text_list = set.picture_aimed = set.picture_list = false;
	}
}

// Flipeffects 70 / 71 and 72 / 73 and condition 85, as the plugin calls them.
void AkyVMix03PlaySound(int16_t sound) {
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_SOUND: gc=%u play %d\n", (uint32_t)GlobalCounter, sound);
		fflush(stderr);
	}
	if (sound < 0x100) {
		NGPerformTRNGFlipEffect(PLAY_SOUND_FROM_FIRST_GROUP, (int16_t)(sound & 0xff), 0);
	} else {
		NGPerformTRNGFlipEffect(PLAY_SOUND_FROM_SECOND_GROUP, (int16_t)((sound - 0x100) & 0xff), 0);
	}
}

void AkyVMix03StopSound(int16_t sound) {
	if (sound < 0) {
		return;   // IGNORE: the original hands TRNG a -1
	}
	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_SOUND: gc=%u stop %d\n", (uint32_t)GlobalCounter, sound);
		fflush(stderr);
	}
	if (sound < 0x100) {
		NGPerformTRNGFlipEffect(STOP_SOUND_FROM_FIRST_GROUP, (int16_t)(sound & 0xff), 0);
	} else {
		NGPerformTRNGFlipEffect(STOP_SOUND_FROM_SECOND_GROUP, (int16_t)((sound - 0x100) & 0xff), 0);
	}
}

// "Play it unless it plays already" (0x10006709 and its copies).
void AkyVMix03StartSetSound(AkyVMix03BarSet& set) {
	if (set.sound != -1 && !SoundEffectIsPlaying(set.sound)) {
		set.sound_started = true;
		AkyVMix03PlaySound(set.sound);
	}
}

void AkyVMix03StopSetSound(AkyVMix03BarSet& set) {
	if (set.sound_started) {
		AkyVMix03StopSound(set.sound);
		set.sound_started = false;
	}
}

// The other sets' sounds that the pre-pass heard playing (0x10005d11; the
// order of the original's unrolled copies).
void AkyVMix03StopOtherSets(int32_t s) {
	static const int8_t order[AKYVMIX03_BAR_SET_COUNT][4] = {
		{ 1, 2, 3, 4 }, { 0, 2, 3, 4 }, { 1, 0, 3, 4 }, { 1, 2, 0, 4 }, { 1, 2, 3, 0 } };
	for (int32_t i = 0; i < 4; i++) {
		AkyVMix03BarSet& other = akyvmix03_sets[order[s][i]];
		if (other.sound_playing) {
			AkyVMix03StopSound(other.sound);
			other.sound_started = false;
		}
	}
}

// A ColorRGB id as TRNG's Get(GET_COLOR_RGB, id, 1) returns it: 0xRRGGBB, an
// id without a record black.
uint32_t AkyVMix03ColorRGB(int16_t id) {
	if (id < 0 || id >= MAX_NG_COLOR_RGB) {
		return 0;
	}
	const NG_COLOR_RGB& c = current_color_rgbs[id];
	return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | (uint32_t)c.b;
}

// Three record words as one colour - with additions, as the plugin packs them.
uint32_t AkyVMix03Pack(uint16_t r, uint16_t g, uint16_t b) {
	return (uint32_t)(((((int32_t)(int16_t)r << 8) + (int32_t)(int16_t)g) << 8) + (int32_t)(int16_t)b);
}

int32_t AkyVMix03Channel(uint32_t rgb, int32_t shift) {
	return (int32_t)((rgb >> shift) & 0xff);
}

// The health bands: the hit points against the set's thresholds, in percent
// of the slot's (signed, exact: hp * 100 >= full * threshold).
bool AkyVMix03AtLeast(int32_t hp, int32_t full, uint16_t threshold) {
	return hp * 100 >= full * (int32_t)(int8_t)(uint8_t)threshold;
}

// 0 = at or above threshold 1, 1..3 = below threshold 1 / 2 / 3; a threshold
// of IGNORE counts as reached (thresholds 2 and 3 only, as in the original).
int32_t AkyVMix03Band(const AkyVMix03BarSet& set, int32_t hp, int32_t full) {
	if (AkyVMix03AtLeast(hp, full, set.set_words[10])) {
		return 0;
	}
	if (set.set_words[11] == 0xff || AkyVMix03AtLeast(hp, full, set.set_words[11])) {
		return 1;
	}
	if (set.set_words[12] == 0xff || AkyVMix03AtLeast(hp, full, set.set_words[12])) {
		return 2;
	}
	return 3;
}

// The value of a band: its own word, else the band above it, else the default.
int32_t AkyVMix03BandValue(int32_t band, int16_t first, int16_t second, int16_t third, int32_t default_value) {
	const int16_t values[3] = { first, second, third };
	for (int32_t b = band; b >= 1; b--) {
		if (values[b - 1] != -1) {
			return values[b - 1];
		}
	}
	return default_value;
}

// Steps of colour: the band's ColorRGB, else the band's above, else the base.
uint32_t AkyVMix03StepColour(int32_t band, int16_t first, int16_t second, int16_t third, uint32_t base) {
	const int32_t id = AkyVMix03BandValue(band, first, second, third, -1);
	return id == -1 ? base : AkyVMix03ColorRGB((int16_t)id);
}

// The gradient (0x10007178): from the target colour at 0 hit points to the
// base at full, in hundredths. Returns false when no band holds the hit
// points (above full) - the colour stays as it was.
bool AkyVMix03Gradient(int32_t hp, int32_t full, uint32_t target, const uint16_t* base_words, uint32_t* out) {
	if ((uint16_t)full == (uint16_t)hp) {
		*out = AkyVMix03Pack(base_words[0], base_words[1], base_words[2]);
		return true;
	}
	const int32_t tr = AkyVMix03Channel(target, 16), tg = AkyVMix03Channel(target, 8), tb = AkyVMix03Channel(target, 0);
	const int32_t dr = (int16_t)((int16_t)base_words[0] - tr);
	const int32_t dg = (int16_t)((int16_t)base_words[1] - tg);
	const int32_t db = (int16_t)((int16_t)base_words[2] - tb);
	bool found = false;
	for (int32_t j = -99; j <= 0; j++) {
		const int32_t low = (j * full) / -100;
		const int32_t high = ((j - 1) * full) / -100;
		if (hp >= low && hp < high) {
			*out = (uint32_t)((((tr - dr * j / 100) << 8) + (tg - dg * j / 100)) << 8) + (uint32_t)(tb - db * j / 100);
			found = true;
		}
	}
	return found;
}

// The pulse (0x100074f5): from the base to the target and back, `period`
// frames each way; the counter moves on only when `tick`.
uint32_t AkyVMix03Pulse(int32_t& counter, uint8_t& phase, int32_t period, uint32_t target, const uint16_t* base_words, bool tick) {
	const int32_t base[3] = { (int16_t)base_words[0], (int16_t)base_words[1], (int16_t)base_words[2] };
	const int32_t goal[3] = { AkyVMix03Channel(target, 16), AkyVMix03Channel(target, 8), AkyVMix03Channel(target, 0) };
	uint32_t colour = AkyVMix03Pack(base_words[0], base_words[1], base_words[2]);
	if (period == 0) {
		AkyVMix03ReportOnce(0x604000u, "AkyVMix03 enemy bars: a pulse with a period of %d frames (a division by zero in the original)", period);
		return colour;
	}
	if (phase == 0) {
		int32_t v[3];
		for (int32_t c = 0; c < 3; c++) {
			v[c] = base[c] + (int32_t)(int16_t)(goal[c] - base[c]) * counter / period;
		}
		colour = (uint32_t)((v[0] << 16) + (v[1] << 8) + v[2]);
		if (counter < period && tick) {
			counter++;
		}
		if (counter == period) {
			counter = 0;
			phase = 1;
		}
	}
	if (phase == 1) {
		int32_t v[3];
		for (int32_t c = 0; c < 3; c++) {
			v[c] = goal[c] + (int32_t)(int16_t)(base[c] - goal[c]) * counter / period;
		}
		colour = (uint32_t)((v[0] << 16) + (v[1] << 8) + v[2]);
		if (counter < period && tick) {
			counter++;
		}
		if (counter == period) {
			counter = 0;
			phase = 0;
		}
	}
	return colour;
}

// The blink (0x10007be2): the first colour, then the second, `period` frames
// each (the first shows one frame less - the original's own order).
uint32_t AkyVMix03Blink(int32_t& counter, uint8_t& phase, int32_t period, int16_t first, int16_t second, bool tick) {
	uint32_t colour = 0;
	if (phase == 0) {
		colour = AkyVMix03ColorRGB(first);
		if (counter < period && tick) {
			counter++;
		}
		if (counter == period) {
			counter = 0;
			phase = 1;
		}
	}
	if (phase == 1) {
		colour = AkyVMix03ColorRGB(second);
		if (counter < period && tick) {
			counter++;
		}
		if (counter == period) {
			counter = 0;
			phase = 0;
		}
	}
	return colour;
}

// The distance between two points as the plugin measures it (0x1001a560):
// float, rounded half away from zero.
int32_t AkyVMix03Distance(const PHD_3DPOS& a, const PHD_3DPOS& b) {
	const double dx = (double)((float)a.x_pos - (float)b.x_pos);
	const double dy = (double)((float)a.y_pos - (float)b.y_pos);
	const double dz = (double)((float)a.z_pos - (float)b.z_pos);
	return AkyVMix03RoundedRoot(dx * dx + dy * dy + dz * dz);
}

// An NG string used as a printf format (text kinds 10..70): its integer
// conversions take the values in order; anything else is printed as written
// (in the original a %s or a conversion too many reads the stack).
void AkyVMix03FormatWith(char* out, size_t out_size, const char* format, const int32_t* values, int32_t value_count) {
	size_t used = 0;
	int32_t next = 0;
	for (const char* p = format; *p && used + 1 < out_size; p++) {
		if (*p != '%') {
			out[used++] = *p;
			continue;
		}
		if (p[1] == '%') {
			out[used++] = '%';
			p++;
			continue;
		}
		const char* q = p + 1;
		while (*q && strchr("-+ #0", *q)) q++;
		while (*q >= '0' && *q <= '9') q++;
		if (*q == '.') {
			q++;
			while (*q >= '0' && *q <= '9') q++;
		}
		while (*q && strchr("hlL", *q)) q++;
		if (*q && strchr("diuxXc", *q) && next < value_count && (size_t)(q - p) < 16) {
			char spec[20];
			size_t n = 0;
			for (const char* r = p; r < q && n < sizeof(spec) - 2; r++) {
				if (!strchr("hlL", *r)) spec[n++] = *r;
			}
			spec[n++] = *q;
			spec[n] = 0;
			const int written = snprintf(out + used, out_size - used, spec, values[next++]);
			if (written > 0) {
				used += (size_t)written < out_size - used ? (size_t)written : out_size - used - 1;
			}
			p = q;
		} else {
			out[used++] = *p;
		}
	}
	out[used] = 0;
}

// The text kinds (0x100082d1 and 0x1000c877). False for a kind the original
// does not know.
bool AkyVMix03FormatText(char* out, size_t out_size, int32_t kind, uint16_t name_string, int32_t hp, int32_t full, int32_t sectors) {
	const char* name = NGGetString((int16_t)(name_string | 0x8000));
	if (!name || !name[0]) {
		name = "STRING NOT FOUND";
	}
	const int32_t percent = full != 0 ? hp * 100 / full : 0;
	int32_t values[3];
	int32_t count = 0;
	switch (kind % 10 == 0 && kind >= 10 ? kind / 10 : kind) {
		case 0: count = 0; break;
		case 1: values[0] = percent; count = 1; break;
		case 2: values[0] = hp; values[1] = full; count = 2; break;
		case 3: values[0] = sectors; count = 1; break;
		case 4: values[0] = percent; values[1] = sectors; count = 2; break;
		case 5: values[0] = sectors; values[1] = percent; count = 2; break;
		case 6: values[0] = hp; values[1] = full; values[2] = sectors; count = 3; break;
		case 7: values[0] = sectors; values[1] = hp; values[2] = full; count = 3; break;
		default: return false;
	}
	if (kind > 7 && (kind % 10 != 0 || kind > 70)) {
		return false;
	}
	if (kind == 0 || kind >= 10) {
		AkyVMix03FormatWith(out, out_size, name, values, count);
		return true;
	}
	static const char* const formats[8] = { "", "%d %%", "%d/%d", "%d sectors", "%d %%, %d sectors", "%d sectors, %d %%",
	                                        "%d/%d, %d sectors", "%d sectors, %d/%d" };
	AkyVMix03FormatWith(out, out_size, formats[kind], values, count);
	return true;
}

// Size codes 1..4 (0x10008101): little-always, half, normal, double.
bool AkyVMix03TextSize(uint16_t code, uint8_t* size) {
	switch (code) {
		case 1: *size = 0x10; return true;
		case 2: *size = 0x03; return true;
		case 3: *size = 0x00; return true;
		case 4: *size = 0x0c; return true;
		default: return false;
	}
}

void AkyVMix03AddText(int32_t x, int32_t y, uint8_t size, uint8_t colour, const char* text) {
	if (akyvmix03_bar_text_count >= AKYVMIX03_MAX_BAR_TEXTS || !text[0]) {
		return;
	}
	AkyVMix03BarText& t = akyvmix03_bar_texts[akyvmix03_bar_text_count++];
	t.x = x;
	t.y = y;
	t.size = size;
	t.colour = colour;
	strncpy(t.text, text, sizeof(t.text) - 1);
	t.text[sizeof(t.text) - 1] = 0;
}

// TRNG's ConvertMicroUnits (service 42, TRNG 0x100222c0): thousandths of the
// screen to pixels, truncated; a rectangle whose x is -1 is left alone.
void AkyVMix03AddPicture(int32_t x, int32_t y, int32_t width, int32_t height, int32_t slot, int32_t sprite, uint16_t opacity) {
	if (akyvmix03_bar_picture_count >= AKYVMIX03_MAX_BAR_PICTURES) {
		return;
	}
	if (x != -1) {
		x = (int32_t)((float)phd_winwidth / 1000.0f * (float)x);
		y = (int32_t)((float)phd_winheight / 1000.0f * (float)y);
		width = (int32_t)((float)phd_winwidth / 1000.0f * (float)width);
		height = (int32_t)((float)phd_winheight / 1000.0f * (float)height);
	}
	AkyVMix03BarPicture& p = akyvmix03_bar_pictures[akyvmix03_bar_picture_count++];
	p.x = x;
	p.y = y;
	p.width = width;
	p.height = height;
	p.slot = slot;
	p.sprite = sprite;
	// 1 is solid, 0 additive (the plugin rewrites them to 0xff / 0xfe).
	p.opacity = opacity == 1 ? 0xff : opacity == 0 ? 0xfe : (uint8_t)opacity;
}

// Does a category-5 record take the item? (0x10005a30 and its copies.) A
// positive selector is an object slot, with five NGLE ids left out; a
// negative one minus an NGLE id. `selected` is set when the original writes
// the item into TRNG's selected item on the way.
bool AkyVMix03RecordTakes(const AkyVMix03BarRecord* record, int32_t item_index, bool* selected) {
	const int32_t selector = (int16_t)record->words[2];
	if (selector > 0) {
		for (int32_t i = 9; i <= 13; i++) {
			if (record->words[i] != AKYVMIX03_NONE && NGScriptItemIndex(record->words[i]) == item_index) {
				return false;
			}
		}
		if (selected) {
			*selected = true;
		}
		return items[item_index].object_number == selector;
	}
	if (selector < 0) {
		return NGScriptItemIndex(-selector) == item_index;
	}
	return false;
}

// Which category-5 record takes the item for the list, the last one that
// does (0x1000a432): a record that leaves the item out also keeps the later
// positive records from taking it. -1 = none.
int32_t AkyVMix03ListRecord(int32_t item_index, uint16_t set_id, int32_t record_count) {
	const ITEM_INFO* item = &items[item_index];
	bool left_out = false;
	int32_t taken = -1;

	for (int32_t r = 1; r <= record_count; r++) {
		const AkyVMix03BarRecord* member = AkyVMix03NeedBarRecord(5, (uint16_t)r, "Customize 1's record count");
		if (!member || member->words[1] != set_id) {
			continue;
		}

		const int32_t selector = (int16_t)member->words[2];
		if (selector > 0) {
			if (left_out) {
				continue;
			}
			for (int32_t i = 9; i <= 13; i++) {
				if (member->words[i] != AKYVMIX03_NONE && NGScriptItemIndex(member->words[i]) == item_index) {
					left_out = true;
				}
			}
			if (!left_out && item->object_number == selector) {
				taken = r;
			}
		} else if (selector < 0) {
			if (NGScriptItemIndex(-selector) == item_index) {
				taken = r;
			}
		}
	}

	return taken;
}

int32_t AkyVMix03RecordCount() {
	const AkyVMix03BarCustomize& customize = akyvmix03_bar_customize[gfCurrentLevel];
	if (!customize.set) {
		return 0;
	}
	const int32_t count = customize.words[0] & 0xff;
	return count > 20 ? 20 : count;
}

void AkyVMix03ShowBar(int32_t bar_id, int32_t x, int32_t y, int32_t width, int32_t height, int32_t percent) {
	if (bar_id < NG_PLUGIN_BAR_FIRST || bar_id >= NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) {
		return;
	}
	NGCustomBarPluginShow(bar_id, x, y, width, height, akyvmix03_bar_fill[bar_id], akyvmix03_bar_back[bar_id], percent);
}

void AkyVMix03SetBarColours(int32_t bar_id, uint32_t fill, uint32_t back) {
	if (bar_id >= NG_PLUGIN_BAR_FIRST && bar_id < NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) {
		akyvmix03_bar_fill[bar_id] = fill & 0xffffff;
		akyvmix03_bar_back[bar_id] = back & 0xffffff;
	}
}

uint32_t AkyVMix03BarFill(int32_t bar_id) {
	return (bar_id >= NG_PLUGIN_BAR_FIRST && bar_id < NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) ? akyvmix03_bar_fill[bar_id] : 0;
}

uint32_t AkyVMix03BarBack(int32_t bar_id) {
	return (bar_id >= NG_PLUGIN_BAR_FIRST && bar_id < NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) ? akyvmix03_bar_back[bar_id] : 0;
}

// The percent of a bar (0x10006545): one million over the slot's hit points,
// times the item's, over ten thousand - and exactly 100 when they are equal.
int32_t AkyVMix03Percent(int32_t hp, int32_t full) {
	const int32_t clamped = hp < 0 ? 0 : hp;
	int32_t percent = (int32_t)((uint32_t)(clamped * (1000000 / full)) / 10000u);
	if ((uint16_t)clamped == (uint16_t)full) {
		percent = 100;
	}
	return percent;
}

// The colours of the AIMED bar for one matching record (0x100065bd..0x10007e6b).
// Words: background base 5..7, fill base 8..10; category 9: background 1..3,
// fill 7..9. Starts and stops the set's sound as the mode says.
void AkyVMix03AimedBarColours(AkyVMix03BarSet& set, int32_t bar_id, int32_t hp, int32_t full) {
	int16_t a = -1, b = -1, c = -1, g = -1, h = -1, i = -1;
	set.sound = -1;
	if (set.look[22] != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* r9 = AkyVMix03NeedBarRecord(9, set.look[22], "a bar record")) {
			a = (int16_t)r9->words[1]; b = (int16_t)r9->words[2]; c = (int16_t)r9->words[3];
			g = (int16_t)r9->words[7]; h = (int16_t)r9->words[8]; i = (int16_t)r9->words[9];
			set.sound = (int16_t)r9->words[13];
		}
	}

	const uint32_t base_back = AkyVMix03Pack(set.look[5], set.look[6], set.look[7]);
	const uint32_t base_fill = AkyVMix03Pack(set.look[8], set.look[9], set.look[10]);
	uint32_t back = AkyVMix03BarBack(bar_id), fill = AkyVMix03BarFill(bar_id);

	if (set.look[22] == AKYVMIX03_NONE || (a == -1 && b == -1 && c == -1 && g == -1 && h == -1 && i == -1)) {
		AkyVMix03SetBarColours(bar_id, base_fill, base_back);
		return;
	}

	const int32_t clamped = hp < 0 ? 0 : hp;
	const uint8_t mode = (uint8_t)set.set_words[9];
	if (mode == 0xff) {
		AkyVMix03StartSetSound(set);
		const int32_t band = AkyVMix03Band(set, clamped, full);
		back = AkyVMix03StepColour(band, a, b, c, base_back);
		fill = AkyVMix03StepColour(band, g, h, i, base_fill);
	} else if (mode == 0) {
		AkyVMix03StartSetSound(set);
		if (a == -1) {
			back = base_back;
		} else {
			AkyVMix03Gradient(clamped, full, AkyVMix03ColorRGB(a), &set.look[5], &back);
		}
		if (g == -1) {
			fill = base_fill;
		} else {
			AkyVMix03Gradient(clamped, full, AkyVMix03ColorRGB(g), &set.look[8], &fill);
		}
	} else if (mode == 1) {
		AkyVMix03StartSetSound(set);
		back = AkyVMix03Pulse(set.counter[0], set.phase[0], c, AkyVMix03ColorRGB(b), &set.look[5], true);
		fill = AkyVMix03Pulse(set.counter[1], set.phase[1], i, AkyVMix03ColorRGB(h), &set.look[8], true);
	} else if (mode >= 2 && mode <= 4) {
		if (AkyVMix03AtLeast(clamped, full, set.set_words[8 + mode])) {
			back = base_back;
			fill = base_fill;
			AkyVMix03StopSetSound(set);
		} else {
			AkyVMix03StartSetSound(set);
			back = AkyVMix03Blink(set.counter[0], set.phase[0], c, a, b, true);
			fill = AkyVMix03Blink(set.counter[1], set.phase[1], i, g, h, true);
		}
	}
	// Any other mode writes nothing: the bar keeps its colours.
	AkyVMix03SetBarColours(bar_id, fill, back);
}

// The colours of a LIST bar (0x1000ac0b..0x1000c558). Words: background base
// 16..18, fill base 19..21; category 9: background 4..6, fill 10..12. No sound.
// The counters move once per set and frame (position 0), the blink's on the
// first position below its threshold.
void AkyVMix03ListBarColours(AkyVMix03BarSet& set, int32_t bar_id, int32_t k, int32_t hp, int32_t full, bool& below_seen) {
	int16_t a = -1, b = -1, c = -1, d = -1, e = -1, f = -1;
	if (set.look[22] != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* r9 = AkyVMix03NeedBarRecord(9, set.look[22], "a bar record")) {
			a = (int16_t)r9->words[4]; b = (int16_t)r9->words[5]; c = (int16_t)r9->words[6];
			d = (int16_t)r9->words[10]; e = (int16_t)r9->words[11]; f = (int16_t)r9->words[12];
		}
	}

	const uint32_t base_back = AkyVMix03Pack(set.look[16], set.look[17], set.look[18]);
	const uint32_t base_fill = AkyVMix03Pack(set.look[19], set.look[20], set.look[21]);
	uint32_t back = AkyVMix03BarBack(bar_id), fill = AkyVMix03BarFill(bar_id);

	if (set.look[22] == AKYVMIX03_NONE || (a == -1 && b == -1 && c == -1 && d == -1 && e == -1 && f == -1)) {
		AkyVMix03SetBarColours(bar_id, base_fill, base_back);
		return;
	}

	const int32_t clamped = hp < 0 ? 0 : hp;
	const uint8_t mode = (uint8_t)set.set_words[9];
	if (mode == 0xff) {
		const int32_t band = AkyVMix03Band(set, clamped, full);
		back = AkyVMix03StepColour(band, a, b, c, base_back);
		fill = AkyVMix03StepColour(band, d, e, f, base_fill);
	} else if (mode == 0) {
		if (a == -1) {
			back = base_back;
		} else {
			AkyVMix03Gradient(clamped, full, AkyVMix03ColorRGB(a), &set.look[16], &back);
		}
		if (d == -1) {
			fill = base_fill;
		} else {
			AkyVMix03Gradient(clamped, full, AkyVMix03ColorRGB(d), &set.look[19], &fill);
		}
	} else if (mode == 1) {
		back = AkyVMix03Pulse(set.counter[2], set.phase[2], c, AkyVMix03ColorRGB(b), &set.look[16], k == 0);
		fill = AkyVMix03Pulse(set.counter[3], set.phase[3], f, AkyVMix03ColorRGB(e), &set.look[19], k == 0);
	} else if (mode >= 2 && mode <= 4) {
		if (AkyVMix03AtLeast(clamped, full, set.set_words[8 + mode])) {
			back = base_back;
			fill = base_fill;
		} else {
			const bool tick = !below_seen;
			below_seen = true;
			back = AkyVMix03Blink(set.counter[2], set.phase[2], c, a, b, tick);
			fill = AkyVMix03Blink(set.counter[3], set.phase[3], f, d, e, tick);
		}
	}
	AkyVMix03SetBarColours(bar_id, fill, back);
}

// A text's colour (FC_ 1..8, which are tomb4's own text colours): a value
// outside them leaves the colour as it was (0x10008cc9).
void AkyVMix03SetTextColour(uint8_t& colour, int32_t value) {
	if (value >= 1 && value <= 8) {
		colour = (uint8_t)value;
	} else {
		AkyVMix03ReportOnce(0x604100u + ((uint32_t)value & 0xff), "AkyVMix03 enemy bars: text colour %d (1..8 exist)", value);
	}
}

// The text and sprite of a record by health: category-9 words first..first+2.
void AkyVMix03Band9(const AkyVMix03BarSet& set, uint16_t record_id, int32_t first_word, int32_t hp, int32_t full, int32_t default_value, int32_t* out) {
	int16_t v[3] = { -1, -1, -1 };
	if (record_id != AKYVMIX03_NONE) {
		if (const AkyVMix03BarRecord* r9 = AkyVMix03NeedBarRecord(9, record_id, "a text or picture record")) {
			for (int32_t i = 0; i < 3; i++) {
				v[i] = (int16_t)r9->words[first_word + i];
			}
		}
	}
	if (record_id == AKYVMIX03_NONE || (v[0] == -1 && v[1] == -1 && v[2] == -1)) {
		*out = default_value;
		return;
	}
	*out = AkyVMix03BandValue(AkyVMix03Band(set, hp, full), v[0], v[1], v[2], default_value);
}

// The aimed half of one set (0x100057b6..0x10009d98).
void AkyVMix03AimedEnemy(int32_t s, int32_t aimed, int32_t record_count) {
	AkyVMix03BarSet& set = akyvmix03_sets[s];
	const ITEM_INFO* target = &items[aimed];
	const int32_t bar_id = set.barcode;
	NGCustomBarPluginHide(bar_id);

	// The bar.
	const int32_t bar_x = (int16_t)set.look[1] * 640 / 1000;
	const int32_t bar_y = (int16_t)set.look[2] * 480 / 1000;
	if (set.look_aimed && record_count > 0) {
		const int32_t bar_w = (int16_t)set.look[3] * 640 / 1000;
		const int32_t bar_h = (int16_t)set.look[4] * 480 / 1000;
		bool shown = false;
		int32_t percent = 0;
		for (int32_t i = 0; i < record_count; i++) {
			const AkyVMix03BarRecord* record = AkyVMix03NeedBarRecord(5, (uint16_t)(i + 1), "Customize 1's record count");
			if (!record || record->words[1] != set.set_words[0]) {
				continue;
			}
			bool selected = false;
			const bool matched = AkyVMix03RecordTakes(record, aimed, &selected);
			if (selected) {
				ng_selected_item_index = aimed;
			}
			if (i == 0) {
				set.aimed_matched = false;
			}
			if (matched) {
				set.aimed_matched = true;
			}
			if (i == record_count - 1 && !set.aimed_matched) {
				AkyVMix03StopSetSound(set);
			}
			if (!matched) {
				continue;
			}

			// Word 15 not IGNORE: no bar from this record - it stops the
			// set's sound and the others'; two frames after flipeffect 592 /
			// 594 it plays the set's sound instead (0x10005cbb -> 0x100060ac).
			if ((record->words[15] & 0xff) != 0xff) {
				if (AkyVMix03TextsStopped()) {
					AkyVMix03StartSetSound(set);
				} else {
					AkyVMix03StopSetSound(set);
					AkyVMix03StopOtherSets(s);
				}
				continue;
			}
			AkyVMix03StopOtherSets(s);
			ng_selected_item_index = aimed;

			const int32_t full = objects[target->object_number].hit_points;
			if (full == 0) {
				AkyVMix03ReportOnce(0x604200u, "AkyVMix03 enemy bars: the aimed enemy's slot has %d hit points (a division by zero in the original)", full);
				continue;
			}
			percent = AkyVMix03Percent(target->hit_points, full);
			AkyVMix03AimedBarColours(set, bar_id, target->hit_points, full);
			shown = true;
		}
		if (shown) {
			AkyVMix03ShowBar(bar_id, bar_x, bar_y, bar_w, bar_h, percent);
			if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
				// Printed when it changes (or every frame in a mode that animates).
				static uint32_t last[AKYVMIX03_BAR_SET_COUNT][3];
				const uint32_t now[3] = { ((uint32_t)aimed << 8) | (uint32_t)percent, AkyVMix03BarFill(bar_id), AkyVMix03BarBack(bar_id) };
				if (memcmp(last[s], now, sizeof(now)) != 0 || GlobalCounter == 0) {
					memcpy(last[s], now, sizeof(now));
					fprintf(stderr, "AKYVMIX03_AIMED_BAR: gc=%u set %d item %d hp %d -> %d%%, bar %d at (%d,%d) %dx%d fill %06x back %06x sound %d%s\n",
					        (uint32_t)GlobalCounter, s + 1, aimed, target->hit_points, percent, bar_id, bar_x, bar_y, bar_w, bar_h,
					        AkyVMix03BarFill(bar_id), AkyVMix03BarBack(bar_id), set.sound, set.sound_started ? " (started)" : "");
					fflush(stderr);
				}
			}
		}
	}

	// The texts (0x10007ec8).
	int32_t text_x = 0, text_y = 0;
	if (set.text_aimed) {
		const int32_t width = phd_winwidth, height = phd_winheight;
		if (set.look_aimed) {
			text_x = (int16_t)set.text[1] * width / 1000 + bar_x * width / 640;
			text_y = (int16_t)set.text[2] * height / 1000 + bar_y * height / 480;
		} else {
			text_x = (int16_t)set.text[1] * width / 1000;
			text_y = (int16_t)set.text[2] * height / 1000;
		}
		text_x = (int16_t)text_x;
		text_y = (int16_t)text_y;

		const int32_t full = objects[target->object_number].hit_points;
		const int32_t hp = target->hit_points < 0 ? 0 : target->hit_points;
		if (!AkyVMix03TextSize(set.text[3], &set.aimed_text_size)) {
			AkyVMix03ReportOnce(0x604300u + (set.text[3] & 0xff), "AkyVMix03 enemy bars: text size %d (1..4 exist)", (int16_t)set.text[3]);
		}
		for (int32_t i = 0; i < record_count; i++) {
			const AkyVMix03BarRecord* record = AkyVMix03NeedBarRecord(5, (uint16_t)(i + 1), "Customize 1's record count");
			if (!record || record->words[1] != set.set_words[0]) {
				continue;
			}
			bool selected = false;
			const bool matched = AkyVMix03RecordTakes(record, aimed, &selected);
			if (selected) {
				ng_selected_item_index = aimed;
			}
			if (!matched || (record->words[15] & 0xff) != 0xff || AkyVMix03TextsStopped()) {
				continue;
			}
			ng_selected_item_index = aimed;
			if (full == 0) {
				AkyVMix03ReportOnce(0x604200u, "AkyVMix03 enemy bars: the aimed enemy's slot has %d hit points (a division by zero in the original)", full);
				continue;
			}

			const int32_t sectors = AkyVMix03Distance(lara_item->pos, target->pos) / 1024;
			char text[160];
			if (!AkyVMix03FormatText(text, sizeof(text), (int16_t)set.text[5], record->words[3], hp, full, sectors)) {
				AkyVMix03ReportOnce(0x604400u + (set.text[5] & 0xff), "AkyVMix03 enemy bars: text kind %d (0..7, 10..70 exist)", (int16_t)set.text[5]);
				continue;
			}
			int32_t colour = 0;
			AkyVMix03Band9(set, set.text[12], 1, target->hit_points, full, (int16_t)set.text[4], &colour);
			AkyVMix03SetTextColour(set.aimed_text_colour, colour);
			AkyVMix03AddText(text_x, text_y, set.aimed_text_size, set.aimed_text_colour, text);
		}
	}

	// The pictures (0x10009511).
	if (set.picture_aimed) {
		int32_t x, y;
		if (set.look_aimed) {
			x = bar_x * 1000 / 640 + (int16_t)set.picture[1];
			y = bar_y * 1000 / 480 + (int16_t)set.picture[2];
		} else if (set.text_aimed) {
			x = (int32_t)(uint16_t)text_x * 1000 / phd_winwidth + (int16_t)set.picture[1];
			y = (int32_t)(uint16_t)text_y * 1000 / phd_winheight + (int16_t)set.picture[2];
		} else {
			x = (int16_t)set.picture[1];
			y = (int16_t)set.picture[2];
		}
		const int32_t full = objects[target->object_number].hit_points;
		for (int32_t i = 0; i < record_count; i++) {
			const AkyVMix03BarRecord* record = AkyVMix03NeedBarRecord(5, (uint16_t)(i + 1), "Customize 1's record count");
			if (!record || record->words[1] != set.set_words[0]) {
				continue;
			}
			bool selected = false;
			const bool matched = AkyVMix03RecordTakes(record, aimed, &selected);
			if (selected) {
				ng_selected_item_index = aimed;
			}
			if (!matched || (record->words[15] & 0xff) != 0xff || AkyVMix03TextsStopped()) {
				continue;
			}
			ng_selected_item_index = aimed;
			int32_t sprite = 0;
			AkyVMix03Band9(set, record->words[14], 1, target->hit_points, full, (int16_t)record->words[6], &sprite);
			AkyVMix03AddPicture(x, y, (int16_t)set.picture[3], (int16_t)set.picture[4], (int16_t)record->words[5], sprite, set.picture[5]);
		}
	}
}

} // namespace

bool NGAkyVMix03RegisterBarCustomize(uint32_t level, const uint16_t* words, uint32_t word_count) {
	if (level >= MAX_NG_LEVELS) {
		return false;
	}

	AkyVMix03BarCustomize& customize = akyvmix03_bar_customize[level];
	customize.set = true;
	for (uint32_t i = 0; i < 11; i++) {
		customize.words[i] = i < word_count ? words[i] : 0xffff;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_BAR_CUST: level=%u records=%u slots=[%d %d %d %d %d ...]\n", level, (uint32_t)(customize.words[0] & 0xff),
		        (int32_t)(int16_t)customize.words[1], (int32_t)(int16_t)customize.words[2], (int32_t)(int16_t)customize.words[3],
		        (int32_t)(int16_t)customize.words[4], (int32_t)(int16_t)customize.words[5]);
		fflush(stderr);
	}
	return true;
}

// Categories 4..10. 4..9 are flipeffect 604's; 10 belongs to the plugin's
// flipeffect 605 (TRNG's own bars recoloured), which the port does not have -
// the caller's "not supported" line stays for it.
bool NGAkyVMix03RegisterBarRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count) {
	if (param_category < 4 || param_category > 10 || word_count < 1) {
		return false;
	}


	AkyVMix03BarRecord& record = akyvmix03_bar_records.Add();
	record.level = level;
	record.category = (uint16_t)param_category;
	for (uint32_t i = 0; i < AKYVMIX03_BAR_RECORD_WORDS; i++) {
		record.words[i] = i < word_count ? words[i] : 0xffff;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_BAR_DEF: level=%u category=%u id=%u words=%u\n", level, param_category, (uint32_t)words[0], word_count);
		fflush(stderr);
	}
	return param_category <= 9;
}

// The plugin zeroes its whole Local block at each level load (0x100016c0).
void NGAkyVMix03ResetEnemyBars() {
	memset(akyvmix03_sets, 0, sizeof(akyvmix03_sets));
	for (int32_t s = 0; s < AKYVMIX03_BAR_SET_COUNT; s++) {
		akyvmix03_sets[s].set_words[0] = 0;
		akyvmix03_sets[s].look_id = akyvmix03_sets[s].text_id = akyvmix03_sets[s].picture_id = AKYVMIX03_NONE;
		akyvmix03_sets[s].sound = 0;
	}
	akyvmix03_last_set = 0;
	akyvmix03_record_count_latch = 0;
	memset(akyvmix03_bar_fill, 0, sizeof(akyvmix03_bar_fill));
	memset(akyvmix03_bar_back, 0, sizeof(akyvmix03_bar_back));
	akyvmix03_bar_text_count = 0;
	akyvmix03_bar_picture_count = 0;
	// Flipeffects 592 / 594's flags and counts (cbInitLevel 0x100011ab).
	memset(akyvmix03_stop_armed, 0, sizeof(akyvmix03_stop_armed));
	memset(akyvmix03_stop_frames, 0, sizeof(akyvmix03_stop_frames));
}

// Savegame chunk 0x8464 (older saves): the category-4 record of each set that
// is on, 0 = off.
uint16_t NGAkyVMix03GetEnemyBarSet(int32_t set) {
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return 0;
	}
	const AkyVMix03BarSet& slot = akyvmix03_sets[set];
	return slot.on && slot.loaded ? slot.set_words[0] : 0;
}

void NGAkyVMix03SetEnemyBarSet(int32_t set, uint16_t record_id) {
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT || record_id == 0) {
		return;
	}
	AkyVMix03BarSet& slot = akyvmix03_sets[set];
	slot.loaded = true;
	slot.on = true;
	slot.reload = true;
	slot.set_words[0] = record_id;
	// The look and the rest come from the set record itself (an older save
	// knows nothing else).
	slot.look_id = slot.text_id = slot.picture_id = AKYVMIX03_NONE;
	slot.barcode = 0;
	slot.sound_armed = false;
	slot.old_save = true;
	// The 604 that armed it latched these (log 1105); an older save has neither.
	akyvmix03_last_set = (uint8_t)set;
	akyvmix03_record_count_latch = (uint8_t)AkyVMix03RecordCount();
}

// Savegame chunk 0x8471: per set NG_AKYVMIX03_BAR_SAVE_WORDS words.
void NGAkyVMix03GetEnemyBarState(int32_t set, uint16_t* out) {
	memset(out, 0, NG_AKYVMIX03_BAR_SAVE_WORDS * sizeof(uint16_t));
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return;
	}
	AkyVMix03BarSet& slot = akyvmix03_sets[set];
	AkyVMix03Materialize(slot);
	uint16_t flags = 0;
	flags |= slot.loaded ? 0x01 : 0;
	flags |= slot.on ? 0x02 : 0;
	flags |= slot.sound_armed ? 0x04 : 0;
	flags |= slot.sound_playing ? 0x08 : 0;
	flags |= slot.sound_started ? 0x10 : 0;
	flags |= slot.aimed_matched ? 0x20 : 0;
	for (int32_t i = 0; i < 4; i++) {
		flags |= (uint16_t)((slot.phase[i] & 1) << (8 + i));
	}
	out[0] = flags;
	out[1] = slot.set_words[0];
	out[2] = slot.look_id;
	out[3] = slot.text_id;
	out[4] = slot.picture_id;
	out[5] = slot.barcode;
	out[6] = (uint16_t)slot.sound;
	for (int32_t i = 0; i < 4; i++) {
		out[7 + i] = (uint16_t)(slot.counter[i] < 0 ? 0 : slot.counter[i] > 0xffff ? 0xffff : slot.counter[i]);
	}
}

bool NGAkyVMix03EnemyBarStateIsDefault(int32_t set) {
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return true;
	}
	const AkyVMix03BarSet& slot = akyvmix03_sets[set];
	return !slot.loaded && !slot.sound_armed && !slot.sound_started;
}

void NGAkyVMix03SetEnemyBarState(int32_t set, const uint16_t* in) {
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return;
	}
	AkyVMix03BarSet& slot = akyvmix03_sets[set];
	memset(&slot, 0, sizeof(slot));
	slot.loaded = (in[0] & 0x01) != 0;
	slot.on = (in[0] & 0x02) != 0;
	slot.sound_armed = (in[0] & 0x04) != 0;
	slot.sound_playing = (in[0] & 0x08) != 0;
	slot.sound_started = (in[0] & 0x10) != 0;
	slot.aimed_matched = (in[0] & 0x20) != 0;
	for (int32_t i = 0; i < 4; i++) {
		slot.phase[i] = (uint8_t)((in[0] >> (8 + i)) & 1);
		slot.counter[i] = in[7 + i];
	}
	slot.set_words[0] = in[1];
	slot.look_id = in[2];
	slot.text_id = in[3];
	slot.picture_id = in[4];
	slot.barcode = (uint8_t)in[5];
	slot.sound = (int16_t)in[6];
	slot.reload = slot.loaded;
	if (slot.loaded) {
		// The 604 that loaded it latched these (log 1105); chunk 0x8471 has neither.
		akyvmix03_last_set = (uint8_t)set;
		akyvmix03_record_count_latch = (uint8_t)AkyVMix03RecordCount();
	}
}

// TRNG's chunk 0x8046 (log 1105): the set as the plugin's Local block has it.
void NGAkyVMix03GetEnemyBarCopy(int32_t set, AkyVMix03BarSetCopy* out) {
	memset(out, 0, sizeof(*out));
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return;
	}
	AkyVMix03BarSet& slot = akyvmix03_sets[set];
	AkyVMix03Materialize(slot);   // a set from an older save of the port: its copies first
	memcpy(out->set_words, slot.set_words, sizeof(out->set_words));
	memcpy(out->look, slot.look, sizeof(out->look));
	memcpy(out->text, slot.text, sizeof(out->text));
	memcpy(out->picture, slot.picture, sizeof(out->picture));
	out->on = slot.on;
	out->look_aimed = slot.look_aimed;
	out->look_list = slot.look_list;
	out->text_aimed = slot.text_aimed;
	out->text_list = slot.text_list;
	out->picture_aimed = slot.picture_aimed;
	out->picture_list = slot.picture_list;
	out->barcode = slot.barcode;
	out->sound = slot.sound;
	out->sound_playing = slot.sound_playing;
	out->sound_armed = slot.sound_armed;
	out->sound_started = slot.sound_started;
	out->aimed_matched = slot.aimed_matched;
	memcpy(out->counter, slot.counter, sizeof(out->counter));
	memcpy(out->phase, slot.phase, sizeof(out->phase));
}

void NGAkyVMix03SetEnemyBarCopy(int32_t set, const AkyVMix03BarSetCopy* in) {
	if (set < 0 || set >= AKYVMIX03_BAR_SET_COUNT) {
		return;
	}
	AkyVMix03BarSet& slot = akyvmix03_sets[set];
	memset(&slot, 0, sizeof(slot));
	memcpy(slot.set_words, in->set_words, sizeof(slot.set_words));
	memcpy(slot.look, in->look, sizeof(slot.look));
	memcpy(slot.text, in->text, sizeof(slot.text));
	memcpy(slot.picture, in->picture, sizeof(slot.picture));
	// No flag of the plugin's says "loaded": a set no 604 has named is all zero.
	slot.loaded = in->set_words[0] != 0 || in->on;
	slot.on = in->on;
	slot.look_aimed = in->look_aimed;
	slot.look_list = in->look_list;
	slot.text_aimed = in->text_aimed;
	slot.text_list = in->text_list;
	slot.picture_aimed = in->picture_aimed;
	slot.picture_list = in->picture_list;
	slot.barcode = in->barcode;
	slot.sound = in->sound;
	slot.sound_playing = in->sound_playing;
	slot.sound_armed = in->sound_armed;
	slot.sound_started = in->sound_started;
	slot.aimed_matched = in->aimed_matched;
	memcpy(slot.counter, in->counter, sizeof(slot.counter));
	memcpy(slot.phase, in->phase, sizeof(slot.phase));
	// Where the copies came from is not in the plugin's block; the set record's
	// last names stand in (only chunk 0x8471 and the logs use them).
	slot.look_id = slot.loaded ? in->set_words[2] : AKYVMIX03_NONE;
	slot.text_id = slot.loaded ? in->set_words[3] : AKYVMIX03_NONE;
	slot.picture_id = slot.loaded ? in->set_words[4] : AKYVMIX03_NONE;
	slot.reload = false;   // the copies are the save's
}

uint8_t NGAkyVMix03GetEnemyBarLastSet() {
	return akyvmix03_last_set;
}

uint8_t NGAkyVMix03GetEnemyBarRecordCount() {
	return akyvmix03_record_count_latch;
}

void NGAkyVMix03SetEnemyBarLatches(uint8_t last_set, uint8_t record_count) {
	akyvmix03_last_set = last_set;
	akyvmix03_record_count_latch = record_count;
}

static bool NGAkyVMix03EnemyBarFlipEffect(int16_t timer, int16_t extra) {
	const AkyVMix03BarRecord* record = AkyVMix03FindBarRecord(4, (uint16_t)timer);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flipeffect 604: no Parameters record %d of category 4 in this level", (int32_t)timer);
		return true;
	}

	const int32_t index = (int32_t)(uint8_t)((record->words[1] & 0xff) - 1);
	akyvmix03_last_set = (uint8_t)index;   // 0x100208e7, before anything else
	{
		// 0x10001f5e: Customize 1's word 0 when the level has one, at most 20.
		const AkyVMix03BarCustomize& customize = akyvmix03_bar_customize[gfCurrentLevel];
		if (customize.set)
			akyvmix03_record_count_latch = (uint8_t)customize.words[0];
		if (akyvmix03_record_count_latch > 20)
			akyvmix03_record_count_latch = 20;
	}
	if (index >= AKYVMIX03_BAR_SET_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flipeffect 604: record %d names bar set %u (1..%d exist)", (int32_t)timer,
		      (uint32_t)(record->words[1] & 0xff), AKYVMIX03_BAR_SET_COUNT);
		return true;
	}

	// Every Extra loads the records again (0x10001d8d..0x10002643).
	AkyVMix03BarSet& set = akyvmix03_sets[index];
	AkyVMix03Materialize(set);
	AkyVMix03LoadSet(set, record);

	if (extra == 0) {
		set.on = true;
		// The bar's sound: category 9 word 13 of the bar record, asked about
		// every frame from now on (0x10002668..0x100026de).
		if (set.set_words[2] != AKYVMIX03_NONE && AkyVMix03SetHasModeOrThresholds(set)) {
			const AkyVMix03BarRecord* r9 = AkyVMix03FindBarRecordOrFirst(9, set.look[22]);
			if (r9) {
				set.sound = (int16_t)r9->words[13];
			} else {
				AkyVMix03NeedBarRecord(9, set.look[22], "a bar record");
				set.sound = -1;
			}
			set.sound_armed = true;
		}
	} else if (extra == 1) {
		// 0x100026eb: off, its texts and pictures too, every bar of the plugin
		// hidden (the sets still on show theirs again in the next frame), and
		// the sound stopped whether the plugin started it or not.
		set.on = false;
		set.look_aimed = set.look_list = set.text_aimed = set.text_list = set.picture_aimed = set.picture_list = false;
		NGCustomBarPluginHide(set.barcode);
		for (int32_t i = 0; i < 10; i++) {
			NGCustomBarPluginHide(akyvmix03_bar_ids[i]);
		}
		if (set.set_words[2] != AKYVMIX03_NONE && AkyVMix03SetHasModeOrThresholds(set)) {
			const AkyVMix03BarRecord* r9 = AkyVMix03FindBarRecordOrFirst(9, set.look[22]);
			set.sound = r9 ? (int16_t)r9->words[13] : -1;
			AkyVMix03StopSound(set.sound);
		}
		set.sound_started = false;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		fprintf(stderr, "AKYVMIX03_FLIP604: gc=%u record %d, bar set %d %s (aimed bar%s, list%s, texts %d/%d, pictures %d/%d, mode %d, sound %d)\n",
		        (uint32_t)GlobalCounter, (int32_t)timer, index + 1,
		        extra == 0 ? "on" : extra == 1 ? "off" : "reloaded", set.look_aimed ? "" : " off", set.look_list ? "" : " off",
		        set.text_aimed, set.text_list, set.picture_aimed, set.picture_list, (int32_t)(uint8_t)set.set_words[9], set.sound);
		fflush(stderr);
	}
	return true;
}

extern bool NGIsCreatureActive(int16_t item_num); // trng_condition.cpp: TRNG condition 14, (E) 2

// T4P_DEBUG_AKYVMIX03_RECORDS="<category>:<w0>,<w1>,...;..." adds (or
// replaces) Parameters records of this level at its first frame, "C" being
// Customize 1 - records no installed script has, to run what they drive.
// T4P_DEBUG_AKYVMIX03_BARS="<record>[,<record>...]" then switches these bar
// sets on, as flipeffect 604 with Extra 0 would.
static void AkyVMix03DebugForceSets() {
	static int32_t forced_level = -1;
	const char* spec = T4P_GETENV("T4P_DEBUG_AKYVMIX03_BARS");
	const char* records = T4P_GETENV("T4P_DEBUG_AKYVMIX03_RECORDS");
	if ((!spec && !records) || forced_level == gfCurrentLevel) {
		return;
	}
	forced_level = gfCurrentLevel;
	if (records) {
		char all[1024];
		strncpy(all, records, sizeof(all) - 1);
		all[sizeof(all) - 1] = 0;
		char* save_entry = NULL;
		for (char* entry = strtok_r(all, ";", &save_entry); entry; entry = strtok_r(NULL, ";", &save_entry)) {
			char* colon = strchr(entry, ':');
			if (!colon) {
				continue;
			}
			*colon = 0;
			uint16_t words[AKYVMIX03_BAR_RECORD_WORDS];
			uint32_t count = 0;
			char* save_word = NULL;
			for (char* w = strtok_r(colon + 1, ",", &save_word); w && count < AKYVMIX03_BAR_RECORD_WORDS; w = strtok_r(NULL, ",", &save_word)) {
				words[count++] = (uint16_t)atoi(w);
			}
			if (count == 0) {
				continue;
			}
			if (entry[0] == 'C') {
				NGAkyVMix03RegisterBarCustomize((uint32_t)gfCurrentLevel, words, count);
				continue;
			}
			const uint16_t category = (uint16_t)atoi(entry);
			AkyVMix03BarRecord* existing = NULL;
			for (int32_t i = 0; i < akyvmix03_bar_records.Count(); i++) {
				AkyVMix03BarRecord& r = akyvmix03_bar_records[i];
				if (r.category == category && r.words[0] == words[0] && r.level == (uint32_t)gfCurrentLevel) {
					existing = &r;
				}
			}
			if (existing) {
				for (uint32_t i = 0; i < AKYVMIX03_BAR_RECORD_WORDS; i++) {
					existing->words[i] = i < count ? words[i] : 0xffff;
				}
			} else {
				NGAkyVMix03RegisterBarRecord((uint32_t)gfCurrentLevel, category, words, count);
			}
			fprintf(stderr, "AKYVMIX03_DEBUG_RECORD: level %d category %u id %u, %u words\n", gfCurrentLevel, (uint32_t)category,
			        (uint32_t)words[0], count);
			fflush(stderr);
		}
	}
	if (!spec) {
		return;
	}
	char copy[64];
	strncpy(copy, spec, sizeof(copy) - 1);
	copy[sizeof(copy) - 1] = 0;
	for (char* token = strtok(copy, ","); token; token = strtok(NULL, ",")) {
		NGAkyVMix03EnemyBarFlipEffect((int16_t)atoi(token), 0);
	}
}

// T4P_DEBUG_AKYVMIX03_FLIP604="<GlobalCounter>:<record>,<extra>;..." performs
// flipeffect 604 at those frames (on, off, reload).
static void AkyVMix03DebugFlips() {
	const char* spec = T4P_GETENV("T4P_DEBUG_AKYVMIX03_FLIP604");
	if (!spec) {
		return;
	}
	for (const char* p = spec; p && *p; ) {
		int32_t gc = 0, record = 0, extra = 0;
		if (sscanf(p, "%d:%d,%d", &gc, &record, &extra) == 3 && (uint32_t)gc == (uint32_t)GlobalCounter) {
			NGAkyVMix03EnemyBarFlipEffect((int16_t)record, (int16_t)extra);
		}
		p = strchr(p, ';');
		if (p) {
			p++;
		}
	}
}

void NGAkyVMix03UpdateEnemyBars() {
	akyvmix03_bar_text_count = 0;
	akyvmix03_bar_picture_count = 0;
	AkyVMix03CountStopFrames();
	if (gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS || !lara_item) {
		return;
	}
	AkyVMix03DebugForceSets();
	AkyVMix03DebugFlips();

	bool any = false;
	for (int32_t s = 0; s < AKYVMIX03_BAR_SET_COUNT; s++) {
		AkyVMix03BarSet& set = akyvmix03_sets[s];
		AkyVMix03Materialize(set);
		if (set.old_save) {
			// A set from an older save: as the flipeffect switched it on.
			set.old_save = false;
			const AkyVMix03BarRecord* record = AkyVMix03FindBarRecord(4, set.set_words[0]);
			if (record) {
				AkyVMix03LoadSet(set, record);
			} else {
				set.on = false;
			}
		}
		any = any || set.on || set.sound_armed;
	}
	if (!any) {
		return;
	}

	// The pre-pass (0x10005606): is each armed set's sound playing?
	for (int32_t s = 0; s < AKYVMIX03_BAR_SET_COUNT; s++) {
		AkyVMix03BarSet& set = akyvmix03_sets[s];
		if (set.sound_armed) {
			set.sound_playing = set.sound >= 0 && SoundEffectIsPlaying(set.sound);
		}
	}

	// The candidates (CB_CYCLE_BEGIN, 0x10004d9d): every item of the slots
	// Customize 1 lists, with its distance from Lara, nearest first.
	const AkyVMix03BarCustomize& customize = akyvmix03_bar_customize[gfCurrentLevel];
	int32_t candidate_item[AKYVMIX03_BAR_CANDIDATES];
	int32_t candidate_distance[AKYVMIX03_BAR_CANDIDATES];
	int32_t candidates = 0;
	const int32_t record_count = AkyVMix03RecordCount();

	if (customize.set) {
		for (int32_t i = 1; i <= 10; i++) {
			if (customize.words[i] == 0xffff) {
				continue;
			}
			for (int32_t item_index = 0; item_index < level_items && candidates < AKYVMIX03_BAR_CANDIDATES; item_index++) {
				const ITEM_INFO* item = &items[item_index];
				if (item->object_number != (int16_t)customize.words[i]) {
					continue;
				}
				candidate_item[candidates] = item_index;
				candidate_distance[candidates] = AkyVMix03Distance(lara_item->pos, item->pos);
				candidates++;
			}
		}
	}

	for (int32_t i = 0; i + 1 < candidates; i++) {
		int32_t nearest = i;
		for (int32_t j = i + 1; j < candidates; j++) {
			if (candidate_distance[j] < candidate_distance[nearest]) {
				nearest = j;
			}
		}
		if (nearest != i) {
			const int32_t item = candidate_item[i], distance = candidate_distance[i];
			candidate_item[i] = candidate_item[nearest];
			candidate_distance[i] = candidate_distance[nearest];
			candidate_item[nearest] = item;
			candidate_distance[nearest] = distance;
		}
	}

	// The enemy Lara aims at, while she holds a weapon (TRNG condition 35
	// with 1..6).
	int32_t aimed_item = -1;
	if (lara.target) {
		for (int32_t weapon = 1; weapon <= 6 && aimed_item < 0; weapon++) {
			if (NGIsLaraHolding(weapon)) {
				aimed_item = (int32_t)(lara.target - items);
			}
		}
		if (aimed_item < 0 || aimed_item >= level_items) {
			aimed_item = -1;
		}
	}

	const int32_t width = phd_winwidth, height = phd_winheight;

	for (int32_t s = 0; s < AKYVMIX03_BAR_SET_COUNT; s++) {
		AkyVMix03BarSet& set = akyvmix03_sets[s];
		if (!set.on) {
			continue;
		}

		if (aimed_item >= 0) {
			AkyVMix03AimedEnemy(s, aimed_item, record_count);
		} else {
			// 0x10009de1: no aimed bar, and its sound stopped.
			NGCustomBarPluginHide(set.barcode);
			AkyVMix03StopSetSound(set);
		}

		// The list (0x10009e39).
		if (set.set_words[5] == AKYVMIX03_NONE || (set.set_words[6] & 0xff) == 0xff) {
			continue;
		}
		int32_t first = -1;
		for (int32_t i = 0; i < 10; i++) {
			if (akyvmix03_bar_codes[i] == set.barcode) {
				first = i;
			}
		}
		const int32_t max_sectors = (int16_t)set.set_words[5];
		int32_t list_length = (int8_t)(set.set_words[6] & 0xff);
		if (list_length > AKYVMIX03_BAR_LIST_LENGTH) {
			list_length = AKYVMIX03_BAR_LIST_LENGTH;
		}
		const bool with_aimed = (set.set_words[8] & 0xff) == 1;

		int32_t shown[AKYVMIX03_BAR_LIST_LENGTH];
		int32_t previous_bar_y = 0;
		bool below_seen = false;

		for (int32_t k = 0; k < list_length; k++) {
			const int32_t bar_id = (first >= 0 && first + k < 10) ? akyvmix03_bar_ids[first + k] : -1;
			int32_t item_index = -1;
			int32_t distance = 0;
			int32_t record_number = -1;

			for (int32_t c = 0; c < candidates && item_index < 0; c++) {
				const int32_t candidate = candidate_item[c];
				const int32_t r = AkyVMix03ListRecord(candidate, set.set_words[0], record_count);
				if (r < 0) {
					continue;
				}
				if (!NGIsCreatureActive((int16_t)candidate) || items[candidate].hit_points <= 0) {
					continue;
				}

				bool already = false;
				for (int32_t j = 0; j < k; j++) {
					already = already || shown[j] == candidate;
				}
				if (already || (!with_aimed && candidate == aimed_item)) {
					continue;
				}

				item_index = candidate;
				distance = candidate_distance[c];
				record_number = r;
			}

			shown[k] = item_index;

			// No enemy, too far: the bar hidden, and no text or picture. (A
			// position past its bar code's row has no bar here; the original
			// writes one it never set up.)
			const bool in_range = max_sectors <= 0 || distance <= (max_sectors << 10);
			if (bar_id >= 0) {
				NGCustomBarPluginHide(bar_id);
			}
			if (item_index < 0 || !in_range) {
				continue;
			}

			const ITEM_INFO* item = &items[item_index];
			const int32_t full = objects[item->object_number].hit_points;
			const AkyVMix03BarRecord* member = AkyVMix03FindBarRecord(5, (uint16_t)record_number);

			// The bar.
			int32_t bar_x = 0, bar_y = 0;
			if (set.look_list) {
				bar_x = (int16_t)set.look[11] * 640 / 1000;
				const int32_t bar_w = (int16_t)set.look[14] * 640 / 1000;
				const int32_t bar_h = (int16_t)set.look[15] * 480 / 1000;
				if (k == 0) {
					bar_y = (int16_t)set.look[12] * 480 / 1000;
				} else {
					bar_y = (int16_t)set.look[13] * 480 / 1000 + previous_bar_y;
				}
				previous_bar_y = bar_y;

				if (full == 0) {
					AkyVMix03ReportOnce(0x604200u, "AkyVMix03 enemy bars: a listed enemy's slot has %d hit points (a division by zero in the original)", full);
				} else if (bar_id >= 0) {
					const int32_t percent = AkyVMix03Percent(item->hit_points, full);
					AkyVMix03ListBarColours(set, bar_id, k, item->hit_points, full, below_seen);
					AkyVMix03ShowBar(bar_id, bar_x, bar_y, bar_w, bar_h, percent);

					if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
						static int32_t last[AKYVMIX03_BAR_SET_COUNT * AKYVMIX03_BAR_LIST_LENGTH];
						const int32_t packed = (item_index << 8) | percent;
						if (last[s * AKYVMIX03_BAR_LIST_LENGTH + k] != packed + 1 || (uint8_t)set.set_words[9] != 0xff) {
							last[s * AKYVMIX03_BAR_LIST_LENGTH + k] = packed + 1;
							fprintf(stderr, "AKYVMIX03_BAR: gc=%u set %d position %d: item %d hp %d of %d -> %d%%, bar %d at (%d,%d) %dx%d colours %06x / %06x\n",
							        (uint32_t)GlobalCounter, s + 1, k, item_index, item->hit_points < 0 ? 0 : item->hit_points, full, percent,
							        bar_id, bar_x, bar_y, bar_w, bar_h, AkyVMix03BarFill(bar_id), AkyVMix03BarBack(bar_id));
							fflush(stderr);
						}
					}
				}
			}

			// The text (0x1000c5b9).
			int32_t text_x = 0, text_y = 0;
			if (set.text_list) {
				if (set.look_list) {
					text_x = (int16_t)set.text[6] * width / 1000 + bar_x * width / 640;
					text_y = (int16_t)set.text[7] * height / 1000 + bar_y * height / 480;
				} else {
					text_x = (int16_t)set.text[6] * width / 1000;
					if (k == 0) {
						text_y = (int16_t)set.text[7] * height / 1000;
					} else {
						text_y = (int16_t)set.text[8] * height / 1000 + set.list_text_y[k - 1];
					}
				}
				set.list_text_y[k] = text_y;
				text_x = (int16_t)text_x;
				text_y = (int16_t)text_y;

				if (full == 0) {
					AkyVMix03ReportOnce(0x604200u, "AkyVMix03 enemy bars: a listed enemy's slot has %d hit points (a division by zero in the original)", full);
				} else if (member && !AkyVMix03TextsStopped()) {
					if (!AkyVMix03TextSize(set.text[9], &set.list_text_size[k])) {
						AkyVMix03ReportOnce(0x604300u + (set.text[9] & 0xff), "AkyVMix03 enemy bars: text size %d (1..4 exist)", (int16_t)set.text[9]);
					}
					const int32_t hp = item->hit_points < 0 ? 0 : item->hit_points;
					char text[160];
					if (AkyVMix03FormatText(text, sizeof(text), (int16_t)set.text[11], member->words[4], hp, full, distance / 1024)) {
						int32_t colour = 0;
						AkyVMix03Band9(set, set.text[12], 4, item->hit_points, full, (int16_t)set.text[10], &colour);
						AkyVMix03SetTextColour(set.list_text_colour[k], colour);
						AkyVMix03AddText(text_x, text_y, set.list_text_size[k], set.list_text_colour[k], text);
					} else {
						AkyVMix03ReportOnce(0x604400u + (set.text[11] & 0xff), "AkyVMix03 enemy bars: text kind %d (0..7, 10..70 exist)", (int16_t)set.text[11]);
					}
				}
			}

			// The picture (0x1000d7f5).
			if (set.picture_list && member) {
				int32_t x, y;
				if (set.look_list) {
					x = bar_x * 1000 / 640 + (int16_t)set.picture[6];
					y = bar_y * 1000 / 480 + (int16_t)set.picture[7];
				} else if (set.text_list) {
					x = (int32_t)(uint16_t)text_x * 1000 / width + (int16_t)set.picture[6];
					y = (int32_t)(uint16_t)text_y * 1000 / height + (int16_t)set.picture[7];
				} else {
					x = (int16_t)set.picture[6];
					y = k == 0 ? (int16_t)set.picture[7] : (int16_t)set.picture[8] + set.list_picture_y[k - 1];
				}
				set.list_picture_y[k] = y;
				if (!AkyVMix03TextsStopped()) {
					int32_t sprite = 0;
					AkyVMix03Band9(set, (int16_t)member->words[14] > 0 ? member->words[14] : AKYVMIX03_NONE, 4, item->hit_points, full,
					               (int16_t)member->words[8], &sprite);
					AkyVMix03AddPicture(x, y, (int16_t)set.picture[9], (int16_t)set.picture[10], (int16_t)member->words[7], sprite, set.picture[11]);
				}
			}
		}
	}
}

// The HUD pass: this frame's pictures (DrawSprite2D, TRNG 0x1001208a) and
// texts (PrintText).
// Texts and pictures of the plugin's other displays (trng_akyvmix03_tools.cpp), behind the bars' own.
void NGAkyVMix03AddText(int32_t x, int32_t y, uint8_t size, uint8_t colour, const char *text) {
	if (akyvmix03_bar_text_count >= AKYVMIX03_MAX_BAR_TEXTS)
		return;
	AkyVMix03BarText& t = akyvmix03_bar_texts[akyvmix03_bar_text_count++];
	t.x = x;
	t.y = y;
	t.size = size;
	t.colour = colour;
	snprintf(t.text, sizeof(t.text), "%s", text);
}

void NGAkyVMix03AddPicture(int32_t x, int32_t y, int32_t width, int32_t height, int32_t slot, int32_t sprite, uint8_t opacity) {
	if (akyvmix03_bar_picture_count < AKYVMIX03_MAX_BAR_PICTURES)
		akyvmix03_bar_pictures[akyvmix03_bar_picture_count++] = { x, y, width, height, slot, sprite, opacity };
}

bool NGAkyVMix03TextsStopped() {
	return AkyVMix03TextsStopped();
}

void NGAkyVMix03DrawEnemyBarExtras() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	if (T4P_GETENV("T4P_DEBUG_AKYVMIX")) {
		static char last[512];
		char now[512];
		size_t used = 0;
		now[0] = 0;
		for (int32_t i = 0; i < akyvmix03_bar_text_count && used < sizeof(now); i++) {
			const AkyVMix03BarText& t = akyvmix03_bar_texts[i];
			used += (size_t)snprintf(now + used, sizeof(now) - used, " text(%d,%d size %02x colour %u \"%s\")", t.x, t.y, t.size, t.colour, t.text);
		}
		for (int32_t i = 0; i < akyvmix03_bar_picture_count && used < sizeof(now); i++) {
			const AkyVMix03BarPicture& p = akyvmix03_bar_pictures[i];
			used += (size_t)snprintf(now + used, sizeof(now) - used, " picture(%d,%d %dx%d slot %d sprite %d opacity %02x)", p.x, p.y, p.width,
			                         p.height, p.slot, p.sprite, p.opacity);
		}
		if (strcmp(now, last) != 0) {
			strcpy(last, now);
			fprintf(stderr, "AKYVMIX03_EXTRAS: gc=%u%s\n", (uint32_t)GlobalCounter, now[0] ? now : " none");
			fflush(stderr);
		}
	}

	for (int32_t i = 0; i < akyvmix03_bar_picture_count; i++) {
		const AkyVMix03BarPicture& p = akyvmix03_bar_pictures[i];
		const int32_t object_slot = (p.slot == 463) ? T4PlusGetDefaultSpritesSlotID() : p.slot;
		if (object_slot < 0 || object_slot >= NUMBER_OBJECTS || !objects[object_slot].loaded) {
			AkyVMix03ReportOnce(0x604500u + ((uint32_t)p.slot & 0xff), "AkyVMix03 enemy bars: a picture names slot %d, which this level has not loaded", p.slot);
			continue;
		}
		const int32_t sprite_count = -objects[object_slot].nmeshes;
		if (p.sprite < 0 || p.sprite >= sprite_count) {
			AkyVMix03ReportOnce(0x604600u + ((uint32_t)p.sprite & 0xff), "AkyVMix03 enemy bars: a picture names sprite %d, which its slot does not have", p.sprite);
			continue;
		}
		SPRITESTRUCT* sprite = &spriteinfo[objects[object_slot].mesh_index + p.sprite];

		GFXTLVERTEX* v = MyVertexBuffer;
		setXY4(v, p.x, p.y, p.x + p.width, p.y, p.x + p.width, p.y + p.height, p.x, p.y + p.height, (int32_t)f_mznear, clipflags);
		// Opacity 0xff: white, the sprite's own transparency (drawtype 1);
		// anything else additive (drawtype 2) - TRNG ORs full alpha back into
		// the colour, so the value itself changes nothing else.
		for (int32_t j = 0; j < 4; j++) {
			v[j].color = 0xFFFFFFFF;
			v[j].specular = 0xFF000000;
		}

		TEXTURESTRUCT tex = {};
		tex.drawtype = p.opacity == 0xff ? 1 : 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1; tex.v1 = sprite->y1;
		tex.u2 = sprite->x2; tex.v2 = sprite->y1;
		tex.u3 = sprite->x2; tex.v3 = sprite->y2;
		tex.u4 = sprite->x1; tex.v4 = sprite->y2;
		AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
	}

	// TRNG's PrintText (service 50) puts the size into its text-size byte and
	// calls PrintString, left-aligned, y the baseline. The sizes as the
	// ClassicInventory port draws the same service (newinv.cpp NGCinvPrintSlot).
	for (int32_t i = 0; i < akyvmix03_bar_text_count; i++) {
		const AkyVMix03BarText& t = akyvmix03_bar_texts[i];
		float sw = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width;
		float sh = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height;
		if (t.size & 0x10) {
			// FT_LITTLE_ALWAYS: 0.73, measured on the original's ClassicInventory.
			PrintStringScaled(t.x, t.y, t.colour, t.text, 0, sw * 0.73F * NGMenuSizeScaleW(), sh * 0.73F * NGMenuSizeScaleH());
		} else if (t.size) {
			if (t.size & 0x01) sw *= 0.5F;
			if (t.size & 0x04) sw *= 2.0F;
			if (t.size & 0x02) sh *= 0.5F;
			if (t.size & 0x08) sh *= 2.0F;
			PrintStringScaled(t.x, t.y, t.colour, t.text, 0, sw, sh);
		} else {
			PrintString(t.x, t.y, t.colour, (char*)t.text, 0);
		}
	}
}

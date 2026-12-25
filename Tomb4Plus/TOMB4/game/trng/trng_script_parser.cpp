#include "../../tomb4/pch.h"

#include "../gameflow.h"
#include "trng_particlesystem.h"
#include "../lara.h"
#include "../objects.h"
#include "../larafire.h"
#include "../lara2gun.h"          // PistolTable's per-level frames (CUST_WEAPON, log 948)
#include "../../specific/winmain.h"
#include "../camera.h"
#include "../control.h"
#include "../items.h"

#include "trng.h"
#include "trng_default_font.h"
#include "trng_condition.h"
#include "trng_input_box.h"
#include "trng_binoculars.h"
#include "trng_demo.h"
#include "trng_fmv.h"
#include "trng_speech.h"
#include "trng_cutscene_actor.h"
#include "trng_animation.h"
#include "../footprnt.h"
#include "trng_plugin_camera.h"
#include "trng_plugin_bass.h"
#include "trng_chocolatefanflaresfx.h"
#include "trng_standby.h"
#include "trng_triggergroup.h"   // Switch= (log 1189)
#include <vector>
#include "trng_script_parser.h"
#include "trng_script_table.h"
#include "trng_anim_texture.h"   // TextureSequence=, log 1193
#include "trng_flep_patches.h"
#include "trng_flep_objects.h"
#include "trng_flep_triggers.h"
#include "trng_drones.h"
#include "trng_sw_robot.h"
#include "trng_inventory.h"
#include "trng_harpoon.h"
#include "../objlight.h"
#include "../../specific/file.h"   // ng_force_bump_mapping
#include "trng_classic_inventory.h"
#include "../newinv.h"            // NGStockCombinePairExists
#include "trng_show_sprite.h"
#include "trng_scale_item.h"
#include "trng_transform.h"

#include "../../tomb4/mod_config.h"
#include "trng_akyvmix.h"
#include "trng_akyvmix02_tools.h"
#include "trng_akyvmix03_tools.h"
#include "trng_globaltrigger.h"
#include "trng_tokyosu.h"
#include "trng_flep_weapons.h"
#include "trng_flep_horizon.h"
#include "trng_chocolatefan.h"
#include "trng_test_position.h"
#include "trng_assign_slot.h"
#include "trng_extra_state.h"
#include "trng_darts.h"
#include "trng_vehicle_collision.h"
#include "../objects/vehicles/minecart.h"
#include "../objects/vehicles/quadbike.h"
#include "../objects/vehicles/submarine.h"
#include "../../specific/function_stubs.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"

// The script's Settings= word (options block 0x10). Only SET_CRYPT_SCRIPT steers
// the parse; SET_DISABLE_CHEATS (0x0001) switches ClassicInventory's cheats off
// (cheat.cpp cheats_enabled, log 895); SET_BLIND_SAVEGAMES (0x0002) puts a
// savegame's classic area in TRNG's scrambled order (log 953).
static uint16_t ng_script_settings_flags = 0;

bool NGScriptCheatsDisabled() {
	return (ng_script_settings_flags & 0x0001) != 0;
}

uint16_t NGScriptSettingsFlags() {
	return ng_script_settings_flags;
}

// The script's WorldFarView= (options block 0x05) as written, 0xffff in a script
// without one (log 967). TRNG passes it, while its DLL is loading and before the
// exe's first InitWindow, to 0x1005f6c6 (TR Requiem's 1.3.0.7 DLL; 0x10068f1a in
// 1.3.0.7, 0x1005461f in Coyote Creek 2's build): FarWorld = sectors << 10, and
// InitWindow's two calls push sectors << 10 as the far plane and the low byte of
// sectors as the NEAR plane (0x47510C / 0x48CE38, `push 14h` in tomb4). Without
// the record TRNG writes neither. Reader: T4PlusApplyFarPlane (mod_config.cpp).
static uint16_t ng_world_far_view_record = 0xffff;

uint16_t NGScriptWorldFarViewRecord() {
	return ng_world_far_view_record;
}

char *ng_strings[MAX_NG_STRINGS];
T4PLevelTable<NG_LEVEL> ng_levels;
NG_PLUGIN ng_plugins[MAX_NG_PLUGINS];

NG_GLOBAL_TRIGGER current_global_triggers[MAX_NG_GLOBAL_TRIGGER_ID];

NG_TRIGGER_GROUP ng_trigger_group_pool[MAX_NG_TRIGGER_GROUPS];
uint16_t ng_trigger_group_slot_for_id[MAX_NG_TRIGGER_GROUP_ID];
uint16_t ng_trigger_group_id_for_slot[MAX_NG_TRIGGER_GROUPS];
int32_t ng_trigger_group_pool_count = 0;
// The game's script carries TRNG's NG header, i.e. it runs under
// Tomb_NextGeneration.dll - whose replacements of tomb4's own routines (text:
// patches 0xC0/0xC2) then apply game-wide, title level included.
bool ng_script_is_trng = false;

static bool ng_level_cutscene_flag[MAX_NG_LEVELS];   // NGLevelHasCutsceneFlag

// A REPAIR OF ONE GAME'S SCRIPT - a deliberate deviation, the port's decision
//  (log 937). Mists of Avalon's "The Dig" (script level 5) performs
// TriggerGroup 8 at its start; the group shifts the eight pieces of the crypt's
// four arcades (room 89, items 609-616) sideways by a few units. Six steps read
// `$0743` / `$0443` / `$0441` - actions 67 / 65, move east / west by ((E) + 1) x 8
// units - and the two for the west inner arcade read `$0471`: "action 113", a
// number TRNG's action table does not have, so the original does nothing with
// them (dispatcher bound at 0x1003e393, log 936) and leaves that arcade 64 units
// nearer the room's middle line than its eastern twin. `$0741` (west, (E) 7) is
// the same digits with two exchanged and is the one value that makes the room
// symmetric: the wall arcades stand 3031 units either side of the middle, the
// east inner one 1087, the west inner one 1023 as typed and 1087 with `$0741`.
// Compared in pictures, before and after,
// and applied as a repair of this one game.
//
// The detector is the script's own text - the two steps WITH their neighbours on
// either side, in a group numbered 8 - so it holds for this one group of this one
// game and for nothing else (no other installed script has either step).
// T4P_DEBUG_NO_SCRIPT_REPAIRS=1 leaves the script as written (the original's
// behaviour), for a picture of before and after.
static void NGRepairMistsOfAvalonArcadeSteps(NG_TRIGGER_GROUP *group, uint16_t id, uint32_t level) {
	if (id != 8 || T4P_GETENV("T4P_DEBUG_NO_SCRIPT_REPAIRS")) {
		return;
	}

	NG_TRIGGER_GROUP_DATA *d = group->data;
	for (int32_t i = 1; i + 2 < group->data_size; i++) {
		const bool before = d[i - 1].flags == 0x5000 && d[i - 1].object == 0x06e0 && d[i - 1].timer == 0x0743;
		const bool first = d[i].flags == 0x5000 && d[i].object == 0x06e2 && d[i].timer == 0x0471;
		const bool second = d[i + 1].flags == 0x5000 && d[i + 1].object == 0x06e1 && d[i + 1].timer == 0x0471;
		const bool after = d[i + 2].flags == 0x5000 && d[i + 2].object == 0x06e3 && d[i + 2].timer == 0x0443;
		if (before && first && second && after) {
			d[i].timer = 0x0741;
			d[i + 1].timer = 0x0741;
			NGLog(NG_LOG_TYPE_PRINT, "Script repair (Mists of Avalon, The Dig): TriggerGroup %u of level %u, steps %d and %d read $0471 "
			      "(no action of TRNG's) - taken as $0741, move west by 64 units, as the six steps beside them do for the other arcades",
			      (uint32_t)id, level, i, i + 1);
			return;
		}
	}
}

// Handed out for ids this level does not define, so callers that used to read a
// zeroed array slot keep reading a zeroed record. Never written to.
static NG_TRIGGER_GROUP ng_trigger_group_empty;

void NGResetTriggerGroupPool() {
	memset(ng_trigger_group_pool, 0x00, sizeof(ng_trigger_group_pool));
	memset(ng_trigger_group_slot_for_id, 0xff, sizeof(ng_trigger_group_slot_for_id));
	memset(ng_trigger_group_id_for_slot, 0x00, sizeof(ng_trigger_group_id_for_slot));
	memset(&ng_trigger_group_empty, 0x00, sizeof(ng_trigger_group_empty));
	ng_trigger_group_pool_count = 0;
}

NG_TRIGGER_GROUP *NGGetTriggerGroup(uint32_t id) {
	if (id >= MAX_NG_TRIGGER_GROUP_ID) {
		return NULL;
	}

	uint16_t slot = ng_trigger_group_slot_for_id[id];
	if (slot == NG_TRIGGER_GROUP_NO_SLOT) {
		return NULL;
	}

	return &ng_trigger_group_pool[slot];
}

NG_TRIGGER_GROUP *NGGetTriggerGroupOrEmpty(uint32_t id) {
	NG_TRIGGER_GROUP *group = NGGetTriggerGroup(id);
	return group ? group : &ng_trigger_group_empty;
}

NG_TRIGGER_GROUP *NGCreateTriggerGroup(uint32_t id) {
	if (id >= MAX_NG_TRIGGER_GROUP_ID) {
		return NULL;
	}

	// A level may legitimately define the same id twice (the 0x2e and 0x15 block
	// formats both produce trigger groups); reuse the slot rather than burning a
	// second one, which is also what an id-indexed array did implicitly.
	uint16_t slot = ng_trigger_group_slot_for_id[id];
	if (slot != NG_TRIGGER_GROUP_NO_SLOT) {
		return &ng_trigger_group_pool[slot];
	}

	if (ng_trigger_group_pool_count >= MAX_NG_TRIGGER_GROUPS) {
		return NULL;
	}

	slot = (uint16_t)ng_trigger_group_pool_count++;
	ng_trigger_group_slot_for_id[id] = slot;
	ng_trigger_group_id_for_slot[slot] = (uint16_t)id;
	return &ng_trigger_group_pool[slot];
}
NG_ORGANIZER current_organizers[MAX_NG_ORGANIZERS];
NG_ITEM_GROUP current_item_groups[MAX_NG_ITEM_GROUPS];
NG_ANIMATION current_animations[MAX_NG_ANIMATIONS];

// T4P_DEBUG_NG_TRIGGERGROUPS=1 - dump every TriggerGroup and its raw trigger
// words as the script is parsed. Kept, because reading a group's words is how
// several investigations started, but it is ~600 lines per load on a game this
// size and it buried everything else in the terminal.
static bool NGDumpTriggerGroups() {
	static int32_t cached = -1;
	if (cached < 0)
		cached = T4P_GETENV("T4P_DEBUG_NG_TRIGGERGROUPS") ? 1 : 0;
	return cached != 0;
}
NG_MULTI_ENV_CONDITION current_multi_env_conditions[MAX_NG_MULTI_ENV_CONDITIONS];
NG_TEST_POSITION current_test_positions[MAX_NG_TEST_POSITIONS];

// Params
NG_MOVE_ITEM current_move_items[MAX_NG_MOVE_ITEMS];
NG_ROTATE_ITEM current_rotate_items[MAX_NG_ROTATE_ITEMS];
NG_COLOR_ITEM current_color_items[MAX_NG_COLOR_ITEMS];
NG_BIG_NUMBER current_big_numbers[MAX_NG_BIG_NUMBERS];
NG_LIGHTNING current_lightnings[NG_LIGHTNING_SLOTS];
bool current_lightning_defined[NG_LIGHTNING_SLOTS];
NG_PRINT_TEXT current_print_texts[MAX_NG_PRINT_TEXTS];

bool NGPrintTextDefined(uint32_t id) {
	return id < MAX_NG_PRINT_TEXTS && current_print_texts[id].defined;
}

bool NGPrintTextRequire(uint32_t id) {
	if (NGPrintTextDefined(id))
		return true;
	// TRNG's own words (1.3.0.7 0x10169078, logged at 0x100a28c7).
	NGLog(NG_LOG_TYPE_ERROR, "ERROR: missing PARAM_PRINT_TEXT with id=%u", id);
	return false;
}

NG_ADD_EFFECT current_add_effects[MAX_NG_ADD_EFFECTS];
NG_COLOR_RGB current_color_rgbs[MAX_NG_COLOR_RGB];
NG_WINDOWS_FONT current_windows_fonts[MAX_NG_WINDOWS_FONTS];
static NGScriptTable<NG_WTEXT> ng_wtext_records;

const NG_WTEXT *NGGetWText(uint16_t id) {
	for (int32_t i = 0; i < ng_wtext_records.Count(); i++) {
		if (ng_wtext_records[i].id == id && ng_wtext_records[i].level == (uint32_t)gfCurrentLevel) {
			return &ng_wtext_records[i];
		}
	}
	return NULL;
}

// --- MirrorEffect= records -------------------------------------------------
static NGScriptTable<NG_MIRROR_EFFECT> ng_mirror_effects;

void NGRegisterMirrorEffect(int32_t level, int16_t in_front_room, int16_t hidden_room,
                            int16_t mirror_type, int16_t animating_count,
                            const uint16_t *animatings) {
	for (int32_t i = 0; i < ng_mirror_effects.Count(); i++) {
		const NG_MIRROR_EFFECT *e = &ng_mirror_effects[i];
		if (e->level == level && e->in_front_room == in_front_room &&
		    e->hidden_room == hidden_room && e->mirror_type == mirror_type) {
			return; // the gameflow re-parses the script; do not accumulate
		}
	}
	NG_MIRROR_EFFECT *e = &ng_mirror_effects.Add();
	e->level = level;
	e->in_front_room = in_front_room;
	e->hidden_room = hidden_room;
	e->mirror_type = mirror_type;
	e->animating_count = animating_count;
	memset(e->animatings, 0, sizeof(e->animatings));
	for (int32_t i = 0; i < animating_count && i < MAX_NG_MIRROR_ANIMATINGS; i++) {
		e->animatings[i] = animatings[i];
	}
}

int32_t NGMirrorEffectCount() {
	return ng_mirror_effects.Count();
}

const NG_MIRROR_EFFECT *NGGetMirrorEffect(int32_t index) {
	if (index < 0 || index >= ng_mirror_effects.Count()) {
		return NULL;
	}
	return &ng_mirror_effects[index];
}

NG_DAMAGE_SETUP current_damage_room_setup;
NG_DAMAGE_SETUP current_cold_water_setup;
// Per-level Damage= setups parsed from the script: [level][0] = damage
// rooms, [level][1] = cold water rooms (DMG_COLD_WATER flag).
static NG_DAMAGE_SETUP ng_level_damage_setups[MAX_NG_LEVELS][2];

// StaticMIP= (block 0x2d) records — see trng_script_parser.h for the decoded
// semantics. Upserted by (level, static slot) so a gameflow re-parse cannot
// duplicate; the DLL appends blindly but only ever reads the FIRST record
// matching a slot, so keyed storage is observably identical.
struct NG_STATIC_MIP {
	int16_t static_slot;
	int16_t dist1;   // sectors; -1 = absent
	int16_t mip1;    // replacement static slot; -1 = cull beyond dist1
	int16_t dist2;
	int16_t mip2;
};
static NG_STATIC_MIP ng_level_static_mips[MAX_NG_LEVELS][MAX_NG_STATIC_MIPS];
static int32_t ng_level_static_mip_count[MAX_NG_LEVELS];

// LaraStartPos= per level (log 942): filled by case 0x2c of the reader, applied by
// NGLaraStartPosApply() from InitialiseLara.
struct NG_LARA_START_POS {
	bool present;
	int16_t room;
	int16_t ocb;
};
static NG_LARA_START_POS ng_lara_start_pos[MAX_NG_LEVELS];

// An Enemy= damage as TRNG's patch of it comes out (log 1033). TRNG writes the
// value into the operand of tomb4's own instruction (0x1006941e.. / Coyote Creek
// 2's 0x10054e58..; the table of 80 operands at 0x10159fc0 / 0x10112cc8, one in
// all four shipped builds), negated where the operand is. Most operands are ONE
// byte, so a value past its range comes out as another: Gardens of Ash's boars,
// written -130, take 126 from Lara (the port took the sign at its word, and they
// healed her); Cleopatra's moving blade, written 500, takes 244.
//
// DELIBERATE DEVIATION: a damage the author wrote as one never heals. Wadi El
// Rayan's 150 on AHMET is +106 hit points for Lara a bite there; here it is 150.
static int16_t NGEnemyDamageAsPatched(uint16_t slot, int32_t field, int16_t value, uint32_t level) {
	enum KIND : uint8_t {
		NEG8,       // add [hp],imm8 - negated, sign-extended
		NEG16,      // add [hp],imm16, its low byte only: the high one stays FF
		PUSH8,      // push imm8 - sign-extended
		BYTE,       // mov word [item_flags[3]],imm16, its low byte: the high one is 0
	};

	static const struct {
		uint16_t slot;
		uint8_t field;
		KIND kind;
	} operands[] = {
		{ SKELETON, 1, NEG8 },       { SETHA, 2, NEG16 },          { MUMMY, 1, NEG8 },          { SPHINX, 1, NEG16 },
		{ CROCODILE, 1, NEG8 },      { HORSEMAN, 1, NEG8 },        { HORSEMAN, 2, NEG8 },       { SCORPION, 1, NEG8 },
		{ TROOPS, 1, PUSH8 },        { TROOPS, 2, NEG8 },          { KNIGHTS_TEMPLAR, 1, NEG8 }, { HORSE, 1, NEG16 },
		{ HORSE, 2, NEG16 },         { HORSE, 3, NEG8 },           { BABOON_NORMAL, 1, NEG8 },  { WILD_BOAR, 1, NEG8 },
		{ HARPY, 1, NEG8 },          { HARPY, 2, NEG8 },           { BIG_BEETLE, 1, NEG8 },     { BAT, 1, NEG8 },
		{ DOG, 1, NEG8 },            { DOG, 2, NEG8 },             { HAMMERHEAD, 1, NEG8 },     { SAS, 1, PUSH8 },
		{ AHMET, 1, NEG8 },          { AHMET, 2, NEG8 },           { SMALL_SCORPION, 1, NEG8 }, { FISH, 1, NEG8 },
		{ DARTS, 1, NEG8 },          { SPIKEBALL, 1, BYTE },       { SPIKEBALL, 2, BYTE },      { SLICER_DICER, 1, BYTE },
		{ CHAIN, 1, BYTE },          { CHAIN, 2, BYTE },           { PLOUGH, 1, BYTE },         { STARGATE, 1, BYTE },
		{ STARGATE, 2, NEG8 },       { HAMMER, 1, BYTE },          { FLOOR_4BLADE, 1, BYTE },   { FLOOR_4BLADE, 2, BYTE },
		{ ROOF_4BLADE, 1, BYTE },    { ROOF_4BLADE, 2, BYTE },     { BIRD_BLADE, 1, BYTE },     { CATWALK_BLADE, 1, BYTE },
		{ CATWALK_BLADE, 2, BYTE },  { MOVING_BLADE, 1, BYTE },    { PLINTH_BLADE, 1, BYTE },   { PLINTH_BLADE, 2, BYTE },
		{ ROLLINGBALL, 1, NEG8 },    { COG, 1, NEG8 },             { FLAME_EMITTER, 1, NEG8 },  { FLAME_EMITTER3, 1, NEG8 },
		{ SENTRY_GUN, 1, PUSH8 },    { STEAM_EMITTER, 1, NEG8 },
	};

	for (const auto &operand : operands) {
		if (operand.slot != slot || operand.field != field)
			continue;

		int32_t result = value;

		switch (operand.kind) {
			case NEG8:
				result = -(int32_t)(int8_t)(uint8_t)-value;
				break;
			case NEG16:
				result = 0x100 - (int32_t)(uint8_t)-value;
				break;
			case PUSH8:
				result = (int8_t)(uint8_t)value;
				break;
			case BYTE:
				result = (uint8_t)value;
				break;
		}

		if (result == value)
			return value;

		const bool kept = value == 0 || (value > 0 && result <= 0);
		NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Enemy damage %d of slot %u (level %u): %d in TRNG%s", (int32_t)value, slot, level,
		      result, kept ? ", kept as written" : "");
		return kept ? value : (int16_t)result;
	}

	return value;
}

static void NGAddStaticMip(int32_t level, int16_t slot, int16_t dist1, int16_t mip1,
                           int16_t dist2, int16_t mip2) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	NG_STATIC_MIP *rec = NULL;
	for (int32_t i = 0; i < ng_level_static_mip_count[level]; i++) {
		if (ng_level_static_mips[level][i].static_slot == slot) {
			rec = &ng_level_static_mips[level][i];
			break;
		}
	}
	if (!rec) {
		if (ng_level_static_mip_count[level] >= MAX_NG_STATIC_MIPS) {
			// The DLL's own cap and error, kept verbatim in spirit.
			NGLog(NG_LOG_TYPE_ERROR, "NGAddStaticMip: too many StaticMIP records (level %d)", level);
			return;
		}
		rec = &ng_level_static_mips[level][ng_level_static_mip_count[level]++];
	}
	rec->static_slot = slot;
	rec->dist1 = dist1;
	rec->mip1 = mip1;
	rec->dist2 = dist2;
	rec->mip2 = mip2;
}

// CombineItems= records, per level. Upserted by (first, second) like the
// StaticMIP table so a gameflow re-parse cannot duplicate a rule.
static NG_COMBINE_ITEMS ng_level_combine_items[MAX_NG_LEVELS][MAX_NG_COMBINE_ITEMS];
static int32_t ng_level_combine_items_count[MAX_NG_LEVELS];

static void NGAddCombineItems(int32_t level, int16_t first, int16_t second, int16_t final_item) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	NG_COMBINE_ITEMS *rec = NULL;
	for (int32_t i = 0; i < ng_level_combine_items_count[level]; i++) {
		NG_COMBINE_ITEMS *r = &ng_level_combine_items[level][i];
		if ((r->first_slot == first && r->second_slot == second) ||
		    (r->first_slot == second && r->second_slot == first)) {
			rec = r;
			break;
		}
	}
	if (!rec) {
		if (ng_level_combine_items_count[level] >= MAX_NG_COMBINE_ITEMS) {
			NGLog(NG_LOG_TYPE_ERROR, "NGAddCombineItems: too many CombineItems records (level %d)", level);
			return;
		}
		rec = &ng_level_combine_items[level][ng_level_combine_items_count[level]++];
	}
	rec->first_slot = first;
	rec->second_slot = second;
	rec->final_slot = final_item;
}

int32_t NGCombineItemsCount(int32_t level) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return 0;
	}
	int16_t first, second, final_slot;
	return ng_level_combine_items_count[level] + (NGDronesCombineRule(&first, &second, &final_slot) ? 1 : 0);
}

const NG_COMBINE_ITEMS *NGGetCombineItems(int32_t level, int32_t index) {
	if (level < 0 || level >= MAX_NG_LEVELS || index < 0) {
		return NULL;
	}
	if (index == ng_level_combine_items_count[level]) {
		// Behind the script's: a battery for Plugin_Drones' drone (log 1318).
		static NG_COMBINE_ITEMS drones;
		drones.one_way = true;
		return NGDronesCombineRule(&drones.first_slot, &drones.second_slot, &drones.final_slot) ? &drones : NULL;
	}
	if (index > ng_level_combine_items_count[level]) {
		return NULL;
	}
	return &ng_level_combine_items[level][index];
}

int32_t NGStaticMipEffectiveSlot(int32_t static_number, int32_t x, int32_t y, int32_t z) {
	// Escape hatch for A/B comparison and in case a level's MIP data is bad.
	static const bool mip_disabled = T4P_GETENV("T4P_DEBUG_STATICMIP_OFF") != NULL;
	if (mip_disabled) {
		return static_number;
	}
	if (gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS) {
		return static_number;
	}
	int32_t n = ng_level_static_mip_count[gfCurrentLevel];
	if (n == 0) {
		return static_number;
	}
	const NG_STATIC_MIP *rec = NULL;
	for (int32_t i = 0; i < n; i++) {
		if (ng_level_static_mips[gfCurrentLevel][i].static_slot == static_number) {
			rec = &ng_level_static_mips[gfCurrentLevel][i];
			break;
		}
	}
	if (!rec) {
		return static_number;
	}

	// The DLL measures full 3D euclidean distance from the camera SOURCE to
	// the static's position, in doubles (the squares overflow int32), then
	// truncates and shifts to sectors (0x100c1de2 -> 0x1007e0b9, anchored at
	// tomb4's Camera_SourceX 0x7fe700).
	double dx = (double)(x - camera.pos.x);
	double dy = (double)(y - camera.pos.y);
	double dz = (double)(z - camera.pos.z);
	int32_t dist = ((int32_t)sqrt(dx * dx + dy * dy + dz * dz)) >> 10;

	// Cull first, exactly as the DLL's visibility test (0x100c1e82) does: a
	// record with no MIP slot is a pure distance cut-off.
	int32_t cull_at = -1;
	if (rec->mip1 < 0) {
		cull_at = rec->dist1;
	} else if (rec->dist2 >= 0 && rec->mip2 < 0) {
		cull_at = rec->dist2;
	}
	if (cull_at >= 0 && dist >= cull_at) {
		return -1;
	}

	// Then the slot swap (0x100c1e40): far band first.
	int32_t out = static_number;
	if (rec->dist2 >= 0 && rec->mip2 >= 0 && dist >= rec->dist2) {
		out = rec->mip2;
	} else if (rec->mip1 >= 0 && rec->dist1 >= 0 && dist >= rec->dist1) {
		out = rec->mip1;
	}
	if (out < 0 || out >= NUMBER_STATIC_OBJECTS) {
		return static_number; // defensive: a bad script slot draws the original
	}

	// T4P_DEBUG_STATICMIP: per-second census of what the feature is doing, so
	// a headless run can measure it (a per-call line would be thousands/frame).
	if (T4P_GETENV("T4P_DEBUG_STATICMIP")) {
		static int32_t mip_orig, mip_swap, mip_last_second = -1;
		if (out != static_number) mip_swap++; else mip_orig++;
		int32_t second = (int32_t)(GnFrameCounter / 30);
		if (second != mip_last_second) {
			mip_last_second = second;
			fprintf(stderr, "STATICMIP/DRAW: sec=%d matched-original=%d swapped=%d (sample: static %d dist %d -> %d)\n",
			        second, mip_orig, mip_swap, static_number, dist, out);
			mip_orig = mip_swap = 0;
		}
	}
	return out;
}

// Image=/Customize=CUST_BACKGROUND (background pictures for inventory etc).
static NG_IMAGE_COMMAND ng_level_image_commands[MAX_NG_LEVELS][MAX_NG_IMAGE_COMMANDS];
static NG_DIARY ng_level_diaries[MAX_NG_LEVELS][MAX_NG_DIARIES];
static NG_SAVEGAME_PANEL ng_level_savegame_panels[MAX_NG_LEVELS];
static NG_INNER_SCREENSHOT ng_level_inner_screenshots[MAX_NG_LEVELS];
static NG_BACKGROUND_INFO ng_level_background_info[MAX_NG_LEVELS][MAX_NG_BACKGROUND_TYPES];

void NGSetImageCommand(int32_t level, uint16_t id, uint16_t image_file, uint16_t flags,
                       uint16_t x_position, uint16_t y_position, uint16_t size_x, uint16_t size_y, uint16_t audio_track,
                       uint16_t effect_time) {
	if (level < 0 || level >= MAX_NG_LEVELS || id >= MAX_NG_IMAGE_COMMANDS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetImageCommand: id (%u) out of range! (level %u)", id, level);
		return;
	}

	NG_IMAGE_COMMAND *cmd = &ng_level_image_commands[level][id];
	cmd->is_set = true;
	cmd->image_file = image_file;
	cmd->flags = flags;
	cmd->x_position = x_position;
	cmd->y_position = y_position;
	cmd->size_x = size_x;
	cmd->size_y = size_y;
	cmd->audio_track = audio_track;
	// IGNORE means the manual's default second, as TRNG's loader makes it (1.3.0.7
	// 0x10073be6: only 0xFFFF becomes 30). A zero an author typed stays zero and is
	// ONE frame when the effect runs (PreparaEffetti 0x1005d00b: "if 0 then 1") - log
	// 1014; it was read as 30 here before, which slid five of Movement At The
	// Monastery's pop-ups in over a second where the original shows them at once.
	cmd->effect_time = (effect_time == 0xffff) ? 30 : effect_time;
}

void NGSetBackgroundInfo(int32_t level, uint16_t background_type, uint16_t flags, uint16_t parameter, int16_t image_command_id) {
	if (level < 0 || level >= MAX_NG_LEVELS || background_type == 0 || background_type >= MAX_NG_BACKGROUND_TYPES) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetBackgroundInfo: BackGroundType (%u) out of range! (level %u)", background_type, level);
		return;
	}

	NG_BACKGROUND_INFO *info = &ng_level_background_info[level][background_type];
	info->is_set = true;
	info->flags = flags;
	info->parameter = parameter;
	info->image_command_id = image_command_id;
}

const NG_BACKGROUND_INFO* NGGetBackgroundInfo(uint16_t background_type, int32_t level) {
	if (level < 0)
		level = gfCurrentLevel;
	if (background_type == 0 || background_type >= MAX_NG_BACKGROUND_TYPES || level >= MAX_NG_LEVELS) {
		return nullptr;
	}

	const NG_BACKGROUND_INFO *info = &ng_level_background_info[level][background_type];
	return info->is_set ? info : nullptr;
}

void NGSetDiary(int32_t level, uint16_t id, uint16_t item_slot, uint16_t flags,
                uint16_t background_image, uint16_t page_layout, uint16_t first_string,
                uint16_t title_font_id, uint16_t text_font_id) {
	// Diary ids are authored 1-based (the flipeffects name the diary by the same
	// id), and the manual allows ten of them.
	if (level < 0 || level >= MAX_NG_LEVELS || id == 0 || id > MAX_NG_DIARIES) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetDiary: id (%u) out of range! (level %u)", id, level);
		return;
	}

	NG_DIARY *diary = &ng_level_diaries[level][id - 1];
	diary->is_set = true;
	diary->item_slot = item_slot;
	diary->flags = flags;
	diary->background_image = background_image;
	diary->page_layout = page_layout;
	diary->first_string = first_string;
	diary->title_font_id = title_font_id;
	diary->text_font_id = text_font_id;
}

const NG_DIARY* NGGetDiary(int16_t id) {
	if (id <= 0 || id > MAX_NG_DIARIES || gfCurrentLevel >= MAX_NG_LEVELS) {
		return nullptr;
	}

	const NG_DIARY *diary = &ng_level_diaries[gfCurrentLevel][id - 1];
	return diary->is_set ? diary : nullptr;
}

void NGSetSavegamePanel(int32_t level, uint16_t flags, uint16_t background_image,
                        uint16_t number_of_saves, uint16_t number_of_visible_saves,
                        uint16_t layout, uint16_t info_format_string,
                        uint16_t list_font_id, uint16_t info_font_id,
                        uint16_t title_font_id) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}

	// The SPL_ field is the one the real engine validates: Tomb_NextGeneration.dll
	// 0x10053175 rejects both 0 and anything above 7 with "ERROR in SavegamePanel:
	// unvalid SPL_ value" and leaves the panel off, so a level with a bad layout
	// keeps the classic screen rather than drawing into undefined frames.
	if (layout == 0 || layout > 7) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "NGSetSavegamePanel: unvalid SPL_ value (%u) - keeping the classic load/save screen (level %u)",
		      layout, level);
		return;
	}

	// 0xffff is NGLE's IGNORE. The manual's own defaults: 15 saves, and a
	// visible count equal to the total ("the TRNG engine will consider that all
	// of the NumberOfSave will be shown on the screen at the same time").
	if (number_of_saves == 0xffff || number_of_saves == 0) {
		number_of_saves = NG_SAVEGAME_PANEL_DEFAULT_SAVES;
	}
	if (number_of_visible_saves == 0xffff || number_of_visible_saves == 0) {
		number_of_visible_saves = number_of_saves;
	}

	NG_SAVEGAME_PANEL *panel = &ng_level_savegame_panels[level];
	panel->is_set = true;
	panel->flags = flags == 0xffff ? 0 : flags;
	panel->background_image = background_image;
	panel->number_of_saves = number_of_saves;
	panel->number_of_visible_saves = number_of_visible_saves;
	panel->layout = layout;
	panel->info_format_string = info_format_string;
	panel->list_font_id = list_font_id;
	panel->info_font_id = info_font_id;
	panel->title_font_id = title_font_id;

	NGLog(NG_LOG_TYPE_PRINT,
	      "SavegamePanel (level %u): SPL_%u over image%u.bmp, %u saves (%u visible), "
	      "info string 0x%04x, fonts list=%u info=%u title=%u, flags 0x%04x",
	      level, layout, background_image, number_of_saves, number_of_visible_saves,
	      info_format_string, list_font_id, info_font_id, title_font_id, panel->flags);
}

void NGSetInnerScreenshot(int32_t level, uint16_t flags) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	ng_level_inner_screenshots[level].is_set = true;
	ng_level_inner_screenshots[level].flags = (flags == 0xffff) ? 0 : flags;
}

const NG_INNER_SCREENSHOT* NGGetInnerScreenshot() {
	if (gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS) {
		return nullptr;
	}
	const NG_INNER_SCREENSHOT *shot = &ng_level_inner_screenshots[gfCurrentLevel];
	return shot->is_set ? shot : nullptr;
}

const NG_SAVEGAME_PANEL* NGGetSavegamePanel() {
	if (gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS) {
		return nullptr;
	}

	const NG_SAVEGAME_PANEL *panel = &ng_level_savegame_panels[gfCurrentLevel];
	return panel->is_set ? panel : nullptr;
}

const NG_IMAGE_COMMAND* NGGetImageCommand(int16_t id, int32_t level) {
	if (level < 0)
		level = gfCurrentLevel;
	if (id < 0 || id >= MAX_NG_IMAGE_COMMANDS || level >= MAX_NG_LEVELS) {
		return nullptr;
	}

	const NG_IMAGE_COMMAND *cmd = &ng_level_image_commands[level][id];
	return cmd->is_set ? cmd : nullptr;
}

// ClassicInventory per-level config (rings, item assignment/display, camera) now
// lives in trng_classic_inventory.{h,cpp}. NGGetClassicInventoryItemScale() and
// the parser setters used below are declared there. This file only decodes the
// CUST_CINV_* records and hands them off. That reader follows the plugin's own
// setup.cpp customize_* routines: Plugin_ClassicInventory, Copyright (C) 2018
// Jacques Niemand, GNU General Public License version 3 or later (see
// trng_classic_inventory.h).

// NGMapClassicInventoryItemId (CINV_ITEM_ id -> our INV_ index) now lives in
// trng_classic_inventory.{h,cpp} — trng_classic_inventory.cpp's flipeffect
// handlers (700/701/702/708) need it too, not just this parser.

void NGDecryptScriptBlock(char *block) {
	const uint8_t XOR_CYPHER[] = { 0xEF, 0x55, 0xE1, 0xF8, 0x3D, 0x6F, 0xD6, 0x19, 0xDA, 0x97, 0x1D, 0x8B, 0x85, 0x0F, 0xB4, 0x0A, 0xC4 };
	const uint8_t SWIZZLE_CYPHER[] = { 0x39, 0x31, 0x01, 0x07, 0x24, 0x25, 0x00, 0x11, 0x2D, 0x0D, 0x28, 0x2C, 0x2E, 0x21, 0x1E, 0x22, 0x14, 0x29, 0x1A, 0x13, 0x3B, 0x35, 0x2B, 0x02, 0x16, 0x06, 0x17, 0x09, 0x1F, 0x0A, 0x15, 0x0F, 0x05, 0x08, 0x2A, 0x18, 0x37, 0x0E, 0x30, 0x38, 0x2F, 0x3C, 0x0C, 0x27, 0x1C, 0x20, 0x10, 0x1B, 0x34, 0x23, 0x3E, 0x3A, 0x3F, 0x0B, 0x12, 0x26, 0x04, 0x36, 0x32, 0x3D, 0x33, 0x19, 0x1D, 0x03 };

	const int32_t SWIZZLE_CYPHER_COUNT = sizeof(SWIZZLE_CYPHER);

	int32_t block_counter = 0;
	for (int32_t i = 0; i < SWIZZLE_CYPHER_COUNT; i++) {
		if (block_counter >= sizeof(XOR_CYPHER)) {
			block_counter = 0;
		}

		block[i] ^= XOR_CYPHER[block_counter];
		block_counter++;
	}

	int8_t decrypted_block[SWIZZLE_CYPHER_COUNT] = {};

	for (int32_t i = 0; i < SWIZZLE_CYPHER_COUNT; i++) {
		int32_t j = 0;
		while (j < SWIZZLE_CYPHER_COUNT && SWIZZLE_CYPHER[j] != i) {
			j++;
		}
		decrypted_block[i] = block[j];
	}

	for (int32_t i = 0; i < SWIZZLE_CYPHER_COUNT; i++) {
		block[i] = decrypted_block[i];
	}
}

void NGScriptInit(char* gfScriptFile, size_t offset, size_t len) {
	for (int32_t i = 0; i < MAX_NG_LEVELS; i++) {
		ng_levels[i].records = NULL;
		// IGNORE, not 0 - zero-initialised these would read as CL colour 0 and
		// FT alignment 0, i.e. real values, for every level that sets no
		// TextFormat= at all (most of them).
		ng_text_format_color_cl_per_level[i] = NG_TEXT_FORMAT_IGNORE;
		ng_text_format_blink_time_per_level[i] = NG_TEXT_FORMAT_IGNORE;
		ng_text_format_flags_ft_per_level[i] = NG_TEXT_FORMAT_IGNORE;
		ng_text_format_size_sc_per_level[i] = NG_TEXT_FORMAT_IGNORE;
		memset(ng_text_type_color_per_level[i], NG_TT_COLOR_UNSET, NG_TT_COUNT);
	}
	memset(ng_text_type_color, NG_TT_COLOR_UNSET, NG_TT_COUNT);

	for (int32_t i = 0; i < MAX_NG_STRINGS; i++) {
		ng_strings[i] = NULL;
	}

	// The whole record, as NG_PLUGIN's initialisers have it (log 1006). Until then this
	// loop held `ng_plugins[i].is_enabled;` - a statement with no effect - and left
	// dll_present and t4plus_plugin alone. Nothing changed by it: NGScriptInit runs once,
	// from LoadGameflow at start-up, before the only writer of this table (the [Options]
	// Plugin= record in NGReadNGGameflowInfo, called at the end of the same LoadGameflow),
	// so every field still held its initialiser here.
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		ng_plugins[i] = NG_PLUGIN();
	}

	bool ng_header_found = false;

	uint32_t footer_ident = NG_READ_32(gfScriptFile, offset);
	if (footer_ident != NGLE_END_SIGNATURE) { // NGLE
		return;
	}

	uint32_t footer_offset = NG_READ_32(gfScriptFile, offset);
	offset -= footer_offset;

	uint16_t header_ident = NG_READ_16(gfScriptFile, offset);
	if (header_ident != 0x474e) { // NGLE
		return;
	}

	ng_header_found = true;
	ng_script_is_trng = true;

	if (ng_header_found) {
		if (!is_mod_trng_version_equal_or_greater_than_target(0, 0, 0, 0)) {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGHeader found in Script.dat in invalid TRNG version!");
			return;
		}

		size_t options_header_block_start_position = offset;

		uint16_t options_header_block_size = NG_READ_16(gfScriptFile, offset);
		size_t options_header_block_end_pos = options_header_block_start_position + (options_header_block_size * sizeof(int16_t));
		uint16_t options_block_unknown_variable = NG_READ_16(gfScriptFile, offset);

		bool is_encrypted = false;
		ng_script_settings_flags = 0;

		while (1) {
			size_t data_block_start_start_position = offset;
			uint8_t current_data_block_size_wide = NG_READ_8(gfScriptFile, offset);

			uint8_t block_type = NG_READ_8(gfScriptFile, offset);

			// See the matching note in the level-block loop: this parser has NO
			// logging default, so a block type it does not know is skipped in
			// silence. A census is the only way to know what is really in here -
			// "no unimplemented-feature line appeared" proves nothing about it.
			if (T4P_GETENV("T4P_DEBUG_NG_BLOCKS") && offset < options_header_block_end_pos) {
				fprintf(stderr, "NG_BLOCK: section=options type=%#04x words=%u :",
				        block_type, current_data_block_size_wide);
				size_t dbg_off = offset;
				for (int32_t wi = 0; wi < (int32_t)current_data_block_size_wide && wi < 32; wi++) {
					uint16_t wv = NG_READ_16(gfScriptFile, dbg_off);
					fprintf(stderr, " %04x", wv);
				}
				fprintf(stderr, "\n");
				fflush(stderr);
			}

			if (offset >= options_header_block_end_pos) {
				if (offset != options_header_block_end_pos) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Options header block size mismatch!");
				}
				break;
			}

			switch (block_type) {
				// Settings
				case 0x10: {
					int16_t flags = NG_READ_16(gfScriptFile, offset);
					ng_script_settings_flags = (uint16_t)flags;   // SET_DISABLE_CHEATS for ClassicInventory's cheats (log 895)
					is_encrypted = flags & 0x08;
					if (is_encrypted) {
						NGLog(NG_LOG_TYPE_PRINT, "NGScriptInit: Gameflow script is encrypted...");
					}
					// What each bit does in TRNG 1.3.0.7 (Mists of Avalon's DLL,
					// log 953), and what the port does with it:
					//   0x01 SET_DISABLE_CHEATS  - tomb4's inventory cheats off
					//        (patch 0x52; both inventories, log 895).
					//   0x02 SET_BLIND_SAVEGAMES - the classic area in TRNG's
					//        scrambled order (NGBlindSavegameOrder, log 953).
					//   0x08 SET_CRYPT_SCRIPT    - the script is encrypted (here).
					//   0x20 SET_ACCEPT_EXTRA_TAILINFOS - room faces index
					//        textinfos with 0x7FFF, not 0x3FFF (exe 0x470BBF /
					//        0x470C47), and the loader stops ORing 0x4000 into
					//        water-side faces (0x46FBD9). The port reads every
					//        game that way since log 579; no installed game
					//        WITHOUT the bit has a face index >= 16384.
					// Not followed, and set by no installed script: 0x04
					// SET_PERFORM_FROM_CD (saves on drive C:, the port keeps its
					// own save folder), 0x10 / 0x40 (DirectDraw soft full screen
					// and flip waiting - no such display mode here).
					if (flags & ~0x2B) {
						NGLog(NG_LOG_TYPE_NOTE, "NGScriptInit: Settings= flags %#06x - %#06x is not followed (0x04 run from CD, 0x10 / 0x40 DirectDraw full-screen modes)",
						      (uint32_t)(uint16_t)flags, (uint32_t)(uint16_t)(flags & ~0x2B));
					}
					break;
				}
			}

			size_t command_block_end_position = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
			offset = command_block_end_position;
		}

		if (is_encrypted) {
			NGDecryptScriptBlock(gfScriptFile);
		}
	}
}

#define NG_FREE_RECORD(record_name_lowercase) level.records->record_name_lowercase##_count = 0; \
if (level.records->record_name_lowercase##_table) { \
	SYSTEM_FREE(level.records->record_name_lowercase##_table); \
	level.records->record_name_lowercase##_table = NULL; \
}

#define NG_ALLOCATE_RECORD(record_name_lowercase, record_name_uppercase, struct_name) level.records->record_name_lowercase##_count = struct_name.record_name_lowercase##_table_count; \
level.records->record_name_lowercase##_table = NULL; \
if (struct_name.record_name_lowercase##_table_count) { \
	level.records->record_name_lowercase##_table = (NG_##record_name_uppercase##_RECORD*)SYSTEM_MALLOC(sizeof(NG_##record_name_uppercase##_RECORD) * struct_name.record_name_lowercase##_table_count); \
	if (!level.records->record_name_lowercase##_table) { \
		NGLog(NG_LOG_TYPE_ERROR, "NGReallocateLevel: Memory allocation failed!"); \
		return false; \
	} \
	memset(level.records->record_name_lowercase##_table, 0x00, sizeof(NG_##record_name_uppercase##_RECORD) * struct_name.record_name_lowercase##_table_count); \
} \

struct NG_TABLE_ALLOCATION_COUNT {
	uint32_t global_trigger_table_count = 0;
	uint32_t trigger_group_table_count = 0;
	uint32_t organizer_table_count = 0;
	uint32_t item_group_table_count = 0;
	uint32_t animation_table_count = 0;
	uint32_t multi_env_condition_table_count = 0;
	uint32_t test_position_table_count = 0;
	uint32_t elevator_table_count = 0;

	// Param
	uint32_t move_item_table_count = 0;
	uint32_t rotate_item_table_count = 0;
	uint32_t color_item_table_count = 0;
	uint32_t big_number_table_count = 0;
	uint32_t lightning_table_count = 0;
	uint32_t print_text_table_count = 0;
	uint32_t add_effect_table_count = 0;
	uint32_t color_rgb_table_count = 0;
	uint32_t windows_font_table_count = 0;
};

void NGFreeLevel(NG_LEVEL& level) {
	if (level.records) {
		NG_FREE_RECORD(global_trigger);
		NG_FREE_RECORD(trigger_group);
		NG_FREE_RECORD(organizer);
		NG_FREE_RECORD(item_group);
		NG_FREE_RECORD(animation);
		NG_FREE_RECORD(multi_env_condition);
		NG_FREE_RECORD(test_position);
		NG_FREE_RECORD(elevator);

		// Param
		NG_FREE_RECORD(move_item);
		NG_FREE_RECORD(rotate_item);
		NG_FREE_RECORD(color_item);
		NG_FREE_RECORD(big_number);
		NG_FREE_RECORD(lightning);
		NG_FREE_RECORD(print_text);
		NG_FREE_RECORD(add_effect);
		NG_FREE_RECORD(color_rgb);
		NG_FREE_RECORD(windows_font);

		SYSTEM_FREE(level.records);
	}
}

bool NGReallocateLevel(
    NG_LEVEL& level,
    NG_TABLE_ALLOCATION_COUNT &allocation_struct) {
	NGFreeLevel(level);

	level.records = (NG_LEVEL_RECORD_DATA*)SYSTEM_MALLOC(sizeof(NG_LEVEL_RECORD_DATA));

	if (level.records) {
		NG_ALLOCATE_RECORD(global_trigger, GLOBAL_TRIGGER, allocation_struct);
		NG_ALLOCATE_RECORD(trigger_group, TRIGGER_GROUP, allocation_struct);
		NG_ALLOCATE_RECORD(organizer, ORGANIZER, allocation_struct);
		NG_ALLOCATE_RECORD(item_group, ITEM_GROUP, allocation_struct);
		NG_ALLOCATE_RECORD(animation, ANIMATION, allocation_struct);
		NG_ALLOCATE_RECORD(multi_env_condition, MULTI_ENV_CONDITION, allocation_struct);
		NG_ALLOCATE_RECORD(test_position, TEST_POSITION, allocation_struct);
		NG_ALLOCATE_RECORD(elevator, ELEVATOR, allocation_struct);

		NG_ALLOCATE_RECORD(move_item, MOVE_ITEM, allocation_struct);
		NG_ALLOCATE_RECORD(rotate_item, ROTATE_ITEM, allocation_struct);
		NG_ALLOCATE_RECORD(color_item, COLOR_ITEM, allocation_struct);
		NG_ALLOCATE_RECORD(big_number, BIG_NUMBER, allocation_struct);
		NG_ALLOCATE_RECORD(lightning, LIGHTNING, allocation_struct);
		NG_ALLOCATE_RECORD(print_text, PRINT_TEXT, allocation_struct);
		NG_ALLOCATE_RECORD(add_effect, ADD_EFFECT, allocation_struct);
		NG_ALLOCATE_RECORD(color_rgb, COLOR_RGB, allocation_struct);
		NG_ALLOCATE_RECORD(windows_font, WINDOWS_FONT, allocation_struct);

		return true;
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "NGReallocateLevel: Memory allocation failed!");
		return false;
	}
}

char *NGGetString(int16_t string_id) {
	if (string_id >= 0) {
		// A STANDARD string is the language file's own entry at this RAW index:
		// TRNG's GetString (DLL 1.3.0.7 0x10041ef5) reads the exe's string
		// offset table [0x7FD154][id] into the string block [0x7FD198], as
		// GetCustomStringForTextID does. Until log 1219 this went through
		// GetFixedStringForTextID, which turns the port's TXT_ ENUM into a file
		// index (3 down above TXT_The_Gold_Mask, for a file without TR Times'
		// three extra strings) - a script's id is a file index already, so every
		// one above 41 read the string 3 before it: WindowsFont names above all
		// (Movement at the Monastery's "Verdana" came out as "Maiandra GD" and
		// its "Maiandra GD" as the menu word "Load"; Goddess of Time's "Verdana"
		// as "The Mirror of Dreams").
		if (string_id >= gfNumStrings) {
			NGLog(NG_LOG_TYPE_ERROR, "NGGetString: standard string %d is past the language file's %d", string_id, gfNumStrings);
		} else {
			return GetCustomStringForTextID(string_id);
		}
	} else {
		int16_t ng_string_id = string_id & ~(0x8000);
		if (ng_string_id < MAX_NG_STRINGS) {
			return ng_strings[ng_string_id];
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "MAX_NG_STRINGS exceeded!");
		}
	}

	return NULL;
}

// Customize=CUST_STATIC_TRANSPARENCY, per level (log 900): TRNG keeps the two
// values in the customize block (+0x521 glass, +0x525 ice, case 0x1006bc4e), and
// every level starts from the default block - the factory 0x80 / 0xd0 (0x100ba46a)
// or what [Title] set. Until log 900 they were two globals, so the last record in
// the script was every level's.
//
// Kept as TRNG keeps them: the ALPHA, word * 255 / 100 (log 901 - until then a
// percentage, which made the factory 50 / 81 % alpha 127 / 206 where TRNG draws
// 128 / 208). The drawer (0x100d69db, the static loop's hook) takes the glass
// value when the static's OCB has 8, else the ice value for 16, else 0xff, and
// writes it shifted into GlobalAlpha (exe 0x4AB7B8) - see PrintObjects.
struct NG_STATIC_TRANSPARENCY {
	uint16_t glass = 0x80;
	uint16_t ice = 0xd0;
};
static NG_STATIC_TRANSPARENCY ng_static_transparency_per_level[MAX_NG_LEVELS];

static const NG_STATIC_TRANSPARENCY &NGStaticTransparency() {
	static const NG_STATIC_TRANSPARENCY stock;
	return (gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) ? ng_static_transparency_per_level[gfCurrentLevel] : stock;
}

uint16_t NGStaticGlassAlpha() {
	return NGStaticTransparency().glass;
}

uint16_t NGStaticIceAlpha() {
	return NGStaticTransparency().ice;
}

// Exact RGB values aren't given by the manual for these named colors -
// these are reasonable, visually-tuned approximations (CL_GOLD in
// particular was already tuned against the real reference engine's own
// narration-text color earlier this session).
// See ng_text_format_* in the header. Initialised to IGNORE so that a level
// which sets no TextFormat= falls back to the manual's documented defaults
// (CL_WHITE, FT_BOTTOM_CENTER) rather than to whatever the previous level set.
uint8_t ng_text_type_color_per_level[MAX_NG_LEVELS][NG_TT_COUNT];
uint8_t ng_text_type_color[NG_TT_COUNT];

int32_t NGTextTypeColor(int32_t text_type, int32_t stock_color) {
	if (text_type < 0 || text_type >= NG_TT_COUNT) {
		return stock_color;
	}
	const uint8_t c = ng_text_type_color[text_type];
	return c == NG_TT_COLOR_UNSET ? stock_color : (int32_t)c;
}

uint16_t ng_text_format_color_cl_per_level[MAX_NG_LEVELS];
uint16_t ng_text_format_blink_time_per_level[MAX_NG_LEVELS];
uint16_t ng_text_format_flags_ft_per_level[MAX_NG_LEVELS];
uint16_t ng_text_format_size_sc_per_level[MAX_NG_LEVELS];
uint16_t ng_menu_size_sc = NG_TEXT_FORMAT_IGNORE;

// The SC_ -> size-byte table of the DLL (0x10168818, ten entries): 0x01 halve
// width, 0x04 double it, 0x02 halve height, 0x08 double it, 0x40 no accent
// marks (SC_ 7 = 0x43, "half size, no borders"), 0x10 LITTLE and 0x80 ATOMIC
// (SC_ 8 / 9). A value past the table reads the bytes behind it in the DLL -
// zero for 10 and 11, which is what Lair of the Monkey King's and Coyote
// Creek 2's SC_ 10 get; nothing here goes further.
uint8_t NGSizeByteForSC(uint16_t sc_value) {
	static const uint8_t NG_SC_TO_SIZE_BITS[10] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x08, 0x0c, 0x43, 0x10, 0x80 };
	return (sc_value < 10) ? NG_SC_TO_SIZE_BITS[sc_value] : 0;
}

// The menu texts' size bits. TextFormat='s SizeCharacterMenu does NOT go
// through that table: its parser (DLL 0x1006c2bd) is a switch over 0..6 giving
// 00 01 02 03 04 08 0C, and every other value - 7, 8, 9 and the 10 that Lair
// of the Monkey King and Coyote Creek 2 write - gives 0, normal size. So menu
// text can never carry the "no borders" bit (log 763 corrects 761, which had
// sent 7 through the table).
//
// The same switch converts the ammo counter's SizeCharacter: CUST_SHOW_AMMO_COUNTER
// is read by the same routine (0x1006c19b, the switch at 0x1006c2bd), which stores
// the size BYTE (+0xb) that the counter's text record carries to PrintString
// (0x100b9079 -> 0x100bf043, the font-size byte 0x1054d37a) - log 901.
uint8_t NGSizeByteForTextFormatSC(uint16_t sc_value) {
	return (sc_value <= 6) ? NGSizeByteForSC(sc_value) : 0;
}

static uint8_t NGMenuSizeBits() {
	if (T4P_GETENV("T4P_DEBUG_NO_MENU_SC")) {
		return 0;
	}
	return NGSizeByteForTextFormatSC(ng_menu_size_sc);
}
float NGMenuSizeScaleW() {
	const uint8_t b = NGMenuSizeBits();
	float f = 1.0F;
	if (b & 0x01) f *= 0.5F;
	if (b & 0x04) f *= 2.0F;
	return f;
}
float NGMenuSizeScaleH() {
	const uint8_t b = NGMenuSizeBits();
	float f = 1.0F;
	if (b & 0x02) f *= 0.5F;
	if (b & 0x08) f *= 2.0F;
	return f;
}
uint16_t ng_text_format_color_cl = NG_TEXT_FORMAT_IGNORE;
uint16_t ng_text_format_blink_time = NG_TEXT_FORMAT_IGNORE;
uint16_t ng_text_format_flags_ft = NG_TEXT_FORMAT_IGNORE;

NG_AMMO_COUNTER_SETTINGS ng_ammo_counter_per_level[MAX_NG_LEVELS];
NG_AMMO_COUNTER_SETTINGS ng_ammo_counter;

NG_CUST_BAR ng_cust_bars_per_level[MAX_NG_LEVELS][NG_BAR_TYPE_COUNT];

NG_CUST_PARALLEL_BARS ng_cust_parallel_bars_per_level[MAX_NG_LEVELS];

uint32_t NGResolveClColor(uint16_t cl_color) {
	uint32_t rgb = NGResolveClColorStock(cl_color);
	// A level that repainted this palette entry through FLEP moves the colour
	// with it - see NGFlepAdjustFontColor. No-op for a stock palette.
	return NGFlepAdjustFontColor((int32_t)cl_color, rgb);
}

static uint32_t NGResolveClColorStockImpl(uint16_t cl_color) {
	switch (cl_color) {
		case CL_BLINKING_WHITE:
		case CL_WHITE:
			return 0x00FFFFFF;
		case CL_RED:
			return 0x00DC2828;
		case CL_BLUE:
			return 0x004040FF;
		case CL_METAL:
			return 0x00C0C0C8;
		case CL_GOLD:
			return 0x00E0B040;
		case CL_DARKMETAL:
			return 0x00606068;
		case CL_YELLOW:
			return 0x00FFF000;
		default:
			return 0x00A0A0A0;
	}
}

uint32_t NGResolveClColorStock(uint16_t cl_color) {
	return NGResolveClColorStockImpl(cl_color);
}

// Does this level declare a plugin by name? The level's [Options] section lists
// its plugins (NG block 0x2b) as id -> name-string pairs, so this is what the
// script itself says will be loaded.
//
// It is a PROXY, and worth naming as one: the real engine decides behaviour by
// which callbacks a plugin registers and what its handlers return at runtime,
// and we cannot run a 32-bit Windows DLL to ask. Presence is the closest thing
// we can observe. See docs/unimplemented-and-open.md.
bool NGLevelDeclaresPlugin(const char *plugin_name) {
	if (!plugin_name) {
		return false;
	}

	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		if (!ng_plugins[i].is_enabled) {
			continue;
		}

		const char *declared = NGGetString(ng_plugins[i].ng_plugin_string_id);
		if (declared && strcmp(declared, plugin_name) == 0) {
			return true;
		}
	}

	return false;
}

// Does this level declare the plugin AND ship its DLL? This is the question that
// decides whether a plugin's behaviour exists at all, and it is NOT the same as
// NGLevelDeclaresPlugin: the [Options] Plugin= list is what NGLE recorded when
// the script was built, while the real engine loads `<name>.dll` from the game
// folder at startup. Authors routinely ship a script that names plugins they
// later dropped - Mists Of Avalon declares eight and ships three, and one of the
// five it does not ship is Plugin_ClassicInventory, which is why that game runs
// on the stock TR4 linear inventory in the original and must here too.
//
// Use this, not NGLevelDeclaresPlugin, for anything that reproduces a plugin's
// BEHAVIOUR. (The same principle the AssignSlot module already states: a slot
// bound to an un-shipped plugin is left inert, "which is the faithful result,
// since the real engine could not install behaviour for it either.")
// Which Plugin_ClassicInventory.dll does the game ship? Its record layouts are
// a BUILD question (see case 9 of the customize parser). Known builds, by file
// size: 667136 (2019-06-06, TRBiohazard) reads the OLD item-action record;
// 673280 (2019-08-31, Shadow of Darkness, Monastery), 692224 / 692736 / 693248
// (2020 and later: Monkey King, Cleopatra, ABC, Kitten, Louvre) read the one in
// the cached source - the 2019-08 and 2020 builds were checked in the DLL, the
// others share the 2020 layout by size and date.
static long NGCinvPluginDllSize() {
	static long cached = -2;
	if (cached == -2) {
		cached = -1;
		if (T4PFileExists("Plugin_ClassicInventory.dll")) {
			if (FILE *dll = T4PFileOpen("Plugin_ClassicInventory.dll")) {
				fseek(dll, 0, SEEK_END);
				cached = ftell(dll);
				fclose(dll);
			}
		}
	}
	return cached;
}

bool NGCinvPluginHasOldActionRecord() {
	static int32_t cached = -1;
	if (cached < 0) {
		const long size = NGCinvPluginDllSize();
		cached = (size == 667136) ? 1 : 0;
		if (cached) {
			NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: this game ships the plugin build of 2019-06 (%ld bytes) - its CUST_CINV_ITEM_ACTION records are read in that build's layout", size);
		}
	}
	return cached == 1;
}

// The two 2019 builds (1.1.0.0, 2019-06, TRBiohazard; 1.1.1.0, 2019-08, Shadow of
// Darkness and the Monastery): CUST_CINV_DISPLAY has three fields there, no
// AlwaysShowAmmo (log 956).
bool NGCinvPluginIsBuild2019() {
	const long size = NGCinvPluginDllSize();
	return size == 667136 || size == 673280;
}

bool NGLevelPluginIsLoaded(const char *plugin_name) {
	if (!plugin_name) {
		return false;
	}

	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		if (!ng_plugins[i].is_enabled || !ng_plugins[i].dll_present) {
			continue;
		}

		const char *declared = NGGetString(ng_plugins[i].ng_plugin_string_id);
		if (declared && strcmp(declared, plugin_name) == 0) {
			return true;
		}
	}

	return false;
}

char *NGGetPluginString(int32_t plugin_id) {
	if (plugin_id >= 0 && plugin_id < MAX_NG_PLUGINS) {
		if (ng_plugins[plugin_id].is_enabled) {
			return NGGetString(ng_plugins[plugin_id].ng_plugin_string_id);
		}
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "NGGetPluginString: plugin id %d is outside the plugin table (0..%d)", (int32_t)plugin_id, MAX_NG_PLUGINS - 1);
	}

	return NULL;
}

// -1 = no built-in implementation (T4PlusFindRegisteredPluginByName's "none", and
// every slot's initialiser). Until log 1006 an id outside the table returned 0 -
// the registry's first entry - so the TriggerGroup performer ran such a plugin's
// record as one of TRNG's own flipeffects; and an id of 0x8000 or more arrived
// here negative and read in front of the table. No installed script has either.
int32_t NGGetT4PluginID(int32_t plugin_id) {
	if (plugin_id >= 0 && plugin_id < MAX_NG_PLUGINS) {
		return ng_plugins[plugin_id].t4plus_plugin;
	}

	NGLog(NG_LOG_TYPE_ERROR, "NGGetT4PluginID: plugin id %d is outside the plugin table (0..%d)", plugin_id, MAX_NG_PLUGINS - 1);
	return -1;
}

void NGScriptCleanup() {
	for (int32_t i = 0; i < MAX_NG_LEVELS; i++) {
		NGFreeLevel(ng_levels[i]);
	}

	for (int32_t i = 0; i < MAX_NG_STRINGS; i++) {
		if (ng_strings[i]) {
			SYSTEM_FREE(ng_strings[i]);
			ng_strings[i] = NULL;
		}
	}
}

#define NG_LOAD_RECORD_TABLE(record_name_lowercase, record_name_uppercase) for (int32_t i = 0; i < ng_levels[level].records->record_name_lowercase##_count; i++) { \
uint32_t id = ng_levels[level].records->record_name_lowercase##_table[i].record_id; \
memcpy(&current_##record_name_lowercase##s[id], &ng_levels[level].records->record_name_lowercase##_table[i].record, sizeof(NG_##record_name_uppercase)); \
}

bool NGTestPositionDefined(int32_t id) {
	if (gfCurrentLevel >= MAX_NG_LEVELS || !ng_levels[gfCurrentLevel].records)
		return false;
	const auto *records = ng_levels[gfCurrentLevel].records;
	for (int32_t i = 0; i < records->test_position_count; i++) {
		if ((int32_t)records->test_position_table[i].record_id == id)
			return true;
	}
	return false;
}

bool NGBarDrawAlways(NG_BAR_TYPE bar_type) {
	if (!ng_script_is_trng || gfCurrentLevel >= MAX_NG_LEVELS || bar_type >= NG_BAR_TYPE_COUNT)
		return false;

	const NG_CUST_BAR &bar = ng_cust_bars_per_level[gfCurrentLevel][bar_type];
	bool always = bar.set && (bar.flags & NG_FBAR_DRAW_ALWAYS);

	if (const char *force = T4P_GETENV("T4P_DEBUG_BARS_ALWAYS"))
		always = atoi(force) != 0;

	return always;
}

bool NGCustBarColor(const NG_CUST_BAR &bar, int32_t which, uint32_t *rgb) {
	if ((which == 1 ? bar.id_color1 : bar.id_color2) == 0xffff) {
		return false;
	}
	*rgb = which == 1 ? bar.rgb1 : bar.rgb2;
	return true;
}

// The ColorRGB= a script record names, as TRNG reads it: its reader goes through a
// level's commands in order and starts each level with an empty table (0x1006d5f0), so
// only the colours typed ABOVE the record count, the last one of an id (log 1049; the
// darts did it from the start). `unknown` is what the record's reader takes for an id it
// does not find - green at 0x1007cda2 (bars, darts, lightning), the caller's own at
// 0x1006c3e9 (fonts, sprites). TRNG logs it as a script error; it is the script's, not
// ours - a print line, so the load log's error count keeps meaning "the port lacks
// something".
static uint32_t NGScriptColorRGB(const NG_LEVEL_RECORD_TABLES *tables, uint16_t id, uint32_t unknown, const char *what, int32_t level) {
	for (int32_t k = (int32_t)tables->level_color_rgb_count - 1; k >= 0; k--) {
		if (tables->level_color_rgb_table[k].record_id == id) {
			const NG_COLOR_RGB &rec = tables->level_color_rgb_table[k].record;
			return ((uint32_t)rec.r << 16) | ((uint32_t)rec.g << 8) | (uint32_t)rec.b;
		}
	}
	NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: %s names ColorRGB %u, which is not defined above it - %06x, as TRNG (level %d)", what, id, unknown, level);
	return unknown;
}

// One engine bar of one level (the health, sprint, air and loading bar): the level's
// CUST_BAR record into the mod-config block its drawer reads.
static void NGPublishEngineBar(MOD_LEVEL_BARS_INFO *bars, uint32_t level, int32_t type, const NG_CUST_BAR &b) {
	MOD_LEVEL_BAR_INFO *target = NULL;
	switch (type) {
		case BAR_HEALTH:     target = &bars->health_bar; break;
		case BAR_DASH:       target = &bars->sprint_bar; break;
		case BAR_AIR:        target = &bars->air_bar; break;
		case BAR_LOAD_LEVEL: target = &bars->loading_bar; break;
		default:
			// BAR_CUSTOM1..4 have no MOD_LEVEL_BAR_INFO to publish into,
			// and want one: they are drawn straight from this record by
			// trng_custom_bar.cpp, because unlike the four engine bars
			// their geometry, colours AND value source all come from the
			// CUST_BAR line and nothing else. Nothing to do here.
			return;
	}

	// A customized bar takes TRNG's LOOK wholesale, not just the fields
	// the record sets. Geometry: IGNORE means "the original position and
	// size of the bar" (manual, CUST_BAR) - the ORIGINAL is TRNG's
	// default table (640x480 space), which for the dash and air bars
	// (right-hand side) differs from this port's own defaults:
	//
	//     HealthBar 8,8 150x12   DashBar 481,8 150x12
	//     AirBar 481,26 150x12   LoadBar 20,444 600x15
	static const struct { uint32_t x, y, w, h; } TRNG_BAR_DEFAULTS[4] = {
		{8, 8, 150, 12},     // BAR_HEALTH
		{481, 8, 150, 12},   // BAR_DASH
		{481, 26, 150, 12},  // BAR_AIR
		{20, 444, 600, 15},  // BAR_LOAD_LEVEL
	};
	// The config height is TRNG's SizeY, the TOTAL on-screen height: the
	// drawers (S_GetHealthBarRect and its siblings) already pass
	// `height / 2` to DoBar/DoBarCustom, which draw two stacked halves.
	// This used to divide by two HERE as well, so every customized
	// engine bar came out half as tall as authored - 6 units for a 12
	// - while a BAR_CUSTOM1 of SizeY 12 (drawn from its own record) came
	// out 12. In TRNG both go through the same tomb4.exe DoBar with the
	// same SizeY (the health bar pushes 0xC at 0x47B5C2, the custom bar
	// its record's byte at 0x100bf36a), so they cannot differ. Mists of
	// Avalon's "Serpent HP" bar sits right under the health bar and made
	// the mismatch visible (log 574).
	target->x = (b.org_x >= 0) ? (uint32_t)b.org_x : TRNG_BAR_DEFAULTS[type].x;
	target->y = (b.org_y >= 0) ? (uint32_t)b.org_y : TRNG_BAR_DEFAULTS[type].y;
	target->width = (b.size_x >= 0) ? (uint32_t)b.size_x : TRNG_BAR_DEFAULTS[type].w;
	target->height = (b.size_y >= 0) ? (uint32_t)b.size_y : TRNG_BAR_DEFAULTS[type].h;
	// IGNORE means "the original position" - not the table's x / y above
	// (480-line snapshots, read by no drawer) but the exe's live formula
	// (see MOD_LEVEL_BAR_INFO::stock_x): TRNG's patches 0xBB / 0xBD / 0xBC
	// (health / sprint / air) substitute a coordinate only when the
	// record's own field is not -1, each axis on its own. The sprint and
	// air bar honour this since log 986.
	target->stock_x = (b.org_x < 0);
	target->stock_y = (b.org_y < 0);

	// The two colours. TRNG keeps a record per engine bar that starts out
	// with the exe's own pair (table 0x10241260: main ffff0000 / ff00ff00 /
	// ff0000ff / ff9f1f80, second ff000000) and writes it over the operands
	// of the bar's DoBar call at level load (0x100b930a): IdColor1, "the
	// color of the full bar", is the MAIN colour - DoBar's 7th argument -
	// and IdColor2 the 6th. What the two arguments LOOK like is DoBar's
	// business: stock tomb4 shades from the 6th at the top and bottom edge
	// to the 7th along the middle; FLEP's "Stylish static bars" runs from
	// the 6th at the left end to the 7th at the right (drawbars.cpp, log
	// 752). The horizontal ramp this used to build for every game was that
	// patch, measured on Another Bloody Christmas (logs 267-269).
	static const uint32_t STOCK_MAIN[4] = { 0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFF9F1F80 };
	target->ng_colors = true;
	target->ng_c2 = STOCK_MAIN[type];
	target->ng_c1 = 0xFF000000;
	uint32_t bar_rgb = 0;
	if (NGCustBarColor(b, 1, &bar_rgb)) {
		target->ng_c2 = 0xff000000u | bar_rgb;
	}
	if (NGCustBarColor(b, 2, &bar_rgb)) {
		target->ng_c1 = 0xff000000u | bar_rgb;
	}

	// FBAR_SOUND_BAR_ANIM: patches 0xBA-0xBD (1.3.0.7 0x100d7042 ..) call DoSlider with
	// DoBar's seven arguments and the mask colour (0x10004507).
	target->ng_slider = (b.flags & NG_FBAR_SOUND_BAR_ANIM) != 0;
	target->ng_slider_mask = 0xff000000u | b.extra_long;

	if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
		fprintf(stderr, "CUST_BAR applied: level=%u type=%d -> x=%u y=%u w=%u h=%u c1=%#010x c2=%#010x\n",
		        level, type, target->x, target->y, target->width, target->height,
		        target->ng_c1, target->ng_c2);
		fflush(stderr);
	}
}

// Apply this level's Customize=CUST_BAR commands to the mod-config bar blocks
// the renderer actually reads.
//
// Idempotent - re-running it for the same level writes the same values.
static void NGApplyCustBars(uint32_t level) {
	if (level >= MAX_NG_LEVELS) {
		return;
	}

	MOD_LEVEL_BARS_INFO *bars = get_game_mod_level_bars_info(level);
	if (!bars) {
		return;
	}

	for (int32_t type = 0; type < NG_BAR_TYPE_COUNT; type++) {
		const NG_CUST_BAR &b = ng_cust_bars_per_level[level][type];
		if (!b.set) {
			continue;
		}

		if (type == BAR_DAMAGE || type == BAR_COLD) {
			// The damage/cold indirect bars have no MOD_LEVEL_BAR_INFO slot -
			// they are always visible (driven by being in a damage/cold room,
			// not by flipeffect 331/332). Damage= itself carries no
			// position/size fields; the colours of this record count before
			// Damage='s own BarColor (NG_DAMAGE_SETUP, log 1049).
			NG_DAMAGE_SETUP *setup = (type == BAR_DAMAGE) ? &current_damage_room_setup : &current_cold_water_setup;
			setup->org_x = b.org_x;
			setup->org_y = b.org_y;
			setup->size_x = b.size_x;
			setup->size_y = b.size_y;
			setup->has_bar_rgb1 = NGCustBarColor(b, 1, &setup->bar_rgb1);
			NGCustBarColor(b, 2, &setup->bar_rgb2);
			setup->slider = (b.flags & NG_FBAR_SOUND_BAR_ANIM) && is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
			setup->slider_mask = b.extra_long;

			if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
				fprintf(stderr, "CUST_BAR applied: level=%u type=%d (%s) -> org=(%d,%d) size=(%d,%d) colour 1 %s %06x, colour 2 %06x\n",
				        level, type, (type == BAR_DAMAGE) ? "BAR_DAMAGE" : "BAR_COLD",
				        setup->org_x, setup->org_y, setup->size_x, setup->size_y, setup->has_bar_rgb1 ? "its own" : "Damage='s",
				        setup->has_bar_rgb1 ? setup->bar_rgb1 : setup->bar_color, setup->bar_rgb2);
				fflush(stderr);
			}
			continue;
		}

		NGPublishEngineBar(bars, level, type, b);
	}
}

// The loading bar of a level that is NOT loaded yet (log 1034). TRNG reads a level's
// script before tomb4 loads the level (0x10081791, called at 0x450E07 whenever the
// gameflow turns to a level, the title and a loaded savegame's included) and writes the
// bars into the exe at the end of that (0x100b9277), so the bar that fills while a level
// loads is that level's own. Here the rest of the script is read with the level file,
// after the loading screen; this is the one record the screen needs.
void NGPublishLoadingBar(int32_t level) {
	if (!ng_script_is_trng || level < 0 || level >= MAX_NG_LEVELS)
		return;

	const NG_CUST_BAR &b = ng_cust_bars_per_level[level][BAR_LOAD_LEVEL];
	MOD_LEVEL_BARS_INFO *bars = get_game_mod_level_bars_info(level);
	if (b.set && bars)
		NGPublishEngineBar(bars, (uint32_t)level, BAR_LOAD_LEVEL, b);
}

// A level can use Plugin_ClassicInventory with NO CUST_CINV_* records at all - it
// then runs on the plugin's built-in defaults (Movement At The Monastery does
// exactly this). NOTE: this comment used to name Mists Of Avalon as the example,
// and that was the bug - MoA declares the plugin in its script but never ships
// Plugin_ClassicInventory.dll, so the original runs the stock linear inventory.
// The gate below is NGLevelPluginIsLoaded for exactly that reason.
// The ring must still replace the inventory: it's the plugin being LOADED that does
// that, not the presence of config records (those only tune rings/items/camera). Our
// per-level config is marked "present" only when a CUST_CINV_* record is parsed, so a
// defaults-only level would otherwise fall back to the stock linear inventory. Here,
// once the level's CUST_CINV records (if any) have been read, activate the ring with
// defaults for any level that declares the plugin but configured nothing. Levels that
// DO ship CUST_CINV records already have present set, and an explicit CINV_FALSE there
// is left untouched (this only fires when nothing set present).
static void NGEnsureClassicInventoryActive(uint32_t level) {
	if (level >= MAX_NG_LEVELS) {
		return;
	}
	if (!NGLevelPluginIsLoaded("Plugin_ClassicInventory")) {
		return;
	}
	NGCinvConfig *c = NGCinvForLevel((int32_t)level);
	if (c && !c->present) {
		NGCinvSetEnabled((int32_t)level, true);   // present + enabled; defaults for the rest
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_DEFAULT_ACTIVE: level=%u declares Plugin_ClassicInventory, no CUST_CINV -> ring active with defaults\n", level);
			fflush(stderr);
		}
	}
}

// Does the CUST_SHATTER_SPECIFIC list for the current level contain this
// value? (Ammunition slots for gunfire, the breaker's own slot elsewhere.)
static bool NGShatterSpecificListContains(int32_t value) {
	if (gfCurrentLevel >= MAX_NG_LEVELS)
		return false;
	const NG_LEVEL &lvl = ng_levels[gfCurrentLevel];
	for (int32_t i = 0; i < lvl.shatter_specific_count; i++) {
		if (lvl.shatter_specific_ammo[i] == value)
			return true;
	}
	return false;
}

// TRNG's two per-static shatter rules, as the DLL has them at each of its
// eight sites (log 833). Every site first asks "is the static in the shatter
// range" - that stays with the caller (the per-level `*_can_shatter` tables).
//
//   OCB 0x2000, "shatter specific": breaks only when a number is in the
//     Customize=CUST_SHATTER_SPECIFIC list (0x100d394e). The number is the
//     ammunition slot of what Lara holds (pistols 350, revolver 367, uzi 352,
//     shotgun 354 / 355, grenade gun 362..364, crossbow 357..359 - of the
//     loaded-ammunition bits the HIGHEST wins), or the slot of whoever breaks
//     it: skeleton 35, sphinx 49, knight templar 61, a child grenade 365,
//     the vehicle Lara rides.
//   OCB 0x400 without 0x1000, "hard shatter" (with 0x1000 the bits are the
//     scale): a bullet breaks it only from the shotgun on (gun type >= 4);
//     a bolt only while explosive bolts are LOADED (the DLL asks Lara's
//     crossbow byte, not the bolt); a skeleton and a knight never; a grenade,
//     the sphinx and a vehicle are not asked.
//
// The flagged test comes first and decides alone - a static with both flags
// is never asked the hard one.
static bool NGStaticIsShatterSpecific(const MESH_INFO *mesh) {
	return (mesh->Flags & NG_STATIC_OCB_SHATTER_SPECIFIC) != 0;
}

static bool NGStaticIsHardShatter(const MESH_INFO *mesh) {
	return !(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_HARD_SHATTER);
}

// 0x100d394e with its second argument 1: the slot of the ammunition loaded
// in the weapon in Lara's hands; 0 = none, and then nothing is granted.
static int32_t NGHeldAmmoSlot() {
	int32_t slot = 0;

	switch (lara.gun_type) {
		case WEAPON_PISTOLS:  slot = PISTOLS_AMMO_ITEM; break;
		case WEAPON_REVOLVER: slot = SIXSHOOTER_AMMO_ITEM; break;
		case WEAPON_UZI:      slot = UZI_AMMO_ITEM; break;
		case WEAPON_SHOTGUN:
			slot = (lara.shotgun_type_carried & W_AMMO1) ? SHOTGUN_AMMO1_ITEM : SHOTGUN_AMMO2_ITEM;
			break;
		case WEAPON_GRENADE:
			if (lara.grenade_type_carried & W_AMMO1) slot = GRENADE_GUN_AMMO1_ITEM;
			if (lara.grenade_type_carried & W_AMMO2) slot = GRENADE_GUN_AMMO2_ITEM;
			if (lara.grenade_type_carried & W_AMMO3) slot = GRENADE_GUN_AMMO3_ITEM;
			break;
		case WEAPON_CROSSBOW:
			if (lara.crossbow_type_carried & W_AMMO1) slot = CROSSBOW_AMMO1_ITEM;
			if (lara.crossbow_type_carried & W_AMMO2) slot = CROSSBOW_AMMO2_ITEM;
			if (lara.crossbow_type_carried & W_AMMO3) slot = CROSSBOW_AMMO3_ITEM;
			break;
		default: break;
	}

	return slot;
}

static bool NGShatterTrace(const char *who, const MESH_INFO *mesh, bool allowed) {
	if (T4P_GETENV("T4P_DEBUG_SHATTER_RULES")) {
		fprintf(stderr, "[SHATTER RULE] %s static=%d flags=0x%04x specific=%d hard=%d gun=%d held_ammo=%d -> %s\n", who,
		        mesh->static_number, mesh->Flags, NGStaticIsShatterSpecific(mesh), NGStaticIsHardShatter(mesh),
		        lara.gun_type, NGHeldAmmoSlot(), allowed ? "breaks" : "holds");
		fflush(stderr);
	}

	return allowed;
}

static bool NGShatterRulesOff() {
	return !get_game_mod_global_info()->trng_statics_extended_ocb;
}

// A bullet (ObjectOnLOS2, patch at exe 0x44CFF3 -> DLL 0x100d6b3b).
bool NGShatterSpecificAllowsGunfire(MESH_INFO *mesh) {
	if (NGShatterRulesOff())
		return true;

	bool allowed = true;

	if (NGStaticIsShatterSpecific(mesh)) {
		const int32_t slot = NGHeldAmmoSlot();
		allowed = slot && NGShatterSpecificListContains(slot);
	} else if (NGStaticIsHardShatter(mesh))
		allowed = lara.gun_type >= WEAPON_SHOTGUN;

	return NGShatterTrace("gunfire", mesh, allowed);
}

// A crossbow bolt (TRNG's bolt control, 0x1001b5d0).
bool NGShatterAllowsBolt(MESH_INFO *mesh) {
	if (NGShatterRulesOff())
		return true;

	bool allowed = true;

	if (NGStaticIsShatterSpecific(mesh)) {
		const int32_t slot = NGHeldAmmoSlot();
		allowed = slot && NGShatterSpecificListContains(slot);
	} else if (NGStaticIsHardShatter(mesh))
		allowed = (lara.crossbow_type_carried & W_AMMO3) != 0;

	return NGShatterTrace("bolt", mesh, allowed);
}

// A grenade (ControlGrenade, DLL 0x100db04e): a child of a cluster grenade
// (item_flags[2] == 1) asks for its own slot, any other for what Lara holds.
// A hard-shatter static is not asked - every grenade breaks it.
bool NGShatterAllowsGrenade(MESH_INFO *mesh, ITEM_INFO *grenade) {
	if (NGShatterRulesOff())
		return true;

	bool allowed = true;

	if (NGStaticIsShatterSpecific(mesh)) {
		const int32_t slot = grenade->item_flags[2] == 1 ? GRENADE : NGHeldAmmoSlot();
		allowed = slot && NGShatterSpecificListContains(slot);
	}

	return NGShatterTrace("grenade", mesh, allowed);
}

// A creature or a vehicle: the skeleton (patch 0xA6, DLL 0x100d6c10), the
// knight templar (patch 0xA7, 0x100d6c6a) - both refused by a hard-shatter
// static - and the sphinx (0x100db12c), which is not asked the hard test.
bool NGShatterAllowsCreature(MESH_INFO *mesh, int32_t slot) {
	if (NGShatterRulesOff())
		return true;

	bool allowed = true;

	if (NGStaticIsShatterSpecific(mesh))
		allowed = NGShatterSpecificListContains(slot);
	else if (NGStaticIsHardShatter(mesh) && slot != SPHINX)
		allowed = false;

	return NGShatterTrace("creature", mesh, allowed);
}

// The vehicle Lara rides (jeep 0x100db0f2 -> exe 0x467983, and 0x100db0b8;
// test 0x100d3afd): its own slot must be listed; with no vehicle the DLL
// grants. No hard test.
bool NGShatterAllowsVehicle(MESH_INFO *mesh) {
	if (NGShatterRulesOff())
		return true;

	bool allowed = true;

	if (NGStaticIsShatterSpecific(mesh) && lara.vehicle != NO_ITEM)
		allowed = NGShatterSpecificListContains(items[lara.vehicle].object_number);

	return NGShatterTrace("vehicle", mesh, allowed);
}

// The rolling ball (log 840). TRNG's patch 0x5F at the end of
// ControlRollingBall (exe 0x415511 -> DLL 0x100d5aa3) calls the MOTORBIKE's
// BikeCollideStaticObjects for a moving ball with OCB 0x10, and that
// routine's "shatter specific" test (patch 0x160 -> 0x100d3afd) lets the
// static break when Lara rides no vehicle - and otherwise asks the list for
// HER vehicle, which has nothing to do with the ball. By the port's ruling
//  that side effect of the borrowed routine is an error: a rolling
// ball always breaks such a static. (Until log 840 this asked the list for
// 61, the knight templar's slot - a rule with no source.)
bool NGShatterSpecificAllowsSweep(MESH_INFO *mesh) {
	return NGShatterTrace("rolling ball", mesh, true);
}

void NGLoadTablesForLevel(uint32_t level) {
	ng_text_format_color_cl = (level < MAX_NG_LEVELS) ? ng_text_format_color_cl_per_level[level] : NG_TEXT_FORMAT_IGNORE;
	ng_text_format_blink_time = (level < MAX_NG_LEVELS) ? ng_text_format_blink_time_per_level[level] : NG_TEXT_FORMAT_IGNORE;
	ng_text_format_flags_ft = (level < MAX_NG_LEVELS) ? ng_text_format_flags_ft_per_level[level] : NG_TEXT_FORMAT_IGNORE;
	// Sticky, as TRNG's is: IGNORE keeps whatever the last level set.
	if (level < MAX_NG_LEVELS && ng_text_format_size_sc_per_level[level] != NG_TEXT_FORMAT_IGNORE) {
		ng_menu_size_sc = ng_text_format_size_sc_per_level[level];
	}
	ng_ammo_counter = (level < MAX_NG_LEVELS) ? ng_ammo_counter_per_level[level] : NG_AMMO_COUNTER_SETTINGS();
	if (level < MAX_NG_LEVELS) {
		memcpy(ng_text_type_color, ng_text_type_color_per_level[level], NG_TT_COUNT);
	} else {
		memset(ng_text_type_color, NG_TT_COLOR_UNSET, NG_TT_COUNT);
	}

	// T4P_DEBUG_CUSTOMIZE_LEVEL=1: what this level ends up with from the Customize
	// categories a [Title] record carries (log 900) - the title's record, then the
	// level's own, field by field.
	if (T4P_GETENV("T4P_DEBUG_CUSTOMIZE_LEVEL") && level < MAX_NG_LEVELS) {
		const NG_AMMO_COUNTER_SETTINGS &ac = ng_ammo_counter_per_level[level];
		const NG_CUST_PARALLEL_BARS &pb = ng_cust_parallel_bars_per_level[level];
		const NG_STATIC_TRANSPARENCY &st = ng_static_transparency_per_level[level];
		fprintf(stderr, "CUSTOMIZE_LEVEL %u: ammo counter %s colour %#x ft %#x blink %#x sc %#x showc %#x; parallel bars flags %#x speed %d turns %d; "
		        "static glass alpha %u ice alpha %u\n", level, ac.enabled ? "on" : "off", ac.color_cl, ac.flags_ft, ac.blink_time, ac.size_sc,
		        ac.showc_flags, pb.flags, pb.speed_for_slide, pb.max_turns, st.glass, st.ice);
		static const int32_t light_slots[3] = { AMBER_LIGHT, WHITE_LIGHT, BLINKING_LIGHT };
		for (int32_t i = 0; i < 3; i++) {
			const NG_LIGHT_OBJECT *lo = NGLightObject(light_slots[i]);
			fprintf(stderr, "CUSTOMIZE_LEVEL %u: light slot %d colour %d %d %d intensity %d time %d\n", level, light_slots[i], lo->r, lo->g, lo->b,
			        lo->intensity, lo->time);
		}
		const NG_HARPOON *hp = NGHarpoon();
		fprintf(stderr, "CUSTOMIZE_LEVEL %u: harpoon %s flags %#x speed %d gravity %d\n", level, hp->enabled ? "on" : "off", hp->flags, hp->speed,
		        hp->gravity);
		for (int32_t type = 0; type < NG_BAR_TYPE_COUNT; type++) {
			const NG_CUST_BAR &b = ng_cust_bars_per_level[level][type];
			if (b.set) {
				fprintf(stderr, "CUSTOMIZE_LEVEL %u: bar %d flags %#x org %d,%d size %d,%d colours %#x %#x extra %#x%s\n", level, type, b.flags, b.org_x,
				        b.org_y, b.size_x, b.size_y, b.id_color1, b.id_color2, b.extra, b.from_title ? " (title's)" : "");
			}
		}
		const MOD_LEVEL_WEAPON_INFO *wi = get_game_mod_level_weapon_info(level);
		for (int32_t i = 0; i < 9; i++) {
			const MOD_LEVEL_WEAPON_CUSTOMIZATION &c = wi->weapon_customization[i];
			if (c.sound_for_shot != -1 || c.frames_for_recharge != -1 || c.durate_flash != -1 || c.max_distance_for_aiming != -1 ||
			    c.frame_to_take_weapon != -1 || c.random != -1 || c.v_position_of_weapon != -1 || c.unknown != -1 ||
			    c.frame_counter != -1 || c.frame_min_range != -1 || c.frame_max_range != -1) {
				fprintf(stderr, "CUSTOMIZE_LEVEL %u: weapon %d sound %d recharge %d flash %d aim %d take %d random %d vpos %d aim_speed %d frames %d/%d/%d\n", level, i,
				        c.sound_for_shot, c.frames_for_recharge, c.durate_flash, c.max_distance_for_aiming, c.frame_to_take_weapon, c.random,
				        c.v_position_of_weapon, c.unknown, c.frame_counter, c.frame_min_range, c.frame_max_range);
			}
		}
		fflush(stderr);
	}

	memset(&current_global_triggers, 0x00, sizeof(current_global_triggers));
	NGResetTriggerGroupPool();
	memset(&current_organizers, 0x00, sizeof(NG_ORGANIZER)* MAX_NG_ORGANIZERS);
	memset(&current_item_groups, 0x00, sizeof(NG_ITEM_GROUP)* MAX_NG_ITEM_GROUPS);
	memset(&current_animations, 0x00, sizeof(NG_ANIMATION) * MAX_NG_ANIMATIONS);
	memset(&current_multi_env_conditions, 0x00, sizeof(NG_MULTI_ENV_CONDITION) * MAX_NG_MULTI_ENV_CONDITIONS);
	memset(&current_test_positions, 0x00, sizeof(NG_TEST_POSITION) * MAX_NG_TEST_POSITIONS);

	// Params
	memset(&current_move_items, 0x00, sizeof(NG_MOVE_ITEM) * MAX_NG_MOVE_ITEMS);
	// NG_ROTATE_ITEM, not NG_MOVE_ITEM - the latter is 16 bytes against this
	// struct's 20, so the old sizeof left each record's trailing moving_sound and
	// final_sound fields carrying the previous level's values.
	memset(&current_rotate_items, 0x00, sizeof(NG_ROTATE_ITEM) * MAX_NG_ROTATE_ITEMS);
	// NOT a blanket memset-to-zero semantically: NG_COLOR_ITEM's colour ids use
	// 0xffff as "IGNORE", so a zeroed record reads as "use ColorRGB id 0". That is
	// harmless only because a record is never consulted unless flipeffect 191 names
	// its id, and NGStartStaticColor validates before using it.
	memset(&current_color_items, 0x00, sizeof(NG_COLOR_ITEM) * MAX_NG_COLOR_ITEMS);
	memset(&current_big_numbers, 0x00, sizeof(NG_BIG_NUMBER) * MAX_NG_BIG_NUMBERS);
	for (int32_t i = 0; i < NG_LIGHTNING_SLOTS; i++) {
		current_lightnings[i] = NG_LIGHTNING();
		current_lightning_defined[i] = false;
	}

	// NOT a blanket memset for these three: NG_PRINT_TEXT/NG_COLOR_RGB/
	// NG_WINDOWS_FONT use 0xffff/-1 "unset" sentinels (see their struct
	// comments in trng_script_parser.h), not zero - a raw memset would make
	// every unauthored id look like a real record with id/name 0 to any
	// code that scans these tables by id (e.g. trng_ttf_font.cpp's
	// ResolveLevelPreferredFontName), rather than reporting "not present".
	for (int32_t i = 0; i < MAX_NG_PRINT_TEXTS; i++) {
		current_print_texts[i] = NG_PRINT_TEXT();
	}
	for (int32_t i = 0; i < MAX_NG_COLOR_RGB; i++) {
		if (i < MAX_NG_ADD_EFFECTS) current_add_effects[i] = NG_ADD_EFFECT();
		current_color_rgbs[i] = NG_COLOR_RGB();
	}
	for (int32_t i = 0; i < MAX_NG_WINDOWS_FONTS; i++) {
		current_windows_fonts[i] = NG_WINDOWS_FONT();
	}


	if (ng_levels[level].records) {
		NG_LOAD_RECORD_TABLE(global_trigger, GLOBAL_TRIGGER)
		// Not NG_LOAD_RECORD_TABLE: that macro subscripts an id-indexed array,
		// and trigger groups are pooled (see NGCreateTriggerGroup).
		for (int32_t i = 0; i < ng_levels[level].records->trigger_group_count; i++) {
			uint32_t id = ng_levels[level].records->trigger_group_table[i].record_id;
			NG_TRIGGER_GROUP *group = NGCreateTriggerGroup(id);
			if (!group) {
				NGLog(NG_LOG_TYPE_ERROR, "NGLoadTablesForLevel: TriggerGroup pool full, dropping id %u (level %u)", id, level);
				continue;
			}
			memcpy(group, &ng_levels[level].records->trigger_group_table[i].record, sizeof(NG_TRIGGER_GROUP));
		}
		if (T4P_GETENV("T4P_DEBUG_TG_LOAD")) {
			fprintf(stderr, "TGLOAD: level %d trigger_group_count=%u global_trigger_count=%u organizer_count=%u\n",
			        level, ng_levels[level].records->trigger_group_count,
			        ng_levels[level].records->global_trigger_count,
			        ng_levels[level].records->organizer_count);
			fflush(stderr);
		}
		NG_LOAD_RECORD_TABLE(organizer, ORGANIZER);
		NG_LOAD_RECORD_TABLE(item_group, ITEM_GROUP);
		NG_LOAD_RECORD_TABLE(animation, ANIMATION);
		NG_LOAD_RECORD_TABLE(multi_env_condition, MULTI_ENV_CONDITION);
		NG_LOAD_RECORD_TABLE(test_position, TEST_POSITION);

		NG_LOAD_RECORD_TABLE(move_item, MOVE_ITEM);
		NG_LOAD_RECORD_TABLE(rotate_item, ROTATE_ITEM);
		NG_LOAD_RECORD_TABLE(color_item, COLOR_ITEM);
		NG_LOAD_RECORD_TABLE(big_number, BIG_NUMBER);
		NG_LOAD_RECORD_TABLE(lightning, LIGHTNING);
		NG_LOAD_RECORD_TABLE(print_text, PRINT_TEXT);
		NG_LOAD_RECORD_TABLE(add_effect, ADD_EFFECT);
		NG_LOAD_RECORD_TABLE(color_rgb, COLOR_RGB);
		NG_LOAD_RECORD_TABLE(windows_font, WINDOWS_FONT);

		for (int32_t i = 0; i < ng_levels[level].records->lightning_count; i++)
			current_lightning_defined[ng_levels[level].records->lightning_table[i].record_id] = true;
	}

	if (level < MAX_NG_LEVELS) {
		current_damage_room_setup = ng_level_damage_setups[level][0];
		current_cold_water_setup = ng_level_damage_setups[level][1];
	} else {
		current_damage_room_setup = NG_DAMAGE_SETUP();
		current_cold_water_setup = NG_DAMAGE_SETUP();
	}

	// TRNG's documented default for Cold Water Rooms when no Damage= command
	// customises them (script manual, Damage= "Default values":
	// DMG_INDIRECT_BAR + DMG_SLOW_DISAPPEARING + DMG_ALERT_BEEP, 10, 5,
	// $f924f1, IGNORE; DLL 0x10069274, blinking from 20 %). The NG_DAMAGE_SETUP
	// defaults are the DAMAGE-room ones (yellow, 16/6) - a cold water room
	// without an explicit Damage= command must fall back to the pink 10s/5s
	// freeze bar, not the yellow bar.
	if (!current_cold_water_setup.is_set) {
		current_cold_water_setup.flags = DMG_INDIRECT_BAR | DMG_SLOW_DISAPPEARING | DMG_ALERT_BEEP;
		current_cold_water_setup.seconds_for_death = 10;
		current_cold_water_setup.seconds_for_restore = 5;
		current_cold_water_setup.bar_color = 0x00F924F1;
		current_cold_water_setup.bar_name_string = 0xffff; // IGNORE (no label)
		current_cold_water_setup.blink_percentage = 20;
	}

	// After the Damage= setups above: the damage and cold bars' CUST_BAR goes into them.
	NGApplyCustBars(level);

	// Activate the ClassicInventory ring for levels that declare the plugin but ship
	// no CUST_CINV records (defaults-only, e.g. Mists Of Avalon). Runs after this
	// level's CUST_CINV records (if any) have set present, so it only fills the gap.
	NGEnsureClassicInventoryActive(level);

	// (Until log 977 the level's preloaded Image= became an additive "AkyVMix02
	// border" drawn OVER the ring here. The plugin draws no such thing - its
	// CB_INVENT_BACKGROUND_DRAW handler 0x1002ffc0 only notes the phase - and the
	// picture is TRNG's own Customize=CUST_BACKGROUND, drawn BEHIND the ring by
	// S_DisplayMonoScreen; see NGDrawInventoryBackgroundPicture.)
}

uint16_t ng_window_title_string_id[MAX_NG_LEVELS] = {
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
	0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
};

// WindowTitle= for the current level (the title level's own record covers the
// menu); a level without one gets the default caption back.
void NGApplyWindowTitle() {
	const char *title = NULL;
	if (gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS && ng_window_title_string_id[gfCurrentLevel] != 0xffff) {
		title = NGGetString((int16_t)ng_window_title_string_id[gfCurrentLevel]);
		NGLog(NG_LOG_TYPE_PRINT, "NGApplyWindowTitle: level %d -> \"%s\"", gfCurrentLevel, title ? title : "(null)");
	}
	SDLRequestWindowTitle(title && *title ? NGGameTextUTF8(title).c_str() : title);   // SDL wants UTF-8 (log 1324)
}

// Rebuild the live weapon tables for this level: stock values, then the
// level's CUST_WEAPON overrides. Called from NGLevelSetup so a level without
// the command plays stock even after one that had it.
//
// TRNG's level load (DLL 1.3.0.7 0x100b989e, the same routine in the older
// build da4285a5) writes each weapon's record into the exe's tables (log 948):
//   all six:   Random -> shot_accuracy, MaxDistanceForAiming -> target_dist
//              (the reader keeps it << 10, sectors to units, in 16 bits),
//              DurateFlash -> flash_time, SoundForShot -> sample_num,
//              Unknown -> aim_speed, VPositionOfWeapon -> gun_height;
//   pistols, revolver, uzi: FramesForRecharge -> recoil_frame, and
//              FrameCounter / FrameMinRange / FrameToTakeWeapon /
//              FrameMaxRange -> PistolTable's Draw1Anim2 / Draw1Anim /
//              Draw2Anim / RecoilAnim (their draw_frame is not written);
//   shotgun, grenade gun, crossbow: FrameToTakeWeapon -> draw_frame
//              (FramesForRecharge is not applied - "fixed values", manual).
// The byte fields take the word's low byte, as the DLL's `mov b[], cl`. An
// IGNORE word keeps the stock value: the port applies only the fields the
// level (or its [Title], log 900) names, and TRNG's default records equal the
// stock rows in every field this applies but one - the uzi's Random, 728 where
// tomb4 and the manual have 1456. Kept at 1456: an error of the original (the
// revolver's value in the uzi's record), the port's ruling.
//
// The crossbow, corrected (the port's ruling): TRNG writes its
// record and then, a few instructions later, copies a whole crossbow row over
// it - tomb4's (0x100ba1d0, table 0x1016a374) or, with CUST_HARPOON, the
// harpoon's (0x100ba093) - so a CUST_WEAPON on the crossbow, which the manual
// documents, does nothing in the original (FLEP's HK Gun writes three fields
// back in its cbInitLevel). Here the crossbow starts from that row and the
// level's record goes on top of it.
void NGApplyWeaponCustomization() {
	static WEAPON_INFO stock_weapons[9];
	static bool stock_captured = false;
	if (!stock_captured) {
		memcpy(stock_weapons, weapons, sizeof(stock_weapons));
		stock_captured = true;
	}
	memcpy(weapons, stock_weapons, sizeof(stock_weapons));
	ResetPistolTableFrames();

	// CUST_HARPOON's row, then FLEP's "HK Gun" (log 753), which changes TRNG's
	// DEFAULTS for the crossbow record (cbInitGame of the patch: aiming
	// distance 12288, flash time 3, draw frame 16); the level's CUST_WEAPON
	// goes on top of both below.
	NGApplyHarpoonLevel();
	if (NGFlepExePatches()->hk_gun) {
		weapons[WEAPON_CROSSBOW].target_dist = 12288;
		weapons[WEAPON_CROSSBOW].flash_time = 3;
		weapons[WEAPON_CROSSBOW].draw_frame = 16;
	}
	const WEAPON_INFO crossbow_base = weapons[WEAPON_CROSSBOW];

	MOD_LEVEL_WEAPON_INFO *info = get_game_mod_level_weapon_info(gfCurrentLevel);
	// T4P_DEBUG_CUST_WEAPON_SET="<weapon_type>:<word>=<value>,...;..." puts values
	// into this level's record as if its script held them - <word> is the
	// command's word index (2 sound, 3 recharge, 4 flash, 6 aiming distance in
	// sectors, 7 take, 9 Random, 10 VPosition, 11 Unknown, 12 / 13 / 14
	// FrameCounter / FrameMinRange / FrameMaxRange; log 1223: 1 WEAP_ flags,
	// 8 FrameToLetWeapon, 15 / 16 / 17 / 18 OrigX / OrigY / OrigZ / OrigOrient).
	// For testing log 948.
	if (const char *set = T4P_GETENV("T4P_DEBUG_CUST_WEAPON_SET")) {
		const char *p = set;
		while (*p) {
			char *end = nullptr;
			const long type = strtol(p, &end, 10);
			if (end == p || *end != ':' || type < 0 || type >= 9)
				break;
			p = end + 1;
			MOD_LEVEL_WEAPON_CUSTOMIZATION &c = info->weapon_customization[type];
			while (*p && *p != ';') {
				const long k = strtol(p, &end, 10);
				if (end == p || *end != '=')
					break;
				p = end + 1;
				const int16_t v = (int16_t)strtol(p, &end, 0);
				p = end;
				switch (k) {
					case 2: c.sound_for_shot = v; break;
					case 3: c.frames_for_recharge = v; break;
					case 4: c.durate_flash = v; break;
					case 6: c.max_distance_for_aiming = v; break;
					case 7: c.frame_to_take_weapon = v; break;
					case 9: c.random = v; break;
					case 10: c.v_position_of_weapon = v; break;
					case 11: c.unknown = v; break;
					case 12: c.frame_counter = v; break;
					case 13: c.frame_min_range = v; break;
					case 14: c.frame_max_range = v; break;
					case 1: c.flags = v; break;
					case 8: c.frame_to_let_weapon = v; break;
					case 15: c.orig_x = v; break;
					case 16: c.orig_y = v; break;
					case 17: c.orig_z = v; break;
					case 18: c.orig_orient = v; break;
					default: break;
				}
				if (*p == ',')
					p++;
			}
			if (*p == ';')
				p++;
			else if (*p)
				break;
		}
	}
	auto byte_of = [](int16_t v) { return (int8_t)(uint8_t)(v & 0xff); };
	for (int32_t i = 0; i < 9; i++) {
		const MOD_LEVEL_WEAPON_CUSTOMIZATION &c = info->weapon_customization[i];
		WEAPON_INFO &w = weapons[i];
		const bool two_gun = i == WEAPON_PISTOLS || i == WEAPON_REVOLVER || i == WEAPON_UZI;
		if (c.sound_for_shot != -1) w.sample_num = c.sound_for_shot;
		if (c.durate_flash != -1) w.flash_time = byte_of(c.durate_flash);
		if (c.max_distance_for_aiming != -1) w.target_dist = (int16_t)(uint16_t)((uint32_t)(uint16_t)c.max_distance_for_aiming << 10);
		if (c.random != -1) w.shot_accuracy = c.random;
		if (c.v_position_of_weapon != -1) w.gun_height = c.v_position_of_weapon;
		if (c.unknown != -1) w.aim_speed = c.unknown;
		if (two_gun) {
			if (c.frames_for_recharge != -1) w.recoil_frame = byte_of(c.frames_for_recharge);
			const PISTOL_DEF *p = GetPistolTableEntry(i);
			if (p && (c.frame_counter != -1 || c.frame_min_range != -1 || c.frame_to_take_weapon != -1 || c.frame_max_range != -1)) {
				SetPistolTableFrames(i,
				                     c.frame_counter != -1 ? byte_of(c.frame_counter) : p->Draw1Anim2,
				                     c.frame_min_range != -1 ? byte_of(c.frame_min_range) : p->Draw1Anim,
				                     c.frame_to_take_weapon != -1 ? byte_of(c.frame_to_take_weapon) : p->Draw2Anim,
				                     c.frame_max_range != -1 ? byte_of(c.frame_max_range) : p->RecoilAnim);
			}
		} else if (c.frame_to_take_weapon != -1) {
			w.draw_frame = byte_of(c.frame_to_take_weapon);
		}
		const WEAPON_INFO &base = (i == WEAPON_CROSSBOW) ? crossbow_base : stock_weapons[i];
		const bool frames_set = two_gun && (c.frame_counter != -1 || c.frame_min_range != -1 || c.frame_to_take_weapon != -1 || c.frame_max_range != -1);
		if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON") && (memcmp(&w, &base, sizeof(WEAPON_INFO)) != 0 || frames_set)) {
			const PISTOL_DEF *p = GetPistolTableEntry(i);
			fprintf(stderr, "CUST_WEAPON: level %d weapon_type %d: sample=%d recoil_frame=%d flash=%d target_dist=%d draw_frame=%d accuracy=%d gun_height=%d aim_speed=%d damage=%d lock_x=%d..%d",
			        gfCurrentLevel, i, w.sample_num, w.recoil_frame, w.flash_time, w.target_dist, w.draw_frame, w.shot_accuracy, w.gun_height, w.aim_speed,
			        w.damage, w.lock_angles[2], w.lock_angles[3]);
			if (two_gun && p)
				fprintf(stderr, " frames=%d/%d/%d/%d", p->Draw1Anim2, p->Draw1Anim, p->Draw2Anim, p->RecoilAnim);
			fprintf(stderr, "\n");
			fflush(stderr);
		}
	}
}

void NGSetupFlareCustomization(int32_t current_level,
                               uint16_t flare_flags,
                               uint16_t flare_lifetime_in_seconds,
                               uint16_t flare_light_r,
                               uint16_t flare_light_g,
                               uint16_t flare_light_b,
                               uint16_t flare_light_intensity) {

	MOD_LEVEL_FLARE_INFO* flare_info = get_game_mod_level_flare_info(current_level);

	// Each field is a compiled 16-bit word (IGNORE = 0xffff, matching every
	// other CUST_FLARE field), NOT an 8-bit colour byte - R=255 is a completely
	// ordinary value for a warm flare colour and must stay distinguishable from
	// the IGNORE sentinel. Truncating to uint8_t before this check (the original
	// bug here) collapses both 0xffff and a legitimate 0x00ff/255 to the same
	// 0xff, so any level whose custom flare colour has R=255 - the common case
	// for orange/red - had its whole override silently discarded in favour of
	// the compiled-in default (128,192,0, a green-yellow). TRBiohazard's
	// Level2.tr4 ("The Mines") declares exactly Red=255,Green=130,Blue=36 and
	// hit this.
	// Each part on its own, as TRNG's reader does (log 1056).
	if (flare_light_r != 0xffff)
		flare_info->light_color_r = (uint8_t)flare_light_r;
	if (flare_light_g != 0xffff)
		flare_info->light_color_g = (uint8_t)flare_light_g;
	if (flare_light_b != 0xffff)
		flare_info->light_color_b = (uint8_t)flare_light_b;
	if (flare_light_intensity != 0xffff)
		flare_info->light_intensity = (uint8_t)flare_light_intensity;
	if (flare_lifetime_in_seconds != 0xffff)
		flare_info->flare_lifetime_in_ticks = flare_lifetime_in_seconds * NG_TICKS_PER_SECOND;
	if (flare_flags != 0xffff) {
		flare_info->has_sparks = flare_flags & 0x0001;
		flare_info->has_fire = flare_flags & 0x0002;
		flare_info->sparks_include_smoke = flare_flags & 0x0004;
		flare_info->has_glow = flare_flags & 0x0008;
		flare_info->flat_light = flare_flags & 0x0010;
	}

	if (T4P_GETENV("T4P_DEBUG_NG_CUSTOMIZE")) {
		fprintf(stderr, "NG_CUSTOMIZE_FLARE: level=%d resolved_colour=(%u,%u,%u) intensity=%u lifetime_ticks=%d\n",
		        current_level, flare_info->light_color_r, flare_info->light_color_g, flare_info->light_color_b,
		        flare_info->light_intensity, flare_info->flare_lifetime_in_ticks);
		fflush(stderr);
	}
}

// A plugin is never "natively supported" as a whole (NGGetT4PluginID stays -1
// for all of them), so the parse-time "Plugin TriggerGroup ... not implemented"
// log fires for every plugin record - including the ones this port DOES handle.
// On Movement At The Monastery that was 116+ false lines per load, with the
// implemented flips 591 and 587 the two loudest. Same drift, and same fix, as
// the GlobalTrigger whitelist: an explicit list.
//
// THIS MUST TRACK THE DISPATCHERS in trng_akyvmix.cpp (NGAkyVMix01FlipEffect /
// NGAkyVMix02FlipEffect / the condition handlers). A trigger implemented there
// but missing here logs a lie every load; the reverse hides a real gap.
// `is_condition` matters because a plugin's condition numbers and its flipeffect
// numbers are separate spaces - AkyVMix01 has both a flipeffect 519 and a
// condition 216, and answering for the wrong space either hides a gap or logs a
// lie. The caller must also pass the right FIELD: for a condition or an action
// record the trigger number is the low byte of the THIRD field, while only a
// flipeffect record keeps it in the second. Passing the second field for a
// condition asked "is trigger <static id> implemented?" and logged all 47 of
// Kitten Adventure's already-working condition-216 calls as unsupported.
bool NGIsPluginTriggerImplemented(const char* plugin_string, int32_t trigger_number, bool is_condition) {
	if (!plugin_string) {
		return false;
	}
	// T4P_DEBUG_LOG_ALL_PLUGIN_TRIGGERS=1 suppresses this whitelist, so the log
	// lists EVERY plugin trigger the level uses, implemented or not. That census
	// has been reconstructed by hand more than once; this makes it one run.
	if (T4P_GETENV("T4P_DEBUG_LOG_ALL_PLUGIN_TRIGGERS")) {
		return false;
	}
	if (strstr(plugin_string, "AutomaticFov")) {
		// NGAutomaticFovFlipEffect handles the plugin's whole flipeffect space
		// (1/2 set the FOV; 3-6 are mode toggles this port satisfies
		// architecturally — see trng_automaticfov.h). It has no conditions.
		return !is_condition && trigger_number >= 1 && trigger_number <= 6;
	}
	if (strstr(plugin_string, "AODfanChocolateFanTR1")) {
		// NGTR1CrystalsFlipEffect: 1 / 2, the save crystals held (log 1265). No conditions.
		return !is_condition && (trigger_number == 1 || trigger_number == 2);
	}
	if (NGIsFlepPluginName(plugin_string)) {
		return NGFlepHasTrigger(plugin_string, trigger_number, is_condition);   // log 1311
	}
	if (NGIsDronesPluginName(plugin_string)) {
		return NGDronesHasTrigger(trigger_number, is_condition);   // log 1318
	}
	if (strstr(plugin_string, "footprints")) {
		// NGFootprintsFlipEffect: 1 = max prints, 2 = clear. No conditions.
		return !is_condition && (trigger_number == 1 || trigger_number == 2);
	}
	if (NGIsPluginCameraName(plugin_string)) {
		// NGPluginCameraFlipEffect: 1 axis, 2 distance, 3 divisor, 4 on, 5 off (log 1112). No
		// conditions; only where the game folder ships its DLL.
		return !is_condition && trigger_number >= 1 && trigger_number <= 5 && NGPluginCameraPresent();
	}
	if (NGIsPluginBassName(plugin_string)) {
		// NGPluginBassFlipEffect: 4k+1 play once, 4k+2 looped, 4k+3 fade out, 4k+4 volume, on channel k
		// (log 1121). No conditions; only where the game folder ships its DLL.
		return !is_condition && trigger_number >= 1 && trigger_number <= 24 && NGPluginBassPresent();
	}
	if (strstr(plugin_string, "ParticleSystem")) {
		// NGParticleSystemFlipeffect: 1 = run a bound Lua function (log 844).
		// The plugin has no conditions and no actions.
		return !is_condition && trigger_number == 1;
	}
	if (strstr(plugin_string, "AkyVMix01")) {
		if (is_condition) {
			// 165 = exact weapon holster position, 201 = Lara is (not) driving
			// a vehicle, 216 = static wholeness, 218 = an audio track is
			// playing in a given mode, 224 = enemy vitality percent, 230 = a
			// Baddy's bullets, 183 - 195 and 210 = the sky and the sun — all in
			// NGAkyVMix01Condition, and NGAkyVMix01IsConditionImplemented is
			// the single list the runtime dispatch uses too, so this cannot
			// drift from it (unlike the AkyVMix02 lists below, which have). Below 116 the
			// plugin's own dispatcher rejects the code and returns FALSE —
			// faithfully reproduced in the trigger-group dispatch, so those
			// mis-authored codes (ABC polls a condition 2) are "implemented".
			return NGAkyVMix01IsConditionImplemented((uint16_t)trigger_number) || trigger_number < 116;
		}
		switch (trigger_number) {
		case 500:   // infinite amount of an inventory item (log 926)
		case 501:   // a big number of an inventory item (log 926)
		case 502:   // on items (log 1304): more or less of one, the scarab's uses, how the inventory shows one
		case 503:
		case 580:
		case 584:
		case 577:   // on statistics (log 1305): one more medipack, a phase of a count, a count into a variable
		case 578:
		case 579:
		case 508:   // load <&> ammo type into the crossbow (log 926)
		case 504:   // on Lara (log 1302): the lasersight, the shotgun's ammunition, the flare, her air, the dash,
		case 505:   //   what she can use, a switch's uses, a creature's touch
		case 506:
		case 510:
		case 514:
		case 515:
		case 516:
		case 518:
		case 534:
		case 536:
		case 540:
		case 511:   // on the screen timer (log 1303): seen or not, a countdown, a time shown, kept for the next level
		case 512:
		case 513:
		case 517:
		case 520:   // horizon, its colour addition, the lens flare: on / off (log 1267)
		case 521:
		case 522:
		case 523:   // the sun's place and colour
		case 525:   // its slow change of colour, and the pulses of the sun and the two sky layers
		case 526:
		case 527:
		case 530:
		case 524:   // move the sun along one axis (log 1266)
		case 531:   // move the sun along three axes (log 926)
		case 565:   // pulsing colour on an object (log 926)
		case 507:   // load <&> ammo type into the grenade gun
		case 509:   // make Lara extract <&> weapon immediately
		case 519:   // enable/disable flycheat (DOZY)
		case 529:   // make all walls climbable
		case 532:   // make Lara get out of the vehicle
		case 533:   // make Lara get in / on a jeep or motorbike (log 888)
		case 538:   // earthquake
		case 548:   // a Baddy's ammunition (log 934)
		case 554:   // a mutant's harmless rage (log 935)
		case 542:   // start / stop making an enemy invulnerable
		case 543:   // start / stop making an enemy poisoned
		case 539:   // the eight on objects (log 1271): a slot's MIP distance,
		case 555:   // a falling block's time, an OCB, a two-block platform's descent,
		case 556:   // reactivation, One Shot, code buttons, shatterable meshes
		case 570:
		case 573:
		case 574:
		case 575:
		case 576:
		case 558:   // the six on traps (log 1298): a rolling ball's route, the
		case 559:   // pause of teeth spikes, a Joby spike's turn and lengths,
		case 560:   // the time of a squishy block
		case 561:
		case 562:
		case 563:
		case 564:   // the seven on effects (log 1306): a sprinkler's sequence, the time of a fire
		case 566:   // rope, a burning floor, flame and steam emitters, the time of a mine and
		case 567:   // of a grenade's explosion
		case 568:
		case 569:
		case 571:
		case 572:
		case 528:   // the last five (log 1307): the load camera, the volumes, the train, Reset-Hub, the look camera
		case 537:
		case 581:
		case 582:
		case 583:
		case 535:   // the twelve on enemies (log 1301): Ahmet's next place, vitality,
		case 541:   // the enemy jeep's speed and grenades, the wraiths' modes and
		case 544:   // way, the beetles' and fish emitters' pace, the laser head
		case 545:
		case 546:
		case 547:
		case 549:
		case 550:
		case 551:
		case 552:
		case 553:
		case 557:
		case 150:   // and its four ACTIONS (a number space of their own, below its first
		case 151:   // flipeffect): guard, no AI property, the Guide's torch, the Horseman
		case 152:
		case 153:
			return true;
		default:
			return false;
		}
	}
	if (strstr(plugin_string, "ClassicInventory")) {
		// All six conditions (100 - 105) and all nine flipeffects (700 - 708)
		// are in NGCinvCondition / NGCinvFlipEffect since log 983. Before it
		// this list named 100 as "answered by the dispatcher", which it was not
		// (it came out false); 104 / 105 and 705 - 707 were not built. Earlier
		// slips of this list: 101 / 102, in since log 758, were reported at
		// every load until log 909 (the Beyond the Basics kit's group 20), and
		// 700 - 702 / 708 until review round 2 (Shadow of Darkness' 702).
		if (is_condition) {
			return trigger_number >= 100 && trigger_number <= 105;
		}
		return trigger_number >= 700 && trigger_number <= 708;
	}
	if (strstr(plugin_string, "AkyVMix02")) {
		if (is_condition) {
			// Both live in NGAkyVMix02Condition. 112 was missing here while
			// being fully implemented AND confirmed in play - the exact
			// drift this table exists to prevent, caught 2026-08-26 only
			// because the log-message fix finally named the trigger correctly.
			return NGAkyVMix02ToolsHasCondition(trigger_number) ||   // 110, 113, 115 (log 1308)
			       trigger_number == 111 ||  // one of the plugin's switches is on (log 924)
			       trigger_number == 112 ||  // checkpoint reached (drives the narration sequence)
			       trigger_number == 114;    // variable comparison
		}
		if (NGAkyVMix02ToolsHasFlipEffect(trigger_number))   // 585, 586, 588 - 590, 593, 600, 601 (log 1308)
			return true;
		switch (trigger_number) {
		case 587:   // variable arithmetic
		case 591:   // on-screen text panels
		case 592:   // load level <&>, Lara to start position (E) (log 933: the two were exchanged)
		case 594:   // restore backup savegame <&> in (E) way, two frames later (log 933)
		case 595:   // fading 2D sprite overlays
		case 596:   // drops on the camera lens (log 807)
		case 598:   // arms a per-frame clear of Lara's flare-arm status - recognised, see NGAkyVMix02FlipEffect
		case 599:   // sets / clears one of the plugin's switches (log 924)
		case 597:   // make Lara wet/dripping
			return true;
		default:
			return false;
		}
	}
	if (strstr(plugin_string, "AkyVMix03")) {
		// 603 = the sound sample editor (NGAkyVMix03FlipEffect). Note this
		// plugin's flipeffect space is 592-609, which OVERLAPS AkyVMix02's -
		// the record's plugin id is what picks the DLL, not the number.
		// Condition 109 = the distance between two objects (log 782); the
		// runtime dispatch asks the same list.
		if (is_condition) {
			return NGAkyVMix03IsConditionImplemented((uint16_t)trigger_number);
		}
		// 604 = the enemy health bars (log 783). 592 / 594 = AkyVMix02's
		// flipeffects of the same numbers, and the enemy bars' texts and
		// pictures off two frames later (log 933).
		return trigger_number == 592 || trigger_number == 594 || trigger_number == 603 || trigger_number == 604 ||
		       NGAkyVMix03ToolsHasFlipEffect(trigger_number);   // 593, 602, 605 - 609 (log 1309)
	}
	if (strstr(plugin_string, "ChocolateFanFlareSFX")) {
		// NGChocolateFanFlareSFXFlipEffect handles the plugin's eight
		// flipeffects (log 1122; see trng_chocolatefanflaresfx.h). Its
		// actions and conditions are the SDK's warnings.
		return !is_condition && trigger_number >= 1 && trigger_number <= 8 && NGChocolateFanFlareSFXPresent();
	}
	return false;
}

void NGSetupBugfixCustomization(int32_t current_level, uint16_t bug_fix_flags) {
	if (bug_fix_flags & ~(BUGF_TRANSPARENT_WHITE_ON_FOG | BUGF_DART_NO_POISON_LARA | BUGF_LAND_WATER_SFX_ENEMIES)) {
		NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_FIX_BUGS unknown flags!");
	}

	// BUGF_TRANSPARENT_WHITE_ON_FOG (log 943): the second key of TRNG's fog switch
	// for the additive draw case, beside CUST_FIX_WATER_FOG_BUG - see
	// TransparentFacesUnfogged() (specific/polyinsert.cpp).
	get_game_mod_level_environment_info(current_level)->fix_transparent_white_on_fog = (bug_fix_flags & BUGF_TRANSPARENT_WHITE_ON_FOG) != 0;

	if (bug_fix_flags & BUGF_DART_NO_POISON_LARA) {
		get_game_mod_level_misc_info(current_level)->darts_poison_fix = true;
	} else {
		get_game_mod_level_misc_info(current_level)->darts_poison_fix = false;
	}

	if (bug_fix_flags & BUGF_LAND_WATER_SFX_ENEMIES) {
		get_game_mod_level_audio_info(current_level)->lara_hit_sfx_id = SFX_LARA_INJURY;
	} else {
		// The exe's own push at 0x40B028: sample 50 in stock, a game's Customizer
		// value otherwise (log 745).
		get_game_mod_level_audio_info(current_level)->lara_hit_sfx_id = NGFlepExePatches()->lara_hit_sfx;
	}
}

// Customize=CUST_FIX_BUGS combines (log 883). TRNG's case (1.3.0.7 0x1006a4d1, dispatcher entry 52) ORs the
// record's word, sign-extended, onto the level's flags (customize +0x68e) and, in [Title], onto the default
// block's too; every level starts from the default (log 798). So a level has the title's fixes AND its own, and a
// second line adds to the first. The port used to set the flags from each line alone - a level's line switched
// the title's fixes off. IGNORE is all bits, as TRNG's movsx makes it.
static uint16_t ng_fix_bugs_flags[MOD_LEVEL_COUNT];

static void NGCustFixBugsLine(int32_t current_level, uint16_t flags) {
	const int32_t first = current_level == 0 ? 0 : current_level;
	const int32_t last = current_level == 0 ? MOD_LEVEL_COUNT : current_level + 1;
	for (int32_t lvl = first; lvl < last && lvl < MOD_LEVEL_COUNT; lvl++) {
		ng_fix_bugs_flags[lvl] |= flags;
		NGSetupBugfixCustomization(lvl, ng_fix_bugs_flags[lvl]);
		if (T4P_GETENV("T4P_DEBUG_FIX_BUGS") && (current_level != 0 || lvl < 8))
			fprintf(stderr, "FIX_BUGS: line in level %d adds %#x -> level %d has %#x (dart poison fix %d, hurt sound %d)\n", current_level,
			        flags, lvl, ng_fix_bugs_flags[lvl], get_game_mod_level_misc_info(lvl)->darts_poison_fix,
			        get_game_mod_level_audio_info(lvl)->lara_hit_sfx_id);
	}
}

bool NGFixBugsLandWaterSfx(int32_t level) {
	return level >= 0 && level < MOD_LEVEL_COUNT && (ng_fix_bugs_flags[level] & BUGF_LAND_WATER_SFX_ENEMIES);
}

// The fields an Animation= and an AnimationSlot= record share: AnimIndex, Key1, Key2, FAN_ flags, environment, distance, Extra,
// then states (positive) and animations (negative or 0) to the end of the block.
static void NGReadAnimationRecord(char *gfScriptFile, size_t &offset, size_t end, NG_ANIMATION *record) {
	const auto ignore_is_zero = [](uint16_t word) -> uint16_t { return word == 0xffff ? 0 : word; };
	record->animation_index = NG_READ_16(gfScriptFile, offset);
	record->key_1 = ignore_is_zero(NG_READ_16(gfScriptFile, offset));
	record->key_2 = ignore_is_zero(NG_READ_16(gfScriptFile, offset));
	record->fan_flags = ignore_is_zero(NG_READ_16(gfScriptFile, offset));
	record->environment.env_condition = ignore_is_zero(NG_READ_16(gfScriptFile, offset));
	// IGNORE stays -1 here: the environment tests read -1 as "the condition's own distance" (trng_env_condition.cpp,
	// `distance_for_env != -1`; log 1006).
	record->environment.distance_for_env = NG_READ_16(gfScriptFile, offset);
	record->environment.extra = ignore_is_zero(NG_READ_16(gfScriptFile, offset));
	while (offset < end && record->state_or_animation_condition_count < NG_ANIMATION_CONDTION_MAX_SIZE)
		record->state_or_animation_condition_array[record->state_or_animation_condition_count++] = NG_READ_16(gfScriptFile, offset);
}

size_t NGReadLevelBlock(char* gfScriptFile, size_t offset, NG_LEVEL_RECORD_TABLES *tables, int32_t current_level, int32_t world_far_view) {
	memset(tables->level_global_triggers_table, 0x00, sizeof(NG_GLOBAL_TRIGGER_RECORD) * MAX_NG_GLOBAL_TRIGGERS);
	memset(tables->level_trigger_group_table, 0x00, sizeof(NG_TRIGGER_GROUP_RECORD) * MAX_NG_TRIGGER_GROUPS);
	memset(tables->level_organizer_table, 0x00, sizeof(NG_ORGANIZER_RECORD) * MAX_NG_ORGANIZERS);
	memset(tables->level_item_group_table, 0x00, sizeof(NG_ITEM_GROUP_RECORD) * MAX_NG_ITEM_GROUPS);
	memset(tables->level_animation_table, 0x00, sizeof(NG_ANIMATION_RECORD) * MAX_NG_ANIMATIONS);
	memset(tables->level_multi_env_condition_table, 0x00, sizeof(NG_MULTI_ENV_CONDITION_RECORD) * MAX_NG_MULTI_ENV_CONDITIONS);
	memset(tables->level_test_position_table, 0x00, sizeof(NG_TEST_POSITION_RECORD) * MAX_NG_TEST_POSITIONS);
	memset(tables->level_elevator_table, 0x00, sizeof(NG_ELEVATOR_RECORD) * MAX_NG_ELEVATORS);

	// Params
	memset(tables->level_move_item_table, 0x00, sizeof(NG_MOVE_ITEM_RECORD) * MAX_NG_MOVE_ITEMS);
	memset(tables->level_rotate_item_table, 0x00, sizeof(NG_ROTATE_ITEM_RECORD) * MAX_NG_ROTATE_ITEMS);
	memset(tables->level_color_item_table, 0x00, sizeof(NG_COLOR_ITEM_RECORD) * MAX_NG_COLOR_ITEMS);
	memset(tables->level_big_number_table, 0x00, sizeof(NG_BIG_NUMBER_RECORD) * MAX_NG_BIG_NUMBERS);
	memset(tables->level_lightning_table, 0x00, sizeof(NG_LIGHTNING_RECORD) * MAX_NG_LIGHTNINGS);

	tables->level_global_trigger_count = 0;
	tables->level_trigger_group_count = 0;
	tables->level_organizer_count = 0;
	tables->level_item_group_count = 0;
	tables->level_animation_count = 0;
	NGAnimationSlotsClear(current_level);
	tables->level_multi_env_condition_count = 0;
	tables->level_test_position_count = 0;
	tables->level_elevator_count = 0;

	// Params
	tables->level_move_item_count = 0;
	tables->level_rotate_item_count = 0;
	tables->level_color_item_count = 0;
	tables->level_big_number_count = 0;
	tables->level_lightning_count = 0;

	// These four belong to the level block they are written in, like everything
	// above (2026-11-13, log 710). They were never reset here, so each level's
	// table also held the records of [Title] and of every level before it - a
	// level "inherited" ids it does not define - and ColorRGB/WindowsFont were
	// appended with no capacity test at all.
	//
	// TRNG's script reader (DLL 0x1006ca83, run at every level load, parsing only
	// the current level's block) zeroes each of them on entry:
	//   PARAM_PRINT_TEXT  count [0x10237a13] = 0   at 0x1006d804
	//   AddEffect         count [*0x1036992f] = 0  at 0x1006d021
	//   ColorRGB          count [0x1025e7ba] = 0   at 0x1006d5f0
	//   WindowsFont       count [0x101d9bca] = 0   at 0x1006d947
	// and across every installed script the levels define the ids they use
	// themselves (CC2 redefines 63 colour ids level by level). The two that do
	// not - TRBiohazard level 5 and Mists of Avalon level 17 attach AddEffect 1
	// without defining it - get nothing on TRNG either.
	tables->level_print_text_count = 0;
	tables->level_add_effect_count = 0;
	tables->level_color_rgb_count = 0;
	tables->level_windows_font_count = 0;

	size_t level_block_start_position = offset;
	uint16_t level_block_size = NG_READ_16(gfScriptFile, offset);
	uint16_t level_block_unknown_variable = NG_READ_16(gfScriptFile, offset);

	if (level_block_size == 0) {
		return 0;
	}

	// Defaults for TRNG levels
	get_game_mod_level_audio_info(current_level)->old_cd_trigger_system = false;
	get_game_mod_level_audio_info(current_level)->new_audio_system = true;

	size_t level_block_end_pos = level_block_start_position + level_block_size * sizeof(int16_t);

	size_t command_blocks_parsed = 0;
	size_t command_blocks_failed = 0;

	NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: === Parsing Level %u ===", current_level);

	int16_t far_view = -1;

	// Do the commands
	while (1) {
		size_t data_block_start_start_position = offset;
		uint8_t current_data_block_size_wide = NG_READ_8(gfScriptFile, offset);

		uint8_t block_type = NG_READ_8(gfScriptFile, offset);

		// T4P_DEBUG_NG_BLOCKS - census of every NG command block actually present,
		// by section. "We log unimplemented ones and none appeared" is NOT proof a
		// command is absent: the script has more than one block parser, and the
		// [Options] header one silently ignores types it does not know.
		if (T4P_GETENV("T4P_DEBUG_NG_BLOCKS")) {
			fprintf(stderr, "NG_BLOCK: section=level%u type=%#04x words=%u\n",
			        current_level, block_type, current_data_block_size_wide);
			fflush(stderr);
		}

		size_t command_block_end_position = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));

		if (offset >= level_block_end_pos) {
			if (offset != level_block_end_pos) {
				NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Level block size mismatch! (level %u)", current_level);
			}
			offset = level_block_end_pos;
			break;
		}

		command_blocks_parsed++;

		switch (block_type) {
			case 0x01: {
				// AssignSlot
				uint32_t plugin_id = 0;
				uint16_t dest_slot = NG_READ_16(gfScriptFile, offset);
				uint16_t src_slot = 0;
				if (!is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
					src_slot = NG_READ_16(gfScriptFile, offset);
				} else {
					src_slot = NG_READ_16(gfScriptFile, offset);
					plugin_id = NG_READ_16(gfScriptFile, offset);
				}

				if (plugin_id != 0) {
					// Plugin AssignSlot: bind the game (WAD) slot `dest_slot` to
					// plugin `plugin_id`'s object type `src_slot`. Recorded in the
					// general AssignSlot framework; whether a slot gets behaviour
					// installed is decided at object-init time by whichever plugin
					// reimplementation registered a handler (see trng_assign_slot.cpp).
					// A binding with no handler is logged there, once, when the slot
					// is found loaded - so this parse pass no longer drops the data.
					NGAssignSlotRegister(current_level, plugin_id, dest_slot, src_slot);
				} else {
					switch (src_slot) {
						case 1:
							game_mod_config.level_info[current_level].objects_info.rubber_boat_slot = dest_slot;
							assign_slot_for_level(current_level, dest_slot, RUBBER_BOAT);
							break;
						case 2:
							game_mod_config.level_info[current_level].objects_info.motor_boat_slot = dest_slot;
							assign_slot_for_level(current_level, dest_slot, MOTOR_BOAT);
							break;
						case 5:
							game_mod_config.level_info[current_level].objects_info.rubber_boat_extra_slot = dest_slot;
							//assign_slot_for_level(current_level, dest_slot, RUBBER_BOAT_LARA);
							break;
						case 6:
							game_mod_config.level_info[current_level].objects_info.motor_boat_extra_slot = dest_slot;
							//assign_slot_for_level(current_level, dest_slot, MOTOR_BOAT_LARA);
							break;
						case 501:
							game_mod_config.level_info[current_level].objects_info.rubber_boat_slot = dest_slot;
							assign_slot_for_level(current_level, dest_slot, RUBBER_BOAT);
							break;
						case 502:
							game_mod_config.level_info[current_level].objects_info.motor_boat_slot = dest_slot;
							assign_slot_for_level(current_level, dest_slot, MOTOR_BOAT);
							break;
						case 505:
							game_mod_config.level_info[current_level].objects_info.rubber_boat_extra_slot = dest_slot;
							//assign_slot_for_level(current_level, dest_slot, RUBBER_BOAT_LARA);
							break;
						case 506:
							game_mod_config.level_info[current_level].objects_info.motor_boat_extra_slot = dest_slot;
							//assign_slot_for_level(current_level, dest_slot, MOTOR_BOAT_LARA);
							break;
						default:
							assign_slot_for_level(current_level, dest_slot, src_slot);
							break;
					}
				}

				break;
			}
			case 0x02: {
				// Snow
				uint16_t snow_type = NG_READ_16(gfScriptFile, offset);
				switch (snow_type) {
					case 0:
						get_game_mod_level_misc_info(current_level)->snow_type = T4P_WEATHER_DISABLED;
						break;
					case 1:
						get_game_mod_level_misc_info(current_level)->snow_type = T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS;
						break;
					case 2:
						get_game_mod_level_misc_info(current_level)->snow_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
						break;
					default:
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: unknown snow type! (level %u)", current_level);
						break;
				}
				break;
			}
			case 0x03: {
				// LevelFarView
				far_view = NG_READ_16(gfScriptFile, offset);

				if (far_view != -1) {
					if (far_view > world_far_view)
						far_view = world_far_view;

					get_game_mod_level_environment_info(current_level)->far_view = (uint32_t)far_view * BLOCK_SIZE;
					get_game_mod_level_environment_info(current_level)->fog_bulb_range = far_view;
				}
				break;
			}
			case 0x04: {
				// FogRange
				// Negative font values appear to control the intensity, but that is currently unsupported
				int16_t fog_start = NG_READ_16(gfScriptFile, offset);
				int16_t fog_end = NG_READ_16(gfScriptFile, offset);

				get_game_mod_level_environment_info(current_level)->fog_range_in_script = true;

				if (fog_start != -1) {
					get_game_mod_level_environment_info(current_level)->fog_start_range = fog_start * BLOCK_SIZE;
				} else {
					get_game_mod_level_environment_info(current_level)->fog_start_range = 12 * BLOCK_SIZE;
				}

				if (fog_end != -1) {
					get_game_mod_level_environment_info(current_level)->fog_end_range = fog_end * BLOCK_SIZE;
				} else {
					if (far_view != -1) {
						get_game_mod_level_environment_info(current_level)->fog_end_range = far_view * BLOCK_SIZE;
					} else {
						if (world_far_view != -1) {
							get_game_mod_level_environment_info(current_level)->fog_end_range = world_far_view * BLOCK_SIZE;
						}
					}
				}
				break;
			}
			case 0x05: {
				// WorldViewFar
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: WorldViewFar is not implemented! (level %u)", current_level);
				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x06: {
				// TextFormat. The Color and FormatFlags fields are the level-wide
				// defaults for text printed by the print-text flipeffects (the
				// narration/subtitle family) - see ng_text_format_* in the header.
				// They are stored per level here and consumed in gameflow.cpp.
				uint16_t text_color_id = NG_READ_16(gfScriptFile, offset);
				uint16_t text_format_flags = NG_READ_16(gfScriptFile, offset);
				if (current_level < MAX_NG_LEVELS) {
					ng_text_format_color_cl_per_level[current_level] = text_color_id;
					ng_text_format_flags_ft_per_level[current_level] = text_format_flags;
				}
				NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: TextFormat color=%u flags=%#06x (level %u)",
				      text_color_id, text_format_flags, current_level);

				// TextFormat's BlinkTime: the level-wide interval for text that
				// asks to blink (FT_BLINK_CHARS), and the fallback when a
				// PARAM_PRINT_TEXT record sets the flag but no time of its own.
				uint16_t text_blink_time = NG_READ_16(gfScriptFile, offset);
				if (current_level < MAX_NG_LEVELS) {
					ng_text_format_blink_time_per_level[current_level] = text_blink_time;
				}

				// SizeCharacterMenu (SC_): the size of TRNG's menu texts - see
				// ng_menu_size_sc in the header (log 591).
				uint16_t size_character_menu = NG_READ_16(gfScriptFile, offset);
				if (current_level < MAX_NG_LEVELS) {
					ng_text_format_size_sc_per_level[current_level] = size_character_menu;
				}
				if (size_character_menu != 0xffff) {
					NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: TextFormat SizeCharacterMenu SC_=%u (level %u)", size_character_menu, current_level);
				}

				break;
			}
			case 0x07: {
				// Rain
				uint16_t rain_type = NG_READ_16(gfScriptFile, offset);
				switch (rain_type) {
					case 0:
						get_game_mod_level_misc_info(current_level)->rain_type = T4P_WEATHER_DISABLED;
						break;
					case 1:
						get_game_mod_level_misc_info(current_level)->rain_type = T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS;
						break;
					case 2:
						get_game_mod_level_misc_info(current_level)->rain_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
						break;
					default:
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: unknown rain type! (level %u)", current_level);
						break;
				}
				break;
			}
			case 0x08: {
				// Damage= Flags, SecondsForDeath, SecondsForBarRestore,
				// BarColor ($RRGGBB), BarName (string id), BlinkPercentage
				uint16_t damage_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t seconds_for_death = NG_READ_16(gfScriptFile, offset);
				uint16_t seconds_for_bar_restore = NG_READ_16(gfScriptFile, offset);
				uint32_t bar_color = NG_READ_32(gfScriptFile, offset);
				uint16_t bar_name = NG_READ_16(gfScriptFile, offset);
				uint16_t blink_percentage = NG_READ_16(gfScriptFile, offset);

				if (current_level < MAX_NG_LEVELS) {
					NG_DAMAGE_SETUP *setup = &ng_level_damage_setups[current_level][(damage_flags & DMG_COLD_WATER) ? 1 : 0];
					// TRNG stores every field AS WRITTEN (DLL 1.3.0.7 0x1007470e ..
					// 0x10074847): no field keeps its default, so IGNORE in the
					// seconds is 65535 seconds (a bar that takes 333 to empty), 0
					// seconds empties the bar in one frame, an IGNORE colour is
					// white and a BlinkPercentage of 0 is "never blinks". The one
					// exception is BlinkPercentage IGNORE, which is 15 - not the
					// 20 of a level with no Damage= command, whatever the manual
					// says. Until log 912 IGNORE and 0 kept the port's defaults.
					setup->is_set = true;
					setup->flags = damage_flags;
					setup->seconds_for_death = seconds_for_death;
					setup->seconds_for_restore = seconds_for_bar_restore;
					setup->bar_color = bar_color & 0x00ffffff;
					setup->bar_name_string = bar_name;
					setup->blink_percentage = blink_percentage == 0xffff ? 15 : blink_percentage;
				}

				break;
			}
			case 0x09: {
				// Enemy=. HP, the behavioural NEF_ flags and the three damages
				// are applied; anything actually dropped logs its own specific
				// line below. (A blanket "configuration unfinished" used to
				// fire here for EVERY record, including fully-applied ones —
				// it sent a reader chasing a gap that wasn't there.)
				uint16_t slot = NG_READ_16(gfScriptFile, offset);

				// An Enemy= record belongs to the section it is written in - the
				// [Title] section included. TRNG's script reader (DLL 0x1006ca83)
				// runs at every level load, zeroes the Enemy table on the way in
				// (0x10069342, called at 0x1006d9ce) and then parses ONLY the
				// level block whose index equals the current level (the compare
				// at 0x1006dbd4); nothing is inherited from [Title], and the
				// manual scopes the command "To use in the [Level] section".
				//
				// Until log 709 a [Title] record ran a loop over all 64 levels
				// that kept only the LAST pointer, so it configured level 63 and
				// nothing else. Coyote Creek 2 has one (slot 437,
				// NEF_EASY_HEAVY_ENABLING); it now applies to the title, as there.
				MOD_LEVEL_OBJECT_CUSTOMIZATION *mod_object_customization =
				        get_game_mod_level_object_customization_for_slot(current_level, slot);

				if (!mod_object_customization) {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Invalid slot for enemy info! (level %u)", current_level);
					break;
				}

				uint16_t hp = NG_READ_16(gfScriptFile, offset);
				if (hp != 0xffff) {
					mod_object_customization->hit_points = hp;
					mod_object_customization->override_hit_points = true;
				}

				if (offset < command_block_end_position) {
					uint16_t nef_flags = NG_READ_16(gfScriptFile, offset);
					// NEF_ flags. Applied exactly as TRNG applies them - its own
					// Enemy= loop is at Tomb_NextGeneration.dll 0x100bc439 and
					// works on the slot structure's Flags word (offset 0x32),
					// whose bits this engine holds as the OBJECT_INFO bitfield:
					//
					//   if (!(nef & NEF_HIT_DEFAULT))                     ; 0x0008
					//       Flags = (Flags & 0xF3FF) | (nef & 0x0C00)     ; HitEffect straight through
					//   if (nef & 4)     -> add slot to the non-target list
					//   if (nef & 0x10)  -> Flags |= 0x72, Vitality = 0x30 if HP was 0
					//   if (nef & 0x9000)-> Flags |= 0x1000               ; immune to non-explosive ammo
					//   if (nef & 0x4000)-> Flags |= 0x2000               ; save mesh visibility
					//   if (nef & 0x2000)-> Flags &= 0xEFFF               ; NEF_SET_AS_MORTAL
					//   if (nef & 0x20/0x40/0x80) -> turn the slot into a bridge
					//
					// Note the ORDER: the 0x9000 set comes before the 0x2000
					// clear, so a record carrying both ends up mortal. Kept.
					//
					// NEF_EXPLODE (1) and NEF_EXPLODE_AFTER (2) are NOT applied
					// here in TRNG either - they are consulted at death time
					// (0x100bfc9c and 0x100bf869 respectively, both calling
					// CreatureDie(item, TRUE) and sounds 105/106). See box.cpp.
					if (nef_flags != 0xffff && nef_flags != 0) {
						// Keep the RAW word too: TRNG's explosion-damage patch
						// (Patch 0x142) tests it directly - see the field's
						// comment in mod_config.h and DoGrenadeDamageOnBaddie.
						mod_object_customization->nef_flags = nef_flags;
						if (!(nef_flags & NEF_HIT_DEFAULT)) {
							mod_object_customization->override_hit_type = true;
							mod_object_customization->hit_type = (nef_flags & NEF_HIT_MASK) >> 10;
						}
						if (nef_flags & (NEF_ONLY_EXPLODE | 0x8000)) {
							mod_object_customization->override_undead = true;
							mod_object_customization->is_undead = true;
						}
						if (nef_flags & NEF_SET_AS_MORTAL) {
							mod_object_customization->override_undead = true;
							mod_object_customization->is_undead = false;
						}
						mod_object_customization->explode_immediately = (nef_flags & NEF_EXPLODE) != 0;
						mod_object_customization->explode_after_death_animation = (nef_flags & NEF_EXPLODE_AFTER) != 0;

						// Exclude the slot from Lara's auto-aim (ABC "Violent
						// Night": DEMIGOD3, an explosives-only set-piece).
						if (nef_flags & NEF_NON_TARGET) {
							mod_object_customization->non_target = true;
						}

						// The rest change what a slot IS rather than how much it
						// can take. NEF_SET_AS_CREATURE (log 803) and the three
						// NEF_SET_AS_BRIDGE_* (log 941) are applied off nef_flags
						// when the level's objects are set up -
						// T4PlusSetupObjectsForLevel.
						if (nef_flags & (NEF_SET_AS_BRIDGE_FLAT | NEF_SET_AS_BRIDGE_TILT1 | NEF_SET_AS_BRIDGE_TILT2)) {
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Enemy NEF_SET_AS_BRIDGE_%s for slot %u (level %u)",
							      (nef_flags & NEF_SET_AS_BRIDGE_TILT2) ? "TILT2" : (nef_flags & NEF_SET_AS_BRIDGE_TILT1) ? "TILT1" : "FLAT",
							      slot, current_level);
						}
						if (nef_flags & NEF_SAVE_MESH_VISIBILITY) {
							// Deliberately NOT applied - see the comment beside
							// the apply in mod_config.cpp; it moves savegame
							// layout, which is not a thing to do in passing.
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Enemy NEF_SAVE_MESH_VISIBILITY unimplemented (slot %u, level %u)", slot, current_level);
						}
						if (nef_flags & NEF_EASY_HEAVY_ENABLING) {
							// Applied at runtime straight off nef_flags - see
							// NGActorHeavyTriggers() in trng_cutscene_actor.cpp.
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Enemy NEF_EASY_HEAVY_ENABLING for slot %u (level %u)", slot, current_level);
						}

						if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
							fprintf(stderr, "ENEMY: level=%u slot=%u nef=%#06x -> undead_override=%d undead=%d hit_type_override=%d hit_type=%d explode=%d explode_after=%d\n",
							        current_level, slot, nef_flags,
							        (int32_t)mod_object_customization->override_undead, (int32_t)mod_object_customization->is_undead,
							        (int32_t)mod_object_customization->override_hit_type, (int32_t)mod_object_customization->hit_type,
							        (int32_t)mod_object_customization->explode_immediately,
							        (int32_t)mod_object_customization->explode_after_death_animation);
							fflush(stderr);
						}
					}
				}

				if (offset < command_block_end_position) {
					uint16_t tomb_flags = NG_READ_16(gfScriptFile, offset);
					if (tomb_flags != 0xffff) {
						// Applied when the level's objects are set up -
						// T4PlusSetupObjectsForLevel (log 804).
						mod_object_customization->tomb_flags = tomb_flags;
						NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Enemy TombFlags %#x for slot %u (level %u)", tomb_flags, slot, current_level);
					}
				}

				if (offset < command_block_end_position) {
					uint16_t extra_flags = NG_READ_16(gfScriptFile, offset);
					if (extra_flags != 0xffff) {
						// EXTRA_ flags: the manual defines three, each value 1
						// and each for one slot. The MUTANT and TEETH_SPIKES
						// ones are honoured (crocgod.cpp / traps.cpp, decoded
						// from the DLL's per-slot hooks, log 627); the WRAITH
						// one is not yet.
						mod_object_customization->enemy_extra_flags = extra_flags;
						if (slot == MUTANT || slot == TEETH_SPIKES) {
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Enemy extra_flags %#x for slot %u (level %u)", extra_flags, slot, current_level);
						} else if (extra_flags != 0) {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Enemy extra_flags %#x for slot %u not implemented (level %u)", extra_flags, slot, current_level);
						}
					}
				}

				int16_t *const damages[3] = { &mod_object_customization->damage_1, &mod_object_customization->damage_2,
				                              &mod_object_customization->damage_3 };
				for (int32_t i = 0; i < 3 && offset < command_block_end_position; i++) {
					uint16_t damage = NG_READ_16(gfScriptFile, offset);
					if (damage != 0xffff) {
						*damages[i] = NGEnemyDamageAsPatched(slot, i + 1, (int16_t)damage, current_level);
						mod_object_customization->damage_set |= 1 << i;
					}
				}

				break;
			}
			case 0x0a: {
				// Animation=
				if (tables->level_animation_count >= MAX_NG_ANIMATIONS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Animation overflow! (level %u)", current_level);
					return 0;
					// Broken
				}

				NG_ANIMATION_RECORD &animation = tables->level_animation_table[tables->level_animation_count];
				animation.record_id = tables->level_animation_count;
				NGReadAnimationRecord(gfScriptFile, offset, command_block_end_position, &animation.record);
				tables->level_animation_count++;

				break;
			}
			case 0x0b: {
				// MirrorEffect= InFrontRoom, HiddenRoom, MIR_type, [animating array]
				uint16_t in_front_room = NG_READ_16(gfScriptFile, offset);
				uint16_t hidden_room = NG_READ_16(gfScriptFile, offset);
				uint16_t mirror_type = NG_READ_16(gfScriptFile, offset);

				// The rest is the clone-animating array: NGLE MOVEABLE ids
				// (optionally | an FMIR_ flag) whose twin in the hidden room
				// TRNG re-places every frame as the mirror image of the one in
				// the InFrontRoom. 0xffff is NGLE's IGNORE padding, not an id.
				// The ids are resolved against the level's own tables at level
				// setup - see T4PSetupMirrorAnimatings.
				uint16_t animatings[MAX_NG_MIRROR_ANIMATINGS] = {};
				int16_t animating_count = 0;
				while ((offset != command_block_end_position)) {
					uint16_t animating_index = NG_READ_16(gfScriptFile, offset);
					if (animating_index == 0xffff) {
						continue;
					}
					if (animating_count >= MAX_NG_MIRROR_ANIMATINGS) {
						NGLog(NG_LOG_TYPE_ERROR,
						      "NGReadNGGameflowInfo: MirrorEffect (rooms %u/%u, level %u) lists more than %d animatings - entry 0x%04x dropped",
						      in_front_room, hidden_room, current_level,
						      MAX_NG_MIRROR_ANIMATINGS, animating_index);
						continue;
					}
					animatings[animating_count++] = animating_index;
				}

				NGRegisterMirrorEffect((int32_t)current_level, (int16_t)in_front_room,
				                       (int16_t)hidden_room, (int16_t)mirror_type, animating_count,
				                       animatings);
				break;
			}
			case 0x0c: {
				// Elevator - a multi-floor NGLE-scripted lift. See NG_ELEVATOR
				// (above) for the compiled record layout and trng_elevator.h
				// for the runtime side (the 8-state machine, floordata
				// actions 27/28, GT_ELEVATOR_STARTS_FROM_FLOOR/STOPS_AT_FLOOR).
				uint16_t elevator_ngle_id = NG_READ_16(gfScriptFile, offset);
				uint16_t click_floor_distance = NG_READ_16(gfScriptFile, offset);
				uint16_t number_of_floors = NG_READ_16(gfScriptFile, offset);
				uint16_t elevator_flags = NG_READ_16(gfScriptFile, offset);
				// An empty flags field is "no flags" to TRNG (DLL 0x1006f63d), not
				// all sixteen of them (log 916: every elevator of Challenge of the
				// High Priest's last level leaves it empty).
				if (elevator_flags == 0xffff)
					elevator_flags = 0;
				uint16_t first_door_ngle_id = NG_READ_16(gfScriptFile, offset);
				uint16_t inner_keypad_ngle_id = NG_READ_16(gfScriptFile, offset);
				uint16_t speed = NG_READ_16(gfScriptFile, offset);

				uint16_t frame_item_count = 0;
				uint16_t frame_item_ngle_id[MAX_NG_ELEVATOR_FRAME_ITEMS] = {};
				// Every word up to the end of the record is read, so that a long
				// list can never stop the level's script being parsed (until log
				// 916 a 33rd item returned from here and the REST OF THE LEVEL'S
				// SCRIPT was lost). TRNG ends the list at the first IGNORE
				// (DLL 0x1006f75e).
				bool frame_items_ended = false;
				bool frame_items_overflowed = false;
				while (offset < command_block_end_position) {
					const uint16_t frame_item_id = NG_READ_16(gfScriptFile, offset);
					if (frame_item_id == 0xffff)
						frame_items_ended = true;
					if (frame_items_ended)
						continue;
					if (frame_item_count >= MAX_NG_ELEVATOR_FRAME_ITEMS) {
						if (!frame_items_overflowed)
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Elevator %u has more than %d frame items, the rest are dropped (level %u)",
							      (uint32_t)elevator_ngle_id, MAX_NG_ELEVATOR_FRAME_ITEMS, current_level);
						frame_items_overflowed = true;
						continue;
					}
					frame_item_ngle_id[frame_item_count++] = frame_item_id;
				}

				if (tables->level_elevator_count >= MAX_NG_ELEVATORS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many Elevator records! (level %u)", current_level);
				} else {
					NG_ELEVATOR_RECORD *rec = &tables->level_elevator_table[tables->level_elevator_count];
					rec->record_id = tables->level_elevator_count;
					rec->record.elevator_ngle_id = elevator_ngle_id;
					rec->record.click_floor_distance = click_floor_distance;
					rec->record.number_of_floors = number_of_floors;
					rec->record.elevator_flags = elevator_flags;
					rec->record.first_door_ngle_id = first_door_ngle_id;
					rec->record.inner_keypad_ngle_id = inner_keypad_ngle_id;
					rec->record.speed = speed;
					rec->record.frame_item_count = frame_item_count;
					for (uint16_t f = 0; f < frame_item_count; f++) {
						rec->record.frame_item_ngle_id[f] = frame_item_ngle_id[f];
					}
					tables->level_elevator_count++;

					if (T4P_GETENV("T4P_DEBUG_NG_BLOCKS")) {
						fprintf(stderr, "NGReadNGGameflowInfo: Elevator id=%u click_dist=%u floors=%u flags=%#06x first_door=%u keypad=%u speed=%u frame_items=%u (level %u)\n",
						        elevator_ngle_id, click_floor_distance, number_of_floors, elevator_flags,
						        first_door_ngle_id, inner_keypad_ngle_id, speed, frame_item_count, current_level);
						fflush(stderr);
					}
				}
				break;
			}
			case 0x0d: {
				// Keypad
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Keypad Unimplemented! (level %u)", current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x0e: {
				// AddEffect - a per-object effect (light/flame/smoke/mist/blood)
				// attached to a moveable by ACTION 48 and removed by ACTION 49.
				// See NG_ADD_EFFECT in the header.
				uint16_t id = NG_READ_16(gfScriptFile, offset);
				uint16_t effect_type = NG_READ_16(gfScriptFile, offset);
				// Per-type extras, hoisted out of the switch below so they can be
				// stored with the rest of the record.
				uint16_t light_intensity = 0;
				uint16_t maximum_spotlight_distance = 0;
				uint16_t light_color = 0;
				uint16_t size_of_mist_ball = 0;
				uint16_t number_of_mist_balls = 0;
				uint16_t color_of_mist = 0;
				uint16_t persistence_of_mist = 0;
				uint16_t flame_intensity = 0;
				uint16_t lara_burn_settings = 0;
				uint16_t flame_direction = 0;
				uint16_t flags_effects = NG_READ_16(gfScriptFile, offset);
				// IGNORE is "no flags" to TRNG's reader, not all sixteen: until log
				// 1053 a smoke that left the field empty came out as the motorbike's
				// exhaust, for good and whatever its object did.
				if (flags_effects == 0xffff)
					flags_effects = 0;
				uint16_t joint_type = NG_READ_16(gfScriptFile, offset);
				int16_t disp_x = NG_READ_16(gfScriptFile, offset);
				int16_t disp_y = NG_READ_16(gfScriptFile, offset);
				int16_t disp_z = NG_READ_16(gfScriptFile, offset);
				uint16_t durate_emit = NG_READ_16(gfScriptFile, offset);
				uint16_t durate_pause = NG_READ_16(gfScriptFile, offset);

				switch ((NG_ADD_EFFECT_TYPE)effect_type) {
					case NG_ADD_MIST: {
						if (offset == command_block_end_position)
							break;
						size_of_mist_ball = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						number_of_mist_balls = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						color_of_mist = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						persistence_of_mist = NG_READ_16(gfScriptFile, offset);
						// A word behind the fourth Extra has no place in the record the
						// executor reads (four bytes, +0x1c..+0x1f): skipped. Mists of
						// Avalon's two unshipped test levels have such a mist (log 806;
						// TRNG's own reader of this command was not read for it).
						while (offset < command_block_end_position) {
							(void)NG_READ_16(gfScriptFile, offset);
						}
						break;
					}
					case NG_ADD_LIGHT_BLINK:
					case NG_ADD_LIGHT_FLAT:
					case NG_ADD_LIGHT_GLOVE:
					case NG_ADD_LIGHT_SPOT: {
						if (offset == command_block_end_position)
							break;
						light_intensity = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						maximum_spotlight_distance = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						light_color = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						break;
					}
					case NG_ADD_FLAME: {
						if (offset == command_block_end_position)
							break;
						flame_intensity = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						lara_burn_settings = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						flame_direction = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						uint16_t flame_unknown = NG_READ_16(gfScriptFile, offset);
						if (offset == command_block_end_position)
							break;
						break;
					}
					case NG_ADD_SMOKE:
					case NG_ADD_BLOOD: {
						// Up to four Extra words behind DuratePause. TRNG's executor
						// (1.3.0.7 0x1004b3b9) hands the smoke worker (case 0x1004b435)
						// and the blood worker (0x1004b403) the item, the joint, the
						// displacement and the flags and nothing else: the Extra words
						// of these two types are read by nothing (log 804). Movement
						// At The Monastery's ten smoke records carry some - what
						// NG_Center left in the fields; they are skipped without a line.
						while (offset < command_block_end_position) {
							(void)NG_READ_16(gfScriptFile, offset);
						}
						break;
					}
				}

				// Store the record. Ids are script-authored and referenced by
				// ACTION 48's (E), which is a full 8 bits, so the whole 0-255 range
				// is trigger-addressable; this level uses ids up to 76.
				if (id >= MAX_NG_ADD_EFFECTS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: AddEffect id (%u) exceeds MAX_NG_ADD_EFFECTS! (level %u)", id, current_level);
				} else if (tables->level_add_effect_count >= MAX_NG_ADD_EFFECTS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many AddEffect records! (level %u)", current_level);
				} else {
					NG_ADD_EFFECT_RECORD *rec = &tables->level_add_effect_table[tables->level_add_effect_count];
					rec->record_id = id;
					rec->record.effect_type = effect_type;
					rec->record.flags_fadd = flags_effects;
					rec->record.joint_type = joint_type;
					rec->record.disp_x = disp_x;
					rec->record.disp_y = disp_y;
					rec->record.disp_z = disp_z;
					rec->record.durate_emit = durate_emit;
					rec->record.durate_pause = durate_pause;
					rec->record.light_intensity = light_intensity;
					rec->record.light_max_spot_distance = maximum_spotlight_distance;
					rec->record.light_color = light_color;
					rec->record.mist_size = size_of_mist_ball;
					rec->record.mist_ball_count = number_of_mist_balls;
					rec->record.mist_color = color_of_mist;
					rec->record.mist_persistence = persistence_of_mist;
					rec->record.flame_intensity = flame_intensity;
					rec->record.flame_burn_lara = lara_burn_settings;
					rec->record.flame_direction = flame_direction;
					tables->level_add_effect_count++;

					NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: AddEffect id=%u type=%u fadd=%#06x joint=%u disp=(%d,%d,%d) intensity=%u colour=%u (level %u)",
					      id, effect_type, flags_effects, joint_type, disp_x, disp_y, disp_z, light_intensity, light_color, current_level);
				}
				break;
			}
			case 0x0f: {
				// Detector
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Detector Unimplemented! (level %u)", current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x11: {
				// TextureSequence= (log 1193; trng_anim_texture.h): the record's words.
				std::vector<uint16_t> record_words;
				for (uint32_t k = 0; k < current_data_block_size_wide; k++)
					record_words.push_back(NG_READ_16(gfScriptFile, offset));
				NGRegisterTextureSequence(current_level, record_words.data(), (uint32_t)record_words.size());
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x12: {
				// Equipment: the record as written. What the amount means - the
				// LOAD_ flags of a weapon, shells by the box, one signed byte -
				// is the business of TRNG's routine (NGApplyEquipment, log 759).
				uint16_t object_id = NG_READ_16(gfScriptFile, offset);
				uint16_t amount = NG_READ_16(gfScriptFile, offset);

				int32_t cur_level_idx = 0;
				int32_t last_level_idx = MOD_LEVEL_COUNT;

				if (current_level != 0) {
					cur_level_idx = current_level;
					last_level_idx = current_level + 1;
				}

				for (; cur_level_idx < last_level_idx; cur_level_idx++) {
					MOD_EQUIPMENT_MODIFIER* equipment_modifiers = get_game_mod_level_stat_info(cur_level_idx)->equipment_modifiers;

					int32_t current_modifier_idx = 0;
					for (current_modifier_idx = 0; current_modifier_idx < MAX_EQUIPMENT_MODIFIERS; current_modifier_idx++) {
						if (equipment_modifiers[current_modifier_idx].object_id == -1) {
							equipment_modifiers[current_modifier_idx].object_id = object_id;
							equipment_modifiers[current_modifier_idx].amount = amount;
							equipment_modifiers[current_modifier_idx].trng_equipment = true;

							break;
						}
					}

					if (current_modifier_idx >= MAX_EQUIPMENT_MODIFIERS) {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Max equipment modifiers exceeded (level %u)", cur_level_idx);
					}
				}

				break;
			}
			case 0x13: {
				// MultiEnvCondition (WIP)
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				if (id >= MAX_NG_MULTI_ENV_CONDITIONS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Multi Env Condition id is not valid! (level %u)", current_level);
				} else {
					tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record_id = id;

					while (offset < command_block_end_position) {
						if (tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_count >= NG_MULTI_ENV_CONDITION_MAX_TRIPLETS) {
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: MultiEnvCondition triplet overflow! (level %u)", current_level);
							return 0;
							// Broken
						}

						int32_t index = tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_count;

						// A triplet its author cut short (the line holds fewer words; that NG_Center
						// drops trailing IGNOREs is not so for a Customize record, log 947): TRNG reads the missing words from the command that
						// FOLLOWS (0x10072ef6, `for (i = 0; i < left; i += 3)`) - an error of the
						// original. Corrected (the port's ruling, log 803): a word the record
						// does not hold is IGNORE, as in every other record. Louvre id 26 and
						// Mists of Avalon level 3 id 3 are the installed cases.
						uint16_t triplet_words[3] = { 0xffff, 0xffff, 0xffff };
						for (int32_t w = 0; w < 3 && offset < command_block_end_position; w++) {
							triplet_words[w] = NG_READ_16(gfScriptFile, offset);
						}
						tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_array[index].env_condition = triplet_words[0];
						tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_array[index].distance_for_env = triplet_words[1];
						tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_array[index].extra = triplet_words[2];

						tables->level_multi_env_condition_table[tables->level_multi_env_condition_count].record.env_condition_triplet_count++;
					}

					tables->level_multi_env_condition_count++;
				}

				break;
			}
			case 0x14: {
				// Customize (WIP)
				uint32_t customization_category = 0;
				uint32_t plugin_id = 0;
				if (!is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
					customization_category = NG_READ_16(gfScriptFile, offset);
				} else {
					customization_category = NG_READ_16(gfScriptFile, offset);
					plugin_id = NG_READ_16(gfScriptFile, offset);
				}

				// T4P_DEBUG_NG_CUSTOMIZE - one level deeper than T4P_DEBUG_NG_BLOCKS:
				// block type 0x14 is the Customize= wrapper for EVERY CUST_ record, so
				// a census of block types alone cannot tell "does this level author a
				// CUST_BAR" from "does it author a CUST_SPEED_MOVING" - both show up as
				// one 0x14 hit each. This prints the actual CUST_ category (+ plugin id
				// when nonzero, i.e. a plugin's own Customize namespace).
				if (T4P_GETENV("T4P_DEBUG_NG_CUSTOMIZE")) {
					fprintf(stderr, "NG_CUSTOMIZE: level=%u category=%#04x plugin_id=%u\n",
					        current_level, customization_category, plugin_id);
					fflush(stderr);
				}

				// TRNG carries a [Title] Customize into EVERY level for all categories
				// but 24, 37, 44 and 49: each dispatcher case (DLL 1.3.0.7 0x10069da1,
				// table 0x1006c094) ends in "if this is the title, copy the field into
				// the DEFAULT block", and the reader starts every level from that block
				// (0x1006d9a2 -> 0x1006c17c). So a case below that is parsed in [Title]
				// writes every level, and a level's own record then changes what IT
				// writes - most cases keep a field the script says IGNORE, so a level's
				// IGNORE keeps the title's value (log 900 read the nine cases that were
				// still kept for the title alone: 6, 9, 10, 11, 14, 27, 34, 35, 43).

				if (plugin_id == 0) {
					switch (customization_category) {
						case CUST_DISABLE_SCREAMING_HEAD: {

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_objects_info(cur_level_idx)->lara_scream_slot = -1;
							}
							break;
						}
						case CUST_SET_SECRET_NUMBER: {
							uint16_t secret_count = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_stat_info(cur_level_idx)->secret_count = secret_count;
							}

							break;
						}
						case CUST_SET_CREDITS_LEVEL: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_SET_CREDITS_LEVEL unimplemented! (level %u)", current_level);
							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_DISABLE_FORCING_ANIM_96: {
							// (a [Title] record goes for every level)
							for (uint32_t lvl = current_level; lvl < MOD_LEVEL_COUNT && lvl < (current_level == 0 ? (uint32_t)MOD_LEVEL_COUNT : current_level + 1); lvl++)
								get_game_mod_level_lara_info(lvl)->disable_forcing_anim_96 = true;

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_ROLLINGBALL_PUSHING: {
							// Distance, PushAnim, FailedAnim, FrameOfMoving, FrameOfActivation,
							// FramesOfInvulnerability, Speed -> TRNG's StrRollingPush at customize +0xa
							// (case 0x1006b9b8; an IGNORE field takes the default block's, and a [Title]
							// record goes into the default block). NGCustRollingBallPush is the reader (log 802).
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							for (int32_t i = 0; i < NG_RB_PUSH_FIELDS; i++) {
								int16_t word = -1;
								if (offset + sizeof(int16_t) <= record_end) {
									word = (int16_t)NG_READ_16(gfScriptFile, offset);
								}
								if (word == -1)
									continue;
								for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++)
									ng_rb_push[lvl][i] = word;
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_NEW_SOUND_ENGINE: {
							// Flags, SoundExtension (obsolete), LongFadeOut, ShortFadeOut -> customize
							// +0x1e, +0x20, +0x1a, +0x1c (1.3.0.7 case 0x1006baf9), each only when it
							// is not IGNORE. The record ends where its author stopped: Kitten's and
							// Louvre's two records hold the flags word alone (2, then 0), and the
							// "custom fade-out" lines this case used to print were the next
							// command's words (log 804). Nothing in the DLL reads the flags field
							// (the manual: "currently there are no NSE_ values"), so it is not
							// logged. The two fade lengths are followed since log 940 (audio.cpp,
							// "TRNG's new sound engine"); like every customize, a [Title] record
							// reaches every level and a level's own record that level.
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t nse_words[4] = { 0xffff, 0xffff, 0xffff, 0xffff };
							for (int32_t i = 0; i < 4 && offset + sizeof(int16_t) <= record_end; i++) {
								nse_words[i] = NG_READ_16(gfScriptFile, offset);
							}
							if (nse_words[2] != 0xffff || nse_words[3] != 0xffff) {
								int32_t cur_level_idx = 0;
								int32_t last_level_idx = MOD_LEVEL_COUNT;

								if (current_level != 0) {
									cur_level_idx = current_level;
									last_level_idx = current_level + 1;
								}

								for (; cur_level_idx < last_level_idx; cur_level_idx++) {
									MOD_LEVEL_AUDIO_INFO *nse_audio = get_game_mod_level_audio_info(cur_level_idx);

									if (nse_words[2] != 0xffff)
										nse_audio->ng_long_fade_ms = nse_words[2];
									if (nse_words[3] != 0xffff)
										nse_audio->ng_short_fade_ms = nse_words[3];
								}

								NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_NEW_SOUND_ENGINE long fade-out %d ms, short %d ms (-1 = the default; level %u)",
								      nse_words[2] != 0xffff ? (int32_t)nse_words[2] : -1, nse_words[3] != 0xffff ? (int32_t)nse_words[3] : -1, current_level);
							}

							offset = record_end;
							break;
						}
						case CUST_SPEED_MOVING: {
							// Customize=CUST_SPEED_MOVING, Speed
							//
							// The per-frame step for NG ACTION move triggers (30-35)
							// on everything that is not an ANIMATING with a non-zero
							// OCB. Engine default 32; this overrides it per level.
							//
							// Movement At The Monastery sets 10, and we ignored it —
							// so every scripted mover in that level ran 3.2x too fast,
							// which is why the finale's staging batch (bell, hanging
							// object, snowmobile, doors) reads as objects visibly
							// sliding around instead of a scene quietly being reset.
							uint16_t moving_speed = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								ng_levels[cur_level_idx].move_action_speed = moving_speed;
							}

							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_SPEED_MOVING = %u (level %u)",
							      moving_speed, current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SHATTER_RANGE: {
							uint16_t first_static_as_shatter = NG_READ_16(gfScriptFile, offset);
							uint16_t last_static_as_shatter = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								ng_levels[cur_level_idx].first_shatter_id = first_static_as_shatter;
								ng_levels[cur_level_idx].last_shatter_id = last_static_as_shatter;

								for (int32_t static_idx = 0; static_idx < NUMBER_STATIC_OBJECTS; static_idx++) {
									if (static_idx >= first_static_as_shatter && static_idx <= last_static_as_shatter) {
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].large_objects_can_shatter = true;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].creatures_can_shatter = true;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].lara_guns_can_shatter = true;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].record_shatter_state_in_savegames = true;
									} else {
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].large_objects_can_shatter = false;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].creatures_can_shatter = false;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].lara_guns_can_shatter = false;
										get_game_mod_level_statics_info(cur_level_idx)->static_info[static_idx].record_shatter_state_in_savegames = false;

									}
								}
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_WEAPON: {
							// Customize= CUST_WEAPON, SlotOfWeapon, WEAP_ flags,
							//   SoundForShot, FramesForRecharge, DurateFlash, Extra,
							//   MaxDistanceForAiming, FrameToTakeWeapon, FrameToLetWeapon,
							//   Random, VPositionOfWeapon, Unknown, FrameCounter,
							//   FrameMinRange, FrameMaxRange, OrigX, OrigY, OrigZ, OrigOrient
							// Omitted trailing fields are IGNORE (manual). The ones that
							// map onto a weapons[] row are stored per level and applied
							// at level start (NGApplyWeaponCustomization); the rest are
							// logged by name so a level that needs one says so.
							uint16_t w[19];
							for (int32_t i = 0; i < 19; i++) {
								if (offset + sizeof(int16_t) <= command_block_end_position) {
									w[i] = NG_READ_16(gfScriptFile, offset);
								} else {
									w[i] = 0xffff;
								}
							}
							int32_t weapon_type = -1;
							switch (w[0]) {
								case PISTOLS_ITEM:     weapon_type = WEAPON_PISTOLS;  break;
								case UZI_ITEM:         weapon_type = WEAPON_UZI;      break;
								case SHOTGUN_ITEM:     weapon_type = WEAPON_SHOTGUN;  break;
								case CROSSBOW_ITEM:    weapon_type = WEAPON_CROSSBOW; break;
								case GRENADE_GUN_ITEM: weapon_type = WEAPON_GRENADE;  break;
								case SIXSHOOTER_ITEM:  weapon_type = WEAPON_REVOLVER; break;
								default: break;
							}
							if (weapon_type < 0) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_WEAPON on slot %u, which is not a weapon slot (level %u)", w[0], current_level);
							} else {
								// TRNG's reader (1.3.0.7 0x100695c5) tests each of its eighteen
								// words for IGNORE and keeps the field when it is; in [Title] it
								// copies the weapon's record into the default block, so a level
								// starts from the title's weapon and changes what its own record
								// names (log 900 - until then a [Title] record stayed the title's
								// and an IGNORE word reset its field to stock).
								// The reader's field map (0x100695c5, 29 bytes a weapon):
								// flags +0, sound +2, recharge +4 (byte), flash +5 (byte),
								// aiming distance +6 (the word << 10: sectors to units, kept
								// to 16 bits), take +8 (byte), let +9 (byte), Random +0xa,
								// Extra +0xc, VPosition +0xe, Unknown +0x10, FrameCounter /
								// FrameMinRange / FrameMaxRange +0x12..+0x14 (bytes), OrigX /
								// OrigY / OrigZ / OrigOrient +0x15..+0x1b. Stored here as the
								// script words; NGApplyWeaponCustomization converts (log 948).
								auto keep = [](int16_t &field, uint16_t v) { if (v != 0xffff) field = (int16_t)v; };
								for (uint32_t lvl = current_level; lvl < (current_level == 0 ? (uint32_t)MOD_LEVEL_COUNT : current_level + 1); lvl++) {
									MOD_LEVEL_WEAPON_CUSTOMIZATION *lc = &get_game_mod_level_weapon_info(lvl)->weapon_customization[weapon_type];
									keep(lc->sound_for_shot, w[2]);
									keep(lc->frames_for_recharge, w[3]);
									keep(lc->durate_flash, w[4]);
									keep(lc->max_distance_for_aiming, w[6]);
									keep(lc->frame_to_take_weapon, w[7]);
									keep(lc->random, w[9]);
									keep(lc->v_position_of_weapon, w[10]);
									keep(lc->unknown, w[11]);
									keep(lc->frame_counter, w[12]);
									keep(lc->frame_min_range, w[13]);
									keep(lc->frame_max_range, w[14]);
									keep(lc->flags, w[1]);
									keep(lc->frame_to_let_weapon, w[8]);
									keep(lc->orig_x, w[15]);
									keep(lc->orig_y, w[16]);
									keep(lc->orig_z, w[17]);
									keep(lc->orig_orient, w[18]);
								}
								const MOD_LEVEL_WEAPON_CUSTOMIZATION *wc = &get_game_mod_level_weapon_info(current_level)->weapon_customization[weapon_type];
								NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_WEAPON slot %u: sound=%d recharge=%d flash=%d aim_dist=%d take_frame=%d random=%d vpos=%d aim_speed=%d frames=%d/%d/%d "
								      "flags=%d let_frame=%d orig=%d/%d/%d orient=%d (level %u)",
								      w[0], wc->sound_for_shot, wc->frames_for_recharge, wc->durate_flash, wc->max_distance_for_aiming,
								      wc->frame_to_take_weapon, wc->random, wc->v_position_of_weapon, wc->unknown, wc->frame_counter,
								      wc->frame_min_range, wc->frame_max_range, wc->flags, wc->frame_to_let_weapon, wc->orig_x, wc->orig_y,
								      wc->orig_z, wc->orig_orient, current_level);
								// What TRNG does with the rest - by the routines that read the
								// level's record while the game runs (log 948, built in log
								// 1223 - trng_inventory.cpp, "CUST_WEAPON while the game runs"):
								// the WEAP_ flags of every weapon (1 = no auto-shot,
								// 0x100cb48e; 2 = no change to the pistols when the ammunition
								// runs out, 0x100d606d..), FrameToLetWeapon of the three one-gun
								// weapons (0x100cb458..), OrigX / OrigY / OrigZ of the crossbow
								// (0x100b9e3e) and the grenade gun (0x100d600f), OrigOrient of
								// those two (0x100caefb / 0x100cb11c). The level load applies
								// recharge and the three frame fields to the two-gun weapons
								// only; nothing reads Extra, FrameToLetWeapon of a two-gun
								// weapon (its take frame serves both), the origin of a weapon
								// that fires no projectile, or a WEAP_ bit above 2: those do
								// nothing in TRNG either.
								const bool two_gun = weapon_type == WEAPON_PISTOLS || weapon_type == WEAPON_REVOLVER || weapon_type == WEAPON_UZI;
								const bool projectile = weapon_type == WEAPON_CROSSBOW || weapon_type == WEAPON_GRENADE;
								if (w[1] != 0xffff && (w[1] & ~3u)) {
									NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_WEAPON slot %u WEAP_ bits %#x do nothing, in TRNG either - it knows 1 and 2 (level %u)", w[0], w[1] & ~3u, current_level);
								}
								static const char *rest_names[] = { "Extra", "FrameToLetWeapon", "FrameCounter", "FrameMinRange", "FrameMaxRange", "OrigX", "OrigY", "OrigZ", "OrigOrient", "FramesForRecharge" };
								static const int32_t rest_index[] = { 5, 8, 12, 13, 14, 15, 16, 17, 18, 3 };
								for (int32_t i = 0; i < 10; i++) {
									const int32_t k = rest_index[i];
									if (w[k] == 0xffff)
										continue;
									bool live;
									switch (k) {
										case 8:  live = !two_gun; break;                       // FrameToLetWeapon
										case 3:                                                // FramesForRecharge
										case 12: case 13: case 14: live = two_gun; break;
										case 15: case 16: case 17: case 18: live = projectile; break;
										default: live = false; break;                          // Extra
									}
									if (!live) {
										NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_WEAPON slot %u field %s=%u does nothing for this weapon, in TRNG either (log 948; level %u)", w[0], rest_names[i], w[k], current_level);
									}
								}
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_AMMO: {
							// Stored into MOD_LEVEL_AMMO_INFO below. LIVE at runtime
							// (2026-08-17): Damage - FireWeapon's hitscan hit and the
							// crossbow bolt's direct hit read it (the mod defaults
							// reproduce the stock weapons[] values). The pickup
							// amounts are live since log 779 (NGSetAmmoPickup), explosion
							// damage, speed and gravity since log 780
							// (NGSetAmmoFlight), the grenade fuse, the AddEffect id and
							// the trigger-group ids since log 781 (NGSetAmmoExtras), the
							// two push flags since log 886
							// (grenade Damage has no stock read site in EITHER engine,
							// so ABC's Coal Ammo Damage=100 record is faithfully inert).
							// A record SHORTER than the eleven words TRNG's reader
							// takes (0x10069a94 on: it has no length and reads on into
							// the next script record) - Cleopatra's Tomb writes slot +
							// five words for its crossbow ammunition, and the original
							// then takes the next record's header and arguments as
							// the hit TriggerGroup, explosion damage, speed, gravity,
							// effect and end TriggerGroup. That is an error of the
							// original (log 789): a word the record does not have is
							// IGNORE here. Until 789 this parser read two of those
							// stray words itself and reported a size mismatch.
							const size_t cust_ammo_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							auto ammo_word = [&]() -> uint16_t {
								return offset < cust_ammo_end ? NG_READ_16(gfScriptFile, offset) : (uint16_t)0xffff;
							};
							uint16_t ammo_slot = ammo_word();
							uint16_t ammo_flags = ammo_word();
							uint16_t damage = ammo_word();
							uint16_t shots_for_box = ammo_word();
							uint16_t shots_with_weapon = ammo_word();
							uint16_t extra = ammo_word();
							uint16_t id_trigger_group_when_hit_enemy = ammo_word();
							uint16_t damage_for_explosion = ammo_word();

							if (T4P_GETENV("T4P_DEBUG_CUST_AMMO")) {
								fprintf(stderr, "CUST_AMMO_PARSE: level=%u ammo_slot=%u flags=%#x damage=%d dmg_explosion=%d shots_box=%d shots_weap=%d extra=%d tg_hit=%d\n",
								        current_level, ammo_slot, ammo_flags, (int16_t)damage, (int16_t)damage_for_explosion,
								        (int16_t)shots_for_box, (int16_t)shots_with_weapon, (int16_t)extra, (int16_t)id_trigger_group_when_hit_enemy);
								fflush(stderr);
							}
							uint16_t speed = 0xffff;
							if (offset < command_block_end_position) {
								speed = NG_READ_16(gfScriptFile, offset);
							}
							uint16_t gravity = 0xffff;
							if (offset < command_block_end_position) {
								gravity = NG_READ_16(gfScriptFile, offset);
							}
							uint16_t id_add_effect_to_ammo = 0xffff;
							if (offset < command_block_end_position) {
								id_add_effect_to_ammo = NG_READ_16(gfScriptFile, offset);
							}
							uint16_t id_trigger_group_at_end = 0xffff;
							if (offset < command_block_end_position) {
								id_trigger_group_at_end = NG_READ_16(gfScriptFile, offset);
							}

							// TRNG's reader (1.3.0.7 0x100698ca, the same in 1.2.2.6)
							// takes ELEVEN words after the slot and nothing behind
							// them. Coyote Creek 2 writes one argument too many in
							// levels 3 and 4 (eight records); it is ignored there,
							// and was reported as a size mismatch here until log 779.
							if (offset < command_block_end_position) {
								NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: CUST_AMMO for slot %u has %d word(s) more than TRNG reads - ignored, as TRNG ignores them (level %u)",
								      ammo_slot, (int32_t)((command_block_end_position - offset) / sizeof(int16_t)), current_level);
								offset = command_block_end_position;
							}

							// Parsed in [Title], the record is every level's: the reader
							// copies the ammunition's record into the default block
							// (0x10069bef, 0x16 bytes), and each field below keeps its value
							// when the script says IGNORE - so a level's own record changes
							// only what it names (log 900; until then a [Title] record stayed
							// the title's).
							for (uint32_t ammo_lvl = current_level; ammo_lvl < (current_level == 0 ? (uint32_t)MOD_LEVEL_COUNT : current_level + 1); ammo_lvl++) {
								const bool ammo_report = ammo_lvl == current_level;
								// What the box and the weapon give when picked up - LIVE
								// since log 779 (NGPickedUpWeaponOrAmmo). The table starts
								// from TRNG's defaults by itself.
								NGSetAmmoPickup((int32_t)ammo_lvl, ammo_slot, shots_for_box, shots_with_weapon);
								// ... and how its projectile flies and what its explosion
								// takes - live since log 780.
								NGSetAmmoFlight((int32_t)ammo_lvl, ammo_slot, damage_for_explosion, speed, gravity);
								// ... the grenade fuse, the effect hung on the projectile
								// and the two TriggerGroups - live since log 781.
								NGSetAmmoExtras((int32_t)ammo_lvl, ammo_slot, ammo_flags, extra, id_trigger_group_when_hit_enemy,
								                id_add_effect_to_ammo, id_trigger_group_at_end);

								MOD_LEVEL_WEAPON_INFO *weapon_info = get_game_mod_level_weapon_info(ammo_lvl);
								MOD_LEVEL_AMMO_INFO *ammo_info = nullptr;

								switch (ammo_slot) {
									case PISTOLS_AMMO_ITEM:
										ammo_info = &weapon_info->pistol_ammo_info;
										break;
									case UZI_AMMO_ITEM:
										ammo_info = &weapon_info->uzi_ammo_info;
										break;
									case SHOTGUN_AMMO1_ITEM:
										ammo_info = &weapon_info->shotgun_1_ammo_info;
										break;
									case SHOTGUN_AMMO2_ITEM:
										ammo_info = &weapon_info->shotgun_2_ammo_info;
										break;
									case CROSSBOW_AMMO1_ITEM:
										ammo_info = &weapon_info->crossbow_1_ammo_info;
										break;
									case CROSSBOW_AMMO2_ITEM:
										ammo_info = &weapon_info->crossbow_2_ammo_info;
										break;
									case CROSSBOW_AMMO3_ITEM:
										ammo_info = &weapon_info->crossbow_3_ammo_info;
										break;
									case GRENADE_GUN_AMMO1_ITEM:
										ammo_info = &weapon_info->grenade_1_ammo_info;
										break;
									case GRENADE_GUN_AMMO2_ITEM:
										ammo_info = &weapon_info->grenade_2_ammo_info;
										break;
									case GRENADE_GUN_AMMO3_ITEM:
										ammo_info = &weapon_info->grenade_3_ammo_info;
										break;
									case SIXSHOOTER_AMMO_ITEM:
										ammo_info = &weapon_info->six_shooter_ammo_info;
										break;
									default:
										// TRNG cannot honour this either. Its customize struct
										// carries exactly the eleven StrCustAmmo members the
										// manual lists (AmmoPistols .. AmmoGranateLuminose) and
										// has nowhere to put anything else, so a CUST_AMMO on
										// an undocumented slot is dropped there too. TRBiohazard
										// asks for FLARE_INV_ITEM (373) in every level, wanting
										// 6 flares per box; TRNG ignores it and the box gives
										// tomb4's 12. Faithful, so: a note, not an error.
										if (ammo_report) {
											NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: CUST_AMMO on slot %u is not an ammo slot TRNG can store - ignored, as TRNG ignores it (level %u)", ammo_slot, current_level);
										}
										break;
								}

								if (ammo_info) {
									if (ammo_flags != 0xffff) {
										// AMMO_PUSH_TARGET, AMMO_PUSH_LARA (log 886) and
										// AMMO_SET_GRENADE_TIMER (log 781) are carried out
										// from the record NGSetAmmoExtras keeps.
										if (ammo_flags & AMMO_ADD_GUN_SHELL)
											ammo_info->add_pistol_shell = true;
										if (ammo_flags & AMMO_ADD_SHOTGUN_SHELL)
											ammo_info->add_shotgun_shell = true;
										if (ammo_flags & AMMO_REMOVE_SHOTGUN_SHELL)
											ammo_info->add_shotgun_shell = false;
									}

									if (damage != 0xffff) {
										ammo_info->damage = damage;
									}

									if (damage_for_explosion != 0xffff) {
										ammo_info->explosion_damage = damage_for_explosion;
									}

									if (shots_for_box != 0xffff) {
										ammo_info->ammo_pickup_amount = shots_for_box;
									}

									if (shots_with_weapon != 0xffff) {
										ammo_info->weapon_pickup_amount = shots_with_weapon;
									}

									if (speed != 0xffff) {
										ammo_info->speed = speed;
									}

									if (gravity != 0xffff) {
										ammo_info->gravity = gravity;
									}

									if (id_trigger_group_when_hit_enemy != 0xffff) {
										ammo_info->trng_trigger_id_when_enemy_hit = id_trigger_group_when_hit_enemy;
									}

									if (id_trigger_group_at_end != 0xffff) {
										ammo_info->trng_trigger_id_at_end = id_trigger_group_at_end;
									}

									// The AddEffect is hung on every projectile of this
									// type when it is fired (NGCustomizeFiredProjectileTail,
									// log 781); hitscan ammunition has no item to carry it,
									// as in TRNG (only the grenade and bolt routines read the
									// field). This line was a stale error until log 944.
									if (id_add_effect_to_ammo != 0xffff) {
										ammo_info->trng_effect = id_add_effect_to_ammo;
									}
								}
							}

							break;
						}
						case CUST_SHOW_AMMO_COUNTER: {
							uint16_t color = NG_READ_16(gfScriptFile, offset);
							uint16_t format_flags = NG_READ_16(gfScriptFile, offset);
							uint16_t blink_time = NG_READ_16(gfScriptFile, offset);
							uint16_t size_character = NG_READ_16(gfScriptFile, offset);
							uint16_t show_counter_flags = 0xffff;
							if (offset < command_block_end_position) {
								show_counter_flags = NG_READ_16(gfScriptFile, offset);
							}

							// Collected per level and published by NGLoadTablesForLevel.
							// Parsed in [Title], the record is every level's (the case,
							// 1.3.0.7 0x1006bbdd, copies its 0x89 bytes into the default
							// block). Its four text fields are written whole each time,
							// and the reader (0x1006c19b, TextFormat='s too) turns an
							// IGNORE into a fixed value: colour 2 (CL_WHITE), FT 1, blink
							// 0x10, SC 0 (log 901). The SHOWC_ flags are kept when the
							// script says IGNORE, so a level's IGNORE keeps the title's
							// flags (log 900; factory 0).
							{
								uint32_t first = (current_level != 0) ? current_level : 0;
								uint32_t last = (current_level != 0) ? current_level + 1 : MAX_NG_LEVELS;
								for (uint32_t lvl = first; lvl < last && lvl < MAX_NG_LEVELS; lvl++) {
									NG_AMMO_COUNTER_SETTINGS &s = ng_ammo_counter_per_level[lvl];
									s.enabled = true;
									s.color_cl = (color != 0xffff) ? color : (uint16_t)CL_WHITE;
									s.flags_ft = (format_flags != 0xffff) ? format_flags : (uint16_t)FT_BOTTOM_CENTER;
									s.blink_time = (blink_time != 0xffff) ? blink_time : 0x10;
									s.size_sc = (size_character != 0xffff) ? size_character : 0;
									if (show_counter_flags != 0xffff) {
										s.showc_flags = show_counter_flags;
									}
								}
							}

							if (T4P_GETENV("T4P_DEBUG_AMMO_COUNTER")) {
								fprintf(stderr, "CUST_SHOW_AMMO_COUNTER: level=%u color_cl=%u format_ft=%#06x blink=%u size_sc=%u showc=%#06x\n",
								        current_level, color, format_flags, blink_time, size_character, show_counter_flags);
								fflush(stderr);
							}
							break;
						}
						case CUST_SET_INV_ITEM: {
							// `Customize= CUST_SET_INV_ITEM, <object slot>` marks an
							// inventory item INVARIABLE: "items that will remain in the
							// inventory after it is used, like the Binoculars" (manual
							// p. 286). One slot per command; a level may write several,
							// so this ACCUMULATES rather than assigning.
							//
							// Mists of Avalon needs it for its two-lock doors: levels
							// 2, 3 and 4 mark KEY_ITEM2 (204, "Treasure Room Key") and
							// KEY_ITEM5 (207) invariable, and Croft Manor's treasure
							// door has TWO KEY_HOLE2 items that both want the same key.
							// Without it the first lock consumes it and the door can
							// never be opened.
							int16_t inv_item_slot = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								if (inv_item_slot >= 0 && inv_item_slot < NUMBER_OBJECTS) {
									get_game_mod_level_misc_info(cur_level_idx)->invariable_inventory_slot[inv_item_slot] = true;
								}
							}

							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_SET_INV_ITEM slot %d is invariable (level %u)",
							      (int32_t)inv_item_slot, current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SET_JEEP_KEY_SLOT: {
							int16_t jeep_key_slot = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								if (jeep_key_slot != -1) {
									get_game_mod_level_objects_info(cur_level_idx)->jeep_key_slot = jeep_key_slot;
								}
							}
							break;
						}
						case CUST_STATIC_TRANSPARENCY: {
							// Customize=CUST_STATIC_TRANSPARENCY, GlassOpacity, IceOpacity
							// Percentages 0-100, stored as the alpha word * 255 / 100
							// (case 0x1006bc4e: movsx, imul 0xff, idiv 100); 0xffff is
							// the script's IGNORE, which keeps the value the level has -
							// the factory one, or the [Title]'s (the case copies both
							// into the default block; log 900).
							//
							// A percentage above 100 (or below 0) is not taken: TRNG
							// stores it too, and its drawer's `shl eax, 0x18` then
							// keeps only the low byte - 101 % becomes alpha 1, nearly
							// invisible. An error of the original, not followed.
							uint16_t glass_opacity = NG_READ_16(gfScriptFile, offset);
							uint16_t ice_opacity = NG_READ_16(gfScriptFile, offset);
							for (uint32_t lvl = current_level; lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
								NG_STATIC_TRANSPARENCY &t = ng_static_transparency_per_level[lvl];
								if (glass_opacity != 0xffff && glass_opacity <= 100)
									t.glass = (uint16_t)(glass_opacity * 255 / 100);
								if (ice_opacity != 0xffff && ice_opacity <= 100)
									t.ice = (uint16_t)(ice_opacity * 255 / 100);
							}
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_STATIC_TRANSPARENCY %u%% %u%% -> glass alpha %u, ice alpha %u (level %u)",
							      glass_opacity, ice_opacity, ng_static_transparency_per_level[current_level].glass,
							      ng_static_transparency_per_level[current_level].ice, current_level);
							break;
						}
						case CUST_SET_STATIC_DAMAGE: {
							int16_t damage = NG_READ_16(gfScriptFile, offset);
							int16_t poison_intensity = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								if (damage != -1) {
									get_game_mod_level_misc_info(cur_level_idx)->damage_static_interaction = damage;
								}
								if (poison_intensity != -1) {
									get_game_mod_level_misc_info(cur_level_idx)->poison_static_interaction = poison_intensity;
								}
							}
							break;
						}
						case CUST_LOOK_TRANSPARENT: {
							int16_t is_enabled = NG_READ_16(gfScriptFile, offset);

							bool use_look_transparency = true;
							if (is_enabled == 0) {
								use_look_transparency = false;
							} else if (is_enabled == 1) {
								use_look_transparency = true;
							} else {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_LOOK_TRANSPARENT type unimplemented! (level %u)", current_level);
							}

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_lara_info(cur_level_idx)->use_look_transparency = use_look_transparency;
							}
							break;
						}
						case CUST_HAIR_TYPE: {
							uint16_t hair_type = NG_READ_16(gfScriptFile, offset);

							// IGNORE keeps what the title gave (1.3.0.7 0x1006b948); any other number is stored and
							// one the hair routine does not know leaves the level's own flag (0x100ccb8e).
							if (hair_type == 0xffff)
								break;

							LARA_HAIR_TYPE type = LARA_HAIR_TYPE_DEFAULT;

							switch (hair_type) {
								case 1:   // HAIR_PAGE_BOY
									type = LARA_HAIR_TYPE_NONE;
									break;
								case 2:   // HAIR_TWO_PLAITS
									type = LARA_HAIR_TYPE_PIGTAILS;
									break;
								case 3:   // HAIR_ONE_PONYTAIL
								case 4:   // HAIR_ONE_TR5_PONYTAIL: the same to the byte in every build a game ships (1.2.2.6
								          // 0x1009dd95, 1.2.2.7 0x100b9bb6, 1.3.0.7 0x100ccc1b). Its table of head vertices
								          // (25 - 28, in Paolone's source) is written nowhere: the ponytail hangs from the
								          // grown Lara's 37 - 40 (log 1226).
									type = LARA_HAIR_TYPE_BRAID;
									break;
							}

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_lara_info(cur_level_idx)->hair_type = type;
							}
							break;
						}
						case CUST_KEEP_DEAD_ENEMIES: {
							int16_t is_enabled = NG_READ_16(gfScriptFile, offset);

							bool fade_dead_enemies = true;
							if (is_enabled == 1) {
								fade_dead_enemies = false;
							} else if (is_enabled == 0) {
								fade_dead_enemies = true;
							} else {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_KEEP_DEAD_ENEMIES type unimplemented! (level %u)", current_level);
							}

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_creature_info(cur_level_idx)->fade_dead_enemies = fade_dead_enemies;
							}
							break;
						}
						case CUST_SET_OLD_CD_TRIGGER: {
							int16_t is_enabled = NG_READ_16(gfScriptFile, offset);

							bool old_cd_trigger = true;
							if (is_enabled == 1) {
								old_cd_trigger = false;
							} else if (is_enabled == 0) {
								old_cd_trigger = true;
							} else {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_SET_OLD_CD_TRIGGER type unimplemented! (level %u)", current_level);
							}

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_audio_info(cur_level_idx)->old_cd_trigger_system = old_cd_trigger;
							}
							break;
						}
						case CUST_ESCAPE_FLY_CAMERA:
						case CUST_PAUSE_FLY_CAMERA: {
							// Customize=CUST_ESCAPE_FLY_CAMERA / CUST_PAUSE_FLY_CAMERA,
							// ENABLED/DISABLED, KeyBoardScanCode (log 1213; TRNG 1.3.0.7
							// 0x1006a8c2 / 0x1006a921). IGNORE keeps the key the level has:
							// Escape / P, or the [Title]'s. What the keys do: spotcam.cpp.
							const int16_t enabled = offset < command_block_end_position ? (int16_t)NG_READ_16(gfScriptFile, offset) : -1;
							const int16_t key = offset < command_block_end_position ? (int16_t)NG_READ_16(gfScriptFile, offset) : -1;
							if (key != -1 && (uint16_t)key > 0xff) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: key code %u of a fly-by key is beyond the 256 keys (level %u)", (uint16_t)key, current_level);
							}

							for (int32_t lvl = current_level; lvl < (current_level == 0 ? MOD_LEVEL_COUNT : (int32_t)current_level + 1); lvl++) {
								MOD_LEVEL_MISC_INFO* misc = get_game_mod_level_misc_info(lvl);
								bool& on = customization_category == CUST_ESCAPE_FLY_CAMERA ? misc->flyby_escape : misc->flyby_pause;
								uint16_t& code = customization_category == CUST_ESCAPE_FLY_CAMERA ? misc->flyby_escape_key : misc->flyby_pause_key;

								if (enabled == 1)
									on = true;

								if (key != -1)
									code = (uint16_t)key > 0xff ? 0 : (uint16_t)key;   // 0 is no key
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_TEXT_ON_FLY_SCREEN: {
							bool text_on_fly_screen = NG_READ_16(gfScriptFile, offset);
							// [Title]'s value is every level's until the level sets its own (log 798).
							for (int32_t lvl = current_level; lvl < (current_level == 0 ? MOD_LEVEL_COUNT : (int32_t)current_level + 1); lvl++) {
								get_game_mod_level_misc_info(lvl)->draw_legend_on_flyby = text_on_fly_screen;
							}

							break;
						}
						case CUST_TEXT_ON_FIXED_CAMERA: {
							// TRNG 1.3.1.0 (log 1318): texts lie over a pop-up picture under a fixed camera too. Here they always do.
							break;
						}
						case CUST_CD_SINGLE_PLAYBACK: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_CD_SINGLE_PLAYBACK unimplemented! (level %u)", current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_ADD_DEATH_ANIMATION: {
							// Customize=CUST_ADD_DEATH_ANIMATION, SlotOfCreature, AnimNumber
							//
							// "Adds a dying animation for a DEMIGOD or other immortal
							// creature" — for slots whose control routine has no death
							// path at all because in vanilla they cannot die. SETHA is
							// the case in point: `if (hit_points <= 0) hit_points = 0;`
							// and nothing else, so without this the body just freezes.
							//
							// AnimNumber is relative to the slot's own animations.
							uint16_t death_slot = NG_READ_16(gfScriptFile, offset);
							uint16_t death_anim = 0xffff;
							if (offset < command_block_end_position) {
								death_anim = NG_READ_16(gfScriptFile, offset);
							}

							// One of the four categories TRNG does NOT carry from [Title]
							// to the levels (24, 37, 44, 49 - their dispatcher cases have
							// no title branch): the list lives in the level's own block.
							// Until log 798 a title record was written into every level.
							MOD_LEVEL_OBJECT_CUSTOMIZATION *death_cust = get_game_mod_level_object_customization_for_slot(current_level, death_slot);
							if (death_cust && death_anim != 0xffff) {
								death_cust->death_animation = (int16_t)death_anim;
							}

							if (!death_cust) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_ADD_DEATH_ANIMATION names invalid slot %u (level %u)", death_slot, current_level);
							} else if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
								fprintf(stderr, "ENEMY: CUST_ADD_DEATH_ANIMATION slot=%u anim=%u (level %u)\n",
								        death_slot, death_anim, current_level);
								fflush(stderr);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_BAR: {
							// Customize=CUST_BAR, BarType (BAR_), FlagsBar (FBAR_), XOrigin,
							// YOrigin, XSize, YSize, IdColor1, IdColor2, Extra
							//
							// Origin/size are pixels against a 640x480 reference, which is
							// exactly what GetRenderScale already assumes, so they go into
							// the manifest untouched. IGNORE in any of the four preserves
							// the engine default. IdColor1/IdColor2 are ColorRGB= ids, NOT
							// CL_ constants (NGScriptColorRGB).
							uint16_t bar_type = NG_READ_16(gfScriptFile, offset);
							uint16_t bar_flags = NG_READ_16(gfScriptFile, offset);
							uint16_t org_x = NG_READ_16(gfScriptFile, offset);
							uint16_t org_y = NG_READ_16(gfScriptFile, offset);
							uint16_t size_x = NG_READ_16(gfScriptFile, offset);
							uint16_t size_y = NG_READ_16(gfScriptFile, offset);
							// NG_READ_16 is a two-statement macro (read then advance), so it
							// cannot appear in a ternary - read these the long way.
							uint16_t id_color1 = 0xffff;
							uint16_t id_color2 = 0xffff;
							uint16_t bar_extra = 0xffff;
							if (offset < command_block_end_position) {
								id_color1 = NG_READ_16(gfScriptFile, offset);
							}
							if (offset < command_block_end_position) {
								id_color2 = NG_READ_16(gfScriptFile, offset);
							}
							if (offset < command_block_end_position) {
								bar_extra = NG_READ_16(gfScriptFile, offset);
							}

							if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
								fprintf(stderr, "CUST_BAR: level=%u type=%u flags=%#06x org=(%d,%d) size=(%d,%d) color1=%u color2=%u extra=%u\n",
								        current_level, bar_type, bar_flags, (int16_t)org_x, (int16_t)org_y,
								        (int16_t)size_x, (int16_t)size_y, id_color1, id_color2, bar_extra);
								fflush(stderr);
							}

							if (bar_type < NG_BAR_TYPE_COUNT) {
								const uint32_t rgb1 = id_color1 != 0xffff ? NGScriptColorRGB(tables, id_color1, 0x00ff00, "CUST_BAR", current_level) : 0;
								const uint32_t rgb2 = id_color2 != 0xffff ? NGScriptColorRGB(tables, id_color2, 0x00ff00, "CUST_BAR", current_level) : 0;
								uint32_t first = (current_level != 0) ? current_level : 0;
								uint32_t last = (current_level != 0) ? current_level + 1 : MAX_NG_LEVELS;
								// Field by field as TRNG's case (1.3.0.7 0x1006ab5f): the flags
								// and the two sizes are kept when the script says IGNORE - so a
								// level's IGNORE keeps the [Title]'s or an earlier record's
								// value (log 900); the position and Extra are written as they
								// are, and an IGNORE colour is the bar's factory colour
								// (0x10241270), the "IGNORE = default" the publisher applies.
								// Until log 900 a record replaced the whole bar.
								//
								// Extra has a second form by the flags the record ends up with
								// (0x1006ac59 .. 0x1006acb7): the slider's mask colour, then - the
								// later store wins - the boat's tank.
								uint32_t mask = 0x808080;
								const uint16_t flags = bar_flags != 0xffff ? bar_flags : ng_cust_bars_per_level[first][bar_type].flags;
								if ((flags & NG_FBAR_SOUND_BAR_ANIM) && bar_extra != 0xffff)
									mask = NGScriptColorRGB(tables, bar_extra, 0x00ff00, "CUST_BAR's mask", current_level);
								for (uint32_t lvl = first; lvl < last && lvl < MAX_NG_LEVELS; lvl++) {
									NG_CUST_BAR &b = ng_cust_bars_per_level[lvl][bar_type];
									if (bar_flags != 0xffff)
										b.flags = bar_flags;
									if (!b.set || size_x != 0xffff)
										b.size_x = (int16_t)size_x;
									if (!b.set || size_y != 0xffff)
										b.size_y = (int16_t)size_y;
									b.set = true;
									b.org_x = (int16_t)org_x;
									b.org_y = (int16_t)org_y;
									b.id_color1 = id_color1;
									b.id_color2 = id_color2;
									b.rgb1 = rgb1;
									b.rgb2 = rgb2;
									b.extra = bar_extra;
									if (b.flags & NG_FBAR_SOUND_BAR_ANIM)
										b.extra_long = mask;
									if (b.flags & NG_FBAR_USED_FOR_BOAT_FUEL)
										b.extra_long = bar_extra;
									b.from_title = (current_level == 0 && lvl != 0);
								}
							} else {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_BAR unknown BarType %u! (level %u)", bar_type, current_level);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_NO_TIME_IN_SAVELIST: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_NO_TIME_IN_SAVELIST unimplemented! (level %u)", current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_PARALLEL_BARS: {
							// Customize=CUST_PARALLEL_BARS, FlagsParallelBar (PB_...), SpeedForSlide,
							// MaxTurns. TRNG's case (1.3.0.7 0x1006b89d) writes each of the three
							// words only when it is not IGNORE, and in [Title] copies them into
							// the default block, whose factory values are 0, 6 and 10 (0x100ba6e6)
							// - the struct's own defaults here (speed -1 = 6). So a level's IGNORE
							// keeps the title's value (log 900; until then it reset the default).
							uint16_t pb_flags = 0xffff;
							uint16_t pb_speed = 0xffff;
							if (offset < command_block_end_position) {
								pb_flags = NG_READ_16(gfScriptFile, offset);
							}
							if (offset < command_block_end_position) {
								pb_speed = NG_READ_16(gfScriptFile, offset);
							}
							uint16_t pb_max_turns = 0xffff;
							if (offset < command_block_end_position) {
								pb_max_turns = NG_READ_16(gfScriptFile, offset);
							}

							// All six PB_ flags are consumed in parallel_bars.cpp since
							// log 825 (the charge system, the multiple endings).
							if (pb_flags != 0xffff && (pb_flags & ~0x003f)) {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_PARALLEL_BARS flags %#06x: bits outside the six PB_ flags! (level %u)", pb_flags, current_level);
							}

							uint32_t first = (current_level != 0) ? current_level : 0;
							uint32_t last = (current_level != 0) ? current_level + 1 : MAX_NG_LEVELS;
							for (uint32_t lvl = first; lvl < last && lvl < MAX_NG_LEVELS; lvl++) {
								NG_CUST_PARALLEL_BARS &pb = ng_cust_parallel_bars_per_level[lvl];
								pb.set = true;
								if (pb_flags != 0xffff)
									pb.flags = pb_flags;
								if (pb_speed != 0xffff)
									pb.speed_for_slide = (int16_t)pb_speed;
								if (pb_max_turns != 0xffff)
									pb.max_turns = (int16_t)pb_max_turns;
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_CAMERA: {
							int16_t fcam_properties = NG_READ_16(gfScriptFile, offset);
							int16_t distance_chase_cam = NG_READ_16(gfScriptFile, offset);
							int16_t v_orient_chase_cam = NG_READ_16(gfScriptFile, offset);
							int16_t h_orient_chase_cam = NG_READ_16(gfScriptFile, offset);
							int16_t distance_combat_cam = NG_READ_16(gfScriptFile, offset);
							int16_t v_orient_combat_cam = NG_READ_16(gfScriptFile, offset);
							int16_t distance_look_cam = NG_READ_16(gfScriptFile, offset);
							int16_t height_look_cam = NG_READ_16(gfScriptFile, offset);
							int16_t speed_camera = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								if (fcam_properties != -1) {
									if (fcam_properties & 0x01) {
										get_game_mod_level_camera_info(cur_level_idx)->disable_battle_camera = true;
									}
									if (fcam_properties & ~0x01) {
										NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_CAMERA unsupported FCAM_ property! (level %u)", current_level);
									}
								}
								if (distance_chase_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->chase_camera_distance = distance_chase_cam;
								}
								if (v_orient_chase_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->chase_camera_vertical_orientation = v_orient_chase_cam;
								}
								if (h_orient_chase_cam != -1) {
									// Honoured since the PARAM_SET_CAMERA work gave the
									// chase camera a horizontal-orientation consumer
									// (ChaseCamera's `angle = target_angle + y_rot`).
									// No installed level sets it - every CUST_CAMERA
									// record in the library leaves this field IGNORE -
									// so this is untested by content, but it is no
									// longer silently dropped.
									get_game_mod_level_camera_info(cur_level_idx)->chase_camera_horizontal_orientation = h_orient_chase_cam;
								}
								if (distance_combat_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->combat_camera_distance = distance_combat_cam;
								}
								if (v_orient_combat_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->combat_camera_vertical_orientation = v_orient_combat_cam;
								}
								if (distance_look_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->look_camera_distance = distance_look_cam;
								}
								if (height_look_cam != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->look_camera_height = height_look_cam;
								}
								if (speed_camera != -1) {
									get_game_mod_level_camera_info(cur_level_idx)->camera_speed = speed_camera;
								}
							}

							break;
						}
						case CUST_DISABLE_MISSING_SOUNDS: {
							// One byte at customize +0x6a4 (case 0x1006ae0a; into the default block from
							// [Title]). NGDisableMissingSounds() is its reader (log 802).
							for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++)
								ng_disable_missing_sounds[lvl] = true;

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_INNER_SCREENSHOT: {
							uint16_t quality_flags = NG_READ_16(gfScriptFile, offset);
							// [Title]'s value is every level's until the level sets its own (log 798).
							for (int32_t lvl = current_level; lvl < (current_level == 0 ? MAX_NG_LEVELS : (int32_t)current_level + 1); lvl++) {
								NGSetInnerScreenshot(lvl, quality_flags);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_FMV_CUTSCENE: {
							// Customize=CUST_FMV_CUTSCENE, FMV_ flags (1.3.0.7 0x1006afc9; log 1269).
							uint16_t flags = 0xffff;
							if (offset < data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t))) {
								flags = NG_READ_16(gfScriptFile, offset);
							}
							NGFmvSetOptions((int32_t)current_level, flags);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_FIX_WATER_FOG_BUG: {
							// Customize=CUST_FIX_WATER_FOG_BUG, ENABLED/DISABLED. TRNG's case
							// (1.3.0.7 0x1006b84b, dispatcher entry 31 = category 32): IGNORE
							// changes nothing, 1 sets the level's byte (customize +0x6aa), any
							// other value clears it, and a [Title] line copies it into the
							// default block every level starts from. That byte is one of the
							// two keys of the fog switch around the additive draw case (log
							// 943; TransparentFacesUnfogged). The port read IGNORE as ENABLED
							// and any non-zero value as 1 until then.
							uint16_t enabled = 0xffff;
							if (offset < command_block_end_position) {
								enabled = NG_READ_16(gfScriptFile, offset);
							}

							if (enabled != 0xffff) {
								uint32_t first = (current_level != 0) ? current_level : 0;
								uint32_t last = (current_level != 0) ? current_level + 1 : MAX_NG_LEVELS;
								for (uint32_t lvl = first; lvl < last && lvl < (uint32_t)MOD_LEVEL_COUNT; lvl++) {
									get_game_mod_level_environment_info(lvl)->fix_water_fog_bug = (enabled == 1);
								}
							}

							if (T4P_GETENV("T4P_DEBUG_WATER_FOG_FIX")) {
								fprintf(stderr, "CUST_FIX_WATER_FOG_BUG: level=%u enabled=%u\n", current_level, enabled);
								fflush(stderr);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SAVE_LOCUST: {
							// Customize=CUST_SAVE_LOCUST, ENABLED (log 938). TRNG's
							// reader (0x1006b044) sets the level's byte only when
							// the word is 1 and never clears it: DISABLED in a
							// level does not undo a [Title] record, and a record
							// with no word (or IGNORE) sets nothing. A [Title]
							// record is for every level.
							uint16_t enabled = 0;
							if (offset < command_block_end_position) {
								enabled = NG_READ_16(gfScriptFile, offset);
							}
							if (enabled == 1) {
								uint32_t first = (current_level != 0) ? current_level : 0;
								uint32_t last = (current_level != 0) ? current_level + 1 : MAX_NG_LEVELS;
								for (uint32_t lvl = first; lvl < last && lvl < (uint32_t)MOD_LEVEL_COUNT; lvl++) {
									get_game_mod_level_environment_info(lvl)->save_locusts = true;
								}
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_LIGHT_OBJECT: {
							// SlotLight, Red, Green, Blue, Intensity, Time - log 782,
							// objlight.cpp. An IGNORE slot is no record at all
							// (reader 0x1006b702).
							uint16_t light_words[6];
							for (int32_t i = 0; i < 6; i++) {
								light_words[i] = 0xffff;
								if (offset < command_block_end_position) {
									light_words[i] = NG_READ_16(gfScriptFile, offset);
								}
							}
							if (light_words[0] != 0xffff) {
								NGSetLightObject((int32_t)current_level, light_words[0], &light_words[1]);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_HARPOON: {
							// Live since log 781 - trng_harpoon.cpp. Eight words; a
							// shorter record leaves the rest IGNORE.
							uint16_t words[8];
							for (int32_t i = 0; i < 8; i++) {
								words[i] = 0xffff;
								if (offset < command_block_end_position) {
									words[i] = NG_READ_16(gfScriptFile, offset);
								}
							}
							NGSetHarpoon((int32_t)current_level, words[0], words[1], words[2], words[3], words[4], words[5], words[6],
							             words[7]);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SCREENSHOT_CAPTURE: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_SCREENSHOT_CAPTURE unimplemented! (level %u)", current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_RAIN: {
							// Ten words, kept raw: flags (FR_), drop width, splashes, MaxRain, MinRain,
							// Float1, Float4, Float8, Float16, sound. TRNG writes them to its ONE rain
							// block (0x10377d46, case at 0x1006bf24) - never to the default block, so a
							// [Title] record stays the title's. NGCustRain() hands them to the rain (log 800).
							// A record ends where its author stopped typing; TRNG presets all
							// arguments to IGNORE (0x10069d46), so a missing word is -1.
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							if (current_level < MAX_NG_LEVELS) {
								for (int32_t i = 0; i < NG_CUST_RAIN_WORDS; i++) {
									int16_t word = -1;   // a short record leaves the rest at IGNORE
									if (offset + sizeof(int16_t) <= record_end) {
										word = (int16_t)NG_READ_16(gfScriptFile, offset);
									}
									ng_cust_rain[current_level][i] = word;
								}
								ng_cust_rain_set[current_level] = true;
								// FR_PLAY_SFX (1) and FR_ADD_DRIPS_TO_LARA (2) are followed (logs 838, 800);
								// FR_CORRECT_SPRINKLERS (4) is what this engine's rain always does (the
								// splash at the floor's height).
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_TR5_UNDERWATER_COLLISIONS: {
							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								get_game_mod_level_lara_info(cur_level_idx)->use_tr5_swimming_collision = true;
							}
							break;
						}
						case CUST_DARTS: {
							// IdCustDarts, DRT_ flags, IdAddEffect, Speed, EmittingTimer, PrimaryColorIDRgb,
							// SecondaryColorIDRgb, IdTriggerGroup - log 882; the record and what TRNG
							// makes of each field: NG_CUST_DARTS in trng_script_parser.h. A word the
							// author did not type is IGNORE (0x10069d46 presets every argument).
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							int16_t w[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
							for (int32_t i = 0; i < 8; i++) {
								if (offset + sizeof(int16_t) <= record_end) {
									w[i] = (int16_t)NG_READ_16(gfScriptFile, offset);
								}
							}
							NG_CUST_DARTS r;
							r.id = w[0];
							r.flags = w[1] == -1 ? 0 : (uint16_t)w[1];
							r.add_effect = w[2];
							r.speed = w[3] == -1 ? 0x100 : w[3];
							r.timer = w[4] == -1 ? 0x18 : w[4];
							r.primary = 0xff783c14;
							r.secondary = 0xff000000;
							// (Coyote Creek 2's four records name ids 1 and 2, defined nowhere above
							// them in levels 8 / 9: green.)
							for (int32_t c = 0; c < 2; c++) {
								if (w[5 + c] != -1)
									(c == 0 ? r.primary : r.secondary) = 0xff000000 | NGScriptColorRGB(tables, (uint16_t)w[5 + c], 0x00ff00, "CUST_DARTS", current_level);
							}
							r.trigger_group = w[7];
							// [Title]'s records are every level's, ahead of the level's own (log 798).
							for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
								if (ng_cust_darts_count[lvl] >= NG_CUST_DARTS_MAX) {
									if (lvl == current_level)
										NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: more than %d CUST_DARTS - id %d dropped, as TRNG (level %u)", NG_CUST_DARTS_MAX, r.id, current_level);
									continue;
								}
								ng_cust_darts[lvl][ng_cust_darts_count[lvl]++] = r;
							}

							offset = record_end;
							break;
						}
						case CUST_FLARE: {
							uint16_t flare_flags = NG_READ_16(gfScriptFile, offset);
							uint16_t flare_lifetime_in_seconds = NG_READ_16(gfScriptFile, offset);
							// Full 16-bit reads, not uint8_t: the compiled fields are
							// 16-bit words (IGNORE = 0xffff) and truncating here before
							// NGSetupFlareCustomization's sentinel check is the bug this
							// fixes - see the comment there.
							uint16_t flare_light_r = NG_READ_16(gfScriptFile, offset);
							uint16_t flare_light_g = NG_READ_16(gfScriptFile, offset);
							uint16_t flare_light_b = NG_READ_16(gfScriptFile, offset);
							uint16_t flare_light_intensity = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;

							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}

							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								NGSetupFlareCustomization(cur_level_idx, flare_flags, flare_lifetime_in_seconds, flare_light_r, flare_light_g, flare_light_b, flare_light_intensity);
							}
							break;
						}
						case CUST_SET_TEXT_COLOR: {
							// Customize=CUST_SET_TEXT_COLOR, <TT_ text type>, <CL_ colour>.
							// See ng_text_type_color_per_level in the header for why the
							// CL_ value is stored raw: it already IS the PrintString
							// colour index. Only the types we actually draw through
							// NGTextTypeColor() have an effect - the rest are stored so
							// the log can say what a level asked for.
							uint16_t text_type = NG_READ_16(gfScriptFile, offset);
							uint16_t cl_color = NG_READ_16(gfScriptFile, offset);

							if (text_type < NG_TT_COUNT && cl_color < NG_TT_COLOR_UNSET) {
								int32_t cur_level_idx = 0;
								int32_t last_level_idx = MAX_NG_LEVELS;
								if (current_level != 0) {
									cur_level_idx = current_level;
									last_level_idx = current_level + 1;
								}
								for (; cur_level_idx < last_level_idx; cur_level_idx++) {
									ng_text_type_color_per_level[cur_level_idx][text_type] = (uint8_t)cl_color;
								}
								NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_SET_TEXT_COLOR text_type=%u colour=%u (level %u)",
								      text_type, cl_color, current_level);
							} else {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_SET_TEXT_COLOR out of range (text_type=%u colour=%u, level %u)",
								      text_type, cl_color, current_level);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SET_STILL_COLLISION: {
							// Customize=CUST_SET_STILL_COLLISION, <COLL_ flags>, LowerHeight, <MoveableArray>
							// Makes Lara stop/splat against the flagged object
							// classes (COLL_STATICS 0x1, COLL_DOORS 0x2, ...) instead
							// of sliding around them. ABC's playable levels set
							// COLL_STATICS|COLL_DOORS. Applied in collide.cpp.
							uint16_t coll_flags = NG_READ_16(gfScriptFile, offset);
							// SECOND field: "LowerHeight". This used to be dropped on the
							// floor, which made every static a hard wall no matter how
							// little of it stood above Lara - see the height test in
							// CollideStaticObjects for what that cost. IGNORE (0xffff)
							// keeps TRNG's default of 300 (Tomb_NextGeneration.dll writes
							// it at 0x100ba58d; the parser there only stores the field
							// when it is not -1, at 0x1006b3c8).
							uint16_t coll_lower_height = NG_READ_16(gfScriptFile, offset);

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;
							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}
							// The MoveableArray (0x1006b56b, log 843): the record's further
							// words up to a -1 - a slot to add, or negative to take out.
							const size_t still_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							int16_t still_slots[64];
							int32_t still_slot_count = 0;
							while (offset + sizeof(int16_t) <= still_end && still_slot_count < 64) {
								const int16_t v = (int16_t)NG_READ_16(gfScriptFile, offset);
								if (v == -1)
									break;
								still_slots[still_slot_count++] = v;
							}
							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								if (cur_level_idx < MAX_NG_LEVELS) {
									for (int32_t i = 0; i < still_slot_count; i++) {
										const int32_t v = still_slots[i];
										if (abs(v) < NG_STILL_SLOTS)
											ng_still_slot_override[cur_level_idx][abs(v)] = (int8_t)(v < 0 ? -1 : 1);
									}
								}
								get_game_mod_level_misc_info(cur_level_idx)->still_collision_flags = coll_flags;
								if (coll_lower_height != 0xffff) {
									get_game_mod_level_misc_info(cur_level_idx)->still_collision_lower_height =
									        (int32_t)(int16_t)coll_lower_height;
								}
							}

							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_SET_STILL_COLLISION = %#x lower_height=%d (level %u)",
							      coll_flags,
							      coll_lower_height == 0xffff ? 300 : (int32_t)(int16_t)coll_lower_height,
							      current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_WATERFALL_SPEED: {
							// PixelScroll - log 782, objects.cpp. The DLL takes the
							// word's low byte, IGNORE included.
							if (offset < command_block_end_position) {
								NGSetWaterfallSpeed((int32_t)current_level, NG_READ_16(gfScriptFile, offset));
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_ROLLING_BOAT: {
							// SlotBoat, FRB_ flags (IGNORE = 0), SwingingSpeed, PitchingSpeed, RollingSFX
							// (TRNG: ten-byte records at customize +0xd2a, at most 40; case at 0x1006a699).
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							int16_t w[5] = { -1, -1, -1, -1, -1 };
							for (int32_t i = 0; i < 5; i++) {
								if (offset + sizeof(int16_t) <= record_end) {
									w[i] = (int16_t)NG_READ_16(gfScriptFile, offset);
								}
							}
							if (current_level < MAX_NG_LEVELS && ng_roll_boat_script_count[current_level] < NG_ROLL_BOAT_SCRIPT_MAX) {
								NG_ROLL_BOAT_SCRIPT &r = ng_roll_boat_script[current_level][ng_roll_boat_script_count[current_level]++];
								r.slot = (uint16_t)w[0];
								r.flags = w[1] == -1 ? 0 : (uint16_t)w[1];
								r.speed_swing = w[2];
								r.speed_pitch = w[3];
								r.sound = w[4];
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SFX: {
							// TypeSound (TS_), sound number - log 789. One word each
							// into the level's sound table (NGCustSfx below).
							uint16_t type_sound = NG_READ_16(gfScriptFile, offset);
							uint16_t sound = NG_READ_16(gfScriptFile, offset);
							if (type_sound >= 1 && type_sound <= NG_TS_COUNT && current_level < MAX_NG_LEVELS) {
								// [Title]'s value is every level's until the level sets its own (log 798).
								for (uint32_t lvl = current_level; lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
									ng_cust_sfx[lvl][type_sound - 1] = (int16_t)sound;
									ng_cust_sfx_set[lvl] |= 1u << (type_sound - 1);
								}
								if (type_sound != NG_TS_DIARY_CHANGE_PAGE && type_sound != NG_TS_DIARY_NO_PAGE && type_sound != NG_TS_DIARY_ZOOM_START &&
								    type_sound != NG_TS_AFTER_FALLING_AS_INVULNERABLE &&
								    type_sound != NG_TS_SAVEGAME_PANEL_SELECTED && type_sound != NG_TS_MISSING_REQUIRED_ITEM &&
								    type_sound != NG_TS_WHIRLPOOL_SINKED_LARA && type_sound != NG_TS_ELEVATOR_SQUASHED_LARA &&
								    type_sound != NG_TS_BINOCULAR_ZOOM && type_sound != NG_TS_BINOCULAR_LIGHT) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_SFX sound type %u is stored but nothing in this engine plays it (level %u)", type_sound, current_level);
								}
							} else {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: CUST_SFX with sound type %u (level %u)", type_sound, current_level);
							}

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_TITLE_FMV: {
							// Customize=CUST_TITLE_FMV, FmvNumber, TestMultiPlay: only the title asks for it, so
							// only [Title]'s record counts (FineCiclo; log 1268).
							const int16_t number = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t every_time = 0;
							if (offset < data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t))) {
								every_time = (int16_t)NG_READ_16(gfScriptFile, offset);
							}
							if (current_level == 0)
								NGFmvSetTitleVideo(number, every_time == 1);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_KEEP_LARA_HP: {
							// One word: the TARGET level, or KLH_ALL_LEVELS (-2). TRNG appends it to
							// the level's list (count +0x24, words +0x26; 1.3.0.7 case at 0x1006ad98)
							// and, parsed in [Title], to the default every level starts from (log 799).
							// A record WITHOUT the word (Kitten writes six) gives TRNG's preset, IGNORE
							// (-1, 0x10069d46) - which matches no level, so such a record does nothing.
							int16_t target = -1;
							if (offset + sizeof(int16_t) <= data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t))) {
								target = (int16_t)NG_READ_16(gfScriptFile, offset);
							}
							for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
								if (ng_keep_hp_count[lvl] < NG_KEEP_HP_MAX_TARGETS)
									ng_keep_hp_targets[lvl][ng_keep_hp_count[lvl]++] = target;
							}
							if (target == 0 || target == -1)
								NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY, "NGReadNGGameflowInfo: CUST_KEEP_LARA_HP with target %d, which TRNG never matches - the record does nothing (level %u)", target, current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_BIKE_VS_ENEMIES: {
							// Customize=CUST_BIKE_VS_ENEMIES, Slot+HIT_..., ...: who the vehicles meet as an
							// obstacle and how the motorbike treats them (TRNG's parser: a slot already in the
							// table takes the new word, a new one is added). A [Title] record reaches every
							// level. No installed script has the record (log 1065); TRNG's defaults apply.
							const size_t end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							while (offset + sizeof(int16_t) <= end) {
								const uint16_t value = (uint16_t)NG_READ_16(gfScriptFile, offset);
								if (value == 0xffff) {
									continue;   // IGNORE
								}
								for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
									NGBikeVsEnemiesSet(lvl, value);
								}
								NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CUST_BIKE_VS_ENEMIES slot %u flags 0x%04x (level %u)",
								      value & NG_HIT_MASK_SLOT, value & NG_HIT_MASK_FLAGS, current_level);
							}

							offset = end;
							break;
						}
						case CUST_BINOCULARS: {
							const size_t end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t words[10];
							uint32_t word_count = 0;
							while (word_count < 10 && offset + sizeof(int16_t) <= end)
								words[word_count++] = (uint16_t)NG_READ_16(gfScriptFile, offset);
							NGRegisterBinoculars((int32_t)current_level, words, word_count);

							offset = end;
							break;
						}
						case CUST_BACKGROUND: {
							// Customize=CUST_BACKGROUND, BackGroundType
							// (BKGDT_...), Flags (BKGDF_...), Parameter,
							// ImageId
							uint16_t background_type = NG_READ_16(gfScriptFile, offset);
							uint16_t background_flags = NG_READ_16(gfScriptFile, offset);
							uint16_t parameter = NG_READ_16(gfScriptFile, offset);
							uint16_t image_id = NG_READ_16(gfScriptFile, offset);

							// TRNG reads IGNORE flags as NO flags (1.3.0.7 0x1006a12a:
							// `if (flags == 0xffff) flags = 0`) and, for the inventory, an
							// IGNORE parameter as 0 (0x1006a2dc). Stored raw, the IGNORE word
							// carried every flag - BKGDF_KEEP_GAME_SCREEN among them - so the 66
							// installed records with IGNORE flags (Ashes Beyond Time and fourteen
							// more Beyond the Basics games, The Cursed Conundrum, a level each of
							// Another Bloody Christmas and TRBiohazard) showed the frozen game scene
							// where TRNG shows their picture (log 977).
							if (background_flags == 0xffff)
								background_flags = 0;
							if (parameter == 0xffff)
								parameter = 0;   // every type: 0x1006a2dc, 0x1006a46f

							// Types 3-5 need their Image=, typed above (log 1214): TRNG drops the record
							// without one ("ERROR missing image id" / "cann't locate image", 0x1006a16b).
							// A kept screen asks for none, and is no picture here (trng_background.h).
							// So do the inventory's and the loading picture's, for which a kept screen alone
							// is a background (logs 1216, 1217): an earlier record of the level stays. Kitten
							// and the Louvre have such a loading record, "no bar" without a picture: TRNG
							// drops it, and their CUST_BAR puts the bar off the screen.
							const bool kept_only = (background_flags & (BKGDF_KEEP_GAME_SCREEN | BKGDF_SEMI_TRANSPARENT)) == BKGDF_KEEP_GAME_SCREEN;
							const bool needs_image = background_type == BKGDT_INVENTORY || background_type == BKGDT_LOADING_LEVEL ? !kept_only
							                         : background_type >= BKGDT_TITLE && background_type <= BKGDT_LASER_SIGHT;
							if (needs_image && (image_id >= MAX_NG_IMAGE_COMMANDS || !ng_level_image_commands[current_level][image_id].is_set)) {
								if (kept_only)
									NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BACKGROUND: background type %u keeps the game screen and has no picture - the record does nothing",
									      background_type);
								else
									NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BACKGROUND: background type %u names no Image= command typed above it (id %d) - no picture",
									      background_type, (int32_t)(int16_t)image_id);
								offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
								break;
							}

							NGSetBackgroundInfo(current_level, background_type, background_flags, parameter, (int16_t)image_id);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_DISABLE_PUSH_AWAY_ANIMATION: {
							// One byte at customize +0x12a9 (case 0x10069f36), copied to the default
							// block from [Title]. NGDisablePushAway() is its reader (log 802).
							for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++)
								ng_disable_push_away[lvl] = true;

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_SLOT_FLAGS: {
							// Slot, flags (TRNG: four-byte records at customize +0x12c5, count +0x12c1,
							// case 0x1006a5ad; from [Title] into the default block too). The one reader
							// in 1.3.0.7 is 0x100d0e67, which tests bit 1 only: NGSlotFlagNoPushableBlock.
							const size_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							int16_t w[2] = { -1, -1 };
							for (int32_t i = 0; i < 2; i++) {
								if (offset + sizeof(int16_t) <= record_end) {
									w[i] = (int16_t)NG_READ_16(gfScriptFile, offset);
								}
							}
							for (uint32_t lvl = current_level; lvl < MAX_NG_LEVELS && lvl < (current_level == 0 ? (uint32_t)MAX_NG_LEVELS : current_level + 1); lvl++) {
								if (ng_slot_flags_count[lvl] < NG_SLOT_FLAGS_MAX) {
									ng_slot_flags[lvl][ng_slot_flags_count[lvl]][0] = (uint16_t)w[0];
									ng_slot_flags[lvl][ng_slot_flags_count[lvl]][1] = (uint16_t)w[1];
									ng_slot_flags_count[lvl]++;
								}
							}
							if ((uint16_t)w[1] & ~1)
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_SLOT_FLAGS slot %d: flags %#x beyond bit 1 have no reader in TRNG 1.3.0.7 and none here (level %u)", w[0], (uint16_t)w[1], current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case CUST_FIX_BUGS: {
							uint8_t bug_fix_flags_lower = NG_READ_8(gfScriptFile, offset);
							uint8_t bug_fix_flags_upper = 0;

							if (offset != command_block_end_position) {
								bug_fix_flags_upper = NG_READ_8(gfScriptFile, offset);
								if (bug_fix_flags_upper) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: CUST_FIX_BUGS unknown upper bits! (level %u)", current_level);
								}
							}

							// OR onto the title's and the level's earlier lines, as TRNG (log 883; NGCustFixBugsLine).
							NGCustFixBugsLine(current_level, (uint16_t)((bug_fix_flags_upper << 8) | bug_fix_flags_lower));

							// Sometimes this can be one or two bytes, so just set it
							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));

							break;
						}
						case CUST_SHATTER_SPECIFIC: {
							// A list of ammo slots gating the statics whose
							// NGLE OCB carries bit 0x2000 - see the field
							// comment in trng_script_parser.h. The list is
							// whatever words remain in the record.
							uint32_t args_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							int32_t count = 0;
							uint16_t ammo[16] = {};
							while (offset < args_end && count < 16) {
								ammo[count++] = NG_READ_16(gfScriptFile, offset);
							}

							int32_t cur_level_idx = 0;
							int32_t last_level_idx = MOD_LEVEL_COUNT;
							if (current_level != 0) {
								cur_level_idx = current_level;
								last_level_idx = current_level + 1;
							}
							for (; cur_level_idx < last_level_idx; cur_level_idx++) {
								ng_levels[cur_level_idx].shatter_specific_count = count;
								memcpy(ng_levels[cur_level_idx].shatter_specific_ammo, ammo, sizeof(ammo));
							}

							offset = args_end;
							break;
						}
						default: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Unimplemented NG customization category: %u (level %u)", customization_category, current_level);

							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
					}

					size_t command_block_end_position = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));

					if (offset != command_block_end_position) {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Customize block size mismatch for category %u (level %u)", customization_category, current_level);
					}

					// Skip to the end
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				} else {
					char* plugin_string = NGGetPluginString(plugin_id);
					bool handled = false;

					// ClassicInventory plugin (Plugin_ClassicInventory): decode the
					// CUST_CINV_* records into the per-level config the classic ring
					// inventory consumes (trng_classic_inventory.{h,cpp};
					// docs/classicinventory-port-plan.md). `offset` starts at the first
					// data field (after category + plugin id) and is force-reset to the
					// block end below, so a case reads only the fields it needs. IGNORE
					// arrives as one 0xffff word (== -1 as int16); the setters filter it.
					//
					// The plugin reads only the FIRST record of most categories for an
					// item or a level, and in TRBiohazard's build of every category
					// (log 984): NGCinvRecordIsRead skips a later one before any case
					// reads it. A first record a case then refuses as short is still
					// the one that counts. The lighting, cheat, map and examine setters
					// kept the same rule for their own category (logs 895, 901, 958);
					// for a script record theirs no longer fires, the map's still guards
					// the records T4P_DEBUG_CINV_MAP injects.
					const bool cinv_record = plugin_string && strstr(plugin_string, "ClassicInventory");
					const int32_t cinv_nargs = (int32_t)((command_block_end_position - offset) / sizeof(int16_t));
					size_t cinv_peek = offset;
					const int16_t cinv_arg0 = cinv_nargs > 0 ? (int16_t)NG_READ_16(gfScriptFile, cinv_peek) : (int16_t)-1;
					if (cinv_record && !NGCinvRecordIsRead(current_level, customization_category, cinv_nargs, cinv_arg0)) {
						handled = true;   // logged by NGCinvRecordIsRead
					} else if (cinv_record) {
						switch (customization_category) {
						case 1: { // CUST_CINV: Enabled (CINV_FALSE=0 / CINV_TRUE=1; IGNORE=default true)
							int16_t en = (int16_t)NG_READ_16(gfScriptFile, offset);
							NGCinvSetEnabled(current_level, en != 0); // only an explicit CINV_FALSE disables
							handled = true;
							break;
						}
						case 2: { // CUST_CINV_RING: RingId, NameStringIndex
							int16_t ring_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t name_str = (int16_t)NG_READ_16(gfScriptFile, offset);
							if (T4P_GETENV("T4P_DEBUG_CINV"))
								fprintf(stderr, "CINV_RING_PARSE: level=%u ring=%d name_str=%d\n", current_level, ring_id, name_str);
							NGCinvSetRingName(current_level, ring_id, name_str);
							handled = true;
							break;
						}
						case 3: { // CUST_CINV_ITEM: ItemId, NameStringIndex, DescriptionStringIndex
							int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
							int16_t name_str = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t desc_str = (int16_t)NG_READ_16(gfScriptFile, offset);
							NGCinvSetItemName(current_level, inv_index, name_str, desc_str);
							handled = true;
							break;
						}
						case 4: { // CUST_CINV_ITEM_RING: ItemId, RingId, SortIndex
							int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
							int16_t ring_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t sort = (int16_t)NG_READ_16(gfScriptFile, offset);
							NGCinvSetItemRing(current_level, inv_index, ring_id, sort);
							handled = true;
							break;
						}
						case 6: { // CUST_CINV_ITEM_DISPLAY: ItemId, then repeating 13-word
						          // {Type, PosX,PosY,PosZ, PosIgnoreAnim, OrientX,Y,Z,
						          // OrientIgnoreAnim, Tilt, Scale, Spin, FadeInOut} groups.
						          // Keep the IDLE (Type==1) group's pos/orient/tilt/scale and
						          // the PICKUP (Type==5) group's screen pos/orient/scale/fade
						          // (the pickup notifier; its PosX/Y are TRNG micro units).
						          // Kitten Adventure's bonus level really does set a PICKUP
						          // orient, so it is NOT dead script - an earlier version of
						          // this comment claimed otherwise and the field was dropped.
							int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
							const uint16_t CINV_DISPLAY_IDLE = 1;
							const uint16_t CINV_DISPLAY_PICKUP = 5;
							const size_t GROUP_WORDS = 13;
							while (offset + GROUP_WORDS * sizeof(int16_t) <= command_block_end_position) {
								uint16_t display_type = NG_READ_16(gfScriptFile, offset);
								int16_t px = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t py = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t pz = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t pos_ignore_anim = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t ox = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t oy = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t oz = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t orient_ignore_anim = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t tilt = (int16_t)NG_READ_16(gfScriptFile, offset);
								uint16_t scale = NG_READ_16(gfScriptFile, offset);
								int16_t spin = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t fade = (int16_t)NG_READ_16(gfScriptFile, offset); // FadeInOut
								if (display_type == CINV_DISPLAY_IDLE && inv_index >= 0) {
									NGCinvSetItemDisplayIdle(current_level, inv_index, px, py, pz, ox, oy, oz, tilt, scale);
									NGCinvSetItemDisplayFlags(current_level, inv_index, NG_CINV_DISPLAY_IDLE, pos_ignore_anim, orient_ignore_anim, spin);
								} else if (display_type >= NG_CINV_DISPLAY_ACTIVE && display_type <= NG_CINV_DISPLAY_EXAMINE && inv_index >= 0) {
									// The poses the item moves to when it is activated, while
									// CHOOSE AMMO / COMBINE is up, and while it is examined (logs 727, 728).
									NGCinvSetItemDisplayOther(current_level, inv_index, display_type, px, py, pz, ox, oy, oz, tilt, scale);
									NGCinvSetItemDisplayFlags(current_level, inv_index, display_type, pos_ignore_anim, orient_ignore_anim, spin);
								} else if (display_type == CINV_DISPLAY_PICKUP && inv_index >= 0) {
									NGCinvSetItemDisplayPickup(current_level, inv_index, px, py, ox, oy, oz, scale, fade);
								}
							}
							handled = true;
							break;
						}
						case 8: { // CUST_CINV_ITEM_ANIMATION: ItemId, then repeating 5-word
						          // {Type, AnimIndex, FrameStart, FrameEnd, WaitForMotions}
						          // groups (setup.cpp customize_item_animation). Kitten: the
						          // compass lid, both medipacks and four weapons (log 727).
							int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
							while (offset + 5 * sizeof(int16_t) <= command_block_end_position) {
								int16_t anim_type = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t anim_index = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t frame_start = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t frame_end = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t wait = (int16_t)NG_READ_16(gfScriptFile, offset);
								if (inv_index >= 0) {
									NGCinvSetItemAnimation(current_level, inv_index, anim_type, anim_index, frame_start, frame_end, wait);
									if (anim_type != NG_CINV_ANIM_SELECTED && anim_type != NG_CINV_ANIM_ACTIVATE && anim_type != NG_CINV_ANIM_CANCEL &&
									        anim_type != NG_CINV_ANIM_PASSPORT_PAGE2 && anim_type != NG_CINV_ANIM_PASSPORT_PAGE3) {
										NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
										      "ClassicInventory: item animation type %d (item id %d) is read but not played",
										      (int32_t)anim_type, (int32_t)cinv_item_id);
									}
								} else {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_ITEM_ANIMATION for item id %d, which has no fixed inventory slot here - ignored",
									      (int32_t)cinv_item_id);
								}
							}
							handled = true;
							break;
						}
						case 10: { // CUST_CINV_ITEM_SFX: ItemId, then (SfxType, SoundId) pairs
							// setup.cpp customize_item_sfx: the sound an item plays for
							// an inventory event instead of the inventory's own. A type
							// outside 1..12 ends the record there.
							int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
							while (offset + 2 * sizeof(int16_t) <= command_block_end_position) {
								int16_t sfx_type = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t sound_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								if (sfx_type < 1 || sfx_type >= NG_CINV_SFX_TYPE_COUNT) {
									break;
								}
								if (inv_index >= 0) {
									NGCinvSetItemSfx(current_level, inv_index, sfx_type, sound_id);
								}
							}
							if (inv_index < 0) {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
								      "ClassicInventory: CUST_CINV_ITEM_SFX for item id %d, which has no fixed inventory slot here - ignored",
								      (int32_t)cinv_item_id);
							}
							handled = true;
							break;
						}
						case 19: { // CUST_CINV_COMBO: groups of (First, Second, Final, Extra, ViceVersa, Separable, Enabled, CombineTG, SeparateTG)
							// setup.cpp customize_combo: change one of the inventory's
							// combinations or make a new one. Kept as written;
							// trng_cinv_combo.cpp lays the groups over the plugin's own
							// 53 (log 1262).
							//
							// A PLUGIN BUILD QUESTION. The two 2019 builds know no Enabled:
							// groups of EIGHT, eight arguments at least (DLL 1.1.1.0
							// 0x1002d4b0). Shadow of Darkness ships one of them with records
							// of nine words, written from the next build's manual.
							const int32_t nargs = (int32_t)((command_block_end_position - offset) / sizeof(int16_t));
							const bool eight = NGCinvPluginIsBuild2019() && !(nargs % 9 == 0 && nargs % 8 != 0);
							const int32_t fields = eight ? 8 : 9;
							for (int32_t g = 0; g < nargs / fields; g++) {
								int16_t cw[9];
								for (int32_t k = 0; k < 9; k++) {
									cw[k] = (eight && k == 6) ? (int16_t)-1 : (int16_t)NG_READ_16(gfScriptFile, offset);
								}
								if (cw[0] == -1 || cw[1] == -1) {
									continue;
								}
								NGCinvComboRecord r;
								r.first = NGMapClassicInventoryItemId(cw[0]);
								r.second = NGMapClassicInventoryItemId(cw[1]);
								r.final_item = NGMapClassicInventoryItemId(cw[2]);
								r.extra = NGMapClassicInventoryItemId(cw[3]);
								r.vice_versa = cw[4];
								r.separable = cw[5];
								r.enabled = cw[6];
								r.combine_tg = cw[7];
								r.separate_tg = cw[8];
								if (r.first < 0 || r.second < 0) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_COMBO for item ids %d + %d, which are not both fixed inventory slots here - ignored",
									      (int32_t)cw[0], (int32_t)cw[1]);
									continue;
								}
								NGCinvSetCombo(current_level, r);
							}
							handled = true;
							break;
						}
						case 9: { // CUST_CINV_ITEM_ACTION: ItemId, ActionsFlags, then groups of (Type, NameString, ContextString, SortIndex, Flags, EnabledCG, ActionTG)
							// setup.cpp customize_item_action (needs 9 arguments). What
							// the installed games do with it: switch CHOOSE AMMO off for
							// their one-ammunition weapons (the plugin offers it for any
							// weapon with ammunition - ABC, Kitten, Shadow of Darkness,
							// Cleopatra all disable it), switch COMBINE off, run a
							// TriggerGroup on EQUIP (Kitten), and give a plugin-made
							// item its actions (Shadow of Darkness' passport).
							//
							// A PLUGIN BUILD QUESTION. The build of 2019-06-06 that
							// TRBiohazard ships reads another record: 8 arguments at
							// least, groups of SIX - (Type, Name, Sort, Flags,
							// EnabledCG, ActionTG), no context string - and other flag
							// values (DISABLE 1, REPLACE 2, INSTANT 4, CONFIRM 8); its
							// loop counter steps by 12 against the argument COUNT, so a
							// record of fewer than 15 arguments yields one group
							// (DLL 0x1002b7fd..0x1002bbc6). TRBiohazard's records, read
							// that way, gate CHOOSE AMMO on TriggerGroup 1.
							if (NGCinvPluginHasOldActionRecord()) {
								const int32_t nargs = (int32_t)((command_block_end_position - offset) / sizeof(int16_t));
								if (nargs >= 8) {
									int16_t w[32];
									for (int32_t k = 0; k < 32; k++) {
										w[k] = (k < nargs) ? (int16_t)NG_READ_16(gfScriptFile, offset) : (int16_t)-1;
									}
									const int16_t inv_index = NGMapClassicInventoryItemId(w[0]);
									if (inv_index >= 0) {
										if (w[1] > 0 && (w[1] & 8)) {
											NGCinvSetItemActionsConfirm(current_level, inv_index);
										}
										for (int32_t g = 0; 2 + 12 * g < nargs && 2 + 6 * g + 5 < 32; g++) {
											const int16_t *f = &w[2 + 6 * g];
											if (f[0] == -1) {
												continue;
											}
											int16_t flags = 0;
											if (f[3] > 0) {
												flags = (int16_t)(((f[3] & 1) ? NG_CINV_ACTION_FLAG_DISABLE : 0) |
												                  ((f[3] & 2) ? NG_CINV_ACTION_FLAG_REPLACE : 0) |
												                  ((f[3] & 4) ? NG_CINV_ACTION_FLAG_INSTANT : 0));
											}
											NGCinvSetItemAction(current_level, inv_index, f[0], f[1], -1, f[2], flags, f[4], f[5]);
										}
									}
								}
								handled = true;
								break;
							}
							if (offset + 9 * sizeof(int16_t) <= command_block_end_position) {
								const int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
								const int16_t actions_flags = (int16_t)NG_READ_16(gfScriptFile, offset);
								if (inv_index < 0) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_ITEM_ACTION for item id %d, which has no inventory slot here - ignored",
									      (int32_t)cinv_item_id);
								} else {
									if (actions_flags > 0 && (actions_flags & NG_CINV_ACTION_FLAG_CONFIRM)) {
										NGCinvSetItemActionsConfirm(current_level, inv_index);
									}
									// A record's last group can be short - its author
									// wrote fewer than seven words (the compiler keeps
									// trailing IGNOREs: Legend of the Lion Prince's
									// six-word EXAMINE group ends in five of them). The
									// plugin's loop (`i < NArguments; i += 7`) still
									// takes the group and reads the missing words PAST
									// its copy of the record (log 947): TRNG hands it
									// exactly the record's words (1.3.0.7 `0x1006fa65`)
									// and cbCustomizeMine copies them into malloc(2 *
									// N) - so they are Windows heap memory, an error of
									// the original. A word the record does not hold is
									// IGNORE here (the ruling of log 803). Shadow of
									// Darkness' passport "Exit to title" and Lion
									// Prince's EXAMINE lack only their TriggerGroup.
									while (offset + sizeof(int16_t) <= command_block_end_position) {
										int16_t aw[7];
										int32_t words_present = 0;
										for (int32_t k = 0; k < 7; k++) {
											if (offset + sizeof(int16_t) <= command_block_end_position) {
												aw[k] = (int16_t)NG_READ_16(gfScriptFile, offset);
												words_present++;
											} else {
												aw[k] = (int16_t)-1;
											}
										}
										if (aw[0] == -1) {
											continue;
										}
										// A type the plugin does not define makes one more action
										// of the item (log 939) - taken only from a group the script
										// holds whole. Shadow of Darkness' crossbow record ends in a
										// single stray word 0 after its two groups (CHOOSE AMMO and
										// COMBINE, both DISABLE - every other weapon of the game has
										// the CHOOSE AMMO group alone). The plugin (that game's build
										// 7a1d1bcc, loop `0x1002bba0`) takes it as a third action and
										// reads its other six fields from the heap past its copy
										// (log 947): whether the original's crossbow shows one more
										// line, named what, running which TriggerGroup, can change
										// from run to run. Filled with IGNORE (log 803) it would be a
										// blank second line that equips the crossbow. Corrected, the
										// port's ruling: such a group is dropped, and
										// the crossbow equips on one press as its author built it.
										if ((aw[0] < 1 || aw[0] >= NG_CINV_ACTION_TYPE_COUNT) && words_present < 7) {
											NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
											      "ClassicInventory: CUST_CINV_ITEM_ACTION for item id %d ends in a short group (%d of 7 words) of the undefined action type %d - dropped (the plugin reads the rest from memory past the record, log 947)",
											      (int32_t)cinv_item_id, words_present, (int32_t)aw[0]);
											continue;
										}
										// A CUSTOM group always ADDS an action (an item can have
										// several); every other type changes the item's action of
										// that type (customize_item_action, log 895) - a type the
										// plugin does not define included, which the item then has
										// as one more action. REPLACE, INSTANT and the actions a
										// record adds to an item: log 939 (NGCinvListActionUse,
										// cinv_extra_actions in newinv.cpp).
										if (aw[0] == NG_CINV_ACTION_CUSTOM) {
											NGCinvAddCustomAction(current_level, inv_index, aw[1], aw[2], aw[3], aw[4], aw[5], aw[6]);
										} else {
											NGCinvSetItemAction(current_level, inv_index, aw[0], aw[1], aw[2], aw[3], aw[4], aw[5], aw[6]);
										}
										if (T4P_GETENV("T4P_DEBUG_CINV_RECORDS")) {
											fprintf(stderr, "CINV_RECORD: level %d item id %d (inv %d) action %d name %d context %d sort %d flags %d cond %d tg %d\n",
											        (int32_t)current_level, (int32_t)cinv_item_id, (int32_t)inv_index, (int32_t)aw[0], (int32_t)aw[1],
											        (int32_t)aw[2], (int32_t)aw[3], (int32_t)aw[4], (int32_t)aw[5], (int32_t)aw[6]);
										}
									}
								}
							}
							handled = true;
							break;
						}
						case 5: { // CUST_CINV_ITEM_MODEL: ItemId, then groups of (Type, Slot, Sprite, SizeX, SizeY, MeshMask)
							// setup.cpp customize_item_model (needs 7 arguments). Its loop steps
							// its counter by 4 but reads on by the six words of a group, so every
							// whole group is applied; the one or more it then reads behind the
							// record are the next record's words, which never make a type of
							// 1..3 (a block's header comes first). Log 1260: all three types, in
							// NGCinvResolveModel.
							if (offset + 7 * sizeof(int16_t) <= command_block_end_position) {
								const int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
								while (offset + 6 * sizeof(int16_t) <= command_block_end_position) {
									NGCinvModelGroup g;
									g.inv_index = inv_index;
									g.type = (int16_t)NG_READ_16(gfScriptFile, offset);
									g.slot = (int16_t)NG_READ_16(gfScriptFile, offset);
									g.sprite = (int16_t)NG_READ_16(gfScriptFile, offset);
									g.size_x = (int16_t)NG_READ_16(gfScriptFile, offset);
									g.size_y = (int16_t)NG_READ_16(gfScriptFile, offset);
									g.mesh_mask = (int16_t)NG_READ_16(gfScriptFile, offset);
									if (inv_index >= 0 && g.type >= NG_CINV_MODEL_IDLE && g.type <= NG_CINV_MODEL_PICKUP && g.slot >= 0) {
										NGCinvAddItemModel(current_level, g);
										if (T4P_GETENV("T4P_DEBUG_CINV_RECORDS")) {
											fprintf(stderr, "CINV_RECORD: level %d item id %d (inv %d) model type %d slot %d sprite %d size %d x %d mask %d\n",
											        (int32_t)current_level, (int32_t)cinv_item_id, (int32_t)inv_index, (int32_t)g.type, (int32_t)g.slot,
											        (int32_t)g.sprite, (int32_t)g.size_x, (int32_t)g.size_y, (int32_t)g.mesh_mask);
										}
									}
								}
							}
							handled = true;
							break;
						}
						case 20: { // CUST_CINV_EXAMINE: ItemId, Text1, Text2, Text3 (log 901)
							// customize_examine: fewer than four arguments do nothing;
							// the item gets an Examine action if it has none, and each
							// text that is not negative replaces the item's own. The
							// first record for an item counts (NGCinvSetItemExamine).
							if (offset + 4 * sizeof(int16_t) <= command_block_end_position) {
								const int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t text1 = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t text2 = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t text3 = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
								if (T4P_GETENV("T4P_DEBUG_CINV"))
									fprintf(stderr, "CINV_EXAMINE_PARSE: level=%u item id %d -> inv %d, texts %d %d %d\n", current_level,
									        (int32_t)cinv_item_id, (int32_t)inv_index, (int32_t)text1, (int32_t)text2, (int32_t)text3);
								if (inv_index >= 0) {
									NGCinvSetItemExamine(current_level, inv_index, text1, text2, text3);
								} else {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_EXAMINE for item id %d, which has no inventory slot here - ignored",
									      (int32_t)cinv_item_id);
								}
							}
							handled = true;
							break;
						}
						case 24: { // CUST_CINV_PASSPORT: ItemId, PageSoundId
							if (offset + 2 * sizeof(int16_t) <= command_block_end_position) {
								const int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t page_sound = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
								if (inv_index >= 0) {
									NGCinvSetPassport(current_level, inv_index, page_sound);
								} else {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_PASSPORT for item id %d, which has no inventory slot here - ignored",
									      (int32_t)cinv_item_id);
								}
							}
							handled = true;
							break;
						}
						case 7: { // CUST_CINV_ITEM_QUANTITY: ItemId, Min, Max, Pickup, SupportsUnlimited, Divider, GetTG, SetTG
							// setup.cpp customize_item_quantity: a record of fewer than 8 values
							// is ignored (Kitten and Hatshepsut have such). The two 2019 builds
							// have no Pickup field: 7 values there (1.1.0.0 0x1002b4bb, 1.1.1.0
							// 0x1002b88b, `cmp word [eax+2], 7`; log 1260).
							const bool build2019 = NGCinvPluginIsBuild2019();
							const int32_t want = build2019 ? 7 : 8;
							if (offset + want * sizeof(int16_t) <= command_block_end_position) {
								int16_t qw[8];
								for (int32_t k = 0; k < 8; k++) {
									qw[k] = (build2019 && k == 3) ? (int16_t)-1 : (int16_t)NG_READ_16(gfScriptFile, offset);
								}
								const int16_t inv_index = NGMapClassicInventoryItemId(qw[0]);
								if (inv_index < 0) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_ITEM_QUANTITY for item id %d, which has no fixed inventory slot here - ignored",
									      (int32_t)qw[0]);
								} else {
									NGCinvSetItemQuantity(current_level, inv_index, qw[1], qw[2], qw[3], qw[4], qw[5], qw[6], qw[7]);
								}
							}
							handled = true;
							break;
						}
						case 18: { // CUST_CINV_AMMO: WeaponItemId, then groups of (AmmoItemId, QtyWithWeapon, LoadedCG, LoadTG, UnloadTG)
							// setup.cpp customize_ammo. The 2019 builds have no QtyWithWeapon:
							// groups of four, at least 5 arguments (1.1.0.0 0x1002bd10, 1.1.1.0
							// 0x1002c170); from 1.2.0.0 groups of five, at least 6 (0x10036cc0).
							// It STOPS at an ammunition the level has not - Kitten and Louvre end
							// records with a slot number written by mistake - and reads the first
							// record of a weapon only. Any item may be a weapon and any an
							// ammunition (log 1261; until then tomb4's alone, no groups).
							const int32_t group = NGCinvPluginIsBuild2019() ? 4 : 5;
							if (offset + (group + 1) * sizeof(int16_t) <= command_block_end_position) {
								const int16_t weapon_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t weapon_inv = NGMapClassicInventoryItemId(weapon_id);
								const bool first = weapon_inv >= 0 && !NGCinvHasAmmoRecord(current_level, weapon_inv);
								while (first && offset + 2 * sizeof(int16_t) <= command_block_end_position) {
									int16_t aw[5] = { -1, -1, -1, -1, -1 };
									for (int32_t k = 0; k < 5; k++) {   // a short last group: trailing IGNOREs dropped
										if (group == 4 && k == 1) continue;
										if (offset + sizeof(int16_t) > command_block_end_position) continue;
										aw[k] = (int16_t)NG_READ_16(gfScriptFile, offset);
									}
									const int16_t ammo_inv = NGMapClassicInventoryItemId(aw[0]);
									if (ammo_inv < 0)
										break;
									NGCinvSetAmmoPair(current_level, weapon_inv, ammo_inv, aw[1], aw[2], aw[3], aw[4]);
								}
							}
							handled = true;
							break;
						}
						case 11: { // CUST_CINV_DURATION: Type (CINV_DURATION_...), frames
							int16_t dur_type = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t dur_frames = (int16_t)NG_READ_16(gfScriptFile, offset);
							NGCinvSetDuration(current_level, dur_type, dur_frames);
							handled = true;
							break;
						}
						case 14: { // CUST_CINV_TEXT: Type, X, Y, Size, Colour, Align, LineHeight, Enabled
							int16_t tw[8];
							for (int32_t k = 0; k < 8; k++) {
								tw[k] = (offset + sizeof(int16_t) <= command_block_end_position)
								            ? (int16_t)NG_READ_16(gfScriptFile, offset) : (int16_t)-1;
							}
							NGCinvSetText(current_level, tw[0], tw[1], tw[2], tw[3], tw[4], tw[5], tw[6], tw[7]);
							handled = true;
							break;
						}
						case 12: { // CUST_CINV_DISPLAY: RingRadius, ItemBaseSize, RingRotateLock, AlwaysShowAmmo
							// customize_display returns at once - the WHOLE record ignored -
							// below its argument count: 4 in the 2020+ builds (0x10037cb7 in
							// 1.2.0.0, `cmp word [esi+2], 4; jb`), 3 in the 2019 ones, which
							// have no AlwaysShowAmmo (0x1002cba7 in 1.1.0.0, 0x1002d177 in
							// 1.1.1.0). Kitten's record is `700, IGNORE` in every level: its
							// ring keeps the 800 radius. Read regardless, the lock and the ammo
							// flag came from the NEXT record's words (log 956).
							const bool build11 = NGCinvPluginIsBuild2019();
							const int32_t nargs = (int32_t)(command_block_end_position - offset) / (int32_t)sizeof(int16_t);
							if (nargs < (build11 ? 3 : 4)) {
								NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %u: CUST_CINV_DISPLAY has %d of its %d fields - the plugin ignores the record, and so does the port",
								      current_level, nargs, build11 ? 3 : 4);
								handled = true;
								break;
							}
							int16_t radius = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t base = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t lock = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t ammo = build11 ? (int16_t)NG_CINV_IGNORE : (int16_t)NG_READ_16(gfScriptFile, offset);
							NGCinvSetDisplay(current_level, radius, base, lock, ammo);
							handled = true;
							break;
						}
						case 13: { // CUST_CINV_SFX: SfxType, SoundId (per-event sample override)
							int16_t type_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							int16_t sound_id = (int16_t)NG_READ_16(gfScriptFile, offset);
							if (T4P_GETENV("T4P_DEBUG_CINV"))
								fprintf(stderr, "CINV_SFX_PARSE: level=%u type=%d sound=%d\n", current_level, type_id, sound_id);
							NGCinvSetSfx(current_level, type_id, sound_id);
							handled = true;
							break;
						}
						case 15: { // CUST_CINV_CAMERA: fov, closed pos(3)+tgt(3), open pos(3)+tgt(3), ring_change_pitch
							// setup.cpp customize_camera: `if (NArguments < 14) return;`
							if (offset + 14 * sizeof(int16_t) <= command_block_end_position) {
								int16_t w[14];
								for (int32_t k = 0; k < 14; k++) w[k] = (int16_t)NG_READ_16(gfScriptFile, offset);
								NGCinvSetCamera(current_level, w);
							}
							handled = true;
							break;
						}
						case 16: { // CUST_CINV_LIGHTING: RoomIndex, X, Y, Z, Radius
							// The point IN THE LEVEL whose lighting the ring items are
							// drawn with (setup.cpp customize_lighting). The plugin moves
							// Lara there - offset around a circle of Radius by each item's
							// ring angle - recalculates the engine's lighting and draws
							// with it, so the inventory takes that spot's colour. Radius
							// IGNORE keeps the LightingLocation's existing value (0).
							// Only the level's first record, and only whole: below five
							// values the plugin ignores it (every build) and the ring
							// keeps the default spot (NGCinvSetLighting, log 958).
							const int32_t nargs = (int32_t)(command_block_end_position - offset) / (int32_t)sizeof(int16_t);
							int16_t lw[5];
							for (int32_t k = 0; k < 5; k++) {
								lw[k] = (k < nargs) ? (int16_t)NG_READ_16(gfScriptFile, offset) : (int16_t)NG_CINV_IGNORE;
							}
							if (!NGCinvSetLighting(current_level, nargs, lw[0], lw[1], lw[2], lw[3], lw[4])) {
								NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %u: a second CUST_CINV_LIGHTING - the plugin reads only the first, and so does the port",
								      current_level);
							} else if (nargs < 5) {
								NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %u: CUST_CINV_LIGHTING has %d of its 5 fields - the plugin ignores the record, and so does the port (the ring is lit from the plugin's default spot)",
								      current_level, nargs);
							}
							handled = true;
							break;
						}
						case 17: { // CUST_CINV_CHEATS: groups of (ItemId, Key1..Key5, HintType, EnabledCGroup, ActionTGroup)
							// setup.cpp customize_cheats (log 895; the same in all five
							// shipped builds): a record of fewer than 9 arguments is
							// ignored, and only the level's FIRST record is read
							// (find_customize_command), every 9-word group of it.
							const int32_t words = (int32_t)((command_block_end_position - offset) / sizeof(int16_t));
							if (words < 9) {
								NGLog(NG_LOG_TYPE_NOTE, "ClassicInventory: CUST_CINV_CHEATS with %d arguments - the plugin needs 9, ignored (level %u)", words, current_level);
							} else if (!NGCinvBeginCheatRecord(current_level)) {
								NGLog(NG_LOG_TYPE_NOTE, "ClassicInventory: a second CUST_CINV_CHEATS record - the plugin reads only the first, ignored (level %u)", current_level);
							} else {
								while (offset + sizeof(int16_t) <= command_block_end_position) {
									int16_t g[9];
									for (int32_t k = 0; k < 9; k++) {
										g[k] = (offset + sizeof(int16_t) <= command_block_end_position)
										           ? (int16_t)NG_READ_16(gfScriptFile, offset) : (int16_t)-1;
									}
									NGCinvAddCheatGroup(current_level, g);
								}
							}
							offset = command_block_end_position;
							handled = true;
							break;
						}
						case 25: { // CUST_CINV_MAP: ItemId, Cancelable, then groups of (MarkerMeshIndex, OrientX, OrientY, OrientZ)
							// setup.cpp customize_map (log 895; the same in all five
							// shipped builds): at least 2 arguments; the first record per
							// item counts; a marker with a negative mesh is skipped.
							if (offset + 2 * sizeof(int16_t) <= command_block_end_position) {
								const int16_t cinv_item_id = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t cancelable = (int16_t)NG_READ_16(gfScriptFile, offset);
								const int16_t inv_index = NGMapClassicInventoryItemId(cinv_item_id);
								if (inv_index < 0) {
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
									      "ClassicInventory: CUST_CINV_MAP for item id %d, which has no inventory slot here - ignored",
									      (int32_t)cinv_item_id);
								} else if (NGCinvBeginMapRecord(current_level, inv_index, cancelable)) {
									while (offset + sizeof(int16_t) <= command_block_end_position) {
										int16_t mw[4];
										for (int32_t k = 0; k < 4; k++) {
											mw[k] = (offset + sizeof(int16_t) <= command_block_end_position)
											            ? (int16_t)NG_READ_16(gfScriptFile, offset) : (int16_t)-1;
										}
										NGCinvAddMapMarker(current_level, inv_index, mw[0], mw[1], mw[2], mw[3]);
									}
								}
							}
							offset = command_block_end_position;
							handled = true;
							break;
						}
						case 26: { // CUST_CINV_DEBUG: Enabled (CINV_TRUE = 1; log 945)
							// setup.cpp customize_debug: at least one argument; a value
							// that is not negative sets the switch (TRUE = 1, anything
							// else off). Fourteen of the Beyond the Basics games carry
							// `001a 0001 0001` in every level - the kit's script.
							if (offset + sizeof(int16_t) <= command_block_end_position) {
								NGCinvSetDebug(current_level, (int16_t)NG_READ_16(gfScriptFile, offset));
							}
							offset = command_block_end_position;
							handled = true;
							break;
						}
						case 21:   // CUST_CINV_HEALTH: ItemId, HealthPoints, AirPoints, PoisonPoints, HealSoundId, HurtSoundId, CurePoison, IncreaseUsageStats, DurationFrames (log 1259)
						case 22:   // CUST_CINV_COMPASS: ItemId, then groups of one pointer (log 1258)
						case 23: { // CUST_CINV_STOPWATCH: ItemId, hour / minute / second hand (mesh, axis), FrequencyFrames
							std::vector<int16_t> words;
							while (offset + sizeof(int16_t) <= command_block_end_position) {
								words.push_back((int16_t)NG_READ_16(gfScriptFile, offset));
							}
							const int16_t inv_index = NGMapClassicInventoryItemId(cinv_arg0);
							if (inv_index < 0) {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
								      "ClassicInventory: %s for item id %d, which has no inventory slot here - ignored",
								      customization_category == 21 ? "CUST_CINV_HEALTH" : customization_category == 22 ? "CUST_CINV_COMPASS" : "CUST_CINV_STOPWATCH", (int32_t)cinv_arg0);
							} else if (customization_category == 21) {
								NGCinvReadHealthRecord(current_level, inv_index, words.data(), (int32_t)words.size());
							} else if (customization_category == 22) {
								NGCinvReadCompassRecord(current_level, inv_index, words.data(), (int32_t)words.size());
							} else {
								NGCinvReadStopwatchRecord(current_level, inv_index, words.data(), (int32_t)words.size());
							}
							offset = command_block_end_position;
							handled = true;
							break;
						}
						default:
							// Every category of the plugin, 1 to 26, has its case.
							break;
						}
					}

					// TokyoSU plugin: customize value 2 declares an NPC slot -
					// (npc_type, slot[, hp, dmg_a, dmg_b, dmg_c, ...]), the
					// plugin's own AssignSlot analogue. The trailing words are
					// per-type stats (decoded from the DLL's parser at
					// 0x10001db5: word 0 = hit points, then the type's damage
					// words - four in Kitten's build, which the bear reads, six
					// in ABC's, of which its gunman reads five; each is bounded
					// by the record's own length). 0xffff is NGLE's
					// IGNORE - normalise it to -1 HERE, never store it raw.
					// Implemented types are set up per level in
					// trng_tokyosu.cpp; unimplemented ones are logged there so
					// the gap stays visible in effect, not just at parse.
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        customization_category == 2) {
						uint16_t npc_type = NG_READ_16(gfScriptFile, offset);
						uint16_t npc_slot = NG_READ_16(gfScriptFile, offset);
						int32_t stat[1 + TOKYOSU_DAMAGE_WORDS];
						for (int32_t s = 0; s < 1 + TOKYOSU_DAMAGE_WORDS; s++) {
							stat[s] = -1;
						}
						for (int32_t s = 0; s < 1 + TOKYOSU_DAMAGE_WORDS &&
						        offset + sizeof(int16_t) <= command_block_end_position; s++) {
							uint16_t w = NG_READ_16(gfScriptFile, offset);
							if (w != 0xffff) {
								stat[s] = (int16_t)w;
							}
						}
						NGTokyoSURegisterNPCSlot(current_level, npc_slot, npc_type, stat[0], &stat[1]);
						handled = true;
					}

					// TokyoSU customize value 1 links an NPC type to the NPC
					// types that serve as its projectiles - (npc_type,
					// proj_a[, proj_b]), the DLL's parser at 0x10001d49.
					// Kitten4's harpy needs it: without the link its state-11
					// fire path has no object slot to spawn (log 449).
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        customization_category == 1) {
						uint16_t npc_type = NG_READ_16(gfScriptFile, offset);
						int32_t proj[2] = { -1, -1 };
						for (int32_t s = 0; s < 2 && offset + sizeof(int16_t) <= command_block_end_position; s++) {
							uint16_t w = NG_READ_16(gfScriptFile, offset);
							if (w != 0xffff) {
								proj[s] = (int16_t)w;
							}
						}
						NGTokyoSURegisterNPCProjectiles(current_level, npc_type, proj[0], proj[1]);
						handled = true;
					}

					// TokyoSU customize value 6: the plugin's on/off options
					// (target lock). What each word means depends on the
					// plugin build - NGTokyoSURegisterOptions.
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        customization_category == 6) {
						int16_t opt[5] = { 0, 0, 0, 0, 0 };
						int32_t opt_count = 0;
						while (opt_count < 5 && offset + sizeof(int16_t) <= command_block_end_position) {
							opt[opt_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGTokyoSURegisterOptions(current_level, opt, opt_count);
						handled = true;
					}

					// TokyoSU customize value 7: an NPC type's extra words,
					// mostly sounds - (npc_type, w0..w7); five words in the
					// 2019 build of the plugin (parser 0x10001ef5), eight in
					// the later ones. A word the record does not carry stays
					// IGNORE, as in the DLL's table.
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        customization_category == 7) {
						uint16_t npc_type = NG_READ_16(gfScriptFile, offset);
						int16_t snd[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
						for (int32_t s = 0; s < 8 && offset + sizeof(int16_t) <= command_block_end_position; s++) {
							snd[s] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGTokyoSURegisterNPCSounds(current_level, npc_type, snd);
						handled = true;
					}

					// TokyoSU customize values 8 and 9, Cleopatra's build only
					// (parsers 0x10001f90 / 0x10001fed, log 875): 8 = (npc_type,
					// w) - a positive w arms the head against a laser-sight shot;
					// 9 = (npc_type, then triples mesh / slot / mesh2) - the swap
					// meshes of the human types. The two earlier builds have no
					// such categories - nothing there reads the tables.
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        (customization_category == 8 || customization_category == 9)) {
						uint16_t npc_type = NG_READ_16(gfScriptFile, offset);
						int16_t w[63];
						int32_t n = 0;
						while (n < 63 && offset + sizeof(int16_t) <= command_block_end_position) {
							w[n++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						if (customization_category == 8) {
							NGTokyoSURegisterNPCHead(current_level, (int16_t)npc_type, w, n);
						} else {
							NGTokyoSURegisterNPCMeshes(current_level, (int16_t)npc_type, w, n);
						}
						handled = true;
					}

					// TokyoSU customize value 10, Cleopatra's build only (parser
					// 0x10002079, log 874): (npc_type, w1, w2) - the sprite slot
					// and sprite number of the Lizard's gas puffs. At most two
					// words; a word the record does not carry stays as it was.
					// The two earlier builds have no category 10 - nothing there
					// reads the table.
					if (!handled && plugin_string && strstr(plugin_string, "TokyoSU") &&
					        customization_category == 10) {
						uint16_t npc_type = NG_READ_16(gfScriptFile, offset);
						int16_t spr[2] = { -1, -1 };
						int32_t spr_count = 0;
						while (spr_count < 2 && offset + sizeof(int16_t) <= command_block_end_position) {
							spr[spr_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGTokyoSURegisterNPCSprite(current_level, (int16_t)npc_type, spr, spr_count);
						handled = true;
					}

					// Plugin_FLEP minecart config. The minecart is a FLEP-injected
					// object (not stock TRNG); these category numbers are FLEP's own
					// (this plugin build). Category 4 = the slot/SFX table
					// (minecart, vehicle_anim, mapper, animating2, then clunk /
					// front-impact / screech-brake / track-loop / pulley-loop SFX);
					// category 5 = one rollingball hazard slot. Drives minecart.cpp.
					// Plugin_FLEP category 3: the "crossbow grenade" per-ammo
					// projectile table (ABC's Lucille - coal bolts / fire
					// grenades). Field order is authoritative from the
					// cbCustomizeMine parser in the level's own patches.dll
					// source; the record is handed over whole because that
					// parser is per-index conditional on -1 IGNOREs.
					// Plugin_FLEP category 1: CUST_FLEP_HK, the HK gun's record
					// (trng_flep_weapons.h) - handed over whole, the parser is
					// per-index conditional on -1.
					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category == 1) {
						int16_t hk_items[16];
						int32_t hk_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && hk_count < 16) {
							hk_items[hk_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGFlepHKRegisterConfig(current_level, hk_count, hk_items);
						handled = true;
					}

					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category == 3) {
						int16_t cbg_items[32];
						int32_t cbg_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && cbg_count < 32) {
							cbg_items[cbg_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGFlepCrossbowGrenadeRegisterConfig(current_level, cbg_count, cbg_items);
						handled = true;
					}

					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category == 4) {
						int16_t mc_cart = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_anim = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_mapper = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_anim2 = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_clunk = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_impact = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_brake = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_track = (int16_t)NG_READ_16(gfScriptFile, offset);
						int16_t mc_pully = (int16_t)NG_READ_16(gfScriptFile, offset);
						NGMineCartRegisterConfig(current_level, mc_cart, mc_anim, mc_mapper, mc_anim2,
						                         mc_clunk, mc_impact, mc_brake, mc_track, mc_pully);
						// The tenth value: the cart rolls with the cross slope (log 826).
						if (offset + sizeof(int16_t) <= command_block_end_position)
							NGMineCartRegisterAlignment(current_level, (int16_t)NG_READ_16(gfScriptFile, offset));
						handled = true;
					} else if (!handled && NGIsFlepPluginName(plugin_string) && customization_category == 5) {
						// Pairs of (hazard slot, what it takes from Lara) - the whole
						// record goes over, the plugin's parser is per index (log 826).
						int16_t mc_items[32];
						int32_t mc_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && mc_count < 32) {
							mc_items[mc_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGMineCartRegisterHazards(current_level, mc_count, mc_items);
						handled = true;
					}

					// PlugIn_footprints CUST 1: one material's footprint parameters
					// (material, drawtype, sprite slot, frame, lifetime, fade,
					// conform) - decoded from the plugin's 0x100016D0, log 685.
					if (!handled && plugin_string && strstr(plugin_string, "footprints") && customization_category == 1) {
						int16_t fp_items[8];
						int32_t fp_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && fp_count < 8) {
							fp_items[fp_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGFootprintsRegisterMaterial(current_level, fp_items, fp_count);
						handled = true;
					}

					// Plugin_FLEP category 6: `horizon_rotation_speed`, a single
					// field - the per-frame Y-rotation increment for the level's
					// horizon/sky mesh (ABC's L7/L8 end-game sky spin). Verbatim
					// `cbCustomizeMine` case 6: `if (NumberOfItems > 0 &&
					// pItemArray[0]) horizon_rotation_speed = pItemArray[0];` -
					// a zero value is left unset, same as no record at all.
					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category == 6) {
						if (offset + sizeof(int16_t) <= command_block_end_position) {
							int16_t hz_speed = (int16_t)NG_READ_16(gfScriptFile, offset);
							if (hz_speed != 0)
								NGFlepRegisterHorizonRotationSpeed(current_level, hz_speed);
						}
						handled = true;
					}

					// FLEP's lift doors (2) and springboards (9), log 1312; bats (8, up to sixteen triples) and spinning blades (13), log 1314;
					// the train (7), log 1316.
					if (!handled && NGIsFlepPluginName(plugin_string) && (customization_category == 2 || customization_category == 7 || customization_category == 8 ||
					        customization_category == 9 || customization_category == 13)) {
						int16_t fo_items[48];
						int32_t fo_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && fo_count < 48) {
							fo_items[fo_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						handled = NGFlepObjectsCustomize(current_level, plugin_string, customization_category, fo_items, fo_count);
					}

					// FLEP's quad bikes: the slots and sounds (10), what hurts Lara on one (11, up to sixteen pairs), the wheels
					// and what it survives (12), log 1315.
					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category >= 10 && customization_category <= 12) {
						int16_t qb_items[33];
						int32_t qb_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && qb_count < 33) {
							qb_items[qb_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						handled = QuadBikeCustomize(current_level, plugin_string, customization_category, qb_items, qb_count);
					}

					// Plugin_Drones: CUST_DRONE, fourteen fields (log 1318).
					if (!handled && NGIsDronesPluginName(plugin_string) && customization_category == 1) {
						int16_t dr_items[14];
						int32_t dr_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && dr_count < 14) {
							dr_items[dr_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						NGDronesRegisterCustomize(current_level, dr_items, dr_count);
						handled = true;
					}

					// Plugin_SW_Robot: CUST_STAR_WARS_ROBOT, four fields; the constant 2 of its list is not read (log 1320).
					if (!handled && NGIsSwRobotPluginName(plugin_string)) {
						int16_t sw_items[4];
						int32_t sw_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && sw_count < 4) {
							sw_items[sw_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						handled = NGSwRobotCustomize(current_level, customization_category, sw_items, sw_count);
					}

					// FLEP's submarines (14 - 19), log 1317.
					if (!handled && NGIsFlepPluginName(plugin_string) && customization_category >= 14 && customization_category <= 19) {
						int16_t sm_items[9];
						int32_t sm_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && sm_count < 9) {
							sm_items[sm_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						}
						handled = SubmarineCustomize(current_level, plugin_string, customization_category, sm_items, sm_count);
					}

					// Plugin_AkyVMix03 CUST 1: how many "which enemy" records the
					// health bars of flipeffect 604 look at, and the object
					// slots whose items can get a bar (log 783).
					if (!handled && plugin_string && strstr(plugin_string, "AkyVMix03") && customization_category == 1) {
						uint16_t bar_words[11];
						uint32_t bar_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position && bar_count < 11) {
							bar_words[bar_count++] = NG_READ_16(gfScriptFile, offset);
						}
						NGAkyVMix03RegisterBarCustomize(current_level, bar_words, bar_count);
						handled = true;
					}

					// Plugin_AODfanChocolateFanTR1 (log 1265): one record per object type,
					// the numbers the type's; what they mean is the build's business.
					if (!handled && plugin_string && strstr(plugin_string, "AODfanChocolateFanTR1")) {
						int16_t tr1_words[16];
						int32_t tr1_count = 0;
						while (offset + sizeof(int16_t) <= command_block_end_position) {
							const int16_t word = (int16_t)NG_READ_16(gfScriptFile, offset);
							if (tr1_count < 16)
								tr1_words[tr1_count++] = word;
						}
						NGChocolateFanTR1Customize((int32_t)current_level, (int32_t)customization_category, tr1_words, tr1_count);
						handled = true;
					}

					// Plugin_ParticleSystem (log 790): CUST_LEVEL_SCRIPTS (1) lists the
					// ExtraNG strings naming the level's Lua scripts, up to 64;
					// CUST_SCRIPT_INTEGRITY (2) one word. The plugin takes the whole
					// argument array (cbCustomizeMine), so does this.
					if (!handled && plugin_string && strstr(plugin_string, "ParticleSystem")) {
						int16_t ps_args[64];
						int32_t ps_count = 0;
						while (offset < command_block_end_position && ps_count < 64)
							ps_args[ps_count++] = (int16_t)NG_READ_16(gfScriptFile, offset);
						NGParticleSystemCustomize((int32_t)current_level, (int32_t)customization_category, ps_count, ps_args);
						offset = command_block_end_position;
						handled = true;
					}

					if (!handled && offset != command_block_end_position) {
						// T4P_DEBUG_PLUGIN_CUST - the raw words of every plugin
						// customization we do NOT handle, with its category.
						// "Not supported" on its own says nothing about what is
						// being missed; the category number is what identifies
						// the feature in the plugin's own CUST_ numbering, which
						// is private to it (see docs/trng_plugin_sdk_notes.md).
						if (T4P_GETENV("T4P_DEBUG_PLUGIN_CUST")) {
							fprintf(stderr, "PLUGIN_CUST: level=%u plugin=\"%s\" category=%u words=%d :",
							        current_level, plugin_string ? plugin_string : "?",
							        customization_category, (int32_t)current_data_block_size_wide);
							uint32_t dump_off = data_block_start_start_position;
							// The record is the header word plus `size` words (log 805:
							// the loop used to stop one word short).
							for (int32_t wi = 0; wi <= (int32_t)current_data_block_size_wide && wi < 48; wi++) {
								uint16_t wv = NG_READ_16(gfScriptFile, dump_off);
								fprintf(stderr, " %04x", wv);
							}
							fprintf(stderr, "\n");
							fflush(stderr);
						}

						// A plugin that is not loaded gets no record: TRNG looks the id up
						// among its loaded plugins and skips the command when there is
						// none (1.3.0.7 0x1006fb36..0x1006fb51). ABC's turret plugin is
						// declared and not shipped (log 806).
						if (plugin_string && plugin_id < MAX_NG_PLUGINS && !ng_plugins[plugin_id].dll_present) {
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Plugin (%s) is not loaded - its customization is ignored, as in the original (level %u)", plugin_string, current_level);
						} else if (plugin_string) {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin (%s) customizations are not currently supported (level %u)", plugin_string, current_level);
						} else {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin (%u) customizations are not currently supported (level %u)", plugin_id, current_level);
						}
					}

					// Skip to the end
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				}
				break;
			}
			case 0x15:
				// TriggerGroup (legacy/plugin)
				// Older builds of TRNG seem to use this opcode for TriggerGroups. Newer ones seem to use it for triggers exported from plugins
				if (!is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
					// TriggerGroup, the word form of TRNG before 1.3.0.0: three words per command.
					uint16_t id = NG_READ_16(gfScriptFile, offset);
					const size_t legacy_tg_block_end =
					        data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));

					if (NGDumpTriggerGroups()) {
						NGLog(NG_LOG_TYPE_PRINT, "Triggergroup %u: (level %u)", id, current_level);
					}

					// The id only has to be storable in the id -> slot map, and every u16
					// is; what is actually finite is the pool. These were one check
					// against one constant, which dropped ids 1000-2004 outright on
					// three installed levels.
					static_assert(MAX_NG_TRIGGER_GROUP_ID > UINT16_MAX,
						"TriggerGroup ids are u16, so the id -> slot map must span the whole range");
					
					if (tables->level_trigger_group_count >= MAX_NG_TRIGGER_GROUPS) {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many TriggerGroups, dropping id %u (level %u)", id, current_level);
					} else {

						tables->level_trigger_group_table[tables->level_trigger_group_count].record_id = id;

						uint8_t data_index = 0;
						// TRNG's reader has no terminator here either: the group holds (words left) / 3
						// commands and a word behind the last whole one is ignored (1.2.2.6 0x1005b686,
						// 1.2.2.7+ 0x100689d6: `idiv 3`, then exactly that many). A command whose first word
						// is 0 is a command the performer skips, not the end. This loop stopped at a first
						// word of 0 or 0xffff, which gave the same groups on every installed script (121 of
						// Coyote Creek 2's 283 and one of Requiem's 47 end in one spare 0 word, none has a
						// 0 or 0xffff command inside) - the same fix as log 802 made to the two forms below.
						size_t legacy_tg_records_left = (legacy_tg_block_end - offset) / (3 * sizeof(int16_t));
						while (legacy_tg_records_left-- > 0) {
							uint16_t first_field = NG_READ_16(gfScriptFile, offset);
							uint16_t second_field = NG_READ_16(gfScriptFile, offset);
							uint16_t third_field = NG_READ_16(gfScriptFile, offset);

							if (NGDumpTriggerGroups()) {
								NGLog(NG_LOG_TYPE_PRINT, "0x%04x, 0x%04x, 0x%04x", first_field, second_field, third_field);
							}

							if (const char* dbg_tg_id = T4P_GETENV("T4P_DEBUG_TRIGGER_GROUP_UPPER_TRACE")) {
								// "all" dumps every group - the only practical way to find
								// which group holds a given flipeffect without knowing the
								// group id first.
								if (!strcmp(dbg_tg_id, "all") || (uint16_t)atoi(dbg_tg_id) == id) {
									fprintf(stderr, "TG_LEGACY_TRACE: id=%u data_index=%u first_field=%#06x second_field=%#06x third_field=%#06x offset_after=%zu\n",
									        id, data_index, first_field, second_field, third_field, offset);
									fflush(stderr);
								}
							}

							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].plugin_id = 0;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].flags = first_field;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].object = second_field;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].timer = third_field;

							data_index++;
							if (data_index >= NG_TRIGGER_GROUP_DATA_SIZE) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: TriggerGroup size overflow! (level %u)", current_level);
								return 0;
							}

							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data_size = data_index;
						}
						// Counted only when stored: this stood behind the capacity test, so a level past
						// MAX_NG_TRIGGER_GROUPS kept counting groups it never wrote and every reader of the
						// count walked off the table (log 1144; no installed level comes near).
						tables->level_trigger_group_count++;
					}
					offset = legacy_tg_block_end;   // the spare word, or a whole dropped group
				} else {
					uint16_t id = NG_READ_16(gfScriptFile, offset);

					if (T4P_GETENV("T4P_DEBUG_TG_LEGACY_RAW")) {
						fprintf(stderr, "TG_LEGACY_RAW: id=%u words=%u (level %u):", id, current_data_block_size_wide, current_level);
						size_t dump_off = offset;
						size_t block_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
						while (dump_off < block_end) {
							uint16_t wv = NG_READ_16(gfScriptFile, dump_off);
							fprintf(stderr, " %04x", wv);
						}
						fprintf(stderr, "\n");
						fflush(stderr);
					}

					// The id only has to be storable in the id -> slot map, and every u16
					// is; what is actually finite is the pool. These were one check
					// against one constant, which dropped ids 1000-2004 outright on
					// three installed levels.
					static_assert(MAX_NG_TRIGGER_GROUP_ID > UINT16_MAX,
						"TriggerGroup ids are u16, so the id -> slot map must span the whole range");

					if (tables->level_trigger_group_count >= MAX_NG_TRIGGER_GROUPS) {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many TriggerGroups, dropping id %u (level %u)", id, current_level);
					} else {

						tables->level_trigger_group_table[tables->level_trigger_group_count].record_id = id;

						uint8_t data_index = 0;
						size_t trigger_group_block_end =
						        data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
						// TRNG's reader (1.3.0.7, 0x10072a5a) has no terminator: the group holds
						// (words left) / 6 records and whatever follows the last whole one is
						// ignored. A record whose first word is 0 is a RECORD - one with none of the
						// type bits, which the performer skips as done (0x10075f72). Stopping at
						// such a word dropped Louvre Galleries' whole group 90 (log 802).
						size_t tg_records_left = (trigger_group_block_end - offset) / (6 * sizeof(int16_t));
						while (tg_records_left-- > 0) {
							uint16_t first_field = NG_READ_16(gfScriptFile, offset);
							uint16_t plugin_id = NG_READ_16(gfScriptFile, offset);
							uint16_t second_field_lower = NG_READ_16(gfScriptFile, offset);
							uint16_t second_field_upper = NG_READ_16(gfScriptFile, offset);
							uint16_t third_field_lower = NG_READ_16(gfScriptFile, offset);
							uint16_t third_field_upper = NG_READ_16(gfScriptFile, offset);

							// Each argument is a DWORD in the script, and TRNG keeps only its LOW word:
							// `pTrigger->Object = (WORD) pDword[i++]` (Tomb_NextGeneration.cpp 36834),
							// `mov ax, w[ecx + eax*4]` / `mov w[edx + 4], ax` at 0x10072b8a and 0x10072bb3 in
							// 1.3.0.7 - the same bytes in both builds the games ship. So the upper halves are
							// dropped here as there (log 1144). One installed record has a non-zero one:
							// Movement at the Monastery level 1, group 903, command 17, timer 0x00010bee (a
							// typo for 0x10be, the run of its neighbours) - both engines perform 0x0bee.
							if (const char* dbg_tg_id = T4P_GETENV("T4P_DEBUG_TRIGGER_GROUP_UPPER_TRACE")) {
								// "all" dumps every group - the only practical way to find
								// which group holds a given flipeffect without knowing the
								// group id first.
								if (!strcmp(dbg_tg_id, "all") || (uint16_t)atoi(dbg_tg_id) == id) {
									fprintf(stderr, "TG_UPPER_TRACE: id=%u first_field=%#06x plugin_id=%u second_field_lower=%#06x second_field_upper=%#06x third_field_lower=%#06x third_field_upper=%#06x\n",
									        id, first_field, plugin_id, second_field_lower, second_field_upper, third_field_lower, third_field_upper);
									fflush(stderr);
								}
							}

							// A record with no type bit runs nothing (see above) - nothing to report.
							if (plugin_id != 0 && (first_field & 0xe000)) {
								char* plugin_string = NGGetPluginString(plugin_id);
								if (plugin_string) {
									// Condition and action records carry the trigger number
									// in the low byte of the third field; only a flipeffect
									// keeps it in the second.
									bool is_condition = (first_field & 0x8000) != 0;
									bool is_action = !is_condition && (first_field & 0x4000) != 0;
									int32_t plugin_trigger_number =
										(is_condition || is_action) ? (int32_t)(third_field_lower & 0xff)
										                            : (int32_t)second_field_lower;
									// A plugin the game DECLARES but never SHIPS cannot run
									// in the original either, so its records are not a gap -
									// they are dead script data (log 528/530). Mists Of Avalon
									// declares Plugin_AkyVMix02 and ships no DLL, and reporting
									// its dozen flipeffect-596 records made a level look far
									// more unimplemented than it is.
									if (NGGetT4PluginID(plugin_id) == -1 &&
									    ng_plugins[plugin_id].dll_present &&
									    !NGIsPluginTriggerImplemented(plugin_string, plugin_trigger_number, is_condition)) {
										// Report the trigger by the number the census and the
										// plugin's own .trg use, NOT by the raw second_field.
										// That field only holds the number for a FLIPEFFECT;
										// printing it for a condition invented triggers that do
										// not exist ("second_field:2" for what is really
										// condition 112) and made this list look far larger and
										// far more mysterious than it is. The kind matters too:
										// condition N and flipeffect N are different triggers.
										const char* kind = is_condition ? "condition" : (is_action ? "action" : "flipeffect");
										NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "TriggerGroup %u - unimplemented plugin trigger: %s %s %d (flags:0x%04x second_field:0x%x third_field:0x%x) (level %u)",
										      id,
										      plugin_string,
										      kind,
										      plugin_trigger_number,
										      first_field,
										      ((int32_t)second_field_upper << 16 | (int32_t)second_field_lower),
										      ((int32_t)third_field_upper << 16 | (int32_t)third_field_lower),
										      current_level);
									}
								} else {
									// Same decode as above - we just cannot name the plugin.
									bool is_condition = (first_field & 0x8000) != 0;
									bool is_action = !is_condition && (first_field & 0x4000) != 0;
									int32_t plugin_trigger_number =
										(is_condition || is_action) ? (int32_t)(third_field_lower & 0xff)
										                            : (int32_t)second_field_lower;
									const char* kind = is_condition ? "condition" : (is_action ? "action" : "flipeffect");
									NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "TriggerGroup %u - unimplemented plugin trigger: plugin_id:%u %s %d (flags:0x%04x second_field:0x%x third_field:0x%x) (level %u)",
									      id,
									      plugin_id,
									      kind,
									      plugin_trigger_number,
									      first_field,
									      ((int32_t)second_field_upper << 16 | (int32_t)second_field_lower),
									      ((int32_t)third_field_upper << 16 | (int32_t)third_field_lower),
									      current_level);
								}
							}

							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].plugin_id = plugin_id;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].flags = first_field;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].object = second_field_lower;
							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].timer = third_field_lower;

							data_index++;
							if (data_index >= NG_TRIGGER_GROUP_DATA_SIZE) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: TriggerGroup size overflow! (level %u)", current_level);
								return 0;
							}

							tables->level_trigger_group_table[tables->level_trigger_group_count].record.data_size = data_index;
						}
						offset = trigger_group_block_end;   // the tail behind the last whole record
						tables->level_trigger_group_count++;
					}
					// A group dropped for want of room is skipped whole: the reader went on from
					// inside its block before (log 1144).
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				}
				break;
			case 0x16: {
				// Global Trigger
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				// There used to be ONE limit here doing two jobs, so a level was
				// refused a perfectly legal id merely because some other level
				// might define a lot of records. They are separate things: the
				// id has to be addressable in the state array, and the RECORD
				// has to fit in the table. The first is now unconditional -
				// every u16 is addressable - which is what this asserts.
				static_assert(MAX_NG_GLOBAL_TRIGGER_ID > UINT16_MAX,
					"GlobalTrigger ids are u16, so the state array must span the whole range; "
					"a smaller ceiling silently drops records at parse time");

				if (tables->level_global_trigger_count >= MAX_NG_GLOBAL_TRIGGERS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many Global Triggers, dropping id %u (level %u)", id, current_level);
				} else {

					tables->level_global_triggers_table[tables->level_global_trigger_count].record_id = id;

					uint16_t flags = NG_READ_16(gfScriptFile, offset);
					if (flags == 0xffff)
						flags = 0;

					tables->level_global_triggers_table[tables->level_global_trigger_count].record.flags = flags;

					uint16_t global_trigger_type = NG_READ_16(gfScriptFile, offset);

					// This list exists ONLY to decide whether to log "unimplemented";
					// the record is stored either way, so a type missing from here is
					// still executed. It must therefore track the switch in
					// NGRunGlobalTrigger (trng_globaltrigger.cpp) - when it drifts, the
					// log accuses working features of being unimplemented, which is
					// exactly how a later session ends up chasing a bug that is not
					// there. It had drifted by seven types (the distance, holds-item,
					// medipack and vertical-scroll families), and GT_VSCROLL_LAST_VISIBLE
					// was reported unimplemented 134 times per level load while working.
					static const uint16_t implemented_global_trigger_types[] = {
						GT_USED_INVENTORY_ITEM, GT_ENEMY_KILLED, GT_LARA_HP_LESS_THAN,
						GT_LARA_HP_HIGHER_THAN, GT_LARA_POISONED, GT_CONDITION_GROUP,
						GT_COLLIDE_ITEM, GT_COLLIDE_SLOT, GT_COLLIDE_CREATURE,
						GT_LOADED_SAVEGAME, GT_COLLIDE_STATIC_SLOT, GT_KEYBOARD_CODE,
						GT_GAME_KEY1_COMMAND, GT_GAME_KEY2_COMMAND,
						GT_AFTER_RELOADING_VARIABLES,
						GT_ALWAYS, GT_TRNG_G_TIMER_EQUALS, GT_TRNG_L_TIMER_EQUALS,
						GT_SELECTED_INVENTORY_ITEM, GT_DISTANCE_FROM_ITEM,
						GT_DISTANCE_FROM_STATIC, GT_LARA_HOLDS_ITEM,
						GT_USED_BIG_MEDIPACK, GT_USED_LITTLE_MEDIPACK,
						GT_VSCROLL_COMPLETE, GT_VSCROLL_LAST_VISIBLE,
						GT_CREATED_NEW_ITEM, GT_TITLE_SCREEN,
						// Log 1199 counted the list against TRNG's 41 types: it had drifted
						// again - the damage bar, the two lifts and the two keypad types
						// were evaluated and still reported (no installed script has one).
						GT_DAMAGE_BAR_LESS_THAN, GT_ELEVATOR_STOPS_AT_FLOOR,
						GT_ELEVATOR_STARTS_FROM_FLOOR, GT_KEYPAD_SHOWED, GT_KEYPAD_REMOVED,
						// ... and the seven built in log 1199. That is every type of TRNG
						// 1.3.0.7 (1..40); GT_PICKED_UP_ITEM 41 is 1.3.1.0's (log 1246).
						GT_SCREEN_TIMER_REACHED, GT_USING_BINOCULAR, GT_SAVED_SAVEGAME,
						GT_FMV_COMPLETED, GT_BEFORE_SAVING_VARIABLES, GT_NO_ACTION_ON_ITEM,
						GT_COMPLETED_SCALING_ON_ITEM, GT_PICKED_UP_ITEM,
					};
					bool global_trigger_implemented = false;
					for (size_t gt = 0; gt < sizeof(implemented_global_trigger_types) / sizeof(implemented_global_trigger_types[0]); gt++) {
						if (global_trigger_type == implemented_global_trigger_types[gt]) {
							global_trigger_implemented = true;
							break;
						}
					}
					if (!global_trigger_implemented) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Unimplemented GlobalTrigger type %u (level %u)", global_trigger_type, current_level);
					}
					tables->level_global_triggers_table[tables->level_global_trigger_count].record.type = global_trigger_type;

					tables->level_global_triggers_table[tables->level_global_trigger_count].record.parameter = NG_READ_32(gfScriptFile, offset);
					tables->level_global_triggers_table[tables->level_global_trigger_count].record.condition_trigger_group = NG_READ_16(gfScriptFile, offset);
					tables->level_global_triggers_table[tables->level_global_trigger_count].record.perform_trigger_group = NG_READ_16(gfScriptFile, offset);
					// The block may end here on older version of TRNG
					if (offset < command_block_end_position) {
						tables->level_global_triggers_table[tables->level_global_trigger_count].record.on_false_trigger_group = NG_READ_16(gfScriptFile, offset);
					} else {
						tables->level_global_triggers_table[tables->level_global_trigger_count].record.on_false_trigger_group = 0xffff;
					}

					tables->level_global_trigger_count++;
				}

				break;
			}
			case 0x17: {
				// Organizer
				// 2 bytes - ID
				// 2 bytes - flags (0x01 - FO_ENABLED, 0x02 - FO_LOOP, 0x04 - FO_TICK_TIME)
				// 2 bytes - dummy (?)
				// 2 bytes - execution time
				// 2 bytes - trigger group
				// ... cont.

				uint16_t id = NG_READ_16(gfScriptFile, offset);

				if (id >= MAX_NG_ORGANIZERS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Organizer id (%u) is not valid! (level %u)", id, current_level);
				} else {
					// TEMP DEBUG (letter-continuation repro): raw hex dump of this
					// organizer's whole compiled command block (plus margin past
					// its computed end), to verify command_block_end_position/
					// current_data_block_size_wide against the ACTUAL file bytes
					// rather than trusting our own (possibly buggy) parse of them.
					if (const char* dbg_org_id = T4P_GETENV("T4P_DEBUG_ORGANIZER_HEXDUMP")) {
						if ((uint16_t)atoi(dbg_org_id) == id) {
							size_t dump_start = data_block_start_start_position;
							size_t dump_end = command_block_end_position + 80;
							fprintf(stderr, "ORGANIZER_HEXDUMP: id=%u data_block_start_start_position=%zu current_data_block_size_wide=%d command_block_end_position=%zu offset_after_id=%zu\n",
							        id, data_block_start_start_position, (int32_t)current_data_block_size_wide, command_block_end_position, offset);
							for (size_t p = dump_start; p < dump_end; p += 16) {
								fprintf(stderr, "  [%6zu]", p);
								for (size_t q = p; q < p + 16 && q < dump_end; q++) {
									fprintf(stderr, " %02x", (uint8_t)gfScriptFile[q]);
								}
								fprintf(stderr, "\n");
							}
							fflush(stderr);
						}
					}

					tables->level_organizer_table[tables->level_organizer_count].record_id = id;

					uint16_t flags = NG_READ_16(gfScriptFile, offset);;
					if (flags == 0xffff)
						flags = 0;

					tables->level_organizer_table[tables->level_organizer_count].record.flags = flags;
					tables->level_organizer_table[tables->level_organizer_count].record.parameters = NG_READ_16(gfScriptFile, offset);
					if (!(flags & NG_FO_DEMO_ORGANIZER) && !(tables->level_organizer_table[tables->level_organizer_count].record.parameters == 0 || tables->level_organizer_table[tables->level_organizer_count].record.parameters == -1)) {
						// "Parameter field: currently unused" (the manual), and TRNG's
						// Organizer processor (1.3.0.7 0x1005c244) reads the flags, the
						// status and the time / group pairs - never this word. Only a
						// FO_DEMO_ORGANIZER means it: the number of its recording (log 1236).
						// Movement At The Monastery's Organizer 3 has a 4 here (log 806).
						NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Organizer parameter %d is a field TRNG does not read (level %u)", (int32_t)tables->level_organizer_table[tables->level_organizer_count].record.parameters, current_level);

					}

					tables->level_organizer_table[tables->level_organizer_count].record.appointment_count = 0;

					uint32_t index = 0;
					uint32_t current_time = 0;
					while (offset < data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t))) {
						int32_t relative_time = NG_READ_16(gfScriptFile, offset);

						// Organizer complete
						if (offset == command_block_end_position) {
							break;
						}

						if (flags & NG_FO_DEMO_ORGANIZER) {
							// A frame of the demo, as it stands (0x1007f918; trng_demo.cpp).
							current_time = (uint32_t)relative_time & 0xffff;
						} else {
							// !FO_TICK_TIME
							if (!(flags & 0x04)) {
								relative_time *= 30;
							}

							current_time += relative_time;
						}
						tables->level_organizer_table[tables->level_organizer_count].record.appointments[index].time = current_time;
						tables->level_organizer_table[tables->level_organizer_count].record.appointments[index].trigger_group = NG_READ_16(gfScriptFile, offset);

						index++;

						tables->level_organizer_table[tables->level_organizer_count].record.appointment_count = index;

						if (index >= NG_ORGANIZER_MAX_APPOINTMENTS) {
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Organizer appointment size overflow! (level %u)", current_level);
							return 0;
						}
					}
					tables->level_organizer_count++;
				}
				break;
			}
			case 0x18: {
				// SoundSettings
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: SoundSettings is not implemented! (level %u)", current_level);
				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x19: {
				// Item Groups
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				const size_t item_group_block_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				if (id < MAX_NG_ITEM_GROUPS && tables->level_item_group_count >= MAX_NG_ITEM_GROUPS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many ItemGroup records (%d) - id %u dropped (level %u)",
					      MAX_NG_ITEM_GROUPS, id, current_level);
					offset = item_group_block_end;
				} else if (id < MAX_NG_ITEM_GROUPS) {
					tables->level_item_group_table[tables->level_item_group_count].record_id = id;

					// The counter was a uint8_t: it wrapped at 256, so a group
					// of more items overwrote its own start, kept a count
					// modulo 256, and the size test below could never be true.
					int32_t index = 0;
					while (offset < item_group_block_end) {
						if (index >= NG_ITEM_GROUP_MAX_LIST) {
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: ItemGroup %u has more than %d items - the rest dropped (level %u)",
							      id, NG_ITEM_GROUP_MAX_LIST, current_level);
							offset = item_group_block_end;
							break;
						}
						tables->level_item_group_table[tables->level_item_group_count].record.item_list[index] = NG_READ_16(gfScriptFile, offset);
						index++;
					}
					tables->level_item_group_table[tables->level_item_group_count].record.item_count = (int16_t)index;
					tables->level_item_group_count++;
				} else {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: ItemGroup id (%u) is not valid! (level %u)", id, current_level);
				}
				break;
			}
			case 0x1a: {
				// ColorRGB
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				if (id >= MAX_NG_COLOR_RGB) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: ColorRGB id (%u) is not valid! (level %u)", id, current_level);

					// Skip to the end
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				} else {
					uint16_t r = NG_READ_16(gfScriptFile, offset);
					uint16_t g = NG_READ_16(gfScriptFile, offset);
					uint16_t b = NG_READ_16(gfScriptFile, offset);

					if (tables->level_color_rgb_count >= MAX_NG_COLOR_RGB) {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many ColorRGB records (%d) - id %u dropped (level %u)", MAX_NG_COLOR_RGB, id, current_level);
						break;
					}

					tables->level_color_rgb_table[tables->level_color_rgb_count].record_id = id;
					tables->level_color_rgb_table[tables->level_color_rgb_count].record.r = (uint8_t)r;
					tables->level_color_rgb_table[tables->level_color_rgb_count].record.g = (uint8_t)g;
					tables->level_color_rgb_table[tables->level_color_rgb_count].record.b = (uint8_t)b;
					tables->level_color_rgb_table[tables->level_color_rgb_count].record.defined = true;

					tables->level_color_rgb_count++;
				}
				break;
			}
			case 0x1b: {
				// Parameters (WIP)
				uint32_t param_category = 0;
				uint32_t plugin_id = 0;
				if (!is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
					param_category = NG_READ_16(gfScriptFile, offset);
				} else {
					param_category = NG_READ_16(gfScriptFile, offset);
					plugin_id = NG_READ_16(gfScriptFile, offset);
				}

				if (plugin_id == 0) {
					switch (param_category) {
						case PARAM_MOVE_ITEM: {
							uint16_t id = NG_READ_16(gfScriptFile, offset);

							if (id >= MAX_NG_MOVE_ITEMS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Move item id (%u) is not valid! (level %u)", id, current_level);
							} else {

								// TRNG's loader normalises IGNORE to 0 here (0x1006ffaf),
								// which is what makes "no flags" and "flags = IGNORE" the
								// same record.
								uint16_t flags = NG_READ_16(gfScriptFile, offset);
								if (flags == 0xffff) {
									flags = 0;
								}
								uint16_t index_item = NG_READ_16(gfScriptFile, offset);
								uint16_t direction = NG_READ_16(gfScriptFile, offset);
								uint16_t distance = NG_READ_16(gfScriptFile, offset);
								uint16_t speed = NG_READ_16(gfScriptFile, offset);
								if (speed == 0xffff) {
									speed = 0;    // 0x10070073, the same normalisation
								}
								int16_t moving_sound = NG_READ_16(gfScriptFile, offset);
								int16_t final_sound = NG_READ_16(gfScriptFile, offset);
								// The ninth field, absent from records written by older
								// NG_Center versions. IGNORE means "use the direction's own
								// default turn rate" (0x1007010c).
								int16_t turn_speed = 0;
								if (offset < command_block_end_position) {
									turn_speed = NG_READ_16(gfScriptFile, offset);
									if (turn_speed == -1) {
										turn_speed = 0;
									}
								}

								// What is NOT implemented is now decided per record by the
								// mover that will run it, not by a flag mask here: a record
								// asking for a gravity or speed profile, or a direction
								// relative to the item's facing, is armed on TRNG's profile
								// mover instead (see NGItemMovementNeedsProfileMover). The
								// old blanket warning fired for every such record and said
								// nothing about whether it would work.

								tables->level_move_item_table[tables->level_move_item_count].record_id = id;
								tables->level_move_item_table[tables->level_move_item_count].record.flags = flags;
								tables->level_move_item_table[tables->level_move_item_count].record.index_item = index_item;
								tables->level_move_item_table[tables->level_move_item_count].record.direction = direction;
								tables->level_move_item_table[tables->level_move_item_count].record.distance = distance;
								tables->level_move_item_table[tables->level_move_item_count].record.speed = speed;
								tables->level_move_item_table[tables->level_move_item_count].record.moving_sound = moving_sound;
								tables->level_move_item_table[tables->level_move_item_count].record.final_sound = final_sound;
								tables->level_move_item_table[tables->level_move_item_count].record.turn_speed = turn_speed;
								tables->level_move_item_table[tables->level_move_item_count].record.defined = true;

								// T4P_DEBUG_MOVEITEM_RECORDS - dump every PARAM_MOVE_ITEM as
								// parsed, decoding the two FIELDS hidden in `flags`
								// (FMOV_MASK_GRAVITY 0x0F00, FMOV_MASK_SPEED 0xF000). The
								// gravity/speed selectors are NOT single bits, so a plain
								// bitmask reading of the word is misleading.
								if (T4P_GETENV("T4P_DEBUG_MOVEITEM_RECORDS")) {
									fprintf(stderr, "MOVEITEM_REC: level=%u id=%u flags=%#06x (gravity=%u speed_profile=%u%s%s%s%s%s%s%s) "
									        "item=%d dir=%d distance=%d speed=%d moving_sfx=%d final_sfx=%d turn_speed=%d%s\n",
									        current_level, id, flags,
									        (flags & FMOV_MASK_GRAVITY) >> 8, (flags & FMOV_MASK_SPEED) >> 12,
									        flags & FMOV_INFINITE_LOOP ? " LOOP" : "",
									        flags & FMOV_HEAVY_AT_END ? " HEAVY_AT_END" : "",
									        flags & FMOV_TRIGGERS_ALL ? " TRIGGERS_ALL" : "",
									        flags & FMOV_HEAVY_ALL ? " HEAVY_ALL" : "",
									        flags & FMOV_IGNORE_FLOOR_COLLISION ? " IGNORE_FLOOR" : "",
									        flags & FMOV_WAIT_STAND_ON_FLOOR ? " WAIT_STAND_ON_FLOOR" : "",
									        flags & (FMOV_USE_LEADING_ACTOR_INDEX | FMOV_USE_EXTRA_ACTOR_INDEX) ? " ACTOR_INDEX" : "",
									        (int32_t)index_item, (int32_t)direction, (int32_t)distance,
									        (int32_t)speed, (int32_t)moving_sound, (int32_t)final_sound, (int32_t)turn_speed,
									        NGItemMovementNeedsProfileMover(flags, direction) ? " [profile mover]" : "");
									fflush(stderr);
								}

								tables->level_move_item_count++;
							}
							break;
						}
						case PARAM_ROTATE_ITEM: {
							uint16_t id = NG_READ_16(gfScriptFile, offset);

							if (id >= MAX_NG_ROTATE_ITEMS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Rotate item id (%u) is not valid! (level %u)", id, current_level);
							} else {

								uint16_t flags = NG_READ_16(gfScriptFile, offset);
								if (flags == 0xffff || flags == 0) {
									flags = 0;
								}

								uint16_t index_item = NG_READ_16(gfScriptFile, offset);

								uint16_t dir_h_rotation = NG_READ_16(gfScriptFile, offset);
								uint16_t h_rotation_angle = NG_READ_16(gfScriptFile, offset);
								uint16_t speed_h_rotation = NG_READ_16(gfScriptFile, offset);

								uint16_t dir_v_rotation = NG_READ_16(gfScriptFile, offset);
								uint16_t v_rotation_angle = NG_READ_16(gfScriptFile, offset);
								uint16_t speed_v_rotation = NG_READ_16(gfScriptFile, offset);

								int16_t moving_sound = NG_READ_16(gfScriptFile, offset);
								int16_t final_sound = NG_READ_16(gfScriptFile, offset);

								tables->level_rotate_item_table[tables->level_rotate_item_count].record_id = id;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.defined = true;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.flags = flags;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.index_item = index_item;

								tables->level_rotate_item_table[tables->level_rotate_item_count].record.dir_h_rotation = dir_h_rotation;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.h_rotation_angle = h_rotation_angle;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.speed_h_rotation = speed_h_rotation;

								tables->level_rotate_item_table[tables->level_rotate_item_count].record.dir_v_rotation = dir_v_rotation;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.v_rotation_angle = v_rotation_angle;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.speed_v_rotation = speed_v_rotation;

								tables->level_rotate_item_table[tables->level_rotate_item_count].record.moving_sound = moving_sound;
								tables->level_rotate_item_table[tables->level_rotate_item_count].record.final_sound = final_sound;

								// level_ROTATE_item_count. This read
								// level_move_item_count - a copy-paste from the
								// PARAM_MOVE_ITEM case above - with two
								// consequences: every PARAM_ROTATE_ITEM record
								// was written to index 0 and the count stayed
								// zero, so NG_LOAD_RECORD_TABLE published none
								// of them and current_rotate_items[] was always
								// all-zero; and the move-item count was
								// inflated by the number of rotate records, so
								// its own publish loop walked past its real
								// entries into uninitialised table slots.
								tables->level_rotate_item_count++;
							}
							break;
						}
						case PARAM_COLOR_ITEM: {
							uint16_t id = NG_READ_16(gfScriptFile, offset);

							if (id >= MAX_NG_COLOR_ITEMS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Color item id (%u) is not valid! (level %u)", id, current_level);
								offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
								break;
							}

							uint16_t color_type = NG_READ_16(gfScriptFile, offset);
							uint16_t index_item = NG_READ_16(gfScriptFile, offset);
							uint16_t color1_id = NG_READ_16(gfScriptFile, offset);
							uint16_t color2_id = NG_READ_16(gfScriptFile, offset);
							uint16_t speed = NG_READ_16(gfScriptFile, offset);

							tables->level_color_item_table[tables->level_color_item_count].record_id = id;
							tables->level_color_item_table[tables->level_color_item_count].record.flags = 0;
							tables->level_color_item_table[tables->level_color_item_count].record.color_type = color_type;
							tables->level_color_item_table[tables->level_color_item_count].record.index_item = index_item;
							tables->level_color_item_table[tables->level_color_item_count].record.color1_id = color1_id;
							tables->level_color_item_table[tables->level_color_item_count].record.color2_id = color2_id;
							tables->level_color_item_table[tables->level_color_item_count].record.speed = speed;

							// level_COLOR_item_count. PARAM_ROTATE_ITEM once
							// incremented the *move* count here by copy-paste,
							// which published nothing and inflated the other
							// table's count - see the note in that case.
							tables->level_color_item_count++;
							break;
						}
						case PARAM_PRINT_TEXT: {
							uint16_t id = NG_READ_16(gfScriptFile, offset);

							if (id >= MAX_NG_PRINT_TEXTS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Print text id (%u) is not valid! (level %u)", id, current_level);

								// Skip to the end
								offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							} else {
								// Field order+meaning confirmed against the official TRNG
								// Script Reference Manual's Parameters=PARAM_PRINT_TEXT
								// syntax: IdPrintText, Color(CL_...), FontType(FT_...),
								// BlinkTime, DurateTime, X_Position, Y_Position.
								uint16_t color_cl = NG_READ_16(gfScriptFile, offset);
								uint16_t font_type_ft = NG_READ_16(gfScriptFile, offset);
								int16_t blink_time = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t duration_seconds = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t x_position = (int16_t)NG_READ_16(gfScriptFile, offset);
								int16_t y_position = (int16_t)NG_READ_16(gfScriptFile, offset);

								// Diagnostic: which record actually survives for an id.
								// L1 of Movement At The Monastery holds TWO block
								// shapes whose category word is 5 - the 9-word
								// print-text form and a 14-word `0005 0004 ...`
								// form that yields the SAME ids with nonsense FT
								// values. If both are accepted the second silently
								// overwrites the first, which is the "record id vs
								// table" trap in a new place.
								if (T4P_GETENV("T4P_DEBUG_PRINT_TEXT_PARSE")) {
									fprintf(stderr, "PRINT_TEXT_PARSE: level=%u id=%u color=%u ft=%#06x blink=%d durate=%d x=%d y=%d (slot %d)\n",
									        current_level, id, color_cl, font_type_ft, blink_time, duration_seconds,
									        x_position, y_position, tables->level_print_text_count);
									fflush(stderr);
								}

								if (tables->level_print_text_count >= MAX_NG_PRINT_TEXTS) {
									NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many PARAM_PRINT_TEXT records (%d) - id %u dropped (level %u)", MAX_NG_PRINT_TEXTS, id, current_level);
									break;
								}

								// As TRNG's parse leaves them (ScansioneTextFormat, 0x1006c19b):
								// IGNORE is colour 2 and FT word 1 - white, bottom centre, normal
								// size, no flags. Not the level's TextFormat=: a record's print
								// takes its colour, format and size from the record alone (the
								// draw, 0x100beb0b: the record's colour word, its size byte as
								// FlagMicroCaratteri). Until log 1220 the port read IGNORE - and 0 -
								// as "use TextFormat=". The blink time stays raw: see the struct.
								if (color_cl == 0xffff)
									color_cl = CL_WHITE;
								if (font_type_ft == 0xffff)
									font_type_ft = FT_BOTTOM_CENTER;

								tables->level_print_text_table[tables->level_print_text_count].record_id = id;
								tables->level_print_text_table[tables->level_print_text_count].record.defined = true;
								tables->level_print_text_table[tables->level_print_text_count].record.color_cl = color_cl;
								tables->level_print_text_table[tables->level_print_text_count].record.font_type_ft = font_type_ft;
								tables->level_print_text_table[tables->level_print_text_count].record.blink_time = blink_time;
								tables->level_print_text_table[tables->level_print_text_count].record.duration_seconds = duration_seconds;
								tables->level_print_text_table[tables->level_print_text_count].record.x_position = x_position;
								tables->level_print_text_table[tables->level_print_text_count].record.y_position = y_position;

								tables->level_print_text_count++;
							}
							break;
						}
						case PARAM_SET_CAMERA: {
							// IdSetCamera, Flags (FSCAM_), DistanceCam, VOrientCam,
							// HOrientCam, SpeedCamera - consumed by flipeffect 214
							// (see trng_extra_state.h).
							{
								uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
								uint16_t record_words[8];
								uint32_t record_word_count = 0;
								uint32_t probe_offset = offset;
								while (probe_offset < record_end && record_word_count < 8) {
									record_words[record_word_count++] = NG_READ_16(gfScriptFile, probe_offset);
								}
								NGRegisterSetCameraRecord(current_level, record_words, record_word_count);
							}

							// Skip to the end
							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case PARAM_BIG_NUMBERS: {
							if (tables->level_big_number_count >= MAX_NG_BIG_NUMBERS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Big number id (%u) is not valid! (level %u)", tables->level_big_number_count, current_level);
								return 0;
								// Broken
							}

							while (offset < data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t))) {
								tables->level_big_number_table[tables->level_big_number_count].record_id = tables->level_big_number_count;
								tables->level_big_number_table[tables->level_big_number_count].record.big_number = NG_READ_16(gfScriptFile, offset);
								tables->level_big_number_count++;
							}

							break;
						}
						case PARAM_SCALE_ITEM: {
							// Static scaling for flipeffect 352 (trng_scale_item.h).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[8];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < 8) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							if (!NGRegisterScaleItemRecord(current_level, record_words, record_word_count)) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_SCALE_ITEM record has %u words, expected at least 6 (level %u)", record_word_count, current_level);
							}
							offset = record_end;
							break;
						}
						case PARAM_SCALE_MOV_ITEM: {
							// Flipeffect 437's growing and shrinking slots (trng_scale_item.h).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[7];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < 7) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							if (!NGRegisterSlotScaleRecord(current_level, record_words, record_word_count)) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_SCALE_MOV_ITEM record has %u words, expected 7 (level %u)", record_word_count, current_level);
							}
							offset = record_end;
							break;
						}
						case PARAM_TRANSFORMER: {
							// Action 102's transformations (trng_transform.h).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[11];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < 11) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							if (!NGRegisterTransformRecord(current_level, record_words, record_word_count)) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_TRANSFORMER record has %u words, expected 11 (level %u)", record_word_count, current_level);
							}
							offset = record_end;
							break;
						}
						case PARAM_SHOW_SPRITE: {
							// The on-screen sprite records flipeffects 357/358
							// show and remove (see trng_show_sprite.h).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[16];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < 16) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							const uint32_t sprite_rgb = record_word_count > 8 && record_words[8] != 0xffff
							    ? NGScriptColorRGB(tables, record_words[8], 0x808080, "PARAM_SHOW_SPRITE", current_level) : 0;
							if (!NGRegisterShowSpriteRecord(current_level, record_words, record_word_count, sprite_rgb)) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_SHOW_SPRITE record has %u words, expected at least 12 (level %u)", record_word_count, current_level);
							}

							// Skip to the end
							offset = record_end;
							break;
						}
						case PARAM_TRIANGLE:
						case PARAM_QUADRILATERAL:
						case PARAM_CIRCLE: {
							// The shapes of conditions 78 / 79 / 80 (log 1205, trng_condition.cpp).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[16];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < 16) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							NGRegisterShapeParam(current_level, (uint16_t)param_category, record_words, record_word_count);
							offset = record_end;
							break;
						}
						case PARAM_LIGHTNING: {
							// Field order and defaults: see NG_LIGHTNING in the header
							// (the DLL loader at 0x10071ee0).
							uint32_t block_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t id = NG_READ_16(gfScriptFile, offset);
							if (id >= MAX_NG_LIGHTNINGS || tables->level_lightning_count >= MAX_NG_LIGHTNINGS) {
								NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_LIGHTNING id (%u) is not valid! (level %u)", id, current_level);
								offset = block_end;
								break;
							}
							NG_LIGHTNING rec;
							uint16_t w;
							w = NG_READ_16(gfScriptFile, offset); rec.flags = (w == 0xffff) ? 0 : w;
							rec.source = (int16_t)NG_READ_16(gfScriptFile, offset);
							rec.target = (int16_t)NG_READ_16(gfScriptFile, offset);
							rec.color_id = NG_READ_16(gfScriptFile, offset);
							rec.color = rec.color_id == 0xffff ? 0x00ffffff : NGScriptColorRGB(tables, rec.color_id, 0x00ff00, "PARAM_LIGHTNING", current_level);
							w = NG_READ_16(gfScriptFile, offset); rec.intensity = (w == 0xffff) ? 32 : (int16_t)w;
							rec.sound = (int16_t)NG_READ_16(gfScriptFile, offset);
							w = NG_READ_16(gfScriptFile, offset); rec.size = (w == 0xffff) ? 24 : (int16_t)w;
							w = NG_READ_16(gfScriptFile, offset); rec.particle_durate = (w == 0xffff) ? 24 : (int16_t)w;
							if (offset < block_end) { w = NG_READ_16(gfScriptFile, offset); rec.interval = ((int16_t)w < 1) ? 1 : (int16_t)w; }
							if (offset < block_end) { w = NG_READ_16(gfScriptFile, offset); rec.alfa = (w == 0xffff) ? 1 : (int16_t)w; }
							if (offset < block_end) { w = NG_READ_16(gfScriptFile, offset); rec.beta = (w == 0xffff) ? 5 : (int16_t)w; }
							tables->level_lightning_table[tables->level_lightning_count].record_id = id;
							tables->level_lightning_table[tables->level_lightning_count].record = rec;
							tables->level_lightning_count++;
							if (T4P_GETENV("T4P_DEBUG_LIGHTNING")) {
								fprintf(stderr, "LIGHTNING: level %u PARAM_LIGHTNING %u: flags %#x src %d tgt %d color id %u intensity %d sound %d size %d durate %d interval %d alfa %d beta %d\n",
								        current_level, id, rec.flags, rec.source, rec.target, rec.color_id, rec.intensity, rec.sound, rec.size, rec.particle_durate, rec.interval, rec.alfa, rec.beta);
								fflush(stderr);
							}
							offset = block_end;
							break;
						}
						case PARAM_WTEXT: {
							// Links flipeffects 363/364 to a WindowsFont=
							// record - see NG_WTEXT in the header.
							{
								uint32_t wtext_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
								uint16_t w[8];
								uint32_t n = 0;
								uint32_t probe = offset;
								while (probe < wtext_end && n < 8) {
									w[n++] = NG_READ_16(gfScriptFile, probe);
								}
								if (n >= 3) {
									NG_WTEXT &rec = ng_wtext_records.Add();
									rec.level = current_level;
									rec.id = w[0];
									// IGNORE is no flags: the DLL's loader stores 0 for
									// 0xffff (0x10071dba). Taken raw, as until log 962,
									// it read as every WTF_ flag - Goddess of Time's
									// plain lines flew in, centred and never wrapped.
									rec.flags = (w[1] == 0xffff) ? 0 : w[1];
									// T4P_DEBUG_WTEXT_FLAGS="<id>:<flags>[,...]" replaces a
									// record's flags (hex with 0x), to exercise what no
									// installed record sets (pulsing, the OVER_ flags).
									if (const char *ov = T4P_GETENV("T4P_DEBUG_WTEXT_FLAGS")) {
										for (const char *p = ov; p && *p;) {
											char *end = NULL;
											long oid = strtol(p, &end, 0);
											if (end && *end == ':') {
												long of = strtol(end + 1, &end, 0);
												if (oid == (long)rec.id) {
													fprintf(stderr, "WTEXT_FLAGS: level %u record %u flags %#x -> %#lx (T4P_DEBUG_WTEXT_FLAGS)\n",
													        current_level, (uint32_t)rec.id, (uint32_t)rec.flags, of);
													rec.flags = (uint16_t)of;
												}
											}
											p = end ? strchr(end, ',') : NULL;
											if (p) p++;
										}
									}
									rec.windows_font_id = w[2];
									rec.duration_frames = n > 3 ? w[3] : 0xffff;
									rec.left   = n > 4 ? w[4] : 0xffff;
									rec.top    = n > 5 ? w[5] : 0xffff;
									rec.right  = n > 6 ? w[6] : 0xffff;
									rec.bottom = n > 7 ? w[7] : 0xffff;
								} else {
									NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: PARAM_WTEXT record is malformed (%u words, id %u) (level %u)", n, n ? w[0] : 0, current_level);
								}
							}

							// TEMP DEBUG (PARAM_WTEXT byte-layout research): dump every raw word of this record.
							if (T4P_GETENV("T4P_DEBUG_DUMP_WTEXT")) {
								uint32_t end_off = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
								fprintf(stderr, "WTEXT_DUMP: words=[");
								uint32_t probe_offset = offset;
								while (probe_offset < end_off) {
									uint16_t word = NG_READ_16(gfScriptFile, probe_offset);
									fprintf(stderr, "%u ", word);
								}
								fprintf(stderr, "]\n");
								fflush(stderr);
							}

							// Skip to the end
							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
						case PARAM_RECT: {
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[8];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < sizeof(record_words) / sizeof(record_words[0])) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							NGRegisterRectParam(current_level, record_words, record_word_count);
							offset = record_end;
							break;
						}
						case PARAM_SWAP_ANIMATIONS: {
							// Flipeffect 393's two rows of animations (log 1241, trng_cutscene_actor.cpp).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[8];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < sizeof(record_words) / sizeof(record_words[0])) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							NGRegisterAnimSwapParam(current_level, record_words, record_word_count);
							offset = record_end;
							break;
						}
						case PARAM_ACTOR_SPEECH: {
							// Action 91's speech (log 1211, trng_speech.cpp).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[8 + NG_MAX_SPEECH_COMMANDS + 64];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < sizeof(record_words) / sizeof(record_words[0])) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							NGRegisterSpeechParam(current_level, record_words, record_word_count);
							offset = record_end;
							break;
						}
						case PARAM_INPUT_BOX: {
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[8];
							uint32_t record_word_count = 0;
							while (offset < record_end && record_word_count < sizeof(record_words) / sizeof(record_words[0])) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, offset);
							}
							NGRegisterInputBoxParam(current_level, record_words, record_word_count);
							offset = record_end;
							break;
						}
						default: {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Parameter category %u not implemented! (level %u)", param_category, current_level);

							// Skip to the end
							offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							break;
						}
					}
				} else {
					if (offset != command_block_end_position) {
						char* plugin_string = NGGetPluginString(plugin_id);
						bool captured = false;
						if (plugin_string && strstr(plugin_string, "AkyVMix01")) {
							// AkyVMix01 category-14 records configure its
							// earthquake flipeffect 538; categories 3 and 2
							// (PARAM_OBJECT_ADDITIONAL / PARAM_NUMBER_RELATION)
							// drive condition 224 (see trng_akyvmix.h).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[16];
							uint32_t record_word_count = 0;
							uint32_t probe_offset = offset;
							while (probe_offset < record_end && record_word_count < 16) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, probe_offset);
							}
							captured = NGAkyVMix01RegisterParamRecord(current_level, param_category, record_words, record_word_count);
						} else if (plugin_string && strstr(plugin_string, "AkyVMix02")) {
							// AkyVMix02 variable-op records (category 1) drive
							// flip 587 / condition 114 (see trng_akyvmix.cpp).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							// (24 words: the lens-drop records of category 6 have 22.)
							uint16_t record_words[24];
							uint32_t record_word_count = 0;
							uint32_t probe_offset = offset;
							while (probe_offset < record_end && record_word_count < 24) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, probe_offset);
							}
							captured = NGAkyVMix02RegisterParamRecord(current_level, param_category, record_words, record_word_count);
						} else if (plugin_string && strstr(plugin_string, "AkyVMix03")) {
							// AkyVMix03 category-3 records are sound-sample
							// edits driven by flipeffect 603 (trng_akyvmix.h);
							// categories 4..10 belong to the enemy health bars
							// of 604 and run to 23 words; the others have up
							// to 41 (606, log 1309).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[48];
							uint32_t record_word_count = 0;
							uint32_t probe_offset = offset;
							while (probe_offset < record_end && record_word_count < 48) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, probe_offset);
							}
							captured = NGAkyVMix03RegisterParamRecord(current_level, param_category, record_words, record_word_count);
						} else if (NGIsFlepPluginName(plugin_string)) {
							// Lara's mesh swaps, the electricity on her, the headlight (log 1311).
							uint32_t record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
							uint16_t record_words[16];
							uint32_t record_word_count = 0;
							uint32_t probe_offset = offset;
							while (probe_offset < record_end && record_word_count < 16) {
								record_words[record_word_count++] = NG_READ_16(gfScriptFile, probe_offset);
							}
							captured = NGFlepRegisterParameters(current_level, plugin_string, param_category, record_words, record_word_count);
						}

						if (!captured) {
							if (plugin_string && plugin_id < MAX_NG_PLUGINS && !ng_plugins[plugin_id].dll_present) {
								// Not loaded: TRNG skips the record (0x1006fa25..0x1006fa40).
								NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Plugin (%s) is not loaded - its parameters are ignored, as in the original (level %u)", plugin_string, current_level);
							} else if (plugin_string) {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin (%s) parameters are not currently supported (level %u)", plugin_string, current_level);
							} else {
								NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin (%u) parameters are not currently supported (level %u)", plugin_id, current_level);
							}
						}
					}

					// Skip to the end
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				}
				break;
			}
			case 0x1c: {
				// Turbo= Flags (TRB_), FPStoKeep. TRB_SELECTIVE_VIEW (1), TRB_HIGH_PRIORITY
				// (2) and TRB_OPTIMIZE_SORTING (8) are speed tricks for the 2000s D3D
				// renderer with no visible effect - nothing to do here. Only
				// TRB_ASYNC_FRAMES (4) and TRB_ADAPTIVE_FARVIEW (0x10, which shrinks the
				// far view to hold FPStoKeep) change what the player sees; no installed
				// game sets either (2026-10-19).
				uint16_t turbo_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t fps_to_keep = NG_READ_16(gfScriptFile, offset);
				if (turbo_flags != 0xffff && (turbo_flags & (0x04 | 0x10)))
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Turbo flags 0x%04x (ASYNC_FRAMES/ADAPTIVE_FARVIEW, FPStoKeep %u) are not implemented (level %u)",
					      turbo_flags, fps_to_keep, current_level);
				else
					NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: Turbo flags 0x%04x are performance-only - nothing to do (level %u)", turbo_flags, current_level);
				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x1d: {
				// WindowTitle= <standard string id>: the caption of the game
				// window (TR Requiem: "Tomb Raider - Requiem by Vinraider").
				// Per level, like every other [Level] command; applied by
				// NGApplyWindowTitle from NGLevelSetup.
				uint16_t title_string_id = NG_READ_16(gfScriptFile, offset);
				if (current_level < MAX_NG_LEVELS) {
					ng_window_title_string_id[current_level] = title_string_id;
				}
				NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: WindowTitle string %u (level %u)", title_string_id, current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x1e: {
				// TestPosition (WIP)
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				if (id >= MAX_NG_TEST_POSITIONS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Test position id (%u) is not valid! (level %u)", id, current_level);
				} else {

					tables->level_test_position_table[tables->level_test_position_count].record_id = id;

					tables->level_test_position_table[tables->level_test_position_count].record.flags = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.moveable_slot = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.x_distance_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.x_distance_max = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.y_distance_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.y_distance_max = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.z_distance_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.z_distance_max = NG_READ_16(gfScriptFile, offset);

					tables->level_test_position_table[tables->level_test_position_count].record.h_orient_diff_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.h_orient_diff_max = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.v_orient_diff_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.v_orient_diff_max = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.r_orient_diff_min = NG_READ_16(gfScriptFile, offset);
					tables->level_test_position_table[tables->level_test_position_count].record.r_orient_diff_max = NG_READ_16(gfScriptFile, offset);

					tables->level_test_position_count++;
				}
				break;
			}
			case 0x1f: {
				// LogItem
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: LogItem is not implemented (level %u)", current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x20: {
				// WindowsFont
				uint16_t id = NG_READ_16(gfScriptFile, offset);
				uint16_t window_font_name = NG_READ_16(gfScriptFile, offset);
				uint16_t windows_font_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t size_font = NG_READ_16(gfScriptFile, offset);
				uint16_t color_rgb_id = NG_READ_16(gfScriptFile, offset);
				uint16_t shadow_color_rgb_id = NG_READ_16(gfScriptFile, offset);

				if (id >= MAX_NG_WINDOWS_FONTS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: WindowsFont id (%u) is not valid! (level %u)", id, current_level);
				} else if (tables->level_windows_font_count >= MAX_NG_WINDOWS_FONTS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many WindowsFont records (%d) - id %u dropped (level %u)", MAX_NG_WINDOWS_FONTS, id, current_level);
				} else {
					tables->level_windows_font_table[tables->level_windows_font_count].record_id = id;
					tables->level_windows_font_table[tables->level_windows_font_count].record.window_font_name = window_font_name;
					tables->level_windows_font_table[tables->level_windows_font_count].record.windows_font_flags = windows_font_flags;
					tables->level_windows_font_table[tables->level_windows_font_count].record.size_font = size_font;
					tables->level_windows_font_table[tables->level_windows_font_count].record.color_rgb_id = color_rgb_id;
					tables->level_windows_font_table[tables->level_windows_font_count].record.shadow_color_rgb_id = shadow_color_rgb_id;
					tables->level_windows_font_table[tables->level_windows_font_count].record.text_rgb = color_rgb_id == 0xffff
					    ? 0x00ffffff : NGScriptColorRGB(tables, color_rgb_id, 0x00ffffff, "WindowsFont", current_level);
					tables->level_windows_font_table[tables->level_windows_font_count].record.shadow_rgb = shadow_color_rgb_id == 0xffff
					    ? 0x00000000 : NGScriptColorRGB(tables, shadow_color_rgb_id, 0x00000000, "WindowsFont (shadow)", current_level);

					tables->level_windows_font_count++;
				}
				break;
			}
			case 0x21: {
				// Diary= IdDiary, SlotDiaryItem, LaraDiaryFlags (LDF_),
				//        BackGroundImageId, DefaultPageLayout (PL_), FirstString,
				//        TitleWFontId, CommonTextWFontId
				uint16_t diary_id = NG_READ_16(gfScriptFile, offset);
				uint16_t item_slot = NG_READ_16(gfScriptFile, offset);
				uint16_t diary_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t background_image = NG_READ_16(gfScriptFile, offset);
				uint16_t page_layout = NG_READ_16(gfScriptFile, offset);
				uint16_t first_string = NG_READ_16(gfScriptFile, offset);
				uint16_t title_font_id = NG_READ_16(gfScriptFile, offset);
				uint16_t text_font_id = NG_READ_16(gfScriptFile, offset);

				NGSetDiary(current_level, diary_id, item_slot, diary_flags, background_image,
				           page_layout, first_string, title_font_id, text_font_id);

				break;
			}
			case 0x22: {
				// Image=IdImageCommand, IdImageFile, ImageFlags, EffectTime,
				// AudioTrack, XPosition, YPosition, SizeX, SizeY
				uint16_t image_command_id = NG_READ_16(gfScriptFile, offset);
				uint16_t image_file = NG_READ_16(gfScriptFile, offset);
				uint16_t image_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t effect_time = NG_READ_16(gfScriptFile, offset);
				uint16_t audio_track = NG_READ_16(gfScriptFile, offset);
				uint16_t x_position = NG_READ_16(gfScriptFile, offset);
				uint16_t y_position = NG_READ_16(gfScriptFile, offset);
				uint16_t size_x = NG_READ_16(gfScriptFile, offset);
				uint16_t size_y = NG_READ_16(gfScriptFile, offset);

				// IGNORE is no flags, as in TRNG (1.3.0.7 0x10073b9d; log 1216).
				// Stored raw it was every flag: Cleopatra's three inventory pictures have it.
				if (image_flags == 0xffff)
					image_flags = 0;

				NGSetImageCommand(current_level, image_command_id, image_file, image_flags,
				                  x_position, y_position, size_x, size_y, audio_track, effect_time);

				break;
			}
			case 0x23: {
				// SavegamePanel= SavegamePanelFlags (SPF_), BackGroundImageId,
				// NumberOfSave, NumberOfVisibleSave, SavegamePanelLayout (SPL_),
				// InfoFormatString, IdListWindowsFont, IdInfoWindowsFont,
				// IdTitleWindowsFont
				uint16_t panel_flags = NG_READ_16(gfScriptFile, offset);
				uint16_t background_image = NG_READ_16(gfScriptFile, offset);
				uint16_t number_of_saves = NG_READ_16(gfScriptFile, offset);
				uint16_t number_of_visible_saves = NG_READ_16(gfScriptFile, offset);
				uint16_t panel_layout = NG_READ_16(gfScriptFile, offset);
				uint16_t info_format_string = NG_READ_16(gfScriptFile, offset);
				uint16_t list_font_id = NG_READ_16(gfScriptFile, offset);
				uint16_t info_font_id = NG_READ_16(gfScriptFile, offset);
				uint16_t title_font_id = NG_READ_16(gfScriptFile, offset);

				NGSetSavegamePanel(current_level, panel_flags, background_image,
				                   number_of_saves, number_of_visible_saves, panel_layout,
				                   info_format_string, list_font_id, info_font_id,
				                   title_font_id);

				break;
			}
			case 0x24: {
				// DiagnosticType
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: DiagnosticType is not implemented (level %u)", current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x25: {
				// Switch= SwitchId, VariablePlaceFolder, SWT_ flags, TriggerGroup ids
				// (trng_triggergroup.cpp, NGSwitchRegister; flipeffect 289, log 1189).
				{
					std::vector<uint16_t> sw_words;
					uint32_t sw_off = offset;
					for (int32_t i = 0; i < (int32_t)current_data_block_size_wide; i++) {
						// NG_READ_16 is two statements (read, then advance): braces required.
						uint16_t w = NG_READ_16(gfScriptFile, sw_off);
						sw_words.push_back(w);
					}
					NGSwitchRegister(current_level, sw_words.data(), (int32_t)sw_words.size());
				}

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x26: {
				// CombineItems= FirstItem, SecondItem, FinalItem (object slots).
				// These three words were read and DROPPED here - not even
				// logged as unimplemented - so Mists of Avalon's "Carved Pieces
				// of Wood + Broken Golden Cross -> Fixed Golden Cross" never
				// existed and the ring offered no COMBINE for either item.
				uint16_t first_item = NG_READ_16(gfScriptFile, offset);
				uint16_t second_item = NG_READ_16(gfScriptFile, offset);
				uint16_t final_item = NG_READ_16(gfScriptFile, offset);
				NGAddCombineItems(current_level, (int16_t)first_item, (int16_t)second_item, (int16_t)final_item);
				NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: CombineItems %u + %u -> %u (level %u)",
				      first_item, second_item, final_item, current_level);
				break;
			}
			case 0x27: {
				// StandBy= IdStandBy, TSB_, WaitTime, FSB_, Text, NumTexts,
				// AudioTrack, VAngle, RotateSpeed, Distance, TGBegin, TGEnd
				// (trng_standby.cpp, log 685).
				if (current_data_block_size_wide >= 12) {
					uint16_t sb_words[12];
					uint32_t sb_off = offset;
					for (int32_t i = 0; i < 12; i++) {
						// NG_READ_16 is two statements (read, then advance): braces required.
						sb_words[i] = NG_READ_16(gfScriptFile, sb_off);
					}
					NGStandbyRegister(current_level, sb_words);
				} else {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: StandBy= with %u words (level %u)", (uint32_t)current_data_block_size_wide, current_level);
				}

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x28: {
				// AnimationSlot= Slot, ActionType, then the fields of Animation= (trng_animation.cpp, log 1209)
				const int16_t slot = (int16_t)NG_READ_16(gfScriptFile, offset);
				const int16_t action_type = (int16_t)NG_READ_16(gfScriptFile, offset);
				static NG_ANIMATION animation;
				memset(&animation, 0, sizeof(animation));
				NGReadAnimationRecord(gfScriptFile, offset, command_block_end_position, &animation);
				NGAnimationSlotAdd(current_level, slot, action_type, animation);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x29: {
				// DefaultWindowsFont= (trng_default_font.h, log 1324)
				uint16_t words[16];
				uint32_t count = 0;
				for (int32_t i = 0; i < current_data_block_size_wide; i++) {
					const uint16_t word = NG_READ_16(gfScriptFile, offset);
					if (count < 16)
						words[count++] = word;
				}
				// The last record of an id wins, among those above this command.
				const NG_WINDOWS_FONT *font = nullptr;
				for (int32_t i = 0; count && i < (int32_t)tables->level_windows_font_count; i++) {
					if (tables->level_windows_font_table[i].record_id == words[0])
						font = &tables->level_windows_font_table[i].record;
				}
				NGRegisterDefaultWindowsFont((int32_t)current_level, words, count, font);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x2a: {
				// Demo= (trng_demo.cpp, log 1236)
				uint16_t words[256];
				uint32_t count = 0;
				while (offset < command_block_end_position && count < 256)
					words[count++] = NG_READ_16(gfScriptFile, offset);
				NGRegisterDemoScript(current_level, words, count);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x2b: {
				// Plugin
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin is not implemented! (level %u)", current_level);

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x2c: {
				// LaraStartPos= (log 942). TRNG (kit DLL da4285a5, case 0x100735a7) keeps ONE record
				// for the level being loaded - TestPresent 0x101d75d4 (cleared on each level load at
				// 0x1006cb72), the first word at 0x101d75d5, the second at 0x101d75d7; a later record
				// replaces an earlier one. Its finder (0x1003ba16) takes the SECOND word as the OCB
				// and the FIRST as the room. Applied by NGLaraStartPosApply() from InitialiseLara.
				if (current_data_block_size_wide >= 2) {
					const int16_t room = NG_READ_16(gfScriptFile, offset);
					const int16_t ocb = NG_READ_16(gfScriptFile, offset);
					if (current_level < MAX_NG_LEVELS) {
						ng_lara_start_pos[current_level].present = true;
						ng_lara_start_pos[current_level].room = room;
						ng_lara_start_pos[current_level].ocb = ocb;
					}
					NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: LaraStartPos room %d, OCB %d (level %u)", room, ocb, current_level);
				}

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x2d: {
				// StaticMIP= StaticSlot, Dist1, MipSlot1, Dist2, MipSlot2 —
				// per-static distance LOD (semantics in trng_script_parser.h;
				// consumed by NGStaticMipEffectiveSlot from the static draw).
				// 0xffff is NGLE's IGNORE: normalise to -1 at parse.
				int16_t w[5] = { -1, -1, -1, -1, -1 };
				for (int32_t s = 0; s < 5 && offset + sizeof(int16_t) <= command_block_end_position; s++) {
					uint16_t v = NG_READ_16(gfScriptFile, offset);
					if (v != 0xffff) {
						w[s] = (int16_t)v;
					}
				}
				if (w[0] >= 0) {
					NGAddStaticMip(current_level, w[0], w[1], w[2], w[3], w[4]);
					if (T4P_GETENV("T4P_DEBUG_STATICMIP")) {
						fprintf(stderr, "STATICMIP: level=%u static=%d dist1=%d mip1=%d dist2=%d mip2=%d\n",
						        current_level, w[0], w[1], w[2], w[3], w[4]);
					}
				}

				// Skip to the end
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0x2e: {
				// TriggerGroupWord
				uint16_t id = NG_READ_16(gfScriptFile, offset);

				if (NGDumpTriggerGroups()) {
						NGLog(NG_LOG_TYPE_PRINT, "Triggergroup %u: (level %u)", id, current_level);
					}

				// The id only has to be storable in the id -> slot map, and every u16
				// is; what is actually finite is the pool. These were one check
				// against one constant, which dropped ids 1000-2004 outright on
				// three installed levels.
				static_assert(MAX_NG_TRIGGER_GROUP_ID > UINT16_MAX,
					"TriggerGroup ids are u16, so the id -> slot map must span the whole range");
				
				if (tables->level_trigger_group_count >= MAX_NG_TRIGGER_GROUPS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: too many TriggerGroups, dropping id %u (level %u)", id, current_level);
				} else {
					tables->level_trigger_group_table[tables->level_trigger_group_count].record_id = id;

					uint8_t data_index = 0;
					// As the 6-word form above: (words left) / 3 records, no terminator (log 802).
					const size_t tgw_block_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
					size_t tgw_records_left = (tgw_block_end - offset) / (3 * sizeof(int16_t));
					while (tgw_records_left-- > 0) {
						uint16_t first_field = NG_READ_16(gfScriptFile, offset);
						uint16_t second_field = NG_READ_16(gfScriptFile, offset);
						uint16_t third_field = NG_READ_16(gfScriptFile, offset);

						if (NGDumpTriggerGroups()) {
								NGLog(NG_LOG_TYPE_PRINT, "0x%04x, 0x%04x, 0x%04x", first_field, second_field, third_field);
							}

						if (const char* dbg_tg_id = T4P_GETENV("T4P_DEBUG_TRIGGER_GROUP_UPPER_TRACE")) {
							if (!strcmp(dbg_tg_id, "all") || (uint16_t)atoi(dbg_tg_id) == id) {
								fprintf(stderr, "TG_WORD_TRACE: id=%u data_index=%u first_field=%#06x second_field=%#06x third_field=%#06x offset_before=%zu offset_after=%zu\n",
								        id, data_index, first_field, second_field, third_field, offset - 6, offset);
								fflush(stderr);
							}
						}

						tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].plugin_id = 0;
						tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].flags = first_field;
						tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].object = second_field;
						tables->level_trigger_group_table[tables->level_trigger_group_count].record.data[data_index].timer = third_field;

						data_index++;
						// `>=`, as the two 6-word forms above have it. This one read `>`,
						// which a uint8_t can never satisfy against 0xff: a group of 256
						// steps would have written past data[] and wrapped the index
						// (found on the way in log 937; the longest installed group of
						// this form has 64 steps).
						if (data_index >= NG_TRIGGER_GROUP_DATA_SIZE) {
							NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: TriggerGroup size overflow! (level %u)", current_level);
							return 0;
						}

						tables->level_trigger_group_table[tables->level_trigger_group_count].record.data_size = data_index;
					}
					offset = tgw_block_end;
					NGRepairMistsOfAvalonArcadeSteps(&tables->level_trigger_group_table[tables->level_trigger_group_count].record, id, current_level);
					tables->level_trigger_group_count++;
				}
				// A dropped group is skipped whole, as in the two forms of block 0x15 (log 1144).
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				break;
			}
			case 0xc9: {
				// Level flags
				uint16_t flags = NG_READ_16(gfScriptFile, offset);

#define UPDATE_LEVEL_INFO_WITH_FLAGS \
MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(current_level); \
if (flags & 0x04) \
misc_info->override_fog_mode = T4P_FOG_FORCE_VOLUMETRIC; \
if (flags & 0x08) \
misc_info->override_fog_mode = T4P_FOG_FORCE_DISTANT; \
if (flags & 0x80) \
misc_info->preserve_inventory = true; \
if (current_level >= 0 && current_level < MAX_NG_LEVELS) \
ng_level_cutscene_flag[current_level] = (flags & 0x40) != 0;

				// Bit 0x80 is fngl_PreserveInventory (Tomb_NextGeneration.h):
				// TRNG's hook in sgInitialiseHub (1.2.2.6: 0x100995e2, `test
				// word [level_flags], 0x80`) skips the exe's item-clearing block
				// 0x459524..0x459571 when it is set. Coyote Creek 2 sets it on
				// its two ResetHUB levels (4 and 7) - without it the Alien Ores
				// collected across the game vanished on the way into The Golden
				// City (log 624). Logged so a dropped bit is never silent again.
				// 0x40 is CutScene=ENABLED (NGCutsceneLevelStart, log 1244).
				if (flags & ~0xcc) {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: LevelFlags %#x carries bits outside 0xcc (fog modes, CutScene, PreserveInventory) - ignored (level %u)", (uint32_t)flags, current_level);
				}
				// Applied to the section it is written in, [Title] included: TRNG
				// stores this word for the level being loaded only (the first
				// case of its reader, 0x1006dcc0). There used to be a "for every
				// level" loop here for [Title]; its body named current_level, so
				// it set level 0 sixty-four times - the right result, by accident.
				UPDATE_LEVEL_INFO_WITH_FLAGS

				break;
			}
			default: {
				offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
				command_blocks_failed++;

				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Unimplemented NG level data block type: %u! (level %u)", block_type, current_level);
				break;
			}
		}
		if (offset != command_block_end_position) {
			intmax_t size_difference = offset - command_block_end_position;
			NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Level command block size mismatch for command %u! (level %u), off by %i", block_type, current_level, (int32_t)size_difference);
		}
		offset = command_block_end_position;
	}

	return offset;
}

void NGAllocateLevelRecordTablesContent(NG_LEVEL_RECORD_TABLES *tables) {
	tables->level_global_trigger_count = 0;
	tables->level_trigger_group_count = 0;
	tables->level_organizer_count = 0;
	tables->level_item_group_count = 0;
	tables->level_animation_count = 0;
	tables->level_multi_env_condition_count = 0;
	tables->level_test_position_count = 0;
	tables->level_elevator_count = 0;

	// Params
	tables->level_move_item_count = 0;
	tables->level_rotate_item_count = 0;
	tables->level_big_number_count = 0;
	tables->level_lightning_count = 0;
	tables->level_print_text_count = 0;
	tables->level_add_effect_count = 0;
	tables->level_color_rgb_count = 0;
	tables->level_windows_font_count = 0;

	tables->level_global_triggers_table = (NG_GLOBAL_TRIGGER_RECORD*)SYSTEM_MALLOC(sizeof(NG_GLOBAL_TRIGGER_RECORD) * MAX_NG_GLOBAL_TRIGGERS);
	tables->level_trigger_group_table = (NG_TRIGGER_GROUP_RECORD*)SYSTEM_MALLOC(sizeof(NG_TRIGGER_GROUP_RECORD) * MAX_NG_TRIGGER_GROUPS);
	tables->level_organizer_table = (NG_ORGANIZER_RECORD*)SYSTEM_MALLOC(sizeof(NG_ORGANIZER_RECORD) * MAX_NG_ORGANIZERS);
	tables->level_item_group_table = (NG_ITEM_GROUP_RECORD*)SYSTEM_MALLOC(sizeof(NG_ITEM_GROUP_RECORD) * MAX_NG_ITEM_GROUPS);
	tables->level_animation_table = (NG_ANIMATION_RECORD*)SYSTEM_MALLOC(sizeof(NG_ANIMATION_RECORD) * MAX_NG_ANIMATIONS);
	tables->level_multi_env_condition_table = (NG_MULTI_ENV_CONDITION_RECORD*)SYSTEM_MALLOC(sizeof(NG_MULTI_ENV_CONDITION_RECORD) * MAX_NG_MULTI_ENV_CONDITIONS);
	tables->level_test_position_table = (NG_TEST_POSITION_RECORD*)SYSTEM_MALLOC(sizeof(NG_TEST_POSITION_RECORD) * MAX_NG_TEST_POSITIONS);
	tables->level_elevator_table = (NG_ELEVATOR_RECORD*)SYSTEM_MALLOC(sizeof(NG_ELEVATOR_RECORD) * MAX_NG_ELEVATORS);

	// Params
	tables->level_move_item_table = (NG_MOVE_ITEM_RECORD*)SYSTEM_MALLOC(sizeof(NG_MOVE_ITEM_RECORD) * MAX_NG_MOVE_ITEMS);
	tables->level_rotate_item_table = (NG_ROTATE_ITEM_RECORD*)SYSTEM_MALLOC(sizeof(NG_ROTATE_ITEM_RECORD) * MAX_NG_ROTATE_ITEMS);
	tables->level_color_item_table = (NG_COLOR_ITEM_RECORD*)SYSTEM_MALLOC(sizeof(NG_COLOR_ITEM_RECORD) * MAX_NG_COLOR_ITEMS);
	tables->level_big_number_table = (NG_BIG_NUMBER_RECORD*)SYSTEM_MALLOC(sizeof(NG_BIG_NUMBER_RECORD) * MAX_NG_BIG_NUMBERS);
	tables->level_lightning_table = (NG_LIGHTNING_RECORD*)SYSTEM_MALLOC(sizeof(NG_LIGHTNING_RECORD) * MAX_NG_LIGHTNINGS);
	tables->level_print_text_table = (NG_PRINT_TEXT_RECORD*)SYSTEM_MALLOC(sizeof(NG_PRINT_TEXT_RECORD) * MAX_NG_PRINT_TEXTS);
	tables->level_add_effect_table = (NG_ADD_EFFECT_RECORD*)SYSTEM_MALLOC(sizeof(NG_ADD_EFFECT_RECORD) * MAX_NG_ADD_EFFECTS);
	tables->level_color_rgb_table = (NG_COLOR_RGB_RECORD*)SYSTEM_MALLOC(sizeof(NG_COLOR_RGB_RECORD) * MAX_NG_COLOR_RGB);
	tables->level_windows_font_table = (NG_WINDOWS_FONT_RECORD*)SYSTEM_MALLOC(sizeof(NG_WINDOWS_FONT_RECORD) * MAX_NG_WINDOWS_FONTS);
}

void NGFreeLevelRecordTablesContent(NG_LEVEL_RECORD_TABLES *tables) {
	SYSTEM_FREE(tables->level_global_triggers_table);
	SYSTEM_FREE(tables->level_trigger_group_table);
	SYSTEM_FREE(tables->level_organizer_table);
	SYSTEM_FREE(tables->level_item_group_table);
	SYSTEM_FREE(tables->level_animation_table);
	SYSTEM_FREE(tables->level_multi_env_condition_table);
	SYSTEM_FREE(tables->level_test_position_table);
	SYSTEM_FREE(tables->level_elevator_table);

	// Params
	SYSTEM_FREE(tables->level_move_item_table);
	SYSTEM_FREE(tables->level_rotate_item_table);
	SYSTEM_FREE(tables->level_color_item_table);
	SYSTEM_FREE(tables->level_big_number_table);
	SYSTEM_FREE(tables->level_lightning_table);
	SYSTEM_FREE(tables->level_print_text_table);
	SYSTEM_FREE(tables->level_add_effect_table);
	SYSTEM_FREE(tables->level_color_rgb_table);
	SYSTEM_FREE(tables->level_windows_font_table);
}

// Customize=CUST_SFX (log 789). TRNG keeps one sound number per TS_ type in
// the level's customize block (+0xEBC + 2 * (type - 1); the defaults are the
// twenty `mov word [..], imm` at 0x100bb024 of 1.3.0.7) and a feature plays
// "its" sound through that table. A record is per level, as every Customize.
int16_t ng_cust_sfx[MAX_NG_LEVELS][NG_TS_COUNT];
uint32_t ng_cust_sfx_set[MAX_NG_LEVELS];

// Customize=CUST_KEEP_LARA_HP (log 799). In TRNG 1.3.0.7 the frame routine
// (0x1005fc80) stores Lara's hit points in the level's customize block, the
// level reader (0x1006cc57) keeps the block's record of the level being LEFT,
// and the hook after tomb4's `lara_item->hit_points = 1000` (0x100da053 ->
// 0x100afea7) writes the stored value back when the level left named the new
// one or KLH_ALL_LEVELS. Never for level 0, so a target of 0 does nothing; nor does a missing one (-1).
// The same routine is in 1.2.2.x (Coyote Creek 2's DLL: 0x100a77b7 -> 0x10083480).
// Customize=CUST_ROLLING_BOAT (log 801). TRNG's frame routine (0x1005ef03 of
// 1.3.0.7, 0x1004bd22 of Coyote Creek 2's build) rocks every item of the
// record's slot that Lara is not riding: x_rot by PitchingSpeed between
// -/+0x400, z_rot by SwingingSpeed between -/+0x800 (FRB_ LOW halves a range,
// HIGH doubles it), turning round at a limit and playing the sound there. A
// KAYAK rocks only while the room 256 below its origin is water. Without
// FRB_ALLOW_DRIFT the item is held at the x / z it had when first seen.
// With it (log 842) the item is not held, and one that is neither boat (465,
// 467 - those are left to their own control) DRIFTS: every 47..78 frames a
// new step of a few units a frame along x and z is drawn (0x1005ebe9) - its
// range comes from bits of the two rocking speeds as they stand, which is the
// manual's "changing the speeds changes the direction" - and kept only when
// there is water a sector ahead and a sector to each side of that; four
// draws, then the item rests for the period.
int8_t ng_still_slot_override[MAX_NG_LEVELS][NG_STILL_SLOTS];
NG_ROLL_BOAT_SCRIPT ng_roll_boat_script[MAX_NG_LEVELS][NG_ROLL_BOAT_SCRIPT_MAX];
uint8_t ng_roll_boat_script_count[MAX_NG_LEVELS];
NG_CUST_DARTS ng_cust_darts[MAX_NG_LEVELS][NG_CUST_DARTS_MAX];
uint8_t ng_cust_darts_count[MAX_NG_LEVELS];

struct NGRollBoat {
	int16_t item, speed_pitch, speed_swing, sound;
	uint16_t flags;
	int32_t old_x, old_z;
	uint8_t drift_count;
	int8_t drift_x, drift_z;
};
static NGRollBoat ng_roll_boats[80];   // TRNG's MAX_ROLL_BOATS
static int32_t ng_roll_boat_count;
static bool ng_level_items_checked;

void NGCustLevelItemsReset() {
	ng_level_items_checked = false;
	ng_roll_boat_count = 0;
}

// Once per level start, when the items exist: the list of rocking boats
// (TRNG 0x100b3970), and a word about a dart emitter that asks for a
// CUST_DARTS record.
static void NGCustLevelItemsCheck() {
	ng_level_items_checked = true;
	ng_roll_boat_count = 0;
	const int32_t level = gfCurrentLevel;
	if (!ng_script_is_trng || level < 0 || level >= MAX_NG_LEVELS)
		return;
	for (uint32_t s = 0; s < ng_roll_boat_script_count[level]; s++) {
		const NG_ROLL_BOAT_SCRIPT &r = ng_roll_boat_script[level][s];
		for (int32_t i = 0; i < level_items && ng_roll_boat_count < 80; i++) {
			if ((uint16_t)items[i].object_number != r.slot)
				continue;
			NGRollBoat &b = ng_roll_boats[ng_roll_boat_count++];
			b = { (int16_t)i, r.speed_pitch, r.speed_swing, r.sound, r.flags, 0, 0, 0, 0, 0 };
			if (const char *force = T4P_GETENV("T4P_DEBUG_ROLL_BOAT_FLAGS"))   // e.g. 16 = FRB_ALLOW_DRIFT
				b.flags |= (uint16_t)atoi(force);
			if (T4P_GETENV("T4P_DEBUG_ROLL_BOAT"))
				fprintf(stderr, "ROLL_BOAT: item %d slot %d flags %#x swing %d pitch %d sound %d\n", i, r.slot, r.flags, r.speed_swing, r.speed_pitch, r.sound);
		}
	}
	NGCustDartsLevelStart(level);
}

static bool NGRollStep(int16_t *angle, int16_t *speed, int32_t limit) {
	*angle = (int16_t)(*angle + *speed);
	bool turned = false;
	if (*angle <= -limit) {
		*speed = (int16_t)-*speed;
		*angle = (int16_t)-limit;
		turned = true;
	}
	if (*angle >= limit) {
		*speed = (int16_t)-*speed;
		*angle = (int16_t)limit;
		turned = true;
	}
	return turned;
}

// 0x1005eb55: water over a floor that lies at or below y.
static bool NGDriftWaterAt(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
	if (room_number == -1)
		return false;
	const int32_t h = GetHeight(floor, x, y, z);
	if (h == NO_HEIGHT || h < y)
		return false;
	return GetWaterHeight(x, y, z, room_number) != NO_HEIGHT;
}

// 0x1005ebe9: draw the next drift step.
static void NGDriftChoose(ITEM_INFO *item, NGRollBoat &b) {
	b.drift_count = (uint8_t)((GetRandomControl() & 0x1F) + 0x2F);
	bool ok = false;
	for (int32_t tries = 4; tries > 0 && !ok; tries--) {
		int32_t base = 2, mask = 3;
		const int32_t pitch = b.speed_pitch, swing = b.speed_swing;
		if (pitch > 0) {
			base = 3;
			mask = 5;
		}
		if (swing & 3) {
			base--;
			mask--;
		}
		if (pitch & 0x10) {
			base++;
			mask++;
		}
		if (swing & 8)
			base--;
		if (pitch & 8)
			mask--;
		b.drift_x = (int8_t)(base - (GetRandomControl() & mask));
		b.drift_z = (int8_t)(base - (GetRandomControl() & mask));
		// A sector ahead in the step's direction (0x1005731f with 0x400).
		const int16_t angle = (int16_t)(mGetAngle(item->pos.x_pos, item->pos.z_pos, item->pos.x_pos + (b.drift_x << 8),
		                                          item->pos.z_pos + (b.drift_z << 8)) + 0x4000);
		const int32_t x = item->pos.x_pos + (phd_sin(angle) >> 4);
		const int32_t z = item->pos.z_pos + (phd_cos(angle) >> 4);
		const int32_t y = item->pos.y_pos + 0x100;
		int16_t room_number = item->room_number;
		GetFloor(x, y, z, &room_number);
		ok = room_number != -1 && NGDriftWaterAt(x, y, z, room_number) && NGDriftWaterAt(x + 0x400, y, z, room_number) &&
		     NGDriftWaterAt(x - 0x400, y, z, room_number) && NGDriftWaterAt(x, y, z + 0x400, room_number) &&
		     NGDriftWaterAt(x, y, z - 0x400, room_number);
	}
	if (!ok)
		b.drift_x = b.drift_z = 0;
	if (T4P_GETENV("T4P_DEBUG_ROLL_BOAT"))
		fprintf(stderr, "ROLL_BOAT: gc=%u item %d drift step (%d,%d) for %d frames at (%d,%d)\n", (uint32_t)GlobalCounter, b.item,
		        b.drift_x, b.drift_z, b.drift_count, item->pos.x_pos, item->pos.z_pos);
}

void NGRollBoatsFrame() {
	if (!ng_level_items_checked)
		NGCustLevelItemsCheck();
	for (int32_t n = 0; n < ng_roll_boat_count; n++) {
		NGRollBoat &b = ng_roll_boats[n];
		ITEM_INFO *item = &items[b.item];
		if (lara.vehicle == b.item) {
			b.old_x = b.old_z = 0;
			continue;
		}
		if (item->object_number == KAYAK) {
			int16_t room_number = item->room_number;
			GetFloor(item->pos.x_pos, item->pos.y_pos + 256, item->pos.z_pos, &room_number);
			b.old_x = b.old_z = 0;
			if (!(room[room_number].flags & ROOM_UNDERWATER)) {
				if (T4P_GETENV("T4P_DEBUG_ROLL_BOAT") && (GlobalCounter & 31) == 0)
					fprintf(stderr, "ROLL_BOAT: gc=%u item %d not on water (room %d)\n", (uint32_t)GlobalCounter, b.item, room_number);
				continue;
			}
		}
		if (T4P_GETENV("T4P_DEBUG_ROLL_BOAT") && (GlobalCounter & 7) == 0)
			fprintf(stderr, "ROLL_BOAT: gc=%u item %d x_rot %d z_rot %d\n", (uint32_t)GlobalCounter, b.item, item->pos.x_rot, item->pos.z_rot);
		if (b.flags & 0x10) {
			// 0x1005efc0. The two boats drift by their own control, if at all.
			if (item->object_number != 465 && item->object_number != 467) {
				if (!b.drift_count)
					NGDriftChoose(item, b);
				else {
					item->pos.x_pos += b.drift_x;
					item->pos.z_pos += b.drift_z;
					NGRehomeItem(b.item, 0);      // 0x10082a15
					b.drift_count--;
				}
			}
		} else {
			if (!b.old_x) {
				b.old_x = item->pos.x_pos;
				b.old_z = item->pos.z_pos;
			} else {
				item->pos.x_pos = b.old_x;
				item->pos.z_pos = b.old_z;
			}
		}
		bool sound = false;
		if (b.speed_pitch) {
			int32_t limit = 0x400;
			if (b.flags & 4) limit >>= 1;
			if (b.flags & 8) limit <<= 1;
			if (NGRollStep(&item->pos.x_rot, &b.speed_pitch, limit))
				sound = true;
		}
		if (b.speed_swing) {
			int32_t limit = 0x800;
			if (b.flags & 1) limit >>= 1;
			if (b.flags & 2) limit <<= 1;
			if (NGRollStep(&item->pos.z_rot, &b.speed_swing, limit) && !b.speed_pitch)
				sound = true;
		}
		if (sound && b.sound != -1)
			SoundEffect(b.sound, &item->pos, 0);
	}
}

// Customize=CUST_SLOT_FLAGS (log 802). Flag 1: an item of that slot does not
// stop a pushable - TRNG's patches 0x35 / 0x36 on the two block tests ask
// 0x100d0e67 about the FIRST collided item and discard the whole collision
// when its slot has the bit.
uint16_t ng_slot_flags[MAX_NG_LEVELS][NG_SLOT_FLAGS_MAX][2];
uint16_t ng_slot_flags_count[MAX_NG_LEVELS];

bool NGSlotFlagNoPushableBlock(int32_t slot) {
	if (!ng_script_is_trng || gfCurrentLevel >= MAX_NG_LEVELS)
		return false;
	for (uint32_t i = 0; i < ng_slot_flags_count[gfCurrentLevel]; i++) {
		if (ng_slot_flags[gfCurrentLevel][i][0] == (uint16_t)slot && (ng_slot_flags[gfCurrentLevel][i][1] & 1))
			return true;
	}
	return false;
}

int16_t ng_rb_push[MAX_NG_LEVELS][NG_RB_PUSH_FIELDS];

int32_t NGStillSlotOverride(int32_t slot) {
	if (gfCurrentLevel >= MAX_NG_LEVELS || slot < 0 || slot >= NG_STILL_SLOTS)
		return 0;
	return ng_still_slot_override[gfCurrentLevel][slot];
}

// Customize=CUST_ROLLINGBALL_PUSHING: field 0 Distance, 1 PushAnim, 2 FailedAnim,
// 3 FrameOfMoving, 4 FrameOfActivation, 5 FramesOfInvulnerability, 6 Speed.
int32_t NGCustRollingBallPush(int32_t field, int32_t fallback) {
	if (gfCurrentLevel < MAX_NG_LEVELS && field >= 0 && field < NG_RB_PUSH_FIELDS && ng_rb_push[gfCurrentLevel][field] != -1)
		return (uint16_t)ng_rb_push[gfCurrentLevel][field];
	return fallback;
}

// Customize=CUST_DISABLE_MISSING_SOUNDS (log 802): for a game that gave sound
// slots 37 and 62 to something else. TRNG then leaves out the two places where
// tomb4 itself plays them - the bubbles' sound (hook 0x100d557e on LaraBubbles)
// and sound 62 from an animation command while Lara plays animation 135, the
// pickup (numeric patch 23, 0x100d41eb).
bool ng_disable_missing_sounds[MAX_NG_LEVELS];

bool NGDisableMissingSounds() {
	return ng_script_is_trng && gfCurrentLevel < MAX_NG_LEVELS && ng_disable_missing_sounds[gfCurrentLevel];
}

bool ng_disable_push_away[MAX_NG_LEVELS];
int16_t ng_cust_rain[MAX_NG_LEVELS][NG_CUST_RAIN_WORDS];
bool ng_cust_rain_set[MAX_NG_LEVELS];

const int16_t *NGCustRain(int32_t level) {
	return level >= 0 && level < MAX_NG_LEVELS && ng_cust_rain_set[level] ? ng_cust_rain[level] : nullptr;
}

// TRNG's InitialiseLara hook (kit DLL 0x100da045, the one that replaces tomb4's
// `mov word [esi+22h], 3E8h`, log 799) calls 0x100d13db right after the 1000 hit points and
// before CUST_KEEP_LARA_HP: with the level's record present it finds the LARA_START_POS whose
// OCB and room match (0x1003ba16: -1 / IGNORE matches any; the first match in AI order;
// none -> "ERROR: cann't find the LARA_START_POS with ocb=%d and room=%d", nothing moves),
// copies its x, y, z and y_rot onto Lara and, when the room differs, runs UpdateLaraRoom(lara,
// 0) and then writes the AI's room into lara_item->room_number. Runs on every level load,
// like InitialiseLara; a save's or a hub's position is put back after it.
// DEVIATION (an error of the original corrected): UpdateLaraRoom searches from Lara's OLD
// room, so when the start is not reachable from there it links her into whatever room that
// search ends in, and the raw write of room_number then leaves her in that room's item list
// while she is in another. Here she is moved into the AI's room by ItemNewRoom - the room the
// original ends with - and her floor read there.
void NGLaraStartPosApply() {
	if (!ng_script_is_trng || !lara_item || lara.item_number == NO_ITEM || gfCurrentLevel >= MAX_NG_LEVELS)
		return;
	const NG_LARA_START_POS &rec = ng_lara_start_pos[gfCurrentLevel];
	if (!rec.present)
		return;

	AIOBJECT *lsp = NULL;
	for (int32_t i = 0; i < nAIObjects; i++) {
		AIOBJECT *ai = &AIObjects[i];
		if (ai->object_number != LARA_START_POS)
			continue;
		if ((uint16_t)ai->trigger_flags != (uint16_t)rec.ocb && rec.ocb != -1)
			continue;
		if ((uint16_t)ai->room_number != rec.room && rec.room != -1)
			continue;
		lsp = ai;
		break;
	}
	if (!lsp) {
		NGLog(NG_LOG_TYPE_ERROR, "NGLaraStartPosApply: no LARA_START_POS with ocb=%d and room=%d (level %d)", rec.ocb, rec.room, (int)gfCurrentLevel);
		return;
	}

	const int16_t old_room = lara_item->room_number;
	lara_item->pos.x_pos = lsp->x;
	lara_item->pos.y_pos = lsp->y;
	lara_item->pos.z_pos = lsp->z;
	lara_item->pos.y_rot = lsp->y_rot;

	if (T4P_GETENV("T4P_DEBUG_LARA_START_POS")) {
		int16_t search_room = old_room;   // what the original's UpdateLaraRoom search ends in
		if (old_room != lsp->room_number)
			GetFloor(lsp->x, lsp->y, lsp->z, &search_room);
		fprintf(stderr, "LARA_START_POS: level %d, record room %d OCB %d -> AI room %d (%d, %d, %d) y_rot %d; Lara was in room %d, a search from there ends in room %d\n",
		        (int)gfCurrentLevel, rec.room, rec.ocb, lsp->room_number, lsp->x, lsp->y, lsp->z, lsp->y_rot, old_room, search_room);
	}

	if (old_room != lsp->room_number)
		ItemNewRoom(lara.item_number, lsp->room_number);

	int16_t room = lsp->room_number;
	FLOOR_INFO *floor = GetFloor(lsp->x, lsp->y, lsp->z, &room);
	lara_item->floor = GetHeight(floor, lsp->x, lsp->y, lsp->z);
}

int16_t ng_keep_hp_targets[MAX_NG_LEVELS][NG_KEEP_HP_MAX_TARGETS];
uint8_t ng_keep_hp_count[MAX_NG_LEVELS];
static int16_t ng_keep_hp_last = 1000;
static int32_t ng_keep_hp_from_level = 0;

void NGKeepLaraHpFrame() {
	if (gfCurrentLevel == 0) {
		// The title is a level of its own to TRNG: passing through it ends
		// the previous level's claim (and a title often has no Lara).
		ng_keep_hp_last = 1000;
		ng_keep_hp_from_level = 0;
	} else if (lara_item) {
		// T4P_DEBUG_LARA_HP=<n>: set Lara's hit points once, 30 frames into the first level.
		static bool dbg_done = false;
		if (!dbg_done && GlobalCounter == 30) {
			if (const char *e = T4P_GETENV("T4P_DEBUG_LARA_HP")) {
				lara_item->hit_points = (int16_t)atoi(e);
				dbg_done = true;
			}
		}
		// T4P_DEBUG_LARA_POISON=<n>[:<frame>]: poison her at that GlobalCounter (default 30; log 1259).
		if (const char *e = T4P_GETENV("T4P_DEBUG_LARA_POISON")) {
			const char *at = strchr(e, ':');
			if (GlobalCounter == (at ? atoi(at + 1) : 30))
				lara.poisoned = lara.dpoisoned = (int16_t)atoi(e);
		}
		if (ng_keep_hp_from_level != gfCurrentLevel && T4P_GETENV("T4P_DEBUG_KEEP_HP"))
			fprintf(stderr, "KEEP_HP: level %d first frame, hit points %d\n", (int)gfCurrentLevel, lara_item->hit_points);
		ng_keep_hp_last = lara_item->hit_points;
		ng_keep_hp_from_level = gfCurrentLevel;
	}
}

void NGKeepLaraHpApply() {
	const int32_t from = ng_keep_hp_from_level;
	if (!ng_script_is_trng || !lara_item || gfCurrentLevel == 0 || from < 0 || from >= MAX_NG_LEVELS)
		return;
	for (uint32_t i = 0; i < ng_keep_hp_count[from]; i++) {
		const int16_t target = ng_keep_hp_targets[from][i];
		if (target == -2 || target == (int16_t)(uint8_t)gfCurrentLevel) {
			if (T4P_GETENV("T4P_DEBUG_KEEP_HP"))
				fprintf(stderr, "KEEP_HP: level %d -> %d, hit points %d kept\n", from, (int)gfCurrentLevel, ng_keep_hp_last);
			lara_item->hit_points = ng_keep_hp_last;
			lara_item->hit_status = 1;   // `or [item+0x15EA], 0x10`, as the DLL does
			return;
		}
	}
}

int32_t NGCustSfx(int32_t type_sound) {
	static const int16_t defaults[NG_TS_COUNT] = {
		7, 2, 76, 9, 0, 1, 109, 30, 112, 33, 2, 162, 162, 39, 31, 79, 72, 309, 369, 68,
	};
	if (type_sound < 1 || type_sound > NG_TS_COUNT)
		return -1;
	const int32_t level = gfCurrentLevel;
	if (level >= 0 && level < MAX_NG_LEVELS && (ng_cust_sfx_set[level] & (1u << (type_sound - 1))))
		return ng_cust_sfx[level][type_sound - 1];
	return defaults[type_sound - 1];
}

// [Options]: DiagnosticType and the Diagnostic=ENABLED bit of FlagOptions come in either order (log 806).
static bool ng_options_diagnostic_type_seen = false;
static bool ng_options_diagnostics_enabled = false;

// Diagnostic=ENABLED (FlagOptions bit 0). TRNG keeps the word at 0x1037b5a2 (parser case
// 0xc8, 0x100437ff) and its typed cheats need it together with FlyCheat=ENABLED (log 897).
bool NGScriptDiagnosticsEnabled() {
	return ng_options_diagnostics_enabled;
}

bool NGLevelHasCutsceneFlag(int32_t level) {
	return level >= 0 && level < MAX_NG_LEVELS && ng_level_cutscene_flag[level];
}

void NGReadNGGameflowInfo(char *gfScriptFile, size_t offset, size_t len) {
	memset(ng_level_cutscene_flag, 0, sizeof(ng_level_cutscene_flag));
	ng_options_diagnostic_type_seen = false;
	ng_options_diagnostics_enabled = false;
	bool ng_header_found = false;

	memset(ng_cust_sfx_set, 0, sizeof(ng_cust_sfx_set));
	memset(ng_keep_hp_count, 0, sizeof(ng_keep_hp_count));
	NGBikeVsEnemiesReset();
	memset(ng_cust_rain_set, 0, sizeof(ng_cust_rain_set));
	memset(ng_disable_push_away, 0, sizeof(ng_disable_push_away));
	memset(ng_disable_missing_sounds, 0, sizeof(ng_disable_missing_sounds));
	memset(ng_slot_flags_count, 0, sizeof(ng_slot_flags_count));
	memset(ng_rb_push, 0xff, sizeof(ng_rb_push));
	memset(ng_still_slot_override, 0, sizeof(ng_still_slot_override));
	memset(ng_roll_boat_script_count, 0, sizeof(ng_roll_boat_script_count));
	memset(ng_cust_darts_count, 0, sizeof(ng_cust_darts_count));
	memset(ng_fix_bugs_flags, 0, sizeof(ng_fix_bugs_flags));
	NGResetTextureSequences();   // TextureSequence= (log 1193): a re-parse must not double them
	NGResetBinocularRecords();   // CUST_BINOCULARS (log 1215)
	NGResetInputBoxParams();     // PARAM_INPUT_BOX and PARAM_RECT (log 1212), likewise
	// T4P_DEBUG_INPUT_BOX_PARAMS="<level>:<15|18>:<id>,<word>,...[;...]" - as if that level's
	// section had one more Parameters=PARAM_RECT (15) or PARAM_INPUT_BOX (18) record with these
	// words (no installed script has either).
	if (const char *spec = T4P_GETENV("T4P_DEBUG_INPUT_BOX_PARAMS")) {
		for (const char *p = spec; p && *p; ) {
			int32_t lvl = -1, type = 0, used = 0;
			if (sscanf(p, "%d:%d:%n", &lvl, &type, &used) == 2 && used > 0) {
				uint16_t words[8];
				uint32_t count = 0;
				char *q = NULL;
				for (const char *w = p + used; count < 8; w = q + 1) {
					words[count++] = (uint16_t)strtol(w, &q, 0);
					if (*q != ',')
						break;
				}
				if (type == PARAM_RECT)
					NGRegisterRectParam(lvl, words, count);
				else if (type == PARAM_INPUT_BOX)
					NGRegisterInputBoxParam(lvl, words, count);
			}
			p = strchr(p, ';');
			if (p)
				p++;
		}
	}
	NGResetSpeechParams();       // PARAM_ACTOR_SPEECH (log 1211), likewise
	NGResetAnimSwapParams();     // PARAM_SWAP_ANIMATIONS (log 1241), likewise
	// T4P_DEBUG_SPEECH_PARAMS="<level>:<id>,<word>,...[;...]" - as if that level's section had
	// one more Parameters=PARAM_ACTOR_SPEECH record with these words (no installed script has one).
	if (const char *spec = T4P_GETENV("T4P_DEBUG_SPEECH_PARAMS")) {
		for (const char *p = spec; p && *p; ) {
			char *q = NULL;
			const int32_t lvl = (int32_t)strtol(p, &q, 0);
			uint16_t words[8 + NG_MAX_SPEECH_COMMANDS];
			uint32_t count = 0;
			while ((*q == ':' || *q == ',') && count < sizeof(words) / sizeof(words[0]))
				words[count++] = (uint16_t)strtol(q + 1, &q, 0);
			NGRegisterSpeechParam(lvl, words, count);
			p = strchr(q, ';');
			if (p)
				p++;
		}
	}
	NGResetDemoScripts();        // Demo= (log 1236), likewise
	// T4P_DEBUG_DEMO_SCRIPT="<level>:<flags>,<parameter>,<title text>,<text>,<waiting time>,<recording>,...[;...]"
	// - as if that level's section (0 = [Title]) had a Demo= record with these words (no installed script has one).
	if (const char *spec = T4P_GETENV("T4P_DEBUG_DEMO_SCRIPT")) {
		for (const char *p = spec; p && *p; ) {
			char *q = NULL;
			const int32_t lvl = (int32_t)strtol(p, &q, 0);
			uint16_t words[5 + NG_MAX_DEMO_IDS];
			uint32_t count = 0;
			while ((*q == ':' || *q == ',') && count < sizeof(words) / sizeof(words[0]))
				words[count++] = (uint16_t)strtol(q + 1, &q, 0);
			NGRegisterDemoScript(lvl, words, count);
			p = strchr(q, ';');
			if (p)
				p++;
		}
	}
	NGResetShapeParams();        // PARAM_TRIANGLE / _QUADRILATERAL / _CIRCLE (log 1205), likewise
	// T4P_DEBUG_SHAPE_PARAMS="<level>:<type 10|11|12>:<id>,<word>,...[;...]" - as if that level's
	// section had one more Parameters=PARAM_TRIANGLE (10) / _QUADRILATERAL (11) / _CIRCLE (12)
	// record with these words (log 1205: no installed script has one). Registered ahead of the
	// script's own, so a script record of the same id replaces it, as a later record would.
	if (const char *spec = T4P_GETENV("T4P_DEBUG_SHAPE_PARAMS")) {
		for (const char *p = spec; p && *p; ) {
			int32_t lvl = -1, type = 0, used = 0;
			if (sscanf(p, "%d:%d:%n", &lvl, &type, &used) == 2 && used > 0) {
				uint16_t words[16];
				uint32_t count = 0;
				const char *q = p + used;
				while (count < 16 && q && *q && *q != ';') {
					words[count++] = (uint16_t)strtol(q, (char **)&q, 0);
					if (*q == ',')
						q++;
				}
				NGRegisterShapeParam(lvl, (uint16_t)type, words, count);
			}
			const char *next = strchr(p, ';');
			p = next ? next + 1 : NULL;
		}
	}
	// T4P_DEBUG_CUST_FIX_BUGS="<level>:<flags>[;...]" - as if that level (0 = [Title]) had one more
	// CUST_FIX_BUGS line; ORing does not depend on the order, so ahead of the script's own is the same.
	if (const char *spec = T4P_GETENV("T4P_DEBUG_CUST_FIX_BUGS")) {
		for (const char *p = spec; p && *p; ) {
			int32_t lvl = -1;
			uint32_t flags = 0;
			if (sscanf(p, "%d:%i", &lvl, (int32_t *)&flags) == 2 && lvl >= 0 && lvl < MOD_LEVEL_COUNT)
				NGCustFixBugsLine(lvl, (uint16_t)flags);
			const char *next = strchr(p, ';');
			p = next ? next + 1 : NULL;
		}
	}
	NGParticleSystemResetScript();

	uint32_t footer_ident = NG_READ_32(gfScriptFile, offset);
	if (footer_ident != NGLE_END_SIGNATURE) { // NGLE
		return;
	}

	uint32_t footer_offset = NG_READ_32(gfScriptFile, offset);
	offset -= footer_offset;

	uint16_t header_ident = NG_READ_16(gfScriptFile, offset);
	if (header_ident != 0x474e) { // NGLE
		return;
	}

	ng_header_found = true;
	ng_script_is_trng = true;

	if (ng_header_found) {
		if (!is_mod_trng_version_equal_or_greater_than_target(0, 0, 0, 0)) {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGHeader found in Script.dat in invalid TRNG version!");
			return;
		}

		// TRNG Stuff
		get_game_mod_global_info()->trng_savegames = true;
		get_game_mod_global_info()->trng_new_triggers = true;
		get_game_mod_global_info()->trng_anim_commands_enabled = true;
		get_game_mod_global_info()->trng_timerfields_enabled = true;
		get_game_mod_global_info()->trng_rollingball_extended_ocb = true;
		get_game_mod_global_info()->trng_statics_extended_ocb = true;
		get_game_mod_global_info()->trng_pushable_extended_ocb = true;
		if (is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 3)) {
			get_game_mod_global_info()->trng_switch_extended_ocb = true;
		}
		get_game_mod_global_info()->trng_hack_allow_meshes_with_exactly_256_vertices = true;
		get_game_mod_global_info()->trng_advanced_block_raising_behaviour = true;
		get_game_mod_global_info()->trng_pushables_have_gravity = true;

		// TRNG fixes stock tomb4's shatter off-by-two: the vanilla gunfire
		// check stops below SHATTER8, and TRNG's patch at tomb4.exe 0x412A87
		// carries Paolone's own comment "correzione errori limite shatter" -
		// under TRNG all of SHATTER0..9 break by gunfire.
		// AnotherBloodyChristmas blocks a passage with a SHATTER8 crate.
		// The vanilla bound stays for non-TRNG levels
		// (SetupDefaultStaticsInfoForLevel), and Customize=CUST_SHATTER_RANGE
		// still overrides this wholesale when a level uses it.
		for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
			MOD_LEVEL_STATICS_INFO *statics_info = get_game_mod_level_statics_info(i);
			statics_info->static_info[SHATTER8].lara_guns_can_shatter = true;
			statics_info->static_info[SHATTER9].lara_guns_can_shatter = true;
		}

		for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
			MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(i);
			environment_info->room_swamp_flag = ROOM_SWAMP;
			environment_info->room_cold_flag = ROOM_COLD;
			environment_info->room_damage_flag = ROOM_DAMAGE;

			MOD_LEVEL_GFX_INFO* gfx_info = get_game_mod_level_gfx_info(i);
			gfx_info->cold_breath = COLD_BREATH_ENABLED_IN_COLD_ROOMS;
		}

		size_t options_header_block_start_position = offset;

		uint16_t options_header_block_size = NG_READ_16(gfScriptFile, offset);
		size_t options_header_block_end_pos = options_header_block_start_position + (options_header_block_size * sizeof(int16_t));
		uint16_t options_block_unknown_variable = NG_READ_16(gfScriptFile, offset);

		uint16_t world_far_view = 127;
		ng_world_far_view_record = 0xffff;

		while (1) {
			size_t data_block_start_start_position = offset;
			uint8_t current_data_block_size_wide = NG_READ_8(gfScriptFile, offset);

			uint8_t block_type = NG_READ_8(gfScriptFile, offset);

			if (offset >= options_header_block_end_pos) {
				if (offset != options_header_block_end_pos) {
					NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Options header block size mismatch!");
				}
				break;
			}

			switch (block_type) {
				// WorldFarView
				case 0x05: {
					world_far_view = NG_READ_16(gfScriptFile, offset);
					ng_world_far_view_record = world_far_view;   // the planes (log 967)
					// Every level starts from the World far view (log 1030; the same
					// in all four TRNG builds our games ship - 1.3.0.7: 0x10041bdf,
					// then InizializzaBaseFog 0x100690db, both called at 0x1006d9ac
					// before the level's own records are read): the far view, the
					// END of the fog (tomb4's 20 blocks only without the record;
					// the start stays 12) and the reach of the fog bulbs. FogRange=
					// and LevelFarView= then go over it. In a level without FogRange=
					// the distance therefore fades over 12 to 127 blocks in most
					// games, not over 12 to 20. Confirmed in a save of the Windows
					// original: Mystery of the Dark Pyramid level 1 holds fog 12 to
					// 120 and bulbs to 100 (World 120, Level 100, no FogRange=).
					if (world_far_view == 0xffff) {
						world_far_view = 127;   // IGNORE: TRNG changes nothing
						break;
					}
					for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
						MOD_LEVEL_ENVIRONMENT_INFO *info = get_game_mod_level_environment_info(i);
						info->far_view = (uint32_t)world_far_view * BLOCK_SIZE;
						// T4P_DEBUG_FOG_RANGE_LEGACY=1: the 20 blocks of before log 1030, for an A/B.
						if (!T4P_GETENV("T4P_DEBUG_FOG_RANGE_LEGACY")) {
							info->fog_end_range = (int32_t)world_far_view * BLOCK_SIZE;
							info->fog_bulb_range = world_far_view;
						}
					}
					break;
				}
				// Settings
				case 0x10: {
					int16_t flags = NG_READ_16(gfScriptFile, offset);
					break;
				}
				// DiagnosticType
				case 0x24: {
					// "This command works with Diagnostic=ENABLED" (the manual): it only
					// chooses WHICH diagnostics the on-screen debug text shows. Movement
					// At The Monastery and Mists of Avalon carry one with diagnostics
					// off (FlagOptions bit 0 clear), so it asks for nothing. Named only
					// when a script really switches diagnostics on (log 806).
					ng_options_diagnostic_type_seen = true;
					if (ng_options_diagnostics_enabled) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: DiagnosticType with Diagnostic=ENABLED - the on-screen diagnostics are not implemented.");
					}

					// Skip to the end
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
					break;
				}
				// Plugin
				case 0x2b: {
					uint16_t plugin_id = NG_READ_16(gfScriptFile, offset);
					if (plugin_id >= MAX_NG_PLUGINS) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin id exceeds MAX_NG_PLUGINS!");
						break;
					}

					uint16_t plugin_string_id = NG_READ_16(gfScriptFile, offset);

					// Plugin= IdPlugin, Name, MainPluginSettings (MPS_ flags), Disable array.
					// The SDK's StrRecPluginScript: `int MainPluginSettings` - ONE 32-bit
					// value, low word first - then `TotDisable` words. Until log 806 the two
					// words were read as "settings" and "disable array", so Mists of
					// Avalon's `0000 4000` on six of its eight plugins printed two lines
					// each; it is MPS_DISABLE (0x40000000, Tomb_NextGeneration.h: "disable
					// (ignore) this plugin; the only flag set by the engine") - on exactly
					// the six plugins the script never uses. IGNORE in both words is "no
					// flags". The other bits are the plugin's own.
					const size_t plugin_record_end = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
					uint32_t plugin_settings = 0;
					if (offset + 2 * sizeof(int16_t) <= plugin_record_end) {
						uint16_t settings_low = NG_READ_16(gfScriptFile, offset);
						uint16_t settings_high = NG_READ_16(gfScriptFile, offset);
						if (!(settings_low == 0xffff && settings_high == 0xffff)) {
							plugin_settings = (uint32_t)settings_low | ((uint32_t)settings_high << 16);
						}
					}
					const bool plugin_disabled_by_script = (plugin_settings & 0x40000000) != 0;
					if (plugin_settings & ~0x40000000u) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin %u main settings %#x are the plugin's own flags - not followed", (uint32_t)plugin_id, plugin_settings);
					}
					if (offset < plugin_record_end) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Plugin %u carries a disable list of %d value(s) - not followed", (uint32_t)plugin_id, (int32_t)((plugin_record_end - offset) / sizeof(int16_t)));
						offset = plugin_record_end;
					}

					ng_plugins[plugin_id].ng_plugin_string_id = plugin_string_id;
					ng_plugins[plugin_id].is_enabled = true;

					char *plugin_string = NGGetPluginString(plugin_id);

					if (plugin_string) {
						// The DLL probe. T4PFileExists resolves case-insensitively
						// against the game folder, which matters: the plugins are
						// named both "Plugin_" and "PlugIn_" in the wild.
						char plugin_dll_name[128];
						snprintf(plugin_dll_name, sizeof(plugin_dll_name), "%s.dll", plugin_string);
						ng_plugins[plugin_id].dll_present = T4PFileExists(plugin_dll_name);
						if (!ng_plugins[plugin_id].dll_present) {
							NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: Plugin %s is declared but %s is not in the game folder - it does not load (the original engine would not run it either).", plugin_string, plugin_dll_name);
						}

						ng_plugins[plugin_id].disabled_by_script = plugin_disabled_by_script;
						if (plugin_disabled_by_script) {
							// MPS_DISABLE: the engine ignores the plugin even when its DLL
							// is in the folder (Mists of Avalon ships Plugin_FLEP.dll and
							// disables it; its script has no record of that plugin).
							if (ng_plugins[plugin_id].dll_present) {
								NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: Plugin %s is in the game folder but the script disables it (MPS_DISABLE) - treated as not loaded.", plugin_string);
							}
							ng_plugins[plugin_id].dll_present = false;
						}

						ng_plugins[plugin_id].t4plus_plugin = T4PlusFindRegisteredPluginByName(plugin_string);
						if (ng_plugins[plugin_id].t4plus_plugin == -1) {
							// Structural, not a fault: `t4plus_plugin` is the index into
							// the BUILT-IN plugin registry, and the only entry there is
							// "AkyVMix01". Everything this port actually implements of
							// ClassicInventory, Rollingball and AkyVMix01 is dispatched
							// by plugin NAME from trng_*.cpp, not through that registry -
							// so this fires for every plugin of every game, always has,
							// and says nothing about whether the plugin works.
							NGLog(NG_LOG_TYPE_NOTE, "NGReadNGGameflowInfo: Plugin %s has no built-in registry entry (its triggers are dispatched by name; this is normal).", plugin_string);
						} else {
							NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Plugin %s was successfully linked with NG plugin interface.", plugin_string);
						}
					} else {
						NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Plugin string was not found.");
					}

					break;
				}
				// FlagOptions
				case 0xc8: {
					uint16_t flags = NG_READ_16(gfScriptFile, offset);
					bool diagnostics = flags & 0x01;
					ng_options_diagnostics_enabled = diagnostics;
					if (diagnostics && ng_options_diagnostic_type_seen) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: DiagnosticType with Diagnostic=ENABLED - the on-screen diagnostics are not implemented.");
					}
					bool crypt_script = flags & 0x02;
					bool crypt_savegame = flags & 0x04;
					bool crs = flags & 0x08;
					// ForceBumpMapping=ENABLED / DISABLED: the DLL (0x100bdd7a) writes the
					// exe's bump-mapping setting for the session, 0x10 on first, then
					// 0x20 off - so DISABLED wins if a script carries both.
					ng_force_bump_mapping = (flags & 0x20) ? 0 : (flags & 0x10) ? 1 : -1;
					get_game_mod_global_info()->show_lara_in_title = flags & 0x40;
					bool disable_advanced_audio_engine = flags & 0x80;
					// NewSoundEngine=DISABLED (ngfm_DisableBASSEngine): TRNG then runs
					// without bass.dll - the exe's own music, none of its fades, its
					// volume law or flipeffects 129-133. No installed script sets it
					// (log 1168); the port plays such a game as any other TRNG game.
					if (disable_advanced_audio_engine)
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: NewSoundEngine=DISABLED - TRNG's music without bass.dll is not implemented; the sound engine stays on.");
					bool enable_trlm_option = flags & 0x100;
					break;
				}
				default: {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGReadNGGameflowInfo: Unimplemented NG option data block type: %u", block_type);
					offset = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
					break;
				}
			}

			size_t command_block_end_position = data_block_start_start_position + (current_data_block_size_wide * sizeof(int16_t) + sizeof(int16_t));
			if (offset != command_block_end_position) {
				intmax_t size_difference = offset - command_block_end_position;
				NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: Options command block size mismatch for command %u! off by %i", block_type, (int32_t)size_difference);
			}
			offset = command_block_end_position;
		}

		offset = options_header_block_end_pos;

		uint16_t second_header_block_size = NG_READ_16(gfScriptFile, offset);
		offset += (second_header_block_size - 1) * sizeof(int16_t);

		int32_t current_level = 0;

		// Allocate the trigger table for each level.
		NG_LEVEL_RECORD_TABLES record_tables;

		NGAllocateLevelRecordTablesContent(&record_tables);

		// Do the levels. There are exactly Gameflow->nLevels of them (the
		// classic header's count - every installed script agrees), each
		// framed {u16 size_words, u16 0x800c}. A zero size word ends the
		// list too, but ONLY when nothing follows it: a script whose NG
		// block carries a further section after the levels (Coyote Creek 2,
		// Lair of the Monkey King - a sound-sample table, header 0x8000
		// then subchunk 0x801f) has no terminator, and without the count
		// bound the parser read that header as "level 12, 32768 words" and
		// walked 64 KB past the end of a 30 KB file.
		while (current_level < Gameflow->nLevels && current_level < MAX_NG_LEVELS) {
			if (offset + 2 * sizeof(uint16_t) <= len) {
				uint16_t level_block_type = *(uint16_t *)(gfScriptFile + offset + sizeof(uint16_t));
				if (level_block_type != NG_LEVEL_BLOCK_TYPE && *(uint16_t *)(gfScriptFile + offset) != 0) {
					NGLog(NG_LOG_TYPE_ERROR,
					      "NGReadNGGameflowInfo: level %d block at 0x%zx has type 0x%04x, not 0x%04x - stopping",
					      current_level, offset, level_block_type, NG_LEVEL_BLOCK_TYPE);
					break;
				}
			}
			// Call level block load function here!
			offset = NGReadLevelBlock(gfScriptFile, offset, &record_tables, current_level, world_far_view);
			if (T4P_GETENV("T4P_DEBUG_TG_LOAD")) {
				fprintf(stderr, "PARSE: level %d NGReadLevelBlock -> tg_count=%u gt_count=%u org_count=%u offset=%zu\n",
				        current_level, record_tables.level_trigger_group_count,
				        record_tables.level_global_trigger_count,
				        record_tables.level_organizer_count, offset);
				fflush(stderr);
			}
			if (offset == 0) {
				break;
			}

			NG_TABLE_ALLOCATION_COUNT table_allocation_count;

			table_allocation_count.global_trigger_table_count = record_tables.level_global_trigger_count;
			table_allocation_count.trigger_group_table_count = record_tables.level_trigger_group_count;
			table_allocation_count.organizer_table_count = record_tables.level_organizer_count;
			table_allocation_count.item_group_table_count = record_tables.level_item_group_count;
			table_allocation_count.animation_table_count = record_tables.level_animation_count;
			table_allocation_count.multi_env_condition_table_count = record_tables.level_multi_env_condition_count;
			table_allocation_count.test_position_table_count = record_tables.level_test_position_count;
			table_allocation_count.elevator_table_count = record_tables.level_elevator_count;

			// Params
			table_allocation_count.move_item_table_count = record_tables.level_move_item_count;
			table_allocation_count.rotate_item_table_count = record_tables.level_rotate_item_count;
			table_allocation_count.color_item_table_count = record_tables.level_color_item_count;
			table_allocation_count.big_number_table_count = record_tables.level_big_number_count;
			table_allocation_count.lightning_table_count = record_tables.level_lightning_count;
			table_allocation_count.print_text_table_count = record_tables.level_print_text_count;
			table_allocation_count.add_effect_table_count = record_tables.level_add_effect_count;
			table_allocation_count.color_rgb_table_count = record_tables.level_color_rgb_count;
			table_allocation_count.windows_font_table_count = record_tables.level_windows_font_count;

			// Now save the tables
			NGReallocateLevel(ng_levels[current_level], table_allocation_count);

			memcpy(ng_levels[current_level].records->global_trigger_table, record_tables.level_global_triggers_table, sizeof(NG_GLOBAL_TRIGGER_RECORD) * record_tables.level_global_trigger_count);
			memcpy(ng_levels[current_level].records->trigger_group_table, record_tables.level_trigger_group_table, sizeof(NG_TRIGGER_GROUP_RECORD) * record_tables.level_trigger_group_count);
			memcpy(ng_levels[current_level].records->organizer_table, record_tables.level_organizer_table, sizeof(NG_ORGANIZER_RECORD) * record_tables.level_organizer_count);
			memcpy(ng_levels[current_level].records->item_group_table, record_tables.level_item_group_table, sizeof(NG_ITEM_GROUP_RECORD) * record_tables.level_item_group_count);
			memcpy(ng_levels[current_level].records->animation_table, record_tables.level_animation_table, sizeof(NG_ANIMATION_RECORD) * record_tables.level_animation_count);
			memcpy(ng_levels[current_level].records->multi_env_condition_table, record_tables.level_multi_env_condition_table, sizeof(NG_MULTI_ENV_CONDITION_RECORD) * record_tables.level_multi_env_condition_count);
			memcpy(ng_levels[current_level].records->test_position_table, record_tables.level_test_position_table, sizeof(NG_TEST_POSITION_RECORD) * record_tables.level_test_position_count);
			memcpy(ng_levels[current_level].records->elevator_table, record_tables.level_elevator_table, sizeof(NG_ELEVATOR_RECORD) * record_tables.level_elevator_count);

			// Params
			memcpy(ng_levels[current_level].records->move_item_table, record_tables.level_move_item_table, sizeof(NG_MOVE_ITEM_RECORD) * record_tables.level_move_item_count);
			memcpy(ng_levels[current_level].records->rotate_item_table, record_tables.level_rotate_item_table, sizeof(NG_ROTATE_ITEM_RECORD)* record_tables.level_rotate_item_count);
			memcpy(ng_levels[current_level].records->color_item_table, record_tables.level_color_item_table, sizeof(NG_COLOR_ITEM_RECORD) * record_tables.level_color_item_count);
			memcpy(ng_levels[current_level].records->big_number_table, record_tables.level_big_number_table, sizeof(NG_BIG_NUMBER_RECORD) * record_tables.level_big_number_count);
			memcpy(ng_levels[current_level].records->lightning_table, record_tables.level_lightning_table, sizeof(NG_LIGHTNING_RECORD) * record_tables.level_lightning_count);
			memcpy(ng_levels[current_level].records->print_text_table, record_tables.level_print_text_table, sizeof(NG_PRINT_TEXT_RECORD) * record_tables.level_print_text_count);
			memcpy(ng_levels[current_level].records->add_effect_table, record_tables.level_add_effect_table, sizeof(NG_ADD_EFFECT_RECORD) * record_tables.level_add_effect_count);
			memcpy(ng_levels[current_level].records->color_rgb_table, record_tables.level_color_rgb_table, sizeof(NG_COLOR_RGB_RECORD) * record_tables.level_color_rgb_count);
			memcpy(ng_levels[current_level].records->windows_font_table, record_tables.level_windows_font_table, sizeof(NG_WINDOWS_FONT_RECORD) * record_tables.level_windows_font_count);

			current_level++;
		}
		// Levels past MAX_NG_LEVELS are not read at all; LoadGameflow names them.
		if (current_level < Gameflow->nLevels && current_level < MAX_NG_LEVELS) {
			NGLog(NG_LOG_TYPE_ERROR, "NGReadNGGameflowInfo: script declares %d levels but the NG block holds %d level blocks",
			      Gameflow->nLevels, current_level);
		}

		// Cleanup
		NGFreeLevelRecordTablesContent(&record_tables);
	}
}

void NGReadNGExtraStrings(char *gfLanguageFile, size_t offset, size_t len) {
	uint32_t footer_ident = NG_READ_32(gfLanguageFile, offset);
	if (footer_ident != NGLE_END_SIGNATURE) { // NGLE
		return;
	}

	uint32_t footer_offset = NG_READ_32(gfLanguageFile, offset);
	offset -= footer_offset;

	uint16_t header_ident = NG_READ_16(gfLanguageFile, offset);
	if (header_ident != 0x474e) { // NGLE
		return;
	}

	uint16_t block_len = NG_READ_16(gfLanguageFile, offset);
	uint16_t block_type = NG_READ_16(gfLanguageFile, offset);

	// TEMP DEBUG (PSX-string-table repro): block_len is read but never used -
	// check whether it's meant to chain backward to a PRECEDING NGLE block
	// (e.g. a separate PSX-strings block) that this function currently never
	// visits, by looking for another NGLE_END_SIGNATURE near
	// header_position - block_len.
	if (T4P_GETENV("T4P_DEBUG_NGLE_CHAIN_TRACE")) {
		size_t header_position = offset - 6; // offset now points past header_ident+block_len+block_type (6 bytes)
		fprintf(stderr, "NGLE_CHAIN_TRACE: header_position=%zu block_len=%u block_type=%#x\n", header_position, block_len, block_type);
		for (int32_t cand = -8; cand <= 8; cand++) {
			size_t cand_pos = header_position - block_len + cand;
			uint32_t maybe_sig = (uint8_t)gfLanguageFile[cand_pos] | ((uint8_t)gfLanguageFile[cand_pos+1] << 8) |
			                      ((uint8_t)gfLanguageFile[cand_pos+2] << 16) | ((uint8_t)gfLanguageFile[cand_pos+3] << 24);
			if (maybe_sig == NGLE_END_SIGNATURE) {
				fprintf(stderr, "NGLE_CHAIN_TRACE: FOUND END_SIGNATURE at header_position-block_len%+d = %zu\n", cand, cand_pos);
			}
		}
		fprintf(stderr, "NGLE_CHAIN_TRACE: hex around header_position-block_len (%zu):\n", header_position - block_len);
		for (size_t p = header_position - block_len - 16; p < header_position - block_len + 16; p += 16) {
			fprintf(stderr, "  [%6zu]", p);
			for (size_t q = p; q < p + 16; q++) {
				fprintf(stderr, " %02x", (uint8_t)gfLanguageFile[q]);
			}
			fprintf(stderr, "\n");
		}
		fflush(stderr);
	}

	if (block_type != 0x800a) {
		return;
	}

	uint16_t string_count = NG_READ_16(gfLanguageFile, offset);

	for (int32_t i = 0; i < string_count; i++) {
		// TEMP DEBUG (letter-continuation repro): raw offset/length trace for
		// every ng_strings[] entry, to check for a cascading misalignment
		// bug around where the real letter's IDs stop being sequential.
		bool dbg_ng_strings_trace = T4P_GETENV("T4P_DEBUG_NG_STRINGS_RAW_TRACE") != NULL;
		size_t offset_before = offset;

		uint32_t string_id = NG_READ_16(gfLanguageFile, offset);
		uint32_t string_len = NG_READ_16(gfLanguageFile, offset);
		string_len *= 2; // Two byte

		if (dbg_ng_strings_trace) {
			fprintf(stderr, "NG_STRINGS_RAW: i=%d offset_before=%zu string_id=%u string_len_bytes=%u\n",
			        i, offset_before, string_id, string_len);
			fflush(stderr);
		}

		if (string_id >= MAX_NG_STRINGS) {
			// Step over the text as well as the header, or every string
			// after this one is read from the middle of it.
			NGLog(NG_LOG_TYPE_ERROR, "Invalid string ID %u!", string_id);
			offset += string_len;
			continue;
		}

		// One byte more than the file gives, so the string is terminated
		// whatever the file holds.
		char *current_string = (char *)SYSTEM_MALLOC(string_len + 1);
		if (current_string) {
			memset(current_string, 0x00, string_len + 1);

			for (uint32_t j = 0; j < string_len; j++) {
				current_string[j] = NG_READ_8(gfLanguageFile, offset);
				if (current_string[j] != 0x00) {
					current_string[j] ^= 0xa5;
				}
			}

			// Detect duplicates...
			if (ng_strings[string_id]) {
				SYSTEM_FREE(ng_strings[string_id]);
				ng_strings[string_id] = NULL;
				NGLog(NG_LOG_TYPE_ERROR, "Duplicate string ID %u!", string_id);
			}

			ng_strings[string_id] = current_string;

			// The whole NGString table behind a flag. It is a genuinely useful
			// reference - reading a level's own strings has settled more than
			// one "what did the author intend here?" (log 463) - but it is
			// ~1100 lines on every level load of a talkative game, which
			// drowns everything else in the terminal. T4P_DEBUG_NG_STRINGS=1
			// brings it back.
			if (T4P_GETENV("T4P_DEBUG_NG_STRINGS")) {
				NGLog(NG_LOG_TYPE_PRINT, "NGString (%u): %s", string_id, current_string);
			}
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Failed to allocate memory for string %u!", string_id);
			offset += string_len;
		}
	}
}
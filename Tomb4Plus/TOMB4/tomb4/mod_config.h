#pragma once
#include "legacy_saves.h"

#include "../game/objects.h"
#include "../game/text.h"
#include "../game/sound.h"

#include "tomb4plus/t4plus_plugin.h"
#include "tomb4plus/t4plus_weather.h"
#include "tomb4plus/t4plus_mirror.h"
#include "tomb4plus/t4plus_environment.h"
#include "../game/lara_states.h"

#define MOD_LEVEL_COUNT 64

// A table with one entry per level of the script, indexed by a level number
// (log 1050). The classic header counts the levels in a byte, so a script can
// declare up to 255 of them, and a TRNG script can write any byte into the
// current level's number (arithmetic's code memory, field 3); this port holds
// MOD_LEVEL_COUNT levels' worth of records. The extra entry at the end answers
// for every number past those: it keeps the type's defaults, so such a level
// has no records of its own - and reads nothing that is not there.
//
// MOD_LEVEL_COUNT is already past what the ORIGINAL can run (log 1225): the
// exe's script scan (0x450D49) writes each level's name number into a table of
// 40 bytes at 0x7FD1A0 with no bound, and byte 44 is the pointer to the level
// files' names (0x7FD1CC, read by S_LoadLevelFile 0x474B33). A script with more
// than 44 entries - the title and 43 levels - finds no level file at all, not
// even the title's, and neither TRNG nor FLEP moves the table.
template <typename T, int32_t LEVELS = MOD_LEVEL_COUNT>
struct T4PLevelTable {
	T entry[LEVELS + 1];

	T &operator[](int32_t level) {
		return entry[(uint32_t)level < (uint32_t)LEVELS ? level : LEVELS];
	}
	const T &operator[](int32_t level) const {
		return entry[(uint32_t)level < (uint32_t)LEVELS ? level : LEVELS];
	}
};

// 1 - Change object customization ID format.
#define ENGINE_MANIFEST_VERSION 1

#define DEFAULT_FOG_START_BLOCKS 12
#define DEFAULT_FOG_END_BLOCKS 20
#define DEFAULT_CLIP_RANGE_BLOCKS 20

#define DEFAULT_FOG_START_VALUE BLOCK_SIZE * DEFAULT_FOG_START_BLOCKS
#define DEFAULT_FOG_END_VALUE BLOCK_SIZE * DEFAULT_FOG_END_BLOCKS
#define DEFAULT_FAR_VIEW_VALUE BLOCK_SIZE * DEFAULT_FOG_END_BLOCKS

// This may need increasing...
#define MAXIMUM_JSON_ALLOCATION_BLOCKS 32768

#define MAX_EQUIPMENT_MODIFIERS 32
#define MAX_VAPOR_OCB_CUSTOMIZATIONS 16

#define MAX_T4PLUS_STRINGS 4096
extern int32_t global_string_table_size;
extern char **global_string_table;

struct MOD_GLOBAL_PLUGIN {
	char *plugin_name = nullptr;
	char *plugin_type = nullptr;
	char *plugin_source = nullptr;
};

struct MOD_LEVEL_ENVIRONMENT_INFO {
	int32_t fog_start_range = DEFAULT_FOG_START_VALUE;
	int32_t fog_end_range = DEFAULT_FOG_END_VALUE;
	int32_t far_view = DEFAULT_FAR_VIEW_VALUE;
	// Log 1030, set from a TRNG script. How far from the camera a fog bulb shows,
	// in blocks: TRNG puts the level's LevelFarView=, else the WorldFarView=, over
	// the exe's own 20 at every level start (0 = no TRNG script, the exe's own).
	int32_t fog_bulb_range = 0;
	bool fog_range_in_script = false;   // the level has a FogRange= record
	bool force_train_fog = false;
	bool disable_distance_limit = false;
	bool enable_multi_color_fog_bulbs = false;
	// The two keys of TRNG's fog switch around the additive draw case (log 943):
	// Customize=CUST_FIX_WATER_FOG_BUG, ENABLED and CUST_FIX_BUGS's
	// BUGF_TRANSPARENT_WHITE_ON_FOG. Either one leaves a transparent face
	// unfogged - TransparentFacesUnfogged() (specific/polyinsert.cpp). Set from
	// the script.
	bool fix_water_fog_bug = false;
	bool fix_transparent_white_on_fog = false;
	// Customize=CUST_SAVE_LOCUST, ENABLED: the locusts go into a savegame
	// (TRNG's chunk 0x803B; locusts.cpp, log 938). Set from the script.
	bool save_locusts = false;

	uint32_t room_swamp_flag = 0;
	uint32_t room_cold_flag = ROOM_COLD;
	uint32_t room_damage_flag = 0;
};

struct MOD_LEVEL_FONT_INFO {
	int32_t custom_glyph_scale_width = DEFAULT_GLYPH_SCALE_WIDTH;
	int32_t custom_glyph_scale_height = DEFAULT_GLYPH_SCALE_HEIGHT;
	float custom_vertical_spacing = 0.075F;

	int32_t main_font_main_color = 0xff808080;
	int32_t main_font_fade_color = 0xff808080;

	int32_t options_title_font_main_color = 0xffc08040;
	int32_t options_title_font_fade_color = 0xff401000;

	int32_t inventory_title_font_main_color = 0xffe0c000;
	int32_t inventory_title_font_fade_color = 0xff402000;

	int32_t inventory_item_font_main_color = 0xff808080;
	int32_t inventory_item_font_fade_color = 0xff101010;

	// PER-GAME override of which renderer draws NG narration/subtitle text.
	// -1 (omit the key) = let the engine decide, which is what nearly every game
	// wants: it uses the level's own classic font page when the game BUNDLES a
	// font table - what the original always does - and the TrueType renderer
	// when it ships none. 1 forces classic, 0 forces TrueType.
	//
	// Above this sits the PLAYER's own setting (config.ini `narration_font`,
	// 1 auto / 2 classic / 3 truetype), above that their choice for this game
	// alone ([game:<game_user_dir_name>] `narration_font`, log 963), and above
	// that T4P_DEBUG_NARRATION_CLASSIC for one run. NGNarrationUsesClassicFont
	// is the one place that applies the order. Use this field only for a game
	// where the automatic answer is wrong.
	int32_t narration_classic_font = -1;

	// Optional TrueType face for NARRATION text (legends/subtitles) only - the
	// WINDOWS FONT title-card lines keep the level's own authored face. Meant
	// for levels whose bitmap font page is drawn from a known typeface (MatM's
	// is ITC Kristen): naming that face here renders the narration in the
	// bitmap page's source font instead of the WindowsFont face.
	char* narration_ttf_font = nullptr;

	CHARDEF custom_font_table[CHAR_TABLE_COUNT] = {};
};

struct MOD_LEVEL_CAMERA_INFO {
	int32_t chase_camera_distance = BLOCK_SIZE + HALF_BLOCK_SIZE;
	int32_t chase_camera_vertical_orientation = -DEGREES_TO_ROTATION(10);
	int32_t chase_camera_horizontal_orientation = 0;

	int32_t combat_camera_distance = BLOCK_SIZE + HALF_BLOCK_SIZE;
	int32_t combat_camera_vertical_orientation = -DEGREES_TO_ROTATION(15);

	int32_t look_camera_distance = -BLOCK_SIZE;
	int32_t look_camera_height = (QUARTER_CLICK_SIZE / 4);

	int32_t camera_speed = 10;
	int32_t add_on_battle_camera_top = CLICK_SIZE;
	bool disable_battle_camera = false;
};

enum CREATURE_HIT_TYPE {
	CREATURE_HIT_SMOKE,
	CREATURE_HIT_BLOOD,
	CREATURE_HIT_NO_ACTION,
	CREATURE_HIT_RICHOCHET,
	CREATURE_HIT_CLEAR_DAMAGE
};

enum SLOT_EXPLODE_TYPE {
	NO_EXPLOSION,
	EXPLODE_IMMEDIATELY,
	EXPLODE_AFTER_DEATH_ANIMATION
};

enum SLOT_HIT_TYPE {
	HIT_NONE,
	HIT_BLOOD,
	HIT_FRAGMENTS,
	HIT_SMOKE
};

#define MAX_BONE_CUSTOMIZATIONS 4

struct MOD_LEVEL_OBJECT_BONE_CUSTOMIZATION {
	uint8_t bone_id = -1;
	uint8_t bone_data = 0;
};

struct MOD_LEVEL_OBJECT_CUSTOMIZATION {
	const char *initialise_routine;
	const char *collision_routine;
	const char *control_routine;
	const char *draw_routine;
	const char *draw_routine_extra;
	const char *ceiling_routine;
	const char *floor_routine;

	uint16_t is_amphibious : 1;

	uint16_t is_agent : 1;
	uint16_t is_undead : 1;

	uint16_t save_position : 1;
	uint16_t save_hitpoints : 1;
	uint16_t save_flags : 1;
	uint16_t save_animation : 1;
	uint16_t save_mesh : 1;

	uint16_t override_hit_points : 1;
	uint16_t override_hit_type : 1;
	// `is_undead` above is a VALUE, not a request: this bit says whether the
	// level asked for it at all. TRNG's Enemy= command can push it either way -
	// NEF_ONLY_EXPLODE makes a slot immune to common ammo, NEF_SET_AS_MORTAL
	// takes that immunity away (which is how a level makes a demigod or Seth
	// killable) - so "not set" and "set to false" are different answers.
	uint16_t override_undead : 1;

	uint16_t explode_immediately : 1;
	uint16_t explode_after_death_animation : 1;
	uint16_t explosive_death_only : 1;
	uint16_t hit_type : 2;
	// TRNG Enemy= NEF_NON_TARGET: exclude the slot from Lara's auto-aim
	// (honoured in LaraGetNewTarget's baddie scan, larafire.cpp).
	uint16_t non_target : 1;

	// The RAW Enemy= NEF_ flags word for the slot (0 = no record, and 0xffff
	// IGNORE is normalised to 0 at parse). TRNG keeps the raw word per slot
	// (DLL fetch 0x1000281a over the 0x1c-stride record table) and its
	// explosion-damage patch (Patch 0x142, replacing the stock undead check in
	// DoGrenadeDamageOnBaddie) tests it directly: 0x8000 = never damaged by
	// explosions; NEF_SET_AS_MORTAL|NEF_ONLY_EXPLODE|NEF_SET_AS_CREATURE =
	// explosions damage AND gib regardless of undead/AHMET/baboon exclusions.
	uint16_t nef_flags = 0;
	// Enemy= TombFlags: the slot's whole flags word, 0xffff = not given (log 804).
	uint16_t tomb_flags = 0xffff;

	// The Enemy= EXTRA_ flags word (0 = none). One bit, meaning per slot:
	// EXTRA_MUTANT_NO_LOCUSTS (MUTANT), EXTRA_TEETH_NO_DAMAGE_ON_WALKING
	// (TEETH_SPIKES), EXTRA_WRAITH_BURN_LARA (WRAITH1-3) - all value 1. TRNG
	// keeps it at +0xa of its 0x1c-stride Enemy record and reads it from the
	// per-slot hooks (log 627).
	uint16_t enemy_extra_flags = 0;

	int32_t pivot_length = 0;
	int32_t radius = 10;
	int32_t shadow_size = 0;

	int32_t explodable_meshbits = 0;

	int16_t hit_points = 0;
	// Customize=CUST_ADD_DEATH_ANIMATION: an animation index RELATIVE to the
	// slot's own animations, for creatures whose control routine has no death
	// path (SETHA's clamps hit_points to 0 and does nothing else). -1 = none.
	int16_t death_animation = -1;
	int16_t damage_1 = 0;
	int16_t damage_2 = 0;
	int16_t damage_3 = 0;
	// Which of the three the level's script set (bit 0 = damage_1 ...): a site
	// with a constant of its own asks get_game_mod_enemy_damage, log 1033.
	uint8_t damage_set = 0;

	uint16_t linked_object_1 = 0;
	uint16_t linked_object_2 = 0;
	uint16_t linked_object_3 = 0;

	int32_t object_mip = 0;

	bool pathfinding_can_jump;
	bool pathfinding_can_monkey;
	int32_t pathfinding_max_step = CLICK_SIZE;
	int32_t pathfinding_max_drop = -HALF_BLOCK_SIZE;
	int32_t pathfinding_zone = BASIC_ZONE;

	MOD_LEVEL_OBJECT_BONE_CUSTOMIZATION bone_customization[MAX_BONE_CUSTOMIZATIONS];
};

struct MOD_LEVEL_OBJECTS_INFO {
	// Metadata slots
	int16_t lara_slot = LARA;

	int16_t lara_pistols_animations_slot = PISTOLS_ANIM;
	int16_t lara_uzi_animations_slot = UZI_ANIM;
	int16_t lara_shotgun_animations_slot = SHOTGUN_ANIM;
	int16_t lara_crossbow_animations_slot = CROSSBOW_ANIM;
	int16_t lara_grenade_gun_animations_slot = GRENADE_GUN_ANIM;
	int16_t lara_revolver_animations_slot = SIXSHOOTER_ANIM;
	int16_t lara_flare_animations_slot = FLARE_ANIM;

	int16_t lara_skin_slot = LARA_SKIN;
	int16_t lara_skin_joints_slot = LARA_SKIN_JOINTS;
	int16_t lara_scream_slot = LARA_SCREAM;
	int16_t lara_crossbow_laser = LARA_CROSSBOW_LASER;
	int16_t lara_revolver_laser = LARA_REVOLVER_LASER;

	int16_t lara_holsters = LARA_HOLSTERS;
	int16_t lara_holsters_pistols = LARA_HOLSTERS_PISTOLS;
	int16_t lara_holsters_uzis = LARA_HOLSTERS_UZIS;
	int16_t lara_holsters_revolver = LARA_HOLSTERS_SIXSHOOTER;

	int16_t lara_hair_slot = HAIR;

	int16_t motorbike_slot = MOTORBIKE;
	int16_t jeep_slot = JEEP;
	int16_t motorbike_extra_slot = VEHICLE_EXTRA;
	int16_t jeep_extra_slot = VEHICLE_EXTRA;

	int16_t meshswap_1_slot = MESHSWAP1;
	int16_t meshswap_2_slot = MESHSWAP2;
	int16_t meshswap_3_slot = MESHSWAP3;
	int16_t bubbles_slot = BUBBLES;
	int16_t default_sprites_slot = DEFAULT_SPRITES;

	int16_t horizon_slot = HORIZON;
	int16_t sky_graphics_slot = SKY_GRAPHICS;
	int16_t binocular_graphics_slot = BINOCULAR_GRAPHICS;
	int16_t target_graphics_slot = TARGET_GRAPHICS;

	int16_t lightning_conductor_target_slot = ANIMATING8;

	int16_t nitrous_oxide_feeder_slot = PUZZLE_ITEM1;
	int16_t jeep_key_slot = PUZZLE_ITEM1;

	int16_t rubber_boat_slot = RUBBER_BOAT;
	int16_t rubber_boat_extra_slot = RUBBER_BOAT_LARA;
	int16_t motor_boat_slot = MOTOR_BOAT;
	int16_t motor_boat_extra_slot = MOTOR_BOAT_LARA;

	int16_t laser_head_slot = LASER_HEAD;
	int16_t laser_head_base_slot = LASER_HEAD_BASE;
	int16_t laser_head_tentacle_slot = LASER_HEAD_TENTACLE;

	int16_t hydra_slot = HYDRA;
	int16_t hydra_missile_slot = HYDRA_MISSLE;

	int16_t lara_double_slot = LARA_DOUBLE;
	int16_t enemy_jeep_slot = ENEMY_JEEP;

	int16_t chef_slot = -1;

	int16_t darts_interval = 24;
	int16_t darts_speed = 256;
	int16_t falling_block_timer = 60;
	int16_t falling_block_tremble = 1023;

	uint32_t raising_block_1_height = BLOCK_SIZE;
	uint32_t raising_block_2_height = BLOCK_SIZE * 2;

	int16_t whitelight_teleport_ocb = -1;

	int16_t slot_override[NUMBER_OBJECTS];
	MOD_LEVEL_OBJECT_CUSTOMIZATION object_customization[NUMBER_OBJECTS];
};

struct MOD_LEVEL_STATIC_INFO {
	bool lara_guns_can_shatter = false;
	bool large_objects_can_shatter = false;
	bool creatures_can_shatter = false;
	bool record_shatter_state_in_savegames = false;
	bool hard_collision = false;
	int16_t shatter_sound_id = 0;
};

struct MOD_LEVEL_STATICS_INFO {
	MOD_LEVEL_STATIC_INFO static_info[NUMBER_STATIC_OBJECTS];
};

struct MOD_LEVEL_CREATURE_INFO {
	bool fade_dead_enemies = true;   // = the exe: a dead enemy fades (DrawRooms 0x44EB98) and is removed at 128 (0x44EC04, ControlPhase 0x448E73) - log 1184
	bool small_scorpion_is_poisonous = true;   // with SetupLevelDefaults' levels 0-3 = the exe's rule (0x40F1AE: poison above level 3, 512) - logs 920, 1184
	int32_t small_scorpion_poison_strength = 512;

	bool use_voncroy_racing_behaviour = false;

	bool remove_knights_templar_sparks = false;

	bool remove_ahmet_death_flames = false;
	bool remove_ahmet_death_loop = false;
	bool disable_ahmet_heavy_trigger = false;

	bool remove_mummy_stun_animations = false;

	bool disable_sentry_flame_attack = false;
};

struct MOD_LEVEL_MIRROR_CUSTOMIZATION {
	int16_t room_number = -1;
	int32_t plane_position = 0;
	T4PlusMirrorDirection plane_direction = T4PlusMirrorDirection::T4_MIR_PLANE_X;
};

// FLEP "extended smoke emitter" (vapor machine) preset for smoke/steam
// emitters with OCB 0..14 (populated from gfx_info.vapor_info in the manifest;
// `present` is false for an entry the manifest does not carry, which falls back
// to the classic emitter. Until log 914 "spawn_interval <= 0" stood for that,
// which dropped real presets: the interval is the BYTE mask of the wibble gate,
// so 0 = a particle every frame and 0x80..0xFF read as negative).  Field names follow the extractor's reads and several
// are MISNOMERS - the decoded meanings (log 427) are applied at the use site
// in effect2.cpp: colors are stored B,G,R (so *_color_r is BLUE),
// horizontal_curve is Friction, size_multiplier is Scalar, rotation is the
// positive RotAdd base, vertical_speed_1/2 are the Gravity/MaxYvel bases,
// flags is the SPARKS Flags word verbatim, spawn_interval is the wibble mask.
struct MOD_LEVEL_VAPOR_CUSTOMIZATION {
	uint8_t start_color_r = 0;
	uint8_t start_color_g = 0;
	uint8_t start_color_b = 0;
	int16_t start_time = 0;
	uint8_t end_color_r = 0;
	uint8_t end_color_g = 0;
	uint8_t end_color_b = 0;
	int16_t end_time = 0;
	int16_t blending_mode = 2;
	int16_t lifetime = 0;
	int16_t size_variation_lower_byte = 0;
	int16_t size_variation_higher_byte = 0;
	int16_t size_multiplier = 1;
	int16_t rotation = 0;
	int16_t flags = 0;
	int16_t sprite_id = 0;
	int16_t horizontal_speed = 0;
	int16_t horizontal_curve = 0;
	int16_t vertical_speed_1 = 0;
	int16_t vertical_speed_2 = 0;
	int16_t spawn_interval = 0;
	bool present = false;
};

struct MOD_LEVEL_GFX_INFO {
	T4PColdBreath cold_breath = COLD_BREATH_DISABLED;

	int16_t default_envmap_sprite_index = 11;
	int16_t pickup_envmap_sprite_index = 11;

	MOD_LEVEL_MIRROR_CUSTOMIZATION mirror_customization[MAX_MIRRORS-1];

	MOD_LEVEL_VAPOR_CUSTOMIZATION white_smoke_emitter_customization_for_OCB[MAX_VAPOR_OCB_CUSTOMIZATIONS];
	MOD_LEVEL_VAPOR_CUSTOMIZATION black_smoke_emitter_customization_for_OCB[MAX_VAPOR_OCB_CUSTOMIZATIONS];
	MOD_LEVEL_VAPOR_CUSTOMIZATION steam_emitter_customization_for_OCB[MAX_VAPOR_OCB_CUSTOMIZATIONS];
};

struct MOD_LEVEL_AUDIO_INFO {
	bool new_audio_system = false;
	bool old_cd_trigger_system = true;   // = the exe: a one-shot CD trigger clears IsAtmospherePlaying (0x44BE70, kept by TRNG's exe); TRNG levels set it false - log 1184

	// TRNG's new sound engine (log 940): the long fade-out (a stop, the level
	// load, Lara's death, a channel's volume) and the short one (a track
	// replaced on its channel, and the fade-in of every new track), in ms.
	// TRNG's defaults; Customize=CUST_NEW_SOUND_ENGINE changes them.
	uint16_t ng_long_fade_ms = 1000;
	uint16_t ng_short_fade_ms = 300;

	int32_t sample_rate = 22050;

	// Stock tomb4.exe: 105..111 loop, everything else is a one-shot (see
	// LoadGameModLevelAudioInfo for the TREP-patched form).
	int16_t first_looped_audio_track = 105;
	int16_t last_looped_audio_track = 111;

	int16_t boat_track = 12;
	int16_t inside_jeep_track = 98;
	int16_t outside_jeep_track = 110;
	int16_t secret_track = 5;

	// SFX
	int16_t lara_hit_sfx_id = SFX_UNDERWATER_DOOR;
	int16_t no_ammo_sfx_id = SFX_SARLID_PALACES;
	int16_t pour_sfx_id = SFX_POUR;
	int16_t loop_for_small_fires_sfx_id = SFX_LOOP_FOR_SMALL_FIRES;
	int16_t flame_emitter_sfx_id = SFX_FLAME_EMITTER;
	int16_t underwater_sfx_id = SFX_UNDERWATER;
	int16_t explosion_1_sfx_id = SFX_EXPLOSION1;
	int16_t explosion_2_sfx_id = SFX_EXPLOSION2;
	int16_t lara_bubbles_sfx_id = SFX_LARA_BUBBLES;

	int16_t lara_no_sfx_id = SFX_LARA_NO;
	int16_t lara_richochet_sfx_id = SFX_LARA_RICOCHET;
	int16_t lara_pistols_overlay_sfx_id = SFX_EXPLOSION1;

	int16_t lara_pistol_shell_sfx_id = SFX_LARA_SHOTGUN_SHELL;
	int16_t lara_shotgun_shell_sfx_id = SFX_LARA_SHOTGUN_SHELL;
	int16_t lara_rope_creak_sfx_id = SFX_LARA_ROPE_CREAK;
	int16_t sample_test_sfx_id = SFX_LARA_BREATH;
	int16_t menu_select_sfx_id = SFX_MENU_SELECT;
	int16_t menu_choose_sfx_id = SFX_MENU_CHOOSE;
	int16_t menu_combine_sfx_id = SFX_MENU_COMBINE;
	int16_t menu_large_medipack_sfx_id = SFX_MENU_MEDI;
	int16_t menu_small_medipack_sfx_id = SFX_MENU_MEDI;

	int16_t bike_idle_sfx_id = SFX_BIKE_IDLE;
	int16_t bike_moving_sfx_id = SFX_BIKE_MOVING;
	int16_t jeep_idle_sfx_id = SFX_JEEP_IDLE;
	int16_t jeep_moving_sfx_id = SFX_JEEP_MOVE;

	int16_t motorboat_idle_sfx_id = 308;
	int16_t motorboat_moving_sfx_id = 307;
	int16_t rubber_boat_idle_sfx_id = 308;
	int16_t rubber_boat_moving_sfx_id = 307;

	int16_t god_head_charge_sfx_id = SFX_GENERIC_NRG_CHARGE;
	int16_t god_head_laser_loop_sfx_id = SFX_BAZOOKA_FIRE;
	int16_t god_head_blast_sfx_id = SFX_DEMIGOD_FALCON_PLAS;
	int16_t god_head_smash_sfx_id = SFX_EXPLOSION2;

	int16_t hydra_smash_sfx_id = SFX_THUNDER_CRACK;
};

struct MOD_LEVEL_RECT_COLOR_INFO {
	uint32_t upper_left_color;
	uint32_t upper_right_color;
	uint32_t lower_right_color;
	uint32_t lower_left_color;
};

struct MOD_LEVEL_BAR_INFO {
	MOD_LEVEL_RECT_COLOR_INFO lower_rect;
	MOD_LEVEL_RECT_COLOR_INFO upper_rect;
	MOD_LEVEL_RECT_COLOR_INFO border_rect;
	MOD_LEVEL_RECT_COLOR_INFO background_rect;
	uint32_t border_size;
	uint32_t x;
	uint32_t y;
	uint32_t width;
	uint32_t height;
	// The stock engine does not place the health bar at a fixed (8,8): it
	// passes `font_height >> 2` for BOTH arguments of DoBar (tomb4.exe
	// 0x47B59F, `MOV ECX,[AltezzaRigaCaratteri]; SAR ECX,2`), and DoBar reads
	// CordX in 640-units but CordY in PIXELS (0x47AF60: CordX and the sizes
	// are multiplied by the screen scale, CordY is added raw). font_height is
	// (H-1)*0.075 px, so the bar sits at x = ((H-1)*0.075)>>2 UNITS and
	// y = the same number of PIXELS - i.e. x drifts inward with resolution
	// (8 at 480 lines, 20 at 1080) while y stays ~9 units. TRNG keeps this
	// (patch 0xBB only overrides a coordinate the level's CUST_BAR sets).
	// True = "use that live formula"; cleared when the manifest or a
	// CUST_BAR line gives an explicit x / y. The health, sprint and air bar
	// read it (the last two since log 986: x = 490 - (font_height >> 2)
	// units, y = font_height >> 2 resp. 3/4 of it in pixels). An explicit y
	// is in 480-units and becomes pixels as TRNG's OrgYUpdated, H / 480
	// truncated (drawbars.cpp BarOrgYPixels).
	bool stock_x = true;
	bool stock_y = true;
	// The manifest gave this bar rect colours of its own: DoBarCustom draws
	// them. Without it the bar is drawn as the game's exe draws it (log 752).
	bool manifest_colors = false;
	// Customize=CUST_BAR's two colours as DoBar gets them (6th and 7th
	// argument). TRNG writes them over the exe's operands at level load
	// (0x100b930a): IdColor1 is the MAIN colour = the 7th argument, IdColor2
	// the 6th.
	bool ng_colors = false;
	uint32_t ng_c1 = 0xFF000000;
	uint32_t ng_c2 = 0xFF000000;
	// FBAR_SOUND_BAR_ANIM: tomb4's DoSlider in DoBar's place, with this mask colour (log 1232).
	bool ng_slider = false;
	uint32_t ng_slider_mask = 0;
};

struct MOD_LEVEL_BARS_INFO {
	MOD_LEVEL_BAR_INFO health_bar;
	MOD_LEVEL_BAR_INFO poison_bar;
	MOD_LEVEL_BAR_INFO air_bar;
	MOD_LEVEL_BAR_INFO sprint_bar;
	MOD_LEVEL_BAR_INFO loading_bar;
	MOD_LEVEL_BAR_INFO enemy_bar;
};

enum LARA_HAIR_TYPE {
	LARA_HAIR_TYPE_DEFAULT = 0,
	LARA_HAIR_TYPE_BRAID,
	LARA_HAIR_TYPE_PIGTAILS,
	LARA_HAIR_TYPE_NONE,
};

struct MOD_LEVEL_LARA_INFO {
	LARA_HAIR_TYPE hair_type = LARA_HAIR_TYPE_DEFAULT;
	int32_t hair_gravity = 10;

	int32_t braid_x = -4;
	int32_t braid_y = -4;
	int32_t braid_z = -48;

	int32_t pigtail_left_x = -52;
	int32_t pigtail_left_y = -48;
	int32_t pigtail_left_z = -50;

	int32_t pigtail_right_x = 44;
	int32_t pigtail_right_y = -48;
	int32_t pigtail_right_z = -50;

	int32_t crawlspace_jump_animation = -1;   // was 421: stock has no crawlspace jump; a manifest or FLEP's patch gives one (log 739)
	int32_t crawlspace_jump_pit_deepness_threshold = (HALF_BLOCK_SIZE + CLICK_SIZE);

	bool use_tr5_swimming_collision = false;
	// TRNG `Customize= CUST_DISABLE_FORCING_ANIM_96` (patch 0x63): a shimmy that can go no further does not put Lara
	// back on the hanging animation (log 1055).
	bool disable_forcing_anim_96 = false;
	bool disable_hardcoded_breath_sound = false;

	int32_t ledge_to_jump_state = -1;
	int32_t ledge_to_down_state = -1;

	bool use_look_transparency = true;   // = the exe's LOOK fade (0x41D0C0; Gold.exe / Himalayan jump over it, log 1086) - log 1184
};

struct TRNG_ENGINE_VERSION {
	uint8_t trng_version_major = 1;
	uint8_t trng_version_minor = 3;
	uint8_t trng_version_maintainence = 0;
	uint8_t trng_version_build = 7;
};


struct MOD_GLOBAL_INFO {
	int32_t manifest_compatibility_version = -1;
	char *game_name = nullptr;
	char *authors = nullptr;
	char *game_user_dir_name = nullptr;
	// The patched exe to read FLEP patches from, for a game that carries them
	// inside its exe. Opt-in per game: see trng_flep_image.h.
	char *flep_exe_file = nullptr;

	uint32_t tr_engine_version = 4;
	bool tr_level_editor = true;   // which exe the game is: the level editor's (every installed game), not the retail one - logs 1079, 1184
	bool tr_times_exclusive = false;
	bool tr_use_adpcm_audio = false;

	// Default to latest known version.
	TRNG_ENGINE_VERSION trng_engine_version;

	// TRNG Stuff
	bool trng_savegames = false;
	bool trng_new_triggers = false; // TRNG (special TRNG flipeffects. Disable if conflicting with FURR)
	bool trng_anim_commands_enabled = false;
	bool trng_timerfields_enabled = false;
	bool trng_rollingball_extended_ocb = false; // TRNG (moveable and regular trigger activation)
	bool trng_statics_extended_ocb = false; // TRNG (touch inflicting poison)
	// Climable pushables (both implementations have different quirks. Will attempt to more accurately recreate them later)
	bool trng_pushable_extended_ocb = false; // TRNG (climable pushables)
	bool trng_switch_extended_ocb = false; // TRNG (custom switch animations)
	bool trng_hack_allow_meshes_with_exactly_256_vertices = false; // TRNG seems to have a special hack which allows meshes of 256 verticies
	bool trng_advanced_block_raising_behaviour = true;   // upstream's carry; outside TRNG games ruled in log 1069 (MovableBlockCollision) - log 1184
	bool trng_pushables_have_gravity = false;
	bool trng_legacy_ng_trigger_behaviour = false;

	bool trep_using_extended_saves = false;

	// Tomo stuff
	bool tomo_enable_weather_flipeffect = false;
	bool tomo_swap_whitelight_for_teleporter = false;

	// Patcher Bug Fixes
	// "Patcher Bug Fixes" (upstream da3b5fbf): the first two are switches to turn the EXE's behaviour off, true = the exe
	// (log 1184); the rest are upstream changes, ruled on in logs 739 and 1183.
	bool grenades_damage_lara = true;   // = the exe: the blast hurts Lara (ControlGrenade 0x429C28: intelligent || slot 0)
	bool spinning_debris = true;   // = the exe: UpdateDebris 0x432DC0 turns every piece and slows it under water; TriggerDebris 0x432D0E
	bool fix_rope_glitch = false;   // was true: the exe has the glitch, FLEP's patch is detected (log 739)
	bool fix_lara_small_switch_rotation = true;
	bool fix_lara_hands_free_flipeffect_bugs = true;

	bool show_logo_in_title = true;   // = the exe: the title draws the logo (0x488ED0) - log 1184
	bool show_lara_in_title = false;
	uint16_t max_particles = 2048; // must stay a power of two, and <= MAX_SPARKS (see types.h)
};

struct MOD_EQUIPMENT_MODIFIER {
	int32_t object_id = -1;
	int32_t amount = -1;
	// A TRNG script's Equipment= record: `amount` is the record's word as
	// written and TRNG's own routine applies it (NGApplyEquipment). A manifest
	// entry leaves this false and sets the count directly, as before.
	bool trng_equipment = false;
};

struct MOD_LEVEL_STAT_INFO {
	uint32_t secret_count = 70;

	MOD_EQUIPMENT_MODIFIER equipment_modifiers[MAX_EQUIPMENT_MODIFIERS];
};

struct MOD_LEVEL_LOCALIZED_STRING_OVERWRITE {
	const char *id = "";
	const char *string = "";
};

struct MOD_LEVEL_LOCALIZED_STRINGS_OVERWRITE_INFO {
	const char *locale_name = "";
	MOD_LEVEL_LOCALIZED_STRING_OVERWRITE *string_remap_table;
};

struct MOD_LEVEL_STRINGS_OVERWRITE_INFO {
	int32_t localized_strings_info_count = 0;
	MOD_LEVEL_LOCALIZED_STRINGS_OVERWRITE_INFO *localized_strings_info;
};

#define DEFAULT_FLARE_LIFETIME_IN_TICKS (30 * 30)

struct MOD_LEVEL_FLARE_INFO {
	uint8_t light_color_r = 128;
	uint8_t light_color_g = 192;
	uint8_t light_color_b = 0;
	int32_t flare_lifetime_in_ticks = DEFAULT_FLARE_LIFETIME_IN_TICKS;
	int32_t light_intensity = 16;
	bool has_sparks = false;
	bool has_fire = false;
	bool sparks_include_smoke = false;
	bool has_glow = false;
	bool flat_light = false;
};

struct MOD_LEVEL_AMMO_INFO {
	bool disable_explosion_sfx = false;

	int16_t damage = 0;
	int16_t poison_damage = 0;
	int16_t explosion_damage = 0;

	int16_t speed = 0;
	int16_t gravity = 0;

	int16_t shots = 1;
	int16_t fire_rate = 0;
	int16_t dispertion = 0;
	int16_t flash_duration = 0;

	int16_t weapon_pickup_amount = 0;
	int16_t ammo_pickup_amount = 0;

	int16_t grenade_timer = 0;

	bool add_pistol_shell = false;
	bool add_shotgun_shell = false;

	bool creates_explosion = false;
	bool creates_super_explosion = false;

	int16_t push_lara_amount = 0;
	int16_t push_target_amount = 0;

	// TRNG-specific
	int16_t trng_trigger_id_when_enemy_hit = -1;
	int16_t trng_trigger_id_at_end = -1;
	int16_t trng_effect = -1;
};

// TRNG `Customize=CUST_WEAPON` (logs 627, 948): the script words TRNG's level
// load writes into the weapon tables, per weapon_types index, as the script
// holds them. -1 = "IGNORE, keep stock" (the script word 0xffff: no other word
// stores as -1). Applied to the live weapons[] table and PistolTable from stock
// copies at every level start (NGApplyWeaponCustomization), so a level without
// the command plays stock. Where each lands is the DLL's map (0x100b989e), see
// there - it differs between the two-gun and the one-gun weapons.
struct MOD_LEVEL_WEAPON_CUSTOMIZATION {
	int16_t sound_for_shot = -1;       // WEAPON_INFO::sample_num
	int16_t frames_for_recharge = -1;  // WEAPON_INFO::recoil_frame (pistols, revolver, uzi only)
	int16_t durate_flash = -1;         // WEAPON_INFO::flash_time
	int16_t max_distance_for_aiming = -1; // in SECTORS: WEAPON_INFO::target_dist = it << 10
	int16_t frame_to_take_weapon = -1; // WEAPON_INFO::draw_frame (one-gun) / PistolTable Draw2Anim (two-gun)
	int16_t random = -1;               // WEAPON_INFO::shot_accuracy
	int16_t v_position_of_weapon = -1; // WEAPON_INFO::gun_height
	int16_t unknown = -1;              // the manual's "Unknown" field: WEAPON_INFO::aim_speed
	int16_t frame_counter = -1;        // PistolTable Draw1Anim2 (two-gun only)
	int16_t frame_min_range = -1;      // PistolTable Draw1Anim (two-gun only)
	int16_t frame_max_range = -1;      // PistolTable RecoilAnim (two-gun only)
	// Read while the game runs, not written into a table (log 1223):
	int16_t flags = -1;                // WEAP_ flags: 1 one shot a press, 2 no change to pistols when empty
	int16_t frame_to_let_weapon = -1;  // the frame undraw_shotgun stows the gun at (shotgun, grenade gun, crossbow; stock 21)
	int16_t orig_x = -1;               // crossbow / grenade gun: added to the projectile's start in Lara's
	int16_t orig_y = -1;               //   right hand (the script's word can never be -1: that is IGNORE,
	int16_t orig_z = -1;               //   so -1 reads as 0 here)
	int16_t orig_orient = -1;          // crossbow / grenade gun: added to the projectile's heading
};

struct MOD_LEVEL_WEAPON_INFO {
	MOD_LEVEL_WEAPON_CUSTOMIZATION weapon_customization[9];

	MOD_LEVEL_AMMO_INFO pistol_ammo_info;
	MOD_LEVEL_AMMO_INFO uzi_ammo_info;

	MOD_LEVEL_AMMO_INFO shotgun_1_ammo_info;
	MOD_LEVEL_AMMO_INFO shotgun_2_ammo_info;

	MOD_LEVEL_AMMO_INFO crossbow_1_ammo_info;
	MOD_LEVEL_AMMO_INFO crossbow_2_ammo_info;
	MOD_LEVEL_AMMO_INFO crossbow_3_ammo_info;

	MOD_LEVEL_AMMO_INFO grenade_1_ammo_info;
	MOD_LEVEL_AMMO_INFO grenade_2_ammo_info;
	MOD_LEVEL_AMMO_INFO grenade_3_ammo_info;

	MOD_LEVEL_AMMO_INFO six_shooter_ammo_info;
};

// TRNG CUST_SET_STILL_COLLISION flag bits (see MOD_LEVEL_MISC_INFO::still_collision_flags).
#define COLL_STATICS          0x0001
#define COLL_DOORS            0x0002
#define COLL_ANIMATINGS       0x0004
#define COLL_PANELS           0x0008
#define COLL_VEHICLES         0x0010
#define COLL_FAKE_WALLS       0x0020
#define COLL_STOP_ON_45_DEGREES 0x0040
#define COLL_FAST_TURNING     0x0080
#define COLL_NO_SPLAT         0x0200
#define COLL_NO_SLIDING       0x0400

struct MOD_LEVEL_MISC_INFO {
	T4POverrideFogMode override_fog_mode = T4P_FOG_DEFAULT;
	// TRNG `PreserveInventory=ENABLED` (NG level-flags bit 0x80,
	// fngl_PreserveInventory): a ResetHUB leaving THIS level keeps Lara's
	// puzzle/key/pickup/examine items instead of zeroing them (log 624).
	bool preserve_inventory = false;

	T4PWeatherType rain_type = T4P_WEATHER_DISABLED;
	T4PWeatherType snow_type = T4P_WEATHER_DISABLED;

	bool draw_legend_on_flyby = false;
	// TRNG CUST_ESCAPE_FLY_CAMERA / CUST_PAUSE_FLY_CAMERA (log 1213): a key that
	// ends the running fly-by, and one that holds it while it is down. The keys
	// are DirectInput codes; Escape and P when the script says IGNORE.
	bool flyby_escape = false;
	uint16_t flyby_escape_key = 0x01;
	bool flyby_pause = false;
	uint16_t flyby_pause_key = 0x19;
	int32_t legend_timer = 150;
	bool lara_impales_on_spikes = false;
	bool enable_ricochet_sound_effect = false;
	// Print the item's inventory name under the pickup shown by TRNG's flipeffect 48
	// with (E)=1. No engine or plugin code of the original does it (logs 471, 473;
	// Paolone's source, log 1024); a frame of Kitten Adventure's bonus level shows it
	// (log 474), so that game's manifest asks for it. The other games' authors print
	// the names themselves where they want them - Goddess of Time's merchant.
	bool caption_scripted_pickups = false;
	bool enable_smashing_and_killing_rolling_balls = false;
	bool enable_standing_pushables = false;
	bool darts_poison_fix = false;
	bool disable_motorbike_headlights = false;
	// TRNG CUST_SET_STILL_COLLISION: a bitmask of COLL_ flags (COLL_STATICS 0x1,
	// COLL_DOORS 0x2, ...) that make Lara stop/splat against those object classes
	// instead of sliding around them. 0 = off (vanilla sliding). See collide.cpp.
	int32_t still_collision_flags = 0;
	// TRNG CUST_SET_STILL_COLLISION's second field, "LowerHeight": how far an
	// obstacle's collision-box TOP must rise above Lara's FEET before the wall
	// stop applies. Below it TRNG falls back to the vanilla sliding push, so a
	// board she brushes with her shins does not read as an impassable wall.
	// `IGNORE` in the script means this default. Transcribed from
	// Tomb_NextGeneration.dll: the settings block is `*[0x10269a65] + 0xB1B`
	// (+0 flags, +2 LowerHeight, +4 per-slot bytes); the default 300 is written
	// at 0x100ba58d, and the runtime test at 0x100c7223 is
	//     (lara_item->pos.y_pos - box_world_ymin) >= LowerHeight
	// with a COLL_NO_SLIDING (0x400) override just below it at 0x100c7255.
	int32_t still_collision_lower_height = 300;
	// TRNG `Customize= CUST_SET_INV_ITEM, <slot>`: the object slots this level
	// marks INVARIABLE - "items that will remain in the inventory after it is
	// used, like the Binoculars" (manual p. 286). One flag per OBJECT SLOT, so
	// the array is exactly as large as the thing it indexes and a level may
	// write as many Customize lines as it likes. Read by remove_inventory_item().
	bool invariable_inventory_slot[NUMBER_OBJECTS] = { false };
	bool always_exit_from_statistics_screen = false;
	// Fix for a fallthrough bug which will vertically warp Lara to the top of a water room
	// if she jumps into it from below. Disabled by default here since certain custom levels
	// depend on this bug to be able to functional correctly.
	bool fix_vertical_water_warp = false;
	// TREP
	bool trep_switch_maker = false;
	int32_t trep_switch_on_ocb_1_anim = LARA_ANIM_HIDDENPICKUP;
	int32_t trep_switch_off_ocb_1_anim = LARA_ANIM_HIDDENPICKUP;
	int32_t trep_switch_on_ocb_2_anim = LARA_ANIM_HIDDENPICKUP;
	int32_t trep_switch_off_ocb_2_anim = LARA_ANIM_HIDDENPICKUP;
	int32_t trep_switch_on_ocb_3_anim = LARA_ANIM_SMALLSWITCH;
	int32_t trep_switch_off_ocb_3_anim = LARA_ANIM_SMALLSWITCH;
	int32_t trep_switch_on_ocb_4_anim = LARA_ANIM_GENERATORSW_ON;
	int32_t trep_switch_off_ocb_4_anim = LARA_ANIM_GENERATORSW_OFF;
	int32_t trep_switch_on_ocb_5_anim = LARA_ANIM_ONEHANDPUSHSW;
	int32_t trep_switch_off_ocb_5_anim = LARA_ANIM_ONEHANDPUSHSW;
	int32_t trep_switch_on_ocb_6_anim = 470;
	int32_t trep_switch_off_ocb_6_anim = 471;

	bool enable_teeth_spikes_kill_enemies = false;

	int16_t static_transparency_glass = 128;
	int16_t static_transparency_ice = 208;
	int16_t damage_static_interaction = 10;
	int16_t poison_static_interaction = 256;
};

struct MOD_LEVEL_INFO {
	MOD_LEVEL_BARS_INFO bars_info;
	MOD_LEVEL_ENVIRONMENT_INFO environment_info;
	MOD_LEVEL_FONT_INFO font_info;
	MOD_LEVEL_CAMERA_INFO camera_info;
	MOD_LEVEL_CREATURE_INFO creature_info;
	MOD_LEVEL_GFX_INFO gfx_info;
	MOD_LEVEL_STAT_INFO stat_info;
	MOD_LEVEL_LARA_INFO lara_info;
	MOD_LEVEL_AUDIO_INFO audio_info;
	MOD_LEVEL_FLARE_INFO flare_info;
	MOD_LEVEL_WEAPON_INFO weapon_info;
	MOD_LEVEL_MISC_INFO misc_info;
	MOD_LEVEL_OBJECTS_INFO objects_info;
	MOD_LEVEL_STATICS_INFO statics_info;
};

struct GAME_MOD_CONFIG {
	MOD_GLOBAL_INFO global_info;

	T4PLevelTable<MOD_LEVEL_INFO> level_info;
};

extern GAME_MOD_CONFIG game_mod_config;

extern void setup_custom_slots_for_level(int32_t level, OBJECT_INFO* current_object_info_array);
extern void assign_slot_for_level(int32_t level, int32_t dest_slot, int32_t src_slot);
// A reassigned slot's OWN anim_index as the level loaded it (-1 if the slot is not reassigned).
extern int32_t T4PlusGetAssignedSlotOwnAnimIndex(int32_t slot);

extern void T4PlusSetupObjectsForLevel(int32_t level, OBJECT_INFO* current_object_info_array);
// Slots whose savegame bits an Enemy= record changed - NEF_SET_AS_CREATURE
// (log 803) or TombFlags (log 804).
extern int32_t T4PlusEnemyChangedSlotCount();
extern bool T4PlusIsEnemyChangedSlot(int32_t slot);
#if T4P_LEGACY_SAVES
extern void T4PlusEnemyChangedSlotsUseStockBits(bool stock);
#endif
// The script took save_position away from a slot that has it in the engine:
// the port carries such an item's position in private chunk 0x846A.
extern bool T4PlusEnemySlotLostSavePosition(int32_t slot);

extern MOD_GLOBAL_INFO *get_game_mod_global_info();

extern MOD_LEVEL_AUDIO_INFO *get_game_mod_level_audio_info(int32_t level);
extern MOD_LEVEL_BARS_INFO *get_game_mod_level_bars_info(int32_t level);
extern MOD_LEVEL_ENVIRONMENT_INFO *get_game_mod_level_environment_info(int32_t level);
extern MOD_LEVEL_FONT_INFO *get_game_mod_level_font_info(int32_t level);
extern MOD_LEVEL_CAMERA_INFO *get_game_mod_level_camera_info(int32_t level);
extern MOD_LEVEL_CREATURE_INFO *get_game_mod_level_creature_info(int32_t level);
extern MOD_LEVEL_GFX_INFO *get_game_mod_level_gfx_info(int32_t level);
extern MOD_LEVEL_LARA_INFO *get_game_mod_level_lara_info(int32_t level);
extern MOD_LEVEL_OBJECTS_INFO *get_game_mod_level_objects_info(int32_t level);
extern MOD_LEVEL_STAT_INFO *get_game_mod_level_stat_info(int32_t level);
extern MOD_LEVEL_FLARE_INFO *get_game_mod_level_flare_info(int32_t level);
extern MOD_LEVEL_WEAPON_INFO *get_game_mod_level_weapon_info(int32_t level);
extern MOD_LEVEL_MISC_INFO *get_game_mod_level_misc_info(int32_t level);
extern MOD_LEVEL_STATICS_INFO* get_game_mod_level_statics_info(int32_t level);

extern MOD_LEVEL_AMMO_INFO *get_game_mod_current_lara_ammo_info(MOD_LEVEL_WEAPON_INFO *weapon_info);

extern MOD_LEVEL_OBJECT_CUSTOMIZATION *get_game_mod_level_object_customization_for_slot(int32_t level, int32_t slot);
// The current level's Enemy= damage `field` (1..3) of a slot, or `stock` when
// its script sets none.
extern int16_t get_game_mod_enemy_damage(int32_t slot, int32_t field, int16_t stock);

extern bool LoadGameModConfigFirstPass();
// The folder of every game's saves folder: <data folder>/game_data/, or config.ini's [paths] game_data (log 1278).
extern std::string T4PGameDataRoot(std::string* problem);
extern void LoadGameModConfigSecondPass();

extern void T4PlusLevelReset();
extern void T4PlusLevelSetup(int32_t current_level);
extern void T4PlusEnterLevel(int32_t current_level, bool initial_entry);
extern void T4PlusInitializeLara();
extern void T4PlusCleanup();
extern void T4PlusInit();

extern bool is_mod_trng_version_equal_or_greater_than_target(
    uint8_t target_major_version,
    uint8_t target_minor_version,
    uint8_t target_maintainence_version,
    uint8_t target_build_version);
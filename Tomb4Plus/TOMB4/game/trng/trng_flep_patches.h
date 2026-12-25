#pragma once
#include <stdint.h>

// FLEP binary patches baked into a game's patches.bin (a patched tomb4.exe
// image, file offset == RVA for the parts we read). These are per-GAME
// authoring choices applied by the FLEP toolchain, NOT TRNG-global behaviour:
// e.g. MatM's patches.bin keeps every stock byte below, ABC patches them all.
// Detection reads the game's own patches.bin once and keys each feature on the
// exact patched bytes, so any game shipping the same patch gets the behaviour
// and every other game keeps stock - no level-specific hacks.
//
// Current inventory (see port-changes.md "FLEP HUD ammo counter" and
// "Lucille grenade ballistics"):
//  * DrawGameInfo hook at exe site 0x45223d -> HUD ammo counter + flare timer
//    (trampoline body lives IN patches.bin at VA - 0x750000).
//  * FireGrenade/ControlGrenade family - ABC's "coal" ballistics:
//    - FireGrenade AMMO2/AMMO3 item_flags[0] remaps (stock 2/3; ABC 4/5),
//    - initial grenade hit_points (the 120-frame fuse; ABC 0 = contact only),
//    - the above-water gravity add removed (coals fly straight),
//    - the "type 4 only" floor/ceiling-contact explosion gate NOPed
//      (every grenade type bursts on crossing geometry).
// One rule of FLEP's "Vertex shader" patch (log 736): a 20-byte record of the
// table at 0x816F6C, 64 of them, each one FLEP patch ("Vertex shader rule N")
// whose parameters are the fields below. A rule names a subject and says how
// to recolour its vertices. `type` 0 = the rule is not used.
//   type 1  a ROOM's static light (prelight): desc1 = mask of room FLAGS (any
//           bit matches), desc2 = room number; each -1 = any
//   type 2  a room's WATER effect (the surface's choppy light and the caustic
//           shimmer of shore vertices): same subject fields; `op` says how the
//           recoloured effect joins the vertex's dynamic light
//   type 3  a lit MESH (a moveable's, Lara's, an effect's): desc1 = slot,
//           desc2 = mesh number - both as the draw site sets them (log 898)
//   type 4  a PRELIT mesh (a static's own colour): desc1 = slot (log 898)
//   type 5  the DYNAMIC light on a static ("Add dynamic lighting to statics"):
//           desc1 = static slot; `op` as for type 2
// blend1/colour1 then blend2/colour2 are applied to the subject's colour:
//   -1, 0 none   1 multiply   2 screen   3 darken (min)   4 lighten (max)
//   5 difference
// op: -1, 0 = the effect is dropped   1 = added   2 = subtracted.
// The colour bytes pair with the vertex colour's bytes in MEMORY order, i.e.
// colour[0] with BLUE, [1] green, [2] red.
struct NG_FLEP_VS_RULE {
	int16_t condition;   // +0  a TriggerGroup, performed every game cycle (NGFlepVertexShaderCycle), -1 = none
	int8_t level;        // +2  -1 = every level
	int16_t desc1;       // +4
	int16_t desc2;       // +6
	uint8_t type;        // +8
	int8_t blend1;       // +9
	int8_t blend2;       // +10
	int8_t op;           // +11
	uint8_t colour1[4];  // +12
	uint8_t colour2[4];  // +16
};

// One parameter block of FLEP's "Extended steam / smoke emitter OCBs" stub: the
// thirteen values it pushes, plus the spawn mask of its first half (log 1025).
struct NG_FLEP_EMITTER_BLOCK {
	bool present;
	uint8_t mask;             // `test al,imm8` at 0x436148
	uint8_t start[4];         // B, G, R, ColFadeSpeed
	uint8_t end[4];           // B, G, R, FadeToBlack
	uint8_t blend, life;
	uint8_t size_low, size_high;
	uint8_t scalar, rotation;
	uint16_t flags;
	uint8_t sprite;
	int8_t horizontal_speed;
	uint8_t friction;
	int32_t gravity;
	int8_t max_yvel;
};

struct NG_FLEP_EXE_PATCHES {
	bool checked;

	// DrawGameInfo hook: ammo number under the health bar + flare burn timer.
	bool hud_ammo_counter;
	bool hud_flare_timer;
	// The patch's own operands (log 1230): the text colour of the ammo number, the one at
	// or under the limit, the limit, the countdown's colour. FLEP's defaults, which Another
	// Bloody Christmas keeps; Cleopatra's number is colour 2, white.
	uint8_t hud_ammo_color;
	uint8_t hud_ammo_low_color;
	int8_t hud_ammo_low_limit;
	uint8_t hud_flare_color;

	// FireGrenade's item_flags[0] per ammo (stock 2 / 3). Type 4 explodes on
	// floor contact with a fire trail and dies after one bang; type 5 misses
	// the flash gates and is a plain damaging explosive.
	uint16_t grenade_ammo2_type;
	uint16_t grenade_ammo3_type;
	// Initial grenade hit_points - the fuse. Stock 120 (~4 s); 0 = never
	// timer-explodes, bursts only on contact.
	uint16_t grenade_fuse;
	// The SAS's grenade fuse (SasFireGrenade 0x40DBDB, same instruction). FLEP's
	// Weapon Customizer parameter "Common - Grenade Timer" writes BOTH sites
	// (ABC: 0 at both), and eSSe moves record byte 62 into both (log 952).
	uint16_t sas_grenade_fuse;
	// ControlGrenade's above-water `fallspeed += 3` removed: straight flight.
	bool grenade_no_gravity;
	// ControlGrenade 0x42966E: `mov ax,[edi+1Eh /*speed*/]` replaced by `mov
	// ax,0` - FLEP's Weapon Customizer parameter "Disable Grenade Rotation".
	// The tumble above water is skipped (`cmp ax,0 / je`); the underwater
	// branch has its own load and still turns (TRBiohazard; log 738). ABC
	// wrote 0 into the same parameter instead of FLEP's documented value, which
	// is not this instruction but two stray `add [eax],al` - not matched here.
	bool grenade_no_rotation;
	// ControlGrenade's `item_flags[0] == 4` gate before the floor/ceiling
	// contact check NOPed: EVERY type takes that path (and skips the normal
	// DoProperDetection bounce), so any grenade bursts on crossing geometry.
	bool grenade_contact_explode_all;

	// FireCrossbow's item_flags[0] for W_AMMO1 (stock 1 = plain bolt; ABC 3 =
	// EXPLOSIVE - the level's normal bolts explode, including the Lucille's
	// coals fired through the crossbow-grenade system).
	uint16_t crossbow_ammo1_type;

	// AhmetControl's death block (stock: a dead Ahmet re-holds its death anim's
	// last frame forever and ExplodeAhmet() burns the corpse every frame - the
	// City of the Dead eternal fire). ABC patches both halves out, which is why
	// its killed Ahmet reskins leave a quiet corpse and no flame (checked in play
	// against two walkthrough videos of level 4's arena fight):
	//  * 0x4010e7: the state==7 branch jumps PAST the last-frame re-hold,
	//    straight to AnimateItem (je +0x42 -> +0x3d),
	//  * 0x40111e: the `call ExplodeAhmet` (0x401720) is NOPed.
	bool ahmet_no_death_freeze;
	bool ahmet_no_death_flames;

	// lara_col_hang 0x425e9f: the JNZ enforcing "climb up only on frame 21 of
	// the grab anim" NOPed - Lara can pull up from any frame of the hang (no
	// climb-up delay). The shimmy/corner half at 0x425dc3 keeps its stock
	// frame gate in every scanned game. Present in 5 of the 6 installed
	// patches.bin (all but Cleopatra's Tomb).
	bool hang_climb_any_frame;
	// lara_col_hang 0x425ed9 -> trampoline (found at VA 0x814fb0 in every
	// carrier): the crawlspace pull-in window `front_floor - front_ceiling >=
	// -256` is widened to >= this value (ABC -351, i.e. openings down to
	// 762-351 = 411 units instead of 506), the duck input flag is FORCED on
	// (so no key needed), and in the widened band the left/right ceiling
	// probes are skipped. Stock: -256 (-CLICK_SIZE), meaning "not patched".
	// Carriers: ABC, TheCursedConundrum, Cleopatra's Tomb, Mists of Avalon.
	int32_t hang_pullup_min_gap;

	// GetOnJeep 0x466470: stock `test al,40h; jnz +0xc; cmp
	// [GLOBAL_inventoryitemchosen],ebx(=PUZZLE_ITEM1); jnz fail` - ACTION or
	// choosing the ignition key from inventory starts the mount test. Patched:
	// `or ebx,-1; test al,40h; nop x5` and the trailing jnz flipped to jz -
	// ACTION alone is required AND sufficient (the key register becomes
	// NO_ITEM, so the inner chosen==key test compares NO_ITEM==NO_ITEM and
	// mounts immediately; have_i_got_object(-1) is 0, so the "open inventory
	// at the key" path never fires). Carriers: Kitten Adventure,
	// TheCursedConundrum.
	bool jeep_no_key;
	// JeepCollision mount tail 0x466418 / dismount 0x466ecc: the
	// `call S_CDPlay(98/110, loop)` NOPed. The CurrentAtmosphere /
	// IsAtmospherePlaying stores just above each call are NOT patched, so the
	// atmosphere variable still switches - only the immediate play is
	// suppressed. Carriers: Kitten Adventure, MatM (both sites in both).
	bool jeep_no_mount_track;
	bool jeep_no_dismount_track;

	// The BAT pair, both keyed on the bat item's own OCB (`[esi+0x2c]` =
	// trigger_flags), and both reached by a jmp out of stock .text into the
	// patch section:
	//  * InitialiseBat 0x402a1c -> 0x818a50: OCB != 0 starts the bat at
	//    anim_index + 0 in state 1 (already FLYING) instead of the vanilla
	//    anim_index + 5 / state 6 (hanging from the roost). OCB == 0 keeps
	//    vanilla exactly.
	//  * BatControl 0x402bf4 -> 0x818a72: the `violent` argument of BOTH
	//    GetCreatureMood and CreatureMood becomes (OCB != 0) instead of the
	//    stock constant 0.
	// The two stubs are byte-identical in every carrier (displacements
	// included - the patch always lands at the same VAs), so one signature
	// each identifies them exactly. Carriers: TRBiohazard (baked into its
	// tomb4.exe .flep section - it ships no patches.bin), plus ABC, Mists of
	// Avalon, Louvre Galleries and Cleopatra's Tomb via patches.bin.
	bool bat_ocb_flying_start;
	bool bat_ocb_violent_mood;

	// tomb4.exe's classic-font colour palette, `VetColoriFont` at VA 0x4ADEE8
	// (named and annotated in the SDK's Tomb4Data.txt): TEN PAIRS of
	// {main, border} colours, one pair per PrintString colour index, so shade
	// `i` is entries [2i] and [2i+1]. Each entry is a dword in 0x00BBGGRR
	// order - confirmed twice over, once against the stock values our own
	// ShadeFromTo[] already carries (entry 12 `0x4080C0` = the (192,128,64)
	// gold of the options title) and once against what a patched game visibly
	// draws (Mists of Avalon's entry 10 `0xB4B464` = the (100,180,180)
	// turquoise of its inventory item names).
	//
	// Two of the installed games rewrite it through FLEP: Mists of Avalon
	// (16 of 20 entries) and Kitten Adventure (10). Everything else ships it
	// stock. `font_colors_patched` is false unless the file's table actually
	// differs from the stock one, so a game that ships a patches.bin without
	// touching the palette changes nothing.
	bool font_colors_patched;
	uint32_t font_colors[20];

	// tomb4.exe's flare HOLDING-STATE table at VA 0x4AB988 (CheckForHoldingState
	// 0x42D9B0): the Lara states in which a lit flare keeps the left arm, so the
	// body animation drives only the right. Stock = HoldStates[] in larafire.cpp
	// (17 states, -1 terminated). Two installed games (ABC, Cleopatra's Tomb)
	// patch entry 1 AS_RUN -> 2 (a duplicate AS_STOP): their Lara lowers the
	// flare while running. Flagged only when the file's table differs (log 659).
	bool hold_states_patched;
	int16_t hold_states[24];

	// ControlSprinkler 0x417E90 - the immediates FLEP's effect-parameter patch
	// (FlexiblePatcher patch 2) rewrites; stock values in brackets. Easter
	// Gardens: forever, 4 sparks, 55 / 126+ / 185+ (blue), -188, friction 6.
	//  * 0x417EBE `inc eax` NOPed: item_flags[0] never counts, so the sprinkler
	//    never reaches its 600-frame wind-down or 1200-frame stop [counts].
	bool sprinkler_runs_forever;
	uint8_t sprinkler_sparks;         // 0x417FAA loop count [3]
	uint8_t sprinkler_spark_r;        // 0x417FC8 sR [0x70]
	uint8_t sprinkler_spark_g_base;   // 0x417FD3 sG = base + (rand & 0x1F), byte add [0x80]
	uint8_t sprinkler_spark_b_base;   // 0x417FE9 sB, likewise [0x80]
	int32_t sprinkler_spark_yvel;     // 0x41803F Yvel = this - (rand & 0x1F) [-32]
	uint8_t sprinkler_spark_friction; // 0x4180B7 [4]
	int32_t sprinkler_spark_gravity;  // 0x4180D2 Gravity = this + (rand & 0x3F) [0x40]
	// GetTargetOnLOS 0x44D44B: sparks of a bullet's wall ricochet [8].
	uint8_t ricochet_sparks;

	// --- Crawl pickup (FlexiblePatcher patches 216 and 34; log 680) ---
	// PickUpCollision 0x457101: stock sends a CRAWLING Lara to AS_DUCK first.
	// Patched (a jump into the patch area), anything but a flare or a torch is
	// aligned in place (AlignCrawlPickupPosition) and picked up with this
	// animation (292), current state AS_PICKUP. 0 = stock.
	int16_t crawl_pickup_anim;
	// The pickup moments added for that animation (frame offsets from its
	// frame_base; 216 adds +22 at 0x4571D3, 34 adds +20 at 0x4571E1).
	uint8_t crawl_pickup_frame_count;
	uint8_t crawl_pickup_frames[4];
	// AnimateLara's ACMD_FREEHANDS 0x4307D4 (patch 34): gun_status is left alone
	// while goal_anim_state == AS_ALL4S, so the hands stay busy back in the crawl.
	bool freehands_keep_in_crawl;
	// lara_default_col 0x4287C6 (patch 332): its GetLaraCollisionInfo tail jump is
	// redirected to the plugin's GetLaraCollisionInfoAndTiltHer, which tilts Lara
	// to the slope during the crawl pickup animation (only with a crawl pickup).
	bool crawl_pickup_tilt;
	// PickUpBounds 0x4ADB08 (patch 332 widens x_rot and z_rot to +-8192 so a
	// tilted, crawling Lara still passes TestLaraPosition) - and with it the
	// plugin copies Lara's x/z tilt onto the item while aligning her.
	bool pickup_bounds_patched;
	int16_t pickup_bounds[12];

	// --- Stack pickup (FlexiblePatcher patch 228; log 680) ---
	// PickUpCollision's AddDisplayPickup sites 0x45727C (and underwater
	// 0x456D74) call a routine that also collects every other pickup in the
	// room within +-radius x/z and +-128 y. 0 = stock.
	int32_t stack_pickup_radius;

	// --- Small FLEP patches (log 681); FlexiblePatcher numbers in brackets ---
	// [170] the burning torch's flame particle every frame instead of every 8th:
	// the `test al,7; jnz` gate NOPed for the torch in Lara's hand (0x41F8EA)
	// and for one lying on the floor (0x41FBFF).
	bool torch_flame_every_frame_held;
	bool torch_flame_every_frame_floor;
	// [174] VetSfxFootStep 0x4ABF3C: footstep sound per floor material (16 bytes,
	// SFX_FOOTSTEPS_MUD + n). [175] AddFootprint 0x4377FA: the "no sound on
	// materials 6/5/11" test NOPed.
	bool footstep_table_patched;
	int8_t footstep_table[16];
	bool footstep_sound_all_materials;
	// [31] lara_as_surftread 0x4319DD `cmp cx,ib`: JUMP frames before a dive [10].
	int16_t dive_jump_frames;
	// [159] LaraControl 0x43031A: the surfacing breath (SoundEffect 36) NOPed.
	bool no_surfacing_breath;
	// [48] DoFlareLight 0x42F0F6/0x42F148/0x42F198: no ignition ramp - below this
	// age the light is off on half the frames, else full - and in the dying window
	// the dim branch becomes "light off". 0 = stock.
	int32_t flare_flicker_age;
	// [217] MoveCamera 0x44273F: the "Lara unchanged -> reuse the ideal position"
	// cache is jumped over, so the camera is recomputed every frame.
	bool camera_never_cached;
	// [33] lara_as_all4s 0x421040 -> the patch's own version: the crawlspace jump
	// needs the floor 768 ahead >= min_pit and the floor 256 ahead > min_near,
	// then plays anim in state. anim 0 = stock (no FLEP crawlspace jump).
	int16_t crawl_jump_anim;
	int16_t crawl_jump_state;
	int32_t crawl_jump_min_pit;
	int32_t crawl_jump_min_near;
	// [316] WATERFALLMIST: its control 0x436FAA runs only while the item is
	// triggered, and the object saves its flags (InitialiseObjects 0x45DCEC).
	bool waterfall_mist_needs_trigger;
	// The older crawl pickup (Quest of Gold): every item, flares and torches
	// included, placed by the stock AlignLaraPosition.
	bool crawl_pickup_all_items;
	int16_t lara_air_max;       // 0x430475 [1800]
	int16_t lara_air_start;     // 0x45B3D8 [1800]
	int16_t lara_air_refill;    // 0x430471, per frame at the surface [10]
	// A gfLevelFlags bit: on such a level air does not drain and the bar is hidden.
	uint16_t lara_air_exempt_level_flag;
	int32_t flare_lifetime;     // 0x42F0AA [900]
	// DoGrenadeDamageOnBaddie's `push 1Eh` (0x42B2FB): the hit points an
	// explosion takes. eSSe's "ExplosiveDamage" writes it per level (record
	// +55; 0 in seven AoD Redux levels) - log 793. Read for a non-TRNG game.
	int32_t explosive_damage;   // 0x42B2FC [30]
	int16_t flare_pickup_amount; // 0x43E592 [12]
	int16_t grenade_speed;      // 0x429305 [128]

	// --- Exe-carried patches decoded in log 702 (Quest of Gold; AoD Redux and
	// Himalayan carry the same code but do not opt in) ---
	// lara_as_duck 0x420E70 -> a replacement: SPRINT while crouched and still
	// starts the crouch roll (anim crouch_roll_anim, frame_base, state left to
	// AnimateLara) when LaraFloorFront stays within +-range at every probe
	// distance start, start+step, ... <= limit. Its crawl branch also drops the
	// stock `flare_age < 900` cap (age != 0 only). anim 0 = stock.
	int16_t crouch_roll_anim;
	int32_t crouch_roll_probe_start;
	int32_t crouch_roll_probe_step;
	int32_t crouch_roll_probe_limit;
	int32_t crouch_roll_probe_range;
	// TriggerRicochetSpark 0x433FC6: after a spark burst (num > 0, not smoke
	// only) SoundEffect(this, last spark, 0). -1 = stock (no sound there).
	int16_t ricochet_spark_sfx;
	// The inventory's "%d x %s" count line 0x43C9E7: a medipack shown with a
	// count draws the health bar, flashing below 251 hp like the HUD's.
	bool inv_medipack_health_bar;
	// S_UpdateInput 0x475DD3: weapon hotkeys 1-6 are skipped while Lara is not
	// under player control (the exe's `FadeScreen` is bDisableLaraControl).
	bool weapon_hotkeys_need_control;
	// DoStatScreen 0x47AAB7: "Ammo Used" reads "%d (%d hits)" with AmmoHits.
	bool stats_ammo_hits;
	// DoStatScreen 0x47AB6D: an extra row, savegame.Level.Kills, labelled with
	// the exe's own string. Empty = stock.
	char stats_kills_label[32];

	// --- Patches the port used to apply in EVERY game (log 739) ---
	// Each is an upstream Tomb4Plus "fix" of stock behaviour that FLEP offers
	// as a patch. Stock is the default here; the flag is set from the image.
	// Fix Medipack Hotkeys bug, 0x475F44: the heal sound and the "Health Packs
	// Used" count on EVERY hotkey use. Stock: only when the heal overshoots
	// 1000 (a small medipack at 500 hit points or less is silent and uncounted).
	bool medipack_hotkey_always;
	// Fix hysteresis in one click deep water, 0x43008E jge -> jg: wading ends at
	// a water depth of exactly 256 too. Stock: only below 256.
	bool wade_exit_at_one_click;
	// Fix Lara's crowbar door positioning: CrowbarDoorPos.z, data 0x4ACC80.
	// Stock 256, the patch 140.
	int32_t crowbar_door_z;
	// Fix multi-mesh inventory item drawing, 0x43BD24 `shl eax,19h` -> 18h: the
	// alpha of an inventory item's later meshes. Stock shifts the already
	// doubled shade by 25, losing its top bit.
	uint8_t inventory_mesh_alpha_shift;
	// Fix bridge bug, 0x4553A1 / 0x4553C3 NEG -> NOT in the tilted bridges'
	// offset routine (facing 0 / facing -0x4000). Stock NEG gives 0 instead of
	// 1023 on the sector's edge.
	bool bridge_offset_not_x, bridge_offset_not_z;
	// Corner shimmy without pressing Action, 0x4269EF: SetCornerAnim's IN_ACTION
	// test NOPed. Stock drops Lara when Action is released during the corner.
	bool corner_shimmy_no_action;
	// Fix flashes, 0x476FBC: a shadow bulb's darkening value is clamped to >= 0.
	// Stock subtracts the negative value, brightening past 255.
	bool shadow_bulb_clamp;
	// Fix flipmap lighting, 0x44BD1A: items of a flipped room get
	// il.room_number = 255, so their light list is rebuilt.
	bool flipmap_light_reset;
	// Fix rope glitch, 0x423F50: ApplyVelocityToRope sign-extends the velocity
	// (`movsx ecx,cx`). Stock zero-extends it.
	bool rope_velocity_signed;
	// Rotate debris, 0x48796F: DrawDebris turns each piece by its YRot / XRot.
	// Stock only translates.
	bool debris_rotates;
	// The three hair patches. Stock picks a hair node's behaviour from Lara's
	// water status (switch table 0x420680); see HairControl.
	//  - Fix hair while wading (table entry 4 -> the above-water case),
	//  - Hair collision with floor (0x420474: snap to the floor when at most
	//    256 below it),
	//  - Accurate hair mesh collision (0x42043C: per node, by the node's own
	//    height against the water).
	bool hair_wade_as_above_water, hair_floor_snap, hair_per_node_water;
	// Fix wade snap, 0x42801F (lara_col_back) / 0x428103 (lara_col_stepright):
	// wading, a step down of 50 or more lowers Lara 50 a frame (not in a room
	// with flag 4). Stock adds the whole difference at once.
	bool wade_step_down_back, wade_step_down_side;
	// Fix Lara's backstep down animation, 0x427FD9: the right-foot step-down is
	// chosen for frames start..end of the CURRENT animation (parameters at
	// 0x84D3A0 / A1). Stock tests absolute frames 964..993.
	bool backstep_frames_patched;
	uint8_t backstep_start_frame, backstep_end_frame;
	// Fix Sarcophagus pickups, 0x457D8E: the reveal tests the sarcophagus's OWN
	// animation frame 113. Stock tests Lara's, for every sarcophagus in range.
	bool sarcophagus_own_frame;
	// Fix sector boundaries (hooks in GetFloor 0x449920.., GetWaterHeight
	// 0x449B4D.., GetWaterDepth 0x432802..): comparisons against the sector's
	// real floor / ceiling (slopes and splits) instead of its height byte.
	bool sector_boundary_fix;
	bool sector_boundary_detected;   // what the game's image says, before any debug override
	// The shadow patches: "Smooth shadows" (S_PrintShadow 0x485480 replaced by
	// a sprite shadow) and "tomb4 circle shadow" (0x485499; its parameters).
	// Stock is the octagon.
	bool shadow_smooth, shadow_circle;
	// The "Smooth shadows" routine, read from the image (logs 815, 964): FLEP's
	// (patch area 0x814300 - 23 games) or TREP's copy of it (AoD Redux and
	// Himalayan Mysteries, 0xC45FE0). One layout up to the per-quad colour code:
	//   size      stub+0x34 / +0x6C `mov eax, magic`, +0x43 / +0x73 `sar edx, n`:
	//             extent * size * magic >> (32 + n) - FLEP 0x76666667 >> 6
	//             (about / 138.4), TREP 0x66666667 >> 6 (/ 160); stock octagon / 192
	//   joint     stub+0xE8   `push imm8` to GetLaraJointPos                      [7, torso]
	//   elevation stub+0x159  `add eax, imm8` on the floor height                [-16]
	//   tail      stub+0x15C  `jmp`: darkness `mov ecx, imm32` at tail+0x18, the value
	//             darkness - (floor - item y) / 8, clamped to 0..darkness, stored
	//             into the ALPHA byte of the colour dword (`mov [0x4B1B3B], cl`, +0x37)
	//   sprite    stub+0x338  `add eax, imm8` after DEFAULT_SPRITES' mesh_index  [14]
	//   colour    stub+0x350  `mov edi, 0x4B1B38` - the dword (RGB 0 in every image)
	// Then the routines part:
	//   FLEP  stub+0x41D `mov ebp, [darkness]; sub ebp, eax`: the value is also
	//         the RGB (poked into its own `mov eax, 0C8C8C8h`); a dying item's RGB
	//         is darkness - after_death; draw type 5 (FLEP's SRCALPHASAT /
	//         INVSRCCOLOR: destination x (1 - colour)); specular 0xFFFFFFFF, never
	//         added - the exe draws its blend types in the additive case, which
	//         turns SPECULARENABLE off (0x47F336)
	//   TREP  stub+0x424 `and edx, 0FFFFFFh`: the corners are BLACK with the value
	//         as their alpha; a dying item's alpha is 0x80 - after_death (the
	//         `mov eax, 80000000h` at stub+0x457); draw type 3 (SRCALPHA /
	//         INVSRCALPHA, the texture's alpha modulated by the corner's)
	//   both  `push 0` single-sided to AddQuadSorted.
	// Mists of Avalon: sprite 19. Louvre: darkness 100. BtB 2024: sprite 22.
	// Redux: sprite 21, darkness 180; Himalayan: sprite 19, darkness 180.
	bool shadow_smooth_read;
	bool shadow_smooth_value_in_rgb;     // FLEP; TREP puts it in the alpha
	int32_t shadow_smooth_sprite, shadow_smooth_elevation, shadow_smooth_darkness;
	int32_t shadow_smooth_joint, shadow_smooth_dying_base, shadow_smooth_drawtype, shadow_smooth_double_sided;
	uint32_t shadow_smooth_size_magic, shadow_smooth_rgb;
	int32_t shadow_smooth_size_shift;
	uint8_t shadow_circle_divisor;
	uint32_t shadow_circle_inner, shadow_circle_outer;   // ARGB as the stub pushes them

	// FLEP's extra BLENDING MODES (log 735). Stock tomb4 draws an object
	// texture whose attribute is 0 (bucket), 1 or 2 (sort list) and DROPS every
	// face with a higher one (`cmp reg,2 / jg skip` in the room loop 0x470BE3 /
	// 0x470C6B and in phd_PutPolygons 0x47BF7B / 0x47C5EB); HWR_DrawSortList
	// 0x47F170 switches on types 0..7. The patch - byte-identical in all ten
	// installed patches.bin - raises those limits to 13 and gives the switch a
	// new table whose entries for types 2, 5 and 8..13 are stubs that POKE two
	// D3DBLEND values into the stock ADDITIVE case (the `push 2` operands at
	// 0x47F317 SRCBLEND / 0x47F326 DESTBLEND) and jump to it. So such a type is
	// drawn exactly like an additive face - no Z write, no alpha test, no
	// specular - with its own blend factors:
	//    5 "subtract"  SRCALPHASAT / INVSRCCOLOR      8 "exclude"  INVDESTCOLOR / INVSRCCOLOR
	//    9 "screen"    SRCCOLOR    / INVSRCCOLOR     10 "lighten"  ONE          / INVSRCCOLOR
	//   11..13 poke 0 / 0, which is no D3DBLEND value - what the original shows
	//   for those is not known, so they are NOT drawn here (no installed level
	//   uses one).
	// Everything is READ from the image, so a game without the patch keeps the
	// stock limits and another build of it brings its own factors.
	uint8_t blend_room_max_type;   // highest attribute a room face is drawn with [2]
	uint8_t blend_mesh_max_type;   // the same for a mesh face (phd_PutPolygons) [2]
	uint16_t blend_stub_mask;      // bit t: HWR_DrawSortList's case t is a FLEP stub
	uint8_t blend_src[16];         // D3DBLEND values of those stubs
	uint8_t blend_dst[16];
	// The second (blended) pass of DrawSortList, 0x47EF8C / 0x47EFD5: the types
	// the patch admits beside the stock 2, 3, 6, 7.
	uint16_t blend_pass2_mask;
	// AddTriClippedSorted 0x481D16 / AddQuadClippedSorted 0x4823D1: the types
	// that skip the volumetric fog like type 2 does.
	uint16_t blend_nofog_mask;

	// "Enable DOT3 bump mapping" (log 1322): the bump pass is a dot product of
	// the bump page and the vertex colour - shaders/fs_vtl_tex_bump_dot3.sc.
	bool bump_dot3;

	// "Sample rate" (log 1322): the rate the exe makes its sound buffers at and
	// takes every sample's data for, whatever the sample's header says. 0: stock,
	// 22050. The 16 Beyond the Basics games: 44100.
	int32_t sample_rate;

	// "Remap regenerating pickups array": Uzi ammunition comes back as well.
	bool regenerating_uzi_ammo;

	// "Vertex shader base" (hook 0x470B13 and ~57 more sites into the block at
	// 0x8161A0): the rule table is live. Rules are copied from the image.
	bool vertex_shader_base;
	bool vertex_shader_conditions;   // some rule has a condition
	NG_FLEP_VS_RULE vertex_shader_rules[64];
	// "Add dynamic lighting to statics" (0x47B9F0 / 0x47BB0C -> 0x84C79D /
	// 0x84C829, which call the plugin's C routine calculate_static_vertex_light):
	// flares, gun flashes and every other dynamic light fall on static meshes,
	// and type-5 rules say how per static slot. Stock: statics take no dynamic
	// light at all.
	bool static_dynamic_lighting;

	// FLEP "Enable new blending modes for particles" (log 737) - the black
	// smoke patch. Stock: S_DrawDrawSparks draws a spark with `TransType ? 2 :
	// 1` (0x4861E0: test bl,bl / setne dl / inc edx), so the three smokes
	// created with TransType 3 - SMOKE_EMITTER_BLACK 0x4361FA, the explosion
	// smoke 0x434AA4 and its end 0x4348F8 - are ADDITIVE like any other spark
	// and cannot darken anything. The patch makes the drawer use TransType AS
	// the draw type (movsx dx,bl) and those three immediates 5, the subtract
	// mode of the blending-modes patch. All four are read from the image; a
	// game without the patch keeps the stock additive smoke.
	bool spark_transtype_is_drawtype;
	uint8_t smoke_black_transtype;          // [3]
	uint8_t explosion_smoke_transtype;      // [3]
	uint8_t explosion_smoke_end_transtype;  // [3]

	// ---- log 741: FLEP patches the port did not have at all (the NEVER list of
	// docs/flep-patch-census.md). Each is read from the game's image; stock in
	// brackets. Also read from a hand-patched exe (TREP carries several).

	// "Inventory Customizer - Shotgun 6x Divider OFF" (0x43B3EB / 0x43B418): the
	// stock inventory's ammo list counts raw shells, not shells / 6. [false]
	// Dead under ClassicInventory, which has its own divider.
	bool inv_shotgun_no_divider;
	// "Weapon Customizer - Enable Shotgun Gunflash" (0x439568 -> 0x439501 ->
	// stub): SetGunFlash draws a flash mesh for the shotgun at {0, y, z}. [off]
	bool shotgun_gunflash;
	int16_t shotgun_gunflash_y;
	int16_t shotgun_gunflash_z;
	// "Enable GAME OVER" (S_DrawHealthBar 0x47B590 -> stub): while Lara is dead
	// and the health bar is in its "on" flash phase, print the script string
	// centred on the screen. The value is the string's index; 0 = off. [0]
	int32_t game_over_string;
	// "Disable add-on gun sound": the SoundEffect(105 EXPLOSION1) beside each
	// shot is NOPed - shotgun 0x4290E0, right hand 0x42BCFE, left hand 0x42BF14.
	bool no_shot_thump_shotgun;
	bool no_shot_thump_right;
	bool no_shot_thump_left;
	// "Old-skool teeth spikes" (0x4160ED, `jge` NOPed): a Lara killed by teeth
	// spikes is impaled at any height above the floor, not only within 50. [false]
	bool spikes_impale_any_height;
	// "Change healing system" / the Customizer's medipack values: what a small
	// and a large medipack add, from the inventory (0x43E2E8, 0x43E329) and from
	// the hotkeys 0 and 9 (0x475F35, 0x475FCC). [500, 1000, 500, 1000]
	// The inventory pair is dead under ClassicInventory (its own HealthData).
	int16_t medi_small_inv_heal;
	int16_t medi_large_inv_heal;
	int16_t medi_small_hotkey_heal;
	int16_t medi_large_hotkey_heal;
	// "Remap bubble array" (0x43917B): the size of the bubble array. [40]
	int32_t max_bubbles;
	// "Global [Kills] Statistics entry" (0x451D25 NOPed): DoLevel no longer
	// zeroes savegame.Level.Kills at a level start. [false] The NOPed store is a
	// dword and also covers Level.Secrets / HealthUsed (TRNG's 16-bit secrets
	// mask). The DLL never clears that mask itself (log 810: its only accesses
	// are flipeffect 404 at 0x100a8157), so in the original a secret NUMBER
	// found once stays found for the rest of the game. That is a side effect of
	// the patch, not its purpose, and it is NOT followed: the mask is cleared
	// per level as in stock (Mists of Avalon gives two pickups in two levels
	// the number 2; the original loses the second).
	bool stats_kills_global;
	// "Fix cogwheel animation skip" (0x46256E.., 0x4624F6, 0x46275C): Lara is
	// not snapped to the stand animation when the cog stops, ACTION re-grabs a
	// cog that is winding down, and the cog starts on its turning animation.
	bool cog_release_anim;
	// "Allow crouching while holding any weapon" (0x424900 je -> jmp). [false]
	bool crouch_with_any_weapon;

	// ---- log 742: the second part of the same list.
	// "Remove poison screen effect" (0x48DCE7 NOPed): no ScaleCurrentMatrix in
	// the world-to-view setup while Lara is poisoned.
	bool no_poison_wobble;
	// "Fix sound radius bug" (GetPanVolume 0x45EA0C): radius + 1 blocks, as
	// SoundEffect itself uses when it starts the sound.
	bool sound_radius_fix;
	// "Jump delay" (0x425A75, the stored 0 becomes 1): lara_as_run allows the
	// jump during the start-run animation.
	bool run_jump_no_delay;
	// "Fix jumping through objects" (0x425405 NOPed): no AnimateLara when a
	// forward jump lands.
	bool forwardjump_no_land_animate;
	// "Fix inconsistent camera angle when hanging" (lara_as_hang2 0x422C2A): the
	// -60 degree camera when Lara can NOT monkey swing, none when she can.
	bool hang2_camera_fix;
	// "Fix collision when swimming on water surface": LaraSurface leaves
	// enable_baddie_push on (0x431677), and ItemPushLara / ItemPushLaraStatic
	// drop their UpdateLaraRoom(l, -10) (0x447225 / 0x447655).
	bool surf_baddie_push;
	bool push_no_room_update_item;
	bool push_no_room_update_static;
	// "Fix pedestal pickup bug" (0x45702A): PlinthPickUpBounds[3] is capped at
	// this value. 0 = no cap (stock).
	int16_t plinth_reach_cap;
	// "Remove jump to ladder" (TestLaraVault 0x422494): the tall-ladder up-jump
	// branch is skipped; Lara takes the climb stance.
	bool no_ladder_upjump;
	// "Stop Ahmet from activating heavy triggers" (0x4016D3 NOPed).
	bool ahmet_no_heavy_trigger;
	// "Fix body parts persistence" (CreateEffect 0x453E36): flag1 / flag2 of a
	// new effect are zeroed.
	bool effect_flags_cleared;
	// "Fix hardcoded lighting": slots >= 108 lose their two special cases in
	// CreateD3DLights - point lights raising the ambient (0x476E4B) and the
	// spot attenuation 2.0 (0x476F2A).
	bool no_slot_point_ambient;
	bool no_slot_spot_attenuation;
	// Secrets of Cleopatra's Tomb's own edit (CreateD3DLights 0x476F3E): a spot
	// light's theta is its INNER angle instead of the outer one, so its edge is soft
	// (log 1046).
	bool spot_inner_angle;
	// "Remove LARA_NO sound for crowbar": the crowbar door (0x44D97E) and the
	// crowbar switch (0x4621A3).
	bool no_crowbar_sayno_door;
	bool no_crowbar_sayno_switch;
	// "Force bilinear filtering" (0x482B98): -1 = the player's setting (stock),
	// 0 = forced off, 1 = forced on.
	int32_t force_filtering;
	// "Safe flare throw" (stub around DoFlareInHand): a worn-out flare is not
	// thrown away while Lara is in the air.
	bool safe_flare_throw;

	// ---- log 743: the third part.
	// "Disable harmless Sentry Gun behaviour" (0x43F1E3): the gun attacks even
	// when Lara carries PUZZLE_ITEM5.
	bool sentry_ignores_puzzle_item;
	// "Disable mummy follow block": a mummy no longer stops beyond 7 sectors -
	// walking (state 2, 0x40ABEC) and running (state 3, 0x40AC3F).
	bool mummy_no_stop_walk;
	bool mummy_no_stop_run;
	// "Remove baddies pickup hack" (0x40B787): the search for pickups also runs
	// in level 5. "Baddies and small medipacks" (0x40B7CA): small medipacks are
	// no longer a target.
	bool baddy_pickups_any_level;
	bool baddy_ignores_small_medipack;
	// "Decouple baddies animations" (0x40B32E, 0x40B563, 0x45BC30): each baddy
	// slot plays its own animations; stock gives BADDY_1 those of BADDY_2.
	bool baddy_own_animations;
	// "Fix null static collision bounds" (0x4465D8): a static whose six
	// collision bounds are all zero is skipped by CollideStaticObjects.
	bool skip_null_static_bounds;
	// "Fix vertical rotation toward AI objects" (CreatureAIInfo 0x43F6D2):
	// x_angle is 0 when the enemy is an AI object (slots 398..405).
	bool ai_object_no_x_angle;
	// "Angkor Wat Von Croy" (0x45B7C4): the level-1 control on every level.
	bool voncroy_angkor_all_levels;
	// "Fix hurt Von Croy bug": hit points -16384 (0x45B804), no explodable head
	// (0x45B81F), and both controls clear hurt_by_lara / keep FOLLOW (0x419631,
	// 0x41AF2E).
	bool voncroy_untargetable;
	bool voncroy_no_explodable_head;
	bool voncroy_never_hurt;
	// "Fix ceiling trapdoor bug" (0x4AB34C): CeilingTrapDoorBounds' y minimum. [0]
	int16_t ceiling_trapdoor_min_y;
	// "Disable floor / ceiling trapdoor fixed camera" (0x4137EA, 0x413995).
	bool floor_trapdoor_no_camera;
	bool ceiling_trapdoor_no_camera;
	// "Change floor / ceiling trapdoor fixed camera" (0x413858.. / 0x4139AB..,
	// stubs 0x84D520 / 0x84D580; log 913): the camera is put in LARA's room,
	// pulled out of a wall (patches.dll's AdjustForcedFixedCamera) and stays until
	// she leaves the lifting / pulling state; the height is the patch's parameter
	// (2048 above a floor trapdoor, 1024 below a ceiling one - the stock numbers).
	bool floor_trapdoor_camera_fix;
	bool ceiling_trapdoor_camera_fix;
	int32_t floor_trapdoor_camera_height;
	int32_t ceiling_trapdoor_camera_height;
	// "Enable extra smoke emitter flags" (0x433C69 -> stub 0x815D00, log 914):
	// in UpdateSparks, a particle with flag bit 11 (0x800) that touches Lara's
	// bounds has its X and Z speed turned round and cut, a particle with bit 12
	// (0x1000) its MaxYvel and the LOW BYTE of its Gravity; each once (the bit
	// is cleared). The four shifts are the patch's "slowdown factor" parameters
	// (2 by default). The bits are the stock SF_UNWATER / SF_ATTACHEDNODE.
	// "Extended steam / smoke emitter OCBs": the hook at 0x436142 (-> 0x8153E0).
	// The manifest's vapor presets are that patch's parameter blocks, so they
	// apply only when a game image was read AND carries the hook (log 914;
	// Mists of Avalon's manifest has presets, its image the stock emitter).
	// Without an image the manifest alone decides, as before.
	bool image_loaded;
	bool extended_emitters;
	// The same patch's 16th preset, "Smoke emitter white / black OCB 15
	// settings": the stub's last block, run for every OCB low byte of 15..127.
	// The manifest carries only OCB 0..14 (log 1025). [0] white, [1] black.
	NG_FLEP_EMITTER_BLOCK emitter_ocb15[2];
	// The stub's blend-mode store for the black emitter tests the item's OCB
	// (+0x2C) against the slot number, so it never happens and black smoke keeps
	// `smoke_black_transtype` (every FLEP image; FlexiblePatcher's copy tests
	// the slot, +0x0C, and stores the preset's mode) (log 1025).
	bool emitter_black_blend_dead;
	bool spark_lara_bounce;
	uint8_t spark_bounce_shift[4];   // Xvel, Zvel, MaxYvel, Gravity

	// "Fix PuzzleCombiner" (log 915): tomb4's eight combine_PuzzleItemN end in
	// `mov byte [PuzzleItemN],1` (exe 0x43DE17 + 0x10 * n, C6 05 ..); the patch
	// makes each `add byte [..],1` (80 05 ..), so a second combined puzzle is
	// ADDED to the first instead of replacing it. Bit n = routine n + 1.
	// Only the STOCK inventory calls these routines: ClassicInventory has its
	// own combine, which adds in every build (newinv.cpp).
	uint8_t puzzle_combine_adds;
	// "Objects Customizer - Inverse 2-Block Plat. (OCB 0)" (log 916): a
	// triggered TWOBLOCK_PLATFORM with OCB 0 sinks half a click while Lara
	// stands on it and comes back when she leaves (exe 0x415BE4..0x415C52);
	// the patch means to turn that round - it RISES under her. 0 = off,
	// 1 = on as FLEP's database writes it, 2 = on with the two sites the
	// database has wrong put right. AS SHIPPED THE PATCH CRASHES: its last
	// two writes are mistyped (0x415C2E for 0x415C2D, 0x415C4F for
	// 0x415C47), so the "Lara is not on it" half jumps into the middle of
	// the slicer-dicer's code. The port runs what was meant (traps.cpp).
	uint8_t twoblock_ocb0_inverse;
	// "Objects Customizer - Squishy Block 2 Inc. Timer" and "... No Tremble"
	// (log 919), both in the falling block's control routine (exe 0x4171D0;
	// SQUISHY_BLOCK2, traps.cpp). Stock: a triggered block rumbles for 60
	// frames, the camera shaking, then drops. "Inc. Timer" turns the 8-bit 60
	// into a 16-bit parameter (0x4171FF) and so moves the rest of the routine
	// one byte up; "No Tremble" removes the shaking while the block waits
	// (the jolt when it lands stays).
	// squishy2_wait_frames: the wait, 60 when the patch is off. FLEP's
	// database gives the parameter the default 32060 = 0x7D3C, which is the
	// stock exe's two bytes at that place (the 60 and the `jge` after it)
	// read as a number, not a time anyone chose: it is taken as 60
	// (squishy2_wait_is_flep_default = 1).
	// AS SHIPPED THE TWO TOGETHER CRASH: "No Tremble" writes its five NOPs at
	// 0x41721B, right for the stock routine but one byte early in the moved
	// one, where they leave `rcl dword [eax+90909090h],1` - a write to
	// unmapped memory on the first frame a triggered block waits. The port
	// runs what each patch was meant to do.
	uint8_t squishy2_timer_patched;
	uint8_t squishy2_wait_is_flep_default;
	uint8_t squishy2_no_tremble;
	int16_t squishy2_wait_frames;
	// "Remove Small Scorpion poison hack" (log 920; exe 0x40F1A8, the sting of
	// SMALL_SCORPION): stock is `cmp byte [gfCurrentLevel],3 / jbe skip /
	// add word [lara.dpoisoned],200h` - the sting poisons Lara only from the
	// script's FOURTH level on (the last-revelation tutorial levels). The
	// patch writes 0 over the 3 (0x40F1AE), so every level but the title
	// poisons, and makes the 512 (0x40F1B8) a parameter, "Poison strength".
	// small_scorpion_poison_patched: either byte differs from stock; then the
	// sting poisons when gfCurrentLevel > small_scorpion_poison_above_level,
	// by small_scorpion_poison_strength (a 16-bit add, as the exe's).
	uint8_t small_scorpion_poison_patched;
	uint8_t small_scorpion_poison_above_level;
	uint16_t small_scorpion_poison_strength;
	// "Title logo fade in" (log 921; exe 0x488ED0, the routine that draws the
	// two logo quads on the title's main menu page). The patch counts in its
	// own area: a hook over DoTitle's empty call at 0x45153D zeroes two word
	// counters each time the title is loaded; a hook at the routine's entry
	// returns WITHOUT drawing while the first counter is below "Waiting time",
	// then gives alpha = counter * 255 / "Fade time" (255 from the frame the
	// counter reaches it); a hook at 0x488F96 puts that alpha into the vertex
	// colour, and the two quads' drawtype (0x489051, 0x4891B6) becomes 7 -
	// source-alpha blending with texture alpha times vertex alpha. Both
	// counters advance once per call, so only while the main page is shown.
	uint8_t title_logo_fade_patched;
	uint16_t title_logo_wait_frames;
	uint16_t title_logo_fade_frames;
	// "Keep dead enemies" (0x44EB98, 0x44EBE7): a body whose after_death is 1
	// neither fades nor counts.
	bool keep_dead_enemies;
	// Its other half (0x44088D, 0x4408CB; log 792): CreatureDie sets
	// IFL_CLEARBODY only for a death WITH explosion - the common
	// `or word [edi+28h]` is 0100h (IFL_INVISIBLE alone) - so the save writer
	// keeps the body of every other death.
	bool creature_die_no_clearbody;

	// ---- log 744: the title menu.
	// "Title menu adjustment" (0x4518B2 -> stub): the menu's x as `left *
	// width / 640` and its first line at `height - bottom * height / 480`
	// (stock: the screen centre and `height - 4 * font_height`).
	bool title_menu_patched;
	int16_t title_menu_left;      // of 640
	int16_t title_menu_bottom;    // of 480
	// "Add copyright notice under main menu" (0x4518C2 / 0x4519FA -> stub): the
	// menu starts one line higher and this text is printed half a line under
	// its last entry, centred, in the given PrintString colour. Empty = off.
	char title_copyright[128];
	uint8_t title_copyright_colour;

	// ---- log 745: FLEP's "Customizer" parameters - constants of the exe that a
	// game (or a hand patch) changes in place. Each is read from its
	// instruction; the stock value is in brackets.
	uint8_t gun_smoke_right;         // 0x42BCCD  SmokeCountR, pistols / uzi [28]
	uint8_t gun_smoke_revolver;      // 0x42BEB7  "Revolver Smoke Duration" [28]
	uint8_t gun_smoke_left;          // 0x42BED7  SmokeCountL [28]
	uint8_t blood_size;              // 0x438A16  [8]
	uint8_t blood_intensity;         // 0x43891B  [48]
	uint8_t ricochet_sprite_size;    // 0x434077  [8]
	uint8_t uw_dust_amount;          // 0x4885F2  [16]
	uint8_t uw_dust_life;            // 0x4886AC  [16]
	uint8_t uw_dust_max_size;        // 0x488917 / 0x48891C  [12]
	uint8_t flyby_bars_height[2];    // 0x45F78F, 0x460479  SetFadeClip's height [16]
	uint8_t mist_colour_core[3];     // 0x43573A..  sR sG sB [128]
	uint8_t mist_colour_main[3];     // 0x435746..  dR dG dB [192]
	uint8_t mist_size;               // 0x435859  [12]
	uint8_t mist_amount;             // 0x435867  [4]
	uint8_t pistols_flash_light;     // 0x42BA4F  TriggerDynamic radius [10]
	uint8_t revolver_flash_light;    // 0x428EED  [12]
	uint8_t shotgun_flash_light;     // 0x428D77  [12]
	uint8_t flame_emitter_light;     // 0x414480  [16]
	uint32_t slider_colour_music;    // 0x47A365  [0xFF3F3FFF]
	uint32_t slider_colour_sfx;      // 0x47A39C  [0xFF3F3FFF]
	uint32_t slider_colour_back_music;   // 0x47A36F  [0xFF1F1F1F]
	uint32_t slider_colour_back_sfx;     // 0x47A3A1  [0xFF1F1F1F]
	uint8_t lara_hit_sfx;            // 0x40B028  the sample when a gun enemy hits Lara [50]
	uint8_t inside_jeep_track;       // 0x4663FD  [98]
	uint8_t outside_jeep_track;      // 0x466EBE  [110]
	uint8_t secret_track;            // 0x44AACB  [5]
	uint8_t shockwave_damage_shift;  // 0x43A7AB  [2]
	uint8_t no_air_drain;            // 0x430450  hit points a frame without air [5]
	uint16_t inv_item_spin;          // 0x43CA9E  [1022]
	uint16_t inv_ammo_spin;          // 0x43D89B  [1022]
	uint8_t fall_damage_shift;       // 0x422A49  `sar edx,6` behind the /49 multiply [6]
	uint8_t conductor_mask;          // 0x45651C  [0x3F]
	bool fog_table_patched;          // 0x4ABE10: the 28 fog colours a fog trigger picks from
	int32_t enemy_bite0[4];          // 0x4ACCE8  EnemyBites[0] [{0, -40, 272, 7}]
	int32_t sas_grenade_bite[4];     // 0x4AB220  the SAS grenade's origin [{0, 300, 64, 7}]

	// ---- log 784: what a byte diff of The Quest of Gold's exe against the
	// stock one still showed (several are in Himalayan Mysteries' and AoD
	// Redux' exes too). Stock values in brackets.
	//
	// The flare's light (DoFlareLight 0x42F0A0). `flare_light_no_random`: the
	// routine's GetRandomControl call is five NOPs, so its "random" number is
	// whatever the CALLER left in eax - constant in Lara's hand, the room number
	// for a flare on the floor. See DoFlareLight.
	bool flare_light_no_random;      // 0x42F0BC
	int16_t flare_start_r_add;       // 0x42F108  `and edx,1Fh` became `add edx,ib`; -1 = stock
	uint8_t flare_r_base;            // 0x42F1BA  red of the steady light [128]
	uint8_t flare_dim_r_mask;        // 0x42F1F5  red of the dying flicker [0x3F]
	uint8_t flare_end_r_base;        // 0x42F24A  red of the last 24 frames [64]
	// BikeExplode 0x466DF7: `CreatureDie(0, 1)` behind the two explosion sounds -
	// item 0 (Lara, in the one level with a motorbike) bursts with the bike.
	bool bike_explode_kills_item0;
	// The inventory compass (DrawThreeDeeObject2D): 0x43BAE0 `sub edx,8000h`
	// became `xor edx,imm` (the needle turns the other way), 0x43BAFD jumps
	// over the "face north" cheat block.
	bool compass_needle_xor_on;
	uint16_t compass_needle_xor;
	bool compass_cheat_off;
	// The title level (0x45154A): the title flyby starts under the credits too.
	bool credits_title_flyby;
	// DrawLara 0x41D0C0 (`test ah,2` on the input word = IN_LOOK, `je` -> `jmp`): Lara never
	// fades while LOOK is held - The Quest of Gold, Himalayan Mysteries. Logs 784 / 820 read it
	// as "the mirror image is off" and hid Lara's reflection in Quest of Gold 5 (log 1086).
	bool look_fade_off;
	// Log 820, Himalayan Mysteries' own exe changes.
	// Draw_Mirror_Lara 0x454CB7 / 0x454F6D: how many hair nodes are mirrored.
	// Stock 6 - the seventh node of the braid and the whole second braid stay
	// where they are; Himalayan has 13 (the value TRNG's listing asks for).
	int32_t mirror_hair_nodes;
	// ControlCrossbow 0x42A5DF -> stub: every bolt, every frame, throws
	// TriggerFireFlame(x + o, y, z + o, -1, 1) for o = step .. limit + step and
	// a dynamic light at the bolt.
	bool bolt_flame_trail;
	int32_t bolt_flame_step, bolt_flame_limit;
	int32_t bolt_light_falloff, bolt_light_r, bolt_light_g, bolt_light_b;
	// InitialiseObjects: the flag word of an enemy slot set differently
	// (0x45BEE7 SCORPION, 0x45C26F HAMMERHEAD, 0x45C31F CROCODILE, 0x45C7D1
	// HARPY). Bits 0x0C00 = hit effect, 0x1000 = undead; -1 = stock.
	int32_t enemy_flag_slot[4];
	int32_t enemy_flag_bits[4];
	// undraw_pistol_mesh_left 0x42B7D8: holstering the revolver / the uzis puts
	// their holster meshes back. The stock exe does that for the pistols only
	// (the holsters stay empty); TRNG has its own fix (PatchBugHolsters).
	bool holster_fix;
	// FLAME_EMITTER3's electric arcs (0x414750).
	uint8_t flame3_green_base;       // 0x4147AD  [192]
	uint8_t flame3_joint_size;       // 0x414919  [32]
	uint8_t flame3_joint_life_a;     // 0x41494C  three times in four [24]
	uint8_t flame3_joint_life_b;     // 0x414922  one time in four [32]
	uint8_t flame3_joint_var_b;      // 0x41493E  [96]
	uint8_t explosion_spark_size;    // 0x434795  [40]
	uint8_t mist_life;               // 0x435765  [6]
	int8_t waterfall_scroll;         // 0x4558BA  texels a frame [-7]
	uint8_t anim_texture_step;       // 0x47E16C  frame units a texture step costs [5]
	float fog_bulb_max_distance_sq;  // 0x4A7374  [20480^2]
	uint32_t slider_colour_idle;     // 0x47A5AB  [0xFF3F3F3F]
	uint32_t drip_specular;          // 0x488563  DrawDrips' line, both ends [0xFF000000]
	uint32_t spark_line_specular;    // 0x48BC55  S_DrawDrawSparks' line sparks [0xFF000000]
	// 0x4A72F8, the 1/255 that turns a light's colour bytes into the D3D
	// light's colour (room lights at load, dynamic lights): this over 1/255.
	float object_light_scale;        // [1.0]
	// 0x477521 / 0x4778B5, the range of the binoculars' and headlights' lamp on
	// rooms and on objects (the D3D spot light, log 1043). The Quest of Gold
	// writes the rooms' (50176), as TREP / FLEP "Binoculars Light Range".
	float torch_range_rooms;         // [20480]
	float torch_range_objects;       // [20480]
	// ---- log 1311: what the triggers of FLEP's plugins ask (trng_flep_triggers.h)
	uint8_t flep_number;             // 0x84C750  "FLEP number": the author's secret number [0: none]
	bool electric_lara;              // 0x41D033  DrawLara -> DrawElectricDeath, with LaraControl's (FlexiblePatcher 340)
	bool headlight_records;          // 0x477444 .. 0x4778AB  the lamp's colour and range from the plugin (FlexiblePatcher 341)
	// The two far values of the exe (log 965). Var_Float_FarWorld 0x4B249C
	// [20480.0]: the far test of rooms, sprites and the hand-patched exes' rain
	// (The Quest of Gold 35000; TREP's eSSe writes it per level from
	// SCRIPT2.DAT +0, the manifests' far_view). And InitWindow's `push zfar` at
	// 0x475106 / 0x48CE32 [0x5000]: phd_zfar, f_mzfar and the depth range -
	// Gold.exe 81920, AoD Redux 28160, Himalayan 26000, every TRNG patches.bin
	// stock. The rain of those exes divides its brightness by this push (log
	// 965); since log 966 the engine's far plane is the larger of the two in a
	// game that is not TRNG (T4PlusApplyFarPlane, mod_config.cpp).
	float far_world;
	int32_t window_zfar;
	// InitWindow's `push znear` (log 967), `push 14h` at 0x47510B / 0x48CE37
	// [20]: phd_znear. No installed exe changes it on disk; TRNG writes its
	// byte at start-up from WorldFarView (T4PlusApplyFarPlane).
	int32_t window_znear;
	// TriggerRicochetSpark's count at its other eight call sites
	// (ricochet_sparks above is the ninth).
	uint8_t ricochet_sparks_hit;     // 0x42E539 ..  a bullet stopped by the target [3]
	uint8_t ricochet_sparks_effect;  // 0x436BB8  the RICHOCHET effect [3]
	uint8_t ricochet_sparks_los;     // 0x44D078 ..  statics and items in the line of fire [3]
	// The weapon table at 0x4AB832 (nine records of 38 bytes, tomb4's
	// WEAPON_INFO) when it differs from the stock one.
	bool weapon_table_patched;
	uint8_t weapon_table[9 * 38];

	// ---- log 785: the credits text. tomb4.exe keeps it as fixed-size rows
	// (0x4AD468: 71 rows of 22 bytes; DoCredits 0x4520D3 `mov edi,table /
	// mov ebp,rows` ... 0x45215F `add edi,stride`). AoD Redux' exe has 35 rows
	// of 33 bytes with its own text. credits_rows 0 = not read (the engine's
	// built-in table is used).
#define NG_FLEP_CREDIT_ROWS 128
#define NG_FLEP_CREDIT_CHARS 48
	// ---- log 785: AoD Redux' exe, the gameplay half (TREP and hand patches no
	// FLEP list or manifest field stands for). Stock values in [].
	int16_t lara_burn_damage;        // 0x414D64  a frame while Lara burns [7]
	int16_t joby_spike_damage;       // 0x41572C  JOBY_SPIKES a frame [8]
	int16_t damage_spark_damage;     // 0x433CF3  a damaging spark that touches Lara [2]
	int16_t teeth_spike_damage;      // 0x415F79  TEETH_SPIKES' non-impaling hit [-1: the level's damage_1, 8]
	int16_t teeth_spike_min_speed;   // 0x415F7E / 0x416078 stubs: hit and blood only at this speed of Lara's [0]
	bool teeth_spike_ocb16_silent;   // 0x415ED0 stub: no sound with OCB bit 16
	bool empty_weapon_holsters;      // 0x42D81C  firing an empty weapon asks for NO weapon (stock: the pistols)
	uint8_t creature_poison_damage;  // 0x43F423  a poisoned creature every 64 frames [1]
	bool trep_t4l_dispatch;          // 0x436B7F -> 0xC49892: T4Larson's call of the scripted flipeffects (furr_run_triggered)
	bool trep_t4l_animation_guard;   // 0x4308DC / 0x449563 -> 0xC498EF (0xC496E1): the same guard for an animation command's (log 1326)
	bool trep_flipeffect_two_words;  // 0x44AA76 -> 0xC49A00: TestTriggers skips the word behind a FLIPEFFECT trigger
	bool trep_bink_player;           // 0xC43840 filled: TREP's Bink player (NOPs where the option is off)
	bool trep_boot_video;            // 0x450DB0 -> 0xC43DA0: it plays video 0 when the program starts
	bool trep_test_height_drop;      // 0x466FCC -> 0xC49C00: TestHeight takes a floor 512 or more below for a wall
	bool creature_die_once;          // 0x44086C stub: CreatureDie returns for an item already at -16384
	// TREP's standing pushables, the rules around a pushable with an OCB (AoD
	// Redux, Himalayan Mysteries; log 794) - stubs behind 0x40A0CE (grab window)
	// and 0x40A16E (animation 120 at once), with 0x409C20 / 0x409DCA (obstacle
	// radius -256), 0x40A24C / 0x40A274 (Lara's height) and 0x40A257 / 0x40A27F
	// (a pushable on top) in the same build. See MovableBlockCollision.
	bool trep_pushable_rules;
	// TREP looks and sound (AoD Redux, Himalayan Mysteries; log 795).
	// 0x42BF09 -> stub: `TriggerGunShell(1, GUNSHELL, 1)` before the left arm's
	// shot sound - the revolver, which fires from that branch, ejects a shell.
	bool trep_extra_gun_shell;
	// Himalayan Mysteries, 0x42B27A (`add eax,-32h` -> `xor eax,eax`): Lara's own
	// explosion leaves her no hit points instead of taking 50 (log 795).
	bool own_explosion_kills_lara;
	// Himalayan Mysteries, 0x42B2B2 (the tail jump to LaraBurn) -> 0xC40035:
	// `mov eax,1B6h; mov [esi+14h],ax; ... [esi+16h] = anims[eax].frame_base`
	// before LaraBurn. ESI is the hit item again after the routine's `pop esi`
	// (both callers, 0x429C3D / 0x42A835, pass it in ESI) - Lara, on that
	// branch. So her own explosion puts her on this animation (438, a death
	// the game's wads carry) as it sets her on fire (log 988). -1 = none.
	int16_t own_explosion_death_anim;
	// 0x44918F -> 0xC485B0 -> 0xC485BF: cold breath as gun-smoke puffs.
	bool trep_cold_breath;
	// The Quest of Gold, 0x482BC9: the setup dialog's "Volumetric" is never
	// read - the registry call is five NOPs, and the byte it would fill
	// (0x753941, zero-filled memory) has no other writer; its five other
	// references only read it. The game always runs distance fog, whatever
	// the player chose (log 905; IsVolumetric in polyinsert.cpp).
	bool volumetric_setting_not_read;
	// TREP's music engine (bass.dll): 0x46C58E -> a stub that starts the track
	// through a handle pair, 0x4303D6 -> the death slide, 0x47E5A6 -> the load
	// fade. specific/audio.cpp has the whole of it (log 837).
	bool trep_music;
	// Its operands, read from the stubs (log 968 - the two installed exes differ,
	// AoD Redux / Himalayan Mysteries): the old looped track out (1000 / 1000 ms),
	// the new one in (250 / 250 the first since a level load or a death, else
	// 1000 / 1000), the old one-shot out (250 / 500), the duck of the looped track
	// under a one-shot (50 / 40 of bass's 100, over 250 / 300 ms), the looped
	// track back when a one-shot is freed (300 / 300), the load fade of the looped
	// and of the one-shot handle (250 / 1000 each), the death slide (100 Hz over
	// 500 ms). Log 837 had AoD's values for both games.
	uint16_t trep_music_looped_out_ms, trep_music_looped_in_first_ms, trep_music_looped_in_ms;
	uint16_t trep_music_oneshot_out_ms;
	uint8_t trep_music_duck;
	uint16_t trep_music_duck_ms, trep_music_unduck_ms;
	uint16_t trep_music_load_fade_ms[2];   // [0] the looped handle, [1] the one-shot
	uint16_t trep_music_death_ms, trep_music_death_hz;
	// 0x46BEF9 -> a stub behind ACMSetVolume's DirectSound SetVolume: both
	// handles get BASS_ChannelSetAttributes(h, 0 = the track's own rate, music
	// volume, 0). Only the options' music row calls ACMSetVolume once a game
	// runs (every frame it is selected, 0x47A61D; tomb4's wav player calls it
	// only after opening a .wav, and these games ship .ogg) - log 968.
	bool trep_music_volume_set;
	// 0x42F270 -> stub: DoFlareInHand with sparks, smoke and a looping sample;
	// the hand offset is the stub's (AoD 11, 35, 53; Himalayan 11, 32, 41), the
	// sample the operand at 0x42FC6A (344). 0x42FC49: the same sample and
	// bubbles for a thrown flare. 0x42F330: sparks from a thrown flare's tip.
	bool trep_flare;
	// 0x42F330 (DrawFlareInAir) -> `cmp byte [TestGrayScreen],1; jne 0xC45CC0;
	// ret`: TREP's own draw of a thrown flare - lit (CalculateObjectLighting +
	// phd_PutPolygons, where stock draws it with phd_PutPolygons_train, full
	// bright), skipped when S_GetObjectBounds finds it off screen, and with the
	// tip sparks of a burning one, which come only when it is drawn. No mirror
	// image; nothing while the grey screen is on (logs 795 / 988).
	bool trep_flare_air_draw;
	int16_t trep_flare_hand[3];
	int16_t trep_flare_sample;
	bool collided_skip_standing_pushables;   // 0x4487BC stub: GetCollidedObjects skips a pushable with an OCB
	// 0x4487B1: the `je` behind GetCollidedObjects' "no draw routine" test is six
	// NOPs in Quest of Gold and Himalayan Mysteries (and under TRNG): an undrawn
	// object is a collision partner there. Stock skips it.
	bool collided_without_draw_routine;
	uint8_t shot_shatter_alt_first;  // 0x44D063 stub: a SHOT shatter static from this number on ...
	int16_t shot_shatter_alt_sfx;    // ... plays this sample [0 = off]
	// 0x42E5E1 stub (the end of HitTarget): these slots explode when a shot
	// takes their last hit point (AoD: HARPY, DEMIGOD1, DEMIGOD2, AHMET), with
	// a sample and a screen flash. shot_dead_explode_slots[0] < 0 = off.
	int16_t shot_dead_explode_slots[4];
	int16_t shot_dead_explode_sfx;
	uint8_t max_fires;               // 0x437F52  fires alive at once [32]; TRNG sets 127 at start-up
	// DEL_picked_up_object's amounts (0x43E3C4 ..); the flares' is flare_pickup_amount.
	uint8_t pickup_uzi_ammo;         // [30]
	uint8_t pickup_revolver_ammo;    // [6]
	uint8_t pickup_grenade_gun;      // normal grenades with the gun [10]
	uint8_t pickup_grenade_ammo2;    // [4]
	uint8_t pickup_grenade_ammo3;    // [4]
	// DoFlareLight's GREEN (AoD Redux; the reds are the 784 fields): the base
	// of the steady light (0x42F1B4), of the dying flicker (0x42F1EA) and of
	// the last frames (0x42F22F) [192 each]; ages 4..15 push the red term for
	// green (0x42F171); ages 1..3 push in another order (0x42F13A: blue = the
	// green term, green = the red term, red = the low byte of the light's y).
	uint8_t flare_g_base;
	uint8_t flare_dim_g_base;
	uint8_t flare_end_g_base;
	bool flare_mid_green_is_red_term;
	bool flare_start_reordered;
	// 0x451F58 stub: the level caption is lifted above the lower cinema bar.
	bool legend_above_bars;
	int16_t dash_timer_start;        // 0x45B48C  the sprint counter at level start [120]; AoD Redux 127
	// The title menu's fifth entry (AoD Redux "Lara's Home": 0x451911 prints
	// a STRINGS2.DAT string under "New Game", 0x451B99 starts a level with
	// it). title_extra_level 0 = no such entry.
	uint8_t title_extra_level;
	int16_t title_extra_string;      // index in STRINGS2.DAT

	// The inventory / pause / load-save backdrop of AoD Redux and Himalayan
	// Mysteries (TREP): CreateMonoScreen is gutted and S_DisplayMonoScreen
	// (0x4786C0 -> stub) draws the rooms again every frame, in colour, under
	// an additive tint that ramps up per frame to a target (stub + 0xEA: B, G,
	// R; steps at stub + 0x107 / 0x125 / 0x143 - Himalayan's are 0, so its
	// tint never leaves black).
	bool mono_live_scene;
	uint8_t mono_tint_target[3];     // B, G, R
	uint8_t mono_tint_step[3];
	// 0x47FA40 `jnz` -> `jmp`: no fog bulb is dropped for its distance.
	bool fog_bulb_no_distance_test;
	uint8_t credits_track;           // 0x45159C  the credits' CD track [98]
	int32_t credits_rows;
	char credits_text[NG_FLEP_CREDIT_ROWS][NG_FLEP_CREDIT_CHARS];

	// ---- log 746: "Monkeyswing: 180 degree turn" (also TREP's, in a hand-patched
	// exe). ROLL puts Lara on the given animation - hanging still under monkey
	// bars (lara_col_hang2 0x422DFE) and while moving (the tail of
	// lara_as_monkeyswing 0x423731). 0 = off.
	int16_t monkey_turn_stop_anim;
	int16_t monkey_turn_move_anim;

	// ---- log 747: the ripple ("wibble") of what lies on the other side of a
	// water surface. Stock: every vertex ripples while the camera is under
	// water, nothing otherwise.
	// Rooms: a water room also ripples when the camera is above water - FLEP's
	// "Wibble rooms" (0x470B2A) and TREP's "underwater waves" room hook
	// (0x470B13; in the FLEP games a later patch took that site, so it is live
	// only in a hand-patched exe).
	bool wibble_water_rooms;
	// "Wibble rooms" only: a vertex lying on a portal between a water room and
	// a dry one does not ripple (the patch's C routine test_vertex_wibble).
	bool wibble_room_portal_test;
	// Objects and statics. 0 = stock; 1 = "Turn on underwater waves" (0x47BC71):
	// also when the room of the item being lit is a water room; 2 = "Wibble
	// objects": also while PrintObjects draws a water room.
	uint8_t wibble_water_objects;

	// ---- log 748: "Quake camera" (0x442721, 0x443970, 0x460297 -> stubs that
	// call the patch's C routines set_bounce / do_spotcam_bounce): flybys shake
	// with camera.bounce, and Plugin_FLEP's flipeffects 2-6 run an earthquake.
	bool quake_camera;

	// ---- log 749: "Ladder to crawlspace". LaraTestClimbUpPos answers -2 for a
	// ledge whose opening is 512..762 high (0x42C7E3 -> stub; stock answers 0),
	// and lara_col_climbstnc / lara_col_climbing then set goal state 71 (AS_DUCK)
	// instead of the pull-up (0x42C499, 0x42D197).
	// 0 = off. 1 = the crawlspace when either side answered -2 (ABC, Easter
	// Gardens). 2 = an older build of the patch (Shadow of Darkness): the
	// pull-up only when both sides answered -1, the crawlspace otherwise.
	uint8_t ladder_to_crawlspace;
	// TREP's two ladder exits (AoD Redux, Himalayan Mysteries; log 793), both in
	// LaraTestClimbUpPos and only in lara_col_climbstnc's SECOND call (the stub
	// compares the return address with 0x42C415). 0x42C7E3 -> stub: an opening
	// of at least `trep_ladder_crawl_min` (510) and at most 762 puts Lara on
	// animation `trep_ladder_crawl_anim` (449). 0x42C73E -> stub: the ceiling
	// within 70 above her, CanMonkeySwing set: animation
	// `trep_ladder_monkey_anim` (450). 0 = not patched.
	int16_t trep_ladder_crawl_anim;
	int16_t trep_ladder_crawl_min;
	int16_t trep_ladder_monkey_anim;

	// ---- log 750: "Enable gliding camera". A fixed camera moves to its place
	// at camera.speed instead of at once (FixedCamera 0x444009), RefreshCamera
	// keeps that speed from the trigger's move timer while Lara stays on the
	// trigger (0x44A174, 0x44A1C5), and the chase / combat camera snaps back
	// from a fixed camera only when that camera lacks flag 4, "glide out"
	// (0x4431DB, 0x44365D).
	bool gliding_camera;

	// ---- log 1323: options of the NEWER patcher that a patches.bin game can have on (the old database does not know them; the
	// numbers are FlexiblePatcher's). Another Bloody Christmas and Cleopatra's Tomb, except where named.
	// 319 (0x42D88C -> 0x42D8C5): when Lara leaves the states in which she holds the flare up, the arm's frame goes to 0.
	bool flare_arm_reset;
	// 326 (0x44A1D3 `ret`): RefreshCamera no longer ends a timed camera because Lara steps on a trigger whose list names none.
	// Its other half (0x44A140) mends the end of the list - done in every game, see RefreshCamera.
	bool camera_time_kept;
	// 327 (0x44D62D, 0x44D67D `ret`): a door that shuts or opens leaves the creatures' target boxes alone.
	bool doors_keep_targets;
	// 331 (0x437CB0, 0x484F92; Cleopatra's Tomb): the smoke over a fire is drawn dark - flag 1 of the fire spark, type 5, colour * 4.
	bool fire_smoke_dark;
	// 273, a later build of "HK Gun" (0x444D45; Cleopatra's Tomb): the shake seen through the sight is 1 << 4 times as far.
	uint8_t hk_sight_shake_shift;
	// 257, a later build of "Keep dead enemies" (0x44937F -> 0x84D880; Cleopatra's Tomb): a HYDRA's count starts at 127, not 1.
	bool dead_hydra_goes;
	// "Save Turn Switch direction" (0x45D5B8 60h -> 68h; the 16 Beyond the Basics games, The Cursed Conundrum): save_position.
	bool turn_switch_saves_position;

	// ---- log 751: "Save ropes" (SaveLevelData 0x45A363 / RestoreLevelData
	// 0x45B104): the level's save data always ends with all five of the exe's
	// ropes (5 * 0x5B4 bytes) and the pendulum; stock writes one rope, and only
	// while Lara hangs on it. This is the SHARED save area - a game with the
	// patch needs it for its saves to be read by the Windows original and back.
	bool save_all_ropes;

	// ---- log 752: "Stylish static bars". DoBar (0x47AF60) jumps to a
	// replacement at 0x814900 that every bar of tomb4 and of TRNG then goes
	// through: a background quad, a border quad of `bar_border_size` PIXELS
	// around it and the fill, whose two colours run LEFT to RIGHT (clipped at
	// the fill) with half brightness along the top and bottom edge. Each layer
	// has its own TEXTURESTRUCT drawtype; the tints are 0xAARRGGBB as the image
	// holds them (upper left, upper right, lower left, lower right) - the
	// alpha byte is the routine's own and only shows with a blended drawtype.
	bool stylish_bars;
	float bar_border_size;
	uint16_t bar_border_type;
	uint16_t bar_background_type;
	uint16_t bar_active_type;
	uint32_t bar_border_tint[4];
	uint32_t bar_background_tint[4];

	// The two colours each of the exe's own bars hands to DoBar, [0] the 6th
	// argument and [1] the 7th (the "main" colour): operands of the pushes at
	// S_DrawHealthBar 0x47B5AF / 0x47B5B9, S_DrawDashBar 0x47B522 / 0x47B527,
	// S_DrawAirBar 0x47B564 / 0x47B56C and the loading bar 0x47B659 / 0x47B65E.
	// Stock ff000000 with ffff0000, ff00ff00, ff0000ff, ff9f1f80. No FLEP image
	// changes them (TRNG writes a script's CUST_BAR colours there at run time);
	// the hand-patched exes of Himalayan Mysteries, AoD Redux and The Quest of
	// Gold do.
	uint32_t bar_colour_health[2];
	uint32_t bar_colour_dash[2];
	uint32_t bar_colour_air[2];
	uint32_t bar_colour_load[2];
	// S_DrawHealthBar 0x47B5AA `and eax,id`: what is added to the health bar's
	// main colour while Lara is poisoned [FF00h: red becomes yellow].
	uint32_t bar_poison_add;
	// The stock DoBar's frame colour, 0x47B316 `or ecx,-1` [white]; the two
	// TREP-era exes have `mov ecx,id` there.
	uint32_t bar_frame_colour;

	// ---- log 753: "HK Gun" - the crossbow becomes TR5's HK (Cleopatra). 25
	// sites; the routines are in the game's patches.dll source and live in
	// lara1gun.cpp / camera.cpp / trng_flep_weapons.cpp here. In short:
	//   - AnimateShotgun (0x42AD80..0x42B01A): the weapon item's states 6..8
	//     (stock: underwater) also serve firing from the hip while Lara moves;
	//     a shot is a bullet (FireWeapon), not a bolt; three fire modes by the
	//     ammo type selected - sniper, burst of five, rapid;
	//   - one ammo pool: get_current_ammo_pointer (0x42F06A) always answers
	//     ammo 1 and ControlPhase (0x448B61) copies it to the other two;
	//   - a laser-sight shot is a bullet too (GetTargetOnLOS 0x44CFE3, 0x44D3FB)
	//     with the same three modes (camera 0x444AC0, 0x444FA8, 0x444FBE);
	//   - gun flash, shell, muzzle smoke and light for the crossbow type
	//     (0x4394A1, jump table 0x43957C, 0x439685, 0x438B4E, 0x428C6C);
	//   - while the weapon item is in states 0..4 Lara's torso takes its
	//     rotation from the weapon's animation (0x41DC13, 0x41E824, 0x41FE5F).
	bool hk_gun;
	// The string of the crossbow's CHOOSE AMMO menu line (0x43CFA6 -> a stub
	// that writes it into the menu's string table) [41].
	uint16_t hk_choose_mode_string;

	// ---- log 754: "Rope drop" - a ROPE with OCB -1 comes down from the
	// ceiling when it is triggered, as in TR5. InitialiseRope (0x4535F7) gives
	// such a rope a counter of 30; CreateRope (0x453542) then builds it
	// bunched up under the ceiling - every segment's height a sixteenth, a
	// small sideways offset, a downward speed that is largest at the top -
	// and CalculateRope (0x458C82) counts the 30 frames down and stops the
	// vertical speeds at the end. The rope's `Active` becomes a 16-bit field
	// for the counter to sit beside it (ROPE_STRUCT, global/types.h).
	bool rope_drop;

	// ---- log 788: "Motorbike and Jeep explosion in water". The instruction
	// after the room test of AnimateBike (0x465B0B) and of the jeep's
	// counterpart (0x4687B8) is a jump to a stub that asks GetWaterDepth at
	// the vehicle and skips the stock explosion while the depth is no more
	// than its immediate (signed). False = the explosion at any depth, as
	// stock and as the TRNG exe have it.
	bool vehicle_water_depth;
	int32_t bike_water_depth;
	int32_t jeep_water_depth;

	// ---- log 755: "Fix rainbow bug" - Tomb Editor's "32-bit lighting". A room
	// vertex carries its colour as 5 bits a channel in the word at +0Ah; a
	// level built with that option keeps the three bits lost below each
	// channel in the word at +6 (red bits 6..8, green 3..5, blue 0..2). The
	// patch keeps that word beside the colour while the room is built
	// (0x46F945, 0x46F9C1, 0x46FA84, 0x46FB59) and ORs the bits in (0x46FDB1).
	bool rainbow_fix;

	// ---- log 756: "Reverb base" - every sound that may be panned gets a second
	// DirectSound buffer with the I3DL2 reverb effect on it, played beside the
	// dry one while the CAMERA's room has a reverb type the game maps to
	// something. Eleven hooks in the exe's sound routines (0x47194E
	// DirectSoundCreate8, 0x471B4A/0x471C4D DXCreateSample, 0x471CB0
	// DXStopSample, 0x471E0F DXStartSample, 0x471F50 DXFreeSounds, 0x471FAB
	// S_SoundSetPanAndVolume, 0x471FC9 S_SoundSetPitch ...); the port's side is
	// in specific/dxsound.cpp.
	bool reverb;
	// Room reverb byte -> what plays, as the patch reads it (`movsx` of
	// table[type]): 0 = nothing, -n = the effect's preset n-1 (SetPreset), +n
	// = the game's own parameter set n (SetAllParameters). "Reverb classic
	// mode" fills entries 0..4, "Reverb advanced mode" 0..46; the exe indexes
	// with the whole byte, so 256 bytes are kept (a room of type 255 reads
	// whatever follows the table).
	int8_t reverb_table[256];
	// The sixteen parameter sets, each a DSFXI3DL2Reverb (48 bytes).
	uint8_t reverb_sets[16][48];

	// ---- log 1120: "TR2Main widescreen" - AlterFOV (0x48D660) measures its angle against height * 320 / <divisor>
	// instead of the window's width: 0x48D67D `jmp 0x48D68C`, 0x48D68C `jmp <body>` (`mov esi,eax; mov ecx,[0x753BB0];
	// shl ecx,6; lea eax,[ecx+ecx*4]; cdq; mov ecx,<divisor>; idiv ecx` ... back to 0x48D69F), 0x48D6DB `fld1` (the
	// aspect correction 1.0). That is the port's own AlterFOV convention (3dmath.cpp, 240); every installed game with
	// it uses 240 (the sixteen Beyond the Basics games, Monkey King, The Cursed Conundrum, Cleopatra, Another Bloody
	// Christmas, Louvre, Kitten). Without it the exe keeps TRNG's width-based AlterFOV (patch 0x67), and an angle a
	// plugin hands the exe is measured across the width - ClassicInventory's ring (newinv.cpp NGCinvApplyFov).
	bool tr2main_widescreen;
	int32_t tr2main_widescreen_divisor;
};

// FLEP's "Quake camera" (log 748), transcribed from the C source embedded in the
// game's patches.dll. Flipeffects of Plugin_FLEP: 1 = the "Level secrets counter"
// switch (log 1108), 2 = strength (timer), 3 = strength from TRNG's Current Value,
// 4 = start, 5 = start centred on the selected item, 6 = stop. False for any other
// number.
bool NGFlepQuakeFlipEffect(int32_t flip_number, int32_t timer);
// patch_secret_counter_status: 1 from the title's level load, flipeffect 1 sets it;
// the plugin saves it (chunk 0x8046, log 1108). No installed game has the patch
// that reads it.
int32_t NGFlepSecretCounterStatus();
void NGFlepSetSecretCounterStatus(int32_t status);
// set_bounce: while an earthquake runs, camera.bounce is set every frame - from
// MoveCamera and LookCamera. No-op without the patch.
void NGFlepSetBounce();
// do_spotcam_bounce: set_bounce plus the shake of a flyby camera.
void NGFlepSpotcamBounce();
// Level load (plugin's cbInitLoadNewLevel); savegame chunk 0x8046 (log 1108), or
// the port's 0x8467 where FLEP's chunk does not carry the earthquake.
void NGFlepQuakeReset();
void NGFlepQuakeGetState(int32_t *strength, int16_t *item_number, int32_t *status);
void NGFlepQuakeSetState(int32_t strength, int16_t item_number, int32_t status);

// Does what lies in a DRY room take the water's tint - rooms (exe 0x470868),
// lit meshes (0x47B90F) and prelit ones (0x47BAAB) alike? With the camera under
// water, yes - but not in a game with FLEP's "Vertex shader base" (Kitten, Another
// Bloody Christmas, The Cursed Conundrum, Cleopatra's Tomb, Louvre Galleries,
// TRBiohazard, the Beyond the Basics kit): its three hooks come back past the
// tint, rule or no rule. The port's ruling (log 1045), in place of the
// one of 2026-11-26, which rested on a misreading of the first hook.
bool NGFlepUnderwaterTint();

// The ripple test of the mesh vertex routines (log 747): the camera under
// water, or the game's patch for objects in a water room.
bool NGFlepObjectWibble();
// Set by PrintObjects around its work, for wibble_water_objects == 2.
void NGFlepSetPrintingObjects(bool on);

// Lazily reads and byte-checks the game's FLEP image on first call - its
// patches.bin, or the image synthesised from its Plugin_FlexiblePatcher
// patches.fpd (trng_flep_image.h); stock defaults when neither exists or a
// site carries stock bytes. Trace with T4P_DEBUG_FLEP_PATCHES
// (T4P_DEBUG_FLEP_HUD also works, for the HUD pair).
NG_FLEP_EXE_PATCHES *NGFlepExePatches();

// A hand-patched exe's weapon table (log 784): writes the fields that differ
// from the stock table into `weapons[]` and the damage into `level`'s
// ammunition records. Call when a level's objects are set up.
void NGFlepApplyWeaponTable(int32_t level);
void NGFlepRedetect();   // read the game's image again (eSSe: per level, log 785)

// FLEP's extra blending modes, for the renderer. True when `drawtype` is one
// the game's patch draws through the additive case with its own factors; then
// *src / *dst are the D3DBLEND values (1 ZERO, 2 ONE, 3 SRCCOLOR, 4 INVSRCCOLOR,
// 5 SRCALPHA, 6 INVSRCALPHA, 9 DESTCOLOR, 10 INVDESTCOLOR, 11 SRCALPHASAT).
// False for every type in a game without the patch, and for a type whose stub
// carries no usable factor.
bool NGFlepBlendFactors(int32_t drawtype, uint8_t *src, uint8_t *dst);
// Names, once a type, a FLEP type whose factors are none of Direct3D's.
void NGFlepReportUndrawnType(int32_t drawtype);
// A face of this type takes the additive path wherever the engine treats type 2
// specially (type 2 itself included).
bool NGFlepDrawtypeIsAdditiveClass(int32_t drawtype);

// FLEP's vertex shader, what is being drawn (log 898). Every draw site the
// "Vertex shader base" hooks writes the two subject words, 0x816F60 (desc1: a
// SLOT - or a room's flags) and 0x816F62 (desc2: a MESH number - or the room
// number), before it draws; nothing clears them, so a mesh drawn by a routine
// the patch does not hook is matched against what was set last, as in the
// original. 0x816F64 is the STAMP that debris and a body part carry: the slot
// in the low 10 bits, the mesh in the top 6 (all set = -1 = a static's).
// `from_exe` is 0x816F66 as phd_PutPolygons' entry sets it (0x816CE0: the
// caller is exe code, not a DLL); `plugin_draw` is set around the draws this
// port makes for a plugin (ClassicInventory's ring, the particle plugin's
// mesh particles), which the original makes from the plugin's DLL.
struct NG_FLEP_VS_SUBJECT {
	int16_t desc1;
	int16_t desc2;
	int16_t stamp;
	bool from_exe;
	bool plugin_draw;
};
extern NG_FLEP_VS_SUBJECT ng_flep_vs;
static inline void NGFlepVSSubject(int32_t desc1, int32_t desc2) {
	ng_flep_vs.desc1 = (int16_t)desc1;
	ng_flep_vs.desc2 = (int16_t)desc2;
}
// A stamp as the patch packs it: `mesh << 10 | slot & 0x3ff`, 16-bit.
static inline int16_t NGFlepVSStamp(int32_t slot, int32_t mesh) {
	return (int16_t)(uint16_t)(((uint32_t)mesh << 10) | ((uint32_t)slot & 0x3ff));
}
// The subject a stamp names (0x816720 / 0x816DD0: `shl 6 / sar 6`, `sar 10`).
static inline void NGFlepVSSubjectFromStamp(int16_t stamp) {
	NGFlepVSSubject((int16_t)(uint16_t)((uint16_t)stamp << 6) >> 6, stamp >> 10);
}
// The type-3 (`type` 3, a lit mesh) or type-4 (`type` 4, a prelit mesh) rule
// for the mesh phd_PutPolygons is drawing now: NULL unless the draw counts as
// the exe's (`from_exe`). 0x816B60 / 0x816C10.
const NG_FLEP_VS_RULE *NGFlepVertexShaderMeshRule(int32_t type);
// The rule for a piece of debris by its stamp (0x816DD0): a stamp whose mesh is
// -1 (a static's) takes a type-4 rule, any other a type-3 rule.
const NG_FLEP_VS_RULE *NGFlepVertexShaderStampRule(int16_t stamp);

// FLEP's vertex shader rules, for the renderer (log 736). The first rule of
// `type` that is in force in the current level and whose subject matches, or
// NULL. For types 1 and 2 `desc1_value` is the room's flags (a rule's desc1 is
// a MASK there) and `desc2_value` the room number; for type 3 desc2 (the
// mesh) and desc1 (the slot) are compared for equality, for types 4 and 5
// desc1 only. A rule field of -1 matches anything.
const NG_FLEP_VS_RULE *NGFlepVertexShaderRule(int32_t type, int32_t desc1_value, int32_t desc2_value);
// The head of a game cycle: the conditions of the level's rules are asked
// (their TriggerGroups performed). The end of a level or of the title: they are off.
void NGFlepVertexShaderCycle();
void NGFlepVertexShaderLevelEnd();
// The rule's two blends applied to a colour given as {blue, green, red}.
void NGFlepVertexShaderBlend(const NG_FLEP_VS_RULE *rule, int32_t bgr[3]);
// The rule's operation on one channel: -1/0 `a >> 1`, 1 `(a + b) >> 1`,
// 2 `(a - b) >> 1` - the callers double the result again, as the patch does.
int32_t NGFlepVertexShaderOp(const NG_FLEP_VS_RULE *rule, int32_t a, int32_t b);

// True when `frame_number` is one of the FLEP crawl pickup's pickup moments
// (crawl_pickup_frames, relative to the crawl pickup animation's frame_base).
// Like the exe, this compares the frame number alone - frame numbers are global.
bool NGFlepIsCrawlPickupFrame(int32_t frame_number);

// patches.fpd only: whether FLEP patch `number` is selected. For behaviour the
// plugin's own C code keys on its patch map at runtime (`pPatchMap[N]` in
// Plugin_FlexiblePatcher's patches.cpp), which never shows in the image.
// Always false for a patches.bin game.
bool NGFlepFpdPatchOn(int32_t number);

// tomb4.exe's STOCK flare holding-state table (larafire.cpp, -1 terminated).
const int16_t *NGStockHoldStates();

// tomb4.exe's STOCK VetColoriFont table (20 dwords, 0x00BBGGRR).
const uint32_t *NGStockFontColors();

// Re-tint one of the port's tuned CL_ colours for a level that has REPAINTED
// that palette entry through FLEP.
//
// The CL_ constants are tomb4's own PrintString colour indices, so `shade_index`
// is the CL_ value. `stock_rgb` is the tuned 0x00RRGGBB this port draws that
// CL_ with on an unpatched game - those were measured against the reference and
// are kept EXACTLY for every game whose palette is stock, which is 8 of the 10
// installed. When the game has repainted the entry, each channel is scaled by
// the level/stock ratio of the palette's own main colour, so the tuned value
// follows the level without being replaced by a raw palette read (the classic
// font doubles its shade values on the way to the screen, so a raw read is not
// the on-screen colour either).
//
// Mists of Avalon is the worked example: its intro line asks for CL_GOLD, and
// it has repainted CL_GOLD from the stock (192,128,64) gold to a (60,125,180)
// blue - which is why that line is BLUE in the original and was gold here.
uint32_t NGFlepAdjustFontColor(int32_t shade_index, uint32_t stock_rgb);

#pragma once
#include "trng_akyvmix02_lens.h"

#include <cstdint>

// Hand-authored, best-effort support for the "AkyVMix02" third-party NGLE
// plugin, which Tomb4Plus does not implement at all (see README.md,
// "T4Plus feature: AkyVMix02 'strength checkpoint' cutscene" for the full
// reverse-engineering trail this is based on, including several rounds of
// wrong guesses corrected via real playthrough feedback).
//
// AkyVMix02 is not a single feature: this level uses it as a general-purpose
// scripted primitive in dozens of unrelated trigger groups throughout the
// level. Only the one condition proven out for the first "become stronger"
// checkpoint is implemented here: condition 112 (has the player reached
// checkpoint N). The checkpoint-reached detection, narration, and closing
// music/voice-line timing are real and confirmed in play. There is no checkpoint
// camera: flipeffect 596, once read as one and shelved, is the "drops on the
// lens" overlay (log 807 - see NGAkyVMix02LensDropsFlip in the .cpp).
//
// Extending to a later checkpoint's DETECTION/audio: capture its
// trigger-group id with T4P_DEBUG_NG_TRACE, confirm it uses condition 112
// with a new "object" id, and add a case to CHECKPOINTS[] in
// trng_akyvmix.cpp.

// AkyVMix01 condition 216, "Statics. <#>Object has a (E) wholeness status"
// (recovered from the plugin's own companion documentation file
// Plugin_AkyVMix01.trg, cross-checked against the DLL's condition jump
// table at 0x10014dc0 / handler 0x100116af). Tests a room static's
// shattered/whole state via MESH_INFO::Flags:
//   E=0 shattered by gunfire or sword, E=1 still whole/visible,
//   E=2 shattered by a flipeffect, E=3 shattered by any means.
// Movement At The Monastery polls this from ~10 GlobalTrigger condition
// groups every frame, which is what the level uses instead of floor-data
// triggers to notice that a shootable static has been destroyed.
//
// item_index: for a condition whose <#> is a moveable, the item itself - the one the
// TriggerGroup's item flags chose, else the entry's own id; -1 when there is none.
bool NGAkyVMix01Condition(uint16_t condition_code, int32_t object, uint16_t extra, int32_t item_index);

// AkyVMix01 condition 201, "Lara. (Holds) Lara <#> is just (not) driving a
// vehicle" (handler 0x1000f585). <#> = 1 "driving", 2 "not driving"; it is ANY
// vehicle, which is the point of it - the plugin's own remark points at stock
// condition 35 for "the required vehicle type". The plugin tests a byte flag
// it derives from TRNG's pointer to Lara's vehicle item index, so ours is
// simply `lara.vehicle != NO_ITEM`.
//
// TRBiohazard's script level 10 (level6.tr4, the motorbike level) gates five
// GlobalTrigger condition groups on it; while it read false those five never
// took their true branch.

// AkyVMix01 condition 224, "Enemy. The vitality percent of the enemy is <#>"
// (handler 0x10012428). <#> names a PARAM_OBJECT_ADDITIONAL record - the
// plugin's Parameters= CATEGORY 3, established by the `mov eax, 3` the handler
// makes before its get-script-record call:
//
//   word[1]  NGLE moveable id of the enemy
//   word[4]  id of a PARAM_NUMBER_RELATION record (CATEGORY 2, pinned down
//            independently by condition 122, whose <#> the plugin's own .trg
//            documents as a PARAM_NUMBER_RELATION and whose handler loads 2)
//
// and the relation record is {id, relation, value}:
//
//   1  hit_points == value% of the slot's full vitality
//   2  hit_points >
//   3  hit_points >=
//   4  hit_points <   AND the enemy is still alive
//   5  hit_points <=  AND the enemy is still alive
//
// The threshold is `objects[slot].hit_points * value / 100`, i.e. a percentage
// of a FRESH enemy of that slot (after any script Enemy= customization), not
// of the item's own starting health. The alive gate on 4/5 is the plugin's,
// and its documentation calls it out: "If the enemy is dead then 'less than X'
// conditions will never be true."
//
// TRBiohazard's script level 8 (level5.tr4) uses three of these - records 1/2/3
// at 75%, 50% and 25% of item 392, the DEMIGOD3 boss - to stage that fight:
// each threshold crossing runs a TriggerGroup that spawns the next wave.

// True for the AkyVMix01 conditions this port actually handles. The dispatcher
// needs it to tell "implemented" from "falls through to the unhandled path".
bool NGAkyVMix01IsConditionImplemented(uint16_t condition_code);

// AkyVMix01 flipeffect 538, "Earthquake. (E) Start/stop an earthquake with
// <&>parameters" (handler 0x10004835). Timer = id of a category-14
// Parameters record, Extra: 1 = start, 2 = stop. The record holds
// {type, intensity, duration_seconds, sound_id}: type 1 = a single jerk,
// 2 = a quake that decays, 3 = constant until stopped. Movement At The
// Monastery uses it for the tremor when the bell reaches its destination.
bool NGAkyVMix01FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);

// AkyVMix01 flipeffect 509 - "Lara. (Weapons) Make Lara extract <&> weapon
// immediately" (handler 0x10002596, jump table 0x10009010 indexed by flip-500).
// <&> is 1 Pistols, 2 Revolver, 3 Uzis, 4 Shotgun, 5 Grenade gun, 6 Crossbow -
// the same order as tomb4's WEAPON_ enum, so the argument IS the weapon number.
//
// The handler has six identical cases, each of which does four things through
// TRNG's own service calls rather than touching the engine directly:
//
//   1. stock condition 2 (INVENTORY_ITEM_IS_PRESENT) on that weapon's inventory
//      slot - 349/366/351/353/361/356, matching our own slot numbers exactly.
//      No weapon, no effect, which is what the .trg promises.
//   2. write the weapon number to `lara.request_gun_type`. This is the whole
//      trigger: `LaraGun` draws whatever that field names as soon as her hands
//      are free, holstering or dropping what is in them first.
//   3. stock condition 35 (LARA_IS_HOLDING_OR_DRIVING_ITEMS) with the same
//      argument - already holding it, stop.
//   4. stock flipeffect 53 (a ONE-FRAME simulated Draw key), but ONLY when
//      `lara.last_gun_type` already names this weapon.
//
// Step 4's guard looks arbitrary until you read `LaraGun`: with empty hands the
// Draw key does `request_gun_type = last_gun_type`, so pressing it when the two
// disagree would overwrite the request step 2 just made. Where they agree the
// request alone changes nothing, and the key press is what starts the draw.
//
// The two fields are named by TRNG itself. The handler reads them out of the
// savegame memory-zone descriptor table (`0x1014d010`, 9-byte records
// `{u32 address, u8 type, u32 name-ptr}`): entry 6 is "Lara. Hands. Item in the
// Hands of Lara (Following" at 0x80dec6 and entry 7 "Lara. Current Weapon (not
// necessarly in the hand)" at 0x80dec8 - i.e. `request_gun_type` and
// `last_gun_type`, two of the four consecutive int16s at 0x80dec2.
//
// TRBiohazard fires it four times: script level 3 (with the pistols) and level
// 11 three times, the last of which asks for the grenade gun and then loads
// normal ammo into it with flipeffect 507 - the moment the player picks the
// weapon up off the floor.

// AkyVMix01 flipeffect 519 - "Cheat. <&> Enable/disable to start flycheat".
// <&> is 1 = Enable, 2 = Disable (from the plugin's own Plugin_AkyVMix01.trg,
// which documents every trigger in plain text - always check for a .trg before
// disassembling). While disabled, typing DOZY must not start flycheat; a run
// already in flycheat is deliberately NOT interrupted, which is what the
// plugin's own notes describe.
//
// Movement At The Monastery fires it twice with <&> = 2, i.e. it DISABLES the
// cheat - the author locking DOZY out for this level.
bool NGAkyVMix01IsFlyCheatEnabled();
// Flipeffect 583 (log 1307): the look camera without the look key, LOCAL +0x274 of the plugin's data.
bool NGAkyVMix01GetLookForced();
void NGAkyVMix01SetLookForced(bool on);
void NGAkyVMix01ResetFlyCheat();

// AkyVMix01 flipeffect 529 - "Lara. (Move) Make all the walls climbable in <&>
// way", <&> = 1 Enable, 2 Disable. The engine derives lara.climb_status from
// the CLIMB_TYPE floordata entry once a frame; this simply forces it on. The
// plugin's own documentation notes the same limitation this produces - Lara
// cannot climb around corners on walls made climbable this way.
bool NGAkyVMix01AreAllWallsClimbable();

// AkyVMix01 flipeffect 532 - "Lara. (Holds) Make Lara get out of/off the actual
// vehicle in <&> way". <&> names a PARAM_GET_VEHICLE record (plugin-3 category
// 8); Movement At The Monastery defines one, id 1, flags 1. The record's flags
// byte picks the way (handler 0x10003caa, review round 2 entry 13): exactly 1
// the immediate exit (done in NGAkyVMix01FlipEffect itself), bit 2 the animated
// one, bits 4 / 8 the side she gets off a boat or the kayak (none: either).
// The animated exit is the plugin's since log 1310 (its frame code 0x10015798):
// every key is taken from the player, JUMP brakes for two seconds, and once the
// vehicle stands the keys to get off are pressed until she is off it.
//
// Flipeffect 533, "get in / on" with the same record, is NGAkyVMix01GetOnVehicle
// in trng_akyvmix.cpp (log 888).
struct AkyVMix01VehicleExit {   // the plugin's level data 0x100224b3 .. 0x100224b6
	uint8_t leaving;
	int16_t slot;       // the slot with Lara's animations for the vehicle, as the record names it
	uint8_t side;       // 1 left, 2 right
};
void NGAkyVMix01StartVehicleExit(int16_t slot, uint8_t flags);
const AkyVMix01VehicleExit& NGAkyVMix01GetVehicleExit();
void NGAkyVMix01SetVehicleExit(const AkyVMix01VehicleExit& state);
void NGAkyVMix01ResetVehicleExit();

// Captures one of the plugin's Parameters= records at script-parse time:
// category 14 (earthquake, flipeffect 538), category 3 (PARAM_OBJECT_ADDITIONAL)
// and category 2 (PARAM_NUMBER_RELATION), the latter two for condition 224.
// Returns true if the record was stored, false to leave the caller's
// "unimplemented" logging in place.
bool NGAkyVMix01RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count);

// Per-frame driver for a running earthquake; call once per game frame.
void NGAkyVMix01UpdateEarthquake();
void NGAkyVMix01ResetEarthquake();
// Flipeffect 542's invulnerable enemy: its hit points are kept at 1, once a frame.
void NGAkyVMix01UpdateInvulnerableEnemy();
void NGAkyVMix01ResetInvulnerableEnemy();
void NGAkyVMix01RestoreInvulnerableEnemy(int32_t item_index);
// Flipeffect 548's Baddy with infinite ammunition: his bullet count is kept at
// 1, once a frame (log 934).
void NGAkyVMix01UpdateInfiniteAmmoBaddy();
void NGAkyVMix01ResetInfiniteAmmoBaddy();
void NGAkyVMix01RestoreInfiniteAmmoBaddy(int32_t item_index);
int32_t NGAkyVMix01GetInfiniteAmmoBaddy();
// Flipeffect 554's mutant, held in his harmless rage for ever or for a time
// above the engine's 20 seconds (log 935).
void NGAkyVMix01UpdateMutantRage();
void NGAkyVMix01ResetMutantRage();
void NGAkyVMix01GetMutantRage(int32_t* mode, int32_t* item, int16_t* time, int32_t* counter);
void NGAkyVMix01RestoreMutantRage(int32_t mode, int32_t item, int16_t time, int32_t counter);

// Flipeffects 526 / 527 / 530 (log 1267): the sun's, the first and the second sky
// layer's colour pulsing between two colours, and 525, the sun's one slow change.
// The fields are the plugin's (trng_akyvmix.cpp has their meaning).
const int32_t AKYVMIX01_COLOUR_CYCLES = 3;
struct AkyVMix01ColourCycle {
	uint8_t flag, mode, phase;
	bool running;
	uint8_t from[3], to[3];   // r, g, b
	int16_t now[3];           // in hundredths
	int16_t speed;
	uint16_t step, counter, total;
	int16_t colour_id;        // the record's, as the plugin keeps it
};
struct AkyVMix01SunFade {
	uint8_t flag;
	bool running;
	uint16_t frames, counter;
};
// The head of a cycle: sets the colour a change or pulse that has ended leaves behind.
void NGAkyVMix01CycleBegin();

// Flipeffects 531 (the sun moved along three axes), 524 (along one, log 1266) and
// 565 (a pulsing colour on up to five objects), log 926. Reset at a level start, driven once a game
// frame, saved as the private chunk 0x8473 (trng_savegame.cpp) - in a hub's
// level block too, as the plugin's own level data is.
struct NGAkyVMix01LightState {
	uint16_t sun_flags;       // 1 the "a move is on" flag, 2 the mover runs, 4 the sun was moved
	uint16_t sun_frames;      // the mover's counter, 0xffff = no end
	int16_t sun_speed[3];     // x, y, z a frame
	int32_t sun_pos[3];       // gfLensFlare, used when flag 4 is set
	uint16_t axis_flags;      // 524: 1 its "a move is on" flag, 2 the mover runs; high byte the direction
	uint16_t axis_speed;      //   0 from the arrival on
	uint16_t axis_step;       //   the running mover's own speed
	int32_t axis_target;
	uint16_t pulse_active[5];
	int16_t pulse_item[5];
	uint32_t pulse_colour[5]; // 0xRRGGBB
	bool colours;             // log 1267: something below is to be saved
	uint16_t sun_coloured;    //   a trigger set the sun's colour
	uint32_t sun_colour;      //   0xRRGGBB
	AkyVMix01SunFade fade;
	AkyVMix01ColourCycle cycles[AKYVMIX01_COLOUR_CYCLES];
};
// Log 1271: the eight flipeffects on objects (539, 555, 556, 570, 573 - 576). What the plugin keeps
// of them in its LOCAL block - 555's five places, 570's platform, 576's slot - goes into TRNG's chunk
// 0x8046 in its form (trng_akyvmix01_savedata.cpp); all of it, and what the plugin forgets, into the
// port's chunk 0x847B (trng_savegame.cpp).
const int32_t AKYVMIX01_BLOCK_PLACES = 5;
struct AkyVMix01BlockPlace {   // flipeffect 555: LOCAL +0x11f + 4i / +0x121 + 4i / +0x133 + 2i / +0x13d + i
	int16_t seconds;           // the time to shiver, -1 = for ever
	int16_t item;              // the falling block (item index)
	uint16_t on;
	uint8_t armed;             // 1: the next shiver that starts is given the time
};
void NGAkyVMix01ResetObjects();
void NGAkyVMix01ObjectsCycleBegin();
void NGAkyVMix01GetBlockPlaces(AkyVMix01BlockPlace* out);
void NGAkyVMix01SetBlockPlaces(const AkyVMix01BlockPlace* in);
// 570: the platform the plugin's block names (LOCAL +0x23f, kept after its arrival) and whether it
// is still on its way (+0x23e).
int16_t NGAkyVMix01GetPlatform(bool* running);
void NGAkyVMix01SetPlatform(int16_t item, bool running);
// 576: the slot the plugin's block names (LOCAL +0x24d, 0 = none) - its mask is the slot's.
int16_t NGAkyVMix01GetShatterSlot();
void NGAkyVMix01SetShatterSlot(int16_t slot, uint32_t mask);
// Log 1298: the six flipeffects on traps (558 - 563), as the plugin's LOCAL block holds them
// (+0x150 .. +0x1a0; trng_akyvmix01_savedata.cpp).
const int32_t AKYVMIX01_TRAP_PLACES = 5;
struct AkyVMix01BallPlace {    // 558: LOCAL +0x150 + i / +0x169 + 2i / +0x155 + 2i / +0x15f + 2i
	uint8_t on;
	int16_t item;              // the rolling ball
	int16_t x, z;              // its speed each frame, -1 = as it is
};
struct AkyVMix01SpikePlace {   // 559: LOCAL +0x174 + 6i: on, item (2), ticks (2), done
	uint8_t on;
	int16_t item;              // the teeth spikes
	int16_t ticks;             // the pause between two extensions
	uint8_t done;              // this pause has been given
};
struct AkyVMix01SquishyTime {  // 563: LOCAL +0x19a / +0x19f / +0x19d / +0x19b
	uint8_t on;
	int16_t item;
	int16_t seconds;
	int16_t counter;           // frames since
};
struct AkyVMix01TrapState {
	AkyVMix01BallPlace balls[AKYVMIX01_TRAP_PLACES];
	AkyVMix01SpikePlace spikes[AKYVMIX01_TRAP_PLACES];
	int16_t joby_speed, joby_speed_item;     // 560: LOCAL +0x192 / +0x194, a speed of 0 = none held
	int16_t joby_length, joby_length_item;   // 561: LOCAL +0x196 / +0x198
	AkyVMix01SquishyTime squishy;
};
void NGAkyVMix01GetTraps(AkyVMix01TrapState* out);
void NGAkyVMix01SetTraps(const AkyVMix01TrapState* in);
// Log 1306: the seven flipeffects on effects (564, 566 - 569, 571, 572), as the plugin's LOCAL block holds them
// (+0x1a2 .. +0x1ce, +0x1f2 .. +0x23d, +0x241 .. +0x24c).
const int32_t AKYVMIX01_EFFECT_PLACES = 5;
struct AkyVMix01SprinklerPlace {   // 564: LOCAL +0x1a2 + i / +0x1bb + 2i / +0x1a7 + 2i / +0x1b1 + 2i / +0x1c5 + 2i
	uint8_t on;
	int16_t item;
	int16_t shower, drip;      // seconds, -1 for ever, 0 not (or no longer)
	int32_t counter;           // frames of the phase it is in
};
struct AkyVMix01EmitterPlace {     // 568: LOCAL +0x1fd + 7i: on, pause, blow, length (2), item (2); 569: +0x220 + 6i, without blow
	uint8_t on, pause, blow;   // 3: never blows / never stops
	int16_t item, size;        // -1 as it is
};
struct AkyVMix01RopeTime {         // 566: LOCAL +0x1f2 on, +0x1f3 item, +0x1f7 seconds, +0x1f9 state (+0x1f5 the item while it is 2)
	uint8_t on;
	uint8_t state;             // 1 not lit yet, 2 burns for ever, 3 its time runs
	int16_t item, seconds;
};
struct AkyVMix01MineTime {         // 571: LOCAL +0x241 on, +0x242 counter, +0x244 seconds, +0x246 item, +0x248 flag
	uint8_t on;
	uint8_t flag;              // its item_flags[0] in the savegame, which holds no mine
	bool put_back;             // ... to be put back in the next frame
	int16_t item, seconds;
	int32_t counter;
};
struct AkyVMix01GrenadeTime {      // 572: LOCAL +0x24a on, +0x24b item for the one that explodes for ever
	uint8_t endless;
	bool hidden, put_back;     // from a savegame: its mesh is gone; to be put back in the next frame
	int16_t item, left;        // left: from a savegame, frames
};
struct AkyVMix01EffectState {
	AkyVMix01SprinklerPlace sprinklers[AKYVMIX01_EFFECT_PLACES];
	AkyVMix01EmitterPlace flames[AKYVMIX01_EFFECT_PLACES], steams[AKYVMIX01_EFFECT_PLACES];
	AkyVMix01RopeTime rope;
	uint8_t floor_on;          // 567: LOCAL +0x1fa / +0x1fb, the floor named last that must not burn
	int16_t floor_item;
	AkyVMix01MineTime mine;
	AkyVMix01GrenadeTime grenade;
};
void NGAkyVMix01GetEffects(AkyVMix01EffectState* out);
void NGAkyVMix01SetEffects(const AkyVMix01EffectState* in);
bool NGAkyVMix01SprinklerSteered(int32_t item_index);   // 564 steers it (ControlSprinkler)
// Log 1301: what the flipeffects on enemies hold (544, 545, 547, 549 - 553, 557, in this order).
const int32_t AKYVMIX01_ENEMY_HOLDS = 10;   // the tenth: 540, a creature whose touch does not hurt (log 1302)
struct AkyVMix01EnemyHold {
	uint8_t kind;              // 0 .. AKYVMIX01_ENEMY_HOLDS - 1
	uint8_t on;                // 1; for the laser head 2 = its charge instead of its status
	uint8_t armed;             // 545 / 553: the next shot / fish is given the time
	int16_t item;
	int16_t value;             // seconds for 545 / 553, else what is written
};
// One of each kind, as the plugin's LOCAL block holds them; on = 0: none.
void NGAkyVMix01GetEnemyHolds(AkyVMix01EnemyHold* out);
void NGAkyVMix01SetEnemyHolds(const AkyVMix01EnemyHold* in);
// Log 1302: what the flipeffects on Lara keep. The first is the game's (the plugin's GLOBAL block and
// what it forgot), the other two a level's (LOCAL +0xa7 .. +0xe2).
struct AkyVMix01LaraState {
	bool tank_on, tank_held;       // 516: it runs; she is out of the water and her air is held
	bool tank_saved_set, tank_last_set;
	int16_t tank_air;              // the tank's air, 1800 = a minute
	int16_t tank_saved;            // way 3's
	int16_t tank_last;             // the level before's, for way 5
	bool endless_dash;             // 518
	int16_t flare_wait;            // 510: frames the flare's age is still held at 30
	bool air_running;              // 515: this level's; the way asked for, the way running, its frame
	uint8_t air_wanted, air_now, air_tick;
};
const int32_t AKYVMIX01_LARA_SETS = 5;
struct AkyVMix01SwitchCount {      // 536: LOCAL +0xc0 + 4i / +0xd4 + i / +0xd9 + 2i
	uint8_t on, anim_on, anim_off;
	bool at_end;                   // it stood on its last frame the frame before
	int16_t item, count;
};
struct AkyVMix01SlotChange {       // 534 with a set: LOCAL +0xa7 + 5i
	uint8_t on;
	int16_t item, slot;
};
void NGAkyVMix01GetLaraEffects(AkyVMix01LaraState* state, AkyVMix01SwitchCount* counts, AkyVMix01SlotChange* slots);
int16_t NGAkyVMix01AirStep(uint8_t way);   // 515: what a way adds to her air
void NGAkyVMix01SetLaraGameState(const AkyVMix01LaraState* state);
void NGAkyVMix01SetLaraLevelState(const AkyVMix01SwitchCount* counts, const AkyVMix01SlotChange* slots);
// Log 1303: what flipeffects 512, 513 and 517 keep of the screen timer (the plugin's GLOBAL +0x0a .. +0x19).
struct AkyVMix01TimerState {
	uint8_t mode;              // 0 the engine's own way, 1 counting down (512), 2 another time is shown (513)
	bool keep, kept_down;      // 517: it is being kept for the next level; it was a countdown
	int32_t shown, running;    // 513: on the screen; the timer's own
	int32_t kept;
};
void NGAkyVMix01GetTimer(AkyVMix01TimerState* out);
void NGAkyVMix01SetTimer(const AkyVMix01TimerState* in);
// Log 1304. 580: the mechanical scarab lasts for ever (the plugin's GLOBAL +0x56). A level's script line has set how the
// inventory shows an item: what 584 changed there is over.
bool NGAkyVMix01GetScarabEndless();
void NGAkyVMix01SetScarabEndless(bool endless);
void NGAkyVMix01InventoryScripted(int32_t index);
// Log 1305. The counts flipeffects 577 - 579 and conditions 123 - 127 work with, as the plugin keeps them in its LOCAL and
// GLOBAL blocks: distance (metres), secrets, ammunition, time (seconds); medipacks big, small, "special".
const int32_t AKYVMIX01_STATISTICS = 4;
struct AkyVMix01Statistics {
	int16_t level_packs[3], game_packs[3], phase_packs[3];
	uint8_t packs_on[3], phase_on[AKYVMIX01_STATISTICS];          // 578's phase runs
	int32_t level[AKYVMIX01_STATISTICS], level_start[AKYVMIX01_STATISTICS];
	int32_t game[AKYVMIX01_STATISTICS];
	int32_t phase[AKYVMIX01_STATISTICS], phase_start[AKYVMIX01_STATISTICS];
	int32_t time_base;   // seconds TRNG's clock had shown before a jump reset the hub, and the clock with it
};
void NGAkyVMix01NoteMedipack(bool large);                         // Lara has used one
void NGAkyVMix01StatisticsInitLevel(bool from_savegame);          // cbInitLevel: the savegame or the hub is back
void NGAkyVMix01GetStatistics(AkyVMix01Statistics* out);
void NGAkyVMix01SetLevelStatistics(const AkyVMix01Statistics* in);
void NGAkyVMix01SetGameStatistics(const AkyVMix01Statistics* in);
// Lara cannot use this object now (534's mark): asked where she would begin to.
bool NGAkyVMix01UseDisabled(const ITEM_INFO* item);
// The plugin's four actions, 150 - 153; 0 for any other number, else TRNG's repeat rule (1 / 2).
int32_t NGAkyVMix01Action(uint16_t action_number, int32_t item_index, uint32_t flags);
// Chunk 0x847B's words after its tag; 0 when there is nothing to save.
int32_t NGAkyVMix01ObjectWords(uint16_t* out, int32_t max_words, bool for_hub);
void NGAkyVMix01ReadObjectWords(const uint16_t* words, int32_t count);

void NGAkyVMix01ResetLights();
void NGAkyVMix01UpdateLights();
// False when everything is as a level start leaves it (nothing to save).
bool NGAkyVMix01GetLightState(NGAkyVMix01LightState* out);
void NGAkyVMix01SetLightState(const NGAkyVMix01LightState* in);

// Log 1106: AkyVMix01's state as the plugin keeps it in its own level data, for TRNG's chunk
// 0x8046 (trng_akyvmix01_savedata.cpp). Every field has a home in the plugin's LOCAL block
// (the offsets are there); the sun mover and the earthquake are also a progressive action each.
struct AkyVMix01PluginState {
	bool all_walls_climbable;      // 529
	bool sun_active;               // 531: the plugin's "a move is on" flag
	bool sun_running;              // its progressive action (type 9) exists
	uint16_t sun_frames;           // the action's counter, 0xffff = no end
	int16_t sun_dx, sun_dy, sun_dz;
	bool axis_active;              // 524: its flag, and its progressive action (type 6)
	bool axis_running;
	uint8_t axis_direction;        // 1..6, kept when a move is over
	uint16_t axis_speed;           // the plugin's word, 0 once the move is over
	uint16_t axis_step;            // the action's own speed
	int32_t axis_target;
	bool quake_running;            // 538: its progressive action (type 12) exists
	bool quake_active;             // "keep shaking"
	bool quake_stop_sound;         // stop the sound once the shaking is over
	bool quake_ended;              // the action has ended (set by it, cleared by the next 538)
	int32_t quake_intensity;
	int32_t quake_frames_left;     // -1 = until stopped
	uint16_t quake_sound_word;     // the plugin's word: 0 before any 538 of the level, 0xffff none, else the sound
	uint16_t quake_duration;       // the record's seconds as the last 538 read them, 0xffff none
	int32_t invulnerable_item;     // 542, -1 none
	int32_t infinite_ammo_item;    // 548, -1 none
	int32_t rage_mode, rage_item;  // 554
	int16_t rage_time;
	int32_t rage_counter;
	bool pulse_active[5];          // 565
	int16_t pulse_item[5];
	uint32_t pulse_colour[5];      // 0xRRGGBB
	AkyVMix01SunFade fade;         // 525, type 7
	AkyVMix01ColourCycle cycles[AKYVMIX01_COLOUR_CYCLES];   // 526 / 527 / 530, types 8, 10, 11
};
void NGAkyVMix01GetPluginState(AkyVMix01PluginState* out);
void NGAkyVMix01SetPluginState(const AkyVMix01PluginState* in);

// Savegame chunk 0x8464 (log 723): the part of this file's state that a level
// load resets and no other chunk carries.
struct NGAkyVMixSavedState {
	uint16_t flags;            // 1 fly cheat DISABLED, 2 all walls climbable, 4 earthquake running,
	                           // 0x10 its "keep shaking" flag, 0x20 the next-but-one field is sound | stop mark,
	                           // 0x40 (log 1106) AkyVMix01's walls / quake / enemies are in TRNG's 0x8046, not here
	uint16_t checkpoint_mask;  // AkyVMix02 checkpoint ids already reached (bit = id)
	int16_t quake_type;
	int32_t quake_intensity;
	int32_t quake_start_intensity; // with flag 0x20: sound id (low word, 0xffff none), bit 16 = stop it when still
	int32_t quake_frames_left;
	int16_t invulnerable_item; // flipeffect 542's enemy, -1 none (log 783)
	int16_t infinite_ammo_item; // flipeffect 548's Baddy, -1 none (log 934)
};
void NGAkyVMix02ResetCheckpoints();
void NGAkyVMixGetSavedState(NGAkyVMixSavedState *out);
void NGAkyVMixRestoreSavedState(const NGAkyVMixSavedState *in);

bool NGAkyVMix02Condition(uint16_t condition_code, int32_t object, uint16_t extra);
bool NGAkyVMix02FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);

// AkyVMix02 "variable arithmetic" primitive (flip 587 + condition 114),
// recovered from the plugin DLL's disassembly (see trng_akyvmix.cpp,
// "Variable-op Parameters records"). Both triggers reference a
// per-level Parameters= record (category 1) by id; the record encodes an
// operation (set/add/sub or a comparison mode), a source (immediate value
// or another variable) and a destination/target variable in the plugin's
// own integer variable bank. Movement At The Monastery's four-hole spike
// puzzle counts hole switches through variable 43 this way, and gates the
// exit door's TriggerGroup on "variable 43 == 4".

// Captures one raw category-1 or category-3 Parameters record at script-parse
// time (words[0] = record id, then up to 11 payload words). Returns true if the
// record was stored (i.e. the category is understood); false leaves the
// existing "unimplemented" logging to the caller.
bool NGAkyVMix02RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count);

// ---------------------------------------------------------------------------
// AkyVMix02 on-screen text panels: flipeffect 591 + category-3 Parameters
// records. This is the mechanism the original engine uses to draw Movement At
// The Monastery's "Bells 1/9" counter (top left, warm tan) and its objective
// banners ("Meet with Yeshe the monk.", ...) - the level has ~24 of these
// records. Recovered from the plugin DLL:
//
//   flipeffect 591 handler 0x1000a62a: Get(GET_MY_PARAMETER_COMMAND=9,
//     Index = PARAM_ type 3, SecondaryIndex = <&>record id), then copies the
//     record into per-slot arrays and sets the slot's visible flag from (E):
//     (E) == 0 -> show, (E) == 1 -> hide.
//   draw loop 0x10021dd0..0x1002bdcc: `for slot in 0..4`, skip unless
//     visible[slot], then x = x_field * screen_width / 1000 (the classic
//     0x10624dd3/`sar 6` divide-by-1000), same for y; fetches the record's NG
//     string via Get(code 12, Index = string id) and formats it through a
//     vsprintf wrapper (0x10033d50) with up to three integer arguments.
//   value selectors 0x10023bb0.. : a linear if/else chain per selector field.
//
// EXACTLY 5 slots: every per-slot array in the DLL is 5 entries wide and the
// loop is `inc cl; cmp cl, 5; jb`.
#define AKYVMIX02_PANEL_SLOTS 5

// Record body layout, one word per field, as flipeffect 591 reads it:
//   [0] id            the <&> the flipeffect names
//   [1] slot          1-based panel slot (DLL: `slot = body[2] - 1`)
//   [2] x             thousandths of the screen WIDTH
//   [3] y             thousandths of the screen HEIGHT
//   [4] style         DLL reads only the low byte; 1 little, 2 half, 3 normal,
//                     4 double size (TRNG's text-size byte 0x10 / 3 / 0 / 0xc;
//                     log 1255)
//   [5] color         low byte: a CL_ number, above 8 = 0 (5 = CL_METAL the
//                     objective banners, 6 = CL_GOLD the bells counter)
//   [6] string_id     the NG string to print. It is a FORMAT: this level's
//                     string 302 is literally "Bells %d/9".
//   [7..9] selectors  which value to substitute for each conversion, in order.
//                     0xffff = unused (a plain-text panel uses all three).
//                       0..44  -> the plugin's whole numbers of the GAME
//                       45..89 -> plugin variable (selector - 44) in the bank
//                                 flipeffect 587 arithmetic writes, i.e. the
//                                 one we already implement. The bells counter
//                                 is selector 45 = variable 1, verified reading
//                                 9 immediately after the parcours.
//                       90..305 -> TRNG's memory variables and the plugin's
//                                 decimal numbers (log 1254, the table at
//                                 AkyVMix02ResolvePanelValue)
//
// x and y below 0 name a whole number of the plugin that holds the place
// (AkyVMix02OverlayCoordinate, as for the pictures; log 1254).
//
// Flipeffect 591 COPIES the record into the slot (log 1104) - the arrays of the
// plugin's GAME data, one entry per slot: x 0x1003e5e6, y 0x1003e5f0 (words),
// style 0x1003e5fa, colour 0x1003e5ff (bytes), string 0x1003e604, the three
// selectors 0x1003e60e / 0x1003e618 / 0x1003e622 (words), visible 0x1003e62c
// (byte); 0x1003e631 the slot written last. (E) 0 show, 1 hide (the SLOT,
// whatever it shows), any other value copies only.
struct AkyVMix02PanelCopy {
	uint16_t x, y;
	uint8_t style, color;
	uint16_t string_id;
	uint16_t sel[3];
	uint8_t visible;
};
bool NGAkyVMix02PanelFlip(uint16_t record_id, uint16_t mode);

// Per-frame HUD draw pass for all visible panels. Call from DrawGameInfo,
// alongside the other NG HUD elements.
void NGAkyVMix02DrawPanels();

// What one of the plugin's 306 variables reads (a panel's selector, a line of flipeffect 588's screen): false for a number it does
// not know.
bool NGAkyVMix02ReadSelector(uint16_t selector, bool* decimal, int32_t* whole, double* real);

// Clears every slot: the title level, and before a savegame is restored - not
// at every level start (the plugin keeps them with the game, log 1104).
void NGAkyVMix02ResetPanels();

// The port's own chunk 0x8438 (written until log 1104, still read): the record
// a visible slot shows.
uint16_t NGAkyVMix02GetPanelSlotRecord(int32_t slot);
void NGAkyVMix02SetPanelSlotRecord(int32_t slot, uint16_t record_id);
// TRNG's savegame (the plugin's GLOBAL block): the five copies and 0x1003e631.
void NGAkyVMix02GetPanelState(AkyVMix02PanelCopy* slots, uint8_t* last_slot);
void NGAkyVMix02SetPanelState(const AkyVMix02PanelCopy* slots, uint8_t last_slot);

// ---------------------------------------------------------------------------
// Flipeffect 595 - the fading 2D sprite overlay.
//
// Handler 0x1000a835. <&> carries the whole packed `(mode << 8) | record_id`
// value (the same dispatch convention flips 587/591 document above), where
// mode 0 = start and mode 1 = stop; the level emits ids 1-5 to start and
// 257-261 to stop. The record is a plugin-4 **category-5** `Parameters=`
// record (a handler's record category is simply the constant it loads into
// `eax` before the get-script-record call - 1 for flip 587, 3 for 591, 5 here).
//
// Record body, one word per field:
//   [0]  id             the <&> the flipeffect names, 1-5
//   [1]  slot           1-based runtime channel, 1-5 (the DLL decrements it);
//                       two records may share a channel, so starting one
//                       replaces whatever else was in that channel
//   [2]  sprite_object  object slot holding the sprite - 463 = DEFAULT_SPRITES
//   [3]  sprite_index   index within that object's sprite range
//   [4]  x              thousandths of screen WIDTH, left edge
//   [5]  y              thousandths of screen HEIGHT, top edge
//   [6]  w              thousandths of screen WIDTH
//   [7]  h              thousandths of screen HEIGHT
//   [8]  opacity        0 in every record this level ships; see the .cpp
//   [9]  fade_in        frames to ramp up
//   [10] fade_out       frames to ramp down
//   [11] hold           frames to stay at full; -1 (IGNORE) = until stopped,
//                       **-2 = endless pulse** (in -> out -> in ...), 0 = none
//   x, y, w, h below 0 name one of the plugin's whole numbers instead (-90 the
//   game's 1, -1..-44 the game's 2..45, -45..-89 the level's 1..45).
//
// The per-frame manager (0x1002d143..0x1002f33f, log 1104) ramps a grey value
// `(25500 / fade) * tick / 100` and passes it as a packed COLORREF, i.e. the
// overlay brightens from BLACK to full and back - which is why it is drawn
// additively (see the .cpp). Its state per channel is the plugin's LEVEL data,
// one array entry per channel - what TRNG's savegame carries:
#define AKYVMIX02_OVERLAY_SLOTS 5
struct AkyVMix02OverlayChannel {
	uint16_t sprite_object;   // 0x1003e76c
	uint16_t sprite_index;    // 0x1003e776
	int16_t x, y, w, h;       // 0x1003e780, 0x1003e78a, 0x1003e794, 0x1003e79e
	uint8_t opacity;          // 0x1003e7a8: 0 -> 0xfe, 1 -> 0xff at the first frame
	int16_t fade_in;          // 0x1003e7ad: -1 = done / none
	int16_t fade_out;         // 0x1003e7b7: -1 = done / none
	uint16_t tick;            // 0x1003e7c1
	int16_t hold;             // 0x1003e7cb
	uint16_t hold_count;      // 0x1003e7d5
	int16_t fade_in_saved;    // 0x1003e7df: the pulse's next fade-in
	uint32_t colour;          // 0x1003e7e9
	uint8_t stop;             // 0x1003e7fd: a stop cuts instead of fading
	uint16_t step;            // 0x1003e802: 25500 / fade
	uint16_t r, g, b;         // 0x1003e80c, 0x1003e816, 0x1003e820
	uint8_t full;             // 0x1003e82a: has been at full
	uint8_t state;            // 0x1003e82f: 0 off, 1 in / at full, 2 out / stopped, 3 turning
};

// Flipeffect 595 itself: (E) 0 starts, 1 stops; any other value only copies
// the record into its channel.
bool NGAkyVMix02OverlayFlip(uint16_t record_id, uint16_t mode);
// TRNG's savegame (the plugin's LOCAL block): the five channels and 0x1003e76b.
void NGAkyVMix02GetOverlayState(AkyVMix02OverlayChannel* channels, uint8_t* last_channel);
void NGAkyVMix02SetOverlayState(const AkyVMix02OverlayChannel* channels, uint8_t last_channel);

// Per-frame advance + draw for all five channels. Call from the HUD pass,
// alongside NGAkyVMix02DrawPanels.
void NGAkyVMix02DrawSpriteOverlays();

// Clears every channel. Call on level setup, before the savegame restore.
void NGAkyVMix02ResetSpriteOverlays();

// Flipeffect 596: drops on the camera lens (Parameters category 6; one effect
// at a time). `extra` 0 starts the record, 1 stops it the way the record says.
bool NGAkyVMix02LensDropsFlip(uint16_t record_id, uint16_t extra);
// Per-frame advance + draw; call beside NGAkyVMix02DrawSpriteOverlays.
void NGAkyVMix02LensCycle();      // once a frame of the game (log 1310)
void NGAkyVMix02DrawLensDrops();

// Plugin_AkyVMix02's CB_CYCLE_END routine (flipeffect 598): see trng_akyvmix.cpp.
void NGAkyVMix02CycleEnd();
void NGAkyVMix02ResetLensDrops();
// The port's own chunk 0x846B (written until log 1104, still read): the record,
// the state and the stop mode; the drops build up again.
bool NGAkyVMix02GetLensDropsState(uint16_t* out_record, uint16_t* out_active, uint16_t* out_mode);
void NGAkyVMix02SetLensDropsState(uint16_t record, uint16_t active, uint16_t mode);
// TRNG's savegame (the plugin's LOCAL block, log 1104): the effect's state with
// its drops. The record's values the plugin copies to 0x1003e834..0x1003e856 are
// the script's record of `record_id` (0x1003e85b).
#define AKYVMIX02_LENS_SAVED_DROPS 100
struct AkyVMix02LensSaved {
	uint16_t record_id;    // 0x1003e85b
	uint8_t active;        // 0x1003e857
	uint8_t mode;          // 0x1003e858
	int16_t shown;         // 0x1003e859
	uint16_t xs[AKYVMIX02_LENS_SAVED_DROPS];   // 0x1003e85d
	uint16_t ys[AKYVMIX02_LENS_SAVED_DROPS];   // 0x1003e925
	uint16_t first;        // 0x1003e9ee
	uint8_t new_latch;     // 0x1003e9f0
	uint8_t lost;          // 0x1003e9f1
	int16_t out_tick;      // 0x1003e9f2
	int16_t in_tick;       // 0x1003e9f4
	uint8_t replace;       // 0x1003e9f6
	aky02::LensState rules;   // 0x1003e9f8 .. 0x1003ea03, 0x1003ed7c
};
// The lens-drop record of this level with that id, its 19 fields in flipeffect 596's order.
bool NGAkyVMix02GetLensRecordWords(uint16_t record_id, uint16_t* words);
void NGAkyVMix02GetLensSaved(AkyVMix02LensSaved* out);
void NGAkyVMix02SetLensSaved(const AkyVMix02LensSaved* in);
// Flipeffect 598's flag (0x1003e9ed) and CB_CYCLE_END's "released this cycle" (0x1003e9f7).
void NGAkyVMix02GetFlareArm(uint8_t* armed, uint8_t* latch);
void NGAkyVMix02SetFlareArm(uint8_t armed, uint8_t latch);
// The plugin's switch bytes 0x1003ea05 + n (n 0..255; byte 0 is cbInitLevel's LevelNow, which
// condition 111 / flipeffect 599 reach as "switch 0") and LevelOld 0x1003ea04.
uint8_t NGAkyVMix02GetSwitchByte(int32_t n);
void NGAkyVMix02SetSwitchByte(int32_t n, uint8_t value);
uint8_t NGAkyVMix02GetLevelOld();
void NGAkyVMix02SetLevelOld(uint8_t level);
// NGLevelSetup, after the resets: cbInitLevel's LevelNow / LevelOld (not on a savegame load,
// whose block brings LevelOld - FIL flags 0x3d).
void NGAkyVMix02InitLevel(bool from_savegame);
// The plugin's 45 whole numbers and 5 decimals of the level / the game, as stored (a decimal
// by its float's bits): local = the level's, index 1..45 / 1..5.
int32_t NGAkyVMix02GetBankInt(bool game, int32_t index);
void NGAkyVMix02SetBankInt(bool game, int32_t index, int32_t value);
uint32_t NGAkyVMix02GetBankFloatBits(bool game, int32_t index);
void NGAkyVMix02SetBankFloatBits(bool game, int32_t index, uint32_t bits);

// The authored screen rect of an overlay record, as fractions of the screen
// (centre x/y and width/height). The meditation card uses this so its own image
// lands exactly on top of the glow overlay that frames it - they are the same
// artwork, and in the reference they are perfectly congruent. Returns false if
// the level has no such record.
bool NGAkyVMix02GetOverlayRect(uint16_t record_id, float* out_center_x, float* out_center_y, float* out_width, float* out_height);
// The port's own chunk 0x843B (written until log 1104, still read): record, phase (1 fading in,
// 2 at full, 3 fading out) and tick per channel, derived from / turned into the channel's state.
bool NGAkyVMix02GetOverlaySlotState(int32_t slot, uint16_t* out_record, uint16_t* out_phase, uint16_t* out_tick);
void NGAkyVMix02SetOverlaySlotState(int32_t slot, uint16_t record, uint16_t phase, uint16_t tick);

// Zeroes the plugin variable bank. Call on level setup (savegame restore
// re-populates it from chunk 0x8435 afterwards, same order as the flipmap
// alternation state).
void NGAkyVMix02ResetVariables();
// Log 918. Before a savegame FILE is read: zeroes the plugin's variables of
// the GAME, which chunk 0x8435 names only when they are not zero.
void NGAkyVMix02ResetGlobalVariables();
// Whether a number of chunk 0x8435 is one of the game's variables (a hub's
// level block carries only the level's).
bool NGAkyVMix02VariableIsGlobal(int32_t index);
// T4P_DEBUG_AKYVMIX_SELFTEST - see trng_akyvmix.cpp. Call once per frame.
void NGAkyVMix02DebugSelfTest();

// Savegame accessors for the variable bank (chunk 0x8435).
int32_t NGAkyVMix02GetVariableBankSize();

// T4P_DEBUG_DUMP_AKYVMIX_VARS - see trng_akyvmix.cpp. Call once per frame.
void NGAkyVMix02DebugDumpVariables();
int32_t NGAkyVMix02GetVariable(int32_t index);
void NGAkyVMix02SetVariable(int32_t index, int32_t value);

// Advances the self-paced cutscene sequencer, if one is active. Call once
// per game frame (see NGFrameFinish, trng.cpp).
void NGAkyVMix02Update();
// AkyVMix02's cbCycleBegin half that stages flipeffects 592 ("load level <&>,
// Lara to start position (E)") and 594 ("restore backup savegame") - called at
// the top of a frame, after the pending level load of the frame before has
// been handed to the engine and before the engine tests it (log 933).
void NGAkyVMix02CycleBegin();

// True for the whole duration of a running sequence (narration through the
// closing flyby). NOT used to freeze Lara - she stays under full player
// control the whole time (confirmed via real playthrough: freezing her was
// tried and was wrong). Exposed for any future need to know
// "is a checkpoint cutscene currently playing".
bool NGAkyVMix02IsSequenceActive();

// Exposed for whatever eventually gates the pole-swing jump (or other
// "become stronger" content) — not yet wired to anything, since that gate
// wasn't located this session.
bool NGAkyVMix02IsCheckpointReached(int32_t checkpoint_id);

// ---------------------------------------------------------------------------
// Plugin_AkyVMix03 flipeffect 603 - the SOUND SAMPLE EDITOR.
//
// Decoded 2026-08-26 from the plugin's own dispatcher (`cbFlipEffectMine` at
// 0x100017b0: `index = FlipNumber - 592`, jump table at 0x10003fac, so 603 is
// entry 11 -> handler 0x10001a6b). It reads tomb4's `Ptr_VetSoundIndices`
// (0x7F7580 = our `sample_lut`) and `Ptr_VetSoundInfos` (0x7F7584 = our
// `sample_infos`, stride 8 = one `SAMPLE_INFO`) and edits a sample in place.
//
// NOTE FOR ANYONE FOLLOWING THE OLDER NOTES: an earlier session attributed 603
// to the handler at 0x1000376d and concluded it was a ROOM-PROPERTY system
// writing `FROOM_` bits. That handler is jump-table entry 17, i.e. flipeffect
// **609**, which this level never fires. The room-flag reading was a correct
// decode of the wrong trigger. See docs/unimplemented-and-open.md.
//
// The trigger's arguments: Timer = the id of a plugin category-3 `Parameters=`
// record; Extra = 0 enables the slot, non-zero disables it.
//
// The record is `id, slot, target_sfx, source_sfx, volume, radius, randomness,
// pitch, flags`, where `slot` is 1-based (50 slots) and every field but the
// first three may be IGNORE (0xffff) meaning "leave alone":
//   source_sfx  copy the whole 8-byte SAMPLE_INFO from that sample first
//   volume      0-100  -> SAMPLE_INFO.volume     = v * 255 / 100
//   radius             -> SAMPLE_INFO.radius     (raw byte)
//   randomness  0-100  -> SAMPLE_INFO.randomness = v * 255 / 100
//   pitch       0-100  -> SAMPLE_INFO.pitch      = v * 127 / 100
//   flags              -> SAMPLE_INFO.flags, re-encoded bit by bit
//
// *Movement At The Monastery* defines 18 of these (ids 1-9 and 11-19) and
// fires every one. All of them set only `target_sfx` and `volume`, in
// (mute, restore-to-N%) pairs on eight sound effects - the level ducks
// individual SFX around its cutscenes, 13 of the 20 calls during the intro
// flyby.
#define AKYVMIX03_SOUND_SLOT_COUNT 50

// Register a plugin category-3 Parameters= record. Returns true if consumed.
bool NGAkyVMix03RegisterParamRecord(uint32_t level, uint32_t param_category, const uint16_t* words, uint32_t word_count);

// Flipeffect dispatch. Returns true if the flipeffect was handled.
bool NGAkyVMix03FlipEffect(uint16_t flip_number, int16_t timer, int16_t extra);

// Flipeffect 604, the enemy health bars (logs 783, 896; see the .cpp). The
// plugin's Customize 1 record, the once-a-frame pass that places the bars and
// gathers this frame's texts and pictures, the HUD pass that draws those, the
// level reset, the bar sets that are on (0 = off) for savegame chunk 0x8464
// (older saves), and each set's whole state for chunk 0x8471.
bool NGAkyVMix03RegisterBarCustomize(uint32_t level, const uint16_t* words, uint32_t word_count);
void NGAkyVMix03UpdateEnemyBars();
void NGAkyVMix03DrawEnemyBarExtras();
void NGAkyVMix03ResetEnemyBars();
uint16_t NGAkyVMix03GetEnemyBarSet(int32_t set);
void NGAkyVMix03SetEnemyBarSet(int32_t set, uint16_t record_id);
#define NG_AKYVMIX03_BAR_SETS 5
#define NG_AKYVMIX03_BAR_SAVE_WORDS 12
void NGAkyVMix03GetEnemyBarState(int32_t set, uint16_t* out);
void NGAkyVMix03SetEnemyBarState(int32_t set, const uint16_t* in);
bool NGAkyVMix03EnemyBarStateIsDefault(int32_t set);
// Condition 109, the distance between two objects (log 782). `object` is the id
// of the plugin's own Parameters record of category 2.
bool NGAkyVMix03Condition(uint16_t condition_code, int32_t object, uint16_t extra);
bool NGAkyVMix03IsConditionImplemented(uint16_t condition_code);

// Drop all runtime slot state (level change). Records survive - they are
// script data, keyed by level.
void NGAkyVMix03ResetSoundSlots();

// Re-apply every enabled slot to the sample table. Called after a savegame
// restore, since `sample_infos` is reloaded from the level file.
void NGAkyVMix03ReapplySoundSlots();

// Savegame accessors for chunk 0x8457 (the port's own, older saves): the armed
// slots and their record ids.
int32_t NGAkyVMix03GetSoundSlotCount();
bool NGAkyVMix03GetSoundSlot(int32_t slot, uint16_t* record_id_out);
void NGAkyVMix03SetSoundSlot(int32_t slot, uint16_t record_id);

// TRNG's chunk 0x8046 (log 1105): a slot as the plugin keeps it - its copy of
// the record's words (words[0] the record's id where known, else 0; words[1]
// the slot, 1-based), the flags as last applied, enabled. Get returns false
// for a slot no 603 has named.
struct AkyVMix03SoundSlotCopy {
	uint16_t words[9];
	uint16_t flags_applied;
	bool enabled;
};
bool NGAkyVMix03GetSoundSlotCopy(int32_t slot, AkyVMix03SoundSlotCopy* out);
void NGAkyVMix03SetSoundSlotCopy(int32_t slot, const AkyVMix03SoundSlotCopy* in);
uint8_t NGAkyVMix03GetSoundLastSlot();
void NGAkyVMix03SetSoundLastSlot(uint8_t slot);

// TRNG's chunk 0x8046 (log 1105): an enemy bar set as the plugin keeps it in
// its Local block - the copies flipeffect 604 makes of the set record
// (category 4, words 0..12, 6..12 as bytes) and of the bar, text and picture
// records it names (categories 6 / 7 / 8, word 0 not kept), the flags the
// handler derives, and what the frame code carries from one frame to the next.
struct AkyVMix03BarSetCopy {
	uint16_t set_words[13];
	uint16_t look[23];
	uint16_t text[13];
	uint16_t picture[12];
	bool on, look_aimed, look_list, text_aimed, text_list, picture_aimed, picture_list;
	uint8_t barcode;
	int16_t sound;
	bool sound_playing, sound_armed, sound_started, aimed_matched;
	int32_t counter[4];
	uint8_t phase[4];
};
void NGAkyVMix03GetEnemyBarCopy(int32_t set, AkyVMix03BarSetCopy* out);
void NGAkyVMix03SetEnemyBarCopy(int32_t set, const AkyVMix03BarSetCopy* in);
// The set the last 604 named, minus 1 (0x100208e7), and the number of
// category-5 records it found to look at (0x100208e8: Customize word 0, at most 20).
uint8_t NGAkyVMix03GetEnemyBarLastSet();
uint8_t NGAkyVMix03GetEnemyBarRecordCount();
void NGAkyVMix03SetEnemyBarLatches(uint8_t last_set, uint8_t record_count);

#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include "trng_tokyosu.h"
#include "trng_script_table.h"
#include "trng.h"
#include "trng_globaltrigger.h"
#include "trng_script_parser.h"
#include "trng_add_effect.h"
#include "../control.h"
#include "../objects.h"
#include "../gameflow.h"
#include "../pickup.h"
#include "../box.h"
#include "../lot.h"
#include "../people.h"
#include "../effect2.h"
#include "../effects.h"
#include "../items.h"
#include "../lara.h"
#include "../sphere.h"
#include "../draw.h"
#include "../collide.h"
#include "../sound.h"
#include "../traps.h" // LaraBurn - the Rig Flamethrower's Dragon Fire (log 866)
#include "../tomb4fx.h" // ExplodingDeath2 - the centaur bursts with the DLL's own flags
#include "../laramisc.h" // mycoll - Lara's own COLL_INFO, for the rocket flinch's enable_spaz gate
#include "../camera.h"
#include "../deltapak.h" // GLOBAL_playing_cutseq - the Lizard's gas poison callback (log 874)
#include "../larafire.h" // weapons[], LaraGetNewTarget, LaraTargetInfo - the targeting hooks
#include "../../specific/input.h"
#include "../../specific/file.h" // num_anims
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"

// The deferred (hidden-until-triggered) NPC item indices for the current
// level. Small fixed cap: no level places anywhere near this many scripted
// ambush NPCs, and overflow just means a later one is not hidden (a visible
// NPC, not a crash), which is logged.
#define MAX_TOKYOSU_DEFERRED_NPCS 64
static int32_t ng_tokyosu_deferred[MAX_TOKYOSU_DEFERRED_NPCS];
static int32_t ng_tokyosu_deferred_count = 0;

// Death-drop pickups carried by the deferred NPCs: a pickup placed at an
// enemy's exact position is that enemy's carried item (same test GetCarriedItems
// uses), revealed only when the enemy dies. Stock TR links these at level load
// for intelligent slots, and these slots become intelligent only after that
// (the plugin sets the bit before the items load; log 851), so they are
// tracked explicitly. Each entry
// records which NPC carries it, so the reveal can drop them at the NPC's death
// position exactly like CreatureDie does for a native carried item.
#define MAX_TOKYOSU_DROP_PICKUPS 128
static int32_t ng_tokyosu_drop_pickup[MAX_TOKYOSU_DROP_PICKUPS];
static int32_t ng_tokyosu_drop_owner[MAX_TOKYOSU_DROP_PICKUPS];
static int32_t ng_tokyosu_drop_pickup_count = 0;

// ---------------------------------------------------------------------------
// The gunman - TokyoSU type 0x148, which the DLL names "Mercenary 2" (TR2's
// monastery mercenary). Everything below is the plugin's, decoded on ABC's
// build (the only installed game that declares the type): setup 0x10009b30,
// control 0x100093c0. Until log 765 this was an approximation "modelled on
// tomb4's own humanoid gunmen", with hit points and damage tuned by play
// (20 / 15 a burst); it fired in the two AIM states, never used the walking
// and kneeling shots, and turned other bones.
//
// The level's own animation graph (tools/tr4_anims.py, slot 442) is the
// plugin's state list:
//    2 stop -> 3 walk, 4 run, 7 / 8 (through the aims 5 / 6), 12 kneel
//    3 walk -> 1 (raise the gun walking) -> 10 <-> 9 (two walking shots)
//    5 -> 7 -> 5 ...   one shot per pass; the aim state re-arms it
//    6 -> 8 -> 6 ...
//    12 -> 13 -> 12 ... the kneeling shot
//    11 death (animation +9, carries the KILL command)
// ---------------------------------------------------------------------------
#define TSMERC_STATE_WALK_AIM    1
#define TSMERC_STATE_STOP        2
#define TSMERC_STATE_WALK        3
#define TSMERC_STATE_RUN         4
#define TSMERC_STATE_AIM_A       5
#define TSMERC_STATE_AIM_B       6
#define TSMERC_STATE_SHOOT_A     7
#define TSMERC_STATE_SHOOT_B     8
#define TSMERC_STATE_WALK_SHOOT_A 9
#define TSMERC_STATE_WALK_SHOOT_B 10
#define TSMERC_STATE_DEATH       11
#define TSMERC_STATE_KNEEL_AIM   12
#define TSMERC_STATE_KNEEL_SHOOT 13
#define TSMERC_DEATH_ANIM_REL    9
#define TSMERC_TURN_WALK         0x2d8    // 4 degrees a frame
#define TSMERC_TURN_RUN          0x444    // 6 degrees a frame
#define TSMERC_WALK_RANGE        0x400000 // squared: two sectors
#define TSMERC_DEFAULT_HP        50       // setup fallback, 0x10009c00
#define TSMERC_DEFAULT_DAMAGE    50       // 0x100097a0 / 0x10009805 / 0x100098ab
#define TSMERC_RADIUS            102      // setup, 0x10009c13
#define TSMERC_SHADOW            128      // setup, 0x10009b66
// Which of the record's damage words a firing state reads (word 0 here is the
// record's second word - the first is the hit points). Each is IGNORE in
// ABC's records, so every shot takes the fallback.
#define TSMERC_DAMAGE_SHOOT_A      0   // state 7
#define TSMERC_DAMAGE_WALK_SHOOT_A 1   // state 9
#define TSMERC_DAMAGE_WALK_SHOOT_B 2   // state 10
#define TSMERC_DAMAGE_SHOOT_B      3   // state 8
#define TSMERC_DAMAGE_KNEEL_SHOOT  4   // state 13

// The muzzle: entry 9 of the plugin's bite table (the control fires from a
// copy of it, 0x10030bf4, filled by the static initialiser at 0x1001a170),
// which is also the entry the slot's bite_offset names for the gun flash.
static BITE_INFO tokyosu_gun = { -1, 230, 9, 17 };
#define TOKYOSU_NPC_BITE_OFFSET 9   // DLL setup field, offset 0x30 (ABC 0x10009baa)

// ---------------------------------------------------------------------------
// Phase 3: customize-declared NPC slots. The script's customize value 2
// (owned by Plugin_TokyoSU) declares (npc_type, slot[, args...]) - the
// plugin's own AssignSlot analogue. Registered at gameflow parse time,
// applied at level setup. See trng_tokyosu.h.
// ---------------------------------------------------------------------------
#define TOKYOSU_NPC_TYPE_RAT    0x100  // observed: ABC L1 slot 431 (ANIMATING3)
#define TOKYOSU_NPC_TYPE_GUNMAN 0x148  // observed: ABC slot 442 - the GT-based ambush path drives these
#define TOKYOSU_NPC_TYPE_DOG    0x18   // observed: ABC L2 slot 434 - a TR3-dog-family quadruped
#define TOKYOSU_NPC_TYPE_BOSS   0xc8   // observed: ABC gf-6 "Violent Night" slot 427 (ANIMATING1), hp 300
#define TOKYOSU_NPC_TYPE_CENTAUR  0x78 // observed: Kitten4.tr4 slot 431, three GT_ENEMY_KILLED-watched instances.
                                      // The DLL names it "Centaur" (string 0x1001a298, referenced only from its
                                      // setup at 0x10005030) - TR1's Atlantean centaur. Called "sentry" here
                                      // until log 454, when the whole decode turned out to be Larson's.
#define TOKYOSU_NPC_TYPE_COWBOY    0xb8 // observed: Kitten5.tr4 slot 429, hp 10000 - the level's actual boss
#define TOKYOSU_NPC_TYPE_COWBOY_ALT 0xb9 // sibling variant, same family/control: Kitten5.tr4 slot 431, hp 450, GT_ENEMY_KILLED-watched
#define TOKYOSU_NPC_TYPE_TIGER  0xe0  // observed: Kitten1.tr4 slot 430 + Kitten3.tr4 slot 430, a quadruped predator
#define TOKYOSU_NPC_TYPE_HUNTER 0x120 // observed: Kitten1/2/3.tr4 slot 443, an armed NPC (fires on Lara like a
                                      // gunman). Named HUNTER, not GUIDE, deliberately - this has nothing to do
                                      // with the stock TR4 GUIDE object (game/objects/creatures/guide.cpp), which
                                      // is a completely different system ABC's escort NPC ("Jasper") already uses.
#define TOKYOSU_NPC_TYPE_BEAR   0x0   // observed: Kitten1.tr4 slot 457 (ANIMATING16), a quadruped predator like the
                                      // tiger. Type 0 is a real, distinct declared type, not a parse artifact -
                                      // confirmed via the script's raw customize record (category 2, npc_type word
                                      // literally 0x0000) - it was simply never authored by any level examined
                                      // before Kitten Adventure's "Eva the Gorilla" area, so it stayed unimplemented.
#define TOKYOSU_NPC_TYPE_GOON_SHOTGUN 0x118  // observed: Kitten1.tr4 slot 437 (ANIMATING6), item 306, room 52 - a
                                      // human mercenary armed with a shotgun (not one of the scene's two named
                                      // animals - "Leon the Tiger" is TOKYOSU_NPC_TYPE_TIGER and "Eva the Gorilla"
                                      // is TOKYOSU_NPC_TYPE_BEAR's creature above; this is a third, unnamed guard
                                      // standing over the same conversation). Confirmed via the script's raw
                                      // Customize record (category 2, plugin 4, npc_type word 0x0118, slot word
                                      // 0x01b5=437) and by disassembling Plugin_TokyoSU.dll directly: CB_INIT_OBJECTS
                                      // calls ~56 per-type setup routines in a fixed order; the one that passes
                                      // 0x118 as its type argument to the shared resolver at 0x100051e0 is at
                                      // 0x100142a0, and it names itself via the string at 0x1001a4b0, which reads
                                      // "Goon Shotgun" - one of a whole family of Von Croy mercenary variants this
                                      // DLL supports (Goon Silencer 0xf8, Goon Shotgun 0x118, Goon Machine Gun 0x120
                                      // = TOKYOSU_NPC_TYPE_HUNTER above - confirmed by disassembling every one of
                                      // the 56 setup routines and reading its own name string the same way). A
                                      // family by NAME only: the Goon Silencer's setup and control are its own,
                                      // elsewhere in the DLL, with other states (log 855).
#define TOKYOSU_NPC_TYPE_GIANT_RAT 0x68 // observed: Kitten2.tr4 slot 432 (ANIMATING3_MIP), ten placements. The
                                      // DLL names it "Rat" (setup 0x1000f030, string 0x1001a3e8) - a literal
                                      // TR1 land-rat port, byte-identical constants and bite. A DEPENDENT
                                      // registration: the setup refuses the type unless a category-1 record
                                      // pairs it with its water form (the vole family below; Kitten2's
                                      // `Customize=1,4,0x68,0x70` - log 849), and the control
                                      // transforms between the two slots' graphs when the rat enters or
                                      // leaves standing water (item_flags[3] = "currently the water form",
                                      // the same overloaded field the torch uses - fine, a rat is never a
                                      // torch). Family 0x68-0x6f; only the base variant is used anywhere.
#define TOKYOSU_NPC_TYPE_VOLE     0x70 // observed: Kitten2.tr4 slot 447 (ANIMATING11), one placement. The
                                      // DLL names it "Vole" (setup 0x1000ef10, string 0x1001a3e0) - TR1's
                                      // swimming rat, but as a slot it is STATS ONLY: the DLL never installs
                                      // a control or collision on it (a directly-placed vole item stays
                                      // scenery under the real engine too - Kitten2's item 97 has no trigger
                                      // anyway). It exists to carry the giant rat's water form: meshes and
                                      // the 3-anim swim/attack/death graph the rat control drives by hand.
#define TOKYOSU_NPC_TYPE_EVIL_LARA 0xc0 // observed: Kitten5.tr4 slot 427 (ANIMATING1), one placement.
                                      // The DLL names it "Evil Lara" (setup 0x10007710, string
                                      // 0x1001a2d4) - TR1's bacon-Lara doppelganger. It does not
                                      // fight: it mirrors Lara point-symmetrically about the sector
                                      // it was placed on. Full decode with the control at
                                      // NGTokyoSUEvilLaraControl below.
#define TOKYOSU_NPC_TYPE_BARRACUDA 0x138 // observed: Kitten3.tr4 slot 439 (ANIMATING7), three placements in
                                      // room 58 (items 217-219), all activated together by one PICKUP
                                      // trigger in the flooded flipmap variant of the room (room 120,
                                      // flags 0x141 - the base room 58 is dry). The DLL names it
                                      // "Barracuda" (setup 0x10003a80, string 0x1001a270) - TR2's
                                      // barracuda rebuilt on tomb4's stock creature helpers, down to a
                                      // byte-identical BITE_INFO. Family 0x138-0x13f like the bear's;
                                      // only the base variant is used anywhere.

// Lair of the Monkey King's roster (log 776) - TR1's lion, lioness and ape and
// TR2's yeti, by the DLL's own names and controls.
#define TOKYOSU_NPC_TYPE_LION    0x40  // Monkey.tr4 slot 447 (ANIMATING11), seven placements
#define TOKYOSU_NPC_TYPE_LIONESS 0x48  // slot 449 (ANIMATING12), seven
#define TOKYOSU_NPC_TYPE_APE     0x50  // slot 451 (ANIMATING13), seventeen
#define TOKYOSU_NPC_TYPE_YETI    0x160 // slot 445 (ANIMATING10), two - hit points 150
// TR1's puma (log 845): the lions' control and setup, its own default hit
// points and death animations. No installed level declares it.
#define TOKYOSU_NPC_TYPE_PUMA    0x98
// TR1's mummy (log 846): stands, turns its head, falls when shot or touched.
// No installed level declares it.
#define TOKYOSU_NPC_TYPE_MUMMY   0x30
// TR1's bat (log 847): a flyer that bites on touch. Monkey King declares one on
// slot 427, which none of its levels has.
#define TOKYOSU_NPC_TYPE_BAT     0x8
// TR2's crow and eagle (log 848): one control, two setups. No installed level
// declares either.
#define TOKYOSU_NPC_TYPE_CROW    0xd8
#define TOKYOSU_NPC_TYPE_EAGLE   0x150
// TR1's crocodile and alligator (log 849): ONE creature on two slots - the
// crocodile walks on land and, in a water room, borrows the alligator slot's
// animations and meshes. The pair is named by a customize category-1 record
// (crocodile type, alligator type). No installed level declares either.
#define TOKYOSU_NPC_TYPE_CROCODILE 0x58
#define TOKYOSU_NPC_TYPE_ALLIGATOR 0x60
// TR1's wolf (log 850): sleeps, stalks, pounces, bites. Another Bloody
// Christmas's "Cold Inside" declares one on slot 436 and places none.
#define TOKYOSU_NPC_TYPE_WOLF      0x10
struct NGTokyoSUSlotDecl {
	int16_t level;      // 0 = all levels (customize scoping)
	int16_t slot;
	uint16_t npc_type;
	// Per-type stats from the record's trailing words (-1 = plugin default):
	// hit points and the damage words - what each means is the type's own
	// business (the bear reads four, log 764; the gunman five, log 765). The
	// DLL keeps them in a table of 10-byte records in Kitten's build
	// (0x1001d3a8: hit points + four) and 14-byte ones in ABC's (0x1001ee58:
	// hit points + six, parser 0x10001db5).
	int16_t hit_points;
	int16_t damage[TOKYOSU_DAMAGE_WORDS];
};
static NGScriptTable<NGTokyoSUSlotDecl> ng_tokyosu_slot_decl;

// The rat - TokyoSU type 0x100, which the DLL names "Mouse (Rat ?)": TR2's
// mouse. Everything below is the plugin's, decoded on ABC's build (the only
// installed game that declares the type): setup 0x1000d360, control
// 0x1000d090. Until log 767 this was an approximation "in the SMALL_SCORPION
// mould" that read the level's animation graph the wrong way round - it used
// state 3, a waiting pose, as the run towards Lara.
//
// Slot 431's animation graph (tools/tr4_anims.py) is the plugin's state list:
//   2 STOP   a one-frame hub: leaves for the state `required_anim_state`
//            names, and otherwise falls into WAIT2
//   4 WAIT2  the placement pose; decides what comes next (the only state
//            that starts a bite)
//   1 RUN    the only state that moves
//   3 WAIT1  a second idle, left by chance
//   5 ATTACK one bite, back to the hub
//   6 DEATH  animation +9, carries the KILL command
#define TSRAT_STATE_RUN      1
#define TSRAT_STATE_STOP     2
#define TSRAT_STATE_WAIT1    3
#define TSRAT_STATE_WAIT2    4
#define TSRAT_STATE_ATTACK   5
#define TSRAT_STATE_DEATH    6
#define TSRAT_DEATH_ANIM_REL 9
#define TSRAT_TURN           0x444     // 6 degrees a frame
#define TSRAT_BITE_RANGE     0x1c639   // squared: 341
#define TSRAT_WAIT1_CHANCE   0x500
#define TSRAT_WAIT2_CHANCE   0xa00
#define TSRAT_TOUCH          0x7f
#define TSRAT_HIT_POINTS     4         // setup fallback, 0x1000d42a
#define TSRAT_DAMAGE         20        // control fallback, 0x1000d2d7
#define TSRAT_RADIUS         102       // setup, 0x1000d43d
#define TSRAT_PIVOT          50        // setup, 0x1000d448
#define TSRAT_SHADOW         128       // setup, 0x1000d396

// Where the blood appears: the plugin's own bite, 0x1001c0f0.
static BITE_INFO tokyosu_rat_bite = { 0, 0, 57, 2 };

// ---------------------------------------------------------------------------
// The dog-family quadruped (customize NPC type 0x18). The DLL's own name for
// the type is "Raptor" (`tokyosu_objecthelper_slots.py --names`, read in log
// 862); the plugin's "Dog" is type 0xf0, TOKYOSU_NPC_TYPE_DOG_TR2 below.
// Decoded from the DLL:
// setup 0x1000ed10, control 0x1000e8c0 - a straight port of the classic
// TR3-dog state machine (stop/walk/run/bark, a mid-range lunge, a running
// leap and a close bite; two death animations picked at random). The slot's
// own animation graph carries all sounds via PLAYSFX; the control plays none.
// ---------------------------------------------------------------------------
#define TSDOG_STATE_STOP    1
#define TSDOG_STATE_WALK    2   // bored patrol (60-frame cycle, max turn 1 deg)
#define TSDOG_STATE_RUN     3   // chase (24-frame cycle, max turn 4 deg)
#define TSDOG_STATE_LUNGE   4   // standing attack from inside 1536 units
#define TSDOG_STATE_DEATH   5   // control-side marker; the death anims' own graph state is 0
#define TSDOG_STATE_BARK    6
#define TSDOG_STATE_LEAP    7   // running attack
#define TSDOG_STATE_BITE    8   // close attack (inside 680 units or on touch)
#define TSDOG_DEATH_ANIM_REL 9  // two death anims, rel 9 + (0|1), both carry ACMD_KILL
#define TSDOG_BITE_RANGE    SQUARE(680)   // DLL: 0x70e40
#define TSDOG_LUNGE_RANGE   SQUARE(1536)  // DLL: 0x240000
#define TSDOG_TOUCH_BITS    0x00FF7C00
#define TSDOG_BARK_CHANCE   0x100         // of GetRandomControl()'s 0..0x7fff
#define TSDOG_DEFAULT_HP     20           // DLL setup fallback when the record has no hp word
#define TSDOG_DEFAULT_DAMAGE 100          // DLL control fallback (0x64) per attack

// The head bite, from the DLL's own BITE_INFO at 0x1001c0b0.
static BITE_INFO tokyosu_dog_bite = { 0, 66, 318, 22 };

// ---------------------------------------------------------------------------
// The "Violent Night" boss (customize NPC type 0xc8). Decoded from the ABC
// Plugin_TokyoSU.dll: setup 0x10002bb0, control 0x10002640 (both structurally
// the sibling of the dog's 0x1000ed10/0x1000e8c0). A lumbering humanoid boss
// driven onto slot 427 (ANIMATING1)'s own animation-state graph, item 552 in
// level5-violentnight (gf-6). It turns in place (never CreatureTurn: the DLL
// passes angle 0 to CreatureAnimation and rotates y_rot by hand in the turn
// states), approaches, and hits with two melee swings plus a low-health
// instakill grab; its body also hurts on contact. hp comes from the script
// record (300); every damage word is absent, so each attack uses the DLL's
// 0x1f4 (500) fallback.
//
// State graph (verified from the .tr4 state-change table):
//   1 idle/decide hub (anim rel 2)   2 turn-left (rel 8)   3 turn-right (rel 17)
//   4 melee A (rel 10)   5 melee B (rel 11)   6 grab/instakill (rel 12)
//   7 walk/approach (rel 3..5)   8 leap-windup (rel 0/15)   9 airborne (rel 14)
//   0 death (rel 13, carries ACMD_KILL)   11 the grab KILL scene (rel 19, 282 frames)
//
// DEFERRED - the entrance leap (states 8->9). The DLL starts the boss in its
// rel-0 pose (state 8) and its state-8 handler requests state 9; state 9 runs
// AnimateItem and "lands" when pos.y passes the floor. But nothing in the
// control gives the item upward velocity or sets gravity_status, so the land
// test could never fire on our engine and the boss would hang airborne. Rather
// than replicate a leap that cannot be verified statically (nobody has
// played this level yet, so there is no reference to check against) and risk a
// frozen boss, the boss is seeded into the idle hub instead. All combat
// (states 1-7 + death) is faithful; only the one-time entrance leap is skipped.
// Re-enable by seeding rel 0 + adding states 8/9 once a play-test confirms the
// leap physics.
#define TSBOSS_STATE_IDLE     1
#define TSBOSS_STATE_TURN_L   2   // turn left in place  (y_rot += -1638 on frames 14..22)
#define TSBOSS_STATE_TURN_R   3   // turn right in place (y_rot += +2548 on frames 17..22)
#define TSBOSS_STATE_ATTACK_A 4   // melee A, touch mask 0x03FF8000, damage[0]
#define TSBOSS_STATE_ATTACK_B 5   // melee B, touch mask 0x03FFFFF0, damage[1]
#define TSBOSS_STATE_GRAB     6   // grab: instakill when touching (only when Lara is weak)
#define TSBOSS_STATE_WALK     7   // approach on foot (no turning while walking)
#define TSBOSS_STATE_DEATH    10  // control-side marker; the death anim's own state is 0
#define TSBOSS_DEATH_ANIM_REL 13
#define TSBOSS_STATE_KILL     11  // the boss's half of the grab kill; set by CreatureKill, no case in the DLL's switch
#define TSBOSS_KILL_ANIM_REL  19  // 0x13, CreatureKill's second argument
#define TSBOSS_TURN_L_ROT     (-1638)      // DLL 0xfffff99a
#define TSBOSS_TURN_R_ROT     2548         // DLL 0x9f4
#define TSBOSS_TOUCH_A        0x03FF8000u  // melee A / grab hurt meshes
#define TSBOSS_TOUCH_B        0x03FFFFF0u  // melee B hurt meshes (broader)
#define TSBOSS_ANGLE_45       0x1ffe       // ~45 deg: turn/approach facing threshold
#define TSBOSS_DIST_FAR       0x672640     // squared (~2600u): >= -> walk toward Lara
#define TSBOSS_DIST_CLOSE     0x400000     // squared (~2048u): grab only when nearer
#define TSBOSS_LARA_WEAK_HP   500          // 0x1f4: below this Lara HP, boss goes for the grab
#define TSBOSS_CONTACT_DAMAGE 5            // per frame while Lara touches the boss's body
#define TSBOSS_DEFAULT_HP     500          // DLL setup fallback (record overrides to 300)
#define TSBOSS_DEFAULT_DAMAGE 500          // DLL per-attack fallback (0x1f4)

// ---------------------------------------------------------------------------
// The CENTAUR (customize NPC type 0x78). Decoded from Kitten Adventure's own
// DLL build: setup 0x10005030, control 0x10004c20.
//
// **CORRECTION (log 454).** Everything below replaces a decode that was taken
// from the WRONG FUNCTION. The previous version of this block cited "setup
// 0x10008320, control 0x10007fd0" and called the type a "sentry" - a
// shootable guard with no attack of its own. 0x10007fd0 is LARSON's control
// (the setup at 0x10008300 stores it into [obj+0x10] and names itself via the
// string at 0x1001a2f0, "Larson"); type 0x78's own setup is at 0x10005030
// (`mov ebx, 0x78` at its head is the type argument it hands the shared
// resolver 0x100051e0) and it names itself "Centaur" (0x1001a298) - TR1's
// Atlantean centaur, cannon arm and all. The consequence was not cosmetic:
// driven by Larson's state graph, the creature asked its hub animation for a
// transition slot 431 does not have and FROZE on activation, permanently.
// See the state table below. This is the third time in this project that a
// wrong function/table attribution has produced confident, plausible, wrong
// code - and, as in log 451, the tell was one field that stubbornly refused
// to make sense (here: a "goal state 7" with no matching animation, written
// off as a dead end rather than read as evidence against the whole mapping).
//
// GROUND TRUTH for the animation graph is the level's own state-change table
// (parsed straight out of Kitten4.tr4 - note tools/tr4_anims.py does NOT
// print state changes despite its docstring; the dispatch/change arrays have
// to be walked by hand). Slot 431, relative anim numbers:
//
//   anim 0  state 1 HUB    1 frame, loops to itself.
//                          changes: ->3 (anim 4), ->4 (anim 1), ->6 (anim 7)
//   anim 1  state 4 AIM    14-frame loop. changes: ->1 (anim 3), ->2 (anim 2)
//   anim 2  state 2 FIRE   14 frames, SFX 398, falls back into anim 1
//   anim 3  state 4        14 frames, exits to the hub
//   anim 4  state 3 GALLOP windup, -> anim 5
//   anim 5  state 3        loop. changes: ->1 (anim 6)
//   anim 6  state 3        cooldown, -> hub
//   anim 7  state 6 MELEE  85 frames, SFX 374 mid-swing, -> hub
//   anim 8  state 5 DEATH  carries ACMD_KILL
//
// The hub can reach ONLY states 3, 4 and 6 - and the real control only ever
// asks it for 3 or 4 (or whatever required_anim_state holds). The old code
// asked for state 2, which is reachable solely from anim 1 at frames 15-16;
// that is why an activated centaur sat at `anim=712 state=1 goal=2 frame=0`
// forever, visible, shootable and completely inert.
//
// The control (0x10004c20) is an ordinary tomb4 creature: CreatureActive,
// CreatureAIInfo, GetCreatureMood/CreatureMood(1), CreatureTurn, then
// `switch (current_anim_state - 1)` through the 6-entry jump table at
// 0x10005014 (anchors: state 1 lands on the switch's own fall-through, state
// 5 lands on the common exit - both consistent, so base and stride check out).
//
//   state 1 HUB     maximum_turn = 0
//                   required -> goal = required
//                   else if (info.bite && distance < TSCENTAUR_DIST_MELEE) goal = 3
//                   else if (Targetable) goal = 4
//                   else goal = 3
//   state 3 GALLOP  maximum_turn = TSCENTAUR_TURN_GALLOP
//                   if (info.bite && distance < TSCENTAUR_DIST_MELEE) goal=1, required=6
//                   else if (Targetable)                              goal=1, required=4
//                   else if (GetRandomControl() < TSCENTAUR_TAUNT_CHANCE) goal=1, required=6
//   state 4 AIM     maximum_turn = 0
//                   required -> goal = required
//                   else if (Targetable) goal = 2   (fire)
//                   else goal = 1
//   state 2 FIRE    if (!required) { fire the cannon; required = 4; }
//   state 6 MELEE   if (!required && (touch_bits & TSCENTAUR_TOUCH))
//                       { blood splat; Lara loses TSCENTAUR_DEFAULT_DAMAGE; required = 1; }
//
// Tail, every frame: CreatureJoint(0, info.angle when ahead),
// CreatureJoint(1, -elevation-to-Lara), CreatureAnimation(angle, 0); then, if
// the item has reached ITEM_DEACTIVATED (which ACMD_KILL sets at the end of
// the death animation), ExplodingDeath + DisableBaddieAI + KillItem. So the
// centaur plays its death animation through and THEN bursts - unlike the
// harpy, which explodes the instant its hit points reach zero.
//
// THE CANNON. State 2 calls tomb4's own CreatureEffect with the muzzle bite
// below and a plugin-local generate function at 0x10004b60, having first
// stashed the shooter's object slot in the plugin global 0x1001f02c. That
// generator is BYTE-IDENTICAL to the harpy's orb-A spawner at 0x1000d0c0 -
// same projectile-type table (0x1001e908), same speed 0xdc, same shade
// 0x1000, same trailing aim-at-Lara call (0x10012840) - so it is reused here
// as NGTokyoSUSpawnOrbA rather than transcribed twice. The projectile's
// object slot is script-declared, exactly as for the harpy: Kitten4 carries
// `Customize= 1, 4, 0x78, 0x80`, i.e. "type 0x78's projectile A is NPC type
// 0x80", and 0x80's own value-2 record puts it on slot 433. 0x80's DLL name
// string is "Rocket" - TR1's centaur bomb. This is the same shape log 449
// had to retract for the harpy ("no ranged projectile exists"): the shot is
// an FX generated through CreatureEffect, not an item spawn, so searching for
// item-creation calls finds nothing and the attack looks absent.
#define TSCENTAUR_STATE_HUB      1
#define TSCENTAUR_STATE_FIRE     2   // one-shot cannon animation, falls back into AIM
#define TSCENTAUR_STATE_GALLOP   3   // windup -> loop -> cooldown, the approach
#define TSCENTAUR_STATE_AIM      4   // standing aim loop
#define TSCENTAUR_STATE_DEATH    5
#define TSCENTAUR_STATE_MELEE    6   // 85-frame swing, hurts on touch
#define TSCENTAUR_DEATH_ANIM_REL 8   // carries ACMD_KILL
#define TSCENTAUR_TURN_GALLOP    0x2d8    // DLL maximum_turn for state 3 (~4 deg)
#define TSCENTAUR_TAUNT_CHANCE   0x60     // of GetRandomControl()'s 0..0x7fff
#define TSCENTAUR_DIST_MELEE     0x240000 // squared (~1536u): inside this, swing instead of shoot
#define TSCENTAUR_TOUCH          0x30199u // DLL touch_bits mask for the melee swing
#define TSCENTAUR_DEFAULT_DAMAGE 200      // 0xc8, the DLL's fallback when the script record
                                          // carries no damage word - Kitten4's does not
#define TSCENTAUR_DEFAULT_HP     120      // 0x78, the literal fallback in the centaur's OWN setup
                                          // at 0x10005143: hp comes from the per-type stats table
                                          // (0x1001d3a8, 10-byte stride, word 0), and when that
                                          // reads IGNORE - which is Kitten4's case, its Customize
                                          // record carries no stat words - this is what is stored
                                          // into obj->hit_points.
                                          //
                                          // Was 50 until a report from play ("three shotgun hits
                                          // is enough"). 50 is LARSON's fallback (`mov edx, 0x32`
                                          // at 0x100083e9) - the last value still left over from
                                          // the wrong-function decode, missed because the earlier
                                          // note called it "confirmed live", which only ever meant
                                          // "our own code did set 50". Corroboration that 120 is
                                          // right: this plugin is a faithful TR1 port and these
                                          // are TR1's own hit points - Larson 50, Atlantean
                                          // centaur 120. The shotgun fires 6 pellets x 3 damage,
                                          // so 50 died in 3 blasts and 120 needs 7.
#define TSCENTAUR_PIVOT          400      // DLL setup [obj+0x2a]
#define TSCENTAUR_RADIUS         341      // DLL setup [obj+0x2c]
#define TSCENTAUR_SHADOW         85       // DLL setup [obj+0x2e] = shadow_size (0x55).
                                          // The old "128" came from Larson's setup.

// DLL data at 0x1001b1a0 (the cannon muzzle - also what the control's every-frame
// elevation-to-Lara calculation is measured from) and 0x1001b1b0 (the melee swing).
static BITE_INFO tokyosu_centaur_cannon = { 11, 415, 41, 13 };
static BITE_INFO tokyosu_centaur_swipe  = { 50,  30,  0,  5 };

// ---------------------------------------------------------------------------
// The "cowboy" family (customize NPC types 0xb8/0xb9). RENAMED from
// "guardian" 2026-08-27: the DLL names its own types, and setup 0x10005880
// hands the shared type resolver (0x100051E0) the string at 0x1001a2a0,
// which reads "Cowboy" - TR2's two-revolver gunman. The old name was a
// guess, and it came with a guessed BEHAVIOUR: this family was implemented
// as a melee toucher, so in Kitten5's boss arena the doppelganger never hurt
// Lara at all. Its attack is RANGED - see the strike state below.
// Decoded from Kitten's own DLL build: setup 0x10005880, control
// 0x10005530. Kitten5.tr4
// declares this family TWICE: type 0xb8 at slot 429 (hp 10000 from the
// script record - the level's actual boss) and type 0xb9 at slot 431 (hp
// 450, individually GT_ENEMY_KILLED-watched - a progression gate, same
// boulder-trap-activation pattern as the sentry). Both variants share this
// one control function and OBJECT_INFO setup, differing only in the
// script-provided hp/damage words (this project's own established
// type&7-selects-a-variant convention, already confirmed for the dog
// family). No entrance-leap or airborne-physics state exists in this
// control's jump table (unlike the ABC boss) - nothing needs deferring here.
//
// State graph (rel anim numbers off each slot's own anim_index, confirmed
// via tr4_anims.py on BOTH slot 429 and slot 431 in Kitten5.tr4
// independently - identical relative shape on both, just different absolute
// anim-id bases): 1 idle/decide hub, 2 approach (no tilt), 3 chase (tilted),
// 4 attack windup, 6 the actual strike, 5 death (rel 7 on both slots,
// carries KILL). State 6 is a two-shot burst, not a melee swing: it fires
// the LEFT gun on the frame it is entered and the RIGHT gun six frames
// later, counting frames in creature->flags (which state 4 zeroes on the way
// in). Each shot is ShotLara(item, &info, gun, head_angle, damage) preceded
// by a muzzle-flash TriggerDynamic at the gun's own joint, and sets
// item->fired_weapon = 2 so the gunflash mesh draws.
//
// The two BITE_INFOs live in the DLL's .bss (0x1002e9e4 / 0x1002e9f4) and so
// read as zeros in the file image - which is what made the old decode call
// them "unresolved". Their initialisers are plain data copies at 0x10019650
// and 0x10019680, sourcing 16-byte constants from .data:
//     0x1001b6a0 = { 1, 200, 41, 5 }   left gun
//     0x1001b6b0 = { -2, 200, 40, 8 }  right gun
// i.e. exactly TR2's cowboy hand meshes. Read the INITIALISER when a struct
// reads as zero-backed; "unpopulated in the static image" is a statement
// about .bss, not about the plugin.
#define TSCOWBOY_STATE_IDLE    1
#define TSCOWBOY_STATE_APPROACH 2  // no tilt
#define TSCOWBOY_STATE_CHASE   3   // tilted
#define TSCOWBOY_STATE_WINDUP  4
#define TSCOWBOY_STATE_SHOOT   6   // a two-shot burst, NOT a melee swing
#define TSCOWBOY_STATE_DEATH   5   // control-side marker; real graph state is 5
#define TSCOWBOY_DEATH_ANIM_REL 7  // carries ACMD_KILL - confirmed on both slots 429 and 431
#define TSCOWBOY_DIST_FAR      0x900000  // squared (~3072u): approach threshold
// These two were spelled TSSENTRY_TURN_WALK / TSSENTRY_TURN_ACTIVE until log
// 454 - borrowed names, but the cowboy's own decode (0x10005530) is what
// supplied the values, so they are unchanged, only renamed out of the way of
// the centaur's corrected constants.
#define TSCOWBOY_TURN_APPROACH 0x222     // ~3 deg
#define TSCOWBOY_TURN_CHASE    0x444     // ~6 deg
#define TSCOWBOY_RADIUS        102
#define TSCOWBOY_SHADOW        128  // DLL setup field, offset 0x2e (log 426: the old decode
                                       // read the ADJACENT field pair as one "implausible
                                       // 0x8010 shadow" and substituted 85; the real writes
                                       // are shadow 0x80 at 0x2e and bite_offset 0x8010 at
                                       // 0x30 - two fields, both plain)
#define TSCOWBOY_BITE_OFFSET   0x8010 // DLL setup field, offset 0x30: "TWO guns, entries 16
                                       // and 17 of the plugin's own bite table" - the flash
                                       // is drawn on whichever gun the control marked in
                                       // item_flags[0] / [1] (NGTokyoSUGunFlashBite, log 734).
                                       // It never reaches tomb4's EnemyBites; the earlier
                                       // "out-of-range, the draw bails" reading was wrong.
#define TSCOWBOY_SHOT_LEFT_FRAME   0   // creature->flags value that fires the left gun
#define TSCOWBOY_SHOT_RIGHT_FRAME  6   // ...and the right one
#define TSCOWBOY_DEFAULT_SHOT_DAMAGE 70 // DLL: damage word -1 (NGLE "ignore") -> 0x46
#define TSCOWBOY_DEFAULT_HP     150 // DLL family-default fallback, 0x96 (irrelevant here -
                                       // both script records override hp directly; was
                                       // wrongly recorded as 500, which is the ABC boss's)
// NOTE: there is no 500 "family default damage" for this type. That number
// was the ABC boss's, inherited by the old guess. The DLL's own fallback is
// in the shot path: `if (damage_word == -1) damage = 0x46` - see
// TSCOWBOY_DEFAULT_SHOT_DAMAGE above. Both of Kitten5's records set the word
// directly (10 for 0xb8, 25 for 0xb9), so neither takes the fallback.

// The cowboy's two revolvers, transcribed from the DLL's own static
// initialisers (see above). Left is fired first, right six frames later.
static BITE_INFO tokyosu_cowboy_gun_left  = {  1, 200, 41, 5 };
static BITE_INFO tokyosu_cowboy_gun_right = { -2, 200, 40, 8 };

// ---------------------------------------------------------------------------
// The "harpy" (customize NPC type 0x88). Kitten4.tr4's own door-trap
// encounter (reported from play): stepping past a door in room 20 fires
// a HEAVY floordata trigger that closes door item 79 AND ActivateItems three
// instances of this type (items 27/137/158, all ANIMATING6/object 437 - the
// SAME raw slot number Kitten1.tr4 uses for the unrelated human "Goon
// Shotgun" type; the script's own Customize record is what assigns a type
// per level, not the slot number). Reported symptom: the door closes and the
// battle music starts, but the creatures never appear - traced to this type
// being entirely undeclared in this port, so the setup switch had no case
// for it and the three items sat inert (correctly activated by the floordata
// trigger, but with no control function/stats ever assigned).
//
// UNLIKE sentry/cowboy/tiger/etc, the exact compiled setup function for
// this type could NOT be pinned down with confidence despite extensive
// disassembly of Plugin_TokyoSU.dll's ~56-entry CB_INIT_OBJECTS table: the
// "internal registration offset equals the script type word" pattern that
// held for cowboy/tiger/goon-shotgun/vole does NOT hold universally -
// sentry itself is the proof (registration offset 0x28, script type 0x78) -
// **CORRECTED, same day (log 446), after play-testing found the
// ground-truth-only version below badly wrong**: spawn timing read as
// delayed (it wasn't - see the trigger doc), attacks barely landed, and
// death just faded instead of exploding. Re-disassembled `Plugin_TokyoSU.dll`
// armed with a literal numeric target this time instead of the unreliable
// "table offset == script type" heuristic: `NGTokyoSUSetupCreatures`'s per-
// family dispatcher at setup 0x1000da60 does `mov edx, 0x88` immediately at
// entry, followed by a 8-iteration loop (`edx` incrementing 0x88..0x8f) that
// resolves each variant through the shared resolver - an EXACT, direct
// literal match, not an inferred one. Its debug name is "Warrior" (per this
// DLL's own convention of arbitrary placeholder names with no bearing on
// real identity - Larson/Crow/Eagle are the same pattern). Control function:
// 0x1000d240.
//
// **Death is fully confirmed and was the biggest miss**: `hit_points <= 0`
// branches straight to `SoundEffect(deathSfx, &item.pos, 0)` (0x45e440) ->
// an explosion call at 0x43a030 (Italian source comment: "fare patch per
// impedire crash quando si fa esplodere nemico non ancora realmente
// attivato" = "explode an enemy not yet really activated") taking exactly
// this engine's own `ExplodingDeath2(item_number, mesh_bits, Flags)`
// signature (3 args: item_number, -1, 0x301) -> `DisableBaddieAI` (0x454750)
// -> `KillItem` (0x453690) immediately. No fade, no lingering corpse, no
// per-frame grace period at all - the whole slot has no death ANIMATION
// (confirmed via `--all-slots-with-kill`, still true) because the DLL never
// plays one; it explodes and removes the item outright the instant hp<=0.
//
// **RETRACTED (log 449): "melee-only, no projectile exists" was WRONG.**
// Two earlier passes read all 13 states looking for an item-creation call and
// concluded no ranged attack existed. The orb is real, and it is not created
// as an ITEM at all - it is an EFFECT, which is why an item-creation search
// could never find it. State 11 (0x1000d929) calls `CreatureEffect`
// (0x4418e0) with a plugin-local generate function, exactly the way tomb4's
// own demigod fires: 0x1000d180 / 0x1000d0c0 each call `CreateEffect`
// (0x453dd0) and fill an FX_INFO by hand. The whole mechanism:
//
//   state 9  -> creature->flags |= 9  (bit 0 + bit 3) -> goal 11
//   state 10 -> creature->flags |= 2  (bit 1)         -> goal 11
//   state 11 -> if (flags & 1) CreatureEffect(item, {-35,269,0,mesh 9},  gen B)
//               else if (flags & 2) CreatureEffect(item, {51,213,0,mesh 14}, gen A)
//
// so the two arms fire different projectiles, and bit 3 additionally swaps
// which head/arm joint CreatureJoint tracks with (see the tail below).
//
// The projectile's OBJECT SLOT is not hard-coded: it comes from a SECOND
// TokyoSU customize record, category 1, `(npc_type, proj_type_a,
// proj_type_b)` - Kitten4 declares `0001 0004 0088 0080 0090`, i.e. this
// type's projectile A is NPC type 0x80 and B is type 0x90, and those two
// types have their own category-2 records giving their slots (0x80 -> 433,
// 0x90 -> 434). The DLL resolves it at fire time through the same
// slot->type->slot tables the rest of the plugin uses (0x1001cf98 /
// 0x1001e908 / 0x1001e578), and the type-0x88 setup at 0x1000da60 REFUSES to
// install the creature at all unless both its projectile types are declared
// and their objects loaded - the pairing is mandatory, not optional.
//
// Four states throw a melee `CreatureEffect` hit with DoBloodSplat and the
// shared bite {-27,98,0,mesh 10}: state 8 (fallback damage 0xc8=200), state 4
// (fallback 0x96=150), state 7 (fallback 0x64=100). Each latches on
// `item->required_anim_state` (the DLL's own choice of hit flag - the engine
// clears it for free when the state machine returns to that state) and gates
// on `item->touch_bits & 0x678`. Kitten4's own script record overrides all
// the damage slots to a flat 25 regardless (`payload: ... 002d 0019 0019
// 0019 0019`), so the DLL fallbacks never apply to THIS level's instances.
//
// **Root cause of "barely attacks even up close"**: the state-1 idle hub
// dispatches an attack purely on squared distance bands (close ~300
// units/0x15f90, medium ~600 units/0x57e40) plus `info.ahead` - a loose,
// forgiving gate. The prior ground-truth version instead required
// `Targetable()`, a much stricter aim-cone+LOS+range test that a
// near-stationary flyer (idle turn rate is a tiny 0xd/13 units in the real
// disassembly) satisfies only rarely - which is exactly the reported
// symptom. Switched the dispatch to the real distance-band + ahead check.
//
// State graph, now transcribed from the DLL's own 13-entry jump table at
// 0x1000d9ec rather than inferred from the .tr4's animation links:
//
//   12 hub (1 frame)        -> 1
//   1  idle/dispatch hub    -> 13 if creature->flags&4; 8 on touch_bits;
//                              8/4 on info.bite + distance band; 9/10 if a
//                              clear shot exists; else 6 (BORED, or STALK
//                              within 0x1440000) or 3
//   6  hover wind-up        -> 1 on a clear shot / flags&4 / ATTACK|ESCAPE
//                              mood; 2 otherwise (random-gated when BORED)
//   2  hover loop (0x16c)   -> 1 or, rarely, back to 6
//   3  approach (0x444)     -> 7 when ahead and within 0x640000; else 1
//   4/7/8 melee hits        (see the damage comment above)
//   9/10 aim left/right     -> 11 while the shot still stands, else 1
//   11 FIRE                 (the CreatureEffect orb - see above)
//   13 flying               (LOT switches to FLYER_ZONE, step/drop +/-20480,
//                              fly 32) -> 1 once back on the floor
//
// The LOT is reconfigured every frame BEFORE CreatureAIInfo: ground values
// (step 256, drop -512, fly 0, BASIC_ZONE) in every state but 13, flying
// values in 13. `info.enemy_zone |= 0x4000` when Lara is in water, the same
// unreachable-marker every stock flying creature uses.
#define TOKYOSU_NPC_TYPE_HARPY 0x88

#define TSHARPY_STATE_HUB          12  // 1-frame spawn pose
#define TSHARPY_STATE_IDLE         1   // central return loop / attack dispatch
#define TSHARPY_STATE_HOVER        2   // the hover/approach loop itself, turn 0x16c
#define TSHARPY_STATE_APPROACH     3   // turn 0x444, closes in and hands off to state 7
#define TSHARPY_STATE_ATTACK_MED   4   // DLL fallback damage 0x96/150
#define TSHARPY_STATE_HOVER_ENTRY  6   // wind-up into the hover loop
#define TSHARPY_STATE_ATTACK_FAR   7   // DLL fallback damage 0x64/100
#define TSHARPY_STATE_ATTACK_CLOSE 8   // DLL fallback damage 0xc8/200
#define TSHARPY_STATE_AIM_A        9   // sets the fire flag for the mesh-9 arm
#define TSHARPY_STATE_AIM_B        10  // sets the fire flag for the mesh-14 arm
#define TSHARPY_STATE_FIRE         11  // spawns the orb effect
#define TSHARPY_STATE_FLY          13  // turn 0x444, FLYER_ZONE LOT
#define TSHARPY_TURN_HOVER     0x16c  // real DLL constant: hover loop turn rate
#define TSHARPY_TURN_FAST      0x444  // real DLL constant: approach/fly turn rate
#define TSHARPY_DIST_CLOSE     0x15f90   // real DLL constant, squared (300 units)
#define TSHARPY_DIST_MEDIUM    0x57e40   // real DLL constant, squared (600 units)
#define TSHARPY_DIST_LUNGE     0x640000  // real DLL constant, squared (2560 units)
#define TSHARPY_DIST_STALK     0x1440000 // real DLL constant, squared (5120 units)
#define TSHARPY_DIST_SHOOT     0xe10000  // real DLL constant, squared (3840 units)
#define TSHARPY_TOUCH_MASK     0x678  // real DLL constant: which meshes count as a melee touch
#define TSHARPY_AIM_CONE       0x1ffe // real DLL constant: |angle| window either side of dead ahead
#define TSHARPY_LOT_STEP       256    // ground LOT (real DLL constants)
#define TSHARPY_LOT_DROP       (-512)
#define TSHARPY_LOT_FLY_STEP   20480  // flying LOT
#define TSHARPY_LOT_FLY_DROP   (-20480)
#define TSHARPY_LOT_FLY        32
#define TSHARPY_FLAG_FIRE_A    0x01   // creature->flags bit set by state 9
#define TSHARPY_FLAG_FIRE_B    0x02   // ... by state 10
#define TSHARPY_FLAG_FLY       0x04   // the DLL's own "go to state 13" request bit
#define TSHARPY_FLAG_JOINT_A   0x08   // swaps which joint CreatureJoint tracks with
#define TSHARPY_DEFAULT_HP     45  // the script's own record value (no confirmed DLL fallback needed - see above)
#define TSHARPY_DEFAULT_DAMAGE_MED    150  // real DLL fallback (0x96) - inert in Kitten4, whose script overrides to 25
#define TSHARPY_DEFAULT_DAMAGE_FAR    100  // real DLL fallback (0x64) - ditto
#define TSHARPY_DEFAULT_DAMAGE_CLOSE  200  // real DLL fallback (0xc8) - ditto
#define TSHARPY_EXPLODE_MESH_BITS -1     // real DLL constant (all meshes)
#define TSHARPY_EXPLODE_FLAGS  0x301     // real DLL constant passed to ExplodingDeath2
// All three bites are the DLL's own BITE_INFO literals, read straight out of
// its .data (0x1001b0c0 / 0x1001b0e0 / 0x1001b0d0).
static BITE_INFO tokyosu_harpy_bite   = { -27,  98, 0, 10 };
static BITE_INFO tokyosu_harpy_hand_a = { -35, 269, 0,  9 };
static BITE_INFO tokyosu_harpy_hand_b = {  51, 213, 0, 14 };

// ---------------------------------------------------------------------------
// The harpy's orb projectile (customize NPC types 0x80 and 0x90 - two whole
// 8-variant families, both driven by the SAME control at 0x1000b250 and set
// up by the loops at 0x1000b910 / 0x1000b9b0). These are not creatures: they
// are spawned as EFFECTS, and the engine drives an effect through
// `objects[fx->object_number].control(fx_number)` exactly as it drives an
// item - which is why registering a control on the projectile's object slot
// is all that is needed. (The same slot may also hold ordinary scenery items;
// the real DLL has that hazard too and it is harmless as long as those items
// are never activated, which they aren't in Kitten4.)
//
// Control, transcribed from 0x1000b250:
//   move by speed along (x_rot, y_rot), the standard tomb4 3D step
//   if below the floor or above the ceiling -> burst and KillEffect
//   else if ItemNearLara(fx, 200) -> hurt Lara, blood, KillEffect
// The 0x80 family bursts into TriggerExplosionSparks; the 0x90 family plays
// a DoBloodSplat on Lara and, on a wall hit, a TriggerRicochetSpark-style
// burst aimed back at her. Damage comes from the type's own script record
// (Kitten4: 15 for type 0x90, 106 for 0x80), with DLL fallbacks of 30/100.
#define TOKYOSU_NPC_TYPE_ORB_A 0x80   // family base of the projectile fired by the mesh-14 arm
#define TOKYOSU_NPC_TYPE_ORB_B 0x90   // family base of the projectile fired by the mesh-9 arm
#define TSORB_NEAR_LARA        200      // real DLL constant passed to ItemNearLara
#define TSORB_DEFAULT_DAMAGE_A 100      // 0x80 family fallback (0x64)
#define TSORB_DEFAULT_DAMAGE_B 30       // 0x90 family fallback (0x1e)
#define TSORB_SPEED_A          220      // real DLL constant (0xdc)
#define TSORB_SPEED_B          250      // real DLL constant (0xfa)
#define TSORB_SHADE_A          0x1000   // real DLL constant
#define TSORB_SHADE_B          0x0e00   // real DLL constant

// ---------------------------------------------------------------------------
// The "tiger" (customize NPC type 0xe0). Decoded from Kitten's own DLL build:
// setup near 0x10011d30, control 0x10011a00 - a quadruped predator driven onto
// its slot's own animation graph (Kitten1.tr4 slot 430, Kitten3.tr4 also slot
// 430). radius 341 (0x155), pivot_length 200 (0xc8) and shadow_size 128
// (0x80 at offset 0x2e) all come straight off the setup's per-type fields -
// radius/pivot much larger than the 102/0 every humanoid type above uses,
// consistent with a big-animal rig. (The 0x2e write was originally misfiled
// as "aggression" and the shadow believed unwritten - log 426.)
//
// State graph (rel anim numbers off slot 430's own anim_index, confirmed via
// tr4_anims.py): 1 hub/decide, 2 walk (patrol), 3 run/chase (bigger turn
// allowance), 4 unused by this control (no case - runs its animation and
// falls straight through, i.e. a pure transition state), 5 an idle
// fidget/reaction, 6 the close-range attack (dispatched directly from the
// hub when Lara is ahead and inside TSTIGER_DIST_CLOSE), 7 a lunge attack
// (reachable only from state 3/chase, gated on distance and a Lara-state
// flag the DLL reads off a fixed engine pointer - approximated here as
// Lara's air/underwater status is unavailable from AI_INFO, so the lunge is
// gated on distance and the strike latch alone, which is the closest fair
// substitute), 8 an approach/close-in state (medium range, wider turn
// allowance), 9 death (rel 11, carries ACMD_KILL). Attack damage comes from
// the script's first damage word (both Kitten1 and Kitten3 declare this type
// with damage IGNORE, so the DLL's own fallback of 100 is what is actually
// used); the DLL's fallback is used verbatim when a level's declaration
// leaves the word as IGNORE. CreatureAnimation is always called with tilt 0
// - this control never tilts, unlike the cowboy's chase state.
#define TSTIGER_STATE_HUB      1
#define TSTIGER_STATE_WALK     2
#define TSTIGER_STATE_RUN      3
#define TSTIGER_STATE_FIDGET   5   // idle reaction, reached by a random roll or as a fallback
#define TSTIGER_STATE_ATTACK   6   // close-range bite/claw, dispatched from the hub
#define TSTIGER_STATE_LUNGE    7   // reachable only from RUN, gated on close distance
#define TSTIGER_STATE_APPROACH 8   // medium-range close-in, wider turn allowance
#define TSTIGER_STATE_DEATH    9   // control-side marker; the death anim's own state is 9
#define TSTIGER_DEATH_ANIM_REL 0xb // 11, carries ACMD_KILL
#define TSTIGER_TURN_APPROACH  0x222   // DLL maximum_turn for the APPROACH/WALK states (~3 deg)
#define TSTIGER_TURN_RUN       0x444   // DLL maximum_turn for RUN (~6 deg)
#define TSTIGER_DIST_CLOSE     0x1c639 // squared (~429u): hub dispatches straight to ATTACK inside this
#define TSTIGER_DIST_MED       0x100000 // squared (~1024u): hub dispatches to APPROACH inside this
#define TSTIGER_LUNGE_RANGE    0x240000 // squared (~1536u): RUN can only escalate to LUNGE inside this
#define TSTIGER_IDLE_CHANCE    0x60    // of GetRandomControl()'s 0..0x7fff, for the FIDGET roll
#define TSTIGER_RADIUS         341     // DLL setup field, offset 0x2c
#define TSTIGER_PIVOT          200     // DLL setup field, offset 0x2a
#define TSTIGER_SHADOW         128     // DLL setup field, offset 0x2e (log 426: it IS written -
                                        // the "not written by this build's setup" note was wrong,
                                        // the write had been misfiled as aggression)
#define TSTIGER_DEFAULT_DAMAGE 100     // DLL fallback (0x64) when the script's damage word is IGNORE
#define TSTIGER_DEFAULT_HP     20      // DLL setup fallback, 0x14 (log 426 - recovered from the
                                        // setup's own hp default branch; both script records leave
                                        // hp IGNORE, so this is the value the real engine uses.
                                        // Replaces the old tune-by-play guess of 30)

// Blood at the body root; the tiger rig's exact bite mesh is unknown. Cosmetic only.
static BITE_INFO tokyosu_tiger_bite = { 0, 0, 100, 0 };

// ---------------------------------------------------------------------------
// The "hunter" (customize NPC type 0x120). Decoded from Kitten's own DLL
// build: setup near 0x10013c30, control 0x10013720 - an armed humanoid that
// fires on Lara like a gunman, driven onto slot 443's own animation graph
// (Kitten1/2/3.tr4, always slot 443). Named HUNTER, not GUIDE - see the type
// constant's own comment; this is unrelated to the stock TR4 GUIDE object
// ABC's escort NPC ("Jasper") uses, and nothing here touches guide.cpp.
// radius 102 / pivot_length 0 match every other humanoid type above; shadow
// is 128 at offset 0x2e and the "7" the old decode called a shadow is the
// bite_offset at 0x30 (log 426) - entry 7 of the plugin's own bite table (log
// 734), not an index into tomb4's EnemyBites.
//
// State graph (rel anim numbers off slot 443's own anim_index): 1 hub/decide,
// 2 walk toward Lara, 3 run (tilts, unlike every other TokyoSU type ported
// so far - tilt = (turn - 0x38e) >> 1), 4 a brief alert/reaction state
// (bored + Lara ahead), 5/6 aim-then-fire at close/medium range (share one
// body: a short reload-counter countdown, then ShotLara using the script's
// FIRST damage word), 7 death (rel 0x13/19, carries ACMD_KILL), 8/10 two
// quick-shot poses reachable only from the hub (fire immediately if
// targetable, no reload countdown), 9 a long-range aim/kneel pose (escalates
// to 6 to actually fire, or drops back to WALK if Lara leaves sight), 11 a
// second aim-then-fire body using the script's SECOND damage word instead of
// the first - the DLL's own per-type stat table carries two independent
// damage words for this type (unlike every other declared type here, which
// has at most one meaningfully distinct value), most likely a close-blast
// vs. a further peppering shot for what is visually a shotgun. Both fire
// bodies default to 30 (0x1e) when the corresponding script word is IGNORE -
// which is moot here, since Kitten's own records set both to 30 explicitly.
//
// The central combat decision (re-transcribed instruction-by-instruction from
// the control's state-1 case at 0x1001385a after a first pass got it wrong and
// shipped gunmen who circled Lara without firing): in HUB, a TARGETABLE Lara
// at close/medium range - or in a different zone - goes STRAIGHT to a random
// quick-shot state (8 or 10, split at GetRandomControl() >= 0x4000); only a
// targetable Lara that is BOTH >= DIST_FAR away AND in the same zone gets the
// walk-closer treatment. HUB and WALK also clear the reload counter as a side
// effect of the DLL's DWORD write to maximum_turn (flags is the adjacent
// field); RUN's turn write is 16-bit and leaves the counter alone.
#define TSHUNTER_STATE_HUB       1
#define TSHUNTER_STATE_WALK      2
#define TSHUNTER_STATE_RUN       3
#define TSHUNTER_STATE_ALERT     4
#define TSHUNTER_STATE_AIM_A     5   // aim-then-fire, close/medium range
#define TSHUNTER_STATE_FIRE_A    6   // shares body with 5 - the DLL dispatches into 6 from state 9 too
#define TSHUNTER_STATE_DEATH     7   // control-side marker; the death anim's own state is 7
#define TSHUNTER_STATE_QUICK_A   8   // quick raise; escalates to AIM_A (its anim chains into the fire anim)
#define TSHUNTER_STATE_AIM_FAR   9   // long-range aim/kneel; escalates to FIRE_A or drops to WALK
#define TSHUNTER_STATE_QUICK_B   10  // quick raise; escalates to FIRE_B
#define TSHUNTER_STATE_FIRE_B    11  // second fire body, uses the script's second damage word
#define TSHUNTER_DEATH_ANIM_REL  0x13 // 19, carries ACMD_KILL
#define TSHUNTER_TURN_WALK       0x222  // DLL maximum_turn for WALK (~3 deg)
#define TSHUNTER_TURN_RUN        0x38e  // DLL maximum_turn for RUN (~8 deg)
#define TSHUNTER_DIST_FAR        0x900000 // squared (~3072u)
#define TSHUNTER_DIST_MED        0x400000 // squared (~2048u)
#define TSHUNTER_RELOAD_DELAY    5      // frames the aim-then-fire bodies wait between shots
#define TSHUNTER_RANDOM_SPLIT    0x4000 // of GetRandomControl()'s 0..0x7fff, hub's far/not-facing pick
#define TSHUNTER_RADIUS          102
#define TSHUNTER_SHADOW          128  // DLL setup field, offset 0x2e (log 426: 0x2e had been
                                       // misfiled as aggression and the 0x30 bite_offset, 7,
                                       // as the shadow)
#define TSHUNTER_BITE_OFFSET     7    // DLL setup field, offset 0x30: entry 7 of the
                                       // plugin's OWN bite table, {0,308,32,9} - the flash
                                       // sits on the gun (NGTokyoSUGunFlashBite, log 734;
                                       // it was misread as an index past tomb4's table)
#define TSHUNTER_DEFAULT_DAMAGE  30     // DLL fallback (0x1e) when a script damage word is IGNORE

// Muzzle bite for the flash/light: entry 7 of the plugin's bite table - the
// control fires from a copy of it (K 0x1002eaa4, read at 0x100139bb) and the
// slot's bite_offset names it (log 734; a mesh-0 placeholder before).
static BITE_INFO tokyosu_hunter_gun = { 0, 308, 32, 9 };

// ---------------------------------------------------------------------------
// "Pierre" (customize NPC type family 0x38; the plugin's own name string).
// TR1's Pierre DuPont, and the plugin's control is TR1's PierreControl almost
// line for line. Later build 139264: setup 0x10010670, control 0x100101c0,
// state table 0x10010654. Secrets of Cleopatra's Tomb puts him on slot 513
// (two in "Cleopatra's Tomb", one in "Ruins of Ra-Kedet") - log 734.
//
// Setup: initialise = InitialiseCreature, collision = CreatureCollision, draw
// = DrawAnimatingItem (a thunk), shadow 0x80, radius 0x66, pivot 0, blood on
// hit, hit points from the record else 0x46, bite_offset 0x800e (two guns,
// bite-table entries 14 and 15) and a Y-rotation flag on bone 6 - the head
// CreatureJoint(0) turns.
//
// States are TR1's: 1 stop, 2 walk, 3 run, 4 aim, 5 death (animation 12,
// which carries the KILL command), 6 pose, 7 shoot.
//
// The two things that make him Pierre:
//   * the RUN-AWAY threshold - hit points * 4 / 7 of the slot's (40 of TR1's
//     70; 25 of the 45 this game gives him). At or below it, and unless the
//     item's OCB has bit 1, his health is PINNED there and a counter starts:
//     he cannot be killed, turns to flee, and
//   * VANISHES once the camera has not had a line of sight to him for more
//     than ten frames (DisableBaddieAI + KillItem). OCB bit 1 is TR1's "last
//     meeting": that Pierre fights to the death.
#define TOKYOSU_NPC_TYPE_PIERRE   0x38
#define TSPIERRE_STATE_STOP       1
#define TSPIERRE_STATE_WALK       2
#define TSPIERRE_STATE_RUN        3
#define TSPIERRE_STATE_AIM        4
#define TSPIERRE_STATE_DEATH      5
#define TSPIERRE_STATE_POSE       6
#define TSPIERRE_STATE_SHOOT      7
#define TSPIERRE_DEATH_ANIM_REL   12
#define TSPIERRE_TURN_WALK        0x222
#define TSPIERRE_TURN_RUN         0x444
#define TSPIERRE_WALK_RANGE       0x900000 // squared (3 sectors)
#define TSPIERRE_POSE_CHANCE      0x60
#define TSPIERRE_WIMP_CHANCE      0x2000
#define TSPIERRE_DISAPPEAR        10       // frames out of the camera's sight
#define TSPIERRE_DEFAULT_HP       70       // DLL fallback 0x46
#define TSPIERRE_DEFAULT_DAMAGE   25       // DLL fallback 0x19, per gun
#define TSPIERRE_RADIUS           102
#define TSPIERRE_SHADOW           128
#define TSPIERRE_BITE_OFFSET      0x800e
// Bite-table entries 14 and 15 (copies at 0x10047e2c / 0x10047e3c).
static BITE_INFO tokyosu_pierre_gun_a = {  60, 200, 0, 11 };
static BITE_INFO tokyosu_pierre_gun_b = { -57, 200, 0, 14 };

// ---------------------------------------------------------------------------
// "Larson" (customize NPC type family 0x28; the plugin's own name string) -
// log 851. TR1's Larson Conway, and the plugin's control is TR1's
// LarsonControl: Pierre's control above without the run-away and the
// vanishing, and with one gun. The same in the three builds (dll_fndiff:
// registers, the record's stride and the type count differ): K setup
// 0x10008300 / control 0x10007fd0, ABC 0x10008500 / 0x100081b0 (state table
// 0x100084e0, anchored on state 5 -> the shared exit), Cleopatra 0x100085a0 /
// 0x10008250. No installed script declares the type.
//
// Setup: InitialiseCreature, CreatureCollision, the DrawAnimatingItem thunk,
// shadow 0x80, radius 0x66, pivot 0, blood on a hit, hit points from the
// record else 0x32, bite_offset 10 (one gun: bite-table entry 10, copied to K
// 0x1002ea04 by 0x100196b0), a Y-rotation flag on bone 6 (the head
// CreatureJoint(0) turns); ObjectHelper masks 0xc / 0x2, Pierre's.
//
// States, turn rates, the walk range and the pose chance are Pierre's (the
// TSPIERRE_ constants); the death is animation 15. A shot is the plugin's
// shared helper with the record's damage word 1, else 0x32, then
// fired_weapon 2; in ESCAPE mood the shoot state asks for STOP (no random
// test, unlike Pierre). The only installed model with TR1's Larson set is
// Easter Gardens' VON_CROY_MIP (slot 40, not a TokyoSU game): 16 animations,
// rel 15 is state 5.
#define TOKYOSU_NPC_TYPE_LARSON   0x28
#define TSLARSON_DEATH_ANIM_REL   15
#define TSLARSON_DEFAULT_HP       50       // DLL fallback 0x32
#define TSLARSON_DEFAULT_DAMAGE   50       // DLL fallback 0x32, per shot
#define TSLARSON_BITE_OFFSET      10
static BITE_INFO tokyosu_larson_gun = { -60, 170, 0, 14 };

// ---------------------------------------------------------------------------
// "Mercenary 1" (customize NPC type family 0x140; the plugin's own name
// string) - log 854. The gunman's sibling: the plugin's "Mercenary 2" (0x148)
// is the gunman above. Its own control, not the gunman's: K setup 0x100095d0 /
// control 0x10008cb0, ABC 0x10009980 / 0x10008f00 (state table: byte map
// 0x100093b0 into 0x10009398), Cleopatra 0x1000b960 / 0x1000aed0. The three
// builds do the same; the 2019 one reads fewer damage words (below). No
// installed script declares the type.
//
// Setup: InitialiseCreature, CreatureCollision, the DrawAnimatingItem thunk
// (ABC 0x10010ad0, Larson's), shadow 0x80, bite_offset 8, hit points from the
// record else 0x2d, radius 0x66, pivot 0, blood on a hit, a Y-rotation flag on
// bones 6 (the torso, CreatureJoint 0) and 8 (the head, CreatureJoint 1);
// ObjectHelper masks 0xc / 0x2, the gunman's.
//
// Control: the same enemy choice as the gunman (0x100133c0, argument 0 -
// NGTokyoSUChooseEnemy, log 856), then the stock AI calls. One random number, drawn in STOP only.
//     1 STOP   turn 0. ESCAPE -> 3; Lara targetable: farther than two sectors
//              -> 2, else by the random number 5 (< 0x2000), 7 (< 0x4000) or
//              11; not targetable: not BORED -> 3, else 2 when Lara is not
//              ahead, 1 when she is
//     2 WALK   turn 0x2d8. ESCAPE -> 3; targetable: farther than two sectors
//              AND in Lara's zone -> 12, else 1; not targetable: not BORED ->
//              3, else 2 when she is ahead, 1 when not
//     3 RUN    turn 0x444, tilt angle / 2. ESCAPE: nothing; targetable -> 1;
//              BORED -> 2
//     5, 7, 8, 9   the standing shots; 10, 14 the walking shots (a miss ->
//              2; closer than two sectors -> 2). A shot EVERY frame of these
//              states - no latch, unlike the gunman's - with 8 a hit when the
//              record's word is IGNORE; a miss in a standing shot -> 1
//     4, 6, 11, 12, 13   nothing (the animations lead on)
//     death    state 13, animation 14
// The head turns in 1 / 2 / 3, the torso in the shots.
//
// Which record word a shot reads (word 0 = the record's second word, the
// first is the hit points). The 2019 build's record has five words and its
// control reads two: word 0 for every standing shot, word 1 for both walking
// ones (K 0x1001d3aa / 0x1001d3ac). ABC's and Cleopatra's have seven, one a
// state: 5 -> 0, 10 -> 1, 14 -> 2, 7 -> 3, 8 -> 4, 9 -> 5.
//
// The states are TR2's mercenary numbering as far as the control shows; no
// installed level has a model with this animation set (tools/tr4_graph_match.py
// over the four TokyoSU games: the best is Kitten's goon slot 437, whose
// animation 14 is a shot, not a death).
#define TOKYOSU_NPC_TYPE_MERC1       0x140
#define TSMERC1_STATE_STOP           1
#define TSMERC1_STATE_WALK           2
#define TSMERC1_STATE_RUN            3
#define TSMERC1_STATE_SHOOT_1        5
#define TSMERC1_STATE_SHOOT_2        7
#define TSMERC1_STATE_SHOOT_3A       8
#define TSMERC1_STATE_SHOOT_3B       9
#define TSMERC1_STATE_WALK_SHOOT_A   10
#define TSMERC1_STATE_AIM_3          11
#define TSMERC1_STATE_WALK_AIM       12
#define TSMERC1_STATE_DEATH          13
#define TSMERC1_STATE_WALK_SHOOT_B   14
#define TSMERC1_DEATH_ANIM_REL       14
#define TSMERC1_TURN_WALK            0x2d8
#define TSMERC1_TURN_RUN             0x444
#define TSMERC1_RANGE                0x400000 // squared: two sectors
#define TSMERC1_DEFAULT_HP           45       // DLL fallback 0x2d
#define TSMERC1_DEFAULT_DAMAGE       8        // DLL fallback, per shot
#define TSMERC1_BITE_OFFSET          8
#define TSMERC1_RADIUS               102
#define TSMERC1_SHADOW               128
// Bite-table entry 8 (copies at K 0x1002ea14, ABC 0x10030be4, Cleopatra
// 0x10047ddc, filled by the static initialisers at K 0x100196e0, ABC
// 0x1001a140, Cleopatra 0x1001e7a0).
static BITE_INFO tokyosu_merc1_gun = { -2, 150, 19, 17 };

// ---------------------------------------------------------------------------
// "Goon Silencer" (customize NPC type family 0xf8; the plugin's own name
// string) - log 855. Not the goon shotgun's or the hunter's control (those are
// the plugin's "Goon Shotgun" 0x118 and "Goon Machine Gun" 0x120, elsewhere in
// the DLL): K setup 0x1000a670 / control 0x1000a180, ABC 0x1000aaa0 /
// 0x1000a570 (state table 0x1000aa74, eleven entries indexed by state - 1),
// Cleopatra 0x1000ca70 / 0x1000c540. The three builds do the same (setups by
// dll_fndiff, controls by their constants, calls and table shape); the 2019
// one reads fewer damage words (below). No installed script declares the type.
//
// Setup: InitialiseCreature, CreatureCollision, the DrawAnimatingItem thunk,
// shadow 0x80, bite_offset 1, hit points from the record else 0x19, radius
// 0x66, pivot 0x32, blood on a hit, a Y-rotation flag on bone 0 (the joint the
// control turns); ObjectHelper masks 0xc / 0x2.
//
// Control: no enemy choice of its own (CreatureAIInfo's fallback is Lara),
// then the stock AI calls. Most moves go through STOP with a required state.
//     1 WALK   turn 0x38e. ESCAPE -> 2; Lara targetable -> 3, required 6 or
//              (random >= 0x4000) 10; farther than two sectors or not ahead
//              -> 2; BORED: random < 0x300 -> 3
//     2 RUN    turn 0x38e, flags 0 (one dword store), tilt angle / 4. ESCAPE:
//              targetable -> 9; else targetable: closer than two sectors or
//              in another zone -> 3, else 9; BORED -> 3
//     3 STOP   turn 0; a required state becomes the goal
//     4 WAIT   ESCAPE -> 3 / 2; targetable -> 3 / 6 or 10 as WALK; BORED with
//              Lara ahead: random < 0x500 -> 3 / 5, < 0xa00 -> 3 / 1; else
//              closer than two sectors or BORED -> 3 / 1, else 3 / 2
//     5 (idle) targetable -> 3 / 6; not BORED -> 3; BORED: random < 0x100 or
//              Lara not ahead -> 3
//     6, 10 AIM  flags 0; ESCAPE or not targetable -> 3, else 7 / 11
//     7, 11 SHOOT  one shot a visit (flags latch), 50 a hit when the record's
//              word is IGNORE; the shot's answer is not used
//     9 RUN SHOOT  one shot while required is 0 (a miss -> 2), then required 9
//     8, 12    nothing; death: state 12, animation 20 + (random >> 14)
// The joint turns toward Lara in 6, 7, 9, 10, 11 when she is ahead.
//
// Which record word a shot reads (word 0 = the record's second word, the
// first is the hit points): ABC's and Cleopatra's builds 7 -> 0, 9 -> 1,
// 11 -> 2; the 2019 build's (five-word record, two read, K 0x1001d3aa /
// 0x1001d3ac) 7 and 11 -> 0, 9 -> 1.
//
// No installed level has a model with this animation set
// (tools/tr4_graph_match.py: at most 9 of its 17 state changes).
#define TOKYOSU_NPC_TYPE_GOON_SILENCER 0xf8
#define TSGSIL_STATE_WALK          1
#define TSGSIL_STATE_RUN           2
#define TSGSIL_STATE_STOP          3
#define TSGSIL_STATE_WAIT          4
#define TSGSIL_STATE_IDLE          5
#define TSGSIL_STATE_AIM_A         6
#define TSGSIL_STATE_SHOOT_A       7
#define TSGSIL_STATE_RUN_SHOOT     9
#define TSGSIL_STATE_AIM_B         10
#define TSGSIL_STATE_SHOOT_B       11
#define TSGSIL_STATE_DEATH         12
#define TSGSIL_DEATH_ANIM_REL      20       // and 21
#define TSGSIL_TURN                0x38e    // walk and run
#define TSGSIL_RANGE               0x400000 // squared: two sectors
#define TSGSIL_DEFAULT_HP          25       // DLL fallback 0x19
#define TSGSIL_DEFAULT_DAMAGE      50       // DLL fallback 0x32, per shot
#define TSGSIL_BITE_OFFSET         1
#define TSGSIL_RADIUS              102
#define TSGSIL_PIVOT               50
#define TSGSIL_SHADOW              128
// Bite-table entry 1 (copies at K 0x1002ea54, ABC 0x10030c24, Cleopatra
// 0x10047e1c, filled by the static initialisers at K 0x100197a0, ABC
// 0x1001a200, Cleopatra 0x1001e860).
static BITE_INFO tokyosu_goon_silencer_gun = { 3, 331, 56, 10 };

// ---------------------------------------------------------------------------
// "Monk 1" (customize NPC type family 0x158; the plugin's own name string) -
// log 856. A monk that leaves Lara alone until she hurts one of them, and
// fights the two mercenary families (0x140, 0x148), as they fight it. K setup
// 0x1000c220 / control 0x1000bc30, ABC 0x1000c830 / 0x1000c0a0 (state table
// 0x1000c804, eleven entries by state - 1), Cleopatra 0x1000e770 / 0x1000dfb0.
// The setups are the same (dll_fndiff); the controls are the same but for the
// strike (below) - ABC's read instruction by instruction, the 2019 one read for
// its differences, Cleopatra's compared with ABC's by its constants and calls.
// No installed script declares the type.
//
// Setup: an initialise thunk to InitialiseCreature (ABC 0x10014d00),
// CreatureCollision, the DrawAnimatingItem thunk, shadow 0x80, hit points from
// the record else 0x1e, radius 0x66, pivot 0, blood on a hit, a Y-rotation
// flag on bone 6 (the joint the control turns), no bite_offset; ObjectHelper
// masks 0xc / 0. Nothing of the gun flash.
//
// "Monks attack Lara" is ONE plugin global (ABC 0x100211f9, K 0x1001f031,
// Cleopatra 0x10036bc9): set when a living monk has been hurt by Lara
// (creature->hurt_by_lara), cleared by the plugin's level-load callback (ABC
// 0x10001490, registered as callback 4), saved and restored with the plugin's
// own savegame data (ABC 0x100011e7 / 0x10001352 - callbacks 1 and 2). While
// it is 0 a monk that has Lara as its enemy drops her (enemy NULL - bored).
//
// Control: one random number drawn every frame before anything else, then the
// enemy choice (argument 1, below), CreatureAIInfo, the drop above, the mood
// calls, the head toward Lara when she is ahead, CreatureTurn.
//     1  (stand)  flags &= 0x0fff. While monks leave Lara alone, a monk she aims
//                 at stays put when she is ahead. BORED -> 2; ESCAPE or not
//                 ahead -> 3; closer than 0x40000: a new random < 0x7000 -> 4,
//                 else 11; < 0x100000 -> 7; < 0x400000 -> 2; else 3
//     11 (stand)  the same with turn 0, but close: the frame's random < 0x3000
//                 -> 5, < 0x6000 -> 8, else 1; farther: < 0x400000 -> 2, else 3
//     2  WALK     turn 0x222. BORED: only a monk Lara aims at while monks leave
//                 her alone, when she is ahead: random < 0x4000 -> 1, else 11;
//                 ESCAPE or not ahead -> 3; closer than 0x40000: random
//                 < 0x4000 -> 1, else 11; farther than 0x400000 -> 3
//     3  RUN      flags &= 0x0fff, turn 0x2d8 (0x38e once monks attack Lara),
//                 tilt angle >> 2. BORED -> 1; ESCAPE or not ahead: nothing;
//                 closer than 0x40000: random < 0x4000 -> 1, else 11; closer
//                 than 0x900000 -> 10 (the DLL's further test cannot hold)
//     8           not ahead or farther than 0x40000 -> 11, else 6
//     4, 5, 6, 7, 10  STRIKES. Against Lara: once a strike (flags 0xf000 latch,
//                 set 0x1000), when the touch bits have 0x4000: her hit points
//                 minus the strike's word (150 when IGNORE), hit_status, the
//                 strike's sound, blood at the staff (CreatureEffect, bite
//                 below). Against another enemy: when it is within 512 on x, y
//                 and z (the DLL: x and z ONE-SIDED, corrected here in log
//                 857 - below), its hit points minus
//                 the word / 30 (5 when IGNORE), hit_status, the sound, no
//                 blood
//     9           death: state 9, animation 20 + (a new random >> 14)
// Words (word 0 = the record's second word): ABC / Cleopatra strike 4 -> 0,
// 5 -> 1, 6 -> 2, 7 -> 3, 10 -> 4, and the strike's sound from Customize 7
// words 1..5. The 2019 build (K 0x1000c0ac): every strike reads word 0 against
// Lara, word 1 against another enemy (NOT divided by 30, 5 when IGNORE), and
// sound word 1.
//
// The one-sided test: `sub eax, [esi+0x40] / cmp eax, 0x200 / jae` - the
// enemy's x minus the monk's, unsigned, below 512 - so the strike lands only
// when the enemy is on the + side in x and z; y is a real abs (`jns`). The
// same in the three builds. CORRECTED in log 857 at the port's decision (an
// error of the plugin): x and z are tested both ways here, like y.
#define TOKYOSU_NPC_TYPE_MONK         0x158
#define TSMONK_STATE_STAND            1
#define TSMONK_STATE_WALK             2
#define TSMONK_STATE_RUN              3
#define TSMONK_STATE_STRIKE_A         4
#define TSMONK_STATE_STRIKE_B         5
#define TSMONK_STATE_STRIKE_C         6
#define TSMONK_STATE_STRIKE_D         7
#define TSMONK_STATE_READY            8
#define TSMONK_STATE_DEATH            9
#define TSMONK_STATE_RUN_STRIKE       10
#define TSMONK_STATE_STAND_B          11
#define TSMONK_DEATH_ANIM_REL         20       // and 21
#define TSMONK_TURN_WALK              0x222
#define TSMONK_TURN_RUN               0x2d8
#define TSMONK_TURN_RUN_ANGRY         0x38e
#define TSMONK_DEFAULT_HP             30       // DLL fallback 0x1e
#define TSMONK_DEFAULT_DAMAGE         150      // DLL fallback 0x96, a strike on Lara
#define TSMONK_DEFAULT_DAMAGE_NPC     5        // a strike on another enemy
#define TSMONK_RADIUS                 102
#define TSMONK_SHADOW                 128
#define TSMONK_TOUCH_BITS             0x4000
static BITE_INFO tokyosu_monk_hit = { -23, 16, 265, 14 }; // K 0x1001b110, ABC 0x1001c110, Cleopatra 0x10020110
static int32_t ng_tokyosu_monks_attack_lara = 0;

int32_t NGTokyoSUGetMonksAttackLara() {
	return ng_tokyosu_monks_attack_lara;
}

void NGTokyoSUSetMonksAttackLara(int32_t on) {
	ng_tokyosu_monks_attack_lara = on ? 1 : 0;
}

// ---------------------------------------------------------------------------
// "TRex1" (customize NPC type family 0x20) and "TRex" (0xe8; the plugin's own
// name strings) - log 858. TR1's T-Rex on tomb4's stock AI calls, ONE control
// for both: K 0x10011eb0, ABC 0x100128a0 (state table 0x10012c68),
// Cleopatra 0x10016af0 - the same in the three builds but for the record
// strides and the type bound. Setups K 0x10012290 / 0x10012430, ABC
// 0x10012c90 / 0x10012e30, Cleopatra 0x10016ee0 / 0x10017080. No installed
// level has a model of either, and no installed script declares them.
//
// Setup (both): InitialiseCreature, CreatureCollision, the DrawAnimatingItem
// thunk, hit points from the record else 100, radius 0x155, blood on a hit,
// a Y-rotation flag on bone 10; TRex1 also on bone 11. TRex1 pivot 2000,
// shadow 0x80; TRex pivot 1800, shadow 0x40. ObjectHelper masks 0xd / 0x8:
// the boss's zone data (one click up or down, blockable - K 0x100126c6, ABC
// 0x100130c6, Cleopatra 0x10017314), the shadow under the dead body, and the
// kill scene's own camera.
//
// Control: CreatureAIInfo, the head toward Lara when she is ahead, both mood
// calls (violent), CreatureTurn. Touching Lara costs her word 1 a frame (1
// when IGNORE), word 2 in RUN (10). flags = not ESCAPE, Lara not ahead and
// she faces it within 90 degrees; also set farther than 1500 but closer than
// 4096 with `bite`.
//     1 STOP    turn 0. required -> it; closer than 1500 with bite -> 7;
//               not BORED and flags 0 -> 3, else 2
//     2 WALK    turn 0x16c. Not BORED and flags 0 -> 1; else ahead and a
//               random < 0x200 -> 1, required 6 (the roar)
//     3 RUN     turn 0x2d8. Closer than 5120 with bite -> 1; flags -> 1; not
//               ESCAPE, ahead and a random < 0x200 -> 1, required 6; BORED -> 1
//     7 BITE    touch bits 0x3000: Lara's hit points minus 10000, hit_status;
//               with a Customize 7 word 0 (Lara's animation) the KILL SCENE:
//               turn 0, CreatureKill(item, 11, 8, word 0), the killer type
//               for the camera, and nothing else this frame. Otherwise
//               required 2
//     5 (death), 6 (roar), 8 (the kill): nothing
// Dead: in STOP -> 5, else -> 1. Then CreatureJoint(0, head / 2), for TRex1
// also CreatureJoint(1, head / 2), and CreatureAnimation without a tilt.
// Word 1 / 2 are the record's second and third words (damage[0] / [1] here).
#define TOKYOSU_NPC_TYPE_TREX1        0x20
#define TOKYOSU_NPC_TYPE_TREX         0xe8
#define TSTREX_STATE_STOP             1
#define TSTREX_STATE_WALK             2
#define TSTREX_STATE_RUN              3
#define TSTREX_STATE_DEATH            5
#define TSTREX_STATE_ROAR             6
#define TSTREX_STATE_BITE             7
#define TSTREX_STATE_KILL             8
#define TSTREX_KILL_ANIM_REL          11       // CreatureKill's second argument
#define TSTREX_TURN_WALK              0x16c
#define TSTREX_TURN_RUN               0x2d8
#define TSTREX_BITE_RANGE             0x225510 // 1500 squared
#define TSTREX_FLAGS_RANGE            0x1000000 // 4096 squared - the flags test's upper bound
#define TSTREX_RUN_RANGE              0x1900000 // 5120 squared
#define TSTREX_ROAR_CHANCE            0x200
#define TSTREX_TOUCH_BITE             0x3000
#define TSTREX_BITE_DAMAGE            10000
#define TSTREX_DEFAULT_TOUCH_DAMAGE   1        // word 1
#define TSTREX_DEFAULT_TRAMPLE_DAMAGE 10       // word 2, in RUN
#define TSTREX_DEFAULT_HP             100      // DLL fallback 0x64
#define TSTREX_RADIUS                 0x155
#define TSTREX1_PIVOT                 2000
#define TSTREX_PIVOT                  1800
#define TSTREX1_SHADOW                0x80
#define TSTREX_SHADOW                 0x40

// ---------------------------------------------------------------------------
// "Spider" (customize NPC type family 0xd0) and "Big Spider" (0x170; the
// plugin's own name strings) - log 859. TR2's spider and giant spider on
// tomb4's stock AI calls, a control each:
//     Spider      K 0x10010780 (leap 0x100106b0), ABC 0x10010fa0 (0x10010ed0),
//                 Cleopatra 0x100151f0 (0x10015120); state tables K
//                 0x10010a20, ABC 0x10011304
//     Big Spider  K 0x10010a40, ABC 0x10011320, Cleopatra 0x10015570; state
//                 table K 0x10010c70
//     setups      K 0x10010c80 / 0x10010dd0, ABC 0x10011570 / 0x100116c0,
//                 Cleopatra 0x100157c0 / 0x10015910
// The same in the three builds but for the record strides, the type bound and
// one thing in the small spider's bite (below). No installed level has a model
// of either, and no installed script declares them.
//
// Setup (both): InitialiseCreature, CreatureCollision, the DrawAnimatingItem
// thunk, shadow 0x80, pivot 0, blood on a hit, no joints; hit points from the
// record else 5 / 40, radius 0x66 / 0x155. ObjectHelper masks 0xd / 0xc: the
// small spider has zone data of its own (two clicks up or down, HUMAN_ZONE, the
// block mask left alone - K 0x100125ef, ABC 0x10012fef, Cleopatra 0x1001724d);
// both get the shadow under the dead body. The giant spider has no zone entry,
// so it keeps the LOT EnableBaddieAI gives it.
//
// Both controls: CreatureAIInfo, both mood calls (violent), CreatureTurn
// (0x5b0 / 0x2d8), no head turn. Then by state (moods: 0 BORED, 1 ATTACK,
// 2 ESCAPE, 3 STALK):
//   Spider
//     1 STOP    flags 0. BORED: a random < 0x100 -> 2. Otherwise ahead and
//               touching -> 4; STALK -> 2; ATTACK / ESCAPE -> 3
//     2 WALK1   BORED: a random < 0x100 -> 1; ATTACK / ESCAPE -> 3
//     3 WALK2   flags 0. BORED / STALK -> 2; otherwise, when ahead: touching
//               -> 1, closer than 204 -> 6, closer than 512 -> 5
//     4, 5, 6   the bites: flags 0 and touching -> CreatureEffect (the bite
//               {0, 0, 41, mesh 1}, DoBloodSplat), Lara's hit points minus the
//               damage, hit_status, flags 1. The 2019 build takes word 1 for
//               all three; ABC's and Cleopatra's word 1, 2, 3 for state 4, 5,
//               6. 25 when IGNORE
//   then the LEAP (TR2's SpiderLeap): CreatureAnimation, and when that has
//   lifted the spider 384 or more, it is put back where it was (and in its
//   room) and starts animation 2 in state 5 - the jump up the step instead -
//   with a second CreatureAnimation.
//   Dead (hit points <= 0): ExplodingDeath2(item, -1, 0), DisableBaddieAI,
//   KillItem, status DEACTIVATED, the type's Customize 7 word 1 sound when it
//   has one; then the leap all the same (its CreatureAnimation finds no
//   creature data and does nothing). No death animation, no body. Flags 0
//   makes ExplodingDeath2 throw each mesh with a chance of 1 in 4 (0x100 throws
//   all): the spider vanishes and about a quarter of it flies apart.
//   CORRECTED in log 860 at the port's decision (an error of the plugin: TR2's
//   ExplodingDeath took a damage value as its third argument, and TR2 and
//   tomb4's own exploding deaths throw every piece): flags 0x100 here, every
//   mesh flies. Only that bit - tomb4's CreatureDie also adds 2 (a blood trail)
//   for a creature that bleeds; the plugin's call has neither.
//   Big Spider
//     1 STOP    flags 0. BORED: nothing. Ahead and touching -> 4; STALK -> 2;
//               ATTACK / ESCAPE -> 3
//     2 WALK1   BORED: nothing. Ahead and touching -> 1; ATTACK / ESCAPE -> 3
//     3 WALK2   flags 0. Ahead and touching -> 1; BORED / STALK -> 2
//     4 ATTACK  the bite as above, word 1 (100 when IGNORE)
//   then CreatureAnimation without a tilt.
//   Dead: unless in state 7, animation 2 in state 7. A body is left.
// Word 1..3 are the record's second to fourth words (damage[0..2] here).
#define TOKYOSU_NPC_TYPE_SPIDER       0xd0
#define TOKYOSU_NPC_TYPE_BIG_SPIDER   0x170
#define TSSPIDER_STATE_STOP           1
#define TSSPIDER_STATE_WALK1          2
#define TSSPIDER_STATE_WALK2          3
#define TSSPIDER_STATE_ATTACK1        4
#define TSSPIDER_STATE_ATTACK2        5        // also the leap
#define TSSPIDER_STATE_ATTACK3        6
#define TSSPIDER_STATE_DEATH          7        // the giant spider's
#define TSSPIDER_LEAP_ANIM_REL        2
#define TSBIGSPIDER_DEATH_ANIM_REL    2
#define TSSPIDER_TURN                 0x5b0
#define TSBIGSPIDER_TURN              0x2d8
#define TSSPIDER_WANDER_CHANCE        0x100
#define TSSPIDER_JUMP_RANGE           0xa290   // 204 squared
#define TSSPIDER_LEAP_RANGE           0x40000  // 512 squared
#define TSSPIDER_LEAP_RISE            0x180
#define TSSPIDER_DEFAULT_DAMAGE       25       // DLL fallback 0x19
#define TSBIGSPIDER_DEFAULT_DAMAGE    100      // DLL fallback 0x64
#define TSSPIDER_DEFAULT_HP           5
#define TSBIGSPIDER_DEFAULT_HP        40       // DLL fallback 0x28
#define TSSPIDER_RADIUS               0x66
#define TSBIGSPIDER_RADIUS            0x155
#define TSSPIDER_SHADOW               0x80
#define TSSPIDER_EXPLODE_FLAGS        0x100    // ExplodingDeath2's third argument: the DLL's 0 + "every mesh" (log 860)
static BITE_INFO tokyosu_spider_bite = { 0, 0, 41, 1 }; // K 0x1001b070, ABC 0x1001c070, Cleopatra 0x10020070 - both spiders

// ---------------------------------------------------------------------------
// "Goon Stick" (customize NPC type family 0x108; the plugin's own name) - log
// 861. TR2's rig worker with the stick ("Worker 3") on tomb4's stock AI calls:
// control K 0x1000a7f0 (state table 0x1000af98, vault table 0x1000afc0), ABC
// 0x1000ac20, Cleopatra 0x1000cbf0 (0x1000d3cc / 0x1000d3f4); setups K
// 0x1000b000, ABC 0x1000b460, Cleopatra 0x1000d420. No installed script
// declares it; Kitten level 2 carries the model, unplaced, on slot 428.
//
// Setup: InitialiseCreature (through a thunk), CreatureCollision, the
// DrawAnimatingItem thunk, shadow 0x80, hit points from the record else 27,
// radius 0x66, pivot 0, blood on a hit, a Y rotation on bones 0 (the torso,
// joint 0) and 4 (the head, joint 1). ObjectHelper mask4 0xd: the yeti's zone
// entry in all three builds (four clicks up or down, HUMAN_ZONE: K 0x100126a8,
// ABC 0x100130a8, Cleopatra 0x10017309), the shadow under the dead body; mask9
// 0 - in Cleopatra's build 0x100, the vault answer (NGTokyoSUVaultService).
//
// Control. One GetRandomControl every frame before anything else (the plugin
// keeps the number for the whole frame). Dead: unless in 11, animation 26 in
// state 11. Alive: CreatureAIInfo, both mood calls (violent), CreatureTurn by
// the creature's own maximum_turn. The head follows Lara in 1, 2, 5, 10 and the
// torso in 3, 4, 6..9, when she is ahead (moods: 0 BORED, 1 ATTACK, 2 ESCAPE,
// 3 STALK):
//     1 STOP    flags 0, turn 0. ESCAPE -> 10. BORED: required -> it, else the
//               random < 0x4000 -> 2, else 5. Otherwise without bite -> 10;
//               closer than 256 -> 7, 1024 -> 6, 2048 -> 2, else 10
//     5 WAIT    not BORED -> 1; else the random < 0x100 -> 1, required 2
//     2 WALK    turn 0x38e. ESCAPE -> 10; BORED: the random < 0x100 -> 1,
//               required 5; otherwise with bite closer than 512 -> 1, closer
//               than 1536 -> 4, else 10
//    10 RUN     turn 0x444, tilt angle / 2. ESCAPE: nothing; BORED -> 2;
//               ahead and closer than 2048 -> 2
//     7 AIM0    flags 0. Bite and closer than 256 -> 9, else 1
//     6 AIM1    flags 0. AHEAD (not bite) and closer than 1024 -> 8, else 1
//     4 AIM2    flags 0. Bite and closer than 1536 -> 3, else 2
//     9 PUNCH0  flags 0 and ANY touch: Lara minus word 1 (80), hit_status,
//               CreatureEffect (the bite {247, 10, 11, mesh 10}, DoBloodSplat),
//               the Customize 7 word 2 sound; flags 1
//     8 PUNCH1  flags 0 and touch bits 0x600 (meshes 9 / 10): word 2 (80), the
//               same, the word 1 sound; flags 1. Then ahead and between 1024
//               and 1536 -> 3
//     3 PUNCH2  flags not 2 and touch 0x600: word 3 (100), the same, the word 1
//               sound - word 3 in ABC's and Cleopatra's builds; flags 2
// Then CreatureTilt, CreatureJoint(0, torso), CreatureJoint(1, head), and below
// state 12 CreatureVault(item, angle, 2 - 0 in Cleopatra's build, 0x104): 4 ->
// animation 27 in state 12, 2 -> 28 in 13, 3 -> 29 in 14, -4 -> 30 in 15, turn
// 0 (CreatureVault has animated the creature already); in 12..15
// CreatureAnimation without tilt. The dying creature runs this tail too.
#define TOKYOSU_NPC_TYPE_GOON_STICK   0x108
#define TSGSTICK_STATE_STOP           1
#define TSGSTICK_STATE_WALK           2
#define TSGSTICK_STATE_PUNCH2         3
#define TSGSTICK_STATE_AIM2           4
#define TSGSTICK_STATE_WAIT           5
#define TSGSTICK_STATE_AIM1           6
#define TSGSTICK_STATE_AIM0           7
#define TSGSTICK_STATE_PUNCH1         8
#define TSGSTICK_STATE_PUNCH0         9
#define TSGSTICK_STATE_RUN            10
#define TSGSTICK_STATE_DEATH          11
#define TSGSTICK_STATE_CLIMB3         12       // four clicks up
#define TSGSTICK_STATE_CLIMB1         13       // two
#define TSGSTICK_STATE_CLIMB2         14       // three
#define TSGSTICK_STATE_FALL3          15       // four down
#define TSGSTICK_DEATH_ANIM_REL       26
#define TSGSTICK_CLIMB3_ANIM_REL      27
#define TSGSTICK_CLIMB1_ANIM_REL      28
#define TSGSTICK_CLIMB2_ANIM_REL      29
#define TSGSTICK_FALL3_ANIM_REL       30
#define TSGSTICK_TURN_WALK            0x38e
#define TSGSTICK_TURN_RUN             0x444
#define TSGSTICK_WANDER_CHANCE        0x4000
#define TSGSTICK_IDLE_CHANCE          0x100
#define TSGSTICK_RANGE_AIM0           0x10000  // 256 squared
#define TSGSTICK_RANGE_AIM1           0x100000 // 1024 squared
#define TSGSTICK_RANGE_WALK           0x400000 // 2048 squared
#define TSGSTICK_RANGE_STOP           0x40000  // 512 squared
#define TSGSTICK_RANGE_AIM2           0x240000 // 1536 squared
#define TSGSTICK_TOUCH                0x600
#define TSGSTICK_DEFAULT_DAMAGE       80       // words 1 and 2 (0x50)
#define TSGSTICK_DEFAULT_DAMAGE3      100      // word 3 (0x64)
#define TSGSTICK_DEFAULT_HP           27       // 0x1b
#define TSGSTICK_RADIUS               0x66
#define TSGSTICK_SHADOW               0x80
#define TSGSTICK_VAULT_SHIFT          0x104
static BITE_INFO tokyosu_goon_stick_hit = { 247, 10, 11, 10 }; // K 0x1001b120, ABC 0x1001c120, Cleopatra 0x10020120

// ---------------------------------------------------------------------------
// "Dog" (customize NPC type family 0xf0; the plugin's own name) - log 862.
// TR2's guard dog on tomb4's stock AI calls. Not the type this file calls the
// "dog-family quadruped" (0x18 above): the DLL names that one "Raptor".
// Control K 0x10006840 (state table 0x10006cd0), ABC 0x10006a50, Cleopatra
// 0x10006af0; setups K 0x10006d00, ABC 0x10006f10, Cleopatra 0x10006fb0. The
// three builds are the same but for the type-table bound (0x1c7 / 0x207). No
// installed script declares it and no installed level carries the model.
//
// Setup: InitialiseCreature, CreatureCollision, the DrawAnimatingItem thunk,
// shadow 0x80, hit points from the record else 10, radius 0x155, pivot 300,
// blood on a hit, a Y rotation on bone 19 (the head, joint 0). ObjectHelper
// mask4 4|8 (the shadow under the dead body) and nothing else in all three
// builds: no zone entry, so the default zone data (a click up, two down,
// BASIC_ZONE).
//
// Control. One GetRandomControl every frame before anything else. Dead:
// unless in 10, animation 13 in state 10 (the goal is left alone). Alive:
// CreatureAIInfo - the head follows Lara whenever she is ahead - both mood
// calls (violent), CreatureTurn by the creature's own maximum_turn (moods: 0
// BORED, 1 ATTACK, 2 ESCAPE, 3 STALK):
//     1 WALK    turn 0x222. Not BORED -> 2; else the random < 0x300 -> 3,
//               required 4; < 0x600 -> 3, required 5; < 0xb00 -> 3
//     2 RUN     turn 0x444, tilt = the turn. BORED -> 3; closer than 1152
//               (0x144000) -> 8
//     3 STOP    turn 0 AND the latch 0 (one dword write). ESCAPE -> 2;
//               ATTACK / STALK: ahead and closer than 256 -> 7, else 2.
//               BORED: required -> it, else the random < 0x300 -> 4, < 0x600
//               -> 5, < 0x2600 -> 1
//     4 BARK    not BORED, or the random < 0x500 -> 3
//     5 CROUCH  not BORED, or the random < 0x100 -> 3
//     6 STAND   not BORED, or the random < 0x200 -> 3 (nothing leads here but
//               the level's own graph)
//     7 ATTACK1 turn 0. Latch not 1, ahead and touch 0x13f7000: CreatureEffect
//               (the bite {0, 30, 141, mesh 20}, DoBloodSplat), Lara minus word
//               1 (100), hit_status; latch 1. Then between 256 and 1024 (both
//               excluded) -> 9, else 3
//     9 ATTACK3 turn 0x444. Latch not 3 and touch (no ahead test): the same
//               with word 2 (100); latch 3. Closer than 256 -> 7
//     8 ATTACK2 (the leap; the turn is left as it was). Latch not 2 and touch:
//               the same with word 3 (200); latch 2. Closer than 256 -> 7,
//               closer than 1024 -> 9
// Then CreatureTilt, CreatureJoint(0, head), CreatureAnimation(angle, tilt).
// The dying creature runs this tail too, with all three 0. No sound words.
#define TOKYOSU_NPC_TYPE_DOG_TR2      0xf0
#define TSDOG2_STATE_WALK             1
#define TSDOG2_STATE_RUN              2
#define TSDOG2_STATE_STOP             3
#define TSDOG2_STATE_BARK             4
#define TSDOG2_STATE_CROUCH           5
#define TSDOG2_STATE_STAND            6
#define TSDOG2_STATE_ATTACK1          7
#define TSDOG2_STATE_ATTACK2          8        // the running leap
#define TSDOG2_STATE_ATTACK3          9
#define TSDOG2_STATE_DEATH            10
#define TSDOG2_DEATH_ANIM_REL         13
#define TSDOG2_TURN_WALK              0x222
#define TSDOG2_TURN_RUN               0x444
#define TSDOG2_BARK_CHANCE            0x300    // WALK and STOP
#define TSDOG2_CROUCH_CHANCE          0x600
#define TSDOG2_STOP_CHANCE            0xb00    // WALK
#define TSDOG2_WALK_CHANCE            0x2600   // STOP
#define TSDOG2_END_BARK_CHANCE        0x500
#define TSDOG2_END_CROUCH_CHANCE      0x100
#define TSDOG2_END_STAND_CHANCE       0x200
#define TSDOG2_RANGE_CLOSE            0x10000  // 256 squared
#define TSDOG2_RANGE_ATTACK3          0x100000 // 1024 squared
#define TSDOG2_RANGE_LEAP             0x144000 // 1152 squared
#define TSDOG2_TOUCH                  0x13f7000
#define TSDOG2_DEFAULT_DAMAGE         100      // words 1 and 2 (0x64)
#define TSDOG2_DEFAULT_DAMAGE3        200      // word 3 (0xc8)
#define TSDOG2_DEFAULT_HP             10       // 0xa
#define TSDOG2_RADIUS                 0x155
#define TSDOG2_PIVOT                  300      // 0x12c
#define TSDOG2_SHADOW                 0x80
#define TSDOG2_HEAD_BONE              19
static BITE_INFO tokyosu_dog2_bite = { 0, 30, 141, 20 }; // K 0x1001b170, ABC 0x1001c170, Cleopatra 0x100201a0

// "Skate Kid" (family 0xa0) and "Skate Board" (family 0xa8; the plugin's own
// names) - log 863. TR1's skateboarding kid with two pistols (this said TR3's
// until log 864), on tomb4's
// stock AI calls. Control K 0x1000f1e0 (state table 0x1000f4f4), ABC
// 0x1000f820, Cleopatra 0x10013a40; draw K 0x1000f510, ABC 0x1000fba0,
// Cleopatra 0x10013db0; setups: the Kid K 0x1000f7e0, ABC 0x1000fe70,
// Cleopatra 0x10014080, the Board K 0x1000f5e0, ABC 0x1000fc70, Cleopatra
// 0x10013e80. The board's setup runs early in the plugin's list (K 0x100020a4),
// the Kid's later (0x10002112). No installed script declares either and no
// installed level carries the models.
//
// The Board is no creature: its setup registers the slot with ObjectHelper for
// no service, clears every routine but the draw (DrawAnimatingItem), the hit
// points, pivot, radius, shadow, bite offset, blood and every flag bit but
// `loaded` (Cleopatra's build also clears explodable_meshbits).
//
// The Kid is set up only when its category-1 record (projectile A) names a type
// of the board's FAMILY whose setup succeeded (K 0x1000f80d..0x1000f84e) -
// without it the slot keeps its own routines. Then: InitialiseCreature (a
// thunk), CreatureCollision, its own draw, shadow 0x80, bite offset 0x800b (two
// guns, the plugin's bite entries 11 and 12), hit points from the record else
// 125, radius 0xcc, pivot 0, blood on a hit, a Y rotation on bone 0 (mesh 1,
// joint 0). ObjectHelper mask4 4|8 (the shadow under the dead body) and mask9
// 0x002 (the gun flash from the plugin's table) in all three builds; no zone
// entry, so the default zone data.
//
// The draw: DrawAnimatingItem, then the same item AGAIN with the board slot's
// meshes, the animation at the same place in the board's list (board
// anim_index + the Kid's relative animation) and the frame at the same place in
// that animation. The board slot is the Kid's type -> category-1 type -> that
// type's slot (no test in the draw; the setup made sure).
//
// Control. Dead: unless in 5, animation 13 in state 5 (goal left alone).
// Alive: CreatureAIInfo - the head follows Lara whenever she is ahead - both
// mood calls (violent), CreatureTurn by the creature's own maximum_turn. The two
// later builds then play sound word 1 every frame the Kid is hit (ABC
// 0x1000f97a, Cleopatra 0x10013b9a); the 2019 build has no sound. States:
//     0 STOP    turn 0 AND the latch 0 (one dword write). Required -> it;
//               Targetable -> 1; else 2
//     2 SKATE   turn 0x2d8 AND the latch 0 (one dword write). A random <
//               0x200 -> 3; else Targetable: farther than 2560 and closer than
//               4096 and not ESCAPE -> 0, else 4
//     3 PUSH    a random < 0x400 -> 2
//     1 SHOOT, 4 SHOOT2  latch 0 and Targetable: both guns (the plugin's shot
//               helper: the joint's position, a dynamic light, ShotLara with the
//               head angle), word 1 (50) for SHOOT, word 2 (40) for SHOOT2,
//               each gun; fired_weapon 4; latch 1. The 2019 and ABC builds
//               mark the guns item_flags[0] = item_flags[1] = 1, Cleopatra's
//               item_flags[0] = 3 (the flash reader each build has). Then, shot
//               or not: ESCAPE or closer than 1024 -> required 2
// Then CreatureJoint(0, head), CreatureAnimation(angle, 0) - no tilt. The dying
// creature runs this tail too, with both 0. GetRandomControl is drawn only in
// SKATE and PUSH.
#define TOKYOSU_NPC_TYPE_SKATE_KID    0xa0
#define TOKYOSU_NPC_TYPE_SKATE_BOARD  0xa8
#define TSKID_STATE_STOP              0
#define TSKID_STATE_SHOOT             1
#define TSKID_STATE_SKATE             2
#define TSKID_STATE_PUSH              3
#define TSKID_STATE_SHOOT2            4        // shooting on the move
#define TSKID_STATE_DEATH             5
#define TSKID_DEATH_ANIM_REL          13
#define TSKID_TURN_SKATE              0x2d8    // 4 degrees a frame
#define TSKID_PUSH_CHANCE             0x200    // SKATE -> PUSH
#define TSKID_SKATE_CHANCE            0x400    // PUSH -> SKATE
#define TSKID_RANGE_STOP_MIN          0x640000 // 2560 squared
#define TSKID_RANGE_MAX               0x1000000 // 4096 squared
#define TSKID_RANGE_CLOSE             0x100000 // 1024 squared
#define TSKID_DEFAULT_DAMAGE_SHOOT    50       // word 1 (0x32)
#define TSKID_DEFAULT_DAMAGE_SHOOT2   40       // word 2 (0x28)
#define TSKID_DEFAULT_HP              125      // 0x7d
#define TSKID_RADIUS                  0xcc
#define TSKID_SHADOW                  0x80
#define TSKID_BITE_OFFSET             0x800b   // bite entries 11 and 12, two guns
// The control's own copies of bite entries 11 and 12 (static initialisers K
// 0x10019830 / 0x10019860 copy 0x1001b650 / 0x1001b660 to 0x1002ea84 /
// 0x1002ea94); the same values in the three builds.
static BITE_INFO tokyosu_kid_gun_a = { 0, 150, 34, 7 };
static BITE_INFO tokyosu_kid_gun_b = { 0, 150, 37, 4 };

// ---------------------------------------------------------------------------
// "Mister T" (family 0xb0, the DLL's own name), a gunman with one gun (log
// 864). Control K 0x100032d0, ABC 0x10003360, Cleopatra 0x10003450; setup K
// 0x100035f0, ABC 0x10003680, Cleopatra 0x10003770 - the three builds alike
// but for addresses and the later builds' record tables (read instruction by
// instruction; no hit sound in any of them, no sound word at all). No
// installed script declares it and no installed level carries the model.
//
// Setup: InitialiseCreature (a thunk), CreatureCollision, the
// DrawAnimatingItem thunk, shadow 0x80, bite offset 13 (one gun, the plugin's
// bite entry 13), hit points from the record else 200, radius 0x66, pivot 0,
// blood on a hit, a Y rotation on bone 0 (mesh 1, joint 0), the flag word of
// every creature. ObjectHelper mask4 4|8 and mask9 0x002 (the gun flash) in
// all three builds; no zone entry.
//
// Control. Dead: unless in 5, animation 14 in state 5 (goal left alone).
// Alive: CreatureAIInfo - the head follows Lara whenever she is ahead - both
// mood calls (violent), CreatureTurn by the creature's own maximum_turn. States:
//     1 STOP   turn 0. Required -> it; Targetable -> 4; BORED -> 2; else 3
//     2 WALK   turn 0x222. ESCAPE or not ahead -> 1, required 3; else
//              Targetable -> 1, required 4; else farther than 4096 -> 1,
//              required 3 (each pair one dword write)
//     3 RUN    turn 0x444, tilt = angle / 2. ESCAPE and not ahead: nothing;
//              else Targetable -> 1, required 4; else ahead and closer than
//              4096 -> 1, required 2
//     4 AIM    the latch (creature flags) 0. Required -> 1; Targetable -> 6;
//              else 1
//     6 SHOOT  latch 0: the distance halved, the plugin's shot helper (the
//              joint's position, a dynamic light, ShotLara with the head
//              angle), word 1 (150); fired_weapon 2, latch 1 - Targetable is
//              not asked, ShotLara decides. Then, shot or not: ESCAPE ->
//              required 3
// Then CreatureTilt(tilt), CreatureJoint(0, head), CreatureAnimation(angle, 0)
// - the tilt goes to CreatureTilt only. The dying creature runs this tail too,
// with all three 0. No GetRandomControl.
#define TOKYOSU_NPC_TYPE_MISTER_T     0xb0
#define TSMRT_STATE_STOP              1
#define TSMRT_STATE_WALK              2
#define TSMRT_STATE_RUN               3
#define TSMRT_STATE_AIM               4
#define TSMRT_STATE_DEATH             5
#define TSMRT_STATE_SHOOT             6
#define TSMRT_DEATH_ANIM_REL          14       // `add ax, 0xe`
#define TSMRT_TURN_WALK               0x222    // 3 degrees a frame
#define TSMRT_TURN_RUN                0x444    // 6 degrees a frame
#define TSMRT_RANGE_WALK              0x1000000 // 4096 squared
#define TSMRT_DEFAULT_DAMAGE          150      // word 1 (0x96)
#define TSMRT_DEFAULT_HP              200      // 0xc8
#define TSMRT_RADIUS                  0x66
#define TSMRT_SHADOW                  0x80
#define TSMRT_BITE_OFFSET             13       // bite entry 13, one gun
// The control's own copy of bite entry 13 (static initialiser K 0x10019620
// copies 0x1001b670 to 0x1002e9d4); the same values in the three builds.
static BITE_INFO tokyosu_mrt_gun = { -20, 440, 20, 9 };

// ---------------------------------------------------------------------------
// "Dual Gun (Boss)" (family 0x110, the DLL's own name), a gunman with a gun in
// each hand (log 865). Control K 0x10009930, ABC 0x10009ce0, Cleopatra
// 0x1000bcc0; setup K 0x10009fa0, ABC 0x1000a380, Cleopatra 0x1000c350; its
// own initialise K 0x10009f30, ABC 0x1000a310, Cleopatra 0x1000c2f0. Read
// instruction by instruction in the three builds: they differ in the word of
// gun B's single shot (**) and in how a shot marks its gun (*). No installed
// script declares it and no installed level carries a model with its graph.
//
// Setup: its own initialise (InitialiseCreature, then animation 3 in that
// animation's state, goal the same), CreatureCollision, the DrawAnimatingItem
// thunk, shadow 0x80, bite offset 0x8002 (two guns, the plugin's bite entries
// 2 and 3), hit points from the record else 150, radius 0x66, pivot 0, blood
// on a hit, a Y rotation on bones 0, 2, 6 and 10 (joints 0..3), the flag word
// of every creature. ObjectHelper mask4 4|8 and mask9 0x002 (the gun flash) in
// all three builds; no zone entry; no sound word.
//
// Control. Dead: unless in 11, animation 32 in state 11 (goal left alone).
// Alive: CreatureAIInfo, both mood calls (violent), CreatureTurn by the
// creature's own maximum_turn. Whenever Lara is ahead, joint 3 (the head)
// follows her in states 1..8, joint 1 in 5 / 7, joint 2 in 6 / 8 and joint 0
// in 9 / 10. States:
//     1, 2  STOP      turn 0. BORED and Lara dead -> 2; else Targetable:
//                     not farther than 3072 -> 9, else 3; else ESCAPE -> 4;
//                     ATTACK: not farther than 5120 and ahead -> 3, else 4;
//                     STALK -> 3; else (BORED) not ahead -> 3
//     3     WALK      turn 0x222. Targetable: closer than 3072 or Lara in
//                     another zone -> 1, else angle >= 0 -> 6, else 5. Else
//                     ESCAPE -> 4; ATTACK / STALK: farther than 5120 or not
//                     ahead -> 4; BORED: Lara dead -> 2, ahead -> 1
//     4     RUN       turn 0x222, tilt = angle / 4. Targetable: Lara in
//                     another zone -> 1, else angle >= 0 -> 6, else 5. Else
//                     not BORED: ahead and closer than 5120 -> 3; BORED: Lara
//                     alive -> 1, dead -> 2
//     5     AIM_A     latch 0. Targetable -> 7, else 3
//     6     AIM_B     latch 0. Targetable -> 8, else 3
//     7     SHOOT_A   latch 0: gun A (the plugin's shot helper: the joint's
//                     position, a dynamic light, ShotLara with extra rotation
//                     0), word 1 else 50; fired_weapon 2, latch 1 (*)
//     8     SHOOT_B   latch 0: gun B, word 1 else 50 in the 2019 build, word 3
//                     else 50 in the later two (**); fired_weapon 2, latch 1 (*)
//     9     AIM_BOTH  latch 0. Targetable -> 10, else 1
//    10     SHOOT_BOTH latch 0: gun A, then gun B, word 2 else 50 each;
//                     fired_weapon 4, latch 1 (*)
// (*) The 2019 and ABC builds: item_flags[0] / [1] = 1 / 0 (7), 0 / 1 (8 - its
//     dword write of fired_weapon also clears [0]), 1 / 1 (10). Cleopatra's:
//     item_flags[0] = 1 / 2 / 3, [1] untouched. The flash reader each build has
//     (NGTokyoSUGunFlashBite) reads its own form.
// No shot asks Targetable first (ShotLara decides) and 7 / 8 / 10 set no goal:
// the animation leads out. Then CreatureTilt(tilt), CreatureJoint(0..3),
// CreatureAnimation(angle, 0) - for the dying creature too, with all 0. No
// GetRandomControl, no required_anim_state.
#define TOKYOSU_NPC_TYPE_DUAL_GUN     0x110
#define TSDGUN_STATE_STOP             1
#define TSDGUN_STATE_STOP2            2        // the same code as 1
#define TSDGUN_STATE_WALK             3
#define TSDGUN_STATE_RUN              4
#define TSDGUN_STATE_AIM_A            5
#define TSDGUN_STATE_AIM_B            6
#define TSDGUN_STATE_SHOOT_A          7
#define TSDGUN_STATE_SHOOT_B          8
#define TSDGUN_STATE_AIM_BOTH         9
#define TSDGUN_STATE_SHOOT_BOTH       10
#define TSDGUN_STATE_DEATH            11
#define TSDGUN_START_ANIM_REL         3        // the initialise's `add ax, 3`
#define TSDGUN_DEATH_ANIM_REL         32       // `add cx, 0x20`
#define TSDGUN_TURN                   0x222    // 3 degrees a frame, walk and run
#define TSDGUN_RANGE_BOTH             0x900000 // 3072 squared
#define TSDGUN_RANGE_NEAR             0x1900000 // 5120 squared
#define TSDGUN_DEFAULT_DAMAGE         50       // each word (0x32)
#define TSDGUN_DEFAULT_HP             150      // 0x96
#define TSDGUN_RADIUS                 0x66
#define TSDGUN_SHADOW                 0x80
#define TSDGUN_BITE_OFFSET            0x8002   // bite entries 2 and 3, two guns
// The control's own copies of bite entries 2 and 3 (static initialisers K
// 0x10019740 / 0x10019770 copy 0x1001b5c0 / 0x1001b5d0 to 0x1002ea34 /
// 0x1002ea44); the same values in the three builds.
static BITE_INFO tokyosu_dgun_gun_a = { -2, 275, 23, 6 };
static BITE_INFO tokyosu_dgun_gun_b = { 2, 275, 23, 10 };

// ---------------------------------------------------------------------------
// "Rig Flamethrower" (customize NPC type family 0x128) and its projectile
// "Dragon Fire" (family 0x130) - the plugin's own names. Log 866. A gunman
// whose gun throws a short-lived flame; no installed script declares either
// type and no installed level has a model with this animation graph.
//
// Setup K 0x10013540 (ABC 0x10013f40, Cleopatra 0x10018560), for each of the
// eight variants: the type's category-1 record must name, as its projectile
// A, a type of the Dragon Fire family whose slot is set up (`cmp ecx, 0x130`,
// `cmp [record], 0` - the Skate Kid's test, log 863); otherwise the slot is
// not touched. Then: registration mask4 4|8, mask9 0 (no gun flash);
// InitialiseCreature as its initialise (a thunk); CreatureCollision; the
// shared draw thunk; shadow 0x80; hit points from the record else 20 (0x14);
// radius 0x66; pivot 0; blood on a hit; a Y rotation on bones 4 and 13
// (joint 0 the torso, joint 1 the head); the flag word of every creature (K /
// ABC through the save-bits helper, Cleopatra inline - the same bits). No
// zone entry, no sound word, no bite offset.
//
// Control K 0x100130f0 (ABC 0x10013af0, Cleopatra 0x10018110 - the same code
// in the three builds; Cleopatra reads the object number and the state with
// movsx, which changes nothing for a real slot or state). It first calls
// GetRandomControl and GetJointAbsPosition(gun) and uses neither result. Dead:
// unless in 7, animation 19 in state 7 (goal left alone). Alive:
// CreatureAIInfo, both mood calls (violent), CreatureTurn by the creature's
// own maximum_turn. States (dword writes in 1 and 2 set maximum_turn AND the
// creature's flags word):
//     1  STOP       turn 0, flags 0; head follows Lara when ahead. ESCAPE -> 3;
//                   Targetable: closer than 3072 or Lara in another zone -> 8,
//                   else 2; else BORED and ahead -> 4; else farther than 2048
//                   -> 3, else 2
//     2  WALK       turn 0x222, flags 0; head. ESCAPE -> 3; Targetable: closer
//                   than 3072 or another zone -> 1, else 9; else BORED and
//                   ahead -> 1; else farther than 2048 -> 3
//     3  RUN        turn 0x38e, tilt = angle / 2; head. ESCAPE: nothing;
//                   Targetable -> 2; BORED or STALK -> 2
//     4  WAIT       head. Targetable -> 5; not BORED -> 1; not ahead -> 1
//     5, 6 FLAME    torso follows Lara when ahead; one Dragon Fire every frame
//     7  DEATH      nothing
//     8, 10 AIM     flags 0. Only when ahead: torso, then Targetable -> 5 (8)
//                   or 11 (10), else 1
//     9  WALK_AIM   flags 0. Only when ahead: torso, Targetable -> 6, else 2
//    11  FLAME      unless the goal is 1: ESCAPE, farther than 3072 or not
//                   Targetable -> 1; then as 5 / 6
// No state sets goal 10 or changes the turn in 4..11: an animation leads in
// and the turn is the one the last 1 / 2 / 3 left. Then CreatureTilt(tilt),
// CreatureJoint(0, torso), CreatureJoint(1, head), CreatureAnimation(angle,
// 0) - for the dying creature too, with all 0.
//
// THE FLAME. States 5, 6 and 11 stash the item's object number (K
// 0x1002abd4) and call CreatureEffect(gun bite, generator K 0x10012fb0 - ABC
// 0x100139b0, Cleopatra 0x10017fc0, the same code): CreateEffect in the
// gun's room; position the gun's; x_rot 0, y_rot the creature's, z_rot 0;
// speed 200; fallspeed 20 (its life); the object = the slot of the firing
// type's projectile A; frame_number = a random one of that object's meshes
// (mesh_index + 2 * (GetRandomDraw() * nmeshes >> 15)); counter = that index
// << 10 | the slot; shade 0xe00; then the plugin's aim at Lara (K 0x10012840,
// the orbs' - three quarters up her bounds, a small random spread) and the
// camera facing below.
//
// Dragon Fire's setup K 0x1000baf0 (ABC: the same; Cleopatra 0x1000dec0
// installs the control only): the shared projectile control K 0x1000b250,
// mask4 0, mask9 1, and in the 2019 and ABC builds the orbs' flag bits. Its
// branch of that control (K 0x1000b3ad / 0x1000b71d; ABC 0x1000b6b0's and
// Cleopatra 0x1000d670's are the same) after the common step and floor test:
//   in flight, within 350 of Lara: Lara loses word 1 else 3, hit_status,
//     LaraBurn - and the flame flies on (it is not killed);
//   in flight, not near her: --fallspeed; below 0 (the 21st frame) ->
//     TriggerDynamic(x, y, z, 13, 255, 255, 255), sound word 1, KillEffect;
//   both in-flight ends then turn flag1 / flag2 to the camera (K 0x10012970:
//     phd_GetVectorAngles(camera.pos - camera.target), yaw into flag2,
//     pitch into flag1);
//   below the floor or above the ceiling: TriggerDynamic(x, y, z, 13, 255,
//     255, 255), KillEffect - no sound.
// It is drawn through Plugin_ObjectHelper's DrawEffect patch (mask9 1,
// NGTokyoSUDrawEffectFacesCamera): rotated by (flag2, flag1, z_rot), and the
// mesh is meshes[frame_number] whatever the object's mesh count.
#define TOKYOSU_NPC_TYPE_RIG_FLAMER   0x128
#define TSFLAMER_STATE_STOP           1
#define TSFLAMER_STATE_WALK           2
#define TSFLAMER_STATE_RUN            3
#define TSFLAMER_STATE_WAIT           4
#define TSFLAMER_STATE_FLAME          5
#define TSFLAMER_STATE_WALK_FLAME     6
#define TSFLAMER_STATE_DEATH          7
#define TSFLAMER_STATE_AIM            8
#define TSFLAMER_STATE_WALK_AIM       9
#define TSFLAMER_STATE_AIM2           10       // the same code as 8; leads to 11
#define TSFLAMER_STATE_FLAME2         11
#define TSFLAMER_DEATH_ANIM_REL       19       // `add ax, 0x13`
#define TSFLAMER_TURN_WALK            0x222
#define TSFLAMER_TURN_RUN             0x38e
#define TSFLAMER_RANGE_AIM            0x900000 // 3072 squared
#define TSFLAMER_RANGE_RUN            0x400000 // 2048 squared
#define TSFLAMER_DEFAULT_HP           20       // 0x14
#define TSFLAMER_RADIUS               0x66
#define TSFLAMER_SHADOW               0x80
#define TOKYOSU_NPC_TYPE_DRAGON_FIRE  0x130
#define TSDFIRE_SPEED                 200      // 0xc8
#define TSDFIRE_LIFE                  20       // fallspeed 0x14, counted down to -1
#define TSDFIRE_SHADE                 0xe00
#define TSDFIRE_NEAR_LARA             350      // 0x15e
#define TSDFIRE_DEFAULT_DAMAGE        3        // a frame
#define TSDFIRE_LIGHT_FALLOFF         13
// K 0x1001b040 (ABC 0x1001c040, Cleopatra 0x10020040), read in place.
static BITE_INFO tokyosu_flamer_gun = { 0, 308, 32, 9 };

// ---------------------------------------------------------------------------
// The "Knifethrower" (family 0x1a0) and its projectile the "Knife" (family
// 0x1a8) - the plugin's own names. Log 867. A man who throws knives from
// either hand or both; no installed script declares either type.
//
// Setup K 0x10007df0 (ABC 0x10008000, Cleopatra 0x10008080), for each of the
// eight variants: the type's category-1 record must name, as its projectile
// A, a type of the Knife family whose slot is set up (`cmp ecx, 0x1a8`,
// `cmp [record], 0` - the Rig Flamethrower's test); otherwise the slot is not
// touched. Then: registration mask4 4|8, mask9 0; InitialiseCreature (a
// thunk); CreatureCollision; the shared draw thunk; shadow 0x80; hit points
// from the record else 60 (0x3c); radius 0x66; pivot 0x32; blood on a hit; a
// Y rotation on bones 0 and 8 (`or [bones + bone_index*4 + 0 / 0x80], 8` -
// joint 0 the torso, joint 1 the head); the flag word of every creature.
//
// Control K 0x10007940 (ABC 0x10007b50, Cleopatra 0x10007be0 - the same code
// in the three builds, jump-table entries at the same offsets; Cleopatra reads
// the object number and the state with movsx). After CreatureActive it calls
// GetRandomControl and drops the result - the dying creature too. Dead: unless
// in 10, animation 23 in state 10 (goal left alone). Alive: CreatureAIInfo,
// both mood calls (violent), CreatureTurn by maximum_turn. States (word
// writes - the turn alone, flags only where named):
//     1  STOP     turn 0; head follows Lara when ahead. ESCAPE -> 3;
//                 Targetable -> 8; BORED: not ahead or farther than 6144 -> 2
//                 (else nothing); otherwise ahead and closer than 4096 -> 2,
//                 else 3
//     2  WALK     turn 0x222; head. ESCAPE -> 3; Targetable: closer than 2560
//                 or Lara in another zone -> 1, else GetRandomControl() <
//                 0x4000 -> 4, else 6; not: BORED -> 1 if ahead and closer
//                 than 6144; otherwise -> 3 if not ahead or farther than 4096
//     3  RUN      tilt = angle >> 2 (`sar` - toward minus infinity); turn
//                 0x444; head. ESCAPE: nothing; Targetable -> 2; BORED -> 1 if
//                 ahead and closer than 6144, else 2; otherwise -> 2 if ahead
//                 and closer than 4096
//     4, 6, 8 AIM flags 0; torso follows Lara when ahead; Targetable -> 5 / 7
//                 / 9, else 2 / 2 / 1
//     5, 7, 9 THROW torso when ahead. Once (flags 0 -> 1): stash the object
//                 number (K 0x1002ab90) and CreatureEffect(left hand {0, 0, 0,
//                 mesh 5}) in 5, (right hand {0, 0, 0, mesh 8}) in 7, both in
//                 9 (left first), generator K 0x10007880
//    10  DEATH    no case
// No state changes the turn in 4..9. Then CreatureTilt(tilt), CreatureJoint(0,
// torso), CreatureJoint(1, head), CreatureAnimation(angle, 0) - for the dying
// creature too, with all 0.
//
// THE KNIFE. Generator K 0x10007880 (ABC 0x10007a90, Cleopatra 0x10007b20 -
// the same; Cleopatra also returns the effect number, which no caller reads):
// CreateEffect in the hand's room (none free: no knife); position the hand's;
// x_rot 0, y_rot the creature's, z_rot 0; speed 150 (0x96); frame_number 0;
// the object = the slot of the firing type's projectile A; shade 0xe00; then
// the plugin's aim at Lara (K 0x10012840, the orbs'). fallspeed, counter and
// the flags are not written. Knife setup K 0x1000bb90 (ABC 0x1000c000,
// Cleopatra 0x1000df10 installs the control only): the shared projectile
// control, mask4 0, mask9 0 (stock DrawEffect, the object's first mesh), and
// in the 2019 and ABC builds the orbs' flag bits. In that control it takes the
// 0x90 orb's branches (K 0x1000b498 / 0x1000b70f; ABC and Cleopatra the same)
// with two differences: within 200 of Lara the default damage is 50 (`setne
// cl / dec / and -20 / add 50` - the 0x90 orb's 30), and in flight away from
// her it spins: z_rot += 0x1554 (K 0x1000b6ee). Within 200: Lara loses word 1
// else 50, hit_status, sound word 2, DoBloodSplat, KillEffect. Below the
// floor or above the ceiling: the ricochet sparks towards Lara, sound word 1,
// KillEffect.
#define TOKYOSU_NPC_TYPE_KNIFETHROWER 0x1a0
#define TSKNIFER_STATE_STOP           1
#define TSKNIFER_STATE_WALK           2
#define TSKNIFER_STATE_RUN            3
#define TSKNIFER_STATE_AIM1           4
#define TSKNIFER_STATE_THROW1         5        // the left hand
#define TSKNIFER_STATE_AIM2           6
#define TSKNIFER_STATE_THROW2         7        // the right hand
#define TSKNIFER_STATE_AIM3           8
#define TSKNIFER_STATE_THROW3         9        // both
#define TSKNIFER_STATE_DEATH          10
#define TSKNIFER_DEATH_ANIM_REL       23       // `add ax, 0x17`
#define TSKNIFER_TURN_WALK            0x222
#define TSKNIFER_TURN_RUN             0x444
#define TSKNIFER_RANGE_NEAR           0x640000  // 2560 squared
#define TSKNIFER_RANGE_MID            0x1000000 // 4096 squared
#define TSKNIFER_RANGE_FAR            0x2400000 // 6144 squared
#define TSKNIFER_DEFAULT_HP           60       // 0x3c
#define TSKNIFER_RADIUS               0x66
#define TSKNIFER_PIVOT                0x32
#define TSKNIFER_SHADOW               0x80
#define TOKYOSU_NPC_TYPE_KNIFE        0x1a8
#define TSKNIFE_SPEED                 150      // 0x96
#define TSKNIFE_SHADE                 0xe00
#define TSKNIFE_DEFAULT_DAMAGE        50
#define TSKNIFE_SPIN                  0x1554   // z_rot a frame in flight
// K 0x1001b140 / 0x1001b150 (ABC 0x1001c140 / 0x1001c150, Cleopatra
// 0x10020170 / 0x10020180), read in place.
static BITE_INFO tokyosu_knifer_left  = { 0, 0, 0, 5 };
static BITE_INFO tokyosu_knifer_right = { 0, 0, 0, 8 };

// "Winston" (family 0x1c0, the plugin's own name) - log 868. A figure that
// walks after Lara and stops in front of her; it cannot be hurt and attacks
// no one. No installed script declares it.
//
// Setup K 0x10012e70 (ABC 0x10013870, Cleopatra 0x10017e80 - the same code;
// the later builds' records are 14 bytes), for each of the eight variants:
// registration mask4 4|8, mask9 0; the exe's own InitialiseCreature
// (0x43f330, not the plugin's thunk); ObjectCollision (0x446d60, not
// CreatureCollision); the shared draw thunk; shadow 0x40; the record's hit
// points kept in the plugin's own record only - the object gets -16384
// (0xc000, the engine's "do not target") whatever the script says; radius
// 0x66; pivot 0; no blood on a hit (HitEffect 0); no bone flags; the flag
// word of every creature.
//
// Control K 0x10012bc0 (ABC 0x100135c0, Cleopatra 0x10017bd0 - the same code;
// Cleopatra reads the object number with movsx). After CreatureActive: sound
// words 1..4 of the slot's type (-1 = none), CreatureAIInfo, both mood calls
// (violent), CreatureTurn by maximum_turn, then every frame poisoned = 0
// (`and [item+0x15ea], ~0x100`) and hit points = -16384. No death branch.
//     state 1  maximum_turn 0; when Lara is farther than 1536 (0x240000
//              squared) or not ahead, and the goal is not already 2: goal 2
//              and sound word 2
//     else     maximum_turn 0xb6 (1 degree); within 1536: ahead -> goal 1 and
//              flags bit 1 off; not ahead and bit 1 off -> sound words 1 and
//              4, bit 1 on. Farther: nothing (bit 1 stays)
// Then: touch_bits set and bit 2 off -> sound words 3 and 4, bit 2 on;
// touch_bits clear -> bit 2 off. GetRandomDraw() < 0x100 (1 in 128) -> sound
// word 4 - the DRAW generator (0x48eb70), not the control one. Last,
// CreatureAnimation(angle, 0): no tilt, no joints. The maximum_turn a state
// sets is the one the NEXT frame turns by. Every sound is SoundEffect(word,
// &item->pos, 0).
//
// Hit points of -16384 make every service that asks "is it dead?" say yes:
// the ObjectHelper shadow service (mask4 4|8) draws his shadow under the
// centre of his frame's bounds, as for a corpse, all the time.
#define TOKYOSU_NPC_TYPE_WINSTON      0x1c0
#define TSWINSTON_STATE_STOP          1
#define TSWINSTON_STATE_WALK          2
#define TSWINSTON_RANGE               0x240000 // 1536 squared
#define TSWINSTON_TURN_WALK           0xb6     // 1 degree a frame
#define TSWINSTON_HIT_POINTS          (-16384) // 0xc000, every frame
#define TSWINSTON_RADIUS              0x66
#define TSWINSTON_SHADOW              0x40
#define TSWINSTON_RANDOM_SOUND        0x100    // of GetRandomDraw()'s 0..0x7fff

// The two Morey Eels (families 0x1b0 "Morey Eel Black" and 0x1b8 "Morey Eel
// Yellow", the plugin's own names) - log 869. TR2's two morays: an eel that
// waits in its hole and lunges out at Lara when she comes in front of it, and
// bites her when its mouth touches her. Neither one is a creature (no AI slot,
// no route search, no target for Lara's auto-aim); no installed script
// declares either.
//
// Setup K 0x1000c7e0 / 0x1000c910 (ABC 0x1000ce10 / 0x1000cf50, Cleopatra
// 0x1000ed90 / 0x1000eed0 - the same code; the later builds' records are 14
// bytes), for each of the eight variants: registration mask4 0, mask9 0 (no
// zone, no shadow service), which clears every routine but the draw and every
// flag bit but `loaded` (K 0x100052a8..0x10005385; Cleopatra's also the
// explodable mesh bits, 0x10005678); then CreatureCollision (0x446be0), the
// control, the DrawAnimatingItem thunk, shadow 0, hit points from the slot
// record else 20 (black) / 5 (yellow), radius 0, pivot 0, water_creature,
// blood on a hit (HitEffect 1), save position / hit points / flags /
// animation, no meshes. NOT intelligent and no initialise: an eel is
// visible before it is triggered, carries no pickups, and InitialiseItem
// leaves item->data alone.
//
// Control black K 0x1000c3a0 (ABC 0x1000c9b0, Cleopatra 0x1000e8f0), yellow
// K 0x1000c5a0 (ABC 0x1000cbc0, Cleopatra 0x1000eb20). item_flags[3] is how
// far the eel has come out of its hole along its facing: it is taken off the
// position first and put back last (z by cos, x by sin, `(n * 4 * tbl) >>
// 14`), and nothing else moves the item but AnimateItem (no room update).
//     dead (hp <= 0)  the head slides on out, 102 a frame up to 0xe00 (black) /
//                     0x600 (yellow); once, state 3 and the object's
//                     animation 2 (black) / 3 (yellow) from its first frame
//     alive           dx, dz to Lara; angle = phd_atan(dz, dx); distance =
//                     phd_sqrt(dx*dx + dz*dz) - Cleopatra's build gives
//                     0x7fffffff instead when |dx| or |dz| is above the
//                     eel's range (an overflow guard the earlier two lack)
//     state 1 (out)   come out 102 while that leaves her more than 0xa00
//                     (black) / 0x200 (yellow) in front of the head;
//                     YELLOW only: turn half a degree (0x5b) towards her;
//                     then, with no required state and mesh 7 or 8 touching
//                     her (touch_bits & 0x180): her hit_status, her hit
//                     points less the slot record's first damage word (-1 =
//                     500 black / 50 yellow), CreatureEffect(bite, DoBloodSplat)
//                     and required state 2
//     state 2 (in)    go back in 102 while out; within 0x1800 (black) / 0x800
//                     (yellow) and within 10 degrees (0x71c) of the facing -
//                     the black eel's own, the yellow's snapped to the
//                     nearest quarter turn, (y_rot + 0x2000) & 0xc000 - goal 1
// Last, AnimateItem. Nothing sets the goal back to 2: the level's animations
// take the eel back in.
//
// AN ERROR OF THE PLUGIN, corrected here (log 869): the yellow eel's turn
// compares the two ABSOLUTE angles as signed 16-bit numbers (`cmp dx, cx /
// jge`, `cmp dx, ax / jle`) instead of the difference between them. Where the
// two lie either side of due south (+-0x8000) the eel turns the wrong way -
// away from Lara - and keeps turning until it has swung nearly all the way
// round. A yellow eel placed facing south (one of the four facings the editor
// gives) does it whenever Lara comes at it from one side of its axis. The
// port turns by the difference, which is the same everywhere else.
// T4P_DEBUG_TOKYOSU_EEL_DLL_TURN=1 turns the plugin's way, for an A/B.
#define TOKYOSU_NPC_TYPE_EEL_BLACK    0x1b0
#define TOKYOSU_NPC_TYPE_EEL_YELLOW   0x1b8
#define TOKYOSU_NPC_TYPE_MONSTER_BIRD 0x168 // log 871 - its section follows the eels' control
#define TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN 0x178 // log 872 - its section follows the Monster Bird's
#define TOKYOSU_NPC_TYPE_SPEAR_STATUE   0x180 // log 872 - the guardian's stone meshes
#define TOKYOSU_NPC_TYPE_SWORD_GUARDIAN 0x188 // log 873 - its section follows the Spear Guardian's
#define TOKYOSU_NPC_TYPE_SWORD_STATUE   0x190 // log 873 - the guardian's stone meshes
#define TOKYOSU_NPC_TYPE_SPARKLES       0x198 // log 873 - the trail the Sword Guardian leaves in flight
#define TOKYOSU_NPC_TYPE_LIZARD         0x1c8 // log 874 - Cleopatra's build only; its section follows the Sword Guardian's
#define TOKYOSU_NPC_TYPE_GAS            0x1d0 // log 874 - the Lizard's breath, Cleopatra's build only
// The guard control 0x100117e0 (log 875; Cleopatra's build only) - five types
// share it and test two of them by family. All five are set up (the Swat, the
// Swat Plus, the Blue Guard, the Mafia and the Scientist: logs 875..879). The
// sixth human type, Mafia 2 (log 881), has a control of its own and the Blue
// Guard's setup otherwise.
#define TOKYOSU_NPC_TYPE_SWAT           0x1d8 // log 875; its section follows the Lizard's
#define TOKYOSU_NPC_TYPE_SWAT_PLUS      0x1e0 // log 876 - the Swat's setup and control; no test of its own
#define TOKYOSU_NPC_TYPE_BLUE_GUARD     0x1e8 // log 877 - the control's single-fire type; its own zone entry and climbs
#define TOKYOSU_NPC_TYPE_MAFIA          0x1f0 // log 878 - the Swat's setup and control; no test of its own
#define TOKYOSU_NPC_TYPE_SCIENTIST      0x1f8 // log 879 - the control's unarmed type; no gun-flash bit, no bite_offset
#define TOKYOSU_NPC_TYPE_MAFIA2         0x200 // log 881 - NOT the guard control: its own initialise and control, two guns
#define TSEEL_STATE_OUT               1
#define TSEEL_STATE_IN                2
#define TSEEL_STATE_DEATH             3
#define TSEEL_MOVE                    0x66     // in and out, a frame
#define TSEEL_ANGLE                   0x71c    // 10 degrees
#define TSEEL_TOUCH_BITS              0x180    // meshes 7 and 8
#define TSEEL_FAR                     0x7fffffff // Cleopatra's build, beyond the range on either axis
#define TSEELY_TURN                   0x5b     // half a degree a frame
// K 0x1001b100 (ABC 0x1001c100, Cleopatra 0x10020100), read in place - both eels.
static BITE_INFO tokyosu_eel_bite = { 7, 157, 333, 7 };
struct NGTokyoSUEelKind {
	const char *name;
	uint16_t type;
	int32_t range;         // she must be this near to bring it out (and, late build, on each axis)
	int32_t length;        // it stops coming out this far short of her
	int32_t slide;         // dead: how far the head slides out
	int16_t death_anim;    // relative to the object's first
	int16_t default_hp;
	int16_t default_damage;
	bool turns;            // the yellow one follows her while out
};
static const NGTokyoSUEelKind tokyosu_eel_black  = { "black eel", TOKYOSU_NPC_TYPE_EEL_BLACK, 0x1800, 0xa00, 0xe00, 2, 20, 500, false };
static const NGTokyoSUEelKind tokyosu_eel_yellow = { "yellow eel", TOKYOSU_NPC_TYPE_EEL_YELLOW, 0x800, 0x200, 0x600, 3, 5, 50, true };

void NGTokyoSURegisterNPCSlot(int32_t level, int32_t slot, int32_t npc_type,
                              int32_t hit_points, const int32_t damage[TOKYOSU_DAMAGE_WORDS]) {
	if (slot < 0 || slot >= NUMBER_OBJECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: NPC slot declaration out of range (slot %d)", slot);
		return;
	}
	// T4P_DEBUG_TOKYOSU_RESLOT="<slot>:<slot>" (log 847): a declaration of the
	// first slot is taken as naming the second - to run a script's own record
	// on a slot the level has a model in (Monkey King declares its bat on 427,
	// which none of its levels has; slot 90, TR4's BAT, has bats). The second
	// slot's own control is replaced for the run. Several pairs are separated
	// by commas (log 849); the first one naming this slot applies. A suffix
	// "@<level>" (log 862) also moves the record to that script level - to run
	// a record on a level that declares none (ABC's first level has TR4's own
	// dog model and no TokyoSU record).
	if (const char *reslot = T4P_GETENV("T4P_DEBUG_TOKYOSU_RESLOT")) {
		for (const char *p = reslot; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) {
			char *end = NULL;
			const long from = strtol(p, &end, 0);
			if (!end || *end != ':' || from != slot) {
				continue;
			}
			const long to = strtol(end + 1, &end, 0);
			if (to > 0 && to < NUMBER_OBJECTS) {
				const long new_level = (end && *end == '@') ? strtol(end + 1, NULL, 0) : level;
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_RESLOT: level %d type %#x slot %d taken as slot %ld on level %ld\n",
				        level, npc_type, slot, to, new_level);
				slot = (int32_t)to;
				level = (int32_t)new_level;
			}
			break;
		}
	}
	// Idempotent: the gameflow can be parsed more than once.
	NGTokyoSUSlotDecl *decl = NULL;
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		if (ng_tokyosu_slot_decl[i].level == level && ng_tokyosu_slot_decl[i].slot == slot) {
			decl = &ng_tokyosu_slot_decl[i];
			break;
		}
	}
	if (!decl) {
		decl = &ng_tokyosu_slot_decl.Add();
	}
	// T4P_DEBUG_TOKYOSU_RETYPE="<type>:<type>" (log 845): a declaration of the
	// first type is taken as the second - to run a type no installed level
	// declares on another type's slot (Monkey King's lion 0x40 as the puma
	// 0x98). The slot keeps its own model and animations. A third field
	// ":defaults" (log 847) also drops the record's hit points and damage
	// words - they are the OTHER type's numbers - so the new type runs on its
	// own defaults (Monkey King's yeti record would have the bat bite for 150).
	// Several pairs are separated by commas (log 849), each with its own
	// ":defaults"; the first one naming this type applies.
	bool retype_defaults = false;
	if (const char *retype = T4P_GETENV("T4P_DEBUG_TOKYOSU_RETYPE")) {
		for (const char *p = retype; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) {
			char *end = NULL;
			const long from = strtol(p, &end, 0);
			if (!end || *end != ':' || from != npc_type) {
				continue;
			}
			char *end2 = NULL;
			const long to = strtol(end + 1, &end2, 0);
			retype_defaults = end2 && strncmp(end2, ":defaults", 9) == 0 && (end2[9] == '\0' || end2[9] == ',');
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_RETYPE: level %d slot %d type %#x taken as %#lx%s\n", level, slot,
			        npc_type, to, retype_defaults ? ", the record's numbers dropped" : "");
			npc_type = (int32_t)to;
			break;
		}
	}
	// T4P_DEBUG_TOKYOSU_LINK="<type>:<type>[/<type>]" (log 849): a customize
	// category-1 record "<type> pairs with <type>" for the level of the
	// declaration that names the first type - the crocodile's alligator, which
	// no installed level declares. Applied after RETYPE, so it names the types
	// as retyped. A second type after '/' (log 873) is the record's second
	// word - the Sword Guardian's Sparkles.
	if (const char *link = T4P_GETENV("T4P_DEBUG_TOKYOSU_LINK")) {
		char *end = NULL;
		const long a = strtol(link, &end, 0);
		if (end && *end == ':' && a == npc_type) {
			char *end_b = NULL;
			const long b = strtol(end + 1, &end_b, 0);
			const long c = (end_b && *end_b == '/') ? strtol(end_b + 1, NULL, 0) : -1;
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_LINK: level %d type %#x paired with type %#lx, second %#lx\n", level,
			        npc_type, b, c);
			NGTokyoSURegisterNPCProjectiles(level, npc_type, (int32_t)b, (int32_t)c);
		}
	}
	decl->level = (int16_t)level;
	decl->slot = (int16_t)slot;
	decl->npc_type = (uint16_t)npc_type;
	decl->hit_points = retype_defaults ? -1 : (int16_t)hit_points;
	for (int32_t w = 0; w < TOKYOSU_DAMAGE_WORDS; w++) {
		decl->damage[w] = retype_defaults ? -1 : (int16_t)damage[w];
	}
	// T4P_DEBUG_TOKYOSU_WORDS="<type>:<w1>/<w2>/..." (log 859): the record's
	// damage words for that type (as retyped), from word 1 on - no installed
	// record has numbers where a type reads several (every ABC record is
	// IGNORE there). Words not given stay as they are.
	if (const char *words = T4P_GETENV("T4P_DEBUG_TOKYOSU_WORDS")) {
		char *end = NULL;
		const long t = strtol(words, &end, 0);
		if (end && *end == ':' && t == npc_type) {
			const char *p = end + 1;
			for (int32_t w = 0; w < TOKYOSU_DAMAGE_WORDS && p && *p; w++) {
				decl->damage[w] = (int16_t)strtol(p, &end, 0);
				p = (end && *end == '/') ? end + 1 : NULL;
			}
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_WORDS: level %d type %#x words 1..%d now %d %d %d %d %d %d\n", level,
			        npc_type, TOKYOSU_DAMAGE_WORDS, decl->damage[0], decl->damage[1], decl->damage[2],
			        decl->damage[3], decl->damage[4], decl->damage[5]);
		}
	}
	// T4P_DEBUG_TOKYOSU_SOUNDS="<type>:<w1>/<w2>/..." (log 868): a sound record
	// for that type (as retyped) on this record's level, words from 1 on; word
	// 0 and the words not given are -1 (none). No installed script gives a
	// sound record to a type that reads several.
	if (const char *sounds = T4P_GETENV("T4P_DEBUG_TOKYOSU_SOUNDS")) {
		char *end = NULL;
		const long t = strtol(sounds, &end, 0);
		if (end && *end == ':' && t == npc_type) {
			int16_t snd[8]; // TOKYOSU_SOUND_WORDS, defined below
			for (int32_t w = 0; w < 8; w++) {
				snd[w] = -1;
			}
			const char *p = end + 1;
			for (int32_t w = 1; w < 8 && p && *p; w++) {
				snd[w] = (int16_t)strtol(p, &end, 0);
				p = (end && *end == '/') ? end + 1 : NULL;
			}
			NGTokyoSURegisterNPCSounds(level, npc_type, snd);
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_SOUNDS: level %d type %#x sound words 0..7 now %d %d %d %d %d %d %d %d\n",
			        level, npc_type, snd[0], snd[1], snd[2], snd[3], snd[4], snd[5], snd[6], snd[7]);
		}
	}
	// T4P_DEBUG_TOKYOSU_SPRITE="<type>:<w1>/<w2>" (log 874): a category-10
	// record for that type (as retyped) on this record's level - the Lizard's
	// gas puff sprite (slot / sprite number). No installed script has one.
	if (const char *sprite = T4P_GETENV("T4P_DEBUG_TOKYOSU_SPRITE")) {
		char *end = NULL;
		const long t = strtol(sprite, &end, 0);
		if (end && *end == ':' && t == npc_type) {
			int16_t w[2] = { -1, -1 };
			w[0] = (int16_t)strtol(end + 1, &end, 0);
			if (end && *end == '/') {
				w[1] = (int16_t)strtol(end + 1, NULL, 0);
			}
			NGTokyoSURegisterNPCSprite(level, npc_type, w, 2);
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_SPRITE: level %d type %#x category-10 words %d %d\n", level, npc_type,
			        w[0], w[1]);
		}
	}
	// T4P_DEBUG_TOKYOSU_HEAD="<type>:<w>" and T4P_DEBUG_TOKYOSU_MESHES=
	// "<type>:<mesh>/<slot>/<mesh2>[/<mesh>/<slot>/<mesh2>...]" (log 875): a
	// category-8 / category-9 record for that type (as retyped) on this record's
	// level. No installed script has one.
	if (const char *head = T4P_GETENV("T4P_DEBUG_TOKYOSU_HEAD")) {
		char *end = NULL;
		const long t = strtol(head, &end, 0);
		if (end && *end == ':' && t == npc_type) {
			const int16_t w = (int16_t)strtol(end + 1, NULL, 0);
			NGTokyoSURegisterNPCHead(level, npc_type, &w, 1);
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_HEAD: level %d type %#x category-8 word %d\n", level, npc_type, w);
		}
	}
	if (const char *mesh = T4P_GETENV("T4P_DEBUG_TOKYOSU_MESHES")) {
		char *end = NULL;
		const long t = strtol(mesh, &end, 0);
		if (end && *end == ':' && t == npc_type) {
			int16_t w[30];
			int32_t n = 0;
			const char *p = end + 1;
			while (n < 30 && *p) {
				w[n++] = (int16_t)strtol(p, &end, 0);
				if (!end || *end != '/') {
					break;
				}
				p = end + 1;
			}
			NGTokyoSURegisterNPCMeshes(level, npc_type, w, n);
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_MESHES: level %d type %#x category-9 words %d\n", level, npc_type, n);
		}
	}

	// The record as the script wrote it (-1 = IGNORE, the type's own default).
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: declared level %d slot %d type %#x hp %d damage %d %d %d %d %d %d\n",
		        level, slot, npc_type, hit_points, damage[0], damage[1], damage[2], damage[3], damage[4], damage[5]);
	}
}

// Customize category 1: "this NPC type's projectiles are those NPC types".
// The DLL's own parser (0x10001d49) writes the pair into the tables the fire
// code reads at 0x1000d0fe / 0x1000d1be, so the projectile OBJECT is only
// known once both records have been seen. A missing second type is IGNORE
// (-1), exactly as the parser stores it.
struct NGTokyoSUProjectileLink {
	int16_t level;
	uint16_t npc_type;
	int16_t projectile_type[2];
};
static NGScriptTable<NGTokyoSUProjectileLink> ng_tokyosu_projectile_link;

void NGTokyoSURegisterNPCProjectiles(int32_t level, int32_t npc_type, int32_t proj_a, int32_t proj_b) {
	NGTokyoSUProjectileLink *link = NULL;
	for (int32_t i = 0; i < ng_tokyosu_projectile_link.Count(); i++) {
		if (ng_tokyosu_projectile_link[i].level == level &&
		    ng_tokyosu_projectile_link[i].npc_type == (uint16_t)npc_type) {
			link = &ng_tokyosu_projectile_link[i];
			break;
		}
	}
	if (!link) {
		link = &ng_tokyosu_projectile_link.Add();
	}
	link->level = (int16_t)level;
	link->npc_type = (uint16_t)npc_type;
	link->projectile_type[0] = (int16_t)proj_a;
	link->projectile_type[1] = (int16_t)proj_b;
}

// A type number is FAMILY + VARIANT: the plugin's types come in blocks of
// eight, and every setup loops over its block ("for v in 0..7: type = base +
// v"; e.g. the Warrior's at Cleopatra-build 0x10010000, the boss's `add eax,
// 0xc8` inside a count of 8). The eight variants are the SAME creature - one
// setup, one control - and exist so a level can give the creature to several
// slots, each with its own record of hit points, damage, projectiles and extra
// words. Kitten level 5 has cowboys 0xb8 and 0xb9; Cleopatra's Tomb has the
// harpy as 0x89 (log 734). So a slot's record is looked up by family.
#define TOKYOSU_FAMILY(type) ((type) & ~7)

// The declaration record for (slot, type family) on the current level, or NULL.
static const NGTokyoSUSlotDecl *NGTokyoSUFindDecl(int32_t slot, uint16_t npc_type) {
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->slot == slot && TOKYOSU_FAMILY(d->npc_type) == TOKYOSU_FAMILY(npc_type) &&
		    (d->level == 0 || d->level == gfCurrentLevel)) {
			return d;
		}
	}
	return NULL;
}

// A type's declared hit points / damage word, or the fallback when the script
// leaves the word IGNORE (or declares nothing for the slot).
static int16_t NGTokyoSUDeclaredHitPoints(int32_t slot, uint16_t npc_type, int16_t fallback) {
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(slot, npc_type);
	return (decl && decl->hit_points >= 0) ? decl->hit_points : fallback;
}

static int16_t NGTokyoSUDeclaredDamage(int32_t slot, uint16_t npc_type, int32_t word, int16_t fallback) {
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(slot, npc_type);
	return (decl && word >= 0 && word < TOKYOSU_DAMAGE_WORDS && decl->damage[word] >= 0) ? decl->damage[word] : fallback;
}

// The declaration record for an NPC TYPE on the current level, whatever slot
// it was given. The projectile chain needs this direction of lookup (type ->
// slot); the melee code above only ever needs slot -> record.
static const NGTokyoSUSlotDecl *NGTokyoSUFindDeclByType(int32_t npc_type) {
	if (npc_type < 0) {
		return NULL;
	}
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->npc_type == (uint16_t)npc_type && (d->level == 0 || d->level == gfCurrentLevel)) {
			return d;
		}
	}
	return NULL;
}

// Which NPC type serves as `which` (0 or 1) projectile of `npc_type`, or -1.
static int32_t NGTokyoSUProjectileTypeFor(uint16_t npc_type, int32_t which) {
	for (int32_t i = 0; i < ng_tokyosu_projectile_link.Count(); i++) {
		const NGTokyoSUProjectileLink *l = &ng_tokyosu_projectile_link[i];
		if (l->npc_type == npc_type && (l->level == 0 || l->level == gfCurrentLevel)) {
			return l->projectile_type[which];
		}
	}
	return -1;
}

// Customize category 7: an NPC type's EXTRA WORDS - (npc_type, w0, w1, ...).
// Mostly sounds, which is why the code calls it the sound table; word 0 is not.
//
// THREE BUILDS of the plugin ship with the installed games, and the record is
// the same in all of them apart from its length:
//   Kitten / Monkey King (117760 bytes)  parser 0x10001ef5, table 0x1001bdc8,
//       FIVE words, ten bytes per type, 0x1c8 types (jump table 0x10001fac:
//       entries 1 and 2 are the known projectile and slot parsers, which
//       anchors base and stride)
//   ABC (120320 bytes)                   parser 0x10001f0d, table 0x1001cdc8,
//       EIGHT words, sixteen bytes per type
//   Cleopatra's Tomb (139264 bytes)      parser 0x10001f38, table 0x10031e98,
//       EIGHT words, 0x208 types (and Customize 8, 9, 10 exist there - unused
//       by its script, not decoded)
// The table is filled with 0xffff beforehand, so a type with no record, or a
// record cut short, has IGNORE in the missing words.
//
// Every reader does slot -> type (0x1001cf98 in Kitten's build) -> word. What
// each word means is PER TYPE; for the types this port implements (the same
// in all three builds - `tools/dll_table_readers.py` lists every reader, log 732):
//   centaur 0x78   w1  death sound, before the burst          (K 0x10004cb5)
//   harpy 0x88     w1  death sound, before the burst          (K 0x1000d319)
//   bear 0x0       w1  played every frame it is HIT           (K 0x10003ff5)
//   boss 0xc8      w0  LARA'S ANIMATION for the grab kill - CreatureKill's
//                      fourth argument                        (A 0x100026ff)
//                  w1  death sound, before the burst          (A 0x10002724)
//                  w2  played every frame it is HIT           (A 0x10002747)
//   projectiles    w1  hits floor, wall or ceiling            (K 0x1000b7d7,
//                      0x1000b8dc); w2 hits Lara (K 0x1000b577, 0x1000b678)
//   giant rat 0x68 w1  played every frame it is HIT, land form - in the ABC /
//                      Cleopatra builds only (A 0x1000effd); the build Kitten
//                      ships does not read it. Wired behind a build test.
//   wolf 0x10      w1  played every frame it is HIT, all three builds
//                      (K 0x1001461b, A 0x10015096) - ported in log 850
//
// FOR THE TYPES NOT PORTED - decoded so the word comes with the type (K = the
// 2019 build, A = ABC's; no installed script gives any of them a record):
//   T-Rex 0x20 / 0xe8 (PORTED in log 858)  w0  Lara's kill animation:
//                            CreatureKill(item, 0xb, 8, w0)       (K 0x100121b1)
//   Lion 0x40, Lioness 0x48 (PORTED in log 776), Puma 0x98 (PORTED in log 845)
//                        w1  later builds only, every frame the cat is hit -
//                            not for the puma (A 0x100087fd .. 0x10008846)
//                            - not read by the 2019 build, the only one an
//                            installed game with these types ships
//   Skate Kid 0xa0 (PORTED in log 863)  w1  every frame it is hit, later
//                            builds                       (A 0x1000f97a)
//   Goon Stick 0x108 (PORTED in log 861)  w1, w2  a punch lands on Lara (w2
//                            the close punch, w1 the other two in the 2019
//                            build); w3 the far punch in the later builds
//                            (this said "a fourth" until then)
//                                             (K 0x1000ad2c, 0x1000acae; A 0x1000b256)
//   Monk 0x158 (PORTED in log 856)  w1..w5  the SOUND of a strike that lands
//                            (strikes 4, 5, 6, 7, 10), later builds; the 2019
//                            build plays w1 for all five (K 0x1000c198; A
//                            0x1000c6e0). The damage is the slot record's, not
//                            these words (this line said "damage default 5"
//                            until then)
//   Yeti 0x160 (PORTED)  w0  Lara's kill animation: CreatureKill(item, 0x24,
//                            0xe, w0) once its hit leaves her dead (K 0x10015177)
//   Spear Guardian 0x178 (PORTED in log 872) w0  Lara's kill animation: CreatureKill(item, 0x31,
//                            0x13, w0) (K 0x1001011e); w2 when it has finished
//                            crumbling (mesh bits shifted out, K 0x1000fbd0);
//                            w1 a spear thrust lands on Lara (helper K 0x1000f9a0;
//                            w3..w7 more thrusts, later builds, A 0x10010010)
//   Sword Guardian 0x188 (PORTED in log 873) w2  finished crumbling (K
//                            0x10011169); w1 every frame of flight, in its
//                            sparkle trail (K 0x10010f20 - "its attack
//                            helper", this line said until log 873; its
//                            slashes play no sound)
//   Spider 0xd0 (PORTED in log 859)  w1  after it bursts and is removed
//                                             (K 0x10010853)
//   Winston 0x1c0 (PORTED in log 868)  w1..w4  all three builds: w2 when he
//                            starts to walk; w1 + w4 once Lara is close
//                            behind him (latch bit 1); w3 + w4 when she
//                            touches him (latch bit 2); w4 at random, 1 in 128
//                            frames (K 0x10012d19..0x10012e37)
//   Morey Eels 0x1b0 / 0x1b8 (PORTED in log 869)  none: their bite is the
//                            SLOT record's first damage word (K 0x1001d3aa)
//   projectile 0x130     w1  when it times out                    (K 0x1000b45f)
//   Lizard 0x1c8, Gas 0x1d0 (PORTED in log 874, Cleopatra's build)  none -
//                            neither plays a sound; the Gas's look is a
//                            category-10 record (NGTokyoSURegisterNPCSprite)
//   Swat 0x1d8, Swat Plus 0x1e0, Blue Guard 0x1e8, Mafia 0x1f0, Scientist
//                            0x1f8 (PORTED in logs 875..879, Cleopatra's build)  none - the guard
//                            control plays no sound; its category-2 words 1
//                            and 2 are the single and the rapid shot's damage
//                            (else 60 / 10; the Blue Guard aims into the
//                            single shot, the others into the rapid one), its
//                            look categories 8 and 9
//
// The level data agrees: Cleopatra's Tomb gives its centaur and harpies
// `IGNORE, 160` and its rocket `IGNORE, 251, 251`; Kitten level 4 gives only
// the rocket a record (`0, 106, 106, 106, 106`), so its centaurs and harpies
// burst WITHOUT a death sound of their own; ABC gives its boss `436` - and
// Lara's animation 436 in that level is a 282-frame death in state 8, exactly
// as long as the boss's own animation 19 that CreatureKill starts beside it.
#define TOKYOSU_SOUND_WORDS      8 // also written out in T4P_DEBUG_TOKYOSU_SOUNDS above
#define TOKYOSU_WORD_KILL_ANIM   0 // boss: Lara's animation number for the grab kill
#define TOKYOSU_SOUND_DEATH      1 // also a projectile hitting floor, wall or ceiling, and the bear's "hit" sound
#define TOKYOSU_SOUND_HIT_LARA   2 // projectiles; for the boss this word is its own "hit" sound
struct NGTokyoSUSoundDecl {
	int16_t level;
	uint16_t npc_type;
	int16_t sound[TOKYOSU_SOUND_WORDS];
};
static NGScriptTable<NGTokyoSUSoundDecl> ng_tokyosu_sound_decl;

void NGTokyoSURegisterNPCSounds(int32_t level, int32_t npc_type, const int16_t *sounds) {
	// The DLL's parser drops a record whose type is outside its table (`js` /
	// `cmp cx, 0x1c8 / jge` at its head; 0x208 in the newest build).
	if (npc_type < 0 || npc_type >= 0x208) {
		return;
	}
	NGTokyoSUSoundDecl *decl = NULL;
	for (int32_t i = 0; i < ng_tokyosu_sound_decl.Count(); i++) {
		if (ng_tokyosu_sound_decl[i].level == level &&
		    ng_tokyosu_sound_decl[i].npc_type == (uint16_t)npc_type) {
			decl = &ng_tokyosu_sound_decl[i];
			break;
		}
	}
	if (!decl) {
		decl = &ng_tokyosu_sound_decl.Add();
	}
	decl->level = (int16_t)level;
	decl->npc_type = (uint16_t)npc_type;
	for (int32_t i = 0; i < TOKYOSU_SOUND_WORDS; i++) {
		decl->sound[i] = sounds[i];
	}
}

// Sound word `which` of the NPC type the current level gives this object slot,
// or -1 - the DLL's own two-step lookup (slot -> type -> table).
static int32_t NGTokyoSUSoundForSlot(int32_t slot, int32_t which) {
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->slot != slot || !(d->level == 0 || d->level == gfCurrentLevel)) {
			continue;
		}
		// T4P_DEBUG_TOKYOSU_KILL_ANIM="<type>:<anim>" (log 858): word 0 (Lara's
		// animation for a kill scene) for that type family, whatever the
		// script says - to run a kill scene no installed script declares.
		if (which == TOKYOSU_WORD_KILL_ANIM) {
			if (const char *hook = T4P_GETENV("T4P_DEBUG_TOKYOSU_KILL_ANIM")) {
				char *end = NULL;
				const long type = strtol(hook, &end, 0);
				if (end && *end == ':' && TOKYOSU_FAMILY(type) == TOKYOSU_FAMILY(d->npc_type)) {
					return (int32_t)strtol(end + 1, NULL, 0);
				}
			}
		}
		for (int32_t j = 0; j < ng_tokyosu_sound_decl.Count(); j++) {
			const NGTokyoSUSoundDecl *s = &ng_tokyosu_sound_decl[j];
			if (s->npc_type == d->npc_type && (s->level == 0 || s->level == gfCurrentLevel)) {
				return s->sound[which];
			}
		}
		return -1;
	}
	return -1;
}

// `if (word != -1) SoundEffect(word, pos, 0)` - the shape every TokyoSU control
// uses for a script-declared sound.
static void NGTokyoSUPlaySlotSound(int32_t slot, int32_t which, PHD_3DPOS *pos) {
	int32_t sfx = NGTokyoSUSoundForSlot(slot, which);
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d sound word %d = %d\n", slot, which, sfx);
	}
	if (sfx != -1) {
		SoundEffect(sfx, pos, SFX_DEFAULT);
	}
}

// Customize category 10, Cleopatra's build only (parser 0x10002079, the tenth
// entry of the category table at 0x100020c4; the two earlier builds have seven
// categories): (npc_type, w1, w2) - a type below 0x208, at most two words,
// stored as they stand in a table of two words a type (0x10020e58, filled
// with -1 beforehand by 0x100015a0). Its one reader is the Lizard's gas puff
// (0x10008f90, log 874): w1 is a sprite object slot, w2 a sprite number in it
// - the puff is drawn with sprite `objects[w1].mesh_index + w2`, and with no
// record (w1 not 1..0x207, or w2 below 0) there is no puff at all. Kept per
// level, as the port keeps the other categories.
struct NGTokyoSUSpriteDecl {
	int16_t level;
	uint16_t npc_type;
	int16_t word[2];
};
static NGScriptTable<NGTokyoSUSpriteDecl> ng_tokyosu_sprite_decl;

void NGTokyoSURegisterNPCSprite(int32_t level, int32_t npc_type, const int16_t *words, int32_t count) {
	if (npc_type < 0 || npc_type >= 0x208) { // `test ax, ax / js`, `cmp ax, 0x208 / jge`
		return;
	}
	NGTokyoSUSpriteDecl *decl = NULL;
	for (int32_t i = 0; i < ng_tokyosu_sprite_decl.Count(); i++) {
		if (ng_tokyosu_sprite_decl[i].level == level && ng_tokyosu_sprite_decl[i].npc_type == (uint16_t)npc_type) {
			decl = &ng_tokyosu_sprite_decl[i];
			break;
		}
	}
	if (!decl) {
		decl = &ng_tokyosu_sprite_decl.Add();
		decl->word[0] = decl->word[1] = -1;
	}
	decl->level = (int16_t)level;
	decl->npc_type = (uint16_t)npc_type;
	for (int32_t i = 0; i < 2 && i < count; i++) { // a word the record does not carry stays as it was
		decl->word[i] = words[i];
	}
}

// Word `which` (0 = w1, 1 = w2) of the category-10 record of a type, or -1.
static int32_t NGTokyoSUSpriteWordForType(int32_t npc_type, int32_t which) {
	for (int32_t i = 0; i < ng_tokyosu_sprite_decl.Count(); i++) {
		const NGTokyoSUSpriteDecl *s = &ng_tokyosu_sprite_decl[i];
		if (s->npc_type == (uint16_t)npc_type && (s->level == 0 || s->level == gfCurrentLevel)) {
			return s->word[which];
		}
	}
	return -1;
}

// Customize categories 8 and 9, Cleopatra's build only (parsers 0x10001f90 and
// 0x10001fed, the eighth and ninth entries of the table at 0x100020c4). Both
// tables are filled with -1 by the plugin's reset (0x100015a0) and read only
// by the setups of its six human types (Swat, Swat Plus, Blue Guard, Mafia,
// Scientist, Mafia 2 - 0x10012f7a and its neighbours; log 875).
//   8: (npc_type, w) - one word a type (0x10031a88). A word above 0 gives the
//      slot explodable_meshbits 0x4000 (the head, mesh 14): a laser-sight shot
//      there kills (ObjectHelper's mask9 0x020, NGTokyoSULaserShotKills).
//   9: (npc_type, then triples mesh / slot / mesh2) - per type, per mesh 0..31
//      (0x10021688, 0x80 bytes a type): the swap mesh `meshes[objects[slot]
//      .mesh_index + 2 * mesh2]`; a triple whose mesh is not 0..31 is skipped.
//      The guards read meshes 10 and 13.
// A type below 0x208 only (`test ax, ax / js`, `cmp ax, 0x208 / jge`); a record
// stores what it carries and leaves the rest as it was. Kept per level, as the
// port keeps the other categories ([Title] records count for every level).
struct NGTokyoSUMeshDecl {
	int16_t level;
	uint16_t npc_type;
	int16_t head;            // category 8, -1 = none
	int16_t swap[32][2];     // category 9: {slot, mesh} per mesh, -1 = none
};
static NGScriptTable<NGTokyoSUMeshDecl> ng_tokyosu_mesh_decl;

static NGTokyoSUMeshDecl *NGTokyoSUMeshDeclFor(int32_t level, int32_t npc_type, bool create) {
	for (int32_t i = 0; i < ng_tokyosu_mesh_decl.Count(); i++) {
		if (ng_tokyosu_mesh_decl[i].level == level && ng_tokyosu_mesh_decl[i].npc_type == (uint16_t)npc_type) {
			return &ng_tokyosu_mesh_decl[i];
		}
	}
	if (!create) {
		return NULL;
	}
	NGTokyoSUMeshDecl *decl = &ng_tokyosu_mesh_decl.Add();
	decl->level = (int16_t)level;
	decl->npc_type = (uint16_t)npc_type;
	decl->head = -1;
	memset(decl->swap, 0xff, sizeof(decl->swap));
	return decl;
}

void NGTokyoSURegisterNPCHead(int32_t level, int32_t npc_type, const int16_t *words, int32_t count) {
	if (npc_type < 0 || npc_type >= 0x208 || count < 1) {
		return;
	}
	NGTokyoSUMeshDecl *decl = NGTokyoSUMeshDeclFor(level, npc_type, true);
	if (decl) {
		decl->head = words[0];
	}
}

// words: the triples after the type; count: their number of words (a partial
// triple at the end is dropped - `(words - 1) / 3` in the DLL, words counted
// with the type).
void NGTokyoSURegisterNPCMeshes(int32_t level, int32_t npc_type, const int16_t *words, int32_t count) {
	if (npc_type < 0 || npc_type >= 0x208 || count < 3) {
		return;
	}
	NGTokyoSUMeshDecl *decl = NGTokyoSUMeshDeclFor(level, npc_type, true);
	if (!decl) {
		return;
	}
	for (int32_t i = 0; i + 2 < count; i += 3) {
		const int16_t mesh = words[i];
		if (mesh < 0 || mesh >= 0x20) { // `test dx, dx / js`, `cmp dx, 0x20 / jge`
			continue;
		}
		decl->swap[mesh][0] = words[i + 1];
		decl->swap[mesh][1] = words[i + 2];
	}
}

// The category-8 word of a type, or -1.
static int32_t NGTokyoSUHeadWordForType(int32_t npc_type) {
	for (int32_t i = 0; i < ng_tokyosu_mesh_decl.Count(); i++) {
		const NGTokyoSUMeshDecl *m = &ng_tokyosu_mesh_decl[i];
		if (m->npc_type == (uint16_t)npc_type && (m->level == 0 || m->level == gfCurrentLevel) && m->head != -1) {
			return m->head;
		}
	}
	return -1;
}

// The category-9 entry of a type for `mesh` (0..31): false when none.
static bool NGTokyoSUSwapMeshForType(int32_t npc_type, int32_t mesh, int32_t *slot, int32_t *mesh2) {
	for (int32_t i = 0; i < ng_tokyosu_mesh_decl.Count(); i++) {
		const NGTokyoSUMeshDecl *m = &ng_tokyosu_mesh_decl[i];
		if (m->npc_type == (uint16_t)npc_type && (m->level == 0 || m->level == gfCurrentLevel) &&
		    m->swap[mesh][0] != -1) {
			*slot = m->swap[mesh][0];
			*mesh2 = m->swap[mesh][1];
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// The plugin's two Lara callbacks (registered at ABC 0x10002585 / 0x100025a6).
//
// THE ROCKET'S FLINCH - SetCallBack(CB_LARA_CONTROL 33, CBT_AFTER), routine
// Kitten 0x100022b0 / ABC 0x10002320. A rocket that hits a Lara who survives
// arms it for five frames (projectile control, K 0x1000b51d) with the quadrant
// the blast came from. Each frame, after Lara's own control:
//
//     if (frames) {
//         if (++hit_frame > 30) hit_frame = 30;
//         if (lara.hit_direction == -1 && lara_coll->enable_spaz) {
//             lara.hit_direction = quadrant;      ; 0x80ded4
//             lara.hit_frame = hit_frame;         ; 0x80ded2
//         }
//         frames--;
//     } else { quadrant = -1; hit_frame = 0; }
//
// (`[*(0x4ab9b0) + 0x84] & 0x20`: 0x4ab9b0 is `Ptr_ZonaRobaCollisione`, Lara's
// COLL_INFO, and bit 5 of its flag word is enable_spaz.) It is tomb4's own
// "pushed by a creature" pose, driven by hand: LaraBaddieCollision has reset
// hit_direction to -1 earlier in the frame, and the draw poses Lara from it.
//
// THE KILL SCENE'S CAMERA - SetCallBack(CB_STATE_ID_LARA_CTRL 114, CBT_AFTER,
// state 8), routine ABC 0x10002220. A creature that grabs Lara stores its own
// NPC type in a global (boss: 0x10002b06) after CreatureKill; while Lara is in
// her death state the routine picks a camera by the type's FAMILY. For the
// boss (0xc8) it is tomb4's own lara_as_special pair plus a distance:
//     camera.target_distance = 0x800; camera.flags = 1 (follow centre);
//     camera.target_angle = 30940; camera.target_elevation = -4550;
// The T-Rex (0x20, 0xe8), the Yeti (0x160) and 0x178 have their own branches
// there (they also hold `0x80deda`, lara.death_count, at 1 until 30 frames
// before the animation ends). The Yeti's is in since log 776, the T-Rex's
// since log 858, 0x178's (the Spear Guardian, the Yeti's branch) since log 872.
static int16_t ng_tokyosu_flinch_frames = 0;   // K 0x1001bdc0
static int16_t ng_tokyosu_flinch_quadrant = -1; // K 0x1001bdb8
static int16_t ng_tokyosu_flinch_hit_frame = 0; // K 0x1001bdbc
static int32_t ng_tokyosu_killer_type = -1;     // A 0x1001cdc0

void NGTokyoSUAfterLaraControl() {
	if (ng_tokyosu_flinch_frames == 0) {
		ng_tokyosu_flinch_quadrant = -1;
		ng_tokyosu_flinch_hit_frame = 0;
		return;
	}
	if (++ng_tokyosu_flinch_hit_frame > 30) {
		ng_tokyosu_flinch_hit_frame = 30;
	}
	if (lara.hit_direction == -1 && mycoll.enable_spaz) {
		lara.hit_direction = ng_tokyosu_flinch_quadrant;
		lara.hit_frame = ng_tokyosu_flinch_hit_frame;
	}
	ng_tokyosu_flinch_frames--;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: flinch frames left %d, hit_direction %d hit_frame %d\n",
		        (int32_t)ng_tokyosu_flinch_frames, (int32_t)lara.hit_direction, (int32_t)lara.hit_frame);
	}
}

void NGTokyoSUAfterLaraDeathState() {
	if (ng_tokyosu_killer_type == -1) {
		return;
	}
	// `type - (type % 8)`: the eight variants of a family share one scene.
	if ((ng_tokyosu_killer_type & ~7) == TOKYOSU_NPC_TYPE_BOSS) {
		camera.target_distance = 0x800;
		camera.flags = 1;
		camera.target_angle = 30940;
		camera.target_elevation = -4550;
	} else if ((ng_tokyosu_killer_type & ~7) == TOKYOSU_NPC_TYPE_YETI ||
	           (ng_tokyosu_killer_type & ~7) == TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN) {
		// K 0x10002260 (shared with type 0x178, the Spear Guardian since log
		// 872; ABC 0x100022c4, Cleopatra 0x100023a4): a camera from 160 degrees
		// at 3072, and the death counter held at 1 - no way out of the scene
		// - until 30 frames before Lara's animation ends.
		camera.target_angle = 0x71c0;
		camera.target_distance = 0xc00;
		if (lara_item->frame_number < anims[lara_item->anim_number].frame_end - 30) {
			lara.death_count = 1;
		}
	} else if ((ng_tokyosu_killer_type & ~7) == TOKYOSU_NPC_TYPE_TREX1 ||
	           (ng_tokyosu_killer_type & ~7) == TOKYOSU_NPC_TYPE_TREX) {
		// ABC 0x10002280 (log 858): the boss's angles and "follow centre",
		// but not his distance - the camera's own, reset every frame - and
		// the death counter held as for the Yeti.
		camera.flags = 1;
		camera.target_angle = 30940;
		camera.target_elevation = -4550;
		if (lara_item->frame_number < anims[lara_item->anim_number].frame_end - 30) {
			lara.death_count = 1;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u kill scene of type %#x: Lara anim %d frame %d (end %d), death_count %d, "
		        "camera angle %d elevation %d distance %d flags %d\n", (uint32_t)GlobalCounter, ng_tokyosu_killer_type,
		        (int32_t)lara_item->anim_number, (int32_t)lara_item->frame_number,
		        (int32_t)anims[lara_item->anim_number].frame_end, (int32_t)lara.death_count,
		        (int32_t)camera.target_angle, (int32_t)camera.target_elevation, camera.target_distance,
		        (int32_t)camera.flags);
	}
}

// ---------------------------------------------------------------------------
// Which build of the plugin the game ships, by file size - the three installed
// ones differ in a few record details (see the type table above).
#define TOKYOSU_BUILD_2019   117760  // Kitten, Lair of the Monkey King
#define TOKYOSU_BUILD_ABC    120320  // Another Bloody Christmas
#define TOKYOSU_BUILD_LATE   139264  // Secrets of Cleopatra's Tomb
static long NGTokyoSUShippedFileSize(const char *name) {
	if (!T4PFileExists(name)) {
		return -1;
	}
	long size = -1;
	if (FILE *f = T4PFileOpen(name)) {
		fseek(f, 0, SEEK_END);
		size = ftell(f);
		fclose(f);
	}
	return size;
}

static long NGTokyoSUPluginBuild() {
	static long cached = -2;
	if (cached == -2) {
		cached = NGTokyoSUShippedFileSize("Plugin_TokyoSU.dll");
	}
	return cached;
}

// ---------------------------------------------------------------------------
// THE TARGETING HOOKS, and Customize 6.
//
// Plugin_TokyoSU does not patch tomb4.exe for this itself. At start-up it
// looks for Plugin_ObjectHelper by name (Cleopatra build 0x10001040; "is it
// there" flag K 0x1001bdb5) and, through that plugin's own flipeffects, hands
// it the address of its cbFlipEffectMine and claims ObjectHelper's two global
// hooks (ObjectHelper flipeffect 3 with Current Value 0, then 1). ObjectHelper
// - which every game that ships TokyoSU also ships, ABC without declaring it -
// then calls that handler as "flipeffect 2" from three patched exe sites, with
// its argument and its answer in TRNG's Current Value variable
// (`pBaseVariableTRNG + 0x1e4`):
//
//   hook 0, timer 0 - stubs at ObjectHelper 0x100022c0 / 0x100022f0, patched
//   over `LaraGetNewTarget(winfo); if (input & IN_ACTION) LaraTargetInfo(winfo)`
//   in the pistol handler (exe 0x42b866) and the rifle handler (0x428bd6).
//   TokyoSU's side (K 0x100019f5, Cleopatra 0x10001af9):
//       if (option A) {
//           if (input & IN_ACTION) LaraTargetInfo(winfo); else lara.target = 0;
//           if (!lara.target) LaraGetNewTarget(winfo);
//       } else { the stock two lines }
//   Option A is TR1's aiming: while Action is held Lara KEEPS her target, and
//   only looks for a new one when she has none; stock TR4 re-picks every frame.
//
//   hook 1, timer 1 - stub at ObjectHelper 0x10002320, patched over the
//   `if (!lara.target)` at the head of LaraTargetInfo (exe 0x42db14).
//   TokyoSU's side (K 0x10001983, Cleopatra 0x10001a78) answers whether the
//   target counts:
//       no target                       -> no
//       option A and option B           -> yes
//       otherwise                       -> distance(Lara, target) <=
//                                          weapons[lara.gun_type].target_dist
//   (a float 3-D distance between the two item origins, helper 0x1001d9d0). A
//   "no" takes LaraTargetInfo's no-target exit; lara.target is left alone.
//   This runs WITHOUT any option too: stock tomb4 never tests the range there.
//
// Customize 6 is the row of options. Word 0 is option A in every build; the
// rest differs (parsers K 0x10001e8d, ABC 0x10001edc, Cleopatra 0x10001ee6):
//   2019 build   five words; option B is word 4; a word is "on" when it is
//                GREATER than the previous word's result (`cmp [word], ax`
//                with ax still holding it), and a missing word COPIES the
//                previous result - so `6: 1` switches all five on
//   ABC build    two words, same two quirks; option B is word 1
//   late build   two words, each simply `> 0`, a missing one stays off
// Only Cleopatra's Tomb writes the record (`6: 1` in all three levels): target
// lock on, range limit kept.
struct NGTokyoSUOptionDecl {
	int16_t level;
	bool lock_target;      // option A
	bool lock_any_range;   // option B
};
static NGTokyoSUOptionDecl ng_tokyosu_option_decl[MAX_NG_LEVELS];
static int32_t ng_tokyosu_option_decl_count = 0;

void NGTokyoSURegisterOptions(int32_t level, const int16_t *words, int32_t count) {
	if (count < 1) {
		return; // every parser starts with `cmp edi, 1 / jl exit`
	}
	const long build = NGTokyoSUPluginBuild();
	const bool late = (build != TOKYOSU_BUILD_2019 && build != TOKYOSU_BUILD_ABC);
	const int32_t nwords = (build == TOKYOSU_BUILD_2019) ? 5 : 2;
	int32_t flag[5] = { 0, 0, 0, 0, 0 };
	flag[0] = words[0] > 0;
	for (int32_t k = 1; k < nwords; k++) {
		if (count > k) {
			flag[k] = late ? (words[k] > 0) : (words[k] > flag[k - 1]);
		} else {
			flag[k] = late ? 0 : flag[k - 1];
		}
	}

	NGTokyoSUOptionDecl *decl = NULL;
	for (int32_t i = 0; i < ng_tokyosu_option_decl_count; i++) {
		if (ng_tokyosu_option_decl[i].level == level) {
			decl = &ng_tokyosu_option_decl[i];
			break;
		}
	}
	if (!decl) {
		if (ng_tokyosu_option_decl_count >= MAX_NG_LEVELS) {
			return;
		}
		decl = &ng_tokyosu_option_decl[ng_tokyosu_option_decl_count++];
	}
	decl->level = (int16_t)level;
	decl->lock_target = flag[0] != 0;
	decl->lock_any_range = flag[nwords - 1] != 0;
	NGLog(NG_LOG_TYPE_PRINT, "TokyoSU: options for level %d - target lock %s, beyond weapon range %s",
	      level, decl->lock_target ? "ON" : "off", decl->lock_any_range ? "ON" : "off");
}

static const NGTokyoSUOptionDecl *NGTokyoSUOptions() {
	// T4P_DEBUG_TOKYOSU_LOCK=1 forces option A, =2 options A and B - a way to
	// try the target lock in a game whose script does not ask for it.
	if (const char *force = T4P_GETENV("T4P_DEBUG_TOKYOSU_LOCK")) {
		static NGTokyoSUOptionDecl forced;
		forced.level = 0;
		forced.lock_target = atoi(force) >= 1;
		forced.lock_any_range = atoi(force) >= 2;
		return &forced;
	}
	for (int32_t i = 0; i < ng_tokyosu_option_decl_count; i++) {
		const NGTokyoSUOptionDecl *d = &ng_tokyosu_option_decl[i];
		if (d->level == 0 || d->level == gfCurrentLevel) {
			return d;
		}
	}
	return NULL;
}

// Both DLLs in the game's folder: TokyoSU registered with ObjectHelper, and
// the three exe sites are patched for the whole game.
static bool NGTokyoSUTargetHooksLive() {
	static int32_t cached = -1;
	if (cached < 0) {
		cached = (NGTokyoSUPluginBuild() > 0 && T4PFileExists("Plugin_ObjectHelper.dll")) ? 1 : 0;
		if (cached) {
			NGLog(NG_LOG_TYPE_PRINT, "TokyoSU: Plugin_ObjectHelper is present - its two targeting hooks are live");
		}
	}
	return cached == 1;
}

bool NGTokyoSUWeaponTargeting(WEAPON_INFO *winfo) {
	if (!NGTokyoSUTargetHooksLive()) {
		return false;
	}
	const NGTokyoSUOptionDecl *opt = NGTokyoSUOptions();
	if (!opt || !opt->lock_target) {
		return false; // the handler runs the stock two lines itself
	}
	if (input & IN_ACTION) {
		LaraTargetInfo(winfo);
	} else {
		lara.target = NULL;
	}
	if (!lara.target) {
		LaraGetNewTarget(winfo);
	}
	return true;
}

bool NGTokyoSUTargetInfoAccepts() {
	if (!lara.target || !NGTokyoSUTargetHooksLive()) {
		return lara.target != NULL;
	}
	const NGTokyoSUOptionDecl *opt = NGTokyoSUOptions();
	if (opt && opt->lock_target && opt->lock_any_range) {
		return true;
	}
	// The plugin's helper works in float and returns a truncated distance.
	const float dx = (float)lara_item->pos.x_pos - (float)lara.target->pos.x_pos;
	const float dy = (float)lara_item->pos.y_pos - (float)lara.target->pos.y_pos;
	const float dz = (float)lara_item->pos.z_pos - (float)lara.target->pos.z_pos;
	const int32_t distance = (int32_t)sqrtf(dx * dx + dy * dy + dz * dz);
	const bool in_range = distance <= weapons[lara.gun_type].target_dist;
	if (!in_range && T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: target out of weapon range (%d > %d) - not aimed at\n",
		        distance, (int32_t)weapons[lara.gun_type].target_dist);
	}
	return in_range;
}

// ---------------------------------------------------------------------------
// THE PER-SLOT SERVICES Plugin_ObjectHelper gives Plugin_TokyoSU (log 734).
//
// The two targeting hooks above are ObjectHelper's GLOBAL hooks. Its main job
// is per SLOT: every TokyoSU type's setup ends in one shared routine (K
// 0x100051e0, ABC 0x10005390, Cleopatra 0x100054d0) that hands the slot to
// ObjectHelper - ObjectHelper's flipeffect 2, argument {u16 slot, u32 mask4,
// u32 mask9} in Current Value - and ObjectHelper then calls TokyoSU back from
// the exe sites it patched, for items of that slot only. NOTHING is set up
// when ObjectHelper is missing: the shared routine starts `cmp [found], 0 / je
// fail`, and a type whose registration fails gets no control at all.
//
//   mask4 - TokyoSU's "flipeffect 1", timer = the bit (stubs ObjectHelper
//   0x10001000 and 0x100010d0, wrapped around two exe CALLS):
//     1  before CreateZone (0x454B50, called from InitialiseSlot 0x454ADE):
//        the type's own zone data - K 0x100125b0, Cleopatra 0x10017200.
//        This is how a TokyoSU creature gets a LOT at all: its slot is an
//        ANIMATING, for which InitialiseSlot has no case.
//     2  after CreateZone: TokyoSU does nothing.
//     4  before S_PrintShadow in DrawAnimatingItem (0x44F647): for a DEAD
//        item (hit points <= 0) x/z move to the centre of the frame's bounds,
//        turned by the item's rotation - the shadow lies under the body, not
//        under the spot the creature stood on (K 0x10001ae6).
//     8  after it: x/z are put back.
//   mask9 - "flipeffect 3", timer = the bit, the answer in Current Value:
//     0x001 DrawEffect (0x44F219)      rotate the FX by (flag2, flag1, z_rot)
//     0x002 gun flash (0x44F88A, 0x44FAB5): WHICH MESH carries the flash and
//           where on it. TokyoSU answers from its OWN table (K 0x1001b5a0,
//           ABC 0x1001c5a0, Cleopatra 0x100205d0), indexed by the slot's
//           bite_offset; bit 0x8000 of it means "two guns, entries n and n+1".
//     0x004 HitTarget (0x42E4A6) / GetTargetOnLOS (0x44D194): ignore the hit
//           - a guardian still all stone, NGTokyoSUHitSkipped (log 872)
//     0x008 CreatureKill (0x441CA4): leave BEFORE the fixed kill camera is
//           set up - TokyoSU frames Lara's death itself, see
//           NGTokyoSUAfterLaraDeathState
//     0x010 AnimateItem (0x4492F5): at the end of an animation, run the KILL
//           command instead of the animation's own commands
//     0x020 GetTargetOnLOS (0x44D102): a shot always kills
//     0x040 GetAITarget, AI_PATROL1: a one-way walk to the AI object
//     0x080 AI object pick-up (0x45DF41): OCB into item_flags[2] and [3]
//     0x100 CreatureVault (0x441A32..): Cleopatra's ObjectHelper only - see
//           NGTokyoSUVaultService (log 861; this line said "may vault two
//           and three clicks" until then: the two NOPs open the DROPS of two
//           and three clicks, and the per-type answer decides every result)
//
// Which type asks for what is `tools/tokyosu_objecthelper_slots.py <dll>`.
// For the families this port drives, the same in all three builds:
//     every creature           mask4 4|8   (the projectile families: none;
//                              the mummy 0x30, log 846: none either - it
//                              draws no shadow and never route-finds;
//                              the crocodile 0x58 computes its 4|8 from
//                              its alligator's family, `lea edx,[ecx-54h]`
//                              at 0x10006297, and the tool misses that
//                              caller - log 849; and the
//                              Knifethrower 0x1a0 passes its type in a
//                              register, `push ebx` / `push ecx` with
//                              `mov edx, 0xc`, which it misses too - log 867)
//     boss 0xc8, barracuda 0x138, lion 0x40, lioness 0x48, puma 0x98,
//     ape 0x50, yeti 0x160, bat 0x8, crow 0xd8, eagle 0x150,
//     wolf 0x10, TRex1 0x20, TRex 0xe8, Spider 0xd0 (log 859; not
//     Big Spider 0x170), Goon Stick 0x108 (log 861, the yeti's entry)
//                              + mask4 1
//                              (this line named only the first two until log 847)
//     Larson 0x28, Pierre 0x38, cowboy 0xb8, Goon Silencer 0xf8,
//     goon shotgun 0x118, hunter 0x120, Mercenary 1 0x140, gunman 0x148,
//     Skate Kid 0xa0 (log 863; its Skate Board 0xa8 asks for nothing),
//     Mister T 0xb0 (log 864), Dual Gun 0x110 (log 865)
//                              mask9 0x002
//     boss 0xc8, TRex1 0x20, TRex 0xe8 (log 858), yeti 0x160
//                              mask9 0x008
//     Evil Lara 0xc0           mask9 0x010
//     Dragon Fire 0x130        mask9 0x001 (log 866; the Rig Flamethrower
//                              0x128 itself asks for 4|8 only)
//     Knife 0x1a8              nothing (log 867; the Knifethrower 0x1a0
//                              asks for 4|8 only)
//     Winston 0x1c0            4|8 only (log 868) - and his hit points are
//                              always -16384, so bit 4 treats him as dead
//                              and lays his shadow under his frame's centre
//                              every frame
//     ape 0x50, Goon Stick 0x108, yeti 0x160 - Cleopatra's build only
//                              mask9 0x100 (log 861)
//     Spear Guardian 0x178     4|8 and mask9 0x004 | 0x008 (log 872); its
//                              statue 0x180 registers both masks 0
//     Sword Guardian 0x188     4|8 and mask9 0x004 - no 0x008, it has no
//                              kill scene (log 873); its statue 0x190
//                              both masks 0; the Sparkles 0x198 mask9
//                              0x001 (DrawEffect faces the camera) - the
//                              same entry as Dragon Fire's ("the knife and
//                              the sparkles (0x130, 0x198)", this list said
//                              until log 866: the Knife 0x1a8 registers 0)
//     Lizard 0x1c8             mask4 1|4|8 (0xd) and mask9 0x100 - Cleopatra's
//                              build only (log 874); its Gas 0x1d0 both masks 0
//     Swat 0x1d8               4|8 and mask9 0xe2 (0x002 | 0x020 | 0x040 |
//                              0x080) - Cleopatra's build only (log 875);
//                              Swat Plus 0x1e0 (log 876) and Mafia 0x1f0 (878) the same, the
//                              Blue Guard 0x1e8 (log 877) and Mafia 2 0x200 mask4 0xd,
//                              mask9 0x1e2, the Scientist 0x1f8 (879) 4|8 and 0xe0
// What the rest of the bits do for the types NOT ported (every type of the
// 2019 and ABC builds is, since log 873, Cleopatra's Lizard and Gas since
// log 874, its Swat since log 875, Swat Plus 876, Blue Guard 877, Mafia 878,
// Scientist 879, Mafia 2 881 - so every type of every build is, and the lines
// below are kept for the record): 0x004
// also its type 0x207 (the bit asks while [item+0x15EE] is 0; the guardians,
// NGTokyoSUHitSkipped); 0x100 also Mafia 2 0x200 (later build; the service
// itself is in since log 861, the Blue Guard's since 877, Mafia 2's since 881); 0x020 / 0x040 /
// 0x080 (in since log 875, NGTokyoSULaserShotKills / NGTokyoSUPatrolService /
// NGTokyoSUAIPickupOCB) also the other five human types 0x1e0..0x200; mask4 1
// a dozen more families (the tool prints them, the zone values are in the two
// routines named above).
//
// This corrects three things earlier logs had reasoned out wrongly: a gun
// type's bite_offset (6, 7, 9, 0x8010) is NOT an out-of-range index into
// tomb4's two-entry EnemyBites - it never reaches that table; the barracuda
// is NOT pathfound as a ground creature; and Plugin_ObjectHelper is not inert.

// The slot -> type table the DLL keeps (K 0x1001cf98): which TokyoSU type a
// slot was set up as on this level. Stored +1 so a zeroed table means "none".
static uint16_t ng_tokyosu_slot_type_plus1[NUMBER_OBJECTS];

// The family a slot was set up as, or -1. Only while the channel exists.
static int32_t NGTokyoSUServedFamily(int32_t slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !ng_tokyosu_slot_type_plus1[slot]) {
		return -1;
	}
	return NGTokyoSUTargetHooksLive() ? TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[slot] - 1) : -1;
}

// A projectile slot (families 0x80 / 0x90, Dragon Fire 0x130 since log 866,
// the Knife 0x1a8 since log 867) carries an EFFECT control: the
// routine takes an effect number and works on effects[]. The plugin installs
// it as the object's control and nothing else, so an ITEM of that slot placed
// in the level and triggered is handed to it with its item number - on the
// original that reads past the 24 effects (Kitten level 4 places two such
// items as scenery and never triggers them). The item loop asks this first
// and leaves such an item alone.
bool NGTokyoSUIsEffectOnlySlot(int32_t object_number) {
	if (object_number < 0 || object_number >= NUMBER_OBJECTS || !ng_tokyosu_slot_type_plus1[object_number]) {
		return false;
	}
	const int32_t family = (ng_tokyosu_slot_type_plus1[object_number] - 1) & ~7;
	return family == TOKYOSU_NPC_TYPE_ORB_A || family == TOKYOSU_NPC_TYPE_ORB_B ||
	       family == TOKYOSU_NPC_TYPE_DRAGON_FIRE || family == TOKYOSU_NPC_TYPE_KNIFE ||
	       family == TOKYOSU_NPC_TYPE_SPARKLES || family == TOKYOSU_NPC_TYPE_GAS;
}

// mask9 bit 1: Plugin_ObjectHelper's patch over DrawEffect's rotation (exe
// 0x44F219, `mov ax, 3 / jmp [0x670760]`; handler K-era ObjectHelper
// 0x10001a50, Cleopatra's 0x10002360 - the same code). For a slot it serves
// whose registration has bit 1, and when TokyoSU answers yes (the 2019 and ABC
// builds test the family: 0x130 Dragon Fire and 0x198 the Sparkles; Cleopatra's
// answers by the mask, the same two), the effect is rotated by (flag2, flag1,
// z_rot) and drawn with meshes[frame_number] - the branch the exe keeps for an
// object without meshes - whatever the object's mesh count. Otherwise the
// stock rotation and mesh. Log 866.
bool NGTokyoSUDrawEffectFacesCamera(int16_t fx_number) {
	if (fx_number < 0 || fx_number >= 24) { // InitialiseFXArray allocates 24
		return false;
	}
	const int32_t family = NGTokyoSUServedFamily(effects[fx_number].object_number);
	return family == TOKYOSU_NPC_TYPE_DRAGON_FIRE || family == TOKYOSU_NPC_TYPE_SPARKLES;
}

// mask4 bit 1. InitialiseSlot calls this where the exe calls CreateZone.
void NGTokyoSUBeforeCreateZone(ITEM_INFO *item, CREATURE_INFO *creature) {
	switch (NGTokyoSUServedFamily(item->object_number)) {
		case 0xc8: // boss: K 0x100126c6
		case 0x20: // TRex1, TRex: the same entry in the three builds (log 858)
		case 0xe8:
		case 0x168: // Monster Bird: the same entry in the three builds (log 871; ABC 0x100130c6, Cleopatra 0x10017314)
			creature->LOT.block_mask = BLOCKABLE;
			creature->LOT.step = 0x100;
			creature->LOT.drop = -0x100;
			creature->LOT.fly = 0;
			creature->LOT.zone = BASIC_ZONE;
			break;
		case 0x138: // barracuda: K 0x10012687 - a swimmer, like the crocodile
			creature->LOT.step = 0x5000;
			creature->LOT.drop = -0x5000;
			creature->LOT.fly = 0x10;
			creature->LOT.zone = CROC_ZONE;
			break;
		case 0x8: // bat: K 0x10012666 - a flyer, 20 clicks up or down, 16 a frame
		case 0xd8:  // crow: the same entry (byte map 0x10012708)
		case 0x150: // eagle: the same entry (byte map 0x10012800, past 0x138)
			creature->LOT.step = 0x5000;
			creature->LOT.drop = -0x5000;
			creature->LOT.fly = 0x10;
			creature->LOT.zone = FLYER_ZONE;
			break;
		case 0x40: // lion, lioness, puma: K 0x1001260d - one click up, four down
		case 0x48:
		case 0x98:
		case 0x10: // wolf: the same entry (byte map 0x10012708; ABC 0x1001300d, Cleopatra 0x1001726b)
			creature->LOT.step = 0x100;
			creature->LOT.drop = -0x400;
			creature->LOT.fly = 0;
			creature->LOT.zone = BASIC_ZONE;
			break;
		case 0x50: // ape: K 0x1001262b - two clicks up (its climb), four down
			creature->LOT.step = 0x200;
			creature->LOT.drop = -0x400;
			creature->LOT.fly = 0;
			creature->LOT.zone = HUMAN_ZONE;
			break;
		case 0x160: // yeti: K 0x100126a8 - four clicks up (its three climbs), four down
		case 0x108: // Goon Stick: the same entry in the three builds (log 861; ABC 0x100130a8, Cleopatra 0x10017309)
		case 0x1c8: // Lizard: the same entry, Cleopatra's build only (log 874; byte map 0x10017478)
			creature->LOT.step = 0x400;
			creature->LOT.drop = -0x400;
			creature->LOT.fly = 0;
			creature->LOT.zone = HUMAN_ZONE;
			break;
		case 0x1e8: // Blue Guard: Cleopatra 0x1001733e, its build only (log 877; byte map 0x10017478) - the
		case 0x200: // yeti's entry and the jump: `or [LOT + 0x18], 1`, can_jump. Mafia 2 0x200 has the same entry
		            // (map entry 4, re-read in log 881). The Swat, Swat Plus, Mafia (0x1f0 maps to 5, the bare ret)
		            // and Scientist have none
			creature->LOT.can_jump = 1;
			creature->LOT.step = 0x400;
			creature->LOT.drop = -0x400;
			creature->LOT.fly = 0;
			creature->LOT.zone = HUMAN_ZONE;
			break;
		case 0xd0: // spider: K 0x100125ef (byte map 0x10012708; ABC 0x10012fef, Cleopatra 0x1001724d) - two clicks up or down,
		           // its leap; the block mask is left alone. The big spider (0x170) has no entry (log 859)
			creature->LOT.step = 0x200;
			creature->LOT.drop = -0x200;
			creature->LOT.fly = 0;
			creature->LOT.zone = HUMAN_ZONE;
			break;
		default:
			return;
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: item %d zone data - step %d drop %d fly %d zone %d block_mask %#x "
		        "can_jump %d\n", (int32_t)(item - items), (int32_t)creature->LOT.step, (int32_t)creature->LOT.drop,
		        (int32_t)creature->LOT.fly, (int32_t)creature->LOT.zone, (uint32_t)creature->LOT.block_mask,
		        (int32_t)creature->LOT.can_jump);
	}
}

// mask4 bits 4 and 8, around S_PrintShadow. K 0x10001ae6 / 0x10001ab0.
static int32_t ng_tokyosu_shadow_saved_x, ng_tokyosu_shadow_saved_z;

bool NGTokyoSUShadowBegin(ITEM_INFO *item) {
	const int32_t family = NGTokyoSUServedFamily(item->object_number);
	if (family < 0 || family == TOKYOSU_FAMILY(0x80) || family == TOKYOSU_FAMILY(0x90) || item->hit_points > 0) {
		return false;
	}
	ng_tokyosu_shadow_saved_x = item->pos.x_pos;
	ng_tokyosu_shadow_saved_z = item->pos.z_pos;
	const int16_t *frame = GetBoundsAccurate(item); // 0x4504E0
	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	// (a + b) / 2 rounded toward zero - `cdq / sub eax, edx / sar eax, 1`
	phd_TranslateRel((frame[0] + frame[1]) / 2, (frame[2] + frame[3]) / 2, (frame[4] + frame[5]) / 2);
	item->pos.x_pos += phd_mxptr[M03] >> W2V_SHIFT;
	item->pos.z_pos += phd_mxptr[M23] >> W2V_SHIFT;
	phd_PopMatrix();
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_SHADOW")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: dead item %d shadow at (%d,%d), item at (%d,%d)\n",
		        (int32_t)(item - items), item->pos.x_pos, item->pos.z_pos,
		        ng_tokyosu_shadow_saved_x, ng_tokyosu_shadow_saved_z);
	}
	return true;
}

void NGTokyoSUShadowEnd(ITEM_INFO *item) {
	item->pos.x_pos = ng_tokyosu_shadow_saved_x;
	item->pos.z_pos = ng_tokyosu_shadow_saved_z;
}

// mask9 bit 2. The plugin's bite table - identical in the three builds as far
// as the 2019 one goes (18 entries; the later builds add four). Each gun
// creature's control fires from a COPY of its entry (static initialisers at K
// 0x10019620..0x100198c0), so these are the muzzles as well:
//    1 goon silencer  2,3 Dual Gun (two guns)  6 goon shotgun   7 hunter
//    8 Mercenary 1    9 gunman      10 Larson   11,12 skate kid  13 Mister T
//    14,15 Pierre     16,17 cowboy
// (Until log 854 entry 8 was labelled "goon silencer", entry 1 "Mister T" and
// 13 "baldy". Mercenary 1's setup writes bite_offset 8 and its control fires
// from a copy of entry 8; the Goon Silencer's writes 1 and fires from a copy
// of entry 1 (log 855) - both in all three builds; Mister T's ABC setup writes
// 13 and its control fires from a copy of 13 (log 864); the Skate Kid's
// writes 0x800b and fires from copies of 11 and 12 (log 863); the Dual Gun's
// writes 0x8002 and fires from copies of 2 and 3 (log 865) - 2 and 3 said
// "mafia 2" until then, and no setup of any build writes 0x8002 but the Dual
// Gun's. The other labels are not re-checked.)
static const BITE_INFO tokyosu_bite_table[22] = {
	{ 0, 0, 0, 0 },       { 3, 331, 56, 10 },   { -2, 275, 23, 6 },   { 2, 275, 23, 10 },
	{ 240, -190, 540, 0 }, { -240, -190, 540, 0 }, { 0, 281, 40, 9 },  { 0, 308, 32, 9 },
	{ -2, 150, 19, 17 },  { -1, 230, 9, 17 },   { -60, 170, 0, 14 },  { 0, 150, 34, 7 },
	{ 0, 150, 37, 4 },    { -20, 440, 20, 9 },  { 60, 200, 0, 11 },   { -57, 200, 0, 14 },
	{ 1, 200, 41, 5 },    { -2, 200, 40, 8 },
	// later build only
	{ 15, 195, 60, 13 },  { 20, 240, 95, 13 },  { -20, 190, 80, 10 }, { 10, 200, 60, 13 },
};

// Which bite carries the gun flash on mesh `mesh_number` (the draw loop's
// index + 1, the number BITE_INFO::mesh_num uses). Returns false when the
// slot is not one ObjectHelper serves - the caller then does what stock tomb4
// does. When it returns true, *bite is the answer and NULL means "no flash on
// this mesh". K 0x10001725, Cleopatra 0x100017a1; they differ in how a
// two-gun type says which gun fired: the earlier builds test item_flags[0]
// and item_flags[1] for non-zero, the later one bits 1 and 2 of item_flags[0].
bool NGTokyoSUGunFlashBite(ITEM_INFO *item, int32_t mesh_number, const BITE_INFO **bite) {
	const int32_t family = NGTokyoSUServedFamily(item->object_number);
	if (family < 0) {
		return false;
	}
	*bite = NULL;
	// Cleopatra's human types too, all but the Scientist (mask9 0xe2 / 0x1e2,
	// log 875; the Scientist's 0xe0 has no 0x002, log 879) - all five guard
	// types are set up (logs 875..879), Mafia 2 0x200 since 881 (0x8014: two guns,
	// both flagged at each shot - item_flags[0] 3).
	if (family != 0x28 && family != 0x38 && family != 0xb8 && family != 0xf8 && family != 0x118 &&
	    family != 0x120 && family != 0x140 && family != 0x148 && family != 0xa0 && family != 0xb0 &&
	    family != 0x110 && family != TOKYOSU_NPC_TYPE_SWAT && family != TOKYOSU_NPC_TYPE_SWAT_PLUS &&
	    family != TOKYOSU_NPC_TYPE_BLUE_GUARD && family != TOKYOSU_NPC_TYPE_MAFIA && family != 0x200) {
		return true; // served, but this type did not ask for the gun-flash answer
	}
	const uint16_t offset = (uint16_t)objects[item->object_number].bite_offset;
	const int32_t index = offset & 0x7fff;
	const bool late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE;
	const int32_t entries = late ? 22 : 18;
	if (index >= entries || (!late && index == 0)) {
		return true;
	}
	if (offset & 0x8000) {
		if (mesh_number == tokyosu_bite_table[index].mesh_num) {
			if (late ? (item->item_flags[0] & 1) : item->item_flags[0]) {
				*bite = &tokyosu_bite_table[index];
			}
		} else if (index + 1 < entries && mesh_number == tokyosu_bite_table[index + 1].mesh_num) {
			if (late ? (item->item_flags[0] & 2) : item->item_flags[1]) {
				*bite = &tokyosu_bite_table[index + 1];
			}
		}
	} else if (mesh_number == tokyosu_bite_table[index].mesh_num) {
		*bite = &tokyosu_bite_table[index];
	}
	if (*bite && T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u item %d gun flash on mesh %d (bite %d,%d,%d), fired_weapon %d\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), mesh_number, (*bite)->x, (*bite)->y, (*bite)->z,
		        (int32_t)item->fired_weapon);
	}
	return true;
}

// mask9 bit 8: CreatureKill returns before it sets up the fixed camera.
bool NGTokyoSUKillCameraIsOwn(ITEM_INFO *item) {
	const int32_t family = NGTokyoSUServedFamily(item->object_number);
	// boss, yeti, the T-Rex pair, the Spear Guardian (K 0x10001846: the five
	// families; log 872 added the last)
	return family == 0xc8 || family == 0x160 || family == 0x20 || family == 0xe8 ||
	       family == TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN;
}

// mask9 bit 4: Plugin_ObjectHelper's stubs over HitTarget (exe 0x42E4A6,
// right after TRNG's own patch 0x7C - here NGAmmoHitTarget) and over
// GetTargetOnLOS (0x44D194, the item branch that picks blood or sparks by
// HitEffect, reached when it is not a revolver shot through the sight): both
// ObjectHelper builds (Kitten-era 0x10001b80 / 0x10001bd0, Cleopatra's
// 0x10002490 / 0x100024e0) ask TokyoSU, and on yes jump to 0x42E5E1 - HitTarget
// returns at once: no hit status, no hurt_by_lara, no blood, no damage - or to
// 0x44D3E9 - GetTargetOnLOS returns "hit" with no effect at all. TokyoSU's
// answer (K 0x100017c1, ABC the same): the slot's family is 0x178 or 0x188 and
// the item's meshswap_meshbits is 0 - a guardian that is still all stone.
// Cleopatra's (0x1000184b) answers by the field alone, for any slot that asked
// for the bit: the two guardians and its type 0x207 (log 872).
bool NGTokyoSUHitSkipped(const ITEM_INFO *item) {
	const int32_t family = NGTokyoSUServedFamily(item->object_number);
	const bool skip = (family == TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN || family == TOKYOSU_NPC_TYPE_SWORD_GUARDIAN) &&
	                  !item->meshswap_meshbits;
	if (skip && T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u item %d is still stone - the hit is skipped\n", (uint32_t)GlobalCounter,
		        (int32_t)(item - items));
	}
	return skip;
}

// mask9 bit 0x100: Plugin_ObjectHelper's CreatureVault hook (log 861) - in
// Cleopatra's Tomb's ObjectHelper only (33792 bytes; the 30720-byte one of the
// other three TokyoSU games does not touch CreatureVault). That build writes
// NOP NOP over the two `jnz` after the exe's VON_CROY tests (0x441A32 and
// 0x441A4C: the drops of three and two clicks, -3 / -2, for every creature) and
// hooks the code they all lead to, LOC_441AA7 (`mov ax, 0dh / jmp [0x677602]`,
// handler ObjectHelper 0x100026b0, query 0x10001850):
//   * a slot it does not serve: VON_CROY goes on as before, -3 / -2 end the
//     routine with 0 at 0x441A65 - what the unpatched exe ends with too, so
//     nothing changes for those (this port leaves them alone);
//   * a served slot whose registration lacks 0x100: every result that gets
//     there ends the routine with 0 at once - no snap to the edge, no reset of
//     y, no ItemNewRoom;
//   * a served slot with 0x100: TokyoSU's answer (Cleopatra 0x100019e0 ->
//     0x10017690, per type family and result) - yes goes on, no ends with 0.
// Only Cleopatra's build of TokyoSU registers 0x100, for 0x50 (ape), 0x108
// (Goon Stick), 0x160 (yeti), 0x1c8 (Lizard), 0x1e8 (Blue Guard) and 0x200
// (Mafia 2) - tools/tokyosu_objecthelper_slots.py. Its other CreatureVault
// callers (the census of 0x4419a0 constants) are Swat 0x1d8, Swat Plus 0x1e0,
// Mafia 0x1f0 and Scientist 0x1f8, which share the Blue Guard's control
// (0x100117e0) but register mask9 0xe2 / 0xe0: with that ObjectHelper they
// never climb or drop. The Swat is driven since log 875, the Swat Plus since
// 876, the Mafia since 878 and the Scientist since 879 (all four answered 0
// here), the Blue Guard since 877 (answered 1); Mafia 2 since 881 (its own control,
// 0x1000a8bf; answered 1). The earlier builds of
// TokyoSU run beside the old ObjectHelper only, so their ape, yeti and Goon
// Stick (no 0x100) keep the stock routine.
// Returns -1 (not served: stock), 0 (served without 0x100) or 1 (with it).
#define OBJECTHELPER_BUILD_VAULT_HOOK 33792
int32_t NGTokyoSUVaultService(ITEM_INFO *item) {
	static long objecthelper = -2;
	if (objecthelper == -2) {
		objecthelper = NGTokyoSUShippedFileSize("Plugin_ObjectHelper.dll");
	}
	if (objecthelper != OBJECTHELPER_BUILD_VAULT_HOOK) {
		return -1;
	}
	const int32_t family = NGTokyoSUServedFamily(item->object_number);
	if (family < 0) {
		return -1;
	}
	const bool asks = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE &&
	                  (family == 0x50 || family == 0x108 || family == 0x160 || family == 0x1c8 || family == 0x1e8 ||
	                   family == 0x200);
	return asks ? 1 : 0;
}

// mask9 0x020 / 0x040 / 0x080 (log 875): Plugin_ObjectHelper's three hooks
// for Cleopatra's six human types - Swat 0x1d8, Swat Plus 0x1e0, Blue Guard
// 0x1e8, Mafia 0x1f0, Mafia 2 0x200 (mask9 0xe2 / 0x1e2) and the Scientist
// 0x1f8 (0xe0); no other type of any build registers them. Only the 33792-byte
// ObjectHelper of Cleopatra's Tomb has the three stubs, and only Cleopatra's
// TokyoSU has the types; TokyoSU's flipeffect-3 answers are 0x1000178b (0x020:
// always yes), 0x100018ee (0x040) and 0x100018a7 (0x080).
static bool NGTokyoSUIsHumanFamily(int32_t family) {
	return family == TOKYOSU_NPC_TYPE_SWAT || family == TOKYOSU_NPC_TYPE_SWAT_PLUS || family == TOKYOSU_NPC_TYPE_BLUE_GUARD ||
	       family == TOKYOSU_NPC_TYPE_MAFIA || family == TOKYOSU_NPC_TYPE_SCIENTIST || family == TOKYOSU_NPC_TYPE_MAFIA2;
}

static bool NGTokyoSUAsksHumanServices(const ITEM_INFO *item) {
	return NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE && NGTokyoSUIsHumanFamily(NGTokyoSUServedFamily(item->object_number));
}

// 0x020, GetTargetOnLOS: the stub at 0x44D102 (`mov ax, 0ah / jmp
// [0x677602]`, handler 0x100025c0) sits where a laser-sight shot that hit an
// EXPLODABLE mesh shatters it (ShatterObject, the mesh bit cleared, sparks).
// For a slot it serves with the bit, and TokyoSU's yes: the item's hit points
// become 1 and HitTarget(item, hit, 1, 0) takes them - no shatter, the head
// stays on - then the exe goes on as after the shatter (0x44D47C, ebx = 1).
// Only a type whose category-8 word armed mesh 14 has an explodable mesh.
bool NGTokyoSULaserShotKills(const ITEM_INFO *item) {
	return NGTokyoSUAsksHumanServices(item);
}

// 0x040, GetAITarget: ObjectHelper turns the `je` after the GUARD test (exe
// 0x441F27, displacement 0x3f -> 0x3d) to a stub at 0x441F66 (`mov ax, 0bh`,
// handler 0x10002620; 0x441F64 becomes `jmp 0x441F9E`, the GUARD branch's own
// exit): with PATROL1 set and a slot it serves with the bit, TokyoSU's routine
// replaces the PATROL1 branch and GetAITarget returns (0x442218); otherwise
// the stock branch. TokyoSU's routine: alerted or hurt by Lara - the enemy is
// Lara, PATROL1 goes, and with AMBUSH also MODIFY and item_flags[3] =
// item_flags[2] (the first patrol point); the enemy an AI_PATROL1 within 640
// on each axis - reached_goal (the guard's control then acts on the point and
// moves item_flags[3] on to the next); else FindAITargetObject(AI_PATROL1).
// No patrol2 turn-about and no trigger test here: a one-way walk.
bool NGTokyoSUPatrolService(CREATURE_INFO *creature) {
	ITEM_INFO *item = &items[creature->item_num];
	if (!NGTokyoSUAsksHumanServices(item)) {
		return false;
	}
	ITEM_INFO *enemy = creature->enemy;
	const char *what;
	if (creature->alerted || creature->hurt_by_lara) { // `test cl, 11h`
		creature->enemy = lara_item;
		item->ai_bits &= ~PATROL1;
		if (item->ai_bits & AMBUSH) {
			item->ai_bits |= MODIFY;
			item->item_flags[3] = item->item_flags[2];
		}
		what = "alerted - Lara";
	} else if (enemy && enemy->object_number == AI_PATROL1) {
		if (abs(enemy->pos.x_pos - item->pos.x_pos) < 640 && abs(enemy->pos.y_pos - item->pos.y_pos) < 640 &&
		    abs(enemy->pos.z_pos - item->pos.z_pos) < 640) {
			creature->reached_goal = 1;
			what = "reached";
		} else {
			what = "walking";
		}
	} else {
		FindAITargetObject(creature, AI_PATROL1);
		what = "looked for";
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u item %d patrol (one-way): %s, number %d, enemy %d, ai_bits %#x\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), what, (int32_t)item->item_flags[3],
		        creature->enemy ? (int32_t)creature->enemy->object_number : -1, (uint32_t)item->ai_bits);
	}
	return true;
}

// 0x080, the level's AI pick-up (exe 0x45DF41..0x45DF50 in the loop of
// GetAIPickups): ObjectHelper keeps the `or` of the AI bit (0x45DF41 `or
// [eax], ebx`, 0x45DF43 `mov ebx, eax`) and puts a stub at 0x45DF45 (`mov ax,
// 0ch`, handler 0x10002670) over `item_flags[3] = ocb`: for a slot it serves
// with the bit, TokyoSU's routine instead - an AI_AMBUSH or AI_PATROL1 gives
// item_flags[2] AND item_flags[3] its OCB (the first patrol point, kept for
// the return), any other AI object nothing; then the AI object is taken (room
// 255) as before. Returns true when the stock `item_flags[3] = ocb` is not to
// run.
static bool NGTokyoSUAIPickupOCB(ITEM_INFO *item, const AIOBJECT *ai) {
	if (!NGTokyoSUAsksHumanServices(item)) {
		return false;
	}
	if (ai->object_number == AI_AMBUSH || ai->object_number == AI_PATROL1) {
		item->item_flags[2] = item->item_flags[3] = ai->trigger_flags;
	}
	return true;
}

// GetAIPickups (setup.cpp; exe 0x45DEC3..0x45DF5C) for the items of a TokyoSU
// slot the setup has just made intelligent. On the original the plugin sets
// the slot up when the level's objects are (CB_INIT_OBJECTS), before the
// items are initialised and before the level's AI pick-up, which then counts
// the slot as intelligent; this port sets it up afterwards (NGLevelSetup),
// so the pick-up the original made is made here, on the level-load pass, and
// only for a slot that was not intelligent before (a stock creature slot
// already had it - with 0x080 the port then gives item_flags[2] the OCB
// item_flags[3] holds, the case of one AI object; a borrowed stock slot is a
// test bed's, not a game's).
static void NGTokyoSUAIPickups(ITEM_INFO *item, bool slot_was_intelligent) {
	if (slot_was_intelligent) {
		if (NGTokyoSUAsksHumanServices(item) && (item->ai_bits & (AMBUSH | PATROL1))) {
			item->item_flags[2] = item->item_flags[3];
		}
		return;
	}
	item->ai_bits = 0; // `and dh, 0c1h`
	for (int32_t i = 0; i < nAIObjects; i++) {
		AIOBJECT *ai = &AIObjects[i];
		if (ai->x != item->pos.x_pos || ai->z != item->pos.z_pos || ai->room_number != item->room_number ||
		    ai->object_number >= AI_PATROL2 || ai->object_number < AI_GUARD) {
			continue;
		}
		item->ai_bits |= 1 << (ai->object_number - AI_GUARD);
		if (!NGTokyoSUAIPickupOCB(item, ai)) {
			item->item_flags[3] = ai->trigger_flags;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: item %d (slot %d) takes AI object %d (OCB %d): ai_bits %#x, "
			        "item_flags[2] %d [3] %d\n", (int32_t)(item - items), (int32_t)item->object_number,
			        (int32_t)ai->object_number, (int32_t)ai->trigger_flags, (uint32_t)item->ai_bits,
			        (int32_t)item->item_flags[2], (int32_t)item->item_flags[3]);
		}
		ai->room_number = 255;
	}
}

// The same for every item of a slot whose setup is done (log 1310).
static void NGTokyoSUSlotAIPickups(int32_t slot, bool slot_was_intelligent) {
	if (slot_was_intelligent || !objects[slot].intelligent)
		return;
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == slot)
			NGTokyoSUAIPickups(&items[i], false);
	}
}

// TokyoSU's answer, Cleopatra 0x10017690: may this type take this result?
bool NGTokyoSUVaultAnswer(ITEM_INFO *item, int32_t vault) {
	bool yes = false;
	switch (NGTokyoSUServedFamily(item->object_number)) {
		case 0x1e8: // Blue Guard, Mafia 2: the drops of four, three and two clicks and the three climbs
		case 0x200: // (0x1e8 said "the two mafias" until log 877 - Mafia 2 is 0x200, the Mafia 0x1f0 has no answer)
			yes = (vault >= -4 && vault <= -2) || (vault >= 2 && vault <= 4);
			break;
		case 0x108: // Goon Stick, yeti, Lizard: the four-click drop and the three climbs
		case 0x160:
		case 0x1c8:
			yes = vault == -4 || (vault >= 2 && vault <= 4);
			break;
		case 0x50: // ape: the two-click climb only
			yes = vault == 2;
			break;
		default:
			break;
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_VAULT")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_VAULT: gc=%u item %d (family %#x) vault %d -> %s\n", (uint32_t)GlobalCounter,
		        (int32_t)(item - items), NGTokyoSUServedFamily(item->object_number), vault, yes ? "yes" : "no");
	}
	return yes;
}

// mask9 bit 0x10: Evil Lara in state 8. She plays LARA's animations, whose
// death carries no KILL command, so the plugin has AnimateItem run one when
// such an animation ends - that is what deactivates a twin that fell to her
// death (her control then calls CreatureDie). K 0x100018d6.
bool NGTokyoSUAnimationEndKills(ITEM_INFO *item) {
	return item->current_anim_state == 8 && NGTokyoSUServedFamily(item->object_number) == 0xc0;
}

// Does the current level's script declare this slot as the given NPC type
// (any of the type's eight variants - see TOKYOSU_FAMILY)?
static bool NGTokyoSUIsDeclaredNPCSlot(int32_t slot, uint16_t npc_type) {
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		if (ng_tokyosu_slot_decl[i].slot != slot ||
		    TOKYOSU_FAMILY(ng_tokyosu_slot_decl[i].npc_type) != TOKYOSU_FAMILY(npc_type)) {
			continue;
		}
		if (ng_tokyosu_slot_decl[i].level == 0 || ng_tokyosu_slot_decl[i].level == gfCurrentLevel) {
			return true;
		}
	}
	return false;
}

// The declared types NGTokyoSUSetupDeclaredNPCSlots gives a setup of their own
// - every creature type this port drives except the gunman, whose setup is
// also the one an undeclared, GT_ENEMY_KILLED-watched ambush NPC gets. ONE
// list on purpose: three hand-kept copies had drifted to 7, 14 and 15 names
// (review round 2, entry 12), and the short one let the ambush setup stamp
// the gunman's control and stats over a watched tiger, hunter, bear, goon,
// giant rat, barracuda or Evil Lara.
static bool NGTokyoSUSlotHasOwnSetup(int32_t slot) {
	static const uint16_t own_setup[] = {
		TOKYOSU_NPC_TYPE_RAT, TOKYOSU_NPC_TYPE_DOG, TOKYOSU_NPC_TYPE_BOSS, TOKYOSU_NPC_TYPE_CENTAUR,
		TOKYOSU_NPC_TYPE_COWBOY, TOKYOSU_NPC_TYPE_HARPY, TOKYOSU_NPC_TYPE_PIERRE, TOKYOSU_NPC_TYPE_TIGER,
		TOKYOSU_NPC_TYPE_HUNTER, TOKYOSU_NPC_TYPE_BEAR, TOKYOSU_NPC_TYPE_GOON_SHOTGUN,
		TOKYOSU_NPC_TYPE_GIANT_RAT, TOKYOSU_NPC_TYPE_BARRACUDA, TOKYOSU_NPC_TYPE_EVIL_LARA,
		TOKYOSU_NPC_TYPE_LION, TOKYOSU_NPC_TYPE_LIONESS, TOKYOSU_NPC_TYPE_APE, TOKYOSU_NPC_TYPE_YETI,
		TOKYOSU_NPC_TYPE_PUMA, TOKYOSU_NPC_TYPE_MUMMY, TOKYOSU_NPC_TYPE_BAT,
		TOKYOSU_NPC_TYPE_CROW, TOKYOSU_NPC_TYPE_EAGLE, TOKYOSU_NPC_TYPE_CROCODILE, TOKYOSU_NPC_TYPE_ALLIGATOR,
		TOKYOSU_NPC_TYPE_WOLF, TOKYOSU_NPC_TYPE_LARSON, TOKYOSU_NPC_TYPE_MERC1, TOKYOSU_NPC_TYPE_GOON_SILENCER,
		TOKYOSU_NPC_TYPE_MONK, TOKYOSU_NPC_TYPE_TREX1, TOKYOSU_NPC_TYPE_TREX,
		TOKYOSU_NPC_TYPE_SPIDER, TOKYOSU_NPC_TYPE_BIG_SPIDER, TOKYOSU_NPC_TYPE_GOON_STICK,
		TOKYOSU_NPC_TYPE_DOG_TR2, TOKYOSU_NPC_TYPE_SKATE_KID, // not the Skate Board: no creature (log 863)
		TOKYOSU_NPC_TYPE_MISTER_T, TOKYOSU_NPC_TYPE_DUAL_GUN, TOKYOSU_NPC_TYPE_RIG_FLAMER,
		TOKYOSU_NPC_TYPE_KNIFETHROWER, TOKYOSU_NPC_TYPE_WINSTON, TOKYOSU_NPC_TYPE_MONSTER_BIRD,
		TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN, // not its statue: no creature (log 872)
		TOKYOSU_NPC_TYPE_SWORD_GUARDIAN, // not its statue: no creature (log 873)
		TOKYOSU_NPC_TYPE_LIZARD,         // not its Gas: an effect (log 874)
		TOKYOSU_NPC_TYPE_SWAT,           // log 875
		TOKYOSU_NPC_TYPE_SWAT_PLUS,      // log 876
		TOKYOSU_NPC_TYPE_BLUE_GUARD,     // log 877
		TOKYOSU_NPC_TYPE_MAFIA,          // log 878
		TOKYOSU_NPC_TYPE_SCIENTIST,      // log 879
		TOKYOSU_NPC_TYPE_MAFIA2,         // log 881
	};
	for (uint16_t type : own_setup) {
		if (NGTokyoSUIsDeclaredNPCSlot(slot, type))
			return true;
	}
	return false;
}

// Is this item a declared NPC of a type we actually DRIVE (rat/gunman/dog/boss)?
// NOTE: TOKYOSU_NPC_TYPE_EVIL_LARA is deliberately absent. This list gates
// HIDE-UNTIL-TRIGGERED, and the real engine does not hide the doppelganger -
// it is an ordinary visible item standing on its mirror pivot until its
// trigger fires, which is exactly what this port does without the entry.
// Only those are hidden until triggered: a declared type this port does not
// drive stays visible, because if the cat-2 record turns out to mean something
// other than "hostile NPC" for that type, hiding real scenery would be a worse
// failure than one frozen extra. (This named type 0x10 until the wolf was
// ported in log 850.) Type 0xc8 IS verified now (the "Violent Night" boss), so
// it joins the driven set.
// The Spear Guardian is not hidden either: its initialise (K 0x10010200) runs
// after InitialiseItem's INVISIBLE and makes it INACTIVE, so the statue is in
// view before its trigger (log 872). Nor the Sword Guardian, whose initialise
// (K 0x100115d0) does the same (log 873).
static bool NGTokyoSUIsImplementedDeclaredNPC(int32_t item_index) {
	int32_t slot = items[item_index].object_number;
	return NGTokyoSUIsDeclaredNPCSlot(slot, TOKYOSU_NPC_TYPE_GUNMAN) ||
	       (NGTokyoSUSlotHasOwnSetup(slot) && !NGTokyoSUIsDeclaredNPCSlot(slot, TOKYOSU_NPC_TYPE_EVIL_LARA) &&
	        !NGTokyoSUIsDeclaredNPCSlot(slot, TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN) &&
	        !NGTokyoSUIsDeclaredNPCSlot(slot, TOKYOSU_NPC_TYPE_SWORD_GUARDIAN));
}

// For the savegame cleared-body heal (NGIsNeverClearedFixture): an ANIMATING
// slot the current level runs as a TokyoSU creature CAN legitimately die, so
// its cleared-body records are genuine corpses, not pre-after_death-fix save
// damage. Without this exemption the heal resurrected every killed rat and
// gunman on reload (the cellar rats came back pristine at their authored
// spots).
bool NGTokyoSUIsDrivenNPCSlot(int32_t object_number) {
	if (NGTokyoSUIsDeclaredNPCSlot(object_number, TOKYOSU_NPC_TYPE_GUNMAN) || NGTokyoSUSlotHasOwnSetup(object_number)) {
		return true;
	}
	// A GT-deferred ambush NPC's slot counts even without a declaration.
	for (int32_t i = 0; i < ng_tokyosu_deferred_count; i++) {
		int32_t idx = ng_tokyosu_deferred[i];
		if (idx >= 0 && idx < level_items && items[idx].object_number == object_number) {
			return true;
		}
	}
	return false;
}

static bool NGTokyoSULevelUsesPlugin() {
	// strstr rather than exact match: the declared plugin string is
	// "Plugin_TokyoSU" in ABC, but be tolerant of a path/extension prefix.
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		char *name = NGGetPluginString((int16_t)i);
		if (name && strstr(name, "TokyoSU")) {
			return true;
		}
	}
	return false;
}

static bool NGIsAnimatingSlot(int32_t object_number) {
	return object_number >= ANIMATING1 && object_number <= ANIMATING16_MIP;
}

bool NGTokyoSUIsDeferredNPC(int32_t item_index) {
	for (int32_t i = 0; i < ng_tokyosu_deferred_count; i++) {
		if (ng_tokyosu_deferred[i] == item_index) {
			return true;
		}
	}
	return false;
}

// A pickup placed on top of a deferred NPC is that NPC's death drop (same
// criterion GetCarriedItems uses: matching X/Z, |dY| < 256, PickUpCollision).
static void NGTokyoSUCollectDropPickup(int32_t npc_index) {
	const ITEM_INFO *npc = &items[npc_index];
	for (int32_t i = 0; i < level_items; i++) {
		if (i == npc_index) {
			continue;
		}
		const ITEM_INFO *pu = &items[i];
		if (objects[pu->object_number].collision != PickUpCollision) {
			continue;
		}
		if (pu->pos.x_pos != npc->pos.x_pos || pu->pos.z_pos != npc->pos.z_pos ||
		    abs(pu->pos.y_pos - npc->pos.y_pos) >= 256) {
			continue;
		}
		// De-dup (a pickup could match, defensively).
		bool seen = false;
		for (int32_t j = 0; j < ng_tokyosu_drop_pickup_count; j++) {
			if (ng_tokyosu_drop_pickup[j] == i) { seen = true; break; }
		}
		if (seen) {
			continue;
		}
		if (ng_tokyosu_drop_pickup_count >= MAX_TOKYOSU_DROP_PICKUPS) {
			NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: too many drop pickups; item %d visible early", i);
			return;
		}
		ng_tokyosu_drop_owner[ng_tokyosu_drop_pickup_count] = npc_index;
		ng_tokyosu_drop_pickup[ng_tokyosu_drop_pickup_count++] = i;
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: deferred drop pickup item %d (slot %d) carried by NPC %d\n",
			        i, pu->object_number, npc_index);
		}
	}
}

void NGTokyoSUScanDeferredNPCs() {
	ng_tokyosu_deferred_count = 0;
	ng_tokyosu_drop_pickup_count = 0;
	// The plugin resets these with its tables (ABC 0x1000161a writes -1 into
	// the killer type); neither is saved - a flinch lasts five frames and a
	// kill scene ends in a reload.
	ng_tokyosu_flinch_frames = 0;
	ng_tokyosu_flinch_quadrant = -1;
	ng_tokyosu_flinch_hit_frame = 0;
	ng_tokyosu_killer_type = -1;

	if (gfCurrentLevel >= MAX_NG_LEVELS) {
		return;
	}
	if (!NGTokyoSULevelUsesPlugin()) {
		return;
	}

	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	if (!records || !records->global_trigger_table) {
		return;
	}

	// A GT_ENEMY_KILLED GlobalTrigger names, in its parameter, the NGLE id of
	// an enemy the level watches for death. A raw ANIMATING cannot die, so an
	// ANIMATING item watched this way is a plugin-driven creature (a TokyoSU
	// NPC). Its appearance is scripted (ActionNG 43), so it must stay hidden
	// until then - collect it.
	for (int32_t i = 0; i < records->global_trigger_count; i++) {
		const NG_GLOBAL_TRIGGER &gt = records->global_trigger_table[i].record;
		if (gt.type != GT_ENEMY_KILLED) {
			continue;
		}

		int32_t ngle_id = gt.parameter;
		if (ngle_id < 0 || ngle_id >= NG_SCRIPT_ID_TABLE_SIZE) {
			continue;
		}
		int32_t item_index = ng_script_id_table[ngle_id].script_index;
		if (item_index < 0 || item_index >= level_items) {
			continue;
		}
		if (!NGIsAnimatingSlot(items[item_index].object_number)) {
			continue;
		}
		if (NGTokyoSUIsDeferredNPC(item_index)) {
			continue; // two GTs can watch one NPC
		}

		if (ng_tokyosu_deferred_count >= MAX_TOKYOSU_DEFERRED_NPCS) {
			NGLog(NG_LOG_TYPE_ERROR,
			      "TokyoSU: more than %d deferred NPCs; item %d will be visible early",
			      MAX_TOKYOSU_DEFERRED_NPCS, item_index);
			break;
		}
		ng_tokyosu_deferred[ng_tokyosu_deferred_count++] = item_index;

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: deferred NPC item %d (slot %d, NGLE %d)\n",
			        item_index, items[item_index].object_number, ngle_id);
		}

		NGTokyoSUCollectDropPickup(item_index);
	}
}

// True once the ambush has revealed this NPC: it is active, or carries the
// trigger code-bits, or has already died (IFL_CLEARBODY survives a savegame,
// so a killed NPC still reads as triggered after a reload).
// ALL FIVE code bits, as tomb4 itself asks before it activates anything
// (TestTriggers: `(flags & IFL_CODEBITS) == IFL_CODEBITS`). An NPC whose
// trigger is one of several that must all be stepped on carries SOME bits
// long before it appears; counting that as "triggered" (as this did until log
// 764) left it out of the re-seed and the re-hide after a reload - it kept
// the pose and hit points level-load gave the slot before it was a creature.
static bool NGTokyoSUNPCIsTriggered(const ITEM_INFO *item) {
	return item->active || (item->flags & IFL_CODEBITS) == IFL_CODEBITS || (item->flags & IFL_CLEARBODY);
}

// Re-assert that a TokyoSU NPC restored from a CLEARED-BODY savegame record is
// actually dead.
//
// A cleared-body record is a BARE MARKER (savegame.cpp's `packed & 0x2000`
// branch): no position, no animation, and no HIT POINTS. The restore calls
// KillItem, sets ITEM_DEACTIVATED | IFL_INVISIBLE and leaves everything else at
// whatever level-load put there - which, for these slots, is the FULL hit points
// and idle animation that NGTokyoSUSetupDeclaredNPCSlots seeded during the
// pre-restore NGLevelSetup pass. The corpse therefore comes back healthy.
//
// For a stock creature that is harmless, because `obj->intelligent` makes
// TestTriggers' TO_OBJECT case refuse to re-activate a DEACTIVATED item. Until
// log 851 every declared TokyoSU NPC here was NON-intelligent (log 456), so it
// had no such protection and the level's own trigger could hand the corpse
// straight back to its control as a live enemy (the slots carry the plugin's
// `intelligent` since log 851; this stays for the cleared body's pose and
// health). Kitten4's centaurs are HEAVY-triggered by a boulder chain that
// re-runs from the start after every reload, which is exactly how a
// killed centaur was seen to return (log 456).
//
// Parking it on the death animation's last frame matters as much as the hit
// points: with hp 0 but an IDLE animation, a re-activated corpse would restart
// its whole death sequence and explode a second time.
static void NGTokyoSUReassertCorpse(int32_t item_index, int32_t death_anim_rel) {
	ITEM_INFO *item = &items[item_index];
	item->after_death = 1;
	item->hit_points = 0;
	item->status = ITEM_DEACTIVATED;

	if (death_anim_rel >= 0 && objects[item->object_number].loaded) {
		int16_t death_anim = (int16_t)(objects[item->object_number].anim_index + death_anim_rel);
		item->anim_number = death_anim;
		item->frame_number = anims[death_anim].frame_end;
		item->current_anim_state = anims[death_anim].current_anim_state;
		item->goal_anim_state = item->current_anim_state;
		item->required_anim_state = 0;
	}
}

// True if this item is a corpse that must not be run as a creature again. Call
// at the top of a TokyoSU control: KillItem sets IFL_CLEARBODY on every level
// item it removes, so this is set both by our own death path and by the
// savegame restore, and nothing legitimate ever clears it.
static bool NGTokyoSUIsCorpse(const ITEM_INFO *item) {
	return (item->flags & IFL_CLEARBODY) != 0;
}

// Drop this NPC's carried pickups at its (death) position, mirroring CreatureDie
// for a native carried item. Idempotent: a pickup is only revealed while it is
// still hidden, so this may be called every frame after death without harm.
static void NGTokyoSURevealDropsForNPC(int32_t npc_index) {
	ITEM_INFO *npc = &items[npc_index];
	for (int32_t i = 0; i < ng_tokyosu_drop_pickup_count; i++) {
		if (ng_tokyosu_drop_owner[i] != npc_index) {
			continue;
		}
		int32_t pu_index = ng_tokyosu_drop_pickup[i];
		if (pu_index < 0 || pu_index >= level_items) {
			continue;
		}
		ITEM_INFO *pu = &items[pu_index];
		if (pu->status != ITEM_INVISIBLE) {
			continue; // already dropped or collected
		}

		int16_t room_number = npc->room_number;
		pu->pos.x_pos = (npc->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
		pu->pos.z_pos = (npc->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
		pu->pos.y_pos = GetHeight(GetFloor(pu->pos.x_pos, npc->pos.y_pos, pu->pos.z_pos, &room_number),
		                          pu->pos.x_pos, npc->pos.y_pos, pu->pos.z_pos);
		pu->pos.y_pos -= GetBoundsAccurate(pu)[3];
		ItemNewRoom((int16_t)pu_index, npc->room_number);
		pu->flags |= IFL_TRIGGERED;
		pu->status = ITEM_INACTIVE; // visible + collectable again

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: NPC %d dropped pickup item %d (slot %d)\n",
			        npc_index, pu_index, pu->object_number);
		}
	}
}

// Gib a TokyoSU NPC (an explosive kill - grenade launcher / rocket) instead of
// letting it run its death animation. The original TR grenade launcher blows
// enemies to pieces; native intelligent enemies do this via CreatureDie(explode)
// in DoGrenadeDamageOnBaddie, and so does this. The carried-pickup drop comes
// first - the death-anim path would do it at ACMD_KILL, and these NPCs carry
// co-located hidden pickups, not native carried_item, so CreatureDie's own
// DropBaddyPickups is a no-op for them. Then CreatureDie explodes the meshes,
// frees the AI slot and removes the item. The reveal is idempotent, so a
// multi-hit blast cannot double-drop.
void NGTokyoSUGibNPC(int32_t npc_index) {
	if (npc_index < 0 || npc_index >= level_items) {
		return;
	}
	NGTokyoSURevealDropsForNPC(npc_index);
	CreatureDie((int16_t)npc_index, true);
}

// One shot of a TokyoSU gun creature: the plugin's shared helper (ABC build
// 0x100132f0, Kitten 0x100128f0), called with the BITE_INFO in esi, the item
// in edi and the AI_INFO in ebx.
//
//     GetJointAbsPosition(item, &pos, gun->mesh_num)    ; 0x45f160
//     TriggerDynamic(pos, 13, 128, 128, 128)            ; 0x435bf0
//     return ShotLara(item, info, gun, extra_rotation, damage) ; 0x40b110
//
// The answer is ShotLara's: whether the target could be shot at at all.
static int32_t NGTokyoSUGunShot(ITEM_INFO *item, AI_INFO *info, BITE_INFO *gun,
                                int16_t extra_rotation, int32_t damage) {
	PHD_VECTOR pos;
	pos.x = gun->x;
	pos.y = gun->y;
	pos.z = gun->z;
	GetJointAbsPosition(item, &pos, gun->mesh_num);
	TriggerDynamic(pos.x, pos.y, pos.z, 13, 128, 128, 128);
	return ShotLara(item, info, gun, extra_rotation, damage);
}

// The plugin's enemy choice for the mercenaries and the monk (log 856): K
// 0x100129c0, ABC 0x100133c0 (the item number in ecx, a byte argument "is a
// monk"), Cleopatra 0x10017790 (both on the stack). A mercenary (argument 0)
// looks for monks (family 0x158), a monk for either mercenary family (0x140,
// 0x148), among the creatures that hold an AI slot, and takes the nearest;
// Lara instead when she is nearer and may be attacked (always for a
// mercenary; for a monk once monks attack Lara). With none found: Lara, or
// no enemy for a monk while monks leave her alone.
//   K / ABC: the candidate SLOTS are those of the eight types of each family
//     (the type -> slot table, ABC 0x10020748); distances are raw squares,
//     compared unsigned (they can wrap beyond ~37000 units on an axis).
//   Cleopatra: a candidate is any creature whose slot's TYPE is of the
//     family; distances are squares of (d >> 6), compared signed; and the
//     current enemy, if it is still ITEM_ACTIVE, is kept when its distance is
//     at least the new choice's + 0x400000 - in practice never.
// Until log 856 the port gave the gunman Lara every frame, which is what this
// returns while no monk is declared (as in every installed game).
static void NGTokyoSUChooseEnemy(int16_t item_number, bool is_monk) {
	ITEM_INFO *item = &items[item_number];
	CREATURE_INFO *creature = (CREATURE_INFO*)item->data;
	if (!creature) {
		return;
	}
	const bool late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE;
	const bool may_attack_lara = !is_monk || ng_tokyosu_monks_attack_lara;

	// The candidate slots of the K / ABC builds: the slot of each type.
	int32_t slots[16];
	int32_t nslots = 0;
	if (!late) {
		const int32_t first[2] = { is_monk ? TOKYOSU_NPC_TYPE_MERC1 : TOKYOSU_NPC_TYPE_MONK,
		                           is_monk ? TOKYOSU_NPC_TYPE_GUNMAN : -1 };
		for (int32_t f = 0; f < 2; f++) {
			if (first[f] < 0) {
				continue;
			}
			for (int32_t i = 0; i < 8; i++) {
				const NGTokyoSUSlotDecl *d = NGTokyoSUFindDeclByType(first[f] + i);
				slots[nslots++] = d ? d->slot : -1;
			}
		}
	}

	ITEM_INFO *target = NULL;
	int64_t best = late ? 0x7fffffff : 0x7fffffffu;
	for (int32_t s = 0; s < MAXIMUM_BADDIES; s++) {
		const int16_t other = baddie_slots[s].item_num;
		if (other == NO_ITEM || other == item_number) {
			continue;
		}
		ITEM_INFO *cand = &items[other];
		bool match = false;
		if (late) {
			const int32_t object = cand->object_number;
			if (object >= 0 && object < NUMBER_OBJECTS && ng_tokyosu_slot_type_plus1[object]) {
				const int32_t family = TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[object] - 1);
				match = is_monk ? (family == TOKYOSU_NPC_TYPE_MERC1 || family == TOKYOSU_NPC_TYPE_GUNMAN)
				                : family == TOKYOSU_NPC_TYPE_MONK;
			}
		} else {
			for (int32_t i = 0; i < nslots && !match; i++) {
				match = slots[i] >= 0 && cand->object_number == slots[i];
			}
		}
		if (!match) {
			continue;
		}
		int64_t dist;
		if (late) {
			const int32_t dx = (cand->pos.x_pos - item->pos.x_pos) >> 6;
			const int32_t dy = (cand->pos.y_pos - item->pos.y_pos) >> 6;
			const int32_t dz = (cand->pos.z_pos - item->pos.z_pos) >> 6;
			dist = (int32_t)((uint32_t)(dx * dx) + (uint32_t)(dy * dy) + (uint32_t)(dz * dz));
		} else {
			const uint32_t dx = (uint32_t)(cand->pos.x_pos - item->pos.x_pos);
			const uint32_t dy = (uint32_t)(cand->pos.y_pos - item->pos.y_pos);
			const uint32_t dz = (uint32_t)(cand->pos.z_pos - item->pos.z_pos);
			dist = (uint32_t)(dx * dx + dy * dy + dz * dz); // 32-bit, wraps as the DLL's imul
		}
		if (dist < best) {
			best = dist;
			target = cand;
		}
	}

	if (!target) {
		creature->enemy = may_attack_lara ? lara_item : NULL;
		return;
	}
	if (may_attack_lara) {
		int64_t lara_dist;
		if (late) {
			const int32_t dx = (lara_item->pos.x_pos - item->pos.x_pos) >> 6;
			const int32_t dy = (lara_item->pos.y_pos - item->pos.y_pos) >> 6;
			const int32_t dz = (lara_item->pos.z_pos - item->pos.z_pos) >> 6;
			lara_dist = (int32_t)((uint32_t)(dx * dx) + (uint32_t)(dy * dy) + (uint32_t)(dz * dz));
		} else {
			const uint32_t dx = (uint32_t)(lara_item->pos.x_pos - item->pos.x_pos);
			const uint32_t dy = (uint32_t)(lara_item->pos.y_pos - item->pos.y_pos);
			const uint32_t dz = (uint32_t)(lara_item->pos.z_pos - item->pos.z_pos);
			lara_dist = (uint32_t)(dx * dx + dy * dy + dz * dz);
		}
		if (lara_dist < best) {
			best = lara_dist;
			target = lara_item;
		}
	}
	if (late && creature->enemy && creature->enemy->status == ITEM_ACTIVE) {
		ITEM_INFO *cur = creature->enemy;
		const int32_t dx = (cur->pos.x_pos - item->pos.x_pos) >> 6;
		const int32_t dy = (cur->pos.y_pos - item->pos.y_pos) >> 6;
		const int32_t dz = (cur->pos.z_pos - item->pos.z_pos) >> 6;
		const int32_t cur_dist = (int32_t)((uint32_t)(dx * dx) + (uint32_t)(dy * dy) + (uint32_t)(dz * dz));
		if (cur_dist >= (int32_t)((uint32_t)best + 0x400000u)) {
			return; // Cleopatra 0x10017bb0: the current enemy stays
		}
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") && target != creature->enemy) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u item %d (%s) takes item %d as its enemy%s\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, is_monk ? "monk" : "mercenary",
		        (int32_t)(target - items), target == lara_item ? " (Lara)" : "");
	}
	creature->enemy = target;
}

// The gunman's control: a transcription of Plugin_TokyoSU's "Mercenary 2"
// (ABC build 0x100093c0), state by state - see the constants at the top of
// the file for the state list. Installed on the slot by the declaration
// (customize value 2, type 0x148) and, as before, on the slot of an
// undeclared GT_ENEMY_KILLED-watched ambush NPC; items in the slot that are
// neither fall back to the stock animating-object control.
//
// What is the port's and not the plugin's: the AI slot is also taken on the
// first tick (an NPC woken by another path than TO_OBJECT may have none yet),
// and the death drops are revealed here at the KILL command.
//
// The plugin's enemy choice (0x100133c0, argument 0) prefers the nearest
// creature of type family 0x158 ("Monk 1", who fights the mercenaries) when
// one is closer than Lara - NGTokyoSUChooseEnemy, transcribed with the monk in
// log 856 (until then the enemy was Lara, which is what it still returns in
// every installed game: none declares a monk).
static void NGTokyoSUNPCControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!NGTokyoSUIsDeferredNPC(item_number) &&
	    !NGTokyoSUIsDeclaredNPCSlot(item->object_number, TOKYOSU_NPC_TYPE_GUNMAN)) {
		ControlAnimatingSlots(item_number);
		return;
	}

	if (!CreatureActive(item_number)) {
		return;
	}

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1)) {
			return; // no free slot this frame; retry next
		}
	}

	CREATURE_INFO *merc = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0, torso = 0;

	// One random number a frame, drawn before anything else (0x100094f1) - a
	// dying gunman draws it too - and shared by every decision below.
	const int32_t random = GetRandomControl();

	if (item->hit_points <= 0) {
		// 0x10009504
		if (item->current_anim_state != TSMERC_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSMERC_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSMERC_STATE_DEATH;
		}
	} else {
		NGTokyoSUChooseEnemy(item_number, false); // 0x100133c0, argument 0 (log 856)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, merc->maximum_turn);

		const int32_t state = item->current_anim_state;
		switch (state) {
			case TSMERC_STATE_STOP: // 0x100095a6
				merc->maximum_turn = 0;
				if (info.ahead)
					head = info.angle;

				if (merc->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSMERC_STATE_RUN;
				} else if (Targetable(item, &info)) {
					if (info.distance > TSMERC_WALK_RANGE && random < 0x4000)
						item->goal_anim_state = TSMERC_STATE_WALK;
					else if (random < 0x2000)
						item->goal_anim_state = TSMERC_STATE_SHOOT_A;
					else if (random < 0x5000)
						item->goal_anim_state = TSMERC_STATE_SHOOT_B;
					else
						item->goal_anim_state = TSMERC_STATE_KNEEL_AIM;
				} else if (merc->mood != BORED_MOOD) {
					item->goal_anim_state = TSMERC_STATE_RUN;
				} else if (!info.ahead || random < 0x100) {
					item->goal_anim_state = TSMERC_STATE_WALK;
				}
				break;

			case TSMERC_STATE_WALK: // 0x1000965a
				merc->maximum_turn = TSMERC_TURN_WALK;
				if (info.ahead)
					head = info.angle;

				if (merc->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSMERC_STATE_RUN;
				} else if (Targetable(item, &info)) {
					if (info.distance < TSMERC_WALK_RANGE || info.zone_number == info.enemy_zone || random < 0x400)
						item->goal_anim_state = TSMERC_STATE_STOP;
					else
						item->goal_anim_state = TSMERC_STATE_WALK_AIM;
				} else if (merc->mood != BORED_MOOD) {
					item->goal_anim_state = TSMERC_STATE_RUN;
				} else if (info.ahead && random < 0x400) {
					item->goal_anim_state = TSMERC_STATE_STOP;
				}
				break;

			case TSMERC_STATE_RUN: // 0x100096f4
				merc->maximum_turn = TSMERC_TURN_RUN;
				tilt = (int16_t)(angle / 2); // cdq / sub / sar: toward zero
				if (info.ahead)
					head = info.angle;

				if (merc->mood != ESCAPE_MOOD && (merc->mood == BORED_MOOD || Targetable(item, &info)))
					item->goal_anim_state = TSMERC_STATE_STOP;
				break;

			case TSMERC_STATE_WALK_AIM: // 0x1000974e - the animation leads on
			case TSMERC_STATE_AIM_A:
			case TSMERC_STATE_AIM_B:
				merc->flags = 0;
				if (info.ahead)
					torso = info.angle;
				break;

			case TSMERC_STATE_SHOOT_A: // 0x10009769
			case TSMERC_STATE_SHOOT_B:
			case TSMERC_STATE_KNEEL_SHOOT:
				if (info.ahead)
					torso = info.angle;

				if (!merc->flags) {
					const int32_t word = state == TSMERC_STATE_SHOOT_A ? TSMERC_DAMAGE_SHOOT_A :
					                     state == TSMERC_STATE_SHOOT_B ? TSMERC_DAMAGE_SHOOT_B : TSMERC_DAMAGE_KNEEL_SHOOT;
					const int32_t damage =
					    NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_GUNMAN, word, TSMERC_DEFAULT_DAMAGE);
					if (!NGTokyoSUGunShot(item, &info, &tokyosu_gun, torso, damage) || random < 0x2000)
						item->goal_anim_state = TSMERC_STATE_STOP;
					item->fired_weapon = 2;
					merc->flags = 1;
				}
				break;

			case TSMERC_STATE_WALK_SHOOT_A: // 0x100097e7
				if (info.ahead)
					torso = info.angle;

				if (merc->flags != 1) {
					const int32_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_GUNMAN,
					                                               TSMERC_DAMAGE_WALK_SHOOT_A, TSMERC_DEFAULT_DAMAGE);
					if (!NGTokyoSUGunShot(item, &info, &tokyosu_gun, torso, damage))
						item->goal_anim_state = TSMERC_STATE_WALK;
					item->fired_weapon = 2;
					merc->flags = 1;
				}
				if (info.distance < TSMERC_WALK_RANGE)
					item->goal_anim_state = TSMERC_STATE_WALK;
				break;

			case TSMERC_STATE_WALK_SHOOT_B: // 0x1000988d
				if (info.ahead)
					torso = info.angle;

				if (merc->flags != 2) {
					const int32_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_GUNMAN,
					                                               TSMERC_DAMAGE_WALK_SHOOT_B, TSMERC_DEFAULT_DAMAGE);
					if (!NGTokyoSUGunShot(item, &info, &tokyosu_gun, torso, damage))
						item->goal_anim_state = TSMERC_STATE_WALK;
					item->fired_weapon = 2;
					merc->flags = 2;
				}
				if (info.distance < TSMERC_WALK_RANGE)
					item->goal_anim_state = TSMERC_STATE_WALK;
				break;

			case TSMERC_STATE_KNEEL_AIM: // 0x10009859
				merc->flags = 0;
				if (info.ahead)
					torso = info.angle;
				item->goal_anim_state = Targetable(item, &info) ? TSMERC_STATE_KNEEL_SHOOT : TSMERC_STATE_STOP;
				break;

			default: // 11, and anything outside 1..13: nothing
				break;
		}

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_GUNMAN")) {
			fprintf(stderr, "GUNMAN: gc=%u item %d state %d -> goal %d anim %d frame %d mood %d dist %d ahead %d "
			        "flags %d fired %d hp %d lara_hp %d\n",
			        (uint32_t)GlobalCounter, (int32_t)item_number, state, (int32_t)item->goal_anim_state,
			        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
			        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)merc->mood,
			        info.distance, info.ahead ? 1 : 0, (int32_t)merc->flags, (int32_t)item->fired_weapon,
			        (int32_t)item->hit_points, (int32_t)lara_item->hit_points);
		}
	}

	// 0x100098f3. Joint 0 is the torso (bone 6), joint 1 the head (bone 8);
	// the tilt reaches CreatureTilt only - CreatureAnimation is given 0.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	// The death animation ends with an ACMD_KILL command, which leaves the item
	// ITEM_DEACTIVATED and starts the corpse fade (after_death; the slot is
	// intelligent since log 851, as the plugin makes it). Drop this NPC's
	// carried pickups to coincide with the corpse. CreatureDie (reached from the same
	// CreatureAnimation call) has just removed the item from the active list, so
	// this is the final frame the control runs and the only chance to do either.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The rat's control: a transcription of Plugin_TokyoSU's "Mouse" (ABC build
// 0x1000d090), state by state - see the constants at the top of the file.
// There is no scenery fallback: the level's script declares the WHOLE slot.
//
// The port's and not the plugin's: the AI slot is also taken on the first tick,
// and the death drops are revealed here at the KILL command.
static void NGTokyoSURatControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	CREATURE_INFO *rat = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	// One random number a frame, drawn before the hit-point test (0x1000d0dc)
	// and shared by every decision below.
	const int32_t random = GetRandomControl();

	if (item->hit_points <= 0) {
		// 0x1000d11d
		if (item->current_anim_state != TSRAT_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSRAT_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSRAT_STATE_DEATH;
		}
	} else {
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, rat->maximum_turn);

		const bool idle = rat->mood == BORED_MOOD || rat->mood == STALK_MOOD;
		const int32_t state = item->current_anim_state;

		switch (state) {
			case TSRAT_STATE_WAIT2: // 0x1000d1c0
				if (idle) {
					if (random < TSRAT_WAIT1_CHANCE)
						item->required_anim_state = TSRAT_STATE_WAIT1;
					else if (random > TSRAT_WAIT2_CHANCE)
						item->required_anim_state = TSRAT_STATE_RUN;
				} else if (info.distance < TSRAT_BITE_RANGE) {
					item->required_anim_state = TSRAT_STATE_ATTACK;
				} else {
					item->required_anim_state = TSRAT_STATE_RUN;
				}

				if (item->required_anim_state)
					item->goal_anim_state = TSRAT_STATE_STOP;
				break;

			case TSRAT_STATE_STOP: // 0x1000d225
				rat->maximum_turn = 0;
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				break;

			case TSRAT_STATE_RUN: // 0x1000d241
				rat->maximum_turn = TSRAT_TURN;
				if (idle) {
					if (random < TSRAT_WAIT1_CHANCE) {
						item->goal_anim_state = TSRAT_STATE_STOP;
						item->required_anim_state = TSRAT_STATE_WAIT1;
					} else if (random < TSRAT_WAIT2_CHANCE) {
						item->goal_anim_state = TSRAT_STATE_STOP;
					}
				} else if (info.ahead && info.distance < TSRAT_BITE_RANGE) {
					item->goal_anim_state = TSRAT_STATE_STOP;
				}
				break;

			case TSRAT_STATE_ATTACK: // 0x1000d2a3
				rat->maximum_turn = TSRAT_TURN;
				if (!item->required_anim_state && (item->touch_bits & TSRAT_TOUCH)) {
					CreatureEffect(item, &tokyosu_rat_bite, DoBloodSplat);
					lara_item->hit_points -=
					    NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_RAT, 0, TSRAT_DAMAGE);
					lara_item->hit_status = 1;
					item->required_anim_state = TSRAT_STATE_STOP;
				}
				break;

			case TSRAT_STATE_WAIT1: // 0x1000d2fc
				rat->maximum_turn = 0;
				if (random < TSRAT_WAIT1_CHANCE)
					item->goal_anim_state = TSRAT_STATE_STOP;
				break;

			default:
				break;
		}

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_RAT")) {
			fprintf(stderr, "RAT: gc=%u item %d state %d -> goal %d required %d anim %d frame %d mood %d dist %d ahead %d "
			        "touch %#x hp %d lara_hp %d\n",
			        (uint32_t)GlobalCounter, (int32_t)item_number, state, (int32_t)item->goal_anim_state,
			        (int32_t)item->required_anim_state,
			        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
			        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)rat->mood,
			        info.distance, info.ahead ? 1 : 0, (uint32_t)item->touch_bits,
			        (int32_t)item->hit_points, (int32_t)lara_item->hit_points);
		}
	}

	// 0x1000d314: one joint, the head (bone 3).
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	// ACMD_KILL's after_death assignment is gated on obj->intelligent, which
	// stays clear to keep the savegame item-stream layout stable - latch it
	// ourselves on the death frame, same as the gunman control, and drop any
	// carried pickups at the corpse.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The per-item control for a TokyoSU dog-family quadruped (customize NPC type
// 0x18): a faithful port of the DLL's control at 0x1000e8c0 (itself the
// classic TR3 dog state machine), driven onto the slot's own animation graph.
// Like the rat there is no scenery fallback - the level's script declared the
// whole slot an NPC, and the install is already scoped to declaring levels.
static void NGTokyoSUDogControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// An NPC woken by another path than TO_OBJECT may have no baddie slot
	// yet; take one on the first active tick, as the other NPCs do.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_DOG);
	CREATURE_INFO *dog = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSDOG_STATE_DEATH) {
			// The DLL picks between the two death anims with a random
			// quotient whose third value would land on the rel-11 attack
			// anim (no ACMD_KILL, so the corpse would never clear) about 1%
			// of the time - an upstream bug, clamped away here.
			item->anim_number = objects[item->object_number].anim_index +
			                    TSDOG_DEATH_ANIM_REL + ((GetRandomControl() >> 14) & 1);
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSDOG_STATE_DEATH;
		}
	} else {
		dog->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, dog->maximum_turn);

		int16_t dmg_lunge = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSDOG_DEFAULT_DAMAGE;
		int16_t dmg_leap  = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSDOG_DEFAULT_DAMAGE;
		int16_t dmg_bite  = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSDOG_DEFAULT_DAMAGE;

		switch (item->current_anim_state) {
			case TSDOG_STATE_STOP:
				dog->maximum_turn = 0;
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				else if (item->touch_bits & TSDOG_TOUCH_BITS)
					item->goal_anim_state = TSDOG_STATE_BITE;
				else if (info.bite && info.distance < TSDOG_BITE_RANGE)
					item->goal_anim_state = TSDOG_STATE_BITE;
				else if (info.bite && info.distance < TSDOG_LUNGE_RANGE)
					item->goal_anim_state = TSDOG_STATE_LUNGE;
				else if (dog->mood == BORED_MOOD)
					item->goal_anim_state = TSDOG_STATE_WALK;
				else
					item->goal_anim_state = TSDOG_STATE_RUN;
				break;

			case TSDOG_STATE_WALK:
				dog->maximum_turn = DEGREES_TO_ROTATION(1);
				if (dog->mood != BORED_MOOD) {
					item->goal_anim_state = TSDOG_STATE_STOP;
				} else if (info.ahead && GetRandomControl() < TSDOG_BARK_CHANCE) {
					item->goal_anim_state = TSDOG_STATE_STOP;
					item->required_anim_state = TSDOG_STATE_BARK;
				}
				break;

			case TSDOG_STATE_RUN:
				dog->maximum_turn = DEGREES_TO_ROTATION(4);
				tilt = angle;
				if (item->touch_bits & TSDOG_TOUCH_BITS) {
					item->goal_anim_state = TSDOG_STATE_STOP;
				} else if (info.bite && info.distance < TSDOG_LUNGE_RANGE) {
					// Only re-decide while still committed to running (the
					// DLL bails out entirely once a goal is queued).
					if (item->goal_anim_state == TSDOG_STATE_RUN) {
						if (GetRandomControl() < 0x2000)
							item->goal_anim_state = TSDOG_STATE_STOP;
						else
							item->goal_anim_state = TSDOG_STATE_LEAP;
					}
				} else if (info.ahead && dog->mood != ESCAPE_MOOD &&
				           GetRandomControl() < TSDOG_BARK_CHANCE) {
					item->goal_anim_state = TSDOG_STATE_STOP;
					item->required_anim_state = TSDOG_STATE_BARK;
				} else if (dog->mood == BORED_MOOD) {
					item->goal_anim_state = TSDOG_STATE_STOP;
				}
				break;

			case TSDOG_STATE_LUNGE:
				tilt = angle;
				if (!item->required_anim_state && info.ahead &&
				    (item->touch_bits & TSDOG_TOUCH_BITS)) {
					CreatureEffect(item, &tokyosu_dog_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_lunge;
					lara_item->hit_status = 1;
					item->required_anim_state = TSDOG_STATE_STOP;
				}
				break;

			case TSDOG_STATE_LEAP:
				tilt = angle;
				if (!item->required_anim_state && info.ahead &&
				    (item->touch_bits & TSDOG_TOUCH_BITS)) {
					CreatureEffect(item, &tokyosu_dog_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_leap;
					lara_item->hit_status = 1;
					item->required_anim_state = TSDOG_STATE_RUN;
				}
				break;

			case TSDOG_STATE_BITE:
				tilt = angle;
				if (!item->required_anim_state && info.ahead &&
				    (item->touch_bits & TSDOG_TOUCH_BITS)) {
					CreatureEffect(item, &tokyosu_dog_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_bite;
					lara_item->hit_status = 1;
					item->required_anim_state = TSDOG_STATE_STOP;
				}
				break;

			default: // DEATH marker / BARK: the animation resolves on its own
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, tilt);

	// Drop any carried pickups on the death frame, as the other TokyoSU NPCs.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The per-item control for the "Violent Night" boss (customize NPC type 0xc8):
// a faithful port of the DLL's control at 0x10002640, driven onto slot 427's
// own animation graph. Like the other declared NPCs there is no scenery
// fallback (the script declared the whole slot an NPC) and the same port
// conventions hold: drop reveal at the KILL, EnableBaddieAI on first tick. The entrance leap (states 8/9) is deferred -
// see the TSBOSS_ constants for why - so this drives states 1-7 + death only.
static void NGTokyoSUBossControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// An NPC woken by another path than TO_OBJECT may have no baddie slot
	// yet; take one on the first active tick, as the other NPCs do.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_BOSS);
	CREATURE_INFO *boss = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0;

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSBOSS_STATE_DEATH) {
			// One long collapse animation (rel 13) carrying ACMD_KILL at its
			// end; explosive kills gib instead via the generic NGTokyoSUGibNPC.
			item->anim_number = objects[item->object_number].anim_index + TSBOSS_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSBOSS_STATE_DEATH;
		}
	} else {
		boss->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;   // the head bone (mesh 1) tracks Lara
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);

		// The boss's body hurts on contact (DLL: -5 HP per touched frame),
		// independent of any attack state.
		if (item->touch_bits) {
			lara_item->hit_points -= TSBOSS_CONTACT_DAMAGE;
			lara_item->hit_status = 1;
		}

		// DLL 0x10002817: every frame the boss is hit it plays its type's
		// word-2 sound, if the script gives one (ABC's does not).
		if (item->hit_status) {
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_HIT_LARA, &item->pos);
		}

		int16_t dmg_a = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSBOSS_DEFAULT_DAMAGE;
		int16_t dmg_b = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSBOSS_DEFAULT_DAMAGE;

		switch (item->current_anim_state) {
			case TSBOSS_STATE_IDLE:
				boss->flags = 0;   // re-arm the turn/attack latch
				if (lara_item->hit_points <= 0)
					break;         // Lara dead: hold
				// Face, approach, then attack - the boss turns only in place
				// (states 2/3), walks only while already facing Lara.
				if (info.angle > TSBOSS_ANGLE_45)
					item->goal_anim_state = TSBOSS_STATE_TURN_R;
				else if (info.angle < -TSBOSS_ANGLE_45)
					item->goal_anim_state = TSBOSS_STATE_TURN_L;
				else if (info.distance >= TSBOSS_DIST_FAR)
					item->goal_anim_state = TSBOSS_STATE_WALK;
				else if (lara_item->hit_points > TSBOSS_LARA_WEAK_HP)
					item->goal_anim_state = (GetRandomControl() < 0x4000)
					                        ? TSBOSS_STATE_ATTACK_A : TSBOSS_STATE_ATTACK_B;
				else if (info.distance < TSBOSS_DIST_CLOSE)
					item->goal_anim_state = TSBOSS_STATE_GRAB; // Lara weak & close: finisher
				else
					item->goal_anim_state = TSBOSS_STATE_WALK;
				break;

			case TSBOSS_STATE_TURN_L:
				// Scripted in-place rotation over a frame window (creature->flags
				// latches the entry frame; 0 is never a valid entry frame here).
				if (boss->flags == 0) {
					boss->flags = item->frame_number;
				} else {
					int32_t elapsed = item->frame_number - boss->flags;
					if (elapsed > 13 && elapsed < 23)
						item->pos.y_rot += TSBOSS_TURN_L_ROT;
				}
				if (info.angle > -TSBOSS_ANGLE_45)
					item->goal_anim_state = TSBOSS_STATE_IDLE; // turned far enough
				break;

			case TSBOSS_STATE_TURN_R:
				if (boss->flags == 0) {
					boss->flags = item->frame_number;
				} else {
					int32_t elapsed = item->frame_number - boss->flags;
					if (elapsed > 16 && elapsed < 23)
						item->pos.y_rot += TSBOSS_TURN_R_ROT;
				}
				if (info.angle < TSBOSS_ANGLE_45)
					item->goal_anim_state = TSBOSS_STATE_IDLE;
				break;

			case TSBOSS_STATE_ATTACK_A:
				// One damage roll per swing; the SFX come from the anim.
				if (!boss->flags && (item->touch_bits & TSBOSS_TOUCH_A)) {
					lara_item->hit_points -= dmg_a;
					lara_item->hit_status = 1;
					boss->flags = 1;
				}
				break;

			case TSBOSS_STATE_ATTACK_B:
				if (!boss->flags && (item->touch_bits & TSBOSS_TOUCH_B)) {
					lara_item->hit_points -= dmg_b;
					lara_item->hit_status = 1;
					boss->flags = 1;
				}
				break;

			case TSBOSS_STATE_GRAB:
				// The finisher: touching the grab meshes (or Lara already dead)
				// sets her HP to -1. The idle hub only routes here when Lara is
				// below half health and within ~2048 units.
				if ((item->touch_bits & TSBOSS_TOUCH_A) || lara_item->hit_points <= 0) {
					lara_item->hit_points = -1;
					lara_item->hit_status = 1;

					// The KILL SCENE (DLL 0x10002ad5). When the script gives the
					// type a word 0, that is the animation Lara dies with:
					//     creature->maximum_turn = 0
					//     CreatureKill(item, 0x13, 0xb, word0)        ; 0x441b40
					//     killer type = this item's NPC type
					//     return                    ; no CreatureAnimation this frame
					// The boss plays its animation 19 (state 11) beside her, and
					// NGTokyoSUAfterLaraDeathState sets the camera. ABC: 436, a
					// 282-frame death; both animations are the same length.
					// Without a word 0 Lara simply dies, as before.
					int32_t lara_anim = NGTokyoSUSoundForSlot(item->object_number, TOKYOSU_WORD_KILL_ANIM);
					if (lara_anim != -1 && item->current_anim_state != TSBOSS_STATE_KILL) {
						// The DLL does not check the number; a script naming an
						// animation the level lacks would read past anims[].
						if (lara_anim < 0 || lara_anim >= num_anims) {
							NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: the boss's kill animation %d is not in this level", lara_anim);
							break;
						}
						boss->maximum_turn = 0;
						CreatureKill(item, TSBOSS_KILL_ANIM_REL, TSBOSS_STATE_KILL, (int16_t)lara_anim);
						ng_tokyosu_killer_type = decl ? decl->npc_type : TOKYOSU_NPC_TYPE_BOSS;
						if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
							fprintf(stderr, "T4P_DEBUG_TOKYOSU: boss item %d kill scene, Lara anim %d\n",
							        item_number, lara_anim);
						}
						return;
					}
				}
				break;

			case TSBOSS_STATE_WALK:
				// Walk straight ahead (the anim carries the forward motion); stop
				// to re-face if Lara drifts past +-45 deg, or to attack once close.
				if (abs(info.angle) > TSBOSS_ANGLE_45 || info.distance < TSBOSS_DIST_FAR)
					item->goal_anim_state = TSBOSS_STATE_IDLE;
				break;

			default:
				// The death marker and the deferred leap states (8/9/11): let the
				// animation resolve on its own.
				break;
		}
	}

	CreatureJoint(item, 0, head);
	// angle 0 / tilt 0: the boss never uses CreatureTurn (all turning is the
	// hand-applied y_rot above), matching the DLL's CreatureAnimation(item,0,0).
	CreatureAnimation(item_number, 0, 0);

	// The DLL's tail (ABC 0x10002b2d), the same as the centaur's: once ACMD_KILL
	// at the end of the collapse has moved the item to ITEM_DEACTIVATED, play
	// the type's word-1 sound if there is one, burst the body and remove it:
	//     ExplodingDeath2(item_number, -1, 0x301); DisableBaddieAI; KillItem
	// (The collapse animation itself ends on explosion sound 105 in ABC.) This
	// port left the body lying until log 732. The drops are this port's own
	// bookkeeping - see the centaur. Runs once: KillItem marks the item a cleared body and
	// CreatureActive refuses one.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent (log 851)
		NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		ExplodingDeath2(item_number, -1, 0x301);
		NGRemoveAllEffectsFromItem(item_number);
		DisableBaddieAI(item_number);
		KillItem(item_number);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: boss item %d burst\n", item_number);
		}
	}
}

static int16_t ng_tokyosu_firing_object = -1;

// Both are defined further down, with the harpy's projectile code: the
// centaur's cannon generator (0x10004b60) is byte-identical to the harpy's
// orb-A generator (0x1000d0c0), so it is reused rather than transcribed twice.
static int16_t NGTokyoSUSpawnOrbA(int32_t x, int32_t y, int32_t z, int16_t speed,
                                  int16_t yrot, int16_t room_number);

// The per-item control for the CENTAUR (customize NPC type 0x78): a faithful
// port of the DLL's control at 0x10004c20, driven onto slot 431's own
// animation graph in Kitten4.tr4. The state table and the correction that
// produced it are in the constants block above - in short, this used to be
// transcribed from Larson's control and the creature froze on activation.
//
// The usual port conventions hold: no scenery fallback; the drops revealed by
// hand; EnableBaddieAI on first tick.
static void NGTokyoSUCentaurControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	// A corpse stays a corpse. KillItem set IFL_CLEARBODY when this centaur died
	// (or when the savegame restore re-killed it). Until log 851 these slots
	// were non-intelligent, so nothing in TestTriggers stopped the level handing
	// the body back - Kitten4's centaurs sit behind a HEAVY trigger fired by a
	// boulder chain that re-runs after every reload. Without this the corpse
	// would replay its whole death sequence and explode a second time.
	if (NGTokyoSUIsCorpse(item)) {
		item->hit_points = 0;
		item->status = ITEM_DEACTIVATED;
		return;
	}

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *centaur = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0, elevation = 0;

	if (item->hit_points <= 0) {
		// The DLL does NOT explode here - it starts the death animation and
		// lets it run. The burst happens in the tail below, once ACMD_KILL on
		// the last death frame has moved the item to ITEM_DEACTIVATED.
		item->hit_points = 0;
		if (item->current_anim_state != TSCENTAUR_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSCENTAUR_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSCENTAUR_STATE_DEATH;
		}
	} else {
		centaur->enemy = lara_item;
		CreatureAIInfo(item, &info);

		if (info.ahead) {
			head = info.angle;
			// The DLL's own elevation aim, measured from the cannon muzzle:
			// horizontal range to Lara vs. the height difference to the middle
			// of her bounding box, through phd_atan, negated. Transcribed from
			// 0x10004d1a-0x10004db2.
			PHD_VECTOR muzzle;
			muzzle.x = tokyosu_centaur_cannon.x;
			muzzle.y = tokyosu_centaur_cannon.y;
			muzzle.z = tokyosu_centaur_cannon.z;
			GetJointAbsPosition(item, &muzzle, tokyosu_centaur_cannon.mesh_num);

			int32_t dx = lara_item->pos.x_pos - muzzle.x;
			int32_t dz = lara_item->pos.z_pos - muzzle.z;

			// The later build (Cleopatra's Tomb, 0x1000502f) leaves the
			// elevation alone when Lara is more than 32000 units away on
			// either axis - where dx*dx + dz*dz would overflow. The two
			// earlier builds compute it regardless (log 734).
			if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE || (abs(dx) <= 0x7d00 && abs(dz) <= 0x7d00)) {
				int32_t range = phd_sqrt(SQUARE(dx) + SQUARE(dz));

				// The aim point is three quarters of the way UP Lara's bounding
				// box, not down it: the DLL computes ((minY - maxY) * 3) / 4 + maxY
				// with minY = bounds[2] (her top, the more negative value) and
				// maxY = bounds[3]. Getting the operands round the wrong way aims
				// at her feet instead of her chest.
				int16_t *bounds = GetBoundsAccurate(lara_item);
				int32_t y_min = bounds[2];
				int32_t y_max = bounds[3];
				int32_t target_y = lara_item->pos.y_pos + (((y_min - y_max) * 3) / 4) + y_max;

				elevation = (int16_t)(-phd_atan(range, target_y - muzzle.y));
			}
		}

		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, centaur->maximum_turn);

		switch (item->current_anim_state) {
			case TSCENTAUR_STATE_HUB:
				centaur->maximum_turn = 0;
				if (item->required_anim_state) {
					// Deliberately NOT cleared here: the DLL leaves it for
					// AnimateItem to consume when the state is reached.
					item->goal_anim_state = item->required_anim_state;
				} else if (info.bite && info.distance < TSCENTAUR_DIST_MELEE) {
					item->goal_anim_state = TSCENTAUR_STATE_GALLOP;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCENTAUR_STATE_AIM;
				} else {
					item->goal_anim_state = TSCENTAUR_STATE_GALLOP;
				}
				break;

			case TSCENTAUR_STATE_GALLOP:
				centaur->maximum_turn = TSCENTAUR_TURN_GALLOP;
				if (info.bite && info.distance < TSCENTAUR_DIST_MELEE) {
					item->goal_anim_state = TSCENTAUR_STATE_HUB;
					item->required_anim_state = TSCENTAUR_STATE_MELEE;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCENTAUR_STATE_HUB;
					item->required_anim_state = TSCENTAUR_STATE_AIM;
				} else if (GetRandomControl() < TSCENTAUR_TAUNT_CHANCE) {
					item->goal_anim_state = TSCENTAUR_STATE_HUB;
					item->required_anim_state = TSCENTAUR_STATE_MELEE;
				}
				break;

			case TSCENTAUR_STATE_AIM:
				centaur->maximum_turn = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCENTAUR_STATE_FIRE;
				} else {
					item->goal_anim_state = TSCENTAUR_STATE_HUB;
				}
				break;

			case TSCENTAUR_STATE_FIRE:
				// One shot per pass through the animation: required_anim_state
				// is the DLL's own "already fired this time round" latch.
				if (!item->required_anim_state) {
					item->required_anim_state = TSCENTAUR_STATE_AIM;
					// Mirrors the DLL's `*(int16_t*)0x1001f02c = object_number`
					// - the spawner resolves the projectile slot from whichever
					// declared NPC is firing.
					ng_tokyosu_firing_object = item->object_number;
					int16_t shot = CreatureEffect(item, &tokyosu_centaur_cannon, NGTokyoSUSpawnOrbA);
					ng_tokyosu_firing_object = -1;
					if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU: centaur item %d fired, fx=%d\n",
						        item_number, shot);
					}
				}
				break;

			case TSCENTAUR_STATE_MELEE:
				if (!item->required_anim_state && (item->touch_bits & TSCENTAUR_TOUCH)) {
					CreatureEffect(item, &tokyosu_centaur_swipe, DoBloodSplat);
					// The type's first damage word (K 0x10004c8a), 200 when the
					// script leaves it IGNORE. Cleopatra's Tomb writes 500.
					lara_item->hit_points -= NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_CENTAUR, 0,
					                                                 TSCENTAUR_DEFAULT_DAMAGE);
					lara_item->hit_status = 1;
					item->required_anim_state = TSCENTAUR_STATE_HUB;
				}
				break;

			default:
				// State 5 (death) has no case in the DLL's table either.
				break;
		}
	}

	CreatureJoint(item, 0, head);
	CreatureJoint(item, 1, elevation);
	CreatureAnimation(item_number, angle, 0);

	// The DLL's tail, 0x10004fb4: once ACMD_KILL on the last death frame has
	// moved the item to ITEM_DEACTIVATED (`and al,6 / cmp al,4` on the item's
	// bit-field word), it plays the type's declared death sound, bursts the
	// corpse and removes it outright - a centaur leaves no body:
	//
	//     if (sound != -1) SoundEffect(sound, &item->pos, 0)    ; 0x45e440
	//     ExplodingDeath2(item_number, -1, 0x301)               ; 0x43a030
	//     DisableBaddieAI(item_number)                          ; 0x454750
	//     KillItem(item_number)                                 ; 0x453690
	//
	// There is NO test of the item's `active` bit there, and there cannot be:
	// CreatureAnimation has already run CreatureDie(item, 0) for a deactivated
	// item, which takes it off the active list. This tail used to sit behind
	// `if (item->active)` and so never ran - the centaur faded like any other
	// corpse (review round 2, entry 9). It runs once: the item is no longer
	// active, and KillItem marks it a cleared body, which the guard at the top
	// of this routine honours if the level hands the corpse back.
	//
	// The two fixed explosion sounds that stood here were not the DLL's: the
	// sound is the type's own Customize word, and Kitten gives the centaur none.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent (log 851)
		NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		ExplodingDeath2(item_number, -1, 0x301);
		NGRemoveAllEffectsFromItem(item_number);
		DisableBaddieAI(item_number);
		KillItem(item_number);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: centaur item %d burst\n", item_number);
		}
	}
}

// One shot from one of the cowboy's two revolvers: the plugin's shared shot
// helper (NGTokyoSUGunShot). item->fired_weapon = 2 is written by the caller
// in the DLL; it lives here so no call site can forget it - it is what makes
// the gunflash mesh draw.
static void NGTokyoSUCowboyFireGun(ITEM_INFO *item, AI_INFO *info, BITE_INFO *gun,
                                   int16_t extra_rotation, int32_t damage) {
	int16_t hp_before = lara_item->hit_points;
	int32_t targetable = NGTokyoSUGunShot(item, info, gun, extra_rotation, damage);
	item->fired_weapon = 2;

	// T4P_DEBUG_COWBOY_SHOT - reported from play: "the double hits Lara even when it
	// is firing in a different direction". Logs the geometry of every shot so
	// the claim can be checked against the arc the engine actually allows:
	// info->angle is the bearing to Lara RELATIVE to where the creature is
	// facing, and ShotLara only connects while |angle| < FRONT_ARC.
	if (T4P_GETENV("T4P_DEBUG_COWBOY_SHOT")) {
		int32_t deg = (int32_t)info->angle * 180 / 32768;
		fprintf(stderr, "COWBOYSHOT: gc=%u item=%d yrot=%d angle_to_lara=%d(%ddeg) ahead=%d "
		        "dist=%d targetable=%d lara_hp %d -> %d%s\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), (int32_t)item->pos.y_rot,
		        (int32_t)info->angle, deg, info->ahead ? 1 : 0, info->distance, targetable,
		        (int32_t)hp_before, (int32_t)lara_item->hit_points,
		        lara_item->hit_points < hp_before ? "  HIT" : "");
		fflush(stderr);
	}
}

// The per-item control for the "cowboy" family (customize NPC types
// 0xb8/0xb9): a faithful port of the DLL's control at 0x10005530, driven
// onto slot 429's or slot 431's own animation graph in Kitten5.tr4 (both
// declared instances share this one control). Like the other declared NPCs
// there is no scenery fallback and the same port conventions hold: not
// intelligent, self-latched after_death + drop reveal, EnableBaddieAI on
// first tick.
static void NGTokyoSUCowboyControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_COWBOY);
	// All three damage words are identical in both of this level's records
	// (10/10/10 for 0xb8, 25/25/25 for 0xb9), so the left and right gun do
	// the same damage here and one value covers both barrels.
	int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSCOWBOY_DEFAULT_SHOT_DAMAGE;

	CREATURE_INFO *cowboy = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSCOWBOY_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSCOWBOY_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSCOWBOY_STATE_DEATH;
		}
	} else {
		cowboy->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, cowboy->maximum_turn);

		switch (item->current_anim_state) {
			// DLL jump table at 0x10005860, indexed by
			// current_anim_state - 1; entries 1..6 are the six cases below.
			case TSCOWBOY_STATE_IDLE: // 0x10005655
				// The DLL parks the turn rate here and does NOT clear
				// required_anim_state - AnimateItem does that on the
				// transition. It also does NOT reset the shot counter; state
				// 4 is the only place that does, and state 6 is only ever
				// entered from state 4.
				cowboy->maximum_turn = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCOWBOY_STATE_WINDUP;
				} else if (cowboy->mood == BORED_MOOD) {
					// Bored walks, everything else runs. This pair was
					// INVERTED before 2026-08-27, which left the boss
					// walking whenever it was actually hunting.
					item->goal_anim_state = TSCOWBOY_STATE_APPROACH;
				} else {
					item->goal_anim_state = TSCOWBOY_STATE_CHASE;
				}
				break;

			case TSCOWBOY_STATE_APPROACH: // 0x100056a7
				cowboy->maximum_turn = TSCOWBOY_TURN_APPROACH;
				if (cowboy->mood == ESCAPE_MOOD || !info.ahead) {
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					item->required_anim_state = TSCOWBOY_STATE_CHASE;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					item->required_anim_state = TSCOWBOY_STATE_WINDUP;
				} else if (info.distance > TSCOWBOY_DIST_FAR) {
					// DLL falls through to the same 0x100056dc block as the
					// escape branch: required = CHASE, not APPROACH. Getting
					// this wrong left it stuck in the slow walk at range.
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					item->required_anim_state = TSCOWBOY_STATE_CHASE;
				}
				break;

			case TSCOWBOY_STATE_CHASE:
				cowboy->maximum_turn = TSCOWBOY_TURN_CHASE;
				tilt = angle >> 1;
				if (cowboy->mood == ESCAPE_MOOD && !info.ahead) {
					// stay
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					item->required_anim_state = TSCOWBOY_STATE_WINDUP;
				} else if (info.ahead && info.distance < TSCOWBOY_DIST_FAR) {
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					item->required_anim_state = TSCOWBOY_STATE_APPROACH;
				}
				break;

			case TSCOWBOY_STATE_WINDUP: // 0x10005752
				cowboy->flags = 0; // frame counter for the coming two-shot burst
				if (item->required_anim_state) {
					// The DLL goes to IDLE here, not to the required state -
					// the required state is honoured one hop later, by the
					// IDLE case. Deliberate, and transcribed.
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSCOWBOY_STATE_SHOOT;
				} else {
					item->goal_anim_state = TSCOWBOY_STATE_IDLE;
				}
				break;

			case TSCOWBOY_STATE_SHOOT: // 0x1000579b
				// Two shots per burst, left gun then right, six frames
				// apart. head is the same angle the DLL feeds CreatureJoint
				// below, so the muzzle tracks where the head looks.
				if (cowboy->flags == TSCOWBOY_SHOT_LEFT_FRAME) {
					NGTokyoSUCowboyFireGun(item, &info, &tokyosu_cowboy_gun_left, head, dmg);
					item->item_flags[0] = 1;
					item->item_flags[1] = 0;
				} else if (cowboy->flags == TSCOWBOY_SHOT_RIGHT_FRAME) {
					NGTokyoSUCowboyFireGun(item, &info, &tokyosu_cowboy_gun_right, head, dmg);
					item->item_flags[0] = 0;
					item->item_flags[1] = 1;
				}
				cowboy->flags++;
				if (cowboy->mood == ESCAPE_MOOD)
					item->required_anim_state = TSCOWBOY_STATE_CHASE;
				break;

			default:
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, tilt);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// Which harpy type fired the orb currently being spawned. The DLL keeps the
// firing item's object_number in its own global at 0x1002ab94 and the
// generate functions read it back to resolve the projectile's object slot -
// CreatureEffect's callback signature has no room for it. Same trick here.

// Resolve the object slot of `which` projectile of the firing harpy, or -1.
static int32_t NGTokyoSUFiringProjectileSlot(int32_t which) {
	if (ng_tokyosu_firing_object < 0) {
		return -1;
	}
	const NGTokyoSUSlotDecl *shooter = NULL;
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->slot == ng_tokyosu_firing_object && (d->level == 0 || d->level == gfCurrentLevel)) {
			shooter = d;
			break;
		}
	}
	if (!shooter) {
		return -1;
	}
	const NGTokyoSUSlotDecl *proj =
	        NGTokyoSUFindDeclByType(NGTokyoSUProjectileTypeFor(shooter->npc_type, which));
	return proj ? proj->slot : -1;
}

// The two orb spawners, transcribed from 0x1000d0c0 (A) and 0x1000d180 (B).
// Both are plain `CreateEffect` + hand-filled FX_INFO; the only differences
// are which projectile type they resolve, the speed and the shade.
static int16_t NGTokyoSUSpawnOrb(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot,
                                 int16_t room_number, int32_t which, int16_t fx_speed, int16_t shade) {
	(void)speed; // the DLL ignores CreatureEffect's speed and uses its own constant
	int32_t slot = NGTokyoSUFiringProjectileSlot(which);
	if (slot < 0 || !objects[slot].loaded) {
		return NO_ITEM;
	}
	int16_t fx_number = CreateEffect(room_number);
	if (fx_number == NO_ITEM) {
		return NO_ITEM;
	}
	FX_INFO *fx = &effects[fx_number];
	fx->pos.x_pos = x;
	fx->pos.y_pos = y;
	fx->pos.z_pos = z;
	fx->pos.x_rot = 0;
	fx->pos.y_rot = yrot;
	fx->pos.z_rot = 0;
	fx->room_number = room_number;
	fx->object_number = (int16_t)slot;
	fx->speed = fx_speed;
	fx->fallspeed = 0; // the DLL leaves this alone; its control never reads it
	fx->frame_number = 0;
	fx->shade = shade;

	// Both DLL generators end with a call to the shared aim routine at
	// 0x10012840, which is what actually points the projectile AT Lara -
	// CreatureEffect only hands the spawner the SHOOTER's facing, so without
	// this the shot leaves the muzzle dead level and sails over her head
	// (observed: the centaur's rockets flying through the top of a doorway
	// while Lara took no damage). Transcribed here rather than in each
	// caller because it is byte-identical in both.
	//
	// The aim point is three quarters of the way UP Lara's bounding box:
	// ((minY - maxY) * 3) / 4 + maxY, with minY = bounds[2] (her top, the more
	// negative value). Both angles then take a small random spread of
	// (GetRandomControl() - 0x4000) / 64, i.e. roughly +-1.4 degrees.
	int32_t dx = lara_item->pos.x_pos - fx->pos.x_pos;
	int32_t dy = lara_item->pos.y_pos - fx->pos.y_pos;
	int32_t dz = lara_item->pos.z_pos - fx->pos.z_pos;

	int16_t *bounds = GetBoundsAccurate(lara_item);
	int32_t y_min = bounds[2];
	int32_t y_max = bounds[3];
	dy += (((y_min - y_max) * 3) / 4) + y_max;

	fx->pos.x_rot = (int16_t)(-phd_atan(phd_sqrt(SQUARE(dz) + SQUARE(dx)), dy));
	fx->pos.y_rot = (int16_t)phd_atan(dz, dx);
	fx->pos.x_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);
	fx->pos.y_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);

	return fx_number;
}

static int16_t NGTokyoSUSpawnOrbA(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot, int16_t room_number) {
	return NGTokyoSUSpawnOrb(x, y, z, speed, yrot, room_number, 0, TSORB_SPEED_A, TSORB_SHADE_A);
}

static int16_t NGTokyoSUSpawnOrbB(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot, int16_t room_number) {
	return NGTokyoSUSpawnOrb(x, y, z, speed, yrot, room_number, 1, TSORB_SPEED_B, TSORB_SHADE_B);
}

// Dragon Fire's camera facing (K 0x10012970, Cleopatra 0x10017740, the same):
// the angles of the camera's view vector, yaw into flag2 and pitch into flag1,
// which ObjectHelper's DrawEffect patch rotates the mesh by.
static void NGTokyoSUDragonFireFaceCamera(FX_INFO *fx) {
	int16_t angles[2];
	phd_GetVectorAngles(camera.pos.x - camera.target.x, camera.pos.y - camera.target.y,
	                    camera.pos.z - camera.target.z, angles);
	fx->flag2 = angles[0];
	fx->flag1 = angles[1];
}

// The Rig Flamethrower's generator, K 0x10012fb0 (the same code in ABC and
// Cleopatra) - see the constants' comment. The DLL creates the effect first
// and resolves the object after; the setup guarantees the object, and a slot
// that is gone after all is left with no effect here instead of one of object
// -1 (memory safety only).
static int16_t NGTokyoSUSpawnDragonFire(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot,
                                        int16_t room_number) {
	(void)speed; // the DLL uses its own
	const int16_t fx_number = CreateEffect(room_number);
	if (fx_number == NO_ITEM) {
		return NO_ITEM;
	}
	const int32_t slot = NGTokyoSUFiringProjectileSlot(0);
	if (slot < 0 || !objects[slot].loaded) {
		KillEffect(fx_number);
		return NO_ITEM;
	}
	FX_INFO *fx = &effects[fx_number];
	fx->pos.x_pos = x;
	fx->pos.y_pos = y;
	fx->pos.z_pos = z;
	fx->pos.x_rot = 0;
	fx->pos.y_rot = yrot;
	fx->pos.z_rot = 0;
	fx->room_number = room_number;
	fx->speed = TSDFIRE_SPEED;
	fx->object_number = (int16_t)slot;
	const int32_t index = (GetRandomDraw() * objects[slot].nmeshes) >> 15;
	fx->frame_number = (int16_t)(objects[slot].mesh_index + 2 * index);
	fx->shade = TSDFIRE_SHADE;
	fx->fallspeed = TSDFIRE_LIFE;
	fx->counter = (int16_t)((index << 10) | slot);

	// The plugin's aim, K 0x10012840 - the orbs' (NGTokyoSUSpawnOrb).
	int32_t dx = lara_item->pos.x_pos - fx->pos.x_pos;
	int32_t dy = lara_item->pos.y_pos - fx->pos.y_pos;
	int32_t dz = lara_item->pos.z_pos - fx->pos.z_pos;
	int16_t *bounds = GetBoundsAccurate(lara_item);
	dy += (((bounds[2] - bounds[3]) * 3) / 4) + bounds[3];
	fx->pos.x_rot = (int16_t)(-phd_atan(phd_sqrt(SQUARE(dz) + SQUARE(dx)), dy));
	fx->pos.y_rot = (int16_t)phd_atan(dz, dx);
	fx->pos.x_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);
	fx->pos.y_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);

	NGTokyoSUDragonFireFaceCamera(fx);
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dragon fire %d spawned: slot %d at (%d,%d,%d) room %d "
		        "rot %d %d speed %d life %d mesh %d of %d (frame %d) counter %#x shade %#x face %d %d\n",
		        (uint32_t)GlobalCounter, (int32_t)fx_number, slot, x, y, z, (int32_t)room_number,
		        (int32_t)fx->pos.x_rot, (int32_t)fx->pos.y_rot, (int32_t)fx->speed, (int32_t)fx->fallspeed, index,
		        (int32_t)objects[slot].nmeshes, (int32_t)fx->frame_number, (uint32_t)(uint16_t)fx->counter,
		        (uint32_t)fx->shade, (int32_t)fx->flag2, (int32_t)fx->flag1);
	}
	return fx_number;
}

// The Knifethrower's generator, K 0x10007880 (the same code in ABC and
// Cleopatra) - see the constants' comment. As the Dragon Fire's: the effect
// first, then the object; a slot that is gone after all gets no effect here
// instead of one of object -1 (memory safety only). fallspeed, counter and
// the flags keep what the effect slot held, as on the original - nothing
// reads them for this object.
static int16_t NGTokyoSUSpawnKnife(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot, int16_t room_number) {
	(void)speed; // the DLL uses its own
	const int16_t fx_number = CreateEffect(room_number);
	if (fx_number == NO_ITEM) {
		return NO_ITEM;
	}
	const int32_t slot = NGTokyoSUFiringProjectileSlot(0);
	if (slot < 0 || !objects[slot].loaded) {
		KillEffect(fx_number);
		return NO_ITEM;
	}
	FX_INFO *fx = &effects[fx_number];
	fx->pos.x_pos = x;
	fx->pos.y_pos = y;
	fx->pos.z_pos = z;
	fx->pos.x_rot = 0;
	fx->pos.y_rot = yrot;
	fx->pos.z_rot = 0;
	fx->room_number = room_number;
	fx->speed = TSKNIFE_SPEED;
	fx->frame_number = 0;
	fx->object_number = (int16_t)slot;
	fx->shade = TSKNIFE_SHADE;

	// The plugin's aim, K 0x10012840 - the orbs' (NGTokyoSUSpawnOrb).
	int32_t dx = lara_item->pos.x_pos - fx->pos.x_pos;
	int32_t dy = lara_item->pos.y_pos - fx->pos.y_pos;
	int32_t dz = lara_item->pos.z_pos - fx->pos.z_pos;
	int16_t *bounds = GetBoundsAccurate(lara_item);
	dy += (((bounds[2] - bounds[3]) * 3) / 4) + bounds[3];
	fx->pos.x_rot = (int16_t)(-phd_atan(phd_sqrt(SQUARE(dz) + SQUARE(dx)), dy));
	fx->pos.y_rot = (int16_t)phd_atan(dz, dx);
	fx->pos.x_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);
	fx->pos.y_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u knife %d spawned: slot %d at (%d,%d,%d) room %d rot %d %d %d "
		        "speed %d frame %d shade %#x\n", (uint32_t)GlobalCounter, (int32_t)fx_number, slot, x, y, z,
		        (int32_t)room_number, (int32_t)fx->pos.x_rot, (int32_t)fx->pos.y_rot, (int32_t)fx->pos.z_rot,
		        (int32_t)fx->speed, (int32_t)fx->frame_number, (uint32_t)fx->shade);
	}
	return fx_number;
}

// One line per knife per frame for T4P_DEBUG_TOKYOSU_AI (log 867).
static void NGTokyoSUTraceKnife(int16_t fx_number, const char *what, int32_t lara_hp_in) {
	if (!T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		return;
	}
	const FX_INFO *fx = &effects[fx_number];
	fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u knife %d at (%d,%d,%d) room %d rot %d %d %d %s lara_hp %d -> %d\n",
	        (uint32_t)GlobalCounter, (int32_t)fx_number, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos,
	        (int32_t)fx->room_number, (int32_t)fx->pos.x_rot, (int32_t)fx->pos.y_rot, (int32_t)fx->pos.z_rot, what,
	        lara_hp_in, (int32_t)lara_item->hit_points);
}

// The Lizard's Gas (log 874) - its life, its reach and its poison; the rest of
// it is in the Lizard's section further down.
#define TSGAS_LIFE                 20       // fallspeed, from the thrower
#define TSGAS_NEAR_LARA            350
#define TSGAS_DEFAULT_POISON       4        // word 1 of the Gas record
#define TSGAS_POISON_CAP           0x1000   // the exe's poison tick (0x448FE6)

// The plugin's copy of Lara's two poison words (0x10036bdb / 0x10036bdd).
static int16_t ng_tokyosu_gas_poisoned = 0;
static int16_t ng_tokyosu_gas_dpoisoned = 0;

void NGTokyoSUGetGasPoison(int16_t *poisoned, int16_t *dpoisoned) {
	*poisoned = ng_tokyosu_gas_poisoned;
	*dpoisoned = ng_tokyosu_gas_dpoisoned;
}

void NGTokyoSUSetGasPoison(int16_t poisoned, int16_t dpoisoned) {
	ng_tokyosu_gas_poisoned = poisoned;
	ng_tokyosu_gas_dpoisoned = dpoisoned;
}

// 0x10017700 - the Gas's touch.
static void NGTokyoSUGasPoisonLara(int16_t amount) {
	int32_t v = (int32_t)amount * 16 + (int32_t)lara.poisoned;
	if (v < 0) {
		v = 0;
	} else if (v > 0x7fff) {
		v = 0x7fff;
	}
	lara.poisoned = lara.dpoisoned = (int16_t)v;
	ng_tokyosu_gas_poisoned = ng_tokyosu_gas_dpoisoned = (int16_t)v;
}

// 0x10002400 - CB_LARA_CONTROL, CBT_FIRST: called just before LaraControl.
void NGTokyoSUBeforeLaraControl() {
	// T4P_DEBUG_TSU_SAVEDATA_FORCE="<gc>:<monks>[:<gas word>]" (log 1107): at that GlobalCounter,
	// sets "monks attack Lara" to <monks> and, in Cleopatra's build, lets a gas touch of <gas word>
	// poison Lara - the plugin's two savegame fields, for a round trip with no monk or Lizard placed.
	// The touch comes after this callback's tick, as a Gas item's control does.
	int32_t force_gas = 0;
	if (const char *force = T4P_GETENV("T4P_DEBUG_TSU_SAVEDATA_FORCE")) {
		uint32_t gc = 0;
		int32_t monks = 0, gas = 0;
		const int32_t n = sscanf(force, "%u:%d:%d", &gc, &monks, &gas);
		if (n >= 2 && GlobalCounter == gc) {
			ng_tokyosu_monks_attack_lara = monks ? 1 : 0;
			force_gas = n >= 3 ? gas : 0;
			fprintf(stderr, "TSU_SAVEDATA_FORCE: gc=%u monks attack Lara %d\n", gc, ng_tokyosu_monks_attack_lara);
			fflush(stderr);
		}
	}
	if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE) {
		return; // only Cleopatra's build registers it
	}
	const int16_t lara_in = lara.poisoned, lara_d_in = lara.dpoisoned;
	const int16_t copy_in = ng_tokyosu_gas_poisoned, copy_d_in = ng_tokyosu_gas_dpoisoned;
	int16_t v = ng_tokyosu_gas_poisoned;
	if (v && !GLOBAL_playing_cutseq) {
		if (v > TSGAS_POISON_CAP) {
			v = TSGAS_POISON_CAP;
			ng_tokyosu_gas_poisoned = v;
		} else if (ng_tokyosu_gas_dpoisoned) {
			ng_tokyosu_gas_dpoisoned++;
		}
	}
	if (v == lara.poisoned && ng_tokyosu_gas_dpoisoned == lara.dpoisoned) {
		lara.dpoisoned = lara.poisoned;
		ng_tokyosu_gas_dpoisoned = ng_tokyosu_gas_poisoned;
	} else {
		ng_tokyosu_gas_poisoned = ng_tokyosu_gas_dpoisoned = 0;
	}
	if ((copy_in || copy_d_in) && T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u gas poison before Lara's control: lara %d/%d copy %d/%d -> lara %d/%d "
		        "copy %d/%d lara_hp %d\n", (uint32_t)GlobalCounter, (int32_t)lara_in, (int32_t)lara_d_in,
		        (int32_t)copy_in, (int32_t)copy_d_in, (int32_t)lara.poisoned, (int32_t)lara.dpoisoned,
		        (int32_t)ng_tokyosu_gas_poisoned, (int32_t)ng_tokyosu_gas_dpoisoned, (int32_t)lara_item->hit_points);
	}
	if (force_gas) {
		NGTokyoSUGasPoisonLara((int16_t)force_gas);
		fprintf(stderr, "TSU_SAVEDATA_FORCE: gas touch %d - lara poison %d/%d, copy %d/%d\n", force_gas, (int32_t)lara.poisoned,
		        (int32_t)lara.dpoisoned, (int32_t)ng_tokyosu_gas_poisoned, (int32_t)ng_tokyosu_gas_dpoisoned);
		fflush(stderr);
	}
}

// The orb's per-effect control, transcribed from 0x1000b250. Registered on
// the projectile object slots, and reached through the engine's own effect
// loop (`objects[fx->object_number].control(fx_num)` in control.cpp).
static void NGTokyoSUOrbControl(int16_t fx_number) {
	FX_INFO *fx = &effects[fx_number];

	// Which of the projectile families this is, and its damage word.
	const NGTokyoSUSlotDecl *decl = NULL;
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->slot == fx->object_number && (d->level == 0 || d->level == gfCurrentLevel)) {
			decl = d;
			break;
		}
	}
	// The DLL compares the FAMILY BASE (type & ~7), so all eight variants of
	// each family share one behaviour.
	int32_t family = decl ? (decl->npc_type & ~7) : -1;
	int32_t damage = (decl && decl->damage[0] >= 0) ? decl->damage[0]
	                 : (family == TOKYOSU_NPC_TYPE_ORB_A ? TSORB_DEFAULT_DAMAGE_A
	                    : family == TOKYOSU_NPC_TYPE_KNIFE ? TSKNIFE_DEFAULT_DAMAGE : TSORB_DEFAULT_DAMAGE_B);

	// The Lizard's Gas, Cleopatra 0x1000d6a9 (log 874): its life runs out
	// before it moves.
	if (family == TOKYOSU_NPC_TYPE_GAS && --fx->fallspeed == 0) {
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u gas %d at (%d,%d,%d) room %d life 0 ends\n",
			        (uint32_t)GlobalCounter, (int32_t)fx_number, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos,
			        (int32_t)fx->room_number);
		}
		KillEffect(fx_number);
		return;
	}

	// The standard tomb4 3D step. (The DLL reads the raw rcossin_tbl entry and
	// writes the *4 out by hand; this engine's phd_sin/phd_cos already fold
	// that same *4 in, so it must NOT be repeated here - doing so once made
	// the orb travel four sectors a frame.)
	int32_t horizontal = (fx->speed * phd_cos(fx->pos.x_rot)) >> W2V_SHIFT;
	fx->pos.z_pos += (horizontal * phd_cos(fx->pos.y_rot)) >> W2V_SHIFT;
	fx->pos.x_pos += (horizontal * phd_sin(fx->pos.y_rot)) >> W2V_SHIFT;
	fx->pos.y_pos += (fx->speed * phd_sin(-fx->pos.x_rot)) >> W2V_SHIFT;

	int16_t room_number = fx->room_number;
	FLOOR_INFO *floor = GetFloor(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, &room_number);

	bool hit_world = fx->pos.y_pos >= GetHeight(floor, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos) ||
	                 fx->pos.y_pos <= GetCeiling(floor, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos);

	if (family == TOKYOSU_NPC_TYPE_GAS) {
		// The Lizard's Gas, Cleopatra 0x1000da3d (in flight) / 0x1000dbc4 (floor
		// or ceiling) - log 874, see the Lizard's section.
		const char *what = "flies";
		const int16_t poison_in = lara.poisoned;
		if (hit_world) {
			what = "hits floor or ceiling";
		} else {
			if (room_number != fx->room_number) {
				EffectNewRoom(fx_number, room_number);
			}
			if (ItemNearLara(&fx->pos, TSGAS_NEAR_LARA)) {
				// Not killed: it flies on through her.
				NGTokyoSUGasPoisonLara(decl && decl->damage[0] != -1 ? decl->damage[0] : TSGAS_DEFAULT_POISON);
				what = "poisons Lara";
			}
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u gas %d at (%d,%d,%d) room %d life %d %s poisoned %d -> %d/%d\n",
			        (uint32_t)GlobalCounter, (int32_t)fx_number, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos,
			        (int32_t)fx->room_number, (int32_t)fx->fallspeed, what, (int32_t)poison_in, (int32_t)lara.poisoned,
			        (int32_t)lara.dpoisoned);
		}
		if (hit_world) {
			KillEffect(fx_number); // no sound
		}
		return;
	}

	if (family == TOKYOSU_NPC_TYPE_DRAGON_FIRE) {
		// The Rig Flamethrower's flame, K 0x1000b3ad (in flight) / 0x1000b71d
		// (floor or ceiling) - log 866, see the flamethrower's constants.
		const char *end = NULL;
		const int16_t lara_hp_in = lara_item->hit_points;
		if (hit_world) {
			TriggerDynamic(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, TSDFIRE_LIGHT_FALLOFF, 255, 255, 255);
			end = "hits floor or ceiling";
		} else {
			if (room_number != fx->room_number) {
				EffectNewRoom(fx_number, room_number);
			}
			if (ItemNearLara(&fx->pos, TSDFIRE_NEAR_LARA)) {
				// Not killed: it flies on through her.
				const int32_t burn = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSDFIRE_DEFAULT_DAMAGE;
				lara_item->hit_points -= (int16_t)burn;
				lara_item->hit_status = 1;
				LaraBurn();
			} else if (--fx->fallspeed < 0) {
				TriggerDynamic(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, TSDFIRE_LIGHT_FALLOFF, 255, 255, 255);
				NGTokyoSUPlaySlotSound(fx->object_number, TOKYOSU_SOUND_DEATH, &fx->pos);
				end = "burns out";
			}
			if (!end) {
				NGTokyoSUDragonFireFaceCamera(fx);
			}
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dragon fire %d at (%d,%d,%d) room %d life %d %s lara_hp %d -> %d "
			        "burn %d face %d %d\n", (uint32_t)GlobalCounter, (int32_t)fx_number, fx->pos.x_pos, fx->pos.y_pos,
			        fx->pos.z_pos, (int32_t)fx->room_number, (int32_t)fx->fallspeed, end ? end : "flies",
			        (int32_t)lara_hp_in, (int32_t)lara_item->hit_points, (int32_t)lara.burn, (int32_t)fx->flag2,
			        (int32_t)fx->flag1);
		}
		if (end) {
			KillEffect(fx_number);
		}
		return;
	}

	if (!hit_world) {
		if (room_number != fx->room_number) {
			EffectNewRoom(fx_number, room_number);
		}
		if (!ItemNearLara(&fx->pos, TSORB_NEAR_LARA)) {
			if (family == TOKYOSU_NPC_TYPE_KNIFE) {
				fx->pos.z_rot += TSKNIFE_SPIN; // K 0x1000b6ee (log 867)
				NGTokyoSUTraceKnife(fx_number, "flies", lara_item->hit_points);
			}
			return; // still in flight
		}
		const int16_t lara_hp_in = lara_item->hit_points;
		lara_item->hit_points -= (int16_t)damage;
		lara_item->hit_status = 1;
		if (family == TOKYOSU_NPC_TYPE_ORB_A) {
			// The 0x80 family bursts on contact. A Lara who survives it cries
			// out and flinches for five frames (DLL 0x1000b4f5):
			//     SoundEffect(31, &lara_item->pos, 0)
			//     frames = 5
			//     quadrant = (uint16)(lara y_rot - phd_atan(fx.z - lara.z,
			//                         fx.x - lara.x) - 0x6000) >> 14
			// consumed by NGTokyoSUAfterLaraControl.
			if (lara_item->hit_points > 0) {
				SoundEffect(SFX_LARA_INJURY, &lara_item->pos, SFX_DEFAULT);
				ng_tokyosu_flinch_frames = 5;
				ng_tokyosu_flinch_quadrant = (int16_t)((uint16_t)(lara_item->pos.y_rot -
				        phd_atan(fx->pos.z_pos - lara_item->pos.z_pos, fx->pos.x_pos - lara_item->pos.x_pos) -
				        0x6000) >> 14);
			}
			NGTokyoSUPlaySlotSound(fx->object_number, TOKYOSU_SOUND_HIT_LARA, &fx->pos);
			TriggerExplosionSparks(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, 3, -2,
			                       room[fx->room_number].flags & 1, fx->room_number);
			for (int32_t i = 0; i < 3; i++) {
				TriggerExplosionSparks(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, 2, 0,
				                       room[fx->room_number].flags & 1, fx->room_number);
			}
		} else {
			NGTokyoSUPlaySlotSound(fx->object_number, TOKYOSU_SOUND_HIT_LARA, &fx->pos);
			DoBloodSplat(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos,
			             (int16_t)(3 + (GetRandomControl() & 3)), lara_item->pos.y_rot,
			             lara_item->room_number);
		}
		if (family == TOKYOSU_NPC_TYPE_KNIFE) {
			NGTokyoSUTraceKnife(fx_number, "hits Lara", lara_hp_in);
		}
		KillEffect(fx_number);
		return;
	}

	// Hit floor or ceiling.
	if (family == TOKYOSU_NPC_TYPE_ORB_A) {
		TriggerExplosionSparks(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, 3, -2,
		                       room[fx->room_number].flags & 1, fx->room_number);
		for (int32_t i = 0; i < 3; i++) {
			TriggerExplosionSparks(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, 2, 0,
			                       room[fx->room_number].flags & 1, fx->room_number);
		}
		NGTokyoSUPlaySlotSound(fx->object_number, TOKYOSU_SOUND_DEATH, &fx->pos);
		// A splash-damage check: within 1024 units, Lara still takes the
		// type's SECOND damage word (DLL fallback 0x32/50).
		int32_t dx = fx->pos.x_pos - lara_item->pos.x_pos;
		int32_t dy = fx->pos.y_pos - lara_item->pos.y_pos;
		int32_t dz = fx->pos.z_pos - lara_item->pos.z_pos;
		if (dx * dx + dy * dy + dz * dz < 0x100000) {
			int32_t splash = (decl && decl->damage[1] >= 0) ? decl->damage[1] : 50;
			lara_item->hit_points -= (int16_t)splash;
			lara_item->hit_status = 1;
		}
	} else {
		// The 0x90 family throws a ricochet burst back towards Lara. The DLL
		// hands its own FX_INFO* straight to TriggerRicochetSpark (whose
		// fourth field is a room number, not the FX's rotations) - a real
		// GAME_VECTOR is built here instead, so the sparks land in the right
		// room rather than a garbage one.
		GAME_VECTOR pos;
		pos.x = fx->pos.x_pos;
		pos.y = fx->pos.y_pos;
		pos.z = fx->pos.z_pos;
		pos.room_number = fx->room_number;
		int32_t ang = mGetAngle(fx->pos.z_pos, fx->pos.x_pos, lara_item->pos.z_pos, lara_item->pos.x_pos) >> 4;
		TriggerRicochetSpark(&pos, ang & 0xfff, 3, 0);
		NGTokyoSUPlaySlotSound(fx->object_number, TOKYOSU_SOUND_DEATH, &fx->pos);
		if (family == TOKYOSU_NPC_TYPE_KNIFE) {
			NGTokyoSUTraceKnife(fx_number, "hits floor or ceiling", lara_item->hit_points);
		}
	}
	KillEffect(fx_number);
}

// The per-item control for the "harpy" (customize NPC type 0x88), transcribed
// from the DLL's control at 0x1000d240 (state jump table at 0x1000d9ec). Same
// port conventions as the other declared TokyoSU NPCs: drop reveal at the
// death, EnableBaddieAI on first tick.
static void NGTokyoSUHarpyControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
			fresh->flags = 0;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_HARPY);
	// The DLL reads the record's three damage words in table order and uses
	// them for states 4, 7 and 8 respectively - not in range order.
	int16_t dmg_medium = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSHARPY_DEFAULT_DAMAGE_MED;
	int16_t dmg_far    = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSHARPY_DEFAULT_DAMAGE_FAR;
	int16_t dmg_close  = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSHARPY_DEFAULT_DAMAGE_CLOSE;

	CREATURE_INFO *harpy = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		// Real DLL behaviour (see the decode above): explode immediately and
		// remove the item outright, exactly the sequence this engine's own
		// CreatureDie(item, explode=true) already performs for the identical
		// "Enemy explodes" case (box.cpp's NEF_EXPLODE handling) -
		// ExplodingDeath2 + KillItem + DisableBaddieAI. No fade, no
		// grace period - one frame at hp<=0 and the item is gone.
		//
		// Neither CreatureDie nor KillItem ever touch item->status (confirmed
		// in the DLL too - it doesn't set it either, because the real engine's
		// notion of "gone" for a level item doesn't depend on it the way this
		// port's generic AddEffect/status bookkeeping does). Left at
		// ITEM_ACTIVE, this whole block re-ran EVERY FRAME forever after death
		// (confirmed live: status=1 active=0 at gc=7800, many seconds after a
		// kill at gc=200) - re-exploding silently every frame, and permanently
		// defeating both the "reveal drops" gate below (which tested
		// status==ITEM_DEACTIVATED, which this port's CreatureDie never sets)
		// and this item's own `AddEffect=NG_ADD_FLAME` (Kitten4.tr4 attaches
		// one to every slot-437 instance, both waves - trng_add_effect.cpp's
		// NGUpdateAddEffects only stops drawing an effect once its owner is
		// non-active AND status != ITEM_ACTIVE, so a permanently-ITEM_ACTIVE
		// corpse kept its flame burning forever - the "leftover fire"
		// reported from play). Setting status here is a PORT-SIDE bookkeeping
		// fix, not a DLL behavior change, and explicitly detaching the effect
		// covers the case for a LEVEL item that KillItem's own cleanup skips
		// (it only auto-detaches effects for item_num >= level_items, i.e.
		// dynamically-spawned items - see items.cpp KillItem).
		if (item->status == ITEM_ACTIVE) {
			// The sound is the type's own Customize word (DLL 0x1000d315:
			// `if (word1 != -1) SoundEffect(word1, &item->pos, 0)`, before the
			// burst). Two fixed explosion sounds stood here until review
			// round 2; Kitten declares no death sound for its harpies.
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
			CreatureDie(item_number, true);
			item->status = ITEM_DEACTIVATED;
			NGRemoveAllEffectsFromItem(item_number);
			NGTokyoSURevealDropsForNPC(item_number); // idempotent (log 851)
		}
		return;
	}

	harpy->enemy = lara_item;

	// The DLL reconfigures the LOT every frame before CreatureAIInfo: ground
	// values here, flying values inside the state-13 branch below (which then
	// re-runs CreatureAIInfo so it sees the flyer zone).
	harpy->LOT.step = TSHARPY_LOT_STEP;
	harpy->LOT.drop = TSHARPY_LOT_DROP;
	harpy->LOT.fly = 0;
	harpy->LOT.zone = BASIC_ZONE;
	CreatureAIInfo(item, &info);
	if (room[lara_item->room_number].flags & 1) {
		info.enemy_zone |= 0x4000; // Lara is unreachable while she is in water
	}

	// The ranged-attack gate. Both windows are 45 degrees wide, one either
	// side of dead ahead, and only open when Lara is out of reach anyway -
	// a different zone, or beyond ~3840 units. OCB bit pattern 2 disables it.
	int32_t shoot_a = 0, shoot_b = 0;
	if ((item->trigger_flags & 3) != 2 && Targetable(item, &info)) {
		if (info.zone_number != info.enemy_zone || info.distance > TSHARPY_DIST_SHOOT) {
			if ((uint16_t)(info.angle - 1) <= TSHARPY_AIM_CONE) {
				shoot_a = 1;
			} else if ((uint16_t)(info.angle + 0x1fff) <= TSHARPY_AIM_CONE) {
				shoot_b = 1;
			}
		}
	}

	if (!(item->trigger_flags & 3)) {
		if (item->current_anim_state == TSHARPY_STATE_FLY) {
			if ((harpy->flags & TSHARPY_FLAG_FLY) && harpy->mood != ESCAPE_MOOD &&
			        info.zone_number == info.enemy_zone) {
				harpy->flags &= ~TSHARPY_FLAG_FLY;
			}
			harpy->LOT.step = TSHARPY_LOT_FLY_STEP;
			harpy->LOT.drop = TSHARPY_LOT_FLY_DROP;
			harpy->LOT.fly = TSHARPY_LOT_FLY;
			harpy->LOT.zone = FLYER_ZONE;
			CreatureAIInfo(item, &info);
			if (room[lara_item->room_number].flags & 1) {
				info.enemy_zone |= 0x4000;
			}
		} else if (info.zone_number != info.enemy_zone && !shoot_a && !shoot_b &&
		           (!info.ahead || harpy->mood == BORED_MOOD)) {
			harpy->flags |= TSHARPY_FLAG_FLY;
		} else if (harpy->mood == ESCAPE_MOOD) {
			harpy->flags |= TSHARPY_FLAG_FLY;
		}
	}

	if (info.ahead)
		head = info.angle;
	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	angle = CreatureTurn(item, harpy->maximum_turn);

	switch (item->current_anim_state) {
		case TSHARPY_STATE_HUB:
			harpy->maximum_turn = 0;
			item->goal_anim_state = TSHARPY_STATE_IDLE;
			break;

		case TSHARPY_STATE_IDLE:
			// The dispatch hub. Note the DLL clears the two fire flags and the
			// joint-swap flag here, so a shot always begins from state 9/10.
			harpy->flags &= ~(TSHARPY_FLAG_FIRE_A | TSHARPY_FLAG_FIRE_B | TSHARPY_FLAG_JOINT_A);
			harpy->maximum_turn = 0;
			if (harpy->flags & TSHARPY_FLAG_FLY) {
				item->goal_anim_state = TSHARPY_STATE_FLY;
			} else if (item->touch_bits & TSHARPY_TOUCH_MASK) {
				item->goal_anim_state = TSHARPY_STATE_ATTACK_CLOSE;
			} else if (info.bite && info.distance < TSHARPY_DIST_CLOSE) {
				item->goal_anim_state = TSHARPY_STATE_ATTACK_CLOSE;
			} else if (info.bite && info.distance < TSHARPY_DIST_MEDIUM) {
				item->goal_anim_state = TSHARPY_STATE_ATTACK_MED;
			} else if (shoot_a) {
				item->goal_anim_state = TSHARPY_STATE_AIM_A;
			} else if (shoot_b) {
				item->goal_anim_state = TSHARPY_STATE_AIM_B;
			} else if (harpy->mood == BORED_MOOD ||
			           (harpy->mood == STALK_MOOD && info.distance < TSHARPY_DIST_STALK)) {
				item->goal_anim_state = TSHARPY_STATE_HOVER_ENTRY;
			} else {
				item->goal_anim_state = TSHARPY_STATE_APPROACH;
			}
			break;

		case TSHARPY_STATE_HOVER_ENTRY:
			harpy->maximum_turn = 0;
			head = 0;
			if (shoot_a || shoot_b || (harpy->flags & TSHARPY_FLAG_FLY)) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			} else if (harpy->mood == STALK_MOOD) {
				if (info.distance >= TSHARPY_DIST_STALK) {
					item->goal_anim_state = TSHARPY_STATE_IDLE;
				} else if (info.zone_number == info.enemy_zone || GetRandomControl() < 0x100) {
					item->goal_anim_state = TSHARPY_STATE_HOVER;
				}
			} else if (harpy->mood == BORED_MOOD && GetRandomControl() < 0x100) {
				item->goal_anim_state = TSHARPY_STATE_HOVER;
			} else if (harpy->mood == ATTACK_MOOD || harpy->mood == ESCAPE_MOOD) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			}
			break;

		case TSHARPY_STATE_HOVER:
			harpy->maximum_turn = TSHARPY_TURN_HOVER;
			if (shoot_a || shoot_b || (harpy->flags & TSHARPY_FLAG_FLY) ||
			        harpy->mood == ATTACK_MOOD || harpy->mood == ESCAPE_MOOD) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			} else if (harpy->mood == BORED_MOOD) {
				if (GetRandomControl() < 0x50) {
					item->goal_anim_state = TSHARPY_STATE_HOVER_ENTRY;
				}
			} else if (harpy->mood == STALK_MOOD) {
				if (info.zone_number != info.enemy_zone) {
					if (GetRandomControl() < 0x50) {
						item->goal_anim_state = TSHARPY_STATE_HOVER_ENTRY;
					}
				} else if (info.distance > TSHARPY_DIST_STALK) {
					item->goal_anim_state = TSHARPY_STATE_IDLE;
				}
			}
			break;

		case TSHARPY_STATE_APPROACH:
			harpy->maximum_turn = TSHARPY_TURN_FAST;
			if (harpy->flags & TSHARPY_FLAG_FLY) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			} else if (item->touch_bits & TSHARPY_TOUCH_MASK) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			} else if (info.bite && info.distance < TSHARPY_DIST_MEDIUM) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			} else if (info.ahead && info.distance < TSHARPY_DIST_LUNGE) {
				item->goal_anim_state = TSHARPY_STATE_ATTACK_FAR;
			} else if (shoot_a || shoot_b || harpy->mood == BORED_MOOD ||
			           (harpy->mood == STALK_MOOD && info.distance < TSHARPY_DIST_STALK)) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			}
			break;

		case TSHARPY_STATE_ATTACK_MED:
			if (!item->required_anim_state && (item->touch_bits & TSHARPY_TOUCH_MASK)) {
				CreatureEffect(item, &tokyosu_harpy_bite, DoBloodSplat);
				lara_item->hit_points -= dmg_medium;
				lara_item->hit_status = 1;
				item->required_anim_state = TSHARPY_STATE_IDLE;
			}
			break;

		case TSHARPY_STATE_ATTACK_FAR:
			if (!item->required_anim_state && (item->touch_bits & TSHARPY_TOUCH_MASK)) {
				CreatureEffect(item, &tokyosu_harpy_bite, DoBloodSplat);
				lara_item->hit_points -= dmg_far;
				lara_item->hit_status = 1;
				item->required_anim_state = TSHARPY_STATE_APPROACH;
			}
			break;

		case TSHARPY_STATE_ATTACK_CLOSE:
			if (!item->required_anim_state && (item->touch_bits & TSHARPY_TOUCH_MASK)) {
				CreatureEffect(item, &tokyosu_harpy_bite, DoBloodSplat);
				lara_item->hit_points -= dmg_close;
				lara_item->hit_status = 1;
				item->required_anim_state = TSHARPY_STATE_IDLE;
			}
			break;

		case TSHARPY_STATE_AIM_A:
			harpy->flags |= TSHARPY_FLAG_FIRE_A | TSHARPY_FLAG_JOINT_A;
			item->goal_anim_state = shoot_a ? TSHARPY_STATE_FIRE : TSHARPY_STATE_IDLE;
			break;

		case TSHARPY_STATE_AIM_B:
			harpy->flags |= TSHARPY_FLAG_FIRE_B;
			item->goal_anim_state = shoot_b ? TSHARPY_STATE_FIRE : TSHARPY_STATE_IDLE;
			break;

		case TSHARPY_STATE_FIRE:
			// The orb itself. Which arm fires is whichever flag the aim state
			// set; the flag is consumed so the shot happens exactly once.
			ng_tokyosu_firing_object = item->object_number;
			if (harpy->flags & TSHARPY_FLAG_FIRE_A) {
				harpy->flags &= ~TSHARPY_FLAG_FIRE_A;
				CreatureEffect(item, &tokyosu_harpy_hand_a, NGTokyoSUSpawnOrbB);
			} else if (harpy->flags & TSHARPY_FLAG_FIRE_B) {
				harpy->flags &= ~TSHARPY_FLAG_FIRE_B;
				CreatureEffect(item, &tokyosu_harpy_hand_b, NGTokyoSUSpawnOrbA);
			}
			ng_tokyosu_firing_object = -1;
			break;

		case TSHARPY_STATE_FLY:
			harpy->maximum_turn = TSHARPY_TURN_FAST;
			if (!(harpy->flags & TSHARPY_FLAG_FLY) && item->pos.y_pos == item->floor) {
				item->goal_anim_state = TSHARPY_STATE_IDLE;
			}
			break;

		default:
			break;
	}

	// Which joint tracks Lara swaps with the arm that is aiming.
	if (harpy->flags & TSHARPY_FLAG_JOINT_A) {
		CreatureJoint(item, 0, head);
		harpy->joint_rotation[1] = 0;
	} else {
		CreatureJoint(item, 1, head);
		harpy->joint_rotation[0] = 0;
	}
	CreatureAnimation(item_number, angle, 0);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The per-item control for the "tiger" (customize NPC type 0xe0): a faithful
// port of the DLL's control near 0x10011a00, driven onto slot 430's own
// animation graph in Kitten1.tr4/Kitten3.tr4. Like the other declared NPCs
// there is no scenery fallback and the same port conventions hold: not
// intelligent, self-latched after_death + drop reveal, EnableBaddieAI on
// first tick. See the TSTIGER_ constants above for the state graph and the
// approximated lunge gate.
static void NGTokyoSUTigerControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_TIGER);
	int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSTIGER_DEFAULT_DAMAGE;

	CREATURE_INFO *tiger = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSTIGER_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSTIGER_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSTIGER_STATE_DEATH;
		}
	} else {
		tiger->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, tiger->maximum_turn);

		switch (item->current_anim_state) {
			case TSTIGER_STATE_HUB:
				tiger->maximum_turn = 0;
				if (tiger->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSTIGER_STATE_WALK;
				} else if (tiger->mood == BORED_MOOD) {
					item->goal_anim_state = TSTIGER_STATE_WALK;
				} else if (info.ahead && info.distance < TSTIGER_DIST_CLOSE) {
					item->goal_anim_state = TSTIGER_STATE_ATTACK;
				} else if (info.ahead && info.distance < TSTIGER_DIST_MED) {
					tiger->maximum_turn = TSTIGER_TURN_APPROACH;
					item->goal_anim_state = TSTIGER_STATE_APPROACH;
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
					item->required_anim_state = 0;
				} else if (tiger->mood == ATTACK_MOOD) {
					item->goal_anim_state = TSTIGER_STATE_RUN;
				} else if (GetRandomControl() < TSTIGER_IDLE_CHANCE) {
					item->goal_anim_state = TSTIGER_STATE_FIDGET;
				} else {
					item->goal_anim_state = TSTIGER_STATE_RUN;
				}
				break;

			case TSTIGER_STATE_WALK:
				tiger->maximum_turn = TSTIGER_TURN_APPROACH;
				if (tiger->mood != BORED_MOOD || GetRandomControl() < TSTIGER_IDLE_CHANCE) {
					item->goal_anim_state = TSTIGER_STATE_HUB;
					item->required_anim_state = TSTIGER_STATE_FIDGET;
				}
				break;

			case TSTIGER_STATE_RUN:
				tiger->maximum_turn = TSTIGER_TURN_RUN;
				if (tiger->mood == BORED_MOOD) {
					item->goal_anim_state = TSTIGER_STATE_HUB;
					tiger->flags = 0;
				} else if (!tiger->flags && info.ahead && info.distance < TSTIGER_LUNGE_RANGE) {
					// The DLL also gates this on a Lara-state flag this port
					// cannot read from AI_INFO - approximated as distance +
					// the strike latch alone; see the constants comment above.
					item->goal_anim_state = TSTIGER_STATE_LUNGE;
					tiger->flags = 0;
				} else if (tiger->flags && info.ahead) {
					item->goal_anim_state = TSTIGER_STATE_HUB;
					tiger->flags = 0;
				} else if (tiger->mood != ATTACK_MOOD && GetRandomControl() < TSTIGER_IDLE_CHANCE) {
					item->goal_anim_state = TSTIGER_STATE_HUB;
					item->required_anim_state = TSTIGER_STATE_FIDGET;
					tiger->flags = 0;
				} else {
					tiger->flags = 0;
				}
				break;

			case TSTIGER_STATE_ATTACK:
			case TSTIGER_STATE_LUNGE:
			case TSTIGER_STATE_APPROACH:
				// One damage roll per state entry, on first touch.
				if (!tiger->flags && item->touch_bits) {
					lara_item->hit_points -= dmg;
					lara_item->hit_status = 1;
					CreatureEffect(item, &tokyosu_tiger_bite, DoBloodSplat);
					tiger->flags = 1;
				}
				break;

			default:
				break;
		}
	}

	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The per-item control for the "hunter" (customize NPC type 0x120): a
// faithful port of the DLL's control near 0x10013720, driven onto slot 443's
// own animation graph (Kitten1/2/3.tr4). An armed NPC that fires on Lara like
// a gunman - see the type constant's own comment for why this is named
// HUNTER, not GUIDE, and why that naming is deliberate. Like the other
// declared NPCs there is no scenery fallback and the same port conventions
// hold: drop reveal at the death, EnableBaddieAI on first tick. The reload counter reuses CREATURE_INFO's
// generic ->flags field as a small countdown (matching the DLL's own reuse of
// a single per-item word for it), not as a boolean latch the way the
// cowboy/tiger use it.
static void NGTokyoSUHunterControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_HUNTER);
	int16_t dmg_a = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSHUNTER_DEFAULT_DAMAGE;
	int16_t dmg_b = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSHUNTER_DEFAULT_DAMAGE;

	CREATURE_INFO *hunter = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0, torso = 0;

	if (item->fired_weapon) {
		PHD_VECTOR pos;
		pos.x = tokyosu_hunter_gun.x;
		pos.y = tokyosu_hunter_gun.y;
		pos.z = tokyosu_hunter_gun.z;
		GetJointAbsPosition(item, &pos, tokyosu_hunter_gun.mesh_num);
		TriggerDynamic(pos.x, pos.y, pos.z, 2 * item->fired_weapon + 8, 24, 16, 4);
		item->fired_weapon--;
	}

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSHUNTER_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSHUNTER_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSHUNTER_STATE_DEATH;
		}
	} else {
		hunter->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, hunter->maximum_turn);

		switch (item->current_anim_state) {
			case TSHUNTER_STATE_HUB:
				// DLL 0x1001385a: the DWORD write zeroing maximum_turn also
				// zeroes the adjacent reload counter (CREATURE_INFO->flags).
				hunter->maximum_turn = 0;
				hunter->flags = 0;
				if (hunter->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSHUNTER_STATE_RUN;
				} else if (Targetable(item, &info)) {
					// Far away AND reachable (same zone): close the distance.
					// Anything else targetable: shoot NOW, via a random one of
					// the two quick-raise states.
					if (info.distance >= TSHUNTER_DIST_FAR && info.zone_number == info.enemy_zone) {
						item->goal_anim_state = TSHUNTER_STATE_WALK;
					} else {
						item->goal_anim_state = (GetRandomControl() >= TSHUNTER_RANDOM_SPLIT)
						                        ? TSHUNTER_STATE_QUICK_B : TSHUNTER_STATE_QUICK_A;
					}
				} else if (hunter->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSHUNTER_STATE_ALERT;
				} else if (info.distance > TSHUNTER_DIST_MED) {
					item->goal_anim_state = TSHUNTER_STATE_RUN;
				} else {
					item->goal_anim_state = TSHUNTER_STATE_WALK;
				}
				break;

			case TSHUNTER_STATE_WALK:
				// Same DWORD-write side effect as HUB: reload counter cleared.
				hunter->maximum_turn = TSHUNTER_TURN_WALK;
				hunter->flags = 0;
				if (hunter->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSHUNTER_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = (info.distance >= TSHUNTER_DIST_FAR
					                         && info.zone_number == info.enemy_zone)
					                        ? TSHUNTER_STATE_AIM_FAR : TSHUNTER_STATE_HUB;
				} else if (hunter->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSHUNTER_STATE_HUB;
				} else if (info.distance > TSHUNTER_DIST_MED) {
					item->goal_anim_state = TSHUNTER_STATE_RUN;
				}
				break;

			case TSHUNTER_STATE_RUN:
				hunter->maximum_turn = TSHUNTER_TURN_RUN;
				tilt = (int16_t)((angle - TSHUNTER_TURN_RUN) >> 1);
				if (info.ahead)
					head = info.angle;
				if (hunter->mood == ESCAPE_MOOD) {
					// stay - keep running
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSHUNTER_STATE_WALK;
				} else if (hunter->mood == BORED_MOOD || hunter->mood == STALK_MOOD) {
					item->goal_anim_state = TSHUNTER_STATE_WALK;
				}
				break;

			case TSHUNTER_STATE_ALERT:
				if (info.ahead)
					head = info.angle;
				if (Targetable(item, &info)) {
					item->goal_anim_state = TSHUNTER_STATE_AIM_A;
				} else if (hunter->mood != BORED_MOOD) {
					item->goal_anim_state = TSHUNTER_STATE_HUB;
				} else if (!info.ahead) {
					item->goal_anim_state = TSHUNTER_STATE_HUB;
				}
				break;

			case TSHUNTER_STATE_AIM_A:
			case TSHUNTER_STATE_FIRE_A:
				if (info.ahead)
					torso = info.angle;
				if (hunter->flags) {
					hunter->flags--;
				} else {
					ShotLara(item, &info, &tokyosu_hunter_gun, torso, dmg_a);
					hunter->flags = TSHUNTER_RELOAD_DELAY;
					item->fired_weapon = 2;
				}
				break;

			case TSHUNTER_STATE_QUICK_A:
			case TSHUNTER_STATE_QUICK_B:
				// DLL 0x10013a5d (one body for both): commit to the matching
				// fire state while Lara stays targetable, bail to HUB the
				// moment she is not. The two raise anims chain straight into
				// the fire anims, so the shot lands with no reload countdown.
				hunter->flags = 0;
				if (info.ahead) {
					torso = info.angle;
					if (Targetable(item, &info)) {
						item->goal_anim_state =
						    (item->current_anim_state == TSHUNTER_STATE_QUICK_A)
						    ? TSHUNTER_STATE_AIM_A : TSHUNTER_STATE_FIRE_B;
					} else {
						item->goal_anim_state = TSHUNTER_STATE_HUB;
					}
				}
				break;

			case TSHUNTER_STATE_AIM_FAR:
				hunter->flags = 0;
				if (info.ahead) {
					torso = info.angle;
					item->goal_anim_state = Targetable(item, &info)
					                        ? TSHUNTER_STATE_FIRE_A : TSHUNTER_STATE_WALK;
				}
				break;

			case TSHUNTER_STATE_FIRE_B:
				// Unlike the state-5/6 body (whose anims chain out on their
				// own), this one loops - the DLL gives it explicit exits.
				if (item->goal_anim_state != TSHUNTER_STATE_HUB
				    && (hunter->mood == ESCAPE_MOOD
				        || info.distance > TSHUNTER_DIST_FAR
				        || !Targetable(item, &info))) {
					item->goal_anim_state = TSHUNTER_STATE_HUB;
				}
				if (info.ahead)
					torso = info.angle;
				if (hunter->flags) {
					hunter->flags--;
				} else {
					ShotLara(item, &info, &tokyosu_hunter_gun, torso, dmg_b);
					hunter->flags = TSHUNTER_RELOAD_DELAY;
					item->fired_weapon = 2;
				}
				break;

			default:
				if (info.ahead)
					head = info.angle;
				break;
		}
	}

	CreatureTilt(item, tilt);
	// DLL joint mapping: joint 0 gets the torso twist (aim states), joint 1
	// the head look (movement states).
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, tilt);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The "goon shotgun" (customize NPC type 0x118). Setup at Plugin_TokyoSU.dll
// 0x100142a0, control at 0x10013de0 - a sibling of the hunter/"Goon Machine
// Gun" (0x120) above, sharing the exact same distances (DIST_FAR 0x900000,
// DIST_MED 0x400000) and turn rates (TURN_WALK 0x222, TURN_RUN 0x38e) byte for
// byte, and the same shared engine helpers (Targetable, CreatureAIInfo,
// CreatureMood, a ShotLara-equivalent). Two things genuinely differ and are
// confirmed straight off this type's own setup record: the HP fallback used
// when the level's declaration leaves it IGNORE is 0x19 (25), not hunter's
// 20, and BOTH damage fallbacks are 0x96
// (150) - a single shotgun blast hits far harder than the machine-gun's
// per-tick 30, which is the right shape for the weapon. radius 102 (0x66),
// pivot_length 0, shadow 128 and bite_offset 6 - the same humanoid stats as
// the hunter's, from the corrected field mapping (the old decode had every
// field shifted one slot - log 426).
//
// State graph: the jump table is 10 entries (hunter's is 11 - this type has
// one fewer fire state), rel anim numbers off slot 437's own anim_index
// (confirmed via tr4_anims.py, Kitten1.tr4 slot 437/ANIMATING6): death is rel
// 18, carries ACMD_KILL, and IS control-state 7 (its jump-table entry falls
// straight to the shared animation tail with no extra per-state logic,
// exactly like every other type here handles death outside the switch).
//
// Every state below is now transcribed branch-by-branch from this type's OWN
// control at 0x10013de0 (jump table 0x10014264) - the original "ported by
// SHAPE from hunter" shortcut for states 1-3/8-9 turned out to be wrong in
// the two ways that mattered most and shipped a goon who wandered without
// firing. What the DLL actually does, and the earlier pass missed:
//   * States 1 and 2 are the REVERSE of the hunter's: state 1 is WALK
//     (maximum_turn 0x222; slot 437's rel-0 anim is the walk cycle and
//     carries state 1) and state 2 is the hub (turn 0). Both, as in the
//     hunter, zero the reload counter via the DLL's DWORD maximum_turn write.
//   * The hub's targetable branch goes straight to a random quick-raise
//     state - 8 or 9 for this type (not 8/10) - unless Lara is >= DIST_FAR
//     away AND in the same zone (then it walks closer). A walking goon that
//     can target a far same-zone Lara fires the walking shot (state 6)
//     without stopping.
//   * State 8's raise anim (rel 1) chains into the state-4 fire anim on its
//     own - the control body only clears the reload latch and tracks the
//     torso, with no transitions at all. State 9 escalates to 10 by control.
//   * The fire body (4/10 shared) is a single-shot LATCH, not a countdown:
//     it fires only when flags == 0 and sets flags = 1; the pump-action
//     cadence comes from the anim graph cycling fire -> re-aim (state 8,
//     which clears the latch) -> fire. It also carries the explicit exits
//     back to the hub (escape mood / > DIST_FAR / not targetable). State 6
//     is the same latch shape with the second damage word and no exits (its
//     anim returns to the walk on its own).
#define TSGOON_STATE_WALK     1   // rel-0 anim (the spawn/default) is the walk cycle, state 1
#define TSGOON_STATE_HUB      2
#define TSGOON_STATE_ALERT    3
#define TSGOON_STATE_AIM_A    4   // fire body A; shares code with state 10 in the DLL
#define TSGOON_STATE_RUN      5   // confirmed: identical tilt formula to TSHUNTER_STATE_RUN
#define TSGOON_STATE_FIRE_B   6   // fire body B (the walking far shot); anim returns to WALK
#define TSGOON_STATE_DEATH    7   // control-side marker; the death anim's own state is 7
#define TSGOON_STATE_QUICK_A  8   // quick raise; its anim chains into the fire anim by itself
#define TSGOON_STATE_QUICK_B  9   // quick raise; escalates to FIRE_A2 by control
#define TSGOON_STATE_FIRE_A2  10  // second dispatch into the state-4 fire body
#define TSGOON_DEATH_ANIM_REL 18  // 0x12, carries ACMD_KILL (tr4_anims.py, slot 437)
#define TSGOON_TURN_WALK      0x222  // DLL maximum_turn for WALK - identical to TSHUNTER_TURN_WALK
#define TSGOON_TURN_RUN       0x38e  // DLL maximum_turn for RUN - identical to TSHUNTER_TURN_RUN
#define TSGOON_DIST_FAR       0x900000  // squared - identical to TSHUNTER_DIST_FAR
#define TSGOON_DIST_MED       0x400000  // squared - identical to TSHUNTER_DIST_MED
#define TSGOON_RANDOM_SPLIT   0x4000 // of GetRandomControl()'s 0..0x7fff, hub's quick-state pick
#define TSGOON_RADIUS         102    // DLL setup field, offset 0x2c (log 426: the old decode had
                                      // every field shifted one slot - 0x2c radius 102, 0x2e
                                      // shadow 128, 0x30 bite_offset 6, pivot 0x2a = 0)
#define TSGOON_PIVOT          0      // DLL setup field, offset 0x2a
#define TSGOON_SHADOW         128    // DLL setup field, offset 0x2e
#define TSGOON_BITE_OFFSET    6      // DLL setup field, offset 0x30: entry 6 of the plugin's
                                      // OWN bite table, {0,281,40,9} - the real engine DOES
                                      // draw this NPC's gun flash (NGTokyoSUGunFlashBite, log
                                      // 734; it was misread as an index past tomb4's table)
#define TSGOON_DEFAULT_DAMAGE 150    // DLL fallback (0x96) when a script damage word is IGNORE
#define TSGOON_DEFAULT_HP     25     // DLL fallback (0x19) when the script's HP word is IGNORE

// Muzzle bite: entry 6 of the plugin's bite table - the control fires from a
// copy of it (K 0x1002eab4, read at 0x10014166) and the slot's bite_offset
// names it (log 734; a placeholder before).
static BITE_INFO tokyosu_goon_shotgun_gun = { 0, 281, 40, 9 };

// The per-item control for the "goon shotgun" - see the comment block above
// for what is decoded-for-certain vs. adapted-by-shape from the hunter.
static void NGTokyoSUGoonShotgunControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_GOON_SHOTGUN);
	int16_t dmg_a = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSGOON_DEFAULT_DAMAGE;
	int16_t dmg_b = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSGOON_DEFAULT_DAMAGE;

	CREATURE_INFO *goon = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0, torso = 0;

	if (item->fired_weapon) {
		PHD_VECTOR pos;
		pos.x = tokyosu_goon_shotgun_gun.x;
		pos.y = tokyosu_goon_shotgun_gun.y;
		pos.z = tokyosu_goon_shotgun_gun.z;
		GetJointAbsPosition(item, &pos, tokyosu_goon_shotgun_gun.mesh_num);
		TriggerDynamic(pos.x, pos.y, pos.z, 2 * item->fired_weapon + 8, 24, 16, 4);
		item->fired_weapon--;
	}

	if (item->hit_points <= 0) {
		item->hit_points = 0;
		if (item->current_anim_state != TSGOON_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSGOON_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSGOON_STATE_DEATH;
		}
	} else {
		goon->enemy = lara_item;
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, goon->maximum_turn);

		switch (item->current_anim_state) {
			case TSGOON_STATE_WALK:
				// DLL 0x10013ffe. The DWORD write to maximum_turn zeroes the
				// adjacent reload latch too.
				goon->maximum_turn = TSGOON_TURN_WALK;
				goon->flags = 0;
				if (info.ahead)
					head = info.angle;
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGOON_STATE_RUN;
				} else if (Targetable(item, &info)) {
					// A far, same-zone target gets the walking shot (state 6);
					// anything else targetable: stop (hub decides next tick).
					item->goal_anim_state = (info.distance >= TSGOON_DIST_FAR
					                         && info.zone_number == info.enemy_zone)
					                        ? TSGOON_STATE_FIRE_B : TSGOON_STATE_HUB;
				} else if (goon->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSGOON_STATE_HUB;
				} else if (info.distance > TSGOON_DIST_MED) {
					item->goal_anim_state = TSGOON_STATE_RUN;
				}
				break;

			case TSGOON_STATE_HUB:
				// DLL 0x10013f1a - same DWORD-write side effect as WALK.
				goon->maximum_turn = 0;
				goon->flags = 0;
				if (info.ahead)
					head = info.angle;
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGOON_STATE_RUN;
				} else if (Targetable(item, &info)) {
					if (info.distance >= TSGOON_DIST_FAR && info.zone_number == info.enemy_zone) {
						item->goal_anim_state = TSGOON_STATE_WALK;
					} else {
						item->goal_anim_state = (GetRandomControl() >= TSGOON_RANDOM_SPLIT)
						                        ? TSGOON_STATE_QUICK_B : TSGOON_STATE_QUICK_A;
					}
				} else if (goon->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSGOON_STATE_ALERT;
				} else if (info.distance > TSGOON_DIST_MED) {
					item->goal_anim_state = TSGOON_STATE_RUN;
				} else {
					item->goal_anim_state = TSGOON_STATE_WALK;
				}
				break;

			case TSGOON_STATE_RUN:
				goon->maximum_turn = TSGOON_TURN_RUN;
				tilt = (int16_t)((angle - TSGOON_TURN_RUN) >> 1);
				if (info.ahead)
					head = info.angle;
				if (goon->mood == ESCAPE_MOOD) {
					// stay - keep running
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSGOON_STATE_WALK;
				} else if (goon->mood == BORED_MOOD || goon->mood == STALK_MOOD) {
					item->goal_anim_state = TSGOON_STATE_WALK;
				}
				break;

			case TSGOON_STATE_ALERT:
				if (info.ahead)
					head = info.angle;
				if (Targetable(item, &info)) {
					item->goal_anim_state = TSGOON_STATE_AIM_A;
				} else if (goon->mood != BORED_MOOD) {
					item->goal_anim_state = TSGOON_STATE_HUB;
				} else if (!info.ahead) {
					item->goal_anim_state = TSGOON_STATE_HUB;
				}
				break;

			case TSGOON_STATE_AIM_A:
			case TSGOON_STATE_FIRE_A2:
				// DLL 0x1001414f: single-shot latch, then the explicit exits
				// back to the hub. Re-arming happens in states 1/2/8/9.
				if (info.ahead)
					torso = info.angle;
				if (goon->flags == 0) {
					ShotLara(item, &info, &tokyosu_goon_shotgun_gun, torso, dmg_a);
					goon->flags = 1;
					item->fired_weapon = 2;
				}
				if (item->goal_anim_state != TSGOON_STATE_HUB
				    && (goon->mood == ESCAPE_MOOD
				        || info.distance > TSGOON_DIST_FAR
				        || !Targetable(item, &info))) {
					item->goal_anim_state = TSGOON_STATE_HUB;
				}
				break;

			case TSGOON_STATE_QUICK_A:
				// DLL 0x100140fd: no transitions - the raise anim chains into
				// the fire anim on its own. Just re-arm and track the torso.
				goon->flags = 0;
				if (info.ahead)
					torso = info.angle;
				break;

			case TSGOON_STATE_QUICK_B:
				goon->flags = 0;
				if (info.ahead) {
					torso = info.angle;
					if (Targetable(item, &info))
						item->goal_anim_state = TSGOON_STATE_FIRE_A2;
				}
				break;

			case TSGOON_STATE_FIRE_B:
				// Single-shot latch like the state-4 body, no exits - the
				// fire anim returns to the walk cycle by itself.
				if (info.ahead)
					torso = info.angle;
				if (goon->flags == 0) {
					ShotLara(item, &info, &tokyosu_goon_shotgun_gun, torso, dmg_b);
					goon->flags = 1;
					item->fired_weapon = 2;
				}
				break;

			default:
				if (info.ahead)
					head = info.angle;
				break;
		}
	}

	CreatureTilt(item, tilt);
	// DLL joint mapping: joint 0 gets the torso twist (aim states), joint 1
	// the head look (movement states).
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, tilt);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The "bear" (customize NPC type 0x0, family 0x0-0x7; only 0x0 is used).
// Setup 0x100044d0, control 0x10003f00 in Kitten's build - and the control is
// TR1's BearControl, instruction for instruction: the same ten states, the
// same ranges and chances, the same touch mask, the same bite. Transcribed in
// log 764; what stood here before was an approximation made before the DLL
// was read that closely (other state names, one hit per attack state, a
// "graze" that could land once in the bear's life, the fall of a dying bear
// left out).
//
// States - the level's own animation graph agrees (tr4_anims.py, slot 457:
// rel 0 is STOP and offers WALK, RUN, REAR, ROAR, EAT, DEATH; rel 7 is REAR
// and offers STOP, HIND, ROAR, ATTACK2, DEATH):
#define TSBEAR_STATE_WALK     0
#define TSBEAR_STATE_STOP     1
#define TSBEAR_STATE_HIND     2   // walking on its hind legs
#define TSBEAR_STATE_RUN      3
#define TSBEAR_STATE_REAR     4   // up on its hind legs, standing
#define TSBEAR_STATE_ROAR     5
#define TSBEAR_STATE_ATTACK1  6   // the running bite
#define TSBEAR_STATE_ATTACK2  7   // the swipe from its hind legs
#define TSBEAR_STATE_EAT      8   // over a dead Lara
#define TSBEAR_STATE_DEATH    9
#define TSBEAR_DEATH_ANIM_REL 0x13 // 19 (the fall from REAR), chains on to rel 20 which carries ACMD_KILL
#define TSBEAR_TOUCH          0x2406c  // the meshes that hurt: head, front legs, chest
#define TSBEAR_TURN_WALK      0x16c    // 2 deg/frame: WALK and REAR
#define TSBEAR_TURN_RUN       0x38e    // 5 deg/frame
#define TSBEAR_EAT_RANGE      0x90000  // squared (768)
#define TSBEAR_ATTACK_RANGE   0x100000 // squared (1024): RUN -> ATTACK1
#define TSBEAR_PAT_RANGE      0x13d49  // squared (~285): REAR -> ATTACK2
#define TSBEAR_REAR_RANGE     0x400000 // squared (2048)
#define TSBEAR_ROAR_CHANCE    0x50     // of GetRandomControl()'s 0..0x7fff
#define TSBEAR_REAR_CHANCE    0x300
#define TSBEAR_DROP_CHANCE    0x600
#define TSBEAR_RADIUS         341      // DLL setup field, offset 0x2c
#define TSBEAR_PIVOT          0        // DLL setup field, offset 0x2a
#define TSBEAR_SHADOW         128      // DLL setup field, offset 0x2e
#define TSBEAR_DEFAULT_HP     20       // DLL setup fallback 0x14 (Kitten's record leaves hp IGNORE)
// The type's four damage words, in the record's order (K table 0x1001d3aa,
// +0 / +2 / +4 / +6), each with the control's own fallback. Kitten's record
// leaves all of them IGNORE.
#define TSBEAR_DEFAULT_DAMAGE_FALL    200  // word 1: a bear that dies reared up and falls on Lara
#define TSBEAR_DEFAULT_DAMAGE_CHARGE  3    // word 2: every frame a running bear touches her
#define TSBEAR_DEFAULT_DAMAGE_ATTACK1 200  // word 3
#define TSBEAR_DEFAULT_DAMAGE_ATTACK2 400  // word 4

// The DLL's own BITE_INFO at 0x1001b1e0 - TR1's bear head.
static BITE_INFO tokyosu_bear_bite = { 0, 96, 335, 14 };

static void NGTokyoSUBearControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's: an NPC woken by another path than
	// TO_OBJECT may have no AI slot yet; take it on the first tick.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_BEAR);
	const int16_t dmg_fall    = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSBEAR_DEFAULT_DAMAGE_FALL;
	const int16_t dmg_charge  = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSBEAR_DEFAULT_DAMAGE_CHARGE;
	const int16_t dmg_attack1 = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSBEAR_DEFAULT_DAMAGE_ATTACK1;
	const int16_t dmg_attack2 = (decl && decl->damage[3] >= 0) ? decl->damage[3] : TSBEAR_DEFAULT_DAMAGE_ATTACK2;

	CREATURE_INFO *bear = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		// 0x1000400b. A dying bear is walked to STOP or REAR by its own
		// animation graph and falls from there; `flags` here means "it was
		// reared up when it died", and that fall can land on Lara.
		angle = CreatureTurn(item, bear->maximum_turn);

		switch (item->current_anim_state) {
			case TSBEAR_STATE_WALK:
			case TSBEAR_STATE_RUN:
				item->goal_anim_state = TSBEAR_STATE_STOP;
				break;

			case TSBEAR_STATE_STOP:
				bear->maximum_turn = 0;
				bear->flags = 0;
				item->goal_anim_state = TSBEAR_STATE_DEATH;
				break;

			case TSBEAR_STATE_HIND:
				item->goal_anim_state = TSBEAR_STATE_REAR;
				break;

			case TSBEAR_STATE_REAR:
				bear->flags = 1;
				item->goal_anim_state = TSBEAR_STATE_DEATH;
				break;

			case TSBEAR_STATE_DEATH:
				bear->maximum_turn = 0;
				if (bear->flags && (item->touch_bits & TSBEAR_TOUCH)) {
					lara_item->hit_points -= dmg_fall;
					lara_item->hit_status = 1;
					bear->flags = 0;
				}
				break;

			default:
				break;
		}
	} else {
		// 0x100040c6
		bear->enemy = lara_item;   // port convention (see above)
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, bear->maximum_turn);

		const bool dead_enemy = lara_item->hit_points <= 0;

		// 0x10004121: a bear that has been shot plays its type's word-1 sound,
		// if the script gives one, and remembers it - `flags` here is TR1's
		// "hurt by Lara" mark: such a bear comes down from its hind legs and
		// does not rear up again.
		if (item->hit_status) {
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
			bear->flags = 1;
		}

		switch (item->current_anim_state) {
			case TSBEAR_STATE_STOP:
				bear->maximum_turn = 0;
				if (dead_enemy) {
					if (info.bite && info.distance < TSBEAR_EAT_RANGE)
						item->goal_anim_state = TSBEAR_STATE_EAT;
					else
						item->goal_anim_state = TSBEAR_STATE_WALK;
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (bear->mood == BORED_MOOD) {
					item->goal_anim_state = TSBEAR_STATE_WALK;
				} else {
					item->goal_anim_state = TSBEAR_STATE_RUN;
				}
				break;

			case TSBEAR_STATE_WALK:
				bear->maximum_turn = TSBEAR_TURN_WALK;
				if (dead_enemy && (item->touch_bits & TSBEAR_TOUCH) && info.ahead) {
					item->goal_anim_state = TSBEAR_STATE_STOP;
				} else if (bear->mood != BORED_MOOD) {
					item->goal_anim_state = TSBEAR_STATE_STOP;
					if (bear->mood == ESCAPE_MOOD)
						item->required_anim_state = 0;
				} else if (GetRandomControl() < TSBEAR_ROAR_CHANCE) {
					item->required_anim_state = TSBEAR_STATE_ROAR;
					item->goal_anim_state = TSBEAR_STATE_STOP;
				}
				break;

			case TSBEAR_STATE_RUN:
				bear->maximum_turn = TSBEAR_TURN_RUN;
				// Every frame it touches her, with no latch (0x1000422e).
				if (item->touch_bits & TSBEAR_TOUCH) {
					lara_item->hit_points -= dmg_charge;
					lara_item->hit_status = 1;
				}
				if (bear->mood == BORED_MOOD || dead_enemy) {
					item->goal_anim_state = TSBEAR_STATE_STOP;
				} else if (info.ahead && !item->required_anim_state) {
					if (!bear->flags && info.distance < TSBEAR_REAR_RANGE && GetRandomControl() < TSBEAR_REAR_CHANCE) {
						item->required_anim_state = TSBEAR_STATE_REAR;
						item->goal_anim_state = TSBEAR_STATE_STOP;
					} else if (info.distance < TSBEAR_ATTACK_RANGE) {
						item->goal_anim_state = TSBEAR_STATE_ATTACK1;
					}
				}
				break;

			case TSBEAR_STATE_REAR:
				bear->maximum_turn = TSBEAR_TURN_WALK;
				if (bear->flags) {
					item->required_anim_state = 0;
					item->goal_anim_state = TSBEAR_STATE_STOP;
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (bear->mood == BORED_MOOD || bear->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSBEAR_STATE_STOP;
				} else if (info.bite && info.distance < TSBEAR_PAT_RANGE) {
					item->goal_anim_state = TSBEAR_STATE_ATTACK2;
				} else {
					item->goal_anim_state = TSBEAR_STATE_HIND;
				}
				break;

			case TSBEAR_STATE_HIND:
				if (bear->flags) {
					item->required_anim_state = 0;
					item->goal_anim_state = TSBEAR_STATE_REAR;
				} else if (info.ahead && (item->touch_bits & TSBEAR_TOUCH)) {
					item->goal_anim_state = TSBEAR_STATE_REAR;
				} else if (bear->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSBEAR_STATE_REAR;
					item->required_anim_state = 0;
				} else if (bear->mood == BORED_MOOD || GetRandomControl() < TSBEAR_ROAR_CHANCE) {
					item->required_anim_state = TSBEAR_STATE_ROAR;
					item->goal_anim_state = TSBEAR_STATE_REAR;
				} else if (info.distance > TSBEAR_REAR_RANGE || GetRandomControl() < TSBEAR_DROP_CHANCE) {
					item->required_anim_state = TSBEAR_STATE_STOP;
					item->goal_anim_state = TSBEAR_STATE_REAR;
				}
				break;

			case TSBEAR_STATE_ATTACK1:
				if (!item->required_anim_state && (item->touch_bits & TSBEAR_TOUCH)) {
					CreatureEffect(item, &tokyosu_bear_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_attack1;
					lara_item->hit_status = 1;
					item->required_anim_state = TSBEAR_STATE_STOP;
				}
				break;

			case TSBEAR_STATE_ATTACK2:
				if (!item->required_anim_state && (item->touch_bits & TSBEAR_TOUCH)) {
					lara_item->hit_points -= dmg_attack2;
					lara_item->hit_status = 1;
					item->required_anim_state = TSBEAR_STATE_REAR;
				}
				break;

			default:
				break;
		}
	}

	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	// Port convention: latch after_death and reveal the drop when the death
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The giant rat (customize NPC type 0x68, DLL name "Rat") and its water form
// (type 0x70, "Vole"). Transcribed instruction-by-instruction from the Kitten
// DLL: setup 0x1000f030/0x1000ef10, control 0x1000e820, draw 0x1000eea0 - and
// it is TR1's land/swimming rat verbatim (every constant below, and the bite,
// match TR1's Rat.c exactly; even the water attack's odd goal=0 write is
// TR1's own line). One item drives BOTH slots: object_number stays the rat
// slot, item_flags[3] picks the form, and the control/draw swap the vole
// slot's anims and meshes in while it is set.
// ---------------------------------------------------------------------------
#define TSGRAT_STATE_STOP     1
#define TSGRAT_STATE_CHARGE   2   // running attack (anim rel 7 chains into the run loop)
#define TSGRAT_STATE_RUN      3
#define TSGRAT_STATE_BITE     4   // standing attack (anim rel 6)
#define TSGRAT_STATE_DEATH    5
#define TSGRAT_STATE_POSE     6   // rear-up (anim rel 4/5)
#define TSGRAT_DEATH_ANIM_REL 8   // carries ACMD_KILL (tr4_anims.py, slot 432)
#define TSVOLE_STATE_SWIM     1
#define TSVOLE_STATE_ATTACK   2
#define TSVOLE_STATE_DEATH    3
#define TSVOLE_DEATH_ANIM_REL 2   // carries ACMD_KILL (tr4_anims.py, slot 447)
#define TSGRAT_BITE_RANGE     SQUARE(341)   // DLL 0x1c639
#define TSGRAT_CHARGE_RANGE   SQUARE(1536)  // DLL 0x240000
#define TSGRAT_TOUCH_BITS     0x300018f
#define TSGRAT_POSE_CHANCE    0x100         // of GetRandomControl()'s 0..0x7fff
#define TSGRAT_RUN_TURN       0x444         // 6 deg/frame (land)
#define TSGRAT_SWIM_TURN      0x222         // 3 deg/frame (water)
#define TSGRAT_SURFACE_SPEED  32            // y drift toward the water surface, units/frame
#define TSGRAT_DEFAULT_HP     5             // DLL fallback when the record's hp word is IGNORE
#define TSGRAT_DEFAULT_DAMAGE 20            // DLL fallback (0x14) for all three bites
#define TSGRAT_RADIUS         204           // DLL setup field, offset 0x2c
#define TSGRAT_PIVOT          200           // DLL setup field, offset 0x2a
#define TSGRAT_SHADOW         128           // DLL setup field, offset 0x2e

// The DLL's own BITE_INFO at 0x1001b0a0 - byte-identical to TR1's rat_bite.
static BITE_INFO tokyosu_giant_rat_bite = { 0, -11, 108, 3 };

// The slot of a creature's water form - the giant rat's vole, the crocodile's
// alligator - or -1: the slot's type, the level's category-1 record's first
// type for it, that type's slot. The same three tables the projectile chain
// reads (rat 0x1000f043, crocodile 0x10005d4e, the shared draw 0x1000eeb3).
// The DLL resets the record table to "none" on every level and has no
// default, so a level that declares both types but no record pairs nothing.
// The Sword Guardian (log 873) also reads the record's SECOND type, its
// Sparkles: NGTokyoSUPartnerSlot / NGTokyoSUPartnerPaired take which (0 or 1);
// the water-form pair is which 0.
static int32_t NGTokyoSUPartnerSlot(int32_t slot, int32_t which) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !ng_tokyosu_slot_type_plus1[slot]) {
		return -1;
	}
	const int32_t partner = NGTokyoSUProjectileTypeFor((uint16_t)(ng_tokyosu_slot_type_plus1[slot] - 1), which);
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDeclByType(partner);
	if (!decl || decl->slot <= 0 || decl->slot >= NUMBER_OBJECTS || !objects[decl->slot].loaded) {
		return -1;
	}
	return decl->slot;
}

static int32_t NGTokyoSUWaterFormSlot(int32_t slot) {
	return NGTokyoSUPartnerSlot(slot, 0);
}

// The setup's test (rat 0x1000f05d..0x1000f09b, crocodile 0x1000624d..
// 0x1000628b): the record must name a type of the water form's FAMILY, and
// that type's slot must be set up - a slot already carrying another type
// fails its registration. Until log 849 the port's rat took any vole the
// level declared, with or without the record.
static bool NGTokyoSUPartnerPaired(const NGTokyoSUSlotDecl *decl, int32_t which, uint16_t form_family) {
	const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, which);
	const int32_t form_slot = NGTokyoSUPartnerSlot(decl->slot, which);
	return partner >= 0 && TOKYOSU_FAMILY(partner) == form_family && form_slot >= 0 && form_slot != decl->slot &&
	       (!ng_tokyosu_slot_type_plus1[form_slot] ||
	        TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[form_slot] - 1) == form_family);
}

static bool NGTokyoSUWaterFormPaired(const NGTokyoSUSlotDecl *decl, uint16_t form_family) {
	return NGTokyoSUPartnerPaired(decl, 0, form_family);
}

// The vole slot paired with a giant-rat slot, or -1.
static int32_t NGTokyoSUGiantRatCompanionSlot(int32_t rat_slot) {
	return NGTokyoSUWaterFormSlot(rat_slot);
}

// DLL 0x1000eea0: while the water form is active the rat item is drawn with
// the vole slot's meshes (its anim numbers already point into the vole's own
// animations, which is all DrawAnimatingItem needs besides the meshes).
static void NGTokyoSUGiantRatDraw(ITEM_INFO *item) {
	int16_t saved_obj = item->object_number;
	if (item->item_flags[3]) {
		int32_t vole_slot = NGTokyoSUGiantRatCompanionSlot(saved_obj);
		if (vole_slot >= 0)
			item->object_number = (int16_t)vole_slot;
	}
	DrawAnimatingItem(item);
	item->object_number = saved_obj;
}

// The per-item control for the giant rat (customize NPC type 0x68): a faithful
// transcription of the DLL's control at 0x1000e820. Like every other declared
// NPC there is no scenery fallback and the same port conventions hold: not
// intelligent, self-latched after_death + drop reveal, EnableBaddieAI on
// first tick.
static void NGTokyoSUGiantRatControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const int16_t saved_obj = item->object_number;
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(saved_obj, TOKYOSU_NPC_TYPE_GIANT_RAT);
	int16_t dmg_bite   = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSGRAT_DEFAULT_DAMAGE;
	int16_t dmg_charge = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSGRAT_DEFAULT_DAMAGE;
	int16_t dmg_swim   = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSGRAT_DEFAULT_DAMAGE;

	CREATURE_INFO *rat = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (!item->item_flags[3]) {
		// --- land form, on the rat slot's own graph ---
		if (item->hit_points <= 0) {
			item->hit_points = 0;
			if (item->current_anim_state != TSGRAT_STATE_DEATH) {
				item->anim_number = objects[saved_obj].anim_index + TSGRAT_DEATH_ANIM_REL;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = TSGRAT_STATE_DEATH;
			}
			// the DLL skips the water check while dead: a land corpse never
			// becomes a swimming one
		} else {
			rat->enemy = lara_item;
			CreatureAIInfo(item, &info);
			if (info.ahead)
				head = info.angle;
			GetCreatureMood(item, &info, true);
			CreatureMood(item, &info, true);
			angle = CreatureTurn(item, rat->maximum_turn);

			// The two later builds of the plugin play the type's word-1 sound
			// every frame the rat is hit, in its land form (ABC 0x1000effd);
			// the 2019 build that Kitten - the one game with this type - ships
			// has no such read.
			if (item->hit_status && NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) {
				NGTokyoSUPlaySlotSound(saved_obj, TOKYOSU_SOUND_DEATH, &item->pos);
			}

			switch (item->current_anim_state) {
				case TSGRAT_STATE_STOP:
					rat->maximum_turn = 0;
					if (item->required_anim_state)
						item->goal_anim_state = item->required_anim_state;
					else if (info.bite && info.distance < TSGRAT_BITE_RANGE)
						item->goal_anim_state = TSGRAT_STATE_BITE;
					else
						item->goal_anim_state = TSGRAT_STATE_RUN;
					break;

				case TSGRAT_STATE_RUN:
					rat->maximum_turn = TSGRAT_RUN_TURN;
					if (info.ahead && (item->touch_bits & TSGRAT_TOUCH_BITS)) {
						item->goal_anim_state = TSGRAT_STATE_STOP;
					} else if (info.bite && info.distance < TSGRAT_CHARGE_RANGE) {
						item->goal_anim_state = TSGRAT_STATE_CHARGE;
					} else if (info.ahead && GetRandomControl() < TSGRAT_POSE_CHANCE) {
						item->goal_anim_state = TSGRAT_STATE_STOP;
						item->required_anim_state = TSGRAT_STATE_POSE;
					}
					break;

				case TSGRAT_STATE_CHARGE:
					if (!item->required_anim_state && info.ahead &&
					    (item->touch_bits & TSGRAT_TOUCH_BITS)) {
						CreatureEffect(item, &tokyosu_giant_rat_bite, DoBloodSplat);
						lara_item->hit_points -= dmg_charge;
						lara_item->hit_status = 1;
						item->required_anim_state = TSGRAT_STATE_RUN;
					}
					break;

				case TSGRAT_STATE_BITE:
					rat->maximum_turn = TSGRAT_RUN_TURN; // the DLL writes 0x444 here too
					if (!item->required_anim_state && info.ahead &&
					    (item->touch_bits & TSGRAT_TOUCH_BITS)) {
						CreatureEffect(item, &tokyosu_giant_rat_bite, DoBloodSplat);
						lara_item->hit_points -= dmg_bite;
						lara_item->hit_status = 1;
						item->required_anim_state = TSGRAT_STATE_STOP;
					}
					break;

				case TSGRAT_STATE_POSE:
					if (rat->mood != BORED_MOOD || GetRandomControl() < TSGRAT_POSE_CHANCE)
						item->goal_anim_state = TSGRAT_STATE_STOP;
					break;

				default:
					break;
			}

			// every live frame: standing water on this sector turns the rat
			// into its swimming form, snapped to the surface
			int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos,
			                            item->pos.z_pos, item->room_number);
			if (wh != NO_HEIGHT) {
				int32_t vole_slot = NGTokyoSUGiantRatCompanionSlot(saved_obj);
				if (vole_slot >= 0) {
					item->item_flags[3] = 1;
					// the DLL swaps the object for the rest of this tick too
					// (restored below, after the animation step)
					item->object_number = (int16_t)vole_slot;
					item->anim_number = objects[vole_slot].anim_index;
					item->frame_number = anims[item->anim_number].frame_base;
					item->goal_anim_state = item->current_anim_state =
						anims[item->anim_number].current_anim_state;
					item->pos.y_pos = wh;
				}
			}
		}

		CreatureJoint(item, 0, head);
		CreatureAnimation(item_number, angle, 0);
		item->object_number = saved_obj;
	} else {
		// --- water form, on the vole slot's graph. The DLL swaps the vole
		// slot's object in for the duration of the tick and back at the end;
		// the persistent identity stays the rat slot.
		int32_t vole_slot = NGTokyoSUGiantRatCompanionSlot(saved_obj);
		if (vole_slot >= 0)
			item->object_number = (int16_t)vole_slot;

		if (item->hit_points <= 0) {
			item->hit_points = 0;
			if (item->current_anim_state != TSVOLE_STATE_DEATH) {
				item->anim_number = objects[item->object_number].anim_index + TSVOLE_DEATH_ANIM_REL;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = TSVOLE_STATE_DEATH;
			}
		} else {
			rat->enemy = lara_item;
			CreatureAIInfo(item, &info);

			// Lara out of the water is unreachable for a swimmer: unless she
			// is in a water room or wading at least 256 units deep, fake a
			// zone mismatch so the mood logic gives up instead of circling
			// under her (0x7f00 = the DLL's "no water surface" sentinel).
			if (!(room[lara_item->room_number].flags & ROOM_UNDERWATER) &&
			    (lara.water_surface_dist == 0x7f00 || lara.water_surface_dist > -256))
				info.enemy_zone |= 0x4000;

			if (info.ahead)
				head = info.angle;
			GetCreatureMood(item, &info, true);
			CreatureMood(item, &info, true);
			angle = CreatureTurn(item, rat->maximum_turn);

			switch (item->current_anim_state) {
				case TSVOLE_STATE_SWIM:
					rat->maximum_turn = TSGRAT_SWIM_TURN;
					if (info.ahead && (item->touch_bits & TSGRAT_TOUCH_BITS))
						item->goal_anim_state = TSVOLE_STATE_ATTACK;
					break;

				case TSVOLE_STATE_ATTACK:
					rat->maximum_turn = 0;
					if (!item->required_anim_state && info.ahead &&
					    (item->touch_bits & TSGRAT_TOUCH_BITS)) {
						CreatureEffect(item, &tokyosu_giant_rat_bite, DoBloodSplat);
						lara_item->hit_points -= dmg_swim;
						lara_item->hit_status = 1;
						item->required_anim_state = TSVOLE_STATE_SWIM;
					}
					// the DLL (and TR1's own vole) zero the goal here and let
					// the attack anim's authored graph carry the exit
					item->goal_anim_state = 0;
					break;

				default:
					break;
			}
		}

		int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos,
		                            item->pos.z_pos, item->room_number);
		if (item->hit_points > 0 && wh == NO_HEIGHT) {
			// left the water alive: back onto the rat slot's graph (a corpse
			// stays the floating vole even if the water drains)
			item->object_number = saved_obj;
			item->item_flags[3] = 0;
			item->anim_number = objects[saved_obj].anim_index;
			item->frame_number = anims[item->anim_number].frame_base;
			item->goal_anim_state = item->current_anim_state =
				anims[item->anim_number].current_anim_state;
		}

		// the DLL runs the animation step from the floor and then drifts the
		// item toward the water surface at 32 units a frame - a corpse
		// floats up the same way
		int32_t old_y = item->pos.y_pos;
		item->pos.y_pos = item->floor;
		CreatureJoint(item, 0, head);
		CreatureAnimation(item_number, angle, 0);
		if (wh != NO_HEIGHT) {
			if (wh - old_y < -TSGRAT_SURFACE_SPEED)
				item->pos.y_pos = old_y - TSGRAT_SURFACE_SPEED;
			else if (wh - old_y > TSGRAT_SURFACE_SPEED)
				item->pos.y_pos = old_y + TSGRAT_SURFACE_SPEED;
			else
				item->pos.y_pos = wh;
		}

		item->object_number = saved_obj;
	}

	// ACMD_KILL's own after_death assignment is gated on obj->intelligent,
	// which stays clear here - latch it ourselves on the death frame and drop
	// any carried pickups, same as the other TokyoSU NPCs.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The "barracuda" (customize NPC type 0x138). Decoded from Kitten's own DLL
// build: setup 0x10003a80, control 0x10003770 - TR2's barracuda rebuilt on
// tomb4's stock helpers (the BITE_INFO below is byte-identical to TR2's
// barracuda_bite). A pure water creature. Its initialise is a thunk to stock
// InitialiseCreature and InitialiseSlot has no case for an ANIMATING slot, but
// it is NOT pathfound as a ground creature, as this said until log 734: the
// plugin has Plugin_ObjectHelper call it back just before CreateZone, and sets
// the crocodile's swimmer data there (step / drop 0x5000, fly 0x10, CROC_ZONE
// - NGTokyoSUBeforeCreateZone). Its draw is a thunk straight to stock
// DrawAnimatingItem,
// and a dead one floats to the surface via CreatureFloat, which is why the
// slot's death animation carries no ACMD_KILL (CreatureFloat deactivates the
// corpse itself once it reaches the surface). Slot 439's own graph
// (tr4_anims.py): rel 0 is a 2-frame state-3 lead-in chaining into the
// fast-swim loop, so a placed item starts in a real control state with no
// re-seeding needed.
// ---------------------------------------------------------------------------
#define TSBARRACUDA_STATE_HOVER     1  // drift; picks the next move (rel 11 loop)
#define TSBARRACUDA_STATE_SWIM_SLOW 2  // bored/stalk cruise (rel 12 loop)
#define TSBARRACUDA_STATE_SWIM_FAST 3  // chase (rel 13 loop - also the placement pose)
#define TSBARRACUDA_STATE_STRIKE_A  4  // bite out of the hover (rel 3/8, returns to hover)
#define TSBARRACUDA_STATE_STRIKE_B  5  // bite in passing (rel 4/5/16/17, returns to the fast swim)
#define TSBARRACUDA_STATE_DEATH     6  // rel 6 sink/thrash chaining into the rel 7 float loop
#define TSBARRACUDA_DEATH_ANIM_REL  6
#define TSBARRACUDA_TURN_SLOW       0x16c    // DLL maximum_turn for SWIM_SLOW (~2 deg)
#define TSBARRACUDA_TURN_FAST       0x2d8    // DLL maximum_turn for SWIM_FAST (~4 deg)
#define TSBARRACUDA_BITE_RANGE      0x1c639  // squared (341u) - strike-in-passing gate
#define TSBARRACUDA_ATTACK_RANGE    0x718e4  // squared (682u) - hover-strike / slow-down gate
#define TSBARRACUDA_TOUCH_BITS      0xe0     // meshes 5-7, the head
#define TSBARRACUDA_DEFAULT_HP      12       // DLL setup fallback (0xc) when the record's hp word is IGNORE
#define TSBARRACUDA_DEFAULT_DAMAGE  100      // DLL control fallback (0x64); Kitten3's record says 60
#define TSBARRACUDA_RADIUS          204      // DLL setup field, offset 0x2c
#define TSBARRACUDA_PIVOT           200      // DLL setup field, offset 0x2a
#define TSBARRACUDA_SHADOW          128      // DLL setup field, offset 0x2e (tomb4's shadow_size -
                                             // confirmed against DrawAnimatingItem's [obj+0x2e] read)
#define TSBARRACUDA_MIN_DEPTH       256      // CreatureUnderwater clamp, DLL pushes 0x100

// The DLL's own BITE_INFO at 0x1001b200 - byte-identical to TR2's barracuda_bite.
static BITE_INFO tokyosu_barracuda_bite = { 2, -60, 121, 7 };

// The per-item control for the "barracuda" (customize NPC type 0x138): a
// faithful transcription of the DLL's control at 0x10003770 (jump table
// 0x10003a60), driven onto slot 439's own animation graph. The same port
// conventions as the other declared NPCs hold: EnableBaddieAI on first tick,
// drop reveal at the death.
static void NGTokyoSUBarracudaControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_BARRACUDA);
	int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSBARRACUDA_DEFAULT_DAMAGE;

	CREATURE_INFO *fish = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0;

	if (item->hit_points <= 0) {
		if (item->current_anim_state != TSBARRACUDA_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSBARRACUDA_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSBARRACUDA_STATE_DEATH;
		}
		// Dead out of water the DLL holds the corpse frozen (no animation
		// step at all); in water CreatureFloat runs the death anim itself and
		// deactivates the corpse once it reaches the surface.
		if (GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		                   item->room_number) == NO_HEIGHT) {
			return;
		}
		CreatureFloat(item_number);
		// CreatureFloat latches after_death itself, so the sibling controls'
		// status-transition guard would never fire - reveal directly (the
		// helper is idempotent).
		if (item->status == ITEM_DEACTIVATED) {
			NGTokyoSURevealDropsForNPC(item_number);
		}
		return;
	}

	fish->enemy = lara_item;
	CreatureAIInfo(item, &info);

	// DLL 0x1000386c: a Lara who is out of the water (room not flagged, and
	// closer than 256u below the surface) is unreachable. The == 32512 clause
	// is the DLL's own literal (0x7f00 - a wrong-sign NO_HEIGHT, dead in
	// practice since water_surface_dist never takes that value); kept as-is.
	if (!(room[lara_item->room_number].flags & ROOM_UNDERWATER) &&
	    (lara.water_surface_dist == 32512 || lara.water_surface_dist > -256)) {
		info.enemy_zone |= 0x4000;
	}

	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	angle = CreatureTurn(item, fish->maximum_turn);

	switch (item->current_anim_state) {
		case TSBARRACUDA_STATE_HOVER:
			// DLL 0x100038ee: only the strike latch is cleared here - the
			// turn rate carries over from whichever state came before.
			fish->flags = 0;
			if (fish->mood != BORED_MOOD) {
				if (info.ahead && info.distance < TSBARRACUDA_ATTACK_RANGE) {
					item->goal_anim_state = TSBARRACUDA_STATE_STRIKE_A;
				} else if (fish->mood == STALK_MOOD) {
					item->goal_anim_state = TSBARRACUDA_STATE_SWIM_SLOW;
				} else {
					item->goal_anim_state = TSBARRACUDA_STATE_SWIM_FAST;
				}
			} else {
				item->goal_anim_state = TSBARRACUDA_STATE_SWIM_SLOW;
			}
			break;

		case TSBARRACUDA_STATE_SWIM_SLOW:
			fish->maximum_turn = TSBARRACUDA_TURN_SLOW;
			if (fish->mood != BORED_MOOD) {
				if (info.ahead && (item->touch_bits & TSBARRACUDA_TOUCH_BITS)) {
					item->goal_anim_state = TSBARRACUDA_STATE_HOVER;
				} else if (fish->mood != STALK_MOOD) {
					item->goal_anim_state = TSBARRACUDA_STATE_SWIM_FAST;
				}
			}
			break;

		case TSBARRACUDA_STATE_SWIM_FAST:
			// DLL 0x10003981: the DWORD write setting maximum_turn also
			// zeroes the adjacent strike latch (CREATURE_INFO->flags).
			fish->maximum_turn = TSBARRACUDA_TURN_FAST;
			fish->flags = 0;
			if (fish->mood == BORED_MOOD) {
				item->goal_anim_state = TSBARRACUDA_STATE_SWIM_SLOW;
			} else if (info.ahead && info.distance < TSBARRACUDA_BITE_RANGE) {
				item->goal_anim_state = TSBARRACUDA_STATE_STRIKE_B;
			} else if (info.ahead && info.distance < TSBARRACUDA_ATTACK_RANGE) {
				item->goal_anim_state = TSBARRACUDA_STATE_HOVER;
			} else if (fish->mood == STALK_MOOD) {
				item->goal_anim_state = TSBARRACUDA_STATE_SWIM_SLOW;
			}
			break;

		case TSBARRACUDA_STATE_STRIKE_A:
		case TSBARRACUDA_STATE_STRIKE_B:
			// DLL 0x100039cc (one body for both bites): single hit per state
			// entry, on head touch.
			fish->maximum_turn = 0;
			if (!fish->flags && (item->touch_bits & TSBARRACUDA_TOUCH_BITS)) {
				lara_item->hit_points -= dmg;
				lara_item->hit_status = 1;
				CreatureEffect(item, &tokyosu_barracuda_bite, DoBloodSplat);
				fish->flags = 1;
			}
			break;

		default:
			break;
	}

	CreatureJoint(item, 0, 0);
	CreatureAnimation(item_number, angle, 0);
	CreatureUnderwater(item, TSBARRACUDA_MIN_DEPTH);
}

// ---------------------------------------------------------------------------
// TokyoSU npc_type 0xC0 - "Evil Lara" (log 459)
// ---------------------------------------------------------------------------
// The DLL names this type itself: setup 0x10007710 passes 0xC0 and the string
// at 0x1001a2d4 ("Evil Lara") to the shared type resolver 0x100051E0. It is
// TR1's bacon-Lara doppelganger, and Kitten Adventure's level 5 builds a whole
// puzzle out of it: two fenced sky platforms, Lara on one, her twin moving
// point-symmetrically on the other.
//
// The DLL's setup installs initialise 0x100072F0, control 0x10007340,
// draw 0x10007600, collision 0x446BE0 (tomb4's own CreatureCollision), and -
// the detail that makes the whole thing work - REPOINTS THE SLOT AT LARA'S OWN
// animation data (`[obj+8] = objects[LARA].frame_base`,
// `[obj+0x26] = objects[LARA].anim_index`). That is why the control can simply
// copy `lara_item->anim_number` / `frame_number` across: the twin plays Lara's
// animations on a 15-mesh Lara-shaped model.
//
// THE PIVOT IS THE ITEM'S OWN PLACED SECTOR, not its OCB. The initialise packs
// it into the item's `Reserved_38` word (offset 0x38 - NOT 0x2C, which is
// where OcbCode lives; Kitten's item carries OCB 0):
//
//     Reserved_38 = ((x >> 10) << 8) | ((z >> 10) & 0xff)
//
// (the DLL writes it as a shift/xor/mask sequence that LOOKS like a hash - the
// two xors against `x >> 2` cancel outside the byte mask). This port keeps the
// same value in a private table instead, filled at level setup from the .tr4
// placement: T4PlusLevelSetup runs at the end of InitialiseLevel, i.e. BEFORE
// sgRestoreGame, so `items[]` still holds the authored positions there. That
// matters - once the control runs, the item's position IS the mirrored one, so
// re-deriving the pivot from it later would be wrong.
//
// The control then point-reflects Lara about that sector every frame. In
// Kitten5 the pivot is sector (84, 45), which is the boundary between rooms 20
// and 22 - so the twin belongs on the OTHER platform, and an item with no
// control at all stands exactly in the gap between them, which is the bug this
// implements away.
#define TSEVILLARA_HP           1000  // DLL setup [obj+0x28] = 0x3e8. NOT durability:
                                      // the control uses it as a damage ACCUMULATOR.
#define TSEVILLARA_SHADOW        160  // DLL setup [obj+0x2e] = 0xa0
#define TSEVILLARA_DAMAGE_MUL     10  // whatever hurt the twin hurts Lara tenfold
#define TSEVILLARA_FALL_ANIM      32  // Lara's freefall animation
#define TSEVILLARA_FALL_STATE      9
#define TSEVILLARA_LAND_STATE      8
#define TSEVILLARA_FALL_DROP    1024  // the twin falls when its ground is at least
                                      // one click LOWER than the ground under Lara
#define TSEVILLARA_FALL_NUDGE     50  // DLL: [item+0x44] += 0x32 as the fall starts

// One entry per placed Evil Lara in the current level. A private table rather
// than an ITEM_INFO field: this engine has no Reserved_38, and keeping it out
// of the item stream keeps it out of the shared savegame area.
#define MAX_TOKYOSU_EVIL_LARAS 8
static int32_t ng_evil_lara_item[MAX_TOKYOSU_EVIL_LARAS];
static uint16_t ng_evil_lara_pivot[MAX_TOKYOSU_EVIL_LARAS];
static bool ng_evil_lara_falling[MAX_TOKYOSU_EVIL_LARAS];
static int32_t ng_evil_lara_count = 0;
// Which level ng_evil_lara_pivot[] was captured for; see the note in
// NGTokyoSUSetupDeclaredNPCSlots for why re-capture must not happen.
static int32_t ng_evil_lara_pivot_level = -1;

static int32_t NGTokyoSUEvilLaraSlotFor(int32_t item_index) {
	for (int32_t i = 0; i < ng_evil_lara_count; i++) {
		if (ng_evil_lara_item[i] == item_index) {
			return i;
		}
	}
	return -1;
}

// The DLL's initialise (0x100072F0), minus its leading InitialiseCreature call
// (0x43F330) - this engine's InitialiseItem has already done that work by the
// time slot setup runs.
static void NGTokyoSUEvilLaraRegister(int32_t item_index) {
	if (NGTokyoSUEvilLaraSlotFor(item_index) >= 0) {
		return;
	}
	if (ng_evil_lara_count >= MAX_TOKYOSU_EVIL_LARAS) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "TokyoSU: more than %d Evil Lara items in one level - item %d stays scenery",
		      MAX_TOKYOSU_EVIL_LARAS, item_index);
		return;
	}
	const ITEM_INFO *item = &items[item_index];
	int32_t i = ng_evil_lara_count++;
	ng_evil_lara_item[i] = item_index;
	ng_evil_lara_pivot[i] = (uint16_t)((((item->pos.x_pos >> 10) & 0xff) << 8) |
	                                   ((item->pos.z_pos >> 10) & 0xff));
	ng_evil_lara_falling[i] = false;

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: item %d is an Evil Lara, mirror pivot = sector (%d, %d) = (%d, %d)\n",
		        item_index, (ng_evil_lara_pivot[i] >> 8) & 0xff, ng_evil_lara_pivot[i] & 0xff,
		        (((ng_evil_lara_pivot[i] >> 8) & 0xff) << 10) + 512,
		        ((ng_evil_lara_pivot[i] & 0xff) << 10) + 512);
	}
}

// DLL control 0x10007340, transcribed.
// The twin's "has gone over the edge" flag is not in the item, so it needs its
// own reset and its own place in the savegame (log 723, review round 2 entry
// 7). It used to survive an in-level load - a twin that had fallen stayed
// "falling" in a save made before the fall, so it never mirrored again and the
// puzzle could not be solved until the program was restarted - and a save made
// during the fall came back mirroring.
void NGTokyoSUResetEvilLaraFalling() {
	memset(ng_evil_lara_falling, 0, sizeof(ng_evil_lara_falling));
}

uint16_t NGTokyoSUGetEvilLaraFallingMask() {
	uint16_t mask = 0;
	for (int32_t i = 0; i < ng_evil_lara_count; i++) {
		if (ng_evil_lara_falling[i])
			mask |= (uint16_t)(1 << i);
	}
	return mask;
}

void NGTokyoSUSetEvilLaraFallingMask(uint16_t mask) {
	for (int32_t i = 0; i < ng_evil_lara_count; i++)
		ng_evil_lara_falling[i] = (mask & (1 << i)) != 0;
}

static void NGTokyoSUEvilLaraControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number)) {
		return;
	}

	// The DLL's setup makes this slot `intelligent` (0x100077d6: or word
	// [obj+0x32], 2), so tomb4 gives a triggered twin an AI slot like any
	// creature - and that slot is what puts her among the things Lara's guns
	// aim at. Until log 851 this port kept the TokyoSU slots non-intelligent and
	// took the slot on the first tick instead; the twin was the one type that
	// never did, so Lara could not shoot her double and the damage mirror below
	// could not happen (review round 2, entry 12). Kept for a twin woken by
	// another path than TO_OBJECT.
	// `always` = 1, as tomb4 passes for a creature triggered into view.
	if (!item->data) {
		EnableBaddieAI(item_number, 1);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: Evil Lara item %d took an AI slot (%s) - Lara's guns can aim at her\n",
			        (int32_t)item_number, item->data ? "ok" : "none free");
		}
	}

	// The twin is not a damage sponge - it is a damage MIRROR. Its health is
	// pinned at 1000 and anything that knocked it below is handed to Lara at
	// ten times the value, which is TR1's "shooting your double hurts you".
	if (item->hit_points < TSEVILLARA_HP) {
		lara_item->hit_points = (int16_t)(lara_item->hit_points +
		                                  (item->hit_points - TSEVILLARA_HP) * TSEVILLARA_DAMAGE_MUL);
		item->hit_points = TSEVILLARA_HP;
	}
	item->poisoned = 0; // DLL: FlagsMain &= ~0x100

	int32_t slot = NGTokyoSUEvilLaraSlotFor(item_number);
	if (slot < 0) {
		return; // no pivot recorded - leave it exactly where the builder put it
	}

	// Once the twin has been dropped over a pit it stops mirroring and just
	// falls, as TR1's does into the lava.
	if (ng_evil_lara_falling[slot]) {
		AnimateItem(item);

		if (item->status == ITEM_DEACTIVATED) { // DLL: (FlagsMain & 6) == 4
			CreatureDie(item_number, 0);
			return;
		}

		int16_t room_number = item->room_number;
		FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (item->pos.y_pos >= item->floor) {
			item->gravity_status = 0;
			item->pos.y_pos = item->floor;
			item->fallspeed = 0;
			item->goal_anim_state = TSEVILLARA_LAND_STATE;
		}
		return;
	}

	// x = 2*pivot_x - lara.x, z = 2*pivot_z - lara.z, with the DLL's own
	// rounding: it mirrors about the CENTRE of the pivot sector, and adds
	// 0x3ff rather than 0x400 to get there.
	uint16_t pivot = ng_evil_lara_pivot[slot];
	int32_t x = (int32_t)(((uint32_t)pivot & 0xff00u) << 3) - lara_item->pos.x_pos + 0x3ff;
	int32_t z = (int32_t)(((uint32_t)pivot & 0x00ffu) << 11) - lara_item->pos.z_pos + 0x3ff;
	int32_t y = lara_item->pos.y_pos;

	int16_t twin_room = item->room_number;
	FLOOR_INFO *twin_floor_info = GetFloor(x, y, z, &twin_room);
	int32_t twin_floor = GetHeight(twin_floor_info, x, y, z);
	item->floor = twin_floor;

	int16_t lara_room = lara_item->room_number;
	FLOOR_INFO *lara_floor_info = GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos,
	                                       lara_item->pos.z_pos, &lara_room);
	int32_t lara_floor = GetHeight(lara_floor_info, lara_item->pos.x_pos, lara_item->pos.y_pos,
	                              lara_item->pos.z_pos);

	item->anim_number = lara_item->anim_number;
	item->frame_number = lara_item->frame_number;
	item->pos.x_pos = x;
	item->pos.y_pos = y;
	item->pos.z_pos = z;
	item->pos.x_rot = lara_item->pos.x_rot;
	item->pos.y_rot = (int16_t)(lara_item->pos.y_rot + 0x8000);
	item->pos.z_rot = lara_item->pos.z_rot;

	// The DLL links the twin into LARA's room, not the room its own mirrored
	// position falls in - so it is drawn and lit with whatever room Lara is in.
	if (item->room_number != lara_item->room_number) {
		ItemNewRoom(item_number, lara_item->room_number);
	}

	// Solid ground under Lara, a drop of a click or more under the twin: it
	// goes over the edge. Skipped while Lara herself is airborne, or every
	// jump would take the twin with it.
	// T4P_DEBUG_EVIL_LARA_FALL=<GlobalCounter> forces the fall on that frame,
	// wherever the twin stands - the only way to reach her death headlessly.
	const char *force_fall = T4P_GETENV("T4P_DEBUG_EVIL_LARA_FALL");
	const bool forced = force_fall && (uint32_t)atoi(force_fall) == (uint32_t)GlobalCounter;
	if (forced || (twin_floor >= lara_floor + TSEVILLARA_FALL_DROP && !lara_item->gravity_status)) {
		item->current_anim_state = TSEVILLARA_FALL_STATE;
		item->goal_anim_state = TSEVILLARA_FALL_STATE;
		// The DLL uses the absolute anim index 32; the slot's anim_index was
		// repointed at LARA's, so this is the same animation either way and
		// stays correct if Lara's base index is ever non-zero.
		item->anim_number = (int16_t)(objects[LARA].anim_index + TSEVILLARA_FALL_ANIM);
		item->frame_number = anims[item->anim_number].frame_base;
		item->gravity_status = 1;
		item->pos.y_pos += TSEVILLARA_FALL_NUDGE;
		item->speed = 0;
		item->fallspeed = 0;
		ng_evil_lara_falling[slot] = true;
	}
}

// The per-item control for Pierre - see the constants' comment. A transcription
// of the later build's 0x100101c0; port conventions as for the other declared
// NPCs (EnableBaddieAI on the first tick, drop reveal at the death).
static void NGTokyoSUPierreControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_PIERRE);
	// One damage word serves both guns.
	const int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSPIERRE_DEFAULT_DAMAGE;

	CREATURE_INFO *pierre = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	// 0x1001024c: hit points * 4 / 7 of the SLOT's.
	const int16_t run_hp = (int16_t)((objects[item->object_number].hit_points * 4) / 7);
	if (item->hit_points <= run_hp && !(item->trigger_flags & 1)) {
		item->hit_points = run_hp;
		pierre->flags++;
	}

	if (item->hit_points <= 0) {
		if (item->current_anim_state != TSPIERRE_STATE_DEATH) {
			item->current_anim_state = TSPIERRE_STATE_DEATH;
			item->anim_number = objects[item->object_number].anim_index + TSPIERRE_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
		}
	} else {
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		if (pierre->flags) {
			// running away: never "in Lara's zone", and always just hit
			item->hit_status = 1;
			info.enemy_zone = -1;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, pierre->maximum_turn);

		switch (item->current_anim_state) {
			case TSPIERRE_STATE_STOP: // 0x10010344
				pierre->maximum_turn = 0;
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				else if (pierre->mood == BORED_MOOD)
					item->goal_anim_state = GetRandomControl() < TSPIERRE_POSE_CHANCE ? TSPIERRE_STATE_POSE
					                                                                   : TSPIERRE_STATE_WALK;
				else if (pierre->mood == ESCAPE_MOOD)
					item->goal_anim_state = TSPIERRE_STATE_RUN;
				else
					item->goal_anim_state = TSPIERRE_STATE_WALK;
				break;

			case TSPIERRE_STATE_POSE: // 0x100103a3
				if (pierre->mood != BORED_MOOD) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
				} else if (GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_WALK;
				}
				break;

			case TSPIERRE_STATE_WALK: // 0x100103d3
				pierre->maximum_turn = TSPIERRE_TURN_WALK;
				if (pierre->mood == BORED_MOOD && GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_POSE;
				} else if (pierre->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_AIM;
				} else if (!info.ahead || info.distance > TSPIERRE_WALK_RANGE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_RUN;
				}
				break;

			case TSPIERRE_STATE_RUN: // 0x1001044a
				pierre->maximum_turn = TSPIERRE_TURN_RUN;
				tilt = angle / 2;
				if (pierre->mood == BORED_MOOD && GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_POSE;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_AIM;
				} else if (info.ahead && info.distance < TSPIERRE_WALK_RANGE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_WALK;
				}
				break;

			case TSPIERRE_STATE_AIM: // 0x100104c2
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				else if (Targetable(item, &info))
					item->goal_anim_state = TSPIERRE_STATE_SHOOT;
				else
					item->goal_anim_state = TSPIERRE_STATE_STOP;
				break;

			case TSPIERRE_STATE_SHOOT: // 0x100104f6
				if (!item->required_anim_state) {
					// Both guns at once, through the plugin's shared shot
					// helper (0x10017610 here - the cowboy's 0x100128f0).
					NGTokyoSUCowboyFireGun(item, &info, &tokyosu_pierre_gun_a, head, dmg);
					NGTokyoSUCowboyFireGun(item, &info, &tokyosu_pierre_gun_b, head, dmg);
					// `mov dword [item+0x32], 0x30004`: four flash draws, and
					// bits 1|2 = "both guns fired" for NGTokyoSUGunFlashBite.
					item->fired_weapon = 4;
					item->item_flags[0] = 3;
					item->required_anim_state = TSPIERRE_STATE_AIM;
				}
				if (pierre->mood == ESCAPE_MOOD && GetRandomControl() > TSPIERRE_WIMP_CHANCE)
					item->required_anim_state = TSPIERRE_STATE_STOP;
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && (GlobalCounter % 15 == 0 || item->fired_weapon == 4)) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Pierre item %d gc=%u state %d goal %d req %d mood %d hp %d run-counter %d "
		        "fired %d at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state, (int32_t)pierre->mood,
		        (int32_t)item->hit_points, (int32_t)pierre->flags, (int32_t)item->fired_weapon,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}

	// 0x1001059c: the vanishing act. LOS from the camera to a point one
	// sector above his feet; the plugin leaves the target's room number
	// unset, and LOS writes it rather than reads it.
	if (pierre->flags) {
		GAME_VECTOR start = camera.pos;
		GAME_VECTOR target;
		target.x = item->pos.x_pos;
		target.y = item->pos.y_pos - 0x400;
		target.z = item->pos.z_pos;
		target.room_number = item->room_number;
		if (LOS(&start, &target)) {
			pierre->flags = 1;
		} else if (pierre->flags > TSPIERRE_DISAPPEAR) {
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: Pierre item %d vanishes (out of sight, hp %d)\n",
				        item_number, (int32_t)item->hit_points);
			}
			item->after_death = 1; // port bookkeeping: gone for good, nothing dropped
			DisableBaddieAI(item_number);
			KillItem(item_number);
			item->status = ITEM_DEACTIVATED;
		}
	}
}

// The per-item control for Larson - see the constants' comment. A
// transcription of ABC 0x100081b0; port conventions as for Pierre
// (EnableBaddieAI on the first tick, the drop reveal at the KILL command;
// after_death is ACMD_KILL's since log 852).
static void NGTokyoSULarsonControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_LARSON);
	const int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSLARSON_DEFAULT_DAMAGE;
	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;

	CREATURE_INFO *larson = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	if (item->hit_points <= 0) {
		// 0x10008238
		if (item->current_anim_state != TSPIERRE_STATE_DEATH) {
			item->current_anim_state = TSPIERRE_STATE_DEATH;
			const int32_t death = objects[item->object_number].anim_index + TSLARSON_DEATH_ANIM_REL;
			if (death < num_anims) { // the DLL does not test; memory safety only
				item->anim_number = (int16_t)death;
				item->frame_number = anims[death].frame_base;
			}
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Larson %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->anim_number, TSLARSON_DEATH_ANIM_REL);
			}
		}
	} else {
		// 0x10008277
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, larson->maximum_turn);

		switch (item->current_anim_state) {
			case TSPIERRE_STATE_STOP: // 0x100082da
				larson->maximum_turn = 0;
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				else if (larson->mood == BORED_MOOD)
					item->goal_anim_state = GetRandomControl() < TSPIERRE_POSE_CHANCE ? TSPIERRE_STATE_POSE
					                                                                   : TSPIERRE_STATE_WALK;
				else if (larson->mood == ESCAPE_MOOD)
					item->goal_anim_state = TSPIERRE_STATE_RUN;
				else
					item->goal_anim_state = TSPIERRE_STATE_WALK;
				break;

			case TSPIERRE_STATE_POSE: // 0x10008330
				if (larson->mood != BORED_MOOD) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
				} else if (GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_WALK;
				}
				break;

			case TSPIERRE_STATE_WALK: // 0x10008360
				larson->maximum_turn = TSPIERRE_TURN_WALK;
				if (larson->mood == BORED_MOOD && GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_POSE;
				} else if (larson->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_AIM;
				} else if (!info.ahead || info.distance > TSPIERRE_WALK_RANGE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_RUN;
				}
				break;

			case TSPIERRE_STATE_RUN: // 0x100083b2
				larson->maximum_turn = TSPIERRE_TURN_RUN;
				tilt = angle / 2;
				if (larson->mood == BORED_MOOD && GetRandomControl() < TSPIERRE_POSE_CHANCE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_POSE;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_AIM;
				} else if (info.ahead && info.distance < TSPIERRE_WALK_RANGE) {
					item->goal_anim_state = TSPIERRE_STATE_STOP;
					item->required_anim_state = TSPIERRE_STATE_WALK;
				}
				break;

			case TSPIERRE_STATE_AIM: // 0x10008427
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				else if (Targetable(item, &info))
					item->goal_anim_state = TSPIERRE_STATE_SHOOT;
				else
					item->goal_anim_state = TSPIERRE_STATE_STOP;
				break;

			case TSPIERRE_STATE_SHOOT: // 0x10008456
				if (!item->required_anim_state) {
					const int16_t lara_hp = lara_item->hit_points;
					// The shared shot helper (ABC 0x100132f0, K 0x100128f0 -
					// the cowboy's); it also writes fired_weapon 2, as the DLL
					// does after the call. item_flags[0] stays: one gun.
					NGTokyoSUCowboyFireGun(item, &info, &tokyosu_larson_gun, head, dmg);
					item->required_anim_state = TSPIERRE_STATE_AIM;
					if (trace) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Larson %d shoots (damage %d): lara_hp %d -> %d\n",
						        (uint32_t)GlobalCounter, item_number, (int32_t)dmg, (int32_t)lara_hp,
						        (int32_t)lara_item->hit_points);
					}
				}
				if (larson->mood == ESCAPE_MOOD)
					item->required_anim_state = TSPIERRE_STATE_STOP;
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Larson item %d gc=%u state %d goal %d req %d mood %d hp %d "
		        "at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state, (int32_t)larson->mood,
		        (int32_t)item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// Which record word a Mercenary 1 shot reads - see the constants' comment.
static int32_t NGTokyoSUMerc1DamageWord(int32_t state) {
	const bool walking = state == TSMERC1_STATE_WALK_SHOOT_A || state == TSMERC1_STATE_WALK_SHOOT_B;
	if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019) {
		return walking ? 1 : 0;
	}
	switch (state) {
		case TSMERC1_STATE_SHOOT_1:      return 0;
		case TSMERC1_STATE_WALK_SHOOT_A: return 1;
		case TSMERC1_STATE_WALK_SHOOT_B: return 2;
		case TSMERC1_STATE_SHOOT_2:      return 3;
		case TSMERC1_STATE_SHOOT_3A:     return 4;
		default:                         return 5; // state 9
	}
}

// The per-item control for Mercenary 1 - see the constants' comment. A
// transcription of ABC 0x10008f00, checked against K 0x10008cb0 and Cleopatra
// 0x1000aed0. Port conventions as for Larson: EnableBaddieAI on the first
// tick, the drop reveal at the KILL command.
static void NGTokyoSUMerc1Control(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;
	CREATURE_INFO *merc = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0, torso = 0;

	if (item->hit_points <= 0) {
		// ABC 0x10009055
		if (item->current_anim_state != TSMERC1_STATE_DEATH) {
			const int32_t death = objects[item->object_number].anim_index + TSMERC1_DEATH_ANIM_REL;
			if (death < num_anims) { // the DLL does not test; memory safety only
				item->anim_number = (int16_t)death;
				item->frame_number = anims[death].frame_base;
			}
			item->current_anim_state = TSMERC1_STATE_DEATH;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Mercenary 1 %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->anim_number, TSMERC1_DEATH_ANIM_REL);
			}
		}
	} else {
		NGTokyoSUChooseEnemy(item_number, false); // 0x100133c0, argument 0 - the gunman's (log 856)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, merc->maximum_turn);

		const int32_t state = item->current_anim_state;
		switch (state) {
			case TSMERC1_STATE_STOP: // 0x10009102
				if (info.ahead)
					head = info.angle;
				merc->maximum_turn = 0;
				if (merc->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSMERC1_STATE_RUN;
				} else if (Targetable(item, &info)) {
					if (info.distance > TSMERC1_RANGE) {
						item->goal_anim_state = TSMERC1_STATE_WALK;
					} else {
						// The control's one random number (0x10009145).
						const int32_t random = GetRandomControl();
						item->goal_anim_state = random < 0x2000 ? TSMERC1_STATE_SHOOT_1 :
						                        random < 0x4000 ? TSMERC1_STATE_SHOOT_2 : TSMERC1_STATE_AIM_3;
					}
				} else if (merc->mood != BORED_MOOD) {
					item->goal_anim_state = TSMERC1_STATE_RUN;
				} else {
					item->goal_anim_state = info.ahead ? TSMERC1_STATE_STOP : TSMERC1_STATE_WALK;
				}
				break;

			case TSMERC1_STATE_WALK: // 0x100091b2
				if (info.ahead)
					head = info.angle;
				merc->maximum_turn = TSMERC1_TURN_WALK;
				if (merc->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSMERC1_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = (info.distance > TSMERC1_RANGE && info.zone_number == info.enemy_zone)
					                        ? TSMERC1_STATE_WALK_AIM : TSMERC1_STATE_STOP;
				} else if (merc->mood != BORED_MOOD) {
					item->goal_anim_state = TSMERC1_STATE_RUN;
				} else {
					item->goal_anim_state = info.ahead ? TSMERC1_STATE_WALK : TSMERC1_STATE_STOP;
				}
				break;

			case TSMERC1_STATE_RUN: // 0x10009222
				if (info.ahead)
					head = info.angle;
				merc->maximum_turn = TSMERC1_TURN_RUN;
				tilt = (int16_t)(angle / 2); // cdq / sub / sar: toward zero
				if (merc->mood == ESCAPE_MOOD)
					break;
				if (Targetable(item, &info))
					item->goal_anim_state = TSMERC1_STATE_STOP;
				else if (merc->mood == BORED_MOOD)
					item->goal_anim_state = TSMERC1_STATE_WALK;
				break;

			case TSMERC1_STATE_SHOOT_1: // 0x1000928a - a shot every frame
			case TSMERC1_STATE_SHOOT_2:
			case TSMERC1_STATE_SHOOT_3A:
			case TSMERC1_STATE_SHOOT_3B:
			case TSMERC1_STATE_WALK_SHOOT_A: // 0x100092ef
			case TSMERC1_STATE_WALK_SHOOT_B: {
				if (info.ahead)
					torso = info.angle;
				const bool walking = state == TSMERC1_STATE_WALK_SHOOT_A || state == TSMERC1_STATE_WALK_SHOOT_B;
				const int32_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_MERC1,
				                                               NGTokyoSUMerc1DamageWord(state), TSMERC1_DEFAULT_DAMAGE);
				const int16_t lara_hp = lara_item->hit_points;
				if (!NGTokyoSUGunShot(item, &info, &tokyosu_merc1_gun, torso, damage))
					item->goal_anim_state = walking ? TSMERC1_STATE_WALK : TSMERC1_STATE_STOP;
				item->fired_weapon = 2;
				if (walking && info.distance < TSMERC1_RANGE)
					item->goal_anim_state = TSMERC1_STATE_WALK;
				if (trace) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Mercenary 1 %d shoots in state %d (damage %d): "
					        "lara_hp %d -> %d, goal %d\n", (uint32_t)GlobalCounter, item_number, state, damage,
					        (int32_t)lara_hp, (int32_t)lara_item->hit_points, (int32_t)item->goal_anim_state);
				}
				break;
			}

			default: // 4, 6, 11, 12, 13: the animation leads on
				break;
		}
	}

	// ABC 0x1000934a
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Mercenary 1 item %d gc=%u state %d goal %d anim rel %d mood %d hp %d "
		        "at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)merc->mood : -1, (int32_t)item->hit_points,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The per-item control for the Goon Silencer - see the constants' comment. A
// transcription of ABC 0x1000a570, checked against K 0x1000a180 and Cleopatra
// 0x1000c540. Port conventions as for Larson: EnableBaddieAI on the first
// tick, the drop reveal at the KILL command.
static void NGTokyoSUGoonSilencerControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;
	const bool build_2019 = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019;
	CREATURE_INFO *goon = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, joint = 0;

	if (item->hit_points <= 0) {
		// ABC 0x1000a642
		if (item->current_anim_state != TSGSIL_STATE_DEATH) {
			const int32_t death = objects[item->object_number].anim_index + TSGSIL_DEATH_ANIM_REL +
			                      (GetRandomControl() >> 14);
			if (death < num_anims) { // the DLL does not test; memory safety only
				item->anim_number = (int16_t)death;
				item->frame_number = anims[death].frame_base;
			}
			item->current_anim_state = TSGSIL_STATE_DEATH;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Goon Silencer %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->anim_number,
				        (int32_t)(item->anim_number - objects[item->object_number].anim_index));
			}
		}
	} else {
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, goon->maximum_turn);

		const int32_t state = item->current_anim_state;
		switch (state) {
			case TSGSIL_STATE_STOP: // 0x1000a6f3
				goon->maximum_turn = 0;
				if (item->required_anim_state)
					item->goal_anim_state = item->required_anim_state;
				break;

			case TSGSIL_STATE_WAIT: // 0x1000a70f
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
					item->required_anim_state = TSGSIL_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->required_anim_state = GetRandomControl() >= 0x4000 ? TSGSIL_STATE_AIM_B : TSGSIL_STATE_AIM_A;
					item->goal_anim_state = TSGSIL_STATE_STOP;
				} else if (goon->mood == BORED_MOOD && info.ahead) {
					const int32_t random = GetRandomControl();
					if (random < 0x500) {
						item->goal_anim_state = TSGSIL_STATE_STOP;
						item->required_anim_state = TSGSIL_STATE_IDLE;
					} else if (random < 0xa00) {
						item->goal_anim_state = TSGSIL_STATE_STOP;
						item->required_anim_state = TSGSIL_STATE_WALK;
					}
				} else {
					item->goal_anim_state = TSGSIL_STATE_STOP;
					item->required_anim_state = (info.distance < TSGSIL_RANGE || goon->mood == BORED_MOOD)
					                            ? TSGSIL_STATE_WALK : TSGSIL_STATE_RUN;
				}
				break;

			case TSGSIL_STATE_WALK: // 0x1000a7ac
				goon->maximum_turn = TSGSIL_TURN;
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGSIL_STATE_RUN;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
					item->required_anim_state = GetRandomControl() >= 0x4000 ? TSGSIL_STATE_AIM_B : TSGSIL_STATE_AIM_A;
				} else if (info.distance > TSGSIL_RANGE || !info.ahead) {
					item->goal_anim_state = TSGSIL_STATE_RUN;
				} else if (goon->mood == BORED_MOOD && GetRandomControl() < 0x300) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
				}
				break;

			case TSGSIL_STATE_RUN: // 0x1000a84d
				tilt = (int16_t)(angle / 4); // cdq / and 3 / sar 2: toward zero
				goon->maximum_turn = TSGSIL_TURN;
				goon->flags = 0; // the same dword store as the turn
				if (goon->mood == ESCAPE_MOOD) {
					if (Targetable(item, &info))
						item->goal_anim_state = TSGSIL_STATE_RUN_SHOOT;
				} else if (Targetable(item, &info)) {
					item->goal_anim_state = (info.distance < TSGSIL_RANGE || info.zone_number != info.enemy_zone)
					                        ? TSGSIL_STATE_STOP : TSGSIL_STATE_RUN_SHOOT;
				} else if (goon->mood == BORED_MOOD) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
				}
				break;

			case TSGSIL_STATE_IDLE: // 0x1000a8dc
				if (Targetable(item, &info)) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
					item->required_anim_state = TSGSIL_STATE_AIM_A;
				} else if (goon->mood != BORED_MOOD) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
				} else if (GetRandomControl() < 0x100 || !info.ahead) {
					item->goal_anim_state = TSGSIL_STATE_STOP;
				}
				break;

			case TSGSIL_STATE_AIM_A: // 0x1000a935
			case TSGSIL_STATE_AIM_B:
				goon->flags = 0;
				if (info.ahead)
					joint = info.angle;
				if (goon->mood == ESCAPE_MOOD || !Targetable(item, &info))
					item->goal_anim_state = TSGSIL_STATE_STOP;
				else
					item->goal_anim_state = state == TSGSIL_STATE_AIM_A ? TSGSIL_STATE_SHOOT_A : TSGSIL_STATE_SHOOT_B;
				break;

			case TSGSIL_STATE_SHOOT_A: // 0x1000a97e
			case TSGSIL_STATE_SHOOT_B:
				if (info.ahead)
					joint = info.angle;
				if (!goon->flags) {
					const int32_t word = (state == TSGSIL_STATE_SHOOT_A || build_2019) ? 0 : 2;
					const int32_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_GOON_SILENCER,
					                                               word, TSGSIL_DEFAULT_DAMAGE);
					const int16_t lara_hp = lara_item->hit_points;
					NGTokyoSUGunShot(item, &info, &tokyosu_goon_silencer_gun, joint, damage); // answer unused
					item->fired_weapon = 2;
					goon->flags = 1;
					if (trace) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Goon Silencer %d shoots in state %d (damage %d): "
						        "lara_hp %d -> %d\n", (uint32_t)GlobalCounter, item_number, state, damage,
						        (int32_t)lara_hp, (int32_t)lara_item->hit_points);
					}
				}
				break;

			case TSGSIL_STATE_RUN_SHOOT: // 0x1000a9de
				if (info.ahead)
					joint = info.angle;
				if (!item->required_anim_state) {
					const int32_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_GOON_SILENCER,
					                                               1, TSGSIL_DEFAULT_DAMAGE);
					const int16_t lara_hp = lara_item->hit_points;
					if (!NGTokyoSUGunShot(item, &info, &tokyosu_goon_silencer_gun, joint, damage))
						item->goal_anim_state = TSGSIL_STATE_RUN;
					item->fired_weapon = 2;
					if (trace) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Goon Silencer %d shoots running (damage %d): "
						        "lara_hp %d -> %d\n", (uint32_t)GlobalCounter, item_number, damage,
						        (int32_t)lara_hp, (int32_t)lara_item->hit_points);
					}
				}
				item->required_anim_state = TSGSIL_STATE_RUN_SHOOT;
				break;

			default: // 8, 12 and anything outside 1..11: nothing
				break;
		}
	}

	// ABC 0x1000aa32
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, joint);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Goon Silencer item %d gc=%u state %d goal %d req %d anim rel %d mood %d "
		        "hp %d at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)goon->mood : -1, (int32_t)item->hit_points,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// One landed strike of a monk - see the constants' comment (ABC 0x1000c65a).
static void NGTokyoSUMonkStrike(ITEM_INFO *item, CREATURE_INFO *monk, int32_t state) {
	const bool build_2019 = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019;
	const int32_t strike = state == TSMONK_STATE_STRIKE_A ? 0 : state == TSMONK_STATE_STRIKE_B ? 1 :
	                       state == TSMONK_STATE_STRIKE_C ? 2 : state == TSMONK_STATE_STRIKE_D ? 3 : 4;
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_MONK);
	const int32_t sound = NGTokyoSUSoundForSlot(item->object_number, build_2019 ? 1 : 1 + strike);
	ITEM_INFO *enemy = monk->enemy;
	if (monk->flags & 0xf000) {
		return;
	}

	if (enemy == lara_item) {
		if (!(item->touch_bits & TSMONK_TOUCH_BITS)) {
			return;
		}
		const int32_t word = decl ? decl->damage[build_2019 ? 0 : strike] : -1;
		const int32_t damage = word >= 0 ? word : TSMONK_DEFAULT_DAMAGE;
		const int16_t lara_hp = lara_item->hit_points;
		lara_item->hit_points -= (int16_t)damage;
		lara_item->hit_status = 1;
		monk->flags |= 0x1000;
		if (sound != -1) {
			SoundEffect(sound, &item->pos, SFX_DEFAULT);
		}
		CreatureEffect(item, &tokyosu_monk_hit, DoBloodSplat);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u monk %d strikes Lara in state %d (damage %d, sound %d): "
			        "lara_hp %d -> %d\n", (uint32_t)GlobalCounter, (int32_t)(item - items), state, damage, sound,
			        (int32_t)lara_hp, (int32_t)lara_item->hit_points);
		}
		return;
	}

	if (!enemy) {
		return;
	}
	// Within 512 on all three axes. The DLL tests x and z ONE-SIDED (`jae` on
	// the unsigned difference - only an enemy on the + side passes) and y
	// with a real abs; corrected as an error of the plugin at the port's
	// decision (log 857): x and z are an abs like y.
	if (abs(enemy->pos.x_pos - item->pos.x_pos) >= 0x200 ||
	    abs(enemy->pos.y_pos - item->pos.y_pos) >= 0x200 ||
	    abs(enemy->pos.z_pos - item->pos.z_pos) >= 0x200) {
		return;
	}
	int32_t damage;
	const int32_t word = decl ? decl->damage[build_2019 ? 1 : strike] : -1;
	if (word < 0) {
		damage = TSMONK_DEFAULT_DAMAGE_NPC;
	} else if (build_2019) {
		damage = word;
	} else {
		damage = (int16_t)(word / 30);
		if (damage == -1) {
			damage = TSMONK_DEFAULT_DAMAGE_NPC; // the DLL's `cmp ax, -1` after the division
		}
	}
	const int16_t hp = enemy->hit_points;
	enemy->hit_points -= (int16_t)damage;
	enemy->hit_status = 1;
	monk->flags |= 0x1000;
	if (sound != -1) {
		SoundEffect(sound, &item->pos, SFX_DEFAULT);
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u monk %d strikes item %d in state %d (damage %d): hp %d -> %d\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), (int32_t)(enemy - items), state, damage,
		        (int32_t)hp, (int32_t)enemy->hit_points);
	}
}

// The per-item control for Monk 1 - see the constants' comment. A
// transcription of ABC 0x1000c0a0 (the 2019 build's strike, K 0x1000c0ac,
// in NGTokyoSUMonkStrike). Port conventions as for Larson: EnableBaddieAI on
// the first tick, the drop reveal at the KILL command.
static void NGTokyoSUMonkControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
	}

	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;
	CREATURE_INFO *monk = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	// ABC 0x1000c281: one random number every frame, before anything else.
	const int32_t random = GetRandomControl();

	if (item->hit_points <= 0) {
		// ABC 0x1000c288
		if (item->current_anim_state != TSMONK_STATE_DEATH) {
			const int32_t death = objects[item->object_number].anim_index + TSMONK_DEATH_ANIM_REL +
			                      (GetRandomControl() >> 14);
			if (death < num_anims) { // the DLL does not test; memory safety only
				item->anim_number = (int16_t)death;
				item->frame_number = anims[death].frame_base;
			}
			item->current_anim_state = TSMONK_STATE_DEATH;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u monk %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->anim_number,
				        (int32_t)(item->anim_number - objects[item->object_number].anim_index));
			}
		}
	} else {
		// T4P_DEBUG_TOKYOSU_HURT_BY_LARA="<gc>:<item>" (log 856): marks the monk
		// as hurt by Lara on that frame, as a hit of her weapons does (HitTarget)
		// - the flag then comes through the plugin's own test below.
		if (const char *hurt = T4P_GETENV("T4P_DEBUG_TOKYOSU_HURT_BY_LARA")) {
			const char *colon = strchr(hurt, ':');
			if (colon && (uint32_t)atoi(hurt) == (uint32_t)GlobalCounter && atoi(colon + 1) == item_number) {
				monk->hurt_by_lara = 1;
			}
		}
		if (monk->hurt_by_lara && !ng_tokyosu_monks_attack_lara) {
			ng_tokyosu_monks_attack_lara = 1;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u monk %d was hurt by Lara - monks attack her now\n",
				        (uint32_t)GlobalCounter, item_number);
			}
		}
		NGTokyoSUChooseEnemy(item_number, true); // 0x100133c0, argument 1
		CreatureAIInfo(item, &info);
		if (!ng_tokyosu_monks_attack_lara && monk->enemy == lara_item)
			monk->enemy = NULL;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		if (info.ahead)
			head = info.angle;
		angle = CreatureTurn(item, monk->maximum_turn);

		// "Lara aims at me and monks leave her alone": the two stands and the
		// bored walk test it (lara.target is the exe's CurrentEnemyTarget).
		const bool spared = !ng_tokyosu_monks_attack_lara && info.ahead && lara.target == item;
		const int32_t state = item->current_anim_state;
		switch (state) {
			case TSMONK_STATE_STAND: // 0x1000c386
				monk->flags &= 0x0fff;
				if (spared)
					break;
				if (monk->mood == BORED_MOOD)
					item->goal_anim_state = TSMONK_STATE_WALK;
				else if (monk->mood == ESCAPE_MOOD || !info.ahead)
					item->goal_anim_state = TSMONK_STATE_RUN;
				else if (info.distance < 0x40000)
					item->goal_anim_state = GetRandomControl() < 0x7000 ? TSMONK_STATE_STRIKE_A : TSMONK_STATE_STAND_B;
				else if (info.distance < 0x100000)
					item->goal_anim_state = TSMONK_STATE_STRIKE_D;
				else if (info.distance < 0x400000)
					item->goal_anim_state = TSMONK_STATE_WALK;
				else
					item->goal_anim_state = TSMONK_STATE_RUN;
				break;

			case TSMONK_STATE_STAND_B: // 0x1000c40a
				monk->flags &= 0x0fff;
				monk->maximum_turn = 0;
				if (spared)
					break;
				if (monk->mood == BORED_MOOD)
					item->goal_anim_state = TSMONK_STATE_WALK;
				else if (monk->mood == ESCAPE_MOOD || !info.ahead)
					item->goal_anim_state = TSMONK_STATE_RUN;
				else if (info.distance < 0x40000)
					item->goal_anim_state = random < 0x3000 ? TSMONK_STATE_STRIKE_B :
					                        random < 0x6000 ? TSMONK_STATE_READY : TSMONK_STATE_STAND;
				else if (info.distance < 0x400000)
					item->goal_anim_state = TSMONK_STATE_WALK;
				else
					item->goal_anim_state = TSMONK_STATE_RUN;
				break;

			case TSMONK_STATE_WALK: // 0x1000c4b8
				monk->maximum_turn = TSMONK_TURN_WALK;
				if (monk->mood == BORED_MOOD) {
					if (spared)
						item->goal_anim_state = GetRandomControl() < 0x4000 ? TSMONK_STATE_STAND : TSMONK_STATE_STAND_B;
				} else if (monk->mood == ESCAPE_MOOD || !info.ahead) {
					item->goal_anim_state = TSMONK_STATE_RUN;
				} else if (info.distance < 0x40000) {
					item->goal_anim_state = GetRandomControl() < 0x4000 ? TSMONK_STATE_STAND : TSMONK_STATE_STAND_B;
				} else if (info.distance > 0x400000) {
					item->goal_anim_state = TSMONK_STATE_RUN;
				}
				break;

			case TSMONK_STATE_RUN: // 0x1000c56f
				monk->flags &= 0x0fff;
				monk->maximum_turn = ng_tokyosu_monks_attack_lara ? TSMONK_TURN_RUN_ANGRY : TSMONK_TURN_RUN;
				tilt = (int16_t)(angle >> 2); // `sar ax, 2`: toward minus infinity
				if (monk->mood == BORED_MOOD)
					item->goal_anim_state = TSMONK_STATE_STAND;
				else if (monk->mood == ESCAPE_MOOD || !info.ahead)
					break;
				else if (info.distance < 0x40000)
					item->goal_anim_state = GetRandomControl() < 0x4000 ? TSMONK_STATE_STAND : TSMONK_STATE_STAND_B;
				else if (info.distance < 0x900000)
					item->goal_anim_state = TSMONK_STATE_RUN_STRIKE;
				break;

			case TSMONK_STATE_READY: // 0x1000c63d
				item->goal_anim_state = (!info.ahead || info.distance > 0x40000) ? TSMONK_STATE_STAND_B
				                                                                  : TSMONK_STATE_STRIKE_C;
				break;

			case TSMONK_STATE_STRIKE_A: // 0x1000c65a
			case TSMONK_STATE_STRIKE_B:
			case TSMONK_STATE_STRIKE_C:
			case TSMONK_STATE_STRIKE_D:
			case TSMONK_STATE_RUN_STRIKE:
				NGTokyoSUMonkStrike(item, monk, state);
				break;

			default: // 9 and anything outside 1..11: nothing
				break;
		}
	}

	// ABC 0x1000c7c5
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: monk item %d gc=%u state %d goal %d anim rel %d mood %d enemy %d "
		        "attack_lara %d hp %d at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)monk->mood : -1,
		        (item->data && monk->enemy) ? (int32_t)(monk->enemy - items) : -1, ng_tokyosu_monks_attack_lara,
		        (int32_t)item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

static void NGTokyoSUTraceAI(const char *name, int16_t item_number, const AI_INFO *info);

// The T-Rex pair's control (log 858) - see the constants' comment.
static void NGTokyoSUTRexControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	// One control for both types: the slot's own type decides the second joint.
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_TREX1);
	if (!decl) {
		decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_TREX);
	}
	const uint16_t npc_type = decl ? decl->npc_type : TOKYOSU_NPC_TYPE_TREX;
	const int16_t dmg_touch = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSTREX_DEFAULT_TOUCH_DAMAGE;
	const int16_t dmg_trample = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSTREX_DEFAULT_TRAMPLE_DAMAGE;

	CREATURE_INFO *rex = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0, angle = 0;

	if (item->hit_points <= 0) {
		// ABC 0x10012969
		item->goal_anim_state = item->current_anim_state == TSTREX_STATE_STOP ? TSTREX_STATE_DEATH : TSTREX_STATE_STOP;
	} else {
		// ABC 0x10012988
		rex->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, rex->maximum_turn);
		NGTokyoSUTraceAI("t-rex", item_number, &info);

		// ABC 0x100129d3: any touch, every frame - no hit_status.
		if (item->touch_bits) {
			lara_item->hit_points -= item->current_anim_state == TSTREX_STATE_RUN ? dmg_trample : dmg_touch;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u t-rex %d touches Lara in state %d (touch bits %#x): "
				        "lara_hp %d\n", (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state,
				        (uint32_t)item->touch_bits, (int32_t)lara_item->hit_points);
			}
		}

		// ABC 0x10012a0e
		rex->flags = rex->mood != ESCAPE_MOOD && !info.ahead && info.enemy_facing > -0x4000 &&
		             info.enemy_facing < 0x4000;
		if (!rex->flags && info.distance > TSTREX_BITE_RANGE && info.distance < TSTREX_FLAGS_RANGE && info.bite) {
			rex->flags = 1;
		}

		switch (item->current_anim_state) {
			case TSTREX_STATE_STOP:
				rex->maximum_turn = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (info.distance < TSTREX_BITE_RANGE && info.bite) {
					item->goal_anim_state = TSTREX_STATE_BITE;
				} else if (rex->mood != BORED_MOOD && !rex->flags) {
					item->goal_anim_state = TSTREX_STATE_RUN;
				} else {
					item->goal_anim_state = TSTREX_STATE_WALK;
				}
				break;

			case TSTREX_STATE_WALK:
				rex->maximum_turn = TSTREX_TURN_WALK;
				if (rex->mood != BORED_MOOD && !rex->flags) {
					item->goal_anim_state = TSTREX_STATE_STOP;
				} else if (info.ahead && GetRandomControl() < TSTREX_ROAR_CHANCE) {
					item->goal_anim_state = TSTREX_STATE_STOP;
					item->required_anim_state = TSTREX_STATE_ROAR;
				}
				break;

			case TSTREX_STATE_RUN:
				rex->maximum_turn = TSTREX_TURN_RUN;
				if (info.distance < TSTREX_RUN_RANGE && info.bite) {
					item->goal_anim_state = TSTREX_STATE_STOP;
				} else if (rex->flags) {
					item->goal_anim_state = TSTREX_STATE_STOP;
				} else if (rex->mood != ESCAPE_MOOD && info.ahead && GetRandomControl() < TSTREX_ROAR_CHANCE) {
					item->goal_anim_state = TSTREX_STATE_STOP;
					item->required_anim_state = TSTREX_STATE_ROAR;
				} else if (rex->mood == BORED_MOOD) {
					item->goal_anim_state = TSTREX_STATE_STOP;
				}
				break;

			case TSTREX_STATE_BITE: {
				// ABC 0x10012b8b. T4P_DEBUG_TOKYOSU_TREX_BITE_MASK=<mask> (log
				// 858) takes another mesh mask for the bite - a borrowed model's
				// jaw is not on meshes 12 / 13.
				int32_t bite_mask = TSTREX_TOUCH_BITE;
				if (const char *m = T4P_GETENV("T4P_DEBUG_TOKYOSU_TREX_BITE_MASK")) {
					bite_mask = (int32_t)strtol(m, NULL, 0);
				}
				if (item->touch_bits & bite_mask) {
					lara_item->hit_points -= TSTREX_BITE_DAMAGE;
					lara_item->hit_status = 1;
					if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u t-rex %d bites: lara_hp %d\n",
						        (uint32_t)GlobalCounter, item_number, (int32_t)lara_item->hit_points);
					}
					const int32_t lara_anim = NGTokyoSUSoundForSlot(item->object_number, TOKYOSU_WORD_KILL_ANIM);
					if (lara_anim != -1) {
						// The DLL does not check the number; a script naming an
						// animation the level lacks would read past anims[].
						if (lara_anim < 0 || lara_anim >= num_anims) {
							NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: the T-Rex's kill animation %d is not in this level",
							      lara_anim);
						} else {
							rex->maximum_turn = 0;
							CreatureKill(item, TSTREX_KILL_ANIM_REL, TSTREX_STATE_KILL, (int16_t)lara_anim);
							ng_tokyosu_killer_type = npc_type;
							if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
								fprintf(stderr, "T4P_DEBUG_TOKYOSU: t-rex item %d kill scene, Lara anim %d\n",
								        item_number, lara_anim);
							}
							return; // no joints and no CreatureAnimation this frame
						}
					}
				}
				item->required_anim_state = TSTREX_STATE_WALK;
				break;
			}

			default: // 5, 6, 8: nothing
				break;
		}
	}

	// ABC 0x10012bfa: `cdq / sub / sar 1` - halved toward zero.
	CreatureJoint(item, 0, (int16_t)(head / 2));
	if (TOKYOSU_FAMILY(npc_type) == TOKYOSU_NPC_TYPE_TREX1) {
		CreatureJoint(item, 1, (int16_t)(head / 2));
	}
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: t-rex item %d gc=%u state %d goal %d required %d anim rel %d mood %d "
		        "flags %d hp %d lara_hp %d at (%d,%d,%d) room %d\n",
		        item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)rex->mood : -1, item->data ? (int32_t)rex->flags : -1,
		        (int32_t)item->hit_points, (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The small spider's leap (log 859): TR2's SpiderLeap, K 0x100106b0 - see the
// spiders' constants. CreatureAnimation lets this spider step two clicks up
// (its zone data); a rise of 384 or more is undone and played as the jump.
// The room test is the DLL's, and it never holds: tomb4 defers ItemNewRoom
// inside the item loop, so item->room_number is still the old room here and
// the move CreatureAnimation queued stands - in the original as here.
static void NGTokyoSUSpiderLeap(int16_t item_number, int16_t angle) {
	ITEM_INFO *item = &items[item_number];
	const int32_t x = item->pos.x_pos, y = item->pos.y_pos, z = item->pos.z_pos;
	const int16_t room_number = item->room_number;

	CreatureAnimation(item_number, angle, 0);
	if (item->pos.y_pos > y - TSSPIDER_LEAP_RISE) {
		return;
	}
	const int32_t risen = item->pos.y_pos;
	item->pos.x_pos = x;
	item->pos.y_pos = y;
	item->pos.z_pos = z;
	if (item->room_number != room_number) {
		ItemNewRoom(item_number, room_number);
	}
	const int32_t anim = objects[item->object_number].anim_index + TSSPIDER_LEAP_ANIM_REL;
	if (anim >= num_anims) { // the DLL does not test; memory safety only
		return;
	}
	item->anim_number = (int16_t)anim;
	item->frame_number = anims[anim].frame_base;
	item->current_anim_state = TSSPIDER_STATE_ATTACK2;
	CreatureAnimation(item_number, angle, 0);
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u spider %d leaps: risen from y %d to %d, put back to (%d,%d,%d); "
		        "the jump's first frame leaves it at (%d,%d,%d), animation rel %d state %d\n",
		        (uint32_t)GlobalCounter, item_number, y, risen, x, y, z, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)item->current_anim_state);
	}
}

// The bite both spiders share (K 0x100109ac / 0x10010bfd).
static void NGTokyoSUSpiderBite(ITEM_INFO *item, CREATURE_INFO *spider, int16_t damage, const char *name) {
	if (spider->flags || !item->touch_bits) {
		return;
	}
	CreatureEffect(item, &tokyosu_spider_bite, DoBloodSplat);
	lara_item->hit_points -= damage;
	lara_item->hit_status = 1;
	spider->flags = 1;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d bites in state %d (touch bits %#x) for %d: lara_hp %d\n",
		        (uint32_t)GlobalCounter, name, (int32_t)(item - items), (int32_t)item->current_anim_state,
		        (uint32_t)item->touch_bits, (int32_t)damage, (int32_t)lara_item->hit_points);
	}
}

static void NGTokyoSUSpiderTrace(const char *name, int16_t item_number) {
	if (!T4P_GETENV("T4P_DEBUG_TOKYOSU") || GlobalCounter % 15 != 0) {
		return;
	}
	ITEM_INFO *item = &items[item_number];
	const CREATURE_INFO *spider = (const CREATURE_INFO*)item->data;
	fprintf(stderr, "T4P_DEBUG_TOKYOSU: %s item %d gc=%u state %d goal %d anim rel %d mood %d flags %d hp %d "
	        "lara_hp %d at (%d,%d,%d) room %d\n",
	        name, item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
	        (int32_t)item->goal_anim_state, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
	        spider ? (int32_t)spider->mood : -1, spider ? (int32_t)spider->flags : -1, (int32_t)item->hit_points,
	        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
	        (int32_t)item->room_number);
}

// The small spider's control (log 859) - see the constants' comment.
static void NGTokyoSUSpiderControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	// The 2019 build reads word 1 for all three bites (K 0x100107e9); the later
	// builds word 1, 2, 3 for states 4, 5, 6 (ABC 0x10011294).
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_SPIDER);
	const bool build_2019 = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019;

	CREATURE_INFO *spider = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0;

	if (item->hit_points <= 0) {
		// K 0x10010820: burst and gone, the same frame. The drops and the
		// effects are this port's bookkeeping (see the centaur). Runs once:
		// KillItem takes the item off the active list and marks it a cleared
		// body.
		NGTokyoSURevealDropsForNPC(item_number);
		ExplodingDeath2(item_number, -1, TSSPIDER_EXPLODE_FLAGS);
		NGRemoveAllEffectsFromItem(item_number);
		DisableBaddieAI(item_number);
		KillItem(item_number);
		item->status = ITEM_DEACTIVATED;
		NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: spider item %d burst (mesh bits left %#x)\n", item_number,
			        (uint32_t)item->mesh_bits);
		}
	} else {
		// K 0x10010876
		spider->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, TSSPIDER_TURN);
		NGTokyoSUTraceAI("spider", item_number, &info);

		switch (item->current_anim_state) {
			case TSSPIDER_STATE_STOP:
				spider->flags = 0;
				if (spider->mood == BORED_MOOD) {
					if (GetRandomControl() < TSSPIDER_WANDER_CHANCE) {
						item->goal_anim_state = TSSPIDER_STATE_WALK1;
					}
				} else if (info.ahead && item->touch_bits) {
					item->goal_anim_state = TSSPIDER_STATE_ATTACK1;
				} else if (spider->mood == STALK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK1;
				} else if (spider->mood == ESCAPE_MOOD || spider->mood == ATTACK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK2;
				}
				break;

			case TSSPIDER_STATE_WALK1:
				if (spider->mood == BORED_MOOD) {
					if (GetRandomControl() < TSSPIDER_WANDER_CHANCE) {
						item->goal_anim_state = TSSPIDER_STATE_STOP;
					}
				} else if (spider->mood == ESCAPE_MOOD || spider->mood == ATTACK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK2;
				}
				break;

			case TSSPIDER_STATE_WALK2:
				spider->flags = 0;
				if (spider->mood == BORED_MOOD || spider->mood == STALK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK1;
				} else if (info.ahead) {
					if (item->touch_bits) {
						item->goal_anim_state = TSSPIDER_STATE_STOP;
					} else if (info.distance < TSSPIDER_JUMP_RANGE) {
						item->goal_anim_state = TSSPIDER_STATE_ATTACK3;
					} else if (info.distance < TSSPIDER_LEAP_RANGE) {
						item->goal_anim_state = TSSPIDER_STATE_ATTACK2;
					}
				}
				break;

			case TSSPIDER_STATE_ATTACK1:
			case TSSPIDER_STATE_ATTACK2:
			case TSSPIDER_STATE_ATTACK3: {
				const int32_t word = build_2019 ? 0 : item->current_anim_state - TSSPIDER_STATE_ATTACK1;
				const int16_t damage = (decl && decl->damage[word] >= 0) ? decl->damage[word] : TSSPIDER_DEFAULT_DAMAGE;
				NGTokyoSUSpiderBite(item, spider, damage, "spider");
				break;
			}

			default:
				break;
		}
	}

	NGTokyoSUSpiderLeap(item_number, angle);
	NGTokyoSUSpiderTrace("spider", item_number);
}

// The giant spider's control (log 859) - see the constants' comment.
static void NGTokyoSUBigSpiderControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const int16_t damage = NGTokyoSUDeclaredDamage(item->object_number, TOKYOSU_NPC_TYPE_BIG_SPIDER, 0,
	                                               TSBIGSPIDER_DEFAULT_DAMAGE);
	CREATURE_INFO *spider = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0;

	if (item->hit_points <= 0) {
		// K 0x10010abc
		const int32_t anim = objects[item->object_number].anim_index + TSBIGSPIDER_DEATH_ANIM_REL;
		if (item->current_anim_state != TSSPIDER_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSSPIDER_STATE_DEATH;
			// The goal stays: the plugin's (and TR2's) death animation has no
			// state change out, so it does not matter on the real model.
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u big spider %d dies: anim %d (rel %d), goal %d\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSBIGSPIDER_DEATH_ANIM_REL,
				        (int32_t)item->goal_anim_state);
			}
		}
	} else {
		// K 0x10010afb
		spider->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, TSBIGSPIDER_TURN);
		NGTokyoSUTraceAI("big spider", item_number, &info);

		switch (item->current_anim_state) {
			case TSSPIDER_STATE_STOP:
				spider->flags = 0;
				if (spider->mood == BORED_MOOD) {
					break;
				}
				if (info.ahead && item->touch_bits) {
					item->goal_anim_state = TSSPIDER_STATE_ATTACK1;
				} else if (spider->mood == STALK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK1;
				} else if (spider->mood == ESCAPE_MOOD || spider->mood == ATTACK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK2;
				}
				break;

			case TSSPIDER_STATE_WALK1:
				if (spider->mood == BORED_MOOD) {
					break;
				}
				if (info.ahead && item->touch_bits) {
					item->goal_anim_state = TSSPIDER_STATE_STOP;
				} else if (spider->mood == ESCAPE_MOOD || spider->mood == ATTACK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK2;
				}
				break;

			case TSSPIDER_STATE_WALK2:
				spider->flags = 0;
				if (info.ahead && item->touch_bits) {
					item->goal_anim_state = TSSPIDER_STATE_STOP;
				} else if (spider->mood == BORED_MOOD || spider->mood == STALK_MOOD) {
					item->goal_anim_state = TSSPIDER_STATE_WALK1;
				}
				break;

			case TSSPIDER_STATE_ATTACK1:
				NGTokyoSUSpiderBite(item, spider, damage, "big spider");
				break;

			default:
				break;
		}
	}

	CreatureAnimation(item_number, angle, 0);
	NGTokyoSUSpiderTrace("big spider", item_number);

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// A punch of the Goon Stick (K 0x1000ac74 / 0x1000acf2 / 0x1000ad9d): Lara's
// hit points, hit_status, the blood, then the sound - in that order.
static void NGTokyoSUGoonStickPunch(ITEM_INFO *item, int16_t item_number, int32_t damage, int32_t sound_word) {
	lara_item->hit_points -= (int16_t)damage;
	lara_item->hit_status = 1;
	CreatureEffect(item, &tokyosu_goon_stick_hit, DoBloodSplat);
	NGTokyoSUPlaySlotSound(item->object_number, sound_word, &item->pos);
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u goon stick %d punches in state %d (touch bits %#x) for %d, "
		        "sound word %d: lara_hp %d\n", (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state,
		        (uint32_t)item->touch_bits, damage, sound_word, (int32_t)lara_item->hit_points);
	}
}

// The Goon Stick's control (log 861) - see the constants' comment.
static void NGTokyoSUGoonStickControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const bool build_2019 = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019;
	const bool build_late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE;
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_GOON_STICK);
	const int32_t dmg1 = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSGSTICK_DEFAULT_DAMAGE;
	const int32_t dmg2 = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSGSTICK_DEFAULT_DAMAGE;
	const int32_t dmg3 = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSGSTICK_DEFAULT_DAMAGE3;

	CREATURE_INFO *goon = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, torso = 0, head = 0;

	// K 0x1000a90a: one number for the whole frame, drawn before the hit points
	// are looked at.
	const int32_t random = GetRandomControl();

	if (item->hit_points <= 0) {
		// K 0x1000a91b
		const int32_t anim = objects[item->object_number].anim_index + TSGSTICK_DEATH_ANIM_REL;
		if (item->current_anim_state != TSGSTICK_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSGSTICK_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u goon stick %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSGSTICK_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x1000a95f
		goon->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, goon->maximum_turn);
		NGTokyoSUTraceAI("goon stick", item_number, &info);

		switch (item->current_anim_state) {
			case TSGSTICK_STATE_STOP:
				goon->flags = 0;
				if (info.ahead) {
					head = info.angle;
				}
				goon->maximum_turn = 0;
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGSTICK_STATE_RUN;
				} else if (goon->mood == BORED_MOOD) {
					if (item->required_anim_state) {
						item->goal_anim_state = item->required_anim_state;
					} else if (random < TSGSTICK_WANDER_CHANCE) {
						item->goal_anim_state = TSGSTICK_STATE_WALK;
					} else {
						item->goal_anim_state = TSGSTICK_STATE_WAIT;
					}
				} else if (!info.bite) {
					item->goal_anim_state = TSGSTICK_STATE_RUN;
				} else if (info.distance < TSGSTICK_RANGE_AIM0) {
					item->goal_anim_state = TSGSTICK_STATE_AIM0;
				} else if (info.distance < TSGSTICK_RANGE_AIM1) {
					item->goal_anim_state = TSGSTICK_STATE_AIM1;
				} else if (info.distance < TSGSTICK_RANGE_WALK) {
					item->goal_anim_state = TSGSTICK_STATE_WALK;
				} else {
					item->goal_anim_state = TSGSTICK_STATE_RUN;
				}
				break;

			case TSGSTICK_STATE_WAIT:
				if (info.ahead) {
					head = info.angle;
				}
				if (goon->mood != BORED_MOOD) {
					item->goal_anim_state = TSGSTICK_STATE_STOP;
				} else if (random < TSGSTICK_IDLE_CHANCE) {
					item->goal_anim_state = TSGSTICK_STATE_STOP; // one dword write: goal 1, required 2
					item->required_anim_state = TSGSTICK_STATE_WALK;
				}
				break;

			case TSGSTICK_STATE_WALK:
				if (info.ahead) {
					head = info.angle;
				}
				goon->maximum_turn = TSGSTICK_TURN_WALK;
				if (goon->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSGSTICK_STATE_RUN;
				} else if (goon->mood == BORED_MOOD) {
					if (random < TSGSTICK_IDLE_CHANCE) {
						item->goal_anim_state = TSGSTICK_STATE_STOP;
						item->required_anim_state = TSGSTICK_STATE_WAIT;
					}
				} else if (info.bite && info.distance < TSGSTICK_RANGE_STOP) {
					item->goal_anim_state = TSGSTICK_STATE_STOP;
				} else if (info.bite && info.distance < TSGSTICK_RANGE_AIM2) {
					item->goal_anim_state = TSGSTICK_STATE_AIM2;
				} else {
					item->goal_anim_state = TSGSTICK_STATE_RUN;
				}
				break;

			case TSGSTICK_STATE_RUN:
				if (info.ahead) {
					head = info.angle;
				}
				goon->maximum_turn = TSGSTICK_TURN_RUN;
				tilt = (int16_t)(angle / 2); // `cdq / sub / sar 1` - toward zero
				if (goon->mood == ESCAPE_MOOD) {
					break;
				}
				if (goon->mood == BORED_MOOD) {
					item->goal_anim_state = TSGSTICK_STATE_WALK;
				} else if (info.ahead && info.distance < TSGSTICK_RANGE_WALK) {
					item->goal_anim_state = TSGSTICK_STATE_WALK;
				}
				break;

			case TSGSTICK_STATE_AIM0:
				if (info.ahead) {
					torso = info.angle;
				}
				goon->flags = 0;
				item->goal_anim_state = (info.bite && info.distance < TSGSTICK_RANGE_AIM0) ? TSGSTICK_STATE_PUNCH0
				                                                                         : TSGSTICK_STATE_STOP;
				break;

			case TSGSTICK_STATE_AIM1:
				if (info.ahead) {
					torso = info.angle;
				}
				goon->flags = 0;
				// `ahead`, not `bite`, here (K 0x1000abf1) - the other two aims test bite.
				item->goal_anim_state = (info.ahead && info.distance < TSGSTICK_RANGE_AIM1) ? TSGSTICK_STATE_PUNCH1
				                                                                          : TSGSTICK_STATE_STOP;
				break;

			case TSGSTICK_STATE_AIM2:
				if (info.ahead) {
					torso = info.angle;
				}
				goon->flags = 0;
				item->goal_anim_state = (info.bite && info.distance < TSGSTICK_RANGE_AIM2) ? TSGSTICK_STATE_PUNCH2
				                                                                         : TSGSTICK_STATE_WALK;
				break;

			case TSGSTICK_STATE_PUNCH0:
				if (info.ahead) {
					torso = info.angle;
				}
				if (!goon->flags && item->touch_bits) { // any mesh (K 0x1000ac6a)
					NGTokyoSUGoonStickPunch(item, item_number, dmg1, TOKYOSU_SOUND_HIT_LARA);
					goon->flags = 1;
				}
				break;

			case TSGSTICK_STATE_PUNCH1:
				if (info.ahead) {
					torso = info.angle;
				}
				if (!goon->flags && (item->touch_bits & TSGSTICK_TOUCH)) {
					NGTokyoSUGoonStickPunch(item, item_number, dmg2, TOKYOSU_SOUND_DEATH);
					goon->flags = 1;
				}
				// K 0x1000ad5c: `distance - 0x100001 <= 0x13fffe`, unsigned.
				if (info.ahead && info.distance > TSGSTICK_RANGE_AIM1 && info.distance < TSGSTICK_RANGE_AIM2) {
					item->goal_anim_state = TSGSTICK_STATE_PUNCH2;
				}
				break;

			case TSGSTICK_STATE_PUNCH2:
				if (info.ahead) {
					torso = info.angle;
				}
				if (goon->flags != 2 && (item->touch_bits & TSGSTICK_TOUCH)) {
					// The 2019 build plays word 1 (K 0x1000add7), the later ones word 3 (ABC 0x1000b246).
					NGTokyoSUGoonStickPunch(item, item_number, dmg3, build_2019 ? TOKYOSU_SOUND_DEATH : 3);
					goon->flags = 2;
				}
				break;

			default: // 11..15
				break;
		}
	}

	// K 0x1000adfd - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);

	if (item->current_anim_state < TSGSTICK_STATE_CLIMB3) {
		// The later build passes 0 as the result for a rise beyond four and a
		// half clicks (Cleopatra 0x1000d272), the two earlier ones 2.
		int32_t climb_anim = -1, climb_state = 0;
		switch (CreatureVault(item_number, angle, build_late ? 0 : 2, TSGSTICK_VAULT_SHIFT)) {
			case 4:  climb_anim = TSGSTICK_CLIMB3_ANIM_REL; climb_state = TSGSTICK_STATE_CLIMB3; break;
			case 2:  climb_anim = TSGSTICK_CLIMB1_ANIM_REL; climb_state = TSGSTICK_STATE_CLIMB1; break;
			case 3:  climb_anim = TSGSTICK_CLIMB2_ANIM_REL; climb_state = TSGSTICK_STATE_CLIMB2; break;
			case -4: climb_anim = TSGSTICK_FALL3_ANIM_REL;  climb_state = TSGSTICK_STATE_FALL3;  break;
			default: break; // CreatureVault has animated the creature
		}
		const int32_t anim = objects[item->object_number].anim_index + climb_anim;
		if (climb_anim >= 0 && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = (int16_t)climb_state;
			if (item->data) {
				((CREATURE_INFO*)item->data)->maximum_turn = 0;
			}
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u goon stick item %d climbs (animation rel %d, state %d) at "
				        "(%d,%d,%d)\n", (uint32_t)GlobalCounter, item_number, climb_anim, climb_state,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			}
		}
	} else {
		CreatureAnimation(item_number, angle, 0);
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: goon stick item %d gc=%u state %d goal %d required %d anim rel %d mood %d "
		        "flags %d hp %d lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// A bite of the Dog (K 0x10006b4a / 0x10006bca / 0x10006c32): the blood, then
// Lara's hit points and hit_status, then the attack's latch.
static void NGTokyoSUDog2Bite(ITEM_INFO *item, int16_t item_number, CREATURE_INFO *dog, int32_t damage, int16_t latch) {
	CreatureEffect(item, &tokyosu_dog2_bite, DoBloodSplat);
	lara_item->hit_points -= (int16_t)damage;
	lara_item->hit_status = 1;
	dog->flags = latch;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dog %d bites in state %d (touch bits %#x) for %d, latch %d: "
		        "lara_hp %d\n", (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state,
		        (uint32_t)item->touch_bits, damage, (int32_t)latch, (int32_t)lara_item->hit_points);
	}
}

// The Dog's control (log 862) - see the constants' comment.
static void NGTokyoSUDog2Control(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_DOG_TR2);
	const int32_t dmg1 = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSDOG2_DEFAULT_DAMAGE;
	const int32_t dmg2 = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSDOG2_DEFAULT_DAMAGE;
	const int32_t dmg3 = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSDOG2_DEFAULT_DAMAGE3;

	CREATURE_INFO *dog = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, head = 0;

	// K 0x1000686d: one number for the whole frame, drawn before the hit points
	// are looked at.
	const int32_t random = GetRandomControl();

	if (item->hit_points <= 0) {
		// K 0x1000690e
		const int32_t anim = objects[item->object_number].anim_index + TSDOG2_DEATH_ANIM_REL;
		if (item->current_anim_state != TSDOG2_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSDOG2_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dog %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSDOG2_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x1000694e
		dog->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, dog->maximum_turn);
		NGTokyoSUTraceAI("dog", item_number, &info);

		switch (item->current_anim_state) {
			case TSDOG2_STATE_WALK:
				dog->maximum_turn = TSDOG2_TURN_WALK;
				if (dog->mood != BORED_MOOD) {
					item->goal_anim_state = TSDOG2_STATE_RUN;
				} else if (random < TSDOG2_BARK_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_STOP;
					item->required_anim_state = TSDOG2_STATE_BARK;
				} else if (random < TSDOG2_CROUCH_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_STOP;
					item->required_anim_state = TSDOG2_STATE_CROUCH;
				} else if (random < TSDOG2_STOP_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_STOP;
				}
				break;

			case TSDOG2_STATE_RUN:
				dog->maximum_turn = TSDOG2_TURN_RUN;
				tilt = angle;
				if (dog->mood == BORED_MOOD) {
					item->goal_anim_state = TSDOG2_STATE_STOP;
				} else if (info.distance < TSDOG2_RANGE_LEAP) {
					item->goal_anim_state = TSDOG2_STATE_ATTACK2;
				}
				break;

			case TSDOG2_STATE_STOP:
				// K 0x100069b1: `mov dword ptr [edi+8], 0` - the turn and the latch.
				dog->maximum_turn = 0;
				dog->flags = 0;
				if (dog->mood != BORED_MOOD) {
					if (dog->mood == ESCAPE_MOOD) {
						item->goal_anim_state = TSDOG2_STATE_RUN;
					} else if (info.distance < TSDOG2_RANGE_CLOSE && info.ahead) {
						item->goal_anim_state = TSDOG2_STATE_ATTACK1;
					} else {
						item->goal_anim_state = TSDOG2_STATE_RUN;
					}
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (random < TSDOG2_BARK_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_BARK;
				} else if (random < TSDOG2_CROUCH_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_CROUCH;
				} else if (random < TSDOG2_WALK_CHANCE) {
					item->goal_anim_state = TSDOG2_STATE_WALK;
				}
				break;

			case TSDOG2_STATE_BARK:
				if (dog->mood != BORED_MOOD || random < TSDOG2_END_BARK_CHANCE)
					item->goal_anim_state = TSDOG2_STATE_STOP;
				break;

			case TSDOG2_STATE_CROUCH:
				if (dog->mood != BORED_MOOD || random < TSDOG2_END_CROUCH_CHANCE)
					item->goal_anim_state = TSDOG2_STATE_STOP;
				break;

			case TSDOG2_STATE_STAND:
				if (dog->mood != BORED_MOOD || random < TSDOG2_END_STAND_CHANCE)
					item->goal_anim_state = TSDOG2_STATE_STOP;
				break;

			case TSDOG2_STATE_ATTACK1:
				dog->maximum_turn = 0;
				if (dog->flags != 1 && info.ahead && (item->touch_bits & TSDOG2_TOUCH))
					NGTokyoSUDog2Bite(item, item_number, dog, dmg1, 1);
				// K 0x10006b8e: `dist - 0x10001 <= 0xefffe`, unsigned
				if (info.distance > TSDOG2_RANGE_CLOSE && info.distance < TSDOG2_RANGE_ATTACK3)
					item->goal_anim_state = TSDOG2_STATE_ATTACK3;
				else
					item->goal_anim_state = TSDOG2_STATE_STOP;
				break;

			case TSDOG2_STATE_ATTACK3:
				dog->maximum_turn = TSDOG2_TURN_RUN;
				if (dog->flags != 3 && (item->touch_bits & TSDOG2_TOUCH))
					NGTokyoSUDog2Bite(item, item_number, dog, dmg2, 3);
				if (info.distance < TSDOG2_RANGE_CLOSE)
					item->goal_anim_state = TSDOG2_STATE_ATTACK1;
				break;

			case TSDOG2_STATE_ATTACK2:
				if (dog->flags != 2 && (item->touch_bits & TSDOG2_TOUCH))
					NGTokyoSUDog2Bite(item, item_number, dog, dmg3, 2);
				if (info.distance < TSDOG2_RANGE_CLOSE)
					item->goal_anim_state = TSDOG2_STATE_ATTACK1;
				else if (info.distance < TSDOG2_RANGE_ATTACK3)
					item->goal_anim_state = TSDOG2_STATE_ATTACK3;
				break;

			default:
				break;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dog %d decides: state %d mood %d random %#x distance %d ahead %d "
			        "-> goal %d required %d turn %d tilt %d head %d latch %d\n", (uint32_t)GlobalCounter, item_number,
			        (int32_t)item->current_anim_state, (int32_t)dog->mood, random, info.distance, info.ahead,
			        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state, (int32_t)dog->maximum_turn,
			        (int32_t)tilt, (int32_t)head, (int32_t)dog->flags);
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, tilt);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: dog item %d gc=%u state %d goal %d required %d anim rel %d mood %d "
		        "flags %d hp %d lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The Skate Board slot that goes with a Skate Kid slot, or -1 - the draw's
// lookup (K 0x1000f533..0x1000f566: slot -> type -> category-1 type -> slot),
// the same one the giant rat and the crocodile make for their water forms.
static int32_t NGTokyoSUSkateBoardSlot(int32_t kid_slot) {
	return NGTokyoSUWaterFormSlot(kid_slot);
}

// The Skate Kid's draw (log 863) - see the constants' comment.
static void NGTokyoSUSkateKidDraw(ITEM_INFO *item) {
	DrawAnimatingItem(item);
	const int32_t board_slot = NGTokyoSUSkateBoardSlot(item->object_number);
	if (board_slot < 0) {
		return; // the setup refuses a Kid without a board; memory safety only
	}
	const int16_t kid_slot = item->object_number;
	const int16_t anim = item->anim_number;
	const int16_t frame = item->frame_number;
	const int32_t board_anim = objects[board_slot].anim_index + (anim - objects[kid_slot].anim_index);
	if (board_anim < 0 || board_anim >= num_anims) {
		return; // the DLL does not test; memory safety only
	}
	const int32_t board_frame = frame + anims[board_anim].frame_base - anims[anim].frame_base;
	// The DLL draws whatever frame that is; a board animation shorter than the
	// Kid's would be read on into the next one's frames. Memory safety only: a
	// model pair the plugin was made for has animations of the same length.
	if (board_frame < anims[board_anim].frame_base || board_frame > anims[board_anim].frame_end) {
		return;
	}
	item->object_number = (int16_t)board_slot;
	item->anim_number = (int16_t)board_anim;
	item->frame_number = (int16_t)board_frame;
	DrawAnimatingItem(item);
	item->object_number = kid_slot;
	item->anim_number = anim;
	item->frame_number = frame;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u skate kid item %d drawn with board slot %d: animation %d frame %d "
		        "(the Kid's %d frame %d, rel %d)\n", (uint32_t)GlobalCounter, (int32_t)(item - items), board_slot,
		        board_anim, board_frame, (int32_t)anim, (int32_t)frame, anim - objects[kid_slot].anim_index);
	}
}

// The Skate Kid's control (log 863) - see the constants' comment.
static void NGTokyoSUSkateKidControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_SKATE_KID);
	const int32_t dmg1 = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSKID_DEFAULT_DAMAGE_SHOOT;
	const int32_t dmg2 = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSKID_DEFAULT_DAMAGE_SHOOT2;

	CREATURE_INFO *kid = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		// K 0x1000f28a
		const int32_t anim = objects[item->object_number].anim_index + TSKID_DEATH_ANIM_REL;
		if (item->current_anim_state != TSKID_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSKID_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u skate kid %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSKID_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x1000f2ca
		kid->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, kid->maximum_turn);
		NGTokyoSUTraceAI("skate kid", item_number, &info);

		// The two later builds only (ABC 0x1000f97a, Cleopatra 0x10013b9a).
		if (item->hit_status && NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) {
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		}

		// For the trace: -1 = not drawn / not asked this frame.
		int32_t random = -1, targetable = -1, shot_damage = -1;
		const int16_t lara_hp_before = lara_item->hit_points;
		const int32_t required_in = item->required_anim_state, latch_in = kid->flags;
		switch (item->current_anim_state) {
			case TSKID_STATE_STOP:
				// K 0x1000f32c: `mov dword ptr [esi+8], 0` - the turn and the latch.
				kid->maximum_turn = 0;
				kid->flags = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSKID_STATE_SHOOT;
				} else {
					item->goal_anim_state = TSKID_STATE_SKATE;
				}
				break;

			case TSKID_STATE_SKATE:
				// K 0x1000f36d: `mov dword ptr [esi+8], 0x2d8` - the turn, and the latch 0.
				kid->maximum_turn = TSKID_TURN_SKATE;
				kid->flags = 0;
				random = GetRandomControl();
				if (random < TSKID_PUSH_CHANCE) {
					item->goal_anim_state = TSKID_STATE_PUSH;
				} else if ((targetable = Targetable(item, &info))) {
					// K 0x1000f3a7: `distance - 0x640001 <= 0x9bfffe`, unsigned
					if (info.distance > TSKID_RANGE_STOP_MIN && info.distance < TSKID_RANGE_MAX &&
					    kid->mood != ESCAPE_MOOD) {
						item->goal_anim_state = TSKID_STATE_STOP;
					} else {
						item->goal_anim_state = TSKID_STATE_SHOOT2;
					}
				}
				break;

			case TSKID_STATE_PUSH:
				random = GetRandomControl();
				if (random < TSKID_SKATE_CHANCE) {
					item->goal_anim_state = TSKID_STATE_SKATE;
				}
				break;

			case TSKID_STATE_SHOOT:
			case TSKID_STATE_SHOOT2:
				// K 0x1000f3f7: the turn is left as it was.
				if (!kid->flags && (targetable = Targetable(item, &info))) {
					shot_damage = item->current_anim_state == TSKID_STATE_SHOOT ? dmg1 : dmg2;
					NGTokyoSUGunShot(item, &info, &tokyosu_kid_gun_a, head, shot_damage);
					NGTokyoSUGunShot(item, &info, &tokyosu_kid_gun_b, head, shot_damage);
					// `mov dword ptr [item+0x32], 0x10004` (2019, ABC; then item_flags[1] = 1)
					// or `0x30004` (Cleopatra): four flash draws and which guns fired.
					item->fired_weapon = 4;
					if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE) {
						item->item_flags[0] = 3;
					} else {
						item->item_flags[0] = 1;
						item->item_flags[1] = 1;
					}
					kid->flags = 1;
				}
				if (kid->mood == ESCAPE_MOOD || info.distance < TSKID_RANGE_CLOSE) {
					item->required_anim_state = TSKID_STATE_SKATE;
				}
				break;

			default:
				break;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u skate kid %d decides: state %d mood %d random %d targetable %d "
			        "distance %d ahead %d required_in %d latch_in %d -> goal %d required %d turn %d head %d latch %d "
			        "shot %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)kid->mood,
			        random, targetable, info.distance, info.ahead, required_in, latch_in, (int32_t)item->goal_anim_state,
			        (int32_t)item->required_anim_state, (int32_t)kid->maximum_turn, (int32_t)head,
			        (int32_t)kid->flags, shot_damage, (int32_t)lara_hp_before, (int32_t)lara_item->hit_points);
		}
	}

	// K 0x1000f4c1 - for the dying creature too.
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: skate kid item %d gc=%u state %d goal %d required %d anim rel %d mood %d "
		        "flags %d hp %d lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// Mister T's control (log 864) - see the constants' comment.
static void NGTokyoSUMisterTControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_MISTER_T);
	const int32_t damage = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSMRT_DEFAULT_DAMAGE;

	CREATURE_INFO *mrt = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0, tilt = 0;

	if (item->hit_points <= 0) {
		// K 0x10003352
		const int32_t anim = objects[item->object_number].anim_index + TSMRT_DEATH_ANIM_REL;
		if (item->current_anim_state != TSMRT_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->current_anim_state = TSMRT_STATE_DEATH;
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u mister t %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSMRT_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x10003392
		mrt->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, mrt->maximum_turn);
		NGTokyoSUTraceAI("mister t", item_number, &info);

		// For the trace: -1 = not asked this frame.
		int32_t targetable = -1, shot_damage = -1, distance_in = info.distance;
		const int16_t lara_hp_before = lara_item->hit_points;
		const int32_t required_in = item->required_anim_state, latch_in = mrt->flags;
		switch (item->current_anim_state) {
			case TSMRT_STATE_STOP:
				// K 0x100033f5
				mrt->maximum_turn = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSMRT_STATE_AIM;
				} else if (mrt->mood == BORED_MOOD) {
					item->goal_anim_state = TSMRT_STATE_WALK;
				} else {
					item->goal_anim_state = TSMRT_STATE_RUN;
				}
				break;

			case TSMRT_STATE_WALK:
				// K 0x10003447; `mov dword ptr [item+0x10], 0x30001` = goal 1, required 3
				mrt->maximum_turn = TSMRT_TURN_WALK;
				if (mrt->mood == ESCAPE_MOOD || !info.ahead) {
					item->goal_anim_state = TSMRT_STATE_STOP;
					item->required_anim_state = TSMRT_STATE_RUN;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSMRT_STATE_STOP;
					item->required_anim_state = TSMRT_STATE_AIM;
				} else if (info.distance > TSMRT_RANGE_WALK) {
					item->goal_anim_state = TSMRT_STATE_STOP;
					item->required_anim_state = TSMRT_STATE_RUN;
				}
				break;

			case TSMRT_STATE_RUN:
				// K 0x10003488
				tilt = angle / 2;
				mrt->maximum_turn = TSMRT_TURN_RUN;
				if (mrt->mood == ESCAPE_MOOD && !info.ahead) {
					break;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSMRT_STATE_STOP;
					item->required_anim_state = TSMRT_STATE_AIM;
				} else if (info.ahead && info.distance < TSMRT_RANGE_WALK) {
					item->goal_anim_state = TSMRT_STATE_STOP;
					item->required_anim_state = TSMRT_STATE_WALK;
				}
				break;

			case TSMRT_STATE_AIM:
				// K 0x100034f2
				mrt->flags = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = TSMRT_STATE_STOP;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSMRT_STATE_SHOOT;
				} else {
					item->goal_anim_state = TSMRT_STATE_STOP;
				}
				break;

			case TSMRT_STATE_SHOOT:
				// K 0x10003535: the AI_INFO's own distance is halved for ShotLara's
				// hit chance; Targetable is not asked.
				if (!mrt->flags) {
					info.distance /= 2;
					shot_damage = damage;
					NGTokyoSUGunShot(item, &info, &tokyosu_mrt_gun, head, shot_damage);
					item->fired_weapon = 2;
					mrt->flags = 1;
				}
				if (mrt->mood == ESCAPE_MOOD) {
					item->required_anim_state = TSMRT_STATE_RUN;
				}
				break;

			default:
				break;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u mister t %d decides: state %d mood %d targetable %d "
			        "distance %d ahead %d required_in %d latch_in %d -> goal %d required %d turn %d head %d tilt %d "
			        "latch %d shot %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)mrt->mood,
			        targetable, distance_in, info.ahead, required_in, latch_in, (int32_t)item->goal_anim_state,
			        (int32_t)item->required_anim_state, (int32_t)mrt->maximum_turn, (int32_t)head, (int32_t)tilt,
			        (int32_t)mrt->flags, shot_damage, (int32_t)lara_hp_before, (int32_t)lara_item->hit_points);
		}
	}

	// K 0x1000358d - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: mister t item %d gc=%u state %d goal %d required %d anim rel %d mood %d "
		        "flags %d hp %d lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The "Dual Gun (Boss)" - see the constants' comment (K 0x10009930).
static void NGTokyoSUDualGunControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	// The words are read before the hit-point test, as the DLL does. Gun B's
	// single shot takes word 1 in the 2019 build, word 3 in the later two
	// (K 0x10009dc6 `[ebp-0x34]`; ABC 0x1000a1a2 `bx`, read from record +6).
	const bool build_2019 = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019;
	const bool late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE; // the gun marks
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_DUAL_GUN);
	const int32_t dmg_w1 = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSDGUN_DEFAULT_DAMAGE;
	const int32_t dmg_w2 = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSDGUN_DEFAULT_DAMAGE;
	const int32_t dmg_w3 = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSDGUN_DEFAULT_DAMAGE;
	const int32_t dmg_b = build_2019 ? dmg_w1 : dmg_w3;

	CREATURE_INFO *dgun = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0;
	int16_t joint[4] = { 0, 0, 0, 0 };

	if (item->hit_points <= 0) {
		// K 0x100099eb
		const int32_t anim = objects[item->object_number].anim_index + TSDGUN_DEATH_ANIM_REL;
		if (item->current_anim_state != TSDGUN_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSDGUN_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dual gun %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSDGUN_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x10009a2b
		dgun->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, dgun->maximum_turn);
		NGTokyoSUTraceAI("dual gun", item_number, &info);

		// For the trace: -1 = not asked / not fired this frame.
		int32_t targetable = -1, shot_a = -1, shot_b = -1;
		const int16_t lara_hp_in = lara_item->hit_points;
		const int32_t latch_in = dgun->flags, goal_in = item->goal_anim_state;
		const bool lara_alive = lara_item->hit_points > 0;
		switch (item->current_anim_state) {
			case TSDGUN_STATE_STOP:
			case TSDGUN_STATE_STOP2:
				// K 0x10009a7e (both entries of the jump table)
				dgun->maximum_turn = 0;
				if (info.ahead) {
					joint[3] = info.angle;
				}
				if (dgun->mood == BORED_MOOD && !lara_alive) {
					item->goal_anim_state = TSDGUN_STATE_STOP2;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = info.distance <= TSDGUN_RANGE_BOTH ? TSDGUN_STATE_AIM_BOTH : TSDGUN_STATE_WALK;
				} else if (dgun->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSDGUN_STATE_RUN;
				} else if (dgun->mood == ATTACK_MOOD) {
					item->goal_anim_state = (info.distance <= TSDGUN_RANGE_NEAR && info.ahead) ? TSDGUN_STATE_WALK
					                                                                          : TSDGUN_STATE_RUN;
				} else if (dgun->mood == STALK_MOOD) {
					item->goal_anim_state = TSDGUN_STATE_WALK;
				} else if (!info.ahead) {
					item->goal_anim_state = TSDGUN_STATE_WALK;
				}
				break;

			case TSDGUN_STATE_WALK:
				// K 0x10009b47
				dgun->maximum_turn = TSDGUN_TURN;
				if (info.ahead) {
					joint[3] = info.angle;
				}
				if ((targetable = Targetable(item, &info))) {
					if (info.distance < TSDGUN_RANGE_BOTH || info.zone_number != info.enemy_zone) {
						item->goal_anim_state = TSDGUN_STATE_STOP;
					} else {
						item->goal_anim_state = info.angle >= 0 ? TSDGUN_STATE_AIM_B : TSDGUN_STATE_AIM_A;
					}
				} else if (dgun->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSDGUN_STATE_RUN;
				} else if (dgun->mood == ATTACK_MOOD || dgun->mood == STALK_MOOD) {
					if (info.distance > TSDGUN_RANGE_NEAR || !info.ahead) {
						item->goal_anim_state = TSDGUN_STATE_RUN;
					}
				} else if (!lara_alive) {
					item->goal_anim_state = TSDGUN_STATE_STOP2;
				} else if (info.ahead) {
					item->goal_anim_state = TSDGUN_STATE_STOP;
				}
				break;

			case TSDGUN_STATE_RUN:
				// K 0x10009c10
				dgun->maximum_turn = TSDGUN_TURN;
				if (info.ahead) {
					joint[3] = info.angle;
				}
				tilt = angle / 4; // `cdq / and edx, 3 / add / sar 2`: toward zero
				if ((targetable = Targetable(item, &info))) {
					if (info.zone_number != info.enemy_zone) {
						item->goal_anim_state = TSDGUN_STATE_STOP;
					} else {
						item->goal_anim_state = info.angle >= 0 ? TSDGUN_STATE_AIM_B : TSDGUN_STATE_AIM_A;
					}
				} else if (dgun->mood != BORED_MOOD) {
					if (info.ahead && info.distance < TSDGUN_RANGE_NEAR) {
						item->goal_anim_state = TSDGUN_STATE_WALK;
					}
				} else {
					item->goal_anim_state = lara_alive ? TSDGUN_STATE_STOP : TSDGUN_STATE_STOP2;
				}
				break;

			case TSDGUN_STATE_AIM_A:
			case TSDGUN_STATE_AIM_B:
				// K 0x10009cc7 / 0x10009d07
				dgun->flags = 0;
				if (info.ahead) {
					joint[3] = info.angle;
					joint[item->current_anim_state == TSDGUN_STATE_AIM_A ? 1 : 2] = info.angle;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = item->current_anim_state == TSDGUN_STATE_AIM_A ? TSDGUN_STATE_SHOOT_A
					                                                                       : TSDGUN_STATE_SHOOT_B;
				} else {
					item->goal_anim_state = TSDGUN_STATE_WALK;
				}
				break;

			case TSDGUN_STATE_SHOOT_A:
				// K 0x10009d47
				if (info.ahead) {
					joint[3] = info.angle;
					joint[1] = info.angle;
				}
				if (!dgun->flags) {
					shot_a = dmg_w1;
					NGTokyoSUGunShot(item, &info, &tokyosu_dgun_gun_a, 0, shot_a);
					item->fired_weapon = 2; // `mov dword ptr [item+0x32], 0x10002`
					item->item_flags[0] = 1;
					if (!late) {
						item->item_flags[1] = 0;
					}
					dgun->flags = 1;
				}
				break;

			case TSDGUN_STATE_SHOOT_B:
				// K 0x10009da5
				if (info.ahead) {
					joint[3] = info.angle;
					joint[2] = info.angle;
				}
				if (!dgun->flags) {
					shot_b = dmg_b;
					NGTokyoSUGunShot(item, &info, &tokyosu_dgun_gun_b, 0, shot_b);
					item->fired_weapon = 2; // K / ABC `mov dword ptr [item+0x32], 2`, Cleopatra 0x20002
					if (late) {
						item->item_flags[0] = 2;
					} else {
						item->item_flags[0] = 0;
						item->item_flags[1] = 1;
					}
					dgun->flags = 1;
				}
				break;

			case TSDGUN_STATE_AIM_BOTH:
				// K 0x10009df1 - the head is not turned here
				dgun->flags = 0;
				if (info.ahead) {
					joint[0] = info.angle;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSDGUN_STATE_SHOOT_BOTH;
				} else {
					item->goal_anim_state = TSDGUN_STATE_STOP;
				}
				break;

			case TSDGUN_STATE_SHOOT_BOTH:
				// K 0x10009e2c
				if (info.ahead) {
					joint[0] = info.angle;
				}
				if (!dgun->flags) {
					shot_a = shot_b = dmg_w2;
					NGTokyoSUGunShot(item, &info, &tokyosu_dgun_gun_a, 0, shot_a);
					NGTokyoSUGunShot(item, &info, &tokyosu_dgun_gun_b, 0, shot_b);
					item->fired_weapon = 4; // K / ABC 0x10004, Cleopatra 0x30004
					if (late) {
						item->item_flags[0] = 3;
					} else {
						item->item_flags[0] = 1;
						item->item_flags[1] = 1;
					}
					dgun->flags = 1;
				}
				break;

			default:
				break;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u dual gun %d decides: state %d mood %d targetable %d "
			        "distance %d ahead %d angle %d zone %d enemy_zone %d latch_in %d goal_in %d turned %d -> goal %d turn %d tilt %d "
			        "joints %d %d %d %d latch %d shot_a %d shot_b %d flags %d %d fired %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)dgun->mood,
			        targetable, info.distance, info.ahead, (int32_t)info.angle, (int32_t)info.zone_number,
			        (int32_t)info.enemy_zone, latch_in, goal_in, (int32_t)angle, (int32_t)item->goal_anim_state,
			        (int32_t)dgun->maximum_turn,
			        (int32_t)tilt, (int32_t)joint[0], (int32_t)joint[1], (int32_t)joint[2], (int32_t)joint[3],
			        (int32_t)dgun->flags, shot_a, shot_b, (int32_t)item->item_flags[0], (int32_t)item->item_flags[1],
			        (int32_t)item->fired_weapon, (int32_t)lara_hp_in, (int32_t)lara_item->hit_points);
		}
	}

	// K 0x10009e96 - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, joint[0]);
	CreatureJoint(item, 1, joint[1]);
	CreatureJoint(item, 2, joint[2]);
	CreatureJoint(item, 3, joint[3]);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: dual gun item %d gc=%u state %d goal %d anim rel %d mood %d flags %d hp %d "
		        "lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The Rig Flamethrower's control, K 0x100130f0 (log 866) - see the constants.
static void NGTokyoSURigFlamerControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *flamer = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, torso = 0, head = 0;

	// K 0x10013131: both results unused - but the draw from the random stream
	// is the original's.
	GetRandomControl();
	PHD_VECTOR gun = { tokyosu_flamer_gun.x, tokyosu_flamer_gun.y, tokyosu_flamer_gun.z };
	GetJointAbsPosition(item, &gun, tokyosu_flamer_gun.mesh_num);

	if (item->hit_points <= 0) {
		// K 0x10013177
		const int32_t anim = objects[item->object_number].anim_index + TSFLAMER_DEATH_ANIM_REL;
		if (item->current_anim_state != TSFLAMER_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSFLAMER_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u flamer %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSFLAMER_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x100131bb
		flamer->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, flamer->maximum_turn);
		NGTokyoSUTraceAI("flamer", item_number, &info);

		// For the trace: -1 = not asked / no flame this frame.
		int32_t targetable = -1, flame = -1;
		const int16_t lara_hp_in = lara_item->hit_points;
		const int32_t flags_in = flamer->flags, goal_in = item->goal_anim_state;
		bool emit = false;
		switch (item->current_anim_state) {
			case TSFLAMER_STATE_STOP:
				// K 0x1001320b
				flamer->maximum_turn = 0;
				flamer->flags = 0;
				if (info.ahead) {
					head = info.angle;
				}
				if (flamer->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSFLAMER_STATE_RUN;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = (info.distance < TSFLAMER_RANGE_AIM ||
					                         info.zone_number != info.enemy_zone) ? TSFLAMER_STATE_AIM
					                                                                : TSFLAMER_STATE_WALK;
				} else if (flamer->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSFLAMER_STATE_WAIT;
				} else {
					item->goal_anim_state = info.distance > TSFLAMER_RANGE_RUN ? TSFLAMER_STATE_RUN
					                                                           : TSFLAMER_STATE_WALK;
				}
				break;

			case TSFLAMER_STATE_WALK:
				// K 0x100132a3
				flamer->maximum_turn = TSFLAMER_TURN_WALK;
				flamer->flags = 0;
				if (info.ahead) {
					head = info.angle;
				}
				if (flamer->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSFLAMER_STATE_RUN;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = (info.distance < TSFLAMER_RANGE_AIM ||
					                         info.zone_number != info.enemy_zone) ? TSFLAMER_STATE_STOP
					                                                                : TSFLAMER_STATE_WALK_AIM;
				} else if (flamer->mood == BORED_MOOD && info.ahead) {
					item->goal_anim_state = TSFLAMER_STATE_STOP;
				} else if (info.distance > TSFLAMER_RANGE_RUN) {
					item->goal_anim_state = TSFLAMER_STATE_RUN;
				}
				break;

			case TSFLAMER_STATE_RUN:
				// K 0x10013332
				flamer->maximum_turn = TSFLAMER_TURN_RUN;
				tilt = (int16_t)(angle / 2); // toward zero, `cdq / sub / sar`
				if (info.ahead) {
					head = info.angle;
				}
				if (flamer->mood == ESCAPE_MOOD) {
					break;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSFLAMER_STATE_WALK;
				} else if (flamer->mood == BORED_MOOD || flamer->mood == STALK_MOOD) {
					item->goal_anim_state = TSFLAMER_STATE_WALK;
				}
				break;

			case TSFLAMER_STATE_WAIT:
				// K 0x10013395
				if (info.ahead) {
					head = info.angle;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSFLAMER_STATE_FLAME;
				} else if (flamer->mood != BORED_MOOD || !info.ahead) {
					item->goal_anim_state = TSFLAMER_STATE_STOP;
				}
				break;

			case TSFLAMER_STATE_AIM:
			case TSFLAMER_STATE_AIM2:
				// K 0x100133ef (both entries of the jump table)
				flamer->flags = 0;
				if (info.ahead) {
					torso = info.angle;
					if ((targetable = Targetable(item, &info))) {
						item->goal_anim_state = item->current_anim_state == TSFLAMER_STATE_AIM ? TSFLAMER_STATE_FLAME
						                                                                       : TSFLAMER_STATE_FLAME2;
					} else {
						item->goal_anim_state = TSFLAMER_STATE_STOP;
					}
				}
				break;

			case TSFLAMER_STATE_WALK_AIM:
				// K 0x10013432
				flamer->flags = 0;
				if (info.ahead) {
					torso = info.angle;
					if ((targetable = Targetable(item, &info))) {
						item->goal_anim_state = TSFLAMER_STATE_WALK_FLAME;
					} else {
						item->goal_anim_state = TSFLAMER_STATE_WALK;
					}
				}
				break;

			case TSFLAMER_STATE_FLAME2:
				// K 0x1001346a, then 5 / 6's code
				if (item->goal_anim_state != TSFLAMER_STATE_STOP) {
					if (flamer->mood == ESCAPE_MOOD || info.distance > TSFLAMER_RANGE_AIM ||
					    !(targetable = Targetable(item, &info))) {
						item->goal_anim_state = TSFLAMER_STATE_STOP;
					}
				}
				emit = true;
				break;

			case TSFLAMER_STATE_FLAME:
			case TSFLAMER_STATE_WALK_FLAME:
				// K 0x1001349c
				emit = true;
				break;

			default:
				break;
		}
		if (emit) {
			if (info.ahead) {
				torso = info.angle;
			}
			ng_tokyosu_firing_object = item->object_number; // K 0x1002abd4
			flame = CreatureEffect(item, &tokyosu_flamer_gun, NGTokyoSUSpawnDragonFire);
			ng_tokyosu_firing_object = -1;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u flamer %d decides: state %d mood %d targetable %d "
			        "distance %d ahead %d angle %d zone %d enemy_zone %d flags_in %d goal_in %d turned %d -> goal %d "
			        "turn %d tilt %d torso %d head %d flags %d flame %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)flamer->mood,
			        targetable, info.distance, info.ahead, (int32_t)info.angle, (int32_t)info.zone_number,
			        (int32_t)info.enemy_zone, flags_in, goal_in, (int32_t)angle, (int32_t)item->goal_anim_state,
			        (int32_t)flamer->maximum_turn, (int32_t)tilt, (int32_t)torso, (int32_t)head, (int32_t)flamer->flags,
			        flame, (int32_t)lara_hp_in, (int32_t)lara_item->hit_points);
		}
	}

	// K 0x100134c9 - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: flamer item %d gc=%u state %d goal %d anim rel %d mood %d flags %d hp %d "
		        "lara_hp %d burn %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, (int32_t)lara.burn, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The Knifethrower's control, K 0x10007940 (log 867) - see the constants.
static void NGTokyoSUKnifethrowerControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *knifer = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, torso = 0, head = 0;

	GetRandomControl(); // K 0x1000797d: the result is dropped, the draw is the original's

	if (item->hit_points <= 0) {
		// K 0x10007997
		const int32_t anim = objects[item->object_number].anim_index + TSKNIFER_DEATH_ANIM_REL;
		if (item->current_anim_state != TSKNIFER_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSKNIFER_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u knifer %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSKNIFER_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x100079db
		knifer->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, knifer->maximum_turn);
		NGTokyoSUTraceAI("knifer", item_number, &info);

		// For the trace: -1 = not asked / no knife this frame.
		int32_t targetable = -1, roll = -1, knife_l = -1, knife_r = -1;
		const int16_t lara_hp_in = lara_item->hit_points;
		const int32_t flags_in = knifer->flags, goal_in = item->goal_anim_state;
		const bool near_mid = info.ahead && info.distance < TSKNIFER_RANGE_MID;
		const bool near_far = info.ahead && info.distance < TSKNIFER_RANGE_FAR;
		switch (item->current_anim_state) {
			case TSKNIFER_STATE_STOP:
				// K 0x10007a2b
				knifer->maximum_turn = 0;
				if (info.ahead) {
					head = info.angle;
				}
				if (knifer->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSKNIFER_STATE_RUN;
				} else if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSKNIFER_STATE_AIM3;
				} else if (knifer->mood == BORED_MOOD) {
					if (!info.ahead || info.distance > TSKNIFER_RANGE_FAR) {
						item->goal_anim_state = TSKNIFER_STATE_WALK;
					}
				} else {
					item->goal_anim_state = near_mid ? TSKNIFER_STATE_WALK : TSKNIFER_STATE_RUN;
				}
				break;

			case TSKNIFER_STATE_WALK:
				// K 0x10007ab4
				knifer->maximum_turn = TSKNIFER_TURN_WALK;
				if (info.ahead) {
					head = info.angle;
				}
				if (knifer->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSKNIFER_STATE_RUN;
				} else if ((targetable = Targetable(item, &info))) {
					if (info.distance < TSKNIFER_RANGE_NEAR || info.zone_number != info.enemy_zone) {
						item->goal_anim_state = TSKNIFER_STATE_STOP;
					} else {
						roll = GetRandomControl();
						item->goal_anim_state = roll < 0x4000 ? TSKNIFER_STATE_AIM1 : TSKNIFER_STATE_AIM2;
					}
				} else if (knifer->mood == BORED_MOOD) {
					if (near_far) {
						item->goal_anim_state = TSKNIFER_STATE_STOP;
					}
				} else if (!info.ahead || info.distance > TSKNIFER_RANGE_MID) {
					item->goal_anim_state = TSKNIFER_STATE_RUN;
				}
				break;

			case TSKNIFER_STATE_RUN:
				// K 0x10007b78
				tilt = (int16_t)(angle >> 2); // `sar cx, 2`
				knifer->maximum_turn = TSKNIFER_TURN_RUN;
				if (info.ahead) {
					head = info.angle;
				}
				if (knifer->mood == ESCAPE_MOOD) {
					break;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = TSKNIFER_STATE_WALK;
				} else if (knifer->mood == BORED_MOOD) {
					item->goal_anim_state = near_far ? TSKNIFER_STATE_STOP : TSKNIFER_STATE_WALK;
				} else if (near_mid) {
					item->goal_anim_state = TSKNIFER_STATE_WALK;
				}
				break;

			case TSKNIFER_STATE_AIM1:
			case TSKNIFER_STATE_AIM2:
			case TSKNIFER_STATE_AIM3:
				// K 0x10007c02 / 0x10007c35 / 0x10007c68
				knifer->flags = 0;
				if (info.ahead) {
					torso = info.angle;
				}
				if ((targetable = Targetable(item, &info))) {
					item->goal_anim_state = item->current_anim_state + 1; // 5 / 7 / 9
				} else {
					item->goal_anim_state = item->current_anim_state == TSKNIFER_STATE_AIM3 ? TSKNIFER_STATE_STOP
					                                                                       : TSKNIFER_STATE_WALK;
				}
				break;

			case TSKNIFER_STATE_THROW1:
			case TSKNIFER_STATE_THROW2:
			case TSKNIFER_STATE_THROW3:
				// K 0x10007ca9 / 0x10007ce6 / 0x10007d24
				if (info.ahead) {
					torso = info.angle;
				}
				if (!knifer->flags) {
					ng_tokyosu_firing_object = item->object_number; // K 0x1002ab90
					if (item->current_anim_state != TSKNIFER_STATE_THROW2) {
						knife_l = CreatureEffect(item, &tokyosu_knifer_left, NGTokyoSUSpawnKnife);
					}
					if (item->current_anim_state != TSKNIFER_STATE_THROW1) {
						knife_r = CreatureEffect(item, &tokyosu_knifer_right, NGTokyoSUSpawnKnife);
					}
					ng_tokyosu_firing_object = -1;
					knifer->flags = 1;
				}
				break;

			default:
				break;
		}
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u knifer %d decides: state %d mood %d targetable %d "
			        "distance %d ahead %d angle %d zone %d enemy_zone %d random %d flags_in %d goal_in %d turned %d "
			        "-> goal %d turn %d tilt %d torso %d head %d flags %d knives %d %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)knifer->mood,
			        targetable, info.distance, info.ahead, (int32_t)info.angle, (int32_t)info.zone_number,
			        (int32_t)info.enemy_zone, roll, flags_in, goal_in, (int32_t)angle, (int32_t)item->goal_anim_state,
			        (int32_t)knifer->maximum_turn, (int32_t)tilt, (int32_t)torso, (int32_t)head, (int32_t)knifer->flags,
			        knife_l, knife_r, (int32_t)lara_hp_in, (int32_t)lara_item->hit_points);
		}
	}

	// K 0x10007d73 - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: knifer item %d gc=%u state %d goal %d anim rel %d mood %d flags %d hp %d "
		        "lara_hp %d at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->mood : -1,
		        item->data ? (int32_t)((CREATURE_INFO*)item->data)->flags : -1, (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// Winston (log 868) - see the constants' comment. For the trace, each sound
// asked for: the word's number and the sample (-1 = the word is not set, so
// nothing plays).
static void NGTokyoSUWinstonSound(ITEM_INFO *item, const int32_t *word, int32_t which, char *trace, size_t size) {
	if (word[which] != -1) {
		SoundEffect(word[which], &item->pos, SFX_DEFAULT);
	}
	const size_t used = strlen(trace);
	if (used + 16 < size) {
		snprintf(trace + used, size - used, " w%d=%d", which, word[which]);
	}
}

static void NGTokyoSUWinstonControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *winston = (CREATURE_INFO*)item->data;
	AI_INFO info;

	// K 0x10012bfb: words 1..4 of the type's sound record, -1 when none.
	int32_t word[5] = { -1, -1, -1, -1, -1 };
	for (int32_t w = 1; w <= 4; w++) {
		word[w] = NGTokyoSUSoundForSlot(item->object_number, w);
	}

	winston->enemy = lara_item; // port convention (see the lion)
	CreatureAIInfo(item, &info);
	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	const int32_t turn_in = winston->maximum_turn;
	const int16_t angle = CreatureTurn(item, winston->maximum_turn);
	NGTokyoSUTraceAI("winston", item_number, &info);

	// K 0x10012cca: every frame, before the state is looked at.
	const int32_t hp_in = item->hit_points, poisoned_in = item->poisoned;
	item->poisoned = 0;
	item->hit_points = TSWINSTON_HIT_POINTS;

	char sounds[96] = "";
	const int32_t flags_in = (uint16_t)winston->flags, goal_in = item->goal_anim_state;
	const uint32_t touch = item->touch_bits;
	const bool close = info.distance <= TSWINSTON_RANGE; // `cmp [distance], 0x240000 / jg`
	if (item->current_anim_state == TSWINSTON_STATE_STOP) {
		winston->maximum_turn = 0;
		if ((!close || !info.ahead) && item->goal_anim_state != TSWINSTON_STATE_WALK) {
			item->goal_anim_state = TSWINSTON_STATE_WALK;
			NGTokyoSUWinstonSound(item, word, 2, sounds, sizeof(sounds));
		}
	} else {
		// K 0x10012d39 - every state but 1
		winston->maximum_turn = TSWINSTON_TURN_WALK;
		if (close) {
			if (info.ahead) {
				item->goal_anim_state = TSWINSTON_STATE_STOP;
				winston->flags &= ~1;
			} else if (!(winston->flags & 1)) {
				NGTokyoSUWinstonSound(item, word, 1, sounds, sizeof(sounds));
				NGTokyoSUWinstonSound(item, word, 4, sounds, sizeof(sounds));
				winston->flags |= 1;
			}
		}
	}

	// K 0x10012db0
	if (item->touch_bits) {
		if (!(winston->flags & 2)) {
			NGTokyoSUWinstonSound(item, word, 3, sounds, sizeof(sounds));
			NGTokyoSUWinstonSound(item, word, 4, sounds, sizeof(sounds));
			winston->flags |= 2;
		}
	} else {
		winston->flags &= ~2;
	}

	// K 0x10012e14: the draw generator, every frame.
	const int32_t draw = GetRandomDraw();
	if (draw < TSWINSTON_RANDOM_SOUND) {
		NGTokyoSUWinstonSound(item, word, 4, sounds, sizeof(sounds));
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u winston %d decides: state %d mood %d distance %d ahead %d "
		        "angle %d touch %#x flags_in %d goal_in %d turn_in %d turned %d hp_in %d poisoned_in %d draw %d "
		        "-> goal %d turn %d flags %d hp %d sounds%s lara_hp %d\n",
		        (uint32_t)GlobalCounter, item_number, (int32_t)item->current_anim_state, (int32_t)winston->mood,
		        info.distance, info.ahead, (int32_t)info.angle, touch, flags_in, goal_in, turn_in, (int32_t)angle,
		        hp_in, poisoned_in, draw, (int32_t)item->goal_anim_state, (int32_t)winston->maximum_turn,
		        (int32_t)(uint16_t)winston->flags, (int32_t)item->hit_points, sounds[0] ? sounds : " -",
		        (int32_t)lara_item->hit_points);
	}

	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: winston item %d gc=%u state %d goal %d anim rel %d mood %d flags %d hp %d "
		        "at (%d,%d,%d) room %d lara at (%d,%d,%d)\n", item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), (int32_t)winston->mood,
		        (int32_t)winston->flags, (int32_t)item->hit_points, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->room_number, lara_item->pos.x_pos, lara_item->pos.y_pos,
		        lara_item->pos.z_pos);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent - CreatureAnimation's CreatureDie (an ACMD_KILL)
	}
}

// The two Morey Eels (log 869) - see the constants' comment. No
// CreatureActive, no AI: the plugin's control is all of it.
static void NGTokyoSUEelControl(int16_t item_number, const NGTokyoSUEelKind *k) {
	ITEM_INFO *item = &items[item_number];
	const bool late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE;

	// K 0x1000c3b8: back to the hole, along the facing.
	int32_t out = item->item_flags[3];
	const int32_t out_in = out;
	item->pos.z_pos -= (out * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.x_pos -= (out * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;

	// K 0x1000c3f2: the slot record's first damage word; -1 = the default
	// (`cmp ax, -1` - any other value is used as it stands).
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, k->type);
	const int32_t word = decl ? decl->damage[0] : -1;

	const int32_t state = item->current_anim_state, goal_in = item->goal_anim_state;
	const int32_t required_in = item->required_anim_state, hp = item->hit_points;
	const int16_t yrot_in = item->pos.y_rot;
	const uint32_t touch = item->touch_bits;
	const int32_t base_x = item->pos.x_pos, base_z = item->pos.z_pos;
	int32_t distance = -1, angle = 0, damage = 0;
	int16_t to_lara = 0, facing = 0, dll_turn = yrot_in;
	const char *what = "";

	if (item->hit_points <= 0) {
		// K 0x1000c435
		if (out < k->slide) {
			out += TSEEL_MOVE;
		}
		if (item->current_anim_state != TSEEL_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + k->death_anim;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSEEL_STATE_DEATH;
			what = " dies";
		}
	} else {
		// K 0x1000c47f
		const int32_t dx = lara_item->pos.x_pos - item->pos.x_pos;
		const int32_t dz = lara_item->pos.z_pos - item->pos.z_pos;
		to_lara = (int16_t)phd_atan(dz, dx);
		// The black eel measures from its own facing, the yellow from the
		// quarter turn nearest it (K 0x1000c690).
		facing = k->turns ? (int16_t)(((uint16_t)item->pos.y_rot + 0x2000) & 0xc000) : item->pos.y_rot;
		angle = (int16_t)(to_lara - facing);
		if (late && (abs(dx) > k->range || abs(dz) > k->range)) {
			distance = TSEEL_FAR; // Cleopatra 0x1000e9fa
		} else {
			// The square in 32 bits as the DLL has it; the engine's phd_sqrt
			// is unsigned (the exe's compares signed, so there a sum past
			// 2^31 - she is 46341 or more away - reads 0).
			distance = (int32_t)phd_sqrt((uint32_t)dx * (uint32_t)dx + (uint32_t)dz * (uint32_t)dz);
		}

		if (state == TSEEL_STATE_OUT) {
			// K 0x1000c4f0
			if (out < distance - k->length) {
				out += TSEEL_MOVE;
			}
			if (k->turns) {
				// K 0x1000c717: the plugin's turn, and the port's (the
				// constants' comment).
				const uint16_t y = (uint16_t)item->pos.y_rot;
				if (to_lara < (int16_t)(y - TSEELY_TURN)) {
					dll_turn = (int16_t)(y - TSEELY_TURN);
				} else if (to_lara > (int16_t)(y + TSEELY_TURN)) {
					dll_turn = (int16_t)(y + TSEELY_TURN);
				}
				int16_t port_turn = item->pos.y_rot;
				const int16_t d = (int16_t)(to_lara - item->pos.y_rot);
				if (d < -TSEELY_TURN) {
					port_turn = (int16_t)(item->pos.y_rot - TSEELY_TURN);
				} else if (d > TSEELY_TURN) {
					port_turn = (int16_t)(item->pos.y_rot + TSEELY_TURN);
				}
				item->pos.y_rot = T4P_GETENV("T4P_DEBUG_TOKYOSU_EEL_DLL_TURN") ? dll_turn : port_turn;
			}
			if (!item->required_anim_state && (item->touch_bits & TSEEL_TOUCH_BITS)) {
				lara_item->hit_status = 1;
				damage = word != -1 ? word : k->default_damage;
				lara_item->hit_points = (int16_t)(lara_item->hit_points - damage); // `sub word [lara+0x22], cx`
				CreatureEffect(item, &tokyosu_eel_bite, DoBloodSplat);
				item->required_anim_state = TSEEL_STATE_IN;
				what = " bites";
			}
		} else if (state == TSEEL_STATE_IN) {
			// K 0x1000c4c5
			if (out > 0) {
				out -= TSEEL_MOVE;
			}
			if (distance <= k->range && abs(angle) < TSEEL_ANGLE) {
				item->goal_anim_state = TSEEL_STATE_OUT;
			}
		}
	}

	// K 0x1000c555
	item->pos.z_pos += (out * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.x_pos += (out * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->item_flags[3] = (int16_t)out;

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d decides: late %d state %d goal_in %d required_in %d hp %d "
		        "out_in %d base %d,%d lara %d,%d distance %d to_lara %d facing %d angle %d touch %#x yrot_in %d "
		        "dll_turn %d word %d -> out %d goal %d required %d yrot %d damage %d%s lara_hp %d\n",
		        (uint32_t)GlobalCounter, k->name, item_number, late ? 1 : 0, state, goal_in, required_in, hp,
		        out_in, base_x, base_z, lara_item->pos.x_pos, lara_item->pos.z_pos, distance, (int32_t)to_lara,
		        (int32_t)facing, angle, touch, (int32_t)yrot_in, (int32_t)dll_turn, word, out,
		        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state, (int32_t)item->pos.y_rot, damage,
		        what, (int32_t)lara_item->hit_points);
	}

	AnimateItem(item);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: %s item %d gc=%u state %d goal %d anim rel %d frame %d hp %d out %d "
		        "at (%d,%d,%d) yrot %d room %d lara at (%d,%d,%d) water %d\n", k->name, item_number,
		        (uint32_t)GlobalCounter, (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)item->hit_points,
		        (int32_t)item->item_flags[3], item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->pos.y_rot, (int32_t)item->room_number, lara_item->pos.x_pos, lara_item->pos.y_pos,
		        lara_item->pos.z_pos, (int32_t)lara.water_status);
	}
}

static void NGTokyoSUBlackEelControl(int16_t item_number) {
	NGTokyoSUEelControl(item_number, &tokyosu_eel_black);
}

static void NGTokyoSUYellowEelControl(int16_t item_number) {
	NGTokyoSUEelControl(item_number, &tokyosu_eel_yellow);
}

// ---------------------------------------------------------------------------
// The Monster Bird (customize NPC types 0x168..0x16f, DLL name "Monster Bird") -
// TR2's bird monster rebuilt on tomb4's creature helpers. Ported in log 871. No
// installed script declares it and no installed level has its model.
//
// Setup (K 0x100049e0, ABC 0x10004ba0, Cleopatra 0x10004ca0 - one loop over the
// family's eight records, the same code in the three builds but for the record
// stride and the slot bound): registration mask4 1 (the zone service), mask9 0;
// shadow 0, InitialiseCreature (a thunk to 0x43f330), CreatureCollision
// (0x446be0), the control, the DrawAnimatingItem thunk, hit points from the
// slot record (`cmp ax,-1`) else 200, radius 341, pivot 0, blood on a hit,
// intelligent, LOT on, a Y rotation on bone 14 (the head, joint 0), and the
// flag word of every creature (save position / hit points / flags /
// animation, no meshes). Zone service: the boss's and T-Rex's entry (block
// mask 0x8000, one click up or down, no fly, BASIC_ZONE) in all three builds
// (K 0x100126c6, ABC 0x100130c6, Cleopatra 0x10017314).
//
// Control (K 0x10004640, ABC 0x10004750, Cleopatra 0x10004850; the two later
// builds are the same routine). CreatureActive; dead: once, animation 20,
// state 9. Alive: CreatureAIInfo, the head to info.angle while Lara is ahead,
// GetCreatureMood and CreatureMood (violent), CreatureTurn by maximum_turn,
// then by state:
//   1 STOP   maximum_turn 0. Lara ahead, nearer than a block and within 45
//            degrees: AIM1 (3) or AIM3 (10), even odds (GetRandomControl
//            below 0x4000); else ahead and the mood bored or stalk: WAIT (8);
//            else WALK (2)
//   2 WALK   maximum_turn 4 degrees. Ahead and nearer than two blocks: AIM2
//            (5); else ahead and bored or stalk: STOP
//   3 AIM1   flags 0. Ahead, a block, 45 degrees: PUNCH1 (4); else STOP
//   5 AIM2   flags 0. Ahead, two blocks: PUNCH2 (6); else WALK
//  10 AIM3   flags 0. Ahead, a block, 45 degrees: PUNCH3 (11); else STOP
//   8 WAIT   the mood not bored, or Lara not ahead: STOP
//   4, 6, 7, 11  the punches: each hand once per attack (flags 1 / 2) -
//            touch_bits 0x600000 (meshes 21, 22) with the bite {0,224,0,22},
//            0xc0000 (18, 19) with {0,224,0,19}: CreatureEffect with
//            DoBloodSplat, Lara's hit points less the damage, her hit_status.
//            State 7 is never asked for by the control - only the model's
//            graph can lead there.
// Then CreatureJoint(0, head) and CreatureAnimation(angle). The damage: the
// 2019 build takes the slot record's first damage word for every punch; the
// ABC and Cleopatra builds one word per punch - state 4 the first, 6 the
// second, 11 the third, 7 the fourth. A word of -1 (or no record) is 200.
// (TOKYOSU_NPC_TYPE_MONSTER_BIRD 0x168 is defined beside the eels' types.)
#define TSBIRDM_STATE_STOP     1
#define TSBIRDM_STATE_WALK     2
#define TSBIRDM_STATE_AIM1     3
#define TSBIRDM_STATE_PUNCH1   4
#define TSBIRDM_STATE_AIM2     5
#define TSBIRDM_STATE_PUNCH2   6
#define TSBIRDM_STATE_PUNCH4   7    // not chosen by the control
#define TSBIRDM_STATE_WAIT     8
#define TSBIRDM_STATE_DEATH    9
#define TSBIRDM_STATE_AIM3     10
#define TSBIRDM_STATE_PUNCH3   11
#define TSBIRDM_DEATH_ANIM_REL 20
#define TSBIRDM_NEAR           0x100000 // squared: a block
#define TSBIRDM_FAR            0x400000 // squared: two blocks
#define TSBIRDM_ANGLE          0x1ffe   // 45 degrees
#define TSBIRDM_TURN_WALK      0x2d8    // 4 degrees a frame
#define TSBIRDM_TOUCH_A        0x600000
#define TSBIRDM_TOUCH_B        0xc0000
#define TSBIRDM_RADIUS         341      // 0x155, offset 0x2c
#define TSBIRDM_DEFAULT_HP     200      // 0xc8 at K 0x10004aa3
#define TSBIRDM_DEFAULT_DAMAGE 200      // 0xc8 at K 0x1000490c / 0x10004958

// The DLL's two BITE_INFOs (K 0x1001b1d0 / 0x1001b1c0, ABC 0x1001c1d0 / 0x1001c1c0).
static BITE_INFO tokyosu_birdm_bite_a = { 0, 224, 0, 22 };
static BITE_INFO tokyosu_birdm_bite_b = { 0, 224, 0, 19 };

static void NGTokyoSUMonsterBirdControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *bird = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		// K 0x100046bc
		if (item->current_anim_state != TSBIRDM_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSBIRDM_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSBIRDM_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Monster Bird %d dies: anim %d (rel %d)\n", (uint32_t)GlobalCounter,
				        item_number, (int32_t)item->anim_number, TSBIRDM_DEATH_ANIM_REL);
			}
		}
	} else {
		// K 0x100046fb
		bird->enemy = lara_item;   // port convention
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, bird->maximum_turn);
		NGTokyoSUTraceAI("Monster Bird", item_number, &info);

		const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
		const int16_t turn_in = bird->maximum_turn, flags_in = bird->flags;
		const uint32_t touch = (uint32_t)item->touch_bits;
		const int16_t lara_hp_in = lara_item->hit_points;
		const int32_t abs_angle = info.angle < 0 ? -(int32_t)info.angle : (int32_t)info.angle;
		const bool near_ahead = info.ahead && info.distance < TSBIRDM_NEAR && abs_angle < TSBIRDM_ANGLE;
		const bool idle_mood = bird->mood == BORED_MOOD || bird->mood == STALK_MOOD;
		int32_t random = -1;
		int16_t word = -1;
		int32_t hits = 0, damage_total = 0;

		switch (state) {
			case TSBIRDM_STATE_STOP: // K 0x1000475e
				bird->maximum_turn = 0;
				if (!info.ahead) {
					item->goal_anim_state = TSBIRDM_STATE_WALK;
				} else if (info.distance < TSBIRDM_NEAR && abs_angle < TSBIRDM_ANGLE) {
					random = GetRandomControl();
					item->goal_anim_state = random < 0x4000 ? TSBIRDM_STATE_AIM1 : TSBIRDM_STATE_AIM3;
				} else if (idle_mood) {
					item->goal_anim_state = TSBIRDM_STATE_WAIT;
				} else {
					item->goal_anim_state = TSBIRDM_STATE_WALK;
				}
				break;

			case TSBIRDM_STATE_WAIT: // K 0x100047d4
				if (bird->mood != BORED_MOOD || !info.ahead)
					item->goal_anim_state = TSBIRDM_STATE_STOP;
				break;

			case TSBIRDM_STATE_WALK: // K 0x100047f2
				bird->maximum_turn = TSBIRDM_TURN_WALK;
				if (info.ahead && info.distance < TSBIRDM_FAR)
					item->goal_anim_state = TSBIRDM_STATE_AIM2;
				else if (idle_mood && info.ahead)
					item->goal_anim_state = TSBIRDM_STATE_STOP;
				break;

			case TSBIRDM_STATE_AIM1: // K 0x1000483f
				bird->flags = 0;
				item->goal_anim_state = near_ahead ? TSBIRDM_STATE_PUNCH1 : TSBIRDM_STATE_STOP;
				break;

			case TSBIRDM_STATE_AIM2: // K 0x10004871
				bird->flags = 0;
				item->goal_anim_state = (info.ahead && info.distance < TSBIRDM_FAR) ? TSBIRDM_STATE_PUNCH2 : TSBIRDM_STATE_WALK;
				break;

			case TSBIRDM_STATE_AIM3: // K 0x100048a1
				bird->flags = 0;
				item->goal_anim_state = near_ahead ? TSBIRDM_STATE_PUNCH3 : TSBIRDM_STATE_STOP;
				break;

			case TSBIRDM_STATE_PUNCH1:
			case TSBIRDM_STATE_PUNCH2:
			case TSBIRDM_STATE_PUNCH4:
			case TSBIRDM_STATE_PUNCH3: { // K 0x100048df, ABC 0x10004a77
				const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_MONSTER_BIRD);
				int32_t w = 0;
				if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) {
					w = state == TSBIRDM_STATE_PUNCH1 ? 0 : state == TSBIRDM_STATE_PUNCH2 ? 1 :
					    state == TSBIRDM_STATE_PUNCH3 ? 2 : 3;
				}
				word = decl ? decl->damage[w] : -1;
				const int16_t damage = word != -1 ? word : TSBIRDM_DEFAULT_DAMAGE;
				if (!(bird->flags & 1) && (touch & TSBIRDM_TOUCH_A)) {
					CreatureEffect(item, &tokyosu_birdm_bite_a, DoBloodSplat);
					lara_item->hit_points = (int16_t)(lara_item->hit_points - damage);
					lara_item->hit_status = 1;
					bird->flags |= 1;
					hits++;
					damage_total += damage;
				}
				if (!(bird->flags & 2) && (touch & TSBIRDM_TOUCH_B)) {
					CreatureEffect(item, &tokyosu_birdm_bite_b, DoBloodSplat);
					lara_item->hit_points = (int16_t)(lara_item->hit_points - damage);
					lara_item->hit_status = 1;
					bird->flags |= 2;
					hits++;
					damage_total += damage;
				}
				break;
			}

			default: // the death state (9) and any other the model's graph gives
				break;
		}

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Monster Bird %d decides: build2019 %d state %d goal_in %d "
			        "mood %d ahead %d distance %d angle %d turn_in %d flags_in %d touch %#x random %d word %d -> goal %d "
			        "turn %d flags %d hits %d damage %d lara_hp %d -> %d\n",
			        (uint32_t)GlobalCounter, item_number, NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019 ? 1 : 0, state,
			        goal_in, (int32_t)bird->mood, (int32_t)info.ahead, info.distance, (int32_t)info.angle, turn_in,
			        flags_in, touch, random, word, item->goal_anim_state, bird->maximum_turn, bird->flags, hits,
			        damage_total, lara_hp_in, lara_item->hit_points);
		}
	}

	// K 0x10004977
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && !(GlobalCounter % 15)) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Monster Bird %d at (%d,%d,%d) yrot %d anim %d state %d hp %d\n",
		        (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->pos.y_rot, (int32_t)item->anim_number, (int32_t)item->current_anim_state,
		        (int32_t)item->hit_points);
	}

	// Port convention: latch after_death and reveal the drop.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The Spear Guardian (customize NPC types 0x178..0x17f, DLL name "Spear
// Guardian") and its statue (0x180..0x187, "Spear Guardian Statue"): a statue
// that comes to life one mesh at a time, fights with a spear, and turns back
// to stone and bursts when it dies. Ported in log 872. No installed script
// declares either type and no installed level has the model.
//
// The statue (K 0x10010280, ABC 0x10010ae0, Cleopatra 0x10014d10 - the same
// code but for the type bound, and Cleopatra's also zeroes
// explodable_meshbits) is no creature: a slot that holds the stone meshes. Its
// setup takes the slot from the declaration (K 0x1001e878), registers it with
// ObjectHelper with both masks 0 and leaves it only the draw
// (DrawAnimatingItem) - no initialise, control, collision, hit points, radius,
// shadow or save bits. An item of the slot placed in a level is scenery, as
// for the Skate Board.
//
// The guardian's setup (K 0x10010480, ABC 0x10010ce0, Cleopatra 0x10014f10)
// runs after every statue's (the calls at K 0x100020b8 / 0x10002199) and
// refuses the type without a word unless its customize category-1 record
// names a type of the statue family as its first "projectile" (K 0x1001e908 +
// 4 * type) and that type's setup gave it an object. Then: registration mask4
// 0xc (a dead item's shadow), mask9 0xc (the hit skip below, and the kill
// scene's own camera); shadow 128, its own initialise, CreatureCollision, the
// control, a DrawAnimatingItem thunk, hit points from the record else 100,
// radius 204, pivot 0, blood on a hit, intelligent, LOT on - and no zone
// service, so InitialiseSlot's default zone (one click up, two down) - a Y
// rotation on bones 6 (the body, joint 0) and 12 (the head, joint 1), and the
// flag word of every creature PLUS save_mesh (K through 0x10005410 with EAX 1,
// ABC 0x100055d0, Cleopatra inline). Last, for each of the guardian's meshes,
// meshes[guardian.mesh_index + 2i] = meshes[statue.mesh_index + 2i]: the
// primary entry of every mesh is now the statue's, and the guardian's own
// meshes stay in the swap entries, so meshswap_meshbits (TRNG's
// FlagsSwapMesh, item +0x15EE) says which meshes are ALIVE. The save writes
// mesh_bits and meshswap_meshbits for a save_mesh slot, as tomb4's does.
//
// The initialise (K 0x10010200, identical in the three builds):
// InitialiseCreature, animation 48 with its state as current and goal, status
// INACTIVE and really_active cleared. InitialiseItem calls it last, after it
// has made the (intelligent) item INVISIBLE - so the statue stands in view
// until its trigger. The port sets the slot up after InitialiseItem, so the
// level-load pass does it (NGTokyoSUSpearGuardianInitialise) and the hide pass
// leaves the guardian alone.
//
// ObjectHelper's hit skip (mask9 0x004, its stubs over HitTarget 0x42E4A6 and
// GetTargetOnLOS 0x44D194, the same in both ObjectHelper builds): while no
// mesh is alive HitTarget returns at once and GetTargetOnLOS counts the shot
// as a hit with no effect - NGTokyoSUHitSkipped.
//
// Control (K 0x1000faa0, ABC 0x10010200, Cleopatra 0x10014440; the two later
// builds are one routine). CreatureActive; then
//   dead: meshswap_meshbits >>= 1 and state 17, every frame, with no
//         animation; once it is 0 (all stone again): extra word 2 as a
//         sound, ExplodingDeath2(item, -1, 0x100), DisableBaddieAI, KillItem,
//         status DEACTIVATED. No body.
//   alive: CreatureAIInfo, GetCreatureMood / CreatureMood (violent),
//          CreatureTurn by maximum_turn, then by state:
//   1 WAIT1  turn 0, the head to the angle when ahead. Not bored: ahead and
//            within a block -> AIM1 (5), else WALK (3). Bored: random below
//            0x200 -> WAIT2 (2), below 0x400 -> WALK.
//   2 WAIT2  turn 0, the head. Escape -> WALK. Not bored: ahead and within a
//            block -> AIM5 (13), else WALK. Bored: below 0x200 -> WAIT1, below
//            0x400 -> WALK.
//   3 WALK   3 degrees, the head. Escape -> RUN (4). Not bored: not ahead ->
//            RUN; within 1.5 blocks -> AIM2 (7); within 2 blocks -> AIM3 (9)
//            or AIM4 (11), even odds; beyond 3 blocks -> RUN. Bored: below
//            0x200 -> WAIT1, below 0x400 -> WAIT2.
//   4 RUN    5 degrees, the head. Escape: nothing. Not bored: ahead and
//            within 2 blocks -> AIM6 (15). Bored: even odds WAIT1 / WAIT2.
//   5 7 9 11 13 15  the aims: flags 0, the body to the angle when ahead;
//            ahead and within 1, 1.5, 2, 2, 1, 2 blocks -> 6, 8, 8, 8, 14,
//            16; else 1, 3, 3, 3, 2, 4. AIM3 and AIM4 ask for 8, not 10 and
//            12, in all three builds (states 10 and 12 have the handler they
//            share with 8; only the model's own graph can lead there) - and
//            so does TR2's own spearman, which the plugin copies state for
//            state (TRX's decompilation, xian_spearman.c: M_STATE_AIM_3 and
//            _AIM_4 both ask for M_STATE_HIT_2). Kept as 8 by the port's
//            ruling (log 873): with TR2's model the outcome is
//            its animations' to decide, and only a level with the model run
//            on the Windows original can show what it does.
//   6        the hit helper with damage word 1 (else 75); nothing else.
//   8 10 12  the body; the hit helper (2019: word 2 for all three; the later
//            builds words 4, 5, 6 by state; else 75); not ahead or not within
//            a block -> WALK, else even odds WAIT1 / WAIT2.
//   14       the body; the hit (word 2, else 75); ahead within a block ->
//            WAIT1, else WAIT2.
//   16       the body; the hit (word 3, else 120); not ahead -> RUN; within a
//            block even odds WAIT1 / WAIT2; within 2 blocks WALK; else RUN.
//   18 START turn 0; every fourth frame one more mesh comes alive
//            (meshswap_meshbits = 2 * it + 1, the creature's flags counting
//            3, 2, 1, 0); on the first, the item's `poisoned` bit is cleared.
//   17, 19   nothing.
// The hit helper (K 0x1000f9a0, ABC 0x10010010, Cleopatra = ABC): each hand
// once per attack (flags 1 / 2) - touch 0x40000 with the bite {0,0,920,18},
// 0x800 with {0,0,920,11}: Lara's hit points less the damage, her hit_status,
// CreatureEffect with DoBloodSplat, and a sound - the 2019 build extra word
// 1; the later builds word 1 / 3 / 4 / 5 / 6 for states 6 / 8 / 10 / 12 /
// 14 and word 7 otherwise.
// Tail: if Lara was alive at the start, is dead now and extra word 0 is set:
// turn 0, CreatureKill(item, 49, 19, word 0), the killer type, and nothing
// more this frame (the camera is the yeti's, NGTokyoSUAfterLaraDeathState).
// Otherwise CreatureTilt(0), joints 0 (body) and 1 (head), CreatureAnimation.
#define TSSPEARG_STATE_WAIT1     1
#define TSSPEARG_STATE_WAIT2     2
#define TSSPEARG_STATE_WALK      3
#define TSSPEARG_STATE_RUN       4
#define TSSPEARG_STATE_AIM1      5
#define TSSPEARG_STATE_ATTACK1   6
#define TSSPEARG_STATE_AIM2      7
#define TSSPEARG_STATE_ATTACK2   8
#define TSSPEARG_STATE_AIM3      9
#define TSSPEARG_STATE_ATTACK3   10
#define TSSPEARG_STATE_AIM4      11
#define TSSPEARG_STATE_ATTACK4   12
#define TSSPEARG_STATE_AIM5      13
#define TSSPEARG_STATE_ATTACK5   14
#define TSSPEARG_STATE_AIM6      15
#define TSSPEARG_STATE_ATTACK6   16
#define TSSPEARG_STATE_DEATH     17
#define TSSPEARG_STATE_START     18
#define TSSPEARG_STATE_KILL      19
#define TSSPEARG_START_ANIM_REL  48
#define TSSPEARG_KILL_ANIM_REL   49
#define TSSPEARG_NEAR            0x100000 // squared: a block
#define TSSPEARG_MID             0x240000 // 1.5 blocks
#define TSSPEARG_FAR             0x400000 // 2 blocks
#define TSSPEARG_VERY_FAR        0x900000 // 3 blocks
#define TSSPEARG_TURN_WALK       0x222    // 3 degrees a frame
#define TSSPEARG_TURN_RUN        0x38e    // 5 degrees a frame
#define TSSPEARG_TOUCH_A         0x40000  // mesh 18
#define TSSPEARG_TOUCH_B         0x800    // mesh 11
#define TSSPEARG_RADIUS          204      // 0xcc, offset 0x2c
#define TSSPEARG_SHADOW          128
#define TSSPEARG_DEFAULT_HP      100      // 0x64 at K 0x100105ab
#define TSSPEARG_DEFAULT_DAMAGE  75       // 0x4b
#define TSSPEARG_DEFAULT_DAMAGE6 120      // 0x78, state 16 only
#define TSSPEARG_EXPLODE_FLAGS   0x100    // ExplodingDeath2's third argument: every mesh flies
#define TSSPEARG_WORD_CRUMBLE    2        // extra word 2: the sound once it is all stone

// The DLL's two BITE_INFOs (K 0x1001b080 / 0x1001b090, ABC 0x1001c080 / 0x1001c090).
static BITE_INFO tokyosu_spearg_bite_a = { 0, 0, 920, 18 };
static BITE_INFO tokyosu_spearg_bite_b = { 0, 0, 920, 11 };

// The initialise (K 0x10010200) after InitialiseCreature - see above.
static void NGTokyoSUSpearGuardianInitialise(ITEM_INFO *item) {
	const int32_t anim = objects[item->object_number].anim_index + TSSPEARG_START_ANIM_REL;
	if (anim < num_anims) { // the DLL does not test; memory safety only
		item->anim_number = (int16_t)anim;
		item->frame_number = anims[anim].frame_base;
		item->current_anim_state = anims[anim].current_anim_state;
		item->goal_anim_state = anims[anim].current_anim_state;
	}
	item->status = ITEM_INACTIVE;
	item->really_active = 0;
	// On the original no other initialise runs on a guardian item, and the
	// level load leaves this 0 (game_malloc zeroes the items): all stone. Here
	// the slot's own initialise ran first (InitialiseItem precedes the setup),
	// and a stock creature slot's may set it - a baddy's picks its weapon
	// meshes (InitialiseBaddy). On an ANIMATING slot this is a no-op.
	item->meshswap_meshbits = 0;
}

// The damage of the attack state the item is in, and the record word it read
// (-1 when the record has none): K 0x1000fb14..0x1000fb68, ABC
// 0x10010276..0x10010357 - see above.
static int16_t NGTokyoSUSpearGuardianDamage(const ITEM_INFO *item, int32_t *word_out) {
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN);
	const bool late = NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019;
	int32_t w = 1;
	int16_t fallback = TSSPEARG_DEFAULT_DAMAGE;
	switch (item->current_anim_state) {
		case TSSPEARG_STATE_ATTACK1: w = 1; break;
		case TSSPEARG_STATE_ATTACK2: w = late ? 4 : 2; break;
		case TSSPEARG_STATE_ATTACK3: w = late ? 5 : 2; break;
		case TSSPEARG_STATE_ATTACK4: w = late ? 6 : 2; break;
		case TSSPEARG_STATE_ATTACK5: w = 2; break;
		default:                     w = 3; fallback = TSSPEARG_DEFAULT_DAMAGE6; break; // ATTACK6
	}
	const int16_t word = decl ? decl->damage[w - 1] : -1;
	*word_out = word;
	return word != -1 ? word : fallback;
}

// The hit helper (K 0x1000f9a0, ABC 0x10010010): the number of hands that hit.
static int32_t NGTokyoSUSpearGuardianHit(ITEM_INFO *item, CREATURE_INFO *guardian, int16_t damage) {
	int32_t which = 1;
	if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) { // ABC 0x100100f2
		switch (item->current_anim_state) {
			case TSSPEARG_STATE_ATTACK1: which = 1; break;
			case TSSPEARG_STATE_ATTACK2: which = 3; break;
			case TSSPEARG_STATE_ATTACK3: which = 4; break;
			case TSSPEARG_STATE_ATTACK4: which = 5; break;
			case TSSPEARG_STATE_ATTACK5: which = 6; break;
			default:                     which = 7; break;
		}
	}
	const int32_t sound = NGTokyoSUSoundForSlot(item->object_number, which);
	int32_t hits = 0;
	const uint32_t flags_in = (uint32_t)guardian->flags;
	if (!(guardian->flags & 1) && (item->touch_bits & TSSPEARG_TOUCH_A)) {
		lara_item->hit_points = (int16_t)(lara_item->hit_points - damage);
		lara_item->hit_status = 1;
		CreatureEffect(item, &tokyosu_spearg_bite_a, DoBloodSplat);
		guardian->flags |= 1;
		if (sound != -1)
			SoundEffect(sound, &item->pos, SFX_DEFAULT);
		hits++;
	}
	if (!(guardian->flags & 2) && (item->touch_bits & TSSPEARG_TOUCH_B)) {
		lara_item->hit_points = (int16_t)(lara_item->hit_points - damage);
		lara_item->hit_status = 1;
		CreatureEffect(item, &tokyosu_spearg_bite_b, DoBloodSplat);
		guardian->flags |= 2;
		if (sound != -1)
			SoundEffect(sound, &item->pos, SFX_DEFAULT);
		hits++;
	}
	if (hits && T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Spear Guardian %d hits in state %d: hands %s%s, damage %d each, "
		        "sound word %d = %d\n", (uint32_t)GlobalCounter, (int32_t)(item - items), (int32_t)item->current_anim_state,
		        (!(flags_in & 1) && (guardian->flags & 1)) ? "A" : "", (!(flags_in & 2) && (guardian->flags & 2)) ? "B" : "",
		        (int32_t)damage, which, sound);
	}
	return hits;
}

static void NGTokyoSUSpearGuardianControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	const bool lara_alive = lara_item->hit_points > 0; // K 0x1000fafc

	if (item->hit_points <= 0) {
		// K 0x1000fbbb: one mesh back to stone a frame, the highest first.
		item->meshswap_meshbits >>= 1;
		item->current_anim_state = TSSPEARG_STATE_DEATH;
		if (item->meshswap_meshbits)
			return;
		NGTokyoSURevealDropsForNPC(item_number); // port convention (log 851), as for the centaur
		NGTokyoSUPlaySlotSound(item->object_number, TSSPEARG_WORD_CRUMBLE, &item->pos);
		ExplodingDeath2(item_number, -1, TSSPEARG_EXPLODE_FLAGS);
		NGRemoveAllEffectsFromItem(item_number);
		DisableBaddieAI(item_number);
		KillItem(item_number);
		item->status = ITEM_DEACTIVATED;
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Spear Guardian %d all stone again - burst\n",
			        (uint32_t)GlobalCounter, item_number);
		}
		return;
	}

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *guardian = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0, torso = 0;

	// K 0x1000fc31
	guardian->enemy = lara_item; // port convention
	CreatureAIInfo(item, &info);
	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	const int16_t angle = CreatureTurn(item, guardian->maximum_turn);
	NGTokyoSUTraceAI("Spear Guardian", item_number, &info);

	const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
	const int16_t turn_in = guardian->maximum_turn, flags_in = guardian->flags;
	const uint32_t touch = (uint32_t)item->touch_bits, swap_in = item->meshswap_meshbits;
	const int16_t lara_hp_in = lara_item->hit_points;
	const bool bored = guardian->mood == BORED_MOOD, escape = guardian->mood == ESCAPE_MOOD;
	int32_t random = -1, word = -1, hits = 0;
	int16_t damage = 0;

	switch (state) {
		case TSSPEARG_STATE_WAIT1: // K 0x1000fc84
			guardian->maximum_turn = 0;
			if (info.ahead)
				head = info.angle;
			if (!bored) {
				item->goal_anim_state = (info.ahead && info.distance < TSSPEARG_NEAR) ? TSSPEARG_STATE_AIM1
				                                                                      : TSSPEARG_STATE_WALK;
			} else {
				random = GetRandomControl();
				if (random < 0x200)
					item->goal_anim_state = TSSPEARG_STATE_WAIT2;
				else if (random < 0x400)
					item->goal_anim_state = TSSPEARG_STATE_WALK;
			}
			break;

		case TSSPEARG_STATE_WAIT2: // K 0x1000fce3
			guardian->maximum_turn = 0;
			if (info.ahead)
				head = info.angle;
			if (escape) {
				item->goal_anim_state = TSSPEARG_STATE_WALK;
			} else if (!bored) {
				item->goal_anim_state = (info.ahead && info.distance < TSSPEARG_NEAR) ? TSSPEARG_STATE_AIM5
				                                                                      : TSSPEARG_STATE_WALK;
			} else {
				random = GetRandomControl();
				if (random < 0x200)
					item->goal_anim_state = TSSPEARG_STATE_WAIT1;
				else if (random < 0x400)
					item->goal_anim_state = TSSPEARG_STATE_WALK;
			}
			break;

		case TSSPEARG_STATE_WALK: // K 0x1000fd61
			guardian->maximum_turn = TSSPEARG_TURN_WALK;
			if (info.ahead)
				head = info.angle;
			if (escape) {
				item->goal_anim_state = TSSPEARG_STATE_RUN;
			} else if (!bored) {
				if (!info.ahead) {
					item->goal_anim_state = TSSPEARG_STATE_RUN;
				} else if (info.distance < TSSPEARG_FAR) {
					if (info.distance < TSSPEARG_MID) {
						item->goal_anim_state = TSSPEARG_STATE_AIM2;
					} else {
						random = GetRandomControl();
						item->goal_anim_state = random < 0x4000 ? TSSPEARG_STATE_AIM3 : TSSPEARG_STATE_AIM4;
					}
				} else if (info.distance > TSSPEARG_VERY_FAR) {
					item->goal_anim_state = TSSPEARG_STATE_RUN;
				}
			} else {
				random = GetRandomControl();
				if (random < 0x200)
					item->goal_anim_state = TSSPEARG_STATE_WAIT1;
				else if (random < 0x400)
					item->goal_anim_state = TSSPEARG_STATE_WAIT2;
			}
			break;

		case TSSPEARG_STATE_RUN: // K 0x1000fe23
			guardian->maximum_turn = TSSPEARG_TURN_RUN;
			if (info.ahead)
				head = info.angle;
			if (escape) {
				// nothing
			} else if (!bored) {
				if (info.ahead && info.distance < TSSPEARG_FAR)
					item->goal_anim_state = TSSPEARG_STATE_AIM6;
			} else {
				random = GetRandomControl();
				item->goal_anim_state = random < 0x4000 ? TSSPEARG_STATE_WAIT1 : TSSPEARG_STATE_WAIT2;
			}
			break;

		case TSSPEARG_STATE_AIM1: // K 0x1000fe97
		case TSSPEARG_STATE_AIM2: // K 0x1000fec8
		case TSSPEARG_STATE_AIM3: // K 0x1000fef9
		case TSSPEARG_STATE_AIM4: // K 0x1000ff2a
		case TSSPEARG_STATE_AIM5: // K 0x1000ff5b
		case TSSPEARG_STATE_AIM6: { // K 0x1000ff8c
			int32_t reach = TSSPEARG_FAR;
			int16_t strike = TSSPEARG_STATE_ATTACK2, back = TSSPEARG_STATE_WALK;
			switch (state) {
				case TSSPEARG_STATE_AIM1: reach = TSSPEARG_NEAR; strike = TSSPEARG_STATE_ATTACK1; back = TSSPEARG_STATE_WAIT1; break;
				case TSSPEARG_STATE_AIM2: reach = TSSPEARG_MID;  break;
				case TSSPEARG_STATE_AIM3: break; // 8, as the DLL and TR2 ask - kept, the port's ruling (log 873)
				case TSSPEARG_STATE_AIM4: break; // 8, likewise
				case TSSPEARG_STATE_AIM5: reach = TSSPEARG_NEAR; strike = TSSPEARG_STATE_ATTACK5; back = TSSPEARG_STATE_WAIT2; break;
				default:                  strike = TSSPEARG_STATE_ATTACK6; back = TSSPEARG_STATE_RUN; break;
			}
			guardian->flags = 0;
			if (info.ahead)
				torso = info.angle;
			item->goal_anim_state = (info.ahead && info.distance <= reach) ? strike : back;
			break;
		}

		case TSSPEARG_STATE_ATTACK1: // K 0x1000ffbd
			damage = NGTokyoSUSpearGuardianDamage(item, &word);
			hits = NGTokyoSUSpearGuardianHit(item, guardian, damage);
			break;

		case TSSPEARG_STATE_ATTACK2:
		case TSSPEARG_STATE_ATTACK3:
		case TSSPEARG_STATE_ATTACK4: // K 0x1000ffdc, ABC 0x100107fd
			if (info.ahead)
				torso = info.angle;
			damage = NGTokyoSUSpearGuardianDamage(item, &word);
			hits = NGTokyoSUSpearGuardianHit(item, guardian, damage);
			if (!info.ahead || info.distance >= TSSPEARG_NEAR) {
				item->goal_anim_state = TSSPEARG_STATE_WALK;
			} else {
				random = GetRandomControl();
				item->goal_anim_state = random < 0x4000 ? TSSPEARG_STATE_WAIT1 : TSSPEARG_STATE_WAIT2;
			}
			break;

		case TSSPEARG_STATE_ATTACK5: // K 0x10010036
			if (info.ahead)
				torso = info.angle;
			damage = NGTokyoSUSpearGuardianDamage(item, &word);
			hits = NGTokyoSUSpearGuardianHit(item, guardian, damage);
			item->goal_anim_state = (info.ahead && info.distance < TSSPEARG_NEAR) ? TSSPEARG_STATE_WAIT1
			                                                                      : TSSPEARG_STATE_WAIT2;
			break;

		case TSSPEARG_STATE_ATTACK6: // K 0x1001007e
			if (info.ahead)
				torso = info.angle;
			damage = NGTokyoSUSpearGuardianDamage(item, &word);
			hits = NGTokyoSUSpearGuardianHit(item, guardian, damage);
			if (!info.ahead) {
				item->goal_anim_state = TSSPEARG_STATE_RUN;
			} else if (info.distance < TSSPEARG_NEAR) {
				random = GetRandomControl();
				item->goal_anim_state = random < 0x4000 ? TSSPEARG_STATE_WAIT1 : TSSPEARG_STATE_WAIT2;
			} else if (info.distance >= TSSPEARG_FAR) {
				item->goal_anim_state = TSSPEARG_STATE_RUN;
			} else {
				item->goal_anim_state = TSSPEARG_STATE_WALK;
			}
			break;

		case TSSPEARG_STATE_START: // K 0x100100d2
			guardian->maximum_turn = 0;
			if (!guardian->flags) {
				if (!item->meshswap_meshbits)
					item->poisoned = 0; // `and [item+0x15ea], ~0x100` (FITEM_POISONED)
				item->meshswap_meshbits = item->meshswap_meshbits * 2 + 1;
				guardian->flags = 3;
			} else {
				guardian->flags--;
			}
			break;

		default: // 17 (death), 19 (the kill) and any other the model's graph gives
			break;
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Spear Guardian %d decides: build2019 %d state %d goal_in %d "
		        "mood %d ahead %d distance %d angle %d turn_in %d flags_in %d touch %#x swap %#x random %d word %d "
		        "-> goal %d turn %d flags %d swap %#x hits %d damage %d lara_hp %d -> %d head %d torso %d\n",
		        (uint32_t)GlobalCounter, item_number, NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019 ? 1 : 0, state,
		        goal_in, (int32_t)guardian->mood, (int32_t)info.ahead, info.distance, (int32_t)info.angle, turn_in,
		        flags_in, touch, swap_in, random, word, item->goal_anim_state, guardian->maximum_turn, guardian->flags,
		        item->meshswap_meshbits, hits, hits ? damage : 0, lara_hp_in, lara_item->hit_points, head, torso);
	}

	// K 0x1001010b: the kill scene.
	if (lara_alive && lara_item->hit_points <= 0) {
		const int32_t lara_anim = NGTokyoSUSoundForSlot(item->object_number, TOKYOSU_WORD_KILL_ANIM);
		if (lara_anim != -1) {
			// The DLL checks neither number; a script naming an animation the
			// level lacks, or a model without animation 49, would read past anims[].
			if (lara_anim < 0 || lara_anim >= num_anims ||
			    objects[item->object_number].anim_index + TSSPEARG_KILL_ANIM_REL >= num_anims) {
				NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: the Spear Guardian's kill scene (Lara's animation %d, its own "
				      "animation %d) is not in this level", lara_anim, TSSPEARG_KILL_ANIM_REL);
			} else {
				guardian->maximum_turn = 0;
				CreatureKill(item, TSSPEARG_KILL_ANIM_REL, TSSPEARG_STATE_KILL, (int16_t)lara_anim);
				const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN);
				ng_tokyosu_killer_type = decl ? decl->npc_type : TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Spear Guardian %d kill scene, Lara anim %d\n",
					        (uint32_t)GlobalCounter, item_number, lara_anim);
				}
				return; // no tilt, joints or CreatureAnimation this frame
			}
		}
	}

	// K 0x10010162
	CreatureTilt(item, 0);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && !(GlobalCounter % 15)) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Spear Guardian %d at (%d,%d,%d) yrot %d anim %d state %d hp %d "
		        "swap %#x\n", (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->pos.y_rot, (int32_t)item->anim_number, (int32_t)item->current_anim_state,
		        (int32_t)item->hit_points, item->meshswap_meshbits);
	}
}

// ---------------------------------------------------------------------------
// The Sword Guardian (customize NPC types 0x188..0x18f, DLL name "Sword
// Guardian"), its statue (0x190..0x197, "Sword Guardian Statue") and the
// Sparkles (0x198..0x19f, "Sparkles"): the Spear Guardian's companion - a
// statue that comes to life one mesh at a time, fights with a sword, FLIES to
// a Lara it cannot reach on foot and leaves a trail of sparkles while it does,
// and turns back to stone and bursts when it dies. Ported in log 873. No
// installed script declares any of the three types and no installed level has
// the model. TR2's own sword guardian (TRX's decompilation, xian_knight.c) is
// the same creature state for state; the plugin adds the ground / flight LOT
// switch every frame, the "Lara in water is out of reach" rule, the level's
// damage words and sounds, and the mesh-swap scheme of the Spear Guardian.
//
// The statue (K 0x10011600, ABC 0x10011f70, Cleopatra 0x100161c0) is the
// Spear Guardian Statue's setup with the family 0x190 (declaration K
// 0x1001e898): a slot that only holds the stone meshes, scenery when placed;
// Cleopatra's also zeroes explodable_meshbits.
//
// The guardian's setup (K 0x10011800, ABC 0x10012170, Cleopatra 0x100163c0;
// the three are one routine) refuses the type without a word unless its
// customize category-1 record names a type of the STATUE family as its first
// "projectile" (K 0x1001ef28 = 0x1001e908 + 4 * type) AND a type of the
// SPARKLES family as its second (0x1001ef2a), and both types' setups gave them
// an object (`[type * 0x60 + 0x10020054]`). Then: registration mask4 0xc (a
// dead item's shadow), mask9 0x004 (the hit skip while all stone - no 0x008:
// it has no kill scene); shadow 128, its own initialise, CreatureCollision,
// the control, the DrawAnimatingItem thunk, hit points from the record else
// 80, radius 204, pivot 0, blood on a hit, intelligent, LOT on, a Y rotation
// on bones 6 (joint 0) and 16 (joint 1), the save bits of every creature PLUS
// save_mesh (K through 0x10005410 with EAX 1, ABC 0x100055d0, Cleopatra
// 0x10005710), and last the statue's mesh copy into the primary entries, as
// the Spear Guardian's (so meshswap_meshbits says which meshes are alive).
//
// The initialise (K 0x100115d0, identical in the three builds):
// InitialiseCreature, then status INACTIVE and really_active cleared - no
// animation of its own (the slot's first, TR2's START). As for the Spear
// Guardian the port does it on the level-load pass and the hide pass leaves
// the guardian alone: the statue stands in view until its trigger.
//
// Control (K 0x100110a0, ABC 0x10011990, Cleopatra 0x10015be0; the later two
// are one routine). CreatureActive; then
//   dead: meshswap_meshbits >>= 1 and state 12, every frame; once it is 0:
//         extra word 2 as a sound, ExplodingDeath2(item, -1, 0x100),
//         DisableBaddieAI, KillItem, status DEACTIVATED. No body.
//   alive: the GROUND LOT - step 256, drop -512, fly 0, zone BASIC -
//          CreatureAIInfo, and Lara is out of reach (enemy_zone |= 0x4000)
//          while her room is a water room or she is more than 256 below a
//          water surface (lara.water_surface_dist below -256, and not the
//          DLL's 0x7f00); in state 8 (FLY) with the zones still apart, the
//          FLYING LOT - step and drop 20 blocks, fly 32, zone FLYER - and
//          CreatureAIInfo and the water test again. GetCreatureMood /
//          CreatureMood (violent), CreatureTurn by maximum_turn, then by state:
//   1 STOP   turn 0, the head to the angle when ahead. Lara alive: biting
//            distance and within a block -> AIM1 (3) or AIM2 (5), even odds;
//            else the zones equal -> WALK (2), apart -> FLY (8). Lara dead ->
//            WAIT (7).
//   2 WALK   5 degrees, the head. Lara alive: biting within 2 blocks -> AIM3
//            (10); else the zones apart -> STOP. Lara dead -> STOP.
//   3 5 10   the aims: flags 0, the body to the angle when ahead; biting
//            within 1, 1, 2 blocks -> SLASH1 (4), SLASH2 (6), SLASH3 (11);
//            else STOP, STOP, WALK.
//   4 6 11   the slashes: the body; once per slash (flags 1), touch 0xc000:
//            Lara loses the damage, hit_status, CreatureEffect with
//            DoBloodSplat at {0, 37, 550, mesh 15}. No sound. The damage is
//            the slot record's word 1 for all three in the 2019 build; the
//            later builds read words 1, 2, 3 for states 4, 6, 11; -1 -> 300.
//   8 FLY    4 degrees, the head; the sparkle trail; once the LOT has no fly
//            left (the zones met on the ground LOT): x_rot 0 and STOP.
//   9 START  turn 0; every fourth frame one more mesh comes alive, as the
//            Spear Guardian's (the `poisoned` bit is cleared on the first).
//   7, 12    nothing.
// Tail, while its hit points are above 0: CreatureTilt(0), joints 0 (body)
// and 1 (head), CreatureAnimation.
//
// The sparkle trail (K 0x10010f20, ABC 0x10011810, Cleopatra 0x10015a60 - one
// routine but for the record strides; the open list called it the "attack
// helper" until log 873): CreateEffect in the guardian's room; the effect at
// the guardian's position plus GetRandomDraw() / 128 less 128, 256, 128 (x,
// y, z); its object the slot of the type the category-1 record names second
// (the Sparkles); fallspeed 30 (its life); frame_number that object's first
// mesh; counter the slot number; flag1 / flag2 the camera's pitch and yaw
// (Dragon Fire's camera facing). Then extra word 1 as a sound at the guardian,
// every frame of flight, whether or not an effect was free.
//
// The Sparkles' setup (K 0x1000ba50, ABC 0x1000bec0, Cleopatra 0x1000de70)
// is the projectile families': registration mask9 0x001 (DrawEffect faces
// the camera, NGTokyoSUDrawEffectFacesCamera) and the control; the 2019 and
// ABC builds also the draw thunk and the flag word. Its control (K
// 0x1000b1a0, ABC 0x1000b600, Cleopatra 0x1000d5c0 - the same) steps to the
// object's next mesh each frame (frame_number = first mesh + 2 * n, n
// wrapping at the mesh count; counter = n << 10 | the slot), counts the life
// down and kills the effect at 0, else turns it to the camera again.
#define TSSWORDG_STATE_STOP        1
#define TSSWORDG_STATE_WALK        2
#define TSSWORDG_STATE_AIM1        3
#define TSSWORDG_STATE_SLASH1      4
#define TSSWORDG_STATE_AIM2        5
#define TSSWORDG_STATE_SLASH2      6
#define TSSWORDG_STATE_WAIT        7
#define TSSWORDG_STATE_FLY         8
#define TSSWORDG_STATE_START       9
#define TSSWORDG_STATE_AIM3        10
#define TSSWORDG_STATE_SLASH3      11
#define TSSWORDG_STATE_DEATH       12
#define TSSWORDG_NEAR              0x100000 // squared: a block
#define TSSWORDG_FAR               0x400000 // 2 blocks
#define TSSWORDG_TURN_WALK         0x38e    // 5 degrees a frame
#define TSSWORDG_TURN_FLY          0x2d8    // 4 degrees a frame
#define TSSWORDG_TOUCH             0xc000   // meshes 14 and 15
#define TSSWORDG_RADIUS            204      // 0xcc
#define TSSWORDG_SHADOW            128
#define TSSWORDG_DEFAULT_HP        80       // 0x50 at K 0x1001193f
#define TSSWORDG_DEFAULT_DAMAGE    300      // 0x12c at K 0x100114d5
#define TSSWORDG_EXPLODE_FLAGS     0x100    // ExplodingDeath2's third argument: every mesh flies
#define TSSWORDG_WORD_HOVER        1        // extra word 1: the sound of every frame of flight
#define TSSWORDG_WORD_CRUMBLE      2        // extra word 2: the sound once it is all stone
#define TSSWORDG_LOT_STEP          0x100    // `mov [creature+0x1628], 0xfe000100`
#define TSSWORDG_LOT_DROP          (-0x200)
#define TSSWORDG_LOT_FLY_STEP      0x5000   // `mov [creature+0x1628], 0xb0005000`
#define TSSWORDG_LOT_FLY_DROP      (-0x5000)
#define TSSWORDG_LOT_FLY           0x20
#define TSSPARKLES_LIFE            30       // fallspeed, counted down by the Sparkles' control

// The DLL's BITE_INFO (K 0x1001b060, ABC 0x1001c060) - TR2's sword.
static BITE_INFO tokyosu_swordg_bite = { 0, 37, 550, 15 };

// The initialise (K 0x100115d0) after InitialiseCreature - see above.
static void NGTokyoSUSwordGuardianInitialise(ITEM_INFO *item) {
	// The DLL sets no animation: on the original the item keeps the one
	// InitialiseItem gave it just before (the slot's first, TR2's START). Here
	// the slot's own initialise ran in between and may have moved it - a stock
	// baddy's picks its pose by OCB (InitialiseBaddy) - so it is put back.
	const int32_t anim = objects[item->object_number].anim_index;
	if (anim >= 0 && anim < num_anims) { // memory safety only
		item->anim_number = (int16_t)anim;
		item->frame_number = anims[anim].frame_base;
		item->current_anim_state = anims[anim].current_anim_state;
		item->goal_anim_state = anims[anim].current_anim_state;
		item->required_anim_state = 0;
	}
	item->status = ITEM_INACTIVE;
	item->really_active = 0;
	// As for the Spear Guardian: the original's level load leaves this 0 (all
	// stone); here the slot's own initialise ran first and may have set it.
	item->meshswap_meshbits = 0;
}

// The sparkle trail, K 0x10010f20 - see above.
static void NGTokyoSUSwordGuardianSparkleTrail(ITEM_INFO *item) {
	const int32_t sound = NGTokyoSUSoundForSlot(item->object_number, TSSWORDG_WORD_HOVER);
	const int32_t slot = NGTokyoSUPartnerSlot(item->object_number, 1);
	const int16_t fx_number = slot >= 0 ? CreateEffect(item->room_number) : NO_ITEM; // the setup guarantees the slot
	if (fx_number != NO_ITEM) {
		FX_INFO *fx = &effects[fx_number];
		fx->pos.x_pos = item->pos.x_pos + (GetRandomDraw() >> 7) - 128; // `cdq / and edx, 7fh / sar 7`: >= 0
		fx->pos.y_pos = item->pos.y_pos + (GetRandomDraw() >> 7) - 256;
		fx->pos.z_pos = item->pos.z_pos + (GetRandomDraw() >> 7) - 128;
		fx->room_number = item->room_number;
		fx->object_number = (int16_t)slot;
		fx->fallspeed = TSSPARKLES_LIFE;
		fx->frame_number = objects[slot].mesh_index;
		fx->counter = (int16_t)slot;
		NGTokyoSUDragonFireFaceCamera(fx);
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_SPARKLES")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_SPARKLES: gc=%u fx %d born, slot %d at (%d,%d,%d) - guardian %d at "
			        "(%d,%d,%d), frame %d, flag1 %d flag2 %d\n", (uint32_t)GlobalCounter, (int32_t)fx_number, slot,
			        fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, (int32_t)(item - items), item->pos.x_pos,
			        item->pos.y_pos, item->pos.z_pos, (int32_t)fx->frame_number, (int32_t)fx->flag1, (int32_t)fx->flag2);
		}
	} else if (T4P_GETENV("T4P_DEBUG_TOKYOSU_SPARKLES")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_SPARKLES: gc=%u no free effect (slot %d)\n", (uint32_t)GlobalCounter, slot);
	}
	if (sound != -1) {
		SoundEffect(sound, &item->pos, SFX_DEFAULT);
	}
}

// The Sparkles' effect control, K 0x1000b1a0 - see above.
static void NGTokyoSUSparklesControl(int16_t fx_number) {
	FX_INFO *fx = &effects[fx_number];
	const OBJECT_INFO *obj = &objects[fx->object_number];
	int32_t n = (fx->frame_number - obj->mesh_index) / 2 + 1; // `cdq / sub eax, edx / sar eax, 1 / inc`
	if (n >= obj->nmeshes) {
		n = 0;
	}
	fx->frame_number = (int16_t)(obj->mesh_index + 2 * n);
	fx->counter = (int16_t)((n << 10) | fx->object_number);
	const bool gone = !--fx->fallspeed;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_SPARKLES")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_SPARKLES: gc=%u fx %d slot %d at (%d,%d,%d) room %d mesh %d of %d (frame %d) "
		        "counter %#x life %d%s\n", (uint32_t)GlobalCounter, (int32_t)fx_number, (int32_t)fx->object_number,
		        fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, (int32_t)fx->room_number, n, (int32_t)obj->nmeshes,
		        (int32_t)fx->frame_number, (uint32_t)(uint16_t)fx->counter, (int32_t)fx->fallspeed, gone ? " - killed" : "");
	}
	if (gone) {
		KillEffect(fx_number);
		return;
	}
	NGTokyoSUDragonFireFaceCamera(fx);
}

// K 0x100111e7 / 0x1001125f: Lara in a water room, or more than 256 below a
// water surface, is out of reach.
static void NGTokyoSUSwordGuardianWaterTest(AI_INFO *info) {
	if ((room[lara_item->room_number].flags & ROOM_UNDERWATER) ||
	    (lara.water_surface_dist != 0x7f00 && lara.water_surface_dist < -256)) {
		info->enemy_zone |= 0x4000;
	}
}

// The damage of the slash the item is in, and the record word it read (-1
// when the record has none): K 0x100114c9, ABC 0x10011e15 - see above.
static int16_t NGTokyoSUSwordGuardianDamage(const ITEM_INFO *item, int32_t *word_out) {
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_SWORD_GUARDIAN);
	int32_t w = 1;
	if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) {
		w = item->current_anim_state == TSSWORDG_STATE_SLASH1 ? 1 : item->current_anim_state == TSSWORDG_STATE_SLASH2 ? 2 : 3;
	}
	const int16_t word = decl ? decl->damage[w - 1] : -1;
	*word_out = word;
	return word != -1 ? word : TSSWORDG_DEFAULT_DAMAGE;
}

static void NGTokyoSUSwordGuardianControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	const bool lara_alive = lara_item->hit_points > 0; // K 0x100110f3

	if (item->hit_points <= 0) {
		// K 0x10011154: one mesh back to stone a frame, the highest first.
		item->meshswap_meshbits >>= 1;
		item->current_anim_state = TSSWORDG_STATE_DEATH;
		if (item->meshswap_meshbits)
			return;
		NGTokyoSURevealDropsForNPC(item_number); // port convention (log 851), as for the Spear Guardian
		NGTokyoSUPlaySlotSound(item->object_number, TSSWORDG_WORD_CRUMBLE, &item->pos);
		ExplodingDeath2(item_number, -1, TSSWORDG_EXPLODE_FLAGS);
		NGRemoveAllEffectsFromItem(item_number);
		DisableBaddieAI(item_number);
		KillItem(item_number);
		item->status = ITEM_DEACTIVATED;
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Sword Guardian %d all stone again - burst\n",
			        (uint32_t)GlobalCounter, item_number);
		}
		return;
	}

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	CREATURE_INFO *guardian = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0, torso = 0;
	guardian->enemy = lara_item; // port convention

	// K 0x100111be: the ground LOT, every frame.
	guardian->LOT.step = TSSWORDG_LOT_STEP;
	guardian->LOT.drop = TSSWORDG_LOT_DROP;
	guardian->LOT.fly = 0;
	guardian->LOT.zone = BASIC_ZONE;
	CreatureAIInfo(item, &info);
	NGTokyoSUSwordGuardianWaterTest(&info);
	const int16_t ground_zone = info.zone_number, ground_enemy_zone = info.enemy_zone;
	if (item->current_anim_state == TSSWORDG_STATE_FLY && info.zone_number != info.enemy_zone) {
		// K 0x10011229: still apart - the flying LOT, and look again.
		guardian->LOT.step = TSSWORDG_LOT_FLY_STEP;
		guardian->LOT.drop = TSSWORDG_LOT_FLY_DROP;
		guardian->LOT.fly = TSSWORDG_LOT_FLY;
		guardian->LOT.zone = FLYER_ZONE;
		CreatureAIInfo(item, &info);
		NGTokyoSUSwordGuardianWaterTest(&info);
	}
	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);
	const int16_t angle = CreatureTurn(item, guardian->maximum_turn);
	NGTokyoSUTraceAI("Sword Guardian", item_number, &info);

	const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
	const int16_t turn_in = guardian->maximum_turn, flags_in = guardian->flags;
	const uint32_t touch = (uint32_t)item->touch_bits, swap_in = item->meshswap_meshbits;
	const int16_t lara_hp_in = lara_item->hit_points;
	int32_t random = -1, word = -1, hits = 0, trail = 0;
	int16_t damage = 0;

	switch (state) {
		case TSSWORDG_STATE_STOP: // K 0x100112e2
			guardian->maximum_turn = 0;
			if (info.ahead)
				head = info.angle;
			if (!lara_alive) {
				item->goal_anim_state = TSSWORDG_STATE_WAIT;
			} else if (info.bite && info.distance < TSSWORDG_NEAR) {
				random = GetRandomControl();
				item->goal_anim_state = random < 0x4000 ? TSSWORDG_STATE_AIM1 : TSSWORDG_STATE_AIM2;
			} else {
				item->goal_anim_state = info.zone_number == info.enemy_zone ? TSSWORDG_STATE_WALK : TSSWORDG_STATE_FLY;
			}
			break;

		case TSSWORDG_STATE_WALK: // K 0x10011364
			guardian->maximum_turn = TSSWORDG_TURN_WALK;
			if (info.ahead)
				head = info.angle;
			if (!lara_alive) {
				item->goal_anim_state = TSSWORDG_STATE_STOP;
			} else if (info.bite && info.distance < TSSWORDG_FAR) {
				item->goal_anim_state = TSSWORDG_STATE_AIM3;
			} else if (info.zone_number != info.enemy_zone) {
				item->goal_anim_state = TSSWORDG_STATE_STOP;
			}
			break;

		case TSSWORDG_STATE_AIM1:   // K 0x100113c5
		case TSSWORDG_STATE_AIM2:   // K 0x100113fb
		case TSSWORDG_STATE_AIM3: { // K 0x10011429
			const int32_t reach = state == TSSWORDG_STATE_AIM3 ? TSSWORDG_FAR : TSSWORDG_NEAR;
			const int16_t strike = state == TSSWORDG_STATE_AIM1 ? TSSWORDG_STATE_SLASH1
			                       : state == TSSWORDG_STATE_AIM2 ? TSSWORDG_STATE_SLASH2 : TSSWORDG_STATE_SLASH3;
			guardian->flags = 0;
			if (info.ahead)
				torso = info.angle;
			if (info.bite && info.distance < reach) {
				item->goal_anim_state = strike;
			} else {
				item->goal_anim_state = state == TSSWORDG_STATE_AIM3 ? TSSWORDG_STATE_WALK : TSSWORDG_STATE_STOP;
			}
			break;
		}

		case TSSWORDG_STATE_FLY: // K 0x10011465
			guardian->maximum_turn = TSSWORDG_TURN_FLY;
			if (info.ahead)
				head = info.angle;
			NGTokyoSUSwordGuardianSparkleTrail(item);
			trail = 1;
			if (!guardian->LOT.fly) {
				item->pos.x_rot = 0; // `mov word ptr [esi+4Ch], 0`
				item->goal_anim_state = TSSWORDG_STATE_STOP;
			}
			break;

		case TSSWORDG_STATE_SLASH1:
		case TSSWORDG_STATE_SLASH2:
		case TSSWORDG_STATE_SLASH3: // K 0x100114a4
			if (info.ahead)
				torso = info.angle;
			if (!guardian->flags && (item->touch_bits & TSSWORDG_TOUCH)) {
				damage = NGTokyoSUSwordGuardianDamage(item, &word);
				lara_item->hit_points = (int16_t)(lara_item->hit_points - damage);
				lara_item->hit_status = 1;
				CreatureEffect(item, &tokyosu_swordg_bite, DoBloodSplat);
				guardian->flags = 1;
				hits = 1;
			}
			break;

		case TSSWORDG_STATE_START: // K 0x1001150f
			guardian->maximum_turn = 0;
			if (!guardian->flags) {
				if (!item->meshswap_meshbits)
					item->poisoned = 0; // `and [item+0x15ea], ~0x100`
				item->meshswap_meshbits = item->meshswap_meshbits * 2 + 1;
				guardian->flags = 3;
			} else {
				guardian->flags--;
			}
			break;

		default: // 7 (WAIT), 12 (death) and any other the model's graph gives
			break;
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Sword Guardian %d decides: build2019 %d state %d goal_in %d "
		        "mood %d lara_alive %d ahead %d bite %d distance %d angle %d ground_zones %d/%d zones %d/%d lot_fly %d "
		        "turn_in %d flags_in %d touch %#x swap %#x random %d word %d -> goal %d turn %d flags %d swap %#x hits %d "
		        "damage %d lara_hp %d -> %d head %d torso %d trail %d x_rot %d\n",
		        (uint32_t)GlobalCounter, item_number, NGTokyoSUPluginBuild() == TOKYOSU_BUILD_2019 ? 1 : 0, state,
		        goal_in, (int32_t)guardian->mood, lara_alive ? 1 : 0, (int32_t)info.ahead, (int32_t)info.bite,
		        info.distance, (int32_t)info.angle, (int32_t)ground_zone, (int32_t)ground_enemy_zone,
		        (int32_t)info.zone_number, (int32_t)info.enemy_zone, (int32_t)guardian->LOT.fly, turn_in, flags_in,
		        touch, swap_in, random, word, item->goal_anim_state, guardian->maximum_turn, guardian->flags,
		        item->meshswap_meshbits, hits, hits ? damage : 0, lara_hp_in, lara_item->hit_points, head, torso, trail,
		        (int32_t)item->pos.x_rot);
	}

	// K 0x1001154c
	CreatureTilt(item, 0);
	CreatureJoint(item, 0, torso);
	CreatureJoint(item, 1, head);
	CreatureAnimation(item_number, angle, 0);

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && !(GlobalCounter % 15)) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Sword Guardian %d at (%d,%d,%d) room %d yrot %d xrot %d anim %d state "
		        "%d hp %d swap %#x lot_fly %d zone %d\n", (uint32_t)GlobalCounter, item_number, item->pos.x_pos,
		        item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->pos.y_rot,
		        (int32_t)item->pos.x_rot, (int32_t)item->anim_number, (int32_t)item->current_anim_state,
		        (int32_t)item->hit_points, item->meshswap_meshbits, (int32_t)guardian->LOT.fly, (int32_t)guardian->LOT.zone);
	}
}

// ---------------------------------------------------------------------------
// The Lizard (customize NPC types 0x1c8..0x1cf, DLL name "Lizard") and its Gas
// (0x1d0..0x1d7, "Gas") - TR3's lizard man, LizManControl with its gas thrower,
// rebuilt on tomb4's creature helpers. Ported in log 874. CLEOPATRA'S BUILD
// ONLY: the 2019 and ABC builds have neither type (their record parsers drop a
// type from 0x1c8 up - `mov ecx, 0x1c8 / cmp ax, cx / jge`, K and ABC
// 0x10001dca) nor category 10. No installed script declares either type and no
// installed level has a lizard man model. TR3's own code (the tomb3
// decompilation, game/lizman.cpp) is the cross-check; the DLL is the authority.
//
// Setup (0x10009cd0, one loop over the family's eight records): a type is set
// up only when its category-1 record names a Gas-family type FIRST and that
// type has a record of its own (`cmp [0x10037bf4 + 0x60*gas], 0`) - otherwise
// it is skipped without a word and the slot keeps its own routines. Then:
// ObjectHelper masks mask4 0xd (the zone service 1, the dead shadow 4|8) and
// mask9 0x100 (the CreatureVault hook - Cleopatra's ObjectHelper,
// NGTokyoSUVaultService); shadow 128, InitialiseCreature, CreatureCollision, the
// control, the DrawAnimatingItem thunk (0x10017550); hit points from the record
// (`cmp ax, -1`) else 36; radius 204, pivot 0; blood on a hit; Z rotation on
// bones 1 and 9 (`[bones + 0x10]`, `+ 0x90`: TR3's setup puts the same 0x10 on
// the same two bones, and TR3 and tomb4 read the bit alike - joint 1, the neck,
// is bone 9's); the flag word of every creature. Zone service (0x10017309): the
// yeti's and the Goon Stick's entry - four clicks up or down, HUMAN_ZONE. The
// vault service answers yes to the four-click drop and the three climbs
// (0x10017690, NGTokyoSUVaultAnswer since log 861).
//
// The Gas (setup 0x1000df60): ObjectHelper masks 0 / 0 and the shared
// projectile control 0x1000d670 - nothing else, so its look is whatever the
// slot's model is. Its branches there: at the head, before it moves, its life
// (fallspeed, 20 from the thrower) counts down and ends it at 0 (0x1000d6a9); in
// flight, within 350 of Lara, it poisons her by the Gas record's word 1, else
// 4, every frame - and flies on (0x1000da3d); at the floor or the ceiling it is
// gone, without a sound (0x1000dbc4).
//
// The poison (0x10017700): v = word * 16 + lara.poisoned, kept in 0..0x7fff,
// into lara.poisoned AND lara.dpoisoned, and into the plugin's own copy of both
// (0x10036bdb / 0x10036bdd). A CB_LARA_CONTROL / CBT_FIRST callback (0x10002400,
// registered at 0x10002706 - the two earlier builds register none) runs the
// exe's poison tick (exe 0x448FD9: while poisoned and no cutscene, above 0x1000
// -> 0x1000, else dpoisoned++) on the copy; when Lara's two words are what the
// copy predicts - nothing else has touched them - it puts lara.dpoisoned back to
// lara.poisoned, so a gas poison does NOT GROW the way a scorpion's does (the
// tick raises dpoisoned and the draw eases poisoned toward it). Otherwise it
// drops the copy and the engine's own rules take over. The copy is cleared by
// the plugin's level-load callback (0x100014e0) and goes with its savegame data
// (reader 0x10001392, sub-block 2) - TRNG's chunk 0x8046 since log 1107. The
// tick's "no cutscene" word is exe 0x4BFB54 (the listing's TestFlyByInCorso),
// which also gates Lara's control: our GLOBAL_playing_cutseq.
//
// Control (0x100094c0) - LizManControl but for the list after it. CreatureActive;
// the record's words 1 and 2. Dead: once, animation 26, state 11. Alive:
// CreatureAIInfo, GetCreatureMood and CreatureMood (violent), CreatureTurn by
// maximum_turn, then by state - and in every state the neck to info.angle while
// Lara is ahead ("poison" below is lara.poisoned < 0x1000):
//   1  STOP   flags 0, turn 0. ESCAPE -> 10; BORED -> required, else random
//             < 0x4000 -> 2, else 5; bite and < 768 -> 6; Targetable, bite,
//             < 2304, poison -> 7; else 10
//   2  WALK   turn 0 in animations 23 and 31, else 10 degrees. ESCAPE -> 10;
//             BORED: random < 0x100 -> 1, required 5; bite: < 768 -> 1, < 1536
//             -> 4; Targetable, < 2304, poison -> 1; farther than 2048 -> 10
//   3  PUNCH2 latch not 2 and touch 0xc00: word 1 else 100, blood, latch 2
//   4  AIM2   turn 10 degrees, flags 0. bite and < 1536 -> 3, else 2
//   5  WAIT   turn 0. not BORED -> 1; random < 0x100 -> 1, required 2
//   6  AIM1   turn 10 degrees, flags 0. ahead and < 768 -> 8, else 1
//   7  AIM0   turn 0; y_rot by the angle, 4 degrees at most; flags 0. bite,
//             < 2304, poison -> 9, else 1
//   8  PUNCH1 latch 0 and touch 0x20: word 2 else 120, blood, latch 1. < 1536
//             -> 3
//   9  PUNCH0 y_rot by the angle, 4 degrees at most. On frames 7..28 of the
//             animation: flags += 2 while below 24, then a gas thrower at
//             speed flags (from 24 on, 8 + a random 0..15); past frame 28 flags 0
//   10 RUN    turn 4 degrees, tilt half the turn. not ESCAPE: BORED -> 2; bite
//             and < 768 -> 1; Targetable, < 2304, poison -> 1; ahead and < 2048
//             -> 2
// Then CreatureTilt and CreatureJoint(1, neck) - for the dying one too. From
// state 11 on CreatureAnimation; below it CreatureVault(item, angle, 2, 0x104):
// -4 -> animation 30 state 15, 2 -> 28 / 13, 3 -> 29 / 14, 4 -> 27 / 12, each
// with turn 0. The same states, animations and climbs as the Goon Stick's
// (TR2's worker, log 861): TR3 built its lizard man on it.
// The DLL's own, against TR3: no ATTACK mood forced while Lara is in a box with
// the 0x8000 bit, nor that box as a second way past the poison test; the gas
// range 2304, not 2560; STOP's gas test also asks for bite; AIM0 clears flags;
// no CreatureJoint(0, 0) (nothing else moves joint 0); no CreatureDie at frame
// 50 of the death (TR3's, for the lizards of its boss fight only); the damage
// and the poison from the records; the gas's life in fallspeed, not counter,
// and no flag1.
//
// The gas thrower (0x100091f0) - TR3's TriggerLizmanGasThrower: an effect at the
// gas bite (mesh 9, 0 / -64 / 56), aimed along the line to (0, -512, 224) on the
// same mesh, speed * 4, the Gas type's slot as its object, life 20; one puff
// attached to it, two loose ones (random speed 32 .. speed * 4 + 31) and one at
// speed * 2. A puff (0x10008f90) - TR3's TriggerLizmanGas on tomb4's spark:
// green, additive (TransType 2), 12..13 frames moving (20..23 still), sprite =
// the Gas's category-10 record - with none, no puff at all.
#define TSLIZARD_STATE_STOP        1
#define TSLIZARD_STATE_WALK        2
#define TSLIZARD_STATE_PUNCH2      3        // the bite, word 1
#define TSLIZARD_STATE_AIM2        4
#define TSLIZARD_STATE_WAIT        5
#define TSLIZARD_STATE_AIM1        6
#define TSLIZARD_STATE_AIM0        7        // aims the gas
#define TSLIZARD_STATE_PUNCH1      8        // the swipe, word 2
#define TSLIZARD_STATE_PUNCH0      9        // breathes the gas
#define TSLIZARD_STATE_RUN         10
#define TSLIZARD_STATE_DEATH       11
#define TSLIZARD_STATE_CLIMB3      12       // four clicks up
#define TSLIZARD_STATE_CLIMB1      13       // two
#define TSLIZARD_STATE_CLIMB2      14       // three
#define TSLIZARD_STATE_FALL3       15       // four down
#define TSLIZARD_DEATH_ANIM_REL    26
#define TSLIZARD_CLIMB3_ANIM_REL   27
#define TSLIZARD_CLIMB1_ANIM_REL   28
#define TSLIZARD_CLIMB2_ANIM_REL   29
#define TSLIZARD_FALL3_ANIM_REL    30
#define TSLIZARD_WALK_STILL_A      23       // the walk does not turn in these two animations
#define TSLIZARD_WALK_STILL_B      31
#define TSLIZARD_NEAR              0x90000  // 768 squared
#define TSLIZARD_MID               0x240000 // 1536
#define TSLIZARD_FAR               0x400000 // 2048
#define TSLIZARD_GAS_RANGE         0x510000 // 2304 (TR3: 0x640000)
#define TSLIZARD_POISON_LIMIT      0x1000   // `and dx, 0xfff0 / cmp dx, 0x1000 / jge`
#define TSLIZARD_TURN              0x71c    // 10 degrees
#define TSLIZARD_TURN_RUN          0x2d8    // 4 degrees - also the gas aim's own turn
#define TSLIZARD_WANDER_CHANCE     0x4000
#define TSLIZARD_IDLE_CHANCE       0x100
#define TSLIZARD_TOUCH_BITE        0xc00
#define TSLIZARD_TOUCH_SWIPE       0x20
#define TSLIZARD_DAMAGE_BITE       100      // word 1
#define TSLIZARD_DAMAGE_SWIPE      120      // word 2
#define TSLIZARD_GAS_FIRST_FRAME   7
#define TSLIZARD_GAS_LAST_FRAME    28
#define TSLIZARD_GAS_RAMP          24
#define TSLIZARD_VAULT             2
#define TSLIZARD_VAULT_SHIFT       0x104
#define TSLIZARD_DEFAULT_HP        36
#define TSLIZARD_RADIUS            204
#define TSLIZARD_SHADOW            128
#define TSLIZARD_BONE_A            1
#define TSLIZARD_BONE_B            9
// (TSGAS_*, the poison and its callback sit before the projectile control, which reads them.)

// Cleopatra 0x10020130 / 0x10020140 / 0x10020150 - TR3's lizman_bite_hit,
// lizman_swipe_hit and lizman_gas.
static BITE_INFO tokyosu_lizard_bite = { 0, -120, 120, 10 };
static BITE_INFO tokyosu_lizard_swipe = { 0, 0, 0, 5 };
static BITE_INFO tokyosu_lizard_gas = { 0, -64, 56, 9 };

// 0x10008f90 - one gas puff. `gas_type` is the type of the effect's slot (the
// DLL reads it back through a global the thrower sets, 0x10043f34).
static void NGTokyoSULizardGasPuff(int32_t gas_type, int32_t x, int32_t y, int32_t z, int32_t xv, int32_t yv,
                                   int32_t zv, int32_t fx_obj) {
	const int32_t sprite_slot = NGTokyoSUSpriteWordForType(gas_type, 0);
	const int32_t sprite_index = NGTokyoSUSpriteWordForType(gas_type, 1);
	if ((uint16_t)(sprite_slot - 1) > 0x206 || (int16_t)sprite_index < 0 || sprite_slot >= NUMBER_OBJECTS) {
		return; // no category-10 record: no puff (the last test is memory safety only)
	}
	SPARKS *sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = (uint8_t)((GetRandomControl() & 0x3f) + 128);
	sptr->sB = 32;
	sptr->dR = 0;
	sptr->dG = (uint8_t)((GetRandomControl() & 0xf) + 32);
	sptr->dB = 0;
	const bool moving = xv || yv || zv;
	if (moving) {
		sptr->ColFadeSpeed = 6;
		sptr->FadeToBlack = 2;
		sptr->Life = (uint8_t)((GetRandomControl() & 1) + 12);
	} else {
		sptr->ColFadeSpeed = 8;
		sptr->FadeToBlack = 16;
		sptr->Life = (uint8_t)((GetRandomControl() & 3) + 20);
	}
	sptr->sLife = sptr->Life;
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Dynamic = -1;
	sptr->x = (GetRandomControl() & 0x1f) + x - 16;
	sptr->y = y;
	sptr->z = (GetRandomControl() & 0x1f) + z - 16;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0xf) + xv - 16);
	sptr->Yvel = (int16_t)yv;
	sptr->Zvel = (int16_t)((GetRandomControl() & 0xf) + zv - 16);
	sptr->Friction = 0;
	if (GetRandomControl() & 1) {
		sptr->Flags = fx_obj < 0 ? (SF_ROTATE | SF_DEF | SF_SCALE) : (SF_FX | SF_ROTATE | SF_DEF | SF_SCALE);
		sptr->RotAng = (int16_t)(GetRandomControl() & 0xfff);
		if (GetRandomControl() & 1) {
			sptr->RotAdd = (int8_t)(-16 - (GetRandomControl() & 0xf));
		} else {
			sptr->RotAdd = (int8_t)((GetRandomControl() & 0xf) + 16);
		}
	} else {
		sptr->Flags = fx_obj < 0 ? (SF_DEF | SF_SCALE) : (SF_FX | SF_DEF | SF_SCALE);
	}
	sptr->FxObj = (uint8_t)fx_obj;
	sptr->Gravity = 0;
	sptr->MaxYvel = 0;
	sptr->Def = (uint8_t)((uint8_t)objects[sprite_slot].mesh_index + (uint8_t)sprite_index);
	const int32_t size = (GetRandomControl() & 0x1f) + 48;
	if (moving) {
		sptr->Size = sptr->sSize = (uint8_t)(size >> 5);
		sptr->dSize = (uint8_t)(size >> 1);
		sptr->Scalar = fx_obj == -2 ? 2 : 3;
	} else {
		sptr->Scalar = 4;
		sptr->Size = sptr->sSize = (uint8_t)(size >> 4);
		sptr->dSize = (uint8_t)(size >> 1);
	}
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u gas puff fx %d at (%d,%d,%d) vel (%d,%d,%d) life %d size %d->%d "
		        "scalar %d flags %#x sprite %d\n", (uint32_t)GlobalCounter, fx_obj, sptr->x, sptr->y, sptr->z,
		        (int32_t)sptr->Xvel, (int32_t)sptr->Yvel, (int32_t)sptr->Zvel, (int32_t)sptr->Life,
		        (int32_t)sptr->sSize, (int32_t)sptr->dSize, (int32_t)sptr->Scalar, (uint32_t)(uint16_t)sptr->Flags,
		        (int32_t)sptr->Def);
	}
}

// 0x100091f0 - one gas effect and its four puffs. The DLL creates the effect
// first and resolves the object after; the setup guarantees the object, and a
// slot that is gone after all is left with no effect here instead of one of
// object -1 (memory safety only). frame_number keeps what the effect slot held,
// as on the original (DrawEffect reads it only for a slot without meshes).
static int16_t NGTokyoSULizardGasThrower(ITEM_INFO *item, int16_t speed) {
	const int16_t fx_number = CreateEffect(item->room_number);
	if (fx_number == NO_ITEM) {
		return NO_ITEM;
	}
	const int32_t gas_slot = NGTokyoSUPartnerSlot(item->object_number, 0);
	const NGTokyoSUSlotDecl *gas = gas_slot >= 0 ? NGTokyoSUFindDecl(gas_slot, TOKYOSU_NPC_TYPE_GAS) : NULL;
	if (!gas) {
		KillEffect(fx_number);
		return NO_ITEM;
	}
	FX_INFO *fx = &effects[fx_number];
	PHD_VECTOR pos = { tokyosu_lizard_gas.x, tokyosu_lizard_gas.y, tokyosu_lizard_gas.z };
	GetJointAbsPosition(item, &pos, tokyosu_lizard_gas.mesh_num);
	PHD_VECTOR pos1 = { tokyosu_lizard_gas.x, tokyosu_lizard_gas.y * 8, tokyosu_lizard_gas.z * 4 };
	GetJointAbsPosition(item, &pos1, tokyosu_lizard_gas.mesh_num);
	int16_t angles[2];
	phd_GetVectorAngles(pos1.x - pos.x, pos1.y - pos.y, pos1.z - pos.z, angles);
	fx->pos.x_pos = pos.x;
	fx->pos.y_pos = pos.y;
	fx->pos.z_pos = pos.z;
	fx->room_number = item->room_number;
	fx->pos.x_rot = angles[1];
	fx->pos.z_rot = 0;
	fx->pos.y_rot = angles[0];
	fx->speed = (int16_t)(speed * 4);
	fx->object_number = (int16_t)gas_slot;
	fx->fallspeed = TSGAS_LIFE;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u gas %d thrown: slot %d at (%d,%d,%d) room %d rot %d %d speed %d "
		        "life %d\n", (uint32_t)GlobalCounter, (int32_t)fx_number, gas_slot, pos.x, pos.y, pos.z,
		        (int32_t)fx->room_number, (int32_t)fx->pos.x_rot, (int32_t)fx->pos.y_rot, (int32_t)fx->speed,
		        (int32_t)fx->fallspeed);
	}
	NGTokyoSULizardGasPuff(gas->npc_type, 0, 0, 0, 0, 0, 0, fx_number);
	const int32_t spread = speed * 4; // never 0: speed is 2..24 (the control's flags) or 8..23
	for (int32_t lp = 0; lp < 2; lp++) {
		const int32_t s = (spread > 0 ? GetRandomControl() % spread : 0) + 32;
		const int32_t r = (s * phd_cos(fx->pos.x_rot)) >> W2V_SHIFT;
		const int32_t xv = (r * phd_sin(fx->pos.y_rot)) >> W2V_SHIFT;
		const int32_t yv = -((s * phd_sin(fx->pos.x_rot)) >> W2V_SHIFT);
		const int32_t zv = (r * phd_cos(fx->pos.y_rot)) >> W2V_SHIFT;
		NGTokyoSULizardGasPuff(gas->npc_type, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, xv * 32, yv * 32, zv * 32, -1);
	}
	const int32_t r = ((speed * 2) * phd_cos(fx->pos.x_rot)) >> W2V_SHIFT;
	const int32_t xv = (r * phd_sin(fx->pos.y_rot)) >> W2V_SHIFT;
	const int32_t yv = -(((speed * 2) * phd_sin(fx->pos.x_rot)) >> W2V_SHIFT);
	const int32_t zv = (r * phd_cos(fx->pos.y_rot)) >> W2V_SHIFT;
	NGTokyoSULizardGasPuff(gas->npc_type, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, xv * 32, yv * 32, zv * 32, -2);
	return fx_number;
}

// The Lizard's turn toward Lara in AIM0 and PUNCH0 (0x10009904, 0x100099eb).
static void NGTokyoSULizardTurnToLara(ITEM_INFO *item, int16_t angle) {
	if (abs(angle) < TSLIZARD_TURN_RUN) {
		item->pos.y_rot += angle;
	} else if (angle < 0) {
		item->pos.y_rot -= TSLIZARD_TURN_RUN;
	} else {
		item->pos.y_rot += TSLIZARD_TURN_RUN;
	}
}

// One punch of the Lizard (0x100097e4 / 0x10009977): Lara's hit points,
// hit_status, the blood - in that order.
static void NGTokyoSULizardPunch(ITEM_INFO *item, BITE_INFO *bite, int16_t damage) {
	lara_item->hit_points -= damage;
	lara_item->hit_status = 1;
	CreatureEffect(item, bite, DoBloodSplat);
}

// The Lizard's control (log 874) - see the section's comment.
static void NGTokyoSULizardControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_LIZARD);
	const int16_t word1 = decl ? decl->damage[0] : -1;
	const int16_t word2 = decl ? decl->damage[1] : -1;

	CREATURE_INFO *lizard = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, tilt = 0, neck = 0;

	if (item->hit_points <= 0) {
		// 0x10009571
		const int32_t anim = objects[item->object_number].anim_index + TSLIZARD_DEATH_ANIM_REL;
		if (item->current_anim_state != TSLIZARD_STATE_DEATH && anim < num_anims) { // the DLL does not test the number
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = TSLIZARD_STATE_DEATH;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Lizard %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, anim, TSLIZARD_DEATH_ANIM_REL);
			}
		}
	} else {
		// 0x100095b1
		lizard->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, lizard->maximum_turn);

		const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
		const int16_t required_in = item->required_anim_state;
		const int16_t turn_in = lizard->maximum_turn, flags_in = lizard->flags;
		const int16_t yrot_in = item->pos.y_rot, lara_hp_in = lara_item->hit_points;
		const int16_t poisoned = lara.poisoned;
		const int32_t anim_rel = item->anim_number - objects[item->object_number].anim_index;
		const int32_t frame_rel = item->frame_number - anims[item->anim_number].frame_base;
		const uint32_t touch = (uint32_t)item->touch_bits;
		const bool poison_low = (int16_t)(lara.poisoned & 0xfff0) < TSLIZARD_POISON_LIMIT;
		int32_t random = -1, targetable = -1, hits = 0, thrown = -1;
		int16_t damage = 0;

		if (state >= TSLIZARD_STATE_STOP && state <= TSLIZARD_STATE_RUN && info.ahead) // each of the ten cases, first
			neck = info.angle;

		switch (state) {
			case TSLIZARD_STATE_STOP: // 0x10009604
				lizard->flags = 0;
				lizard->maximum_turn = 0;
				if (lizard->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSLIZARD_STATE_RUN;
				} else if (lizard->mood == BORED_MOOD) {
					if (item->required_anim_state) {
						item->goal_anim_state = item->required_anim_state;
					} else {
						random = GetRandomControl();
						item->goal_anim_state = random < TSLIZARD_WANDER_CHANCE ? TSLIZARD_STATE_WALK : TSLIZARD_STATE_WAIT;
					}
				} else if (info.bite && info.distance < TSLIZARD_NEAR) {
					item->goal_anim_state = TSLIZARD_STATE_AIM1;
				} else if ((targetable = Targetable(item, &info) ? 1 : 0) && info.bite &&
				           info.distance < TSLIZARD_GAS_RANGE && poison_low) {
					item->goal_anim_state = TSLIZARD_STATE_AIM0;
				} else {
					item->goal_anim_state = TSLIZARD_STATE_RUN;
				}
				break;

			case TSLIZARD_STATE_WALK: // 0x100096c5
				lizard->maximum_turn = (anim_rel == TSLIZARD_WALK_STILL_A || anim_rel == TSLIZARD_WALK_STILL_B) ? 0
				                       : TSLIZARD_TURN;
				if (lizard->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSLIZARD_STATE_RUN;
				} else if (lizard->mood == BORED_MOOD) {
					random = GetRandomControl();
					if (random < TSLIZARD_IDLE_CHANCE) {
						item->goal_anim_state = TSLIZARD_STATE_STOP; // one dword write: goal 1, required 5
						item->required_anim_state = TSLIZARD_STATE_WAIT;
					}
				} else if (info.bite && info.distance < TSLIZARD_NEAR) {
					item->goal_anim_state = TSLIZARD_STATE_STOP;
				} else if (info.bite && info.distance < TSLIZARD_MID) {
					item->goal_anim_state = TSLIZARD_STATE_AIM2;
				} else if ((targetable = Targetable(item, &info) ? 1 : 0) && info.distance < TSLIZARD_GAS_RANGE &&
				           poison_low) {
					item->goal_anim_state = TSLIZARD_STATE_STOP;
				} else if (info.distance > TSLIZARD_FAR) {
					item->goal_anim_state = TSLIZARD_STATE_RUN;
				}
				break;

			case TSLIZARD_STATE_PUNCH2: // 0x100097bf
				if (lizard->flags != 2 && (item->touch_bits & TSLIZARD_TOUCH_BITE)) {
					damage = word1 != -1 ? word1 : TSLIZARD_DAMAGE_BITE;
					NGTokyoSULizardPunch(item, &tokyosu_lizard_bite, damage);
					lizard->flags = 2;
					hits = 1;
				}
				break;

			case TSLIZARD_STATE_AIM2: // 0x1000982d
				lizard->maximum_turn = TSLIZARD_TURN; // one dword write with the flags
				lizard->flags = 0;
				item->goal_anim_state = (info.bite && info.distance < TSLIZARD_MID) ? TSLIZARD_STATE_PUNCH2
				                                                                    : TSLIZARD_STATE_WALK;
				break;

			case TSLIZARD_STATE_WAIT: // 0x10009866
				lizard->maximum_turn = 0;
				if (lizard->mood != BORED_MOOD) {
					item->goal_anim_state = TSLIZARD_STATE_STOP;
				} else {
					random = GetRandomControl();
					if (random < TSLIZARD_IDLE_CHANCE) {
						item->goal_anim_state = TSLIZARD_STATE_STOP; // one dword write: goal 1, required 2
						item->required_anim_state = TSLIZARD_STATE_WALK;
					}
				}
				break;

			case TSLIZARD_STATE_AIM1: // 0x100098aa
				lizard->maximum_turn = TSLIZARD_TURN; // one dword write with the flags
				lizard->flags = 0;
				item->goal_anim_state = (info.ahead && info.distance < TSLIZARD_NEAR) ? TSLIZARD_STATE_PUNCH1
				                                                                      : TSLIZARD_STATE_STOP;
				break;

			case TSLIZARD_STATE_AIM0: // 0x100098e5
				lizard->maximum_turn = 0;
				NGTokyoSULizardTurnToLara(item, info.angle);
				lizard->flags = 0;
				item->goal_anim_state = (info.bite && info.distance < TSLIZARD_GAS_RANGE && poison_low)
				                        ? TSLIZARD_STATE_PUNCH0 : TSLIZARD_STATE_STOP;
				break;

			case TSLIZARD_STATE_PUNCH1: // 0x1000995d
				if (!lizard->flags && (item->touch_bits & TSLIZARD_TOUCH_SWIPE)) {
					damage = word2 != -1 ? word2 : TSLIZARD_DAMAGE_SWIPE;
					NGTokyoSULizardPunch(item, &tokyosu_lizard_swipe, damage);
					lizard->flags = 1;
					hits = 1;
				}
				if (info.distance < TSLIZARD_MID) {
					item->goal_anim_state = TSLIZARD_STATE_PUNCH2;
				}
				break;

			case TSLIZARD_STATE_PUNCH0: { // 0x100099d3
				NGTokyoSULizardTurnToLara(item, info.angle);
				if (frame_rel >= TSLIZARD_GAS_FIRST_FRAME && frame_rel <= TSLIZARD_GAS_LAST_FRAME) {
					if (lizard->flags < TSLIZARD_GAS_RAMP) {
						lizard->flags += 2;
					}
					int16_t speed;
					if (lizard->flags < TSLIZARD_GAS_RAMP) {
						speed = lizard->flags;
					} else {
						random = GetRandomControl();
						speed = (int16_t)((random & 0xf) + 8);
					}
					thrown = speed;
					NGTokyoSULizardGasThrower(item, speed);
				}
				if (frame_rel > TSLIZARD_GAS_LAST_FRAME) {
					lizard->flags = 0;
				}
				break;
			}

			case TSLIZARD_STATE_RUN: // 0x10009a90
				tilt = (int16_t)(angle / 2); // `cdq / sub / sar 1` - toward zero
				lizard->maximum_turn = TSLIZARD_TURN_RUN;
				if (lizard->mood == ESCAPE_MOOD) {
					break;
				}
				if (lizard->mood == BORED_MOOD) {
					item->goal_anim_state = TSLIZARD_STATE_WALK;
				} else if (info.bite && info.distance < TSLIZARD_NEAR) {
					item->goal_anim_state = TSLIZARD_STATE_STOP;
				} else if ((targetable = Targetable(item, &info) ? 1 : 0) && info.distance < TSLIZARD_GAS_RANGE &&
				           poison_low) {
					item->goal_anim_state = TSLIZARD_STATE_STOP;
				} else if (info.ahead && info.distance < TSLIZARD_FAR) {
					item->goal_anim_state = TSLIZARD_STATE_WALK;
				}
				break;

			default: // 11..15 and any other the model's graph gives
				break;
		}

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Lizard %d decides: state %d goal_in %d required_in %d mood %d "
			        "ahead %d bite %d distance %d angle %d turn_in %d flags_in %d anim_rel %d frame_rel %d touch %#x "
			        "poisoned %d targetable %d random %d yrot_in %d turned %d word1 %d word2 %d -> goal %d required %d "
			        "turn %d flags %d neck %d tilt %d yrot %d hits %d damage %d lara_hp %d -> %d gas %d\n",
			        (uint32_t)GlobalCounter, item_number, state, goal_in, required_in, (int32_t)lizard->mood,
			        (int32_t)info.ahead, (int32_t)info.bite, info.distance, (int32_t)info.angle, turn_in, flags_in,
			        anim_rel, frame_rel, touch, (int32_t)poisoned, targetable, random, (int32_t)yrot_in, (int32_t)angle,
			        word1, word2,
			        item->goal_anim_state, item->required_anim_state, lizard->maximum_turn, lizard->flags, neck, tilt,
			        (int32_t)item->pos.y_rot, hits, hits ? damage : 0, lara_hp_in, lara_item->hit_points, thrown);
		}
	}

	// 0x10009b35 - for the dying creature too.
	CreatureTilt(item, tilt);
	CreatureJoint(item, 1, neck);

	if (item->current_anim_state >= TSLIZARD_STATE_DEATH) {
		CreatureAnimation(item_number, angle, 0);
	} else {
		int32_t climb_anim = -1, climb_state = 0;
		const int32_t vault = CreatureVault(item_number, angle, TSLIZARD_VAULT, TSLIZARD_VAULT_SHIFT);
		switch (vault) {
			case -4: climb_anim = TSLIZARD_FALL3_ANIM_REL;  climb_state = TSLIZARD_STATE_FALL3;  break;
			case 2:  climb_anim = TSLIZARD_CLIMB1_ANIM_REL; climb_state = TSLIZARD_STATE_CLIMB1; break;
			case 3:  climb_anim = TSLIZARD_CLIMB2_ANIM_REL; climb_state = TSLIZARD_STATE_CLIMB2; break;
			case 4:  climb_anim = TSLIZARD_CLIMB3_ANIM_REL; climb_state = TSLIZARD_STATE_CLIMB3; break;
			default: break; // CreatureVault has animated the creature
		}
		const int32_t anim = objects[item->object_number].anim_index + climb_anim;
		if (climb_anim >= 0 && anim < num_anims) { // the DLL does not test the number
			if (item->data) {
				((CREATURE_INFO*)item->data)->maximum_turn = 0;
			}
			item->anim_number = (int16_t)anim;
			item->frame_number = anims[anim].frame_base;
			item->current_anim_state = (int16_t)climb_state;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u Lizard %d vault %d: animation rel %d, state %d at (%d,%d,%d)\n",
				        (uint32_t)GlobalCounter, item_number, vault, climb_anim, climb_state, item->pos.x_pos,
				        item->pos.y_pos, item->pos.z_pos);
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Lizard %d gc=%u state %d goal %d anim rel %d hp %d lara_hp %d poisoned %d/%d "
		        "at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)item->hit_points, (int32_t)lara_item->hit_points, (int32_t)lara.poisoned,
		        (int32_t)lara.dpoisoned, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// TokyoSU's Swat (type 0x1d8, log 875) and the guard control it shares with
// the Swat Plus 0x1e0, the Blue Guard 0x1e8, the Mafia 0x1f0 and the Scientist
// 0x1f8 - Cleopatra's build only (139264 bytes; the 2019 and ABC builds drop a
// type from 0x1c8 up). TR5's guard: GuardControl / InitialiseGuard, with
// TombEngine's tr5_guard.cpp as the cross-check and the DLL the authority.
// The Swat, since log 876 the Swat Plus, since 877 the Blue Guard, since 878
// the Mafia and since 879 the Scientist are set up (the Swat Plus's setup 0x100130f0 and the Mafia's
// 0x10013410 are the Swat's but for the type, its name and its record, and no
// code of the DLL tests 0x1e0 or 0x1f0 - TR5's Swat Plus breathing in a gas
// room is not in it, nor anything of TR5's mafia; the Blue Guard's 0x10012ab0 is the
// Swat's too but for mask4 0xd, mask9 0x1e2 and bite_offset 18, and the DLL
// tests 0x1e8 in two places only - state 4 of this control, 0x100120c6, and
// the climb answer 0x100176dd; the Scientist's 0x10013730 is the Swat's but
// for mask9 0xe0 and no bite_offset write); 0x1e8 and 0x1f8 are the only two
// families the control tests (`[ebp - 0x78]`; "three" said this file until
// log 878).
//
// What the Scientist's eight tests do (log 879, all ported with the control in
// 875 and first run in 879): it flees when hurt below its slot's hit points,
// else is bored while Lara is its enemy (0x10011bda, between GetCreatureMood
// and CreatureMood); it never alerts the other guards (0x10011c7c); in the
// idle it surrenders (39) while Lara targets it (0x10011dad), never turns
// about to face her (0x10011e1f) and never aims (0x10011e6a); walking and
// running it never aims (0x10012128 / 0x10012209); at a computer it stands
// up while Lara targets it (0x1001247e). The surrender state itself (39 ->
// 1 when Lara stops targeting it and a one-in-64 roll comes up; OCB 9 goes
// back to the computer) has no type test. Nothing else stops it firing in the
// DLL: the rope start (OCB 5) lands into the aim (14 -> 4, no type test - and
// TR5's own the same: TombEngine's GuardControl, read in log
// 875, goes ROPE_DOWN -> AIM -> RAPID_FIRE with no Scientist test; "could not
// fetch" said this comment in 879, wrongly), and the aim
// goes to the burst for every type but the Blue Guard, so a Scientist let
// down a rope fires - from the gun-flash entry its slot's bite_offset happens
// to hold, which the Scientist's setup never writes. **Since log 880 the port
// does not follow that (the port's ruling: a scientist on a rope
// should not shoot): in the aim the Scientist goes to the idle (4 -> 1, the
// change every guard graph has for "not Targetable"), so it still lands the
// way the rope's animations lead and then stands down; the rope state itself
// is the DLL's.** The fire states keep no Scientist test - nothing else leads
// a Scientist into the aim.
//
// What the Blue Guard's two masks add (log 877): its zone entry (0x1001733e,
// shared with Mafia 2) is four clicks up and down, HUMAN_ZONE and LOT can_jump
// - so the route finder may take it across a box overlap marked as a jump,
// which the Swat's default LOT refuses; and CreatureVault's answer is yes to
// the drops of four, three and two clicks and the climbs of two, three and
// four, which this control turns into states 23..25 / 20..22 below. The
// jump itself (the floor probe, rel 41 / 50) is in every type's control alike.
//
// Setup (0x10012dd0, the eight variants): registration mask4 0xc, mask9 0xe2
// (the gun flash, the laser-sight kill, the one-way patrol, the AI pick-up -
// no zone service, so the slot keeps InitialiseSlot's default LOT, and no
// 0x100, so CreatureVault answers 0 to every climb and drop); shadow 128; its
// own initialise (0x10012910); CreatureCollision; control 0x100117e0;
// bite_offset 19 (the gun-flash table: {20, 240, 95} on mesh 13 - the Blue
// Guard's 18, {15, 195, 60} on mesh 13; the control fires from the slot's own
// entry, `[objects + 0x30]` at 0x10011837); the draw
// thunk; hit points from the record else 24; radius 102, pivot 50; HitEffect 1;
// intelligent, LOT on; bones 6 and 13 |= X and Y rotation; explodable_meshbits
// 0x4000 when the type's category-8 word is above 0; the swap meshes of
// meshes 10 and 13 from its category-9 entries ({slot 1..0x207, mesh 0..31},
// the slot loaded); the save bits position, hit points, flags, animation AND
// meshes (0x2000).
//
// Initialise (0x10012910): InitialiseCreature, then by the OCB's low four
// bits (animation rel, state as current AND goal):
//    0, 10  rel 0, state 1           1   rel 23, state 11 (reload)
//    2      rel 25, state 13, the item's status + 1 (the two-bit field - an
//           inactive item becomes active without the active list; TR5's own)
//    3      rel 28, state 15, meshswap_meshbits 0x2400
//    4      rel 30, state 17 (asleep), meshswap_meshbits 0x2000
//    5      rel 26, state 14 (the rope), y = the ceiling - 2048
//    6      rel 32, state 19         7, 9  rel 59, state 38 (the computer)
//    8      rel 46, state 31         11  rel 12, state 7 (running)
//    12..15 the animation InitialiseItem gave, current = goal
// - TombEngine's InitialiseGuard also moves the computer user back half a
// block and finds the rope's ANIMATING; the DLL does neither.
//
// Control (0x100117e0; jump table 0x1001287c through the byte map 0x100128c0
// for states 1..39, anchored by the default entry = the tail 0x1001252e):
//  * the jump probe: the floor 870, 1740 and 2610 units ahead (GetFloor /
//    GetHeight from the item's room); jump1 = not Lara's box and y < h1 - 384
//    and h2 - 256 < y < h2 + 256; jump2 = not Lara's box and y < h1 - 384, y <
//    h2 - 384 and h3 - 256 < y < h3 + 256;
//  * asleep (state 17), not hit, Lara slower than 40 and not firing (bit 11
//    of her flag word, has_fired - exe 0x80DF04): alerted is cleared;
//  * ai_bits -> GetAITarget, else the enemy is Lara; CreatureAIInfo; Lara's own
//    angle and distance (from the AI's when the enemy is Lara; else
//    phd_atan and dz*dz + dx*dx, 0x7fffffff past 32000 on an axis);
//  * dead: unless in 6 or 8 - |angle| <= 0x2fff: rel 11, state 6, y_rot +=
//    angle; else rel 16, state 8, y_rot += angle - 0x8000 (the AI's angle,
//    not Lara's); then the tail;
//  * alive: GetCreatureMood(violent); the Scientist's mood (hurt: ESCAPE, else
//    BORED while the enemy is Lara); CreatureMood(violent); CreatureTurn; then,
//    with the enemy set to Lara for it: (Lara within 2 blocks and faster than
//    20, or hit, or TargetVisible) and not the Scientist and |dy| < 1280 ->
//    AlertAllGuards; the enemy back; los = OCB nibble not 10 and no LOS from
//    384 above the item to Lara's chest; maximum_turn 0; the switch:
//      1  head = angle, torso when ahead and not GUARD (angle / 2, x angle);
//         Scientist and Lara's target -> 39; required; GUARD -> the head from
//         AIGuard (MODIFY: 0) and the item_flags[0] count-down (at 0 GUARD
//         goes); Lara the enemy and |angle| > 0x5000 (not the Scientist) -> 2;
//         PATROL1 -> 5; AMBUSH -> 7; Targetable (not the Scientist) -> 5 when
//         4 blocks away in the same zone, else 4; jump1 / jump2 -> the jump
//         (rel 41); los -> 31; BORED -> 1; within 3 blocks or FOLLOW -> 5;
//         else 7
//      2  y_rot 2 degrees against the angle; at the last frame + 0x8000
//      3, 35  head and torso angle / 2, turn up to 2 degrees; 35 re-arms on
//         an odd frame below 10; one shot a latch: fired_weapon 2, ShotLara
//         with the gun bite, torso angle and word 1 (3, else 60) or word 2
//         (35, else 10)
//      4  head and torso angle / 2, x angle when ahead, turn; not Targetable
//         -> 1; the Blue Guard -> 3; else 35 (the port: the Scientist -> 1,
//         log 880 - see above)
//      5  walk turn 5 degrees; Targetable within 4 blocks or out of the
//         enemy's zone, not the Scientist, no AMBUSH / PATROL1 -> 4; jump1 /
//         jump2 -> the jump (rel 41); within 1 block -> 1; los and no ai_bits
//         -> 1; past 3 blocks and no PATROL1 -> 7
//      7  run turn 10 degrees; Targetable as in 5 (AMBUSH / PATROL1 not
//         tested) -> 4; jump1 / jump2 -> the jump (rel 50); los -> 1; within
//         3 blocks -> 5
//      14 the rope: head = angle; at the floor - 512 -> 4; turn
//      15 head from AIGuard; alerted -> 16    16, 18 frame 44: the swap
//         meshes off; the last frame: y_rot - 0x4000    17 head 0; alerted ->
//         18    19 head from AIGuard; alerted -> 1
//      31 not OCB 8, or no los, or hit -> 30; then 30: walk turn; jump1,
//         jump2, within 1 block, no los or hit -> 1
//      37 the first frame: meshswap 0x400; the last: required 5, swap off
//      38 Scientist and Lara's target -> 1; GUARD: one in 128 (or
//         item_flags[0] at 10) leaves for the OCB test, else AIGuard and the
//         count-down; not OCB 9 -> 1
//      39 not Lara's target: one in 64 -> 1 (OCB 9: required 38)
//    the jump: maximum_turn 0, the animation (rel 41 / 50), state 26, goal
//    27 (jump1) or 28, LOT.is_jumping;
//  * the tail: fired_weapon -> TriggerDynamic at the gun bite (falloff 2 *
//    fired_weapon + 10, 192 / 128 / 32); CreatureJoint 0 (torso y), 1 (torso
//    x), 2 (head); reached_goal with an AI_PATROL1 enemy -> its flags & 0x1e:
//    4 -> 1 / required 37; 0x10 -> 1 / required 38, item_flags[0] 300,
//    GUARD; 0x14 -> 1 / required 36; else required 5, flags & 2 ->
//    item_flags[3] = item_flags[2] - 1, flags & 8 -> required 1,
//    item_flags[0] 300, GUARD; then TestTriggers at the AI object (heavy),
//    item_flags[3]++, reached_goal off, no enemy; states below 20 but 6 and
//    8, and 30: CreatureVault(item, angle, 0, 0x100) -> -4 / -3 / -2 rel 38 /
//    39 / 40 state 23 / 24 / 25, 2 / 3 / 4 rel 35 / 36 / 37 state 20 / 21 /
//    22 (maximum_turn 0); else CreatureAnimation(item, angle, 0).
// Against TombEngine: no TestEnvironment gas branch (the Swat Plus's
// breathing), no FOLLOW / sleep exclusion in the alert, single fire 60 (TE
// 30), the AI's angle (not Lara's) in the death turn, the 180 turn and the
// aims, no x angle in the fire states, item_flags[0] as the GUARD count-down,
// no "OCB Run -> 0", the Blue Guard (not GUARD1 / 2) firing single shots.
#define TSGUARD_STATE_IDLE          1
#define TSGUARD_STATE_TURN180       2
#define TSGUARD_STATE_FIRE_SINGLE   3
#define TSGUARD_STATE_AIM           4
#define TSGUARD_STATE_WALK          5
#define TSGUARD_STATE_DEATH1        6
#define TSGUARD_STATE_RUN           7
#define TSGUARD_STATE_DEATH2        8
#define TSGUARD_STATE_RELOAD        11
#define TSGUARD_STATE_CROUCH        13
#define TSGUARD_STATE_ROPE          14
#define TSGUARD_STATE_SIT           15
#define TSGUARD_STATE_STAND_UP      16
#define TSGUARD_STATE_SLEEP         17
#define TSGUARD_STATE_AWAKE         18
#define TSGUARD_STATE_WALL          19
#define TSGUARD_STATE_VAULT2        20
#define TSGUARD_STATE_VAULT3        21
#define TSGUARD_STATE_VAULT4        22
#define TSGUARD_STATE_DROP4         23
#define TSGUARD_STATE_DROP3         24
#define TSGUARD_STATE_DROP2         25
#define TSGUARD_STATE_JUMP_START    26
#define TSGUARD_STATE_JUMP1         27
#define TSGUARD_STATE_JUMP2         28
#define TSGUARD_STATE_HUNT          30
#define TSGUARD_STATE_HUNT_TO_IDLE  31
#define TSGUARD_STATE_FIRE_RAPID    35
#define TSGUARD_STATE_INSERT_CODE   36
#define TSGUARD_STATE_KEYPAD        37
#define TSGUARD_STATE_COMPUTER      38
#define TSGUARD_STATE_SURRENDER     39
#define TSGUARD_DEATH1_ANIM_REL     11
#define TSGUARD_DEATH2_ANIM_REL     16
#define TSGUARD_JUMP_STAND_ANIM_REL 41
#define TSGUARD_JUMP_RUN_ANIM_REL   50
#define TSGUARD_VAULT2_ANIM_REL     35 // 36, 37 the three- and four-click climbs
#define TSGUARD_DROP4_ANIM_REL      38 // 39, 40 the three- and two-click drops
#define TSGUARD_ATTACK_RANGE        0x1000000 // 4 blocks, squared
#define TSGUARD_WALK_RANGE          0x900000  // 3 blocks
#define TSGUARD_ALERT_RANGE         0x400000  // 2 blocks
#define TSGUARD_CLOSE_RANGE         0x100000  // 1 block
#define TSGUARD_TURN_WALK           0x38e
#define TSGUARD_TURN_RUN            0x71c
#define TSGUARD_TURN_AIM            0x16c
#define TSGUARD_PROBE               870
#define TSGUARD_DAMAGE_SINGLE       60
#define TSGUARD_DAMAGE_RAPID        10
#define TSGUARD_BITE                19   // bite_offset: tokyosu_bite_table[19]
#define TSGUARD_BITE_BLUE_GUARD     18   // the Blue Guard's: {15, 195, 60} on mesh 13 (0x10012b3f)
#define TSGUARD_SWAT_HP             24
#define TSGUARD_RADIUS              102
#define TSGUARD_PIVOT               50
#define TSGUARD_SHADOW              128
#define TSGUARD_TORSO_BONE          6
#define TSGUARD_HEAD_BONE           13
#define TSGUARD_HEAD_MESHBIT        0x4000 // mesh 14
#define TSGUARD_SWAP_A              10
#define TSGUARD_SWAP_B              13
#define TSGUARD_AI_TIMER            300

// Animation rel -> the item's animation and its first frame; the DLL does not
// test the number - memory safety only (a shorter model keeps its animation).
static bool NGTokyoSUGuardSetAnim(ITEM_INFO *item, int32_t rel) {
	const int32_t anim = objects[item->object_number].anim_index + rel;
	if (anim < 0 || anim >= num_anims) {
		return false;
	}
	item->anim_number = (int16_t)anim;
	item->frame_number = anims[anim].frame_base;
	return true;
}

// 0x10012910 for one item, on the level-load pass (the port sets the slot up
// after InitialiseItem - see the wolf, log 849). InitialiseCreature's two
// writes are the setup's (NGTokyoSUSeedCollidable, the AI slot taken later).
static void NGTokyoSUGuardInitialise(ITEM_INFO *item) {
	int32_t rel = -1;
	int16_t state = item->goal_anim_state;
	switch (item->trigger_flags & 0xf) {
		case 0:
		case 10: rel = 0;  state = TSGUARD_STATE_IDLE; break;
		case 1:  rel = 23; state = TSGUARD_STATE_RELOAD; break;
		case 2:
			rel = 25;
			state = TSGUARD_STATE_CROUCH;
			item->status = (item->status + 1) & 3; // `((v & ~1) + 2 ^ v) & 6 ^ v`
			break;
		case 3:  rel = 28; state = TSGUARD_STATE_SIT; item->meshswap_meshbits = 0x2400; break;
		case 4:  rel = 30; state = TSGUARD_STATE_SLEEP; item->meshswap_meshbits = 0x2000; break;
		case 5: {
			rel = 26;
			state = TSGUARD_STATE_ROPE;
			int16_t room_number = item->room_number;
			FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
			item->pos.y_pos = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) - 0x800;
			break;
		}
		case 6:  rel = 32; state = TSGUARD_STATE_WALL; break;
		case 7:
		case 9:  rel = 59; state = TSGUARD_STATE_COMPUTER; break;
		case 8:  rel = 46; state = TSGUARD_STATE_HUNT_TO_IDLE; break;
		case 11: rel = 12; state = TSGUARD_STATE_RUN; break;
		default: break; // 12..15: the animation InitialiseItem gave
	}
	if (rel >= 0) {
		NGTokyoSUGuardSetAnim(item, rel);
	}
	item->frame_number = anims[item->anim_number].frame_base;
	item->goal_anim_state = state;
	item->current_anim_state = state;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: guard item %d initialised for OCB %d: anim rel %d state %d status %d "
		        "meshswap %#x y %d\n", (int32_t)(item - items), (int32_t)item->trigger_flags,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), (int32_t)state,
		        (int32_t)item->status, (uint32_t)item->meshswap_meshbits, item->pos.y_pos);
	}
}

// The slot's initialise for an item created after the level load: the
// DLL's whole routine.
static void NGTokyoSUGuardInitialiseItem(int16_t item_number) {
	InitialiseCreature(item_number);
	NGTokyoSUGuardInitialise(&items[item_number]);
}

static const char *NGTokyoSUGuardName(int32_t family) {
	switch (family) {
		case TOKYOSU_NPC_TYPE_SWAT:       return "Swat";
		case TOKYOSU_NPC_TYPE_SWAT_PLUS:  return "Swat Plus";
		case TOKYOSU_NPC_TYPE_BLUE_GUARD: return "Blue Guard";
		case TOKYOSU_NPC_TYPE_MAFIA:      return "Mafia";
		case TOKYOSU_NPC_TYPE_SCIENTIST:  return "Scientist";
		case TOKYOSU_NPC_TYPE_MAFIA2:     return "Mafia 2"; // its own control (log 881); the setup's name
		default:                          return "guard";
	}
}

// Turn toward `angle` by up to 2 degrees - the aims, the fire, the rope.
static void NGTokyoSUGuardAim(ITEM_INFO *item, int16_t angle) {
	if (abs(angle) < TSGUARD_TURN_AIM) {
		item->pos.y_rot += angle;
	} else if (angle < 0) {
		item->pos.y_rot -= TSGUARD_TURN_AIM;
	} else {
		item->pos.y_rot += TSGUARD_TURN_AIM;
	}
}

static void NGTokyoSUGuardControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion) - but not alerted: the
	// guard's sleep, chair and patrol all read that bit.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
		}
	}

	CREATURE_INFO *guard = (CREATURE_INFO*)item->data;
	const int32_t family = TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[item->object_number] - 1);
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, (uint16_t)family);
	const int16_t word1 = decl ? decl->damage[0] : -1;
	const int16_t word2 = decl ? decl->damage[1] : -1;
	const uint16_t bite_offset = objects[item->object_number].bite_offset & 0x7fff;
	BITE_INFO gun = bite_offset < 22 ? tokyosu_bite_table[bite_offset] : tokyosu_bite_table[0];
	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;

	int16_t torso_y = 0, torso_x = 0, head = 0, angle = 0;

	// 0x10011867..0x100119ab: the floor 870, 1740 and 2610 ahead.
	const int32_t dx = TSGUARD_PROBE * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
	const int32_t dz = TSGUARD_PROBE * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
	int32_t px = item->pos.x_pos, pz = item->pos.z_pos, h[3];
	for (int32_t i = 0; i < 3; i++) {
		px += dx;
		pz += dz;
		int16_t room_number = item->room_number;
		h[i] = GetHeight(GetFloor(px, item->pos.y_pos, pz, &room_number), px, item->pos.y_pos, pz);
	}
	const int32_t y = item->pos.y_pos;
	const bool same_box = item->box_number == lara_item->box_number;
	const bool jump1 = !same_box && y < h[0] - 384 && y < h[1] + 256 && y > h[1] - 256;
	const bool jump2 = !same_box && y < h[0] - 384 && y < h[1] - 384 && y < h[2] + 256 && y > h[2] - 256;

	// 0x10011a46: asleep, and Lara creeping without a shot.
	if (item->current_anim_state == TSGUARD_STATE_SLEEP && !item->hit_status && lara_item->speed < 40 &&
	    !lara.has_fired) {
		guard->alerted = 0;
	}

	if (item->ai_bits)
		GetAITarget(guard);
	else
		guard->enemy = lara_item;

	AI_INFO info, lara_info;
	CreatureAIInfo(item, &info);
	if (guard->enemy == lara_item) {
		lara_info.angle = info.angle;
		lara_info.distance = info.distance;
	} else {
		const int32_t lx = lara_item->pos.x_pos - item->pos.x_pos;
		const int32_t lz = lara_item->pos.z_pos - item->pos.z_pos;
		lara_info.angle = (int16_t)(phd_atan(lz, lx) - item->pos.y_rot);
		lara_info.distance = (abs(lx) > 32000 || abs(lz) > 32000) ? 0x7fffffff : lz * lz + lx * lx;
	}

	if (item->hit_points <= 0) {
		// 0x10011b34
		if (item->current_anim_state != TSGUARD_STATE_DEATH1 && item->current_anim_state != TSGUARD_STATE_DEATH2) {
			const bool front = info.angle >= -0x2fff && info.angle <= 0x2fff;
			if (NGTokyoSUGuardSetAnim(item, front ? TSGUARD_DEATH1_ANIM_REL : TSGUARD_DEATH2_ANIM_REL)) {
				item->current_anim_state = front ? TSGUARD_STATE_DEATH1 : TSGUARD_STATE_DEATH2;
				item->pos.y_rot += front ? info.angle : (int16_t)(info.angle - 0x8000);
			}
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d dies: angle %d -> state %d anim rel %d\n",
				        (uint32_t)GlobalCounter, NGTokyoSUGuardName(family), item_number, (int32_t)info.angle,
				        (int32_t)item->current_anim_state,
				        (int32_t)(item->anim_number - objects[item->object_number].anim_index));
			}
		}
	} else {
		// 0x10011bcc
		GetCreatureMood(item, &info, true);
		if (family == TOKYOSU_NPC_TYPE_SCIENTIST) {
			const int32_t mood_in = guard->mood;
			if (item->hit_points < objects[item->object_number].hit_points)
				guard->mood = ESCAPE_MOOD;
			else if (guard->enemy == lara_item)
				guard->mood = BORED_MOOD;
			if (trace) { // log 879: what the decides line cannot show - the hit points and the mood before
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Scientist %d mood: hp %d of %d enemy %d mood %d -> %d\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->hit_points,
				        (int32_t)objects[item->object_number].hit_points, guard->enemy == lara_item ? 1 : 0, mood_in,
				        (int32_t)guard->mood);
			}
		}
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, guard->maximum_turn);

		const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
		const int16_t required_in = item->required_anim_state, turn_in = guard->maximum_turn;
		const int16_t flags_in = guard->flags, yrot_in = item->pos.y_rot, lara_hp_in = lara_item->hit_points;
		const uint32_t ai_in = item->ai_bits;
		const int32_t enemy_in = guard->enemy == lara_item ? -2 : guard->enemy ? guard->enemy->object_number : -1;
		const int32_t anim_rel = item->anim_number - objects[item->object_number].anim_index;
		const int32_t frame_rel = item->frame_number - anims[item->anim_number].frame_base;
		const bool last_frame = item->frame_number == anims[item->anim_number].frame_end;
		const int32_t alerted_in = guard->alerted, hit_in = item->hit_status, if0_in = item->item_flags[0];
		const bool lara_target = lara.target == item;
		int32_t visible = -1, alert = 0, targetable = -1, random = -1, aiguard = -1, hits = 0, jumped = 0;
		int16_t damage = 0;

		// 0x10011c32: who saw Lara, with Lara as the enemy for TargetVisible.
		ITEM_INFO *enemy = guard->enemy;
		guard->enemy = lara_item;
		bool seen = (lara_info.distance < TSGUARD_ALERT_RANGE && lara_item->speed > 20) || item->hit_status;
		if (!seen) {
			visible = TargetVisible(item, &lara_info) ? 1 : 0;
			seen = visible != 0;
		}
		const int32_t lara_dy = abs(item->pos.y_pos - lara_item->pos.y_pos);
		if (seen && family != TOKYOSU_NPC_TYPE_SCIENTIST && lara_dy < 0x500) {
			AlertAllGuards(item_number);
			alert = 1;
		}
		guard->enemy = enemy;

		// 0x10011cb6: the line of sight from 384 above the item to Lara's chest.
		const int16_t *bounds = GetBestFrame(lara_item);
		GAME_VECTOR src, dst;
		src.x = item->pos.x_pos;
		src.y = item->pos.y_pos - 384;
		src.z = item->pos.z_pos;
		src.room_number = item->room_number;
		dst.x = lara_item->pos.x_pos;
		dst.y = lara_item->pos.y_pos + ((bounds[2] * 3 + bounds[3]) >> 2);
		dst.z = lara_item->pos.z_pos;
		dst.room_number = lara_item->room_number; // LOS sets it from the start
		const int32_t ocb = item->trigger_flags & 0xf;
		const bool los = ocb != 10 && !LOS(&src, &dst);

		guard->maximum_turn = 0;
		const auto jump = [&](int32_t rel) { // 0x100121b0 / 0x10012254
			guard->maximum_turn = 0;
			if (NGTokyoSUGuardSetAnim(item, rel)) {
				item->current_anim_state = TSGUARD_STATE_JUMP_START;
				item->goal_anim_state = jump2 ? TSGUARD_STATE_JUMP2 : TSGUARD_STATE_JUMP1;
				guard->LOT.is_jumping = 1;
				jumped = rel;
			}
		};
		const auto guard_watch = [&](bool modify) { // 0x100124cc / 0x100124dd
			if (modify) {
				head = 0;
			} else {
				head = AIGuard(guard);
				aiguard = head;
			}
			if (item->item_flags[0] >= 1 && --item->item_flags[0] < 1)
				item->ai_bits &= ~GUARD;
		};

		switch (state) {
			case TSGUARD_STATE_IDLE: // 0x10011d60
				head = info.angle;
				guard->LOT.is_jumping = 0;
				guard->flags = 0;
				if (info.ahead && !(item->ai_bits & GUARD)) {
					torso_y = info.angle >> 1;
					torso_x = info.x_angle;
				}
				if (family == TOKYOSU_NPC_TYPE_SCIENTIST && lara_target) {
					item->goal_anim_state = TSGUARD_STATE_SURRENDER;
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (item->ai_bits & GUARD) {
					guard_watch((item->ai_bits & MODIFY) != 0);
				} else if (guard->enemy == lara_item && (info.angle > 0x5000 || info.angle < -0x5000) &&
				           family != TOKYOSU_NPC_TYPE_SCIENTIST) {
					item->goal_anim_state = TSGUARD_STATE_TURN180;
				} else if (item->ai_bits & PATROL1) {
					item->goal_anim_state = TSGUARD_STATE_WALK;
				} else if (item->ai_bits & AMBUSH) {
					item->goal_anim_state = TSGUARD_STATE_RUN;
				} else if ((targetable = Targetable(item, &info) ? 1 : 0) && family != TOKYOSU_NPC_TYPE_SCIENTIST) {
					item->goal_anim_state = (info.distance >= TSGUARD_ATTACK_RANGE &&
					                         info.zone_number == info.enemy_zone) ? TSGUARD_STATE_WALK
					                                                              : TSGUARD_STATE_AIM;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_STAND_ANIM_REL);
				} else if (los) {
					item->goal_anim_state = TSGUARD_STATE_HUNT_TO_IDLE;
				} else if (guard->mood == BORED_MOOD) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				} else if (info.distance < TSGUARD_WALK_RANGE || (item->ai_bits & FOLLOW)) {
					item->goal_anim_state = TSGUARD_STATE_WALK;
				} else {
					item->goal_anim_state = TSGUARD_STATE_RUN;
				}
				break;

			case TSGUARD_STATE_TURN180: // 0x10011f05
				guard->flags = 0;
				item->pos.y_rot += info.angle >= 0 ? -TSGUARD_TURN_AIM : TSGUARD_TURN_AIM;
				if (item->frame_number == anims[item->anim_number].frame_end)
					item->pos.y_rot += (int16_t)0x8000;
				break;

			case TSGUARD_STATE_FIRE_SINGLE: // 0x10011f4e
			case TSGUARD_STATE_FIRE_RAPID: {
				const int16_t half = info.angle >> 1;
				head = torso_y = half;
				NGTokyoSUGuardAim(item, info.angle);
				const int32_t base = anims[item->anim_number].frame_base;
				if (state == TSGUARD_STATE_FIRE_RAPID && guard->flags && item->frame_number < base + 10 &&
				    ((item->frame_number - base) & 1)) {
					guard->flags = 0;
				}
				if (!guard->flags) {
					guard->flags = 1;
					item->fired_weapon = 2;
					damage = state == TSGUARD_STATE_FIRE_SINGLE ? (word1 != -1 ? word1 : TSGUARD_DAMAGE_SINGLE)
					                                            : (word2 != -1 ? word2 : TSGUARD_DAMAGE_RAPID);
					hits = ShotLara(item, &info, &gun, half, damage) ? 1 : 0; // its answer: Lara in reach, hit or not
				}
				break;
			}

			case TSGUARD_STATE_AIM: // 0x10012044
				head = torso_y = info.angle >> 1;
				guard->flags = 0;
				if (info.ahead)
					torso_x = info.x_angle;
				NGTokyoSUGuardAim(item, info.angle);
				if (!(targetable = Targetable(item, &info) ? 1 : 0))
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				else if (family == TOKYOSU_NPC_TYPE_SCIENTIST) // log 880 - a DEVIATION, the port's ruling
					item->goal_anim_state = TSGUARD_STATE_IDLE; // the DLL goes to 35: a Scientist off a rope fired
				else if (family == TOKYOSU_NPC_TYPE_BLUE_GUARD)
					item->goal_anim_state = TSGUARD_STATE_FIRE_SINGLE;
				else
					item->goal_anim_state = TSGUARD_STATE_FIRE_RAPID;
				break;

			case TSGUARD_STATE_WALK: // 0x100120ec
				guard->LOT.is_jumping = 0;
				guard->maximum_turn = TSGUARD_TURN_WALK;
				targetable = Targetable(item, &info) ? 1 : 0;
				if (targetable && (info.distance < TSGUARD_ATTACK_RANGE || info.zone_number != info.enemy_zone) &&
				    family != TOKYOSU_NPC_TYPE_SCIENTIST && !(item->ai_bits & (AMBUSH | PATROL1))) {
					item->goal_anim_state = TSGUARD_STATE_AIM;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_STAND_ANIM_REL);
				} else if (info.distance < TSGUARD_CLOSE_RANGE) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				} else if (los && !item->ai_bits) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				} else if (info.distance > TSGUARD_WALK_RANGE && !(item->ai_bits & PATROL1)) {
					item->goal_anim_state = TSGUARD_STATE_RUN;
				}
				break;

			case TSGUARD_STATE_RUN: // 0x100121cd
				guard->LOT.is_jumping = 0;
				guard->maximum_turn = TSGUARD_TURN_RUN;
				targetable = Targetable(item, &info) ? 1 : 0;
				if (targetable && (info.distance < TSGUARD_ATTACK_RANGE || info.zone_number != info.enemy_zone) &&
				    family != TOKYOSU_NPC_TYPE_SCIENTIST) {
					item->goal_anim_state = TSGUARD_STATE_AIM;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_RUN_ANIM_REL);
				} else if (los) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				} else if (info.distance < TSGUARD_WALK_RANGE) {
					item->goal_anim_state = TSGUARD_STATE_WALK;
				}
				break;

			case TSGUARD_STATE_ROPE: // 0x100122be
				head = info.angle;
				if (item->pos.y_pos >= item->floor - 512)
					item->goal_anim_state = TSGUARD_STATE_AIM;
				NGTokyoSUGuardAim(item, info.angle);
				break;

			case TSGUARD_STATE_SIT: // 0x1001231a
				head = AIGuard(guard);
				aiguard = head;
				if (guard->alerted)
					item->goal_anim_state = TSGUARD_STATE_STAND_UP;
				break;

			case TSGUARD_STATE_STAND_UP: // 0x10012343
			case TSGUARD_STATE_AWAKE:
				if (item->frame_number == anims[item->anim_number].frame_base + 44)
					item->meshswap_meshbits = 0;
				else if (item->frame_number == anims[item->anim_number].frame_end)
					item->pos.y_rot -= 0x4000;
				break;

			case TSGUARD_STATE_SLEEP: // 0x1001238b
				head = 0;
				if (guard->alerted)
					item->goal_anim_state = TSGUARD_STATE_AWAKE;
				break;

			case TSGUARD_STATE_WALL: // 0x100123a6
				head = AIGuard(guard);
				aiguard = head;
				if (guard->alerted)
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				break;

			case TSGUARD_STATE_HUNT_TO_IDLE: // 0x100123c6, then the hunt
				if (ocb != 8 || !los || item->hit_status)
					item->goal_anim_state = TSGUARD_STATE_HUNT;
				// fall through
			case TSGUARD_STATE_HUNT: // 0x100123e6
				guard->LOT.is_jumping = 0;
				guard->maximum_turn = TSGUARD_TURN_WALK;
				if (jump1 || jump2 || info.distance < TSGUARD_CLOSE_RANGE || !los || item->hit_status)
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				break;

			case TSGUARD_STATE_KEYPAD: // 0x10012432
				if (item->frame_number == anims[item->anim_number].frame_base) {
					item->meshswap_meshbits = 0x400;
				} else if (item->frame_number == anims[item->anim_number].frame_end) {
					item->required_anim_state = TSGUARD_STATE_WALK;
					item->meshswap_meshbits = 0;
				}
				break;

			case TSGUARD_STATE_COMPUTER: // 0x1001247e
				if (family == TOKYOSU_NPC_TYPE_SCIENTIST && lara_target) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
					break;
				}
				if (item->ai_bits & GUARD) {
					random = GetRandomControl();
					if ((random & 0x7f) || item->item_flags[0] >= 10) {
						guard_watch(false);
						break;
					}
				}
				if (ocb != 9) {
					item->goal_anim_state = TSGUARD_STATE_IDLE;
				} else if (item->ai_bits & GUARD) {
					guard_watch(false);
				}
				break;

			case TSGUARD_STATE_SURRENDER: // 0x100124fe
				if (lara_target)
					break;
				random = GetRandomControl();
				if (random & 0x3f)
					break;
				if (ocb == 9)
					item->required_anim_state = TSGUARD_STATE_COMPUTER;
				item->goal_anim_state = TSGUARD_STATE_IDLE;
				break;

			default: // 6, 8, 11..13, 20..29, 32..34, 36
				break;
		}

		if (trace) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d decides: state %d goal_in %d required_in %d ai_bits %#x "
			        "enemy %d mood %d ahead %d distance %d angle %d x_angle %d zones %d/%d lara_angle %d lara_distance %d "
			        "lara_speed %d lara_dy %d hit %d visible %d alert %d box_same %d y %d h %d/%d/%d los %d ocb %d "
			        "flags_in %d turn_in %d anim_rel %d frame_rel %d last %d targetable %d random %d aiguard %d "
			        "lara_target %d alerted %d item_flags0 %d yrot_in %d word1 %d word2 %d -> goal %d required %d "
			        "turn %d flags %d torso %d/%d head %d yrot %d fired %d shot %d damage %d lara_hp %d -> %d "
			        "item_flags0 %d ai_bits %#x meshswap %#x jumped %d state %d jumping %d\n",
			        (uint32_t)GlobalCounter, NGTokyoSUGuardName(family), item_number, (int32_t)state,
			        (int32_t)goal_in, (int32_t)required_in, ai_in, enemy_in, (int32_t)guard->mood, (int32_t)info.ahead,
			        info.distance, (int32_t)info.angle, (int32_t)info.x_angle, (int32_t)info.zone_number,
			        (int32_t)info.enemy_zone, (int32_t)lara_info.angle, lara_info.distance,
			        (int32_t)lara_item->speed, lara_dy, hit_in, visible, alert, same_box ? 1 : 0, y, h[0], h[1], h[2],
			        los ? 1 : 0, ocb, (int32_t)flags_in, (int32_t)turn_in, anim_rel, frame_rel, last_frame ? 1 : 0,
			        targetable, random, aiguard, lara_target ? 1 : 0, alerted_in, if0_in, (int32_t)yrot_in,
			        (int32_t)word1, (int32_t)word2, (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state,
			        (int32_t)guard->maximum_turn, (int32_t)guard->flags, (int32_t)torso_y, (int32_t)torso_x,
			        (int32_t)head, (int32_t)item->pos.y_rot, (int32_t)item->fired_weapon, hits, (int32_t)damage,
			        (int32_t)lara_hp_in, (int32_t)lara_item->hit_points, (int32_t)item->item_flags[0],
			        (uint32_t)item->ai_bits, (uint32_t)item->meshswap_meshbits, jumped,
			        (int32_t)item->current_anim_state, (int32_t)guard->LOT.is_jumping);
		}
	}

	// 0x1001252e: the tail.
	if (item->fired_weapon) {
		PHD_VECTOR pos;
		pos.x = gun.x;
		pos.y = gun.y;
		pos.z = gun.z;
		GetJointAbsPosition(item, &pos, gun.mesh_num);
		TriggerDynamic(pos.x, pos.y, pos.z, 2 * item->fired_weapon + 10, 192, 128, 32);
	}
	CreatureJoint(item, 0, torso_y);
	CreatureJoint(item, 1, torso_x);
	CreatureJoint(item, 2, head);

	// 0x100125b9: an AI_PATROL1 reached - its buttons (flags & 0x1e) decide.
	if (guard->reached_goal && guard->enemy && guard->enemy->object_number == AI_PATROL1) {
		ITEM_INFO *ai = guard->enemy;
		const int32_t buttons = ai->flags & 0x1e;
		bool watch = false;
		if (buttons == 4) {
			item->goal_anim_state = TSGUARD_STATE_IDLE;
			item->required_anim_state = TSGUARD_STATE_KEYPAD;
		} else if (buttons == 0x10) {
			item->goal_anim_state = TSGUARD_STATE_IDLE;
			item->required_anim_state = TSGUARD_STATE_COMPUTER;
			item->item_flags[0] = TSGUARD_AI_TIMER;
			watch = true;
		} else if (buttons == 0x14) {
			item->goal_anim_state = TSGUARD_STATE_IDLE;
			item->required_anim_state = TSGUARD_STATE_INSERT_CODE;
		} else {
			item->required_anim_state = TSGUARD_STATE_WALK;
			if (ai->flags & 2)
				item->item_flags[3] = item->item_flags[2] - 1;
			if (ai->flags & 8) {
				item->required_anim_state = TSGUARD_STATE_IDLE;
				item->item_flags[0] = TSGUARD_AI_TIMER;
				watch = true;
			}
		}
		if (watch)
			item->ai_bits |= GUARD;
		int16_t room_number = ai->room_number;
		FLOOR_INFO *floor = GetFloor(ai->pos.x_pos, ai->pos.y_pos, ai->pos.z_pos, &room_number);
		GetHeight(floor, ai->pos.x_pos, ai->pos.y_pos, ai->pos.z_pos);
		TestTriggers(trigger_index, true, 0);
		item->item_flags[3]++;
		guard->reached_goal = 0;
		guard->enemy = NULL;
		if (trace) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d at AI_PATROL1 (OCB %d, buttons %#x): goal %d required %d "
			        "item_flags %d %d %d, ai_bits %#x\n", (uint32_t)GlobalCounter, NGTokyoSUGuardName(family),
			        item_number, (int32_t)ai->trigger_flags, (uint32_t)(ai->flags & 0x3e),
			        (int32_t)item->goal_anim_state, (int32_t)item->required_anim_state, (int32_t)item->item_flags[0],
			        (int32_t)item->item_flags[2], (int32_t)item->item_flags[3], (uint32_t)item->ai_bits);
		}
	}

	const int16_t st = item->current_anim_state;
	if ((st < TSGUARD_STATE_VAULT2 && st != TSGUARD_STATE_DEATH1 && st != TSGUARD_STATE_DEATH2) ||
	    st == TSGUARD_STATE_HUNT) {
		// 0x10012706 - only the Blue Guard of the five has mask9 0x100; the
		// others get 0 from every result (NGTokyoSUVaultService).
		const int32_t vault = CreatureVault(item_number, angle, 0, 0x100);
		int32_t rel = -1;
		int16_t vstate = 0;
		switch (vault) {
			case -4: rel = TSGUARD_DROP4_ANIM_REL;      vstate = TSGUARD_STATE_DROP4; break;
			case -3: rel = TSGUARD_DROP4_ANIM_REL + 1;  vstate = TSGUARD_STATE_DROP3; break;
			case -2: rel = TSGUARD_DROP4_ANIM_REL + 2;  vstate = TSGUARD_STATE_DROP2; break;
			case 2:  rel = TSGUARD_VAULT2_ANIM_REL;     vstate = TSGUARD_STATE_VAULT2; break;
			case 3:  rel = TSGUARD_VAULT2_ANIM_REL + 1; vstate = TSGUARD_STATE_VAULT3; break;
			case 4:  rel = TSGUARD_VAULT2_ANIM_REL + 2; vstate = TSGUARD_STATE_VAULT4; break;
			default: break;
		}
		if (rel >= 0) {
			guard->maximum_turn = 0;
			if (NGTokyoSUGuardSetAnim(item, rel))
				item->current_anim_state = vstate;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d vault %d -> anim rel %d state %d\n",
				        (uint32_t)GlobalCounter, NGTokyoSUGuardName(family), item_number, vault, rel, (int32_t)vstate);
			}
		}
	} else {
		CreatureAnimation(item_number, angle, 0);
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: %s %d gc=%u state %d goal %d anim rel %d hp %d lara_hp %d at (%d,%d,%d) "
		        "room %d\n", NGTokyoSUGuardName(family), item_number, (uint32_t)GlobalCounter,
		        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), (int32_t)item->hit_points,
		        (int32_t)lara_item->hit_points, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// TokyoSU's Mafia 2 (type 0x200..0x207, log 881) - Cleopatra's build only, the
// last of its six human types. TR5's Mafia2Control / InitialiseMafia2 (TombEngine's
// tr5_guard.cpp the cross-check; the DLL the authority). NOT the guard control:
// its own setup (0x1000ab30, name 0x1001f320, record 0x10043bf0), initialise
// (0x10009ea0) and control (0x10009f00).
//
// Setup: the Blue Guard's instruction for instruction (mask4 0xd - the zone
// entry 0x1001733e, four clicks, HUMAN_ZONE, can_jump; mask9 0x1e2 - the gun
// flash, the climb answer, the laser-sight kill, the one-way patrol, the AI
// pick-up) but for the type, name and record, the initialise and control,
// bite_offset 0x8014 (two guns: entries 20 {-20, 190, 80} on mesh 10 and 21
// {10, 200, 60} on mesh 13 - NGTokyoSUGunFlashBite), hit points 26 by default
// and THREE swap meshes from its category-9 entries: meshes 7, 10 and 13
// (`[meshes + mesh_index*4 + 0x3c / 0x54 / 0x6c]`).
//
// Initialise (0x10009ea0): InitialiseCreature; animation 0 at its first frame;
// state 1 as current and goal; meshswap_meshbits 0x2400 (meshes 10 and 13).
// No OCB start.
//
// Control (0x10009f00; jump table 0x1000aab8 through the byte map 0x1000aad8
// for states 1..37, anchored by the default = the tail 0x1000a7a9; cases 1,
// 2 and 32, 3, 4, 5, 7, 37):
//  * the guard's jump probe (870, 1740, 2610 ahead; jump1 / jump2 the same
//    tests); ai_bits -> GetAITarget, else the enemy is Lara; CreatureAIInfo;
//  * dead: unless in 6 or 8 - |angle| <= 0x2fff: rel 11, state 6, y_rot +=
//    angle; else rel 16, state 8, y_rot += angle - 0x8000 (the guard's);
//  * alive: Lara's angle and distance as the guard's; GetCreatureMood /
//    CreatureMood (violent); CreatureTurn; with Lara as the enemy: (Lara
//    within 2 blocks and faster than 20, or hit, or TargetVisible) ->
//    AlertAllGuards (no FOLLOW test, no height test); the enemy back; the
//    switch (maximum_turn is NOT cleared before it):
//      1  maximum_turn and flags 0, LOT.is_jumping 0, head = angle; ahead and
//         not GUARD -> torso angle / 2, x angle; GUARD -> the head from
//         AIGuard, nothing else; |angle| <= 0x5000 with the swap 0x2400 -> 37,
//         beyond it with 0x2400 -> 2; Targetable -> 4 within 4 blocks or out
//         of the enemy's zone, else 5; PATROL1 -> 5; jump1 / jump2 -> the jump
//         (rel 41); BORED -> 1; 3 blocks or farther -> 7; else 5
//      2, 32  maximum_turn 0; turn 2 degrees AGAINST the angle; frame 16 with
//         the swap 0x2400 -> the swap 0x80; else the last frame: y_rot + 0x8000
//      3  head and torso angle / 2, x angle when ahead; maximum_turn 0; turn up
//         to 2 degrees; flags 0 -> both guns at once: ShotLara with entry 20,
//         then entry 21, the head angle and the record's word 1 (else 17);
//         flags 1, fired_weapon 4 and item_flags[0] 3 (one dword write,
//         0x30004 - both guns flash)
//      4  head and torso angle / 2, maximum_turn and flags 0, x angle when
//         ahead; turn; Targetable -> 3; |angle| <= 0x5000 -> 1; else 32
//      5  LOT.is_jumping 0, turn 5 degrees; Targetable within 4 blocks or out
//         of the enemy's zone -> 4; jump1 / jump2 -> the jump (rel 41);
//         within 1 block -> 1; farther than 3 -> 7
//      7  LOT.is_jumping 0, turn 10 degrees; Targetable as in 5 -> 4; jump1 /
//         jump2 -> the jump (rel 50); within 3 blocks -> 5
//      37 maximum_turn 0; turn 2 degrees TOWARD the angle; frame 16 with the
//         swap 0x2400 -> the swap 0x80
//    the jump: maximum_turn 0, the animation, state 26, goal 28 (jump2) or 27,
//    LOT.is_jumping;
//  * the tail: fired_weapon -> TriggerDynamic at both guns (2 * fired_weapon +
//    10, 192 / 128 / 32); CreatureJoint 0 (torso y), 1 (torso x), 2 (head);
//    states 20 and up, 6 and 8: CreatureAnimation; else CreatureVault(item,
//    angle, 0, 0x100) -> -4 / -3 / -2 rel 38 / 39 / 40 state 23 / 24 / 25,
//    2 / 3 / 4 rel 35 / 36 / 37 state 20 / 21 / 22, maximum_turn 0 (the
//    guard's; Mafia 2's answer is the Blue Guard's, NGTokyoSUVaultAnswer).
// So it cannot aim before its swap meshes changed once: the first time it is
// alerted it plays 37 (or turns about by 2 when Lara is behind it).
// Against TombEngine: no muzzle-flash delays (the plugin's flash is the gun-
// flash service's, item_flags[0]); both guns on the first frame of 3 (TE:
// right at frame 2, left at frame 6), 17 a shot (TE 25); the idle's angle
// tests and the aim's turn-about use the AI's angle, not Lara's; the idle
// runs from 3 blocks (TE walks); no MODIFY test before the idle's walk; no
// FOLLOW test before the alert; the death turn at 0x2fff and the back death
// - 0x8000 (TE 67.5 degrees, - 18 degrees); maximum_turn 0 in every climb.
#define TSMAFIA2_HP                26     // 0x1000ac0b
#define TSMAFIA2_DAMAGE            17     // 0x1000a457 / 0x1000a47e
#define TSMAFIA2_BITE              0x8014 // two guns, tokyosu_bite_table[20] and [21]
#define TSMAFIA2_GUN_A             20
#define TSMAFIA2_GUN_B             21
#define TSMAFIA2_SWAP_HOLSTERED    0x2400 // meshes 10 and 13, from the initialise
#define TSMAFIA2_SWAP_DRAWN        0x80   // mesh 7, from frame 16 of 2 / 32 / 37
#define TSMAFIA2_SWAP_FRAME        16
#define TSMAFIA2_SWAP_C            7      // its third swap mesh (the guard's two are 10 and 13)
#define TSMAFIA2_STATE_IDLE        1
#define TSMAFIA2_STATE_TURN180     2
#define TSMAFIA2_STATE_FIRE        3
#define TSMAFIA2_STATE_AIM         4
#define TSMAFIA2_STATE_WALK        5
#define TSMAFIA2_STATE_DEATH1      6
#define TSMAFIA2_STATE_RUN         7
#define TSMAFIA2_STATE_DEATH2      8
#define TSMAFIA2_STATE_TURN180_AIM 32
#define TSMAFIA2_STATE_SWAP_GUNS   37     // TombEngine's "UNDRAW_GUNS"; the DLL aims only after it

static void NGTokyoSUMafia2Initialise(ITEM_INFO *item) {
	NGTokyoSUGuardSetAnim(item, 0);
	item->current_anim_state = TSMAFIA2_STATE_IDLE;
	item->goal_anim_state = TSMAFIA2_STATE_IDLE;
	item->meshswap_meshbits = TSMAFIA2_SWAP_HOLSTERED;
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Mafia 2 item %d initialised: anim rel %d state %d meshswap %#x\n",
		        (int32_t)(item - items), (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)item->current_anim_state, (uint32_t)item->meshswap_meshbits);
	}
}

static void NGTokyoSUMafia2InitialiseItem(int16_t item_number) {
	InitialiseCreature(item_number);
	NGTokyoSUMafia2Initialise(&items[item_number]);
}

static void NGTokyoSUMafia2Control(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (as the guard's).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
		}
	}

	CREATURE_INFO *mafia = (CREATURE_INFO*)item->data;
	const int32_t family = TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[item->object_number] - 1);
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, (uint16_t)family);
	const int16_t word1 = decl ? decl->damage[0] : -1; // 0x10009f52: the record's word 1
	BITE_INFO gun_a = tokyosu_bite_table[TSMAFIA2_GUN_A]; // the control's copies, 0x10047dbc / 0x10047dcc
	BITE_INFO gun_b = tokyosu_bite_table[TSMAFIA2_GUN_B];
	const bool trace = T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") != NULL;

	int16_t torso_y = 0, torso_x = 0, head = 0, angle = 0;

	// 0x10009f8a..0x1000a0e8: the guard's probe.
	const int32_t dx = TSGUARD_PROBE * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
	const int32_t dz = TSGUARD_PROBE * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
	int32_t px = item->pos.x_pos, pz = item->pos.z_pos, h[3];
	for (int32_t i = 0; i < 3; i++) {
		px += dx;
		pz += dz;
		int16_t room_number = item->room_number;
		h[i] = GetHeight(GetFloor(px, item->pos.y_pos, pz, &room_number), px, item->pos.y_pos, pz);
	}
	const int32_t y = item->pos.y_pos;
	const bool same_box = item->box_number == lara_item->box_number;
	const bool jump1 = !same_box && y < h[0] - 384 && y < h[1] + 256 && y > h[1] - 256;
	const bool jump2 = !same_box && y < h[0] - 384 && y < h[1] - 384 && y < h[2] + 256 && y > h[2] - 256;

	if (item->ai_bits)
		GetAITarget(mafia);
	else
		mafia->enemy = lara_item;

	AI_INFO info;
	CreatureAIInfo(item, &info);

	if (item->hit_points <= 0) {
		// 0x1000a721
		if (item->current_anim_state != TSMAFIA2_STATE_DEATH1 && item->current_anim_state != TSMAFIA2_STATE_DEATH2) {
			const bool front = info.angle >= -0x2fff && info.angle <= 0x2fff;
			if (NGTokyoSUGuardSetAnim(item, front ? TSGUARD_DEATH1_ANIM_REL : TSGUARD_DEATH2_ANIM_REL)) {
				item->current_anim_state = front ? TSMAFIA2_STATE_DEATH1 : TSMAFIA2_STATE_DEATH2;
				item->pos.y_rot += front ? info.angle : (int16_t)(info.angle - 0x8000);
			}
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Mafia 2 %d dies: angle %d -> state %d anim rel %d\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)info.angle, (int32_t)item->current_anim_state,
				        (int32_t)(item->anim_number - objects[item->object_number].anim_index));
			}
		}
	} else {
		// 0x1000a121
		AI_INFO lara_info;
		if (mafia->enemy == lara_item) {
			lara_info.angle = info.angle;
			lara_info.distance = info.distance;
		} else {
			const int32_t lx = lara_item->pos.x_pos - item->pos.x_pos;
			const int32_t lz = lara_item->pos.z_pos - item->pos.z_pos;
			lara_info.angle = (int16_t)(phd_atan(lz, lx) - item->pos.y_rot);
			lara_info.distance = (abs(lx) > 32000 || abs(lz) > 32000) ? 0x7fffffff : lz * lz + lx * lx;
		}

		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, mafia->maximum_turn);

		const int16_t state = item->current_anim_state, goal_in = item->goal_anim_state;
		const int16_t turn_in = mafia->maximum_turn, flags_in = mafia->flags, yrot_in = item->pos.y_rot;
		const int16_t lara_hp_in = lara_item->hit_points;
		const uint32_t ai_in = item->ai_bits, meshswap_in = item->meshswap_meshbits;
		const int32_t enemy_in = mafia->enemy == lara_item ? -2 : mafia->enemy ? mafia->enemy->object_number : -1;
		const int32_t anim_rel = item->anim_number - objects[item->object_number].anim_index;
		const int32_t frame_rel = item->frame_number - anims[item->anim_number].frame_base;
		const bool last_frame = item->frame_number == anims[item->anim_number].frame_end;
		const int32_t hit_in = item->hit_status;
		int32_t visible = -1, alert = 0, targetable = -1, aiguard = -1, hit_a = -1, hit_b = -1, jumped = 0;
		int16_t damage = 0;

		// 0x1000a1c3: who saw Lara, with Lara as the enemy for TargetVisible.
		ITEM_INFO *enemy = mafia->enemy;
		mafia->enemy = lara_item;
		bool seen = (lara_info.distance < TSGUARD_ALERT_RANGE && lara_item->speed > 20) || item->hit_status;
		if (!seen) {
			visible = TargetVisible(item, &lara_info) ? 1 : 0;
			seen = visible != 0;
		}
		if (seen) {
			AlertAllGuards(item_number);
			alert = 1;
		}
		mafia->enemy = enemy;

		const bool angle_ahead = info.angle >= -0x5000 && info.angle <= 0x5000; // `(u16)(angle + 0x5000) <= 0xa000`
		const auto jump = [&](int32_t rel) { // 0x1000a5c8 / 0x1000a656
			mafia->maximum_turn = 0;
			if (NGTokyoSUGuardSetAnim(item, rel)) {
				item->current_anim_state = TSGUARD_STATE_JUMP_START;
				item->goal_anim_state = jump2 ? TSGUARD_STATE_JUMP2 : TSGUARD_STATE_JUMP1;
				mafia->LOT.is_jumping = 1;
				jumped = rel;
			}
		};
		// Targetable, within 4 blocks or out of the enemy's zone (5, 7 and the idle).
		const auto attack = [&]() {
			targetable = Targetable(item, &info) ? 1 : 0;
			return targetable && (info.distance < TSGUARD_ATTACK_RANGE || info.zone_number != info.enemy_zone);
		};

		switch (state) {
			case TSMAFIA2_STATE_IDLE: // 0x1000a236
				mafia->LOT.is_jumping = 0;
				mafia->maximum_turn = 0;
				mafia->flags = 0;
				head = info.angle;
				if (info.ahead && !(item->ai_bits & GUARD)) {
					torso_y = info.angle >> 1;
					torso_x = info.x_angle;
				}
				if (item->ai_bits & GUARD) {
					head = AIGuard(mafia);
					aiguard = head;
				} else if (item->meshswap_meshbits == TSMAFIA2_SWAP_HOLSTERED) {
					item->goal_anim_state = angle_ahead ? TSMAFIA2_STATE_SWAP_GUNS : TSMAFIA2_STATE_TURN180;
				} else if ((targetable = Targetable(item, &info) ? 1 : 0)) {
					item->goal_anim_state = (info.distance < TSGUARD_ATTACK_RANGE ||
					                         info.zone_number != info.enemy_zone) ? TSMAFIA2_STATE_AIM
					                                                              : TSMAFIA2_STATE_WALK;
				} else if (item->ai_bits & PATROL1) {
					item->goal_anim_state = TSMAFIA2_STATE_WALK;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_STAND_ANIM_REL);
				} else if (mafia->mood == BORED_MOOD) {
					item->goal_anim_state = TSMAFIA2_STATE_IDLE;
				} else if (info.distance >= TSGUARD_WALK_RANGE) {
					item->goal_anim_state = TSMAFIA2_STATE_RUN;
				} else {
					item->goal_anim_state = TSMAFIA2_STATE_WALK;
				}
				break;

			case TSMAFIA2_STATE_TURN180: // 0x1000a374
			case TSMAFIA2_STATE_TURN180_AIM:
				mafia->maximum_turn = 0;
				item->pos.y_rot += info.angle >= 0 ? -TSGUARD_TURN_AIM : TSGUARD_TURN_AIM;
				if (item->frame_number == anims[item->anim_number].frame_base + TSMAFIA2_SWAP_FRAME &&
				    item->meshswap_meshbits == TSMAFIA2_SWAP_HOLSTERED) {
					item->meshswap_meshbits = TSMAFIA2_SWAP_DRAWN;
				} else if (item->frame_number == anims[item->anim_number].frame_end) {
					item->pos.y_rot += (int16_t)0x8000;
				}
				break;

			case TSMAFIA2_STATE_FIRE: { // 0x1000a3e9
				const int16_t half = info.angle >> 1;
				torso_y = head = half;
				if (info.ahead)
					torso_x = info.x_angle;
				mafia->maximum_turn = 0;
				NGTokyoSUGuardAim(item, info.angle);
				if (!mafia->flags) {
					damage = word1 != -1 ? word1 : TSMAFIA2_DAMAGE;
					hit_a = ShotLara(item, &info, &gun_a, head, damage) ? 1 : 0; // its answer: Lara in reach
					hit_b = ShotLara(item, &info, &gun_b, head, damage) ? 1 : 0;
					mafia->flags = 1;
					item->fired_weapon = 4;   // `mov dword [item + 0x32], 0x30004`
					item->item_flags[0] = 3;  // both guns flash (NGTokyoSUGunFlashBite)
				}
				break;
			}

			case TSMAFIA2_STATE_AIM: // 0x1000a4b1
				torso_y = head = info.angle >> 1;
				mafia->maximum_turn = 0;
				mafia->flags = 0;
				if (info.ahead)
					torso_x = info.x_angle;
				NGTokyoSUGuardAim(item, info.angle);
				if ((targetable = Targetable(item, &info) ? 1 : 0))
					item->goal_anim_state = TSMAFIA2_STATE_FIRE;
				else if (angle_ahead)
					item->goal_anim_state = TSMAFIA2_STATE_IDLE;
				else
					item->goal_anim_state = TSMAFIA2_STATE_TURN180_AIM;
				break;

			case TSMAFIA2_STATE_WALK: // 0x1000a550
				mafia->LOT.is_jumping = 0;
				mafia->maximum_turn = TSGUARD_TURN_WALK;
				if (attack()) {
					item->goal_anim_state = TSMAFIA2_STATE_AIM;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_STAND_ANIM_REL);
				} else if (info.distance < TSGUARD_CLOSE_RANGE) {
					item->goal_anim_state = TSMAFIA2_STATE_IDLE;
				} else if (info.distance > TSGUARD_WALK_RANGE) {
					item->goal_anim_state = TSMAFIA2_STATE_RUN;
				}
				break;

			case TSMAFIA2_STATE_RUN: // 0x1000a5e5
				mafia->LOT.is_jumping = 0;
				mafia->maximum_turn = TSGUARD_TURN_RUN;
				if (attack()) {
					item->goal_anim_state = TSMAFIA2_STATE_AIM;
				} else if (jump1 || jump2) {
					jump(TSGUARD_JUMP_RUN_ANIM_REL);
				} else if (info.distance < TSGUARD_WALK_RANGE) {
					item->goal_anim_state = TSMAFIA2_STATE_WALK;
				}
				break;

			case TSMAFIA2_STATE_SWAP_GUNS: // 0x1000a6c1
				mafia->maximum_turn = 0;
				item->pos.y_rot += info.angle >= 0 ? TSGUARD_TURN_AIM : -TSGUARD_TURN_AIM;
				if (item->frame_number == anims[item->anim_number].frame_base + TSMAFIA2_SWAP_FRAME &&
				    item->meshswap_meshbits == TSMAFIA2_SWAP_HOLSTERED) {
					item->meshswap_meshbits = TSMAFIA2_SWAP_DRAWN;
				}
				break;

			default: // 6, 8..31 but 7, 33..36: the tail
				break;
		}

		if (trace) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Mafia 2 %d decides: state %d goal_in %d ai_bits %#x enemy %d "
			        "mood %d ahead %d distance %d angle %d x_angle %d zones %d/%d lara_angle %d lara_distance %d "
			        "lara_speed %d hit %d visible %d alert %d box_same %d y %d h %d/%d/%d flags_in %d turn_in %d "
			        "anim_rel %d frame_rel %d last %d meshswap_in %#x targetable %d aiguard %d yrot_in %d word1 %d "
			        "-> goal %d turn %d flags %d torso %d/%d head %d yrot %d fired %d item_flags0 %d shots %d/%d "
			        "damage %d lara_hp %d -> %d meshswap %#x jumped %d state %d jumping %d\n",
			        (uint32_t)GlobalCounter, item_number, (int32_t)state, (int32_t)goal_in, ai_in, enemy_in,
			        (int32_t)mafia->mood, (int32_t)info.ahead, info.distance, (int32_t)info.angle,
			        (int32_t)info.x_angle, (int32_t)info.zone_number, (int32_t)info.enemy_zone,
			        (int32_t)lara_info.angle, lara_info.distance, (int32_t)lara_item->speed, hit_in, visible, alert,
			        same_box ? 1 : 0, y, h[0], h[1], h[2], (int32_t)flags_in, (int32_t)turn_in, anim_rel, frame_rel,
			        last_frame ? 1 : 0, meshswap_in, targetable, aiguard, (int32_t)yrot_in, (int32_t)word1,
			        (int32_t)item->goal_anim_state, (int32_t)mafia->maximum_turn, (int32_t)mafia->flags,
			        (int32_t)torso_y, (int32_t)torso_x, (int32_t)head, (int32_t)item->pos.y_rot,
			        (int32_t)item->fired_weapon, (int32_t)item->item_flags[0], hit_a, hit_b, (int32_t)damage,
			        (int32_t)lara_hp_in, (int32_t)lara_item->hit_points, (uint32_t)item->meshswap_meshbits, jumped,
			        (int32_t)item->current_anim_state, (int32_t)mafia->LOT.is_jumping);
		}
	}

	// 0x1000a7a9: the tail.
	if (item->fired_weapon) {
		for (int32_t k = 0; k < 2; k++) {
			const BITE_INFO *gun = k ? &gun_b : &gun_a;
			PHD_VECTOR pos;
			pos.x = gun->x;
			pos.y = gun->y;
			pos.z = gun->z;
			GetJointAbsPosition(item, &pos, gun->mesh_num);
			TriggerDynamic(pos.x, pos.y, pos.z, 2 * item->fired_weapon + 10, 192, 128, 32);
		}
	}
	CreatureJoint(item, 0, torso_y);
	CreatureJoint(item, 1, torso_x);
	CreatureJoint(item, 2, head);

	const int16_t st = item->current_anim_state;
	if (st >= TSGUARD_STATE_VAULT2 || st == TSMAFIA2_STATE_DEATH1 || st == TSMAFIA2_STATE_DEATH2) {
		CreatureAnimation(item_number, angle, 0);
	} else {
		// 0x1000a8b0 - its answer is the Blue Guard's (NGTokyoSUVaultAnswer).
		const int32_t vault = CreatureVault(item_number, angle, 0, 0x100);
		int32_t rel = -1;
		int16_t vstate = 0;
		switch (vault) {
			case -4: rel = TSGUARD_DROP4_ANIM_REL;      vstate = TSGUARD_STATE_DROP4; break;
			case -3: rel = TSGUARD_DROP4_ANIM_REL + 1;  vstate = TSGUARD_STATE_DROP3; break;
			case -2: rel = TSGUARD_DROP4_ANIM_REL + 2;  vstate = TSGUARD_STATE_DROP2; break;
			case 2:  rel = TSGUARD_VAULT2_ANIM_REL;     vstate = TSGUARD_STATE_VAULT2; break;
			case 3:  rel = TSGUARD_VAULT2_ANIM_REL + 1; vstate = TSGUARD_STATE_VAULT3; break;
			case 4:  rel = TSGUARD_VAULT2_ANIM_REL + 2; vstate = TSGUARD_STATE_VAULT4; break;
			default: break;
		}
		if (rel >= 0) {
			mafia->maximum_turn = 0;
			if (NGTokyoSUGuardSetAnim(item, rel))
				item->current_anim_state = vstate;
			if (trace) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u Mafia 2 %d vault %d -> anim rel %d state %d\n",
				        (uint32_t)GlobalCounter, item_number, vault, rel, (int32_t)vstate);
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && GlobalCounter % 15 == 0) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: Mafia 2 %d gc=%u state %d goal %d anim rel %d hp %d lara_hp %d meshswap %#x "
		        "at (%d,%d,%d) room %d\n", item_number, (uint32_t)GlobalCounter, (int32_t)item->current_anim_state,
		        (int32_t)item->goal_anim_state, (int32_t)(item->anim_number - objects[item->object_number].anim_index),
		        (int32_t)item->hit_points, (int32_t)lara_item->hit_points, (uint32_t)item->meshswap_meshbits,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number);
	}

	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The lion and the lioness (customize NPC types 0x40 "Lion" and 0x48
// "Lioness"). One control for both - 0x100084a0 in the 2019 build (Kitten,
// Lair of the Monkey King), setups 0x10008830 / 0x100089b0 - and it is TR1's
// LionControl, instruction for instruction: the same seven states, ranges,
// chances, touch mask and bite. Transcribed in log 776. Three things are the
// plugin's own: the two damage amounts come from the type's record (words 1
// and 2, with TR1's 150 / 250 as fallbacks), the pounce state sets the run's
// turn rate, and the run's tilt is passed on to CreatureAnimation as well.
// The puma (0x98, log 845) uses the same control with its own death
// animations (rel 4 and 5 - the one type test in the control, 0x1000859a) and
// the lioness's setup with 45 hit points (K 0x10008b30). The same in the two
// later builds, which also leave the puma out of the cats' new "hit" sound
// (ABC 0x100087fd: `cmp bx, 0x98 / je`). No installed level declares it.
//
// States - the level's own graph agrees (tr4_anims.py, Monkey.tr4 slots 447
// and 449: rel 0 is STOP, rel 7 and 8 are the two deaths and carry ACMD_KILL):
#define TSLION_STATE_STOP      1
#define TSLION_STATE_WALK      2
#define TSLION_STATE_RUN       3
#define TSLION_STATE_ATTACK1   4   // the pounce
#define TSLION_STATE_DEATH     5
#define TSLION_STATE_WARNING   6   // the roar
#define TSLION_STATE_ATTACK2   7   // the bite
#define TSLION_DEATH_ANIM_REL  7   // or 8, picked at random
#define TSPUMA_DEATH_ANIM_REL  4   // or 5
#define TSLION_TOUCH           0x380066
#define TSLION_TURN_WALK       0x16c    // 2 deg/frame
#define TSLION_TURN_RUN        0x38e    // 5 deg/frame
#define TSLION_POUNCE_RANGE    0x100000 // squared (1024)
#define TSLION_ROAR_CHANCE     0x80     // of GetRandomControl()'s 0..0x7fff
#define TSLION_RADIUS          341      // DLL setup field, offset 0x2c
#define TSLION_PIVOT           400      // DLL setup field, offset 0x2a
#define TSLION_SHADOW          128      // DLL setup field, offset 0x2e
#define TSLION_DEFAULT_HP      30       // 0x1e at 0x100088e9
#define TSLIONESS_DEFAULT_HP   25       // 0x19 at 0x10008a69
#define TSPUMA_DEFAULT_HP      45       // 0x2d at 0x10008beb (ABC 0x10008e31, Cleopatra 0x10008ed1)
#define TSLION_DEFAULT_DAMAGE_POUNCE 150 // word 1 (0x96 at 0x10008757)
#define TSLION_DEFAULT_DAMAGE_BITE   250 // word 2 (0xfa at 0x100087aa)

// The DLL's own BITE_INFO at 0x1001b130 - TR1's lion bite.
static BITE_INFO tokyosu_lion_bite = { -2, -10, 132, 21 };

// T4P_DEBUG_TOKYOSU_AI=1: one line a frame for a lion, ape or yeti - what the
// AI saw (zones, distance, mood), which is what its state choice hangs on.
static void NGTokyoSUTraceAI(const char *name, int16_t item_number, const AI_INFO *info) {
	if (!T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		return;
	}
	const ITEM_INFO *item = &items[item_number];
	const CREATURE_INFO *creature = (const CREATURE_INFO*)item->data;
	fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u %s %d state %d mood %d zone %d enemy_zone %d box %d lara_box %d "
	        "distance %d ahead %d bite %d angle %d flags %d turn %d\n",
	        (uint32_t)GlobalCounter, name, item_number, item->current_anim_state, (int32_t)creature->mood,
	        (int32_t)info->zone_number, (int32_t)info->enemy_zone, (int32_t)item->box_number,
	        (int32_t)lara_item->box_number, info->distance, (int32_t)info->ahead, (int32_t)info->bite,
	        (int32_t)info->angle, (int32_t)creature->flags, (int32_t)creature->maximum_turn);
}

static void NGTokyoSULionControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's: an NPC woken by another path than
	// TO_OBJECT may have no AI slot yet; take it on the first tick.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return; // no free slot this frame; retry next
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const int32_t family = TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[item->object_number] - 1);
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, (uint16_t)family);
	const int16_t dmg_pounce = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSLION_DEFAULT_DAMAGE_POUNCE;
	const int16_t dmg_bite   = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSLION_DEFAULT_DAMAGE_BITE;

	CREATURE_INFO *lion = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0, tilt = 0;

	if (item->hit_points <= 0) {
		// 0x10008543: one of two death animations, by a coin toss.
		if (item->current_anim_state != TSLION_STATE_DEATH) {
			item->current_anim_state = TSLION_STATE_DEATH;
			item->anim_number = objects[item->object_number].anim_index + (int16_t)(GetRandomControl() / 0x4000) +
			                    (family == 0x98 ? TSPUMA_DEATH_ANIM_REL : TSLION_DEATH_ANIM_REL);
			item->frame_number = anims[item->anim_number].frame_base;
		}
	} else {
		// 0x100085c7
		lion->enemy = lara_item;   // port convention (see above)
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, lion->maximum_turn);
		NGTokyoSUTraceAI("lion", item_number, &info);

		// The two later builds: the type's word-1 sound in every frame a shot hits it, but not for the puma (ABC 0x100087fd, Cleopatra
		// 0x1000889d; log 1310).
		if (item->hit_status && family != 0x98 && NGTokyoSUPluginBuild() != TOKYOSU_BUILD_2019) {
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		}

		switch (item->current_anim_state) {
			case TSLION_STATE_STOP:
				lion->maximum_turn = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (lion->mood == BORED_MOOD) {
					item->goal_anim_state = TSLION_STATE_WALK;
				} else if (info.ahead && (item->touch_bits & TSLION_TOUCH)) {
					item->goal_anim_state = TSLION_STATE_ATTACK2;
				} else if (info.ahead && info.distance < TSLION_POUNCE_RANGE) {
					item->goal_anim_state = TSLION_STATE_ATTACK1;
				} else {
					item->goal_anim_state = TSLION_STATE_RUN;
				}
				break;

			case TSLION_STATE_WALK:
				lion->maximum_turn = TSLION_TURN_WALK;
				if (lion->mood != BORED_MOOD) {
					item->goal_anim_state = TSLION_STATE_STOP;
				} else if (GetRandomControl() < TSLION_ROAR_CHANCE) {
					item->goal_anim_state = TSLION_STATE_STOP;
					item->required_anim_state = TSLION_STATE_WARNING;
				}
				break;

			case TSLION_STATE_RUN:
				tilt = angle;
				lion->maximum_turn = TSLION_TURN_RUN;
				if (lion->mood == BORED_MOOD) {
					item->goal_anim_state = TSLION_STATE_STOP;
				} else if (info.ahead && info.distance < TSLION_POUNCE_RANGE) {
					item->goal_anim_state = TSLION_STATE_STOP;
				} else if ((item->touch_bits & TSLION_TOUCH) && info.ahead) {
					item->goal_anim_state = TSLION_STATE_STOP;
				} else if (lion->mood != ESCAPE_MOOD && GetRandomControl() < TSLION_ROAR_CHANCE) {
					item->goal_anim_state = TSLION_STATE_STOP;
					item->required_anim_state = TSLION_STATE_WARNING;
				}
				break;

			case TSLION_STATE_ATTACK1:
				lion->maximum_turn = TSLION_TURN_RUN; // 0x1000872a - not in TR1
				if (!item->required_anim_state && (item->touch_bits & TSLION_TOUCH)) {
					lara_item->hit_points -= dmg_pounce;
					lara_item->hit_status = 1;
					item->required_anim_state = TSLION_STATE_STOP;
				}
				break;

			case TSLION_STATE_ATTACK2:
				if (!item->required_anim_state && (item->touch_bits & TSLION_TOUCH)) {
					CreatureEffect(item, &tokyosu_lion_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_bite;
					lara_item->hit_status = 1;
					item->required_anim_state = TSLION_STATE_STOP;
				}
				break;

			default:
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, tilt);

	// Port convention: latch after_death and reveal the drop when the death
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The ape (customize NPC type 0x50, DLL name "Ape"). Control 0x10002cb0, setup
// 0x10003150 in the 2019 build - TR1's ApeControl: the chest-beating displays,
// the two sideways hops that turn it a quarter and turn it back afterwards,
// one attack. Transcribed in log 776. What the plugin changed:
//   * the climb is tomb4's CreatureVault(item, angle, 2, 75) in place of TR1's
//     own vault routine, and ANY result other than 0 starts the climb
//     animation (rel 19, state 11) - a drop of four clicks included;
//   * the mood is taken "violent" (TR1: not);
//   * STOP and the attack set a turn rate, the damage is the type's word 1
//     (fallback TR1's 200).
// TR1's slip is kept as the DLL has it: the test that undoes a LEFT hop reads
// the ITEM's flags (+0x28) where it means the creature's, so the hop to the
// left is undone only while the item's flag word happens to carry bit 2.
//
// States (tr4_anims.py, Monkey.tr4 slot 451: rel 0 is STOP, rel 7 / 8 the two
// deaths with ACMD_KILL, rel 19 the climb with its SETPOS(0,-512,242)):
#define TSAPE_STATE_STOP       1
#define TSAPE_STATE_WALK       2   // no case in the control
#define TSAPE_STATE_RUN        3
#define TSAPE_STATE_ATTACK     4
#define TSAPE_STATE_DEATH      5
#define TSAPE_STATE_WARNING1   6
#define TSAPE_STATE_WARNING2   7
#define TSAPE_STATE_RUN_LEFT   8
#define TSAPE_STATE_RUN_RIGHT  9
#define TSAPE_STATE_JUMP       10
#define TSAPE_STATE_VAULT      11
#define TSAPE_DEATH_ANIM_REL   7   // or 8, picked at random
#define TSAPE_VAULT_ANIM_REL   19
#define TSAPE_FLAG_ATTACK      1   // creature->flags: Lara came close or shot it - no more displays
#define TSAPE_FLAG_TURN_L      2
#define TSAPE_FLAG_TURN_R      4
#define TSAPE_TOUCH            0xff00
#define TSAPE_TURN_RUN         0x38e    // 5 deg/frame
#define TSAPE_ATTACK_RANGE     0x2d244  // squared (430)
#define TSAPE_PANIC_RANGE      0x400000 // squared (2048)
#define TSAPE_JUMP_CHANCE      0xa0
#define TSAPE_WARNING1_CHANCE  0x140
#define TSAPE_WARNING2_CHANCE  0x1e0
#define TSAPE_RUN_LEFT_CHANCE  0x2f0
#define TSAPE_VAULT_SHIFT      75
#define TSAPE_RADIUS           341      // DLL setup field, offset 0x2c
#define TSAPE_PIVOT            250      // DLL setup field, offset 0x2a
#define TSAPE_SHADOW           128      // DLL setup field, offset 0x2e
#define TSAPE_DEFAULT_HP       22       // 0x16 at 0x10003209
#define TSAPE_DEFAULT_DAMAGE   200      // word 1 (0xc8 at 0x1000303d)

// The DLL's own BITE_INFO at 0x1001b210 - TR1's ape bite.
static BITE_INFO tokyosu_ape_bite = { 0, -19, 75, 15 };

// 0x10002e0c and again at 0x1000309c: a sideways hop turned the ape a
// quarter; put it back.
static void NGTokyoSUApeUndoHop(ITEM_INFO *item, CREATURE_INFO *ape) {
	if (ape->flags & TSAPE_FLAG_TURN_L) {
		item->pos.y_rot -= 0x4000;
		ape->flags &= ~TSAPE_FLAG_TURN_L;
	} else if (item->flags & TSAPE_FLAG_TURN_R) { // the ITEM's flags - TR1's slip, in the DLL too
		item->pos.y_rot += 0x4000;
		ape->flags &= ~TSAPE_FLAG_TURN_R;
	}
}

static void NGTokyoSUApeControl(int16_t item_number) {
	// Cleopatra's build (0x10002ec0, log 1310) runs to the side without the two quarter turns, and climbs only what is two clicks high.
	const bool late = NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE;
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_APE);
	const int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSAPE_DEFAULT_DAMAGE;

	CREATURE_INFO *ape = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0;

	if (item->hit_points <= 0) {
		// 0x10002d38
		if (item->current_anim_state != TSAPE_STATE_DEATH) {
			item->current_anim_state = TSAPE_STATE_DEATH;
			item->anim_number = objects[item->object_number].anim_index + (int16_t)(GetRandomControl() / 0x4000) +
			                    TSAPE_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
		}
	} else {
		// 0x10002d8e
		ape->enemy = lara_item;   // port convention
		CreatureAIInfo(item, &info);
		if (info.ahead)
			head = info.angle;
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, ape->maximum_turn);
		NGTokyoSUTraceAI("ape", item_number, &info);

		if (item->hit_status || info.distance < TSAPE_PANIC_RANGE)
			ape->flags |= TSAPE_FLAG_ATTACK;

		switch (item->current_anim_state) {
			case TSAPE_STATE_STOP:
				ape->maximum_turn = 0;
				if (!late)
					NGTokyoSUApeUndoHop(item, ape);
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (info.bite && info.distance < TSAPE_ATTACK_RANGE) {
					item->goal_anim_state = TSAPE_STATE_ATTACK;
				} else if (!(ape->flags & TSAPE_FLAG_ATTACK) && info.zone_number == info.enemy_zone && info.ahead) {
					const int16_t random = (int16_t)(GetRandomControl() >> 5);
					if (random < TSAPE_JUMP_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_JUMP;
					} else if (random < TSAPE_WARNING1_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_WARNING1;
					} else if (random < TSAPE_WARNING2_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_WARNING2;
					} else if (random < TSAPE_RUN_LEFT_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_RUN_LEFT;
						ape->maximum_turn = 0;
					} else {
						item->goal_anim_state = TSAPE_STATE_RUN_RIGHT;
						ape->maximum_turn = 0;
					}
				} else {
					item->goal_anim_state = TSAPE_STATE_RUN;
				}
				break;

			case TSAPE_STATE_RUN:
				ape->maximum_turn = TSAPE_TURN_RUN;
				// `(uint16_t)(angle + 0x1ffd) <= 0x3ffa`: Lara within 45 degrees
				// ahead of an ape nothing has provoked yet - it stops to display.
				if (!ape->flags && (uint16_t)(info.angle + 0x1ffd) <= 0x3ffa) {
					item->goal_anim_state = TSAPE_STATE_STOP;
				} else if (info.ahead && (item->touch_bits & TSAPE_TOUCH)) {
					item->goal_anim_state = TSAPE_STATE_STOP;
					item->required_anim_state = TSAPE_STATE_ATTACK;
				} else if (ape->mood != ESCAPE_MOOD) {
					const int16_t random = (int16_t)GetRandomControl();
					if (random < TSAPE_JUMP_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_STOP;
						item->required_anim_state = TSAPE_STATE_JUMP;
					} else if (random < TSAPE_WARNING1_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_STOP;
						item->required_anim_state = TSAPE_STATE_WARNING1;
					} else if (random < TSAPE_WARNING2_CHANCE) {
						item->goal_anim_state = TSAPE_STATE_STOP;
						item->required_anim_state = TSAPE_STATE_WARNING2;
					}
				}
				break;

			case TSAPE_STATE_RUN_LEFT:
				if (!late && !(ape->flags & TSAPE_FLAG_TURN_R)) {
					item->pos.y_rot -= 0x4000;
					ape->flags |= TSAPE_FLAG_TURN_R;
				}
				item->goal_anim_state = TSAPE_STATE_STOP;
				break;

			case TSAPE_STATE_RUN_RIGHT:
				if (!late && !(ape->flags & TSAPE_FLAG_TURN_L)) {
					item->pos.y_rot += 0x4000;
					ape->flags |= TSAPE_FLAG_TURN_L;
				}
				item->goal_anim_state = TSAPE_STATE_STOP;
				break;

			case TSAPE_STATE_ATTACK:
				ape->maximum_turn = TSAPE_TURN_RUN; // 0x10003003 - not in TR1
				if (!item->required_anim_state && (item->touch_bits & TSAPE_TOUCH)) {
					CreatureEffect(item, &tokyosu_ape_bite, DoBloodSplat);
					lara_item->hit_points -= dmg;
					lara_item->hit_status = 1;
					item->required_anim_state = TSAPE_STATE_STOP;
				}
				break;

			default:
				break;
		}
	}

	CreatureJoint(item, 0, head);

	if (item->current_anim_state == TSAPE_STATE_VAULT) {
		// 0x10003078: climbing - animate and nothing else.
		CreatureAnimation(item_number, angle, 0);
	} else {
		// 0x1000309c
		if (!late)
			NGTokyoSUApeUndoHop(item, ape);
		const int32_t vault = CreatureVault(item_number, angle, 2, TSAPE_VAULT_SHIFT);
		if (late ? vault == 2 : vault != 0) {
			item->current_anim_state = TSAPE_STATE_VAULT;
			item->anim_number = objects[item->object_number].anim_index + TSAPE_VAULT_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			ape->maximum_turn = 0;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u ape item %d climbs at (%d,%d,%d)\n", (uint32_t)GlobalCounter,
				        item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			}
		}
	}

	// Port convention: latch after_death and reveal the drop.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The yeti (customize NPC type 0x160, DLL name "Yeti"). Control 0x10014b30,
// setup 0x100153c0 in the 2019 build - TR2's YetiControl with its three
// attacks, two idle poses and the climbs of two, three and four clicks.
// Transcribed in log 776 from the DLL, not from TR2's source: the plugin's
// STOP picks its attack by distance and angle alone (TR2 rolls a die), and
// the three damage amounts are the type's words 1..3 (fallbacks 100 / 150 /
// 200; Lair of the Monkey King's record says 150 / 200 / 250, hit points 150).
//
// THE KILL SCENE (0x10015165): when a hit of this frame leaves Lara dead and
// the script gives the type an extra word 0 (Customize 7), the yeti takes her
// into CreatureKill(item, 36, 14, word0) - its animation 36, her animation
// word0 - and the plugin's own camera frames it (NGTokyoSUAfterLaraDeathState).
// Lair of the Monkey King gives the type no such record, so Lara just dies.
//
// States (tr4_anims.py, Monkey.tr4 slot 445; rel 0, the placement animation,
// is state 4 and runs on into the STOP loop, rel 19):
#define TSYETI_STATE_RUN       1
#define TSYETI_STATE_STOP      2
#define TSYETI_STATE_WALK      3
#define TSYETI_STATE_ATTACK1   4
#define TSYETI_STATE_ATTACK2   5
#define TSYETI_STATE_ATTACK3   6   // from the run
#define TSYETI_STATE_WAIT1     7
#define TSYETI_STATE_DEATH     8
#define TSYETI_STATE_WAIT2     9
#define TSYETI_STATE_CLIMB1    10  // two clicks
#define TSYETI_STATE_CLIMB2    11  // three
#define TSYETI_STATE_CLIMB3    12  // four
#define TSYETI_STATE_FALL      13  // four clicks down
#define TSYETI_STATE_KILL      14
#define TSYETI_DEATH_ANIM_REL  31  // carries ACMD_KILL
#define TSYETI_CLIMB3_ANIM_REL 32
#define TSYETI_CLIMB2_ANIM_REL 33
#define TSYETI_CLIMB1_ANIM_REL 34
#define TSYETI_FALL_ANIM_REL   35
#define TSYETI_KILL_ANIM_REL   36
#define TSYETI_TOUCH_R         0x3800
#define TSYETI_TOUCH_L         0x700
#define TSYETI_TURN_WALK       0x2d8    // 4 deg/frame
#define TSYETI_TURN_RUN        0x444    // 6 deg/frame
#define TSYETI_VAULT_SHIFT     300
#define TSYETI_RADIUS          128      // DLL setup field, offset 0x2c
#define TSYETI_PIVOT           100      // DLL setup field, offset 0x2a
#define TSYETI_SHADOW          128      // DLL setup field, offset 0x2e
#define TSYETI_DEFAULT_HP      30       // 0x1e at 0x1001548a
#define TSYETI_DEFAULT_DAMAGE1 100      // word 1 (0x64 at 0x10015052)
#define TSYETI_DEFAULT_DAMAGE2 150      // word 2 (0x96 at 0x100150d4)
#define TSYETI_DEFAULT_DAMAGE3 200      // word 3 (0xc8 at 0x1001513f)

// The DLL's own BITE_INFOs at 0x1001b010 / 0x1001b020 - TR2's yeti hands.
static BITE_INFO tokyosu_yeti_bite_r = { 12, 101, 19, 13 };
static BITE_INFO tokyosu_yeti_bite_l = { 12, 101, 19, 10 };

static void NGTokyoSUYetiControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_YETI);
	const int16_t dmg1 = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSYETI_DEFAULT_DAMAGE1;
	const int16_t dmg2 = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSYETI_DEFAULT_DAMAGE2;
	const int16_t dmg3 = (decl && decl->damage[2] >= 0) ? decl->damage[2] : TSYETI_DEFAULT_DAMAGE3;

	CREATURE_INFO *yeti = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t angle = 0, head = 0, body = 0;
	const bool lara_alive = lara_item->hit_points > 0;
	bool skip_kill_test = false;
	int16_t damage = -1; // set by an attack that lands this frame

	if (item->hit_points <= 0) {
		// 0x10014c33
		if (item->current_anim_state != TSYETI_STATE_DEATH) {
			item->anim_number = objects[item->object_number].anim_index + TSYETI_DEATH_ANIM_REL;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = TSYETI_STATE_DEATH;
		}
	} else {
		// 0x10014c73
		yeti->enemy = lara_item;   // port convention
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, yeti->maximum_turn);
		NGTokyoSUTraceAI("yeti", item_number, &info);

		const int32_t abs_angle = info.angle < 0 ? -(int32_t)info.angle : (int32_t)info.angle;

		switch (item->current_anim_state) {
			case TSYETI_STATE_STOP:
				if (info.ahead)
					head = info.angle;
				yeti->maximum_turn = 0;
				yeti->flags = 0;
				if (yeti->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSYETI_STATE_RUN;
				} else if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (yeti->mood == BORED_MOOD) {
					const int32_t random = GetRandomControl();
					if (random < 0x100 || !lara_alive) {
						item->goal_anim_state = TSYETI_STATE_WAIT1;
					} else if (random < 0x200) {
						item->goal_anim_state = TSYETI_STATE_WAIT2;
					} else if (random < 0x300) {
						item->goal_anim_state = TSYETI_STATE_WALK;
					}
				} else if (info.ahead && info.distance < 0x10000) {
					item->goal_anim_state = TSYETI_STATE_ATTACK2;
				} else if (info.ahead && info.distance < 0x40000 && abs_angle < 0x2aa8) {
					item->goal_anim_state = TSYETI_STATE_ATTACK1;
				} else if (yeti->mood == STALK_MOOD) {
					item->goal_anim_state = TSYETI_STATE_WALK;
				} else {
					item->goal_anim_state = TSYETI_STATE_RUN;
				}
				break;

			case TSYETI_STATE_WAIT1:
				if (info.ahead)
					head = info.angle;
				if (yeti->mood == ESCAPE_MOOD || item->hit_status) {
					item->goal_anim_state = TSYETI_STATE_STOP;
				} else if (yeti->mood == BORED_MOOD) {
					if (!lara_alive) {
						// 0x10014dd7 jumps past the kill test - which could not
						// pass anyway, it asks for a Lara alive at the frame's start.
						skip_kill_test = true;
					} else {
						const int32_t random = GetRandomControl();
						if (random < 0x100) {
							item->goal_anim_state = TSYETI_STATE_STOP;
						} else if (random < 0x200) {
							item->goal_anim_state = TSYETI_STATE_WAIT2;
						} else if (random < 0x300) {
							item->goal_anim_state = TSYETI_STATE_STOP;
							item->required_anim_state = TSYETI_STATE_WALK;
						}
					}
				} else if (GetRandomControl() < 0x200) {
					item->goal_anim_state = TSYETI_STATE_STOP;
				}
				break;

			case TSYETI_STATE_WAIT2:
				if (info.ahead)
					head = info.angle;
				if (yeti->mood == ESCAPE_MOOD || item->hit_status) {
					item->goal_anim_state = TSYETI_STATE_STOP;
				} else if (yeti->mood == BORED_MOOD) {
					const int32_t random = GetRandomControl();
					if (random < 0x100 || !lara_alive) {
						item->goal_anim_state = TSYETI_STATE_WAIT1;
					} else if (random < 0x200) {
						item->goal_anim_state = TSYETI_STATE_STOP;
					} else if (random < 0x300) {
						item->goal_anim_state = TSYETI_STATE_STOP;
						item->required_anim_state = TSYETI_STATE_WALK;
					}
				} else if (GetRandomControl() < 0x200) {
					item->goal_anim_state = TSYETI_STATE_STOP;
				}
				break;

			case TSYETI_STATE_WALK:
				if (info.ahead)
					head = info.angle;
				yeti->maximum_turn = TSYETI_TURN_WALK;
				if (yeti->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSYETI_STATE_RUN;
				} else if (yeti->mood == BORED_MOOD) {
					const int32_t random = GetRandomControl();
					if (random < 0x100 || !lara_alive) {
						item->goal_anim_state = TSYETI_STATE_STOP;
						item->required_anim_state = TSYETI_STATE_WAIT1;
					} else if (random < 0x200) {
						item->goal_anim_state = TSYETI_STATE_STOP;
						item->required_anim_state = TSYETI_STATE_WAIT2;
					} else if (random < 0x300) {
						item->goal_anim_state = TSYETI_STATE_STOP;
					}
				} else if (yeti->mood == ATTACK_MOOD) {
					if (info.ahead && info.distance < 0x190000) {
						item->goal_anim_state = TSYETI_STATE_STOP;
					} else if (info.distance > 0x400000) {
						item->goal_anim_state = TSYETI_STATE_RUN;
					}
				}
				break;

			case TSYETI_STATE_RUN:
				if (info.ahead)
					head = info.angle;
				yeti->maximum_turn = TSYETI_TURN_RUN;
				yeti->flags = 0;
				if (yeti->mood == ESCAPE_MOOD) {
					break;
				}
				if (yeti->mood == BORED_MOOD) {
					item->goal_anim_state = TSYETI_STATE_WALK;
				} else if (info.ahead && info.distance < 0x190000 && abs_angle < 0x1ffe) {
					item->goal_anim_state = TSYETI_STATE_STOP;
				} else if (info.ahead && info.distance < 0x400000) {
					item->goal_anim_state = TSYETI_STATE_ATTACK3;
				} else if (yeti->mood == STALK_MOOD) {
					item->goal_anim_state = TSYETI_STATE_WALK;
				}
				break;

			case TSYETI_STATE_ATTACK1:
				if (info.ahead)
					body = info.angle;
				if (!yeti->flags && (item->touch_bits & TSYETI_TOUCH_L)) {
					CreatureEffect(item, &tokyosu_yeti_bite_l, DoBloodSplat);
					damage = dmg1;
				}
				break;

			case TSYETI_STATE_ATTACK2:
				if (info.ahead)
					body = info.angle;
				yeti->maximum_turn = TSYETI_TURN_WALK;
				if (!yeti->flags && (item->touch_bits & (TSYETI_TOUCH_R | TSYETI_TOUCH_L))) {
					if (item->touch_bits & TSYETI_TOUCH_R)
						CreatureEffect(item, &tokyosu_yeti_bite_r, DoBloodSplat);
					if (item->touch_bits & TSYETI_TOUCH_L)
						CreatureEffect(item, &tokyosu_yeti_bite_l, DoBloodSplat);
					damage = dmg2;
				}
				break;

			case TSYETI_STATE_ATTACK3:
				if (info.ahead)
					body = info.angle;
				if (!yeti->flags && (item->touch_bits & (TSYETI_TOUCH_R | TSYETI_TOUCH_L))) {
					if (item->touch_bits & TSYETI_TOUCH_R)
						CreatureEffect(item, &tokyosu_yeti_bite_r, DoBloodSplat);
					if (item->touch_bits & TSYETI_TOUCH_L)
						CreatureEffect(item, &tokyosu_yeti_bite_l, DoBloodSplat);
					damage = dmg3;
				}
				break;

			default:
				break;
		}

		// 0x10015144: one hit per attack; STOP and RUN clear the latch.
		if (damage >= 0) {
			lara_item->hit_points -= damage;
			lara_item->hit_status = 1;
			yeti->flags = 1;
		}
	}

	// 0x10015165
	if (!skip_kill_test && lara_alive && lara_item->hit_points <= 0) {
		const int32_t lara_anim = NGTokyoSUSoundForSlot(item->object_number, TOKYOSU_WORD_KILL_ANIM);
		if (lara_anim != -1) {
			// The DLL does not check the number; a script naming an animation
			// the level lacks would read past anims[].
			if (lara_anim < 0 || lara_anim >= num_anims) {
				NGLog(NG_LOG_TYPE_ERROR, "TokyoSU: the yeti's kill animation %d is not in this level", lara_anim);
			} else {
				yeti->maximum_turn = 0;
				CreatureKill(item, TSYETI_KILL_ANIM_REL, TSYETI_STATE_KILL, (int16_t)lara_anim);
				ng_tokyosu_killer_type = decl ? decl->npc_type : TOKYOSU_NPC_TYPE_YETI;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: yeti item %d kill scene, Lara anim %d\n", item_number, lara_anim);
				}
				return; // no joints and no CreatureAnimation this frame
			}
		}
	}

	// 0x100151be
	CreatureJoint(item, 0, body);
	CreatureJoint(item, 1, head);

	if (item->current_anim_state >= TSYETI_STATE_CLIMB1) {
		CreatureAnimation(item_number, angle, 0);
	} else {
		int32_t climb_anim = -1, climb_state = 0;
		switch (CreatureVault(item_number, angle, 2, TSYETI_VAULT_SHIFT)) {
			case 2:  climb_anim = TSYETI_CLIMB1_ANIM_REL; climb_state = TSYETI_STATE_CLIMB1; break;
			case 3:  climb_anim = TSYETI_CLIMB2_ANIM_REL; climb_state = TSYETI_STATE_CLIMB2; break;
			case 4:  climb_anim = TSYETI_CLIMB3_ANIM_REL; climb_state = TSYETI_STATE_CLIMB3; break;
			case -4: climb_anim = TSYETI_FALL_ANIM_REL;   climb_state = TSYETI_STATE_FALL;   break;
			default: break;
		}
		if (climb_anim >= 0) {
			item->anim_number = objects[item->object_number].anim_index + (int16_t)climb_anim;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = (int16_t)climb_state;
			yeti->maximum_turn = 0;
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u yeti item %d climbs (state %d) at (%d,%d,%d)\n",
				        (uint32_t)GlobalCounter, item_number, climb_state, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			}
		}
	}

	// Port convention: latch after_death and reveal the drop.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The mummy (customize NPC type 0x30, DLL name "Mummy"). Control 0x1000ce90,
// setup 0x1000cf40 in the 2019 build; ABC 0x1000d4e0 and Cleopatra 0x1000f460
// are the same routine (dll_fndiff.py: identical after normalisation), and the
// three setups write the same values. TR1's mummy: it never moves. While it
// stands (state 1) it turns its head toward Lara, at most a quarter either
// way; once its hit points are gone, or Lara touches it, it is sent to state 2
// and falls. It has no attack, no AI, no route-finding (its registration asks
// ObjectHelper for nothing: mask4 0, mask9 0, in all three builds), and the
// rest is the level's own animations. Ported in log 846. No installed level
// declares it (log 821's census), so it has been seen only on a borrowed slot.
#define TSMUMMY_STATE_STOP     1
#define TSMUMMY_STATE_DEATH    2
#define TSMUMMY_HEAD_LIMIT     0x4000   // 0x1000cee1..0x1000ceff, either way
#define TSMUMMY_DEFAULT_HP     18       // 0x12 at 0x1000d002 (ABC 0x1000d652, Cleopatra 0x1000f5d2)
#define TSMUMMY_RADIUS         0        // DLL setup field, offset 0x2c
#define TSMUMMY_PIVOT          0        // DLL setup field, offset 0x2a
#define TSMUMMY_SHADOW         0        // DLL setup field, offset 0x2e - no shadow is drawn

// No installed level carries a mummy model, so its death animation is not a
// number read from one: it is the animation the level's OWN graph leads to
// when the standing pose (rel 0) is sent to state 2 - the same transition the
// control asks for. -1 when the graph has no such change.
static int32_t NGTokyoSUMummyDeathAnimRel(int32_t object_number) {
	const OBJECT_INFO *obj = &objects[object_number];
	if (!obj->loaded || obj->anim_index < 0 || obj->anim_index >= num_anims) {
		return -1;
	}
	const ANIM_STRUCT *stand = &anims[obj->anim_index];
	for (int32_t c = 0; c < stand->number_changes; c++) {
		const CHANGE_STRUCT *change = &changes[stand->change_index + c];
		if (change->goal_anim_state != TSMUMMY_STATE_DEATH || change->number_ranges <= 0) {
			continue;
		}
		const int32_t link = ranges[change->range_index].link_anim_num;
		return link >= obj->anim_index && link < num_anims ? link - obj->anim_index : -1;
	}
	return -1;
}

static void NGTokyoSUMummyControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion): the slot is not
	// `intelligent`, so the creature record CreatureJoint and
	// CreatureAnimation work on is taken on the first tick.
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
	}

	int16_t head = 0;
	if (item->current_anim_state == TSMUMMY_STATE_STOP) {
		// 0x1000cec3: phd_atan(dz, dx) less the facing, clamped
		head = (int16_t)(phd_atan(lara_item->pos.z_pos - item->pos.z_pos, lara_item->pos.x_pos - item->pos.x_pos) -
		                 item->pos.y_rot);
		if (head < -TSMUMMY_HEAD_LIMIT) {
			head = -TSMUMMY_HEAD_LIMIT;
		} else if (head > TSMUMMY_HEAD_LIMIT) {
			head = TSMUMMY_HEAD_LIMIT;
		}
		// 0x1000cf01
		if (item->hit_points <= 0 || item->touch_bits) {
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && item->goal_anim_state != TSMUMMY_STATE_DEATH) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: gc=%u mummy item %d falls (hp %d, touch_bits %#x)\n",
				        (uint32_t)GlobalCounter, item_number, (int32_t)item->hit_points, (uint32_t)item->touch_bits);
			}
			item->goal_anim_state = TSMUMMY_STATE_DEATH;
		}
	}

	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, 0, 0);
	if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI") && item->data) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u mummy %d state %d goal %d anim %d hp %d head wanted %d joint %d\n",
		        (uint32_t)GlobalCounter, item_number, item->current_anim_state, item->goal_anim_state,
		        item->anim_number, item->hit_points, head, ((CREATURE_INFO*)item->data)->joint_rotation[0]);
	}

	// Port convention: latch after_death and reveal the drop when an
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// The first animation of a slot that carries the given state, searched through
// the slot's OWN graph from animation start_rel (state changes and each
// animation's follow-on), or -1. For types no installed level has a model of,
// where the number cannot be read from a level (log 847, the bat; log 848, the
// crow and the eagle, whose fall the control forces, so the search starts there).
static int32_t NGTokyoSUFindAnimRelForState(int32_t object_number, int16_t state, int32_t start_rel = 0) {
	const OBJECT_INFO *obj = &objects[object_number];
	if (!obj->loaded || obj->anim_index < 0 || obj->anim_index + start_rel >= num_anims || start_rel < 0) {
		return -1;
	}
	enum { MAX_SEEN = 64 };
	int32_t queue[MAX_SEEN];
	int32_t head = 0, tail = 0;
	queue[tail++] = obj->anim_index + start_rel;
	while (head < tail) {
		const int32_t a = queue[head++];
		const ANIM_STRUCT *anim = &anims[a];
		if (anim->current_anim_state == state) {
			return a - obj->anim_index;
		}
		int32_t next[1 + 32];
		int32_t n = 0;
		next[n++] = anim->jump_anim_num;
		for (int32_t c = 0; c < anim->number_changes && n < (int32_t)(sizeof(next) / sizeof(next[0])); c++) {
			const CHANGE_STRUCT *change = &changes[anim->change_index + c];
			if (change->number_ranges > 0) {
				next[n++] = ranges[change->range_index].link_anim_num;
			}
		}
		for (int32_t i = 0; i < n; i++) {
			const int32_t link = next[i];
			if (link < obj->anim_index || link >= num_anims) {
				continue;
			}
			bool seen = false;
			for (int32_t q = 0; q < tail && !seen; q++) {
				seen = queue[q] == link;
			}
			if (!seen && tail < MAX_SEEN) {
				queue[tail++] = link;
			}
		}
	}
	return -1;
}

// ---------------------------------------------------------------------------
// The bat (customize NPC type 0x8, DLL name "Bat"). Control 0x10003c20, setup
// 0x10003db0 in the 2019 build; ABC 0x10003d00 and Cleopatra 0x10003df0 differ
// only in the stride of the per-type record and in sign extensions
// (dll_fndiff.py), and the three setups write the same values. TR1's
// BatControl as the plugin has it: it rises from its perch (state 1) into
// flight, flies at Lara (a flyer's route-finding), turns to its bite when it
// touches her and bites while it touches, and when it loses touch flies on and
// is BORED - so it circles off and comes back. Killed in the air it drops
// (gravity, speed 0) and is sent to its death on the floor. Ported in log 847.
// Lair of the Monkey King declares a bat on slot 427, which none of its levels
// has; no installed level places one.
#define TSBAT_STATE_STOP       1   // the perch
#define TSBAT_STATE_FLY        2
#define TSBAT_STATE_ATTACK     3
#define TSBAT_STATE_FALL       4
#define TSBAT_STATE_DEATH      5
#define TSBAT_TURN             0xe38    // 20 deg/frame (0x10003cf9)
#define TSBAT_RADIUS           102      // DLL setup field, offset 0x2c
#define TSBAT_PIVOT            0        // DLL setup field, offset 0x2a
#define TSBAT_SHADOW           128      // DLL setup field, offset 0x2e
#define TSBAT_DEFAULT_HP       1        // at 0x10003e64 (ABC and Cleopatra the same)
#define TSBAT_DEFAULT_DAMAGE   2        // word 1 (at 0x10003d3f)

// The DLL's own BITE_INFO at 0x1001b1f0 - TR1's bat bite.
static BITE_INFO tokyosu_bat_bite = { 0, 16, 45, 4 };

static void NGTokyoSUBatControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_BAT);
	const int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSBAT_DEFAULT_DAMAGE;

	CREATURE_INFO *bat = (CREATURE_INFO*)item->data;
	int16_t angle = 0;

	if (item->hit_points <= 0) {
		// 0x10003c94: falls while above its floor, then dies on it
		if (item->pos.y_pos < item->floor) {
			item->gravity_status = 1;
			item->goal_anim_state = TSBAT_STATE_FALL;
			item->speed = 0;
		} else {
			item->gravity_status = 0;
			item->goal_anim_state = TSBAT_STATE_DEATH; // the GOAL - TR1 set the current state
			item->pos.y_pos = item->floor;
		}
	} else {
		// 0x10003cd1
		AI_INFO info;
		bat->enemy = lara_item;   // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, TSBAT_TURN);
		NGTokyoSUTraceAI("bat", item_number, &info);

		switch (item->current_anim_state) {
			case TSBAT_STATE_STOP:
				item->goal_anim_state = TSBAT_STATE_FLY;
				break;

			case TSBAT_STATE_FLY:
				if (item->touch_bits) {
					item->goal_anim_state = TSBAT_STATE_ATTACK;
				}
				break;

			case TSBAT_STATE_ATTACK:
				if (item->touch_bits) {
					CreatureEffect(item, &tokyosu_bat_bite, DoBloodSplat);
					lara_item->hit_points -= dmg;
					lara_item->hit_status = 1;
				} else {
					item->goal_anim_state = TSBAT_STATE_FLY;
					bat->mood = BORED_MOOD;
				}
				break;

			default:
				break;
		}
	}

	CreatureAnimation(item_number, angle, 0);

	// Port convention: latch after_death and reveal the drop when an
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The crow and the eagle (customize NPC types 0xd8 "Crow" and 0x150 "Eagle").
// Controls K 0x100063d0 (crow) and 0x10006e80 (eagle) are one routine twice -
// dll_fndiff.py finds them equal but for the fall animation (+1 / +8) - and
// ABC / Cleopatra differ from the 2019 build only in register allocation, the
// per-type record stride and sign extensions. Setups 0x100066f0 / 0x100071a0;
// own initialise 0x10006670 / 0x10007120: InitialiseCreature, then animation 14
// (crow) or 5 (eagle) in that animation's own state - TR2's start poses. TR2's
// BirdControl as the plugin has it: it sits (STOP / EAT, held on its floor)
// while bored, takes off when not, glides, and attacks when Lara is ahead and
// within half a sector; one bite per attack (the creature's flags word latches
// it, FLY clears it). Killed, it is put on its fall animation with gravity, is
// sent to its death on the floor and held there; x rotation 0 while dead.
// The plugin's changes from TR2: the mood is taken violent, the damage is the
// type's word 1 (fallback TR2's 20), the floor test of the fall is `>=`.
// Ported in log 848. No installed level declares either type.
#define TSBIRD_STATE_FLY       1
#define TSBIRD_STATE_STOP      2
#define TSBIRD_STATE_GLIDE     3
#define TSBIRD_STATE_FALL      4
#define TSBIRD_STATE_DEATH     5
#define TSBIRD_STATE_ATTACK    6
#define TSBIRD_STATE_EAT       7
#define TSBIRD_TURN            0x222    // 3 deg/frame (0x10006504)
#define TSBIRD_ATTACK_RANGE    0x40000  // squared (512)
#define TSBIRD_RADIUS          204      // DLL setup field, offset 0x2c
#define TSBIRD_PIVOT           0        // DLL setup field, offset 0x2a
#define TSBIRD_SHADOW          128      // DLL setup field, offset 0x2e
#define TSBIRD_DEFAULT_DAMAGE  20       // word 1 (0x14 at 0x100065d9 / 0x1000708b)
#define TSCROW_DEFAULT_HP      15       // 0xf at 0x100067a6 (ABC, Cleopatra the same)
#define TSEAGLE_DEFAULT_HP     20       // 0x14 at 0x10007256 (ABC, Cleopatra the same)
#define TSCROW_START_ANIM_REL  14       // initialise 0x1000669f
#define TSEAGLE_START_ANIM_REL 5        // initialise 0x1000714f
#define TSCROW_FALL_ANIM_REL   1        // 0x10006466
#define TSEAGLE_FALL_ANIM_REL  8

// The DLL's own BITE_INFOs - TR2's crow (0x1001b180) and bird (0x1001b160).
static BITE_INFO tokyosu_crow_bite = { 2, 10, 60, 14 };
static BITE_INFO tokyosu_eagle_bite = { 15, 46, 21, 6 };

static void NGTokyoSUBirdControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const int32_t family = TOKYOSU_FAMILY(ng_tokyosu_slot_type_plus1[item->object_number] - 1);
	const bool is_eagle = family == TOKYOSU_NPC_TYPE_EAGLE;
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, (uint16_t)family);
	const int16_t dmg = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSBIRD_DEFAULT_DAMAGE;

	CREATURE_INFO *bird = (CREATURE_INFO*)item->data;
	int16_t angle = 0;

	if (item->hit_points <= 0) {
		// 0x10006450
		switch (item->current_anim_state) {
			case TSBIRD_STATE_FALL:
				if (item->pos.y_pos >= item->floor) {
					item->gravity_status = 0;
					item->pos.y_pos = item->floor;
					item->fallspeed = 0;
					item->goal_anim_state = TSBIRD_STATE_DEATH;
				}
				break;

			case TSBIRD_STATE_DEATH:
				item->pos.y_pos = item->floor;
				break;

			default: {
				const int16_t fall = (int16_t)(objects[item->object_number].anim_index +
				                               (is_eagle ? TSEAGLE_FALL_ANIM_REL : TSCROW_FALL_ANIM_REL));
				if (fall < num_anims) { // the DLL does not test; memory safety only
					item->anim_number = fall;
					item->frame_number = anims[fall].frame_base;
				}
				item->gravity_status = 1;
				item->current_anim_state = TSBIRD_STATE_FALL;
				item->speed = 0;
				break;
			}
		}
		item->pos.x_rot = 0;
	} else {
		// 0x100064dc
		AI_INFO info;
		bird->enemy = lara_item;   // port convention (see the lion)
		CreatureAIInfo(item, &info);
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, TSBIRD_TURN);
		NGTokyoSUTraceAI(is_eagle ? "eagle" : "crow", item_number, &info);

		switch (item->current_anim_state) {
			case TSBIRD_STATE_FLY:
				bird->flags = 0;
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				}
				if (bird->mood == BORED_MOOD) {
					item->goal_anim_state = TSBIRD_STATE_STOP;
				} else if (info.ahead && info.distance < TSBIRD_ATTACK_RANGE) {
					item->goal_anim_state = TSBIRD_STATE_ATTACK;
				} else {
					item->goal_anim_state = TSBIRD_STATE_GLIDE;
				}
				break;

			case TSBIRD_STATE_STOP:
			case TSBIRD_STATE_EAT:
				item->pos.y_pos = item->floor;
				if (bird->mood != BORED_MOOD) {
					item->goal_anim_state = TSBIRD_STATE_FLY;
				}
				break;

			case TSBIRD_STATE_GLIDE:
				if (bird->mood == BORED_MOOD) {
					// one dword store at 0x100065a0: goal FLY, required STOP
					item->goal_anim_state = TSBIRD_STATE_FLY;
					item->required_anim_state = TSBIRD_STATE_STOP;
				} else if (info.ahead && info.distance < TSBIRD_ATTACK_RANGE) {
					item->goal_anim_state = TSBIRD_STATE_ATTACK;
				}
				break;

			case TSBIRD_STATE_ATTACK:
				if (!bird->flags && item->touch_bits) {
					lara_item->hit_points -= dmg;
					lara_item->hit_status = 1;
					CreatureEffect(item, is_eagle ? &tokyosu_eagle_bite : &tokyosu_crow_bite, DoBloodSplat);
					bird->flags = 1;
				}
				break;

			default:
				break;
		}
	}

	CreatureAnimation(item_number, angle, 0);

	// Port convention: latch after_death and reveal the drop when an
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The crocodile (customize NPC type 0x58, DLL name "Crocodile") and the
// alligator (0x60, "Alligator"). 2019 build: control 0x10005a00, draw
// 0x1000eea0 (the giant rat's), setups 0x10006220 / 0x100060e0. ABC
// 0x10005bc0 and Cleopatra 0x10005cc0 are the same control apart from the
// record stride and the type count, with the same bite, setup numbers and
// LOT values. TR1's land crocodile and its water form, on TR4's creature
// routines. ONE item drives both slots, the giant rat's scheme:
// object_number stays the crocodile slot between frames, item_flags[3] says
// "in the water form", and while it is set the control and the draw swap the
// alligator slot in for the tick. The alligator slot gets stats only - no
// control, no collision - so a placed alligator item is scenery, as on the
// original.
//
// The pair is a customize category-1 record (crocodile type, alligator type).
// The DLL resets that table to "none" on every level (0x100015de) and has no
// default; the crocodile setup refuses the type unless the record names an
// alligator-family type whose slot was set up (the master routine calls the
// alligator's setup first, 0x1000209a before 0x100020fe).
//
// Land (TR1's crocodile): STOP / WALK / RUN / FAST TURN, one bite in ATTACK;
// killed, state 7 on animation 11. Its zone is the slot's default - the
// registration asks for no zone data - step 256, drop -512, ground. In a
// water room it changes form: the alligator slot's animation 0 and a
// swimmer's LOT (step / drop 0x5000, fly 16, CROC_ZONE). Water (TR1's
// alligator): SWIM / ATTACK, one bite an attack; a Lara out of the water is
// unreachable (the barracuda's zone trick); killed, state 3 on the
// alligator's animation 4, then CreatureFloat. With no water height left it
// goes back to the land form: animation 0, on the floor, the ground LOT.
// The plugin's changes from TR1: TR4's routines, the bites from the type's
// words 1 and 2 (fallback TR1's 100), the water attack's latch cleared on
// frame 9 of the animation, `ahead` (not `bite`) with the touch test in WALK
// and RUN, no change of form while dead on land, no float with no water.
// Ported in log 849. No installed level declares either type.
#define TSCROC_STATE_STOP       1
#define TSCROC_STATE_RUN        2
#define TSCROC_STATE_WALK       3
#define TSCROC_STATE_FASTTURN   4
#define TSCROC_STATE_ATTACK     5
#define TSCROC_STATE_DEATH      7
#define TSCROC_DEATH_ANIM_REL   11        // 0x10005ad5
#define TSCROC_ATTACK_RANGE     0x2e329   // squared (435), 0x10005b7d
#define TSCROC_FASTTURN_ANGLE   0x4000
#define TSCROC_FASTTURN_RANGE   0x900000  // squared (3072)
#define TSCROC_FASTTURN_TURN    0x444     // 6 deg a frame, straight onto y_rot (0x10005b39)
#define TSCROC_TURN             0x222     // 3 deg a frame: WALK, RUN, SWIM
#define TSCROC_TOUCH            0x3fc
#define TSGATOR_STATE_SWIM      1
#define TSGATOR_STATE_ATTACK    2
#define TSGATOR_STATE_DEATH     3
#define TSGATOR_DEATH_ANIM_REL  4         // 0x10005e92
#define TSGATOR_LATCH_FRAME     9         // frame_base + 9 clears the bite latch (0x10005f7c)
#define TSCROC_DEFAULT_HP       20        // both setups (0x14)
#define TSCROC_DEFAULT_DAMAGE   100       // words 1 and 2 (0x64 at 0x10005d11 / 0x10005fbd)
#define TSCROC_RADIUS           341       // both setups, offset 0x2c
#define TSCROC_PIVOT            600       // offset 0x2a
#define TSCROC_SHADOW           85        // offset 0x2e

// The DLL's own BITE_INFO (0x1001b190; ABC 0x1001c190, Cleopatra 0x100201c0).
static BITE_INFO tokyosu_croc_bite = { 5, -21, 467, 9 };

// The alligator slot paired with a crocodile slot, or -1 (the giant rat's
// lookup, NGTokyoSUWaterFormSlot).
static int32_t NGTokyoSUCrocAlligatorSlot(int32_t croc_slot) {
	return NGTokyoSUWaterFormSlot(croc_slot);
}

// 0x1000eea0: in the water form the item is drawn with the alligator slot's
// meshes (its animation already is one of the alligator's).
static void NGTokyoSUCrocDraw(ITEM_INFO *item) {
	const int16_t croc_slot = item->object_number;
	if (item->item_flags[3]) {
		const int32_t gator_slot = NGTokyoSUCrocAlligatorSlot(croc_slot);
		if (gator_slot >= 0) {
			item->object_number = (int16_t)gator_slot;
		}
	}
	DrawAnimatingItem(item);
	item->object_number = croc_slot;
}

static void NGTokyoSUCrocTrace(int16_t item_number, const char *what) {
	if (!T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
		return;
	}
	const ITEM_INFO *item = &items[item_number];
	const CREATURE_INFO *c = (const CREATURE_INFO*)item->data;
	fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u crocodile %d %s: %s form, slot %d state %d goal %d anim %d "
	        "frame %d hp %d y %d floor %d room %d lara_hp %d lot step %d drop %d fly %d zone %d\n",
	        (uint32_t)GlobalCounter, item_number, what, item->item_flags[3] ? "water" : "land",
	        item->object_number, item->current_anim_state, item->goal_anim_state, item->anim_number,
	        item->frame_number, item->hit_points, item->pos.y_pos, item->floor, item->room_number,
	        lara_item->hit_points, c ? c->LOT.step : 0, c ? c->LOT.drop : 0, c ? c->LOT.fly : 0,
	        c ? (int32_t)c->LOT.zone : -1);
}

static void NGTokyoSUCrocControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const int16_t croc_slot = item->object_number;
	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(croc_slot, TOKYOSU_NPC_TYPE_CROCODILE);
	const int16_t dmg_land = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSCROC_DEFAULT_DAMAGE;
	const int16_t dmg_water = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSCROC_DEFAULT_DAMAGE;
	const int32_t gator_slot = NGTokyoSUCrocAlligatorSlot(croc_slot);

	CREATURE_INFO *croc = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0, angle = 0;

	if (!item->item_flags[3]) {
		// --- land form, on the crocodile slot's graph (0x10005ab0) ---
		if (item->hit_points <= 0) {
			if (item->current_anim_state != TSCROC_STATE_DEATH) {
				item->current_anim_state = TSCROC_STATE_DEATH;
				const int32_t death = objects[croc_slot].anim_index + TSCROC_DEATH_ANIM_REL;
				if (death < num_anims) { // the DLL does not test; memory safety only
					item->anim_number = (int16_t)death;
					item->frame_number = anims[death].frame_base;
				}
				NGTokyoSUCrocTrace(item_number, "dies");
			}
			// no change of form while dead: the DLL jumps past the water test
		} else {
			croc->enemy = lara_item; // port convention (see the lion)
			CreatureAIInfo(item, &info);
			if (info.ahead) {
				head = info.angle;
			}
			GetCreatureMood(item, &info, true);
			CreatureMood(item, &info, true);
			if (item->current_anim_state == TSCROC_STATE_FASTTURN) {
				item->pos.y_rot += TSCROC_FASTTURN_TURN;
			} else {
				angle = CreatureTurn(item, croc->maximum_turn);
			}
			NGTokyoSUTraceAI("crocodile", item_number, &info);

			// jump table 0x100060cc, states 1..5
			switch (item->current_anim_state) {
				case TSCROC_STATE_STOP:
					croc->maximum_turn = 0;
					if (info.bite && info.distance < TSCROC_ATTACK_RANGE) {
						item->goal_anim_state = TSCROC_STATE_ATTACK;
					} else if (croc->mood == ESCAPE_MOOD) {
						item->goal_anim_state = TSCROC_STATE_RUN;
					} else if (croc->mood == ATTACK_MOOD) {
						if ((info.angle < -TSCROC_FASTTURN_ANGLE || info.angle > TSCROC_FASTTURN_ANGLE) &&
						    info.distance > TSCROC_FASTTURN_RANGE) {
							item->goal_anim_state = TSCROC_STATE_FASTTURN;
						} else {
							item->goal_anim_state = TSCROC_STATE_RUN;
						}
					} else if (croc->mood == STALK_MOOD) {
						item->goal_anim_state = TSCROC_STATE_WALK;
					}
					break;

				case TSCROC_STATE_WALK:
					croc->maximum_turn = TSCROC_TURN;
					if (info.ahead && (item->touch_bits & TSCROC_TOUCH)) {
						item->goal_anim_state = TSCROC_STATE_STOP;
					} else if (croc->mood == ATTACK_MOOD || croc->mood == ESCAPE_MOOD) {
						item->goal_anim_state = TSCROC_STATE_RUN;
					} else if (croc->mood == BORED_MOOD) {
						item->goal_anim_state = TSCROC_STATE_STOP;
					}
					break;

				case TSCROC_STATE_RUN:
					croc->maximum_turn = TSCROC_TURN;
					if (info.ahead && (item->touch_bits & TSCROC_TOUCH)) {
						item->goal_anim_state = TSCROC_STATE_STOP;
					} else if (croc->mood == STALK_MOOD) {
						item->goal_anim_state = TSCROC_STATE_WALK;
					} else if (croc->mood == BORED_MOOD) {
						item->goal_anim_state = TSCROC_STATE_STOP;
					} else if (croc->mood == ATTACK_MOOD && info.distance > TSCROC_FASTTURN_RANGE &&
					           (info.angle < -TSCROC_FASTTURN_ANGLE || info.angle > TSCROC_FASTTURN_ANGLE)) {
						item->goal_anim_state = TSCROC_STATE_STOP;
					}
					break;

				case TSCROC_STATE_FASTTURN:
					// `add ecx, 3fffh / cmp cx, 7ffeh / ja`: -0x3fff..0x3fff
					if ((uint16_t)(info.angle + 0x3fff) <= 0x7ffe) {
						item->goal_anim_state = TSCROC_STATE_WALK;
					}
					break;

				case TSCROC_STATE_ATTACK:
					if (!item->required_anim_state) {
						CreatureEffect(item, &tokyosu_croc_bite, DoBloodSplat);
						lara_item->hit_points -= dmg_land;
						lara_item->hit_status = 1;
						item->required_anim_state = TSCROC_STATE_STOP;
						NGTokyoSUCrocTrace(item_number, "bites");
					}
					break;

				default:
					break;
			}

			// 0x10005d34: a water room turns it into the water form, on the
			// alligator slot's animation 0 for the rest of this tick too
			if ((room[item->room_number].flags & ROOM_UNDERWATER) && gator_slot >= 0) {
				item->item_flags[3] = 1;
				item->object_number = (int16_t)gator_slot;
				item->anim_number = objects[gator_slot].anim_index;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = item->goal_anim_state = anims[item->anim_number].current_anim_state;
				croc->LOT.step = 0x5000;
				croc->LOT.drop = -0x5000;
				croc->LOT.fly = 16;
				croc->LOT.zone = CROC_ZONE;
				NGTokyoSUCrocTrace(item_number, "enters the water");
			}
		}

		CreatureJoint(item, 0, head);
		CreatureAnimation(item_number, angle, 0);
	} else {
		// --- water form, on the alligator slot's graph (0x10005e14) ---
		if (gator_slot >= 0) {
			item->object_number = (int16_t)gator_slot;
		}
		const int32_t water = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

		if (item->hit_points <= 0) {
			if (item->current_anim_state != TSGATOR_STATE_DEATH) {
				item->current_anim_state = TSGATOR_STATE_DEATH;
				const int32_t death = objects[item->object_number].anim_index + TSGATOR_DEATH_ANIM_REL;
				if (death < num_anims) { // the DLL does not test; memory safety only
					item->anim_number = (int16_t)death;
					item->frame_number = anims[death].frame_base;
				}
				NGTokyoSUCrocTrace(item_number, "dies");
			}
			if (water != NO_HEIGHT) {
				CreatureFloat(item_number);
			}
			NGTokyoSUCrocTrace(item_number, "floats");
			item->object_number = croc_slot;
			// CreatureFloat deactivates the corpse at the surface itself
			if (item->status == ITEM_DEACTIVATED) {
				NGTokyoSURevealDropsForNPC(item_number);
			}
			return;
		}

		croc->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		// 0x10005ef1, as the barracuda: a Lara out of the water is unreachable
		if (!(room[lara_item->room_number].flags & ROOM_UNDERWATER) &&
		    (lara.water_surface_dist == 0x7f00 || lara.water_surface_dist > -256)) {
			info.enemy_zone |= 0x4000;
		}
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, croc->maximum_turn);
		NGTokyoSUTraceAI("alligator", item_number, &info);

		switch (item->current_anim_state) {
			case TSGATOR_STATE_SWIM:
				croc->maximum_turn = TSCROC_TURN;
				if (info.bite && item->touch_bits) {
					item->goal_anim_state = TSGATOR_STATE_ATTACK;
				}
				break;

			case TSGATOR_STATE_ATTACK:
				croc->maximum_turn = 0;
				if (item->frame_number == anims[item->anim_number].frame_base + TSGATOR_LATCH_FRAME) {
					item->required_anim_state = 0;
				}
				if (info.bite && item->touch_bits) {
					if (!item->required_anim_state) {
						CreatureEffect(item, &tokyosu_croc_bite, DoBloodSplat);
						lara_item->hit_points -= dmg_water;
						lara_item->hit_status = 1;
						item->required_anim_state = TSGATOR_STATE_SWIM;
						NGTokyoSUCrocTrace(item_number, "bites");
					}
				} else {
					item->goal_anim_state = TSGATOR_STATE_SWIM;
				}
				break;

			default:
				break;
		}

		// 0x1000600b: no water left - back to the land form, on the floor
		if (water == NO_HEIGHT) {
			item->object_number = croc_slot;
			item->item_flags[3] = 0;
			item->anim_number = objects[croc_slot].anim_index;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = item->goal_anim_state = anims[item->anim_number].current_anim_state;
			item->pos.y_pos = item->floor;
			item->pos.x_rot = 0;
			croc->LOT.step = CLICK_SIZE;
			croc->LOT.drop = -HALF_BLOCK_SIZE;
			croc->LOT.fly = 0;
			croc->LOT.zone = BASIC_ZONE;
			NGTokyoSUCrocTrace(item_number, "leaves the water");
		}

		CreatureJoint(item, 0, head);
		CreatureAnimation(item_number, angle, 0);
		CreatureUnderwater(item, CLICK_SIZE);
	}

	NGTokyoSUCrocTrace(item_number, "tick");
	item->object_number = croc_slot;

	// Port convention: latch after_death and reveal the drop when the land
	// death animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// ---------------------------------------------------------------------------
// The wolf (customize NPC type 0x10, DLL name "Wolf"). 2019 build: initialise
// 0x10014450, control 0x100144b0, setup 0x100149b0; ABC 0x10014ec0 /
// 0x10014f20 / 0x10015430 and Cleopatra 0x100194f0 / 0x10019550 differ only
// in the record stride, the type count and sign extensions (dll_fndiff.py),
// and the three setups write the same values. TR1's WolfControl on TR4's
// routines: it lies asleep (animation 0, frame 96, state 8) until Lara comes
// into its zone or a 1-in-1024 chance wakes it, walks while BORED, stalks and
// howls, runs at her, pounces from the run and bites from the crouch. The
// plugin's changes from TR1: the mood is taken "violent", STOP, SLEEP,
// ATTACK and BITE set a turn rate of 0 (TR1 leaves the previous one), the
// damage is the type's words 1 (pounce, fallback 50) and 2 (bite, fallback
// 100), and a wolf that is hit plays the type's sound word 1, if the script
// gives one, every frame it is hit (as the bear does). ONE of these is not
// followed: the 0 in ATTACK makes the pounce fly straight on, so it missed a
// standing Lara who was not dead ahead when it leapt (0 of 7 in the test, 4 of
// 6 with the turn kept). Corrected as an error of the original at the port's
// decision (log 850): the pounce keeps the run's turn rate, as TR1's wolf and
// TR4's own dog do. Killed, it falls into
// one of three death animations (20 + a third of the random range). Its zone
// is the lion's (one click up, four down, ground). Ported in log 850.
// Another Bloody Christmas's "Cold Inside" declares a wolf on slot 436, a
// one-animation prop model the level places no item of.
#define TSWOLF_STATE_STOP       1
#define TSWOLF_STATE_WALK       2
#define TSWOLF_STATE_RUN        3
#define TSWOLF_STATE_STALK      5
#define TSWOLF_STATE_ATTACK     6   // the pounce from the run
#define TSWOLF_STATE_HOWL       7
#define TSWOLF_STATE_SLEEP      8
#define TSWOLF_STATE_CROUCH     9
#define TSWOLF_STATE_DEATH      11
#define TSWOLF_STATE_BITE       12
#define TSWOLF_SLEEP_FRAME      96        // the initialise: animation 0, frame_base + 96
#define TSWOLF_DEATH_ANIM_REL   20        // + GetRandomControl() / 11000 (0..2)
#define TSWOLF_TURN_WALK        0x16c     // 2 deg a frame: WALK, STALK
#define TSWOLF_TURN_RUN         0x38e     // 5 deg a frame
#define TSWOLF_BITE_RANGE       0x1d0f1   // squared (345)
#define TSWOLF_ATTACK_RANGE     0x240000  // squared (1536)
#define TSWOLF_STALK_RANGE      0x900000  // squared (3072)
#define TSWOLF_FRONT_ARC        0x4000
#define TSWOLF_WAKE_CHANCE      0x20
#define TSWOLF_SLEEP_CHANCE     0x20
#define TSWOLF_HOWL_CHANCE      0x180
#define TSWOLF_TOUCH            0x774f
#define TSWOLF_DEFAULT_HP       6         // setup (ABC 0x100154f8)
#define TSWOLF_DEFAULT_DAMAGE_POUNCE 50   // word 1 (0x32 at ABC 0x1001532c)
#define TSWOLF_DEFAULT_DAMAGE_BITE   100  // word 2 (0x64 at ABC 0x10015395)
#define TSWOLF_RADIUS           341       // setup, offset 0x2c
#define TSWOLF_PIVOT            375       // offset 0x2a
#define TSWOLF_SHADOW           128       // offset 0x2e

// The DLL's own BITE_INFO (ABC 0x1001c030) - TR1's wolf bite.
static BITE_INFO tokyosu_wolf_bite = { 0, -14, 174, 6 };

// The initialise (ABC 0x10014ec0) after InitialiseCreature: asleep. The DLL
// does not test the frame against the animation's end; on a model whose
// animation 0 is shorter the original shows another animation's frame for one
// tick, and this stops at the last frame instead (memory safety only).
static void NGTokyoSUWolfSleepPose(ITEM_INFO *item) {
	const int32_t anim = objects[item->object_number].anim_index;
	if (anim < 0 || anim >= num_anims) {
		return;
	}
	item->anim_number = (int16_t)anim;
	int32_t frame = anims[anim].frame_base + TSWOLF_SLEEP_FRAME;
	if (frame > anims[anim].frame_end) {
		frame = anims[anim].frame_end;
	}
	item->frame_number = (int16_t)frame;
	item->current_anim_state = TSWOLF_STATE_SLEEP;
	item->goal_anim_state = TSWOLF_STATE_SLEEP;
}

static void NGTokyoSUWolfControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!CreatureActive(item_number))
		return;

	// Port convention, not the DLL's (see the lion).
	if (!item->data) {
		if (!EnableBaddieAI(item_number, 1))
			return;
		CREATURE_INFO *fresh = (CREATURE_INFO*)item->data;
		if (fresh) {
			fresh->enemy = lara_item;
			fresh->alerted = true;
		}
	}

	const NGTokyoSUSlotDecl *decl = NGTokyoSUFindDecl(item->object_number, TOKYOSU_NPC_TYPE_WOLF);
	const int16_t dmg_pounce = (decl && decl->damage[0] >= 0) ? decl->damage[0] : TSWOLF_DEFAULT_DAMAGE_POUNCE;
	const int16_t dmg_bite = (decl && decl->damage[1] >= 0) ? decl->damage[1] : TSWOLF_DEFAULT_DAMAGE_BITE;

	CREATURE_INFO *wolf = (CREATURE_INFO*)item->data;
	AI_INFO info;
	int16_t head = 0, angle = 0, tilt = 0;

	if (item->hit_points <= 0) {
		// ABC 0x10014fee
		if (item->current_anim_state != TSWOLF_STATE_DEATH) {
			item->current_anim_state = TSWOLF_STATE_DEATH;
			const int32_t death = objects[item->object_number].anim_index + TSWOLF_DEATH_ANIM_REL +
			                      (int16_t)(GetRandomControl() / 11000);
			if (death < num_anims) { // the DLL does not test; memory safety only
				item->anim_number = (int16_t)death;
				item->frame_number = anims[death].frame_base;
			}
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u wolf %d dies: anim %d (rel %d)\n",
				        (uint32_t)GlobalCounter, item_number, item->anim_number,
				        item->anim_number - objects[item->object_number].anim_index);
			}
		}
	} else {
		// ABC 0x1001504b
		wolf->enemy = lara_item; // port convention (see the lion)
		CreatureAIInfo(item, &info);
		if (info.ahead) {
			head = info.angle;
		}
		GetCreatureMood(item, &info, true);
		CreatureMood(item, &info, true);
		angle = CreatureTurn(item, wolf->maximum_turn);
		NGTokyoSUTraceAI("wolf", item_number, &info);

		// ABC 0x10015096: the type's sound word 1, every frame it is hit.
		if (item->hit_status) {
			NGTokyoSUPlaySlotSound(item->object_number, TOKYOSU_SOUND_DEATH, &item->pos);
		}

		switch (item->current_anim_state) {
			case TSWOLF_STATE_SLEEP:
				wolf->maximum_turn = 0;
				head = 0;
				if (wolf->mood == ESCAPE_MOOD || info.zone_number == info.enemy_zone) {
					item->goal_anim_state = TSWOLF_STATE_STOP;
					item->required_anim_state = TSWOLF_STATE_CROUCH;
				} else if (GetRandomControl() < TSWOLF_WAKE_CHANCE) {
					item->goal_anim_state = TSWOLF_STATE_STOP;
					item->required_anim_state = TSWOLF_STATE_WALK;
				}
				break;

			case TSWOLF_STATE_STOP:
				wolf->maximum_turn = 0;
				item->goal_anim_state = item->required_anim_state ? item->required_anim_state : TSWOLF_STATE_WALK;
				break;

			case TSWOLF_STATE_WALK:
				wolf->maximum_turn = TSWOLF_TURN_WALK;
				if (wolf->mood != BORED_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_STALK;
					item->required_anim_state = 0;
				} else if (GetRandomControl() < TSWOLF_SLEEP_CHANCE) {
					item->goal_anim_state = TSWOLF_STATE_STOP;
					item->required_anim_state = TSWOLF_STATE_SLEEP;
				}
				break;

			case TSWOLF_STATE_CROUCH:
				if (item->required_anim_state) {
					item->goal_anim_state = item->required_anim_state;
				} else if (wolf->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_RUN;
				} else if (info.distance < TSWOLF_BITE_RANGE && info.bite) {
					item->goal_anim_state = TSWOLF_STATE_BITE;
				} else if (wolf->mood == STALK_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_STALK;
				} else if (wolf->mood == BORED_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_STOP;
				} else {
					item->goal_anim_state = TSWOLF_STATE_RUN;
				}
				break;

			case TSWOLF_STATE_STALK:
				wolf->maximum_turn = TSWOLF_TURN_WALK;
				if (wolf->mood == ESCAPE_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_RUN;
				} else if (info.distance < TSWOLF_BITE_RANGE && info.bite) {
					item->goal_anim_state = TSWOLF_STATE_BITE;
				} else if (info.distance > TSWOLF_STALK_RANGE) {
					item->goal_anim_state = TSWOLF_STATE_RUN;
				} else if (wolf->mood == ATTACK_MOOD) {
					if (!info.ahead || info.distance > TSWOLF_ATTACK_RANGE ||
					    (info.enemy_facing < TSWOLF_FRONT_ARC && info.enemy_facing > -TSWOLF_FRONT_ARC)) {
						item->goal_anim_state = TSWOLF_STATE_RUN;
					}
				} else if (GetRandomControl() < TSWOLF_HOWL_CHANCE) {
					item->goal_anim_state = TSWOLF_STATE_CROUCH;
					item->required_anim_state = TSWOLF_STATE_HOWL;
				} else if (wolf->mood == BORED_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_CROUCH;
				}
				break;

			case TSWOLF_STATE_RUN:
				wolf->maximum_turn = TSWOLF_TURN_RUN;
				tilt = angle;
				if (info.ahead && info.distance < TSWOLF_ATTACK_RANGE) {
					if (info.distance > TSWOLF_ATTACK_RANGE / 2 &&
					    (info.enemy_facing > TSWOLF_FRONT_ARC || info.enemy_facing < -TSWOLF_FRONT_ARC)) {
						item->goal_anim_state = TSWOLF_STATE_CROUCH;
						item->required_anim_state = TSWOLF_STATE_STALK;
					} else {
						item->goal_anim_state = TSWOLF_STATE_ATTACK;
						item->required_anim_state = 0;
					}
				} else if (wolf->mood == STALK_MOOD && info.distance < TSWOLF_STALK_RANGE) {
					item->goal_anim_state = TSWOLF_STATE_CROUCH;
					item->required_anim_state = TSWOLF_STATE_STALK;
				} else if (wolf->mood == BORED_MOOD) {
					item->goal_anim_state = TSWOLF_STATE_CROUCH;
				}
				break;

			case TSWOLF_STATE_ATTACK:
				// The DLL sets the turn rate to 0 here (ABC 0x100152f5). Not
				// followed - an error corrected at the port's decision (log
				// 850): the pounce keeps turning towards Lara, as in TR1.
				tilt = angle;
				if (!item->required_anim_state && (item->touch_bits & TSWOLF_TOUCH)) {
					CreatureEffect(item, &tokyosu_wolf_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_pounce;
					lara_item->hit_status = 1;
					item->required_anim_state = TSWOLF_STATE_RUN;
					if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u wolf %d pounces: lara_hp %d\n",
						        (uint32_t)GlobalCounter, item_number, lara_item->hit_points);
					}
				}
				item->goal_anim_state = TSWOLF_STATE_RUN;
				break;

			case TSWOLF_STATE_BITE:
				wolf->maximum_turn = 0;
				if (!item->required_anim_state && (item->touch_bits & TSWOLF_TOUCH) && info.ahead) {
					CreatureEffect(item, &tokyosu_wolf_bite, DoBloodSplat);
					lara_item->hit_points -= dmg_bite;
					lara_item->hit_status = 1;
					item->required_anim_state = TSWOLF_STATE_CROUCH;
					if (T4P_GETENV("T4P_DEBUG_TOKYOSU_AI")) {
						fprintf(stderr, "T4P_DEBUG_TOKYOSU_AI: gc=%u wolf %d bites: lara_hp %d\n",
						        (uint32_t)GlobalCounter, item_number, lara_item->hit_points);
					}
				}
				break;

			default: // 4, 7 (the howl), 10, 11: nothing
				break;
		}
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, head);
	CreatureAnimation(item_number, angle, tilt);

	// Port convention: latch after_death and reveal the drop when the death
	// animation's KILL has deactivated the item.
	if (item->status == ITEM_DEACTIVATED) {
		NGTokyoSURevealDropsForNPC(item_number); // idempotent; after_death is ACMD_KILL's (log 851)
	}
}

// Apply the customize-declared NPC slots for this level: install the control +
// creature stats on each declared slot and seed the per-item health. Runs from
// the same NGLevelSetup / sgRestoreGame path as the deferred-NPC setup, so a
// savegame reload (where InitialiseItem ran before the slot carried creature
// stats and left hit_points at 0) re-seeds live NPCs too. That re-seed used to
// mean a mid-fight save reloaded at FULL health; since chunk 0x845A it does
// not - NGTokyoSUApplyRestoredHitPoints puts the saved number back straight
// after this runs. See the chunk's own note for why that was worth doing.
// A slot's items are ordinary ANIMATING items until this file makes the slot a
// creature; InitialiseItem left every one of them collidable, and a savegame
// restores the bit for an item it brings back. So nothing needs switching ON
// here - what must not happen is switching it back on for a creature that is
// already dead: CreatureDie and CreatureFloat clear the bit, the save keeps
// it, and the setup runs again after every restore. Forcing 1 there (as every
// type's setup did until log 764) made a floated barracuda - or any corpse
// not yet a cleared body - solid again.
static void NGTokyoSUSeedCollidable(ITEM_INFO *item) {
	if (item->status == ITEM_DEACTIVATED || item->after_death) {
		return;
	}
	item->collidable = 1;
}

// What the plugin's setup leaves in a creature slot's flag word (log 851):
// `intelligent`, all four save bits (position, hit points, flags, animation),
// no mesh bits, and LOT on. The same for every type this port drives, in all
// three builds - read from each setup; the types registered beside another
// one set the save bits through K 0x10005410 / ABC 0x100055d0 / Cleopatra
// 0x100056b0 with the same values (only the two guardians, logs 872 / 873,
// also save their meshes). Until log 851 the port left the slot's stock bits alone (log
// 456, "savegame item-stream stability"): an ANIMATING slot kept flags and
// animation and lost the creature's position, hit points and AI state on a
// reload; a TRNG extra slot (Cleopatra's Pierre, harpies, centaurs) kept
// nothing, and a live creature came back untriggered and hidden.
//
// `intelligent` is more than a save bit, and each consequence is the
// original's: TO_OBJECT gives a triggered creature its AI slot and refuses to
// wake a dead one; ACMD_KILL starts the corpse fade (or not, in a level that
// keeps its dead); "kill all enemies", vehicles and traps treat it as a
// creature; and the save record gains the carried item and the creature block.
// What this port does on top - the drops it reveals itself - is in
// NGTokyoSURevealDropsForNPC. The slot was set up after InitialiseItem, so
// the items' first status is the port's hide pass, not InitialiseItem's.
//
// The bits each slot had before (its stock setup's) are remembered on the
// level-load pass: a save written before log 852 holds the slot's records in
// that layout, and the savegame reader asks for them when the stream does not
// parse in the new one (NGTokyoSUSlotsUsePre852Bits, log 853).
#define TSBITS_INTELLIGENT 0x01
#define TSBITS_NON_LOT     0x02
#define TSBITS_POSITION    0x04
#define TSBITS_HIT_POINTS  0x08
#define TSBITS_FLAGS       0x10
#define TSBITS_ANIM        0x20
#define TSBITS_MESH        0x40

static uint8_t NGTokyoSUPackSlotBits(const OBJECT_INFO *obj) {
	return (uint8_t)((obj->intelligent ? TSBITS_INTELLIGENT : 0) | (obj->non_lot ? TSBITS_NON_LOT : 0) |
	                 (obj->save_position ? TSBITS_POSITION : 0) | (obj->save_hitpoints ? TSBITS_HIT_POINTS : 0) |
	                 (obj->save_flags ? TSBITS_FLAGS : 0) | (obj->save_anim ? TSBITS_ANIM : 0) |
	                 (obj->save_mesh ? TSBITS_MESH : 0));
}

#if T4P_LEGACY_SAVES
static void NGTokyoSUUnpackSlotBits(OBJECT_INFO *obj, uint8_t bits) {
	obj->intelligent = (bits & TSBITS_INTELLIGENT) ? 1 : 0;
	obj->non_lot = (bits & TSBITS_NON_LOT) ? 1 : 0;
	obj->save_position = (bits & TSBITS_POSITION) ? 1 : 0;
	obj->save_hitpoints = (bits & TSBITS_HIT_POINTS) ? 1 : 0;
	obj->save_flags = (bits & TSBITS_FLAGS) ? 1 : 0;
	obj->save_anim = (bits & TSBITS_ANIM) ? 1 : 0;
	obj->save_mesh = (bits & TSBITS_MESH) ? 1 : 0;
}

struct NGTokyoSUSlotBits {
	int16_t slot;
	uint8_t pre852; // the slot's bits before the TokyoSU setup touched them
	uint8_t now;    // the plugin's
};
static NGScriptTable<NGTokyoSUSlotBits> ng_tokyosu_slot_bits;

// Called around every change of a slot's flag word: `before` is what the slot
// had. The first change of a level keeps its `before` - a slot set up twice
// (two records, or the restore pass) still remembers its stock bits.
static void NGTokyoSURecordSlotBits(int32_t slot, uint8_t before) {
	if (slot < 0 || slot >= NUMBER_OBJECTS) {
		return;
	}
	for (int32_t i = 0; i < ng_tokyosu_slot_bits.Count(); i++) {
		if (ng_tokyosu_slot_bits[i].slot == slot) {
			ng_tokyosu_slot_bits[i].now = NGTokyoSUPackSlotBits(&objects[slot]);
			return;
		}
	}
	NGTokyoSUSlotBits *e = &ng_tokyosu_slot_bits.Add();
	e->slot = (int16_t)slot;
	e->pre852 = before;
	e->now = NGTokyoSUPackSlotBits(&objects[slot]);
}

// True when this level has an item in a slot whose save bits log 852 changed:
// only then can a save hold records in the old layout.
bool NGTokyoSUHasPre852SlotRecords() {
	for (int32_t i = 0; i < ng_tokyosu_slot_bits.Count(); i++) {
		const NGTokyoSUSlotBits *e = &ng_tokyosu_slot_bits[i];
		if (e->pre852 == e->now) {
			continue;
		}
		for (int32_t j = 0; j < level_items; j++) {
			if (items[j].object_number == e->slot) {
				return true;
			}
		}
	}
	return false;
}

// old = true: give the slots the bits they had before log 852, to read a save
// of an older build; false: the plugin's.
void NGTokyoSUSlotsUsePre852Bits(bool old) {
	for (int32_t i = 0; i < ng_tokyosu_slot_bits.Count(); i++) {
		const NGTokyoSUSlotBits *e = &ng_tokyosu_slot_bits[i];
		NGTokyoSUUnpackSlotBits(&objects[e->slot], old ? e->pre852 : e->now);
	}
}
#else
// Deleted together with the half above: this stub, its callers and NGTokyoSUPackSlotBits.
static void NGTokyoSURecordSlotBits(int32_t, uint8_t) {}
#endif

// save_mesh: only the Spear Guardian's setup sets it (log 872) - its
// awakening lives in meshswap_meshbits.
static void NGTokyoSUApplyCreatureSlotBits(OBJECT_INFO *obj, bool save_mesh = false) {
	const uint8_t before = NGTokyoSUPackSlotBits(obj);
	obj->intelligent = 1;
	obj->non_lot = 0;
	obj->save_position = 1;
	obj->save_hitpoints = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;
	obj->save_mesh = save_mesh ? 1 : 0;
	NGTokyoSURecordSlotBits((int32_t)(obj - objects), before);
}

// The gunman's slot: Plugin_TokyoSU's "Mercenary 2" setup (ABC build
// 0x10009b30) - InitialiseCreature and CreatureCollision, shadow 128, bite
// offset 9, hit points from the record else 50, radius 102, pivot 0, blood on
// a hit, and ONE rotation each on bone 6 (the torso, CreatureJoint 0) and
// bone 8 (the head, CreatureJoint 1), both about Y; the flag word of every
// creature (log 851).
static void NGTokyoSUSetupGunmanSlot(int32_t slot) {
	OBJECT_INFO *obj = &objects[slot];
	NGTokyoSUApplyCreatureSlotBits(obj); // ABC 0x10009b30, as every creature (log 851)
	obj->control = NGTokyoSUNPCControl;
	obj->collision = CreatureCollision;
	obj->hit_points = NGTokyoSUDeclaredHitPoints(slot, TOKYOSU_NPC_TYPE_GUNMAN, TSMERC_DEFAULT_HP);
	obj->pivot_length = 0;
	obj->radius = TSMERC_RADIUS;
	obj->shadow_size = TSMERC_SHADOW;
	obj->bite_offset = TOKYOSU_NPC_BITE_OFFSET; // where the gun flash is drawn
	obj->HitEffect = 1;
	bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
	bones[obj->bone_index + 8 * 4] |= Y_ROTATION_FLAG;

	if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
		fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as gunman (hp %d)\n", slot, (int32_t)obj->hit_points);
	}
}

static void NGTokyoSUSetupDeclaredNPCSlots(bool level_load) {
	// The Evil Lara mirror pivot is the twin's PLACED sector. The DLL takes it
	// in the item's initialise (0x100072F0), which runs once at level load and
	// never again. This function, though, ALSO runs after every savegame
	// restore (savegame.cpp calls NGTokyoSUHideUntriggeredNPCs from
	// sgRestoreGame), and by then the item sits wherever the save left it -
	// which for a mirrored twin is wherever Lara last dragged it. Re-capturing
	// there pins the mirror to a meaningless sector: loading a mid-fight save
	// in Kitten5 put the twin at (373961, 0, 253519), outside the world
	// entirely. Capture once per level and never re-capture.
	if (ng_evil_lara_pivot_level != gfCurrentLevel) {
		ng_evil_lara_pivot_level = gfCurrentLevel;
		ng_evil_lara_count = 0;
	}

	memset(ng_tokyosu_slot_type_plus1, 0, sizeof(ng_tokyosu_slot_type_plus1));

	for (int32_t d = 0; d < ng_tokyosu_slot_decl.Count(); d++) {
		const NGTokyoSUSlotDecl *decl = &ng_tokyosu_slot_decl[d];
		if (decl->level != 0 && decl->level != gfCurrentLevel) {
			continue;
		}

		// The plugin sets up NOTHING without Plugin_ObjectHelper: every type's
		// setup goes through the shared registration, which fails at once when
		// that plugin was not found at start-up (see "THE PER-SLOT SERVICES").
		// All four installed TokyoSU games ship it.
		if (!NGTokyoSUTargetHooksLive()) {
			NGLog(NG_LOG_TYPE_ERROR,
			      "TokyoSU: NPC type 0x%x (slot %d) is not set up - Plugin_ObjectHelper.dll is not in the game's "
			      "folder, and the plugin registers every creature slot through it",
			      decl->npc_type, decl->slot);
			continue;
		}
		// Every type's setup opens with the plugin's shared registration (ABC
		// build 0x10005390), and that hands the setup NO object - after which
		// each store in the setup is skipped by its own `test eax,eax` - when
		// the slot is outside 1..519 (`jle` / `cmp ax,208h`), when it already
		// carries a type, or when the level does not have the object (`test
		// byte [obj+32h],1` at 0x10005403, the `loaded` bit). A record that
		// applies to every level names a slot some levels lack, so the last
		// one is ordinary. Until log 773 the port ran the whole case there:
		// the creature routines went onto an empty slot, and its bone flags
		// to bones[whatever bone_index held + N] - another object's skeleton.
		if (decl->slot <= 0 || decl->slot >= NUMBER_OBJECTS || !objects[decl->slot].loaded) {
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: type %#x not set up - slot %d is %s\n", decl->npc_type, decl->slot,
				        (decl->slot <= 0 || decl->slot >= NUMBER_OBJECTS) ? "outside 1..519" : "not in this level");
			}
			continue;
		}
		// The slot -> type table: as in the DLL, the first registration of a
		// slot stands. Cleared again below for a type this port does not drive.
		if (!ng_tokyosu_slot_type_plus1[decl->slot]) {
			ng_tokyosu_slot_type_plus1[decl->slot] = (uint16_t)(decl->npc_type + 1);
		} else if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d already carries type %#x - a second record names it as %#x\n",
			        decl->slot, ng_tokyosu_slot_type_plus1[decl->slot] - 1, decl->npc_type);
		}

		// The two projectile families (0x80-0x87 and 0x90-0x97), Dragon
		// Fire 0x130-0x137 (log 866: K 0x1000baf0, the same flag bits, and
		// Cleopatra's 0x1000dec0 likewise leaves them) and the Knife
		// 0x1a8-0x1af (log 867: K 0x1000bb90, likewise; Cleopatra
		// 0x1000df10), are not
		// creatures: the DLL's setup loops at 0x1000b910 / 0x1000b9b0 install
		// a control (and a draw routine this engine supplies itself) on each
		// variant's object slot - and, in the 2019 and ABC builds, the flag
		// word too (ABC 0x1000bddb: save position and meshes, not hit points,
		// flags or animation - log 851; Cleopatra's build leaves it). That
		// matters only for an item of the slot placed in the level (Kitten 4
		// has two, as scenery). Handled ahead of the switch so all eight
		// variants of each family are covered by one test. The Sparkles
		// 0x198-0x19f (log 873: K 0x1000ba50, ABC 0x1000bec0, the same flag
		// bits; Cleopatra 0x1000de70 likewise only the control) have a
		// control of their own, NGTokyoSUSparklesControl. The Lizard's Gas
		// 0x1d0-0x1d7 (log 874: Cleopatra 0x1000df60, only the control - the
		// shared one, 0x1000d670) exists in Cleopatra's build only: the two
		// earlier ones drop its record (K / ABC 0x10001dca).
		if ((decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_GAS && NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE) {
			ng_tokyosu_slot_type_plus1[decl->slot] = 0;
			NGLog(NG_LOG_TYPE_NOTE,
			      "TokyoSU: type 0x%x (slot %d) is the Gas of Cleopatra's build - this game's build of the plugin has no "
			      "such type and drops the record; the slot keeps its own routines", decl->npc_type, decl->slot);
			continue;
		}
		if ((decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_ORB_A ||
		    (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_ORB_B ||
		    (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_DRAGON_FIRE ||
		    (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_KNIFE ||
		    (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_SPARKLES ||
		    (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_GAS) {
			objects[decl->slot].control = (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_SPARKLES ? NGTokyoSUSparklesControl
			                                                                                 : NGTokyoSUOrbControl;
			if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE) {
				OBJECT_INFO *orb = &objects[decl->slot];
				const uint8_t before = NGTokyoSUPackSlotBits(orb);
				orb->save_hitpoints = 0;
				orb->save_anim = 0;
				orb->save_flags = 0;
				orb->save_mesh = 1;
				orb->save_position = 1;
				NGTokyoSURecordSlotBits(decl->slot, before);
			}
			if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s projectile (type %#x, damage %d, %d meshes)\n",
				        decl->slot, (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_DRAGON_FIRE ? "Dragon Fire"
				                    : (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_KNIFE ? "Knife"
				                    : (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_SPARKLES ? "Sparkles"
				                    : (decl->npc_type & ~7) == TOKYOSU_NPC_TYPE_GAS ? "Gas" : "orb",
				        decl->npc_type, decl->damage[0], (int32_t)objects[decl->slot].nmeshes);
			}
			continue;
		}

		const bool had_ai_pickup = objects[decl->slot].intelligent;   // GetAIPickups served it (log 1310, below)
		switch (TOKYOSU_FAMILY(decl->npc_type)) {
			case TOKYOSU_NPC_TYPE_RAT: {
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSURatControl;
				obj->collision = CreatureCollision;
				// DLL setup 0x1000d360: InitialiseCreature (through 0x10014d00)
				// and CreatureCollision, shadow 128, hit points from the record
				// else 4, radius 102, pivot 50, blood on a hit, and one Y
				// rotation on bone 3 - the head, CreatureJoint 0.
				obj->hit_points = NGTokyoSUDeclaredHitPoints(decl->slot, TOKYOSU_NPC_TYPE_RAT, TSRAT_HIT_POINTS);
				obj->pivot_length = TSRAT_PIVOT;
				obj->radius = TSRAT_RADIUS;
				obj->shadow_size = TSRAT_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				bones[obj->bone_index + 3 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as rat (hp %d)\n",
					        decl->slot, NGTokyoSUDeclaredHitPoints(decl->slot, TOKYOSU_NPC_TYPE_RAT, TSRAT_HIT_POINTS));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					// A pickup placed on the rat is its death drop (same rule as
					// the ambush trio); the collect is de-duplicated internally.
					NGTokyoSUCollectDropPickup(i);
					// A corpse restored from a save keeps its progression state.
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before this slot carried creature stats,
					// so both a fresh start and a restored live rat read hp <= 0
					// here; a rat mid-death-animation keeps its 0.
					if (item->hit_points <= 0 && item->current_anim_state != TSRAT_STATE_DEATH) {
						item->hit_points = NGTokyoSUDeclaredHitPoints(decl->slot, TOKYOSU_NPC_TYPE_RAT, TSRAT_HIT_POINTS);
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_GUNMAN: {
				// The GT_ENEMY_KILLED path (NGTokyoSUSetupCreatures) covers the
				// scripted ambush trio, but the declaration covers the WHOLE
				// slot - ABC also places lone gunmen (e.g. item 194 behind the
				// room-126 door) with plain triggers and no GT. Install the
				// slot stats here too (idempotent with the deferred path, and
				// the only setup on a level with no GT-watched NPC at all) and
				// seed the non-deferred items.
				NGTokyoSUSetupGunmanSlot(decl->slot);

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					// The ambush trio keeps its own seeding/hide semantics.
					if (NGTokyoSUIsDeferredNPC(i)) {
						continue;
					}
					// Lone gunmen carry death drops too (ABC: items 42, 204,
					// 233, 381 all stand on ammo); de-duplicated internally.
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before the slot carried creature stats
					// (fresh start AND savegame restore read hp 0 here); a
					// mid-death gunman keeps its 0.
					if (item->hit_points <= 0 && item->current_anim_state != TSMERC_STATE_DEATH) {
						item->hit_points = objects[decl->slot].hit_points;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_DOG: {
				// DLL setup 0x1000ed10: InitialiseCreature + CreatureCollision,
				// radius 341, pivot 400, shadow 128, blood on hit, hp from the
				// record (ABC L2: 30) else 20, and a single Y-rotation flag on
				// bone 21 (the head - CreatureJoint slot 0). The flag word is the plugin's (after the switch, log 851).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSDOG_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUDogControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 400;
				obj->radius = 341;
				obj->shadow_size = 128;
				obj->HitEffect = 1; // bleeds when shot
				bones[obj->bone_index + 21 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as dog-family quadruped (hp %d, dmg %d/%d/%d)\n",
					        decl->slot, hp,
					        decl->damage[0] >= 0 ? decl->damage[0] : TSDOG_DEFAULT_DAMAGE,
					        decl->damage[1] >= 0 ? decl->damage[1] : TSDOG_DEFAULT_DAMAGE,
					        decl->damage[2] >= 0 ? decl->damage[2] : TSDOG_DEFAULT_DAMAGE);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					// A pickup placed on the dog is its death drop (same rule
					// as the other NPCs); the collect is de-duplicated.
					NGTokyoSUCollectDropPickup(i);
					// A corpse restored from a save keeps its progression state.
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before this slot carried creature
					// stats, so both a fresh start and a restored live dog
					// read hp <= 0 here; one mid-death-animation keeps its 0.
					if (item->hit_points <= 0 && item->current_anim_state != TSDOG_STATE_DEATH) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_BOSS: {
				// DLL setup 0x10002bb0: control 0x10002640, radius 341, pivot 0,
				// shadow 85, blood on hit, hp from the record (300) else 500, and
				// a Y-rotation flag on the head (mesh 1 = CreatureJoint slot 0).
				// The flag word is the plugin's (after the switch, log 851).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSBOSS_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUBossControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = 341;
				obj->shadow_size = 85;
				obj->HitEffect = 1; // bleeds when shot
				bones[obj->bone_index + 1 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as \"Violent Night\" boss (hp %d)\n",
					        decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					// A pickup placed on the boss is its death drop (same rule as
					// the other NPCs); the collect is de-duplicated.
					NGTokyoSUCollectDropPickup(i);
					// A corpse restored from a save keeps its progression state.
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before this slot carried creature stats,
					// so both a fresh start and a restored live boss read hp <= 0
					// here (a boss mid-death-animation keeps its 0). Seed a fresh
					// boss into the IDLE hub (anim rel 2 / state 1) rather than its
					// natural rel-0 init pose, which is the deferred leap-windup
					// state - see the TSBOSS_ constants.
					if (item->hit_points <= 0 && item->current_anim_state != TSBOSS_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index + 2;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSBOSS_STATE_IDLE;
						item->goal_anim_state = TSBOSS_STATE_IDLE;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_CENTAUR: {
				// DLL setup 0x10005030 (NOT 0x10008320, which is Larson's -
				// see the constants block for the correction): control
				// 0x10004c20, pivot 400, radius 341, shadow 85, blood on hit,
				// X+Y rotation flags on bone 10 (the DLL's `or dword [bones +
				// bone_index*4 + 0xa0], 0xc` - 0xa0 bytes is 40 ints, i.e.
				// bone 10), hp from the record else the fallback 50 (Kitten's
				// record carries no hp word, so the fallback is what is used).
				// The flag word is the plugin's (after the switch, log 851).
				//
				// bite_offset is deliberately NOT set: the old value (10) came
				// from Larson's setup, and the centaur's own setup never
				// touches [obj+0x30].
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSCENTAUR_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUCentaurControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSCENTAUR_PIVOT;
				obj->radius = TSCENTAUR_RADIUS;
				obj->shadow_size = TSCENTAUR_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				bones[obj->bone_index + 10 * 4] |= X_ROTATION_FLAG;
				bones[obj->bone_index + 10 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as centaur (hp %d, projectile type %#x)\n",
					        decl->slot, hp,
					        NGTokyoSUProjectileTypeFor(TOKYOSU_NPC_TYPE_CENTAUR, 0));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSCENTAUR_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSCENTAUR_STATE_HUB;
						item->goal_anim_state = TSCENTAUR_STATE_HUB;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_COWBOY: {
				// DLL setup 0x10005880: control 0x10005530, radius 102, pivot
				// 0, shadow 128, bite_offset 0x8010 (two guns, bite-table
				// entries 16 and 17 - see TSCOWBOY_BITE_OFFSET; the old decode
				// had merged the two fields into one "implausible 0x8010
				// shadow" and substituted 85 - log 426). Blood on hit. No bone rotation flags are set
				// by this setup (unlike dog/boss/sentry) - confirmed absent,
				// not overlooked. Both declared types (0xb8 slot 429 hp 10000,
				// 0xb9 slot 431 hp 450) share this one control and setup,
				// differing only in the script's own hp/damage words.
				// The flag word is the plugin's (after the switch, log 851).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSCOWBOY_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUCowboyControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSCOWBOY_RADIUS;
				obj->shadow_size = TSCOWBOY_SHADOW;
				obj->bite_offset = TSCOWBOY_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when shot

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as cowboy (type 0x%x, hp %d)\n",
					        decl->slot, decl->npc_type, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSCOWBOY_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSCOWBOY_STATE_IDLE;
						item->goal_anim_state = TSCOWBOY_STATE_IDLE;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_HARPY: {
				// Stats not independently confirmed against the compiled DLL
				// (see the constants comment above) - radius/shadow reuse the
				// same defaults already established for sentry/cowboy in
				// this DLL build; hp comes straight from the script's own
				// record (45 in Kitten4, so the fallback below is inert here).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSHARPY_DEFAULT_HP;
				// The plugin's name for this type is "Warrior" - TR1's winged
				// mutant. Its setup (K 0x1000da60, Cleopatra build 0x10010000)
				// goes ahead only when BOTH projectile types of the variant's
				// own link record are set up: the first in family 0x80, the
				// second in family 0x90. Otherwise the slot stays scenery.
				{
					const NGTokyoSUSlotDecl *pa = NGTokyoSUFindDeclByType(NGTokyoSUProjectileTypeFor(decl->npc_type, 0));
					const NGTokyoSUSlotDecl *pb = NGTokyoSUFindDeclByType(NGTokyoSUProjectileTypeFor(decl->npc_type, 1));
					if (!pa || !pb || TOKYOSU_FAMILY(pa->npc_type) != TOKYOSU_NPC_TYPE_ORB_A ||
					    TOKYOSU_FAMILY(pb->npc_type) != TOKYOSU_NPC_TYPE_ORB_B) {
						NGLog(NG_LOG_TYPE_ERROR,
						      "TokyoSU: harpy type 0x%x (slot %d) is not set up - the plugin needs both of its "
						      "projectile types declared (Customize 1: a type of family 0x80, then one of 0x90)",
						      decl->npc_type, decl->slot);
						ng_tokyosu_slot_type_plus1[decl->slot] = 0;
						break;
					}
				}
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUHarpyControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = 102;
				obj->shadow_size = 128;
				obj->bite_offset = 0;
				obj->HitEffect = 1; // bleeds when shot

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as harpy (type 0x%x, hp %d)\n",
					        decl->slot, decl->npc_type, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// No discrete death-state marker exists for this type (see
					// above) - guard on ITEM_DEACTIVATED itself instead of a
					// TSHARPY_STATE_DEATH constant.
					if (item->hit_points <= 0 && item->status != ITEM_DEACTIVATED) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSHARPY_STATE_HUB;
						item->goal_anim_state = TSHARPY_STATE_HUB;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_TIGER: {
				// DLL setup near 0x10011d30: shadow 128 at 0x2e, no
				// bite_offset write, and a Y-rotation flag on bones int-index
				// 84 = mesh 22, the head (byte offset 0x150 - same offset as
				// the ABC dog's, which had it right all along). The flag was
				// missing here until log 426, which left the control's
				// CreatureJoint head-tracking inert at draw time.
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSTIGER_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUTigerControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSTIGER_PIVOT;
				obj->radius = TSTIGER_RADIUS;
				obj->shadow_size = TSTIGER_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x150], 8
				bones[obj->bone_index + 21 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as tiger (hp %d)\n", decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSTIGER_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSTIGER_STATE_HUB;
						item->goal_anim_state = TSTIGER_STATE_HUB;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_HUNTER: {
				// DLL setup 0x10013c33: shadow 128 at 0x2e, bite_offset 7 at
				// 0x30, and Y-rotation flags on bones int-indexes 16 and 52 =
				// meshes 5 (torso) and 14 (head) - matching the control's two
				// CreatureJoint slots (0 = torso yaw, 1 = head yaw). The old
				// X|Y quad on int-indexes 0/28 flagged the wrong bones with an
				// extra axis (log 426). The setup's own hp fallback is 20
				// (0x10013d03).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : 20;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUHunterControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSHUNTER_RADIUS;
				obj->shadow_size = TSHUNTER_SHADOW;
				obj->bite_offset = TSHUNTER_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x40/0xd0], 8
				bones[obj->bone_index + 4 * 4] |= Y_ROTATION_FLAG;
				bones[obj->bone_index + 13 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as hunter (hp %d)\n", decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSHUNTER_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						// rel 0 (the spawn/default anim) is authored as state 2
						// (WALK) for this slot - tr4_anims.py, slot 443. Seed
						// the state the animation really carries, as with the
						// bear below.
						item->current_anim_state = TSHUNTER_STATE_WALK;
						item->goal_anim_state = TSHUNTER_STATE_WALK;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_BEAR: {
				// DLL setup 0x100044d0: shadow 128 at 0x2e, no bite_offset
				// write, and a Y-rotation flag on bones int-index 52 = mesh
				// 14, the head (byte offset 0xd0). The flag was missing here
				// until log 426, which left the control's CreatureJoint
				// head-tracking inert at draw time; hp fallback 0x14 = 20
				// confirmed at 0x10004586.
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSBEAR_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUBearControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSBEAR_PIVOT;
				obj->radius = TSBEAR_RADIUS;
				obj->shadow_size = TSBEAR_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0xd0], 8
				bones[obj->bone_index + 13 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as bear (hp %d)\n", decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSBEAR_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						// rel 0, the placement animation, is state 1 - STOP.
						item->current_anim_state = TSBEAR_STATE_STOP;
						item->goal_anim_state = TSBEAR_STATE_STOP;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_GOON_SHOTGUN: {
				// DLL setup 0x100142a0: pivot 0, radius 102, shadow 128,
				// bite_offset 6, and Y-rotation flags on bones int-indexes 16
				// and 52 = meshes 5 (torso) and 14 (head), matching the
				// control's two CreatureJoint slots - the old decode had
				// every stat field shifted one slot and the same wrong X|Y
				// bone quad as the hunter (log 426).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSGOON_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUGoonShotgunControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSGOON_PIVOT;
				obj->radius = TSGOON_RADIUS;
				obj->shadow_size = TSGOON_SHADOW;
				obj->bite_offset = TSGOON_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x40/0xd0], 8
				bones[obj->bone_index + 4 * 4] |= Y_ROTATION_FLAG;
				bones[obj->bone_index + 13 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as goon shotgun (hp %d)\n", decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSGOON_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						// rel 0 (the spawn/default anim) is authored as state 1
						// - which for THIS type is the walk cycle, not a hub
						// pose (tr4_anims.py, slot 437).
						item->current_anim_state = TSGOON_STATE_WALK;
						item->goal_anim_state = TSGOON_STATE_WALK;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_GIANT_RAT: {
				// DLL setup 0x1000f030: a dependent registration - without a
				// category-1 record pairing it with a vole whose slot is set
				// up, the DLL skips the type without a word and the slot keeps
				// its own routines (an ANIMATING's: scenery). The note is
				// level 3, as the crocodile's.
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_VOLE)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: giant rat (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with a vole type whose slot is set up (record names %#x); items in the slot keep the "
					      "slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)NGTokyoSUProjectileTypeFor(decl->npc_type, 0));
					break;
				}
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSGRAT_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUGiantRatControl;
				obj->collision = CreatureCollision;
				obj->draw_routine = NGTokyoSUGiantRatDraw;
				obj->hit_points = hp;
				obj->pivot_length = TSGRAT_PIVOT;
				obj->radius = TSGRAT_RADIUS;
				obj->shadow_size = TSGRAT_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: bones[bone_index + 4] |= 8 - head yaw, CreatureJoint slot 0
				bones[obj->bone_index + 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as giant rat (hp %d, vole slot %d)\n",
					        decl->slot, hp, (int)NGTokyoSUGiantRatCompanionSlot(decl->slot));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					// A pickup placed on the rat is its death drop, same rule
					// as the other NPCs; de-duplicated internally.
					NGTokyoSUCollectDropPickup(i);
					// A corpse restored from a save keeps its progression state.
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before this slot carried creature
					// stats, so both a fresh start and a restored live rat
					// read hp <= 0 here; one mid-death-animation (in either
					// form) keeps its 0.
					bool dead_pose = item->item_flags[3]
						? item->current_anim_state == TSVOLE_STATE_DEATH
						: item->current_anim_state == TSGRAT_STATE_DEATH;
					if (item->hit_points <= 0 && !dead_pose) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_VOLE: {
				// DLL setup 0x1000ef10: stats only - no control, no collision.
				// The slot exists to carry the giant rat's water form; a
				// directly-placed vole item is inert scenery under the real
				// engine too.
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->hit_points = decl->hit_points >= 0 ? decl->hit_points : TSGRAT_DEFAULT_HP;
				obj->pivot_length = TSGRAT_PIVOT;
				obj->radius = TSGRAT_RADIUS;
				obj->shadow_size = TSGRAT_SHADOW;
				obj->HitEffect = 1;
				bones[obj->bone_index + 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as vole (stats only, the giant rat's water form)\n",
					        decl->slot);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_BARRACUDA: {
				// DLL setup 0x10003a80: control 0x10003770, initialise = stock
				// InitialiseCreature (thunk 0x10014290), draw = a thunk
				// straight to stock DrawAnimatingItem (so no draw_routine
				// here), collision CreatureCollision, radius 204, pivot 200,
				// shadow 128, water_creature, blood on hit, hp from the record
				// else the DLL's fallback (12 - Kitten's own record carries no
				// hp word, so this is the value actually used), a Y-rotation
				// flag on bones int-index 24 (the head - CreatureJoint slot 0,
				// which the control pins to 0). The flag word is the plugin's (after the switch, log 851). The DLL's 0x2e write is tomb4's shadow_size
				// (DrawAnimatingItem reads [obj+0x2e]) - the sibling cases
				// used to route it into the port-only aggression field, fixed
				// across the family in log 426.
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSBARRACUDA_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUBarracudaControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSBARRACUDA_PIVOT;
				obj->radius = TSBARRACUDA_RADIUS;
				obj->shadow_size = TSBARRACUDA_SHADOW;
				obj->water_creature = 1;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x60], 8
				bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as barracuda (hp %d)\n", decl->slot, hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					// A corpse restored from a save keeps its progression
					// state (a floated corpse also had after_death latched by
					// CreatureFloat before the save).
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// rel 0 (the placement anim) is authored as state 3, a
					// real control state - only the hp needs re-seeding, the
					// pose InitialiseItem gave the item is already the one the
					// real engine starts from.
					if (item->hit_points <= 0 && item->current_anim_state != TSBARRACUDA_STATE_DEATH) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_EVIL_LARA: {
				// DLL setup 0x10007710. Everything it writes to the object
				// record, in its own order, except the two savegame/AI flag
				// groups noted below.
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUEvilLaraControl;
				obj->collision = CreatureCollision;   // [obj+0x20] = 0x446BE0
				obj->hit_points = TSEVILLARA_HP;      // [obj+0x28] = 0x3e8
				obj->shadow_size = TSEVILLARA_SHADOW; // [obj+0x2e] = 0xa0
				obj->HitEffect = 1;                   // flags: &= ~0x800, |= 0x400 (bleeds)
				// The slot borrows LARA's animation data wholesale - this is
				// what lets the control copy Lara's anim_number/frame_number.
				obj->anim_index = objects[LARA].anim_index; // [obj+0x26]
				obj->frame_base = objects[LARA].frame_base; // [obj+8]
				// [bones + bone_index*4 + 0x60] |= 0xc and + 0xd0 |= 0xc:
				// X|Y rotation on the torso and head joints.
				bones[obj->bone_index + 6 * 4] |= X_ROTATION_FLAG | Y_ROTATION_FLAG;
				bones[obj->bone_index + 13 * 4] |= X_ROTATION_FLAG | Y_ROTATION_FLAG;
				// DELIBERATELY NOT MIRRORED, as with every other TokyoSU type
				// here: the DLL also sets intelligent and save_position /
				// save_hitpoints / save_flags / save_anim. Those change the
				// per-item savegame stream layout for the ANIMATING slot,
				// which would desync every save already written for it, and
				// the twin needs none of them - its entire state is re-derived
				// from Lara every frame. See docs/unimplemented-and-open.md.

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Evil Lara (hp %d, mirrors Lara about its placed sector)\n",
					        decl->slot, (int32_t)TSEVILLARA_HP);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					item->hit_points = TSEVILLARA_HP;
					// Read the pivot NOW, while items[] still holds the .tr4
					// placement - a restore has not run yet at this point.
					NGTokyoSUEvilLaraRegister(i);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_PIERRE: {
				// Later-build setup 0x10010670 - see the constants' comment.
				// The flag word is the plugin's (after the switch, log 851).
				int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSPIERRE_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUPierreControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSPIERRE_RADIUS;
				obj->shadow_size = TSPIERRE_SHADOW;
				obj->bite_offset = (int16_t)TSPIERRE_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x60], 8
				bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Pierre (type 0x%x, hp %d, runs at %d)\n",
					        decl->slot, decl->npc_type, hp, (hp * 4) / 7);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSPIERRE_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = TSPIERRE_STATE_STOP; // animation 0 is the stop pose
						item->goal_anim_state = TSPIERRE_STATE_STOP;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_LARSON: {
				// ABC 0x10008500 (K 0x10008300, Cleopatra 0x100085a0) - see the
				// constants' comment. The draw is a thunk to stock
				// DrawAnimatingItem, so no draw_routine here; the flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSLARSON_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSULarsonControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSPIERRE_RADIUS;
				obj->shadow_size = TSPIERRE_SHADOW;
				obj->bite_offset = TSLARSON_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when shot
				if (obj->nmeshes > 7) { // the DLL does not test; memory safety only (bone 6 is mesh 7's)
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSLARSON_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Larson (hp %d, animation 0 state %d, "
					        "death animation rel %d state %d)\n", decl->slot, hp, anims[a0].current_anim_state,
					        TSLARSON_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem has already put the item in animation 0,
					// as InitialiseCreature does on the original; the type's
					// hit points come with the level-load pass. After a restore
					// the save's pose stands and a live Larson reads hp <= 0
					// here (the saved number is put back straight after, chunk
					// 0x845A) - as for the wolf, log 850.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSPIERRE_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_MERC1: {
				// ABC 0x10009980 (K 0x100095d0, Cleopatra 0x1000b960) - see the
				// constants' comment. The draw is the DrawAnimatingItem thunk, so
				// no draw_routine here; the flag word is the plugin's (after the
				// switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSMERC1_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUMerc1Control;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSMERC1_RADIUS;
				obj->shadow_size = TSMERC1_SHADOW;
				obj->bite_offset = TSMERC1_BITE_OFFSET; // where the gun flash is drawn
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4 + 0x60 / 0x80], 8. The DLL
				// does not test the mesh count; memory safety only.
				if (obj->nmeshes > 7)
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
				if (obj->nmeshes > 9)
					bones[obj->bone_index + 8 * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSMERC1_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Mercenary 1 (hp %d, bite offset %d, "
					        "animation 0 state %d, death animation rel %d state %d)\n", decl->slot, hp,
					        (int32_t)obj->bite_offset, anims[a0].current_anim_state, TSMERC1_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSMERC1_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_GOON_SILENCER: {
				// ABC 0x1000aaa0 (K 0x1000a670, Cleopatra 0x1000ca70) - see the
				// constants' comment. The draw is the DrawAnimatingItem thunk, so
				// no draw_routine here; the flag word is the plugin's (after the
				// switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSGSIL_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUGoonSilencerControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSGSIL_PIVOT;
				obj->radius = TSGSIL_RADIUS;
				obj->shadow_size = TSGSIL_SHADOW;
				obj->bite_offset = TSGSIL_BITE_OFFSET; // where the gun flash is drawn
				obj->HitEffect = 1; // bleeds when shot
				// DLL: or dword [bones + bone_index*4], 8 - bone 0. The DLL does
				// not test the mesh count; memory safety only.
				if (obj->nmeshes > 1)
					bones[obj->bone_index] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSGSIL_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Goon Silencer (hp %d, bite offset %d, "
					        "animation 0 state %d, death animations rel %d / %d states %d / %d)\n", decl->slot, hp,
					        (int32_t)obj->bite_offset, anims[a0].current_anim_state, TSGSIL_DEATH_ANIM_REL,
					        TSGSIL_DEATH_ANIM_REL + 1, death < num_anims ? anims[death].current_anim_state : -1,
					        death + 1 < num_anims ? anims[death + 1].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSGSIL_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_MONK: {
				// ABC 0x1000c830 (K 0x1000c220, Cleopatra 0x1000e770) - see the
				// constants' comment. Its initialise is a thunk to
				// InitialiseCreature and its draw the DrawAnimatingItem thunk, so
				// neither is set here; the flag word is the plugin's (after the
				// switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSMONK_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUMonkControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSMONK_RADIUS;
				obj->shadow_size = TSMONK_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				if (obj->nmeshes > 7) // the DLL does not test; memory safety only
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSMONK_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as monk (hp %d, %d meshes, animation 0 state %d, "
					        "death animations rel %d / %d states %d / %d)\n", decl->slot, hp, (int32_t)obj->nmeshes,
					        anims[a0].current_anim_state, TSMONK_DEATH_ANIM_REL, TSMONK_DEATH_ANIM_REL + 1,
					        death < num_anims ? anims[death].current_anim_state : -1,
					        death + 1 < num_anims ? anims[death + 1].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSMONK_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_TREX1:
			case TOKYOSU_NPC_TYPE_TREX: {
				// ABC 0x10012c90 / 0x10012e30 (K 0x10012290 / 0x10012430,
				// Cleopatra 0x10016ee0 / 0x10017080) - see the constants'
				// comment. Its initialise is InitialiseCreature and its draw
				// the DrawAnimatingItem thunk, so neither is set here; the flag
				// word is the plugin's (after the switch, log 851).
				const bool rex1 = TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_TREX1;
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSTREX_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUTRexControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = rex1 ? TSTREX1_PIVOT : TSTREX_PIVOT;
				obj->radius = TSTREX_RADIUS;
				obj->shadow_size = rex1 ? TSTREX1_SHADOW : TSTREX_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// The DLL does not test the mesh count; memory safety only.
				if (obj->nmeshes > 11)
					bones[obj->bone_index + 10 * 4] |= Y_ROTATION_FLAG;
				if (rex1 && obj->nmeshes > 12)
					bones[obj->bone_index + 11 * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t kill = a0 + TSTREX_KILL_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (hp %d, %d meshes, pivot %d, shadow %d, "
					        "animation 0 state %d, death animation rel %d, kill animation rel %d state %d)\n",
					        decl->slot, rex1 ? "TRex1" : "TRex", hp, (int32_t)obj->nmeshes, (int32_t)obj->pivot_length,
					        (int32_t)obj->shadow_size, anims[a0].current_anim_state,
					        NGTokyoSUFindAnimRelForState(decl->slot, TSTREX_STATE_DEATH), TSTREX_KILL_ANIM_REL,
					        kill < num_anims ? anims[kill].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSTREX_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_GOON_STICK: {
				// ABC 0x1000b460 (K 0x1000b000, Cleopatra 0x1000d420) - see the
				// constants' comment. Its initialise is a thunk to
				// InitialiseCreature and its draw the DrawAnimatingItem thunk, so
				// neither is set here; the flag word is the plugin's (after the
				// switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSGSTICK_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUGoonStickControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSGSTICK_RADIUS;
				obj->shadow_size = TSGSTICK_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 0 and 4 (`[bones + bone_index*4]`, `+ 0x40`); the DLL does
				// not test the mesh count - memory safety only.
				if (obj->nmeshes > 1)
					bones[obj->bone_index] |= Y_ROTATION_FLAG;
				if (obj->nmeshes > 5)
					bones[obj->bone_index + 4 * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSGSTICK_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Goon Stick (hp %d, words 1..3 %d %d %d, %d meshes, "
					        "animation 0 state %d, death animation rel %d state %d)\n", decl->slot, hp, decl->damage[0],
					        decl->damage[1], decl->damage[2], (int32_t)obj->nmeshes, anims[a0].current_anim_state,
					        TSGSTICK_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSGSTICK_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_LIZARD: {
				// Cleopatra 0x10009cd0 - see the section's comment. Its initialise
				// is InitialiseCreature and its draw the DrawAnimatingItem thunk,
				// so neither is set here; the flag word is the plugin's (after the
				// switch, log 851).
				if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: type 0x%x (slot %d) is the Lizard of Cleopatra's build - this game's build of the "
					      "plugin has no such type and drops the record; items in the slot keep the slot's own routines",
					      decl->npc_type, decl->slot);
					break;
				}
				const int32_t gas_type = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				if (!NGTokyoSUPartnerPaired(decl, 0, TOKYOSU_NPC_TYPE_GAS)) {
					// 0x10009d00..0x10009d41: skipped without a word.
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Lizard (type 0x%x, slot %d) is not set up - no category-1 record names a Gas type "
					      "first whose slot is set up (the record names %#x); items in the slot keep the slot's own "
					      "routines, as on the original", decl->npc_type, decl->slot, (uint32_t)(uint16_t)gas_type);
					break;
				}
				const int16_t hp = decl->hit_points != -1 ? decl->hit_points : TSLIZARD_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSULizardControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSLIZARD_RADIUS;
				obj->shadow_size = TSLIZARD_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 1 and 9 (`[bones + bone_index*4 + 0x10]`, `+ 0x90`), the Z
				// bit; the DLL does not test the mesh count - memory safety only.
				if (obj->nmeshes > TSLIZARD_BONE_A + 1)
					bones[obj->bone_index + TSLIZARD_BONE_A * 4] |= Z_ROTATION_FLAG;
				if (obj->nmeshes > TSLIZARD_BONE_B + 1)
					bones[obj->bone_index + TSLIZARD_BONE_B * 4] |= Z_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSLIZARD_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Lizard (hp %d, words 1..2 %d %d, %d meshes, "
					        "animation 0 state %d, death animation rel %d state %d, Gas type %#x on slot %d)\n",
					        decl->slot, hp, decl->damage[0], decl->damage[1], (int32_t)obj->nmeshes,
					        anims[a0].current_anim_state, TSLIZARD_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1, (uint32_t)gas_type,
					        NGTokyoSUPartnerSlot(decl->slot, 0));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for the Goon Stick: animation 0 from InitialiseItem, the
					// type's hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSLIZARD_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SWAT:
			case TOKYOSU_NPC_TYPE_SWAT_PLUS:
			case TOKYOSU_NPC_TYPE_BLUE_GUARD:
			case TOKYOSU_NPC_TYPE_MAFIA:
			case TOKYOSU_NPC_TYPE_SCIENTIST:
			case TOKYOSU_NPC_TYPE_MAFIA2: {
				// Mafia 2 (0x1000ab30, log 881) is the Blue Guard's setup but
				// for its own initialise and control, bite_offset 0x8014, hit
				// points 26 and a third swap mesh (7) - see its section.
				// Cleopatra 0x10012dd0 (the Swat), 0x100130f0 (the Swat Plus,
				// log 876), 0x10012ab0 (the Blue Guard, log 877), 0x10013410
				// (the Mafia, log 878) and 0x10013730 (the Scientist, log 879):
				// the same 222 instructions but for the type, its name and its
				// record - and the
				// Blue Guard's masks (mask4 0xd: the zone entry, in
				// NGTokyoSUBeforeCreateZone; mask9 0x1e2: the climbs and drops,
				// NGTokyoSUVaultService) and its bite_offset, 18 for 19; the
				// Scientist's 217, its mask9 0xe0 (no gun flash) and NO
				// bite_offset write (the Swat's `mov word [obj + 0x30], 0x13`
				// and its guard are not in it: the slot keeps the value it had,
				// as the centaur's does) - see the guard section's comment. The draw is the
				// DrawAnimatingItem thunk, so not set here; the flag word is the
				// plugin's, with save_mesh (after the switch, log 851).
				const char *guard_name = NGTokyoSUGuardName(TOKYOSU_FAMILY(decl->npc_type));
				if (NGTokyoSUPluginBuild() != TOKYOSU_BUILD_LATE) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: type 0x%x (slot %d) is the %s of Cleopatra's build - this game's build of the "
					      "plugin has no such type and drops the record; items in the slot keep the slot's own routines",
					      decl->npc_type, decl->slot, guard_name);
					break;
				}
				OBJECT_INFO *obj = &objects[decl->slot];
				const bool was_intelligent = obj->intelligent; // before the flag word below
				const bool mafia2 = TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_MAFIA2;
				const int16_t hp = decl->hit_points != -1 ? decl->hit_points : mafia2 ? TSMAFIA2_HP : TSGUARD_SWAT_HP;
				// for an item created later
				obj->initialise = mafia2 ? NGTokyoSUMafia2InitialiseItem : NGTokyoSUGuardInitialiseItem;
				obj->control = mafia2 ? NGTokyoSUMafia2Control : NGTokyoSUGuardControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSGUARD_PIVOT;
				obj->radius = TSGUARD_RADIUS;
				obj->shadow_size = TSGUARD_SHADOW;
				if (mafia2)
					obj->bite_offset = (int16_t)TSMAFIA2_BITE; // 0x1000abb3: two guns, entries 20 and 21
				else if (TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_BLUE_GUARD)
					obj->bite_offset = TSGUARD_BITE_BLUE_GUARD;
				else if (TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_SCIENTIST)
					obj->bite_offset = TSGUARD_BITE;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 6 and 13 (`[bones + bone_index*4 + 0x60]`, `+ 0xd0`), X and
				// Y; the DLL does not test the mesh count - memory safety only.
				if (obj->nmeshes > TSGUARD_TORSO_BONE + 1)
					bones[obj->bone_index + TSGUARD_TORSO_BONE * 4] |= X_ROTATION_FLAG | Y_ROTATION_FLAG;
				if (obj->nmeshes > TSGUARD_HEAD_BONE + 1)
					bones[obj->bone_index + TSGUARD_HEAD_BONE * 4] |= X_ROTATION_FLAG | Y_ROTATION_FLAG;
				// Category 8 (0x10012f61): set, never cleared.
				const int32_t head_word = NGTokyoSUHeadWordForType(decl->npc_type);
				if (head_word > 0)
					obj->explodable_meshbits = TSGUARD_HEAD_MESHBIT;
				// Category 9 (0x10012f8a / 0x10013018): the swap meshes of meshes 10
				// and 13 - Mafia 2's of 7 first (0x1000acde). The counts are memory
				// safety, not the DLL's.
				int32_t swapped = 0;
				for (int32_t k = mafia2 ? -1 : 0; k < 2; k++) {
					const int32_t m = k < 0 ? TSMAFIA2_SWAP_C : k ? TSGUARD_SWAP_B : TSGUARD_SWAP_A;
					int32_t from = -1, mesh2 = -1;
					if (!NGTokyoSUSwapMeshForType(decl->npc_type, m, &from, &mesh2)) {
						continue;
					}
					if ((uint16_t)(from - 1) > 0x206 || (uint16_t)mesh2 > 0x1f || from >= NUMBER_OBJECTS ||
					    !objects[from].loaded || obj->nmeshes <= m || objects[from].nmeshes <= mesh2) {
						continue;
					}
					meshes[obj->mesh_index + 2 * m + 1] = meshes[objects[from].mesh_index + 2 * mesh2];
					swapped |= k < 0 ? 4 : 1 << k;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU") && mafia2) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Mafia 2 (hp %d, word 1 %d, %d meshes, animation "
					        "0 state %d, rel 50 %s, explodable %#x (category 8: %d), swap meshes 7 / 10 / 13 %s / %s / "
					        "%s, bite_offset %#x)\n", decl->slot, hp, decl->damage[0], (int32_t)obj->nmeshes,
					        anims[obj->anim_index].current_anim_state,
					        obj->anim_index + 50 < num_anims ? "inside the level's animations"
					                                          : "past the level's animations",
					        (uint32_t)obj->explodable_meshbits, head_word, (swapped & 4) ? "set" : "none",
					        (swapped & 1) ? "set" : "none", (swapped & 2) ? "set" : "none",
					        (uint32_t)(uint16_t)obj->bite_offset);
				} else if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t last = a0 + 59; // rel 59, the last animation the initialise names
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (hp %d, words 1..2 %d %d, %d meshes, "
					        "animation 0 state %d, rel 59 %s, explodable %#x (category 8: %d), swap meshes 10 / 13 %s / "
					        "%s, bite_offset %d)\n", decl->slot, guard_name, hp, decl->damage[0], decl->damage[1], (int32_t)obj->nmeshes,
					        anims[a0].current_anim_state,
					        last < num_anims ? "inside the level's animations" : "past the level's animations",
					        (uint32_t)obj->explodable_meshbits, head_word, (swapped & 1) ? "set" : "none",
					        (swapped & 2) ? "set" : "none", (int32_t)obj->bite_offset);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (level_load) {
						// The level load's swap bits, before the guard's initialise: a
						// borrowed stock creature slot's own initialise may have set
						// some (InitialiseBaddy - log 872).
						item->meshswap_meshbits = 0;
						if (mafia2)
							NGTokyoSUMafia2Initialise(item);
						else
							NGTokyoSUGuardInitialise(item);
						NGTokyoSUAIPickups(item, was_intelligent);
						item->hit_points = hp;
					} else if (item->hit_points <= 0 && item->current_anim_state != TSGUARD_STATE_DEATH1 &&
					           item->current_anim_state != TSGUARD_STATE_DEATH2) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_DOG_TR2: {
				// ABC 0x10006f10 (K 0x10006d00, Cleopatra 0x10006fb0) - see the
				// constants' comment. Its initialise is InitialiseCreature and its
				// draw the DrawAnimatingItem thunk, so neither is set here; the
				// flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSDOG2_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUDog2Control;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSDOG2_PIVOT;
				obj->radius = TSDOG2_RADIUS;
				obj->shadow_size = TSDOG2_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// Bone 19 (`[bones + bone_index*4 + 0x130]`); the DLL does not test
				// the mesh count - memory safety only.
				if (obj->nmeshes > TSDOG2_HEAD_BONE)
					bones[obj->bone_index + TSDOG2_HEAD_BONE * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSDOG2_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Dog (hp %d, words 1..3 %d %d %d, %d meshes, "
					        "pivot %d radius %d, animation 0 state %d, death animation rel %d state %d)\n", decl->slot,
					        hp, decl->damage[0], decl->damage[1], decl->damage[2], (int32_t)obj->nmeshes,
					        (int32_t)obj->pivot_length, (int32_t)obj->radius, anims[a0].current_anim_state,
					        TSDOG2_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSDOG2_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SKATE_BOARD: {
				// K 0x1000f5e0 (ABC 0x1000fc70, Cleopatra 0x10013e80) - see the
				// Skate Kid's constants. Not a creature: drawn by the Kid's draw,
				// and an item of the slot placed in a level is scenery with no
				// control or collision. The flag word is set here, not by the
				// creature rule after the switch.
				OBJECT_INFO *obj = &objects[decl->slot];
				const uint8_t before = NGTokyoSUPackSlotBits(obj);
				obj->initialise = NULL;
				obj->collision = NULL;
				obj->control = NULL;
				obj->draw_routine = DrawAnimatingItem;
				obj->draw_routine_extra = NULL;
				obj->floor = NULL;
				obj->ceiling = NULL;
				obj->HitEffect = 0;
				obj->hit_points = 0;
				obj->non_lot = 0;
				obj->radius = 0;
				obj->pivot_length = 0;
				obj->bite_offset = 0;
				obj->save_position = 0;
				obj->save_anim = 0;
				obj->save_flags = 0;
				obj->save_hitpoints = 0;
				obj->save_mesh = 0;
				obj->shadow_size = 0;
				obj->undead = 0;
				obj->water_creature = 0;
				obj->semi_transparent = 0;
				obj->intelligent = 0;
				if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE) {
					obj->explodable_meshbits = 0; // Cleopatra 0x10013f9b, `[obj+0x38]`
				}
				NGTokyoSURecordSlotBits(decl->slot, before);
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Skate Board (type %#x, %d meshes, "
					        "animations from %d)\n", decl->slot, decl->npc_type, (int32_t)obj->nmeshes,
					        (int32_t)obj->anim_index);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SKATE_KID: {
				// K 0x1000f7e0 (ABC 0x1000fe70, Cleopatra 0x10014080) - see the
				// constants' comment. The initialise is InitialiseCreature (a
				// thunk), so it is not set here; the flag word is the plugin's
				// (after the switch, log 851).
				const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_SKATE_BOARD)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Skate Kid (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with a Skate Board type whose slot is set up (record names %#x); items in the slot keep "
					      "the slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)partner);
					break;
				}
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSKID_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUSkateKidControl;
				obj->collision = CreatureCollision;
				obj->draw_routine = NGTokyoSUSkateKidDraw;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSKID_RADIUS;
				obj->shadow_size = TSKID_SHADOW;
				obj->bite_offset = TSKID_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when hit
				// Bone 0 (`or [bones + bone_index*4], 8`); the DLL does not test the
				// mesh count - memory safety only.
				if (obj->nmeshes > 1)
					bones[obj->bone_index] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSKID_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Skate Kid (hp %d, words 1..2 %d %d, board "
					        "type %#x on slot %d, %d meshes, radius %d, bite offset %#x, animation 0 state %d, death "
					        "animation rel %d state %d)\n", decl->slot, hp, decl->damage[0], decl->damage[1],
					        partner, NGTokyoSUSkateBoardSlot(decl->slot), (int32_t)obj->nmeshes,
					        (int32_t)obj->radius, (uint32_t)obj->bite_offset, anims[a0].current_anim_state,
					        TSKID_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for the Dog: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSKID_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_MISTER_T: {
				// K 0x100035f0 (ABC 0x10003680, Cleopatra 0x10003770) - see the
				// constants' comment. The initialise is InitialiseCreature and the
				// draw DrawAnimatingItem (thunks both), so neither is set here; the
				// flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSMRT_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUMisterTControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSMRT_RADIUS;
				obj->shadow_size = TSMRT_SHADOW;
				obj->bite_offset = TSMRT_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when hit
				// Bone 0 (`or [bones + bone_index*4], 8`); the DLL does not test the
				// mesh count - memory safety only.
				if (obj->nmeshes > 1)
					bones[obj->bone_index] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSMRT_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Mister T (hp %d, word 1 %d, %d meshes, "
					        "radius %d, bite offset %u, animation 0 state %d, death animation rel %d state %d)\n",
					        decl->slot, hp, decl->damage[0], (int32_t)obj->nmeshes, (int32_t)obj->radius,
					        (uint32_t)obj->bite_offset, anims[a0].current_anim_state, TSMRT_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for the Dog: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass.
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSMRT_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_DUAL_GUN: {
				// K 0x10009fa0 (ABC 0x1000a380, Cleopatra 0x1000c350) - see the
				// constants' comment. The draw is the DrawAnimatingItem thunk, so
				// it is not set here; the flag word is the plugin's (after the
				// switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSDGUN_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUDualGunControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSDGUN_RADIUS;
				obj->shadow_size = TSDGUN_SHADOW;
				obj->bite_offset = TSDGUN_BITE_OFFSET;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 0, 2, 6 and 10 (`or [bones + bone_index*4 + 0 / 0x20 /
				// 0x60 / 0xa0], 8`); the DLL does not test the mesh count - memory
				// safety only.
				static const int32_t dgun_bones[4] = { 0, 2, 6, 10 };
				for (int32_t b = 0; b < 4; b++) {
					if (obj->nmeshes > dgun_bones[b] + 1)
						bones[obj->bone_index + 4 * dgun_bones[b]] |= Y_ROTATION_FLAG;
				}

				// The initialise (K 0x10009f30: InitialiseCreature, then
				// animation 3) ran before this slot carried the type, so its start
				// pose is put on each item on the level-load pass - before a
				// savegame, which brings its own, is read. The DLL does not test
				// that the model has that many animations; this only keeps the
				// index inside the level's.
				const int32_t start_anim = obj->anim_index + TSDGUN_START_ANIM_REL;
				const bool start_ok = start_anim < num_anims;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t death = obj->anim_index + TSDGUN_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Dual Gun (hp %d, words 1..3 %d %d %d, %d "
					        "meshes, radius %d, bite offset %#x, start animation rel %d state %d, death animation rel "
					        "%d state %d)\n", decl->slot, hp, decl->damage[0], decl->damage[1], decl->damage[2],
					        (int32_t)obj->nmeshes, (int32_t)obj->radius, (uint32_t)(uint16_t)obj->bite_offset,
					        TSDGUN_START_ANIM_REL, start_ok ? anims[start_anim].current_anim_state : -1,
					        TSDGUN_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSDGUN_STATE_DEATH)) {
						item->hit_points = hp;
					}
					if (level_load && start_ok) {
						item->anim_number = (int16_t)start_anim;
						item->frame_number = anims[start_anim].frame_base;
						item->current_anim_state = anims[start_anim].current_anim_state;
						item->goal_anim_state = item->current_anim_state;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_RIG_FLAMER: {
				// K 0x10013540 (ABC 0x10013f40, Cleopatra 0x10018560) - see the
				// constants' comment. The initialise is InitialiseCreature (a
				// thunk) and the draw the DrawAnimatingItem thunk, so neither is
				// set here; the flag word is the plugin's (after the switch, log
				// 851).
				const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_DRAGON_FIRE)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Rig Flamethrower (type 0x%x, slot %d) is not set up - no category-1 record pairs "
					      "it with a Dragon Fire type whose slot is set up (record names %#x); items in the slot keep "
					      "the slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)partner);
					break;
				}
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSFLAMER_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSURigFlamerControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = TSFLAMER_RADIUS;
				obj->shadow_size = TSFLAMER_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 4 and 13 (`or [bones + bone_index*4 + 0x40 / 0xd0], 8`);
				// the DLL does not test the mesh count - memory safety only.
				static const int32_t flamer_bones[2] = { 4, 13 };
				for (int32_t b = 0; b < 2; b++) {
					if (obj->nmeshes > flamer_bones[b] + 1)
						bones[obj->bone_index + 4 * flamer_bones[b]] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t death = obj->anim_index + TSFLAMER_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Rig Flamethrower (hp %d, word 1 %d, %d "
					        "meshes, radius %d, Dragon Fire type %#x on slot %d with %d meshes, death animation rel %d "
					        "state %d)\n", decl->slot, hp, decl->damage[0], (int32_t)obj->nmeshes,
					        (int32_t)obj->radius, (uint32_t)(uint16_t)partner, NGTokyoSUWaterFormSlot(decl->slot),
					        (int32_t)objects[NGTokyoSUWaterFormSlot(decl->slot)].nmeshes, TSFLAMER_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSFLAMER_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_KNIFETHROWER: {
				// K 0x10007df0 (ABC 0x10008000, Cleopatra 0x10008080) - see the
				// constants' comment. The initialise is InitialiseCreature (a
				// thunk) and the draw the DrawAnimatingItem thunk, so neither is
				// set here; the flag word is the plugin's (after the switch, log
				// 851).
				const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_KNIFE)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Knifethrower (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with a Knife type whose slot is set up (record names %#x); items in the slot keep the "
					      "slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)partner);
					break;
				}
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSKNIFER_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUKnifethrowerControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSKNIFER_PIVOT;
				obj->radius = TSKNIFER_RADIUS;
				obj->shadow_size = TSKNIFER_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				// Bones 0 and 8 (`or [bones + bone_index*4 + 0 / 0x80], 8`); the
				// DLL does not test the mesh count - memory safety only.
				static const int32_t knifer_bones[2] = { 0, 8 };
				for (int32_t b = 0; b < 2; b++) {
					if (obj->nmeshes > knifer_bones[b] + 1)
						bones[obj->bone_index + 4 * knifer_bones[b]] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t death = obj->anim_index + TSKNIFER_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Knifethrower (hp %d, %d meshes, radius %d, "
					        "pivot %d, Knife type %#x on slot %d with %d meshes, death animation rel %d state %d)\n",
					        decl->slot, hp, (int32_t)obj->nmeshes, (int32_t)obj->radius, (int32_t)obj->pivot_length,
					        (uint32_t)(uint16_t)partner, NGTokyoSUWaterFormSlot(decl->slot),
					        (int32_t)objects[NGTokyoSUWaterFormSlot(decl->slot)].nmeshes, TSKNIFER_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSKNIFER_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_WINSTON: {
				// K 0x10012e70 (ABC 0x10013870, Cleopatra 0x10017e80) - see the
				// constants' comment. The initialise is the exe's
				// InitialiseCreature and the draw the DrawAnimatingItem thunk,
				// so neither is set here; the flag word is the plugin's (after
				// the switch, log 851). The record's hit points are not used.
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUWinstonControl;
				obj->collision = ObjectCollision;
				obj->hit_points = TSWINSTON_HIT_POINTS;
				obj->pivot_length = 0;
				obj->radius = TSWINSTON_RADIUS;
				obj->shadow_size = TSWINSTON_SHADOW;
				obj->HitEffect = 0; // no blood
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Winston (hp %d - the record says %d, %d "
					        "meshes, radius %d, shadow %d, sound words %d %d %d %d)\n", decl->slot,
					        (int32_t)obj->hit_points, (int32_t)decl->hit_points, (int32_t)obj->nmeshes,
					        (int32_t)obj->radius, (int32_t)obj->shadow_size, NGTokyoSUSoundForSlot(decl->slot, 1),
					        NGTokyoSUSoundForSlot(decl->slot, 2), NGTokyoSUSoundForSlot(decl->slot, 3),
					        NGTokyoSUSoundForSlot(decl->slot, 4));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// On the original InitialiseItem gives every item the
					// slot's -16384, so Lara cannot aim at one not yet
					// triggered either; the control writes it again each frame.
					item->hit_points = TSWINSTON_HIT_POINTS;
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_EEL_BLACK:
			case TOKYOSU_NPC_TYPE_EEL_YELLOW: {
				// K 0x1000c7e0 / 0x1000c910 (ABC 0x1000ce10 / 0x1000cf50,
				// Cleopatra 0x1000ed90 / 0x1000eed0) - see the constants'
				// comment. Not a creature: the shared registration's clearing
				// and then the eel's own stores, flag word included, so the
				// creature rule after the switch leaves this slot alone.
				const NGTokyoSUEelKind *k = TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_EEL_BLACK
				                                ? &tokyosu_eel_black : &tokyosu_eel_yellow;
				OBJECT_INFO *obj = &objects[decl->slot];
				const uint8_t before = NGTokyoSUPackSlotBits(obj);
				obj->initialise = NULL;
				obj->floor = NULL;
				obj->ceiling = NULL;
				obj->draw_routine = DrawAnimatingItem;
				obj->draw_routine_extra = NULL;
				obj->bite_offset = 0;
				obj->undead = 0;
				obj->semi_transparent = 0;
				obj->intelligent = 0;
				obj->non_lot = 0;
				if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE) {
					obj->explodable_meshbits = 0; // Cleopatra 0x10005678, `[obj+0x38]`
				}
				obj->control = k == &tokyosu_eel_black ? NGTokyoSUBlackEelControl : NGTokyoSUYellowEelControl;
				obj->collision = CreatureCollision; // [obj+0x20] = 0x446be0
				obj->shadow_size = 0;
				obj->hit_points = decl->hit_points != -1 ? decl->hit_points : k->default_hp; // `cmp ax, -1`
				obj->radius = 0;
				obj->pivot_length = 0;
				obj->water_creature = 1;
				obj->HitEffect = 1; // blood
				obj->save_hitpoints = 1;
				obj->save_anim = 1;
				obj->save_flags = 1;
				obj->save_mesh = 0;
				obj->save_position = 1;
				NGTokyoSURecordSlotBits(decl->slot, before);
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (type %#x, hp %d - the record says %d, "
					        "damage word %d, %d meshes, %d animations from %d)\n", decl->slot, k->name,
					        decl->npc_type, (int32_t)obj->hit_points, (int32_t)decl->hit_points,
					        (int32_t)decl->damage[0], (int32_t)obj->nmeshes,
					        (int32_t)(decl->slot + 1 < NUMBER_OBJECTS && objects[decl->slot + 1].loaded
					                  ? objects[decl->slot + 1].anim_index - obj->anim_index : -1),
					        (int32_t)obj->anim_index);
				}

				// On the original the setup runs before the level's items are
				// initialised, so InitialiseItem gives each eel the slot's hit
				// points. Here the slot became an eel after InitialiseItem, so
				// the level-load pass does it; after a restore the save's
				// number stands (save_hitpoints). No drop pickups (an eel is not
				// intelligent, so GetCarriedItems passes it by) and nothing
				// about collidable - nothing clears it.
				if (level_load) {
					for (int32_t i = 0; i < level_items; i++) {
						if (items[i].object_number == decl->slot) {
							items[i].hit_points = obj->hit_points;
						}
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SPIDER:
			case TOKYOSU_NPC_TYPE_BIG_SPIDER: {
				// ABC 0x10011570 / 0x100116c0 (K 0x10010c80 / 0x10010dd0,
				// Cleopatra 0x100157c0 / 0x10015910) - see the constants'
				// comment. Its initialise is InitialiseCreature and its draw the
				// DrawAnimatingItem thunk, so neither is set here; the flag word
				// is the plugin's (after the switch, log 851).
				const bool big = TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_BIG_SPIDER;
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points
				                                         : (big ? TSBIGSPIDER_DEFAULT_HP : TSSPIDER_DEFAULT_HP);
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = big ? NGTokyoSUBigSpiderControl : NGTokyoSUSpiderControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = 0;
				obj->radius = big ? TSBIGSPIDER_RADIUS : TSSPIDER_RADIUS;
				obj->shadow_size = TSSPIDER_SHADOW;
				obj->HitEffect = 1; // bleeds when hit
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t a2 = a0 + 2; // the leap, or the giant spider's death
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (hp %d, words 1..3 %d %d %d, %d meshes, "
					        "radius %d, animation 0 state %d, animation rel 2 state %d)\n", decl->slot,
					        big ? "Big Spider" : "Spider", hp, decl->damage[0], decl->damage[1], decl->damage[2],
					        (int32_t)obj->nmeshes, (int32_t)obj->radius, anims[a0].current_anim_state,
					        a2 < num_anims ? anims[a2].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for Larson: animation 0 from InitialiseItem, the type's
					// hit points on the level-load pass. A dead small spider is
					// always a cleared body (it bursts the frame it dies).
					if (level_load || (item->hit_points <= 0 && (!big || item->current_anim_state != TSSPIDER_STATE_DEATH))) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_MONSTER_BIRD: {
				// K 0x100049e0 (ABC 0x10004ba0, Cleopatra 0x10004ca0) - see the
				// constants' comment. Initialise InitialiseCreature and the draw
				// the DrawAnimatingItem thunk, so neither is set here; the flag
				// word is the plugin's (after the switch, log 851); the zone is
				// NGTokyoSUBeforeCreateZone's.
				const int16_t hp = decl->hit_points != -1 ? decl->hit_points : TSBIRDM_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUMonsterBirdControl;
				obj->collision = CreatureCollision;
				obj->shadow_size = 0;
				obj->hit_points = hp;
				obj->radius = TSBIRDM_RADIUS;
				obj->pivot_length = 0;
				obj->HitEffect = 1; // bleeds when hit
				bones[obj->bone_index + 14 * 4] |= Y_ROTATION_FLAG;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index, a20 = a0 + TSBIRDM_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Monster Bird (type %#x, hp %d - the record says %d, "
					        "words 1..4 %d %d %d %d, %d meshes, radius %d, animation 0 state %d, animation rel 20 %s state %d)\n",
					        decl->slot, decl->npc_type, hp, decl->hit_points, decl->damage[0], decl->damage[1], decl->damage[2],
					        decl->damage[3], (int32_t)obj->nmeshes, (int32_t)obj->radius, anims[a0].current_anim_state,
					        a20 < num_anims ? "exists," : "MISSING -", a20 < num_anims ? anims[a20].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for the spiders: the type's hit points on the level-load
					// pass (InitialiseItem ran before the slot became a bird).
					if (level_load || (item->hit_points <= 0 && item->current_anim_state != TSBIRDM_STATE_DEATH)) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SPEAR_STATUE: {
				// K 0x10010280 (ABC 0x10010ae0, Cleopatra 0x10014d10) - see the
				// Spear Guardian's section. The Skate Board's setup, field for
				// field: no creature, the stone meshes the guardian borrows. The
				// flag word is set here, not by the creature rule after the switch.
				OBJECT_INFO *obj = &objects[decl->slot];
				const uint8_t before = NGTokyoSUPackSlotBits(obj);
				obj->initialise = NULL;
				obj->collision = NULL;
				obj->control = NULL;
				obj->draw_routine = DrawAnimatingItem;
				obj->draw_routine_extra = NULL;
				obj->floor = NULL;
				obj->ceiling = NULL;
				obj->HitEffect = 0;
				obj->hit_points = 0;
				obj->non_lot = 0;
				obj->radius = 0;
				obj->pivot_length = 0;
				obj->bite_offset = 0;
				obj->save_position = 0;
				obj->save_anim = 0;
				obj->save_flags = 0;
				obj->save_hitpoints = 0;
				obj->save_mesh = 0;
				obj->shadow_size = 0;
				obj->undead = 0;
				obj->water_creature = 0;
				obj->semi_transparent = 0;
				obj->intelligent = 0;
				if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE) {
					obj->explodable_meshbits = 0; // Cleopatra 0x10014ec8, `[obj+0x38]`
				}
				NGTokyoSURecordSlotBits(decl->slot, before);
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Spear Guardian Statue (type %#x, %d meshes)\n",
					        decl->slot, decl->npc_type, (int32_t)obj->nmeshes);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN: {
				// K 0x10010480 (ABC 0x10010ce0, Cleopatra 0x10014f10) - see the
				// section's comment. A dependent registration, as the
				// crocodile's (log 849): the level's category-1 record must name
				// a statue-family type for this one, and that type's slot must
				// be set up - otherwise the DLL skips the type without a word
				// (K 0x100104a4..0x100104f5) and the slot keeps its own
				// routines. The initialise and the draw (a DrawAnimatingItem
				// thunk) are not set here; the flag word is the plugin's plus
				// save_mesh (after the switch).
				const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_SPEAR_STATUE)) { // the crocodile's test, by family
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Spear Guardian (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with a Spear Guardian Statue type whose slot is set up (record names %#x); items in the slot "
					      "keep the slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)partner);
					break;
				}
				const int32_t statue_slot = NGTokyoSUWaterFormSlot(decl->slot);
				const int16_t hp = decl->hit_points != -1 ? decl->hit_points : TSSPEARG_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUSpearGuardianControl;
				obj->collision = CreatureCollision;
				obj->shadow_size = TSSPEARG_SHADOW;
				obj->hit_points = hp;
				obj->radius = TSSPEARG_RADIUS;
				obj->pivot_length = 0;
				obj->HitEffect = 1; // bleeds when hit
				if (obj->nmeshes > 13) { // the DLL does not test; memory safety only (bone 12 is mesh 13's)
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
					bones[obj->bone_index + 12 * 4] |= Y_ROTATION_FLAG;
				}
				// K 0x1001064e: every mesh's primary entry becomes the statue's.
				// The DLL tests neither model's size; the bound keeps the copy
				// inside the table (two entries a mesh).
				const OBJECT_INFO *statue = &objects[statue_slot];
				int32_t copied = 0;
				for (int32_t m = 0; m < obj->nmeshes; m++) {
					const int32_t dst = obj->mesh_index + 2 * m, src = statue->mesh_index + 2 * m;
					if (dst < 0 || src < 0 || dst >= 2 * num_meshes || src >= 2 * num_meshes) {
						break;
					}
					meshes[dst] = meshes[src];
					copied++;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t a48 = a0 + TSSPEARG_START_ANIM_REL, a49 = a0 + TSSPEARG_KILL_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Spear Guardian (type %#x, hp %d - the record "
					        "says %d, words 1..6 %d %d %d %d %d %d, extra words 0..2 %d %d %d, %d meshes, statue type "
					        "%#x on slot %d with %d meshes, %d copied, animation rel 48 %s state %d, rel 49 %s state %d)\n",
					        decl->slot, decl->npc_type, hp, decl->hit_points, decl->damage[0], decl->damage[1],
					        decl->damage[2], decl->damage[3], decl->damage[4], decl->damage[5],
					        NGTokyoSUSoundForSlot(decl->slot, 0), NGTokyoSUSoundForSlot(decl->slot, 1),
					        NGTokyoSUSoundForSlot(decl->slot, 2), (int32_t)obj->nmeshes, (uint32_t)partner, statue_slot,
					        (int32_t)statue->nmeshes, copied, a48 < num_anims ? "exists," : "MISSING -",
					        a48 < num_anims ? anims[a48].current_anim_state : -1, a49 < num_anims ? "exists," : "MISSING -",
					        a49 < num_anims ? anims[a49].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// On the original the initialise runs inside InitialiseItem;
					// here the slot became a guardian after it, so the level-load
					// pass does it, with the type's hit points. After a restore the
					// save's pose, status and meshes stand, and a live guardian
					// reads hp <= 0 here (the saved number is put back straight
					// after, chunk 0x845A) - as for the wolf.
					if (level_load) {
						item->hit_points = hp;
						NGTokyoSUSpearGuardianInitialise(item);
					} else if (item->hit_points <= 0 && item->current_anim_state != TSSPEARG_STATE_DEATH) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SWORD_STATUE: {
				// K 0x10011600 (ABC 0x10011f70, Cleopatra 0x100161c0) - the Spear
				// Guardian Statue's setup for family 0x190, see the Sword
				// Guardian's section: no creature, the stone meshes the guardian
				// borrows. The flag word is set here, not by the creature rule.
				OBJECT_INFO *obj = &objects[decl->slot];
				const uint8_t before = NGTokyoSUPackSlotBits(obj);
				obj->initialise = NULL;
				obj->collision = NULL;
				obj->control = NULL;
				obj->draw_routine = DrawAnimatingItem;
				obj->draw_routine_extra = NULL;
				obj->floor = NULL;
				obj->ceiling = NULL;
				obj->HitEffect = 0;
				obj->hit_points = 0;
				obj->non_lot = 0;
				obj->radius = 0;
				obj->pivot_length = 0;
				obj->bite_offset = 0;
				obj->save_position = 0;
				obj->save_anim = 0;
				obj->save_flags = 0;
				obj->save_hitpoints = 0;
				obj->save_mesh = 0;
				obj->shadow_size = 0;
				obj->undead = 0;
				obj->water_creature = 0;
				obj->semi_transparent = 0;
				obj->intelligent = 0;
				if (NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE) {
					obj->explodable_meshbits = 0; // Cleopatra 0x10016378, `[obj+0x38]`
				}
				NGTokyoSURecordSlotBits(decl->slot, before);
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Sword Guardian Statue (type %#x, %d meshes)\n",
					        decl->slot, decl->npc_type, (int32_t)obj->nmeshes);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_SWORD_GUARDIAN: {
				// K 0x10011800 (ABC 0x10012170, Cleopatra 0x100163c0) - see the
				// section's comment. Two dependent registrations: the level's
				// category-1 record must name a statue-family type first and a
				// Sparkles-family type second, and both types' slots must be
				// set up - otherwise the DLL skips the type without a word (K
				// 0x10011830..0x100118c3) and the slot keeps its own routines.
				// The initialise and the draw are not set here; the flag word
				// is the plugin's plus save_mesh (after the switch).
				const int32_t statue_type = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				const int32_t sparkles_type = NGTokyoSUProjectileTypeFor(decl->npc_type, 1);
				if (!NGTokyoSUPartnerPaired(decl, 0, TOKYOSU_NPC_TYPE_SWORD_STATUE) ||
				    !NGTokyoSUPartnerPaired(decl, 1, TOKYOSU_NPC_TYPE_SPARKLES)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: Sword Guardian (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with a Sword Guardian Statue type and a Sparkles type whose slots are set up (record names "
					      "%#x, %#x); items in the slot keep the slot's own routines, as on the original",
					      decl->npc_type, decl->slot, (uint32_t)(uint16_t)statue_type, (uint32_t)(uint16_t)sparkles_type);
					break;
				}
				const int32_t statue_slot = NGTokyoSUPartnerSlot(decl->slot, 0);
				const int32_t sparkles_slot = NGTokyoSUPartnerSlot(decl->slot, 1);
				const int16_t hp = decl->hit_points != -1 ? decl->hit_points : TSSWORDG_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUSwordGuardianControl;
				obj->collision = CreatureCollision;
				obj->shadow_size = TSSWORDG_SHADOW;
				obj->hit_points = hp;
				obj->radius = TSSWORDG_RADIUS;
				obj->pivot_length = 0;
				obj->HitEffect = 1; // bleeds when hit
				if (obj->nmeshes > 17) { // the DLL does not test; memory safety only (bone 16 is mesh 17's)
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
					bones[obj->bone_index + 16 * 4] |= Y_ROTATION_FLAG;
				}
				// K 0x10011999: every mesh's primary entry becomes the statue's,
				// bounded to the table as the Spear Guardian's copy.
				const OBJECT_INFO *statue = &objects[statue_slot];
				int32_t copied = 0;
				for (int32_t m = 0; m < obj->nmeshes; m++) {
					const int32_t dst = obj->mesh_index + 2 * m, src = statue->mesh_index + 2 * m;
					if (dst < 0 || src < 0 || dst >= 2 * num_meshes || src >= 2 * num_meshes) {
						break;
					}
					meshes[dst] = meshes[src];
					copied++;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as Sword Guardian (type %#x, hp %d - the record "
					        "says %d, words 1..3 %d %d %d, extra words 1..2 %d %d, %d meshes, statue type %#x on slot %d "
					        "with %d meshes, %d copied, Sparkles type %#x on slot %d with %d meshes, animation rel 0 "
					        "state %d)\n", decl->slot, decl->npc_type, hp, decl->hit_points, decl->damage[0],
					        decl->damage[1], decl->damage[2], NGTokyoSUSoundForSlot(decl->slot, 1),
					        NGTokyoSUSoundForSlot(decl->slot, 2), (int32_t)obj->nmeshes, (uint32_t)statue_type,
					        statue_slot, (int32_t)statue->nmeshes, copied, (uint32_t)sparkles_type, sparkles_slot,
					        (int32_t)objects[sparkles_slot].nmeshes, a0 < num_anims ? anims[a0].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// As for the Spear Guardian: the level-load pass runs the
					// initialise with the type's hit points; after a restore the
					// save's pose, status and meshes stand.
					if (level_load) {
						item->hit_points = hp;
						NGTokyoSUSwordGuardianInitialise(item);
					} else if (item->hit_points <= 0 && item->current_anim_state != TSSWORDG_STATE_DEATH) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_LION:
			case TOKYOSU_NPC_TYPE_LIONESS:
			case TOKYOSU_NPC_TYPE_PUMA:
			case TOKYOSU_NPC_TYPE_APE:
			case TOKYOSU_NPC_TYPE_YETI: {
				// Five setups of one shape (K 0x10008830 lion, 0x100089b0
				// lioness, 0x10008b30 puma, 0x10003150 ape, 0x100153c0 yeti): InitialiseCreature
				// and CreatureCollision, shadow 128, hit points from the record
				// else the type's own number, radius and pivot, blood on a hit,
				// and a Y rotation on the bone(s) its control turns:
				//   lion, lioness, puma  byte offset 0x130 = bone 19, the head
				//   ape            0xd0 = bone 13, the head
				//   yeti           0x60 and 0xe0 = bones 6 (torso, joint 0)
				//                  and 14 (head, joint 1)
				const int32_t family = TOKYOSU_FAMILY(decl->npc_type);
				const bool is_ape = family == TOKYOSU_NPC_TYPE_APE;
				const bool is_yeti = family == TOKYOSU_NPC_TYPE_YETI;
				const bool is_puma = family == TOKYOSU_NPC_TYPE_PUMA;
				const int16_t default_hp = is_yeti ? TSYETI_DEFAULT_HP : is_ape ? TSAPE_DEFAULT_HP :
				                           is_puma ? TSPUMA_DEFAULT_HP :
				                           family == TOKYOSU_NPC_TYPE_LIONESS ? TSLIONESS_DEFAULT_HP : TSLION_DEFAULT_HP;
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : default_hp;
				// The state the placement animation (rel 0) carries: STOP for
				// the cats and the ape, the first attack for the yeti, whose
				// animation 0 runs on into its STOP loop. No level with a puma
				// is installed to read its graph from, so the puma takes the
				// state its animation 0 carries - what InitialiseItem gives.
				const int16_t start_state = is_yeti ? TSYETI_STATE_ATTACK1 : is_ape ? TSAPE_STATE_STOP :
				                            is_puma ? anims[objects[decl->slot].anim_index].current_anim_state :
				                            TSLION_STATE_STOP;
				const int16_t death_state = is_yeti ? TSYETI_STATE_DEATH : is_ape ? TSAPE_STATE_DEATH : TSLION_STATE_DEATH;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->HitEffect = 1; // bleeds when shot
				if (is_yeti) {
					obj->control = NGTokyoSUYetiControl;
					obj->pivot_length = TSYETI_PIVOT;
					obj->radius = TSYETI_RADIUS;
					obj->shadow_size = TSYETI_SHADOW;
					bones[obj->bone_index + 6 * 4] |= Y_ROTATION_FLAG;
					bones[obj->bone_index + 14 * 4] |= Y_ROTATION_FLAG;
				} else if (is_ape) {
					obj->control = NGTokyoSUApeControl;
					obj->pivot_length = TSAPE_PIVOT;
					obj->radius = TSAPE_RADIUS;
					obj->shadow_size = TSAPE_SHADOW;
					bones[obj->bone_index + 13 * 4] |= Y_ROTATION_FLAG;
				} else {
					obj->control = NGTokyoSULionControl;
					obj->pivot_length = TSLION_PIVOT;
					obj->radius = TSLION_RADIUS;
					obj->shadow_size = TSLION_SHADOW;
					bones[obj->bone_index + 19 * 4] |= Y_ROTATION_FLAG;
				}

				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (hp %d)\n", decl->slot,
					        is_yeti ? "yeti" : is_ape ? "ape" : is_puma ? "puma" :
					        family == TOKYOSU_NPC_TYPE_LIONESS ? "lioness" : "lion", hp);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != death_state) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = start_state;
						item->goal_anim_state = start_state;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_MUMMY: {
				// K 0x1000cf40: InitialiseCreature (thunk 0x10014290) and
				// CreatureCollision, the draw a thunk to stock
				// DrawAnimatingItem (so no draw_routine here), no shadow,
				// radius and pivot 0, hit points from the record else 18,
				// blood on a hit, and a Y rotation on byte offset 0x20 =
				// bone 2, the one CreatureJoint slot 0 turns. The flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSMUMMY_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUMummyControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSMUMMY_PIVOT;
				obj->radius = TSMUMMY_RADIUS;
				obj->shadow_size = TSMUMMY_SHADOW;
				obj->HitEffect = 1; // bleeds when shot
				bones[obj->bone_index + 2 * 4] |= Y_ROTATION_FLAG;

				// No model of an installed level to read the graph from: the
				// standing state is what animation 0 carries (what
				// InitialiseItem gives), the fall the one the graph leads to.
				const int16_t start_state = anims[obj->anim_index].current_anim_state;
				const int32_t death_rel = NGTokyoSUMummyDeathAnimRel(decl->slot);
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as mummy (hp %d, animation 0 state %d, "
					        "fall animation rel %d)\n", decl->slot, hp, start_state, death_rel);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					if (item->hit_points <= 0 && item->current_anim_state != TSMUMMY_STATE_DEATH) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = start_state;
						item->goal_anim_state = start_state;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_BAT: {
				// K 0x10003db0: InitialiseCreature, CreatureCollision, the draw
				// a thunk to stock DrawAnimatingItem, shadow 128, radius 102,
				// pivot 0, hit points from the record else 1, blood on a hit,
				// no bone flags (the control turns no joint). The flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSBAT_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUBatControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSBAT_PIVOT;
				obj->radius = TSBAT_RADIUS;
				obj->shadow_size = TSBAT_SHADOW;
				obj->HitEffect = 1; // bleeds when shot

				// No model of an installed level: the perch is the state
				// animation 0 carries (what InitialiseItem gives), the death
				// the first animation of state 5 in the slot's own graph.
				const int16_t start_state = anims[obj->anim_index].current_anim_state;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as bat (hp %d, animation 0 state %d, "
					        "death animation rel %d)\n", decl->slot, hp, start_state,
					        NGTokyoSUFindAnimRelForState(decl->slot, TSBAT_STATE_DEATH));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// An item still in its placement pose is always seeded: a
					// model whose animation 0 carries state 4 or 5 is not a
					// falling or dead bat (the yeti's, borrowed in log 847,
					// starts in 4 and kept the slot's -16384 until this).
					const int16_t st = item->current_anim_state;
					if (item->hit_points <= 0 &&
					        (st == start_state || (st != TSBAT_STATE_FALL && st != TSBAT_STATE_DEATH))) {
						item->hit_points = hp;
						item->anim_number = obj->anim_index;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = start_state;
						item->goal_anim_state = start_state;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_CROW:
			case TOKYOSU_NPC_TYPE_EAGLE: {
				// K 0x100066f0 / 0x100071a0: the type's own initialise (below),
				// CreatureCollision, the draw a thunk to stock DrawAnimatingItem,
				// shadow 128, radius 204, pivot 0, hit points from the record
				// else 15 / 20, blood on a hit, no bone flags. The flag word is the plugin's (after the switch, log 851).
				const bool is_eagle = TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_EAGLE;
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points :
				                   is_eagle ? TSEAGLE_DEFAULT_HP : TSCROW_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUBirdControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSBIRD_PIVOT;
				obj->radius = TSBIRD_RADIUS;
				obj->shadow_size = TSBIRD_SHADOW;
				obj->HitEffect = 1; // bleeds when shot

				// The initialise (0x10006670 / 0x10007120) runs before this
				// slot carries the type, so its start pose is put on each fresh
				// item here: animation 14 / 5 in that animation's own state.
				// The DLL does not test that the model has that many; this
				// only keeps the index inside the level's animations.
				const int32_t start_anim = obj->anim_index + (is_eagle ? TSEAGLE_START_ANIM_REL : TSCROW_START_ANIM_REL);
				const bool start_ok = start_anim < num_anims;
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as %s (hp %d, start animation rel %d state %d, "
					        "death animation rel %d)\n", decl->slot, is_eagle ? "eagle" : "crow", hp,
					        start_anim - obj->anim_index, start_ok ? anims[start_anim].current_anim_state : -1,
					        NGTokyoSUFindAnimRelForState(decl->slot, TSBIRD_STATE_DEATH,
					                                     is_eagle ? TSEAGLE_FALL_ANIM_REL : TSCROW_FALL_ANIM_REL));
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// Seeded when still in the pose InitialiseItem gave it
					// (animation 0), or when not falling or dead.
					const int16_t st = item->current_anim_state;
					if (item->hit_points <= 0 && (item->anim_number == obj->anim_index ||
					        (st != TSBIRD_STATE_FALL && st != TSBIRD_STATE_DEATH))) {
						item->hit_points = hp;
						if (start_ok) {
							item->anim_number = (int16_t)start_anim;
							item->frame_number = anims[start_anim].frame_base;
							item->current_anim_state = anims[start_anim].current_anim_state;
							item->goal_anim_state = item->current_anim_state;
						}
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_ALLIGATOR: {
				// K 0x100060e0: stats only - no control, no collision, no draw.
				// The slot carries the crocodile's water form; a placed
				// alligator item is scenery on the original too. Shadow 85,
				// radius 341, pivot 600, hit points from the record else 20,
				// blood on a hit, a water creature (CreatureAnimation keeps a
				// swimmer under the water's ceiling while the crocodile wears
				// this slot), head yaw on bone 7. The flag word is the plugin's (after the switch, log 851).
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->hit_points = decl->hit_points >= 0 ? decl->hit_points : TSCROC_DEFAULT_HP;
				obj->pivot_length = TSCROC_PIVOT;
				obj->radius = TSCROC_RADIUS;
				obj->shadow_size = TSCROC_SHADOW;
				obj->HitEffect = 1;
				obj->water_creature = 1;
				if (obj->nmeshes > 8) { // the DLL does not test; memory safety only (bone 7 is mesh 8's)
					bones[obj->bone_index + 28] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t death = obj->anim_index + TSGATOR_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as alligator (stats only, the crocodile's "
					        "water form: hp %d, animation 0 state %d, death animation rel %d state %d)\n",
					        decl->slot, obj->hit_points, anims[obj->anim_index].current_anim_state,
					        TSGATOR_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_CROCODILE: {
				// K 0x10006220: a dependent registration. The level's
				// category-1 record must name an alligator-family type for
				// this one, and that type's slot must be set up - otherwise
				// the DLL skips the type without a word (0x10006241..
				// 0x1000628b) and the slot keeps its own routines (an
				// ANIMATING's: scenery). The note is level 3. The rest: the
				// initialise InitialiseCreature, CreatureCollision, the draw
				// above, shadow 85, radius 341, pivot 600, hit points from the
				// record else 20, blood on a hit, head yaw on bone 7.
				// The flag word is the plugin's (after the switch, log 851); it
				// is not a water creature (the DLL leaves the bit).
				const int32_t partner = NGTokyoSUProjectileTypeFor(decl->npc_type, 0);
				const int32_t gator_slot = NGTokyoSUCrocAlligatorSlot(decl->slot);
				if (!NGTokyoSUWaterFormPaired(decl, TOKYOSU_NPC_TYPE_ALLIGATOR)) {
					ng_tokyosu_slot_type_plus1[decl->slot] = 0;
					NGLog(NG_LOG_TYPE_NOTE,
					      "TokyoSU: crocodile (type 0x%x, slot %d) is not set up - no category-1 record pairs it "
					      "with an alligator type whose slot is set up (record names %#x); items in the slot keep "
					      "the slot's own routines, as on the original", decl->npc_type, decl->slot,
					      (uint32_t)(uint16_t)partner);
					break;
				}
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSCROC_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUCrocControl;
				obj->collision = CreatureCollision;
				obj->draw_routine = NGTokyoSUCrocDraw;
				obj->hit_points = hp;
				obj->pivot_length = TSCROC_PIVOT;
				obj->radius = TSCROC_RADIUS;
				obj->shadow_size = TSCROC_SHADOW;
				obj->HitEffect = 1;
				if (obj->nmeshes > 8) { // the DLL does not test; memory safety only (bone 7 is mesh 8's)
					bones[obj->bone_index + 28] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t death = obj->anim_index + TSCROC_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as crocodile (hp %d, alligator type %#x on "
					        "slot %d, animation 0 state %d, death animation rel %d state %d)\n", decl->slot, hp,
					        partner, gator_slot, anims[obj->anim_index].current_anim_state, TSCROC_DEATH_ANIM_REL,
					        death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// InitialiseItem ran before this slot carried creature
					// stats, so a fresh or restored live crocodile reads hp <= 0
					// here; one mid-death (in either form) keeps its number.
					const bool dead_pose = item->item_flags[3]
						? item->current_anim_state == TSGATOR_STATE_DEATH
						: item->current_anim_state == TSCROC_STATE_DEATH;
					if (item->hit_points <= 0 && !dead_pose) {
						item->hit_points = hp;
					}
				}
				break;
			}

			case TOKYOSU_NPC_TYPE_WOLF: {
				// ABC 0x10015430 (K 0x100149b0): the initialise 0x10014ec0
				// (InitialiseCreature, then asleep), CreatureCollision, the
				// draw a thunk to stock DrawAnimatingItem (so no draw_routine
				// here), shadow 128, radius 341, pivot 375, hit points from the
				// record else 6, blood on a hit, head yaw on byte offset 0x20 =
				// bone 2. The flag word is the plugin's (after the switch, log 851).
				const int16_t hp = decl->hit_points >= 0 ? decl->hit_points : TSWOLF_DEFAULT_HP;
				OBJECT_INFO *obj = &objects[decl->slot];
				obj->control = NGTokyoSUWolfControl;
				obj->collision = CreatureCollision;
				obj->hit_points = hp;
				obj->pivot_length = TSWOLF_PIVOT;
				obj->radius = TSWOLF_RADIUS;
				obj->shadow_size = TSWOLF_SHADOW;
				obj->HitEffect = 1;
				if (obj->nmeshes > 3) { // the DLL does not test; memory safety only (bone 2 is mesh 3's)
					bones[obj->bone_index + 2 * 4] |= Y_ROTATION_FLAG;
				}
				if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
					const int32_t a0 = obj->anim_index;
					const int32_t death = a0 + TSWOLF_DEATH_ANIM_REL;
					fprintf(stderr, "T4P_DEBUG_TOKYOSU: slot %d set up as wolf (hp %d, animation 0 state %d with "
					        "%d frames, death animation rel %d state %d)\n", decl->slot, hp,
					        anims[a0].current_anim_state, anims[a0].frame_end - anims[a0].frame_base + 1,
					        TSWOLF_DEATH_ANIM_REL, death < num_anims ? anims[death].current_anim_state : -1);
				}

				for (int32_t i = 0; i < level_items; i++) {
					ITEM_INFO *item = &items[i];
					if (item->object_number != decl->slot) {
						continue;
					}
					NGTokyoSUCollectDropPickup(i);
					if (item->flags & IFL_CLEARBODY) {
						item->after_death = 1;
						continue;
					}
					NGTokyoSUSeedCollidable(item);
					// On the original the plugin's setup installs the
					// initialise before the level's items are initialised, so
					// every wolf starts asleep with the type's hit points. Here
					// the slot became a wolf after InitialiseItem, so the
					// level-load pass does both. After a restore the save's pose
					// stands, and a live wolf reads hp <= 0 here (the saved
					// number is put back straight after, chunk 0x845A).
					if (level_load) {
						item->hit_points = hp;
						NGTokyoSUWolfSleepPose(item);
					} else if (item->hit_points <= 0 && item->current_anim_state != TSWOLF_STATE_DEATH) {
						item->hit_points = hp;
					}
				}
				break;
			}

			default:
				ng_tokyosu_slot_type_plus1[decl->slot] = 0;
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
				      "TokyoSU: NPC type 0x%x (slot %d) is not implemented - items in the slot stay scenery",
				      decl->npc_type, decl->slot);
				break;
		}
		// Every creature setup ends with the same flag word (log 851); a type
		// refused above (or not driven) has had its slot entry cleared, and the
		// Skate Board (no creature, log 863), the two eels (log 869) and the
		// two guardians' statues (no creature, logs 872 / 873) have set their
		// own. The Spear and Sword Guardians add save_mesh (logs 872 / 873), and
		// so do the Swat and the Swat Plus (0x10012ebe / 0x100131de `or 0x2000`,
		// logs 875 / 876).
		if (ng_tokyosu_slot_type_plus1[decl->slot] &&
		    TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_SKATE_BOARD &&
		    TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_EEL_BLACK &&
		    TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_EEL_YELLOW &&
		    TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_SPEAR_STATUE &&
		    TOKYOSU_FAMILY(decl->npc_type) != TOKYOSU_NPC_TYPE_SWORD_STATUE) {
			NGTokyoSUApplyCreatureSlotBits(&objects[decl->slot],
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_SWORD_GUARDIAN ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_SWAT ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_SWAT_PLUS ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_BLUE_GUARD ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_MAFIA ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_SCIENTIST ||
			                               TOKYOSU_FAMILY(decl->npc_type) == TOKYOSU_NPC_TYPE_MAFIA2);
			// The AI objects the creatures stand on: the six human types took theirs above, in the middle of their setup. No other type
			// reads the bits (the one caller of GetAITarget is theirs), but a level can ask for them, and the AI object is taken.
			if (level_load && !(NGTokyoSUPluginBuild() == TOKYOSU_BUILD_LATE && NGTokyoSUIsHumanFamily(TOKYOSU_FAMILY(decl->npc_type))))
				NGTokyoSUSlotAIPickups(decl->slot, had_ai_pickup);
		}
	}
}

// Turn each deferred NPC's slot into a creature for this level: install the
// control + creature collision and the object stats the AI reads, and seed the
// item's health and idle pose. Called once per level from NGLevelSetup, AFTER
// the item table is loaded.
//
// The slot gets the plugin's flag word (intelligent and the save bits,
// NGTokyoSUApplyCreatureSlotBits) since log 851; before, it was left
// non-intelligent with the slot's stock save bits (log 456).
static void NGTokyoSUSetupCreatures() {
	// Which ANIMATING slots host the NPCs (usually one).
	bool slot_done[NUMBER_OBJECTS] = { false };

	for (int32_t i = 0; i < ng_tokyosu_deferred_count; i++) {
		int32_t item_index = ng_tokyosu_deferred[i];
		if (item_index < 0 || item_index >= level_items) {
			continue;
		}
		ITEM_INFO *item = &items[item_index];
		int32_t slot = item->object_number;
		if (slot < 0 || slot >= NUMBER_OBJECTS) {
			continue;
		}

		// A GT_ENEMY_KILLED can watch an NPC that ALSO carries its own customize
		// declaration - the "Violent Night" boss (slot 427) is watched for its
		// death gate yet is declared type 0xc8, so the deferred scan swept it in.
		// Kitten Adventure's sentries/cowboys (slot 431 in L4/L5) are the same
		// situation. The gunman setup here would wrongly stamp it (hp 20, the
		// humanoid rig, its rel-0 leap pose). Leave any slot that has a distinct
		// declared setup (rat/dog/boss/sentry/cowboy) to
		// NGTokyoSUSetupDeclaredNPCSlots; the item still gets hidden-until-
		// triggered by the deferred loop in the caller.
		if (NGTokyoSUSlotHasOwnSetup(slot)) {
			continue;
		}

		if (!slot_done[slot]) {
			slot_done[slot] = true;
			NGTokyoSUSetupGunmanSlot(slot);
		}

		// Only (re-)seed the per-item creature state for a still-hidden NPC.
		// This runs on the restore path too (via sgRestoreGame), where a
		// triggered/dead NPC already has its correct restored anim, health and
		// (freshly re-allocated) creature slot - re-seeding it would reset a
		// mid-fight enemy to a full-health idle, or discard its baddie slot.
		if (NGTokyoSUNPCIsTriggered(item)) {
			continue;
		}

		// hit_points is not savegame-persisted for this slot (see above), so it
		// is seeded here; a fresh NPC therefore always starts at full health,
		// which is correct for the pre-ambush entry point. Nulling item->data
		// makes the first control tick allocate a baddie slot.
		item->hit_points = objects[slot].hit_points;
		item->collidable = 1;
		item->data = 0;
		// Start in the idle pose (rel 0 = state 2).
		item->anim_number = objects[slot].anim_index;
		item->frame_number = anims[item->anim_number].frame_base;
		item->current_anim_state = TSMERC_STATE_STOP;
		item->goal_anim_state = TSMERC_STATE_STOP;
	}
}

// The death animation (relative to the slot's anim_index) for whichever declared
// type this slot runs, or -1 when the type has no death animation to park on.
// Used only by NGTokyoSUReassertCorpse - see there for why a restored corpse has
// to be put back on its last death frame rather than left in its idle pose.
//
// A type is absent here when it does not animate its death: the harpy explodes
// outright the instant its hit points reach zero (CreatureDie), so its corpse is
// gone the same frame and there is nothing to park.
static int32_t NGTokyoSUDeathAnimRelForSlot(int32_t object_number) {
	for (int32_t i = 0; i < ng_tokyosu_slot_decl.Count(); i++) {
		const NGTokyoSUSlotDecl *d = &ng_tokyosu_slot_decl[i];
		if (d->slot != object_number || (d->level != 0 && d->level != gfCurrentLevel)) {
			continue;
		}
		switch (TOKYOSU_FAMILY(d->npc_type)) {
			case TOKYOSU_NPC_TYPE_RAT:           return TSRAT_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_GUNMAN:        return TSMERC_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_DOG:           return TSDOG_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_BOSS:          return TSBOSS_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_CENTAUR:       return TSCENTAUR_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_COWBOY:        return TSCOWBOY_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_PIERRE:        return TSPIERRE_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_LARSON:
				return objects[object_number].anim_index + TSLARSON_DEATH_ANIM_REL < num_anims ? TSLARSON_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_MERC1:
				return objects[object_number].anim_index + TSMERC1_DEATH_ANIM_REL < num_anims ? TSMERC1_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_GOON_SILENCER: // the first of its two
				return objects[object_number].anim_index + TSGSIL_DEATH_ANIM_REL < num_anims ? TSGSIL_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_MONK: // the first of its two
				return objects[object_number].anim_index + TSMONK_DEATH_ANIM_REL < num_anims ? TSMONK_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_TREX1:         // the level's own graph: STOP's way into state 5 (log 858)
			case TOKYOSU_NPC_TYPE_TREX:          return NGTokyoSUFindAnimRelForState(object_number, TSTREX_STATE_DEATH);
			case TOKYOSU_NPC_TYPE_MONSTER_BIRD:  // log 871
				return objects[object_number].anim_index + TSBIRDM_DEATH_ANIM_REL < num_anims ? TSBIRDM_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_SPEAR_GUARDIAN: // log 872: it bursts and leaves no body
			case TOKYOSU_NPC_TYPE_SWORD_GUARDIAN: // log 873: likewise
				return -1;
			case TOKYOSU_NPC_TYPE_BIG_SPIDER:    // log 859; the small spider bursts and leaves none
				return objects[object_number].anim_index + TSBIGSPIDER_DEATH_ANIM_REL < num_anims ? TSBIGSPIDER_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_GOON_STICK:    // log 861
				return objects[object_number].anim_index + TSGSTICK_DEATH_ANIM_REL < num_anims ? TSGSTICK_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_LIZARD:        // log 874
				return objects[object_number].anim_index + TSLIZARD_DEATH_ANIM_REL < num_anims ? TSLIZARD_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_SWAT:          // log 875: the front death (the back one is rel 16)
			case TOKYOSU_NPC_TYPE_SWAT_PLUS:     // log 876
			case TOKYOSU_NPC_TYPE_BLUE_GUARD:    // log 877
			case TOKYOSU_NPC_TYPE_MAFIA:         // log 878
			case TOKYOSU_NPC_TYPE_SCIENTIST:     // log 879
			case TOKYOSU_NPC_TYPE_MAFIA2:        // log 881: its own control, the same two deaths
				return objects[object_number].anim_index + TSGUARD_DEATH1_ANIM_REL < num_anims ? TSGUARD_DEATH1_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_DOG_TR2:       // log 862
				return objects[object_number].anim_index + TSDOG2_DEATH_ANIM_REL < num_anims ? TSDOG2_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_SKATE_KID:     // log 863
				return objects[object_number].anim_index + TSKID_DEATH_ANIM_REL < num_anims ? TSKID_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_MISTER_T:      // log 864
				return objects[object_number].anim_index + TSMRT_DEATH_ANIM_REL < num_anims ? TSMRT_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_DUAL_GUN:      // log 865
				return objects[object_number].anim_index + TSDGUN_DEATH_ANIM_REL < num_anims ? TSDGUN_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_RIG_FLAMER:    // log 866
				return objects[object_number].anim_index + TSFLAMER_DEATH_ANIM_REL < num_anims ? TSFLAMER_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_KNIFETHROWER:  // log 867
				return objects[object_number].anim_index + TSKNIFER_DEATH_ANIM_REL < num_anims ? TSKNIFER_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_TIGER:         return TSTIGER_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_HUNTER:        return TSHUNTER_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_BEAR:          return TSBEAR_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_GOON_SHOTGUN:  return TSGOON_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_VOLE:          return TSVOLE_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_BARRACUDA:     return TSBARRACUDA_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_LION:
			case TOKYOSU_NPC_TYPE_LIONESS:       return TSLION_DEATH_ANIM_REL; // the first of the two
			case TOKYOSU_NPC_TYPE_PUMA:          return TSPUMA_DEATH_ANIM_REL; // the first of the two
			case TOKYOSU_NPC_TYPE_APE:           return TSAPE_DEATH_ANIM_REL;  // the first of the two
			case TOKYOSU_NPC_TYPE_YETI:          return TSYETI_DEATH_ANIM_REL;
			case TOKYOSU_NPC_TYPE_MUMMY:         return NGTokyoSUMummyDeathAnimRel(object_number);
			case TOKYOSU_NPC_TYPE_BAT:           return NGTokyoSUFindAnimRelForState(object_number, TSBAT_STATE_DEATH);
			case TOKYOSU_NPC_TYPE_CROW:          return NGTokyoSUFindAnimRelForState(object_number, TSBIRD_STATE_DEATH,
			                                                                         TSCROW_FALL_ANIM_REL);
			case TOKYOSU_NPC_TYPE_EAGLE:         return NGTokyoSUFindAnimRelForState(object_number, TSBIRD_STATE_DEATH,
			                                                                         TSEAGLE_FALL_ANIM_REL);
			case TOKYOSU_NPC_TYPE_WOLF:          // the first of the three
				return objects[object_number].anim_index + TSWOLF_DEATH_ANIM_REL < num_anims ? TSWOLF_DEATH_ANIM_REL : -1;
			case TOKYOSU_NPC_TYPE_CROCODILE:     // the land death: a cleared body carries no form (log 849)
				return objects[object_number].anim_index + TSCROC_DEATH_ANIM_REL < num_anims ? TSCROC_DEATH_ANIM_REL : -1;
			default:                             return -1;
		}
	}
	// Not a declared slot: the GT_ENEMY_KILLED ambush trio runs the gunman graph.
	return NGTokyoSUIsDrivenNPCSlot(object_number) ? TSMERC_DEATH_ANIM_REL : -1;
}

// ---------------------------------------------------------------------------
// Savegame persistence of TokyoSU NPC health (chunk 0x845A).
//
// These slots deliberately keep `save_hitpoints` (and the rest of save_*)
// CLEAR - log 456, for savegame item-stream stability and interop with the
// real engine. The cost only became visible on a BOSS: the stock stream then
// carries no hit_points for the item, a restore leaves it at 0, and
// NGTokyoSUSetupDeclaredNPCSlots' "fill in an uninitialised NPC" guard reads
// that as fresh and re-seeds full health. Kitten Adventure level 5's
// doppelganger has 450 hit points and shoots back for 25 a bullet, so the
// player dies and reloads several times over one fight - and found the boss
// back at full every single time, which is indistinguishable from "it cannot
// be hurt". Verified directly: item 141 saved at 100 hp reloaded at 450.
//
// Persisting it in a private chunk keeps the stock stream byte-identical (so
// saves still interoperate both ways) and is the same answer the port already
// gave six times for effects that reverted on reload.
//
// SINCE LOG 851 the slots carry the plugin's save bits, so the stock stream
// holds the hit points too and this chunk repeats them. It is still written
// and read (the same number, applied after the stream) until the savegame
// session planned for older saves and Windows decides its fate.
#define MAX_TOKYOSU_SAVED_HP 64
static uint16_t ng_tokyosu_saved_hp_item[MAX_TOKYOSU_SAVED_HP];
static int16_t ng_tokyosu_saved_hp_value[MAX_TOKYOSU_SAVED_HP];
static int32_t ng_tokyosu_saved_hp_count = 0;

// Collected at save time: every live TokyoSU-driven NPC whose health differs
// from the object default, so an untouched level writes nothing.
int32_t NGTokyoSUCollectSavedHitPoints() {
	ng_tokyosu_saved_hp_count = 0;
	for (int32_t i = 0; i < level_items && ng_tokyosu_saved_hp_count < MAX_TOKYOSU_SAVED_HP; i++) {
		ITEM_INFO *item = &items[i];
		if (!NGTokyoSUIsDrivenNPCSlot(item->object_number))
			continue;
		// A corpse is already carried by the cleared-body machinery; only a
		// living, damaged NPC needs its number kept.
		if (item->hit_points <= 0 || item->hit_points == objects[item->object_number].hit_points)
			continue;
		ng_tokyosu_saved_hp_item[ng_tokyosu_saved_hp_count] = (uint16_t)i;
		ng_tokyosu_saved_hp_value[ng_tokyosu_saved_hp_count] = item->hit_points;
		ng_tokyosu_saved_hp_count++;
	}
	return ng_tokyosu_saved_hp_count;
}

bool NGTokyoSUGetSavedHitPoints(int32_t index, uint16_t *item_index, int16_t *hit_points) {
	if (index < 0 || index >= ng_tokyosu_saved_hp_count)
		return false;
	*item_index = ng_tokyosu_saved_hp_item[index];
	*hit_points = ng_tokyosu_saved_hp_value[index];
	return true;
}

// Restore is a TWO-STAGE affair, and the split is load-bearing. The NG chunk
// list is parsed EARLY in sgRestoreGame, well before that function calls
// NGTokyoSUHideUntriggeredNPCs() - which is what re-runs the slot setup and
// re-seeds health. Applying the saved number as the chunk is read would simply
// be overwritten a moment later. So the chunk reader only records, and
// NGTokyoSUApplyRestoredHitPoints() puts the numbers back afterwards. Same
// shape as the deferred cleared-body heal of log 429.
static uint16_t ng_tokyosu_pending_hp_item[MAX_TOKYOSU_SAVED_HP];
static int16_t ng_tokyosu_pending_hp_value[MAX_TOKYOSU_SAVED_HP];
static int32_t ng_tokyosu_pending_hp_count = 0;

void NGTokyoSURestoreHitPoints(uint16_t item_index, int16_t hit_points) {
	if (ng_tokyosu_pending_hp_count >= MAX_TOKYOSU_SAVED_HP)
		return;
	ng_tokyosu_pending_hp_item[ng_tokyosu_pending_hp_count] = item_index;
	ng_tokyosu_pending_hp_value[ng_tokyosu_pending_hp_count] = hit_points;
	ng_tokyosu_pending_hp_count++;
}

// A level load starts with nothing queued. Every NG restore is followed by
// NGTokyoSUApplyRestoredHitPoints() now (the hub re-entry was not, until log
// 707, and its entries then landed on the next level loaded), so this is a
// backstop: item indices mean nothing outside the level they were saved in.
void NGTokyoSUDiscardRestoredHitPoints() {
	ng_tokyosu_pending_hp_count = 0;
}

void NGTokyoSUApplyRestoredHitPoints() {
	for (int32_t i = 0; i < ng_tokyosu_pending_hp_count; i++) {
		uint16_t item_index = ng_tokyosu_pending_hp_item[i];
		if (item_index >= (uint16_t)level_items)
			continue;
		ITEM_INFO *item = &items[item_index];
		if (!NGTokyoSUIsDrivenNPCSlot(item->object_number))
			continue;
		// Never resurrect: a corpse is the cleared-body machinery's business.
		if (item->hit_points <= 0)
			continue;
		item->hit_points = ng_tokyosu_pending_hp_value[i];

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: restored item %d hit_points -> %d\n",
			        (int32_t)item_index, (int32_t)item->hit_points);
			fflush(stderr);
		}
	}
	ng_tokyosu_pending_hp_count = 0;
}

void NGTokyoSUHideUntriggeredNPCs(bool level_load) {
	// The level's objects were just reset to their stock setup: forget the
	// last level's slot bits, so the setups below remember this level's.
	if (level_load) {
#if T4P_LEGACY_SAVES
		ng_tokyosu_slot_bits.Clear();
#endif
		// The plugin's level-load callback (ABC 0x10001490) clears "monks
		// attack Lara"; a savegame's or a hub block's chunk 0x8046 (log 1107;
		// an older save's 0x846C) sets it again afterwards.
		ng_tokyosu_monks_attack_lara = 0;
		// The same callback (Cleopatra 0x100014e0) clears its copy of Lara's
		// poison; chunk 0x8046 (an older save's 0x846D) brings it back (log 874).
		ng_tokyosu_gas_poisoned = ng_tokyosu_gas_dpoisoned = 0;
	}
	NGTokyoSUSetupCreatures();
	NGTokyoSUSetupDeclaredNPCSlots(level_load);

	for (int32_t i = 0; i < ng_tokyosu_deferred_count; i++) {
		int32_t item_index = ng_tokyosu_deferred[i];
		if (item_index < 0 || item_index >= level_items) {
			continue;
		}
		ITEM_INFO *item = &items[item_index];

		// A killed NPC (IFL_CLEARBODY, restored from a post-ambush save) has no
		// live after_death anymore - re-assert it so the GT_ENEMY_KILLED gate
		// that opens the way forward stays satisfied across the reload, and
		// re-assert that it is DEAD: a cleared-body record carries no hit points
		// and no animation, so without this the corpse comes back at full health
		// in its idle pose, ready for the level's own trigger to revive it. See
		// NGTokyoSUReassertCorpse.
		if (item->flags & IFL_CLEARBODY) {
			NGTokyoSUReassertCorpse(item_index, NGTokyoSUDeathAnimRelForSlot(item->object_number));
			continue;
		}

		// Leave a triggered NPC alone: once the ambush ActionNG 43 has fired,
		// the item is active and/or carries its trigger code-bits, and it is
		// meant to be on screen. This is what makes the hide idempotent and
		// correct across both a fresh start and a savegame reload.
		if (item->active || (item->flags & IFL_CODEBITS) == IFL_CODEBITS) {
			continue;
		}

		item->status = ITEM_INVISIBLE;

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: hid untriggered NPC item %d (slot %d)\n",
			        item_index, item->object_number);
		}
	}

	// Customize-declared NPCs (the rats, the lone gunmen) are hidden until
	// triggered exactly like the ambush trio: in the real engine the plugin's
	// per-frame control keeps EVERY un-triggered NPC invisible, so an enemy
	// SPAWNS the moment its trigger fires. Leaving these visible is why every
	// pre-trigger enemy stood frozen in plain sight (the cellar mouse, the
	// corridor henchmen) - at that point the original shows nothing at all.
	// The normal activation path reveals them (NGActivateMoveable promotes
	// ITEM_INVISIBLE -> ITEM_ACTIVE), and NGTokyoSUNPCIsTriggered keeps a
	// triggered/killed NPC untouched across a savegame reload.
	for (int32_t i = 0; i < level_items; i++) {
		if (!NGTokyoSUIsImplementedDeclaredNPC(i)) {
			continue;
		}
		if (NGTokyoSUIsDeferredNPC(i)) {
			continue;   // the ambush trio: already handled above
		}
		ITEM_INFO *item = &items[i];
		// Same corpse re-assertion as the deferred loop above. This has to come
		// BEFORE the triggered test, which deliberately counts a cleared body as
		// "triggered" so it is not re-hidden - correct, but on its own it left
		// the corpse at full hit points.
		if (item->flags & IFL_CLEARBODY) {
			NGTokyoSUReassertCorpse(i, NGTokyoSUDeathAnimRelForSlot(item->object_number));
			continue;
		}
		if (NGTokyoSUNPCIsTriggered(item)) {
			continue;
		}
		item->status = ITEM_INVISIBLE;

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: hid untriggered declared NPC item %d (slot %d)\n",
			        i, item->object_number);
		}
	}

	// A death-drop pickup stays hidden only while its owning NPC is still
	// un-triggered. Once the ambush has started, the NPC's own control owns the
	// pickup (revealed on death); re-hiding it here would erase dropped loot
	// after a reload.
	for (int32_t i = 0; i < ng_tokyosu_drop_pickup_count; i++) {
		int32_t item_index = ng_tokyosu_drop_pickup[i];
		if (item_index < 0 || item_index >= level_items) {
			continue;
		}
		int32_t owner = ng_tokyosu_drop_owner[i];
		if (owner >= 0 && owner < level_items && NGTokyoSUNPCIsTriggered(&items[owner])) {
			continue; // ambush under way / done - the NPC control owns this drop
		}
		items[item_index].status = ITEM_INVISIBLE;

		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			fprintf(stderr, "T4P_DEBUG_TOKYOSU: hid drop pickup item %d (slot %d)\n",
			        item_index, items[item_index].object_number);
		}
	}
}

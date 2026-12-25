#pragma once
#include "../../tomb4/legacy_saves.h"

#include <cstdint>

// Partial, best-effort support for the "Plugin_TokyoSU" NGLE plugin, which
// Tomb4Plus does not run. TokyoSU is a large custom-object framework: it
// reassigns ANIMATING slots at runtime to become standard TR4 creatures
// (its per-item control calls straight into tomb4's CreatureActive /
// CreatureAIInfo / CreatureMood / CreatureAnimation / CreatureTurn /
// CreatureDie - see docs/unimplemented-and-open.md, "ABC's bar-ambush
// NPCs"). Full details of the reverse-engineering are in the engineering
// log; the short version is that these are ordinary creatures with a
// data-driven state table.
//
// PHASE 1 (this file): visibility only. ABC's bar ambush places three NPCs
// (ANIMATING8_MIP, items driven by TokyoSU) in the level from the start and
// reveals them with a script ActionNG 43 after the bartender dialogue.
// Without the plugin those raw ANIMATING meshes are drawn (and collide)
// immediately, so Lara stands among the ambushers in the town square long
// before the ambush. This module keeps such an NPC hidden until its spawn
// trigger fires, which removes the visible game-stopper and lets the level
// reach the ambush correctly.
//
// Identification is data-driven and plugin-scoped, NOT a per-item hack: in a
// level that declares Plugin_TokyoSU, an ANIMATING-family moveable that the
// script declares KILLABLE via a GT_ENEMY_KILLED GlobalTrigger is a TokyoSU
// ambush NPC (a raw ANIMATING cannot die - something made it a creature).
// It is hidden while un-triggered and revealed by the normal activation path
// (ActionNG 43 -> NGActivateMoveable promotes ITEM_INVISIBLE -> ITEM_ACTIVE).
//
// PHASE 2 (implemented, combat feel pending play): a revealed NPC is now a real
// tomb4 humanoid gunman. NGTokyoSUSetupCreatures installs a creature control
// (NGTokyoSUNPCControl) driven onto slot 442's own animation-state graph
// (idle/walk/aim/fire/death), decoded from the .tr4. On death the control sets
// item->after_death itself - the slot is deliberately NOT flagged intelligent,
// so that keeps the savegame item-stream layout stable, but it also means
// ACMD_KILL's own (intelligent-gated) after_death assignment never runs - which
// then drives BOTH the GT_ENEMY_KILLED progression gate and the carried-pickup
// death drop. Lara's auto-target works off allocated baddie_slots, not the
// intelligent flag, so the NPC is fully targetable and killable. The combat
// tuning (hit points, per-burst damage, muzzle bite) is a first cut modelled on
// TROOPS/SAS and is verify-by-play. See docs/unimplemented-and-open.md.

// PHASE 3 (customize-declared NPC slots): the plugin's script interface also
// declares NPCs DIRECTLY - customize value 2, owned by Plugin_TokyoSU, is a
// record (npc_type, slot, [per-type args...]): "this ANIMATING slot is my NPC
// of type X". That is the plugin's own AssignSlot analogue and is how slots
// are found WITHOUT the GT_ENEMY_KILLED heuristic above (which only sees NPCs
// whose death the level watches - ABC's wine-cellar rats are declared this way
// and watched by nothing). Observed types in ABC: 0x148 = the humanoid gunman
// (slot 442, five levels), 0x100 = the rat (slot 431), 0x18 = a TR3-dog-family
// quadruped (slot 434), 0xc8 = the "Violent Night" boss (slot 427, gf-6). Each
// is implemented as a native tomb4 creature driven onto the slot's own
// animation graph; unimplemented types are logged at level setup so the gap
// stays visible. A slot can be BOTH declared here and death-watched by a GT
// (the boss is): the declared setup wins, and the deferred/gunman path skips a
// slot that has its own declared setup - see NGTokyoSUSetupCreatures.
// Kitten Adventure adds three more (2026-08-21, a DIFFERENT DLL build from
// ABC's, decoded fresh): 0x78 = "sentry" (Kitten4.tr4 slot 431, three
// GT_ENEMY_KILLED-watched instances - a shootable guard with no attack of
// its own, guarding a ROLLINGBALL trap area), 0xb8/0xb9 = "guardian" (both
// declared in Kitten5.tr4 - 0xb8 at slot 429, hp 10000, the level's actual
// boss; 0xb9 at slot 431, hp 450, GT_ENEMY_KILLED-watched - both share one
// control function, differing only in the script's hp/damage words).
// And two more (2026-08-21, same DLL build as the above three, decoded because
// Lara stood beside a frozen NPC, with a tiger frozen further
// ahead): 0xe0 = "tiger" (Kitten1.tr4 slot 430, also declared in
// Kitten3.tr4 - a quadruped predator with a close-range attack and a
// distance-gated lunge) and 0x120 = "hunter" (Kitten1/2/3.tr4 slot 443 - an
// armed NPC that fires on Lara like a gunman; named HUNTER rather than GUIDE
// so it can never be confused with the unrelated stock TR4 GUIDE object
// ABC's escort NPC "Jasper" already uses - see game/objects/creatures/
// guide.cpp, untouched by this change). Both were declared but undeclared-
// type "stay scenery" before this: NGTokyoSUHideUntriggeredNPCs now also
// hides them correctly pending their level trigger (previously they had no
// control installed at all, so they stood visible AND inert - the reported
// bug), and once triggered they walk/chase/attack on their own animation
// graph like every other declared type here. Verified headlessly: both
// activate, animate through their full state graphs and move under AI
// control (T4P_DEBUG_ACTIVATE_ITEM + T4P_DEBUG_DUMP_ITEM_RANGE_PERIODIC on
// items 32/33).

// Build the per-level set of deferred (hidden-until-triggered) NPC item
// indices. Call once per level from NGLevelSetup, after items and the NG
// script-id / GlobalTrigger tables are loaded.
extern void NGTokyoSUScanDeferredNPCs();

// Record a TokyoSU customize-value-2 NPC slot declaration (called from the
// script parser). level 0 means "all levels", matching customize scoping.
// Idempotent across gameflow re-parses. The record's trailing words are
// per-type stats, decoded from the DLL's parser (0x10001db5): word 0 is the
// NPC's hit points, the words after it the type's damage values - four in
// Kitten's build of the plugin, six in ABC's; a missing or IGNORE (0xffff)
// word means "plugin default". Pass -1 for absent values.
#define TOKYOSU_DAMAGE_WORDS 6
extern void NGTokyoSURegisterNPCSlot(int32_t level, int32_t slot, int32_t npc_type,
                                     int32_t hit_points, const int32_t damage[TOKYOSU_DAMAGE_WORDS]);

// Customize value 1: which NPC types serve as this NPC type's two projectiles.
// The projectile's own object slot comes from its own value-2 record, so both
// records must be seen before a shot can resolve. -1 for an absent/IGNORE type.
extern void NGTokyoSURegisterNPCProjectiles(int32_t level, int32_t npc_type,
                                            int32_t proj_a, int32_t proj_b);

// Customize value 7: an NPC type's EXTRA words (-1 = IGNORE) - five in the
// 2019 build of the plugin (Kitten, Monkey King), eight in the later ones (ABC,
// Cleopatra's Tomb). Mostly sounds; word 0 is the animation Lara plays when a
// grabbing creature kills her. See the table in trng_tokyosu.cpp.
extern void NGTokyoSURegisterNPCSounds(int32_t level, int32_t npc_type, const int16_t *sounds);

// Customize value 10, Cleopatra's build only (log 874): (npc_type, w1, w2) - the
// sprite slot and sprite number of the Lizard's gas puffs. `count` words given.
extern void NGTokyoSURegisterNPCSprite(int32_t level, int32_t npc_type, const int16_t *words, int32_t count);

// Customize values 8 and 9, Cleopatra's build only (log 875): 8 = (npc_type, w),
// a positive w arms the head (mesh 14) against a laser-sight shot; 9 = (npc_type,
// then triples mesh / slot / mesh2), the swap meshes of the human types. `words`
// are the record's words after the type, `count` their number.
extern void NGTokyoSURegisterNPCHead(int32_t level, int32_t npc_type, const int16_t *words, int32_t count);
extern void NGTokyoSURegisterNPCMeshes(int32_t level, int32_t npc_type, const int16_t *words, int32_t count);

// The plugin's two Lara callbacks. AFTER Lara's control each frame: the few
// frames of flinch a rocket hit gives her (CB_LARA_CONTROL, CBT_AFTER). AFTER
// her death state's control: the camera of a creature's kill scene
// (CB_STATE_ID_LARA_CTRL for state 8, CBT_AFTER). Both do nothing unless a
// TokyoSU creature armed them.
extern void NGTokyoSUAfterLaraControl();
// Cleopatra's build also registers CB_LARA_CONTROL with CBT_FIRST (log 874): the
// bookkeeping that keeps the Lizard's gas poison from growing.
extern void NGTokyoSUBeforeLaraControl();
extern void NGTokyoSUAfterLaraDeathState();

// Customize value 6: the plugin's on/off OPTIONS - `words` as written, `count`
// of them. Option A is "lock the target" (TR1's aiming), option B "and keep it
// beyond the weapon's range". See the targeting hooks in trng_tokyosu.cpp.
extern void NGTokyoSURegisterOptions(int32_t level, const int16_t *words, int32_t count);

// The two targeting hooks Plugin_ObjectHelper installs in tomb4.exe on
// Plugin_TokyoSU's behalf, live in every game that ships both DLLs.
// NGTokyoSUWeaponTargeting stands where the pistol and rifle handlers pick
// Lara's target; it returns false when the stock two lines should run.
// NGTokyoSUTargetInfoAccepts stands at the head of LaraTargetInfo; false means
// "treat lara.target as absent this frame" (it is NOT cleared).
struct WEAPON_INFO;
extern bool NGTokyoSUWeaponTargeting(WEAPON_INFO *winfo);
extern bool NGTokyoSUTargetInfoAccepts();

// Plugin_ObjectHelper's PER-SLOT services, as Plugin_TokyoSU answers them for
// the slots it set up (log 734; the long comment is in trng_tokyosu.cpp). Each
// is called from the exe site ObjectHelper patches, and each is a no-op for
// any slot that is not a TokyoSU creature of the current level.
//   InitialiseSlot, where it calls CreateZone: the type's own zone data.
//   DrawAnimatingItem, around S_PrintShadow: a dead creature's shadow lies
//     under its body (Begin returns true when End must be called).
//   DrawAnimatingItem's gun flash: true = this slot is served, and *bite is
//     the bite to draw the flash with on this mesh, or NULL for none.
//   CreatureKill: true = return before setting up the fixed kill camera.
//   HitTarget / GetTargetOnLOS's item branch: true = the hit is skipped (a
//     Spear Guardian still all stone, log 872).
//   AnimateItem, at the end of an animation: true = run the KILL command
//     instead of the animation's own commands.
struct ITEM_INFO;
struct CREATURE_INFO;
struct BITE_INFO;
extern void NGTokyoSUBeforeCreateZone(ITEM_INFO *item, CREATURE_INFO *creature);
extern bool NGTokyoSUShadowBegin(ITEM_INFO *item);
extern void NGTokyoSUShadowEnd(ITEM_INFO *item);
extern bool NGTokyoSUGunFlashBite(ITEM_INFO *item, int32_t mesh_number, const BITE_INFO **bite);
extern bool NGTokyoSUKillCameraIsOwn(ITEM_INFO *item);
extern bool NGTokyoSUHitSkipped(const ITEM_INFO *item);
extern int32_t NGTokyoSUVaultService(ITEM_INFO *item);
extern bool NGTokyoSUVaultAnswer(ITEM_INFO *item, int32_t vault);
extern bool NGTokyoSUAnimationEndKills(ITEM_INFO *item);
// Plugin_ObjectHelper's mask9 0x020 / 0x040 (log 875): a laser-sight shot on an
// explodable mesh kills instead (GetTargetOnLOS); TokyoSU's one-way patrol in
// place of GetAITarget's AI_PATROL1 branch (true: the branch is done).
extern bool NGTokyoSULaserShotKills(const ITEM_INFO *item);
extern bool NGTokyoSUPatrolService(CREATURE_INFO *creature);

// Set ITEM_INVISIBLE on every deferred NPC that has not yet been triggered.
// Idempotent. Call from NGLevelSetup (fresh start) AND after a savegame
// restore (which would otherwise re-instate the saved visible/inactive
// status). A revealed/triggered NPC is left alone. `level_load` is true only
// for the NGLevelSetup call, when every item is as InitialiseItem left it -
// a type whose DLL initialise sets a pose (the wolf, log 850) applies it then
// and not after a restore, where the save's pose stands.
extern void NGTokyoSUHideUntriggeredNPCs(bool level_load);

#if T4P_LEGACY_SAVES
// Log 853: since log 852 the creature slots carry the plugin's `intelligent`
// and save bits, which changes their records in the classic item stream. A save
// written before holds them in the slot's stock layout. The first answers
// whether this level can hold such records at all; the second swaps the slots
// to the bits they had before (true) or back to the plugin's (false) - the
// savegame reader's probe uses it as it does T4PlusEnemyChangedSlotsUseStockBits.
extern bool NGTokyoSUHasPre852SlotRecords();
extern void NGTokyoSUSlotsUsePre852Bits(bool old);
#endif

// True if item_index is a deferred TokyoSU NPC (for diagnostics/Phase 2).
extern bool NGTokyoSUIsDeferredNPC(int32_t item_index);

// True if the current level runs this object slot as a TokyoSU creature
// (declared rat/gunman, or the slot hosting GT-deferred ambush NPCs). Used by
// the savegame cleared-body heal: such a slot's corpses are genuine.
extern bool NGTokyoSUIsDrivenNPCSlot(int32_t object_number);
// A slot whose control takes an EFFECT number (the projectile families).
extern bool NGTokyoSUIsEffectOnlySlot(int32_t object_number);
// DrawEffect: Plugin_ObjectHelper's rotation patch (mask9 bit 1, log 866) -
// rotate by (flag2, flag1, z_rot) and draw meshes[frame_number].
extern bool NGTokyoSUDrawEffectFacesCamera(int16_t fx_number);

// Gib a TokyoSU NPC on an explosive (grenade/rocket) kill: fires its co-located
// pickup drop + the GT_ENEMY_KILLED gate, then CreatureDie explodes + removes it.
extern void NGTokyoSUGibNPC(int32_t npc_index);

// Savegame chunk 0x845A - TokyoSU NPC health across a reload. These slots keep
// save_hitpoints clear (log 456), so the stock item stream cannot carry it.
extern int32_t NGTokyoSUCollectSavedHitPoints();
extern bool NGTokyoSUGetSavedHitPoints(int32_t index, uint16_t *item_index, int16_t *hit_points);
extern void NGTokyoSURestoreHitPoints(uint16_t item_index, int16_t hit_points);
// Must be called AFTER NGTokyoSUHideUntriggeredNPCs() on the restore path.
extern void NGTokyoSUApplyRestoredHitPoints();
// Called at level load (NGLevelSetup): drops anything still queued.
extern void NGTokyoSUDiscardRestoredHitPoints();

// Evil Lara's "falling" flags: reset at level load, carried by savegame chunk 0x8464 (log 723).
void NGTokyoSUResetEvilLaraFalling();
uint16_t NGTokyoSUGetEvilLaraFallingMask();
void NGTokyoSUSetEvilLaraFallingMask(uint16_t mask);
// The plugin's "monks attack Lara" global (log 856): set once Lara hurts a
// monk, cleared on every level load, carried in TRNG's chunk 0x8046 (log 1107; older saves 0x846C).
int32_t NGTokyoSUGetMonksAttackLara();
void NGTokyoSUSetMonksAttackLara(int32_t on);
// The plugin's own copy of Lara's poison as its gas left it (log 874): cleared on
// every level load, carried in TRNG's chunk 0x8046 (log 1107; older saves 0x846D, two words).
void NGTokyoSUGetGasPoison(int16_t *poisoned, int16_t *dpoisoned);
void NGTokyoSUSetGasPoison(int16_t poisoned, int16_t dpoisoned);

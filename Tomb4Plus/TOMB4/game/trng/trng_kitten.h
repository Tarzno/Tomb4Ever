#pragma once
#include "../../tomb4/legacy_saves.h"

#include <cstdint>

// Port of Plugin_Kitten.dll — the bespoke plugin behind *Kitten Adventure:
// Ultimate Meow!*'s collectable paw coins.
//
// WHY THIS EXISTS AS A PORT AND NOT A TRIGGER HANDLER
//
// The coins have no trigger anywhere: their sector has no floor data, no
// trigger group references their slot, and warping Lara onto one fires nothing.
// The plugin does the work from an object CONTROL routine it installs directly
// into tomb4's `objects[]` table, which is a mechanism this engine had no
// equivalent of.
//
// TRNG loads plugins by SCANNING THE FOLDER (`FindFirstFileA` with
// `PlugIn*.dll`), not from the script's `Plugin=` list: an unregistered DLL
// still gets loaded and its callbacks installed, it merely has no script id so
// no trigger record can address it. Plugin_Kitten is exactly that case — it is
// absent from the script entirely — which is why it looked irrelevant at first.
// We follow the same rule: the port activates when the DLL is present beside
// the level.
//
// WHAT THE ORIGINAL DOES (Plugin_Kitten.dll, .text 0x2828 bytes)
//
// Its registration routine writes into `objects[445]` (ANIMATING10):
//
//     initialise = 0x10001c20   -> a bare `ret`, i.e. nothing
//     control    = 0x100024f0   -> the collect routine, transcribed below
//     collision  = NULL         -> which is why the coin is NOT solid
//     flags     |= save_position | save_flags      (the port: since log 1123)
//     shadow_size = 256                            (the port: since log 1123)
//
// into `objects[131]` (SPIKEY_FLOOR, any level) a spark emitter as control, no
// draw routine and save_flags (log 1123, NGKittenSparkEmitterControl),
// and into `objects[262]` (PUZZLE_HOLE3, level 3 only) a collision routine at
// 0x10001320 that LOOKED like an ordinary have_i_got_object/remove_inventory_item
// receptacle and was assumed to be stock behaviour we already had - WRONG, corrected
// after a play report: it is the underwater ("Underwater Light Piece") variant of
// PuzzleHoleCollision, gated on Lara TREADING water (AS_TREAD/LARA_ANIM_TREAD)
// instead of standing (AS_STOP/LARA_ANIM_BREATH), which stock PuzzleHoleCollision
// never checks - so nothing installed for the slot meant the action key silently did
// nothing underwater. Now ported as NGKittenPuzzleHole3UWCollision in
// trng_kitten.cpp, which has the full RE trail.
//
// The control routine, with the tomb4 addresses resolved through the plugin
// SDK's `functions.h` address map:
//
//     item = &items[item_number];
//     if ((item->flags & 6) == 6) return;        // already collected
//     if (item-><field> < 0) return;
//     AnimateItem(item);                          // 0x449280 - keeps it spinning
//     if (!ItemNearLara(&item->pos, 0x180)) return;   // 0x436aa0, radius 384
//     SoundEffect(212, &lara_item->pos, 2);       // 0x45e440
//     paw_count++;                                // a byte in tomb4's data
//     per_level_count[current_level] = paw_count;
//     KillItem(item_number);                      // 0x453690
//
// so "collect by running through it" is a 384-unit proximity test in the
// object's own per-frame control routine. Nothing about it is a TR4 pickup.

// True when Plugin_Kitten.dll sits beside the level, i.e. when TRNG itself
// would have loaded it.
bool NGKittenPluginPresent();

// Installs the coin's routines over the stock ANIMATING10 setup. Called from
// ObjectObjects() AFTER the generic ANIMATING block, since that block is what
// gives the slot the ObjectCollision that makes the coin solid.
void NGKittenSetupObjects();

// The ported control routine.
void NGKittenCoinControl(int16_t item_number);

// For the savegame cleared-body heal (NGIsNeverClearedFixture in savegame.cpp):
// ANIMATING10 is on that whitelist as ordinary scenery, which never legitimately
// leaves a "cleared body" behind - except here, where a collected coin's
// KillItem() IS a legitimate cleared body. Without this exemption, every coin
// collected before a save/load round-trip came back on reload: the heal saw an
// ANIMATING-range cleared body, assumed it was pre-after_death-fix save damage
// (a heuristic built for an unrelated bug), and resurrected it pristine.
bool NGKittenIsCoinSlot(int32_t object_number);

// PER-LEVEL paw / golden-head totals (log 467). Plugin_Kitten banks each
// level's final counts into two five-word arrays and sums ALL TEN at its
// secret-5 gate to decide whether the bonus level (8) is reached - more than
// 130 of a possible 140. The two live counters (lara.puzzleitems[5] / [10])
// are per level and reset at every level start, so summing THEM, as this port
// did until log 467, could never open the gate.
void NGKittenBankLevelTotals();          // mirror the live counters into this level's slot
int32_t NGKittenGetCollectedTotal();     // the sum the gate compares against 130
int32_t NGKittenGetLevelPaws(int32_t level);
int32_t NGKittenGetLevelHeads(int32_t level);
void NGKittenSetLevelTotals(int32_t level, int32_t paws, int32_t heads);
void NGKittenResetLevelTotals();         // all ten zeroed (the level start zeroes them or puts secret 3's snapshot back)
#define NG_KITTEN_COUNTED_LEVELS 5
#define NG_KITTEN_BONUS_THRESHOLD 0x82   // "> 130", the plugin's own constant
// What a full level yields, for the statistics screen's "collected / possible"
// line. 5 x (25 + 3) = 140, which is the total the reference playthrough shows.
#define NG_KITTEN_PAWS_PER_LEVEL 25
#define NG_KITTEN_HEADS_PER_LEVEL 3

// Collected-paw counter. Per level, as the plugin keeps it.
int32_t NGKittenGetPawCount();
void NGKittenSetPawCount(int32_t count);
void NGKittenResetCounters();

// THE LEVEL-PROGRESSION HOOK. Plugin_Kitten's CB_INIT_LEVEL (0x10001b30)
// installs six raw JMP patches into tomb4.exe; the one that matters for
// progression overwrites the START of TestTriggers' TO_SECRET case (0x44AAAF,
// "Case A of switch 0044A4DF" in the SDK's symbolised listing) with a jump to
// a trampoline (0x10001210) that calls a dispatcher (0x10001060) with the
// SECRET NUMBER as selector, then falls through to the original secret code
// (so the chime/bookkeeping still run). Decoded dispatcher:
//
//   secret 1 -> kill a cached slot-32 item + force a Lara anim (a scripted
//               one-off; the cache's writer is another hook - not yet RE'd)
//   secret 2 -> copy the golden-head counter byte (tomb4 0x80dfeb) into the
//               plugin's per-level array (our port's counter already lives in
//               lara.puzzleitems[10] via the stock PUZZLE_ITEM11 pickup, so
//               there is nothing to sync)
//   secret 3 -> snapshot the per-level paw/cat arrays, then
//               NNuovoLivello (tomb4 0x7FD190, = gfLevelComplete) = level + 1
//               *** this is how every level of Kitten Adventure ends: the
//               final gate's rolling-ball event chain lands a ball on a HEAVY
//               "SECRET 3" floordata trigger ***
//   secret 4 -> nothing
//   secret 5 -> sum ALL ten per-level paw/cat words; total > 0x82 (130)
//               -> NNuovoLivello = 8 (the bonus level - BONUS.zip)
//               else NNuovoLivello = 0x63 (99, > nLevels -> credits/title).
//               The 100%-completion ending gate on the last level.
//
// Called from TestTriggers' TO_SECRET case BEFORE the stock secret handling,
// exactly where the original hook sits. No-op unless the plugin is present.
void NGKittenOnSecretTrigger(int32_t secret_number);

// THE DOPPELGANGER'S HEAVY TRIGGERS (log 461). Plugin_Kitten's CB_CYCLE_BEGIN
// (0x100021F0, registered at 0x100027AF with callback id 0xA) is four lines
// long and is the whole of Kitten5's arena puzzle:
//
//     if (LevelNow != 5) return;                      // 0x7FD170, level 5 only
//     item = FindItemBySlot(0x1AB);                   // 0x46BB60, ANIMATING1 = 427
//     if (!item) return;
//     item->floor = GetHeight(GetFloor(item->pos), item->pos);
//     if (item->pos.y_pos != item->floor) return;     // only while standing ON the floor
//     GetHeight(GetFloor(item->pos), item->pos);      // re-arm the global trigger_index
//     TestTriggers(trigger_index, /*heavy*/ true, 0);
//
// Stock tomb4 fires heavy triggers only from a handful of specific objects
// (rolling balls, push blocks, shot items, smashed meshes, an AI creature that
// reaches an AI_AMBUSH/AI_PATROL target). The doppelganger is none of them, so
// without this hook every HEAVY trigger under the twin's arena is dead - which
// is exactly what the level's floor-tile puzzle is built from. See
// docs/port-changes.md for the full chain the tiles drive.
void NGKittenCycleBegin();

// Plugin_Kitten's CB_CYCLE_END (0x10002290, log 1130): at the end of every cycle, while Lara is above water, her pitch
// moves a degree toward 0. NGKittenLevelsLaraPitch says the plugin does it, so upstream's own step in LaraAboveWater
// (which the exe lacks) stands aside.
void NGKittenCycleEnd();
bool NGKittenLevelsLaraPitch();

// THE SAVEGAME (log 1123). Plugin_Kitten's own chunk 0x8046 - an empty LOCAL token, no progressive action, and the
// GLOBAL block: the paws of levels 1-5, then their golden heads - written and read as its DLL does (the .cpp). The
// slot bits are a savegame format too: a save of ours from before 1123 holds the coins without their place and the
// spark emitters as bare words, and the reader's legacy probe asks these two.
int32_t NGKittenPluginNumber();
bool NGKittenPluginDataWritable();
int32_t NGKittenPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadKittenPluginData(const uint16_t *words, int32_t count, bool hub_block);
#if T4P_LEGACY_SAVES
bool NGKittenHasPre1123Question(int32_t level_items);
void NGKittenSlotsUsePre1123Bits(bool old);
#endif
bool NGKittenIsSparkEmitterSlot(int32_t object_number);   // SPIKEY_FLOOR with the plugin's bits, this level
// The restore's PUZZLE_HOLE -> PUZZLE_DONE swap accepts the plugin's under-water collision too (its hook at 0x45AD92).
struct ITEM_INFO;
struct COLL_INFO;
bool NGKittenIsUnderwaterHoleCollision(void (*collision)(int16_t, ITEM_INFO *, COLL_INFO *));

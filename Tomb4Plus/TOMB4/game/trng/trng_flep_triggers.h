#pragma once
#include <cstdint>

// The triggers of FLEP's two plugins (log 1311): Plugin_FLEP, which compiles the C source in the game's patches.dll, and
// Plugin_FlexiblePatcher, which has the same source built in (GPL-3, by ChocolateFan, LoreRaider and Krys; Easter Gardens ships it).
//
//   flipeffects                                              | which source has it
//     1       the "Level secrets counter" switch             | all (log 1108)
//     2 - 6   the earthquake of "Quake camera"               | all but Kitten's (log 748)
//     7 / 8   Lara's mesh by Parameters= record <&> / her own | from the Beyond the Basics games' on, not the oldest three
//     9       leave the game at once                         | the same
//     10 / 11 SPEEDUP / SPEEDDN, for as long as they are run  | Cleopatra's, FlexiblePatcher
//     12 / 13 electricity on Lara on / off ("Electric Lara")  | FlexiblePatcher
//     14 / 15 the headlight by record <&> / the usual one     | FlexiblePatcher
//     16      Lara's hair: 0 hidden, else shown               | FlexiblePatcher
//   conditions
//     1       FLEP's secret number is <#>                    | all
//     2       Lara drives FLEP's minecart                    | from the later Beyond the Basics games' on
//     3       Lara is on a quad bike                         | Cleopatra's, FlexiblePatcher
//     4, 5    Lara is on a submarine / on submarine <#>      | FlexiblePatcher (<#> from 0: the list calls 0 "Number=1")
//   actions (FlexiblePatcher, log 1317)
//     1       puts Lara on submarine <#> at once
//     2 / 3   submarine <#> lets out air bubbles / no more
//     4 / 5   Lara cannot get off submarine <#> / can again
//     6       takes Lara off her submarine to the LARA_START_POS with OCB <#>
//
// Which numbers a game's Plugin_FLEP knows is read from the C source it ships: its `case <n>:` lines.

// A flipeffect of `plugin` ("Plugin_FLEP" / "Plugin_FlexiblePatcher"). `word` is the trigger's timer word: Timer its low byte,
// Extra the next seven bits; a TriggerGroup hands over all sixteen. False when the plugin is another, is not loaded, or its number
// is not one the port runs. *answer: when the trigger may run again (0 always, 1 not while Lara stays, 2 never).
bool NGFlepFlipEffect(const char *plugin, int32_t number, uint16_t word, uint32_t flags, int32_t *answer);
// A condition; *known is false when the plugin is another, is not loaded or has no such number.
bool NGFlepCondition(const char *plugin, int32_t number, int32_t index, bool *known);
// Does the source of this game's plugin read Customize= records of that category?
bool NGFlepReadsCustomize(const char *plugin, int32_t category);
// Is this one of FLEP's two plugins?
bool NGIsFlepPluginName(const char *plugin);
// An action; `object` is the item, for number 6 the OCB. Answers when a floor trigger may run it again (1 not while Lara stays, 2
// never), 0 when the plugin is another, is not loaded or has no such number.
int32_t NGFlepAction(const char *plugin, int32_t number, int32_t object, uint32_t flags);
// For the log at load time: a trigger the port runs (or answers as the plugin does).
bool NGFlepHasTrigger(const char *plugin, int32_t number, bool is_condition);
// Does the plugin run, and does the game's source know AssignSlot='s object type (cbAssignSlotMine, log 1312)?
bool NGFlepHasObjectType(const char *plugin, int32_t obj_type);
// A Parameters= record: 1 PARAM_FLEP_LARA_MESHSWAP, 2 PARAM_FLEP_LARA_ELECTRIC, 3 PARAM_FLEP_HEADLIGHT. True when kept.
bool NGFlepRegisterParameters(int32_t level, const char *plugin, int32_t category, const uint16_t *words, int32_t count);

// The plugins' cbInitLoadNewLevel: no electricity, the usual headlight, her hair as the level has it.
void NGFlepTriggersLevelStart();
// The state Plugin_FlexiblePatcher keeps in a savegame (its MY_DATA +14, +15, +17, +25).
struct NG_FLEP_TRIGGER_STATE {
	int8_t electric;          // 0 off, else how many frames it has grown, to 16
	int16_t electric_index;   // the record - 1; -1 none
	int16_t headlight_index;  // the record - 1; -1 the usual light
	uint16_t hair_hidden;
};
void NGFlepTriggersGetState(NG_FLEP_TRIGGER_STATE *state);
void NGFlepTriggersSetState(const NG_FLEP_TRIGGER_STATE *state);

// "Electric Lara" (FlexiblePatcher's patch 340): at the head of LaraControl, and of DrawLara.
void NGFlepElectricControl();
void NGFlepElectricDraw();
// The headlight's record (patch 341): colour 0 .. 1 per channel, range in world units. False: the usual light.
bool NGFlepHeadlight(float colour[3], float *range);
bool NGFlepHairHidden();
// Flipeffect 9 has been performed: the program ends at the next frame. Answers once.
bool NGFlepExitGameAsked();

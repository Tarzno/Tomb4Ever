#pragma once
#include "../global/types.h"

enum GameFlowGameMode {
	GF_GAME_MODE_LEVEL = 0,
	GF_GAME_MODE_TITLE,
	GF_GAME_MODE_DEMO,
	GF_GAME_MODE_CUTSCENE,
	GF_GAME_MODE_SAVEGAME
};

char *GetCustomStringForTextID(int32_t id);
// INFO=json (log 1276): what the script and the manifest say about the game, as one line on stdout.
void GFPrintGameInfo();
int32_t GFLastLevelWithFile();
// The same string, or "" for an index the language file does not hold - for
// a number a level or a script names (log 989).
char *GetLanguageStringOrEmpty(int32_t id);
char *GetFixedStringForTextID(int32_t id);
int32_t CalculateTextIDForPuzzleItemName(int32_t id);   // the script's number of an item's name as the inventory keeps it
void DoGameflow();
void DoLevel(uint8_t Name, uint8_t Audio);
void DoTitle(uint8_t Name, uint8_t Audio);
int32_t TitleMenuNow();   // 0 main menu, 1 level select, 2 load list, 3 options
int32_t TitleMenuShown(bool *leaving);   // the same while it fades out, and whether for a level or a savegame (log 1308)
extern int32_t title_logo_polys;   // the entries of the title's logo at the head of the sort list
void LoadGameflow();
// The extension of the game's videos, with its point: [PCExtensions] FMV= in the script (log 1268).
const char *GFVideoExtension();
int32_t DoCredits();

extern GAMEFLOW* Gameflow;
extern PHD_VECTOR gfLoadCam;
extern PHD_VECTOR gfLoadTarget;
extern uint8_t gfLoadRoom;
extern uint8_t gfResetHubDest;
extern PHD_VECTOR gfLensFlare;
extern CVECTOR gfLensFlareColour;
extern CVECTOR gfDistanceFog;
extern CVECTOR gfVolumetricFog;
extern CVECTOR gfLayer1Col;
extern CVECTOR gfLayer2Col;
extern uint16_t* gfStringOffset;
extern uint16_t* gfFilenameOffset;
extern uint8_t* gfScriptFile;
extern uint8_t* gfLanguageFile;
extern char* gfStringWad;
extern char* gfFilenameWad;
extern int32_t gfNumStandardStrings;
extern int32_t gfNumPSXStrings;
extern int32_t gfNumStrings; // the whole table: standard, PSX and PC strings
extern int32_t gfMirrorZPlane;
extern int32_t gfStatus;
extern uint16_t gfLevelFlags;
extern uint8_t gfCurrentLevel;
extern uint8_t gfLevelComplete;
extern GameFlowGameMode gfGameMode;
// int16_t, NOT uint8_t: gameflow stores -1 for "this level has no Mirror=",
// and as an unsigned byte that became 255 - which made mod_config's
// `if (gfMirrorRoom >= 0)` guard permanently true (every level registered a
// phantom mirror for room 255) and let a real room 255 match the mirror-room
// tests in tomb4fx/effect2. Log 459.
extern int16_t gfMirrorRoom;
extern uint8_t gfNumMips;
extern uint8_t gfRequiredStartPos;
extern uint8_t gfMips[8];
extern uint8_t gfLevelNames[255]; // T4Plus: increased to 255
extern int16_t gfLevelFilenames[255];
extern int8_t gfUVRotate;
extern int8_t gfLayer1Vel;
extern int8_t gfLayer2Vel;

extern uint32_t GameTimer;
extern uint8_t bDoCredits;
// A level the script has and whose file the game ships.
bool GFLevelExists(int32_t level);
extern bool JustLoaded;

extern int8_t DEL_playingamefmv;
extern int8_t skipped_level;
extern int8_t Chris_Menu;
extern int8_t title_controls_locked_out;

extern uint8_t gfLegend;
extern uint8_t gfInitialiseGame;
extern int32_t gfLegendTime;
extern bool ng_legend_from_print_flipeffect;

// Independent, single-slot state for TRNG flip 64 (NG-extra narration) -
// deliberately NOT sharing gfLegend/gfLegendTime with CMD_LEGEND's
// level-name caption, flip 65's standard-string legend, or this engine's
// FURR-plugin legend_string/legend_time commands (trep/furr.cpp), all of
// which legitimately share THAT slot with each other. flip 64 used to
// reuse the same slot too (tagged via a since-removed gfLegendIsExtra
// flag), but a plugin driving furr_cmd_legend_string/_time - which never
// touched that flag - could silently overwrite an in-progress NG-extra
// narration line, or vice versa, each interpreting the shared gfLegend
// value through the wrong branch. Confirmed via real playtesting: this
// level's own AkyVMix-driven FURR calls stomped "My name is Yeshe..."
// mid-display, replacing it with unrelated level strings ("Medium View
// Distance").
extern uint16_t ng_extra_legend_string_id;
extern int32_t ng_extra_legend_time; // 0 = inactive, -1 = infinite, >0 = frames remaining

// TRNG TEXT_PRINT_EXTRA_NG_X_STRING_WITH_WINDOWS_FONT_AND_FORMATTING_DATA_
// IN_THE_E_PARAMETERS_COMMAND (flip 363) and its non-"windows font" sibling
// TEXT_PRINT_FORMATTED_TEXT_NGEXTRA_STRING_WITH_FORMATTING_DATA (flip 203):
// unlike gfLegend/gfLegendTime (a single slot), levels can have several of
// these active at once (e.g. two overlapping subtitle lines), each with its
// own optional screen position sourced from a PARAM_PRINT_TEXT record.
// Flipeffect 66 ("Text. Set <&>colour and (E)position for next Print String
// flip effect"). Both fields are one-shot: they apply to the NEXT print string
// and are then forgotten. The value lists are NG_Center's own, quoted in the
// manual's <START_EFFECT_66_T_H>/<START_EFFECT_66_E_H> blocks, and both happen
// to be the CL_/FT_ numbering already used elsewhere - colour 1-8 is NG_CL_COLOR,
// position 1-11 is the FT_ alignment preset.
//
// ZERO MEANS "LEAVE UNCHANGED", not "colour 0" - both lists start at 1, and the
// levels rely on it: Himalayan Mysteries calls 66 with <&>=0 to move the next
// line without recolouring it, and the AoD remake with (E)=0 to recolour without
// moving it.
#define NG_PRINT_STYLE_UNSET 0xffff

struct NG_PRINT_STYLE {
	uint16_t color_cl = NG_PRINT_STYLE_UNSET;      // CL_ 1-8
	uint16_t alignment_ft = NG_PRINT_STYLE_UNSET;  // FT_ alignment preset 1-11
	// TRNG's text-size byte (text.h; FT_ size word >> 4) set by flipeffect 81.
	// UNSET = the level's TextFormat= size bits, which is what TRNG's own byte
	// holds until a flipeffect 81 replaces it. See NGSetPrintSizeCharacters.
	uint16_t size_byte = NG_PRINT_STYLE_UNSET;
	// The letterbox bars' height when the text was put on screen: TRNG places a
	// print string once, inside the bars of that moment (NGPrintLetterboxHeight).
	int16_t letterbox_height = 0;
	// A TRNG print with the current settings (64, 65, 148, 149, 201, 360)
	// copies the print block's blink bit when it is made (log 1221): flipeffect
	// 75's <&>, else the level's TextFormat=. A formatted print's comes from
	// its own record and leaves this false.
	bool blink = false;
	// The place an Extra NG string names itself, "#[L|R|C]x:y:text" - flipeffects 424 / 425 and
	// the chain texts (log 1249, NGReadTextFormatter). It stands instead of the position above.
	uint16_t formatter_length = 0;  // characters in front of the text; 0 = the string has no such head
	uint16_t formatter_flags = 0;   // 0 = x is the text's left end, FF_RJUSTIFY, FF_CENTER
	int32_t formatter_x = 0;        // thousandths of the screen
	int32_t formatter_y = 0;
};

// TRNG 1.3.1.0's EstraiFormattatore (0x100a3527) on an Extra NG string: true and the four
// formatter_ fields filled, or false and nothing changed - then it is a string like any other.
extern bool NGReadTextFormatter(uint16_t string_id, NG_PRINT_STYLE *style);
// The text behind that head, for a style that has one; otherwise `text` as it is.
extern const char *NGTextAfterFormatter(const char *text, const NG_PRINT_STYLE &style);

extern int16_t NGPrintLetterboxHeight();
extern void NGSubtitlesOutliveFlyby();   // NGNoteFlybyEnd (trng_extra_state.cpp)

// Flipeffect 66's setter, and the pending value's consumer (each print takes it
// and clears it, exactly as flipeffect 81's one-shot size works).
extern void NGSetNextPrintStyle(uint16_t color_cl, uint16_t alignment_ft);
// formatted_print: the print has its own record (203, 363, ...) - in a TRNG
// game it gets nothing from flipeffect 66. See the definition.
extern NG_PRINT_STYLE NGConsumeNextPrintStyle(bool formatted_print = false);
extern void NGResetPrintStyles();

// Text blinking, TRNG's print block (log 1221 - see gameflow.cpp): the one
// speed and the bit a current-settings print copies. Flipeffect 75 sets both,
// 76 resets them to TRNG's defaults, a level start to its TextFormat=.
extern uint8_t NGPrintBlinkSpeed();
extern bool NGPrintBlinkOn();
extern uint8_t NGPrintStringBlinkMask();
extern void NGSetTextBlink(bool enabled, uint8_t speed);
extern void NGResetTextBlinkToDefaults();
extern void NGRestoreTextBlink(bool on, uint16_t speed);
extern void NGResetTextBlink();
struct NG_PRINT_TEXT;
extern bool NGTextBlinkHidden(const NG_PRINT_TEXT *record, bool captured_blink);

// The style each of the two record-less legend slots was printed with. Captured
// when the flipeffect fires rather than read at draw time, so a later 66 cannot
// restyle a line that is already on screen.
extern NG_PRINT_STYLE ng_extra_legend_style;   // flip 64
extern NG_PRINT_STYLE ng_legend_style;         // flip 65
extern NG_PRINT_STYLE ng_persistent_print_style; // flip 66, never consumed (TRNG's own)
extern void NGDrawPrintStringText(const char *text, const NG_PRINT_STYLE &style);
// The current settings as a text TRNG prints anew every frame takes them
// (0x100754c4, "external string"): action 52's countdown, StandBy='s texts.
extern NG_PRINT_STYLE NGCurrentPrintStyle();
// Several print strings at once (log 812) - see gameflow.cpp. string_word is
// the string number, | 0x8000 for an Extra NG string.
extern void NGDisplacePrintStringFor(uint16_t new_string_word, const NG_PRINT_STYLE &new_style);
extern bool NGPrintBesideLevelName(uint16_t string_word, int32_t time, const NG_PRINT_STYLE &style);
extern void NGRemoveDisplacedPrintString(uint16_t string_word);
// One text of a chain (flipeffects 432 / 433): a record of its own beside all others, as
// TRNG makes it (0x1004f11d) - a string already on screen is not looked for.
extern void NGPrintChainText(uint16_t string_id, int32_t frames);
extern void NGDebugPrintSteps();   // T4P_DEBUG_PRINT_STEPS
extern void NGClearDisplacedPrintStrings();
// The name of a damage room's / cold water's bar, a print string too (log 1233): put up by
// NGProcessRoomBar (trng.cpp), a savegame's restored. little_text = DMG_LITTLE_TEXT.
extern void NGShowRoomBarName(bool cold, uint16_t string_word, bool little_text);
extern void NGRemoveRoomBarName(bool cold);
extern void NGPrintStringClassicScale(int32_t size_byte, float *out_w, float *out_h);
extern float NGPrintStringTrueTypeScale(int32_t size_byte);
extern bool NGPrintTextRecordPlacement(uint16_t print_text_id, const char *text, int32_t *out_x, int32_t *out_y);

// A text on screen as TRNG keeps it: a type-7 record of its progressive-action
// list, which a savegame FILE carries in chunk 0x8007 (log 954). The fields are
// the record's; +8 (the text pointer) and +0x18 / +0x1c (the position in the
// window's pixels) are TRNG's to recompute on load (0x100b36f5, 0x100b3704).
struct NG_PRINT_RECORD {
	uint16_t string_word = 0;   // +2: the number, | 0x8000 for an Extra NG string; PSX + 0xcc, PC + 0x12c
	uint16_t frames = 0;        // +4: frames left, 0xffff = forever
	uint16_t size_byte = 0;     // +6
	uint16_t format = 0;        // +0xc: FT_ format bits (0xf000)
	uint16_t param_id = 0xffff; // +0xe: the PARAM_PRINT_TEXT of a formatted print; 0xffff = flipeffect 64 / 65 / 360;
	                            // 0xfffe = a string with a place of its own (424, 425, 432, 433; log 1249)
	uint16_t color = 0;         // +0x10: CL_
	uint16_t position = 0;      // +0x14: FT_ position preset
};
// TRNG's current print block as the level start leaves it (colour, FT_
// position, format word) - what an UNSET style stands for. See the definition.
extern void NGPrintBlockLevelStart(uint16_t *color, uint16_t *position, uint16_t *format);
// The prints of flipeffects 64 / 65 / 360 and 203 / 207 / 208 now on screen.
extern int32_t NGGetPrintRecords(NG_PRINT_RECORD *out, int32_t max_out);
// One record read back from a savegame (either engine's).
extern void NGRestorePrintRecord(const NG_PRINT_RECORD &record);

#define MAX_NG_SUBTITLE_SLOTS 16   // 8 until log 1249, when a string can be on screen in two places
// Prints with the current settings beside the newest two (log 812). TRNG's list holds a hundred
// records of every kind; 16 until log 1249, which texts waiting behind a fly-by could fill.
#define MAX_NG_DISPLACED_PRINTS 64

// Sentinel for a string the script asked to show FOREVER (PARAM_PRINT_TEXT's
// DurateTime = -1 / IGNORE). The countdown only decrements a positive value, so
// this simply never expires; the level takes it down with flipeffect 204/364.
#define NG_SUBTITLE_FRAMES_FOREVER (-1)

// Used ONLY when no PARAM_PRINT_TEXT record accompanies the string, i.e. the
// flipeffect-64 style call that supplies no formatting. A record that exists but
// leaves DurateTime unset means forever, not this.
#define NG_SUBTITLE_DEFAULT_SECONDS 8

// Which table a slot's string_id indexes into - flip 64/203/363/etc use
// ng_strings[] (level-authored NG-extra strings), while flip 207 ("PSX
// string") and flip 208 ("PC string") index relative to
// gfNumStandardStrings/gfNumPSXStrings within the SAME gfStringOffset[]/
// gfStringWad table GetCustomStringForTextID uses - confirmed via TRNG's own
// SDK source (GetString(), trng.cpp): "PC/PSX string" is a real, distinct
// range in that one combined table, never ng_strings[] at all.
enum NG_SUBTITLE_TEXT_SOURCE : uint8_t {
	NG_SUBTITLE_SOURCE_NG_EXTRA = 0,
	NG_SUBTITLE_SOURCE_PSX = 1,
	NG_SUBTITLE_SOURCE_PC = 2,
};

struct NG_SUBTITLE_SLOT {
	bool active = false;
	// Wide enough for AkyVMix02's programmatic "set current objective" calls
	// (see NGAkyVMix02FlipEffect, flip 591), which - unlike script-authored
	// flip 64/203/207/208/363 calls - pass a full, un-split string index
	// (e.g. 312) rather than a single byte: confirmed via TRNG's own SDK
	// source (PerformFlipeffect(), trng.cpp) that a plugin-originated call
	// with Arg2==0 forwards Arg1 as-is, with no timer/extra_timer byte-split
	// at all.
	uint16_t string_id = 0;
	uint8_t print_text_id = 0;
	int32_t frames_remaining = 0; // NG_SUBTITLE_FRAMES_FOREVER = until explicitly removed (flip 204/364)
	uint8_t text_source = NG_SUBTITLE_SOURCE_NG_EXTRA;
	// WTF_FLYING_TEXT scale-in (flip 363): the DLL starts the font size at 2.0
	// and multiplies by 1.15 per frame until the authored size; the display
	// countdown is FROZEN while still growing. fly_done defaults true so
	// non-WTEXT slots tick normally.
	float wtext_fly_size = 0.0F;
	bool wtext_fly_done = true;
	// WTF_PULSING_TEXT and WTF_CHANGE_COLOR (log 962). Set up as the DLL's
	// 0x1009972e sets up its progressive-action record, stepped once per drawn
	// frame as 0x100be01a steps it. PULSING: the size runs between the font's
	// size (min) and min x 1.3 (max) in steps of 10, resting 16 frames at each
	// end; pulse_font_size is what the DLL writes into the font, the size the
	// line is drawn at. CHANGE_COLOR: each RGB channel walks between the font's
	// colour and its shadow colour by (shadow - colour) / 30 a frame (at least
	// 1), turning round at either end.
	float wtext_pulse_size = 0.0F;
	float wtext_pulse_min = 0.0F;
	float wtext_pulse_max = 0.0F;
	float wtext_pulse_step = 0.0F;
	int32_t wtext_pulse_hold = 0;
	int32_t wtext_pulse_font_size = 0;
	uint8_t wtext_color_now[3] = {0, 0, 0};
	int8_t wtext_color_step[3] = {0, 0, 0};
	uint8_t wtext_color_min[3] = {0, 0, 0};
	uint8_t wtext_color_max[3] = {0, 0, 0};
	// Flipeffects 363/364 name a PARAM_WTEXT record, NOT a PARAM_PRINT_TEXT
	// one - different tables, same-looking id. Without this flag a 363 line
	// resolved its colour and size out of whatever PARAM_PRINT_TEXT record
	// happened to share the number, which is why the intro title card rendered
	// as four identical lines instead of the reference's three styles.
	// 0xffff = not a WINDOWS FONT line.
	uint16_t wtext_id = 0xffff;
	// Flipeffect 81 ("Text. Set <&>size characters for next print string
	// command") sets a ONE-SHOT SC_ size that applies to the next print only.
	// 0xffff = none.
	uint16_t size_characters_sc = 0xffff;
	// Flipeffect 66's one-shot colour/position, captured the same way.
	NG_PRINT_STYLE style;
	// Was a flyby/cutscene already running when this line was issued? Only
	// meaningful for a FOREVER slot, where it separates the two things that
	// duration cannot: a persistent HUD readout (issued during normal play,
	// hidden while a flyby takes the screen - Kitten Adventure's paw/lion-head
	// counters) from a flyby's OWN title card or narration (issued by the
	// flyby's trigger group, and the entire point of which is to be visible
	// over it - Movement At The Monastery's "Movement / At The Monastery").
	// See NGDrawGameflowText's per-slot gate.
	bool started_during_cutscene = false;
};

extern NG_SUBTITLE_SLOT ng_subtitle_slots[MAX_NG_SUBTITLE_SLOTS];

extern void NGShowSubtitle(uint16_t string_id, uint8_t print_text_id, uint8_t text_source = NG_SUBTITLE_SOURCE_NG_EXTRA, uint16_t wtext_id = 0xffff);
extern void NGHideSubtitle(uint16_t string_id);
// The Windows-font lines as TRNG's progressive-action records (log 1053).
struct NGProgressiveAction;
extern int32_t NGSynthesizeWTextRecords(NGProgressiveAction *out, int32_t max_out);
extern bool NGRestoreWTextRecord(const NGProgressiveAction *record);
extern void NGHideWTextLine(uint16_t string_id, uint16_t wtext_id);

// T4Plus custom savegame chunk 0x8452 support: a PERMANENT subtitle
// (frames_remaining == NG_SUBTITLE_FRAMES_FOREVER) is shown once by whatever
// trigger first calls NGShowSubtitle and then just sits in ng_subtitle_slots[]
// forever - nothing re-issues that call on a mid-level savegame restore, so
// without this the line (and any level's "forever" HUD text, e.g. Kitten
// Adventure's paw/cat counters) silently stayed blank after every reload
// while everything that already had its own private chunk (e.g. the sprite
// icon beside it, chunk 0x843C) kept working. Re-creates a slot with an
// already-consumed one-shot size/style baked in, exactly as NGShowSubtitle
// itself would have left it.
extern void NGRestoreSubtitleSlot(uint16_t string_id, uint8_t print_text_id, int32_t frames_remaining,
                                   uint8_t text_source, uint16_t wtext_id, uint16_t size_characters_sc,
                                   uint16_t color_cl, uint16_t alignment_ft);

// Flipeffect 81. SC_ values (0 SC_NORMAL, 1 HALF_WIDTH, 2 HALF_HEIGHT,
// 3 HALF_SIZE, 4 DOUBLE_WIDTH, 5 DOUBLE_HEIGHT, 6 DOUBLE_SIZE) - confirmed
// against the TRNG Plugin SDK, whose own SetSizeChar() passes 0/2/3 to this
// very flipeffect.
// Flipeffect 81. NOT a one-shot: see the definition.
extern void NGSetPrintSizeCharacters(uint16_t sc_value);
// Flipeffect 76: colour, position and size back to TRNG's defaults.
extern void NGResetPrintFormat();
// TRNG's current print size byte as chunk 0x8011 stores it, and its restore.
extern uint8_t NGCurrentPrintSizeByte();
extern void NGRestorePrintSizeByte(uint8_t size_byte);
extern void NGHideAllSubtitles();
extern void NGEraseAllPrintStrings();   // flipeffect 67
extern bool NGIsAnySubtitleActive();
void NGDebugForceExtraLegend();
void NGDrawGameflowText();
// TRNG draws its WINDOWS FONT lines (flipeffect 363) from S_OutputPolyList (patch
// 62), so they also reach the screens with their own frame loop. Under the DLL's
// "grey screen" state - TestGrayScreen 0x4BF2A0, the decomp's InventoryActive, set
// by the exe's ShowInventory, S_PauseMenu (0x47ADC3) and S_LoadSave (0x47AE8E) and by
// TRNG's diary (0x100245d0) - only a line with WTF_OVER_INVENTORY is drawn and
// counted down (the manual: "shown over the inventory and pause screen"; log 1009
// corrected 962, which had the pause raise no state); over a blocking Image=
// picture only one with WTF_OVER_IMAGE. Call it in such a loop's frame before
// S_OutputPolyList.
enum NG_WTEXT_MODAL_SCREEN {
	NG_WTEXT_SCREEN_INVENTORY = 0,
	NG_WTEXT_SCREEN_PAUSE = 1,
	NG_WTEXT_SCREEN_IMAGE = 2, // a blocking Image= picture (flipeffect 217)
	NG_WTEXT_SCREEN_LOAD_SAVE = 3, // S_LoadSave: the in-game list and the passport's
	NG_WTEXT_SCREEN_DIARY = 4,     // TRNG's diary (Diary=)
};
void NGDrawWTextOverModalScreen(NG_WTEXT_MODAL_SCREEN screen);
// Narration/notes in the level's own classic font? (player setting > manifest > bundled table)
bool NGNarrationUsesClassicFont();
// A CL_ number as RGB for the smooth face (a neutral one in the letters' own colour).
uint32_t NGTextColourRGB(uint16_t cl);
void NGDebugStringFontAudit();

enum gf_commands {
	CMD_FMV = 0x80,
	CMD_LEVEL,
	CMD_TITLE,
	CMD_ENDSEQ,
	CMD_PLAYCUT,
	CMD_CUT1,
	CMD_CUT2,
	CMD_CUT3,
	CMD_CUT4,
	CMD_LAYER1,
	CMD_LAYER2,
	CMD_UVROT,
	CMD_LEGEND,
	CMD_LENSFLARE,
	CMD_MIRROR,
	CMD_FOG,
	CMD_ANIMATINGMIP,
	CMD_CAMERA,
	CMD_RESETHUB,
	CMD_KEY1,
	CMD_KEY2,
	CMD_KEY3,
	CMD_KEY4,
	CMD_KEY5,
	CMD_KEY6,
	CMD_KEY7,
	CMD_KEY8,
	CMD_KEY9,
	CMD_KEY10,
	CMD_KEY11,
	CMD_KEY12,
	CMD_PUZZLE1,
	CMD_PUZZLE2,
	CMD_PUZZLE3,
	CMD_PUZZLE4,
	CMD_PUZZLE5,
	CMD_PUZZLE6,
	CMD_PUZZLE7,
	CMD_PUZZLE8,
	CMD_PUZZLE9,
	CMD_PUZZLE10,
	CMD_PUZZLE11,
	CMD_PUZZLE12,
	CMD_PICKUP1,
	CMD_PICKUP2,
	CMD_PICKUP3,
	CMD_PICKUP4,
	CMD_EXAMINE1,
	CMD_EXAMINE2,
	CMD_EXAMINE3,
	CMD_KEYCOMBO1_1,
	CMD_KEYCOMBO1_2,
	CMD_KEYCOMBO2_1,
	CMD_KEYCOMBO2_2,
	CMD_KEYCOMBO3_1,
	CMD_KEYCOMBO3_2,
	CMD_KEYCOMBO4_1,
	CMD_KEYCOMBO4_2,
	CMD_KEYCOMBO5_1,
	CMD_KEYCOMBO5_2,
	CMD_KEYCOMBO6_1,
	CMD_KEYCOMBO6_2,
	CMD_KEYCOMBO7_1,
	CMD_KEYCOMBO7_2,
	CMD_KEYCOMBO8_1,
	CMD_KEYCOMBO8_2,
	CMD_PUZZLECOMBO1_1,
	CMD_PUZZLECOMBO1_2,
	CMD_PUZZLECOMBO2_1,
	CMD_PUZZLECOMBO2_2,
	CMD_PUZZLECOMBO3_1,
	CMD_PUZZLECOMBO3_2,
	CMD_PUZZLECOMBO4_1,
	CMD_PUZZLECOMBO4_2,
	CMD_PUZZLECOMBO5_1,
	CMD_PUZZLECOMBO5_2,
	CMD_PUZZLECOMBO6_1,
	CMD_PUZZLECOMBO6_2,
	CMD_PUZZLECOMBO7_1,
	CMD_PUZZLECOMBO7_2,
	CMD_PUZZLECOMBO8_1,
	CMD_PUZZLECOMBO8_2,
	CMD_PICKUPCOMBO1_1,
	CMD_PICKUPCOMBO1_2,
	CMD_PICKUPCOMBO2_1,
	CMD_PICKUPCOMBO2_2,
	CMD_PICKUPCOMBO3_1,
	CMD_PICKUPCOMBO3_2,
	CMD_PICKUPCOMBO4_1,
	CMD_PICKUPCOMBO4_2,
};

enum gf_strings {	//auto generated from the script compiler
	TXT_Cambodia_1984,
	TXT_Egypt_present_day,
	TXT_Angkor_Wat,
	TXT_Race_For_The_Iris,
	TXT_The_Tomb_Of_Seth,
	TXT_Burial_Chambers,
	TXT_Valley_Of_The_Kings,
	TXT_KV5,
	TXT_Temple_Of_Karnak,
	TXT_The_Great_Hypostyle_Hall,
	TXT_Sacred_Lake,
	TXT_Lake_2,
	TXT_Tomb_Of_Semerkhet,
	TXT_Guardian_Of_Semerkhet,
	TXT_Desert_Railroad,
	TXT_Alexandria,
	TXT_Coastal_Ruins,
	TXT_Pharos_Temple_Of_Isis,
	TXT_Cleopatras_Palaces,
	TXT_Catacombs,
	TXT_Temple_Of_Poseidon,
	TXT_The_Lost_Library,
	TXT_Hall_Of_Demetrius,
	TXT_City_Of_The_Dead,
	TXT_Trenches,
	TXT_Chambers_Of_Tulun,
	TXT_Citadel_Gate,
	TXT_Street_Bazaar,
	TXT_Citadel,
	TXT_The_Sphinx_Complex,
	TXT_The_Valley_Temple,
	TXT_Underneath_The_Sphinx,
	TXT_Menkaures_Pyramid,
	TXT_Inside_Menkaures_Pyramid,
	TXT_The_Mastabas,
	TXT_The_Great_Pyramid,
	TXT_Khufus_Queens_Pyramids,
	TXT_Inside_The_Great_Pyramid,
	TXT_Temple_Of_Horus,
	// Times Strings Start
	TXT_The_Times_Office,
	TXT_The_Times_Exclusive,
	TXT_The_Gold_Mask,
	// Times Strings End
	TXT_Unlimited_s,
	TXT_USE,
	TXT_CHOOSE_AMMO,
	TXT_COMBINE,
	TXT_SEPERATE,
	TXT_EQUIP,
	TXT_COMBINE_WITH,
	TXT_LOAD_GAME,
	TXT_SAVE_GAME,
	TXT_EXAMINE,
	TXT_More,
	TXT_Select_Ammo,
	TXT_Select_Option,
	TXT_Combine,
	TXT_Uzi,
	TXT_Pistols,
	TXT_Shotgun,
	TXT_Revolver,
	TXT_Revolver_LaserSight,
	TXT_Crossbow,
	TXT_Crossbow_LaserSight,
	TXT_Grenade_Gun,
	TXT_Shotgun_Normal_Ammo,
	TXT_Shotgun_Wideshot_Ammo,
	TXT_Grenadegun_Normal_Ammo,
	TXT_Grenadegun_Super_Ammo,
	TXT_Grenadegun_Flash_Ammo,
	TXT_Crossbow_Normal_Ammo,
	TXT_Crossbow_Poison_Ammo,
	TXT_Crossbow_Explosive_Ammo,
	TXT_Revolver_Ammo,
	TXT_Uzi_Ammo,
	TXT_Pistol_Ammo,
	TXT_LaserSight,
	TXT_Large_Medipack,
	TXT_Small_Medipack,
	TXT_Binoculars,
	TXT_Flares,
	TXT_Compass,
	TXT_Load,
	TXT_Save,
	TXT_Small_Waterskin_Empty,
	TXT_Small_Waterskin,
	TXT_Small_Waterskin2,
	TXT_Small_Waterskin3,
	TXT_Large_WaterSkin_Empty,
	TXT_Large_WaterSkin,
	TXT_Large_WaterSkin2,
	TXT_Large_WaterSkin3,
	TXT_Large_WaterSkin4,
	TXT_Large_WaterSkin5,
	TXT_Crowbar,
	TXT_QuestItem1,
	TXT_QuestItem2,
	TXT_QuestItem3,
	TXT_QuestItem4,
	TXT_QuestItem5,
	TXT_QuestItem6,
	TXT_Mechanical_Scarab,
	TXT_Mechanical_Scarab_With,
	TXT_Winding_Key,
	TXT_Armoury_Key,
	TXT_The_Guards_Keys,
	TXT_Scrap_Of_Paper,
	TXT_Stone_of_Maat,
	TXT_Stone_of_Khepri,
	TXT_Stone_of_Atum,
	TXT_Stone_of_Re,
	TXT_Northern_Shaft_Key,
	TXT_Southern_Shaft_Key,
	TXT_Eastern_Shaft_Key,
	TXT_Black_Beetle,
	TXT_Broken_Beetle,
	TXT_Broken_Glasses,
	TXT_Fire_Circle_Scroll,
	TXT_Ignition_Key,
	TXT_Music_Scroll,
	TXT_Coin_Piece,
	TXT_Eye_Of_Horus,
	TXT_Eye_Piece,
	TXT_The_Timeless_Sands,
	TXT_The_Hand_Of_Orion,
	TXT_The_Hand_Of_Sirius,
	TXT_Scarab_Talisman,
	TXT_The_Golden_Serpent,
	TXT_Golden_Skull,
	TXT_Metal_Blade,
	TXT_Wooden_Handle,
	TXT_Silver_Key,
	TXT_Western_Shaft_Key,
	TXT_Shovel,
	TXT_Holy_Scripture,
	TXT_Canopic_Jar_1,
	TXT_Canopic_Jar_2,
	TXT_Sun_Goddess,
	TXT_Sun_Disk,
	TXT_Sun_Talisman,
	TXT_Cartouche_Piece_1,
	TXT_Cartouche_Piece_2,
	TXT_Ba_Cartouche,
	TXT_Ra_Cartouche,
	TXT_Golden_Vraeus,
	TXT_Guardian_Key,
	TXT_Hypostyle_Key,
	TXT_Temple_Key,
	TXT_Nitrous_Oxide_Feeder,
	TXT_Valve_Pipe,
	TXT_Nitrous_Oxide_Cannister,
	TXT_Car_Jack,
	TXT_Car_Jack_Body,
	TXT_Handle,
	TXT_Roof_Key,
	TXT_Weapon_Code_Key,
	TXT_Mine_Detonator,
	TXT_Mine_Detonator_Body,
	TXT_Mine_Position_Data,
	TXT_Trident,
	TXT_Golden_Star,
	TXT_Hook_and_Pole,
	TXT_Wall_Hook,
	TXT_Broken_Handle,
	TXT_Hathor_Effigy,
	TXT_Ornate_Handle,
	TXT_Portal_Guardian,
	TXT_Horsemans_Gem,
	TXT_Pharos_Knot,
	TXT_Pharos_Pillar,
	TXT_Token,
	TXT_Gate_Key,
	TXT_The_Rules_of_Senet,
	TXT_Bag_of_Sand,
	TXT_Jerrycan,
	TXT_Yes,
	TXT_No,
	TXT_Load_Game,
	TXT_New_Game,
	TXT_Paused,
	TXT_Select_Game_To_Load,
	TXT_Select_Game_To_Save,
	TXT_GAME_OVER,
	TXT_Save_Game,
	TXT_Exit_to_Title,
	TXT_DEMO_MODE,
	TXT_Current_Location,
	TXT_Statistics,
	TXT_Distance_Travelled,
	TXT_Ammo_Used,
	TXT_Secrets_Found,
	TXT_Location,
	TXT_Health_Packs_Used,
	TXT_Time_Taken,
	TXT_days,
	TXT_of,
	TXT_Action,
	TXT_Draw_Weapon,
	TXT_Jump,
	TXT_Roll,
	TXT_Walk,
	TXT_Look,
	TXT_Duck,
	TXT_Dash,
	TXT_Inventory,
	TXT_RULES1,
	TXT_RULES2,
	TXT_PETEPOO,

	/* -------- PlayStation strings */

	TXT_BSELECT,
	TXT_BCANCEL,
	TXT_BGOBACK,
	TXT_BOK,
	TXT_CANCELB,
	TXT_MEMCARD,
	TXT_INSERT,
	TXT_CHECKING,
	TXT_FORMAT,
	TXT_LOADING,
	TXT_SAVING,
	TXT_FORMATTING,
	TXT_OVERWRITE,
	TXT_UNFORMATTED,
	TXT_NOSPACE,
	TXT_NOGAMES,
	TXT_LOADING2,
	TXT_Load_OK,
	TXT_Saved_OK,
	TXT_Format_OK,
	TXT_Load_Failed,
	TXT_Save_Failed,
	TXT_Format_Failed,
	TXT_Empty,
	TXT_Controller_Removed,
	TXT_Resume,
	TXT_Quit,
	TXT_Game_Settings,
	TXT_Control_Options,
	TXT_Are_you_sure_you_want_to,
	TXT_Screen_Adjust,
	TXT_FXVOL,
	TXT_MUSICVOL,
	TXT_Use_directional_buttons,
	TXT_Configure_Controls,
	TXT_Configuration_n,
	TXT_Vibration_On,
	TXT_Vibration_Off,
	TXT_Manual_Targeting,
	TXT_Automatic_Targeting,
	TXT_PAD,
	TXT_PAD2,
	TXT_PSX_Programmers,
	TXT_Additional_Programmers,
	TXT_AI_Programming,
	TXT_Animators,
	TXT_Level_Designers,
	TXT_FMV_Sequences,
	TXT_Additional_Artwork,
	TXT_Music_Sound_FX,
	TXT_Original_Story,
	TXT_Script,
	TXT_Producer,
	TXT_QA,
	TXT_Executive_Producers,
	TXT_Additional_Sound_FX,
	TXT_TEAM1,
	TXT_TEAM2,
	TXT_TEAM3,
	TXT_TEAM4,
	TXT_TEAM5,
	TXT_TEAM6,
	TXT_TEAM8,
	TXT_TEAM7,
	TXT_TEAM9,
	TXT_TEAM10,
	TXT_TEAM11,
	TXT_TEAM12,
	TXT_TEAM13,
	TXT_TEAM14,
	TXT_TEAM15,
	TXT_TEAM16,
	TXT_TEAM17,
	TXT_TEAM18,
	TXT_TEAM19,
	TXT_TEAM20,
	TXT_TEAM21,
	TXT_TEAM22,
	TXT_TEAM23,
	TXT_TEAM24,
	TXT_TEAM25,
	TXT_TEAM26,
	TXT_TEAM27,
	TXT_TEAM28,
	TXT_TEAM29,
	TXT_TEAM30,
	TXT_TEAM31,
	TXT_TEAM32,
	TXT_TEAM33,
	TXT_TEAM34,
	TXT_TEAM35,
	TXT_TEAM36,
	TXT_TEAM37,
	TXT_TEAM38,
	TXT_TEAM39,
	TXT_TEAM40,

	/* -------- PC strings */

	TXT_PC_Programmer,
	TXT_Programmers,
	TXT_Additional_Programming,
	TXT_Resume2,
	TXT_Options,
	TXT_Empty_Slot,
	TXT_Music_Volume,
	TXT_SFX_Volume,
	TXT_Sound_Quality,
	TXT_Low,
	TXT_Medium,
	TXT_High,
	TXT_Targeting,
	TXT_Manual,
	TXT_Automatic,
	TXT_Graphics_Adapter,
	TXT_Output_Settings,
	TXT_Output_Resolution,
	TXT_Texture_Bit_Depth,
	TXT_OK,
	TXT_Cancel,
	TXT_Hardware_Acceleration,
	TXT_Software_Mode,
	TXT_Volumetric_FX,
	TXT_Bilinear_Filtering,
	TXT_Bump_Mapping,
	TXT_Low_Resolution_Textures,
	TXT_Low_Resolution_Bump_Maps,
	TXT_Sound_Device,
	TXT_Disable,
	TXT_Bit,
	TXT_Full_Screen,
	TXT_Windowed,
	TXT_Render_Options,
	TXT_No_Sound_Card_Installed,
	TXT_Failed_To_Setup_DirectX,
	TXT_Exit,
	TXT_Control_Configuration,
	TXT_Use_Flare,
	TXT_Control_Method,
	TXT_Mouse,
	TXT_Keyboard,
	TXT_Joystick,
	TXT_Waiting,
	TXT_Reset,
	TXT_Save_Settings,
	TXT_Saved_OK2,
	TXT_Step_Left,
	TXT_Step_Right,
	TXT_Play,
	TXT_Setup,
	TXT_Install,
	TXT_Uninstall,
	TXT_ReadMe,
	TXT_Demo_Mode_Esc_To_Exit,
	TXT_Select_Level,
	TXT_No_FMV,
	// Level Editor Strings Start
	TXT_OEM1,
	// Level Editor Strings End
	TXT_THE_LAST_STRING_ENTRY,
	TXT_NUM_STRINGS
};

#pragma once

// TRNG's four CUSTOM BARS (BAR_CUSTOM1..4). BAR_DAMAGE/BAR_COLD (8/9) share
// the same 25-byte-per-bar record and the same Customize=CUST_BAR command,
// but they are NOT custom bars in this sense - they are geometry/colour
// overrides of the ALREADY-always-visible damage/cold indirect bars, applied
// once at level load by NGApplyCustBars straight into NG_DAMAGE_SETUP (see
// trng_script_parser.h). This file only covers genuine BAR_CUSTOM1..4.
//
// Unlike the health/dash/air/loading bars, a custom bar has no engine-side
// subject: `Customize=CUST_BAR, BAR_CUSTOM1, ...` only describes how it LOOKS,
// and its **Extra field names the numeric variable that supplies its value**.
// Flipeffects 331/332 show and hide it. That split is what makes it useful -
// the level does the arithmetic in script and the engine just draws the result.
//
// Decoded from Tomb_NextGeneration.dll's own draw routine at 0x100bf279, which
// is unambiguous about all three points the manual leaves out:
//
//   rec = table + bar_type*0x19            ; 25-byte record per bar
//   if (rec.flags & 4)  v = GetVar(0x72) capped at rec[+0x13], then v*100/rec[+0x13]
//                                          ; <- the boat's tank, FBAR_USED_FOR_BOAT_FUEL
//   else                v = GetVar(rec.word[+0x11])     ; <- the Extra field
//   clamp v to 0..100                                    ; it is a PERCENTAGE
//   ...draw...
//   if (rec.flags & FBAR_SHOW_BAR_NAME) draw NG string (bar_type + 0x129)
//
// so: the value is a percentage, it is clamped rather than scaled, and the name
// string index is 301 + (bar_type - BAR_CUSTOM1) exactly as the manual says.
// (This draw routine is shared by the DLL for every bar_type 0..9 - the
// health/air/damage/etc bars presumably pre-populate rec.extra or the
// flags&4 live-value pair per type before calling it. Only BAR_CUSTOM1..4
// route through it in THIS port, since the other six already have their own
// dedicated S_Draw*Bar functions with real engine-side value sources.)
//
// Flipeffect 331 registers a timed effect record ((E) seconds * 30, or 0xffff
// for "until hidden"); 332 removes it. Levels that drive a bar from a
// continuously-running TriggerGroup re-issue 331 every frame, so the duration
// mostly does not matter - but it does for a one-shot "show this for 5
// seconds", which is why it is modelled rather than reduced to a bool.
//
// Saved as TRNG's own record since log 1053 (NGSynthesizeCustomBarRecords).

#include "trng_script_parser.h"   // NG_BAR_TYPE, NG_CUST_BAR

void NGCustomBarReset();
void NGCustomBarShow(int32_t bar_type, int32_t seconds);
void NGCustomBarHide(int32_t bar_type);
// A bar on screen as TRNG's progressive-action record (log 1053).
struct NGProgressiveAction;
int32_t NGSynthesizeCustomBarRecords(NGProgressiveAction *out, int32_t max_out);
bool NGRestoreCustomBarRecord(const NGProgressiveAction *record);

// A bar whose record a plugin fills in itself (bars 10..31; see the .cpp).
#define NG_PLUGIN_BAR_FIRST 10
#define NG_PLUGIN_BAR_COUNT 22
// Coordinates are TRNG's 640x480 units, the two colours 0xRRGGBB in the order
// of the record, the value a percentage. Hide with -1 takes them all away.
void NGCustomBarPluginShow(int32_t bar_id, int32_t x, int32_t y, int32_t width, int32_t height,
                           uint32_t first_rgb, uint32_t second_rgb, int32_t percent);
void NGCustomBarPluginHide(int32_t bar_id);

// One tick of the countdown of every bar this frame will draw (NGRecordRuns). Called at
// the end of the game frame.
void NGCustomBarUpdate();

// The fly-by is over: a bar it put up is an ordinary one from now on (NGNoteFlybyEnd).
void NGCustomBarOutlivesFlyby();

// Draw every visible custom bar. Called from DrawGameInfo, beside the other
// TRNG HUD pieces.
void NGCustomBarDraw();

// The fuel bar of a boat with OCB 0x20 + 0x80 under Lara: BAR_CUSTOM4, shown by nothing
// else than the boat (1.3.0.7 0x100bf701 .. 0x100bf77b). Called with the damage bars.
void NGCustomBarDrawBoatFuel();

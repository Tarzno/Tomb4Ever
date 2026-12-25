#pragma once
#include <stdint.h>

// Plugin_AutomaticFov, by JoeyQuint. Two builds are installed, and they DO different things (log 1119):
//
// * TRBiohazard's, 32,768 bytes md5 b04f7c3f: version 1.0.0.0 - its source and description are in Louvre Galleries'
//   plugins.parc, beside the same DLL. "The FOV automatically adapts depending on the screen's resolution. No trigger,
//   no script command, nothing", written "to fix the too tight FOV that TRNG's widescreen has": CB_CYCLE_END holds
//   trunc(aspect * 30 + 40) * 192 every gameplay frame (NGAutomaticFovCycleEnd below). No flipeffects.
//
// * Another Bloody Christmas's, 31,744 bytes md5 d1a5092b, a later build: NO hold. Decoded 2026-08-13 (flipeffects)
//   and in logs 1118 / 1119 (the rest). Its flipeffect dispatcher 0x10001b90:
//
//   flip 1  a request: the FOV to <(E<<8)|Timer> degrees, which CB_CYCLE_END (0x10001df0) carries out once, * 182,
//           through the exe's AlterFOV
//   flip 2  a request: the FOV for the CURRENT aspect ratio, trunc(width/height * 30 + 40) * 182 (4:3 -> 80, 16:9 -> 93)
//   flip 3/4  switch byte 0 to 1 / 0. The plugin hooks AlterFOV at 0x48d660 and 0x48d6cf (TRNG's patch service); with
//             1 (every level start's) both hooks return into the exe's own code, with 0 the plugin runs its copy of
//             TRNG's code: the patch 0x67 call (in Paolone's source VerificaWideScreen, TRNG's squash ratio) and the window WIDTH as the
//             divisor. In ABC the exe's code is FLEP's "TR2Main widescreen" (patches.bin 0x48d67d / 0x48d68c ->
//             0x84b910, 0x48d6db: the width is height * 320 / 240 and the aspect correction 1.0) - the port's own
//             AlterFOV convention. So flip 4 makes ABC's view TRNG's width-based one - from the next AlterFOV on: the
//             flipeffect itself calls none. In a game without FLEP's patch both ways are the same code of TRNG's, and the
//             switch changes nothing.
//   flip 5/6  switch byte 1 to 1 / 0: 0 (every level start's) makes the hook REFUSE an AlterFOV called from inside
//             Plugin_ClassicInventory.dll, so the ring is drawn at the game's FOV (newinv.cpp NGCinvApplyFov); 1 lets it
//             through, and the ring has its own
//
// The port carries out flips 1 and 2 at the cycle's end as ABC's build does, and acts on both switches since log 1264
// (NGAutomaticFovAlterByWidth, NGAutomaticFovRefusesRing); no installed game performs flips 2-6. The plugin's other role -
// swapping pix/pixalt folder variants by aspect ratio on startup - is dormant in every installed level (none ships a
// pixalt folder).
//
// Returns true if the flipeffect number was recognised and handled.
extern bool NGAutomaticFovFlipEffect(int32_t flip_number, int32_t param);
// The game's build has them: Another Bloody Christmas's. TRBiohazard's answers every number with the SDK's warning (0x10001410).
extern bool NGAutomaticFovHasFlipEffects(void);

// Is the plugin loaded for this game? PRESENCE, not declaration: TRBiohazard
// ships the DLL beside tomb4.exe and never names it in a `Plugin=` record, and
// TRNG's loader enumerates "PlugIn*.dll" in the level folder and runs every
// callback regardless (the discovery rule log 374 established for
// Plugin_Blade). A plugin whose whole job is patching AlterFOV adds no script
// triggers, so it never needed a declaration. And a declaration without the
// DLL loads nothing: Louvre Galleries (declared, the DLL only inside
// plugins.parc) runs as shipped since log 1119 - its view and its inventory
// ring, the port's rulings.
extern bool NGAutomaticFovIsInstalled(void);

// The two switches, read where the original's hooks in AlterFOV read them (log 1264). Both hooks are only in Another
// Bloody Christmas's build: TRBiohazard's has none, so nothing there refuses its ring's AlterFOV (from log 493 to 1263 the
// port did, and drew that ring at the game's held 98.1 degrees instead of its own 80).
//
// Flipeffect 4 has been performed and the exe's own AlterFOV is not TRNG's: the angle is measured across the window's
// width (specific/3dmath.cpp AlterFOVWidth).
extern bool NGAutomaticFovAlterByWidth(void);
// An AlterFOV of Plugin_ClassicInventory's is refused: the plugin has the filter and flipeffect 5 has not been performed.
extern bool NGAutomaticFovRefusesRing(void);

// Plugin_AutomaticFov CB_CYCLE_END. Another Bloody Christmas's build (0x10001df0): carries out a pending flipeffect 1
// or 2 once, nothing else - so ABC keeps the engine's 80 degrees between its eleven flipeffect-1 calls (log 1119; from
// log 500 to 1118 the port held TRBiohazard's value in ABC too). Louvre Galleries declares the plugin and ships it only
// inside plugins.parc: no part of it runs there, as shipped (the port's rulings). TRBiohazard's build (DLL
// proc 0x10001600, registered at 0x10001853 with callback id 0x0b):
// the "automatic" in the plugin's name, and the reason a level that merely SHIPS the DLL renders at a different FOV
// than the engine default: at the end of every gameplay cycle it forces the FOV to the value its own aspect formula
// produces.
//
//   if (engine_mode_mask != 0) return;            // ordinary gameplay only
//   if (cached_fov == 0)                          // computed once, then reused
//       cached_fov = trunc(width / height * 30 + 40) * 192;
//   AlterFOV(cached_fov);
//
// Note the multiplier is 192 units per degree, not the engine's 182 - which is
// what makes the result come out right: 93 degrees * 192 reads back as 98.1,
// and 98.1 degrees measured horizontally across a 16:9 window is the angle that
// restores the ORIGINAL 4:3 vertical FOV. The formula and the fudge only make
// sense together, so both are reproduced verbatim, through
// AlterFOVVanillaHorizontal (see 3dmath.cpp) because the angle is the real
// exe's width-based one.
extern void NGAutomaticFovCycleEnd(void);

// The game's normal view angle: 80 degrees, or what the level chose last with flipeffect 1 or 2. The exe knows one normal
// angle and writes the constant (38E0h) wherever a special view ends, and the plugin does not remember its own: on Windows a
// level's angle is lost after tomb4's inventory, the ring once flipeffect 5 lets it through, binoculars, scope, Lara's death
// in either, a cutscene and every load; and one set during a fly-by at its end. Taken for an unfinished feature and corrected
// (the port's ruling, log 1264): those places ask NGAutomaticFovNormal(), a savegame and a hub's level block
// keep the choice in the plugin's LOCAL byte, which no code of the plugin reads (degrees, 255 for flipeffect 2's). A choice of
// 80 degrees is no choice - all eleven of Another Bloody Christmas's are.
extern int16_t NGAutomaticFovNormal(void);
extern bool NGAutomaticFovHasOwnNormal(void);

// The plugin's savegame data in TRNG's chunk 0x8046 (log 1118; the two builds the installed games ship, decoded in
// trng_automaticfov.cpp): Another Bloody Christmas's keeps the two switches flipeffects 3-6 set, TRBiohazard's two
// one-byte structs no code uses, written as that build's older SDK writes
// them (each an empty token). The number is TRNG's for the DLL (by file date); 0 / false where the game ships no DLL
// or another build.
extern void NGAutomaticFovLevelStart(void);   // cbInitLoadNewLevel: the switches 1 and 0, before a save's data
extern int32_t NGAutomaticFovNumber(void);
extern bool NGAutomaticFovDataWritable(void);
extern int32_t NGAutomaticFovDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
extern bool NGReadAutomaticFovData(const uint16_t *words, int32_t count, bool hub_block);

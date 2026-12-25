#pragma once

#include <cstdint>

// Plugin_ChocolateFanFlareSFX (Kitten Adventure - Ultimate Meow): sounds and bubbles for a burning
// flare, in Lara's hand and thrown, dry or under water. "ChocolateFan" is the author's handle (as in
// the unrelated Plugin_AODfanChocolateFanTR1 - trng_chocolatefan.h). Built from its DLL (log 1122,
// which replaced log 2026-08's reading of three flipeffects): one build, 28,160 bytes, md5 04db709c,
// no source, no .trg - Kitten is the only game that ships it.
//
// Its state is one 18-byte struct at 0x100073b0, the plugin's GLOBAL savegame data:
//   +0x00 six words   the sounds (0xffff none): 0 Lara's flare lit, dry; 1 the same under water;
//                     2 Lara's flare burning, dry; 3 under water; 4 a thrown flare, dry; 5 under water.
//                     A flipeffect names a slot by a selector byte: bit 0 under water, bit 2 Lara's
//                     burning flare, bits 2 + 1 a thrown flare (SetSlot 0x10001000).
//   +0x0c byte        bubbles from Lara's flare under water (flipeffects 5 / 6, Timer bit 1 clear)
//   +0x0d byte        bubbles from a thrown flare under water (Timer bit 1 set)
//   +0x0e four bytes  "only while it gives light": Lara's flare dry, under water, a thrown flare dry,
//                     under water (flipeffects 7 / 8, Timer bits 1 and 0). Off, the sound plays while the
//                     flare burns; on, only on the frames the flare gives light - lara.left_arm.flash_gun
//                     for the one in her hand (0x80DF82, which Tomb4Data.txt calls "FlareLifeTime"),
//                     bit 0x8000 of item->data for a thrown one.
// cbInitLoadNewLevel (0x100013f0) makes the sounds none and the five switches 0 at every level start,
// before a savegame's or a hub block's data. LOCAL is the SDK template's empty byte, no progressive
// action. Kitten's script sets the struct from two GlobalTriggers: 700 (every frame) sounds 0 none and
// 1 = 186; 1000 (single shot, so it does not fire again after a load - its "fired" state is saved)
// sounds 2-5 = 186 and the four "only while it gives light" switches on. So after a load the sounds
// come from the save's chunk alone, as on Windows.
//
// Flipeffects (cbFlipEffectMine 0x100014f0, table 0x10001678; Timer, Extra as TRNG splits the word):
//   1 the slot Extra names = Timer (0-255; above, none)     2 = Timer + 256 (0-113; above, none)
//   3 = Timer + 370 (0-231; above, none)                     4 the slot TIMER names = none
//   5 / 6 bubbles on / off (Timer bit 1: thrown, else Lara's) 7 / 8 the switch Timer & 3 on / off
// CB_SLOT_CONTROL on FLARE_ITEM (0x10001860, CBT_AFTER FlareControl) and CB_LARA_CONTROL (0x10001960,
// CBT_AFTER) - nothing while the flare's age is 0 or past the level's flare life (the operand at
// 0x42F0AA, which TRNG sets to the level's flare duration). In Lara's hand the place is her left hand's
// (11, 32, 41), its room from GetFloor there; at age 2 the "lit" sound, then the burning one, then (under
// water, her bubble switch on) a bubble on half the frames. Thrown: the burning sound, then the bubble.

// Plugin_ChocolateFanFlareSFX.dll is the build read (its size and eighteen pieces of its code) -
// logs once when it is not.
extern bool NGChocolateFanFlareSFXPresent();

// One of its flipeffects (Timer = the trigger word & 0xff, Extra = (word >> 8) & 0x7f); false for a
// number it does not handle (the plugin logs its "not handled" warning).
extern bool NGChocolateFanFlareSFXFlipEffect(int32_t flip_number, int32_t timer, int32_t extra);

// The level start: cbInitLoadNewLevel's reset, and the thrown flare's control for a level that declares
// the plugin. Call once per level setup, before a savegame's data.
extern void NGChocolateFanFlareSFXSetup();

// CB_LARA_CONTROL: once per frame, after Lara's own control.
extern void NGChocolateFanFlareSFXLaraControl(struct ITEM_INFO *lara_item);

// Its data in TRNG's chunk 0x8046 (log 1122): {3, 2, the LOCAL byte} {3, 1, 0} {0x0b, 3, the 18 bytes}
// {0, 0} - a savegame both, a hub's level block LOCAL, its Lara block GLOBAL.
extern int32_t NGChocolateFanFlareSFXNumber();
extern bool NGChocolateFanFlareSFXDataWritable();
extern int32_t NGChocolateFanFlareSFXDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
extern bool NGReadChocolateFanFlareSFXData(const uint16_t *words, int32_t count, bool hub_block);

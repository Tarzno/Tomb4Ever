#pragma once

#include <cstdint>

// TRNG's vertical scrolling text: a block of text that rises from the bottom of
// the screen to the top, used for in-game notes and for end-of-level credits.
// Movement At The Monastery uses it three times - the prayer-wheel hut's note
// (flipeffect 205, NG string 15), the "Well done Lara!" note in room 87
// (flipeffect 201, string 19) and its CREDITS roll (string 1).
//
// The flipeffects, with the manual's own names:
//   201  Text. Vertical Scrolling of ExtraNG <&>string with (E) speed
//        (E) 0-4 = absolute 30/15/10/60/90 fps, 5-9 = the same as
//        "proportional" variants.
//   202  Text. Vertical Scrolling. Abort all vertical scrolling text operations
//   205  Text. Vertical Scrolling of ExtraNG <&>string with (E) formatting data
//        (E) = a Parameters=PARAM_PRINT_TEXT record id, which supplies the
//        colour, the FT_ style and the x position.
//
// The text is ONE NG-extra string; a multi-line note is a single string with
// embedded newlines (the script writes them as the character couple "\n", which
// the script parser has already converted by the time we see it).
//
// Two GlobalTrigger conditions observe it, and this level leaves both armed for
// the whole level:
//   GT_VSCROLL_COMPLETE (21)      the scroll of a given string has finished
//   GT_VSCROLL_LAST_VISIBLE (22)  its last row is fully on screen

// Start a scroll. `string_id` indexes the NG-extra string table.
// `speed_code` is flipeffect 201's (E).
void NGStartVerticalScroll(uint16_t string_id, uint8_t speed_code);

// Start a scroll formatted by a PARAM_PRINT_TEXT record (flipeffect 205).
void NGStartVerticalScrollFormatted(uint16_t string_id, uint8_t print_text_id);

// Flipeffect 202.
void NGAbortVerticalScroll();

// Call once per game frame to advance the scroll.
void NGUpdateVerticalScroll();

// Call from the HUD draw pass.
void NGDrawVerticalScroll();

// The two GlobalTrigger conditions. `string_id` is the trigger's parameter,
// matched exactly (logs 954, 972).
bool NGIsVerticalScrollComplete(uint16_t string_id);
bool NGIsVerticalScrollLastRowVisible(uint16_t string_id);

// Flipeffect 206: "Text. Horizontal Scrolling of ExtraNG <&>string with (E)
// formatting data" - one line from the right edge to the left at the record's
// y, its DurateTime the speed code (log 972; no installed game uses it).
// Flipeffect 202 does not stop it (TRNG's 202 frees type 0x28 only).
void NGStartHorizontalScroll(uint16_t string_id, uint16_t print_text_id);

// A scroll on screen as TRNG keeps it, for the savegame (log 972): a record of
// type 0x28 (vertical, flipeffects 201 / 205) or 0x29 (horizontal, 206) in
// chunk 0x8007. TRNG's load copies the record whole and fixes nothing in it
// (0x100b360b fixes types 7 and 0x30 only); the drawer re-reads the text
// pointer (+8) every frame, so it is written 0. +4 is not written by TRNG's
// builders (its allocator does not clear a slot): written 0.
struct NG_SCROLL_RECORD {
	uint16_t type = 0;           // 0x28 / 0x29
	uint16_t string_word = 0;    // +2: the NG-extra string | 0x8000
	uint16_t size_byte = 0;      // +6
	uint16_t format = 0;         // +0xc: PrintString flags (0x8000 centre, 0x4000 right, 0x2000 blink, 0x1000 narrow)
	uint16_t param_id = 0xffff;  // +0xe: the PARAM_PRINT_TEXT (205 / 206), 0xffff = 201
	uint16_t color = 0;          // +0x10: CL_
	uint16_t fixed_coord = 0;    // +0x12: 0x28 x (0xffff = centred), 0x29 y - pixels
	uint16_t text_offset = 0;    // +0x14: bytes of the string already dropped
	uint16_t flag16 = 0;         // +0x16: 1 in a 201 / 205 record (meaning unread)
	float speed = 0.0f;          // +0x18: pixels a frame
	float moving_coord = 0.0f;   // +0x1c: 0x28 y of the first line, 0x29 x - pixels
};
int32_t NGGetScrollRecords(NG_SCROLL_RECORD* out, int32_t max_out);
void NGRestoreScrollRecord(const NG_SCROLL_RECORD& record);

// --- "wait Escape" text prompts -------------------------------------------
// Flipeffects 209 (PC string) and 210 (NG-extra string): "Print <&>string with
// (E) formatting data, and wait Escape". The level pairs one with a scroll to
// put "( press escape to exit )" on screen - NG string 231, PARAM_PRINT_TEXT
// record 18, whose FT_ value 0x801 is FT_SIZE_ATOMIC_CHAR | FT_BOTTOM_CENTER,
// exactly where the reference footage shows it.
#define NG_WAIT_ESCAPE_NO_RECORD 0xffff
void NGShowWaitEscapePrompt(uint16_t string_id, uint16_t print_text_id, bool ng_extra_string, bool freeze_game = false);
// Flipeffects 148/149: freeze until Escape while the string shows through the
// print-string legend (the caller posts it first, as flip 64/65 would).
void NGShowWaitEscapePrintString(uint16_t string_id, bool ng_extra_string);
void NGWaitEscapeProcess();
bool NGIsWaitEscapeFreezingGame();

// Draw the prompt (called from the same HUD pass as the scroll).
void NGDrawWaitEscapePrompt();

// Called once per frame from the control loop BEFORE the inventory check.
// Returns true if a prompt was dismissed this frame, in which case the caller
// must swallow the Escape press so it does not also open the inventory - which
// is what the real engine does: while the prompt is up, Escape means "close
// this", not "inventory".
bool NGConsumeEscapeForTextPrompt();

bool NGIsWaitEscapePromptActive();

// True while a scroll or a "wait Escape" prompt is on screen - used to keep the
// idle "screensaver" flyby from starting over something the player is reading.
bool NGIsVerticalScrollActive();

void NGResetVerticalScroll();

#pragma once

#include <cstdint>

// TRNG keypad switch (the "NEW_KEY_PAD" of the manual, p. 479).
//
// A SWITCH_TYPE item whose OCB has bit 0x4000 set is a keypad; the low bits
// are the key-code. 0..9999 is a code Lara must type; 10001..10010 is
// single-key mode, where the maximum digit is (OCB & 0x3fff) - 10000 and one
// key press confirms immediately (the elevator's floor chooser uses this).
//
// Everything here is transcribed from AnotherBloodyChristmas's
// Tomb_NextGeneration.dll (see docs/port-changes.md, "The keypad OCB bit..."
// for the address map). The state machine is ShowKeypad at DLL 0x100aca69;
// its phases carry TRNG's own FKP_ names from the plugin SDK:
//
//   0 FKP_ATTESA              input: navigate/press/type/ESC
//   1 FKP_ATTENDI_FINE_ESCAPE cancelled, waiting for ESC release
//   2 FKP_ANIMAZIONE_TASTO    button press animation (depth 0->10->0, +-2/frame)
//   3 FKP_RIMUOVI             close scheduled (set by the success consumer)
//   4 FKP_WAIT_ANIMATION      Lara's reach animation plays (anim 197, 28 frames)
//   5 FKP_WAIT_END_ANIMATION  optional exit animation before the verdict
//
// The keypad OBJECT itself is the UI: its 25 meshes are a panel, 12 buttons
// (meshes 1..12, authored mesh-tree Y = 10) and 12 highlight partners
// (meshes 13..24, authored Y = 0). Selection and press feedback are Y-offset
// writes straight into the slot's mesh tree (DLL 0x100aca20) - the panel in
// the world animates its own buttons. Key layout, row-major:
//
//     1 2 3        keys 0..8  = digits 1..9
//     4 5 6        key  9     = "C", deletes one digit (keyboard Backspace too)
//     7 8 9        key 10     = digit 0
//     C 0 E        key 11     = "E", confirms (keyboard Enter too)
//
// Keyboard digits 1..0 jump-and-press the matching key directly. While the
// keypad is shown TRNG steals the whole keyboard and blanks the game's input
// (DLL 0x10081111); NGKeypadFilterInput() reproduces that.
//
// Success does not animate or activate the switch item at all: TRNG patches
// SwitchTrigger (tomb4.exe 0x460CE5, "patch per verifica attivActionType di
// password keypad switch") to return 1 once when the right code was typed,
// which lets the SWITCH floordata trigger under Lara fire. That consumer is
// NGKeypadConsumeSuccess().
//
// The typed value is remembered in ng_last_keypad_value on EVERY close -
// right code, wrong code (levels open different doors off the wrong values
// via condition 19), or -1 on cancel - and persists in savegame chunk 0x844F.
//
// Mode 1 (the elevator's inner keypad, EF_INNER_KEYPAD) is implemented as of
// the Elevator= feature (trng_elevator.h) - NGKeypadOpenForElevator()/
// NGKeypadConsumeElevatorSuccess() below, zero real-content coverage. Still
// NOT implemented: the 2D overlay copy of the panel TRNG draws at its DGX
// "KEYPAD: OrgX/OrgY" screen position (the world panel plus the on-screen
// text below stand in for it), and the keypad-config script record that
// overrides the four defaults (no installed level uses it).

// Level-start reset (state, last value).
extern void NGKeypadReset();

// Open the keypad for a switch item Lara is aligned to (SwitchCollision's
// keypad branch). Handles the already-active and 15-frame reopen debounce
// cases internally.
extern void NGKeypadOpen(int16_t item_number);

// EF_INNER_KEYPAD (trng_elevator.h/.cpp): the elevator's own fake keypad
// (ANIMATING16_MIP), not floordata-driven - code_spec is set directly to
// 10000+NumberOfFloors instead of being decoded from item->trigger_flags
// (manual: "ShowKeypad(mode 1, 10000+TotFloors)"). Zero installed content
// exercises this path.
extern void NGKeypadOpenForElevator(int16_t item_number, int32_t number_of_floors);

// The elevator counterpart of NGKeypadConsumeSuccess: on success, returns
// the typed value via *out_value (0 => the 10th floor, per the manual's
// single-key convention) and closes the keypad, instead of firing
// SwitchTrigger semantics.
extern bool NGKeypadConsumeElevatorSuccess(int16_t item_number, int32_t *out_value);

// Runs the state machine once per frame (NGFrameFinish, before the
// GlobalTrigger pass so the GT 35/36 events fire the frame they happen).
extern void NGKeypadUpdate();

// Clears the one-pass GT 35/36 events; NGFrameFinish calls it right after
// the GlobalTrigger pass.
extern void NGKeypadClearEvents();

// The keyboard steal, mirroring the DLL's input hook (0x10081111: copy the
// key state, then blank the game's array + extended commands). Stage 1 runs
// in S_UpdateInput right after the keymap refresh: snapshot what the keypad
// needs, then raise ng_keypad_keyboard_stolen, which makes IsKeyPressed()
// and IsActionPressed() report a dead keyboard to every later consumer -
// the digit-key weapon hotkeys, quicksave, flare, pause, all of it. Stage 2
// blanks the composed input word (and feeds T4P_DEBUG_INPUT-injected bits
// to the keypad instead of the game).
extern void NGKeypadStealKeyboard();
extern int32_t NGKeypadFilterCookedInput(int32_t linput_value);
extern bool ng_keypad_keyboard_stolen;

// SwitchTrigger's hook: true exactly once, when item_number's keypad has
// just been given the right code. Closes the keypad as a side effect
// (CheckKeypadSuccess, DLL 0x100ad694).
extern bool NGKeypadConsumeSuccess(int16_t item_number);

// HUD text (typed digits + selected key), called from NGDrawPhase.
extern void NGKeypadDraw();

// The zoomed 2D copy of the panel, drawn from the pickup-display render
// stage in specific/output.cpp (the DLL reuses the exe's pickup drawer the
// same way, 0x100c0871).
extern void NGKeypadDrawOverlay();

extern bool NGIsKeypadActive();
// The keypad on show (TRNG's BaseKeyPad.IndiceKeypad, 0x103cb77f), -1 = none (log 1206).
extern int16_t NGKeypadItemNumber();

// The last value typed into any keypad: the typed number on confirm (right
// OR wrong), -1 on cancel. Condition 19 reads it; TRNG keeps it at
// [0x101d9802]+0x1e0. Saved in chunk 0x844F.
extern int32_t ng_last_keypad_value;

// One-frame GlobalTrigger events (GT_KEYPAD_SHOWED 35 / GT_KEYPAD_REMOVED
// 36): the keypad item's index, or -1. Set during NGKeypadUpdate, consumed
// by the GlobalTrigger pass that runs right after it, cleared on the next
// update.
extern int32_t ng_keypad_shown_event_item;
extern int32_t ng_keypad_removed_event_item;

#include "../../tomb4/pch.h"
#include "trng_keypad.h"
#include "trng.h"
#include "../objects.h"
#include "../control.h"
#include "../lara.h"
#include "../text.h"
#include "../newinv.h"
#include "../sound.h"
#include "../../specific/input.h"
#include "../../specific/3dmath.h"

// See trng_keypad.h for the feature description and the DLL address map.
// Phase names are TRNG's own FKP_ constants from the plugin SDK.
enum NGKeypadPhase {
	FKP_ATTESA = 0,              // waiting for input
	FKP_ATTENDI_FINE_ESCAPE = 1, // cancelled, waiting for ESC release
	FKP_ANIMAZIONE_TASTO = 2,    // button press animation
	FKP_RIMUOVI = 3,             // close scheduled by the success consumer
	FKP_WAIT_ANIMATION = 4,      // Lara's reach animation
	FKP_WAIT_END_ANIMATION = 5,  // optional exit animation
};

// The four config values TRNG initialises per level (DLL 0x1006cf87) and
// lets a (newer-than-the-manual) script record override. No installed level
// overrides them, so they are constants here; if a level ever needs the
// override, parse it into these.
static const int32_t KEYPAD_REACH_ANIM = 197;    // Lara reaches to the panel
static const int32_t KEYPAD_REACH_FRAMES = 28;   // pad goes live mid-animation
static const int32_t KEYPAD_EXIT_ANIM = -1;      // none by default
static const int32_t KEYPAD_SOUND = 369;         // SFX_LARA_CLICK_SWITCH

static const int32_t KEYPAD_REPEAT_DELAY = 10;   // frames between accepted inputs
static const int32_t KEYPAD_REOPEN_DELAY = 15;   // frames before it may reopen

struct NGKeypadState {
	bool active = false;
	int32_t phase = FKP_ATTESA;
	int32_t item_number = -1;
	int32_t slot = -1;
	int32_t code_spec = 0;        // OCB & 0x3fff: the key-code, or 10000+max
	int32_t selected_key = 0;     // 0..11, row-major on the 4x3 pad
	int32_t prev_key = -1;
	int32_t typed[4] = {0, 0, 0, 0};
	int32_t typed_count = 0;
	int32_t value = -1;           // the composed number (live preview / verdict)
	bool success = false;         // right code typed; SwitchTrigger consumes it
	int32_t press_depth = 0;      // FKP_ANIMAZIONE_TASTO: 0 -> 10 -> 0
	int32_t press_step = 0;       //   at +-2 per frame
	uint32_t opened_frame = 0;
	uint32_t last_event_frame = 0;
	uint32_t closed_frame = 0;
	int32_t lara_x = 0;           // walking away cancels
	int32_t lara_z = 0;
};

// What NGKeypadFilterInput() captured from this frame's input before
// blanking it for the game.
struct NGKeypadInput {
	bool up = false, down = false, left = false, right = false;
	bool press = false;           // the Action binding
	bool esc = false, esc_raw = false;
	bool enter = false, backspace = false;
	int32_t digit_scancode = -1;  // T4P_KEY_1..T4P_KEY_0 (2..0xb), or -1
};

static NGKeypadState keypad;
static NGKeypadInput keypad_input;

// T4P_DEBUG_KEYPAD=1 logs every state transition.
static bool KeypadDebugLogEnabled() {
	static int32_t enabled = -1;
	if (enabled < 0)
		enabled = T4P_GETENV("T4P_DEBUG_KEYPAD") ? 1 : 0;
	return enabled == 1;
}

#define KEYPAD_DEBUG_LOG(...) \
	do { if (KeypadDebugLogEnabled()) { fprintf(stderr, "T4P_DEBUG_KEYPAD: " __VA_ARGS__); fputc('\n', stderr); } } while (0)

int32_t ng_last_keypad_value = 0;
int32_t ng_keypad_shown_event_item = -1;
int32_t ng_keypad_removed_event_item = -1;

static bool KeypadIsSingleKey() {
	return keypad.code_spec > 9999;
}

// The Y-offset write into the slot's mesh tree (DLL 0x100aca20). mesh 0..23
// maps to the object's meshes 1..24: dword [tree + mesh*4 + 2] is that
// node's Y. Selection and press feedback are nothing but these writes - the
// panel in the world (all items of the slot, in fact) moves its own buttons.
static void KeypadSetMeshY(int32_t mesh, int32_t y) {
	if (keypad.slot < 0 || keypad.slot >= NUMBER_OBJECTS)
		return;
	OBJECT_INFO* obj = &objects[keypad.slot];
	// The keypad object has 25 meshes (panel + 12 buttons + 12 highlights);
	// stay inside its tree if a level ships a smaller custom object.
	if (mesh + 1 >= obj->nmeshes)
		return;
	bones[obj->bone_index + mesh * 4 + 2] = y;
}

// Rest pose, hard-coded in the DLL's restore path: button meshes sit at
// Y=10, their highlight partners at Y=0 (matches the authored mesh tree of
// the ng.wad keypad and this level's).
static void KeypadRestoreKeyMeshes(int32_t key) {
	if (key < 0)
		return;
	KeypadSetMeshY(key, 10);
	KeypadSetMeshY(key + 12, 0);
}

static void KeypadPlaySound() {
	SoundEffect(KEYPAD_SOUND, nullptr, SFX_DEFAULT);
}

// Compose the decimal value of the typed digits (last typed = ones).
static void KeypadComposeValue() {
	int32_t value = 0;
	for (int32_t i = 0; i < keypad.typed_count; i++)
		value = value * 10 + keypad.typed[i];
	keypad.value = value;
}

// Every close path publishes the verdict: the typed number on confirm
// (right or wrong - condition 19 keys doors off wrong values too), -1 on
// cancel. TRNG: [0x101d9802]+0x1e0.
static void KeypadClose(bool fire_removed_event) {
	KeypadRestoreKeyMeshes(keypad.selected_key);
	if (fire_removed_event && keypad.active)
		ng_keypad_removed_event_item = keypad.item_number;
	keypad.active = false;
	keypad.closed_frame = GlobalCounter;
	ng_last_keypad_value = keypad.value;
	KEYPAD_DEBUG_LOG("closed (item %d, last value %d)", keypad.item_number, ng_last_keypad_value);
}

void NGKeypadReset() {
	keypad = NGKeypadState();
	keypad_input = NGKeypadInput();
	ng_keypad_keyboard_stolen = false;
	ng_last_keypad_value = 0;
	ng_keypad_shown_event_item = -1;
	ng_keypad_removed_event_item = -1;
}

bool NGIsKeypadActive() {
	return keypad.active;
}

int16_t NGKeypadItemNumber() {
	return keypad.active ? (int16_t)keypad.item_number : (int16_t)-1;
}

void NGKeypadOpen(int16_t item_number) {
	if (keypad.active)
		return;
	// 15-frame reopen debounce (DLL 0x100acaab), so closing the pad while
	// still aligned to the switch does not immediately reopen it.
	if ((uint32_t)(GlobalCounter - keypad.closed_frame) <= (uint32_t)KEYPAD_REOPEN_DELAY)
		return;

	ITEM_INFO* item = &items[item_number];

	keypad = NGKeypadState();
	keypad.active = true;
	keypad.item_number = item_number;
	keypad.slot = item->object_number;
	keypad.code_spec = item->trigger_flags & 0x3fff;
	keypad.value = -1;
	keypad.opened_frame = GlobalCounter;
	keypad.last_event_frame = GlobalCounter;
	keypad.lara_x = lara_item->pos.x_pos;
	keypad.lara_z = lara_item->pos.z_pos;

	KEYPAD_DEBUG_LOG("opened (item %d, slot %d, code spec %d)", (int32_t)item_number, keypad.slot, keypad.code_spec);

	// Lara reaches to the panel; the pad goes live 28 frames in
	// (FKP_WAIT_ANIMATION). With no reach animation configured TRNG instead
	// snaps her to the breath animation and starts live.
	if (KEYPAD_REACH_ANIM >= 0) {
		NGSetItemAnimation(lara.item_number, KEYPAD_REACH_ANIM, true, false, false, true);
		keypad.phase = FKP_WAIT_ANIMATION;
	} else {
		NGSetItemAnimation(lara.item_number, 103, true, false, false, true);
		keypad.phase = FKP_ATTESA;
	}
}

// EF_INNER_KEYPAD's fake keypad (see trng_keypad.h). Identical to
// NGKeypadOpen() except code_spec is set directly instead of decoded from
// item->trigger_flags - the manual's whole reason for this hard-coded path
// is that an elevator floor's floordata has no room for a real switch
// trigger to carry that value. Whether Lara's reach-animation timing should
// differ when she's already standing inside the cage is not confirmed either
// way; this reuses the same wall-switch timing by default.
void NGKeypadOpenForElevator(int16_t item_number, int32_t number_of_floors) {
	if (keypad.active)
		return;
	if ((uint32_t)(GlobalCounter - keypad.closed_frame) <= (uint32_t)KEYPAD_REOPEN_DELAY)
		return;

	ITEM_INFO* item = &items[item_number];

	keypad = NGKeypadState();
	keypad.active = true;
	keypad.item_number = item_number;
	keypad.slot = item->object_number;
	keypad.code_spec = 10000 + number_of_floors;
	keypad.value = -1;
	keypad.opened_frame = GlobalCounter;
	keypad.last_event_frame = GlobalCounter;
	keypad.lara_x = lara_item->pos.x_pos;
	keypad.lara_z = lara_item->pos.z_pos;

	KEYPAD_DEBUG_LOG("opened for elevator (item %d, slot %d, code spec %d)", (int32_t)item_number, keypad.slot, keypad.code_spec);

	if (KEYPAD_REACH_ANIM >= 0) {
		NGSetItemAnimation(lara.item_number, KEYPAD_REACH_ANIM, true, false, false, true);
		keypad.phase = FKP_WAIT_ANIMATION;
	} else {
		NGSetItemAnimation(lara.item_number, 103, true, false, false, true);
		keypad.phase = FKP_ATTESA;
	}
}

// The keyboard steal, two stages mirroring the DLL's input hook
// (0x10081111: memcpy the key state into TRNG's own buffer, then memset the
// game's VetInputKeyboard to zero and clear InputExtGameCommands). Blanking
// the ARRAY is what suppresses everything derived from it afterwards - the
// weapon hotkeys on the digit keys, quicksave, the flare key, ESC opening
// the pause menu, the arrows moving Lara. Our keymap is SDL's const state
// pointer and cannot be memset, so the equivalent is a flag that makes the
// two accessors every consumer goes through (IsKeyPressed/IsActionPressed)
// report a dead keyboard; the snapshot below is taken first, while they are
// still live.
bool ng_keypad_keyboard_stolen = false;

static void KeypadDebugAutoTypeSetFakeKey();

// Stage 1 - called in S_UpdateInput right after the keymap refresh, before
// any consumer reads a key.
void NGKeypadStealKeyboard() {
	// Drop the flag FIRST: it is still raised from the previous frame, and
	// the snapshot below must read live keys. Leaving it up made the pad
	// itself deaf from its second frame on (digits and ESC dead in play,
	// 2026-08-08) - and the headless auto-typer masked it, because it
	// injected digits into the state machine below these accessors (it now
	// injects a fake held key upstream of them instead).
	ng_keypad_keyboard_stolen = false;

	KeypadDebugAutoTypeSetFakeKey();

	if (!keypad.active) {
		keypad_input = NGKeypadInput();
		return;
	}

	// Direction/press through the player's bindings (gamepad included) -
	// TRNG likewise re-cooks its direction bits from the stolen copy through
	// the binding table. ESC/Enter/Backspace/digits are raw keys, the same
	// scancodes the DLL polls out of its copy (0x10377c45 + code).
	keypad_input.up = IsActionPressed(INPUT_ACTION_FORWARD);
	keypad_input.down = IsActionPressed(INPUT_ACTION_BACK);
	keypad_input.left = IsActionPressed(INPUT_ACTION_LEFT);
	keypad_input.right = IsActionPressed(INPUT_ACTION_RIGHT);
	keypad_input.press = IsActionPressed(INPUT_ACTION_INTERACT);
	keypad_input.esc = IsKeyPressed(T4P_KEY_ESCAPE);
	keypad_input.esc_raw = keypad_input.esc;
	keypad_input.enter = IsKeyPressed(T4P_KEY_RETURN);
	keypad_input.backspace = IsKeyPressed(T4P_KEY_BACK);
	keypad_input.digit_scancode = -1;
	for (int32_t code = T4P_KEY_1; code <= T4P_KEY_0; code++) {
		if (IsKeyPressed(code)) {
			keypad_input.digit_scancode = code;
			break;
		}
	}

	ng_keypad_keyboard_stolen = true;
}

// Stage 2 - called on the composed input word after the T4P_DEBUG_INPUT
// injection point: debug-injected bits land after the accessors went dead,
// so hand them to the keypad (headless tests can drive the pad) and return
// a blank word to the game either way.
int32_t NGKeypadFilterCookedInput(int32_t linput_value) {
	if (!ng_keypad_keyboard_stolen)
		return linput_value;

	if (linput_value & IN_FORWARD)
		keypad_input.up = true;
	if (linput_value & IN_BACK)
		keypad_input.down = true;
	if (linput_value & IN_LEFT)
		keypad_input.left = true;
	if (linput_value & IN_RIGHT)
		keypad_input.right = true;
	if (linput_value & IN_ACTION)
		keypad_input.press = true;

	return 0;
}

// The right code was typed: SwitchTrigger returns 1 once, the SWITCH
// floordata trigger under Lara fires, and the keypad closes
// (CheckKeypadSuccess, DLL 0x100ad694 <- tomb4.exe 0x460CE5 patch).
bool NGKeypadConsumeSuccess(int16_t item_number) {
	if (!keypad.active || !keypad.success)
		return false;
	// TRNG omits this item check and honours the success for whichever
	// SwitchTrigger call comes first. The keypad's own switch trigger is the
	// only one Lara can be standing on, so require the match, and shout if a
	// level ever disagrees so the check can be removed.
	if (item_number != keypad.item_number) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Keypad success consumed by switch %d but the keypad is item %d - real TRNG would fire this trigger!",
		      item_number, keypad.item_number);
		return false;
	}
	keypad.success = false;
	KEYPAD_DEBUG_LOG("success consumed by SwitchTrigger (item %d) - the SWITCH floordata trigger fires now", (int32_t)item_number);
	KeypadClose(true);
	return true;
}

// EF_INNER_KEYPAD's counterpart: same match/consume shape as
// NGKeypadConsumeSuccess, but returns the typed value (single-key convention:
// digit 0 means the 10th floor, per the manual) instead of firing
// SwitchTrigger semantics - the level's own script action 28 is what's meant
// to act on it (see NGElevatorRequestKeypadFloor).
bool NGKeypadConsumeElevatorSuccess(int16_t item_number, int32_t *out_value) {
	if (!keypad.active || !keypad.success)
		return false;
	if (item_number != keypad.item_number)
		return false;

	int32_t typed = keypad.value;
	keypad.success = false;
	KEYPAD_DEBUG_LOG("elevator success consumed (item %d, typed %d)", (int32_t)item_number, typed);
	KeypadClose(true);

	if (out_value)
		*out_value = (typed == 0) ? 9 : (typed - 1); // 0-based; digit 0 => 10th floor
	return true;
}

// T4P_DEBUG_KEYPAD_TYPE="3145E" auto-types a code headlessly ('0'-'9' and
// 'E' for confirm), because macOS refuses synthetic keystrokes without the
// Accessibility permission. Stateless: the next character to inject is
// derived from how many digits the keypad has accepted so far, so it
// re-arms across level changes for free.
//
// The injection is a fake HELD KEY consumed by IsKeyPressed() behind the
// stolen-keyboard gate - i.e. the whole real path runs: accessor gate ->
// snapshot in NGKeypadStealKeyboard -> state machine. The first version
// instead poked the snapshot struct directly, which masked the gate bug
// that made the pad deaf to real keys in play (2026-08-08).
static void KeypadDebugAutoTypeSetFakeKey() {
	t4p_debug_fake_key = -1;

	const char* code = T4P_GETENV("T4P_DEBUG_KEYPAD_TYPE");
	if (!code || !keypad.active || keypad.phase != FKP_ATTESA)
		return;

	int32_t digits_accepted = 0;
	const char* next = code;
	while (*next) {
		if (*next >= '0' && *next <= '9') {
			if (digits_accepted == keypad.typed_count)
				break;
			digits_accepted++;
		} else if (digits_accepted == keypad.typed_count) {
			break;
		}
		next++;
	}
	if (!*next)
		return;

	if (*next == 'E' || *next == 'e') {
		t4p_debug_fake_key = T4P_KEY_RETURN;
	} else if (*next >= '0' && *next <= '9') {
		t4p_debug_fake_key = (*next == '0') ? T4P_KEY_0 : T4P_KEY_1 + (*next - '1');
	}
}

// The GT 35/36 events last exactly one GlobalTrigger pass: they can be set
// during the control phase (a success consumed by SwitchTrigger) or during
// NGKeypadUpdate, and NGFrameFinish clears them with this right after the
// pass that saw them.
void NGKeypadClearEvents() {
	ng_keypad_shown_event_item = -1;
	ng_keypad_removed_event_item = -1;
}

// One update per frame. Ordering matters only in that the GlobalTrigger
// pass must run after this in the same frame, so the GT 35/36 events are
// seen the frame they happen (NGFrameFinish does exactly that).
void NGKeypadUpdate() {
	if (!keypad.active)
		return;

	uint32_t since_event = GlobalCounter - keypad.last_event_frame;

	switch (keypad.phase) {
		case FKP_WAIT_ANIMATION: {
			// Interacting starts 28 frames into the 47-frame reach
			// animation; if something knocked Lara out of it, TRNG waits
			// forever, which in practice means "until the walk-away cancel
			// below would have fired" - it cannot, since input is blanked,
			// so mirror the wait but treat a lost animation as a cancel
			// rather than a softlock. (Deviation: the DLL returns -1
			// forever; nothing in-game can interrupt the animation with
			// input stolen, so this only fires if a script warps Lara.)
			int32_t reach_anim = objects[LARA].anim_index + KEYPAD_REACH_ANIM;
			if (lara_item->anim_number != reach_anim && (uint32_t)(GlobalCounter - keypad.opened_frame) < (uint32_t)KEYPAD_REACH_FRAMES) {
				keypad.value = -1;
				KeypadClose(false);
				return;
			}
			if ((uint32_t)(GlobalCounter - keypad.opened_frame) < (uint32_t)KEYPAD_REACH_FRAMES)
				return;
			keypad.phase = FKP_ATTESA;
			KeypadPlaySound();
			keypad.lara_x = lara_item->pos.x_pos;
			keypad.lara_z = lara_item->pos.z_pos;
			ng_keypad_shown_event_item = keypad.item_number;
			KEYPAD_DEBUG_LOG("live (GT_KEYPAD_SHOWED fires this frame)");
			return;
		}

		case FKP_RIMUOVI:
			// Scheduled by the success consumer; the close already ran
			// there. Nothing should reach this, but mirror the DLL's
			// "remove now" meaning if it does.
			KeypadClose(true);
			return;

		case FKP_ATTENDI_FINE_ESCAPE:
			// Hold until ESC is released so the cancel key does not leak
			// into gameplay, then close. value is already -1.
			if (keypad_input.esc_raw)
				return;
			KeypadClose(true);
			return;

		case FKP_WAIT_END_ANIMATION: {
			// Only reachable with a configured exit animation; none is by
			// default. Kept for completeness: wait for it, then verdict.
			if (KEYPAD_EXIT_ANIM >= 0 &&
			    lara_item->anim_number == objects[LARA].anim_index + KEYPAD_EXIT_ANIM)
				return;
			if (keypad.value == keypad.code_spec || KeypadIsSingleKey()) {
				keypad.success = true;
				ng_last_keypad_value = keypad.value;
				return; // stays active until SwitchTrigger consumes it
			}
			KeypadClose(true);
			return;
		}

		case FKP_ANIMAZIONE_TASTO: {
			// Button press-depress: depth 0 -> 10 -> 0 at +-2/frame, driven
			// into the mesh tree every frame.
			keypad.press_depth += keypad.press_step;
			if (keypad.press_depth == 10)
				keypad.press_step = -2;
			KeypadSetMeshY(keypad.selected_key, keypad.press_depth + 10);
			KeypadSetMeshY(keypad.selected_key + 12, keypad.press_depth);
			if (keypad.press_depth != 0)
				return;
			keypad.phase = FKP_ATTESA;

			// The press finished: E (or any digit in single-key mode)
			// renders the verdict.
			if ((keypad.selected_key == 11 || KeypadIsSingleKey()) && keypad.typed_count > 0) {
				KeypadComposeValue();
				KEYPAD_DEBUG_LOG("verdict: typed %d against code %d%s", keypad.value, keypad.code_spec,
				                 (keypad.value == keypad.code_spec || KeypadIsSingleKey()) ? " - MATCH" : " - wrong");
				if (KEYPAD_EXIT_ANIM >= 0) {
					keypad.phase = FKP_WAIT_END_ANIMATION;
					NGSetItemAnimation(lara.item_number, KEYPAD_EXIT_ANIM, true, false, false, true);
					return;
				}
				if (keypad.value == keypad.code_spec || KeypadIsSingleKey()) {
					keypad.success = true;
					ng_last_keypad_value = keypad.value;
					return; // stays active until SwitchTrigger consumes it
				}
				// Wrong code: the pad closes and the value is remembered -
				// levels deliberately read the "wrong" numbers via
				// condition 19.
				KeypadClose(true);
			}
			return;
		}

		case FKP_ATTESA:
			break;

		default:
			return;
	}

	// ---- FKP_ATTESA: the input phase ----

	// Walking away cancels. Input is blanked while the pad is up, so this
	// only fires when something else moves Lara (a script, a collision).
	if (lara_item->pos.x_pos != keypad.lara_x || lara_item->pos.z_pos != keypad.lara_z) {
		keypad.value = -1;
		KeypadClose(true);
		return;
	}

	int32_t row = keypad.selected_key / 3;
	int32_t col = keypad.selected_key % 3;
	bool moved = false;
	bool pressed_event = false;
	bool press = keypad_input.press;

	// Navigation, 10-frame repeat (DLL 0x100ad211..).
	if (keypad_input.up && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		if (row > 0) row--;
		moved = true;
	}
	if (keypad_input.down && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		if (row < 3) row++;
		moved = true;
	}
	if (keypad_input.left && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		if (col > 0) col--;
		moved = true;
	}
	if (keypad_input.right && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		if (col < 2) col++;
		moved = true;
	}

	// A keyboard digit jumps the selection to its key and presses it
	// (scancodes 2..0xb = '1'..'0', same indices the DLL polls).
	if (keypad_input.digit_scancode >= 0 && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		if (keypad_input.digit_scancode == T4P_KEY_0) {
			row = 3;
			col = 1;
		} else {
			int32_t key = keypad_input.digit_scancode - T4P_KEY_1;
			row = key / 3;
			col = key % 3;
		}
		press = true;
		moved = true;
	}

	if (moved)
		keypad.last_event_frame = GlobalCounter;

	keypad.selected_key = row * 3 + col;

	// Backspace, or Action on "C": delete one digit (DLL 0x100ad351..).
	if (since_event >= (uint32_t)KEYPAD_REPEAT_DELAY &&
	    (keypad_input.backspace || (press && keypad.selected_key == 9))) {
		keypad.selected_key = 9;
		if (keypad.typed_count > 0)
			keypad.typed_count--;
		keypad.last_event_frame = GlobalCounter;
		pressed_event = true;
	}

	// Enter, or Action on "E": compose the value; the verdict comes when
	// the button animation finishes. In single-key mode with nothing typed
	// yet, Enter presses the selected digit key instead (DLL 0x100ad1d2).
	if (!pressed_event && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY &&
	    (keypad_input.enter || (press && keypad.selected_key == 11))) {
		if (keypad_input.enter && KeypadIsSingleKey() && keypad.typed_count == 0) {
			press = true;
		} else {
			keypad.selected_key = 11;
			KeypadComposeValue();
			keypad.last_event_frame = GlobalCounter;
			pressed_event = true;
		}
	}

	// Action on a digit key: append if it fits (DLL 0x100ad4df..).
	if (!pressed_event && press && since_event >= (uint32_t)KEYPAD_REPEAT_DELAY) {
		int32_t digit = -1;
		if (keypad.selected_key < 9)
			digit = keypad.selected_key + 1;
		else if (keypad.selected_key == 10)
			digit = 0;

		if (digit >= 0) {
			int32_t max_digits = 4;
			bool reject = false;
			if (KeypadIsSingleKey()) {
				max_digits = 1;
				int32_t max_digit = keypad.code_spec - 10000;
				if (digit > max_digit)
					reject = true;
				else if (digit == 0 && max_digit < 10)
					reject = true;
			}
			if (!reject && keypad.typed_count < max_digits) {
				keypad.typed[keypad.typed_count++] = digit;
				keypad.last_event_frame = GlobalCounter;
				pressed_event = true;
			}
		}
	}

	// Refresh the selection highlight every frame like the DLL does:
	// restore the previous key's rest pose, pull the selected button out
	// (Y=0) and raise its highlight partner (Y=10).
	if (keypad.prev_key != keypad.selected_key)
		KeypadRestoreKeyMeshes(keypad.prev_key);
	KeypadSetMeshY(keypad.selected_key, 0);
	KeypadSetMeshY(keypad.selected_key + 12, 10);
	keypad.prev_key = keypad.selected_key;

	// ESC cancels; the close waits for the key release.
	if (keypad_input.esc) {
		keypad.phase = FKP_ATTENDI_FINE_ESCAPE;
		keypad.value = -1;
		return;
	}

	if (pressed_event) {
		keypad.press_depth = 0;
		keypad.press_step = 2;
		keypad.phase = FKP_ANIMAZIONE_TASTO;
		KeypadPlaySound();
		KEYPAD_DEBUG_LOG("pressed key %d (typed %d digit%s so far)", keypad.selected_key,
		                 keypad.typed_count, keypad.typed_count == 1 ? "" : "s");
	}
}

// The DGX-adjustable keypad layout, in TRNG's screen units of 1/16384 of
// the screen size (transform at DLL 0x10075715: pixels = v * size / 16384).
// These are the per-level defaults the DLL installs at 0x100b3b9e - they
// are also, verbatim, the 640x480 "ADJUSTMENT DATA" sample printed in the
// manual, which settles that the sample was the default table. OrgY > 16384
// puts the draw ORIGIN below the bottom edge; the panel mesh extends upward
// from it. T4P_DEBUG_KEYPAD_LAYOUT="orgx,orgy,dist,xrot,yrot" overrides all
// five for visual tuning without a rebuild.
static const int32_t KEYPAD_ORG_X = 11056;
static const int32_t KEYPAD_ORG_Y = 17685;
static const int32_t KEYPAD_TEXT_Y = 2304;
// The DLL stores 560 in its pickup-record size field, but through OUR
// pickup projection that renders the panel too small to read (~5% of the
// screen). 230 was matched by eye against a captured frame - the pad comes
// out ~25% of the screen height, buttons legible. If a side-by-side with
// the real engine says otherwise, tune it live with the env override.
static const int32_t KEYPAD_DRAW_DISTANCE = 230;  // DLL field +4 holds 560
static const int32_t KEYPAD_DRAW_YROT = 4560;     // +8; ~25 degrees

// The zoomed 2D copy of the panel, drawn through the pickup pipeline
// exactly like the DLL does (0x100c0871 stuffs the slot into the exe's
// pickup-display record and calls the stock drawer). Runs from the same
// render stage as the pickup display; the shared mesh tree means the
// button/highlight animation shows here too.
void NGKeypadDrawOverlay() {
	if (!keypad.active)
		return;
	if (keypad.phase == FKP_WAIT_ANIMATION || keypad.phase == FKP_WAIT_END_ANIMATION)
		return;

	int32_t org_x = KEYPAD_ORG_X, org_y = KEYPAD_ORG_Y;
	int32_t dist = KEYPAD_DRAW_DISTANCE;
	int32_t xrot = 0, yrot = KEYPAD_DRAW_YROT;
	if (const char* layout = T4P_GETENV("T4P_DEBUG_KEYPAD_LAYOUT"))
		sscanf(layout, "%d,%d,%d,%d,%d", &org_x, &org_y, &dist, &xrot, &yrot);

	DrawSlotObject2D(keypad.slot, 0xffffffff,
	                 org_x * phd_winwidth / 16384,
	                 org_y * phd_winheight / 16384,
	                 dist, (int16_t)xrot, (int16_t)yrot, 0);
}

void NGKeypadDraw() {
	if (!keypad.active)
		return;
	if (keypad.phase == FKP_WAIT_ANIMATION || keypad.phase == FKP_WAIT_END_ANIMATION)
		return;

	// The typed digits only, at TRNG's own text position: x = OrgX - 0x230
	// (code mode) or OrgX - 0x60 (single-key), y = TextY, both in layout units.
	// Untyped positions show as '-', exactly like the original ("----"). The
	// currently-selected key is shown by the highlight on the on-screen panel
	// itself, so no textual "[ key ]" suffix is appended (that was a T4Plus
	// navigation aid the original does not have, and it cluttered the display).
	char code_text[8];
	int32_t shown_digits = KeypadIsSingleKey() ? 1 : 4;
	for (int32_t i = 0; i < shown_digits; i++)
		code_text[i] = (i < keypad.typed_count) ? (char)('0' + keypad.typed[i]) : '-';
	code_text[shown_digits] = '\0';

	int32_t text_x = (KEYPAD_ORG_X - (KeypadIsSingleKey() ? 0x60 : 0x230)) * phd_winwidth / 16384;
	int32_t text_y = KEYPAD_TEXT_Y * phd_winheight / 16384;
	PrintString(text_x, text_y, 0, code_text, 0);
}

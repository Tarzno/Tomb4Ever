#include "../../tomb4/pch.h"
#include "trng_input_box.h"

#include <algorithm>
#include <atomic>
#include <ctype.h>
#include <string>
#include <vector>

#include <SDL.h>

#include "../control.h"
#include "../gameflow.h"
#include "../sound.h"
#include "../text.h"
#include "../../specific/function_table.h"
#include "../../specific/3dmath.h"
#include "../../specific/input.h"
#include "../../specific/gamemain.h"
#include "../../specific/trng_background.h"
#include "../../specific/trng_ttf_font.h"
#include "trng.h"
#include "trng_arithmetic.h"
#include "trng_default_font.h"
#include "trng_diary.h"
#include "trng_extra_state.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"

// See trng_input_box.h for the sources. The names in capitals are the SDK's.

namespace {

enum InputBoxFlags {
	RIB_ONLY_DIGITS = 0x0001,
	RIB_ONLY_LETTERS = 0x0002,
	RIB_HIDE_CARET = 0x0004,
	RIB_BLINK_CARET = 0x0008,
	RIB_SOUND_ON_KEY = 0x0010,
	RIB_PRINT_ONLY = 0x0020,            // shows LastInputText; Escape alone ends it
	RIB_ALIGN_CENTER = 0x0040,
	RIB_ONLY_CAPS = 0x0080,
	RIB_PRINT_BIG_TEXT = 0x0100,        // BigText in the PARAM_RECT of the extra parameter
	RIB_INPUT_BELOW_BIG_TEXT = 0x0200,
	RIB_ADD_SCANCODE_LIST = 0x0400,     // no routine of TRNG tests it: string 666 counts whenever there is one
	RIB_SHORTCUT_KEY = 0x0800,          // the first character ends the box as Enter does
	RIB_HIDE_TEXT = 0x1000,
};

struct InputBoxRecord {
	int32_t level;
	int16_t id;
	int16_t image;
	int16_t font;
	uint16_t max_chars;
	int16_t sound;
	uint16_t flags;
	uint16_t extra;
};

struct ScreenRectRecord : NGScreenRect {
	int32_t level;
	int16_t id;
};

// One entry of string 666: a character and up to three keys held together for it.
struct ExtraKey {
	uint8_t character;
	uint8_t dik[3];
	int32_t count;
};

// The typing, apart from what draws it and what reads the keys.
struct Typing {
	uint16_t flags = 0;
	int32_t max_chars = 0;
	char text[REGULAR_TEXT_BUFFER_SIZE + 1] = "";   // the caret has a place of its own
	int32_t length = 0;
	int32_t result = 0;      // 1 Enter, -1 Escape
	int32_t sounds = 0;      // key sounds this frame
	std::vector<uint8_t> used_keys;   // this frame's, by an entry of string 666
	std::vector<ExtraKey> extra_keys;
};

struct OpenBox {
	InputBoxRecord record;
	Typing typing;
	std::string big_text;
	uint32_t big_color = 0;
	ScreenRectRecord big_rect;
	bool has_big_text = false;
};

std::vector<InputBoxRecord> box_records;
std::vector<ScreenRectRecord> rect_records;
InputBoxRecord pending_record;       // TRNG's pInputBoxNow
bool pending = false;
OpenBox box;
std::atomic<bool> box_open(false);   // the event loop asks from its own thread

bool BoxTrace() {
	static int32_t on = -1;
	if (on < 0)
		on = T4P_GETENV("T4P_DEBUG_INPUT_BOX") ? 1 : 0;
	return on != 0;
}

// The letter printed on a key; a keyboard without Latin letters gives the American one.
char LetterOfKey(const TypedKey &key) {
	if (key.keycode >= 'a' && key.keycode <= 'z')
		return (char)key.keycode;
	if (key.scancode >= SDL_SCANCODE_A && key.scancode <= SDL_SCANCODE_Z && key.keycode > 0x7f)
		return (char)('a' + (key.scancode - SDL_SCANCODE_A));
	return 0;
}

char DigitOfKey(const TypedKey &key) {
	if (key.scancode >= SDL_SCANCODE_1 && key.scancode <= SDL_SCANCODE_9)
		return (char)('1' + (key.scancode - SDL_SCANCODE_1));
	if (key.scancode >= SDL_SCANCODE_KP_1 && key.scancode <= SDL_SCANCODE_KP_9)
		return (char)('1' + (key.scancode - SDL_SCANCODE_KP_1));
	if (key.scancode == SDL_SCANCODE_0 || key.scancode == SDL_SCANCODE_KP_0)
		return '0';
	return 0;
}

bool IsModifier(int32_t dik) {
	return dik == T4P_KEY_LSHIFT || dik == T4P_KEY_RSHIFT || dik == T4P_KEY_LCONTROL || dik == T4P_KEY_LALT;
}

// String 666: does `key` complete an entry? Shift, Ctrl and Alt must be down exactly as the
// entry asks; TRNG takes the left Ctrl and Alt alone (codes 0x1D and 0x38), and either Shift for
// both of its codes. The character comes with the entry's other key, not with a modifier pressed
// after it. Two such keys of one entry that go down in the same frame give it once.
template <typename Held>
char ExtraCharacter(Typing &t, const TypedKey &key, Held held) {
	const int32_t key_dik = convert_sdl_scancode_to_tomb_keycode(key.scancode);
	const bool shift = held(T4P_KEY_LSHIFT) || held(T4P_KEY_RSHIFT) || held(T4P_KEY_CAPS_LOCK);
	for (const ExtraKey &extra : t.extra_keys) {
		bool wants_shift = false, wants_ctrl = false, wants_alt = false, only_modifiers = true, has_key = false, down = true;
		for (int32_t i = 0; i < extra.count; i++) {
			const int32_t dik = extra.dik[i];
			const bool any_shift = dik == T4P_KEY_LSHIFT || dik == T4P_KEY_RSHIFT;
			wants_shift = wants_shift || any_shift;
			wants_ctrl = wants_ctrl || dik == T4P_KEY_LCONTROL;
			wants_alt = wants_alt || dik == T4P_KEY_LALT;
			only_modifiers = only_modifiers && IsModifier(dik);
			has_key = has_key || dik == key_dik || (any_shift && (key_dik == T4P_KEY_LSHIFT || key_dik == T4P_KEY_RSHIFT));
			down = down && (any_shift || dik == key_dik || held(dik));
		}
		if (!down || !has_key || (IsModifier(key_dik) && !only_modifiers) || wants_shift != shift)
			continue;
		if ((!wants_ctrl && held(T4P_KEY_LCONTROL)) || (!wants_alt && held(T4P_KEY_LALT)))
			continue;
		t.used_keys.assign(extra.dik, extra.dik + extra.count);
		if (wants_shift)
			t.used_keys.insert(t.used_keys.end(), { T4P_KEY_LSHIFT, T4P_KEY_RSHIFT });
		return (char)extra.character;
	}
	return 0;
}

template <typename Held>
void TypeKey(Typing &t, const TypedKey &key, Held held) {
	const bool sound = (t.flags & RIB_SOUND_ON_KEY) != 0;
	if (key.scancode == SDL_SCANCODE_ESCAPE || key.scancode == SDL_SCANCODE_RETURN || key.scancode == SDL_SCANCODE_KP_ENTER) {
		t.result = key.scancode == SDL_SCANCODE_ESCAPE ? -1 : 1;
		t.sounds += sound;
		return;
	}
	if (key.scancode == SDL_SCANCODE_BACKSPACE) {
		if (t.length > 0)
			t.text[--t.length] = 0;
		t.sounds += sound;
		return;
	}

	const uint8_t dik = (uint8_t)convert_sdl_scancode_to_tomb_keycode(key.scancode);
	if (std::find(t.used_keys.begin(), t.used_keys.end(), dik) != t.used_keys.end())
		return;

	char c = ExtraCharacter(t, key, held);
	if (!c && key.scancode == SDL_SCANCODE_SPACE)
		c = ' ';
	if (!c && !(t.flags & RIB_ONLY_DIGITS)) {
		c = LetterOfKey(key);
		if (c && ((t.flags & RIB_ONLY_CAPS) || key.shift || key.caps_lock))
			c = (char)(c & ~0x20);
	}
	if (!c && !(t.flags & RIB_ONLY_LETTERS))
		c = DigitOfKey(key);
	if (!c || t.length >= t.max_chars)
		return;
	t.text[t.length++] = c;
	t.text[t.length] = 0;
	t.sounds += sound;
}

bool CaretShown(uint16_t flags, uint32_t frame) {
	return !(flags & RIB_HIDE_CARET) && (!(flags & RIB_BLINK_CARET) || (frame & 0x1f) > 0x0f);
}

// The C runtime's sscanf("%d") of the DLL's day: a number too large for 32 bits wraps.
int32_t NumberOfText(const char *text) {
	while (*text && isspace((uint8_t)*text))
		text++;
	const bool negative = *text == '-';
	if (*text == '-' || *text == '+')
		text++;
	uint32_t value = 0;
	while (*text >= '0' && *text <= '9')
		value = value * 10 + (uint32_t)(*text++ - '0');
	return (int32_t)(negative ? 0u - value : value);
}

void SetLastInputText(const char *text) {
	strncpy((char *)ng_last_text_input, text, REGULAR_TEXT_BUFFER_SIZE - 1);
	ng_last_text_input[REGULAR_TEXT_BUFFER_SIZE - 1] = 0;
}

// What the box leaves behind: 0x1004b196 (Escape) and 0x1004b1d6 (Enter). While it is open the
// number is 0, or the text empty.
void StoreResult(const Typing &t) {
	const bool digits = (t.flags & RIB_ONLY_DIGITS) != 0;
	if (digits)
		ng_last_input_number = 0;
	else
		ng_last_text_input[0] = 0;
	if (t.result == -1 && digits)
		ng_last_input_number = -1;
	if (t.result == 1) {
		SetLastInputText(t.text);
		if (digits)
			ng_last_input_number = t.length ? NumberOfText(t.text) : -1;
	}
}

// Extra NG string 666: "41 1E, C4 2A 28" - the character's code, then the DirectInput codes of
// its keys, in hexadecimal. Any mistake and TRNG takes none of it.
void ReadExtraKeys(const char *text, std::vector<ExtraKey> *out) {
	out->clear();
	if (!text)
		return;
	char pair[3] = "";
	int32_t digits = 0;
	bool first = true;
	for (const char *p = text; *p; p++) {
		if (*p == ' ')
			continue;
		if (*p == ',') {
			if (digits)
				break;
			first = true;
			continue;
		}
		pair[digits++] = *p;
		if (digits < 2)
			continue;
		digits = 0;
		char *end = NULL;
		const uint8_t value = (uint8_t)strtol(pair, &end, 16);
		if (end == pair) {   // its sscanf("%X") is content with one digit
			NGLog(NG_LOG_TYPE_ERROR, "InputBox: string 666 - \"%s\" is not a hexadecimal byte; its keys are not used", pair);
			out->clear();
			return;
		}
		if (first) {
			if (out->size() >= NG_MAX_EXTRA_KEYS) {
				NGLog(NG_LOG_TYPE_ERROR, "InputBox: string 666 has more than %d characters - the rest is dropped", NG_MAX_EXTRA_KEYS);
				return;
			}
			out->push_back({ value, { 0, 0, 0 }, 0 });
			first = false;
		} else if (out->back().count >= 3) {
			NGLog(NG_LOG_TYPE_ERROR, "InputBox: string 666 - more than three keys for character %d; its keys are not used", (int32_t)out->size());
			out->clear();
			return;
		} else {
			out->back().dik[out->back().count++] = value;
		}
	}
	if (digits) {
		NGLog(NG_LOG_TYPE_ERROR, "InputBox: string 666 - an odd number of hexadecimal digits; its keys are not used");
		out->clear();
	}
}

template <typename T>
int32_t CountOfLevel(const std::vector<T> &records, int32_t level) {
	int32_t count = 0;
	for (const T &r : records)
		count += r.level == level;
	return count;
}

// The last record of an id wins, as in TRNG's id table.
template <typename T>
const T *FindRecord(const std::vector<T> &records, int32_t id) {
	for (int32_t i = (int32_t)records.size() - 1; i >= 0; i--) {
		if (records[i].level == (int32_t)gfCurrentLevel && records[i].id == id)
			return &records[i];
	}
	return nullptr;
}

const NG_WINDOWS_FONT *BoxFont(int16_t id) {
	if (id < 0 || id >= MAX_NG_WINDOWS_FONTS || !current_windows_fonts[id].size_font)
		return nullptr;
	return &current_windows_fonts[id];
}

// Arms the next measure or print with the font's face and style. TRNG prints both texts with
// plain DrawText calls: no shadow, and the font's own alignment is not asked.
void ArmFont(const NG_WINDOWS_FONT *font) {
	const char *face = font->window_font_name != 0xffff ? NGGetString((int16_t)font->window_font_name) : NULL;
	const uint16_t wff = font->windows_font_flags;
	NGNoteUprightTurnedFont(font, "the input box");
	NGSetTrueTypeStyle(NGWindowsFontBold(wff), (wff & NG_WFF_ITALIC) != 0, false, false, 0.0F);
	NGSetTrueTypeWindowsFontFace(face, wff);
}

void PrintLine(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, int32_t w, int32_t size, uint32_t rgb, const char *raw_text, bool center) {
	if (!*raw_text)
		return;
	const std::string shown = NGWindowsFontRecordText(font, raw_text);
	const char *text = shown.c_str();
	const int32_t at = center ? x + w / 2 : x;
	const uint16_t ff = center ? FF_CENTER : 0;
	ArmFont(font);
	if (!NGPrintTrueTypeString(at, y, rgb, size, text, ff))
		PrintString(at, y, 6, text, ff);
}

}   // namespace

void NGResetInputBoxParams() {
	box_records.clear();
	rect_records.clear();
	pending = false;
}

bool NGRegisterInputBoxParam(int32_t level, const uint16_t *words, uint32_t word_count) {
	if (word_count < 6) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_INPUT_BOX: the record has %u words, 7 needed - dropped (level %d)", word_count, level);
		return false;
	}
	if (CountOfLevel(box_records, level) >= NG_MAX_INPUT_BOXES) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_INPUT_BOX: more than %d in one level section, id %u dropped (level %d)",
		      NG_MAX_INPUT_BOXES, words[0], level);
		return false;
	}
	InputBoxRecord r;
	r.level = level;
	r.id = (int16_t)words[0];
	if (r.id < 0 || r.id >= NG_MAX_INPUT_BOXES * 10) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_INPUT_BOX: id %u is out of range (0-%d) - dropped (level %d)",
		      words[0], NG_MAX_INPUT_BOXES * 10 - 1, level);
		return false;
	}
	r.image = (int16_t)words[1];
	r.font = (int16_t)words[2];
	r.max_chars = words[3] == 0xffff ? 10 : words[3];
	r.sound = words[4] == 0xffff ? 109 : (int16_t)words[4];
	r.flags = words[5] == 0xffff ? (RIB_BLINK_CARET | RIB_SOUND_ON_KEY | RIB_ONLY_CAPS) : words[5];
	r.extra = word_count > 6 ? words[6] : 0xffff;
	box_records.push_back(r);
	if (BoxTrace()) {
		fprintf(stderr, "INPUT_BOX: level %d record %d: image %d font %d characters %u sound %d flags %#x extra %u\n",
		        level, (int32_t)r.id, (int32_t)r.image, (int32_t)r.font, r.max_chars, (int32_t)r.sound, r.flags, r.extra);
		fflush(stderr);
	}
	return true;
}

bool NGRegisterRectParam(int32_t level, const uint16_t *words, uint32_t word_count) {
	if (word_count < 7) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_RECT: the record has %u words, 7 needed - dropped (level %d)", word_count, level);
		return false;
	}
	if (CountOfLevel(rect_records, level) >= NG_MAX_SCREEN_RECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_RECT: more than %d in one level section, id %u dropped (level %d)",
		      NG_MAX_SCREEN_RECTS, words[0], level);
		return false;
	}
	ScreenRectRecord r;
	r.level = level;
	r.id = (int16_t)words[0];
	if (r.id < 0 || r.id >= NG_MAX_SCREEN_RECTS * 10) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_RECT: id %u is out of range (0-%d) - dropped (level %d)",
		      words[0], NG_MAX_SCREEN_RECTS * 10 - 1, level);
		return false;
	}
	r.x = (int16_t)words[1];
	r.y = (int16_t)words[2];
	r.w = words[3];
	r.h = words[4];
	r.text_color = (int16_t)words[5];
	r.back_color = (int16_t)words[6];
	rect_records.push_back(r);
	return true;
}

const NGScreenRect *NGFindScreenRect(int32_t id) {
	return FindRecord(rect_records, id);
}

// 0x100a83b9 and 0x1009d21e.
void NGPerformInputBox(uint16_t id) {
	const InputBoxRecord *record = FindRecord(box_records, id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 409: no Parameters=PARAM_INPUT_BOX record with id %u", id);
		return;
	}
	const NG_IMAGE_COMMAND *image = record->image >= 0 ? NGGetImageCommand(record->image) : nullptr;
	if (!image) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 409: InputBox %u names Image= %d, which this level does not have", id, (int32_t)record->image);
		return;
	}
	pending_record = *record;
	pending = true;
	if (image->flags & IF_EFFECT_CROSS_FADE)
		NGCrossFadeImageStart(record->image, NG_CROSS_FADE_INPUT_BOX);
	else
		NGShowInputBoxImage(record->image);
}

bool NGInputBoxOpen() {
	// A cross fade out of a savegame: TRNG saves the fade and not which box it opens.
	if (!pending) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 409: the InputBox this fade belongs to is not known - not opened");
		return false;
	}
	pending = false;
	box = OpenBox();
	box.record = pending_record;
	const InputBoxRecord &r = box.record;
	if (!BoxFont(r.font)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 409: InputBox %d names WindowsFont= %d, which this level does not have", (int32_t)r.id, (int32_t)r.font);
		return false;
	}

	Typing &t = box.typing;
	t.flags = r.flags;
	// TRNG has room for 99 characters here and for 79 in LastInputText, and tests neither.
	t.max_chars = r.max_chars < REGULAR_TEXT_BUFFER_SIZE ? r.max_chars : REGULAR_TEXT_BUFFER_SIZE - 1;
	if (t.flags & RIB_PRINT_ONLY) {
		strncpy(t.text, (const char *)ng_last_text_input, REGULAR_TEXT_BUFFER_SIZE - 1);
		t.length = (int32_t)strlen(t.text);
	}

	if (t.flags & RIB_PRINT_BIG_TEXT) {
		const ScreenRectRecord *rect = FindRecord(rect_records, r.extra);
		if (!rect) {
			NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 409: InputBox %d names Parameters=PARAM_RECT %u, which this level does not have", (int32_t)r.id, r.extra);
		} else {
			box.has_big_text = true;
			box.big_rect = *rect;
			const int32_t color = rect->text_color;
			if (color >= 0 && color < MAX_NG_COLOR_RGB && current_color_rgbs[color].defined) {
				const NG_COLOR_RGB &c = current_color_rgbs[color];
				box.big_color = ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b;
			} else {
				// 0x1006c3e9's default: black
				NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_RECT %d names ColorRGB= %d, which this level does not have - black, as TRNG", (int32_t)rect->id, color);
			}
			// The variables in the text are read once, before the typing empties LastInputText.
			const char *text = NGSubstituteVariablePlaceholders((const char *)ng_text_big);
			box.big_text = text ? text : "";
		}
	}
	ReadExtraKeys(NGGetString((int16_t)(666 | 0x8000)), &t.extra_keys);

	if (!(t.flags & RIB_PRINT_ONLY))
		StoreResult(t);
	InputClearTypedKeys();
	box_open = true;
	if (BoxTrace()) {
		fprintf(stderr, "INPUT_BOX: gc=%u box %d opens, %d extra characters, big text \"%s\"\n", (uint32_t)GlobalCounter,
		        (int32_t)r.id, (int32_t)t.extra_keys.size(), box.big_text.c_str());
		fflush(stderr);
	}
	return true;
}

int32_t NGInputBoxFrame(int32_t x, int32_t y, int32_t w, int32_t h) {
	(void)h;
	Typing &t = box.typing;
	const bool print_only = (t.flags & RIB_PRINT_ONLY) != 0;
	const NG_WINDOWS_FONT *font = BoxFont(box.record.font);
	const bool center = (t.flags & RIB_ALIGN_CENTER) != 0;

	t.sounds = 0;
	t.used_keys.clear();
	TypedKey key;
	while (t.result == 0 && InputTakeTypedKey(&key)) {
		if (print_only)
			t.result = key.scancode == SDL_SCANCODE_ESCAPE ? -1 : 0;
		else
			TypeKey(t, key, InputRawKeyDown);
		if (BoxTrace()) {
			fprintf(stderr, "INPUT_BOX: frame %d key scancode %d keycode %d%s%s -> \"%s\" result %d\n", GnFrameCounter, key.scancode, key.keycode,
			        key.shift ? " shift" : "", key.caps_lock ? " caps lock" : "", t.text, t.result);
			fflush(stderr);
		}
	}
	if (t.sounds && box.record.sound >= 0 && box.record.sound < sample_lut_size)
		SoundEffect(box.record.sound, NULL, SFX_DEFAULT);
	if (t.result == 0 && (t.flags & RIB_SHORTCUT_KEY) && !print_only && t.length)
		t.result = 1;

	// A WindowsFont's size is written for a screen 768 high; TRNG leaves it at that here
	// (0x100233ea with its second argument 1) while the picture fills the window - the port's
	// ruling (log 1212): the texts grow with it, as every other text in such a font.
	int32_t size = (int32_t)((int64_t)font->size_font * phd_winheight / 768);
	if (size < 8)
		size = 8;

	if (box.has_big_text && !box.big_text.empty()) {
		const int32_t bx = box.big_rect.x * phd_winwidth / 1000;
		const int32_t by = box.big_rect.y * phd_winheight / 1000;
		const int32_t bw = (int32_t)box.big_rect.w * phd_winwidth / 1000;
		ArmFont(font);
		const std::vector<std::string> lines = NGWrapWindowsFontText(NGWindowsFontRecordText(font, box.big_text.c_str()).c_str(), bw, size);
		// No DT_EXTERNALLEADING in this DrawText: a line is the font's height, no more.
		int32_t line_y = by;
		for (const std::string &line : lines) {
			PrintLine(font, bx, line_y, bw, size, box.big_color, line.c_str(), center);
			line_y += size;
		}
		if (t.flags & RIB_INPUT_BELOW_BIG_TEXT)
			y = line_y;
	}

	if (print_only) {
		PrintLine(font, x, y, w, size, font->text_rgb, t.text, center);
	} else if (!(t.flags & RIB_HIDE_TEXT)) {
		char shown[sizeof(t.text) + 1];
		snprintf(shown, sizeof(shown), "%s%s", t.text, CaretShown(t.flags, (uint32_t)GnFrameCounter) ? "_" : "");
		PrintLine(font, x, y, w, size, font->text_rgb, shown, center);
	}

	if (t.result && !print_only) {
		StoreResult(t);
		NGLog(NG_LOG_TYPE_PRINT, "InputBox %d: %s - LastInputText \"%s\", LastInputNumber %d", (int32_t)box.record.id,
		      t.result == 1 ? "Enter" : "Escape", (const char *)ng_last_text_input, ng_last_input_number);
	}
	return t.result;
}

void NGInputBoxClose() {
	// 0x1007cf62. The keyboard stays the box's meanwhile.
	while (!MainThread.ended && InputAnyRawKeyDown()) {
		S_UpdateInput();
		SDL_Delay(10);
	}
	box_open = false;
	InputClearTypedKeys();
}

bool NGInputBoxOwnsKeyboard() {
	return box_open;
}

// T4P_DEBUG_INPUT_BOX_TWIN=<file> - tools/dll_twin/inputbox_cmp.sh: types the file's cases and
// writes what each frame gives into <file>.port, for the comparison with the DLL's routine.
//   C <flags> <max chars> <string 666 or -> <LastInputText or -> <LastInputNumber>
//   F <frame counter> <DirectInput codes down, comma separated, or ->
// The keyboard is the American one: TRNG knows no other.
void NGDebugInputBoxTwin() {
	static bool done = false;
	const char *path = T4P_GETENV("T4P_DEBUG_INPUT_BOX_TWIN");
	if (done || !path)
		return;
	done = true;
	FILE *in = fopen(path, "r");
	FILE *out = in ? fopen((std::string(path) + ".port").c_str(), "w") : NULL;
	if (!out) {
		if (in)
			fclose(in);
		return;
	}
	int8_t text_before[REGULAR_TEXT_BUFFER_SIZE];
	memcpy(text_before, ng_last_text_input, sizeof(text_before));
	const int32_t number_before = ng_last_input_number;

	Typing t;
	static bool down[256];
	static char line[4096], a[2048], b[512];
	while (fgets(line, sizeof(line), in)) {
		uint32_t flags = 0, frame = 0;
		int32_t max_chars = 0, number = 0;
		if (sscanf(line, "C %x %d %2047[^|]|%511[^|]|%d", &flags, &max_chars, a, b, &number) == 5) {
			t = Typing();
			t.flags = (uint16_t)flags;
			t.max_chars = max_chars;
			ReadExtraKeys(strcmp(a, "-") ? a : NULL, &t.extra_keys);
			SetLastInputText(strcmp(b, "-") ? b : "");
			ng_last_input_number = number;
			memset(down, 0, sizeof(down));
			if (t.flags & RIB_PRINT_ONLY) {
				strcpy(t.text, (const char *)ng_last_text_input);
				t.length = (int32_t)strlen(t.text);
			} else {
				StoreResult(t);
			}
			fprintf(out, "C\n");
			continue;
		}
		if (sscanf(line, "F %u %2047s", &frame, a) != 2)
			continue;
		bool now[256] = {};
		if (a[0] != '-') {
			for (char *p = strtok(a, ","); p; p = strtok(NULL, ","))
				now[strtol(p, NULL, 16) & 0xff] = true;
		}
		t.sounds = 0;
		t.used_keys.clear();
		const auto held = [&](int32_t dik) { return now[dik & 0xff]; };
		for (int32_t dik = 1; dik < 256 && t.result == 0; dik++) {
			if (!now[dik] || down[dik])
				continue;
			TypedKey key;
			key.scancode = convert_tomb_keycode_to_sdl_scancode(dik);
			key.keycode = key.scancode >= SDL_SCANCODE_A && key.scancode <= SDL_SCANCODE_Z ? 'a' + (key.scancode - SDL_SCANCODE_A) : 0;
			key.shift = now[T4P_KEY_LSHIFT] || now[T4P_KEY_RSHIFT];
			key.caps_lock = false;
			if (t.flags & RIB_PRINT_ONLY)
				t.result = key.scancode == SDL_SCANCODE_ESCAPE ? -1 : 0;
			else
				TypeKey(t, key, held);
		}
		memcpy(down, now, sizeof(down));
		const bool print_only = (t.flags & RIB_PRINT_ONLY) != 0;
		if (t.result == 0 && !print_only && (t.flags & RIB_SHORTCUT_KEY) && t.length)
			t.result = 1;
		if (t.result && !print_only)
			StoreResult(t);
		fprintf(out, "F %d %d ", t.result, t.sounds);
		if (print_only || !(t.flags & RIB_HIDE_TEXT)) {
			for (const char *c = t.text; *c; c++)
				fprintf(out, "%02x", (uint8_t)*c);
			fprintf(out, "%s.", !print_only && CaretShown(t.flags, frame) ? "5f" : "");
		} else {
			fprintf(out, "-");
		}
		fprintf(out, " ");
		for (const int8_t *c = ng_last_text_input; *c; c++)
			fprintf(out, "%02x", (uint8_t)*c);
		fprintf(out, ". %d\n", ng_last_input_number);
	}
	fclose(in);
	fclose(out);
	memcpy(ng_last_text_input, text_before, sizeof(text_before));
	ng_last_input_number = number_before;
	fprintf(stderr, "INPUT_BOX_TWIN: done\n");
	fflush(stderr);
}

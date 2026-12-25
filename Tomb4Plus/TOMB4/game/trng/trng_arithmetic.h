#pragma once

enum NGNumericOperationType {
	NG_SET = 0,
	NG_ADD,
	NG_SUBTRACT,
	NG_MULTIPLY,
	NG_DIVIDE,
	NG_BIT_SET,
	NG_BIT_CLEAR,
	NG_INVERT_SIGN,
};

enum NGSavegameMemoryValue {
	NG_TRNG_ITEM_INDEX = 0x00, // (int16_t, index of last item found with testposition or condition)
	NG_TRNG_ANIM_COMMAND_MOVEABLE_INDEX = 0x01, // (int16_t, index of moveable performing last AnimCommand)
	NG_TRNG_SELECTED_ITEM_INDEX = 0x02, // (int16_t, item index for selected item memory)
	NG_LARA_ITEM_INDEX = 0x03, // (int16_t)
	NG_LARA_HANDS_ATTACHED_LARA_STATUS = 0x04, // (int16_t)
	NG_LARA_HANDS_ITEM_IN_THE_HANDS_OF_LARA_CURRENT = 0x05, // (int16_t)
	NG_LARA_HANDS_ITEM_IN_THE_HANDS_OF_LARA_FOLLOWING = 0x06, // (int16_t)
	NG_LARA_CURRENT_WEAPON = 0x07, // (int16_t, does not have to be hands)
	NG_LARA_ENVIRONMENT_WHERE_LARA_IS = 0x08, // (int16_t ground, water, ect.)
	NG_LARA_TEST_CLIMB_SECTOR = 0x09, // (int16_t)
	NG_LARA_AIR_FOR_LARA = 0x0A, // (int16_t)
	NG_LARA_TIME_IN_DEATH = 0x0B, // (int16_t)
	NG_LARA_HANDS_REMAINING_TIME_WITH_LIGHTED_FLARE_IN_THE_HANDS = 0x0C, // (int16_t)
};

extern uint8_t NGNumericOperation8(NGNumericOperationType number_operation, uint8_t variable, uint32_t value);
extern uint16_t NGNumericOperation16(NGNumericOperationType number_operation, uint16_t variable, uint32_t value);
extern uint32_t NGNumericOperation32(NGNumericOperationType number_operation, uint32_t variable, uint32_t value);
extern void NGNumericOperation(NGNumericOperationType number_operation, uint32_t variable, uint32_t value);
extern int32_t NGNumericGetVariable(uint32_t variable);
// An object a script can name by its number: the level's, one made during play, or Lara's weapon model (log 1253).
extern bool NGItemIndexInUse(int32_t index);
extern int32_t NGNumericGetSavegameValue(uint32_t variable);
extern void NGNumericSetSavegameValue(uint32_t variable, int32_t value);
// TRNG variable placeholders in printed strings - see the implementation
// comment in trng_arithmetic.cpp. NGSubstituteVariablePlaceholders returns its
// argument unchanged when the text contains no '#', and otherwise a pointer
// into a small rotating set of static buffers, valid until it has been called
// NG_PLACEHOLDER_BUFFER_COUNT more times. Draw-time use only.
#define NG_PLACEHOLDER_BUFFER_COUNT 4
#define NG_PLACEHOLDER_BUFFER_SIZE 512

extern bool NGNumericVariableIsPrintable(uint32_t variable);
// TRNG's text variables and its timer format (log 1186) - see trng_arithmetic.cpp.
extern int8_t *NGTextVariable(uint16_t code, size_t *capacity);
extern uint16_t NGConvertTextVariableCode(uint16_t code);
extern void NGWriteTextVariable(uint16_t code, const char *text);
extern void NGAppendToBigText(const char *text);
extern const char *NGFormatTimer(int32_t frames);
extern const char *NGSubstituteVariablePlaceholders(const char *text);

// TRNG memory zones, field tables decoded from the DLL - see trng_arithmetic.cpp.
extern int32_t NGGetSelectedItemMemory(uint32_t field);
extern void NGSetSelectedItemMemory(uint32_t field, int32_t value);
// Item-zone field 39, "Flags of Item": the bitfield word at exe offset 0x15ea.
extern uint32_t NGItemFlagsWord(const ITEM_INFO *item);
extern void NGSetItemFlagsWord(ITEM_INFO *item, uint32_t word);
// TRNG Store variables (flipeffects 236/237): id = index | width bits, see the .cpp.
extern int32_t NGStoreVariableGet(uint32_t id);
extern void NGStoreVariableSet(uint32_t id, int32_t value);
// Zone 0x200, the "Code Memory" (24 tomb4.exe globals by field index).
extern int32_t NGGetCodeMemory(uint32_t field);
extern void NGSetCodeMemory(uint32_t field, int32_t value);
// The volumes a trigger set (0 the music's, 1 the sounds'; log 1307): the player's own, which SaveSettings writes; the
// level's, -1 when none; the player has moved the slider; the player's own again.
int32_t NGPlayersVolume(int32_t which);
int32_t NGGetLevelVolume(int32_t which);
void NGPlayerMovedVolume(int32_t which);
void NGGiveBackVolumes();
extern int32_t NGGetSelectedSlotMemory(uint32_t field);
extern void NGSetSelectedSlotMemory(uint32_t field, int32_t value);
// Zone 0x1000, the "Selected Animation" (log 1187): one anims[] record by field.
extern int32_t NGGetSelectedAnimationMemory(uint32_t field);
extern void NGSetSelectedAnimationMemory(uint32_t field, int32_t value);
extern int32_t NGGetInventoryMemory(uint32_t field);
extern void NGSetInventoryMemory(uint32_t field, int32_t value);

// TRNG stores RAW 32-BIT ITEM_INFO POINTERS in a few of its memory-zone fields
// ("Item Memory address of enemy aimed by Lara" is savegame field 0x13) and
// gives scripts flipeffect 351 to turn one back into an item index. This build
// is 64-bit, so a real pointer does not fit in a numeric variable at all.
//
// Every use a level can make of such a value is one of exactly two things: feed
// it to 351, or test it against zero to ask "is there one?". So the value this
// engine hands out is a synthetic 32-bit HANDLE that supports both - non-zero
// for every real item, and round-tripping through NGItemIndexFromHandle. The
// base is deliberately large and the stride deliberately not 1, so a handle
// cannot be mistaken for (or accidentally work as) a bare item index.
#define NG_ITEM_HANDLE_BASE   0x00E00000
#define NG_ITEM_HANDLE_STRIDE 0x400
extern int32_t NGItemHandleFromIndex(int32_t item_index);
extern int32_t NGItemIndexFromHandle(int32_t handle);

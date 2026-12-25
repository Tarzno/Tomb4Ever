#pragma once

#include "../../global/types.h"

// TRNG's speech (log 1211): action 91, "Cutscene. Speech. Apply (E)Speech Parameters for
// <#>Moveable", its script record Parameters=PARAM_ACTOR_SPEECH (17), and flipeffects
// 399 / 400 / 401, the colour and position of the texts Lara, the leading actor and the
// extra actor speak - which nothing but the speech reads. No installed game uses any of it.
//
// Read in Paolone's source (Tomb_NextGeneration.cpp 4960-5900, trng_flipeffects.cpp 7875)
// and in the shipped 1.3.0.7, which is the same routine for routine: the start 0x1003deef,
// the next command 0x1003d426, the frame 0x1003c0d6, the head mesh 0x1003be88 / 0x1003bf43,
// the text's removal 0x1003bfe6, the flipeffects 0x100a7f41 / 0x100a7f75 / 0x100a7fa8.
// Compared with the DLL run in Unicorn (tools/dll_twin/speech_*.py).
//
// A record is a list of commands, one after the other: show a speech mesh on the head, open
// and shut the mouth (syllables), run through meshes, pause, show a text, play a sound or a
// track, perform a TriggerGroup, set the next state or the animation - and for Lara alone
// turn, shake and nod the head. Three actors can speak at once.

#define NG_MAX_SPEECH_RECORDS 100   // per level (TRNG's MAX_SPEECH_PARAM)
#define NG_MAX_SPEECH_COMMANDS 100  // per record (MAX_SPEECH_COMMANDS)
#define NG_MAX_SPEAKERS 3           // MAX_ACTOR_SPEECHING

// The script's record: id, flags, parameter, frame rate, speech slot, head mesh of the actor,
// first speech mesh, number of speech meshes, then the commands.
void NGResetSpeechParams();
bool NGRegisterSpeechParam(int32_t level, const uint16_t *words, uint32_t word_count);

// Action 91: the actor starts (or restarts) the record's speech.
void NGStartSpeech(int16_t item_number, int32_t speech_id);

// Flipeffects 399 (who 0, Lara), 400 (1, the leading actor), 401 (2, the extra actor). They
// count for a speech started afterwards. Every other actor's texts take the current print
// settings (flipeffect 66) of the moment the speech starts.
void NGSetSpeechTextStyle(int32_t who, uint16_t color_cl, uint16_t position_ft);

// One frame of every speech: from the top of the control loop, after the cutscene camera's
// step, as TRNG's cycle has it.
void NGStepSpeech();

// Every speech ends (TRNG's TerminaAllSpeech, 0x1003c075): the demo player's start and end.
void NGEndAllSpeech();

// Level start: nobody speaks. The three text styles are TRNG's one block for the whole
// session: they are kept from level to level and cleared here for a new game and a load
// (whose save brings its own).
void NGResetSpeech(bool new_session);

// Savegame chunk 0x8477, the port's own: TRNG saves nothing of a speech - see
// docs/deliberate-deviations.md. `words` holds NG_SPEECH_SAVE_MAX_WORDS.
#define NG_SPEECH_SAVE_SPEAKER_WORDS 38
#define NG_SPEECH_SAVE_MAX_WORDS (7 + NG_MAX_SPEAKERS * NG_SPEECH_SAVE_SPEAKER_WORDS)
uint32_t NGSpeechWriteSave(uint16_t *words);
void NGSpeechReadSave(const uint16_t *words, uint32_t word_count);

void NGDebugSpeechTwin();   // T4P_DEBUG_SPEECH_TWIN, see the definition

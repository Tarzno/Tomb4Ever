#include "../../tomb4/pch.h"
#include "trng_speech.h"

#include <vector>

#include "../control.h"
#include "../gameflow.h"
#include "../hair.h"
#include "../lara.h"
#include "../objects.h"
#include "../sound.h"
#include "../../specific/audio.h"
#include "../../specific/file.h"
#include "../../specific/function_table.h"
#include "trng.h"
#include "trng_cutscene_camera.h"
#include "trng_demo.h"
#include "trng_flipeffect.h"
#include "trng_triggergroup.h"

// See trng_speech.h for the sources. The names in capitals are the SDK's.

namespace {

enum SpeechCommand {
	SPC_MESH = 0x0000,          // mesh | frames << 6: one speech mesh on the head
	SPC_SYLL = 0x1000,          // syllables | frames a mesh << 6: the mouth opens, shuts, opens ...
	SPC_TEXT = 0x2000,          // Extra NG string, 0 = take the last one away
	SPC_SEQUENCE = 0x3000,      // first mesh | number << 6
	SPC_PAUSE = 0x4000,         // frames (11 bits)
	SPC_LOOK_RIGHT = 0x5000,    // degrees | tenths of a second << 6 (Lara only, as the next five)
	SPC_LOOK_LEFT = 0x6000,
	SPC_LOOK_UP = 0x7000,
	SPC_LOOK_DOWN = 0x8000,
	SPC_HEAD_SHAKE = 0x9000,    // half degrees | speed << 6
	SPC_HEAD_NOD = 0xA000,
	SPC_PLAY_SFX = 0xB000,
	SPC_ANIMATION = 0xC000,
	SPC_PLAY_CD = 0xD000,
	SPC_PERFORM_TG = 0xE000,
	SPC_NEXT_STATEID = 0xF000,

	SPC_MASK_COMMANDS = 0xF000,
	SPC_MASK_FRAMES = 0x0FC0,
	SPC_MASK_MESH = 0x003F,
	SPC_MASK_SINGLE = 0x0FFF,
	SPC_MASK_PAUSE = 0x07FF,
	SPC_DEMO_FRAME = 0x0800,    // SPC_PAUSE: until this frame of the demo, not for so many
};

enum SpeechFlags {
	SPCF_OLD_SPEECH_SLOTS = 1,  // LARA_SPEECH_HEAD1.. - one mesh in each slot, the open mouth first
	SPCF_LOOP = 2,              // again and again for `parameter` frames
	SPCF_FREEZE_HAIR = 4,
};

struct SpeechRecord {
	int32_t level;
	int16_t id;
	uint16_t flags;
	uint16_t parameter;
	int16_t frame_rate;
	uint16_t speech_slot;
	uint16_t head_mesh;
	uint16_t first_mesh;
	uint16_t mesh_count;
	std::vector<uint16_t> commands;
};

// One turning of Lara's head, left - right or up - down.
struct SpeechTurn {
	int32_t now, inc, end;
	int32_t last_command;
	int32_t times;
	int32_t phase;
	uint32_t end_frame;
};

// StrPlaySpeech.
struct Speaker {
	bool active;
	bool is_lara;
	bool absolute;              // `mesh` counts from the record's first mesh, whatever the kind of slot
	int16_t item;
	int32_t record;             // index into speech_records, -1 none
	int32_t last_string;
	uint16_t text_color, text_position;
	int32_t command;
	int32_t frame_rate;
	int32_t mesh, mesh_inc;
	int32_t sequence_left, syllables_left;
	uint32_t end_command;
	SpeechTurn h, v;
	uint32_t end_loop;
	uint32_t last_performed;
	int32_t shown_mesh;         // the meshes[] entry on the head, -1 none yet (savegame only)
	uint32_t started;           // counts the starts: a TriggerGroup of the speech can start it anew
};

struct SpeechTextStyle {
	uint16_t color, position;
};

std::vector<SpeechRecord> speech_records;
Speaker speakers[NG_MAX_SPEAKERS];
SpeechTextStyle text_styles[3];   // Lara, leading, extra; 0 / 0 until set, as TRNG's
uint32_t speech_clock = 0;        // the game's frames, TRNG's FrameCounter - as the cutscene camera's clock
int32_t demo_frame = 0;           // the demo's frame at the speeches' last step (log 1236)
uint32_t speech_starts = 0;
bool dry_run = false;             // the twin test: name the effects, do not carry them out

bool SpeechTrace() {
	return dry_run || T4P_GETENV("T4P_DEBUG_SPEECH") != nullptr;
}

// T4P_DEBUG_SPEECH_STOCK=1: the three errors of the original the port corrects
// (docs/deliberate-deviations.md), as they are there.
bool SpeechStock() {
	return dry_run || T4P_GETENV("T4P_DEBUG_SPEECH_STOCK") != nullptr;
}

// The record of the current level with this id: the last one, as TRNG's id table has it.
int32_t FindRecord(int32_t id) {
	for (int32_t i = (int32_t)speech_records.size() - 1; i >= 0; i--) {
		if (speech_records[i].level == (int32_t)gfCurrentLevel && speech_records[i].id == id)
			return i;
	}
	return -1;
}

int32_t LevelRecordCount() {
	int32_t count = 0;
	for (const SpeechRecord &r : speech_records)
		count += r.level == (int32_t)gfCurrentLevel;
	return count;
}

// A command past the list's end is 0 - TRNG reads on in its record, which is 0 there as
// long as no longer record stood in its place: a look, shake or nod sets the NEXT command
// up at once, also when it is the last.
uint16_t Command(const Speaker &s) {
	const SpeechRecord &r = speech_records[s.record];
	return s.command >= 0 && s.command < (int32_t)r.commands.size() ? r.commands[s.command] : 0;
}

// 0x1003be88. `mesh` 0 is the shut mouth. The old slots hold one face each, the shut mouth
// in the last, so there a relative number counts back, a whole slot's meshes a step - from
// one slot into the next, which is meant.
uint16_t MeshEntry(const Speaker &s, int32_t mesh) {
	const SpeechRecord &r = speech_records[s.record];
	const uint16_t first = (uint16_t)(objects[r.speech_slot].mesh_index + r.first_mesh * 2);
	if (!(r.flags & SPCF_OLD_SPEECH_SLOTS) || s.absolute)
		return (uint16_t)(first + mesh * 2);
	uint16_t i = (uint16_t)(mesh < (int32_t)r.mesh_count ? r.mesh_count - mesh - 1 : mesh);
	i = (uint16_t)(i * objects[r.speech_slot].nmeshes);
	return (uint16_t)(first + i * 2);
}

void ShowMeshEntry(Speaker &s, int32_t entry) {
	const SpeechRecord &r = speech_records[s.record];
	// TRNG reads whatever stands there; a slot the level lacks would put Lara's hips on
	// the neck. The head stays as it is. (The table holds every mesh twice, file.cpp.)
	if (r.speech_slot >= NUMBER_OBJECTS || !objects[r.speech_slot].loaded || entry < 0 || entry >= num_meshes * 2)
		return;
	s.shown_mesh = entry;
	if (dry_run)
		return;
	if (s.is_lara) {
		lara.mesh_ptrs[LM_HEAD] = meshes[entry];
		return;
	}
	const int32_t object = items[s.item].object_number;
	if (r.head_mesh < objects[object].nmeshes)
		meshes[objects[object].mesh_index + r.head_mesh * 2] = meshes[entry];
}

// 0x1003bf43. An actor's head is its SLOT's: every object of the slot gets the face.
void ShowMesh(Speaker &s, int32_t mesh) {
	if (speech_records[s.record].speech_slot < NUMBER_OBJECTS)
		ShowMeshEntry(s, MeshEntry(s, mesh));
}

// 0x1003bfe6: the text the speech put on the screen last.
void RemoveText(Speaker &s) {
	if (s.last_string && !dry_run)
		NGRemoveExtraStringFromScreen((uint16_t)s.last_string);
}

void End(Speaker &s) {
	s.absolute = false;
	ShowMesh(s, 0);
	RemoveText(s);
	s.last_string = 0;
	s.active = false;
	if (SpeechTrace() && !dry_run) {
		fprintf(stderr, "SPEECH: gc=%u item %d: speech %d is over\n", (uint32_t)GlobalCounter, (int32_t)s.item,
		        (int32_t)speech_records[s.record].id);
		fflush(stderr);
	}
}

// 0x1003d3d3
void PrepareSequence(Speaker &s, int32_t first, int32_t end, int32_t frames, int32_t syllables) {
	s.frame_rate = frames;
	s.sequence_left = abs(end - first);
	s.syllables_left = syllables;
	s.mesh_inc = first < end ? 1 : -1;
	s.mesh = first;
}

// 0x1003d426: the command s.command begins.
void BeginCommand(Speaker &s) {
	const SpeechRecord &r = speech_records[s.record];
	for (;;) {
		const uint16_t word = Command(s);
		const uint16_t command = word & SPC_MASK_COMMANDS;
		const int32_t low = word & SPC_MASK_MESH;
		uint16_t frames = (uint16_t)((word & SPC_MASK_FRAMES) >> 6);

		switch (command) {
			case SPC_MESH:
				s.absolute = true;
				s.mesh = low;
				s.mesh_inc = 0;
				if (!frames)
					frames = (uint16_t)r.frame_rate;
				s.end_command = speech_clock + frames;
				return;

			case SPC_SYLL:
				s.absolute = false;
				if (!frames)
					frames = (uint16_t)r.frame_rate;
				// From the shut mouth to the open one, or back when it stands open.
				if (s.mesh < 2)
					PrepareSequence(s, 0, (int32_t)r.mesh_count, frames, low ? low : 1);
				else
					PrepareSequence(s, (int32_t)r.mesh_count - 1, -1, frames, low ? low : 1);
				s.end_command = speech_clock + (uint32_t)s.frame_rate;
				return;

			case SPC_SEQUENCE:
				s.absolute = true;
				PrepareSequence(s, low, low + (frames ? frames : 1), (uint16_t)r.frame_rate, 1);
				s.end_command = speech_clock + (uint32_t)s.frame_rate;
				return;

			case SPC_PAUSE: {
				s.absolute = false;
				int32_t length = word & SPC_MASK_PAUSE;
				if (!length)
					length = r.frame_rate;
				// With DEMO_FRAME the number is a frame of the running demo, whose frames
				// TRNG's clock counts then (0x1003bfb7); without a demo TRNG compares it with
				// the frames since the program was started: over at once, after the first minute.
				if (!(word & SPC_DEMO_FRAME))
					s.end_command = speech_clock + (uint32_t)length;
				else if (!NGDemoIsPlaying())
					s.end_command = (uint32_t)length;
				else
					s.end_command = (int64_t)speech_clock + length > demo_frame ? speech_clock + (uint32_t)(length - demo_frame) : 0;
				s.mesh = 0;
				s.mesh_inc = 0;
				return;
			}

			case SPC_LOOK_RIGHT:
			case SPC_LOOK_LEFT:
			case SPC_LOOK_UP:
			case SPC_LOOK_DOWN:
				if (s.is_lara) {
					const bool vertical = command == SPC_LOOK_UP || command == SPC_LOOK_DOWN;
					SpeechTurn &t = vertical ? s.v : s.h;
					int32_t angle = low * 182;
					if (!angle)
						angle = 0x1000;
					frames = (uint16_t)(frames * 3);   // tenths of a second
					if (!frames)
						frames = (uint16_t)(r.frame_rate * 5);
					t.phase = 0;
					t.end_frame = speech_clock + frames;
					t.last_command = command;
					t.inc = angle >> 4;
					t.now = 0;
					if (command == SPC_LOOK_LEFT || command == SPC_LOOK_DOWN) {
						t.inc = -t.inc;
						angle = -angle;
					}
					t.end = angle;
				}
				break;

			case SPC_HEAD_SHAKE:
			case SPC_HEAD_NOD:
				if (s.is_lara) {
					const bool nod = command == SPC_HEAD_NOD;
					SpeechTurn &t = nod ? s.v : s.h;
					frames = frames ? (uint16_t)(frames * 91) : (uint16_t)(nod ? 182 : 273);   // the speed
					const int32_t angle = (low ? low : nod ? 20 : 15) * 91;
					t.times = 3;
					t.last_command = command;
					t.inc = nod ? -(int32_t)frames : (int32_t)frames;
					t.end = nod ? -angle : angle;
					t.now = 0;
					t.phase = 0;
				}
				break;

			default:
				// Carried out on the next frame.
				s.end_command = speech_clock;
				s.mesh_inc = 0;
				return;
		}
		// The head's commands take no time of their own; anybody but Lara skips them.
		s.command++;
	}
}

// One frame of a turning (0x1003c385 / 0x1003c5f1). A shake and a nod go there, back
// and - the phase counts an end on the positive side twice - stop; Lara's own code
// brings the head home.
void StepTurn(SpeechTurn &t, bool vertical) {
	const int32_t swing = vertical ? SPC_HEAD_NOD : SPC_HEAD_SHAKE;
	if (!t.inc)
		return;
	if (t.last_command != swing && speech_clock >= t.end_frame)
		t.inc = 0;

	bool reached = false;
	if (t.phase == 0 || t.last_command == swing) {
		t.now += t.inc;
		if (t.end > 0) {
			if (t.now >= t.end) {
				reached = true;
				t.phase++;
			}
		} else if (t.now < t.end) {
			reached = true;
		}
		if (reached) {
			t.now = t.end;
			t.phase++;
		}
	}

	if (!dry_run) {
		if (vertical) {
			lara.head_x_rot = (int16_t)t.now;
			lara.torso_x_rot = (int16_t)t.now;
		} else {
			lara.head_y_rot = (int16_t)t.now;
			lara.torso_y_rot = (int16_t)t.now;
		}
	}

	if (t.last_command == swing && reached) {
		if (t.phase >= t.times) {
			t.inc = 0;
		} else {
			t.inc = -t.inc;
			if (vertical)   // a nod goes up half as far as down
				t.end = t.inc > 0 ? t.end >> 1 : (int32_t)((uint32_t)t.end << 1);
			t.end = -t.end;
		}
	}
}

// SPC_TEXT: what flipeffect 360 does, with the actor's own colour and position.
void ShowText(Speaker &s, int32_t string_id) {
	RemoveText(s);
	s.last_string = string_id;
	if (!string_id || dry_run)
		return;
	// TRNG hands the number to flipeffect 360, which keeps its low byte: string 300
	// shows string 44, and the removal then looks for 300 and leaves it on the screen.
	const uint16_t shown = SpeechStock() ? (uint16_t)(string_id & 0xff) : (uint16_t)string_id;
	const NG_PRINT_STYLE saved = ng_persistent_print_style;
	ng_persistent_print_style.color_cl = s.text_color;
	ng_persistent_print_style.alignment_ft = s.text_position;
	print_ngextra_x_string_on_screen_for_e_seconds(shown, 0);
	ng_persistent_print_style = saved;
}

// The twin test's line, also the trace's: what the speech did.
void Effect(const Speaker &s, const char *what, int32_t number) {
	if (dry_run) {
		fprintf(stderr, "SPEECHTWIN E %s %d\n", what, number);
	} else if (SpeechTrace()) {
		fprintf(stderr, "SPEECH: clock %u item %d: %s %d\n", speech_clock, (int32_t)s.item, what, number);
		fflush(stderr);
	}
}

// One speaker's frame, the body of 0x1003c0d6's loop.
void StepSpeaker(Speaker &s) {
	const SpeechRecord &r = speech_records[s.record];

	if ((r.flags & SPCF_LOOP) && speech_clock >= s.end_loop) {
		End(s);
		return;
	}
	if (speech_clock == s.last_performed)
		return;
	s.last_performed = speech_clock;

	const uint16_t word = Command(s);
	const uint16_t command = word & SPC_MASK_COMMANDS;

	StepTurn(s.h, false);
	StepTurn(s.v, true);

	if ((r.flags & SPCF_FREEZE_HAIR) && !dry_run) {
		InitialiseHair();
		lara.hit_frame = 0;
	}

	if (speech_clock <= s.end_command) {
		// A pause leaves the face as the last command left it.
		if (command != SPC_PAUSE)
			ShowMesh(s, s.mesh);
		return;
	}

	const int32_t number = word & SPC_MASK_SINGLE;
	ITEM_INFO *item = &items[s.item];
	bool next = false;

	switch (command) {
		case SPC_MESH:
		case SPC_PAUSE:
			next = true;
			break;

		case SPC_SYLL:
			if (--s.sequence_left == 0) {
				if (--s.syllables_left == 0) {
					next = true;
					break;
				}
				s.mesh_inc = -s.mesh_inc;
				s.sequence_left = (int32_t)r.mesh_count - 1;
			}
			s.mesh += s.mesh_inc;
			s.end_command = speech_clock + (uint32_t)s.frame_rate;
			break;

		case SPC_SEQUENCE:
			if (--s.sequence_left == 0) {
				next = true;
				break;
			}
			s.mesh += s.mesh_inc;
			s.end_command = speech_clock + (uint32_t)s.frame_rate;
			break;

		case SPC_TEXT:
			Effect(s, "text", number);
			ShowText(s, number);
			next = true;
			break;

		case SPC_PLAY_SFX:
			Effect(s, "sound", number);
			if (!dry_run)
				SoundEffect(number, &item->pos, SFX_DEFAULT);
			next = true;
			break;

		case SPC_PLAY_CD:
			Effect(s, "track", number);
			// The second channel, once (PlayExtraCD) - as a pop-up image's track.
			if (!dry_run)
				S_CDPlayExt((uint8_t)number, 1, false, false);
			next = true;
			break;

		case SPC_PERFORM_TG: {
			Effect(s, "TriggerGroup", number);
			const uint32_t started = s.started;
			if (!dry_run)
				NGTriggerGroupFunction((uint32_t)number, TRIGGER_GROUP_EXECUTION_MULTIPLE);
			// The group can start the actor's next speech, in this same place: TRNG then
			// counts THAT on by one and its first command is lost.
			if (s.started != started && !SpeechStock())
				return;
			next = true;
			break;
		}

		case SPC_NEXT_STATEID:
			Effect(s, "next state", number);
			if (!dry_run)
				item->goal_anim_state = (int16_t)number;
			next = true;
			break;

		case SPC_ANIMATION: {
			Effect(s, "animation", number);
			const int32_t anim = objects[item->object_number].anim_index + number;
			if (anim < 0 || anim >= num_anims) {
				NGLog(NG_LOG_TYPE_ERROR, "Speech %d: object %d has no animation %d", (int32_t)r.id,
				      (int32_t)item->object_number, number);
			} else if (!dry_run) {
				item->frame_number = anims[anim].frame_base;
				item->current_anim_state = anims[anim].current_anim_state;
				item->anim_number = (int16_t)anim;
			}
			next = true;
			break;
		}

		default:
			break;
	}

	if (!next)
		return;

	s.command++;
	if (s.command < (int32_t)speech_records[s.record].commands.size()) {
		BeginCommand(s);
		return;
	}
	if (!(speech_records[s.record].flags & SPCF_LOOP)) {
		End(s);
		return;
	}
	s.command = 0;
	s.h.inc = 0;
	s.v.inc = 0;
	s.h.times = 0;
	s.v.times = 0;
	BeginCommand(s);
}

void StartSpeaker(Speaker &s, int16_t item_number, int32_t record) {
	const SpeechRecord &r = speech_records[record];

	// Not touched, as there: last_string - the text of the actor's interrupted speech is
	// taken away by the new one's first text, or at its end.
	s.record = record;
	s.frame_rate = r.frame_rate;
	s.command = 0;
	s.item = item_number;
	s.h.inc = 0;
	s.v.inc = 0;
	s.mesh = 0;
	s.mesh_inc = 0;
	s.sequence_left = 0;
	s.end_loop = (r.flags & SPCF_LOOP) ? speech_clock + r.parameter : 0;
	s.is_lara = items[item_number].object_number == LARA;

	if (s.is_lara) {
		s.text_color = text_styles[0].color;
		s.text_position = text_styles[0].position;
	} else if (item_number == NGCutsceneActorItem(0)) {
		s.text_color = text_styles[1].color;
		s.text_position = text_styles[1].position;
	} else if (item_number == NGCutsceneActorItem(1)) {
		s.text_color = text_styles[2].color;
		s.text_position = text_styles[2].position;
	} else {
		s.text_color = ng_persistent_print_style.color_cl;
		s.text_position = ng_persistent_print_style.alignment_ft;
	}

	s.last_performed = 0;
	s.shown_mesh = -1;
	s.started = ++speech_starts;
	s.active = true;
	BeginCommand(s);
}

}   // namespace

void NGResetSpeechParams() {
	speech_records.clear();
	for (Speaker &s : speakers) {
		s = Speaker();
		s.record = -1;
	}
}

bool NGRegisterSpeechParam(int32_t level, const uint16_t *words, uint32_t word_count) {
	if (word_count < 8) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_ACTOR_SPEECH: the record has %u words, 8 needed - dropped (level %d)",
		      word_count, level);
		return false;
	}
	int32_t count = 0;
	for (const SpeechRecord &r : speech_records)
		count += r.level == level;
	if (count >= NG_MAX_SPEECH_RECORDS) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_ACTOR_SPEECH: more than %d in one level section, id %u dropped (level %d)",
		      NG_MAX_SPEECH_RECORDS, words[0], level);
		return false;
	}
	const int16_t id = (int16_t)words[0];
	// TRNG's test lets 1000 itself through, one past its table.
	if (id < 0 || id >= NG_MAX_SPEECH_RECORDS * 10) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_ACTOR_SPEECH: id %u is out of range (0-%d) - dropped (level %d)",
		      words[0], NG_MAX_SPEECH_RECORDS * 10 - 1, level);
		return false;
	}

	SpeechRecord r;
	r.level = level;
	r.id = id;
	r.flags = words[1] == 0xffff ? 0 : words[1];
	r.parameter = words[2];
	r.frame_rate = words[3] == 0xffff ? 5 : (int16_t)words[3];
	r.speech_slot = words[4];
	r.head_mesh = words[5];
	r.first_mesh = words[6];
	r.mesh_count = words[7];
	uint32_t commands = word_count - 8;
	if (commands > NG_MAX_SPEECH_COMMANDS) {
		// TRNG's record has room for 100 and no test: the rest lands in the next record.
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_ACTOR_SPEECH: id %d has %u commands, TRNG has room for %d - the rest is dropped (level %d)",
		      (int32_t)id, commands, NG_MAX_SPEECH_COMMANDS, level);
		commands = NG_MAX_SPEECH_COMMANDS;
	}
	r.commands.assign(words + 8, words + 8 + commands);
	speech_records.push_back(r);

	if (SpeechTrace()) {
		fprintf(stderr, "SPEECH: level %d record %d: flags %#x parameter %u rate %d slot %u head mesh %u first %u count %u, %u commands\n",
		        level, (int32_t)id, r.flags, r.parameter, (int32_t)r.frame_rate, r.speech_slot, r.head_mesh,
		        r.first_mesh, r.mesh_count, commands);
		fflush(stderr);
	}
	return true;
}

void NGStartSpeech(int16_t item_number, int32_t speech_id) {
	const int32_t record = FindRecord(speech_id);
	if (record == -1) {
		NGLog(NG_LOG_TYPE_ERROR, "Action 91: no Parameters=PARAM_ACTOR_SPEECH record with id %d", speech_id);
		return;
	}
	if (item_number < 0 || item_number >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "Action 91: no such moveable %d", (int32_t)item_number);
		return;
	}
	const SpeechRecord &r = speech_records[record];
	if (r.speech_slot >= NUMBER_OBJECTS || !objects[r.speech_slot].loaded)
		NGLog(NG_LOG_TYPE_ERROR, "Action 91: speech %d names slot %u, which this level does not have - the head keeps its own mesh",
		      speech_id, r.speech_slot);

	// A free place or the actor's own; with three others speaking, the first one's.
	int32_t i = 0;
	while (i < NG_MAX_SPEAKERS && speakers[i].active && speakers[i].item != item_number)
		i++;
	if (i == NG_MAX_SPEAKERS)
		i = 0;
	StartSpeaker(speakers[i], item_number, record);

	if (SpeechTrace()) {
		fprintf(stderr, "SPEECH: gc=%u item %d (object %d) starts speech %d in place %d, text colour %u position %u\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)items[item_number].object_number, speech_id, i,
		        speakers[i].text_color, speakers[i].text_position);
		fflush(stderr);
	}
}

void NGSetSpeechTextStyle(int32_t who, uint16_t color_cl, uint16_t position_ft) {
	if (who < 0 || who > 2)
		return;
	text_styles[who].color = color_cl;
	text_styles[who].position = position_ft;
}

void NGEndAllSpeech() {
	for (Speaker &s : speakers) {
		if (s.active)
			End(s);
	}
}

void NGStepSpeech() {
	speech_clock++;
	demo_frame = NGDemoFrame();
	// TRNG's loop runs to the number of the level's RECORDS, not of the places (0x1003c10c):
	// with one record two actors sharing it start, and only the first ever moves.
	int32_t places = NG_MAX_SPEAKERS;
	if (SpeechStock() && LevelRecordCount() < places)
		places = LevelRecordCount();
	for (int32_t i = 0; i < places; i++) {
		Speaker &s = speakers[i];
		if (!s.active)
			continue;
		StepSpeaker(s);
		if (SpeechTrace()) {
			fprintf(stderr, "SPEECH: gc=%u clock %u place %d item %d command %d mesh %d (entry %d) head y %d x %d%s\n",
			        (uint32_t)GlobalCounter, speech_clock, i, (int32_t)s.item, s.command, s.mesh, s.shown_mesh,
			        s.h.now, s.v.now, s.active ? "" : " - over");
			fflush(stderr);
		}
	}
}

void NGResetSpeech(bool new_session) {
	for (Speaker &s : speakers) {
		s = Speaker();
		s.record = -1;
	}
	if (new_session)
		memset(text_styles, 0, sizeof(text_styles));
}

// The chunk's words: colour and position of the three text styles, then the number of
// speakers | the words of each << 8, then the speakers. Frame stamps are written as the
// frames left, since the clock starts anew with the program.
uint32_t NGSpeechWriteSave(uint16_t *words) {
	uint32_t n = 0;
	bool any = false;
	for (const SpeechTextStyle &t : text_styles) {
		words[n++] = t.color;
		words[n++] = t.position;
		any = any || t.color || t.position;
	}
	const uint32_t count_at = n++;
	uint16_t count = 0;
	for (const Speaker &s : speakers) {
		if (!s.active)
			continue;
		count++;
		any = true;
		const uint32_t start = n;
		auto word = [&](int32_t v) { words[n++] = (uint16_t)v; };
		auto stamp = [&](uint32_t v) {
			const uint32_t left = v - speech_clock;
			words[n++] = (uint16_t)left;
			words[n++] = (uint16_t)(left >> 16);
		};
		auto turn = [&](const SpeechTurn &t) {
			word(t.now); word(t.inc); word(t.end); word(t.last_command); word(t.times); word(t.phase);
			stamp(t.end_frame);
		};
		word(s.item);
		word(speech_records[s.record].id);
		word(s.absolute ? 1 : 0);
		word(s.last_string);
		word(s.text_color); word(s.text_position);
		word(s.command);
		word(s.frame_rate);
		word(s.mesh); word(s.mesh_inc);
		word(s.sequence_left); word(s.syllables_left);
		word(s.shown_mesh);
		stamp(s.end_command);
		stamp(s.end_loop);
		turn(s.h);
		turn(s.v);
		while (n < start + NG_SPEECH_SAVE_SPEAKER_WORDS)
			word(0);
	}
	words[count_at] = (uint16_t)(count | (NG_SPEECH_SAVE_SPEAKER_WORDS << 8));
	return any ? n : 0;
}

void NGSpeechReadSave(const uint16_t *words, uint32_t word_count) {
	NGResetSpeech(true);
	if (word_count < 7)
		return;
	uint32_t n = 0;
	for (SpeechTextStyle &t : text_styles) {
		t.color = words[n++];
		t.position = words[n++];
	}
	const uint32_t count = words[n] & 0xff, size = words[n] >> 8;
	n++;
	if (size < 33)   // the fields below
		return;
	int32_t place = 0;
	for (uint32_t k = 0; k < count && place < NG_MAX_SPEAKERS && n + size <= word_count; k++, n += size) {
		const uint16_t *w = words + n;
		auto number = [&]() { return (int32_t)(int16_t)*w++; };
		auto stamp = [&]() {
			const uint32_t left = (uint32_t)w[0] | ((uint32_t)w[1] << 16);
			w += 2;
			return left + speech_clock;
		};
		auto turn = [&](SpeechTurn &t) {
			t.now = number(); t.inc = number(); t.end = number();
			t.last_command = (uint16_t)number();
			t.times = number(); t.phase = number();
			t.end_frame = stamp();
		};
		Speaker s = Speaker();
		s.item = (int16_t)number();
		const int32_t id = number();
		s.record = FindRecord(id);
		s.absolute = number() != 0;
		s.last_string = number();
		s.text_color = (uint16_t)number(); s.text_position = (uint16_t)number();
		s.command = number();
		s.frame_rate = number();
		s.mesh = number(); s.mesh_inc = number();
		s.sequence_left = number(); s.syllables_left = number();
		s.shown_mesh = number();
		s.end_command = stamp();
		s.end_loop = stamp();
		turn(s.h);
		turn(s.v);
		if (s.record == -1 || s.item < 0 || s.item >= level_items) {
			NGLog(NG_LOG_TYPE_ERROR, "Savegame: speech %d of moveable %d is not in this level - dropped", id, (int32_t)s.item);
			if (s.last_string)   // its print record came back with chunk 0x8007
				NGRemoveExtraStringFromScreen((uint16_t)s.last_string);
			continue;
		}
		s.is_lara = items[s.item].object_number == LARA;
		s.started = ++speech_starts;
		s.active = true;
		// The level was loaded anew, with the slot's own head; a pause would not put the
		// face back.
		if (s.shown_mesh >= 0)
			ShowMeshEntry(s, s.shown_mesh);
		if (SpeechTrace()) {
			fprintf(stderr, "SPEECH: gc=%u loaded: item %d speech %d command %d mesh %d (entry %d) text %d\n",
			        (uint32_t)GlobalCounter, (int32_t)s.item, id, s.command, s.mesh, s.shown_mesh, s.last_string);
			fflush(stderr);
		}
		speakers[place++] = s;
	}
}

// T4P_DEBUG_SPEECH_TWIN=<file>: runs speeches without the game and prints every frame, for
// the comparison with the DLL (tools/dll_twin/speech_cmp.py). A line of the file is
//   <frames> <item, -1 = Lara's> <the record's words>
// Frame 60 of a level; the three errors are left in (SpeechStock), the effects only named.
void NGDebugSpeechTwin() {
	static bool done = false;
	const char *path = T4P_GETENV("T4P_DEBUG_SPEECH_TWIN");
	if (!path || done || gfCurrentLevel == 0 || GlobalCounter < 60)
		return;
	done = true;
	FILE *f = fopen(path, "r");
	if (!f) {
		fprintf(stderr, "SPEECHTWIN: cannot open %s\n", path);
		return;
	}
	const std::vector<SpeechRecord> records_kept = speech_records;
	const uint32_t clock_kept = speech_clock;
	static char line[8192];
	int32_t number = 0;
	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		const int32_t frames = (int32_t)strtol(p, &p, 0);
		int32_t item = (int32_t)strtol(p, &p, 0);
		std::vector<uint16_t> words;
		for (;;) {
			char *q;
			const long v = strtol(p, &q, 0);
			if (q == p)
				break;
			words.push_back((uint16_t)v);
			p = q;
		}
		if (item < 0)
			item = lara.item_number;
		speech_records.clear();
		if (item >= level_items || !NGRegisterSpeechParam(gfCurrentLevel, words.data(), (uint32_t)words.size()))
			continue;
		const OBJECT_INFO &slot = objects[speech_records[0].speech_slot];
		fprintf(stderr, "SPEECHTWIN C %d %d %d %d %d %d\n", number++, (int32_t)items[item].object_number,
		        (int32_t)slot.loaded, (int32_t)slot.mesh_index, (int32_t)slot.nmeshes, num_meshes * 2);
		dry_run = true;
		speech_clock = 1000;
		Speaker s = Speaker();
		StartSpeaker(s, (int16_t)item, 0);
		for (int32_t i = 0; i < frames; i++) {
			speech_clock++;
			if (s.active)
				StepSpeaker(s);
			fprintf(stderr, "SPEECHTWIN F %d %d %d %d %d %d\n", (int32_t)s.active, s.command, s.mesh, s.shown_mesh,
			        (int32_t)(int16_t)s.h.now, (int32_t)(int16_t)s.v.now);
		}
		dry_run = false;
	}
	fclose(f);
	speech_records = records_kept;
	speech_clock = clock_kept;
	fprintf(stderr, "SPEECHTWIN: %d records\n", number);
	fflush(stderr);
}

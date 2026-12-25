// Portions of this file (the electricity on Lara: its points, its lines, its light) are transcribed from FLEP's C patches - the
// source Plugin_FlexiblePatcher ships (patches.cpp, version 20), by ChocolateFan, LoreRaider and Krys, GPL-3.0.
#include "../../tomb4/pch.h"
#include "trng_flep_triggers.h"

#include <bitset>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../control.h"
#include "../delstuff.h"
#include "../effect2.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../objects.h"
#include "../objects/vehicles/minecart.h"
#include "../objects/vehicles/quadbike.h"
#include "../objects/vehicles/submarine.h"
#include "../sound.h"
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../../specific/function_table.h"
#include "../../specific/gamemain.h"
#include "../../specific/output.h"
#include "../../specific/specificfx.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGPluginReadDll
#include "trng_flep_patches.h"
#include "trng_script_parser.h"

static const int32_t FLEP_RECORDS = 256;        // ids 1 - 256
static const int32_t LARA_BODY_MESHES = 15;

static bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_FLEP_TRIGGERS") != nullptr;
	return on;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Which triggers the game's plugin has
// ---------------------------------------------------------------------------------------------------------------------------

struct FLEP_BUILD {
	bool read = false;
	uint32_t flipeffects = 0;    // bit n: number n
	uint32_t conditions = 0;
	uint32_t actions = 0;
	std::bitset<128> objects;    // the types of AssignSlot=
	std::bitset<128> customizes; // the categories of Customize=
	bool records = false;        // it reads Parameters= at all
	bool whole_records = false;  // the older source: a record counts with its four values or not at all
};

// The body of `<routine>(ushort ...) { ... }` in the C source, or nothing. Cleopatra's and Another Bloody Christmas's write the
// head twice (`#ifdef __TINYC__ ... #else long p<routine>(...) #endif`) before the brace.
static std::string SourceBody(const std::string &src, const char *routine) {
	const std::string head = std::string(" ") + routine + "(ushort";
	for (size_t at = src.find(head); at != std::string::npos; at = src.find(head, at + head.size())) {
		const size_t open = src.find('{', at);
		if (open == std::string::npos)
			return std::string();
		if (src.find(';', at) < open)
			continue;   // a declaration
		int32_t depth = 1;
		size_t i = open + 1;
		for (; i < src.size() && depth && src[i]; i++)
			depth += src[i] == '{' ? 1 : src[i] == '}' ? -1 : 0;
		return depth ? std::string() : src.substr(open, i - open);
	}
	return std::string();
}

static std::bitset<128> SourceCases(const std::string &body) {
	std::bitset<128> mask;
	for (size_t at = body.find("case "); at != std::string::npos; at = body.find("case ", at + 5)) {
		const int32_t n = atoi(body.c_str() + at + 5);
		if (n > 0 && n < 128)
			mask.set(n);
	}
	return mask;
}

static bool IsFlexiblePatcher(const char *plugin) {
	return plugin && strstr(plugin, "FlexiblePatcher");
}

bool NGIsFlepPluginName(const char *plugin) {
	return plugin && (strstr(plugin, "Plugin_FLEP") || IsFlexiblePatcher(plugin));
}

// Null when the plugin does not run: another one, no DLL in the game folder, or disabled by the script.
static const FLEP_BUILD *Build(const char *plugin) {
	static FLEP_BUILD flep, flexible;
	if (!NGIsFlepPluginName(plugin) || !ng_script_is_trng || !NGLevelPluginIsLoaded(plugin))
		return nullptr;
	if (IsFlexiblePatcher(plugin)) {
		if (!flexible.read) {
			flexible.read = true;
			flexible.flipeffects = 0x1fffe;   // 1 - 16
			flexible.conditions = 0x3e;       // 1 - 5
			flexible.actions = 0x7e;          // 1 - 6
			flexible.records = true;
			for (int32_t n = 1; n <= 101; n++)
				flexible.objects.set(n);
			for (int32_t n = 1; n <= 19; n++)
				flexible.customizes.set(n);
		}
		return &flexible;
	}
	if (!flep.read) {
		flep.read = true;
		std::vector<uint8_t> dll;
		if (NGPluginReadDll("patches.dll", dll)) {
			const std::string src(dll.begin(), dll.end());
			const std::bitset<128> numbers(0xffffffffull);
			flep.flipeffects = (uint32_t)(SourceCases(SourceBody(src, "cbFlipEffectMine")) & numbers).to_ulong();
			flep.conditions = (uint32_t)(SourceCases(SourceBody(src, "cbConditionMine")) & numbers).to_ulong();
			flep.actions = (uint32_t)(SourceCases(SourceBody(src, "cbActionMine")) & numbers).to_ulong();
			flep.objects = SourceCases(SourceBody(src, "cbAssignSlotMine"));
			flep.customizes = SourceCases(SourceBody(src, "cbCustomizeMine"));
			const std::string records = SourceBody(src, "cbParametersMine");
			flep.records = records.find("lara_meshswap_target") != std::string::npos;
			flep.whole_records = records.find("NumberOfItems == 4") != std::string::npos;
		}
		if (Trace())
			fprintf(stderr, "FLEP_TRIGGERS: Plugin_FLEP's source has flipeffects %#x, conditions %#x, %d object types, mesh records %d%s\n", flep.flipeffects,
			        flep.conditions, (int32_t)flep.objects.count(), (int32_t)flep.records, flep.whole_records ? " (four values or none)" : "");
	}
	return &flep;
}

bool NGFlepHasObjectType(const char *plugin, int32_t obj_type) {
	const FLEP_BUILD *build = Build(plugin);
	return build && obj_type > 0 && obj_type < 128 && build->objects[obj_type];
}

bool NGFlepReadsCustomize(const char *plugin, int32_t category) {
	const FLEP_BUILD *build = Build(plugin);
	return build && category > 0 && category < 128 && build->customizes[category];
}

// ---------------------------------------------------------------------------------------------------------------------------
// The script's records
// ---------------------------------------------------------------------------------------------------------------------------

struct FLEP_RECORD {
	bool swap = false, electric = false, headlight = false;
	int16_t target = -1, slot = -1, mesh = -1;             // 1: Lara's mesh, the slot and its mesh that take its place
	bool light = true;                                     // 2: the electricity shines
	int16_t loop_sound = -1, crackle_sound = -1;
	uint8_t red = 255, green = 255, blue = 0, sectors = 20;  // 3
};
static std::map<int32_t, FLEP_RECORD> records;   // level * 512 + id

static FLEP_RECORD *Record(int32_t id, bool make = false, int32_t level = -1) {
	const int32_t key = (level < 0 ? gfCurrentLevel : level) * 512 + id;
	if (id < 1 || id > FLEP_RECORDS)
		return nullptr;
	auto at = records.find(key);
	if (at != records.end())
		return &at->second;
	return make ? &records[key] : nullptr;
}

bool NGFlepRegisterParameters(int32_t level, const char *plugin, int32_t category, const uint16_t *words, int32_t count) {
	const FLEP_BUILD *build = Build(plugin);
	if (!build || category < 1 || category > 3 || (category > 1 && !IsFlexiblePatcher(plugin)))
		return false;
	if (!build->records || count < 1 || words[0] == 0xffff || (build->whole_records && count != 4))
		return true;   // the plugin leaves such a record out
	FLEP_RECORD *r = Record((int16_t)words[0], true, level);
	if (!r) {
		// The plugin's tables have 256 (255) places and no test: such a record wrote over what lies beside them.
		NGLog(NG_LOG_TYPE_ERROR, "%s: Parameters= record %d of kind %d - its ids go from 1 to %d, the record is left out (level %d)", plugin,
		      (int32_t)(int16_t)words[0], category, FLEP_RECORDS, level);
		return true;
	}
	auto given = [&](int32_t i) { return i < count && words[i] != 0xffff; };
	if (build->whole_records)
		r->target = r->slot = r->mesh = -1;   // there a record replaces the one before, IGNORE included
	if (category == 1) {
		r->swap = true;
		if (given(1)) r->target = (int16_t)words[1];
		if (given(2)) r->slot = (int16_t)words[2];
		if (given(3)) r->mesh = (int16_t)words[3];
	} else if (category == 2) {
		r->electric = true;
		if (given(1)) r->light = (words[1] & 0xff) != 0;
		if (given(2)) r->loop_sound = (int16_t)words[2];
		if (given(3)) r->crackle_sound = (int16_t)words[3];
	} else {
		r->headlight = true;
		if (given(1)) r->red = (uint8_t)words[1];
		if (given(2)) r->green = (uint8_t)words[2];
		if (given(3)) r->blue = (uint8_t)words[3];
		if (given(4)) r->sectors = (uint8_t)words[4];
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The state
// ---------------------------------------------------------------------------------------------------------------------------

static NG_FLEP_TRIGGER_STATE state = {0, -1, -1, 0};
static bool exit_asked;
static int16_t electric_points[32][6];   // place and speed

void NGFlepTriggersLevelStart() {
	state = {0, -1, -1, 0};
	exit_asked = false;
}

void NGFlepTriggersGetState(NG_FLEP_TRIGGER_STATE *out) {
	*out = state;
}

void NGFlepTriggersSetState(const NG_FLEP_TRIGGER_STATE *in) {
	state = *in;
}

bool NGFlepHairHidden() {
	return state.hair_hidden != 0;
}

bool NGFlepExitGameAsked() {
	const bool asked = exit_asked;
	exit_asked = false;
	return asked;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Flipeffects 7 / 8: Lara's meshes
// ---------------------------------------------------------------------------------------------------------------------------

static void SwapLaraMesh(const char *plugin, int32_t id) {
	const FLEP_RECORD *r = Record(id);
	if (!r || !r->swap || r->target == -1 || r->slot == -1 || r->mesh == -1) {
		// The plugin's tables are full of -1: nothing happens there either.
		NGLog(NG_LOG_TYPE_ERROR, "%s flipeffect 7: this level has no whole Parameters=PARAM_FLEP_LARA_MESHSWAP record %d - no mesh is swapped", plugin, id);
		return;
	}
	if (r->target < 0 || r->target >= LARA_BODY_MESHES || r->slot < 0 || r->slot >= NUMBER_OBJECTS || r->mesh < 0) {
		NGLog(NG_LOG_TYPE_ERROR, "%s flipeffect 7: record %d names Lara's mesh %d, slot %d, mesh %d - not there, no mesh is swapped", plugin, id,
		      (int32_t)r->target, (int32_t)r->slot, (int32_t)r->mesh);
		return;
	}
	// A slot the level does not load has mesh index 0 in the exe, which is Lara's own table (log 892).
	const int32_t slot = objects[r->slot].loaded ? r->slot : T4PlusGetLaraSlotID();
	if (r->mesh >= (int32_t)objects[slot].nmeshes) {
		NGLog(NG_LOG_TYPE_ERROR, "%s flipeffect 7: record %d wants mesh %d of slot %d, which has %d - no mesh is swapped", plugin, id, (int32_t)r->mesh, slot,
		      (int32_t)objects[slot].nmeshes);
		return;
	}
	lara.mesh_ptrs[r->target] = meshes[objects[slot].mesh_index + 2 * r->mesh];
}

static void RevertLaraMesh(const char *plugin, int32_t mesh) {
	if (mesh < 0 || mesh >= LARA_BODY_MESHES) {
		NGLog(NG_LOG_TYPE_ERROR, "%s flipeffect 8: Lara has no mesh %d", plugin, mesh);
		return;
	}
	lara.mesh_ptrs[mesh] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + 2 * mesh];
}

// ---------------------------------------------------------------------------------------------------------------------------
// The triggers
// ---------------------------------------------------------------------------------------------------------------------------

bool NGFlepFlipEffect(const char *plugin, int32_t number, uint16_t word, uint32_t flags, int32_t *answer) {
	const FLEP_BUILD *build = Build(plugin);
	if (!build || number < 1 || number > 16)
		return false;
	const int32_t timer = word & 0xff;
	const bool one_shot = (flags & SCANF_BUTTON_ONE_SHOT) != 0;
	*answer = one_shot ? 2 : 1;
	if (Trace())
		fprintf(stderr, "FLEP_TRIGGERS: gc=%u %s flipeffect %d word %#x%s\n", (uint32_t)GlobalCounter, plugin, number, (uint32_t)word,
		        build->flipeffects & (1u << number) ? "" : " - not in this game's build");
	if (!(build->flipeffects & (1u << number)))
		return true;   // its switch has no such case: nothing

	switch (number) {
	case 1: case 3: case 4: case 5: case 6:
		NGFlepQuakeFlipEffect(number, timer);
		break;
	case 2:
		// CORRECTED: the plugin takes the low byte alone, while its description lets the script name 0 to 65535.
		NGFlepQuakeFlipEffect(number, word);
		break;
	case 7:
		// CORRECTED: id 256, which FLEP's description promises, does not fit the byte the plugin looks at.
		SwapLaraMesh(plugin, word & 0x7fff);
		break;
	case 8:
		RevertLaraMesh(plugin, timer);
		break;
	case 9:
		exit_asked = true;
		break;
	case 10:
		ChangeGameSpeed(1);
		*answer = one_shot ? 2 : 0;
		break;
	case 11:
		ChangeGameSpeed(-1);
		*answer = one_shot ? 2 : 0;
		break;
	case 12:
		state.electric_index = (int16_t)(timer - 1);
		state.electric = 1;
		if (!NGFlepExePatches()->electric_lara) {
			static bool said = false;
			if (!said) {
				said = true;
				NGLog(NG_LOG_TYPE_PRINT, "%s flipeffect 12: the game has FLEP's \"Electric Lara\" off - nothing shows, as in the original", plugin);
			}
		}
		break;
	case 13:
		state.electric_index = -1;
		state.electric = 0;
		break;
	case 14:
		state.headlight_index = (int16_t)(timer - 1);
		break;
	case 15:
		state.headlight_index = -1;
		break;
	case 16:
		// The plugin puts HAIR_PAGE_BOY in the place of TRNG's hair type and keeps the old one (255, "as the level has it", without
		// a `Customize=CUST_HAIR_TYPE`) to give it back.
		state.hair_hidden = timer == 0;
		break;
	}
	return true;
}

bool NGFlepCondition(const char *plugin, int32_t number, int32_t index, bool *known) {
	const FLEP_BUILD *build = Build(plugin);
	*known = build != nullptr && number > 0 && number < 32;
	if (!*known || !(build->conditions & (1u << number)))
		return false;   // no such case: the plugin answers false
	bool result = false;
	switch (number) {
	case 1:
		result = NGFlepExePatches()->flep_number == index;
		break;
	case 2:
		result = lara.vehicle != NO_ITEM && NGMineCartSlot() >= 0 && items[lara.vehicle].object_number == NGMineCartSlot();
		break;
	case 3:
		result = IsOnQuadBike();
		break;
	case 4:
		result = IsOnSubmarine();
		break;
	case 5:
		result = IsOnSubmarineNumber(index);
		break;
	default:
		break;
	}
	if (Trace())
		fprintf(stderr, "FLEP_TRIGGERS: gc=%u %s condition %d of %d: %d\n", (uint32_t)GlobalCounter, plugin, number, index, (int32_t)result);
	return result;
}

bool NGFlepHasTrigger(const char *plugin, int32_t number, bool is_condition) {
	if (!Build(plugin))
		return false;
	return is_condition ? number >= 1 && number <= 5 : number >= 1 && number <= 16;   // the flipeffects; of the actions 1 - 6 none is missing
}

int32_t NGFlepAction(const char *plugin, int32_t number, int32_t object, uint32_t flags) {
	const FLEP_BUILD *build = Build(plugin);
	if (!build || number < 1 || number > 6 || !(build->actions & (1u << number)))
		return 0;
	ITEM_INFO *item = number != 6 && object >= 0 && object < level_items && IsSubmarine(&items[object]) ? &items[object] : nullptr;
	if (number != 6 && !item)
		// The plugin sets its bits in whatever item it is given.
		NGLog(NG_LOG_TYPE_ERROR, "%s action %d: item %d is no submarine of this level", plugin, number, object);
	else if (number == 1)
		SubmarineGetOnNow((int16_t)object);
	else if (number == 2)
		item->item_flags[0] |= 1;
	else if (number == 3)
		item->item_flags[0] &= ~1;
	else if (number == 4)
		item->item_flags[0] |= 2;
	else if (number == 5)
		item->item_flags[0] &= ~2;
	else
		SubmarineGetOffNow((int16_t)object);
	if (Trace())
		fprintf(stderr, "FLEP_TRIGGERS: gc=%u %s action %d of %d, Lara's vehicle %d\n", (uint32_t)GlobalCounter, plugin, number, object, (int32_t)lara.vehicle);
	return flags & SCANF_BUTTON_ONE_SHOT ? 2 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Flipeffects 14 / 15: the headlight (SetLaraTorchColour, SetLaraTorchRange)
// ---------------------------------------------------------------------------------------------------------------------------

bool NGFlepHeadlight(float colour[3], float *range) {
	if (state.headlight_index < 0 || !NGFlepExePatches()->headlight_records)
		return false;
	static const FLEP_RECORD usual;   // a record the level lacks: yellow, 20 sectors
	const FLEP_RECORD *r = Record(state.headlight_index + 1);
	if (!r)
		r = &usual;
	colour[0] = r->red / 255.0f;
	colour[1] = r->green / 255.0f;
	colour[2] = r->blue / 255.0f;
	*range = r->sectors * 1024.0f;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Flipeffects 12 / 13: electricity on Lara (ControlElectricDeath, UpdateElectricityPoints, LaraElectricDeath)
// ---------------------------------------------------------------------------------------------------------------------------

static bool ElectricOn() {
	return state.electric && state.electric_index >= 0 && NGFlepExePatches()->electric_lara;
}

static void MoveElectricPoints() {
	for (int32_t i = 0; i < 32; i++) {
		int16_t *const p = electric_points[i];
		const int32_t rnd = GetRandomDraw();
		int32_t x = p[0], y = p[1], z = p[2], xv = p[3], yv = p[4], zv = p[5];

		if ((x > 256 || x < -256) && (y > 256 || y < -256) && (z > 256 || z < -256) ||
		        x > 384 || x < -128 || y > 384 || y < -128 || z > 384 || z < -128)
			x = y = z = xv = yv = zv = 0;

		if (xv)
			xv += xv >= 0 ? 2 : -2;
		else
			xv = rnd & 1 ? -1 - (GetRandomDraw() & 3) : (GetRandomDraw() & 3) + 1;

		if (yv)
			yv += yv >= 0 ? 2 : -2;
		else
			yv = rnd & 2 ? -1 - (GetRandomDraw() & 3) : (GetRandomDraw() & 3) + 1;

		if (zv)
			zv += zv >= 0 ? 1 : -1;
		else
			zv = rnd & 4 ? -1 - (GetRandomDraw() & 3) : (GetRandomDraw() & 3) + 1;

		p[0] = (int16_t)(x + xv);
		p[1] = (int16_t)(y + yv);
		p[2] = (int16_t)(z + zv);
		p[3] = (int16_t)xv;
		p[4] = (int16_t)yv;
		p[5] = (int16_t)zv;
	}
}

void NGFlepElectricControl() {
	if (!ElectricOn())
		return;
	static const FLEP_RECORD usual;   // a record the level lacks: light, no sound
	const FLEP_RECORD *r = Record(state.electric_index + 1);
	if (!r)
		r = &usual;

	if (r->light) {
		int32_t red, green, blue, falloff;
		if (state.electric < 12) {
			red = (GetRandomControl() & 7) - state.electric + 16;
			green = 32 - state.electric;
			blue = 31;
			falloff = (GetRandomControl() & 1) - 2 * state.electric + 25;
		} else {
			red = 0;
			green = (GetRandomControl() & 7) + 8;
			blue = (GetRandomControl() & 7) + 16;
			falloff = (GetRandomControl() & 3) + 8;
		}
		PHD_VECTOR pos = {0, 0, 0};
		GetLaraJointPos(&pos, LMX_HIPS);
		TriggerDynamic(pos.x, pos.y, pos.z, 4 * falloff / 5, red << 3, green << 3, blue << 3);
	}

	if (r->loop_sound != -1)
		SoundEffect(r->loop_sound, &lara_item->pos, SFX_ALWAYS);
	if (r->crackle_sound != -1)
		SoundEffect(r->crackle_sound, &lara_item->pos, SFX_ALWAYS);

	// The original does these two as it draws, once a frame.
	if (state.electric < 16)
		state.electric++;
	MoveElectricPoints();

	if (Trace() && (GlobalCounter % 15) == 0)
		fprintf(stderr, "FLEP_TRIGGERS: gc=%u electricity, frame %d of 16, record %d\n", (uint32_t)GlobalCounter, (int32_t)state.electric,
		        state.electric_index + 1);
}

// AddPolyLineSorted: a line as a quad one pixel of a 640 x 480 picture wide.
static void AddElectricLine(GFXTLVERTEX *v, TEXTURESTRUCT *tex) {
	const float wide = phd_winwidth > 640 ? phd_winwidth * 0.5f / 640 : 0.5f;
	const float high = phd_winheight > 480 ? phd_winheight * 0.5f / 480 : 0.5f;
	const float scale = wide < high ? wide : high;
	float dx = v[1].sx - v[0].sx, dy = v[1].sy - v[0].sy;
	const float length = sqrtf(dx * dx + dy * dy);
	if (!(length > 0))
		return;   // both ends on one spot of the screen: the original divides by 0 here
	dx *= scale / length;
	dy *= scale / length;

	GFXTLVERTEX q[4] = {v[0], v[0], v[1], v[1]};
	q[0].sx -= dy;
	q[0].sy += dx;
	q[1].sx += dy;
	q[1].sy -= dx;
	q[2].sx += dy;
	q[2].sy -= dx;
	q[3].sx -= dy;
	q[3].sy += dx;
	const int16_t c0 = clipflags[0], c1 = clipflags[1];
	clipflags[0] = clipflags[1] = c0;
	clipflags[2] = clipflags[3] = c1;
	AddQuadSorted(q, 0, 1, 2, 3, tex, 1);
}

static void DrawElectricSide(int32_t lr) {
	static const uint8_t bones_of[28] = {0, 1, 1, 2, 2, 3, 0, 4, 4, 5, 5, 6, 0, 7, 7, 8, 8, 9, 9, 10, 7, 11, 11, 12, 12, 13, 7, 14};
	static const uint8_t last_points[14] = {0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 1};
	static const uint8_t line_counts[6] = {12, 12, 4, 12, 12, 4};
	static const uint8_t node_of[15] = {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 8};
	const PHD_3DPOS &at = lara_item->pos;
	int32_t coords[70][3];
	int16_t distances[70];
	int32_t n = 0;

	phd_PushMatrix();
	phd_TranslateAbs(at.x_pos, at.y_pos, at.z_pos);

	for (int32_t i = 0; i < 14; i++) {
		const int16_t (*point)[6] = &electric_points[(5 * i) & 0xF];
		const int32_t side = lr ? -48 : 48;
		PHD_VECTOR from = {side, 0, side};
		GetLaraJointPos(&from, node_of[bones_of[2 * i]]);
		PHD_VECTOR to = {0, 0, 0};
		if (!last_points[i] || i == 13) {
			to.x = to.z = side;
			if (i == 13)
				to.y = -64;
		}
		GetLaraJointPos(&to, node_of[bones_of[2 * i + 1]]);
		from.x -= at.x_pos;
		from.y -= at.y_pos;
		from.z -= at.z_pos;
		to.x -= at.x_pos;
		to.y -= at.y_pos;
		to.z -= at.z_pos;
		int32_t x = from.x, y = from.y, z = from.z;
		const int32_t dx = (to.x - from.x) >> 2, dy = (to.y - from.y) >> 2, dz = (to.z - from.z) >> 2;
		const int32_t segments = 5 - !last_points[i];

		for (int32_t j = 0; j < segments; j++) {
			PHD_VECTOR pos = {x, y, z};
			if (j == 4)
				pos = to;
			distances[n] = 0;
			if (j && j != 4) {
				const int16_t *p = *point++;
				const int32_t sign = lr ? -1 : 1;
				pos.x += sign * (p[0] >> 3);
				pos.y += sign * (p[1] >> 3);
				pos.z += sign * (p[2] >> 3);
				int32_t far_off = abs(p[0]);
				if (abs(p[1]) > far_off)
					far_off = abs(p[1]);
				if (abs(p[2]) > far_off)
					far_off = abs(p[2]);
				distances[n] = (int16_t)far_off;
			}
			for (int32_t k = 0; k < 3; k++) {
				const float *const row = mMXPtr + 4 * k;
				coords[n][k] = (int32_t)floorf(row[0] * pos.x + row[1] * pos.y + row[2] * pos.z + row[3]);
			}
			n++;
			x += dx;
			y += dy;
			z += dz;
		}
	}
	phd_PopMatrix();

	auto brightness = [lr](int32_t c) {
		if (c > 255)
			c = 511 - c < 0 ? 0 : 511 - c;
		return lr ? c >> 1 : c;
	};
	TEXTURESTRUCT tex;
	memset(&tex, 0, sizeof(tex));
	tex.drawtype = 2;
	n = 0;
	for (int32_t i = 0; i < 6; i++) {
		for (int32_t j = 0; j < line_counts[i]; j++, n++) {
			const int32_t *const a = coords[n], *const b = coords[n + 1];
			const int32_t c0 = brightness(distances[n]), c1 = brightness(distances[n + 1]);
			GFXTLVERTEX v[3];
			setXYZ3(v, a[0], a[1], a[2], b[0], b[1], b[2], 0, 0, 0, clipflags);
			v[0].color = RGBA(0, c0, c0, 0x70);
			v[1].color = RGBA(0, c1, c1, 0x70);
			v[0].specular = 0xFF000000;
			v[1].specular = 0xFF000000;
			AddElectricLine(v, &tex);
		}
		n++;
	}
}

void NGFlepElectricDraw() {
	if (!ElectricOn())
		return;
	DrawElectricSide(0);
	DrawElectricSide(1);
}

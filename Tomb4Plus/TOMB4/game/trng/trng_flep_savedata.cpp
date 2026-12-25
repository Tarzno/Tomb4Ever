#include "../../tomb4/pch.h"
#include "trng_flep_savedata.h"
#include <cctype>
#include <initializer_list>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng
#include "trng_cinv_savedata.h"        // NGTrngPluginNumber, the token helpers
#include "trng_flep_patches.h"
#include "trng_flep_triggers.h"
#include "../objects/vehicles/submarine.h"

// Log 1108. The layout is in the header and in docs/trng_savegame_format.md ("0x8046").

static const char *const FLEP_DLL = "Plugin_FLEP.dll";
static const char *const FLEP_C_SOURCE = "patches.dll";   // carries the C source the plugin compiles

// The fields the C source's cbSaveMyData can write that the port knows: its variable, its type.
enum { F_SECRET_COUNTER, F_QUAKE_STRENGTH, F_QUAKE_ITEM, F_QUAKE_STATUS, F_COUNT };
static const struct {
	const char *name;
	const char *type;
	int32_t bytes;
} FLEP_FIELDS[F_COUNT] = {
	{"patch_secret_counter_status", "long", 4},
	{"camera_bounce_strength", "long", 4},
	{"camera_bounce_item_number", "short", 2},
	{"camera_bounce_status", "long", 4},
};
static const int32_t FLEP_GLOBAL_TOKEN = 2;   // one byte in a word

static int32_t flep_state = -1;   // -1 unread, 0 nothing written, 1 the layout below
static std::vector<int32_t> flep_fields;
static int32_t flep_local_bytes;

int32_t NGFlepPluginNumber() {
	return NGTrngPluginNumber(FLEP_DLL);
}

static bool flep_find(const std::vector<uint8_t> &dll, const uint8_t *pat, size_t n, const uint8_t *mask = nullptr) {
	for (size_t i = 0; i + n <= dll.size(); i++) {
		size_t k = 0;
		while (k < n && (dll[i + k] == pat[k] || (mask && !mask[k])))
			k++;
		if (k == n)
			return true;
	}
	return false;
}

// The plugin's save template (the three builds the games ship): the LOCAL token pushed with the
// size the C code wrote, the GLOBAL token written by hand, the helpers handed to the C code by name.
static bool flep_template_matches(const std::vector<uint8_t> &dll) {
	// push edx (&size); sub eax,ecx; push eax (start); push ecx (bytes); push 10000h; push 2; call AddNGToken
	static const uint8_t local[] = {0x52, 0x2B, 0xC1, 0x50, 0x51, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02, 0xE8};
	// mov edx,3; mov [eax+esi*2],dx; mov [eax+esi*2+2],dx; mov dl,[GLOBAL]; mov [eax+esi*2+4],dl
	static const uint8_t global[] = {0xBA, 0x03, 0x00, 0x00, 0x00, 0x66, 0x89, 0x14, 0x70, 0x66, 0x89, 0x54,
	                                 0x70, 0x02, 0x8A, 0x15, 0, 0, 0, 0, 0x88, 0x54, 0x70, 0x04};
	static const uint8_t global_mask[] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1};
	if (!flep_find(dll, local, sizeof(local)) || !flep_find(dll, global, sizeof(global), global_mask))
		return false;
	for (const char *name : {"pWriteMyData", "pReadMyData", "cbSaveMyData", "cbLoadMyData"}) {
		if (!flep_find(dll, (const uint8_t *)name, strlen(name) + 1))
			return false;
	}
	return true;
}

// The statements of `void <routine>(void) { ... }` in the C source: every one must be
// `<helper>(&<variable>, sizeof(<type>));` of a field the port knows. False otherwise, or with no
// such routine. A declaration (`...(void);`) is stepped over; so is the `#else` name of the
// `#ifdef __TINYC__` form (Cleopatra's and ABC's source) - it lies between the name and the brace.
static bool flep_parse_routine(const std::string &src, const char *routine, const char *helper, std::vector<int32_t> &fields) {
	fields.clear();
	const std::string sig = std::string(routine) + "(void)";
	for (size_t at = src.find(sig); at != std::string::npos; at = src.find(sig, at + sig.size())) {
		const size_t open = src.find('{', at);
		if (open == std::string::npos)
			return false;
		if (src.find(';', at) < open)
			continue;
		const size_t close = src.find('}', open);
		if (close == std::string::npos)
			return false;
		std::string body;
		for (size_t i = open + 1; i < close; i++) {
			if (!isspace((unsigned char)src[i]))
				body += src[i];
		}
		const std::string head = std::string(helper) + "(&";
		for (size_t p = 0; p < body.size();) {
			const size_t end = body.find(';', p);
			if (end == std::string::npos)
				return false;
			const std::string st = body.substr(p, end - p);
			p = end + 1;
			const size_t comma = st.find(",sizeof(");
			if (st.compare(0, head.size(), head) != 0 || comma == std::string::npos || st.size() < comma + 10 ||
			    st.compare(st.size() - 2, 2, "))") != 0)
				return false;
			const std::string name = st.substr(head.size(), comma - head.size());
			const std::string type = st.substr(comma + 8, st.size() - 2 - (comma + 8));
			int32_t id = -1;
			for (int32_t f = 0; f < F_COUNT; f++) {
				if (name == FLEP_FIELDS[f].name && type == FLEP_FIELDS[f].type)
					id = f;
			}
			if (id < 0)
				return false;
			fields.push_back(id);
		}
		return !fields.empty();
	}
	return false;
}

bool NGFlepPluginDataWritable() {
	if (flep_state >= 0)
		return flep_state > 0;
	flep_state = 0;
	if (!ng_script_is_trng || NGFlepPluginNumber() <= 0)
		return false;   // no Plugin_FLEP.dll, or the script disables it (Mists of Avalon)
	std::vector<uint8_t> dll, c_dll;
	const char *why = nullptr;
	std::vector<int32_t> save, load;
	if (!NGPluginReadDll(FLEP_DLL, dll) || !flep_template_matches(dll)) {
		why = "Plugin_FLEP.dll is a build whose save template the port does not know";
	} else if (!NGPluginReadDll(FLEP_C_SOURCE, c_dll)) {
		why = "the game has no patches.dll, whose C source says what the plugin saves";
	} else {
		const std::string src(c_dll.begin(), c_dll.end());
		if (!flep_parse_routine(src, "cbSaveMyData", "pWriteMyData", save) ||
		    !flep_parse_routine(src, "cbLoadMyData", "pReadMyData", load) || save != load)
			why = "patches.dll's cbSaveMyData / cbLoadMyData save fields the port does not know";
	}
	int32_t bytes = 0;
	for (int32_t f : save)
		bytes += FLEP_FIELDS[f].bytes;
	if (!why && (bytes & 1))
		why = "patches.dll's cbSaveMyData writes an odd number of bytes";
	if (why) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "FLEP: %s - its chunk 0x8046 is neither written nor read; the port's own chunk 0x8467 carries the earthquake", why);
		return false;
	}
	flep_fields = save;
	flep_local_bytes = bytes;
	flep_state = 1;
	NGLog(NG_LOG_TYPE_PRINT, "FLEP: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL %d bytes: the secrets counter's "
	      "switch%s)", NGFlepPluginNumber(), bytes, NGFlepPluginDataCarriesQuake() ? " and the earthquake" : "");
	return true;
}

bool NGFlepPluginDataCarriesQuake() {
	if (!NGFlepPluginDataWritable())
		return false;
	bool have[F_COUNT] = {};
	for (int32_t f : flep_fields)
		have[f] = true;
	return have[F_QUAKE_STRENGTH] && have[F_QUAKE_ITEM] && have[F_QUAKE_STATUS];
}

static void put16(std::vector<uint8_t> &b, uint32_t v) {
	b.push_back((uint8_t)v);
	b.push_back((uint8_t)(v >> 8));
}

static void put32(std::vector<uint8_t> &b, uint32_t v) {
	put16(b, v & 0xffff);
	put16(b, v >> 16);
}

static uint32_t get16(const uint8_t *p) {
	return (uint32_t)(p[0] | (p[1] << 8));
}

static uint32_t get32(const uint8_t *p) {
	return get16(p) | (get16(p + 2) << 16);
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

static void flep_local_block(std::vector<uint8_t> &b) {
	b.clear();
	int32_t strength = 0, status = 0;
	int16_t item = -1;
	NGFlepQuakeGetState(&strength, &item, &status);
	for (int32_t f : flep_fields) {
		switch (f) {
		case F_SECRET_COUNTER: put32(b, (uint32_t)NGFlepSecretCounterStatus()); break;
		case F_QUAKE_STRENGTH: put32(b, (uint32_t)strength); break;
		case F_QUAKE_ITEM: put16(b, (uint16_t)item); break;
		case F_QUAKE_STATUS: put32(b, (uint32_t)status); break;
		}
	}
}

int32_t NGFlepPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGFlepPluginDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGFlepPluginNumber());
	if (with_local) {
		flep_local_block(block);
		NGPluginAppendToken(w, 2, block);
		w.push_back(3);   // the progressive actions: none (the plugin creates none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);   // {3, 3, byte}: the plugin's GLOBAL byte, which nothing sets
		w.push_back(3);
		w.push_back(0);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_FLEP_SAVEDATA")) {
		int32_t strength = 0, status = 0;
		int16_t item = -1;
		NGFlepQuakeGetState(&strength, &item, &status);
		fprintf(stderr, "FLEP_SAVEDATA: write plugin %u%s%s, %d words; secrets counter %d, quake strength %d item %d status %d\n",
		        (uint32_t)w[0], with_local ? " LOCAL" : "", with_global ? " GLOBAL" : "", (int32_t)w.size(),
		        NGFlepSecretCounterStatus(), strength, (int32_t)item, status);
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

// Values the plugin's own code can produce - they tell its LOCAL block from another plugin's of
// the same size: the switch and the strength come from a 16-bit Timer / Current Value, the status
// is 0 or 1, the centre an item index or -1.
static bool flep_values_plausible(const uint8_t *p) {
	for (int32_t f : flep_fields) {
		switch (f) {
		case F_SECRET_COUNTER:
			if (get32(p) > 0xffff)
				return false;
			break;
		case F_QUAKE_STRENGTH: {
			const int32_t s = (int32_t)get32(p);
			if (s > 0 || s < -0xffff)
				return false;
			break;
		}
		case F_QUAKE_ITEM:
			if ((int16_t)get16(p) < -1)
				return false;
			break;
		case F_QUAKE_STATUS:
			if (get32(p) > 1)
				return false;
			break;
		}
		p += FLEP_FIELDS[f].bytes;
	}
	return true;
}

bool NGReadFlepPluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGFlepPluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	const uint8_t *local = nullptr;
	bool global = false;
	uint32_t actions = 0;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2) {
			if (t.bytes != flep_local_bytes)
				return false;
			local = (const uint8_t *)t.data;
		} else if (t.tag == 3) {
			if (t.bytes != FLEP_GLOBAL_TOKEN)
				return false;
			global = true;
		} else if (t.tag == 1 && t.bytes >= 2) {
			actions = t.data[0];
		}
	}
	if (!local && !global)
		return false;
	if (local && !flep_values_plausible(local)) {
		NGLog(NG_LOG_TYPE_NOTE, "FLEP: a chunk 0x8046 with FLEP's token sizes but values its code cannot produce (plugin %u in "
		      "the save) - not read as FLEP's", (uint32_t)words[0]);
		return false;
	}
	if (!local && words[0] != NGFlepPluginNumber())
		return false;   // a lone one-byte GLOBAL token is also footprints', ObjectHelper's, TokyoSU's ... form: ours only by number

	if (local) {
		// Every field - the original's pReadMyData reads none of a 14-byte block (the header): a
		// deliberate deviation, the port's ruling.
		int32_t strength = 0, status = 0;
		int16_t item = -1;
		NGFlepQuakeGetState(&strength, &item, &status);
		const uint8_t *p = local;
		for (int32_t f : flep_fields) {
			switch (f) {
			case F_SECRET_COUNTER: NGFlepSetSecretCounterStatus((int32_t)get32(p)); break;
			case F_QUAKE_STRENGTH: strength = (int32_t)get32(p); break;
			case F_QUAKE_ITEM: item = (int16_t)get16(p); break;
			case F_QUAKE_STATUS: status = (int32_t)get32(p); break;
			}
			p += FLEP_FIELDS[f].bytes;
		}
		NGFlepQuakeSetState(strength, item, status);
	}
	if (actions) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "FLEP: a save holds %u progressive action(s) of the plugin, which creates none - not read", actions);
	}
	const int32_t here = NGFlepPluginNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_FLEP_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "FLEP: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_FLEP_SAVEDATA")) {
		int32_t strength = 0, status = 0;
		int16_t item = -1;
		NGFlepQuakeGetState(&strength, &item, &status);
		fprintf(stderr, "FLEP_SAVEDATA: read plugin %u%s:%s%s secrets counter %d, quake strength %d item %d status %d\n",
		        (uint32_t)words[0], hub_block ? " (hub block)" : "", local ? " LOCAL" : "", global ? " GLOBAL" : "",
		        NGFlepSecretCounterStatus(), strength, (int32_t)item, status);
		fflush(stderr);
	}
	return true;
}

// ---------------------------------------------------------------------------
// Plugin_FlexiblePatcher (log 1127) - the layout is in the header
// ---------------------------------------------------------------------------

static const char *const FP_DLL = "Plugin_FlexiblePatcher.dll";
static const int32_t FP_LOCAL_BYTES = 28;
static const int32_t FP_REST_AT = 14;   // the fields after the secrets counter and the earthquake
// MY_DATA bytes 14..27 as the plugin's cbInitLoadNewLevel leaves them (DLL 0x10013830): LaraElectric 0,
// LaraElectricIndex -1, HeadlightIndex -1, SubMaximumVelocity 0x400000, SubWakeVehicle -1,
// TRNGCustHairOverride 0, LaraBreath 0.
static const uint8_t FP_REST_LEVEL_START[FP_LOCAL_BYTES - FP_REST_AT] = {0x00, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00,
                                                                          0x40, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00};
static uint8_t fp_rest[FP_LOCAL_BYTES - FP_REST_AT] = {0x00, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00,
                                                       0x40, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00};
static int32_t fp_state = -1;   // -1 unread, 0 nothing written, 1 written and read

int32_t NGFlexPatcherNumber() {
	return NGTrngPluginNumber(FP_DLL);
}

// The build Easter Gardens ships (375,296 bytes, md5 6f1c71a2, version 20): its save routine, its load
// routine's test and its hand-written GLOBAL token.
static bool fp_build_matches(const std::vector<uint8_t> &dll) {
	// pcbSaveMyData 0x10013676: the first five of the eleven variables, read in MY_DATA's order from the
	// exe's patch area (0x902474, 0x902140, 0x902B10, 0x902418, 0x904FC9 ...)
	static const int16_t save[] = {0xA1, 0x74, 0x24, 0x90, 0x00, 0x8B, 0x0D, 0x40, 0x21, 0x90, 0x00, 0x0F,
	                               0xB7, 0x15, 0x10, 0x2B, 0x90, 0x00, 0x89, 0x45, 0xE4, 0xA1, 0x18, 0x24,
	                               0x90, 0x00, 0x89, 0x4D, 0xE8, 0x0F, 0xB6, 0x0D, 0xC9, 0x4F, 0x90, 0x00};
	// pcbLoadMyData 0x10013750: `cmp [Heap.Size], 1Ch; ja` - the 28 bytes at once, or none
	static const int16_t load[] = {0x83, 0x3D, -1, -1, -1, -1, 0x1C, 0x77};
	// cbSaveMyData 0x10016912: {3, 3} and the GLOBAL byte
	static const int16_t global[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, -1, -1, -1, -1,
	                                 0x88, 0x54, 0x70, 0x04};
	return NGPluginDllHas(dll, save, sizeof(save) / sizeof(save[0])) &&
	       NGPluginDllHas(dll, load, sizeof(load) / sizeof(load[0])) &&
	       NGPluginDllHas(dll, global, sizeof(global) / sizeof(global[0]));
}

bool NGFlexPatcherDataWritable() {
	if (fp_state >= 0)
		return fp_state > 0;
	fp_state = 0;
	if (!ng_script_is_trng || NGFlexPatcherNumber() <= 0)
		return false;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(FP_DLL, dll) || !fp_build_matches(dll)) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "FlexiblePatcher: Plugin_FlexiblePatcher.dll is a build whose save routine the "
		      "port does not know - its chunk 0x8046 is neither written nor read");
		return false;
	}
	fp_state = 1;
	NGLog(NG_LOG_TYPE_PRINT, "FlexiblePatcher: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL 28 bytes: the secrets "
	      "counter's switch, the earthquake, the electricity, the headlight, the hair, the submarine)",
	      NGFlexPatcherNumber());
	return true;
}

void NGFlexPatcherLevelStart() {
	memcpy(fp_rest, FP_REST_LEVEL_START, sizeof(fp_rest));
	SubmarineLevelStart();
}

// The electricity (+14, +15), the headlight (+17) and the hair (+25) run since log 1311, the submarine (+19, +23, +27) since log 1317:
// their bytes are the live state.
static void fp_rest_from_state() {
	NG_FLEP_TRIGGER_STATE s;
	NGFlepTriggersGetState(&s);
	const uint16_t electric = (uint16_t)s.electric_index, headlight = (uint16_t)s.headlight_index;
	fp_rest[0] = (uint8_t)s.electric;
	fp_rest[1] = (uint8_t)electric;
	fp_rest[2] = (uint8_t)(electric >> 8);
	fp_rest[3] = (uint8_t)headlight;
	fp_rest[4] = (uint8_t)(headlight >> 8);
	fp_rest[11] = (uint8_t)(s.hair_hidden != 0);
	fp_rest[12] = 0;
	SUBMARINE_STATE sub;
	SubmarineGetState(&sub);
	for (int32_t i = 0; i < 4; i++)
		fp_rest[5 + i] = (uint8_t)((uint32_t)sub.max_speed >> (8 * i));
	fp_rest[9] = (uint8_t)sub.wake_item;
	fp_rest[10] = (uint8_t)((uint16_t)sub.wake_item >> 8);
	fp_rest[13] = sub.breath;
}

static void fp_state_from_rest() {
	NG_FLEP_TRIGGER_STATE s;
	s.electric = (int8_t)fp_rest[0];
	s.electric_index = (int16_t)get16(fp_rest + 1);
	s.headlight_index = (int16_t)get16(fp_rest + 3);
	s.hair_hidden = (uint16_t)get16(fp_rest + 11);
	NGFlepTriggersSetState(&s);
	const SUBMARINE_STATE sub = { (int32_t)get32(fp_rest + 5), (int16_t)get16(fp_rest + 9), fp_rest[13] };
	SubmarineSetState(&sub);
}

static void fp_debug(const char *what, uint32_t number, bool local, bool global) {
	int32_t strength = 0, status = 0;
	int16_t item = -1;
	NGFlepQuakeGetState(&strength, &item, &status);
	fprintf(stderr, "FLEXIBLEPATCHER_SAVEDATA: %s plugin %u%s%s; secrets counter %d, quake strength %d item %d status %d; "
	        "electric %d index %d, headlight %d, sub velocity 0x%x vehicle %d, hair override %u, breath %u\n",
	        what, number, local ? " LOCAL" : "", global ? " GLOBAL" : "", NGFlepSecretCounterStatus(), strength,
	        (int32_t)item, status, (int8_t)fp_rest[0], (int16_t)get16(fp_rest + 1), (int16_t)get16(fp_rest + 3),
	        get32(fp_rest + 5), (int16_t)get16(fp_rest + 9), get16(fp_rest + 11), (uint32_t)fp_rest[13]);
	fflush(stderr);
}

int32_t NGFlexPatcherDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGFlexPatcherDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGFlexPatcherNumber());
	if (with_local) {
		int32_t strength = 0, status = 0;
		int16_t item = -1;
		NGFlepQuakeGetState(&strength, &item, &status);
		put32(block, (uint32_t)NGFlepSecretCounterStatus());
		put32(block, (uint32_t)strength);
		put16(block, (uint16_t)item);
		put32(block, (uint32_t)status);
		fp_rest_from_state();
		block.insert(block.end(), fp_rest, fp_rest + sizeof(fp_rest));
		NGPluginAppendToken(w, 2, block);
		w.push_back(3);   // the progressive actions: none (the plugin creates none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);   // {3, 3, byte}: the template's GLOBAL byte, which nothing sets
		w.push_back(3);
		w.push_back(0);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_FLEXIBLEPATCHER_SAVEDATA"))
		fp_debug("write", w[0], with_local, with_global);
	return (int32_t)w.size();
}

// Values the plugin's code can produce - they tell its LOCAL block from another plugin's of the same
// size: the switch and the strength from a 16-bit Timer / Current Value, the status 0 or 1, an item
// index or -1, the electricity's step 0..16, a table index or -1, the hair switch 0 or 1.
static bool fp_values_plausible(const uint8_t *p) {
	const int32_t strength = (int32_t)get32(p + 4);
	return get32(p) <= 0xffff && strength <= 0 && strength >= -0xffff && (int16_t)get16(p + 8) >= -1 &&
	       get32(p + 10) <= 1 && p[14] <= 16 && (int16_t)get16(p + 15) >= -1 && (int16_t)get16(p + 17) >= -1 &&
	       (int16_t)get16(p + 23) >= -1 && get16(p + 25) <= 1;
}

bool NGReadFlexPatcherData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGFlexPatcherDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	const uint8_t *local = nullptr;
	bool global = false;
	uint32_t global_byte = 0;
	uint32_t actions = 0;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2) {
			if (t.bytes != FP_LOCAL_BYTES)
				return false;
			local = (const uint8_t *)t.data;
		} else if (t.tag == 3) {
			if (t.bytes != 2)
				return false;
			global = true;
			global_byte = t.data[0] & 0xff;   // the high byte is the original's heap junk
		} else if (t.tag == 1 && t.bytes >= 2) {
			actions = t.data[0];
		}
	}
	if (!local && !global)
		return false;
	if (local && !fp_values_plausible(local)) {
		NGLog(NG_LOG_TYPE_NOTE, "FlexiblePatcher: a chunk 0x8046 with the plugin's token sizes but values its code cannot "
		      "produce (plugin %u in the save) - not read as FlexiblePatcher's", (uint32_t)words[0]);
		return false;
	}
	if (!local && words[0] != NGFlexPatcherNumber())
		return false;   // a lone one-byte GLOBAL token is the template's form of many plugins: ours only by number

	if (local) {
		// pcbLoadMyData: all 28 bytes (the block is exactly the size its pReadMyData asks for).
		NGFlepSetSecretCounterStatus((int32_t)get32(local));
		NGFlepQuakeSetState((int32_t)get32(local + 4), (int16_t)get16(local + 8), (int32_t)get32(local + 10));
		memcpy(fp_rest, local + FP_REST_AT, sizeof(fp_rest));
		fp_state_from_rest();
	}
	if (global_byte) {
		// The template's GLOBAL byte: no code of the plugin reads it or makes anything but 0 - written 0
		// (docs/deliberate-deviations.md, the template bytes).
		NGLog(NG_LOG_TYPE_PRINT, "FlexiblePatcher: the save holds GLOBAL byte %u - no code of the plugin reads it or makes anything "
		      "but 0; the port writes 0", global_byte);
	}
	if (actions) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "FlexiblePatcher: a save holds %u progressive action(s) of the plugin, which creates none - not read", actions);
	}
	const int32_t here = NGFlexPatcherNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_FLEXIBLEPATCHER_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "FlexiblePatcher: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_FLEXIBLEPATCHER_SAVEDATA"))
		fp_debug(hub_block ? "read (hub block)" : "read", words[0], local != nullptr, global);
	return true;
}

#include "../tomb4/pch.h"
#include "save_edit.h"
#include "../specific/platform.h"
#include "../specific/function_stubs.h"
#include "../game/gameflow.h"
#include "../game/savegame.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_savegame.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_default_font.h"
#include <cstddef>
#include <string>
#include <vector>

// The game manager's savegame editor (log 1291): Lara's supplies in a savegame - medipacks, flares and
// ammunition - read, and changed in a COPY of the file. No window, no level, no folder: the program reads the
// script and the game's manifest as INFO=json does, answers on stdout in one line and ends.
//
//   tomb4plus PATH=<game>/ SAVE=info      T4P_SAVE_FILE=<a savegame file>
//   tomb4plus PATH=<game>/ SAVE=edit      T4P_SAVE_FILE=<a savegame file> T4P_SAVE_OUT=<a file that is not there>
//                                         T4P_SAVE_SET="small_medipack=5,flares=-1,..."
//
// The files are named in the ENVIRONMENT, not as arguments: the argument table finds "PATH" with strstr, and a
// savegame's path can hold any word.
//
// What the counts are: fourteen int16 of the classic struct's Lara record (LEGACY_SAVEGAME_LARA_INFO), the same
// fields in a save of the Windows original. -1 is the game's "unlimited". The shotgun's two are kept in sixths
// of a shell (a pickup of six shells adds 36) and are shown and set in shells - unless the game's FLEP patch
// "Shotgun 6x Divider OFF" is on, as the inventory does it (newinv.cpp).
//
// What SAVE=edit writes is the file it read with these bytes changed and nothing else:
//   * the two bytes of each count that was given a new value,
//   * the classic struct's checksum byte, so that the byte sum is 0 again (CreateCheckSum's rule),
//   * in a TRNG save, the bytes of TRNG's own copy of the inventory (chunk 0x8014, log 953) that stand for the
//     changed ones - so the file is what TRNG would have written with these counts.
// The header (level name, save counter, play time), every level's data and the NG block stay as they were, so
// nothing of the game's state moves: it is the save the player made, with other supplies.
//
// Lara's HEALTH is not here. It is a field of her item in the level's part of the save, which only a loaded
// level can find; a medipack does the same in the game.
//
// A game with Settings= SET_BLIND_SAVEGAMES is left alone: its author protects the saves against exactly this
// (TRNG scrambles them and crashes on an edited one; this port refuses one, log 953). SAVE=info still reads
// such a save; SAVE=edit refuses.

int32_t platform_save_mode = 0;

namespace {

struct SupplyField {
	const char* key;
	size_t offset;        // in LEGACY_SAVEGAME_INFO
	int32_t text;         // the game's own name for it (TXT_ id)
	ptrdiff_t carried;    // offset of the weapon's "carried" byte, -1 for a supply
	bool shells;          // kept in sixths
};

#define T4P_LARA_FIELD(member) (offsetof(LEGACY_SAVEGAME_INFO, Lara) + offsetof(LEGACY_SAVEGAME_LARA_INFO, member))

const SupplyField kFields[] = {
	{ "small_medipack",     T4P_LARA_FIELD(num_small_medipack),  TXT_Small_Medipack,              -1, false },
	{ "large_medipack",     T4P_LARA_FIELD(num_large_medipack),  TXT_Large_Medipack,              -1, false },
	{ "flares",             T4P_LARA_FIELD(num_flares),          TXT_Flares,                      -1, false },
	{ "pistols_ammo",       T4P_LARA_FIELD(num_pistols_ammo),    TXT_Pistol_Ammo,                 (ptrdiff_t)T4P_LARA_FIELD(pistols_type_carried), false },
	{ "uzi_ammo",           T4P_LARA_FIELD(num_uzi_ammo),        TXT_Uzi_Ammo,                    (ptrdiff_t)T4P_LARA_FIELD(uzis_type_carried), false },
	{ "revolver_ammo",      T4P_LARA_FIELD(num_revolver_ammo),   TXT_Revolver_Ammo,               (ptrdiff_t)T4P_LARA_FIELD(sixshooter_type_carried), false },
	{ "shotgun_normal",     T4P_LARA_FIELD(num_shotgun_ammo1),   TXT_Shotgun_Normal_Ammo,         (ptrdiff_t)T4P_LARA_FIELD(shotgun_type_carried), true },
	{ "shotgun_wideshot",   T4P_LARA_FIELD(num_shotgun_ammo2),   TXT_Shotgun_Wideshot_Ammo,       (ptrdiff_t)T4P_LARA_FIELD(shotgun_type_carried), true },
	{ "grenade_normal",     T4P_LARA_FIELD(num_grenade_ammo1),   TXT_Grenadegun_Normal_Ammo,      (ptrdiff_t)T4P_LARA_FIELD(grenade_type_carried), false },
	{ "grenade_super",      T4P_LARA_FIELD(num_grenade_ammo2),   TXT_Grenadegun_Super_Ammo,       (ptrdiff_t)T4P_LARA_FIELD(grenade_type_carried), false },
	{ "grenade_flash",      T4P_LARA_FIELD(num_grenade_ammo3),   TXT_Grenadegun_Flash_Ammo,       (ptrdiff_t)T4P_LARA_FIELD(grenade_type_carried), false },
	{ "crossbow_normal",    T4P_LARA_FIELD(num_crossbow_ammo1),  TXT_Crossbow_Normal_Ammo,        (ptrdiff_t)T4P_LARA_FIELD(crossbow_type_carried), false },
	{ "crossbow_poison",    T4P_LARA_FIELD(num_crossbow_ammo2),  TXT_Crossbow_Poison_Ammo,        (ptrdiff_t)T4P_LARA_FIELD(crossbow_type_carried), false },
	{ "crossbow_explosive", T4P_LARA_FIELD(num_crossbow_ammo3),  TXT_Crossbow_Explosive_Ammo,     (ptrdiff_t)T4P_LARA_FIELD(crossbow_type_carried), false },
};
const int32_t kFieldCount = (int32_t)(sizeof(kFields) / sizeof(kFields[0]));

const size_t kHeaderBytes = 87;
const size_t kChecksumOffset = offsetof(LEGACY_SAVEGAME_INFO, Checksum);

// The copy of TRNG covers the whole of these fourteen counts; the editor's rule for it rests on that.
static_assert(T4P_LARA_FIELD(num_small_medipack) >= NG_TAMPER_COPY_FIRST &&
              T4P_LARA_FIELD(num_crossbow_ammo3) + 2 <= NG_TAMPER_COPY_FIRST + NG_TAMPER_COPY_BYTES,
              "the supply counts lie inside TRNG's tamper copy (chunk 0x8014)");

int32_t fail(const std::string& why) {
	printf("T4P_INFO_JSON: {\"info\":1,\"error\":%s}\n", platform_json_string(why.c_str()).c_str());
	fflush(stdout);
	return 1;
}

int16_t read16(const uint8_t* bytes, size_t at) {
	return (int16_t)(uint16_t)(bytes[at] | (bytes[at + 1] << 8));
}

int32_t divider(const SupplyField& field) {
	return field.shells && !NGFlepExePatches()->inv_shotgun_no_divider ? 6 : 1;
}

// A savegame file as SAVE=info and SAVE=edit see it.
struct SaveFile {
	std::vector<uint8_t> bytes;       // the whole file
	LEGACY_SAVEGAME_INFO info;        // its classic struct, in order, the tail zeroed when the file's is shorter
	size_t classic_bytes = 0;         // how much of the struct the file holds
	bool blind = false;               // written in TRNG's SET_BLIND_SAVEGAMES order
	int32_t copy_differing = -1;      // TRNG's tamper copy: -1 none, else how many of its bytes differ
	long copy_offset = -1;
};

// Reads the file, by the engine's own readers. An empty text = read.
std::string read_save(const char* path, SaveFile* out) {
	FILE* file = platform_fopen(path, "rb");
	if (!file)
		return std::string("The savegame file cannot be opened: ") + path;

	std::string problem;
	do {
		if (fseek(file, 0, SEEK_END) != 0) {
			problem = "The savegame file cannot be read.";
			break;
		}
		const long size = ftell(file);
		if (size < (long)(kHeaderBytes + kChecksumOffset + 1) || size > 64 * 1024 * 1024) {
			problem = "This file is not a savegame (its size is " + std::to_string(size) + " bytes).";
			break;
		}
		out->bytes.resize((size_t)size);
		if (fseek(file, 0, SEEK_SET) != 0 || fread(out->bytes.data(), 1, out->bytes.size(), file) != out->bytes.size()) {
			problem = "The savegame file cannot be read.";
			break;
		}
		if (fseek(file, (long)kHeaderBytes, SEEK_SET) != 0 || !ReadLegacySavegameStruct(file, &out->info)) {
			problem = "This file is not a savegame the game can read.";
			break;
		}
		out->classic_bytes = (size_t)LastLegacySavegameStructSize();
		if (out->classic_bytes > sizeof(LEGACY_SAVEGAME_INFO))
			out->classic_bytes = sizeof(LEGACY_SAVEGAME_INFO);

		const uint8_t* s = (const uint8_t*)&out->info;
		size_t first_set = 0;
		while (first_set < sizeof(out->info) && !s[first_set])
			first_set++;
		if (first_set == sizeof(out->info) || !CheckSumValid((char*)&out->info)) {
			problem = "This file is not a savegame the game can read (the game shows it as an empty slot).";
			break;
		}
		out->blind = NGSavegameFileIsBlind(file, size);
		out->copy_differing = NGSavegameTamperCopyDiffering(file, &out->info, &out->copy_offset);
	} while (false);

	fclose(file);
	return problem;
}

std::string supplies_json(const SaveFile& save) {
	const uint8_t* s = (const uint8_t*)&save.info;
	std::string out = "[";
	for (int32_t i = 0; i < kFieldCount; i++) {
		const SupplyField& field = kFields[i];
		const int32_t raw = read16(s, field.offset);
		const int32_t by = divider(field);
		if (i)
			out += ',';
		out += std::string("{\"key\":\"") + field.key + "\"";
		out += ",\"name\":" + NGGameTextJson(GetFixedStringForTextID(field.text));
		// -1 is the game's "unlimited"; any other negative count is shown as it is.
		out += ",\"value\":" + std::to_string(raw < 0 ? raw : raw / by);
		out += ",\"raw\":" + std::to_string(raw);
		out += ",\"per\":" + std::to_string(by);
		out += ",\"most\":" + std::to_string(32767 / by);
		if (field.carried >= 0)
			out += std::string(",\"carried\":") + ((s[field.carried] & 1) ? "true" : "false");
		out += "}";
	}
	return out + "]";
}

std::string save_json(const SaveFile& save) {
	const int32_t level = save.info.CurrentLevel & 0x7F;
	std::string out = "{\"level\":" + std::to_string(level);
	const bool known = level > 0 && level < Gameflow->nLevels;
	out += ",\"level_name\":" + (known ? NGGameTextJson(GetCustomStringForTextID(gfLevelNames[level])) : std::string("null"));
	out += std::string(",\"trng\":") + (ng_script_is_trng ? "true" : "false");
	out += std::string(",\"protected\":") + (NGSavegameProtectsItsSaves() || save.blind ? "true" : "false");
	// What TRNG's own copy of the inventory says of the file: null without one.
	out += ",\"copy\":" + (save.copy_differing < 0 ? std::string("null") : std::to_string(save.copy_differing));
	out += ",\"supplies\":" + supplies_json(save);
	return out + "}";
}

int32_t run_info(const char* path) {
	SaveFile save;
	const std::string problem = read_save(path, &save);
	if (!problem.empty())
		return fail(problem);
	printf("T4P_INFO_JSON: {\"info\":1,\"save\":%s}\n", save_json(save).c_str());
	fflush(stdout);
	return 0;
}

struct Change {
	int32_t field;
	int32_t raw;
};

// "key=value,key=value" into changes; an empty text = understood.
std::string parse_set(const char* text, std::vector<Change>* out) {
	const std::string all = text ? text : "";
	size_t at = 0;
	while (at < all.size()) {
		size_t end = all.find(',', at);
		if (end == std::string::npos)
			end = all.size();
		const std::string entry = all.substr(at, end - at);
		at = end + 1;
		if (entry.empty())
			continue;
		const size_t equals = entry.find('=');
		if (equals == std::string::npos || equals == 0 || equals + 1 >= entry.size())
			return "'" + entry + "' is not of the form name=count.";
		const std::string key = entry.substr(0, equals), number = entry.substr(equals + 1);
		int32_t field = -1;
		for (int32_t i = 0; i < kFieldCount; i++) {
			if (key == kFields[i].key)
				field = i;
		}
		if (field < 0)
			return "'" + key + "' is not a supply the editor knows.";
		for (const Change& change : *out) {
			if (change.field == field)
				return "'" + key + "' is named twice.";
		}
		char* rest = nullptr;
		const long value = strtol(number.c_str(), &rest, 10);
		if (!rest || *rest || number.size() > 6)
			return "'" + number + "' is not a count.";
		const int32_t by = divider(kFields[field]);
		if (value < -1 || value > 32767 / by)
			return "The count for '" + key + "' must be -1 (unlimited) or 0 to " + std::to_string(32767 / by) + ".";
		out->push_back({ field, value < 0 ? -1 : (int32_t)value * by });
	}
	if (out->empty())
		return "No count was given (T4P_SAVE_SET).";
	return "";
}

int32_t run_edit(const char* path, const char* out_path, const char* set) {
	if (!out_path || !*out_path)
		return fail("No file was named for the changed savegame (T4P_SAVE_OUT).");

	std::vector<Change> changes;
	std::string problem = parse_set(set, &changes);
	if (!problem.empty())
		return fail(problem);

	SaveFile save;
	problem = read_save(path, &save);
	if (!problem.empty())
		return fail(problem);
	if (NGSavegameProtectsItsSaves() || save.blind) {
		return fail("The author of this game protects its savegames against changes made outside the game "
		            "(TRNG's Settings= SET_BLIND_SAVEGAMES), so the editor leaves them as they are.");
	}
	if (save.classic_bytes < kFields[kFieldCount - 1].offset + 2 || save.classic_bytes <= kChecksumOffset)
		return fail("This savegame is too short to hold Lara's supplies.");
	// Not blind, so the file holds the struct in order: byte N of the struct is byte 87 + N of the file.
	if (memcmp(save.bytes.data() + kHeaderBytes, &save.info, save.classic_bytes) != 0)
		return fail("This savegame's classic part is not in the order the editor expects.");

	if (FILE* there = platform_fopen(out_path, "rb")) {
		fclose(there);
		return fail(std::string("There is a file already where the changed savegame was to go: ") + out_path);
	}

	uint8_t* s = (uint8_t*)&save.info;
	uint8_t* f = save.bytes.data();
	std::string changed = "[";
	int32_t bytes_changed = 0;
	bool copy_kept = false;
	for (const Change& change : changes) {
		const SupplyField& field = kFields[change.field];
		const int32_t before = read16(s, field.offset);
		if (changed.size() > 1)
			changed += ',';
		changed += std::string("{\"key\":\"") + field.key + "\",\"from\":" + std::to_string(before) +
		           ",\"to\":" + std::to_string(change.raw) + "}";
		const uint8_t bytes[2] = { (uint8_t)(change.raw & 0xff), (uint8_t)((change.raw >> 8) & 0xff) };
		for (size_t k = 0; k < 2; k++) {
			const size_t at = field.offset + k;
			if (s[at] == bytes[k])
				continue;
			s[at] = bytes[k];
			f[kHeaderBytes + at] = bytes[k];
			bytes_changed++;
			// TRNG's copy: byte i stands for struct byte 0x112 + i, plus i. Only the bytes that stand for
			// a changed one are written, so a copy that differed elsewhere keeps differing there.
			if (save.copy_offset >= 0 && at >= NG_TAMPER_COPY_FIRST && at < NG_TAMPER_COPY_FIRST + NG_TAMPER_COPY_BYTES) {
				const size_t i = at - NG_TAMPER_COPY_FIRST;
				f[(size_t)save.copy_offset + i] = (uint8_t)(bytes[k] + i);
				copy_kept = true;
			}
		}
	}
	changed += "]";

	// The checksum, as CreateCheckSum makes it: the struct's bytes sum to 0.
	s[kChecksumOffset] = 0;
	int8_t sum = 0;
	for (size_t i = 0; i < sizeof(LEGACY_SAVEGAME_INFO); i++)
		sum += (int8_t)s[i];
	s[kChecksumOffset] = (uint8_t)(-sum);
	f[kHeaderBytes + kChecksumOffset] = s[kChecksumOffset];

	// Written beside its place and renamed, as S_SaveGame writes a save.
	const std::string temp_path = std::string(out_path) + ".tmp";
	FILE* out = fopen(temp_path.c_str(), "wb");
	if (!out)
		return fail("The changed savegame cannot be written: " + temp_path);
	bool written = fwrite(f, 1, save.bytes.size(), out) == save.bytes.size();
	written = written && !ferror(out);
	written = (fclose(out) == 0) && written;
	if (!written || rename(temp_path.c_str(), out_path) != 0) {
		remove(temp_path.c_str());
		return fail(std::string("The changed savegame could not be written: ") + out_path);
	}

	// Read back as the game will read it: the counts asked for, a checksum that holds, and TRNG's copy no
	// further from the struct than it was.
	SaveFile check;
	problem = read_save(out_path, &check);
	if (problem.empty()) {
		for (const Change& change : changes) {
			if (read16((const uint8_t*)&check.info, kFields[change.field].offset) != change.raw)
				problem = "The changed savegame does not read back with the counts asked for.";
		}
		if (check.copy_differing != save.copy_differing)
			problem = "The changed savegame's inventory copy does not read back as before.";
	}
	if (!problem.empty()) {
		remove(out_path);
		return fail(problem);
	}

	printf("T4P_INFO_JSON: {\"info\":1,\"edited\":{\"changes\":%s,\"bytes\":%d,\"copy\":%s},\"save\":%s}\n",
	       changed.c_str(), bytes_changed, copy_kept ? "true" : "false", save_json(check).c_str());
	fflush(stdout);
	return 0;
}

}   // namespace

int32_t T4PSaveEditRun() {
	const char* path = T4P_GETENV("T4P_SAVE_FILE");
	if (!path || !*path)
		return fail("No savegame file was named (T4P_SAVE_FILE).");
	if (platform_save_mode == 2)
		return run_edit(path, T4P_GETENV("T4P_SAVE_OUT"), T4P_GETENV("T4P_SAVE_SET"));
	return run_info(path);
}

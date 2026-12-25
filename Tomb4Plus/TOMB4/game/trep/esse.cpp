#include "../../tomb4/pch.h"

#include "esse.h"
#include "furr.h"
#include "trep_extras.h"
#include "../trng/trng_flep_image.h"
#include "../trng/trng_flep_patches.h"
#include "../trng/trng_script_parser.h"
#include "../gameflow.h"
#include "../objects.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/mod_config.h"

// eSSe (log 785). The exe's routine is 0xC42010..0xC42A39 in AoD Redux and,
// byte for byte, in Himalayan Mysteries: record = SCRIPT2.DAT + 5 + level *
// dword[SCRIPT2.DAT + 1] (level = S_LoadLevelFile's number, 0xFF read as 0),
// then one `mov [exe address],<record field>` after the other - the table
// below, taken from the routine's disassembly - 25 item names copied over
// language strings, the TREP bar's numbers, and a few instructions switched
// by flags (the two-block platform's direction, the motorbike's headlight,
// grenade and crossbow behaviours), which are NOT followed here: every such
// flag has its default in the two installed games' records, or the engine
// has no reader for the instruction.
//
// The field names are the eSSe tool's (tomb4_feature_extractor/esse.py).
//
// T4Larson's exes (Henschel Mysteries, The Jerusalem Project; log 1299) have the same routine with one
// difference: the record is the one of the level of the SCRIPT (0xC42019 `mov dl,[7FD170h]`), where the first
// two games take S_LoadLevelFile's file number - the same file can be two levels with two records. Their
// records are longer, 3392 bytes; what follows the first 2791 is read by a routine of T4Larson's own
// (0xC49600): TrepExtrasEsseTail, log 1300.

#define ESSE_RECORD_SIZE 2791   // what the routine reads; the file says how long a record is

struct ESSE_MOVE {
	uint32_t va;
	uint8_t width;
	uint16_t offset;
};

static const ESSE_MOVE esse_moves[] = {
	{ 0x402CD5, 1, 813 }, { 0x4031C8, 1, 814 }, { 0x4033C0, 1, 815 }, { 0x403BAF, 1, 816 }, { 0x405DA6, 1, 820 },
	{ 0x40718F, 1, 826 }, { 0x407E44, 1, 824 }, { 0x40AD3E, 1, 817 }, { 0x40C4CC, 1, 818 }, { 0x40C9FE, 1, 810 },
	{ 0x40D803, 1, 811 }, { 0x40DBDF, 2, 62 }, { 0x40E10B, 1, 828 }, { 0x40EDA8, 1, 825 }, { 0x40F18C, 1, 819 },
	{ 0x4110BC, 2, 831 }, { 0x411285, 2, 833 }, { 0x412368, 1, 821 }, { 0x41257E, 1, 822 }, { 0x412D2E, 2, 829 },
	{ 0x4133B1, 1, 827 }, { 0x413A9F, 2, 745 }, { 0x413AEF, 2, 747 }, { 0x413B02, 2, 747 }, { 0x413E69, 2, 86 },
	{ 0x413F3E, 2, 88 }, { 0x414481, 1, 42 }, { 0x414E93, 1, 93 }, { 0x415773, 1, 81 }, { 0x415BF6, 4, 2786 },
	{ 0x415C16, 1, 754 }, { 0x415C47, 1, 755 }, { 0x416135, 2, 84 }, { 0x416190, 2, 82 }, { 0x41C0C6, 1, 823 },
	{ 0x428D78, 1, 41 }, { 0x428EEE, 1, 40 }, { 0x428F73, 1, 51 }, { 0x429305, 2, 65 }, { 0x42933B, 2, 62 },
	{ 0x429363, 1, 59 }, { 0x429380, 1, 60 }, { 0x429399, 1, 61 }, { 0x429676, 1, 64 }, { 0x42A092, 2, 52 },
	{ 0x42A0A9, 1, 56 }, { 0x42A0B5, 1, 57 }, { 0x42A0BD, 1, 58 }, { 0x42B2FC, 1, 55 }, { 0x42BA50, 1, 39 },
	{ 0x430960, 1, 23 }, { 0x4321D0, 2, 756 }, { 0x43573D, 1, 33 }, { 0x435741, 1, 34 }, { 0x435745, 1, 35 },
	{ 0x435749, 1, 30 }, { 0x43574D, 1, 31 }, { 0x435751, 1, 32 }, { 0x435766, 1, 37 }, { 0x43585B, 1, 36 },
	{ 0x435869, 1, 38 }, { 0x43F200, 1, 812 }, { 0x4558BC, 1, 28 }, { 0x45651D, 1, 94 }, { 0x456A3B, 1, 45 },
	{ 0x456A3D, 1, 44 }, { 0x456A42, 1, 43 }, { 0x456A47, 1, 46 }, { 0x45B3D8, 2, 49 }, { 0x45B411, 2, 47 },
	{ 0x45B770, 2, 758 }, { 0x45B804, 2, 808 }, { 0x45B99A, 2, 782 }, { 0x45BB30, 2, 760 }, { 0x45BD1D, 2, 762 },
	{ 0x45BEFF, 2, 764 }, { 0x45BFE9, 2, 766 }, { 0x45C087, 2, 768 }, { 0x45C105, 2, 770 }, { 0x45C167, 2, 772 },
	{ 0x45C21C, 2, 774 }, { 0x45C28D, 2, 776 }, { 0x45C33D, 2, 778 }, { 0x45C3F7, 2, 784 }, { 0x45C4A3, 2, 786 },
	{ 0x45C54F, 2, 788 }, { 0x45C5FE, 2, 780 }, { 0x45C69E, 2, 790 }, { 0x45C74E, 2, 792 }, { 0x45C7E9, 2, 794 },
	{ 0x45C86C, 2, 796 }, { 0x45C911, 2, 798 }, { 0x45C9A4, 2, 800 }, { 0x45CA03, 2, 802 }, { 0x45CB54, 2, 804 },
	{ 0x45CBB9, 2, 806 }, { 0x46C8B3, 4, 843 }, { 0x47E16E, 1, 29 }, { 0x48B121, 1, 92 }, { 0x48B122, 1, 91 },
	{ 0x48B123, 1, 90 }, { 0x4AB871, 1, 11 }, { 0x4AB874, 2, 69 }, { 0x4AB876, 1, 9 }, { 0x4AB877, 1, 10 },
	{ 0x4AB878, 1, 12 }, { 0x4AB897, 1, 19 }, { 0x4AB89A, 2, 73 }, { 0x4AB89C, 1, 17 }, { 0x4AB89D, 1, 18 },
	{ 0x4AB89E, 1, 20 }, { 0x4AB8BD, 1, 15 }, { 0x4AB8C0, 2, 71 }, { 0x4AB8C2, 1, 13 }, { 0x4AB8C3, 1, 14 },
	{ 0x4AB8C4, 1, 16 }, { 0x4AB8E6, 2, 75 }, { 0x4AB8E8, 1, 21 }, { 0x4AB8EA, 1, 22 }, { 0x4AB90A, 2, 77 },
	{ 0x4AB932, 2, 79 }, { 0x4AB934, 1, 54 }, { 0x4B2498, 4, 4 }, { 0x4B249C, 4, 0 },};

static uint8_t *esse_file;          // SCRIPT2.DAT
static size_t esse_size;
static int32_t esse_levels;         // byte 0
static size_t esse_stride;          // dword 1
static bool esse_by_level;          // T4Larson's: the record of the script's level, not of the file's number
static bool esse_looked;
static const uint8_t *esse_record;  // the level being loaded
static bool esse_hooked;            // the exe image carries the loader's hook
static char esse_loading_picture[41];

static bool EsseHaveFile() {
	if (!esse_looked) {
		esse_looked = true;

		// A TRNG game does not run this exe routine.
		if (ng_script_is_trng)
			return false;

		char *data = NULL;
		size_t size = T4PLoadFileAtRelativePath("SCRIPT2.DAT", &data);

		if (data && size >= 5 + ESSE_RECORD_SIZE) {
			uint32_t record_size;
			memcpy(&record_size, data + 1, 4);

			if (record_size >= ESSE_RECORD_SIZE && record_size < 0x10000 && (uint8_t)data[0] >= 1 &&
			    size >= 5 + (size_t)(uint8_t)data[0] * record_size) {
				esse_stride = record_size;
				esse_file = (uint8_t *)data;
				esse_size = size;
				esse_levels = (uint8_t)data[0];
				data = NULL;
			} else {
				Log(1, "eSSe: SCRIPT2.DAT has a layout this engine does not know (record size %u, %u levels, %u bytes) - ignored",
				    record_size, (uint32_t)(uint8_t)data[0], (uint32_t)size);
			}
		}

		if (data)
			SYSTEM_FREE(data);
	}

	return esse_file != NULL;
}

void EssePatchImage(NG_FLEP_IMAGE *image) {
	// `jmp 0xC42010` over the start of S_LoadLevelFile: the loader this table
	// was read from. Another build of it would have another target.
	static const uint8_t hook[5] = { 0xE9, 0xE8, 0xD4, 0x7C, 0x00 };
	const uint8_t *p = image->At(0x474B23, 5);

	esse_hooked = p && memcmp(p, hook, 5) == 0;

	static const uint8_t by_level[6] = { 0x8A, 0x15, 0x70, 0xD1, 0x7F, 0x00 };   // mov dl,[7FD170h]
	const uint8_t *index = image->At(0xC42019, 6);
	esse_by_level = esse_hooked && index && memcmp(index, by_level, 6) == 0;

	if (!esse_hooked || !esse_record)
		return;

	for (size_t i = 0; i < sizeof(esse_moves) / sizeof(esse_moves[0]); i++) {
		const ESSE_MOVE *m = &esse_moves[i];
		uint8_t *dst = (uint8_t *)image->At(m->va, m->width);

		if (dst)
			memcpy(dst, esse_record + m->offset, m->width);
	}
}

// `lstrcpyA(language string, record + offset)` - 25 of them. The game's
// language file holds placeholders made to be overwritten ("Pistolssssss...",
// 25 characters), and the copy is kept inside the placeholder's length here.
static void EsseCopyName(int32_t string_index, int32_t offset) {
	if (!gfStringOffset || !gfStringWad || string_index >= gfNumStandardStrings)
		return;

	// The room is the placeholder's length as it was BEFORE the first copy.
	static uint8_t rooms[128];
	char *dst = gfStringWad + gfStringOffset[string_index];
	const char *src = (const char *)esse_record + offset;

	if (string_index >= 128)
		return;

	if (!rooms[string_index]) {
		size_t len = strlen(dst);
		rooms[string_index] = (uint8_t)(len > 255 ? 255 : len < 1 ? 1 : len);
	}

	size_t room = rooms[string_index], n = 0;

	while (n < room && n < 25 && src[n])
		n++;

	memcpy(dst, src, n);
	dst[n] = 0;
}

static int16_t EsseNegByte(int32_t offset) {
	return (int16_t) - (int8_t)esse_record[offset];
}

void EsseLevelLoad(int32_t level_file_number) {
	if (!EsseHaveFile())
		return;

	int32_t level = level_file_number == 0xFF ? 0 : level_file_number;

	if (level < 0 || level >= esse_levels)
		level = 0;

	esse_record = esse_file + 5 + (size_t)level * esse_stride;

	// The detectors again, over an image holding this level's record.
	NGFlepRedetect();

	// Which record that is, the image says: the first level's reading is made again when it was the other one.
	if (esse_by_level) {
		const int32_t by_script = gfCurrentLevel < esse_levels ? gfCurrentLevel : 0;

		if (by_script != level) {
			level = by_script;
			esse_record = esse_file + 5 + (size_t)level * esse_stride;
			NGFlepRedetect();
		}
	}

	if (!esse_hooked) {
		esse_record = NULL;
		return;
	}

	// Item names: strings 54, 53, then 55..76, then 90 (the crowbar).
	EsseCopyName(54, 95);
	EsseCopyName(53, 121);

	for (int32_t k = 0; k < 22; k++)
		EsseCopyName(55 + k, 147 + 26 * k);

	EsseCopyName(90, 719);

	// The TREP bar (exe: operands of its stub): colours +837 / +840 (R, G, B),
	// fall +843, rise +844, hit points a frame when empty +845 (word).
	trep_bar_colour_main = 0xFF000000 | (esse_record[837] << 16) | (esse_record[838] << 8) | esse_record[839];
	trep_bar_colour_back = 0xFF000000 | (esse_record[840] << 16) | (esse_record[841] << 8) | esse_record[842];
	trep_bar_fall = esse_record[843];
	trep_bar_rise = esse_record[844];
	trep_bar_damage = (int16_t)(esse_record[845] | (esse_record[846] << 8));

	// Creature damages the engine keeps per level and slot. Only the ones
	// whose attack was matched to its exe site: the baddies' gun (0x40C9FE)
	// and sword (0x40C4CC), the SAS gun (0x40D803), the dog's second bite
	// (0x405DA6), the harpy's sting (0x407E44), the scorpion's claws
	// (0x40EDA8). The exe on disk holds other numbers for the two guns, and a
	// manifest made from it filed the baddy's under the sword.
	MOD_LEVEL_OBJECT_CUSTOMIZATION *c;

	for (int32_t slot = BADDY_1; slot <= BADDY_2; slot += BADDY_2 - BADDY_1) {
		if ((c = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, slot))) {
			c->damage_1 = esse_record[810];
			c->damage_2 = EsseNegByte(818);
		}
	}

	if ((c = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, SAS)))
		c->damage_1 = esse_record[811];

	if ((c = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, DOG)))
		c->damage_1 = EsseNegByte(820);

	if ((c = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, HARPY)))
		c->damage_1 = EsseNegByte(824);

	if ((c = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, SCORPION)))
		c->damage_1 = EsseNegByte(825);

	memcpy(esse_loading_picture, esse_record + 904, 40);
	esse_loading_picture[40] = 0;

	TrepExtrasEsseTail(esse_record, esse_stride);

	if (T4P_GETENV("T4P_DEBUG_ESSE")) {
		fprintf(stderr, "ESSE: level file %d (level %d): record %d | revolver damage %d rate %d shotgun %d | texture step %d | air %d | "
		        "baddy gun %d sword %d sas %d dog %d harpy %d scorpion %d | bar fall %d rise %d damage %d colours %08X %08X | picture '%s'\n",
		        level_file_number, gfCurrentLevel, level, esse_record[17], esse_record[18], esse_record[21], esse_record[29],
		        esse_record[49] | (esse_record[50] << 8), esse_record[810], EsseNegByte(818), esse_record[811], EsseNegByte(820),
		        EsseNegByte(824), EsseNegByte(825), trep_bar_fall, trep_bar_rise, trep_bar_damage, trep_bar_colour_main,
		        trep_bar_colour_back, esse_loading_picture);
		fflush(stderr);
	}
}

// 0xC4206B: `mov cl,[esi+8]; mov [0x753941],cl` - unconditionally, over
// whatever the registry read put there. The byte lies past the image's
// file-backed part, so EssePatchImage cannot carry it; it is read here.
int32_t EsseVolumetric() {
	return esse_record ? (esse_record[8] != 0 ? 1 : 0) : -1;
}

const char *EsseLoadingPictureForLevel(int32_t level) {
	static char name[41];

	if (!esse_hooked || !esse_file)
		return NULL;
	if (level == 0xFF || level < 0 || level >= esse_levels)
		level = 0;
	memcpy(name, esse_file + 5 + (size_t)level * esse_stride + 904, 40);
	name[40] = 0;
	return name[0] ? name : NULL;
}

const char *EsseLoadingPicture() {
	return esse_hooked && esse_loading_picture[0] ? esse_loading_picture : NULL;
}

// STRINGS2.DAT, TREP's own strings: a table of dword offsets (the first one
// is the table's size), plain NUL-terminated text.
const char *TrepExtraString(int32_t index) {
	static char *file;
	static size_t size;
	static bool looked;

	if (!looked) {
		looked = true;
		size = T4PLoadFileAtRelativePath("STRINGS2.DAT", &file);
	}

	if (!file || size < 8 || index < 0)
		return NULL;

	uint32_t first, offset;
	memcpy(&first, file, 4);

	if (first > size || (uint32_t)index >= first / 4)
		return NULL;

	memcpy(&offset, file + 4 * index, 4);

	if (offset >= size || !memchr(file + offset, 0, size - offset))
		return NULL;

	return file + offset;
}

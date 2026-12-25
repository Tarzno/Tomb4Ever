#include "../tomb4/pch.h"
#include "../tomb4/legacy_saves.h"
#include "../tomb4/save_convert.h"

#include "objects/general/clockworkbeetle.h"

#include "objects/vehicles/bike.h"
#include "objects/vehicles/jeep.h"
#include "objects/vehicles/kayak.h"
#include "objects/vehicles/minecart.h"
#include "objects/vehicles/quadbike.h"
#include "objects/vehicles/submarine.h"

#include "savegame.h"
#include "trng/trng_flep_objects.h"
#include "trng/trng.h"   // NGLE_END_SIGNATURE, for locating the NG block
#include "trng/trng_globaltrigger.h"   // GT_SAVED_SAVEGAME (log 1199)
#include "trng/trng_standby.h"         // NGStandbyBeforeSave (log 1224)
#include "trng/trng_chocolatefan.h"    // NGTR1CrystalsBeforeSave (log 1265)
#include "objects.h"
#include "traps.h"
#include "items.h"
#include "laramisc.h"
#include "control.h"
#include "lot.h"
#include "pickup.h"
#include "spotcam.h"
#include "../specific/function_stubs.h"
#include "camera.h"

#include "objects/creatures/voncroy.h"

#include "objects/effects/scarabs.h"

#include "lara.h"
#include "newinv.h"
#include "senet.h"
#include "switch.h"
#include "rope.h"
#include "init.h"
#include "gameflow.h"
#include "../specific/file.h"
#include "../specific/drawroom.h"   // mesh_vtxbuf, num_level_meshes (log 1022)
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "trng/trng_savegame.h"
#include "trng/trng_arithmetic.h"   // NGNumericGetSavegameValue (log 1253)
#include "trng/trng_extra_state.h"
#include "trng/trng_meditation.h"
#include "trng/trng_tokyosu.h"
#include "trng/trng_frogman.h"
#include "trng/trng_objects.h"
#include "setup.h"                    // T4PlusMip16HasPre1101Question (log 1101)
#include "trng/trng_action.h"
#include "trng/trng_transform.h"   // NGSlotIsTransformTarget (log 1252)
#include "trng/trng_kitten.h"
#include "trng/trng_akyvmix.h" // NGAkyVMix02ResetGlobalVariables
#include "trep/furr.h"
#include "../specific/audio.h"
#include "moveblok.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_cranes.h"
#include "trng/trng_mechwarrior.h"
#include "trng/trng_blade.h"   // NGBladeHasPre1116Question (log 1116)
#include "trng/trng_fish.h"
#include "trng/trng_progressive_action.h"   // NGCameraRecordsAfterLoad (log 1035)
#include "trng/trng_cutscene_camera.h"
#include "trng/trng_flipeffect.h"   // NGObjectMeshSwapsAfterLoad (log 931)
#include "../specific/trng_background.h"   // NGPopupImageAfterLoad (log 1015)

#include <vector>

LEGACY_SAVEGAME_INFO savegame;

static char* SGpoint = nullptr;
static int32_t SGcount = 0;
// Where the level blob being READ ends in savegame.buffer (its hub offset plus
// its hub size), for the one reader that has to tell two layouts apart by how
// much is left: FLEP's five-rope block (log 751). -1 while writing.
static int32_t sg_read_blob_end = -1;
// The exe has five ropes (0x7FB3A0, 5 * 0x5B4 bytes) and FLEP's "Save ropes"
// stores them all.
#define SG_EXE_ROPE_COUNT 5

// The classic area is 87 bytes of file header plus the struct, and TRNG's is
// 32768 bytes in total. Ours must fit inside that.
static_assert(87 + sizeof(LEGACY_SAVEGAME_INFO) == 32768,
              "the classic savegame area must be exactly TRNG's 32768-byte block");

// Structures that go into the SHARED classic area byte for byte, against the
// sizes tomb4.exe passes to its own writer (Tomb4PatchedCode.txt, SaveLaraData
// 0x459590 and SaveLevelData 0x459AA7..0x45A3AE). A field added to one of
// these, or a pointer that changes width on this platform, moves everything
// behind it for the other engine - and nothing at run time would say so
// (savegame pointer sweep, log 715).
static_assert(sizeof(LEGACY_SAVEGAME_LARA_INFO) == 0x56 * 4 + 2, "the exe copies 0x56 dwords + 1 word of Lara");
static_assert(sizeof(PHD_3DPOS) == 18, "PHD_3DPOS is written whole");
static_assert(sizeof(BIKEINFO) == 0x26, "the exe writes 0x26 bytes for the motorbike");
static_assert(sizeof(JEEPINFO) == 0x2C, "the exe writes 0x2C bytes for the jeep");
static_assert(sizeof(CARTINFO) == 30, "FLEP's minecart writes its CARTINFO, pack(1)");
static_assert(sizeof(ROPE_STRUCT) == 0x5B4, "the exe writes 0x5B4 bytes for a rope");

// The pendulum as tomb4.exe stores it: 0x20 bytes, its last dword the rope as a
// byte offset into RopeList (0x45A380: `sub ebx, OFFSET RopeList`, `push 20h`).
// Our PENDULUM ends in a native pointer, so writing the struct itself put 36
// bytes where the exe has 32. The exe does not read the block back on a load
// (it tests lara.RopePtr before Lara has been restored, when it is still -1;
// this port does since log 1021), which is why nobody noticed - but the classic
// area is the exe's layout, so write the exe's record.
struct SG_PENDULUM {
	PHD_VECTOR Position;
	PHD_VECTOR Velocity;
	int32_t node;
	uint32_t rope_offset;
};
static_assert(sizeof(SG_PENDULUM) == 0x20, "the exe writes 0x20 bytes for the pendulum");

// The head of a CREATURE_INFO as tomb4.exe stores it: 18 bytes, followed in the
// stream by the 4-byte enemy pointer (the exe writes the 22 as one block).
//
// It cannot be written by dumping our own struct, and until log 715 it was.
// The exe was built with MSVC, which gives the eight flag bits a whole 16-bit
// unit; clang under pack(1) gives them ONE byte. So our struct has `mood` at 13
// and `enemy` at 17 where the exe has 14 and 18, and an 18-byte dump of it put
//   - our mood where the exe keeps the (unused) high half of the flags, and
//   - three zero bytes plus THE LOW BYTE OF A LIVE POINTER where the exe keeps
//     its mood.
// The Windows engine therefore read every creature of ours as BORED (no enemy)
// or as a mood of `pointer byte << 24`, which matches no case in GetCreatureMood
// or CreatureMood - the creature never picks a target again. The other way
// round, a Windows save gave us mood * 256 for anything that was not bored.
// Nothing showed on one engine alone, because each read its own layout back.
#pragma pack(push, 1)
struct SG_CREATURE_HEAD {
	int16_t joint_rotation[4];
	int16_t maximum_turn;
	int16_t flags;
	uint16_t bits;
	int32_t mood;
};
#pragma pack(pop)
static_assert(sizeof(SG_CREATURE_HEAD) == 18, "the exe's creature head is 18 bytes");
static_assert(CREATURE_JOINT_ROTATION_COUNT == 4, "the exe's creature has four joint rotations");

static void sgWriteCreatureHead(CREATURE_INFO* creature) {
#if T4P_LEGACY_SAVES
	if (T4P_GETENV("T4P_DEBUG_LEGACY_CREATURE_SAVE")) {   // the pre-715 form, for the fixture
		WriteSG(creature, 18);
		return;
	}
#endif
	SG_CREATURE_HEAD head;
	for (int32_t i = 0; i < 4; i++)
		head.joint_rotation[i] = creature->joint_rotation[i];
	head.maximum_turn = creature->maximum_turn;
	head.flags = creature->flags;
	head.bits = (uint16_t)(creature->alerted | (creature->head_left << 1) | (creature->head_right << 2) |
	                       (creature->reached_goal << 3) | (creature->hurt_by_lara << 4) |
	                       (creature->patrol2 << 5) | (creature->jump_ahead << 6) |
	                       (creature->monkey_ahead << 7));
	head.mood = (int32_t)creature->mood;
	WriteSG(&head, sizeof(head));
}

// Reads the exe's form and the one this port wrote before log 715. They are
// told apart by byte 13: the exe has nothing there (high half of the flag
// bits), the old form has the mood. When it is 0 the mood is the exe's dword -
// which in an old save with a bored creature is `pointer byte << 24`, so
// anything that is not one of the four moods reads as BORED, which is what
// that save meant.
static void sgReadCreatureHead(CREATURE_INFO* creature, const char** form) {
	uint8_t raw[18];
	ReadSG(raw, sizeof(raw));
	SG_CREATURE_HEAD head;
	memcpy(&head, raw, sizeof(head));
	for (int32_t i = 0; i < 4; i++)
		creature->joint_rotation[i] = head.joint_rotation[i];
	creature->maximum_turn = head.maximum_turn;
	creature->flags = head.flags;
	creature->alerted = head.bits & 1;
	creature->head_left = (head.bits >> 1) & 1;
	creature->head_right = (head.bits >> 2) & 1;
	creature->reached_goal = (head.bits >> 3) & 1;
	creature->hurt_by_lara = (head.bits >> 4) & 1;
	creature->patrol2 = (head.bits >> 5) & 1;
	creature->jump_ahead = (head.bits >> 6) & 1;
	creature->monkey_ahead = (head.bits >> 7) & 1;

#if T4P_LEGACY_SAVES
	int32_t mood;
	if (raw[13]) {
		mood = raw[13];
		*form = "pre-715";
	} else {
		mood = head.mood;
		*form = (mood >= BORED_MOOD && mood <= STALK_MOOD) ? "exe" : "pre-715, bored";
	}
#else
	int32_t mood = head.mood;
	*form = "exe";
	if (raw[13] || mood < BORED_MOOD || mood > STALK_MOOD)
		T4POldSaveForm("a creature's state in the layout of before log 715");
#endif
	if (mood < BORED_MOOD || mood > STALK_MOOD)
		mood = BORED_MOOD;
	creature->mood = (mood_type)mood;
}

// lara.CornerX / CornerZ, for the save. The upstream port treated both as
// pointers and wrote 0. They are not: the hang-corner tests park the x and z
// Lara will stand at once the corner animation has played (SetCornerAnim reads
// them back on its last frame), and the exe saves and restores them as the
// plain dwords they are. With 0 in the file, a game saved DURING a corner
// shimmy came back with Lara snapping to x = 0, z = 0 - the corner of the map -
// when the animation ended.
//
// The one real pointer is the pushable: MovableBlockCollision parks the block's
// ITEM_INFO* in CornerX while Lara holds it (AS_PPREADY). That one cannot be
// carried - the exe writes its own raw address, which means nothing outside
// the process that wrote it - so it stays 0, as before: after a load Lara lets
// go and takes hold again.
static X32_POINTER sgCornerFieldForSave(void* value) {
#if T4P_LEGACY_SAVES
	if (T4P_GETENV("T4P_DEBUG_LEGACY_CORNER_SAVE"))   // writes the pre-715 form, for the fixture
		return 0;
#endif
	const size_t v = (size_t)value;
	if (items && v >= (size_t)&items[0] && v < (size_t)&items[ITEM_COUNT])
		return 0;
	return (X32_POINTER)(v & 0xffffffff);
}

// lara.GeneralPtr in the classic area (log 1134).
//
// The port keeps an item NUMBER there. tomb4.exe keeps a number in most routines
// and a real ITEM POINTER in three: the pulley (0x461620, read by lara_as_pulley
// 0x427674), the cog switch's door (read at 0x462523) and TRNG's parallel bars.
// Its SaveLaraData subtracts malloc_buffer (0x4595DD) and RestoreLaraData adds
// it back (0x45A4AA), so for a pointer the file holds the item's offset in the
// level buffer: `items_offset + k * 5622`, the same in every Windows process.
// items_offset is what the exe's loaders allocated before the item array -
// vanilla_item_malloc_offset, simulated in specific/file.cpp and measured
// against a Windows save (Ashes Beyond Time level 1: 0x5C51AC, the parallel bars
// item 158 at 0x69DF80).
//
// So the number is written in the pointer form: right where the exe reads a
// pointer, and no worse where it reads a number (there a Windows save holds
// `k - malloc_buffer`, which no other process can use either). A value that is
// no item (the Cranes plugin's -1) is written as it is.
static uint32_t sgGeneralPtrForSave(uint32_t k) {
	if (k < ITEM_COUNT && vanilla_item_malloc_offset)
		return (uint32_t)(vanilla_item_malloc_offset + (size_t)k * TR4_VANILLA_ITEM_STRUCT_SIZE);
	return k;
}

// And back: the pointer form gives its item; a bare number below ITEM_COUNT is a
// save of ours from before log 1134; anything else - `k - malloc_buffer` from
// the original, or a pointer form of ANOTHER level's array (savegame.Lara crosses
// a level change) - names no item we can find, and is cleared as before.
static uint32_t sgGeneralPtrFromSave(uint32_t v, const char** form) {
	if (v < ITEM_COUNT) {
		*form = "item number";
		return v;
	}

	if (vanilla_item_malloc_offset && v >= vanilla_item_malloc_offset) {
		const size_t off = (size_t)v - vanilla_item_malloc_offset;
		if (off % TR4_VANILLA_ITEM_STRUCT_SIZE == 0 && off / TR4_VANILLA_ITEM_STRUCT_SIZE < ITEM_COUNT) {
			*form = "item pointer";
			return (uint32_t)(off / TR4_VANILLA_ITEM_STRUCT_SIZE);
		}
	}

	*form = "no item of this level - cleared";
	return 0;
}


// Read the classic savegame struct from a file positioned just after the 87-byte
// header, ACCEPTING A DIFFERENT SIZE from our own.
//
// Saves written before the buffer was enlarged carry a 15867-byte struct where we
// now expect 32681, and a plain `fread(&savegame, sizeof(...), 1, file)` returns 0
// elements for a short file - every old save would have read as unloadable. The
// classic area ends where the NG block begins, and the NG block is located from
// the END of the file (footer: length + 8), exactly as NGReadNGSavegameBuffer
// does it - so the size on disk can be measured rather than assumed.
//
// A file larger than our struct (a real TRNG save) is read up to our size and the
// rest skipped; a smaller one is read whole and the remainder left zeroed, which
// is what an unused hub slot looks like anyway. The checksum still validates: it
// is a byte sum, and the zeros add nothing.
static long last_legacy_struct_size = 0;

long LastLegacySavegameStructSize() {
	return last_legacy_struct_size;
}

int32_t sgBufferBytesUsed() {
	int32_t used = 0;
	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		// HubSizes[0] can be a leftover of a ten-level table (see CloseSaveGame);
		// the next slot's offset is the better witness for the first blob.
		int32_t size = savegame.HubSizes[i];
		if (i == 0 && savegame.HubOffsets[1] > savegame.HubOffsets[0])
			size = savegame.HubOffsets[1] - savegame.HubOffsets[0];
		const int32_t end = (int32_t)savegame.HubOffsets[i] + size;
		if (end > used)
			used = end;
	}
	return used;
}

bool ReadLegacySavegameStruct(FILE* file, LEGACY_SAVEGAME_INFO* out) {
	memset(out, 0, sizeof(LEGACY_SAVEGAME_INFO));
	last_legacy_struct_size = 0;

	long classic_start = ftell(file);
	if (classic_start < 0)
		return false;

	// Where the classic area ends: the NG block start if there is one, else EOF.
	if (fseek(file, 0, SEEK_END) != 0)
		return false;
	long file_size = ftell(file);
	long classic_end = file_size;

	if (file_size >= (long)(sizeof(uint32_t) * 2) &&
	        fseek(file, -(long)(sizeof(uint32_t) * 2), SEEK_END) == 0) {
		uint32_t ngle_ident = 0;
		uint32_t footer_offset = 0;
		if (fread(&ngle_ident, sizeof(uint32_t), 1, file) == 1 &&
		        ngle_ident == NGLE_END_SIGNATURE &&
		        fread(&footer_offset, sizeof(uint32_t), 1, file) == 1 &&
		        (long)footer_offset > 0 && (long)footer_offset <= file_size) {
			classic_end = file_size - (long)footer_offset;
		}
	}

	long available = classic_end - classic_start;
	if (available <= 0)
		return false;
	last_legacy_struct_size = available;

	size_t want = sizeof(LEGACY_SAVEGAME_INFO);
	size_t take = (size_t)available < want ? (size_t)available : want;

	if (fseek(file, classic_start, SEEK_SET) != 0)
		return false;
	if (fread(out, 1, take, file) != take)
		return false;

	if ((size_t)available != want) {
		Log(2, "ReadLegacySavegameStruct: save carries a %ld-byte classic struct, "
		       "ours is %zu - %s.",
		    available, want,
		    (size_t)available < want ? "read short, tail zeroed" : "read our size, rest skipped");
	}

	// A save of a game with Settings= SET_BLIND_SAVEGAMES (Mists of Avalon)
	// holds its classic area in TRNG's scrambled order; its chunk 0x8024 says
	// so (log 953). The load and the slot list (which shows the medipacks and
	// weapons in a SavegamePanel= frame) both read through here.
	if (NGSavegameFileIsBlind(file, file_size)) {
		NGBlindSavegameOrder((uint8_t*)out, take, false);
		Log(3, "ReadLegacySavegameStruct: classic area in TRNG's SET_BLIND_SAVEGAMES order - put back.");
	}

	// Leave the file at the end of the classic area, where the NG block starts.
	fseek(file, classic_end, SEEK_SET);
	return true;
}

int32_t CheckSumValid(char* buffer) {
	int8_t checksum;

	checksum = 0;

	for (int32_t i = 0; i < sizeof(LEGACY_SAVEGAME_INFO); i++) {
		checksum += *buffer++;
	}

	return !checksum;
}

// ---------------------------------------------------------------------------
// What Lara wears and holds, from one level into the next (log 1022).
//
// A level change hands Lara to the next level as a savegame would: her meshes as
// OFFSETS into the mesh data, the animation of the arm that holds the torch and
// of a drawn weapon as plain numbers. All three belong to the level she LEAVES.
// The original reads them into the next level as they stand (RestoreLaraData,
// exe 0x45A46E..0x45A4AA), which is right only while both levels were built with
// the same objects. Sanctuary of Water Ice and Fire's were not: a burning torch
// carried from one of its levels into another became a lump of some other mesh
// under a flame. An error of the original, corrected: each of them is noted here
// by the object slot it comes from when the level is left, and looked up again in
// that slot of the next level. Between two levels with the same objects that is
// the same mesh and the same number as before.
//
// A level that has no torch at all (no TORCH_ANIM) can show none and cannot take
// one that is laid down - there it was gone for good, on the original as here, and
// a level that needs its torch could not be finished. Part of the port's decision
//  that a torch is not lost across a level change (log 925): it stays
// behind in the level Lara came from, where she left it.
// ---------------------------------------------------------------------------
static struct {
	bool noted;
	int32_t level;                              // the level left
	int16_t mesh_slot[LARA_MESH_PTR_COUNT];     // the slot a mesh of hers comes from ...
	int16_t mesh_number[LARA_MESH_PTR_COUNT];   // ... and its number there
	int16_t weapon_anim;                        // a drawn weapon's animation, from its slot's first,
	int16_t weapon_frame;                       // and its frame, from that animation's first
	bool torch_in_hand;
	SG_HUB_LIGHT torch;
} sg_lara_carries;

// Where Lara stood when the level ended: the loading picture moves her to its own
// camera before the level is stored (RenderLoadPic), so DoLevel notes it first.
static PHD_3DPOS sg_lara_left_at;
static int16_t sg_lara_left_room;

void sgNoteLaraLeavesLevel() {
	sg_lara_left_at = lara_item->pos;
	sg_lara_left_room = lara_item->room_number;
}

#define SG_LARA_MESH_UNKNOWN (-1)
#define SG_LARA_MESH_OWN (-2)     // her own body

void sgInitialiseHub(int32_t dont_save_lara) {
	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		savegame.HubLevels[i] = 0;
		savegame.HubOffsets[i] = 0;
		savegame.HubSizes[i] = 0;
	}

	// The NG hub is the TRNG-layer twin of the table above and is emptied with
	// it: a Reset-Hub gameflow command and a new game both come through here.
	NGHubReset();
	sg_lara_carries.noted = false;   // Lara starts the next level afresh (log 1022)

	// Plugin_AkyVMix02 clears the variables of the GAME when a level starts from
	// neither a savegame nor the hub (its cbInitLevel 0x10001128, TRNG's flag
	// FIL_FROM_NEW_LEVEL: "new game, or level jump with resethub") - log 1026.
	NGAkyVMix02ResetGlobalVariables();

	if (dont_save_lara) {
		savegame.HubSavedLara = 0;
	} else {
		SaveLaraData();
		savegame.HubSavedLara = 1;
	}

	// TRNG `PreserveInventory=ENABLED` on the level being LEFT: its hook in
	// this routine (exe 0x45951D -> DLL 1.2.2.6 0x100995e2) tests the
	// current level's NG flags for 0x80 and, when set, jumps past the whole
	// item-clearing block (exe 0x459524..0x459571) to the location/vehicle
	// resets below. The manual: "If a ResetHUB is used and it is required to
	// preserve the Pickup items from previous levels add PreserveInventory=
	// ENABLED in the [Level] section". Coyote Creek 2's levels 4 and 7 rely on
	// it for the four Alien Ores that open the Master Control Facility (624).
	bool preserve = get_game_mod_level_misc_info(gfCurrentLevel)->preserve_inventory;
	Log(2, "sgInitialiseHub: level %d dont_save_lara=%d PreserveInventory=%d -> inventory %s",
	    gfCurrentLevel, dont_save_lara, preserve ? 1 : 0, preserve ? "KEPT" : "cleared");
	if (!preserve) {
		memset(savegame.Lara.puzzleitems, 0, 12);
		savegame.Lara.puzzleitemscombo = 0;
		savegame.Lara.keyitems = 0;
		savegame.Lara.keyitemscombo = 0;
		savegame.Lara.pickupitems = 0;
		savegame.Lara.pickupitemscombo = 0;
		savegame.Lara.examine1 = 0;
		savegame.Lara.examine2 = 0;
		savegame.Lara.examine3 = 0;
		savegame.Lara.mechanical_scarab = 0;
	}
	savegame.Lara.location = -1;
	savegame.Lara.highest_location = -1;
	savegame.Lara.vehicle = NO_ITEM;
}

static bool lara_mesh_restored_from_classic_chunk[LARA_MESH_PTR_COUNT];

bool NGWasLaraMeshRestoredFromClassicChunk(int32_t lara_mesh) {
	if (lara_mesh < 0 || lara_mesh >= LARA_MESH_PTR_COUNT) {
		return false;
	}
	return lara_mesh_restored_from_classic_chunk[lara_mesh];
}

static void T4PDebugMeshRhandCheckpoint(const char* tag) {
	if (!T4P_GETENV("T4P_DEBUG_MESH_RESTORE")) {
		return;
	}
	fprintf(stderr, "MESH_RESTORE_CKPT[%s]: mesh_ptrs[LM_RHAND]=%p gun_status=%d gun_type=%d\n",
	        tag, (void*)lara.mesh_ptrs[LM_RHAND], (int32_t)lara.gun_status, (int32_t)lara.gun_type);
	fflush(stderr);
}

// Lara's record as the exe lays it out (LARA_INFO at exe 0x80DEC0, 0x15A bytes):
// what SaveLaraData writes into the classic save area, and what TREP's FURR
// address comparisons read (furr.cpp, log 889). Pointers become what the save
// writes for them (0, or the exe's mesh / anim offsets).
void sgLaraToLegacyRecord(LEGACY_SAVEGAME_LARA_INFO* out) {
	out->item_number = lara.item_number;
	out->gun_status = lara.gun_status;
	out->gun_type = lara.gun_type;
	out->request_gun_type = lara.request_gun_type;
	out->last_gun_type = lara.last_gun_type;
	out->calc_fallspeed = lara.calc_fallspeed;
	out->water_status = lara.water_status;
	out->climb_status = lara.climb_status;
	out->pose_count = lara.pose_count;
	out->hit_frame = lara.hit_frame;
	out->hit_direction = lara.hit_direction;
	out->air = lara.air;
	out->dive_count = lara.dive_count;
	out->death_count = lara.death_count;
	out->current_active = lara.current_active;
	out->current_xvel = lara.current_xvel;
	out->current_yvel = lara.current_yvel;
	out->current_zvel = lara.current_zvel;
	out->spaz_effect_count = lara.spaz_effect_count;
	out->flare_age = lara.flare_age;
	out->vehicle = lara.vehicle;
	out->weapon_item = lara.weapon_item;
	out->back_gun = lara.back_gun;
	out->flare_frame = lara.flare_frame;
	out->poisoned = lara.poisoned;
	out->dpoisoned = lara.dpoisoned;
	out->electric = lara.electric;

	for (int32_t i = 0; i < WET_COUNT; i++) {
		out->wet[i] = lara.wet[i];
	}

	out->flare_control_left = lara.flare_control_left;
	out->Unused1 = lara.Unused1;
	out->look = lara.look;
	// While flipeffect 91's protection holds the burn bit (log 949), the shared area gets
	// whether Lara really has a flame: the restore of either engine relights a set bit, and
	// the Windows original - which skips the port's chunk 0x8436 - would set a merely
	// protected Lara alight. The protection itself travels in 0x8436.
	out->burn = NGLaraBurnForSave();
	out->keep_ducked = lara.keep_ducked;
	out->IsMoving = lara.IsMoving;
	out->CanMonkeySwing = lara.CanMonkeySwing;
	out->Unused2 = lara.Unused2;
	out->OnBeetleFloor = lara.OnBeetleFloor;
	out->BurnGreen = lara.BurnGreen;
	out->IsDucked = lara.IsDucked;
	out->has_fired = lara.has_fired;
	out->Busy = lara.Busy;
	out->LitTorch = lara.LitTorch;
	out->IsClimbing = lara.IsClimbing;
	out->Fired = lara.Fired;
	out->water_surface_dist = lara.water_surface_dist;
	out->last_pos.x = lara.last_pos.x;
	out->last_pos.y = lara.last_pos.y;
	out->last_pos.z = lara.last_pos.z;
	out->spaz_effect = 0; // Pointer
	out->mesh_effects = lara.mesh_effects;

	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		size_t base = (size_t)mesh_base;
		size_t offset = ((size_t)lara.mesh_ptrs[i]) - base;

		out->mesh_ptrs[i] = 0;
		for (size_t j = 0; j < mesh_mapping_table_count; j++) {
			if (mesh_mapping_table[j].mesh_native_ptr == offset) {
				out->mesh_ptrs[i] = (X32_POINTER)(mesh_mapping_table[j].mesh_x32_ptr);
			}
		}
	}

	out->target = 0; // Pointer

	for (int32_t i = 0; i < 2; i++) {
		out->target_angles[i] = lara.target_angles[i];
	}

	out->turn_rate = lara.turn_rate;
	out->move_angle = lara.move_angle;
	out->head_y_rot = lara.head_y_rot;
	out->head_x_rot = lara.head_x_rot;
	out->head_z_rot = lara.head_z_rot;
	out->torso_y_rot = lara.torso_y_rot;
	out->torso_x_rot = lara.torso_x_rot;
	out->torso_z_rot = lara.torso_z_rot;

	// Left Arm
	out->left_arm.frame_base = (X32_POINTER)((size_t)lara.left_arm.frame_base - (size_t)objects[T4PlusGetPistolsAnimSlotID()].frame_base);
	out->left_arm.frame_number = lara.left_arm.frame_number;
	out->left_arm.anim_number = lara.left_arm.anim_number;
	out->left_arm.lock = lara.left_arm.lock;
	out->left_arm.y_rot = lara.left_arm.y_rot;
	out->left_arm.x_rot = lara.left_arm.x_rot;
	out->left_arm.z_rot = lara.left_arm.z_rot;
	out->left_arm.flash_gun = lara.left_arm.flash_gun;

	// Right Arm
	out->right_arm.frame_base = (X32_POINTER)((size_t)lara.right_arm.frame_base - (size_t)objects[T4PlusGetPistolsAnimSlotID()].frame_base);
	out->right_arm.frame_number = lara.right_arm.frame_number;
	out->right_arm.anim_number = lara.right_arm.anim_number;
	out->right_arm.lock = lara.right_arm.lock;
	out->right_arm.y_rot = lara.right_arm.y_rot;
	out->right_arm.x_rot = lara.right_arm.x_rot;
	out->right_arm.z_rot = lara.right_arm.z_rot;
	out->right_arm.flash_gun = lara.right_arm.flash_gun;

	out->holster = lara.holster;

	out->creature = 0; // Pointer
	out->CornerX = sgCornerFieldForSave(lara.CornerX);   // a coordinate - see the helper
	out->CornerZ = sgCornerFieldForSave(lara.CornerZ);

	out->RopeSegment = lara.RopeSegment;
	out->RopeDirection = lara.RopeDirection;
	out->RopeArcFront = lara.RopeArcFront;
	out->RopeArcBack = lara.RopeArcBack;
	out->RopeLastX = lara.RopeLastX;
	out->RopeMaxXForward = lara.RopeMaxXForward;
	out->RopeMaxXBackward = lara.RopeMaxXBackward;
	out->RopeDFrame = lara.RopeDFrame;
	out->RopeFrame = lara.RopeFrame;
	out->RopeFrameRate = lara.RopeFrameRate;
	out->RopeY = lara.RopeY;
	out->RopePtr = lara.RopePtr;
	out->GeneralPtr = sgGeneralPtrForSave(lara.GeneralPtr);   // the exe's rebased form (log 1134)
	out->RopeOffset = lara.RopeOffset;
	out->RopeDownVel = lara.RopeDownVel;
	out->RopeFlag = lara.RopeFlag;
	out->MoveCount = lara.MoveCount;
	out->RopeCount = lara.RopeCount;
	out->pistols_type_carried = lara.pistols_type_carried;
	out->uzis_type_carried = lara.uzis_type_carried;
	out->shotgun_type_carried = lara.shotgun_type_carried;
	out->crossbow_type_carried = lara.crossbow_type_carried;
	out->grenade_type_carried = lara.grenade_type_carried;
	out->sixshooter_type_carried = lara.sixshooter_type_carried;
	out->lasersight = lara.lasersight;
	out->binoculars = lara.binoculars;
	out->crowbar = lara.crowbar;
	out->mechanical_scarab = lara.mechanical_scarab;
	out->small_water_skin = lara.small_water_skin;
	out->big_water_skin = lara.big_water_skin;
	out->examine1 = lara.examine1;
	out->examine2 = lara.examine2;
	out->examine3 = lara.examine3;

	for (int32_t i = 0; i < 12; i++) {
		out->puzzleitems[i] = lara.puzzleitems[i];
	}

	out->puzzleitemscombo = lara.puzzleitemscombo;
	out->keyitems = lara.keyitems;
	out->keyitemscombo = lara.keyitemscombo;
	out->pickupitems = lara.pickupitems;
	out->pickupitemscombo = lara.pickupitemscombo;
	out->questitems = lara.questitems;
	out->num_small_medipack = lara.num_small_medipack;
	out->num_large_medipack = lara.num_large_medipack;
	out->num_flares = lara.num_flares;
	out->num_pistols_ammo = lara.num_pistols_ammo;
	out->num_uzi_ammo = lara.num_uzi_ammo;
	out->num_revolver_ammo = lara.num_revolver_ammo;
	out->num_shotgun_ammo1 = lara.num_shotgun_ammo1;
	out->num_shotgun_ammo2 = lara.num_shotgun_ammo2;
	out->num_grenade_ammo1 = lara.num_grenade_ammo1;
	out->num_grenade_ammo2 = lara.num_grenade_ammo2;
	out->num_grenade_ammo3 = lara.num_grenade_ammo3;
	out->num_crossbow_ammo1 = lara.num_crossbow_ammo1;
	out->num_crossbow_ammo2 = lara.num_crossbow_ammo2;
	out->num_crossbow_ammo3 = lara.num_crossbow_ammo3;
	out->beetle_uses = lara.beetle_uses;
	out->blindTimer = lara.blindTimer;
	out->location = lara.location;
	out->highest_location = lara.highest_location;
	out->locationPad = lara.locationPad;
}

// T4P_DEBUG_SAVEMEM_TWIN="<gc>:<seed>:<n>" (log 1253): at that frame n values are written into TRNG's savegame memory by
// NGNumericSetSavegameValue, each followed by the memory as the exe and TRNG lay it out and by what
// NGNumericGetSavegameValue reads from all 96 fields - then the program ends, for Lara is wrecked. Compared with TRNG's
// own reader and writer by tools/dll_twin/savegamememory_dll.py.
void NGDebugSavegameMemoryTwin() {
	static const char* spec = T4P_GETENV("T4P_DEBUG_SAVEMEM_TWIN");
	int32_t gc = 0, seed = 0, n = 0;
	if (!spec || sscanf(spec, "%d:%d:%d", &gc, &seed, &n) != 3 || (int32_t)GlobalCounter < gc || !gfCurrentLevel)
		return;

	auto image = []() {
		LEGACY_SAVEGAME_LARA_INFO l {};
		sgLaraToLegacyRecord(&l);
		l.burn = lara.burn;   // the save's own rule for it aside
		fprintf(stderr, "SAVEMEM_TWIN IMG ");
		for (size_t i = 0; i < sizeof(l); i++)
			fprintf(stderr, "%02x", ((const uint8_t*)&l)[i]);
		fprintf(stderr, " ");
		const uint8_t* tail = (const uint8_t*)&savegame.CurrentLevel;
		for (size_t i = 0; i <= (size_t)((const uint8_t*)&savegame.fog_colour - tail) + sizeof(CVECTOR); i++)
			fprintf(stderr, "%02x", tail[i]);
		// What the exe keeps elsewhere or the port by a ruling: target, level, play time; then TRNG's own.
		fprintf(stderr, " %d %d %u %d | %d %d %d %d %d %u %d %d %d %d\n", lara.target ? NGItemHandleFromIndex((int32_t)(lara.target - items)) : 0,
		        (int32_t)(uint8_t)gfCurrentLevel, (uint32_t)GameTimer, GLOBAL_lastinvitem, (int32_t)NGGetItemIndexConditional(),
		        (int32_t)NGGetItemIndexAnimCommand(), ng_selected_item_index, (int32_t)ng_selected_slot_index,
		        (int32_t)ng_selected_animation_index, (uint32_t)ng_game_counter, (int32_t)NGGetItemIndexUsedByLara(),
		        (int32_t)NGGetItemIndexEnabledTrigger(), (int32_t)ng_last_static_found, (int32_t)NGGetCameraTurn());
	};
	uint32_t r = (uint32_t)seed * 2654435761u + 1;
	auto next = [&r]() {
		r ^= r << 13; r ^= r >> 17; r ^= r << 5;
		return r;
	};
	image();
	for (int32_t i = 0; i < n; i++) {
		const uint32_t field = next() % 0x60;
		int32_t value = 0;
		switch (next() % 7) {
			case 0: value = (int32_t)(next() % 4) - 1; break;
			case 1: value = (int32_t)(next() % 256); break;
			case 2: value = (int32_t)(next() % level_items); break;
			case 3: value = (int32_t)(next() & 0xffff); break;
			case 4: value = -(int32_t)(next() & 0xffff); break;
			case 5: value = NGItemHandleFromIndex((int32_t)(next() % level_items)); break;
			default: value = (int32_t)next(); break;
		}
		NGNumericSetSavegameValue(field, value);
		fprintf(stderr, "SAVEMEM_TWIN SET %u %d\n", field, value);
		image();
		fprintf(stderr, "SAVEMEM_TWIN GET");
		for (uint32_t f = 0; f < 0x60; f++)
			fprintf(stderr, " %d", NGNumericGetSavegameValue(f));
		fprintf(stderr, "\n");
	}
	fflush(stderr);
	_exit(0);
}

void SaveLaraData() {
	ITEM_INFO* item;

	sgLaraToLegacyRecord(&savegame.Lara);

	if (lara.weapon_item != NO_ITEM) {
		item = &items[lara.weapon_item];
		savegame.WeaponObject = item->object_number;
		savegame.WeaponAnim = item->anim_number;
		savegame.WeaponFrame = item->frame_number;
		savegame.WeaponCurrent = item->current_anim_state;
		savegame.WeaponGoal = item->goal_anim_state;
	}

	savegame.cutscene_triggered = CutSceneTriggered;
}

// How far past the end of savegame.buffer the current save/restore pass tried to
// go, and whether it has already been reported. WriteSG used to walk straight off
// the end of the buffer: the next globals in memory are LaSlot[] and, 1204 bytes
// past the struct, `sample_lut` - so an oversized save silently overwrote the
// sound sample table with savegame bytes and the next menu sound dereferenced it
// and took the process down (a real crash, 2026-08-31: `sample_lut` held
// 0x0000000005002340). Clamp instead, and say so.
static int32_t sg_overflow_bytes = 0;
static bool sg_overflow_reported = false;

// Bytes still available in savegame.buffer from the current SGpoint. Negative is
// impossible once the clamp below is in place; SGpoint is always inside it.
static int32_t sgBufferRemaining() {
	if (!SGpoint)
		return 0;
	char* end = savegame.buffer + SAVEGAME_BUFFER_SIZE;
	return (int32_t)(end - SGpoint);
}

static void sgReportOverflow(const char* what, int32_t size, int32_t remaining) {
	sg_overflow_bytes += size - (remaining > 0 ? remaining : 0);
	if (sg_overflow_reported)
		return;
	sg_overflow_reported = true;
	Log(1, "%s: savegame.buffer OVERFLOW - wanted %d bytes with %d left of %d "
	       "(level %d, SGcount %d). Truncating. The save for this level is "
	       "incomplete; everything after this point is lost.",
	    what, size, remaining, SAVEGAME_BUFFER_SIZE, gfCurrentLevel, SGcount);
}

void WriteSG(void* pointer, int32_t size) {
	char* data;

	SGcount += size;

	int32_t remaining = sgBufferRemaining();
	if (size > remaining) {
		sgReportOverflow("WriteSG", size, remaining);
		size = remaining > 0 ? remaining : 0;
	}

	for (data = (char*)pointer; size > 0; size--) {
		*SGpoint++ = *data++;
	}
}

void ReadSG(void* pointer, int32_t size) {
	char* data;

	SGcount += size;

	// The reader has to stop at the same wall the writer did, or a truncated
	// save is restored from whatever globals follow the buffer.
	int32_t remaining = sgBufferRemaining();
	if (size > remaining) {
		sgReportOverflow("ReadSG", size, remaining);
		if (remaining < 0)
			remaining = 0;
		memset((char*)pointer + remaining, 0, size - remaining);
		size = remaining;
	}

	for (data = (char*)pointer; size > 0; size--) {
		*data++ = *SGpoint++;
	}
}

// Called at the start of each save/restore pass so the one-shot report above is
// per pass, and so the high-water mark can be printed when asked.
static void sgResetOverflowTracking() {
	sg_overflow_bytes = 0;
	sg_overflow_reported = false;
}

int32_t sgGetOverflowBytes() {
	return sg_overflow_bytes;
}

void SaveHubData(int32_t index) {
	// The size this pass produced, against the buffer it has to fit in. This is
	// the number that matters when a save crashes: see the WriteSG clamp.
	Log(2, "SaveHubData: level %d hub slot %d - offset %d, %d bytes written, "
	       "buffer %d (%d spare)%s",
	    gfCurrentLevel, index, (int32_t)savegame.HubOffsets[index],
	    SGcount - (int32_t)savegame.HubOffsets[index], SAVEGAME_BUFFER_SIZE,
	    SAVEGAME_BUFFER_SIZE - SGcount,
	    sgGetOverflowBytes() ? "  *** OVERFLOWED ***" : "");

	savegame.HubSizes[index] = uint16_t(SGcount - savegame.HubOffsets[index]);

	// The next slot starts where this one ends. The decompiled form of this line
	// was `HubSizes[index - (MAX_HUB_LEVELS - 1)]` under `index < MAX_HUB_LEVELS`
	// - HubOffsets[index + 1] spelled through the adjacent array - and for the
	// LAST slot (index 9) that is HubSizes[0]: with ten levels in the table the
	// first level's size was overwritten by the end offset of the whole buffer.
	// Stock never reads HubSizes[0], so the original gets away with it; our
	// sgDropOldestHubLevel does read it (code review 2026-11-13, log 706).
	if (index + 1 < MAX_HUB_LEVELS) {
		savegame.HubOffsets[index + 1] = savegame.HubSizes[index] + savegame.HubOffsets[index];
	}
}

void RestoreLaraData(bool full_save) {
	ITEM_INFO* item;

	if (!full_save)
		savegame.Lara.item_number = lara.item_number;

	lara.item_number = savegame.Lara.item_number;
	lara.gun_status = savegame.Lara.gun_status;
	lara.gun_type = savegame.Lara.gun_type;
	lara.request_gun_type = savegame.Lara.request_gun_type;
	lara.last_gun_type = savegame.Lara.last_gun_type;
	lara.calc_fallspeed = savegame.Lara.calc_fallspeed;
	lara.water_status = savegame.Lara.water_status;
	lara.climb_status = savegame.Lara.climb_status;
	lara.pose_count = savegame.Lara.pose_count;
	lara.hit_frame = savegame.Lara.hit_frame;
	lara.hit_direction = savegame.Lara.hit_direction;
	lara.air = savegame.Lara.air;
	lara.dive_count = savegame.Lara.dive_count;
	lara.death_count = savegame.Lara.death_count;
	lara.current_active = savegame.Lara.current_active;
	lara.current_xvel = savegame.Lara.current_xvel;
	lara.current_yvel = savegame.Lara.current_yvel;
	lara.current_zvel = savegame.Lara.current_zvel;
	lara.spaz_effect_count = savegame.Lara.spaz_effect_count;
	lara.flare_age = savegame.Lara.flare_age;
	lara.vehicle = savegame.Lara.vehicle;
	lara.weapon_item = savegame.Lara.weapon_item;
	lara.back_gun = savegame.Lara.back_gun;
	lara.flare_frame = savegame.Lara.flare_frame;
	lara.poisoned = savegame.Lara.poisoned;
	lara.dpoisoned = savegame.Lara.dpoisoned;
	lara.electric = savegame.Lara.electric;

	for (int32_t i = 0; i < WET_COUNT; i++) {
		lara.wet[i] = savegame.Lara.wet[i];
	}

	lara.flare_control_left = savegame.Lara.flare_control_left;
	lara.Unused1 = savegame.Lara.Unused1;
	lara.look = savegame.Lara.look;
	lara.burn = savegame.Lara.burn;
	lara.keep_ducked = savegame.Lara.keep_ducked;
	lara.IsMoving = savegame.Lara.IsMoving;
	lara.CanMonkeySwing = savegame.Lara.CanMonkeySwing;
	lara.Unused2 = savegame.Lara.Unused2;
	lara.OnBeetleFloor = savegame.Lara.OnBeetleFloor;
	lara.BurnGreen = savegame.Lara.BurnGreen;
	lara.IsDucked = savegame.Lara.IsDucked;
	lara.has_fired = savegame.Lara.has_fired;
	lara.Busy = savegame.Lara.Busy;
	lara.LitTorch = savegame.Lara.LitTorch;
	lara.IsClimbing = savegame.Lara.IsClimbing;
	lara.Fired = savegame.Lara.Fired;
	lara.water_surface_dist = savegame.Lara.water_surface_dist;
	lara.last_pos.x = savegame.Lara.last_pos.x;
	lara.last_pos.y = savegame.Lara.last_pos.y;
	lara.last_pos.z = savegame.Lara.last_pos.z;
	lara.spaz_effect = nullptr; // Pointer
	lara.mesh_effects = savegame.Lara.mesh_effects;

	if (!savegame.HubSavedLara) {
		for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
			size_t base = (size_t)mesh_base;
			size_t offset = (size_t)(savegame.Lara.mesh_ptrs[i]);

			lara.mesh_ptrs[i] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2];

			size_t offset_original = (size_t)(lara.mesh_ptrs[i]) - base;
			bool matched = false;
			for (size_t j = 0; j < mesh_mapping_table_count; j++) {
				if (mesh_mapping_table[j].mesh_x32_ptr == offset) {
					lara.mesh_ptrs[i] = (int16_t*)(base + mesh_mapping_table[j].mesh_native_ptr);
					matched = true;
				}
			}
			lara_mesh_restored_from_classic_chunk[i] = matched;

			if (T4P_GETENV("T4P_DEBUG_MESH_RESTORE")) {
				fprintf(stderr, "MESH_RESTORE: i=%d saved_x32=%zu matched=%d resulting_ptr=%p base_hand_ptr=%p\n",
				        i, offset, (int32_t)matched, (void*)lara.mesh_ptrs[i],
				        (void*)meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2]);
				fflush(stderr);
			}
		}
	} else {
		for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
			lara_mesh_restored_from_classic_chunk[i] = false;
		}
	}

	lara.target = nullptr; // Pointer

	for (int32_t i = 0; i < 2; i++) {
		lara.target_angles[i] = savegame.Lara.target_angles[i];
	}

	lara.turn_rate = savegame.Lara.turn_rate;
	lara.move_angle = savegame.Lara.move_angle;
	lara.head_y_rot = savegame.Lara.head_y_rot;
	lara.head_x_rot = savegame.Lara.head_x_rot;
	lara.head_z_rot = savegame.Lara.head_z_rot;
	lara.torso_y_rot = savegame.Lara.torso_y_rot;
	lara.torso_x_rot = savegame.Lara.torso_x_rot;
	lara.torso_z_rot = savegame.Lara.torso_z_rot;

	// Left Arm
	lara.left_arm.frame_base = (int16_t*)((size_t)lara.left_arm.frame_base + (size_t)objects[T4PlusGetPistolsAnimSlotID()].frame_base);
	lara.left_arm.frame_number = savegame.Lara.left_arm.frame_number;
	lara.left_arm.anim_number = savegame.Lara.left_arm.anim_number;
	lara.left_arm.lock = savegame.Lara.left_arm.lock;
	lara.left_arm.y_rot = savegame.Lara.left_arm.y_rot;
	lara.left_arm.x_rot = savegame.Lara.left_arm.x_rot;
	lara.left_arm.z_rot = savegame.Lara.left_arm.z_rot;
	lara.left_arm.flash_gun = savegame.Lara.left_arm.flash_gun;

	// Right Arm
	lara.right_arm.frame_base = (int16_t*)((size_t)lara.right_arm.frame_base + (size_t)objects[T4PlusGetPistolsAnimSlotID()].frame_base);
	lara.right_arm.frame_number = savegame.Lara.right_arm.frame_number;
	lara.right_arm.anim_number = savegame.Lara.right_arm.anim_number;
	lara.right_arm.lock = savegame.Lara.right_arm.lock;
	lara.right_arm.y_rot = savegame.Lara.right_arm.y_rot;
	lara.right_arm.x_rot = savegame.Lara.right_arm.x_rot;
	lara.right_arm.z_rot = savegame.Lara.right_arm.z_rot;
	lara.right_arm.flash_gun = savegame.Lara.right_arm.flash_gun;

	lara.holster = savegame.Lara.holster;

	lara.creature = 0; // Pointer
	// Coordinates, not pointers - see sgCornerFieldForSave. A save from the
	// original engine made while Lara holds a pushable has that process's item
	// address here; it then matches no item of ours, which is the "let go" case.
	lara.CornerX = (void*)(size_t)savegame.Lara.CornerX;
	lara.CornerZ = (void*)(size_t)savegame.Lara.CornerZ;

	lara.RopeSegment = savegame.Lara.RopeSegment;
	lara.RopeDirection = savegame.Lara.RopeDirection;
	lara.RopeArcFront = savegame.Lara.RopeArcFront;
	lara.RopeArcBack = savegame.Lara.RopeArcBack;
	lara.RopeLastX = savegame.Lara.RopeLastX;
	lara.RopeMaxXForward = savegame.Lara.RopeMaxXForward;
	lara.RopeMaxXBackward = savegame.Lara.RopeMaxXBackward;
	lara.RopeDFrame = savegame.Lara.RopeDFrame;
	lara.RopeFrame = savegame.Lara.RopeFrame;
	lara.RopeFrameRate = savegame.Lara.RopeFrameRate;
	lara.RopeY = savegame.Lara.RopeY;
	lara.RopePtr = savegame.Lara.RopePtr;
	// GeneralPtr: an item number here, the exe's rebased form in the file - see
	// sgGeneralPtrFromSave (log 1134). A Windows save made on a pulley, a cog switch
	// or parallel bars names its item; any other Windows value (`k - malloc_buffer`)
	// is cleared, and Lara's half-finished walk to a switch or pickup times out by
	// itself (lara.MoveCount), as in the original when the address differs.
	{
		const char* form = "";
		const uint32_t saved = savegame.Lara.GeneralPtr;
		lara.GeneralPtr = sgGeneralPtrFromSave(saved, &form);
		if (saved >= ITEM_COUNT && full_save)   // a level change carries the old level's form: cleared, unlogged
			Log(1, "RestoreLaraData: GeneralPtr %#x - %s (item %u; this level's items at %#zx).", saved, form,
			    lara.GeneralPtr, vanilla_item_malloc_offset);
	}
	lara.RopeOffset = savegame.Lara.RopeOffset;
	lara.RopeDownVel = savegame.Lara.RopeDownVel;
	lara.RopeFlag = savegame.Lara.RopeFlag;
	lara.MoveCount = savegame.Lara.MoveCount;
	lara.RopeCount = savegame.Lara.RopeCount;
	lara.pistols_type_carried = savegame.Lara.pistols_type_carried;
	lara.uzis_type_carried = savegame.Lara.uzis_type_carried;
	lara.shotgun_type_carried = savegame.Lara.shotgun_type_carried;
	lara.crossbow_type_carried = savegame.Lara.crossbow_type_carried;
	lara.grenade_type_carried = savegame.Lara.grenade_type_carried;
	lara.sixshooter_type_carried = savegame.Lara.sixshooter_type_carried;
	lara.lasersight = savegame.Lara.lasersight;
	lara.binoculars = savegame.Lara.binoculars;
	lara.crowbar = savegame.Lara.crowbar;
	lara.mechanical_scarab = savegame.Lara.mechanical_scarab;
	lara.small_water_skin = savegame.Lara.small_water_skin;
	lara.big_water_skin = savegame.Lara.big_water_skin;
	lara.examine1 = savegame.Lara.examine1;
	lara.examine2 = savegame.Lara.examine2;
	lara.examine3 = savegame.Lara.examine3;

	for (int32_t i = 0; i < 12; i++) {
		lara.puzzleitems[i] = savegame.Lara.puzzleitems[i];
	}

	lara.puzzleitemscombo = savegame.Lara.puzzleitemscombo;
	lara.keyitems = savegame.Lara.keyitems;
	lara.keyitemscombo = savegame.Lara.keyitemscombo;
	lara.pickupitems = savegame.Lara.pickupitems;
	lara.pickupitemscombo = savegame.Lara.pickupitemscombo;
	lara.questitems = savegame.Lara.questitems;
	lara.num_small_medipack = savegame.Lara.num_small_medipack;
	lara.num_large_medipack = savegame.Lara.num_large_medipack;
	lara.num_flares = savegame.Lara.num_flares;
	lara.num_pistols_ammo = savegame.Lara.num_pistols_ammo;
	lara.num_uzi_ammo = savegame.Lara.num_uzi_ammo;
	lara.num_revolver_ammo = savegame.Lara.num_revolver_ammo;
	lara.num_shotgun_ammo1 = savegame.Lara.num_shotgun_ammo1;
	lara.num_shotgun_ammo2 = savegame.Lara.num_shotgun_ammo2;
	lara.num_grenade_ammo1 = savegame.Lara.num_grenade_ammo1;
	lara.num_grenade_ammo2 = savegame.Lara.num_grenade_ammo2;
	lara.num_grenade_ammo3 = savegame.Lara.num_grenade_ammo3;
	lara.num_crossbow_ammo1 = savegame.Lara.num_crossbow_ammo1;
	lara.num_crossbow_ammo2 = savegame.Lara.num_crossbow_ammo2;
	lara.num_crossbow_ammo3 = savegame.Lara.num_crossbow_ammo3;
	lara.beetle_uses = savegame.Lara.beetle_uses;
	lara.blindTimer = savegame.Lara.blindTimer;
	lara.location = savegame.Lara.location;
	lara.highest_location = savegame.Lara.highest_location;
	lara.locationPad = savegame.Lara.locationPad;

	// Tomb4Plus - we've modified the GeneralPtr to be an index rather than a memory address since it was buggy and barely used as memory address directly.
	// Added a check to make sure the item is within range to prevent crashing with old savegames.
	//
	// The bound must be ITEM_COUNT, not VANILLA_ITEM_COUNT. This is a
	// LEVEL_EDITOR build, so ITEM_COUNT is 6000 rather than the stock 256 -
	// *Movement At The Monastery* alone loads **1077** items. Testing against
	// 256 therefore cried overflow on a perfectly valid index and then clamped
	// it to 0, silently repointing "the item Lara is currently moving" at item
	// 0. ITEM_COUNT is also exactly the bound this check exists for: it guards
	// the items[] access in LaraGun/door/pushable code against the legacy
	// savegames where GeneralPtr held a raw memory ADDRESS, and those values are
	// far outside either bound.
	//
	// Deliberately NOT the tighter level_items: runtime-created items are
	// allocated from level_items upward (CreateItem/next_item_free), so a
	// tighter test could clamp an index that is unusual but in-bounds. The
	// crash guard is the array size.
	if (lara.GeneralPtr >= ITEM_COUNT) {
		Log(0, "RestoreLaraData: GeneralPtr %u out of range (max %d) - reset to 0",
		    lara.GeneralPtr, ITEM_COUNT);
		lara.GeneralPtr = 0;
	}

	if (lara.burn) {
		lara.burn = 0;
		// TRNG's patch 0xCB on this relight (exe 0x45A4B6, log 949): nothing is lit while
		// the save holds flipeffect 91's protection. For a file restore of a TRNG game that
		// is known only once chunk 0x8436 is read - sgRestoreGame calls
		// NGRestoreLaraBurnAfterLoad after NGReadNGSavegameInfo. On a level change or a hub
		// re-entry the level start has already ended the protection here (NGLevelSetup), and
		// the bit saved for it is a real flame's (NGLaraBurnForSave) - lit as the exe does.
		if (full_save && ng_script_is_trng)
			NGDeferLaraRelight();
		else
			LaraBurn();
	}

	if (lara.weapon_item != NO_ITEM) {
		lara.weapon_item = CreateItem();
		item = &items[lara.weapon_item];
		item->object_number = savegame.WeaponObject;
		item->anim_number = savegame.WeaponAnim;
		item->frame_number = savegame.WeaponFrame;
		item->current_anim_state = savegame.WeaponCurrent;
		item->goal_anim_state = savegame.WeaponGoal;
		item->status = ITEM_ACTIVE;
		item->room_number = 255;
	}

	if (savegame.HubSavedLara) {
		LaraInitialiseMeshes();
		savegame.HubSavedLara &= ~1;
		lara.last_gun_type = WEAPON_PISTOLS;
		lara.gun_type = WEAPON_PISTOLS;
		lara.request_gun_type = WEAPON_PISTOLS;

		// DELIBERATE DEVIATION (log 703): the original
		// (exe 0x45A543..0x45A5A4) resets the meshes and the gun type here
		// but leaves flare_control_left set, so a flare carried across a
		// level change vanishes and DrawLara keeps posing the left arm from
		// the flare animation at frame 0 - a negative index into its frames,
		// i.e. a bent, empty arm until a new flare is lit. Confirmed on the
		// Windows original (Quest of Gold, Mine1 -> level 3). The flare is
		// gone either way; clear the flag and its age with it.
		lara.flare_control_left = 0;
		lara.flare_age = 0;

		// The torch's twin (log 1022): the hands are reset, the flag "her torch
		// burns" is not, so Lara kept an invisible lit torch until she next took
		// a real one - she set fire ropes alight with her bare hand
		// (BurningRopeCollision asks this flag alone) and beetles fled from her.
		lara.LitTorch = 0;

		if (lara.weapon_item != NO_ITEM) {
			KillItem(lara.weapon_item);
			lara.weapon_item = NO_ITEM;
		}
	}

	CutSceneTriggered = savegame.cutscene_triggered;

	T4PDebugMeshRhandCheckpoint("end-of-RestoreLaraData");
}

// Re-seat Lara on the vehicle she was riding when the game was saved. BOTH
// restore paths must call this: sgRestoreLevel (in-game load) and sgRestoreGame
// (the full load-menu / S_LoadGame restore). sgRestoreGame was missing it, which
// left a mid-minecart-ride save broken: lara.vehicle pointed at a cart that had
// stayed at its authored spawn (a minecart had no save_position flag until log
// 1051) while Lara was at her mid-ride spot, so
// MineCartControl ran with an inconsistent state and drew neither Lara nor cart.
// The cart's position is not persisted, so Lara's saved position is the source of
// truth: move the cart onto her, then <Vehicle>Start re-seats her and the ride
// resumes from that track spot.
// A savegame written while a teleport had half-executed (log 423: Kitten3's
// race-end flipeffect 79 fired with Lara still vehicle-bound, so JeepControl
// snapped her position back while her room kept the teleport's destination)
// can pair Lara's position with a room whose grid does not even contain it.
// Every floor query from that room then walks garbage portals: the vehicle
// re-seat below resolved a wall column, GetHeight returned NO_HEIGHT, and the
// first control frame parked Lara and the jeep at y=-32512 - a black screen.
// Heal on load: if the stored room's interior cannot contain the position,
// re-resolve the room from the position itself (full scan, so indoor rooms
// heal too - IsRoomOutside only knows outdoor rooms); when no room fits,
// leave the pair alone, there is nothing better to anchor to.
//
// The scan skips the inactive half of a flip pair (2026-11-13, log 708). It did
// not: such a room has the same footprint as its live twin and usually a LOWER
// index or a higher one by accident of authoring, so the scan could re-anchor
// Lara into a room that is not part of the world right now - the very black
// screen this heal exists to cure. The room GetFloor's walk ends in is checked
// too, since the walk follows the candidate's own authored portals.
static void HealLaraRoomPositionMismatch() {
	ITEM_INFO* l = lara_item;

	// T4P_DEBUG_HEAL_ROOM_TEST="x,y,z,room" - make the damage this heal repairs:
	// after a load (or a hub re-entry) put Lara at x,y,z while linking her into
	// `room`, then let the heal below run. No save on disk carries the damage any
	// more, and the interesting case - a point inside a flip pair, where the scan
	// meets the inactive twin - cannot be reached by playing. Pick the point from
	// the level file and a `room` far from it.
	if (const char* heal_test = T4P_GETENV("T4P_DEBUG_HEAL_ROOM_TEST")) {
		int32_t tx = 0, ty = 0, tz = 0, troom = -1;
		if (sscanf(heal_test, "%d,%d,%d,%d", &tx, &ty, &tz, &troom) == 4 && troom >= 0 && troom < number_rooms) {
			l->pos.x_pos = tx;
			l->pos.y_pos = ty;
			l->pos.z_pos = tz;
			if (l->room_number != troom)
				ItemNewRoom(lara.item_number, (int16_t)troom);
			Log(0, "T4P_DEBUG_HEAL_ROOM_TEST: Lara placed at (%d,%d,%d) in room %d", tx, ty, tz, troom);
		}
	}

	// Interior test in the engine's own convention (see IsRoomOutside):
	// x_size spans Z, y_size spans X, and the outermost ring is wall.
	ROOM_INFO* r = &room[l->room_number];
	if (l->pos.z_pos >= r->z + BLOCK_SIZE && l->pos.z_pos <= ((r->x_size - 1) << 10) + r->z &&
	    l->pos.x_pos >= r->x + BLOCK_SIZE && l->pos.x_pos <= ((r->y_size - 1) << 10) + r->x)
		return;

	for (int32_t rn = 0; rn < number_rooms; rn++) {
		r = &room[rn];

		if (!(l->pos.z_pos >= r->z + BLOCK_SIZE && l->pos.z_pos <= ((r->x_size - 1) << 10) + r->z &&
		      l->pos.x_pos >= r->x + BLOCK_SIZE && l->pos.x_pos <= ((r->y_size - 1) << 10) + r->x))
			continue;

		if (IsRoomFlippedOut(rn)) {
			Log(1, "HealLaraRoomPositionMismatch: room %d covers the position but is the "
			       "inactive half of a flip pair - skipped", rn);
			continue;
		}

		int16_t room_no = (int16_t)rn;
		FLOOR_INFO* floor = GetFloor(l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, &room_no);
		int32_t h = GetHeight(floor, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
		int32_t c = GetCeiling(floor, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);

		if (h == NO_HEIGHT || l->pos.y_pos > h || l->pos.y_pos < c)
			continue;

		if (IsRoomFlippedOut(room_no))
			continue;

		// GetFloor's walk refines stacked candidates to the right layer.
		Log(1, "HealLaraRoomPositionMismatch: saved room %d cannot contain Lara at "
		       "(%d,%d,%d) - re-anchored to room %d (damaged save, half-executed teleport)",
		    (int32_t)l->room_number, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, (int32_t)room_no);
		ItemNewRoom(lara.item_number, room_no);
		return;
	}

	Log(1, "HealLaraRoomPositionMismatch: saved room %d cannot contain Lara at "
	       "(%d,%d,%d) and no room fits - left unchanged",
	    (int32_t)l->room_number, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
}

void RestoreLaraVehicle(bool level_change, bool file_load) {
	int32_t vehicle_index = savegame.Lara.vehicle;
	if (vehicle_index == NO_ITEM)
		return;

	// On a LEVEL CHANGE the saved index belongs to the level Lara just left, so
	// it names nothing here. tomb4.exe's sgRestoreLevel (0x45B266..0x45B36E)
	// does not use it either: "Lara arrived on a vehicle" is all it takes from
	// the save, and it then puts her on the FIRST motorbike or jeep of the new
	// level (`cmp ax,1Fh / cmp ax,20h` over the item list), moves that vehicle
	// onto her and calls BikeStart / JeepStart. Until log 717 this path used
	// the stale index, so Lara started the next level on foot with the level's
	// vehicle parked where its author had put it (review round 2, entry 1).
	//
	// One thing of the exe's is not copied: when the level has no bike or jeep
	// its loop runs off the end and it mounts items[level_items], whatever that
	// is. Lara starts on foot instead.
	// T4P_DEBUG_LEVEL_CHANGE_VEHICLE_BY_INDEX=1 restores the pre-717 behaviour for an A/B.
	if (level_change && !T4P_GETENV("T4P_DEBUG_LEVEL_CHANGE_VEHICLE_BY_INDEX")) {
		vehicle_index = NO_ITEM;
		for (int32_t i = 0; i < level_items; i++) {
			if (items[i].object_number == T4PlusGetMotorbikeSlotID() ||
			        items[i].object_number == T4PlusGetJeepSlotID()) {
				vehicle_index = i;
				break;
			}
		}
		if (vehicle_index == NO_ITEM) {
			Log(1, "RestoreLaraVehicle: Lara changed level on a vehicle (item %d of the last level) but this "
			       "level has no motorbike or jeep - she starts on foot.", (int32_t)savegame.Lara.vehicle);
			lara.vehicle = NO_ITEM;
			return;
		}
		Log(1, "RestoreLaraVehicle: level change on a vehicle - this level's first motorbike/jeep is item %d (obj %d).",
		    vehicle_index, (int32_t)items[vehicle_index].object_number);
	}

	// A BOAT needs no re-seat, and must not be detached either. The motor boat
	// and the rubber boat are ordinary controlled items: the hull's position,
	// animation and active bit come back with the item stream, lara.vehicle and
	// Lara's own boat animation with the Lara block, and BoatControl carries on
	// from there on the next frame. Until log 718 the boats were missing from
	// the list below, so the "not a vehicle" branch cleared lara.vehicle and a
	// save made at the wheel loaded with Lara sitting in mid-air beside a boat
	// that no longer answered (review round 2, entry 2). The level-change path
	// never gets here with a boat: it has already picked a bike or jeep, or
	// returned.
	// T4P_DEBUG_DETACH_BOAT_ON_LOAD=1 restores the pre-718 behaviour for an A/B.
	if (vehicle_index >= 0 && vehicle_index < level_items && !T4P_GETENV("T4P_DEBUG_DETACH_BOAT_ON_LOAD")) {
		int16_t obj = items[vehicle_index].object_number;
		if ((T4PlusGetMotorBoatSlotID() >= 0 && obj == T4PlusGetMotorBoatSlotID()) ||
		        (T4PlusGetRubberBoatSlotID() >= 0 && obj == T4PlusGetRubberBoatSlotID())) {
			lara.vehicle = (int16_t)vehicle_index;
			Log(2, "RestoreLaraVehicle: Lara was saved in boat item %d (obj %d) - the ride resumes as saved.",
			    vehicle_index, (int32_t)obj);
			return;
		}
	}

	// Plugin_Cranes' driven crane (log 894) is a vehicle tomb4 does not know:
	// the plugin sets lara.vehicle to the crane and the crane's own control
	// animates her. On a file load nothing re-seats anything - the exe takes
	// lara.vehicle from Lara's block and the crane's state (its four item words)
	// from the item stream, so the driving goes on. The "not a vehicle" branch
	// below would put Lara down beside a crane she was still driving.
	if (file_load && vehicle_index >= 0 && vehicle_index < level_items && NGCranesIsCrane((int16_t)vehicle_index)) {
		lara.vehicle = (int16_t)vehicle_index;
		Log(2, "RestoreLaraVehicle: Lara was saved driving crane item %d - the driving resumes as saved.", vehicle_index);
		return;
	}

	// Nor does FLEP's quad bike (log 1315): its record ends with its QUADINFO.
	if (file_load && vehicle_index >= 0 && vehicle_index < level_items && IsQuadBike(&items[vehicle_index])) {
		lara.vehicle = (int16_t)vehicle_index;
		QuadBikeResume(&items[vehicle_index]);
		Log(2, "RestoreLaraVehicle: Lara was saved on quad bike item %d - the ride resumes as saved.", vehicle_index);
		return;
	}

	// Nor its submarine (log 1317), with its SUBINFO.
	if (file_load && vehicle_index >= 0 && vehicle_index < level_items && IsSubmarine(&items[vehicle_index])) {
		lara.vehicle = (int16_t)vehicle_index;
		Log(2, "RestoreLaraVehicle: Lara was saved on submarine item %d - the ride resumes as saved.", vehicle_index);
		return;
	}

	// Nor Plugin_MechWarrior's machine (log 1319): it seats her by its own animation every frame.
	if (file_load && vehicle_index >= 0 && vehicle_index < level_items && NGIsMechWarrior(&items[vehicle_index])) {
		lara.vehicle = (int16_t)vehicle_index;
		Log(2, "RestoreLaraVehicle: Lara was saved in MechWarrior item %d - the ride resumes as saved.", vehicle_index);
		return;
	}

	// A MOTORBIKE or JEEP needs no re-seat on a FILE LOAD either, and the exe
	// does none. BikeStart (0x4696B0) and JeepStart (0x466120) have ONE caller
	// each in tomb4.exe - sgRestoreLevel's "Lara arrived on a vehicle" block
	// above - and the branch that picks between a file load and a hub load
	// (0x451DEF; TRNG's numeric patch 0xD0, DLL 0x100d8190, keeps its shape)
	// calls sgRestoreLevel for the hub load only. On a file load both vehicles
	// come back whole from the item stream - position, animation, flags and
	// their BIKEINFO / JEEPINFO - and Lara's animation and lara.vehicle from
	// her own block. Until log 762 this path ran the start routine all the
	// same, so every load put Lara in the idle sit whatever she had been doing
	// (a turn, a fall, getting on or off) and the jeep in forward gear (review
	// round 2, entry 11).
	// T4P_DEBUG_RESEAT_BIKE_JEEP_ON_LOAD=1 restores that for an A/B.
	if (file_load && vehicle_index >= 0 && vehicle_index < level_items && !T4P_GETENV("T4P_DEBUG_RESEAT_BIKE_JEEP_ON_LOAD")) {
		int16_t obj = items[vehicle_index].object_number;
		if (obj == T4PlusGetMotorbikeSlotID() || obj == T4PlusGetJeepSlotID()) {
			lara.vehicle = (int16_t)vehicle_index;
			Log(2, "RestoreLaraVehicle: Lara was saved on %s item %d - the ride resumes as saved (Lara anim %d state %d, vehicle anim %d%s).",
			    obj == T4PlusGetJeepSlotID() ? "jeep" : "motorbike", vehicle_index,
			    (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state, (int32_t)items[vehicle_index].anim_number,
			    obj == T4PlusGetJeepSlotID() && items[vehicle_index].data ? (((JEEPINFO*)items[vehicle_index].data)->gear ? ", reverse gear" : ", forward gear") : "");
			return;
		}
	}

	// The savegame records WHICH item Lara was riding, so use it directly. This
	// used to scan the level for the first motorbike/jeep item, which is wrong as
	// soon as a level holds more than one vehicle (it would teleport an unrelated
	// parked vehicle onto Lara and drive it around under her input).
	bool is_vehicle = vehicle_index >= 0 && vehicle_index < level_items &&
	                  (items[vehicle_index].object_number == T4PlusGetMotorbikeSlotID() ||
	                   items[vehicle_index].object_number == T4PlusGetJeepSlotID() ||
	                   (NGMineCartSlot() >= 0 && items[vehicle_index].object_number == NGMineCartSlot()) ||
	                   IsQuadBike(&items[vehicle_index]) ||
	                   (NGKayakSlot() >= 0 && items[vehicle_index].object_number == NGKayakSlot()));

	if (!is_vehicle) {
		// A savegame naming something that is not a vehicle cannot be honoured.
		// Leaving Lara on foot beats mounting her to an arbitrary object.
		lara.vehicle = NO_ITEM;
		return;
	}

	ITEM_INFO* item = &items[vehicle_index];

	// T4P_DEBUG_KAYAK_AS_WINDOWS (log 1098): the DLL re-seats nothing on a load.
	if (!level_change && NGKayakSlot() >= 0 && item->object_number == NGKayakSlot() && NGKayakRestoreAsWindows(item)) {
		lara.vehicle = (int16_t)vehicle_index;
		return;
	}

	item->pos.x_pos = lara_item->pos.x_pos;
	item->pos.y_pos = lara_item->pos.y_pos;
	item->pos.z_pos = lara_item->pos.z_pos;
	item->pos.y_rot = lara_item->pos.y_rot;

	// The kayak's rider sits KAYAK_RIDER_BELOW under the hull's own origin, with
	// the hull's pitch and half its roll (the end of KayakControl): undo all
	// three. On Lara's own spot the hull began the first frame under the
	// surface, so the probe below put it into the WATER room - where the wall
	// beside a bow at the bank is not seen. The bow turned into the wall, every
	// later frame began with its probe inside, and the hull stood on end there:
	// no speed forward, no getting out (log 1021).
	if (NGKayakSlot() >= 0 && item->object_number == NGKayakSlot()) {
		item->pos.y_pos -= KAYAK_RIDER_BELOW;
		item->pos.x_rot = lara_item->pos.x_rot;
		item->pos.z_rot = (int16_t)(lara_item->pos.z_rot * 2);
	}

	if (item->room_number != lara_item->room_number)
		ItemNewRoom(vehicle_index, lara_item->room_number);

	// GetFloor's room argument is a WRITE, and an item's room is a list
	// membership only ItemNewRoom may change (log 592). This passed
	// &item->room_number, so when the probe resolved a different room than
	// Lara's - a hull at a water surface, a vehicle across a portal - the
	// vehicle sat in one room's list while naming another, and its next
	// ItemNewRoom unlinked it from the wrong list: the room-list cycle that
	// PrintObjects walks forever. Same resulting room as before, now with the
	// list moved too (code review 2026-11-13, log 706).
	int16_t vehicle_room = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &vehicle_room);
	item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	Log(2, "RestoreLaraVehicle: re-seating Lara on item %d (obj %d) at (%d,%d,%d), Lara's room %d, "
	       "floor probe room %d%s",
	    vehicle_index, (int32_t)item->object_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
	    (int32_t)lara_item->room_number, (int32_t)vehicle_room,
	    vehicle_room != item->room_number ? " - vehicle moved to the probe's room" : "");
	if (vehicle_room != item->room_number)
		ItemNewRoom(vehicle_index, vehicle_room);
	lara.vehicle = vehicle_index;

	if (IsQuadBike(item)) {
		QuadBikeSeat(item, lara_item);
	} else if (item->object_number == T4PlusGetMotorbikeSlotID()) {
		BikeStart(item, lara_item);
	} else if (item->object_number == T4PlusGetJeepSlotID()) {
		JeepStart(item, lara_item);
	} else if (NGMineCartSlot() >= 0 && item->object_number == NGMineCartSlot()) {
		MineCartStart(item, lara_item);
	} else if (NGKayakSlot() >= 0 && item->object_number == NGKayakSlot()) {
		KayakStart(item, lara_item);
	}

	if (T4P_GETENV("T4P_DEBUG_MINECART")) {
		fprintf(stderr, "RESTORE-VEH: saved.vehicle=%d -> lara.vehicle=%d | lara pos=(%d,%d,%d) room=%d anim=%d state=%d | cart pos=(%d,%d,%d) room=%d anim=%d flags=%04x\n",
		        (int32_t)savegame.Lara.vehicle, (int32_t)lara.vehicle,
		        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, (int32_t)lara_item->room_number,
		        (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number,
		        (int32_t)item->anim_number, (uint32_t)item->flags);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Dropped flares and torches of the hub's other levels (log 925) - see savegame.h.
// ---------------------------------------------------------------------------
static std::vector<SG_HUB_LIGHT> sg_hub_lights[SG_HUB_LIGHT_LEVELS];

static bool sgHubLightsDebug() {
	return T4P_GETENV("T4P_DEBUG_HUB_LIGHTS") != NULL;
}

static const char* sgHubLightName(int32_t type) {
	return type == SG_MADE_OBJECT ? "transformed object" : type == 2 ? "laid item" : type ? "torch" : "flare";
}

static int16_t sgWord(const uint8_t* at, int32_t offset) {
	return (int16_t)(at[offset] | at[offset + 1] << 8);
}

// SG_MADE_OBJECT is what action 102 turned something into (log 1252; the same record in a file). TRNG's loader
// (0x100da51a) puts the record's values into the new item as they are: a creature is then "active" without its AI data,
// and the exe's creature routines use that unchecked. Here it gets its place among the active creatures again, as the
// level's own do (EnableBaddieAI in RestoreLevelData).
static void sgRestoreMadeObject(int16_t item_number, const SG_HUB_LIGHT& light) {
	ITEM_INFO* item = &items[item_number];
	const SG_MADE_STATE& made = light.made;
	const uint32_t bits = made.bits;

	item->pos = light.pos;
	item->shade = (int16_t)0xC210;
	item->speed = light.speed;
	item->fallspeed = light.fallspeed;
	item->hit_points = made.hit_points;
	item->timer = made.timer;
	item->flags = made.flags;
	item->mesh_bits = made.mesh_bits;
	memcpy(item->item_flags, made.item_flags, sizeof(made.item_flags));
	if (made.anim[3] >= 0 && made.anim[3] < num_anims && made.anim[4] >= anims[made.anim[3]].frame_base &&
	        made.anim[4] <= anims[made.anim[3]].frame_end) {
		item->current_anim_state = made.anim[0];
		item->goal_anim_state = made.anim[1];
		item->required_anim_state = made.anim[2];
		item->anim_number = made.anim[3];
		item->frame_number = made.anim[4];
	}
	item->status = (bits >> 1) & 3;
	item->gravity_status = (bits >> 3) & 1;
	item->hit_status = (bits >> 4) & 1;
	item->collidable = (bits >> 5) & 1;
	item->looked_at = (bits >> 6) & 1;
	item->dynamic_light = (bits >> 7) & 1;
	item->poisoned = (bits >> 8) & 1;
	item->ai_bits = (bits >> 9) & 31;
	item->really_active = (bits >> 14) & 1;
	item->trigger_flags = made.ocb;
	item->after_death = made.after_death;
	if (!(bits & 1))
		RemoveActiveItem(item_number);

	if (objects[item->object_number].intelligent && (bits & 1) && !(item->flags & IFL_CLEARBODY) &&
	        (item->status == ITEM_ACTIVE || item->status == ITEM_INVISIBLE))
		item->status = EnableBaddieAI(item_number, 1) ? ITEM_ACTIVE : ITEM_INVISIBLE;
}

// One dropped flare or torch, rebuilt the way RestoreLevelData has always
// rebuilt it from a real savegame (exe 0x45AEF0..): the item is created, given
// its place, initialised - which zeroes the speeds just read, so one saved in
// flight starts to fall again from where it was - and made active, and only then
// gets the flare's age or the torch's flame. Shared by that reader and by the
// hub lists so the two cannot drift apart.
//
// The reader used to take CreateItem's answer as an index without looking at it;
// with the item table full that wrote the record over items[-1].
//
// Type 2 is an inventory item NG action 97 laid down (log 1246). InitialiseItem
// lifts a pickup by the part of its box below its origin; what was saved is the
// place where it already lies, so that is put back (TRNG's loader does not: there
// the item rises with every load).
static int16_t sgSpawnDroppedLight(const SG_HUB_LIGHT& light) {
	const char* what = light.type == SG_MADE_OBJECT ? "transformed object" : light.type == 2 ? "item" : light.type ? "torch" : "flare";

	if (light.type == 2 && (light.value < 0 || light.value >= NUMBER_OBJECTS ||
	                        (objects[light.value].loaded && objects[light.value].collision != PickUpCollision))) {
		Log(1, "sgSpawnDroppedLight: object %d is no inventory item and is left out", light.value);
		return NO_ITEM;
	}
	if (light.type == SG_MADE_OBJECT && (light.value < 0 || light.value >= NUMBER_OBJECTS || !NGSlotIsTransformTarget(light.value))) {
		Log(1, "sgSpawnDroppedLight: nothing in this level turns into object %d - left out", light.value);
		return NO_ITEM;
	}

	const int16_t object_number = light.type >= 2 ? (int16_t)light.value : light.type ? BURNING_TORCH_ITEM : FLARE_ITEM;

	// The room and the slot are a FILE's: a record that names a room this level
	// does not have, or an object it did not load, is left out.
	if (light.room_number < 0 || light.room_number >= number_rooms || !objects[object_number].loaded) {
		Log(1, "sgSpawnDroppedLight: a dropped %s in room %d is left out (%d rooms, object %s)",
		    what, (int32_t)light.room_number, (int32_t)number_rooms,
		    objects[object_number].loaded ? "loaded" : "not in this level");
		return NO_ITEM;
	}

	const int16_t item_number = CreateItem();
	if (item_number == NO_ITEM) {
		Log(1, "sgSpawnDroppedLight: no free item for a dropped %s", what);
		return NO_ITEM;
	}

	ITEM_INFO* item = &items[item_number];
	item->object_number = object_number;
	item->pos = light.pos;
	item->room_number = light.room_number;
	item->speed = light.speed;
	item->fallspeed = light.fallspeed;
	if (light.type >= 2)
		item->trigger_flags = 0;
	InitialiseItem(item_number);
	AddActiveItem(item_number);

	if (light.type == SG_MADE_OBJECT) {
		sgRestoreMadeObject(item_number, light);
	} else if (light.type == 2) {
		item->pos = light.pos;
		item->shade = (int16_t)0xC210;
	} else if (light.type)
		item->item_flags[3] = (int16_t)light.value;
	else
		item->data = (void*)size_t(light.value);

	return item_number;
}

// An inventory item lying in the level that the level did not place: NG action 97
// laid it down (TRNG 1.3.1.0, log 1246). TRNG saves every item made during play that
// is at work (DaSalvare 0x100da283) as type 2 of the classic flare block; the port
// writes that record for these only. Not the mechanical scarab, of which the stream
// has a record of its own (TRNG leaves it out too).
static bool sgIsLaidItem(const ITEM_INFO* item) {
	return ng_script_is_trng && item->active && item->object_number >= 0 && item->object_number < NUMBER_OBJECTS &&
	       objects[item->object_number].loaded && objects[item->object_number].collision == PickUpCollision &&
	       item->object_number != FLARE_ITEM && item->object_number != BURNING_TORCH_ITEM && item->object_number != CLOCKWORK_BEETLE;
}

// What action 102 turned something into (log 1252): of everything made during play only that has the slot of one of the
// level's PARAM_TRANSFORMER records. It is saved by TRNG's rule (DaSalvare): at work, or of a kind that always is
// (SlotSempreAttivo: ropes and pushables, the Animating slots) - and, here too, one that has nothing to do at all.
static bool sgIsMadeObject(const ITEM_INFO* item) {
	if (!ng_script_is_trng || item->object_number < 0 || item->object_number >= NUMBER_OBJECTS || item->object_number == CLOCKWORK_BEETLE ||
	        !NGSlotIsTransformTarget(item->object_number))
		return false;
	const bool always = (item->object_number >= 146 && item->object_number <= 160) ||
	                    (item->object_number >= ANIMATING1 && item->object_number <= ANIMATING16_MIP) || !objects[item->object_number].control;
	return (item->active || always) && RoomHoldingItem((int16_t)(item - items)) >= 0;
}

// The kind of record `item` (from level_items up) gets in the flare block and the hub lists, -1 = none.
static int32_t sgDroppedItemType(const ITEM_INFO* item) {
	if (item->active && item->object_number == FLARE_ITEM)
		return 0;
	if (item->active && item->object_number == BURNING_TORCH_ITEM)
		return 1;
	if (sgIsLaidItem(item))
		return 2;
	return sgIsMadeObject(item) ? SG_MADE_OBJECT : -1;
}

int32_t sgSavedItemNumber(int32_t item_number) {
	if (item_number < level_items)
		return item_number;
	if (item_number >= ITEM_COUNT || sgDroppedItemType(&items[item_number]) < 0)
		return -1;
	int32_t place = 0;
	for (int32_t i = level_items; i < item_number; i++)
		place += sgDroppedItemType(&items[i]) >= 0;
	return place < SG_HUB_LIGHTS_PER_LEVEL ? level_items + place : -1;
}

static void sgTakeMadeState(const ITEM_INFO* item, SG_MADE_STATE* made) {
	made->hit_points = item->hit_points;
	made->timer = item->timer;
	made->flags = (uint16_t)item->flags;
	made->bits = item->active | item->status << 1 | item->gravity_status << 3 | item->hit_status << 4 | item->collidable << 5 |
	             item->looked_at << 6 | item->dynamic_light << 7 | item->poisoned << 8 | item->ai_bits << 9 | item->really_active << 14;
	made->mesh_bits = (uint32_t)item->mesh_bits;
	memcpy(made->item_flags, item->item_flags, sizeof(made->item_flags));
	made->anim[0] = item->current_anim_state;
	made->anim[1] = item->goal_anim_state;
	made->anim[2] = item->required_anim_state;
	made->anim[3] = item->anim_number;
	made->anim[4] = item->frame_number;
	made->ocb = item->trigger_flags;
	made->after_death = item->after_death;
}

void sgMadeObjectsCollect(std::vector<SG_HUB_LIGHT>& list) {
	list.clear();
	for (int32_t i = level_items; i < ITEM_COUNT && list.size() < SG_HUB_LIGHTS_PER_LEVEL; i++) {
		const ITEM_INFO* item = &items[i];
		const int32_t type = sgDroppedItemType(item);
		if (type < 0)
			continue;
		SG_HUB_LIGHT light;
		memset(&light, 0, sizeof(light));
		light.type = (int16_t)type;
		light.pos = item->pos;
		light.room_number = item->room_number;
		light.speed = item->speed;
		light.fallspeed = item->fallspeed;
		light.value = type >= 2 ? (int32_t)item->object_number : type ? (int32_t)item->item_flags[3] : int32_t(size_t(item->data) & 0x7fff);
		if (type == SG_MADE_OBJECT)
			sgTakeMadeState(item, &light.made);
		list.push_back(light);
	}
}

void sgMadeObjectFinish(int32_t index, int32_t object_number, const SG_MADE_STATE& made) {
	const int32_t item_number = level_items + index;
	if (index < 0 || item_number >= ITEM_COUNT || items[item_number].object_number != object_number ||
	        !NGSlotIsTransformTarget(object_number) || RoomHoldingItem((int16_t)item_number) < 0)
		return;
	items[item_number].trigger_flags = made.ocb;
	items[item_number].after_death = made.after_death;
}

void sgHubLightsReset() {
	for (int32_t i = 0; i < SG_HUB_LIGHT_LEVELS; i++)
		sg_hub_lights[i].clear();
}

void sgHubLightsForgetLevel(int32_t level) {
	if (level <= 0 || level >= SG_HUB_LIGHT_LEVELS || sg_hub_lights[level].empty())
		return;
	if (sgHubLightsDebug()) {
		fprintf(stderr, "HUB_LIGHTS: level %d forgotten with %d dropped flares / torches\n", level,
		        (int32_t)sg_hub_lights[level].size());
		fflush(stderr);
	}
	sg_hub_lights[level].clear();
}

int32_t sgHubLightsCount(int32_t level) {
	return level > 0 && level < SG_HUB_LIGHT_LEVELS ? (int32_t)sg_hub_lights[level].size() : 0;
}

const SG_HUB_LIGHT* sgHubLightsOf(int32_t level) {
	return sgHubLightsCount(level) ? sg_hub_lights[level].data() : NULL;
}

void sgHubLightsPut(int32_t level, const SG_HUB_LIGHT* lights, int32_t count) {
	if (level <= 0 || level >= SG_HUB_LIGHT_LEVELS)
		return;
	if (count > SG_HUB_LIGHTS_PER_LEVEL)
		count = SG_HUB_LIGHTS_PER_LEVEL;
	sg_hub_lights[level].assign(lights, lights + (count > 0 ? count : 0));
	if (sgHubLightsDebug()) {
		fprintf(stderr, "HUB_LIGHTS: level %d has %d dropped flares / torches in the savegame\n", level,
		        (int32_t)sg_hub_lights[level].size());
		fflush(stderr);
	}
}

void sgHubLightsInsert(int32_t level, int32_t index, const SG_HUB_LIGHT& light) {
	if (level <= 0 || level >= SG_HUB_LIGHT_LEVELS || sg_hub_lights[level].size() >= SG_HUB_LIGHTS_PER_LEVEL)
		return;
	std::vector<SG_HUB_LIGHT>& list = sg_hub_lights[level];
	list.insert(index < (int32_t)list.size() ? list.begin() + index : list.end(), light);
}

// The same items, by the same test, as SaveLevelData's block for a real save.
void sgHubLightsStoreLevel(int32_t level) {
	if (level <= 0 || level >= SG_HUB_LIGHT_LEVELS)
		return;

	std::vector<SG_HUB_LIGHT>& list = sg_hub_lights[level];
	sgMadeObjectsCollect(list);

	for (size_t i = 0; i < list.size() && sgHubLightsDebug(); i++) {
		const SG_HUB_LIGHT& light = list[i];
		fprintf(stderr, "HUB_LIGHTS: level %d keeps a %s at (%d, %d, %d) room %d, %s %d\n", level,
		        sgHubLightName(light.type), light.pos.x_pos, light.pos.y_pos, light.pos.z_pos,
		        (int32_t)light.room_number, light.type >= 2 ? "object" : light.type ? "burning" : "age", light.value);
		fflush(stderr);
	}

	if (sgHubLightsDebug() && list.empty()) {
		fprintf(stderr, "HUB_LIGHTS: level %d left with no dropped flare or torch\n", level);
		fflush(stderr);
	}
}

void sgHubLightsRestoreLevel(int32_t level) {
	if (level <= 0 || level >= SG_HUB_LIGHT_LEVELS)
		return;

	std::vector<SG_HUB_LIGHT>& list = sg_hub_lights[level];

	for (size_t i = 0; i < list.size(); i++) {
		const int16_t item_number = sgSpawnDroppedLight(list[i]);

		if (sgHubLightsDebug()) {
			fprintf(stderr, "HUB_LIGHTS: level %d gets back a %s at (%d, %d, %d) room %d, %s %d - item %d\n", level,
			        sgHubLightName(list[i].type), list[i].pos.x_pos, list[i].pos.y_pos, list[i].pos.z_pos,
			        (int32_t)list[i].room_number, list[i].type >= 2 ? "object" : list[i].type ? "burning" : "age", list[i].value,
			        (int32_t)item_number);
			fflush(stderr);
		}
	}

	// The lists hold the levels the player is NOT in. This one is live again.
	list.clear();
}

// Mesh `number` of `slot` as the level FILE has it - the level's own table, not
// meshes[], in which flipeffects exchange entries. NULL: no such mesh here.
static int16_t* sgSlotMesh(int32_t slot, int32_t number) {
	const OBJECT_INFO* obj = &objects[slot];
	if (!obj->loaded || number >= (int32_t)obj->nmeshes || !mesh_vtxbuf)
		return NULL;
	const int32_t entry = (int32_t)obj->mesh_index + number * 2;
	return entry >= 0 && entry < num_level_meshes ? (int16_t*)mesh_vtxbuf[entry] : NULL;
}

static void sgNoteWhatLaraCarries() {
	memset(&sg_lara_carries, 0, sizeof(sg_lara_carries));
	sg_lara_carries.noted = true;
	sg_lara_carries.level = gfCurrentLevel;

	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		const int16_t* mesh = lara.mesh_ptrs[i];
		int16_t slot = SG_LARA_MESH_UNKNOWN, number = (int16_t)i;

		if (mesh) {
			// What her own table holds is hers, an outfit put on included (log 1247).
			if (meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2] == mesh ||
			        sgSlotMesh(T4PlusGetLaraSkinSlotID(), i) == mesh || sgSlotMesh(T4PlusGetLaraSlotID(), i) == mesh)
				slot = SG_LARA_MESH_OWN;
			// The same part of the body first - the usual case - then any.
			for (int32_t s = 0; s < NUMBER_OBJECTS && slot == SG_LARA_MESH_UNKNOWN; s++) {
				if (sgSlotMesh(s, i) == mesh)
					slot = (int16_t)s;
			}
			for (int32_t s = 0; s < NUMBER_OBJECTS && slot == SG_LARA_MESH_UNKNOWN; s++) {
				for (int32_t k = 0; k < (int32_t)objects[s].nmeshes; k++) {
					if (sgSlotMesh(s, k) == mesh) {
						slot = (int16_t)s;
						number = (int16_t)k;
						break;
					}
				}
			}
		}

		sg_lara_carries.mesh_slot[i] = slot;
		sg_lara_carries.mesh_number[i] = number;
	}

	if (lara.weapon_item != NO_ITEM) {
		const ITEM_INFO* weapon = &items[lara.weapon_item];
		sg_lara_carries.weapon_anim = (int16_t)(weapon->anim_number - objects[weapon->object_number].anim_index);
		sg_lara_carries.weapon_frame = (int16_t)(weapon->frame_number - anims[weapon->anim_number].frame_base);
	}

	// Thrown or dropped, the torch leaves her hand at these frames (DoFlameTorch).
	sg_lara_carries.torch_in_hand = lara.gun_type == WEAPON_TORCH &&
	                                !(lara.left_arm.lock == 1 && lara.left_arm.frame_number >= 12) &&
	                                !(lara.left_arm.lock == 2 && lara.left_arm.frame_number >= 36);
	sg_lara_carries.torch.type = 1;
	sg_lara_carries.torch.pos = sg_lara_left_at;
	sg_lara_carries.torch.pos.x_rot = 0;
	sg_lara_carries.torch.pos.z_rot = 0;
	sg_lara_carries.torch.room_number = sg_lara_left_room;
	sg_lara_carries.torch.value = lara.LitTorch;
}

// After RestoreLaraData, in the new level.
static void sgReseatWhatLaraCarries() {
	if (!sg_lara_carries.noted)
		return;
	sg_lara_carries.noted = false;

	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		const int32_t slot = sg_lara_carries.mesh_slot[i];
		const int32_t number = sg_lara_carries.mesh_number[i];
		int16_t* const before = lara.mesh_ptrs[i];

		if (slot == SG_LARA_MESH_UNKNOWN)
			continue;

		int16_t* const own = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2];
		int16_t* const mesh = slot == SG_LARA_MESH_OWN ? own : sgSlotMesh(slot, number);
		const bool there = mesh != NULL;
		lara.mesh_ptrs[i] = there ? mesh : own;
		lara_mesh_restored_from_classic_chunk[i] = there;

		if (sgHubLightsDebug() && lara.mesh_ptrs[i] != before) {
			fprintf(stderr, "LARA_CARRIES: her mesh %d is slot %d's %d%s - the level's mesh %d, not %d\n", i, slot, number,
			        there ? "" : ", which this level does not have", NGMeshEntryOfPointer(lara.mesh_ptrs[i]),
			        NGMeshEntryOfPointer(before));
			fflush(stderr);
		}
	}

	if (lara.weapon_item != NO_ITEM) {
		ITEM_INFO* weapon = &items[lara.weapon_item];
		const int32_t anim = objects[weapon->object_number].anim_index + sg_lara_carries.weapon_anim;

		if (objects[weapon->object_number].loaded && anim >= 0 && anim < num_anims) {
			if (sgHubLightsDebug() && weapon->anim_number != anim) {
				fprintf(stderr, "LARA_CARRIES: her weapon's animation %d is %d here\n", (int32_t)weapon->anim_number, anim);
				fflush(stderr);
			}
			weapon->anim_number = (int16_t)anim;
			weapon->frame_number = (int16_t)(anims[anim].frame_base + sg_lara_carries.weapon_frame);
		}
	}

	if (lara.gun_type != WEAPON_TORCH)
		return;

	if (objects[TORCH_ANIM].loaded) {
		// DoFlameTorch's three: held (or being lit), thrown, dropped.
		lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index +
		                            (lara.left_arm.lock == 1 ? 1 : lara.left_arm.lock == 2 ? 2 : 0);
		lara.left_arm.frame_base = anims[lara.left_arm.anim_number].frame_ptr;
		return;
	}

	// No torch in this level: it stays behind, and her hands are as after a throw.
	if (sg_lara_carries.torch_in_hand && sg_lara_carries.level > 0 && sg_lara_carries.level < SG_HUB_LIGHT_LEVELS &&
	        sg_hub_lights[sg_lara_carries.level].size() < SG_HUB_LIGHTS_PER_LEVEL) {
		sg_hub_lights[sg_lara_carries.level].push_back(sg_lara_carries.torch);
		Log(2, "sgRestoreLevel: level %d has no torch - the one in Lara's hand stays behind in level %d, at (%d, %d, %d).",
		    (int32_t)gfCurrentLevel, sg_lara_carries.level, sg_lara_carries.torch.pos.x_pos,
		    sg_lara_carries.torch.pos.y_pos, sg_lara_carries.torch.pos.z_pos);
	}

	lara.flare_control_left = 0;
	lara.LitTorch = 0;
	lara.left_arm.lock = 0;
	lara.left_arm.frame_number = 0;
	lara.gun_type = lara.last_gun_type;
	lara.request_gun_type = WEAPON_NONE;
	lara.gun_status = LG_NO_ARMS;
}

// See RestoreLevelData's cleared-body branch, further down this file.
void NGFinalizePendingClearedBodyHeals();

bool sgHubHoldsLevel(int32_t level) {
	for (int32_t i = 0; level > 0 && i < MAX_HUB_LEVELS; i++) {
		if (savegame.HubLevels[i] == level)
			return true;
	}
	return false;
}

void sgRestoreLevel() {
	AIOBJECT* lsp;
	ITEM_INFO* item;
	FLOOR_INFO* floor;

	// TEMP DEBUG (sleigh/teleporter repro)
	if (T4P_GETENV("T4P_DEBUG_RESTORE_LEVEL")) {
		int32_t hub_slot = OpenSaveGame(gfCurrentLevel, 0);
		fprintf(stderr, "sgRestoreLevel: gfCurrentLevel=%d hub_slot=%d gfRequiredStartPos=%d pistols_ammo_before=%d saved_pistols_ammo=%d\n",
		        gfCurrentLevel, hub_slot, gfRequiredStartPos, (int32_t)lara.num_pistols_ammo, (int32_t)savegame.Lara.num_pistols_ammo);
		fflush(stderr);
	}

	if (OpenSaveGame(gfCurrentLevel, 0) >= 0) {
		RestoreLevelData(false, get_game_mod_global_info()->trng_savegames);

		// The flares, torches and objects made during play that were left here (log 925): the
		// level's blob has none - RestoreLevelData(false) skipped that block as the writer
		// did - so they come from the port's own list. Here, where a file has them, since log
		// 1252: before Lara's weapon takes an item and before the NG block names any of them
		// by its number (sgSavedItemNumber).
		sgHubLightsRestoreLevel(gfCurrentLevel);

		// T4Plus
		T4PlusEnterLevel(gfCurrentLevel, false);
		RestoreLaraData(0);
		sgReseatWhatLaraCarries();

		// ...and the TRNG half, in the same order sgRestoreGame applies it
		// (after the level data and Lara's). NGLevelSetup() has already run -
		// it is the tail of InitialiseLevel, which is over by the time the
		// gameflow reaches here - so this puts back what its resets cleared:
		// the hub's Lara block, then this level's own block (log 1011).
		NGHubRestoreLevel(gfCurrentLevel, true);

		// The same tail sgRestoreGame runs after ITS NG restore, for the same
		// three reasons (2026-11-13, log 707). None of it ran on this path:
		// a script-killed actor was judged before chunk 0x8455 had been read
		// and came back alive; a killed TokyoSU NPC kept the full health and
		// idle pose the level load gave it, ready for its trigger to revive
		// it; and the hit points chunk 0x845A queued were never applied here
		// - they stayed queued and landed on whichever level was LOADED next.
		NGFinalizePendingClearedBodyHeals();
		NGTokyoSUHideUntriggeredNPCs(false);
		NGTokyoSUApplyRestoredHitPoints();
	} else {
		// A level the hub does not know starts as built; a list still kept for
		// it belongs to a visit the hub has dropped.
		sgHubLightsForgetLevel(gfCurrentLevel);

		// Carry Lara's inventory forward from the level just left BEFORE
		// applying this level's own Equipment= records, not after. The
		// manual is explicit that Equipment= "forces" specific slots ON TOP
		// of the default carryover ("By default Lara starts the first level
		// or a level after a Reset-Hub command with the same equipment...
		// Using the Equipment command can force a different amount"). With
		// the old order, T4PlusEnterLevel's Equipment application ran first
		// and was immediately overwritten by this unconditional restore, so
		// every level's Equipment= record was silently discarded except on
		// a level entered as the very first level of a new game (the one
		// caller that reaches T4PlusEnterLevel without going through
		// sgRestoreLevel at all). TRBiohazard's "The Mines" surfaced this:
		// an earlier level's `Equipment= PISTOLS_AMMO_ITEM, 0` (correctly
		// applied on ITS OWN first-entry) kept getting carried forward
		// wholesale into every later level, permanently pinning pistol ammo
		// at 0 instead of the intended -1 (unlimited) once any later
		// level's own Equipment= tried to restore it.
		RestoreLaraData(0);
		sgReseatWhatLaraCarries();

		// T4Plus
		T4PlusEnterLevel(gfCurrentLevel, true);

		// What follows the player from the level just left - the global
		// variables, the diary, Lara's own records - as TRNG's level start
		// applies its hub's Lara block to every level not loaded from a
		// savegame (log 1011). A Reset-Hub level change has emptied it.
		NGHubRestoreLevel(gfCurrentLevel, false);
	}

	if (T4P_GETENV("T4P_DEBUG_RESTORE_LEVEL")) {
		fprintf(stderr, "sgRestoreLevel: gfCurrentLevel=%d pistols_ammo_after=%d pistols_type_carried=%d\n",
		        gfCurrentLevel, (int32_t)lara.num_pistols_ammo, (int32_t)lara.pistols_type_carried);
		fflush(stderr);
	}

	if (gfRequiredStartPos) {
		lsp = &AIObjects[gfRequiredStartPos - 1];
		lara_item->pos.x_pos = lsp->x;
		lara_item->pos.y_pos = lsp->y;
		lara_item->pos.z_pos = lsp->z;
		lara_item->pos.y_rot = lsp->y_rot;

		if (lara_item->room_number != lsp->room_number) {
			ItemNewRoom(lara.item_number, lsp->room_number);
		}
	}

	InitialiseLaraAnims(lara_item);

	// Re-seat Lara on her saved vehicle. Shared with sgRestoreGame (the full
	// load-menu restore) so both restore paths reconstruct the ride identically.
	// The room/position heal must run first - the re-seat trusts Lara's room.
	HealLaraRoomPositionMismatch();
	RestoreLaraVehicle(true);
}

void CreateCheckSum() {
	char* ptr;
	int8_t checksum;

	savegame.Checksum = 0;
	ptr = (char*)&savegame;
	checksum = 0;

	for (int32_t i = 0; i < sizeof(LEGACY_SAVEGAME_INFO); i++)
		checksum += *ptr++;

	savegame.Checksum = -checksum;
}

// BACKSTOP for a game that fills even the enlarged buffer: throw away the OLDEST
// hub level's block, slide everything after it down, and let the caller write the
// current level again from the room that frees. Returns false when there is
// nothing left to drop (fewer than two levels in the table), which is when the
// clamp in WriteSG has to take over.
//
// Dropping the oldest is the least-bad choice: the block only matters if the game
// sends the player BACK to that level, while the level being saved right now is
// the one whose state the player is about to reload. Stock tomb4 makes no choice
// at all - it writes past the end of the buffer and into the rope zone.
static bool sgDropOldestHubLevel(const char* why = "buffer full") {
	if (savegame.HubLevels[0] == 0 || savegame.HubLevels[1] == 0)
		return false;

	uint16_t dropped_offset = savegame.HubOffsets[0];
	// The blocks are contiguous, so the first one ends where the second begins.
	// Prefer that to HubSizes[0]: a table that ever held ten levels - written by
	// a build before log 706, or by the original engine - carries a HubSizes[0]
	// overwritten with the end offset of the whole buffer (see SaveHubData), and
	// dropping by that size slid garbage over every remaining level.
	uint16_t dropped_size = savegame.HubSizes[0];
	if (savegame.HubOffsets[1] > dropped_offset)
		dropped_size = (uint16_t)(savegame.HubOffsets[1] - dropped_offset);
	if (dropped_size == 0)
		return false;

	// Everything after the dropped block slides down over it. The tail bytes are
	// beyond the last level's data, so what lands there does not matter, but keep
	// the move inside the buffer.
	int32_t move_from = (int32_t)dropped_offset + (int32_t)dropped_size;
	if (move_from > SAVEGAME_BUFFER_SIZE)
		return false;
	memmove(&savegame.buffer[dropped_offset], &savegame.buffer[move_from],
	        SAVEGAME_BUFFER_SIZE - move_from);

	Log(1, "sgDropOldestHubLevel: %s - dropping hub level %d (%d bytes at "
	       "offset %d) to make room for level %d.",
	    why, (int32_t)savegame.HubLevels[0], (int32_t)dropped_size, (int32_t)dropped_offset,
	    (int32_t)gfCurrentLevel);

	// The TRNG half of that level's state goes with it: the classic block is
	// what decides whether a level is restored or started fresh.
	NGHubForgetLevel(savegame.HubLevels[0]);

	for (int32_t i = 0; i < MAX_HUB_LEVELS - 1; i++) {
		savegame.HubLevels[i] = savegame.HubLevels[i + 1];
		savegame.HubOffsets[i] = (uint16_t)(savegame.HubOffsets[i + 1] >= dropped_size
		                                    ? savegame.HubOffsets[i + 1] - dropped_size
		                                    : 0);
		savegame.HubSizes[i] = savegame.HubSizes[i + 1];
	}
	savegame.HubLevels[MAX_HUB_LEVELS - 1] = 0;
	savegame.HubOffsets[MAX_HUB_LEVELS - 1] = 0;
	savegame.HubSizes[MAX_HUB_LEVELS - 1] = 0;

	// The first free slot must start where the last used one ends - OpenSaveGame
	// takes its write position from HubOffsets[first free]. The shift above keeps
	// that true while the table has room; when it was FULL the freed last slot
	// has just been zeroed.
	for (int32_t i = 1; i < MAX_HUB_LEVELS; i++) {
		if (savegame.HubLevels[i] == 0) {
			savegame.HubOffsets[i] = (uint16_t)(savegame.HubOffsets[i - 1] + savegame.HubSizes[i - 1]);
			break;
		}
	}

	return true;
}

// One save pass, retried against a shrinking hub table until the current level's
// data fits. `full` is SaveLevelData's first argument (0 = the level-to-level
// carry-over save, 1 = a real savegame).
static int32_t sgWriteCurrentLevel(int32_t full) {
	int32_t level_index = -1;

	for (int32_t attempt = 0; attempt < MAX_HUB_LEVELS; attempt++) {
		level_index = OpenSaveGame(gfCurrentLevel, 1);
		SaveLevelData(full, get_game_mod_global_info()->trng_savegames);
		SaveLaraData();

		if (!sgGetOverflowBytes())
			break;
		if (!sgDropOldestHubLevel())
			break;   // nothing left to give; WriteSG's clamp already truncated
	}

	SaveHubData(level_index);
	return level_index;
}

void sgSaveLevel() {
	NGStandbyLeaveLevel();   // its key lock is not the level's (log 1224)
	sgWriteCurrentLevel(0);

	// The classic half of the level's state has just gone into savegame.buffer;
	// the TRNG half has nowhere to go without this. See the NG HUB comment in
	// trng_savegame.h - without it, walking out of a level and back in reset
	// every NG per-level state, which is what emptied Mists of Avalon's
	// Research PDA of the four book pages.
	NGHubStoreLevel(gfCurrentLevel);

	// ...and neither half has the flares and torches lying about (log 925).
	// After the write above: a full buffer may just have dropped the oldest
	// level, and its list with it.
	sgHubLightsStoreLevel(gfCurrentLevel);

	sgNoteWhatLaraCarries();
}

void sgSaveGame(bool silent_backup) {
	// Plugin_AODfanChocolateFanTR1's handler of the same patch 72, before TRNG's own code: the save crystal this save
	// uses up (log 1265).
	if (!silent_backup)
		NGTR1CrystalsBeforeSave();
	// GT_SAVED_SAVEGAME (type 17, log 1199): TRNG's patch 72 at the head of this routine
	// (tomb4.exe, where it stores the level number and the time) calls PrimaSalvaSaveGame
	// (1.3.0.7 0x100ca616), which fires it with the parameter ignored - for the save panel
	// and flipeffect 97's silent backup alike, before anything is written. Only a TRNG
	// script has GlobalTriggers, so other games find none.
	// Not for a conversion (CONVERT=, log 1292): the player saved months ago, and what that save's
	// trigger did is in the file.
	if (!T4PConvertRuns())
		NGDetectedGlobalTriggerEvent(GT_SAVED_SAVEGAME, -1, true);
	NGStandbyBeforeSave();   // the same routine's next act (0x100CA62E, log 1224)
	savegame.Game.Timer = GameTimer;
	savegame.CurrentLevel ^= (gfCurrentLevel ^ savegame.CurrentLevel) & 0x7F;
	savegame.fog_colour.r = gfVolumetricFog.r;
	savegame.fog_colour.g = gfVolumetricFog.g;
	savegame.fog_colour.b = gfVolumetricFog.b;
	// The header fields above are set BEFORE the write pass: OpenSaveGame no
	// longer runs only once here, and everything it and SaveLevelData read must
	// be in place for every attempt.
	sgWriteCurrentLevel(1);
	CreateCheckSum();

	// TRNG
	if (get_game_mod_global_info()->trng_savegames) {
		NGWriteNGSavegameInfo();
	} else {
		// A game without TRNG has no NG block - unless the port has something
		// of its own to carry (log 925). Also clears a block left in memory by
		// the file this session was loaded from.
		NGWritePrivateSavegameInfo();
	}
}

void sgRestoreGame() {
	OpenSaveGame(savegame.CurrentLevel & 0x7F, 0);
	GameTimer = savegame.Game.Timer;
	gfCurrentLevel = savegame.CurrentLevel & 0x7F;
	// The second argument is the form SaveLevelData wrote (32 flipmaps or 10).
	// It was "the file has an NG block" alone, which meant "a TRNG game" while
	// only those had one; since log 925 a plain game's file can carry a block of
	// the port's own chunks.
	RestoreLevelData(true, NGIsNGSavegame() && get_game_mod_global_info()->trng_savegames);
	RestoreLaraData(true);
	T4PDebugMeshRhandCheckpoint("after-RestoreLaraData-call");

	// TRNG. The hub is emptied first so the loaded file is the only source of
	// it: whatever levels this session had walked through belong to the game
	// being thrown away, not to the one being loaded. Chunk 0x8461, parsed
	// below, refills it.
	NGHubReset();
	sg_lara_carries.noted = false;   // it belongs to the game being thrown away (log 1022)
	NGAkyVMix02ResetGlobalVariables();
	NGReadNGSavegameInfo();
	// The relight RestoreLaraData deferred: TRNG's patch 0xCB (log 949).
	NGRestoreLaraBurnAfterLoad();
	// A cutscene shot the save holds takes its camera object again once every
	// chunk is read (TRNG 0x100b1d3a, log 930); NGHubRestoreLevel does the same.
	NGCutsceneCameraAfterLoad();
	// Action 92's mesh exchanges are made again on the freshly loaded level
	// (TRNG 0x100d0eda, log 931); NGHubRestoreLevel does the same.
	NGObjectMeshSwapsAfterLoad();
	// The pop-up image that was up opens again, after the CD tracks the reader
	// restored (TRNG 0x100cbd4b, log 1015); NGHubRestoreLevel does the same.
	NGPopupImageAfterLoad();
	NGOrganizersAfterLoad();   // chunk 0x801E (log 1051)
	T4PDebugMeshRhandCheckpoint("after-NGReadNGSavegameInfo");

	// A climbable pushable saved UNDER its own floor (log 576) - has to run
	// after chunk 0x8006 has had its say on positions.
	NGClimbablePushableHealSunkAll();

	// See RestoreLevelData's cleared-body branch: the third heal exemption
	// (log 429) needed chunk 0x8455, just parsed above, and had to wait.
	NGFinalizePendingClearedBodyHeals();

	// Save-compat heal for saves stranded by the (fixed) SINGLE_SHOT_RESUMED
	// re-arm bug - no-op unless the exact broken state is detected.
	NGApplyYesheSaveStateHeal();

	// Re-hide TokyoSU ambush NPCs that the just-restored save left as
	// untriggered-but-visible (the restore re-instates the saved status,
	// undoing the hide NGLevelSetup applied). A triggered NPC is left alone.
	NGTokyoSUHideUntriggeredNPCs(false);

	// ...and put back the health those NPCs had when the game was saved. That
	// call re-seeds an "uninitialised" NPC to full, and for these slots the
	// stock stream carries no hit_points at all (save_hitpoints is
	// deliberately clear - log 456), so without this every reload handed a
	// damaged boss back at full health. Chunk 0x845A, parsed earlier; it has
	// to be applied here, after the re-seed it exists to undo.
	NGTokyoSUApplyRestoredHitPoints();

	// Re-seat Lara on her saved vehicle (minecart / jeep / bike). This was
	// MISSING from the full restore path, so a mid-minecart-ride save came back
	// with Lara and the cart unlinked and invisible. See RestoreLaraVehicle.
	// The room/position heal must run first - the re-seat trusts Lara's room.
	HealLaraRoomPositionMismatch();
	RestoreLaraVehicle(false, true);

	// Lara stands where she was saved: the CAMERA that follows her on an axis
	// (flipeffects 119 / 123) is put back beside her (log 1035).
	NGCameraRecordsAfterLoad();
}

int32_t OpenSaveGame(uint8_t current_level, int32_t saving) {
	uint16_t* curOffset;
	uint16_t* nexOffset;
	int32_t index, i, j;

	index = 0;

	while (index < MAX_HUB_LEVELS && savegame.HubLevels[index] != current_level) {
		index++;
	}

	if (saving == 1) {
		j = index + 1;
		i = index;

		if (index < MAX_HUB_LEVELS) {
			while (j < MAX_HUB_LEVELS) {
				curOffset = &savegame.HubOffsets[i];
				nexOffset = &savegame.HubOffsets[j];

				if (!savegame.HubLevels[j]) {
					break;
				}

				memcpy(&savegame.buffer[curOffset[0]], &savegame.buffer[nexOffset[0]], nexOffset[MAX_HUB_LEVELS]);
				curOffset[MAX_HUB_LEVELS] = nexOffset[MAX_HUB_LEVELS];
				nexOffset[0] = curOffset[0] + curOffset[MAX_HUB_LEVELS];
				savegame.HubLevels[i] = savegame.HubLevels[j];
				i++;
				j++;
			}

			savegame.HubLevels[i] = 0;
		}

		for (index = 0; index < MAX_HUB_LEVELS; index++) {
			if (!savegame.HubLevels[index]) {
				break;
			}
		}

		// The compaction above frees a slot whenever the level being saved was
		// already in the table, so this normally finds one. If it does not - a
		// game whose player has visited more than MAX_HUB_LEVELS distinct levels
		// without any of them being re-saved - `index` is MAX_HUB_LEVELS, and
		// writing HubLevels[index] then reading HubOffsets[index] runs off the
		// end of both arrays and into the next field of the struct. Drop the
		// OLDEST level and append: the oldest is the one the player is least
		// likely to walk back into.
		//
		// This used to reuse the LAST slot while saying it dropped the oldest.
		// The table is filled in the order levels are left, so the last slot is
		// the level visited just before this one - the likeliest to be
		// re-entered - and on return it started fresh (code review 2026-11-13,
		// log 706).
		if (index >= MAX_HUB_LEVELS) {
			if (sgDropOldestHubLevel("hub table full")) {
				for (index = 0; index < MAX_HUB_LEVELS; index++) {
					if (!savegame.HubLevels[index]) {
						break;
					}
				}
			}
			if (index >= MAX_HUB_LEVELS) {
				// Nothing could be dropped; the old fallback keeps the write
				// inside the arrays.
				index = MAX_HUB_LEVELS - 1;
				Log(1, "OpenSaveGame: hub table full (%d levels) and nothing to drop - "
				       "reusing the last slot for level %d.",
				    MAX_HUB_LEVELS, (int32_t)current_level);
			}
		}

		savegame.HubLevels[index] = current_level;
		SGcount = savegame.HubOffsets[index];
		SGpoint = &savegame.buffer[SGcount];
		sg_read_blob_end = -1;
		sgResetOverflowTracking();
		return index;
	}

	if (index < MAX_HUB_LEVELS) {
		SGcount = savegame.HubOffsets[index];
		SGpoint = &savegame.buffer[SGcount];
		sg_read_blob_end = (int32_t)savegame.HubOffsets[index] + (int32_t)savegame.HubSizes[index];
		sgResetOverflowTracking();
		return index;
	}

	return -1;
}

// SAVEGAME FORMAT COMPATIBILITY - read before changing anything below.
//
// TR players routinely EXCHANGE savegames, above all to get past sections they
// cannot complete, so this file's layout is a user-facing compatibility
// surface rather than an internal detail. Savegames written by the original
// Windows tomb4.exe/TRNG do still load here: verified against two shipped
// inside level packs, a plain TRLE one from 2019 and a TRNG 1.3 one from 2024,
// both of which restore their items and Lara correctly. (The TRNG one's NG
// block degrades gracefully - a couple of chunks we do not implement are
// skipped by size. The reverse direction, the original engine reading OUR
// saves, has never been tested.)
//
// Two blocks, with very different properties:
//
//   * This classic TR4 block has NO version field and NO framing. Every change
//     is a hard break that no reader can detect. Avoid changing it; where it is
//     genuinely unavoidable, gate the change on a config flag the way
//     `use_full_flipmask` (= trng_savegames) gates the 10-vs-32-entry flipmap
//     block below.
//   * The NG block in trng_savegame.cpp is self-describing - size + ident per
//     chunk, unknown chunks skipped by size, size mismatches re-synced. THAT is
//     the correct place to add anything new. Custom chunks 0x8433-0x8437 live
//     there for exactly this reason.
//
// Deliberate divergences already present in this block, all justified:
// MAX_FLIPMAPS 10 -> 32 (mirrors TRNG, flag-gated); the dropped flare/torch
// and clockwork-beetle scans raised from the stock 256-item cap to ITEM_COUNT
// (the 256 cap silently dropped every dropped torch in any level with 256+
// placed items - only the flare/torch one alters the entry count, and only for
// such levels); and ng_global_alfa/beta/delta appended at the end.
void SaveLevelData(bool full_save, bool use_full_flipmask) {
	ITEM_INFO* item;
	ROOM_INFO* r;
	OBJECT_INFO* obj;
	MESH_INFO* mesh;
	CREATURE_INFO* creature;
	uint32_t flags;
	int32_t flare_age;
	uint16_t packed;
	int16_t pos, word;
	uint8_t byte;
	int8_t lflags;
	uint32_t flipmap_mask = 0;
	size_t flipmap_bitcount = 0;

	WriteSG(&FmvSceneTriggered, sizeof(int32_t));
	WriteSG(&GLOBAL_lastinvitem, sizeof(int32_t));
	word = 0;

	if (use_full_flipmask) {
		flipmap_bitcount = 32;
	} else {
		flipmap_bitcount = 10;
	}

	for (size_t i = 0; i < flipmap_bitcount; i++) {
		if (flip_stats[i]) {
			flipmap_mask |= (1 << i);
		}
	}

	if (use_full_flipmask) {
		WriteSG(&flipmap_mask, sizeof(uint32_t));
	} else {
		uint16_t flipmap_mask_16 = (uint16_t)(flipmap_mask & 0xffff);
		WriteSG(&flipmap_mask_16, sizeof(uint16_t));
	}

	for (size_t i = 0; i < flipmap_bitcount; i++) {
		word = int16_t(flipmap[i] >> 8);
		WriteSG(&word, sizeof(int16_t));
	}

	WriteSG(&flipeffect, sizeof(int32_t));
	WriteSG(&fliptimer, sizeof(int32_t));
	WriteSG(&flip_status, sizeof(int32_t));
	WriteSG(cd_flags, 128);
	WriteSG(&CurrentAtmosphere, sizeof(uint8_t));

	word = 0;
	int32_t shatter_bit_idx = 0;

	for (int32_t i = 0; i < number_rooms; i++) {
		r = &room[i];

		for (int32_t j = 0; j < r->num_meshes; j++) {
			mesh = &r->mesh[j];

			if (get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].record_shatter_state_in_savegames) {
				word |= ((mesh->Flags & 1) << shatter_bit_idx);
				shatter_bit_idx++;

				if (shatter_bit_idx == 16) {
					WriteSG(&word, sizeof(int16_t));
					shatter_bit_idx = 0;
					word = 0;
				}
			}
		}
	}

	if (shatter_bit_idx) {
		WriteSG(&word, sizeof(int16_t));
	}

	byte = 0;

	for (int32_t i = 0; i < MAX_LIBRARY_TABS; i++) {
		byte |= LibraryTab[i] << i;
	}

	WriteSG(&byte, sizeof(uint8_t));
	WriteSG(&CurrentSequence, sizeof(uint8_t));
	byte = 0;

	for (int32_t i = 0; i < MAX_USED_SEQUENCES; i++) {
		byte |= SequenceUsed[i] << i;
	}

	WriteSG(&byte, sizeof(uint8_t));
	WriteSG(Sequences, MAX_SEQUENCES);

	for (int32_t i = 0; i < number_cameras; i++) {
		WriteSG(&camera.fixed[i].flags, sizeof(int16_t));
	}

	for (int32_t i = 0; i < number_spotcams; i++) {
		WriteSG(&SpotCam[i].flags, sizeof(int16_t));
	}

	for (int32_t i = 0; i < level_items; i++) {
		item = &items[i];
		obj = &objects[item->object_number];
		packed = 0;
		// Lara leaning in a crawl is a pose of this port's: the save holds the original's
		// 0, which its engine would keep for good - above water it levels her roll, not
		// her pitch. Loaded here she leans again within a few frames (log 1042).
		int16_t x_rot = item == lara_item && T4PLaraIsLeaning() ? 0 : item->pos.x_rot;

		// `obj->intelligent` guard added: `after_death` is NOT only a corpse
		// counter in this engine. draw.cpp writes a TRNG *fade override* into
		// item->after_death every frame an item is faded, and never clears it -
		// so a live, perfectly ordinary item that was faded once looked like a
		// corpse here, got written as a cleared body with its POSITION
		// DISCARDED, and came back invisible at its authored position.
		//
		// Worse, it compounded: the restore marks such an item
		// IFL_CLEARBODY | IFL_INVISIBLE, which makes it take this same branch on
		// every later save regardless of after_death. Measured on Movement At
		// The Monastery: a fresh game saves ONE item this way, a late
		// savegame EIGHTY-FIVE - including the kitchen pushable that had been
		// pushed onto the balcony, which is why it vanished.
		//
		// Only a creature leaves a corpse, so only a creature may take the
		// after_death route. The IFL_CLEARBODY route is untouched (KillItem sets
		// it deliberately), and the senet-piece exclusion below is kept as it
		// was. Nothing about the on-disk format changes, so savegame
		// interoperability with the real engine is unaffected.
		// Which items take this branch is TRNG's rule in a TRNG game (patches
		// 0x11A and 0xBE: a keep-dead level saves its bodies whole) - log 792.
		if (NGSaveWritesClearedBody(item)) {
			// This is the "cleared body" path: the item is written as a bare
			// marker and its POSITION IS NOT SAVED. On load it is KillItem()'d,
			// marked ITEM_DEACTIVATED | IFL_INVISIBLE and left at the position
			// the level file gives it.
			//
			// That is right for a corpse and wrong for anything else, so say so
			// when a non-creature takes it. Movement At The Monastery's kitchen
			// pushable did: it was pushed onto the balcony, saved, and came back
			// invisible at its original spot. Note `after_death` is not only a
			// death counter here - draw.cpp writes a TRNG *fade override* into
			// it every frame, and never clears it, so a purely visual fade can
			// send a live item down this path. Which of the two conditions fires
			// is exactly what this line pins down.
			if (!obj->intelligent) {
				Log(1, "sgWriteLevelData: item %d (obj %d) saved as CLEARED BODY - position discarded. flags=%#x after_death=%d status=%d",
				    i, item->object_number, item->flags, (int32_t)item->after_death, item->status);
			}

			packed = 0x2000;
			WriteSG(&packed, sizeof(uint16_t));
		} else {
			if (item->flags & (IFL_CODEBITS | IFL_INVISIBLE | IFL_TRIGGERED) || item->object_number == T4PlusGetLaraSlotID() && full_save) {
				packed = 0x8000;

				if (x_rot) {
					packed |= 1;
				}

				if (item->pos.z_rot) {
					packed |= 2;
				}

				if (item->pos.x_pos & 1) {
					packed |= 4;
				}

				if (item->pos.y_pos & 1) {
					packed |= 8;
				}

				if (item->pos.z_pos & 1) {
					packed |= 0x10;
				}

				if (item->speed) {
					packed |= 0x20;
				}

				if (item->fallspeed) {
					packed |= 0x40;
				}

				if (item->item_flags[0]) {
					packed |= 0x80;
				}

				if (item->item_flags[1]) {
					packed |= 0x100;
				}

				if (item->item_flags[2]) {
					packed |= 0x200;
				}

				if (item->item_flags[3]) {
					packed |= 0x400;
				}

				if (item->timer) {
					packed |= 0x800;
				}

				if (item->trigger_flags) {
					packed |= 0x1000;
				}

				if (obj->save_hitpoints && item->hit_points != obj->hit_points) {
					packed |= 0x4000;
				}

				WriteSG(&packed, sizeof(uint16_t));

				if (obj->save_position) {
					pos = int16_t(item->pos.x_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					pos = int16_t(item->pos.y_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					pos = int16_t(item->pos.z_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					byte = (uint8_t)item->room_number;
					WriteSG(&byte, sizeof(uint8_t));

					WriteSG(&item->pos.y_rot, sizeof(int16_t));

					if (packed & 1) {
						WriteSG(&x_rot, sizeof(int16_t));
					}

					if (packed & 2) {
						WriteSG(&item->pos.z_rot, sizeof(int16_t));
					}

					if (packed & 0x20) {
						WriteSG(&item->speed, sizeof(int16_t));
					}

					if (packed & 0x40) {
						WriteSG(&item->fallspeed, sizeof(int16_t));
					}
				}

				if (obj->save_anim) {
					byte = (uint8_t)item->current_anim_state;
					WriteSG(&byte, sizeof(uint8_t));

					byte = (uint8_t)item->goal_anim_state;
					WriteSG(&byte, sizeof(uint8_t));

					byte = (uint8_t)item->required_anim_state;
					WriteSG(&byte, sizeof(uint8_t));

					if (item->object_number != T4PlusGetLaraSlotID()) {
						byte = item->anim_number - obj->anim_index;
						WriteSG(&byte, sizeof(uint8_t));
					} else {
						WriteSG(&item->anim_number, sizeof(int16_t));
					}

					WriteSG(&item->frame_number, sizeof(int16_t));
				}

				if (packed & 0x4000) {
					WriteSG(&item->hit_points, sizeof(int16_t));
				}

				if (obj->save_flags) {
					flags = (uint16_t)item->flags;
					flags |= item->active << 16;
					flags |= item->status << 17;
					flags |= item->gravity_status << 19;
					flags |= item->hit_status << 20;
					flags |= item->collidable << 21;
					flags |= item->looked_at << 22;
					flags |= item->dynamic_light << 23;
					flags |= item->poisoned << 24;
					flags |= item->ai_bits << 25;
					flags |= item->really_active << 30;

					if (obj->intelligent && item->data) {
						flags |= 0x80000000;
					}

					WriteSG(&flags, sizeof(uint32_t));

					if (packed & 0x80) {
						WriteSG(&item->item_flags[0], sizeof(int16_t));
					}

					if (packed & 0x100) {
						WriteSG(&item->item_flags[1], sizeof(int16_t));
					}

					if (packed & 0x200) {
						WriteSG(&item->item_flags[2], sizeof(int16_t));
					}

					if (packed & 0x400) {
						WriteSG(&item->item_flags[3], sizeof(int16_t));
					}

					if (packed & 0x800) {
						WriteSG(&item->timer, sizeof(int16_t));
					}

					if (packed & 0x1000) {
						WriteSG(&item->trigger_flags, sizeof(int16_t));
					}

					if (obj->intelligent) {
						WriteSG(&item->carried_item, sizeof(int16_t));
					}

					if (flags & 0x80000000) {
						creature = (CREATURE_INFO*)item->data;

						sgWriteCreatureHead(creature);

						// `creature->enemy` is a RAW POINTER in the classic area, and a
						// raw pointer only means something inside the process that wrote
						// it. We used to encode one from our SIMULATED allocator
						// (vanilla_item_malloc_offset + index * 5622); the real Windows
						// engine restores it verbatim, and because its item array does
						// not sit where our simulation puts it, the value landed in the
						// middle of unrelated memory. `CreatureAIInfo` then computed a
						// sector from `enemy->room_number` and took an access violation
						// - Coyote Creek 2's *Battle for Coyote Creek*, two SENTRY_GUNs
						// whose enemy is Lara, crash at `CreatureActive+0x169` (log 616).
						// The old "no enemy" value, -1, was no better: TRNG would have
						// dereferenced 0xFFFFFFFF.
						//
						// So the classic area now always carries what the ORIGINAL writes
						// for "no enemy": 0. That is a value both engines handle, and
						// `CreatureAIInfo` turns it straight back into Lara
						// (`if (!enemy) { enemy = lara_item; creature->enemy = lara_item; }`),
						// which is what a sentry gun's enemy was anyway. The true enemy
						// index rides in private chunk 0x8463 so OUR restore stays exact.
						int32_t enemy_ptr = 0;
						WriteSG(&enemy_ptr, sizeof(enemy_ptr));

						WriteSG(&creature->ai_target.object_number, sizeof(int16_t));
						WriteSG(&creature->ai_target.room_number, sizeof(int16_t));
						WriteSG(&creature->ai_target.box_number, sizeof(uint16_t));
						WriteSG(&creature->ai_target.flags, sizeof(int16_t));
						WriteSG(&creature->ai_target.trigger_flags, sizeof(int16_t));
						WriteSG(&creature->ai_target.pos, sizeof(PHD_3DPOS));

						lflags = creature->LOT.can_jump;
						lflags |= creature->LOT.can_monkey << 1;
						lflags |= creature->LOT.is_amphibious << 2;
						lflags |= creature->LOT.is_jumping << 3;
						lflags |= creature->LOT.is_monkeying << 4;
						WriteSG(&lflags, sizeof(int8_t));
					}
				}

				if (obj->save_mesh) {
					WriteSG(&item->mesh_bits, sizeof(uint32_t));
					WriteSG(&item->meshswap_meshbits, sizeof(uint32_t));
				}

				// Outside the bike / jeep pair, as FLEP's hook is (log 1051).
				if (NGMineCartSaved(item)) {
					static const CARTINFO no_cart = {};
					WriteSG(item->data ? item->data : (void*)&no_cart, sizeof(CARTINFO));
				} else if (IsQuadBike(item)) {   // log 1315
					static const QUADINFO no_quad = {};
					WriteSG(item->data ? item->data : (void*)&no_quad, sizeof(QUADINFO));
				} else if (IsSubmarine(item)) {  // log 1317
					static const SUBINFO no_sub = {};
					WriteSG(item->data ? item->data : (void*)&no_sub, sizeof(SUBINFO));
				}

				if (item->object_number == T4PlusGetMotorbikeSlotID()) {
					WriteSG(item->data, sizeof(BIKEINFO));
				} else if (item->object_number == T4PlusGetJeepSlotID()) {
					WriteSG(item->data, sizeof(JEEPINFO));
				}
			} else {
				WriteSG(&packed, sizeof(uint16_t));
			}
		}
	}

	if (objects[WHEEL_OF_FORTUNE].loaded) {
		WriteSG(senet_item, sizeof(int16_t) * 6);
		WriteSG(senet_piece, sizeof(int8_t) * 6);
		WriteSG(senet_board, sizeof(int8_t) * 17);
		WriteSG(&last_throw, sizeof(int8_t));
		WriteSG(&SenetTargetX, sizeof(int32_t));
		WriteSG(&SenetTargetZ, sizeof(int32_t));
		WriteSG(&piece_moving, sizeof(int8_t));
	}

	if (full_save) {
		byte = 0;
		item = &items[level_items];

		// Dropped flares/torches live in the dynamically-allocated item pool
		// above this level's own placed items (CreateItem()/InitialiseItem()
		// use the full ITEM_COUNT range). VANILLA_ITEM_COUNT (256) is the
		// original stock-TR4 item cap; any level whose own placed-item count
		// (level_items) exceeds it - as this one does, at 1200+ - made this
		// loop's range empty from the first iteration, silently dropping
		// every dropped flare/torch from the save file.
		// Since log 1246 also the inventory items NG action 97 laid down, as TRNG
		// writes them (sgIsLaidItem). The count is one byte: what is past 255 is left
		// out of the count AND of the records.
		for (int32_t i = level_items; i < ITEM_COUNT; i++) {
			if (sgDroppedItemType(item) >= 0 && byte < 255) {
				byte++;
			}

			item++;
		}

		WriteSG(&byte, sizeof(uint8_t));
		item = &items[level_items];
		int32_t dropped_left = byte;

		for (int32_t i = level_items; i < ITEM_COUNT && dropped_left > 0; i++) {
			const int32_t dropped_type = sgDroppedItemType(item);
			if (dropped_type >= 0) {
				dropped_left--;
				byte = dropped_type == SG_MADE_OBJECT ? 2 : (uint8_t)dropped_type;

				WriteSG(&byte, sizeof(int8_t));
				WriteSG(&item->pos, sizeof(PHD_3DPOS));
				WriteSG(&item->room_number, sizeof(int16_t));
				WriteSG(&item->speed, sizeof(int16_t));
				WriteSG(&item->fallspeed, sizeof(int16_t));

				if (dropped_type >= 2) {
					// SalvaItemCreati 0x100da39f (the same in 1.3.0.7, 0x100d1636): slot,
					// hit points, timer + flags, the dword of bit fields, mesh bits, the
					// four item_flags, three states, animation and frame. The bit fields
					// as in an item's own record, whose low word holds `flags`.
					SG_MADE_STATE made;
					sgTakeMadeState(item, &made);
					// A creature at work is written as one waiting for its place among the active
					// ones (log 1252): TRNG's loader gives it no AI data, and the exe's
					// CreatureActive (0x43F370) asks for them only while the item is invisible.
					if (objects[item->object_number].intelligent && item->status == ITEM_ACTIVE)
						made.bits |= ITEM_INVISIBLE << 1;
					WriteSG(&item->object_number, sizeof(int16_t));
					WriteSG(&made.hit_points, sizeof(int16_t));
					WriteSG(&made.timer, sizeof(int16_t));
					WriteSG(&made.flags, sizeof(int16_t));
					WriteSG(&made.bits, sizeof(uint32_t));
					WriteSG(&made.mesh_bits, sizeof(int32_t));
					WriteSG(made.item_flags, sizeof(int16_t) * 4);
					WriteSG(made.anim, sizeof(made.anim));
				} else if (dropped_type == 0) {
					flare_age = int32_t(size_t(item->data) & 0x7fff);
					WriteSG(&flare_age, sizeof(int32_t));
				} else
					WriteSG(&item->item_flags[3], sizeof(int16_t));
			}

			item++;
		}

		if (objects[LITTLE_BEETLE].loaded) {
			byte = 0;

			// Beetles only: TRNG's fish share the array with On == 2 and go
			// into chunk 0x803E (the patched exe compares with 1 at 0x45A190
			// and 0x45A1BF - log 928).
			for (int32_t j = 0; j < 128; j++) {
				if (Scarabs[j].On == 1)
					byte++;
			}

			WriteSG(&byte, sizeof(uint8_t));

			for (int32_t j = 0; j < 128; j++) {
				if (Scarabs[j].On == 1) {
					word = Scarabs[j].room_number << 8;

					if (Scarabs[j].pos.x_pos & 1) {
						word |= 1;
					}

					if (Scarabs[j].pos.y_pos & 1) {
						word |= 2;
					}

					if (Scarabs[j].pos.z_pos & 1) {
						word |= 4;
					}

					if (Scarabs[j].pos.x_rot) {
						word |= 8;
					}

					WriteSG(&word, sizeof(int16_t));

					pos = int16_t(Scarabs[j].pos.x_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					pos = int16_t(Scarabs[j].pos.y_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					pos = int16_t(Scarabs[j].pos.z_pos >> 1);
					WriteSG(&pos, sizeof(int16_t));

					WriteSG(&Scarabs[j].pos.y_rot, sizeof(int16_t));

					if (word & 8) {
						WriteSG(&Scarabs[j].pos.x_rot, sizeof(int16_t));
					}
				}
			}
		}

		byte = 0;
		item = &items[level_items];

		// Same reasoning as the dropped flare/torch scan above: a deployed
		// mechanical scarab is created into the dynamic item pool past this
		// level's own placed items, and 256 is only the stock-TR4 item cap.
		// In any level whose level_items exceeds it this loop was empty from
		// the first iteration, so a deployed beetle always saved as "not
		// present". The byte is written either way, so this does not change
		// the savegame layout - only whether the value is correct.
		for (int32_t i = level_items; i < ITEM_COUNT; i++) {
			if (item->active && item->object_number == CLOCKWORK_BEETLE) {
				byte = 1;
				break;
			}

			item++;
		}

		WriteSG(&byte, sizeof(uint8_t));

		if (byte) {
			WriteSG(&item->pos, sizeof(PHD_3DPOS));
			WriteSG(item->item_flags, sizeof(int16_t) * 4);
		}

		if (gfCurrentLevel == 1) {
			flags = 0;

			for (int32_t i = 0; i < MAX_VONCROY_FLAGS; i++) {
				if (VonCroyCutFlags[i]) {
					flags |= 1 << (i & 0xF);
				}

				if ((i & 0xF) == 0xF) {
					WriteSG(&flags, 2);
					flags = 0;
				}
			}
		}

		// FLEP "Save ropes" (0x45A363, log 751): all five ropes, always. Stock: the
		// rope Lara hangs on, if any.
		const bool all_ropes = NGFlepExePatches()->save_all_ropes;

		if (all_ropes || lara.RopePtr != -1) {
			if (all_ropes)
				WriteSG(&RopeList[0], SG_EXE_ROPE_COUNT * sizeof(ROPE_STRUCT));
			else
				WriteSG(&RopeList[lara.RopePtr], sizeof(ROPE_STRUCT));

			SG_PENDULUM pendulum;
			pendulum.Position = CurrentPendulum.Position;
			pendulum.Velocity = CurrentPendulum.Velocity;
			pendulum.node = CurrentPendulum.node;
			pendulum.rope_offset = 0;
			if (CurrentPendulum.Rope >= &RopeList[0] && CurrentPendulum.Rope < &RopeList[all_ropes ? SG_EXE_ROPE_COUNT : MAXIMUM_ROPES])
				pendulum.rope_offset = (uint32_t)((size_t)CurrentPendulum.Rope - (size_t)RopeList);
			WriteSG(&pendulum, sizeof(pendulum));
		}
	}

	// NG "Global" numeric variables (Alfa/Beta/Delta) are documented/named
	// as surviving across the whole game, unlike Local variables - but
	// NGSetupLevelExtraState() unconditionally zeroes all of them on every
	// level (re)entry, and this cross-level buffer (used for ordinary
	// level-to-level progression, as opposed to an explicit save-slot
	// save/load which already carries them via the NG savegame chunk in
	// trng_savegame.cpp) never carried them forward - so they silently
	// reset to 0 on every plain level transition. Confirmed via a real
	// level's own "meditation level" mechanic (an NG Global variable meant
	// to persist and accumulate across many levels of a single game)
	// resetting to 0 the moment the player crossed into the game's next
	// level file, breaking any further progress.
	//
	// CORRECTION (2026-07-29): the justification originally given here - that
	// "this buffer is a transient same-session intermediate, not a versioned
	// long-lived save format" - is WRONG, and the mistake matters. WriteSG
	// writes into savegame.buffer, and S_SaveGame (specific/gamemain.cpp ~219)
	// does fwrite(&savegame, sizeof(LEGACY_SAVEGAME_INFO), 1, file), so this
	// buffer IS the on-disk save format verbatim. These 12 bytes therefore sit
	// in every savegame we write, and because they are appended at the END of
	// SaveLevelData - before SaveLaraData() and SaveHubData() write into the
	// same buffer - they shift everything after them relative to stock layout.
	// That makes it the leading suspect for the original Windows engine
	// failing to load our savegames of that time (it failed late
	// in the load).
	//
	// Not removed, because it fixes a real cross-level progression bug and
	// nothing yet depends on the reverse direction working. The clean fix, if
	// two-way exchange is ever wanted, is to carry these in the NG block
	// (which already carries them for explicit save-slot saves) rather than
	// here.
	WriteSG(&ng_global_alfa, sizeof(int32_t));
	WriteSG(&ng_global_beta, sizeof(int32_t));
	WriteSG(&ng_global_delta, sizeof(int32_t));
}

// Object slots that a level can never legitimately leave in a "cleared body"
// state: the fixtures Lara interacts with, which stay put for the whole level.
// Nothing calls KillItem on these in normal play - only a creature dying
// (CreatureDie) and KillItem itself set IFL_CLEARBODY, and the things KillItem
// legitimately removes are pickups, smashables and effects, none of which are
// here. So a saved cleared body in one of these slots can only be damage.
//
// Deliberately a WHITELIST rather than "anything not intelligent": that wider
// rule would also revive a collected pickup or a smashed vase, which is a real
// gameplay change. This list only brings back things the level still needs, and
// each range is contiguous in the enum - check objects.h before extending it.
// What a wrongly-killed item costs, which is why the NPC and ANIMATING entries
// below were added (2026-08-06, after the GUIDE froze Movement At The Monastery's
// Yeshe for an entire playthrough): the kill sets ITEM_DEACTIVATED *and*
// IFL_INVISIBLE, and TestTriggers' TO_OBJECT rejects both - it has no
// ITEM_DEACTIVATED branch for an intelligent item, and it skips ANY item carrying
// IFL_INVISIBLE. So the damage is not cosmetic and not temporary: nothing in the
// level can ever switch that item on again, and the writer re-records it on every
// later save. Hostile creature slots therefore stay OFF this list - for them a
// cleared body is exactly what a corpse the player made looks like.
static bool NGIsNeverClearedFixture(int16_t object_number) {
	return object_number == GUIDE                                             // companion NPC; hit_points = INFINITE_HEALTH, so it cannot die
	    || object_number == VON_CROY                                           // companion NPC - escorts Lara, not an enemy
	    || object_number == JEAN_YVES                                          // non-combat friendly NPC
	    || (object_number >= ANIMATING1 && object_number <= ANIMATING16_MIP)   // scenery AND the actor puppets custom levels stage NPCs with
	    || NGIsBridgeSlot(object_number)                                       // collision helpers - all six slots, TILT3/TILT4/CUSTOM are not contiguous with the first three
	    || (object_number >= PUZZLE_HOLE1 && object_number <= KEY_HOLE12)      // receptacles
	    || (object_number >= SWITCH_TYPE1 && object_number <= DOUBLE_DOORS)    // switches, pulley, doors
	    || (object_number >= TRAPDOOR1 && object_number <= SCALING_TRAPDOOR)   // trapdoors
	    || (object_number >= PUSHABLE_OBJECT1 && object_number <= PUSHABLE_OBJECT5)
	    || (object_number >= ROPE && object_number <= POLEROPE)
	    || (object_number >= SEQUENCE_DOOR1 && object_number <= SEQUENCE_SWITCH3);
}

// Dry-walk the classic per-item stream from the current SGpoint without
// consuming it or touching any state, mirroring RestoreLevelData's record
// grammar byte for byte. Returns false as soon as a packed word is structurally
// impossible (the writer only ever emits 0, 0x2000-family or 0x8000-family
// words), which is how a reader/writer desync betrays itself. With
// legacy_bare_rollingball set, CLASSIC_ROLLINGBALL records are treated as the
// bare words the pre-port build wrote (no body) — see the caller for why.
// legacy_bare_mist does the same for WATERFALLMIST (log 711): the slot gained
// save_flags with FLEP patch [316] in log 681, so a save of such a game from
// before that carries a bare word where a flags body is now expected. A mist
// record read in spec mode is also held to what the writer guarantees about
// the flags it stores - the record exists only because one of the code,
// invisible or triggered bits was set, a cleared body never takes this branch,
// and the creature bit belongs to intelligent objects - because the words a
// misread legacy record swallows (the next items' packed words) break at least
// one of those in almost every case, and the structural test alone does not
// notice a shift that lands on a run of untouched items.
//
// Since log 1293 it is the DETECTOR: a stream that does not parse in today's layout is named.
#if T4P_LEGACY_SAVES
static bool sgItemStreamParses(bool legacy_bare_rollingball = false, bool legacy_bare_mist = false, bool legacy_bare_fish_emitter = false) {
#else
static bool sgItemStreamParses() {
#endif
	char* p = SGpoint;
	char* end = savegame.buffer + SAVEGAME_BUFFER_SIZE;

	for (int32_t i = 0; i < level_items; i++) {
		if (p + 2 > end) {
			return false;
		}

		ITEM_INFO* item = &items[i];
		OBJECT_INFO* obj = &objects[item->object_number];

		uint16_t packed;
		memcpy(&packed, p, sizeof(uint16_t));
		p += sizeof(uint16_t);

		if (packed & 0x2000) {
			continue;
		}
		if (packed == 0) {
			continue;
		}
		if (!(packed & 0x8000)) {
			return false;
		}

#if T4P_LEGACY_SAVES
		if (legacy_bare_rollingball && item->object_number == CLASSIC_ROLLINGBALL) {
			continue;
		}
		if (legacy_bare_mist && item->object_number == WATERFALLMIST) {
			continue;
		}
		if (legacy_bare_fish_emitter && item->object_number == FISH_EMITTER) {
			continue;
		}
#endif

		if (obj->save_position) {
			// A minecart's marker stands where the level has it (log 1051): a
			// record of one from before 1051 is a bare word, and what would be
			// read for its place is the next items' words.
			if (NGMineCartIsMapper(item->object_number)) {
				uint16_t place[3];
				if (p + 7 > end) {
					return false;
				}
				memcpy(place, p, sizeof(place));
				if (place[0] != (uint16_t)(item->pos.x_pos >> 1) || place[2] != (uint16_t)(item->pos.z_pos >> 1)) {
					return false;
				}
			}
			// Kitten's coins never move (log 1123): a record of one holds its place
			// in the level, and one from before 1123 none - what would be read for
			// it is its animation and flags.
			if (NGKittenIsCoinSlot(item->object_number)) {
				uint16_t place[3];
				if (p + 7 > end) {
					return false;
				}
				memcpy(place, p, sizeof(place));
				if (place[0] != (uint16_t)(item->pos.x_pos >> 1) || place[2] != (uint16_t)(item->pos.z_pos >> 1)) {
					return false;
				}
			}

			p += 9; // x, y, z words + room byte + y_rot
			if (packed & 1) {
				p += 2;
			}
			if (packed & 2) {
				p += 2;
			}
			if (packed & 0x20) {
				p += 2;
			}
			if (packed & 0x40) {
				p += 2;
			}
		}

		if (obj->save_anim) {
			p += 3; // current/goal/required states
			p += (item->object_number == T4PlusGetLaraSlotID()) ? 2 : 1;
			p += 2; // frame number
		}

		if (packed & 0x4000) {
			p += 2;
		}

		if (obj->save_flags) {
			if (p + 4 > end) {
				return false;
			}
			uint32_t flags;
			memcpy(&flags, p, sizeof(uint32_t));
			p += sizeof(uint32_t);

			if (item->object_number == WATERFALLMIST &&
			        (!(flags & (IFL_CODEBITS | IFL_INVISIBLE | IFL_TRIGGERED)) ||
			         (flags & IFL_CLEARBODY) || (flags & 0x80000000))) {
				return false;
			}

			// A fish emitter (log 928) is held to the same, and to what no
			// emitter loses or gains: it stays collidable (bit 21) and never
			// carries AI bits (25-29) or poison (24). The words a bare record
			// from before 928 would lend to this test are the next two items'
			// packed words, and none of those can pass: 0 has no code bit, a
			// cleared body's 0x2000 leaves bit 21 off, a full record's 0x8000
			// is the cleared-body or the creature bit here.
			if (item->object_number == FISH_EMITTER &&
			        (!(flags & (IFL_CODEBITS | IFL_INVISIBLE | IFL_TRIGGERED)) ||
			         (flags & IFL_CLEARBODY) || (flags & 0x80000000) ||
			         !(flags & (1u << 21)) || (flags & (0x3fu << 24)))) {
				return false;
			}

			// Kitten's spark emitters (SPIKEY_FLOOR, log 1123) are held to the
			// fish emitter's test: a bare record from before 1123 would lend it the
			// next items' words.
			if (NGKittenIsSparkEmitterSlot(item->object_number) &&
			        (!(flags & (IFL_CODEBITS | IFL_INVISIBLE | IFL_TRIGGERED)) ||
			         (flags & IFL_CLEARBODY) || (flags & 0x80000000) ||
			         !(flags & (1u << 21)) || (flags & (0x3fu << 24)))) {
				return false;
			}

			// FLEP's rolling balls (log 1312), against a bare record from before: the same test.
			if (NGFlepIsRollingBall(item->object_number) &&
			        (!(flags & (IFL_CODEBITS | IFL_INVISIBLE | IFL_TRIGGERED)) ||
			         (flags & IFL_CLEARBODY) || (flags & 0x80000000) || (flags & (0x3fu << 24)))) {
				return false;
			}

			for (uint16_t bit = 0x80; bit <= 0x1000; bit <<= 1) {
				if (packed & bit) {
					p += 2;
				}
			}
			if (obj->intelligent) {
				p += 2;
			}
			if (flags & 0x80000000) {
				p += 51; // CREATURE_INFO block, sized exactly as the reader consumes it
			}
		}

		if (obj->save_mesh) {
			p += 8;
		}

		if (NGMineCartSaved(item)) {
			p += sizeof(CARTINFO);
		} else if (IsQuadBike(item)) {
			p += sizeof(QUADINFO);
		} else if (IsSubmarine(item)) {
			p += sizeof(SUBINFO);
		}

		if (item->object_number == T4PlusGetMotorbikeSlotID()) {
			p += sizeof(BIKEINFO);
		} else if (item->object_number == T4PlusGetJeepSlotID()) {
			p += sizeof(JEEPINFO);
		}
	}

	return true;
}

// See RestoreLevelData's cleared-body branch and NGFinalizePendingClearedBodyHeals
// below. sgRestoreGame() calls RestoreLevelData() BEFORE NGReadNGSavegameInfo()
// (verified live: chunk 0x8455 reads AFTER every item in the classic stream has
// already been walked), so NGWasSlotScriptKilled() cannot answer correctly at
// the point the classic loop would otherwise decide - the third exemption has
// to be resolved in a second pass once the NG chunk data has actually arrived.
//
// The list holds one entry per ITEM (2026-11-13, log 707). It was 32 long, and a
// candidate that did not fit fell through to the immediate decision - made from
// the script-killed set as the level LOAD left it, i.e. empty - so the 33rd
// fixture onwards was always healed as live, a script-killed actor among them.
// Movement At The Monastery's damaged saves carry 100 such records. The same
// second pass now also serves the hub re-entry (sgRestoreLevel): since the NG
// hub (log 559) that path IS followed by an NG restore, whose block carries
// chunk 0x8455 too, and deciding before it revived a script-killed actor every
// time the player came back to its level.
static int32_t ng_pending_clearedbody_heal_items[ITEM_COUNT];
static int32_t ng_pending_clearedbody_heal_count = 0;

void NGFinalizePendingClearedBodyHeals() {
	for (int32_t p = 0; p < ng_pending_clearedbody_heal_count; p++) {
		int32_t i = ng_pending_clearedbody_heal_items[p];
		ITEM_INFO* item = &items[i];

		// A save the ORIGINAL engine wrote cannot carry the damage this heal is
		// for - that came from this port's own builds of August 2026 - and it
		// has no chunk 0x8455 to say which actors its level's script removed.
		// Its cleared-body records are therefore taken as they are, which is
		// what the original does with them on load (log 787: The Cursed
		// Conundrum ships such a save, taken after NG action 14 has removed
		// the walking stand-in for Von Croy, and the heal put the stand-in
		// back beside him). The slot goes into the script-killed set so that
		// the port's own next save of this level says so in 0x8455.
		const bool original_engines_record = NGSavegameBlockIsOriginalEngines();
		if (original_engines_record) {
			NGMarkSlotScriptKilled(item->object_number);
		}

#if T4P_LEGACY_SAVES
		const bool stays_cleared = original_engines_record || NGWasSlotScriptKilled(item->object_number);
#else
		// The heal is switched off (log 1293): a cleared body stays one, as in the original. The line below
		// says so where chunk 0x8455 does not name the slot - the record this heal brought back to life.
		const bool stays_cleared = true;
		if (!original_engines_record && !NGWasSlotScriptKilled(item->object_number))
		{
			Log(1, "sgRestoreLevelData: item %d (obj %d) is a cleared body no script removed - left cleared, as the save has it "
			       "(until log 1293 it was brought back as live)", i, item->object_number);
			T4POldSaveForm("an object saved as removed that nothing removes (August 2026; not healed)");
		}
#endif

		if (stays_cleared) {
			Log(1, "sgRestoreLevelData: item %d (obj %d) restored as a cleared body "
			       "(killed, status=DEACTIVATED) [resolved post-NG-restore, log 429%s]", i, item->object_number,
			    original_engines_record ? "; the record is the original engine's" : "");
			KillItem(i);
			item->status = ITEM_DEACTIVATED;
			item->flags |= IFL_INVISIBLE;
		} else {
			Log(1, "sgRestoreLevelData: item %d (obj %d) came back as a cleared body, "
			       "which this slot can never legitimately be - restoring it as live "
			       "(damaged save, pre-after_death-fix) [resolved post-NG-restore, log 429]", i, item->object_number);
		}
	}

	ng_pending_clearedbody_heal_count = 0;
}

void RestoreLevelData(bool full_save, bool use_full_flipmask) {
	ROOM_INFO* r;
	ITEM_INFO* item;
	CREATURE_INFO* creature;
	FLOOR_INFO* floor;
	OBJECT_INFO* obj;
	MESH_INFO* mesh;
	uint32_t flags;
	int32_t flare_age;
	uint16_t word, packed, uroom_number, uword;
	int16_t sword, room_number, req, goal, current;
	uint8_t numberof;
	int8_t byte, anim, lflags;
	uint32_t flipmap_mask = 0;
	int32_t flipmap_bitcount = 0;
	int32_t restored_ropes = 0, restored_rope = -1; // ropes 0..n-1, and one more, read from the file

	ReadSG(&FmvSceneTriggered, sizeof(int32_t));
	ReadSG(&GLOBAL_lastinvitem, sizeof(int32_t));

	if (use_full_flipmask) {
		ReadSG(&flipmap_mask, sizeof(uint32_t));
		flipmap_bitcount = 32;
	} else {
		ReadSG(&flipmap_mask, sizeof(uint16_t));
		flipmap_bitcount = 10;
	}

	for (int32_t i = 0; i < flipmap_bitcount; i++) {
		if (flipmap_mask & (1 << i)) {
			FlipMap(i);
		}

		ReadSG(&uword, sizeof(uint16_t));
		flipmap[i] = uword << 8;
	}

	ReadSG(&flipeffect, sizeof(int32_t));
	// A FURR exe (TREP) keeps the running effect in the LOW WORD only; the high
	// word holds the number of the last one-shot routine (exe 0x436B70 `movsx
	// eax,word [flipeffect]`, log 785), so a Windows save can hold 0x0034FFFF.
	if (!ng_script_is_trng && (uint32_t)flipeffect > 0xFFFF && flipeffect != -1)
		flipeffect = (int16_t)(flipeffect & 0xFFFF);
	// Guard against out-of-range values from foreign/older savegames: the
	// value indexes effect_routines[], so garbage here is a wild call.
	if (flipeffect < -1 || flipeffect >= LAST_FURR_FLIPEFFECT) {
		Log(0, "sgRestoreGame: flipeffect %d out of range, resetting!", flipeffect);
		flipeffect = -1;
	}
	ReadSG(&fliptimer, sizeof(int32_t));
	ReadSG(&flip_status, sizeof(int32_t));
	// T4P_DEBUG_SET_FLIP_STATUS=<0|1> - save-heal hook (log 697). `flip_status` is the
	// state of whichever flipmap was toggled LAST and picks the pathfinding zone set for
	// every creature; a roomless flipmap (Sanctuary of Ice: the drowned fire wraith's
	// flip 2) can leave it 1 while the room a chase runs through is unflipped, so the
	// creature reads her box as unreachable. Overrides only the restored value.
	if (const char* dbg_fs = T4P_GETENV("T4P_DEBUG_SET_FLIP_STATUS")) {
		Log(0, "T4P_DEBUG_SET_FLIP_STATUS: flip_status %d -> %d", flip_status, atoi(dbg_fs));
		flip_status = atoi(dbg_fs);
	}
	ReadSG(cd_flags, 128);
	ReadSG(&CurrentAtmosphere, sizeof(uint8_t));
	int32_t shatter_bit_idx = 16;

	for (int32_t i = 0; i < number_rooms; i++) {
		r = &room[i];

		for (int32_t j = 0; j < r->num_meshes; j++) {
			mesh = &r->mesh[j];

			if (get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].record_shatter_state_in_savegames) {
				if (shatter_bit_idx == 16) {
					ReadSG(&uword, sizeof(uint16_t));
					shatter_bit_idx = 0;
				}

				mesh->Flags ^= (uword ^ mesh->Flags) & 1;

				if (!mesh->Flags) {
					room_number = i;
					floor = GetFloor(mesh->x, mesh->y, mesh->z, &room_number);
					GetHeight(floor, mesh->x, mesh->y, mesh->z);
					TestTriggers(trigger_index, true, 0);
					floor->stopper = 0;
				}

				uword >>= 1;
				shatter_bit_idx++;
			}
		}
	}

	ReadSG(&byte, sizeof(int8_t));

	for (int32_t i = 0; i < MAX_LIBRARY_TABS; i++) {
		LibraryTab[i] = byte & 1;
		byte >>= 1;
	}

	ReadSG(&CurrentSequence, sizeof(uint8_t));
	ReadSG(&byte, sizeof(int8_t));

	for (int32_t i = 0; i < MAX_USED_SEQUENCES; i++) {
		SequenceUsed[i] = byte & 1;
		byte >>= 1;
	}

	ReadSG(Sequences, MAX_SEQUENCES);

	for (int32_t i = 0; i < number_cameras; i++) {
		ReadSG(&camera.fixed[i].flags, sizeof(int16_t));
	}

	for (int32_t i = 0; i < number_spotcams; i++) {
		ReadSG(&SpotCam[i].flags, sizeof(int16_t));
	}

	MOD_LEVEL_OBJECTS_INFO* object_info = get_game_mod_level_objects_info(gfCurrentLevel);

	// --- Plugin_Rollingball legacy-save healing ----------------------------
	// The classic item stream is positional: each record's byte count depends
	// on the OBJECT_INFO save flags at WRITE time, and the reader consumes by
	// the flags it sees NOW. Saves written before the Plugin_Rollingball port
	// (2026-08-22) carry a BARE 0x8000 word for a triggered CLASSIC_ROLLINGBALL
	// (the slot had no save flags then), while the ported slot — matching the
	// real engine's DLL, which always ORs them in — makes the reader expect a
	// full body there. Reading such a save as-is desyncs the stream at the
	// first ball and silently garbles every later item (seen live: item 139's
	// bare record in a savegame of Kitten2 turned items 140+ into nonsense
	// packed words like 0x184). Detect that case by dry-walking the stream
	// under both interpretations — a desync betrays itself because only
	// 0, 0x2000-family and 0x8000-family packed words are ever written — and
	// heal legacy saves by reading their ball records as the bare words they
	// are. Real-engine saves and our own new saves parse in spec mode.
	//
	// --- FLEP patch [316] legacy-save healing (log 711) --------------------
	// The same thing happened to WATERFALLMIST: since log 681 a game whose
	// FLEP image carries the "mist needs its trigger" patch gives the slot
	// save_flags (as the patched exe does), and a save of that game written
	// before then holds a BARE word for every mist item that had been
	// triggered. Another Bloody Christmas (levels 1 and 3) and Easter Gardens
	// carry the patch. The two cases are independent, so the walk is tried
	// under each combination that applies, spec mode first.
	//
	// --- Enemy= NEF_SET_AS_CREATURE legacy-save healing (log 803) ----------
	// A slot the script turns into a creature has had TRNG's four bits
	// (intelligent, save_hitpoints, save_flags, save_anim) since log 803;
	// a save written before holds its records in the slot's stock layout.
	// Movement At The Monastery (slot 309) is the installed case. The slots
	// are given their stock bits for the probe and, when that is what
	// parses, for the whole item loop below.
	//
	// --- TokyoSU creature slots before log 852 (log 853) ------------------
	// Since log 852 the slots the plugin turns into creatures carry its
	// `intelligent` and four save bits (position, hit points, flags,
	// animation); a save written before holds their records in the slot's
	// stock layout (an ANIMATING slot: flags and animation; a TRNG extra slot:
	// nothing), and read in the new one the stream drifts - a Kitten save
	// crashed InitialiseItem. The slots are given their old bits for the probe
	// and, when that is what parses, for the whole item loop below.
	//
	// All of it is switched off since log 1293: a stream that does not parse is named, and read in today's
	// layout all the same.
	//
	// --- FLEP's rolling balls before log 1312 --------------------------------
	// Their slots had no save bit until then. A savegame of 2026-12-21 .. 23 is one in today's format all the
	// same, so this reader is not behind the switch; it goes when the switched-off ones are deleted.
	bool bare_flep_balls = false;
	if (!sgItemStreamParses()) {
		NGFlepRollingBallsUsePre1312Bits(true);
		bare_flep_balls = sgItemStreamParses();
		if (bare_flep_balls)
			Log(1, "sgRestoreLevelData: save predates the save bits of FLEP's rolling balls (log 1312) - their records are bare words");
		else
			NGFlepRollingBallsUsePre1312Bits(false);
	}
#if T4P_LEGACY_SAVES
	bool legacy_rollingball_records = false;
	bool legacy_mist_records = false;
	bool legacy_creature_slot_records = false;
	bool legacy_tokyosu_slot_records = false;
	// --- TRNG's fish emitter before log 928 --------------------------------
	// Slot 491 has TRNG's save_flags since log 928; a save written before
	// holds a BARE word for every emitter whose trigger had been crossed.
	bool legacy_fish_emitter_records = false;
	// --- FLEP's minecart before log 1051 -------------------------------------
	// The cart, its markers and the junction levers had no save bits.
	bool legacy_minecart_records = false;
	// --- TRNG's frogman before log 1061 --------------------------------------
	// Slot 489 had neither `intelligent` nor a save bit: a bare word per frogman.
	bool legacy_frogman_records = false;
	// --- TRNG's kayak before log 1099 ----------------------------------------
	// Slot 492 had none of TRNG's three save bits: an activated kayak's record
	// was its word alone (Apache Rapids activates its kayak at the start).
	bool legacy_kayak_records = false;
	// --- TRNG's panels and the laser head's base and crest before log 1100 ---
	// The panels had no save bits (TRNG: flags + animation); the base and crest
	// had save_mesh as well (TRNG: ANIMATING1's flags + animation).
	bool legacy_pre1100_slot_records = false;
	// --- ANIMATING16_MIP before log 1101 -------------------------------------
	// The slot had save_flags + save_anim (upstream's setup loop); the exe gives
	// it none, so a triggered item's record is now its word alone.
	bool legacy_pre1101_mip16_records = false;
	// --- Plugin_Blade's CATWALK_BLADE before log 1116 ------------------------
	// The slot had the stock bits (flags + animation); the plugin's word adds
	// save_position, so an armed blade's record now holds its place.
	bool legacy_pre1116_blade_records = false;
	// --- Plugin_Kitten's coins and spark emitters before log 1123 ------------
	// ANIMATING10 had no save_position (the plugin's word adds it), SPIKEY_FLOOR
	// no save bit at all (the plugin's adds save_flags).
	bool legacy_pre1123_kitten_records = false;
	{
		bool has_ball = false;
		bool has_mist = false;
		bool has_creature_slot = false;
		for (int32_t i = 0; i < level_items; i++) {
			if (items[i].object_number == CLASSIC_ROLLINGBALL) {
				has_ball = true;
			} else if (items[i].object_number == WATERFALLMIST) {
				has_mist = true;
			} else if (T4PlusEnemyChangedSlotCount() > 0 && T4PlusIsEnemyChangedSlot(items[i].object_number)) {
				has_creature_slot = true;
			}
		}

		const bool ball_question = has_ball && objects[CLASSIC_ROLLINGBALL].save_position;
		const bool mist_question = has_mist && objects[WATERFALLMIST].save_flags;
		const bool creature_question = has_creature_slot;
		const bool tokyosu_question = NGTokyoSUHasPre852SlotRecords();
		bool cart_question = false;
		for (int32_t i = 0; i < level_items && !cart_question; i++) {
			cart_question = NGMineCartSlotHasSaveBits(items[i].object_number);
		}
		bool fish_question = false;
		if (objects[FISH_EMITTER].loaded && objects[FISH_EMITTER].save_flags) {
			for (int32_t i = 0; i < level_items; i++) {
				if (items[i].object_number == FISH_EMITTER) {
					fish_question = true;
					break;
				}
			}
		}

		const bool frogman_question = NGFrogmanHasPre1061Question(level_items);
		const bool kayak_question = NGKayakHasPre1099Question(level_items);
		const bool pre1100_question = NGTRNGSlotsHavePre1100Question(level_items);
		const bool mip16_question = T4PlusMip16HasPre1101Question(level_items);
		const bool blade_question = NGBladeHasPre1116Question(level_items);
		const bool kitten_question = NGKittenHasPre1123Question(level_items);

		if ((ball_question || mist_question || creature_question || tokyosu_question || fish_question || cart_question ||
		     frogman_question || kayak_question || pre1100_question || mip16_question || blade_question ||
		     kitten_question) &&
		        !sgItemStreamParses(false, false)) {
			bool healed = false;
			for (int32_t attempt = 1; attempt < 4096 && !healed; attempt++) {
				const bool try_ball = (attempt & 1) != 0;
				const bool try_mist = (attempt & 2) != 0;
				const bool try_creature = (attempt & 4) != 0;
				const bool try_tokyosu = (attempt & 8) != 0;
				const bool try_fish = (attempt & 16) != 0;
				const bool try_cart = (attempt & 32) != 0;
				const bool try_frogman = (attempt & 64) != 0;
				const bool try_kayak = (attempt & 128) != 0;
				const bool try_pre1100 = (attempt & 256) != 0;
				const bool try_mip16 = (attempt & 512) != 0;
				const bool try_blade = (attempt & 1024) != 0;
				const bool try_kitten = (attempt & 2048) != 0;
				if ((try_ball && !ball_question) || (try_mist && !mist_question) || (try_creature && !creature_question) ||
				        (try_tokyosu && !tokyosu_question) || (try_fish && !fish_question) || (try_cart && !cart_question) ||
				        (try_frogman && !frogman_question) || (try_kayak && !kayak_question) ||
				        (try_pre1100 && !pre1100_question) || (try_mip16 && !mip16_question) ||
				        (try_blade && !blade_question) || (try_kitten && !kitten_question)) {
					continue;
				}
				if (try_kayak) {
					NGKayakSlotUsesPre1099Bits(true);
				}
				if (try_pre1100) {
					NGTRNGSlotsUsePre1100Bits(true);
				}
				if (try_mip16) {
					T4PlusMip16UsesPre1101Bits(true);
				}
				if (try_blade) {
					NGBladeSlotUsesPre1116Bits(true);
				}
				if (try_kitten) {
					NGKittenSlotsUsePre1123Bits(true);
				}
				if (try_creature) {
					T4PlusEnemyChangedSlotsUseStockBits(true);
				}
				if (try_tokyosu) {
					NGTokyoSUSlotsUsePre852Bits(true);
				}
				if (try_cart) {
					NGMineCartSlotsUsePre1051Bits(true);
				}
				if (try_frogman) {
					NGFrogmanSlotUsesPre1061Bits(true);
				}
				const bool parses = sgItemStreamParses(try_ball, try_mist, try_fish);
				if (try_kayak) {
					NGKayakSlotUsesPre1099Bits(false);
				}
				if (try_pre1100) {
					NGTRNGSlotsUsePre1100Bits(false);
				}
				if (try_mip16) {
					T4PlusMip16UsesPre1101Bits(false);
				}
				if (try_blade) {
					NGBladeSlotUsesPre1116Bits(false);
				}
				if (try_kitten) {
					NGKittenSlotsUsePre1123Bits(false);
				}
				if (try_frogman) {
					NGFrogmanSlotUsesPre1061Bits(false);
				}
				if (try_cart) {
					NGMineCartSlotsUsePre1051Bits(false);
				}
				if (try_tokyosu) {
					NGTokyoSUSlotsUsePre852Bits(false);
				}
				if (try_creature) {
					T4PlusEnemyChangedSlotsUseStockBits(false);
				}
				if (parses) {
					legacy_rollingball_records = try_ball;
					legacy_mist_records = try_mist;
					legacy_creature_slot_records = try_creature;
					legacy_tokyosu_slot_records = try_tokyosu;
					legacy_fish_emitter_records = try_fish;
					legacy_minecart_records = try_cart;
					legacy_frogman_records = try_frogman;
					legacy_kayak_records = try_kayak;
					legacy_pre1100_slot_records = try_pre1100;
					legacy_pre1101_mip16_records = try_mip16;
					legacy_pre1116_blade_records = try_blade;
					legacy_pre1123_kitten_records = try_kitten;
					healed = true;
				}
			}

			if (legacy_minecart_records) {
				Log(1, "sgRestoreLevelData: save predates the minecart's save bits (log 1051) - "
				       "reading the records of its three slots in their old layout");
			}

			if (legacy_frogman_records) {
				Log(1, "sgRestoreLevelData: save predates TRNG's frogman (log 1061) - "
				       "reading FROG_MAN records in their old layout");
			}

			if (legacy_kayak_records) {
				Log(1, "sgRestoreLevelData: save predates the kayak's save bits (log 1099) - "
				       "reading KAYAK records in their old layout");
			}

			if (legacy_pre1100_slot_records) {
				Log(1, "sgRestoreLevelData: save predates TRNG's save bits of the panels and the laser head's base and crest "
				       "(log 1100) - reading their records in the old layout");
			}

			if (legacy_pre1101_mip16_records) {
				Log(1, "sgRestoreLevelData: save predates ANIMATING16_MIP as the exe sets it up (log 1101) - "
				       "reading its records with flags + animation");
			}

			if (legacy_pre1116_blade_records) {
				Log(1, "sgRestoreLevelData: save predates Plugin_Blade's save bits of CATWALK_BLADE (log 1116) - "
				       "reading its records without the place");
			}

			if (legacy_pre1123_kitten_records) {
				Log(1, "sgRestoreLevelData: save predates Plugin_Kitten's save bits of the coins and the spark emitters (log 1123) - "
				       "reading their records without the coins' place and the emitters' flags");
			}

			if (legacy_fish_emitter_records) {
				Log(1, "sgRestoreLevelData: save predates TRNG's fish (log 928) - "
				       "reading FISH_EMITTER records as bodyless legacy records");
			}

			if (legacy_tokyosu_slot_records) {
				Log(1, "sgRestoreLevelData: save predates the TokyoSU creature slot bits (log 852) - "
				       "reading the records of those slots in their old layout");
			}

			if (legacy_creature_slot_records) {
				Log(1, "sgRestoreLevelData: save predates the Enemy= slot flags (logs 803/804) - "
				       "reading the records of those slots in their stock layout");
			}

			if (legacy_rollingball_records) {
				Log(1, "sgRestoreLevelData: save predates the Plugin_Rollingball port - "
				       "reading CLASSIC_ROLLINGBALL records as bodyless legacy records");
			}
			if (legacy_mist_records) {
				Log(1, "sgRestoreLevelData: save predates the FLEP waterfall-mist patch (log 681) - "
				       "reading WATERFALLMIST records as bodyless legacy records");
			}
			if (!healed) {
				Log(1, "sgRestoreLevelData: item stream parses under NO known legacy "
				       "interpretation (rollingball %d, mist %d, creature slots %d, TokyoSU slots %d, fish emitters %d, minecart %d, "
				       "frogman %d, kayak %d, panels / laser head parts %d, ANIMATING16_MIP %d, blade %d, Kitten's coins / sparks %d) - "
				       "restoring in spec mode, expect damage",
				    (int32_t)ball_question, (int32_t)mist_question, (int32_t)creature_question,
				    (int32_t)tokyosu_question, (int32_t)fish_question, (int32_t)cart_question, (int32_t)frogman_question,
				    (int32_t)kayak_question, (int32_t)pre1100_question, (int32_t)mip16_question, (int32_t)blade_question,
				    (int32_t)kitten_question);
			}
		}
	}

	if (legacy_creature_slot_records) {
		T4PlusEnemyChangedSlotsUseStockBits(true);
	}
	if (legacy_tokyosu_slot_records) {
		NGTokyoSUSlotsUsePre852Bits(true);
	}
	if (legacy_minecart_records) {
		NGMineCartSlotsUsePre1051Bits(true);
	}
	if (legacy_frogman_records) {
		NGFrogmanSlotUsesPre1061Bits(true);
	}
	if (legacy_kayak_records) {
		NGKayakSlotUsesPre1099Bits(true);
	}
	if (legacy_pre1100_slot_records) {
		NGTRNGSlotsUsePre1100Bits(true);
	}
	if (legacy_pre1101_mip16_records) {
		T4PlusMip16UsesPre1101Bits(true);
	}
	if (legacy_pre1116_blade_records) {
		NGBladeSlotUsesPre1116Bits(true);
	}
	if (legacy_pre1123_kitten_records) {
		NGKittenSlotsUsePre1123Bits(true);
	}
#else
	if (!sgItemStreamParses()) {
		// In a file known to be an old one of the port's this is the end: read on, the records of the wrong objects
		// went into the items, and 9 of the 180 old savegames crashed the engine (log 1293). Any other file goes on, as
		// it always has: a script can change a slot's save bits (log 1187), and that costs one object.
		const bool old_file = T4POldSaveForms() > 0 || NGSavegameBlockIsOldPortForm();
		T4POldSaveForm("item records in another layout than today's (a file from before the conversion of log 1292, or a "
		               "damaged one) - expect a damaged level");
		if (old_file)
			T4POldSaveStop();
	}
#endif

	ng_pending_clearedbody_heal_count = 0;

	for (int32_t i = 0; i < level_items; i++) {
		item = &items[i];
		obj = &objects[item->object_number];
		ReadSG(&packed, sizeof(uint16_t));

		// One line per item record as the classic stream is walked. This is
		// THE tool for "does this save hold a record for item N" and for
		// spotting a reader/writer desync: after the first mis-sized record
		// every following line shows nonsense packed words for the wrong
		// items. Records with packed==0 (untouched items) are skipped.
		if (packed && T4P_GETENV("T4P_DEBUG_SAVEGAME_ITEM_WORDS")) {
			fprintf(stderr, "T4P_DEBUG_SAVEGAME_ITEM_WORDS: item %d (obj %d) packed=%#x\n",
			        i, item->object_number, packed);
			fflush(stderr);
		}

#if T4P_LEGACY_SAVES
		// Bare legacy ball record (see above): the old build never saved a
		// body for this slot, so there is nothing to restore - the item keeps
		// its initialise state, exactly as it did under the old reader.
		if (legacy_rollingball_records && item->object_number == CLASSIC_ROLLINGBALL &&
		        (packed & 0x8000) && !(packed & 0x2000)) {
			Log(1, "sgRestoreLevelData: item %d - legacy Plugin_Rollingball record healed (bodyless)", i);
			continue;
		}

		// Bare legacy mist record (see above). The word proves the mist had
		// been triggered in some way but not how, and the build that wrote it
		// did not bring a mist back on load either, so the item keeps its
		// level-load state: off until its trigger is crossed again.
		if (legacy_mist_records && item->object_number == WATERFALLMIST &&
		        (packed & 0x8000) && !(packed & 0x2000)) {
			Log(1, "sgRestoreLevelData: item %d - legacy WATERFALLMIST record healed (bodyless)", i);
			continue;
		}

		// Bare legacy fish emitter record (log 928). The word says the
		// emitter's trigger had been crossed - the build that wrote it had no
		// fish - so the emitter starts now, as it would have then.
		if (legacy_fish_emitter_records && item->object_number == FISH_EMITTER &&
		        (packed & 0x8000) && !(packed & 0x2000)) {
			NGFishEmitterTriggeredInOldSave((int16_t)i);
			continue;
		}
#endif

		if (packed & 0x2000) {
			// Save-damage repair, for saves written before the `after_death`
			// fix (see sgWriteLevelData). A cleared-body record is a BARE
			// 0x2000 word - no flags, no position, nothing - so there is
			// nothing on disk that distinguishes a genuine corpse from a live
			// fixture that was wrongly sent down this path. The only thing left
			// to judge by is the object SLOT.
			//
			// The damage is self-perpetuating: the restore sets IFL_CLEARBODY,
			// and the writer routes on IFL_CLEARBODY, so every later save keeps
			// it. Movement At The Monastery's slot 0 carries 100 such items -
			// among them the PULLEY the level needs for the Yeshe rescue, whose
			// collision routine refuses to run at all while IFL_INVISIBLE is
			// set. A fresh start of the same level has none.
			// A slot the current level runs as a TokyoSU creature (declared
			// rat/gunman, or the GT-deferred ambush slot) is exempt from the
			// fixture heal even though it sits in the ANIMATING range: its
			// cleared bodies are corpses the player made. Healing them
			// resurrected every killed rat and gunman on reload.
			// Plugin_Kitten's collectable coin (ANIMATING10) gets the same
			// exemption for the same reason: its cleared body is a coin the
			// player collected, not save damage. Healing it undid every
			// collected coin on reload (2026-08-21, Kitten Adventure).
			// Plugin_AODfanChocolateFanTR1's crystals likewise: one that is gone
			// was used up or picked up (log 1265).
			// A third exemption (log 429): an ANIMATING slot NG action 14
			// (KILL_OBJECT) genuinely killed this level via a scripted
			// "actor puppet" scene, e.g. Kitten3's Leon the Tiger conversation
			// - tracked in ng_script_killed_slots[] and persisted across
			// reload by savegame chunk 0x8455 (trng_savegame.cpp). Unlike the
			// other two, that chunk isn't parsed yet at this point in a real
			// file load (sgRestoreGame calls NGReadNGSavegameInfo() AFTER
			// this loop), so a slot only the third exemption could clear gets
			// DEFERRED to NGFinalizePendingClearedBodyHeals(), called once the
			// NG chunk data has actually arrived. That holds for BOTH callers:
			// a real file load (sgRestoreGame) and, since the NG hub of log
			// 559, the in-memory hub restore (sgRestoreLevel), whose
			// NGHubRestoreLevel() reads the same chunk out of the level's hub
			// block. Each calls NGFinalizePendingClearedBodyHeals() once its
			// NG restore is over; with no NG block the set is simply empty
			// and every candidate is healed as live. The list has room for
			// every item, so no candidate is ever decided here.
			if (NGIsNeverClearedFixture(item->object_number) && !NGTokyoSUIsDrivenNPCSlot(item->object_number) &&
			        !NGKittenIsCoinSlot(item->object_number) && !NGTR1CrystalsIsSlot(item->object_number) &&
			        ng_pending_clearedbody_heal_count < ITEM_COUNT) {
				ng_pending_clearedbody_heal_items[ng_pending_clearedbody_heal_count++] = i;
			} else {
				// Log the kill too, not just the heal. A cleared-body record
				// leaves the item at ITEM_DEACTIVATED, and TestTriggers'
				// TO_OBJECT case has no branch for that status on an
				// intelligent object (only ITEM_INACTIVE and ITEM_INVISIBLE),
				// so a creature that comes back this way can never be
				// activated again by any trigger - it stands frozen forever
				// and every later save rewrites the damage. When an NPC is
				// inert, this line is the first thing to look for.
				Log(1, "sgRestoreLevelData: item %d (obj %d) restored as a cleared body "
				       "(killed, status=DEACTIVATED)", i, item->object_number);
				KillItem(i);
				item->status = ITEM_DEACTIVATED;
				item->flags |= IFL_INVISIBLE;
			}
		} else if (packed & 0x8000) {
			PHD_3DPOS original_pos = item->pos;
			int16_t original_room_number = item->room_number;
			item_status original_status = (item_status)item->status;

			if (obj->save_position) {
				uroom_number = 0;

				ReadSG(&word, sizeof(uint16_t));
				item->pos.x_pos = (word << 1) | (packed >> 2) & 1;

				ReadSG(&sword, sizeof(int16_t));
				item->pos.y_pos = (sword << 1) | (packed >> 3) & 1;

				ReadSG(&word, sizeof(uint16_t));
				item->pos.z_pos = (word << 1) | (packed >> 4) & 1;

				ReadSG(&uroom_number, sizeof(uint8_t));
				ReadSG(&item->pos.y_rot, sizeof(int16_t));

				if (packed & 1) {
					ReadSG(&item->pos.x_rot, sizeof(int16_t));
				}

				if (packed & 2) {
					ReadSG(&item->pos.z_rot, sizeof(int16_t));
				}

				if (packed & 0x20) {
					ReadSG(&item->speed, sizeof(int16_t));
				}

				if (packed & 0x40) {
					ReadSG(&item->fallspeed, sizeof(int16_t));
				}

				if (item->room_number != uroom_number) {
					ItemNewRoom(i, uroom_number);
				}

				if (obj->shadow_size) {
					floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int16_t*)&uroom_number);
					item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				}
			}

			if (obj->save_anim) {
				current = 0;
				goal = 0;
				req = 0;
				ReadSG(&current, sizeof(int8_t));
				ReadSG(&goal, sizeof(int8_t));
				ReadSG(&req, sizeof(int8_t));
				item->current_anim_state = current;
				item->goal_anim_state = goal;
				item->required_anim_state = req;

				if (item->object_number != T4PlusGetLaraSlotID()) {
					// The byte is UNSIGNED in the exe (0x45AA8E `movzx cx,byte`,
					// and again at 0x45ADB9 for the puzzle hole): an object with
					// more than 128 animations keeps its upper half through a
					// save. The decompilation read it signed until log 773, which
					// sent such an item 256 animations back - into another
					// object's set, or below the table.
					ReadSG(&anim, sizeof(int8_t));
					item->anim_number = obj->anim_index + (uint8_t)anim;

					// A save written before 2026-09-14 by this port, for an item in an
					// AssignSlot= slot: the writer's base was the slot's OWN anim_index
					// (the port restored it after the slot copy; TRNG copies the
					// source's, which is what `obj->anim_index` holds now). The item's
					// actual animation was a SOURCE-set one - the control code puts it
					// there at initialise - so the byte re-based on the own index lands
					// in the source's range, and re-based on the source's index it
					// overshoots into some later object's animations. Take the reading
					// that lands inside the source set; a save this build wrote never
					// reaches the second branch.
					{
						int32_t own_base = T4PlusGetAssignedSlotOwnAnimIndex(item->object_number);
						if (own_base >= 0 && own_base != obj->anim_index) {
							int32_t src_end = num_anims;
							for (int32_t o = 0; o < NUMBER_OBJECTS; o++) {
								int32_t base = T4PlusGetAssignedSlotOwnAnimIndex(o);
								if (base < 0 && objects[o].loaded) {
									base = objects[o].anim_index;
								}
								if (base > obj->anim_index && base < src_end) {
									src_end = base;
								}
							}
							int32_t as_own = own_base + (uint8_t)anim;
							if (item->anim_number >= src_end && as_own >= obj->anim_index && as_own < src_end) {
								Log(1, "sgRestoreLevelData: item %d (slot %d, assigned from a slot with anim_index %d) anim %d is past that set's end %d - an older save's own-slot base; using %d",
								    i, (int32_t)item->object_number, (int32_t)obj->anim_index, (int32_t)item->anim_number, src_end, as_own);
#if T4P_LEGACY_SAVES
								item->anim_number = (int16_t)as_own;
#else
								T4POldSaveForm("an animation counted from an assigned slot's own set (before 2026-09-14)");
#endif
							}
						}
					}
				} else {
					ReadSG(&item->anim_number, sizeof(int16_t));
				}

				ReadSG(&item->frame_number, sizeof(int16_t));

				// The byte is taken relative to the object's first animation, so
				// an item whose control put it on ANOTHER object's set (TokyoSU's
				// giant rat in the water wears the vole's) or a damaged file can
				// name an animation past the level's table. Nothing checks that in
				// the exe; here the item goes back to its object's first one.
				if (item->anim_number >= num_anims && obj->anim_index >= 0 && obj->anim_index < num_anims) {
					Log(1, "sgRestoreLevelData: item %d (slot %d) restored with animation %d of %d - reset to its slot's first",
					    i, (int32_t)item->object_number, (int32_t)item->anim_number, (int32_t)num_anims);
					item->anim_number = obj->anim_index;
					item->frame_number = anims[item->anim_number].frame_base;
				}
			}

			if (packed & 0x4000) {
				ReadSG(&item->hit_points, sizeof(int16_t));
			}

			if (obj->save_flags) {
				ReadSG(&flags, sizeof(uint32_t));
				item->flags = (int16_t)flags;

				if (packed & 0x80) {
					ReadSG(&item->item_flags[0], sizeof(int16_t));
				}

				if (packed & 0x100) {
					ReadSG(&item->item_flags[1], sizeof(int16_t));
				}

				if (packed & 0x200) {
					ReadSG(&item->item_flags[2], sizeof(int16_t));
				}

				if (packed & 0x400) {
					ReadSG(&item->item_flags[3], sizeof(int16_t));
				}

				// CORRECTED (log 1298): a flag of 0 is not in the record, and here the exe leaves what
				// InitialiseJobySpike has just drawn by lot - the direction ([2], 0 or 1). One load in
				// two, a spike turning the 0 way then got the other: it is braked by less than it
				// gains, turns faster and faster and never comes round (the plugin AkyVMix01's help
				// calls it "goes mad after you've loaded a savegame ... load again (and again)").
				if (item->object_number == JOBY_SPIKES) {
					if (!(packed & 0x200))
						item->item_flags[2] = 0;
					if (!(packed & 0x400))
						item->item_flags[3] = 0;
				}

				// CORRECTED (log 1312): the same with FLEP's lift doors, whose width is 0 when they stand open and 4096
				// from their initialising. The original's snap shut at a load and slide open again, with their sound.
				if (NGFlepIsLiftDoor(item->object_number) && !(packed & 0x80))
					item->item_flags[0] = 0;

				if (packed & 0x800) {
					ReadSG(&item->timer, sizeof(int16_t));
				}

				if (packed & 0x1000) {
					ReadSG(&item->trigger_flags, sizeof(int16_t));
				}

				if (obj->intelligent) {
					ReadSG(&item->carried_item, sizeof(int16_t));
				}

				// T4Plus: invisible-placed bridges must stay invisible even if an
				// older save stored them as visible (see TestTriggers TO_OBJECT).
				int16_t init_status_before_restore = item->status;

				if (flags & 0x10000 && !item->active) {
					AddActiveItem(i);
				}

				item->active = (flags >> 16) & 1;
				item->status = (flags >> 17) & 3;

				if (NGIsBridgeSlot(item->object_number) &&
				        T4P_GETENV("T4P_DEBUG_BRIDGE_RESTORE")) {
					fprintf(stderr, "BRIDGE-RESTORE item=%d init_status=%d saved_status=%d trng=%d\n",
					        i, init_status_before_restore, item->status,
					        get_game_mod_global_info()->trng_new_triggers);
					fflush(stderr);
				}

				if (init_status_before_restore == ITEM_INVISIBLE &&
				        item->status == ITEM_ACTIVE &&
				        NGIsBridgeSlot(item->object_number) &&
				        get_game_mod_global_info()->trng_new_triggers) {
					item->status = ITEM_INVISIBLE;
				}
				item->gravity_status = (flags >> 19) & 1;
				item->hit_status = (flags >> 20) & 1;
				item->collidable = (flags >> 21) & 1;
				item->looked_at = (flags >> 22) & 1;
				item->dynamic_light = (flags >> 23) & 1;
				item->poisoned = (flags >> 24) & 1;
				item->ai_bits = (flags >> 25) & 31;
				item->really_active = (flags >> 30) & 1;

				if (flags & 0x80000000) {
					// As the original does (log 1166): RestoreLevelData calls
					// EnableBaddieAI(item, 1) at 0x45AC2C, whose InitialiseSlot
					// (0x454950) clears the route search (ClearLOT 0x454C60) and
					// rebuilds the zone; the save holds no route and no steering
					// target. A creature saved mid-walk finds its path again after
					// any load, on Windows too, so its first steps differ slightly
					// from a run that was never saved. Not a defect to fix by
					// saving the LOT - TRNG's format has no place for it either.
					EnableBaddieAI(i, 1);
					creature = (CREATURE_INFO*)item->data;

					if (creature) {
						const char* head_form = "";
						sgReadCreatureHead(creature, &head_form);
						int32_t enemy_ptr = 0;
						ReadSG(&enemy_ptr, sizeof(enemy_ptr));
						creature->enemy = nullptr;
						if (enemy_ptr >= 0) {
							size_t base_item_ptr = ((size_t)enemy_ptr - (size_t)vanilla_item_malloc_offset);
							int32_t enemy_id = (int32_t)(base_item_ptr / TR4_VANILLA_ITEM_STRUCT_SIZE);
							int32_t remainder = base_item_ptr % TR4_VANILLA_ITEM_STRUCT_SIZE;
							if (remainder == 0) {
								if (enemy_id >= 0 && enemy_id < VANILLA_ITEM_COUNT) {
									creature->enemy = &items[enemy_id];
								}
							}
						}

						// T4P_DEBUG_CREATURE_ENEMY - what the CLASSIC area holds for
						// each creature's enemy, and what it decodes to. A save this
						// port writes now always shows `enemy_ptr=0 -> NULL` here (the
						// real target arrives from chunk 0x8463 afterwards); a save
						// from before log 616 shows the old encoded pointer, which is
						// what crashed the Windows engine.
						if (T4P_GETENV("T4P_DEBUG_CREATURE_ENEMY")) {
							fprintf(stderr, "CREATUREENEMY: item=%d obj=%d enemy_ptr=%#x (our item base=%#zx) -> %s%d  mood=%d alerted=%d hurt=%d head=%s\n",
							        (int32_t)i, (int32_t)item->object_number, (uint32_t)enemy_ptr,
							        (size_t)vanilla_item_malloc_offset,
							        creature->enemy ? "item " : "NULL ",
							        creature->enemy ? (int32_t)(creature->enemy - items) : -1,
							        (int32_t)creature->mood, (int32_t)creature->alerted,
							        (int32_t)creature->hurt_by_lara, head_form);
							fflush(stderr);
						}

						ReadSG(&creature->ai_target.object_number, sizeof(int16_t));
						ReadSG(&creature->ai_target.room_number, sizeof(int16_t));
						ReadSG(&creature->ai_target.box_number, sizeof(uint16_t));
						ReadSG(&creature->ai_target.flags, sizeof(int16_t));
						ReadSG(&creature->ai_target.trigger_flags, sizeof(int16_t));
						ReadSG(&creature->ai_target.pos, sizeof(PHD_3DPOS));

						// The saved enemy pointer is written as an offset into items[]
						// (>= 0) or -1 when it is not a real item. A creature whose
						// enemy is its own ai_target waypoint (escort AI: GUIDE, VON_CROY
						// following AI_FOLLOW nodes) therefore saves as -1, and the block
						// above leaves creature->enemy NULL even though ai_target was just
						// restored. The stock engine kept a raw pointer to ai_target across
						// the save, so on reload the escort resumed acting on its current
						// waypoint. Reconstruct that: when the enemy was not a real item
						// but the creature had reached its goal, its enemy WAS the ai_target
						// waypoint (enemy is deliberately NULL only *between* waypoints,
						// where reached_goal is false and the FOLLOW bit re-acquires it).
						// Without this the waypoint's at-node action (e.g. Von Croy's pit
						// jump, oEnemy->flags 12) can never fire after a reload.
						if (enemy_ptr < 0 && creature->reached_goal) {
							creature->enemy = &creature->ai_target;
						}
						// Since log 616 the classic area always holds 0 here, so the
						// test above can no longer fire for a save this port writes,
						// and for a game without an NG block (no chunk 0x8463) nothing
						// else restores the waypoint: an escort saved AT a node came
						// back with no target (code review 2026-11-13, log 706).
						// Rebuild it from what IS saved. reached_goal with the enemy
						// still the creature's own ai_target is the FOLLOW case of
						// GetAITarget and the escorts' own node logic; the one case
						// that sets reached_goal with a different enemy is AMBUSH
						// (enemy = Lara, which 0 already means), and a creature that
						// never had a waypoint has an all-zero ai_target. A TRNG save
						// carries the exact answer in 0x8463, read after this.
						else if (enemy_ptr == 0 && !creature->enemy && creature->reached_goal &&
						         creature->ai_target.object_number >= AI_GUARD &&
						         creature->ai_target.object_number <= AI_X2 &&
						         creature->ai_target.object_number != AI_AMBUSH) {
							creature->enemy = &creature->ai_target;
						}

						ReadSG(&lflags, sizeof(int8_t));
						creature->LOT.can_jump = (lflags & 1) == 1;
						creature->LOT.can_monkey = (lflags & 2) == 2;
						creature->LOT.is_amphibious = (lflags & 4) == 4;
						creature->LOT.is_jumping = (lflags & 8) == 8;
						creature->LOT.is_monkeying = (lflags & 16) == 16;
					} else
						SGpoint += 51;
				}
			}

			if (obj->save_mesh) {
				ReadSG(&item->mesh_bits, sizeof(uint32_t));
				ReadSG(&item->meshswap_meshbits, sizeof(uint32_t));
			}

			if (NGMineCartSaved(item)) {
				CARTINFO cart;
				ReadSG(&cart, sizeof(CARTINFO));
				if (item->data) {
					memcpy(item->data, &cart, sizeof(CARTINFO));
				}
				// The ride itself starts afresh when Lara is seated again
				// (MineCartStart) unless it is told so; chunk 0x8451 of a save of
				// the port says the same a little later.
				if (savegame.Lara.vehicle == i) {
					NGMineCartSetRestoreState((int16_t)i, &cart);
				}
			} else if (IsQuadBike(item)) {
				QUADINFO quad;
				ReadSG(&quad, sizeof(QUADINFO));
				if (item->data) {
					memcpy(item->data, &quad, sizeof(QUADINFO));
				}
			} else if (IsSubmarine(item)) {
				SUBINFO sub;
				ReadSG(&sub, sizeof(SUBINFO));
				if (item->data) {
					memcpy(item->data, &sub, sizeof(SUBINFO));
				}
			}

			if (item->object_number == T4PlusGetMotorbikeSlotID()) {
				ReadSG(item->data, sizeof(BIKEINFO));
			} else if (item->object_number == T4PlusGetJeepSlotID()) {
				ReadSG(item->data, sizeof(JEEPINFO));
			}

			// Plugin_Kitten's hook at 0x45AD92 adds its under-water receptacle's collision (log 1123).
			if (obj->collision == PuzzleHoleCollision || NGKittenIsUnderwaterHoleCollision(obj->collision)) {
				if (item->status == ITEM_DEACTIVATED || item->status == ITEM_ACTIVE) {
					item->object_number += 12;
					item->anim_number = objects[item->object_number].anim_index + (uint8_t)anim;
				}
			}

			if (item->object_number >= SMASH_OBJECT1 && item->object_number <= SMASH_OBJECT8 && item->flags & IFL_INVISIBLE) {
				item->mesh_bits = 0x100;
			}

			if (item->object_number == EXPANDING_PLATFORM && item->item_flags[2]) {
				AlterFloorHeight(item, -BLOCK_SIZE);
			}

			// Through the raising block's own wrapper: a climbable pushable
			// with a LOWER item index than the block it stands on has had its
			// raise applied already by this loop, and stock AlterFloorHeight
			// on top of that raise walls the sector (-127) when the crate's
			// top meets the room ceiling - the same defect ControlRaisingBlock
			// had live (TR Requiem "Paris", log 638).
			if (item->object_number == RAISING_BLOCK1 && item->item_flags[1]) {
				RaisingBlockAlterFloorHeight(item, -object_info->raising_block_1_height, object_info->raising_block_1_height);
			}

			if (item->object_number == RAISING_BLOCK2 && item->item_flags[1]) {
				RaisingBlockAlterFloorHeight(item, -object_info->raising_block_2_height, object_info->raising_block_2_height);
			}

			// Revert MoveableBlock standing collision
			int32_t climbable_block_height = GetMoveableBlockHeight(i);

			// Functional test, NOT the PUSHABLE_OBJECT1..5 slot range: TRNG's
			// AssignSlot re-types arbitrary slots as pushables (ABC runs its
			// crates in ANIMATING16, slot 457), and those go through the same
			// InitialiseMovingBlock floor-raise at load. Gating this fixup on
			// the stock slot range left such a crate's AUTHORED sector walled
			// after a reload (an invisible wall where the crate once stood,
			// trapping Lara in the alcove it used to block) and its restored
			// sector without collision.
			if (objects[item->object_number].collision == MovableBlockCollision) {
				// HEAL a save written before the grab-alignment fix.
				//
				// The alignment used to set `status = ITEM_ACTIVE` as the "this
				// block's floor raise is off" marker and only clear it again on
				// the success branch, so a grab that was interrupted mid-
				// alignment stored the block ITEM_ACTIVE with the raise gone.
				// A climbable pushable has no ObjectCollision - the raise IS
				// its collision - and both re-raise sites (here and
				// InitialiseMovingBlock) want ITEM_INACTIVE, as does the grab
				// gate, so the block came back walk-through, ungrabbable and
				// unrepairable by reloading. Coyote Creek 2 "Aquatlantis",
				// item 65.
				//
				// `ITEM_ACTIVE` with `!active` is unreachable by any legitimate
				// route, whatever slot the pushable lives in. Every other way
				// to ITEM_ACTIVE goes through AddActiveItem (the push/pull
				// start, a TO_OBJECT trigger, the gravity wake-up), and
				// AddActiveItem leaves no such state either way round: with a
				// control routine it sets `active`, and WITHOUT one it forces
				// `status` back to ITEM_INACTIVE (items.cpp). So this pattern
				// only ever means a save caught inside that old half-finished
				// window - including for an AssignSlot-re-typed pushable, which
				// is why this is keyed on the collision routine and not on the
				// PUSHABLE_OBJECT1..5 slot range.
				if (climbable_block_height && item->status == ITEM_ACTIVE && !item->active) {
					Log(1, "sgRestoreLevelData: item %d (obj %d) restored ITEM_ACTIVE but not active - "
					       "an interrupted climbable-pushable grab; healed to ITEM_INACTIVE so its floor raise is reapplied",
					    i, item->object_number);
#if T4P_LEGACY_SAVES
					item->status = ITEM_INACTIVE;
#else
					T4POldSaveForm("a pushable block caught in an interrupted grab (not healed)");
#endif
				}

				if (climbable_block_height) {
					if (original_status == ITEM_INACTIVE) {
						// Clear the original floor modification.
						//
						// AlterFloorHeight finds its sector with
						// GetFloor(..., &room_num) SEEDED FROM item->room_number,
						// so the ROOM has to travel back with the position. It
						// did not, and by this point item->room_number is
						// already the RESTORED room: the undo then ran on
						// another room's grid. Two ways that hurt - the
						// authored sector kept its raise forever (an invisible
						// 4-click step where the crate used to be), and when
						// the wrong sector had no floor at all
						// (floor->floor == -127) AlterFloorHeight's first
						// branch FABRICATES one out of the ceiling, inventing
						// geometry in a room nothing had touched.
						// TRBiohazard "The Castle - Lowerfloors": reload after
						// moving the courtyard crate and it dropped 3 clicks
						// into the ground.
						PHD_3DPOS new_pos = item->pos;
						int16_t new_room_number = item->room_number;
						item->pos = original_pos;
						item->room_number = original_room_number;
						NGClimbablePushableUnraise(i, climbable_block_height);

						item->pos = new_pos;
						item->room_number = new_room_number;
					}

					if (item->status == ITEM_INACTIVE) {
						// A block saved under its own floor (log 576) comes
						// back up first, while the sector still holds its
						// true floor.
						NGClimbablePushableHealSunk(i);
						// Apply the new floor modification.
						NGClimbablePushableRaise(i, climbable_block_height);
					}
				}
			}
		}
	}

	if (bare_flep_balls)
		NGFlepRollingBallsUsePre1312Bits(false);
#if T4P_LEGACY_SAVES
	if (legacy_creature_slot_records) {
		T4PlusEnemyChangedSlotsUseStockBits(false);
	}
	if (legacy_tokyosu_slot_records) {
		NGTokyoSUSlotsUsePre852Bits(false);
	}
	if (legacy_minecart_records) {
		NGMineCartSlotsUsePre1051Bits(false);
	}
	if (legacy_frogman_records) {
		NGFrogmanSlotUsesPre1061Bits(false);
	}
	if (legacy_kayak_records) {
		NGKayakSlotUsesPre1099Bits(false);
	}
	if (legacy_pre1100_slot_records) {
		NGTRNGSlotsUsePre1100Bits(false);
	}
	if (legacy_pre1101_mip16_records) {
		T4PlusMip16UsesPre1101Bits(false);
	}
	if (legacy_pre1116_blade_records) {
		NGBladeSlotUsesPre1116Bits(false);
	}
	if (legacy_pre1123_kitten_records) {
		NGKittenSlotsUsePre1123Bits(false);
	}
#endif

	if (objects[WHEEL_OF_FORTUNE].loaded) {
		ReadSG(senet_item, sizeof(int16_t) * 6);
		ReadSG(senet_piece, sizeof(int8_t) * 6);
		ReadSG(senet_board, sizeof(int8_t) * 17);
		ReadSG(&last_throw, sizeof(int8_t));
		ReadSG(&SenetTargetX, sizeof(int32_t));
		ReadSG(&SenetTargetZ, sizeof(int32_t));
		ReadSG(&piece_moving, sizeof(int8_t));
	}

	if (full_save) {
		ReadSG(&numberof, sizeof(uint8_t));

		for (int32_t i = 0; i < numberof; i++) {
			// The record is read whole and then built by the routine the hub
			// lists use (log 925). Same bytes, same order.
			SG_HUB_LIGHT light;
			ReadSG(&byte, sizeof(int8_t));
			light.type = byte != 0;
			ReadSG(&light.pos, sizeof(PHD_3DPOS));
			ReadSG(&light.room_number, sizeof(int16_t));
			ReadSG(&light.speed, sizeof(int16_t));
			ReadSG(&light.fallspeed, sizeof(int16_t));

			// TRNG saves EVERY item made during play that is at work (patches
			// 0x14A / 0x14B, 1.3.0.7 0x100d1636; not a dart, not the mechanical
			// scarab): a third kind of record, 34 bytes longer, read back by
			// 0x100d17b1. Taken for a torch it put everything behind it - the
			// beetles, the ropes - out of step. In such a save it is something in
			// flight, a grenade or a bolt; it is read past, as the engine TRNG
			// patches does not know it at all (log 1022) - but an inventory item
			// lying in the level is made again (log 1246). Its states are the ones
			// InitialiseItem gives it: nothing changes them while it lies there.
			if (byte == 2 && ng_script_is_trng) {
				int16_t slot = 0;
				uint8_t rest[32];
				ReadSG(&slot, sizeof(int16_t));
				ReadSG(rest, sizeof(rest));
				if (slot >= 0 && slot < NUMBER_OBJECTS && objects[slot].loaded && objects[slot].collision == PickUpCollision) {
					light.type = 2;
					light.value = slot;
					sgSpawnDroppedLight(light);
					continue;
				}
				// What action 102 turned something into (log 1252).
				if (NGSlotIsTransformTarget(slot)) {
					light.type = SG_MADE_OBJECT;
					light.value = slot;
					light.made.hit_points = sgWord(rest, 0);
					light.made.timer = sgWord(rest, 2);
					light.made.flags = (uint16_t)sgWord(rest, 4);
					light.made.bits = (uint16_t)sgWord(rest, 6) | (uint32_t)(uint16_t)sgWord(rest, 8) << 16;
					light.made.mesh_bits = (uint16_t)sgWord(rest, 10) | (uint32_t)(uint16_t)sgWord(rest, 12) << 16;
					for (int32_t k = 0; k < 4; k++)
						light.made.item_flags[k] = sgWord(rest, 14 + k * 2);
					for (int32_t k = 0; k < 5; k++)
						light.made.anim[k] = sgWord(rest, 22 + k * 2);
					light.made.ocb = 0;           // chunk 0x847A has these two
					light.made.after_death = 0;
					sgSpawnDroppedLight(light);
					continue;
				}
				Log(1, "sgRestoreLevelData: a created item of slot %d in a save from TRNG's own engine is left out.",
				    (int32_t)slot);
				continue;
			}

			if (light.type) {
				int16_t burning = 0;
				ReadSG(&burning, sizeof(int16_t));
				light.value = burning;
			} else {
				ReadSG(&flare_age, sizeof(int32_t));
				light.value = flare_age;
			}

			sgSpawnDroppedLight(light);
		}

		if (objects[LITTLE_BEETLE].loaded) {
			ReadSG(&byte, sizeof(int8_t));

			for (int32_t i = 0; i < byte; i++) {
				ReadSG(&sword, sizeof(int16_t));

				ReadSG(&uword, sizeof(uint16_t));
				Scarabs[i].pos.x_pos = uword << 1;
				Scarabs[i].pos.x_pos |= sword & 1;

				ReadSG(&req, sizeof(int16_t));
				Scarabs[i].pos.y_pos = req << 1;
				Scarabs[i].pos.y_pos |= (sword >> 1) & 1;

				ReadSG(&uword, sizeof(uint16_t));
				Scarabs[i].pos.z_pos = uword << 1;
				Scarabs[i].pos.z_pos |= (sword >> 2) & 1;

				ReadSG(&Scarabs[i].pos.y_rot, sizeof(int16_t));

				if (sword & 8) {
					ReadSG(&Scarabs[i].pos.x_rot, sizeof(int16_t));
				}

				Scarabs[i].On = 1;
				Scarabs[i].room_number = (sword >> 8) & 0xFF;
			}
		}

		ReadSG(&byte, sizeof(int8_t));

		if (byte) {
			item = TriggerClockworkBeetle(1);
			ReadSG(&item->pos, sizeof(PHD_3DPOS));
			ReadSG(item->item_flags, sizeof(int16_t) * 4);
		}

		if (gfCurrentLevel == 1) {
			for (int32_t i = 0; i < MAX_VONCROY_FLAGS; i++) {
				if (!(i & 0xF)) {
					ReadSG(&uword, sizeof(uint16_t));
				}

				if (uword & 1 << (i & 0xF)) {
					VonCroyCutFlags[i] = 1;
				}
			}
		}

		// FLEP "Save ropes" (0x45B104, log 751): five ropes and the pendulum, read
		// unconditionally. A save this port wrote before it followed the patch has
		// no such block; what is left of the level's blob tells the two apart
		// (the block is 7332 bytes, an older save has 12 or - saved on a rope -
		// 1504 left here).
		const int32_t all_ropes_size = SG_EXE_ROPE_COUNT * (int32_t)sizeof(ROPE_STRUCT) + (int32_t)sizeof(SG_PENDULUM);
		const bool all_ropes = NGFlepExePatches()->save_all_ropes && sg_read_blob_end >= 0 &&
			sg_read_blob_end - SGcount >= all_ropes_size;

		if (NGFlepExePatches()->save_all_ropes && sg_read_blob_end >= 0 && !all_ropes)
			T4POldSaveForm("no ropes in a game whose saves carry them (before log 751)");

		if (all_ropes) {
			ReadSG(&RopeList[0], SG_EXE_ROPE_COUNT * sizeof(ROPE_STRUCT));
			SG_PENDULUM pendulum;
			ReadSG(&pendulum, sizeof(pendulum));
			CurrentPendulum.Position = pendulum.Position;
			CurrentPendulum.Velocity = pendulum.Velocity;
			CurrentPendulum.node = pendulum.node;
			CurrentPendulum.Rope = pendulum.rope_offset < sizeof(ROPE_STRUCT) * SG_EXE_ROPE_COUNT
			                       ? (ROPE_STRUCT*)((int8_t*)RopeList + pendulum.rope_offset) : NULL;
		} else if (savegame.Lara.RopePtr < (uint32_t)nRope && sg_read_blob_end >= 0 &&
		           sg_read_blob_end - SGcount >= (int32_t)(sizeof(ROPE_STRUCT) + sizeof(SG_PENDULUM))) {
			// The rope Lara was saved hanging on, and its swing. The exe writes
			// both and never reads them: it asks lara.RopePtr (0x45B0FC), which is
			// still the -1 InitialiseLara gave it, Lara being restored after the
			// level (0x45A42C before 0x45A433). What the rope then hangs by is
			// the mesh points nothing has set up yet, so the first frame folds it
			// under its anchor: Lara is thrown to the ceiling and slides back down
			// for half a second, her swing gone. An error of the original, put
			// right (log 1021): the saved Lara says which rope, and the length of
			// the block says that the record is there (nothing else, or this
			// port's 12 bytes of globals, follows).
			ReadSG(&RopeList[savegame.Lara.RopePtr], sizeof(ROPE_STRUCT));
			SG_PENDULUM pendulum;
			ReadSG(&pendulum, sizeof(pendulum));
			CurrentPendulum.Position = pendulum.Position;
			CurrentPendulum.Velocity = pendulum.Velocity;
			CurrentPendulum.node = pendulum.node;
			CurrentPendulum.Rope = &RopeList[savegame.Lara.RopePtr];
			restored_rope = (int32_t)savegame.Lara.RopePtr;

			if (CurrentPendulum.node < 0 || CurrentPendulum.node >= MAX_ROPE_SEGMENTS)
				CurrentPendulum.node = -1; // a damaged file: the rope starts the swing afresh

			Log(2, "sgRestoreLevelData: Lara hangs on rope %d - the rope and its swing restored.", restored_rope);
		}

		if (all_ropes)
			restored_ropes = SG_EXE_ROPE_COUNT;
	}

	// FLEP's "Rope drop": the ropes no record has just restored.
	HangDroppedRopes(restored_ropes, restored_rope);

	// See the matching write in SaveLevelData for the full explanation.
	ReadSG(&ng_global_alfa, sizeof(int32_t));
	ReadSG(&ng_global_beta, sizeof(int32_t));
	ReadSG(&ng_global_delta, sizeof(int32_t));

	JustLoaded = true;
}

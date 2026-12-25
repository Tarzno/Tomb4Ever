#include "../tomb4/pch.h"
#include "lot.h"
#include "trng/trng_tokyosu.h"
#include "../specific/function_stubs.h"
#include "objects.h"
#include "box.h"
#include "camera.h"
#include "lara.h"
#include "control.h"
#include "../specific/file.h"
#include "../tomb4/mod_config.h"
#include "trng/trng_script_parser.h"

CREATURE_INFO* baddie_slots;

int32_t num_baddie_slots = 5;

static int32_t slots_used = 0;

// How many creatures the game's OWN engine lets hold AI at once.
//
// tomb4.exe allocates the whole array in one shot inside InitialiseLOTarray:
//     push <imm32>                ; slots * sizeof(CREATURE_INFO)
//     call malloc
//     add  esp, 4
//     mov  dword ptr [0x7fd0dc], eax   ; = baddie_slots
// sizeof(CREATURE_INFO) there is 0x1646 (the stride of every walk over the
// array), so the count is that immediate / 0x1646. We match on the whole
// five-instruction shape rather than a fixed address: the store to 0x7fd0dc
// names the array, so a hit cannot be some other allocation, and it does not
// need the exe's RVA -> file-offset mapping (a plain `VA - 0x400000` is right
// for patches.bin, which is a memory image, but NOT for a real PE - that was
// the first attempt here and it silently matched nothing).
// The signature is unique in all sixteen installed exes.
//
// A stock TRLE exe pushes 0x6f5e = 5 slots. Two installed games (Himalayan
// Mysteries, AoD-Redux) ship an exe patched to 0x1bd78 = 20.
//
// **That is the value on disk, not the value that runs.** TRNG rewrites it at
// startup - see the long comment in lot.h. `Tomb_NextGeneration.dll` builds a
// 19-entry table of {exe address, kind} at 0x10008a2e and hands it to the
// patcher at 0x10033322 with old = 5, new = 32; the patcher reads each site in
// the width its kind byte gives ('B' byte, 'D' dword, 'd' dword storing a
// MULTIPLE), works out the site's multiplier against `old`, and writes
// new * multiplier. Every one of the 19 addresses holds exactly 5 in this
// game's exe (0x4546ec holds 5 * 0x1646), so all of them become 32, and the
// allocation becomes 32 * 0x1646.
//
// So the live pool is 32 * exe_slots / 5 whenever TRNG is in play - which is
// whenever the game ships Tomb_NextGeneration.dll, since installing this patch
// is part of that DLL's own startup. A game without it keeps what its exe says.
//
// This corrects log 482, which read the exe, found 5, and shipped 5. The audit
// that backed it looked for TRNG HOOKS at these addresses and correctly found
// none - but TRNG does not hook them, it rewrites their immediates, so the
// check was scoped to the wrong mechanism. The SDK's Tomb4PatchedCode.txt was
// showing 0x20 all along; it was dismissed as "a different build" when it is
// in fact a listing of the patched image, which is the state the game runs in.
static int32_t NGExeEnemyAiSlots() {
	static int32_t cached = 0;
	if (cached)
		return cached;

	cached = 5;

	// T4P_DEBUG_ENEMY_AI_SLOTS overrides the count read from the exe. The pool
	// is BEHAVIOURAL, not a memory budget: a creature that cannot get a slot
	// is left ITEM_INVISIBLE and simply is not in the level until one frees
	// up, so raising this makes a level MORE forgiving than the original and
	// lowering it less. It is the A/B for "did this enemy fail to appear
	// because the pool was full?" - see T4P_DEBUG_BADDIE_SLOTS for the trace
	// that answers it directly.
	if (const char* slots_override = T4P_GETENV("T4P_DEBUG_ENEMY_AI_SLOTS")) {
		int32_t want = atoi(slots_override);
		if (want >= 1 && want <= MAX_BADDIE_SLOTS) {
			cached = want;
			fprintf(stderr, "ENEMY_AI_SLOTS: %d (T4P_DEBUG_ENEMY_AI_SLOTS override; this game's exe asks for a different number)\n", cached);
			fflush(stderr);
			return cached;
		}
	}

	bool read_from_exe = false;
	// Whether TRNG is in play. Its slot rewrite is installed by the DLL's own
	// startup, so "the DLL runs" is the condition - not any per-level "does
	// this level use NG triggers" test. The DLL's presence beside the exe is
	// not enough (log 785): AoD Redux ships a stray 1.0.9.13 DLL next to a
	// TREP exe that never loads it (classic script, no NG block), and was
	// given 128 slots where its exe asks for 20. The script being NG_Center's
	// is what tells a TRNG game here.
	bool trng = ng_script_is_trng && T4PFileExists("Tomb_NextGeneration.dll");

	// The exe can have another name: the manifest's `flep_exe_file` (The Quest
	// of Gold ships `Gold.exe`). Until log 784 only "tomb4.exe" was tried, so
	// that game ran with the stock 5 slots where its exe asks for 20.
	const char* exe_name = get_game_mod_global_info()->flep_exe_file;
	if (!exe_name || !exe_name[0])
		exe_name = "tomb4.exe";

	char* exe = NULL;
	size_t size = T4PLoadFileAtRelativePath(exe_name, &exe);
	if (exe && size > 16) {
		const uint8_t* p = (const uint8_t*)exe;
		static const uint8_t tail[] = { 0x83, 0xC4, 0x04, 0xA3, 0xDC, 0xD0, 0x7F, 0x00 };
		for (size_t i = 10; i + sizeof(tail) <= size; i++) {
			if (memcmp(p + i, tail, sizeof(tail)) != 0)
				continue;
			if (p[i - 10] != 0x68 || p[i - 5] != 0xE8)   // push imm32 / call rel32
				continue;
			uint32_t bytes;
			memcpy(&bytes, p + i - 9, 4);
			if (bytes % 0x1646)
				break;
			int32_t slots = (int32_t)(bytes / 0x1646);
			if (slots >= 5 && slots <= MAX_BADDIE_SLOTS) {
				cached = slots;
				read_from_exe = true;
			}
			break;
		}
	}
	if (exe)
		SYSTEM_FREE(exe);

	int32_t from_exe = cached;
	if (trng) {
		// TRNG's rewrite, with the patcher's own scaling: a site holding the
		// stock 5 becomes 32, and one already patched to 20 becomes 128.
		int32_t patched = (TRNG_ENEMY_AI_SLOTS * cached) / TRNG_ENEMY_AI_SLOTS_STOCK;
		if (patched > MAX_BADDIE_SLOTS)
			patched = MAX_BADDIE_SLOTS;
		if (patched > cached)
			cached = patched;
	}

	// Say WHICH of the two this is: "5" from a successful read and "5" from
	// the fallback are the same number and mean completely different things.
	fprintf(stderr, "ENEMY_AI_SLOTS: %d (exe says %d, %s %s%s)\n", cached, from_exe,
	        read_from_exe ? "read from this game's" : "DEFAULT - the allocation signature was not found in", exe_name,
	        trng ? "; TRNG rewrites it at startup" : "; TRNG does not run in this game, so the exe value stands");
	fflush(stderr);

	return cached;
}

void InitialiseLOTarray(bool allocmem) {
	CREATURE_INFO* creature;

	num_baddie_slots = NGExeEnemyAiSlots();

	if (allocmem) {
		baddie_slots = (CREATURE_INFO*)game_malloc(MAXIMUM_BADDIES * sizeof(CREATURE_INFO));
	}

	for (int32_t i = 0; i < MAXIMUM_BADDIES; i++) {
		creature = &baddie_slots[i];
		creature->item_num = NO_ITEM;

		if (allocmem) {
			creature->LOT.node = (BOX_NODE*)game_malloc(sizeof(BOX_NODE) * num_boxes);
		}
	}

	slots_used = 0;
}

void DisableBaddieAI(int16_t item_number) {
	ITEM_INFO* item;
	CREATURE_INFO* creature;

	item = &items[item_number];
	creature = (CREATURE_INFO*)item->data;
	item->data = 0;

	if (creature) {
		creature->item_num = NO_ITEM;
		slots_used--;
	}
}

void ClearLOT(LOT_INFO* lot) {
	BOX_NODE* node;

	lot->tail = NO_BOX;
	lot->head = NO_BOX;
	lot->search_number = 0;
	lot->target_box = NO_BOX;
	lot->required_box = NO_BOX;
	node = lot->node;

	for (int32_t i = 0; i < num_boxes; i++) {
		node->next_expansion = NO_BOX;
		node->exit_box = NO_BOX;
		node->search_number = 0;
		node++;
	}
}

void CreateZone(ITEM_INFO* item) {
	CREATURE_INFO* creature;
	ROOM_INFO* r;
	BOX_NODE* node;
	int16_t* zone;
	int16_t* flip;
	int16_t zone_number, flip_number;

	creature = (CREATURE_INFO*)item->data;
	r = &room[item->room_number];
	item->box_number = r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)].box;

	if (creature->LOT.fly) {
		creature->LOT.zone_count = 0;
		node = creature->LOT.node;

		for (int32_t i = 0; i < num_boxes; i++) {
			node->box_number = i;
			node++;
			creature->LOT.zone_count++;
		}
	} else {
		zone = ground_zone[creature->LOT.zone][0];
		flip = ground_zone[creature->LOT.zone][1];
		zone_number = zone[item->box_number];
		flip_number = flip[item->box_number];
		creature->LOT.zone_count = 0;
		node = creature->LOT.node;

		for (int32_t i = 0; i < num_boxes; i++) {
			if (*zone == zone_number || *flip == flip_number) {
				node->box_number = i;
				node++;
				creature->LOT.zone_count++;
			}

			zone++;
			flip++;
		}
	}
}

void InitialiseSlot(int16_t item_number, int32_t slot) {
	ITEM_INFO* item;
	CREATURE_INFO* creature;

	creature = &baddie_slots[slot];
	item = &items[item_number];
	item->data = creature;
	creature->item_num = item_number;
	creature->mood = BORED_MOOD;
	creature->joint_rotation[0] = 0;
	creature->joint_rotation[1] = 0;
	creature->joint_rotation[2] = 0;
	creature->joint_rotation[3] = 0;
	creature->alerted = false;
	creature->head_left = false;
	creature->head_right = false;
	creature->reached_goal = false;
	creature->hurt_by_lara = false;
	creature->patrol2 = false;
	creature->jump_ahead = false;
	creature->monkey_ahead = false;
	creature->LOT.can_jump = false;
	creature->LOT.can_monkey = false;
	creature->LOT.is_jumping = false;
	creature->LOT.is_monkeying = false;
	creature->maximum_turn = DEGREES_TO_ROTATION(1);
	creature->flags = 0;
	creature->enemy = NULL;
	creature->LOT.step = CLICK_SIZE;
	creature->LOT.drop = -HALF_BLOCK_SIZE;
	creature->LOT.block_mask = BLOCKED;
	creature->LOT.fly = 0;
	creature->LOT.zone = BASIC_ZONE;

	// T4P_DEBUG_DEFAULT_LOT_SLOT=<object> (log 849): that slot's items keep the
	// default zone data above, the case below skipped - to run a TokyoSU type,
	// whose real slot is an ANIMATING with no case here, on a stock creature's
	// slot that has one (Monkey King's CROCODILE 51: a swimmer's, and a land
	// crocodile on it hovers at Lara's head).
	const char *default_lot = T4P_GETENV("T4P_DEBUG_DEFAULT_LOT_SLOT");
	const int32_t lot_case =
		(default_lot && strtol(default_lot, NULL, 0) == item->object_number) ? -1 : item->object_number;

	switch (lot_case) {
		case ENEMY_JEEP:
		case VON_CROY:
		case BADDY_1:
		case BADDY_2:
			creature->LOT.step = BLOCK_SIZE;
			creature->LOT.drop = -BLOCK_SIZE;
			creature->LOT.can_jump = true;
			creature->LOT.can_monkey = true;
			creature->LOT.zone = HUMAN_ZONE;
			break;

		case GUIDE:
		case MUMMY:
		case SPHINX:
		case HORSEMAN:
		case SCORPION:
		case TROOPS:
		case KNIGHTS_TEMPLAR:
		case MUTANT:
		case WILD_BOAR:
		case DEMIGOD1:
		case DEMIGOD2:
		case DEMIGOD3:
		case DOG:
			creature->LOT.step = CLICK_SIZE;
			creature->LOT.drop = -HALF_BLOCK_SIZE;
			creature->LOT.zone = BASIC_ZONE;
			break;

		case SKELETON:
		case SETHA:
			creature->LOT.step = CLICK_SIZE;
			creature->LOT.drop = -HALF_BLOCK_SIZE;
			creature->LOT.can_jump = true;
			creature->LOT.zone = SKELLY_ZONE;
			break;

		case CROCODILE:
			creature->LOT.step = (BLOCK_SIZE * 20);
			creature->LOT.drop = -(BLOCK_SIZE * 20);
			creature->LOT.fly = QUARTER_CLICK_SIZE / 2;
			creature->LOT.zone = CROC_ZONE;
			break;

		case BAT:
			creature->LOT.step = (BLOCK_SIZE * 20);
			creature->LOT.drop = -(BLOCK_SIZE * 20);
			creature->LOT.fly = QUARTER_CLICK_SIZE / 4;
			creature->LOT.zone = FLYER_ZONE;
			break;

		case HARPY:
		case BIG_BEETLE:
		case HAMMERHEAD:
			creature->LOT.step = (BLOCK_SIZE * 20);
			creature->LOT.drop = -(BLOCK_SIZE * 20);
			creature->LOT.fly = QUARTER_CLICK_SIZE / 2;
			creature->LOT.zone = FLYER_ZONE;
			break;
	}

	ClearLOT(&creature->LOT);

	if (item_number != lara.item_number) {
		// Plugin_ObjectHelper wraps this call for the slots Plugin_TokyoSU
		// registers with it: the plugin's creatures sit on ANIMATING slots,
		// which the switch above has no case for, and get their zone data here.
		NGTokyoSUBeforeCreateZone(item, creature);
		CreateZone(item);
	}

	slots_used++;

	if (T4P_GETENV("T4P_DEBUG_BADDIE_SLOTS")) {
		fprintf(stderr, "BADDIESLOT: gc=%u GRANT slot %d to item=%d obj=%d (slots now %d/%d)\n",
		        (uint32_t)GlobalCounter, slot, (int32_t)item_number,
		        (int32_t)item->object_number, slots_used, MAXIMUM_BADDIES);
		fflush(stderr);
	}
}

int32_t EnableBaddieAI(int16_t item_number, int32_t Always) {
	ITEM_INFO* item;
	CREATURE_INFO* creature;
	int32_t x, y, z, slot, worstslot, dist, worstdist;

	item = &items[item_number];

	if (item->data)
		return 1;

	if (slots_used < MAXIMUM_BADDIES) {
		for (slot = 0; slot < MAXIMUM_BADDIES; slot++) {
			creature = &baddie_slots[slot];

			if (creature->item_num == NO_ITEM) {
				InitialiseSlot(item_number, slot);
				return 1;
			}
		}
	}

	if (Always)
		worstdist = 0;
	else {
		x = (item->pos.x_pos - camera.pos.x) >> 8;
		y = (item->pos.y_pos - camera.pos.y) >> 8;
		z = (item->pos.z_pos - camera.pos.z) >> 8;
		worstdist = SQUARE(x) + SQUARE(y) + SQUARE(z);
	}

	worstslot = -1;

	for (slot = 0; slot < MAXIMUM_BADDIES; slot++) {
		creature = &baddie_slots[slot];
		item = &items[creature->item_num];
		x = (item->pos.x_pos - camera.pos.x) >> 8;
		y = (item->pos.y_pos - camera.pos.y) >> 8;
		z = (item->pos.z_pos - camera.pos.z) >> 8;
		dist = SQUARE(x) + SQUARE(y) + SQUARE(z);

		if (dist > worstdist) {
			worstslot = slot;
			worstdist = dist;
		}
	}

	if (worstslot >= 0) {
		// T4P_DEBUG_BADDIE_SLOTS - the AI-slot pool is small (5 in a stock
		// exe) and eviction is SILENT: the loser is simply made invisible.
		// "That enemy disappeared" and "that enemy never appeared" are both
		// this, so print who won the slot and who paid for it.
		if (T4P_GETENV("T4P_DEBUG_BADDIE_SLOTS")) {
			ITEM_INFO* evicted = &items[baddie_slots[worstslot].item_num];
			fprintf(stderr, "BADDIESLOT: gc=%u EVICT item=%d obj=%d (dist %d) from slot %d for item=%d obj=%d (slots %d/%d, always=%d)\n",
			        (uint32_t)GlobalCounter, (int32_t)baddie_slots[worstslot].item_num,
			        (int32_t)evicted->object_number, worstdist, worstslot,
			        (int32_t)item_number, (int32_t)items[item_number].object_number,
			        slots_used, MAXIMUM_BADDIES, Always);
			fflush(stderr);
		}
		items[baddie_slots[worstslot].item_num].status = ITEM_INVISIBLE;
		DisableBaddieAI(baddie_slots[worstslot].item_num);
		InitialiseSlot(item_number, worstslot);
		return 1;
	}

	if (T4P_GETENV("T4P_DEBUG_BADDIE_SLOTS")) {
		static uint32_t last_refuse_gc = 0xffffffff;
		static int16_t last_refuse_item = -1;
		// One line per (item, run of frames): the refusal repeats every frame
		// for as long as the pool stays full, which is thousands of lines.
		if (last_refuse_gc + 1 != (uint32_t)GlobalCounter || last_refuse_item != item_number) {
			fprintf(stderr, "BADDIESLOT: gc=%u REFUSED item=%d obj=%d (dist %d from camera at (%d,%d,%d)) - all %d slots are held by creatures NEARER the camera:",
			        (uint32_t)GlobalCounter, (int32_t)item_number,
			        (int32_t)items[item_number].object_number, worstdist,
			        camera.pos.x, camera.pos.y, camera.pos.z, MAXIMUM_BADDIES);
			for (int32_t s = 0; s < MAXIMUM_BADDIES; s++) {
				ITEM_INFO* held = &items[baddie_slots[s].item_num];
				int32_t hx = (held->pos.x_pos - camera.pos.x) >> 8;
				int32_t hy = (held->pos.y_pos - camera.pos.y) >> 8;
				int32_t hz = (held->pos.z_pos - camera.pos.z) >> 8;
				fprintf(stderr, " [%d]=item %d obj %d dist %d",
				        s, (int32_t)baddie_slots[s].item_num, (int32_t)held->object_number,
				        SQUARE(hx) + SQUARE(hy) + SQUARE(hz));
			}
			fprintf(stderr, "\n");
			fflush(stderr);
		}
		last_refuse_gc = (uint32_t)GlobalCounter;
		last_refuse_item = item_number;
	}

	return 0;
}

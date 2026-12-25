// Portions of this file (FLEP's rolling ball, AdjustForcedFixedCamera) are transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../tomb4/pch.h"

#include "../specific/function_stubs.h"
#include "../specific/3dmath.h"
#include "../specific/output.h"
#include "../specific/input.h"

#include "gameflow.h"
#include "traps.h"
#include "moveblok.h"
#include "control.h"
#include "effect2.h"
#include "sound.h"
#include "tomb4fx.h"
#include "effects.h"
#include "items.h"
#include "draw.h"
#include "objects.h"
#include "sphere.h"
#include "lara_states.h"
#include "collide.h"
#include "delstuff.h"
#include "switch.h"
#include "deltapak.h"
#include "camera.h"
#include "lara.h"
#include "debris.h"
#include "objects/vehicles/jeep.h"
#include "trng/trng_assign_slot.h"
#include "trng/trng_elevator.h"

#include "../tomb4/mod_config.h"

#include "../tomb4/tomb4plus/t4plus_items.h"
#include "../specific/file.h"
#include "trng/trng.h"
#include "trng/trng_extra_state.h"   // NGAddLaraItemCollision
#include "trng/trng_script_parser.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_darts.h"
#include "trng/trng_add_effect.h"
#include "trng/trng_akyvmix.h"   // NGAkyVMix01UseDisabled (log 1302)

int16_t SPxzoffs[8] = { 0, 0, 0x200, 0, 0, 0, -0x200, 0 };
int16_t SPyoffs[8] = { -0x400, 0, -0x200, 0, 0, 0, -0x200, 0 };
int16_t SPDETyoffs[8] = { 0x400, 0x200, 0x200, 0x200, 0, 0x200, 0x200, 0x200 };

static uint8_t Flame3xzoffs[16][2] = {
	{ 9, 9 },
	{ 24, 9 },
	{ 40, 9 },
	{ 55, 9 },
	{ 9, 24 },
	{ 24, 24},
	{ 40, 24 },
	{ 55, 24 },
	{ 9, 40 },
	{ 24, 40 },
	{ 40, 40 },
	{ 55, 40 },
	{ 9, 55 },
	{ 24, 55 },
	{ 40, 55 },
	{ 55, 55 }
};

int16_t floor_fires[16 * 3] = {	//16 points on the burning floor that spawn fires!
	//xoff, zoff, size
	-96, 1216, 2,
	560, 736, 2,
	-432, -976, 2,
	-64, -128, 2,
	824, 64, 2,
	456, -352, 1,
	392, 352, 1,
	1096, 608, 1,
	-424, -416, 1,
	520, 1152, 1,
	-248, 516, 1,
	-808, 80, 1,
	-1192, -384, 0,
	-904, -864, 0,
	-136, -912, 0,
	184, 608, 0
};

int16_t deadly_floor_fires[4 * 2] = {	//4 points on the burning floor that kill Lara if she is too close at explode time
	//xoff, zoff
	-HALF_BLOCK_SIZE, -HALF_BLOCK_SIZE,
	0, 0,
	HALF_BLOCK_SIZE, HALF_BLOCK_SIZE,
	0, HALF_BLOCK_SIZE + CLICK_SIZE
};

static PHD_VECTOR FloorTrapDoorPos = { 0, 0, -655 };
static PHD_VECTOR CeilingTrapDoorPos = { 0, 1056, -480 };
static int16_t FloorTrapDoorBounds[12] = { -256, 256, 0, 0, -1024, -256, -1820, 1820, -5460, 5460, -1820, 1820 };
static int16_t CeilingTrapDoorBounds[12] = { -256, 256, 0, 900, -768, -256, -1820, 1820, -5460, 5460, -1820, 1820 };

int8_t LibraryTab[MAX_LIBRARY_TABS];

void FlameEmitterControl(int16_t item_number) {
	ITEM_INFO* item;
	uint32_t distance;
	int32_t x, z;

	item = &items[item_number];

	// T4P_DEBUG_FLAME_EMITTER="<item index>[,<item>...]" - "the fire is still
	// burning" is a TriggerActive question, and nothing else prints the answer:
	// an extinguished emitter stays in the active list (`item->active` is 1
	// either way), it merely returns here without drawing, so an item dump
	// cannot tell a lit emitter from a dead one. Prints the flags word, the
	// timer and the resolved verdict, sampled every 30th frame plus on every
	// change. Written for Mists of Avalon's "Croft Manor - Upstairs" fireplace
	// (item 172), which a bucket of water is supposed to put out.
	//
	// TriggerActive() DECREMENTS item->timer, so the verdict is taken ONCE here
	// and reused by the real test below - calling it a second time just to print
	// it would make the instrument age the timer twice as fast.
	const bool dbg_flame_active = TriggerActive(item);
	{
		static const char *dbg_flame = T4P_GETENV("T4P_DEBUG_FLAME_EMITTER");
		if (dbg_flame) {
			static int16_t dbg_last_flags[ITEM_COUNT];
			bool watched = false;
			for (const char *p = dbg_flame; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : nullptr) {
				if (atoi(p) == (int32_t)item_number) { watched = true; break; }
			}
			if (watched && (dbg_last_flags[item_number] != item->flags || (GlobalCounter % 30) == 0)) {
				dbg_last_flags[item_number] = item->flags;
				fprintf(stderr, "FLAME: gc=%u item=%d flags=%#x timer=%d ocb=%d active=%d TriggerActive=%d\n",
				        (uint32_t)GlobalCounter, (int32_t)item_number, (uint32_t)(uint16_t)item->flags,
				        (int32_t)item->timer, (int32_t)item->trigger_flags, (int32_t)item->active,
				        dbg_flame_active ? 1 : 0);
				fflush(stderr);
			}
		}
	}

	if (!dbg_flame_active) {
		if (item->trigger_flags >= 0 && item->trigger_flags < MAX_LIBRARY_TABS)
			LibraryTab[item->trigger_flags] = 0;

		return;
	}

	if (item->trigger_flags < 0) {
		if ((-item->trigger_flags & 7) == 2 || (-item->trigger_flags & 7) == 7) {
			SoundEffect(SFX_FLAME_EMITTER, &item->pos, 0);
			TriggerSuperJetFlame(item, -256 - (3072 * GlobalCounter & 0x1C00), GlobalCounter & 1);
			TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			               (GetRandomControl() & 3) + 20, (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);
		} else {
			if (item->item_flags[0]) {
				if (item->item_flags[1])
					item->item_flags[1] -= item->item_flags[1] >> 2;

				// The small flame between two jets comes back in 32 frames and stays (0x41420A
				// `cmp ax,100h / jge`). The decomp tested for 0 here: once the first jet had put
				// it out it never returned, and before that it pulsed (log 1057).
				if (item->item_flags[2] < 256)
					item->item_flags[2] += 8;

				item->item_flags[0]--;

				if (!item->item_flags[0])
					item->item_flags[3] = (GetRandomControl() & 0x3F) + 150;
			} else {
				item->item_flags[3]--;

				if (!item->item_flags[3]) {
					if (-item->trigger_flags >> 3)
						item->item_flags[0] = (GetRandomControl() & 0x1F) + 30 * (-item->trigger_flags >> 3);
					else
						item->item_flags[0] = (GetRandomControl() & 0x3F) + 60;
				}

				if (item->item_flags[2])
					item->item_flags[2] -= 8;

				if (item->item_flags[1] > -8192)
					item->item_flags[1] -= 512;
			}

			if (item->item_flags[2])
				AddFire(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 0, item->room_number, item->item_flags[2] & 0xFF);

			if (item->item_flags[1]) {
				SoundEffect(SFX_FLAME_EMITTER, &item->pos, 0);

				if (item->item_flags[1] > -8192)
					TriggerSuperJetFlame(item, item->item_flags[1], GlobalCounter & 1);
				else
					TriggerSuperJetFlame(item, -256 - (3072 * GlobalCounter & 0x1C00), GlobalCounter & 1);

				TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (-item->item_flags[1] >> 10) - (GetRandomControl() & 1) + 16, (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);
			} else
				TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 10 - (GetRandomControl() & 1), (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);
		}

		SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, 0);
	} else {
		if (item->trigger_flags >= 0 && item->trigger_flags < MAX_LIBRARY_TABS)
			LibraryTab[item->trigger_flags] = 1;
		AddFire(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 2, item->room_number, 0);
		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, NGFlepExePatches()->flame_emitter_light - (GetRandomControl() & 1),   // 16 (0x414480, log 745)
		               (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);
		SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SFX_DEFAULT);

		if (!lara.burn && ItemNearLara(&item->pos, 600)) {
			x = lara_item->pos.x_pos - item->pos.x_pos;
			z = lara_item->pos.z_pos - item->pos.z_pos;
			distance = SQUARE(x) + SQUARE(z);

			if (distance < 0x40000)
				LaraBurn();
		}
	}
}

int32_t OnTwoBlockPlatform(ITEM_INFO* item, int32_t x, int32_t z) {
	int32_t tx, tz;

	if (!item->mesh_bits)
		return 0;

	x >>= 10;
	z >>= 10;
	tx = item->pos.x_pos >> WALL_SHIFT;
	tz = item->pos.z_pos >> WALL_SHIFT;

	if (!item->pos.y_rot && (x == tx || x == tx - 1) && (z == tz || z == tz + 1))
		return 1;

	if (item->pos.y_rot == -0x8000 && (x == tx || x == tx + 1) && (z == tz || z == tz - 1))
		return 1;

	if (item->pos.y_rot == 0x4000 && (z == tz || z == tz - 1) && (x == tx || x == tx + 1))
		return 1;

	if (item->pos.y_rot == -0x4000 && (z == tz || z == tz - 1) && (x == tx || x == tx - 1))
		return 1;

	return 0;
}

// A TRNG elevator cage is a CABIN, and its roof is a floor too (log 583):
// Mists of Avalon's X Marks the Spot has Lara hop onto the top of the
// descending cage and ride it up to a passage four clicks above the roof's
// highest point. TRNG replaces slot 150's floor and ceiling in a level with
// lifts by the stock rules applied to ONE plane per cage: the cabin floor, or
// the roof while Lara's feet are more than 0x400 above the cage's origin -
// chosen once a frame by the cage's control, for every probe (log 1155;
// NGElevatorCageSurfaceGap). Any other item gets a gap of 0, the stock rule.
void TwoBlockPlatformFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	if (OnTwoBlockPlatform(item, x, z)) {
		const int32_t surface = item->pos.y_pos - NGElevatorCageSurfaceGap((int16_t)(item - items));
		if (y <= surface + 32 && surface < *height) {
			*height = surface;
			OnObject = 1;
			height_type = 0;
		}
	}
}

void TwoBlockPlatformCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	if (OnTwoBlockPlatform(item, x, z)) {
		const int32_t surface = item->pos.y_pos - NGElevatorCageSurfaceGap((int16_t)(item - items));
		if (y > surface + (QUARTER_CLICK_SIZE / 2) && surface > *height)
			*height = surface + CLICK_SIZE;
	}
}

void ControlTwoBlockPlatform(int16_t item_number) {
	ITEM_INFO* item;
	int32_t height;
	int16_t room_number;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->trigger_flags) {
		// A pushable standing on this platform has to ride it up. The platform
		// is a lift, not a wall: Mists of Avalon's crypt (MoA05-basement room 0)
		// puts a 4-click relief block on each of two platforms whose OCB is 26 -
		// speed 10, distance ONE CLICK - over sectors whose floor is exactly one
		// click below the two niches either side, and whose ceiling is exactly
		// one block above the block's top once lifted. Without the carry the
		// platform rises through the block and the relief never closes.
		//
		// Same rule as the raising block's carry (log 489): the pushable must be
		// on the platform's OWN sector, plain equality on x and z - never the
		// platform's wider 2x2 floor footprint (`OnTwoBlockPlatform`), which
		// overlaps its neighbour's and would let two platforms lift one block
		// twice in a frame.
		//
		// The candidate is taken BEFORE the platform moves: the test wants the
		// pushable's base at or above the platform's top, and that only holds
		// while the two are still level.
		const bool platform_will_move =
		        item->pos.y_pos > item->item_flags[0] - (int32_t(item->trigger_flags & 0xFFFFFFF0) << 4);
		// Only look while it is actually travelling: a platform that has reached
		// its stop stays active and would otherwise sweep the item list forever.
		ITEM_INFO* pushable_item =
		        (platform_will_move && get_game_mod_global_info()->trng_advanced_block_raising_behaviour)
		        ? GetPushableForRaisingBlock(item, BLOCK_SIZE)
		        : nullptr;
		int32_t platform_y_before = item->pos.y_pos;

		if (platform_will_move)
			item->pos.y_pos -= item->trigger_flags & 0xF;

		if (pushable_item) {
			int32_t height_different = item->pos.y_pos - platform_y_before;

			if (height_different) {
				if (T4P_GETENV("T4P_DEBUG_TWOBLOCK_PLATFORM")) {
					fprintf(stderr, "TWOBLOCKPLAT: platform %d (%d,%d,%d) moved %d, carrying pushable at (%d,%d,%d)\n",
					        (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
					        height_different,
					        pushable_item->pos.x_pos, pushable_item->pos.y_pos, pushable_item->pos.z_pos);
					fflush(stderr);
				}

				pushable_item->pos.y_pos += height_different;
				NGRehomeCarriedPushable(pushable_item);
			}
		}

		room_number = item->room_number;
		item->floor = GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
		                        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (room_number != item->room_number)
			ItemNewRoom(item_number, room_number);
	} else {
		OnObject = 0;
		height = lara_item->pos.y_pos + 1;
		TwoBlockPlatformFloor(item, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, &height);

		if (!OnObject || lara_item->anim_number == 89)
			item->item_flags[1] = -1;
		else
			item->item_flags[1] = 1;

		// FLEP "Objects Customizer - Inverse 2-Block Plat. (OCB 0)" (log 916)
		// turns the movement round: the platform rises half a click under
		// Lara and sinks back to where it was placed when she leaves. This is
		// the patch AS MEANT, mirrored exactly (128 up, back to the start).
		// As FLEP writes it, it cannot be played: two of its five writes land
		// on the wrong bytes and the first frame Lara is not on the platform
		// jumps into the slicer-dicer's code (a privileged instruction three
		// bytes on). And had those two landed, its `jl` / `jg` for the stock
		// `jge` / `jle` would carry the platform one step past either end.
		int32_t dir = NGFlepExePatches()->twoblock_ocb0_inverse ? -1 : 1;
		if (const char* dbg = T4P_GETENV("T4P_DEBUG_TWOBLOCK_OCB0_INVERSE"))
			dir = atoi(dbg) ? -1 : 1;
		const int32_t y_before = item->pos.y_pos;
		const int32_t travelled = dir * (item->pos.y_pos - item->item_flags[0]);

		if (item->item_flags[1] > 0) {
			if (travelled >= 128)
				item->item_flags[1] = -1;
			else {
				SoundEffect(SFX_RUMBLE_NEXTDOOR, &item->pos, SFX_DEFAULT);
				item->pos.y_pos += 4 * dir;
			}
		} else if (item->item_flags[1] < 0) {
			if (travelled <= 0)
				item->item_flags[1] = 1;
			else {
				SoundEffect(SFX_RUMBLE_NEXTDOOR, &item->pos, SFX_DEFAULT);
				item->pos.y_pos -= 4 * dir;
			}
		}

		if (item->pos.y_pos != y_before && T4P_GETENV("T4P_DEBUG_TWOBLOCK_PLATFORM")) {
			fprintf(stderr, "TWOBLOCKPLAT: gc=%d OCB 0 platform %d inverse=%d lara_on=%d y %d -> %d (placed at %d), lara y %d\n",
			        (int32_t)GlobalCounter, (int32_t)item_number, (int32_t)(dir < 0), (int32_t)(OnObject != 0),
			        y_before, item->pos.y_pos, (int32_t)item->item_flags[0], lara_item->pos.y_pos);
			fflush(stderr);
		}
	}
}

void ControlJobySpike(int16_t item_number) {
	ITEM_INFO* item;
	int16_t* frm[2];
	int32_t rate, y, h;

	item = &items[item_number];

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return;
	}

	if (TriggerActive(item)) {
		SoundEffect(SFX_METAL_SCRAPE_LOOP, &item->pos, SFX_DEFAULT);
		GetFrames(lara_item, frm, &rate);
		y = lara_item->pos.y_pos + frm[0][2];
		h = item->pos.y_pos + (3328 * item->item_flags[1] >> 12);

		if (lara_item->hit_points > 0 && h > y && abs(item->pos.x_pos - lara_item->pos.x_pos) < HALF_BLOCK_SIZE && abs(item->pos.z_pos - lara_item->pos.z_pos) < HALF_BLOCK_SIZE) {
			DoBloodSplat(lara_item->pos.x_pos + (GetRandomControl() & 0x7F) - 64, GetRandomControl() % (h - y) + y, lara_item->pos.z_pos + (GetRandomControl() & 0x7F) - 64, (GetRandomControl() & 3) + 2, (int16_t)(2 * GetRandomControl()), item->room_number);
			lara_item->hit_points -= NGFlepExePatches()->joby_spike_damage;   // 8; AoD Redux 12 (0x41572C, log 785)
		}

		if (!item->item_flags[2]) {
			if (item->item_flags[0] < 4096)
				item->item_flags[0] += (item->item_flags[0] >> 6) + 2;
		} else if (item->item_flags[0] > -4096)
			item->item_flags[0] += (item->item_flags[0] >> 6) - 2;

		if (item->item_flags[1] < item->item_flags[3])
			item->item_flags[1] += 3;

		item->pos.y_rot += item->item_flags[0];
	}
}

void DrawScaledSpike(ITEM_INFO* item) {
	PHD_VECTOR scale;
	ROOM_INFO* r;
	int16_t** meshpp;
	int16_t* frm[2];
	int32_t rate, clip, lp;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return;
	}

	if (item->object_number != TEETH_SPIKES || item->item_flags[1]) {
		if ((item->object_number == RAISING_BLOCK1 || item->object_number == RAISING_BLOCK2) && item->trigger_flags && !item->item_flags[0]) {
			for (lp = 1; lp < MAX_LIBRARY_TABS; lp++) {
				if (!LibraryTab[lp])
					break;
			}

			if (lp == 8) {
				item->item_flags[0] = 1;
				item->touch_bits = 0;
				AddActiveItem(int16_t(item - items));
				item->flags |= IFL_CODEBITS;
				item->status = ITEM_ACTIVE;
			}
		}

		r = &room[item->room_number];
		phd_left = r->left;
		phd_right = r->right;
		phd_top = r->top;
		phd_bottom = r->bottom;
		GetFrames(item, frm, &rate);
		phd_PushMatrix();
		phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
		phd_RotX(item->pos.x_rot);
		phd_RotZ(item->pos.z_rot);
		phd_RotY(item->pos.y_rot);
		clip = S_GetObjectBounds(frm[0]);

		if (clip) {
			NGFlepVSSubject(item->object_number, 0);   // FLEP's vertex shader subject, 0x4158BA (log 898)
			meshpp = &meshes[objects[item->object_number].mesh_index];

			if (item->object_number == EXPANDING_PLATFORM) {
				scale.x = 0x4000;
				scale.y = 0x4000;
				scale.z = item->item_flags[1] << 2;
			} else {
				scale.y = item->item_flags[1] << 2;

				if (item->object_number != JOBY_SPIKES) {
					scale.x = 0x4000;
					scale.z = 0x4000;
				} else {
					scale.x = 12288;
					scale.z = 12288;
				}
			}

			ScaleCurrentMatrix(&scale);
			CalculateObjectLighting(item, frm[0]);
			phd_PutPolygons(*meshpp, clip);
		}

		phd_left = 0;
		phd_right = phd_winwidth;
		phd_top = 0;
		phd_bottom = phd_winheight;
		phd_PopMatrix();
	}
}

void ControlSlicerDicer(int16_t item_number) {
	ITEM_INFO* item;
	int32_t distance;
	int16_t room_number;

	item = &items[item_number];
	SoundEffect(SFX_METAL_SCRAPE_LOOP, &item->pos, SFX_DEFAULT);
	SoundEffect(SFX_METAL_SCRAPE_LOOP1, &item->pos, SFX_DEFAULT);
	distance = ((BLOCK_SIZE * 4) + HALF_BLOCK_SIZE) * phd_cos(item->trigger_flags) >> W2V_SHIFT;
	item->pos.x_pos = CLICK_SIZE * item->item_flags[0] + (phd_sin(item->pos.y_rot) * distance >> W2V_SHIFT);
	item->pos.y_pos = CLICK_SIZE * item->item_flags[1] - (((BLOCK_SIZE * 4) + HALF_BLOCK_SIZE) * phd_sin(item->trigger_flags) >> W2V_SHIFT);
	item->pos.z_pos = CLICK_SIZE * item->item_flags[2] + (phd_cos(item->pos.y_rot) * distance >> W2V_SHIFT);
	item->trigger_flags += 0xaa;
	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (item->room_number != room_number)
		ItemNewRoom(item_number, room_number);

	AnimateItem(item);
}

void ControlSprinkler(int16_t item_number) {
	ITEM_INFO* item;
	DRIP_STRUCT* drip;
	SPARKS* sptr;
	SMOKE_SPARKS* smokeptr;
	int32_t vel, size;

	item = &items[item_number];
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();

	if (item->item_flags[0] < 1200) {
		// A FLEP patch NOPs the count (0x417EBE): the sprinkler then sprays forever.
		// One that AkyVMix01's flipeffect 564 steers comes to its end all the same (log 1306).
		if (!flep->sprinkler_runs_forever || NGAkyVMix01SprinklerSteered(item_number))
			item->item_flags[0]++;

		if (!(wibble & 0xF) && (item->item_flags[0] <= 600 || GetRandomControl() % (item->item_flags[0] - 600) < 100)) {
			drip = &Drips[GetFreeDrip()];
			drip->x = (GetRandomControl() & 0x1F) + item->pos.x_pos - 16;
			drip->y = (GetRandomControl() & 0x1F) + item->pos.y_pos - 944;
			drip->z = (GetRandomControl() & 0x1F) + item->pos.z_pos - 16;
			drip->On = 1;
			drip->R = 112;
			drip->G = (GetRandomControl() & 0x1F) + 128;
			drip->B = (GetRandomControl() & 0x1F) + 128;
			drip->Yvel = (GetRandomControl() & 0xF) + 16;
			drip->Gravity = (GetRandomControl() & 0x1F) + 32;
			drip->Life = (GetRandomControl() & 0x1F) + 16;
			drip->RoomNumber = item->room_number;
		}
	}

	if (item->item_flags[0] <= 600) {
		SoundEffect(SFX_SANDHAM_IN_THE_HOUSE, &item->pos, SFX_DEFAULT);

		// Count, colour, rise, friction and gravity are FLEP parameters (stock 3,
		// 112/128+/128+, -32, 4, 64). The colour adds are byte adds in the exe.
		for (int32_t i = 0; i < flep->sprinkler_sparks; i++) {
			sptr = &spark[GetFreeSpark()];
			sptr->On = 1;
			sptr->sR = flep->sprinkler_spark_r;
			sptr->sG = (uint8_t)((GetRandomControl() & 0x1F) + flep->sprinkler_spark_g_base);
			sptr->sB = (uint8_t)((GetRandomControl() & 0x1F) + flep->sprinkler_spark_b_base);
			sptr->dR = sptr->sR >> 1;
			sptr->dG = sptr->sG >> 1;
			sptr->dB = sptr->sB >> 1;
			sptr->ColFadeSpeed = 4;
			sptr->FadeToBlack = 8;
			sptr->Life = 20;
			sptr->sLife = 20;
			sptr->TransType = 2;
			vel = ((GlobalCounter & 3) << 10) + (GetRandomControl() & 0x3FF);
			sptr->Xvel = -rcossin_tbl[vel << 1] >> 2;
			sptr->Xvel = (sptr->Xvel * (GetRandomControl() & 0xFF)) >> 8;
			sptr->Yvel = flep->sprinkler_spark_yvel - (GetRandomControl() & 0x1F);
			sptr->Zvel = rcossin_tbl[(vel << 1) + 1] >> 2;
			sptr->Zvel = (sptr->Zvel * (GetRandomControl() & 0xFF)) >> 8;
			sptr->x = item->pos.x_pos + (sptr->Xvel >> 3);
			sptr->y = (sptr->Yvel >> 5) + item->pos.y_pos - 928;
			sptr->z = item->pos.z_pos + (sptr->Zvel >> 3);
			sptr->Friction = flep->sprinkler_spark_friction;
			sptr->Flags = GetRandomControl() & SF_NOKILL;
			sptr->Gravity = (GetRandomControl() & 0x3F) + flep->sprinkler_spark_gravity;
			sptr->MaxYvel = 0;
		}

		for (int32_t i = 0; i < 1; i++) {
			smokeptr = &smoke_spark[GetFreeSmokeSpark()];
			smokeptr->On = 1;
			smokeptr->sShade = 0;
			smokeptr->dShade = (GetRandomControl() & 0x1F) + 32;
			smokeptr->ColFadeSpeed = 4;
			smokeptr->FadeToBlack = 8 - (GetRandomControl() & 3);
			smokeptr->TransType = 2;
			smokeptr->Life = (GetRandomControl() & 3) + 24;
			smokeptr->sLife = smokeptr->Life;
			smokeptr->x = (GetRandomControl() & 0x1F) + item->pos.x_pos - (QUARTER_CLICK_SIZE / 4);
			smokeptr->y = (GetRandomControl() & 0x1F) + item->pos.y_pos - 944;
			smokeptr->z = (GetRandomControl() & 0x1F) + item->pos.z_pos - (QUARTER_CLICK_SIZE / 4);
			smokeptr->Xvel = 2 * (GetRandomControl() & 0x1FF) - HALF_BLOCK_SIZE;

			if (i)
				smokeptr->Yvel = (GetRandomControl() & 0x1F) - 16;
			else
				smokeptr->Yvel = 2 * (GetRandomControl() & 0x1FF) + HALF_BLOCK_SIZE;

			smokeptr->Zvel = 2 * (GetRandomControl() & 0x1FF) - HALF_BLOCK_SIZE;
			smokeptr->Friction = 3;
			smokeptr->Flags = 16;
			smokeptr->RotAng = GetRandomControl() & 0xFFF;

			if (GetRandomControl() & 1)
				smokeptr->RotAdd = -64 - (GetRandomControl() & 0x3F);
			else
				smokeptr->RotAdd = (GetRandomControl() & 0x3F) + 64;

			smokeptr->MaxYvel = 0;
			smokeptr->Gravity = -4 - (GetRandomControl() & 3);
			size = (GetRandomControl() & 0xF) + 16;

			if (!i)
				size <<= 2;

			smokeptr->dSize = (uint8_t)size;
			smokeptr->sSize = smokeptr->dSize >> 3;
			smokeptr->Size = smokeptr->dSize >> 3;
		}
	}
}

void ControlMineHelicopter(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* sentry;
	SPHERE* sphere;
	int32_t nSpheres;
	int16_t sentries, fade;

	item = &items[item_number];
	nSpheres = GetSpheres(item, Slist, 1);

	if (item->item_flags[0] < 150) {
		item->item_flags[0]++;
		fade = item->item_flags[0] * 4;

		if (fade > 255)
			fade = 0;

		for (int32_t i = 0; i < nSpheres; i++) {
			sphere = &Slist[i];

			if (!i || i > 5)
				AddFire(sphere->x, sphere->y, sphere->z, 2, item->room_number, fade);
		}

		SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SFX_DEFAULT);
	} else {
		SoundEffect(SFX_EXPLOSION1, &item->pos, SFX_DEFAULT);
		SoundEffect(SFX_EXPLOSION2, &item->pos, SFX_DEFAULT);
		SoundEffect(SFX_EXPLOSION1, &item->pos, 0x1800000 | SFX_SETPITCH);

		for (int32_t i = 0; i < nSpheres; i++) {
			sphere = &Slist[i];

			if (i >= 7 && i != 9) {
				// (the decomp gave y for z - log 1054)
				TriggerExplosionSparks(sphere->x, sphere->y, sphere->z, 3, -2, 0, -item->room_number);
				TriggerExplosionSparks(sphere->x, sphere->y, sphere->z, 3, -1, 0, -item->room_number);
				TriggerShockwave((PHD_VECTOR*)&sphere->x, 0x1300030, (GetRandomControl() & 0x1F) + 112, 0x20806000, 0x800);
			}
		}

		for (int32_t i = 0; i < nSpheres; i++)
			ExplodeItemNode(item, i, 0, -128);

		FlashFadeR = 255;
		FlashFadeG = 192;
		FlashFadeB = 64;
		FlashFader = 32;

		for (sentries = room[item->room_number].item_number; sentries != NO_ITEM; sentries = sentry->next_item) {
			sentry = &items[sentries];

			if (sentry->object_number == SENTRY_GUN)
				sentry->mesh_bits &= ~0x40;
		}

		KillItem(item_number);
	}
}

void MineCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	// Tomb4Plus
	if (lara.water_status == LW_FLYCHEAT) {
		return;
	}

	ITEM_INFO* item;
	ITEM_INFO* mines;

	item = &items[item_number];

	if (item->trigger_flags || item->item_flags[3])
		return;

	if (l->anim_number == LARA_ANIM_MINEDETECT && l->frame_number >= anims[LARA_ANIM_MINEDETECT].frame_base + 57) {
		for (int32_t i = 0; i < level_items; i++) {
			mines = &items[i];

			if (mines->object_number != MINE || mines->status == ITEM_INVISIBLE || mines->trigger_flags)
				continue;

			TriggerExplosionSparks(mines->pos.x_pos, mines->pos.y_pos, mines->pos.z_pos, 3, -2, 0, mines->room_number);

			for (int32_t j = 0; j < 2; j++)
				TriggerExplosionSparks(mines->pos.x_pos, mines->pos.y_pos, mines->pos.z_pos, 3, -1, 0, mines->room_number);

			mines->mesh_bits = 1;
			ExplodeItemNode(mines, 0, 0, -32);
			KillItem(i);

			if (!(GetRandomControl() & 3))
				SoundEffect(SFX_MINE_EXP_OVERLAY, &mines->pos, SFX_DEFAULT);

			mines->status = ITEM_INVISIBLE;
		}
	} else if (TestBoundsCollide(item, l, 512)) {
		TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -2, 0, item->room_number);

		for (int32_t i = 0; i < 2; i++)
			TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -1, 0, item->room_number);

		item->mesh_bits = 1;
		ExplodeItemNode(item, 0, 0, 128);
		KillItem(item_number);
		l->anim_number = LARA_ANIM_MINEDEATH;
		l->frame_number = anims[LARA_ANIM_MINEDEATH].frame_base;
		l->current_anim_state = AS_DEATH;
		l->speed = 0;
		SoundEffect(SFX_MINE_EXP_OVERLAY, &item->pos, SFX_DEFAULT);
	}
}

void FallingSquishyBlockCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	// Tomb4Plus
	if (lara.water_status == LW_FLYCHEAT) {
		return;
	}

	ITEM_INFO * item;

	item = &items[item_number];

	if (TestBoundsCollide(item, l, coll->radius) && TestCollision(item, l)) {
		if (item->frame_number - anims[item->anim_number].frame_base <= 8) {
			item->frame_number += 2;
			l->hit_points = 0;
			l->current_anim_state = AS_DEATH;
			l->goal_anim_state = AS_DEATH;
			l->anim_number = LARA_ANIM_FBLOCK_DEATH;
			l->frame_number = anims[LARA_ANIM_FBLOCK_DEATH].frame_base + 50;
			l->fallspeed = 0;
			l->speed = 0;

			for (int32_t i = 0; i < 12; i++)
				TriggerBlood(l->pos.x_pos, l->pos.y_pos - 128, l->pos.z_pos, GetRandomControl() << 1, 3);
		} else if (l->hit_points > 0)
			ItemPushLara(item, l, coll, 0, 1);
	}
}

void ControlFallingSquishyBlock(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		// FLEP "Objects Customizer - Squishy Block 2 Inc. Timer" / "No
		// Tremble" (log 919): the wait is a parameter, the shaking while the
		// block waits can be off. trng_flep_patches.h has why the port does not
		// run the two as the exe has them.
		const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
		const int16_t wait_frames = flep->squishy2_timer_patched ? flep->squishy2_wait_frames : 60;

		if (item->item_flags[0] < wait_frames) {
			SoundEffect(SFX_EARTHQUAKE_LOOP, &item->pos, SFX_DEFAULT);
			if (!flep->squishy2_no_tremble)
				camera.bounce = (item->item_flags[0] - 92) >> 1;
			item->item_flags[0]++;
		} else {
			if (item->frame_number - anims[item->anim_number].frame_base == 8)
				camera.bounce = -96;

			AnimateItem(item);
		}

		// T4P_DEBUG_SQUISHY2=1: one line per frame of a triggered block.
		if (T4P_GETENV("T4P_DEBUG_SQUISHY2")) {
			fprintf(stderr, "SQUISHY2: gc=%u item=%d waited=%d of %d frame=%d camera.bounce=%d\n", (uint32_t)GlobalCounter,
			        (int32_t)item_number, (int32_t)item->item_flags[0], (int32_t)wait_frames,
			        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)camera.bounce);
			fflush(stderr);
		}
	}
}

void ControlLRSquishyBlock(int16_t item_number) {
	ITEM_INFO* item;
	uint16_t ang;
	int16_t frame;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	frame = item->frame_number - anims[item->anim_number].frame_base;

	if (item->touch_bits) {
		ang = (uint16_t)phd_atan(item->pos.z_pos - lara_item->pos.z_pos, item->pos.x_pos - lara_item->pos.x_pos) - item->pos.y_rot;

		if (!frame && ang > 0xA000 && ang < 0xE000) {
			item->item_flags[0] = 9;
			lara_item->hit_points = 0;
			lara_item->pos.y_rot = item->pos.y_rot - 0x4000;
		} else if (frame == 33 && ang > 0x2000 && ang < 0x6000) {
			item->item_flags[0] = 42;
			lara_item->hit_points = 0;
			lara_item->pos.y_rot = item->pos.y_rot + 0x4000;
		}
	}

	if (!item->item_flags[0] || frame != item->item_flags[0])
		AnimateItem(item);
}

void ControlSethBlade(int16_t item_number) {
	ITEM_INFO* item;
	int16_t frame;

	item = &items[item_number];
	*(int32_t*)&item->item_flags[0] = 0;

	if (!TriggerActive(item))
		return;

	if (item->current_anim_state == 2) {
		if (item->item_flags[2] > 1)
			item->item_flags[2]--;
		else if (item->item_flags[2] == 1) {
			item->goal_anim_state = 1;
			item->item_flags[2] = 0;
		} else if (!item->item_flags[2] && item->trigger_flags > 0)
			item->item_flags[2] = item->trigger_flags;
	} else {
		frame = item->frame_number - anims[item->anim_number].frame_base;

		if (frame && frame <= 6)
			*(int32_t*)&item->item_flags[0] = -1;
		else if (frame >= 7 && frame <= 15)
			*(int32_t*)&item->item_flags[0] = 448;
		else
			*(int32_t*)&item->item_flags[0] = 0;

		// Enemy= damages of the blades and the other traps here: log 1033. (TRNG's
		// first for SETH_BLADE is no damage - its operand is the mask above.)
		item->item_flags[3] = get_game_mod_enemy_damage(SETH_BLADE, 2, 1000);
	}

	AnimateItem(item);
}

void ControlPlinthBlade(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		if (item->frame_number == anims[item->anim_number].frame_end)
			item->item_flags[3] = get_game_mod_enemy_damage(PLINTH_BLADE, 1, 0);
		else
			item->item_flags[3] = get_game_mod_enemy_damage(PLINTH_BLADE, 2, 200);

		AnimateItem(item);
	} else
		item->frame_number = anims[item->anim_number].frame_base;
}

void ControlMovingBlade(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		item->item_flags[3] = get_game_mod_enemy_damage(MOVING_BLADE, 1, 50);
		AnimateItem(item);
	} else
		item->frame_number = anims[item->anim_number].frame_base;
}

void ControlCatwalkBlade(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		if (item->frame_number == anims[item->anim_number].frame_end || item->frame_number - anims[item->anim_number].frame_base < 38)
			item->item_flags[3] = get_game_mod_enemy_damage(CATWALK_BLADE, 2, 0);
		else
			item->item_flags[3] = get_game_mod_enemy_damage(CATWALK_BLADE, 1, 100);

		AnimateItem(item);
	} else
		item->frame_number = anims[item->anim_number].frame_base;
}

void ControlBirdBlade(int16_t item_number) {
	ITEM_INFO* item;
	int16_t frame;

	item = &items[item_number];
	item->item_flags[3] = get_game_mod_enemy_damage(BIRD_BLADE, 1, 100);

	if (TriggerActive(item)) {
		frame = item->frame_number - anims[item->anim_number].frame_base;

		if (frame <= 14 || frame >= 31)
			*(int32_t*)&item->item_flags[0] = 0;
		else
			*(int32_t*)&item->item_flags[0] = 6;

		AnimateItem(item);
	} else {
		item->frame_number = anims[item->anim_number].frame_base;
		*(int32_t*)&item->item_flags[0] = 0;
	}
}

void Control4xFloorRoofBlade(int16_t item_number) {
	ITEM_INFO* item;
	int16_t frame;

	item = &items[item_number];

	if (TriggerActive(item)) {
		frame = item->frame_number - anims[item->anim_number].frame_base;

		if (frame <= 5 || frame >= 58 || frame >= 8 && frame <= 54)
			*(int32_t*)&item->item_flags[0] = 0;
		else {
			// One routine for both slots: either's record sets the damage of both.
			if (frame > 7)
				item->item_flags[3] = get_game_mod_enemy_damage(ROOF_4BLADE, 2, get_game_mod_enemy_damage(FLOOR_4BLADE, 2, 200));
			else
				item->item_flags[3] = get_game_mod_enemy_damage(ROOF_4BLADE, 1, get_game_mod_enemy_damage(FLOOR_4BLADE, 1, 20));

			*(int32_t*)&item->item_flags[0] = 30;
		}

		AnimateItem(item);
	} else {
		item->frame_number = anims[item->anim_number].frame_base;
		*(int32_t*)&item->item_flags[0] = 0;
	}
}

void ControlSpikeball(int16_t item_number) {
	ITEM_INFO* item;
	int16_t frame;

	item = &items[item_number];
	frame = item->frame_number - anims[item->anim_number].frame_base;

	if (TriggerActive(item)) {
		if ((frame <= 14 || frame >= 24) && (frame < 138 || frame > 140)) {
			if (frame < 141)
				*(int32_t*)&item->item_flags[0] = 0;
			else {
				item->item_flags[3] = get_game_mod_enemy_damage(SPIKEBALL, 2, 50);
				*(int32_t*)&item->item_flags[0] = 0x7FF800;
			}
		} else {
			item->item_flags[3] = get_game_mod_enemy_damage(SPIKEBALL, 1, 150);
			*(int32_t*)&item->item_flags[0] = 0x7FF800;
		}

		AnimateItem(item);
	} else {
		item->frame_number = anims[item->anim_number].frame_base;
		*(int32_t*)&item->item_flags[0] = 0;
	}
}

void ControlHammer(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	int32_t hammered;		//hammer touched a pushable (Senet lose path)
	int16_t frame, target_item;

	item = &items[item_number];
	frame = item->frame_number - anims[item->anim_number].frame_base;
	item->item_flags[3] = get_game_mod_enemy_damage(HAMMER, 1, 150);

	if (!TriggerActive(item)) {
		*(int32_t*)&item->item_flags[0] = 0;
		return;
	}

	hammered = 0;

	if (!item->trigger_flags) {
		if (frame < 52)
			*(int32_t*)&item->item_flags[0] = 0xE0;
		else
			*(int32_t*)&item->item_flags[0] = 0;
	} else if (item->current_anim_state == 1 && item->goal_anim_state == 1) {
		if (item->item_flags[2]) {
			if (item->trigger_flags == 3) {
				item->flags &= ~IFL_CODEBITS;
				item->item_flags[2] = 0;
			} else if (item->trigger_flags == 4)
				item->item_flags[2]--;
			else
				item->item_flags[2] = 0;
		} else {
			item->anim_number = objects[HAMMER].anim_index + 1;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = 2;
			item->goal_anim_state = 2;
			item->item_flags[2] = 60;
		}
	} else {
		item->goal_anim_state = 1;

		if (frame < 52)
			*(int32_t*)&item->item_flags[0] = 0x7E0;
		else
			*(int32_t*)&item->item_flags[0] = 0;

		if (frame == 8) {
			if (item->trigger_flags == 2) {
				for (target_item = room[item->room_number].item_number; target_item != NO_ITEM; target_item = item2->next_item) {
					item2 = &items[target_item];

					if (item2->object_number == OBELISK &&
					        item2->pos.y_rot == -0x4000 &&
					        items[item2->item_flags[0]].pos.y_rot == 0x4000 &&
					        !items[item2->item_flags[1]].pos.y_rot) {
						item2->flags |= IFL_CODEBITS;
						items[item2->item_flags[0]].flags |= IFL_CODEBITS;
						items[item2->item_flags[1]].flags |= IFL_CODEBITS;
						break;
					}
				}

				SoundEffect(SFX_DOOR_GEN_THUD, &item->pos, SFX_DEFAULT);
				SoundEffect(SFX_EXPLOSION2, &item->pos, SFX_DEFAULT);
			} else {
				for (target_item = room[item->room_number].item_number; target_item != NO_ITEM; target_item = item2->next_item) {
					item2 = &items[target_item];

					if (item2->object_number >= PUSHABLE_OBJECT1 && item2->object_number <= PUSHABLE_OBJECT4 &&
					        item2->pos.x_pos == item->pos.x_pos && item2->pos.z_pos == item->pos.z_pos) {
						ExplodeItemNode(item2, 0, 0, 128);
						KillItem(target_item);
						hammered = 1;
					}
				}

				if (hammered) {
					for (target_item = room[item->room_number].item_number; target_item != NO_ITEM; target_item = item2->next_item) {
						item2 = &items[target_item];

						if (item2->object_number == PUZZLE_ITEM4_COMBO1 ||
						        item2->object_number == PUZZLE_ITEM4_COMBO2 ||
						        item2->object_number == PUZZLE_ITEM5) {
							if (item2->pos.x_pos == item->pos.x_pos && item2->pos.z_pos == item->pos.z_pos)
								item2->status = ITEM_INACTIVE;
						}
					}
				}
			}
		} else if (frame > 52 && item->trigger_flags == 2)
			item->flags &= ~IFL_CODEBITS;
	}

	AnimateItem(item);
}

void ControlStargate(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->item_flags[3] = get_game_mod_enemy_damage(STARGATE, 1, 50);

	if (TriggerActive(item)) {
		SoundEffect(SFX_STARGATE_SWIRL, &item->pos, SFX_DEFAULT);
		*(int32_t*)&item->item_flags[0] = 0x36DB600;
		AnimateItem(item);
	} else
		*(int32_t*)&item->item_flags[0] = 0;
}

void ControlPlough(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	// Stock 50; Enemy= can override (defaults seeded in mod_config.cpp).
	item->item_flags[3] = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, PLOUGH)->damage_1;

	if (TriggerActive(item)) {
		*(int32_t*)&item->item_flags[0] = 0x3F000;
		AnimateItem(item);
	} else
		*(int32_t*)&item->item_flags[0] = 0;
}

void ControlChain(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	// T4P_DEBUG_CHAIN_PHASE="<item>:<frames>" - advance one chain's animation
	// by N frames, once, so a fixed-phase repro (a save with Lara mid-run) can
	// sample every phase of the swing (log 642).
	if (const char* spec = T4P_GETENV("T4P_DEBUG_CHAIN_PHASE")) {
		static bool applied = false;
		int32_t want = -1, delta = 0;
		if (!applied && sscanf(spec, "%d:%d", &want, &delta) == 2 && want == item_number) {
			applied = true;
			ANIM_STRUCT* a = &anims[item->anim_number];
			int32_t len = a->frame_end - a->frame_base + 1;
			if (len > 0)
				item->frame_number = (int16_t)(a->frame_base + ((item->frame_number - a->frame_base + delta) % len + len) % len);
			fprintf(stderr, "T4P_DEBUG_CHAIN_PHASE: item %d advanced %d -> frame %d\n", item_number, delta,
			        item->frame_number - a->frame_base);
		}
	}

	if (item->trigger_flags) {
		item->item_flags[2] = 1;
		item->item_flags[3] = get_game_mod_enemy_damage(CHAIN, 1, 75);

		if (TriggerActive(item)) {
			// Deadly-mesh mask. tomb4.exe 0x4167D0 writes 0x787E (meshes 1-6
			// and 11-14); this decomp carried PLOUGH's 0x3F000 (meshes 12-17,
			// written 0x80 bytes later at 0x416842), which a reskinned CHAIN
			// with fewer meshes can never touch - ABC's 3-mesh swinging axe
			// (pole=1, blade=2) pushed Lara around but never hurt her.
			// ABC's patches.bin leaves the stock constant untouched.
			*(int32_t*)&item->item_flags[0] = 0x787E;
			AnimateItem(item);
			return;
		}
	} else {
		item->item_flags[3] = get_game_mod_enemy_damage(CHAIN, 2, 25);

		if (TriggerActive(item)) {
			*(int32_t*)&item->item_flags[0] = 0x780;
			AnimateItem(item);
			return;
		}
	}

	*(int32_t*)&item->item_flags[0] = 0;
}

void ControlBurningFloor(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* torch;
	SPHERE* sphere;
	int32_t nSpheres, dx, dy, dz;
	int16_t torch_num, xoff, zoff, size;

	item = &items[item_number];

	if (!item->item_flags[3]) {
		nSpheres = 0;
		torch_num = room[item->room_number].item_number;

		while (1) {
			torch = &items[torch_num];

			// A resting, lit torch ignites the floor only when it lies INSIDE one of the floor's
			// spheres (+32). The decomp had the test inverted (`>`), so ANY torch in the room lit
			// EVERY burning floor there, and two floors sharing a room each ran FlipMap(0) when they
			// burnt out - cancelling each other and leaving the plants standing (Plain of Jars,
			// Ub3b). ControlBurningFloor 0x4166EB-0x416735 in the TRNG-patched exe: spheres are
			// fetched once, tested for every torch, and a sphere with r <= 0 is skipped.
			if (torch->object_number == BURNING_TORCH_ITEM && !torch->speed && !torch->fallspeed && torch->item_flags[3]) {
				if (!nSpheres)
					nSpheres = GetSpheres(item, Slist, 1);

				for (int32_t i = 0; i < nSpheres; i++) {
					sphere = &Slist[i];

					if (sphere->r <= 0)
						continue;

					dx = sphere->x - torch->pos.x_pos;
					dy = sphere->y - torch->pos.y_pos;
					dz = sphere->z - torch->pos.z_pos;

					if (SQUARE(dx) + SQUARE(dy) + SQUARE(dz) < SQUARE(sphere->r + 32)) {
						if (T4P_GETENV("T4P_DEBUG_BURNING_FLOOR"))
							fprintf(stderr, "BURNFLOOR gc=%u floor=%d room=%d IGNITED by torch=%d at (%d,%d,%d), sphere %d r=%d\n",
							        GlobalCounter, item_number, item->room_number, torch_num,
							        torch->pos.x_pos, torch->pos.y_pos, torch->pos.z_pos, i, sphere->r);

						item->item_flags[3] = 1;
						KillItem(torch_num);
						return;
					}
				}
			}

			torch_num = torch->next_item;

			if (torch_num == NO_ITEM)
				return;
		}
	}

	for (int32_t i = 0; i < 16; i++) {	//all 16 points, 0x416435-0x41647A (the decomp stopped at 15)
		xoff = floor_fires[(i * 3) + 0];
		zoff = floor_fires[(i * 3) + 1];
		size = floor_fires[(i * 3) + 2];

		if (item->item_flags[size])
			AddFire(item->pos.x_pos + xoff, item->pos.y_pos - (size << 6) - 64, item->pos.z_pos + zoff,
			        size, item->room_number, item->item_flags[size]);
	}

	if (!lara.burn) {
		for (int32_t i = 0; i < 4; i++) {	//4 points within 256, 0x41649D-0x4164E3 (the decomp had 3 and 200)
			xoff = deadly_floor_fires[(i * 2) + 0];
			zoff = deadly_floor_fires[(i * 2) + 1];
			dx = abs(item->pos.x_pos + xoff - lara_item->pos.x_pos);
			dy = abs(item->pos.y_pos - lara_item->pos.y_pos);
			dz = abs(item->pos.z_pos + xoff - lara_item->pos.z_pos);	//ORIGINAL BUG uses xoff instead of zoff

			if (dx < 256 && dy < 256 && dz < 256) {
				LaraBurn();
				lara_item->hit_points = 100;
				item->item_flags[3] = 450;
				item->item_flags[0] = 2;
				item->item_flags[1] = 2;
				item->item_flags[2] = 2;
				FlashFadeR = 255;
				FlashFadeG = 64;
				FlashFadeB = 0;
				FlashFader = 32;
			}
		}
	}

	if (item->item_flags[3] < 450) {
		item->item_flags[0] += 4;

		if (item->item_flags[3] > 30)
			item->item_flags[1] += 4;

		if (item->item_flags[3] > 60)
			item->item_flags[2] += 8;

		if (item->item_flags[0] > 255)
			item->item_flags[0] = 255;

		if (item->item_flags[1] > 255)
			item->item_flags[1] = 255;

		if (item->item_flags[2] > 255)
			item->item_flags[2] = 255;

		item->item_flags[3]++;
		item->required_anim_state = 127 - item->item_flags[3] / 6;
	} else {
		item->item_flags[0] -= 4;
		item->item_flags[1] -= 3;
		item->item_flags[2] -= 2;

		if (item->item_flags[0] < 2)
			item->item_flags[0] = 2;

		if (item->item_flags[1] < 2)
			item->item_flags[1] = 2;

		if (item->item_flags[2] < 2)
			item->item_flags[2] = 2;

		if (item->item_flags[0] == 2 && item->item_flags[1] == 2 && item->item_flags[2] == 2) {
			if (T4P_GETENV("T4P_DEBUG_BURNING_FLOOR"))
				fprintf(stderr, "BURNFLOOR gc=%u floor=%d burnt out -> FlipMap(0) (flip 0 was %s)\n",
				        GlobalCounter, item_number, flip_stats[0] ? "ON" : "off");

			FlipMap(0);
			ExplodeItemNode(item, 0, 1, -24);
			ExplodeItemNode(item, 1, 1, -24);
			ExplodeItemNode(item, 2, 1, -24);
			ExplodeItemNode(item, 3, 1, -24);
			ExplodeItemNode(item, 4, 1, -32);
			KillItem(item_number);
		}
	}
}

// Re-home a pushable that a rising mover has just carried, and the reason it
// needs its own routine.
//
// Vanilla's probe is `GetFloor` one CLICK above the block's base, run from the
// block's own room - `MovableBlockCollision` does exactly that, and the grab
// gate a few lines later compares its answer against `item->room_number`.
//
// A climbable pushable defeats that probe in BOTH directions, because the block
// mutates the very floor the probe's vertical walk tests against:
//
//   * its own raise lifts the sector's floor TO the block's top, so a probe at
//     or below the base sees `y >= GetMaximumFloor` and DESCENDS through the
//     floor portal - the raise landed a storey down (log 570);
//   * moving the probe a click above the block's TOP fixed that and broke the
//     other end (log 571 shipped it, and this is its retraction). A 4-click
//     block standing in a 4-click-tall room has its top AT that room's ceiling,
//     so a probe above the top is unconditionally in the room above. Mists of
//     Avalon's crypt: the two-block platforms lift the alcove relief blocks by
//     ONE click (4864 -> 4608, and the vanilla mover overshoots to 4604), and
//     that was enough to re-home items 0 and 5 into rooms 8 and 2 - a whole
//     storey above where they physically are. `NGClimbablePushableSector`
//     indexes `item->room_number` directly since 570, so each one then applied
//     its 4-click floor raise to the UPPER room's grid: room 20 sector (69,65)
//     raised to 2560 with nothing standing there (Lara walks onto a block-high
//     invisible platform in mid air, exactly where a relief block used to be)
//     and room 21 sector (70,65) raised TWICE, to 1536.
//
// No probe height exists that is right for both: the block's body and the room
// it is in can be the same size. So do not probe for the answer at all.
//
// `GetFloor` is two independent walks. The first, across DOOR portals, is
// y-independent and is exactly what migrates a block that has been shoved over
// a room boundary - keep it verbatim. The second, up and down through pit/sky
// portals, is the one the raise corrupts - replace it with a test on the
// block's OWN BASE against the sector's ceiling, which no floor mutation ever
// touches.
//
// The y-independent half of GetFloor: its door-portal walk, transcribed from
// control.cpp. That loop does not look at `y` either.
static FLOOR_INFO *NGPushableSectorAcrossDoors(int32_t x, int32_t z, int16_t *room_number) {
	ROOM_INFO *r = &room[*room_number];
	FLOOR_INFO *floor;
	int16_t door;

	do {
		int32_t x_floor = (z - r->z) >> WALL_SHIFT;
		int32_t y_floor = (x - r->x) >> WALL_SHIFT;

		if (x_floor <= 0) {
			x_floor = 0;

			if (y_floor < 1) {
				y_floor = 1;
			} else if (y_floor > r->y_size - 2) {
				y_floor = r->y_size - 2;
			}
		} else if (x_floor >= r->x_size - 1) {
			x_floor = r->x_size - 1;

			if (y_floor < 1) {
				y_floor = 1;
			} else if (y_floor > r->y_size - 2) {
				y_floor = r->y_size - 2;
			}
		} else if (y_floor < 0) {
			y_floor = 0;
		} else if (y_floor >= r->y_size) {
			y_floor = r->y_size - 1;
		}

		int32_t floor_index = x_floor + y_floor * r->x_size;
		if (floor_index < 0 || floor_index >= (r->x_size * r->y_size)) {
			return NULL;
		}

		floor = &r->floor[floor_index];
		door = GetDoor(floor);

		if (door == 0xff) {
			break;
		}

		*room_number = door;
		r = &room[door];
	} while (door != 0xff);

	return floor;
}

// The room a block's base is below, when its own sector has no pit portal to
// leave by. That assignment is IMPOSSIBLE geometry - only a bug produces it (a
// mis-homed block, or a savegame written while one was), and nothing else will
// ever repair it, because the portal walk cannot reach the room the block is
// really in. The inverse of the step that stranded it is still in the level
// though: find the room whose sector at this same column has a CEILING portal
// INTO the block's current room, and whose vertical span contains the base.
// Only rooms a portal actually names are considered, so a flipped-out twin
// (which nothing references) can never be picked.
static int16_t NGFindRoomBelowStrandedPushable(ITEM_INFO *pushable, int16_t stranded_room) {
	for (int32_t rn = 0; rn < number_rooms; rn++) {
		ROOM_INFO *r = &room[rn];

		if (pushable->pos.y_pos <= r->maxceiling || pushable->pos.y_pos > r->minfloor) {
			continue;
		}

		// A flipped-out twin is named by its active partner's `flipped_room`
		// (FlipMap keeps the inactive one at -1) and still carries the level's
		// authored portals - Coyote Creek 2's cell room 142 has `sky_room 2` at
		// the grate column and was picked here for a crate one frame under its
		// floor. Nothing is ever IN an inactive room.
		if (IsRoomFlippedOut(rn)) {
			continue;
		}

		int32_t xi = (pushable->pos.x_pos - r->x) >> WALL_SHIFT;
		int32_t zi = (pushable->pos.z_pos - r->z) >> WALL_SHIFT;

		if (xi < 0 || xi >= r->y_size || zi < 0 || zi >= r->x_size) {
			continue;
		}

		// GetFloor indexes `floor[zi + x_size * xi]`, so x_size counts Z cells.
		FLOOR_INFO *f = &r->floor[zi + r->x_size * xi];

		if (f->sky_room == stranded_room) {
			return (int16_t)rn;
		}
	}

	return stranded_room;
}

void NGRehomeCarriedPushable(ITEM_INFO *pushable) {
	if (!pushable) {
		return;
	}

	int16_t room_number = pushable->room_number;

	if (room_number < 0 || room_number >= number_rooms) {
		return;
	}

	FLOOR_INFO *floor = NGPushableSectorAcrossDoors(pushable->pos.x_pos, pushable->pos.z_pos, &room_number);

	if (!floor) {
		return;
	}

	const int32_t base = pushable->pos.y_pos;

	// `AlterFloorHeight` and this port's climbable-pushable raise rewrite only
	// `floor`, so the ceiling and the portals are still the level's own data.
	// The sector's TRUE floor plane: with this block's own raise applied to
	// this very sector the byte reads the block's top, not the floor it stands on.
	const int16_t item_number_for_raise = (int16_t)T4PlusGetIDForItemInfo(pushable);
	int32_t floor_plane = (int32_t)floor->floor * 256;
	if (NGClimbablePushableFloorIsRaisedAt(item_number_for_raise, floor)) {
		floor_plane += GetMoveableBlockHeight(item_number_for_raise) * CLICK_SIZE;
	}

	// An ORDINARY block (no climbing height) raises no floor byte, so none of the
	// above concerns it, and it gets the original's own probe: one CLICK above its
	// base (tomb4.exe 0x409FEF, TRNG's replacement 0x100d4b3c, the grab gate in
	// MovableBlockCollision). The difference is a base ON a portal plane, where a
	// raising block, a trapdoor or a bridge leaves it: the block then stands in the
	// room ABOVE. The rule below for a base on the plane is made for the climbable
	// blocks (log 639); applied to all it kept an ordinary block in the room
	// underneath, where the grab gate - it probes from Lara's room - never
	// matched: The Quest of Gold's Glace, item 99 on raising block 100, could not
	// be gripped once it was up (log 1329).
	const bool climbable = GetMoveableBlockHeight(item_number_for_raise) > 0;
	const int32_t probe = climbable ? base : base - CLICK_SIZE;
	const int32_t room_floor = room[room_number].minfloor;

	if (floor->sky_room != 255 && probe < (int32_t)floor->ceiling * 256) {
		// The block's BASE has risen ABOVE this sector's ceiling: it is by
		// definition no longer inside this room. One step, not a chain - a
		// carry crosses one boundary at a time. STRICTLY above: a base exactly
		// ON the ceiling plane stays below, because that is where GetFloor
		// puts everything at that height (y >= floor descends through the
		// portal), so it is the room a plain push onto that sector would
		// choose, the room the grab gate's probe resolves, and the room whose
		// floor byte carries the block's solidity (log 639: `<=` homed
		// Requiem's crate 245 into room 160 and its raise went into a portal
		// plane nothing at or below it ever reads - Lara walked through it).
		room_number = floor->sky_room;
	} else if (floor->pit_room != 255 && probe >= floor_plane) {
		// The block's base is AT or BELOW this sector's floor portal plane:
		// GetFloor's own convention says it is in the room below.
		room_number = floor->pit_room;
	} else if (climbable ? base > room_floor : probe >= room_floor) {
		room_number = floor->pit_room != 255
		        ? floor->pit_room
		        : NGFindRoomBelowStrandedPushable(pushable, room_number);
	}

	// T4P_DEBUG_PUSHFLOOR also covers this: "the raise went to the right
	// sector of the WRONG ROOM" is the whole failure mode here.
	if (T4P_GETENV("T4P_DEBUG_PUSHFLOOR")) {
		fprintf(stderr, "PUSHROOM  gc=%u item=%d pos=(%d,%d,%d) room %d -> %d (sector ceiling=%d sky=%d pit=%d minfloor=%d)\n",
		        (uint32_t)GlobalCounter, (int32_t)T4PlusGetIDForItemInfo(pushable),
		        pushable->pos.x_pos, pushable->pos.y_pos, pushable->pos.z_pos,
		        pushable->room_number, room_number,
		        (int32_t)floor->ceiling * 256, (int32_t)floor->sky_room, (int32_t)floor->pit_room,
		        room[pushable->room_number].minfloor);
		fflush(stderr);
	}

	if (room_number != pushable->room_number) {
		const int16_t item_number = (int16_t)T4PlusGetIDForItemInfo(pushable);

		// The floor raise has to travel with the block. It lives in ONE room's
		// sector grid, so a raised block that changes room otherwise leaves a
		// standable sector behind it - a block-high invisible platform in mid
		// air, in the room it just left - and arrives in the new one with no
		// collision at all.
		const int32_t climbable_block_height = GetMoveableBlockHeight(item_number);
		const bool was_raised = climbable_block_height > 0 &&
		        NGClimbablePushableFloorIsRaised(item_number);

		if (was_raised) {
			NGClimbablePushableUnraise(item_number, climbable_block_height);
		}

		ItemNewRoom(item_number, room_number);

		if (was_raised) {
			// `ItemNewRoom` DEFERS inside the item control loop - it queues the
			// move and leaves `item->room_number` alone until the loop ends - so
			// the raise cannot just read the field back. Point it at the
			// destination for this one call and put the field back exactly as
			// `ItemNewRoom` left it; overwriting it for real would make the
			// deferred move unlink the item from the wrong room's list.
			const int16_t deferred_room = pushable->room_number;
			pushable->room_number = room_number;
			NGClimbablePushableRaise(item_number, climbable_block_height);
			pushable->room_number = deferred_room;
		}
	}
}

ITEM_INFO *GetPushableForRaisingBlock(ITEM_INFO* item, int32_t check_range) {
	ITEM_INFO** itemlist = nullptr;
	itemlist = (ITEM_INFO**)&tsv_buffer[0];
	ITEM_INFO* collided;
	GetCollidedObjects(item, check_range, 1, itemlist, 0, 0);

	if (itemlist[0]) {
		for (int32_t i = 0; itemlist[0] != 0; i++, itemlist++) {
			collided = itemlist[0];

			if (collided->object_number >= PUSHABLE_OBJECT1 && collided->object_number <= PUSHABLE_OBJECT5) {
				// The pushable has to be standing ON this block, which means the
				// SAME sector - both are placed at sector centres, so plain
				// equality is the test. `x_pos >= item->x_pos` was here instead,
				// which matches any pushable sharing the block's z row anywhere
				// at greater-or-equal x within GetCollidedObjects' range: in
				// TRBiohazard's "Castle Grounds" the 9-click climbable pillar
				// standing in the alcove one sector east of the raising block was
				// lifted along with it, leaving its base hanging a block above the
				// floor and the platform on top permanently out of reach. Nothing
				// brings it back down either - a climbable pushable's own
				// collision raises the floor of its sector to its top, so it
				// supports itself and NGCheckPushablesForFall never wakes it.
				bool on_block = collided->pos.y_pos <= item->pos.y_pos &&
				                collided->pos.x_pos == item->pos.x_pos &&
				                collided->pos.z_pos == item->pos.z_pos;
				// T4P_DEBUG_RAISING_BLOCK - which pushables a raising block
				// considers carrying, and whether it takes them. Splits "the
				// block never saw it" from "the block took the wrong one".
				if (T4P_GETENV("T4P_DEBUG_RAISING_BLOCK")) {
					fprintf(stderr, "RAISEBLOCK block=(%d,%d,%d) candidate pushable obj=%d at (%d,%d,%d) -> %s\n",
					        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
					        collided->object_number,
					        collided->pos.x_pos, collided->pos.y_pos, collided->pos.z_pos,
					        on_block ? "CARRIED" : "not on this block");
					fflush(stderr);
				}
				if (on_block) {
					return collided;
				}
			}
		}
	}

	return nullptr;
}

// A raising block's AlterFloorHeight, with the climbable pushables standing on
// it lifted OUT of the floor byte first and put back afterwards.
//
// Stock AlterFloorHeight collapses a sector to a wall (-127) the moment its
// floor byte meets its ceiling byte. A climbable pushable's solidity is ALSO a
// floor-byte raise (NGClimbablePushableRaise, which deliberately does not
// reproduce that -127 rule), and the two stack: in TR Requiem's "Paris" a
// 4-click crate pushed onto RAISING_BLOCK1 243 (room 158, floor 4096, ceiling
// 2048) first raises the sector to 3072; the block's own -1024 then takes it
// to 2048 == ceiling, and the sector becomes NO_HEIGHT. Pulling the crate off
// afterwards ran the unraise's arithmetic branch on that -127 (-> -123), and
// Lara on the neighbouring crate stack met an invisible wall where the raised
// platform is. None of it survives a save, because the floor bytes are rebuilt
// on load in the other order (block first, then the crate), which is why a
// savegame did not reproduce it headlessly. Unraise / alter / raise
// makes the live order the same as the load order.
void RaisingBlockAlterFloorHeight(ITEM_INFO* item, int32_t height, int32_t check_range) {
	ITEM_INFO** itemlist = (ITEM_INFO**)&tsv_buffer[0];
	GetCollidedObjects(item, check_range, 1, itemlist, 0, 0);

	int16_t carried[8];
	int32_t carried_height[8];
	int32_t ncarried = 0;
	for (int32_t i = 0; itemlist[i] && ncarried < 8; i++) {
		ITEM_INFO* collided = itemlist[i];
		if (collided->object_number < PUSHABLE_OBJECT1 || collided->object_number > PUSHABLE_OBJECT5) {
			continue;
		}
		if (collided->pos.x_pos != item->pos.x_pos || collided->pos.z_pos != item->pos.z_pos) {
			continue;
		}
		int16_t num = (int16_t)(collided - items);
		int32_t h = GetMoveableBlockHeight(num);
		if (h <= 0 || !NGClimbablePushableFloorIsRaised(num)) {
			continue;
		}
		NGClimbablePushableUnraise(num, h);
		carried[ncarried] = num;
		carried_height[ncarried] = h;
		ncarried++;
	}

	AlterFloorHeight(item, height);

	for (int32_t i = 0; i < ncarried; i++) {
		NGClimbablePushableRaise(carried[i], carried_height[i]);
	}
}

void ControlRaisingBlock(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	MOD_LEVEL_OBJECTS_INFO* object_info = get_game_mod_level_objects_info(gfCurrentLevel);

	if (TriggerActive(item)) {
		if (!item->item_flags[2]) {
			if (item->object_number == RAISING_BLOCK2) {
				RaisingBlockAlterFloorHeight(item, -object_info->raising_block_2_height, object_info->raising_block_2_height);
			} else {
				RaisingBlockAlterFloorHeight(item, -object_info->raising_block_1_height, object_info->raising_block_1_height);
			}

			item->item_flags[2] = 1;
		}

		if (item->item_flags[1] < 4096) {
			SoundEffect(SFX_RUMBLE_NEXTDOOR, &item->pos, SFX_DEFAULT);
			item->item_flags[1] += 64;

			// TRNG
			if (get_game_mod_global_info()->trng_advanced_block_raising_behaviour) {
				// TRNG
				ITEM_INFO* pushable_item = GetPushableForRaisingBlock(item, item->object_number == RAISING_BLOCK2 ? object_info->raising_block_2_height : object_info->raising_block_1_height);
				if (pushable_item) {
					int32_t height_different = item->object_number == RAISING_BLOCK2 ? -(object_info->raising_block_2_height / 64) : -(object_info->raising_block_1_height / 64);
					pushable_item->pos.y_pos += height_different;
					// Was a GetFloor probe at y + height_different (one step PAST
					// where the block now is) plus a bare ItemNewRoom; that probe
					// cannot cross the ceiling once this very block has made the
					// sector solid, which is what left Mists of Avalon's lifted
					// relief blocks ungrabbable.
					NGRehomeCarriedPushable(pushable_item);
				}
			}

			if (item->trigger_flags && abs(item->pos.x_pos - lara_item->pos.x_pos) < (BLOCK_SIZE * 10) &&
			        abs(item->pos.y_pos - lara_item->pos.y_pos) < (BLOCK_SIZE * 10) && abs(item->pos.z_pos - lara_item->pos.z_pos) < (BLOCK_SIZE * 10)) {
				if (item->item_flags[1] == 64 || item->item_flags[1] == 4096) {
					camera.bounce = -32;
				} else {
					camera.bounce = -16;
				}
			}
		}
	} else if (item->item_flags[1] > 0) {
		SoundEffect(SFX_RUMBLE_NEXTDOOR, &item->pos, SFX_DEFAULT);

		if (item->trigger_flags && abs(item->pos.x_pos - lara_item->pos.x_pos) < (BLOCK_SIZE * 10) &&
		        abs(item->pos.y_pos - lara_item->pos.y_pos) < (BLOCK_SIZE * 10) && abs(item->pos.z_pos - lara_item->pos.z_pos) < (BLOCK_SIZE * 10)) {
			if (item->item_flags[1] == 64 || item->item_flags[1] == 4096) {
				camera.bounce = -32;
			} else {
				camera.bounce = -16;
			}
		}

		item->item_flags[1] -= 64;

		// TRNG
		if (get_game_mod_global_info()->trng_advanced_block_raising_behaviour) {
			ITEM_INFO* pushable_item = GetPushableForRaisingBlock(item, item->object_number == RAISING_BLOCK2 ? object_info->raising_block_2_height : object_info->raising_block_1_height);
			if (pushable_item) {
				// This is the block going back DOWN, so the pushable riding it
				// descends with it. The step was copied from the rising branch
				// sign and all, which carried the pushable a second block UPWARDS
				// on the way down.
				int32_t height_different = item->object_number == RAISING_BLOCK2 ? (object_info->raising_block_2_height / 64) : (object_info->raising_block_1_height / 64);
				pushable_item->pos.y_pos += height_different;
				NGRehomeCarriedPushable(pushable_item);
			}
		}
	} else if (item->item_flags[2]) {
		if (item->object_number == RAISING_BLOCK2) {
			RaisingBlockAlterFloorHeight(item, object_info->raising_block_2_height, object_info->raising_block_2_height);
		} else {
			RaisingBlockAlterFloorHeight(item, object_info->raising_block_1_height, object_info->raising_block_1_height);
		}

		item->item_flags[2] = 0;
	}
}

// Enemy= EXTRA_TEETH_NO_DAMAGE_ON_WALKING, transcribed from the DLL's spikes
// damage hook (Tomb_NextGeneration.dll 1.3.0.7, 0x100c0218): the non-impaling
// damage is skipped when
//   - the spikes' OCB & 0x3f == 20 (up-pointing, permanently extended),
//   - the TEETH_SPIKES slot has an Enemy= record with a non-zero EXTRA field,
//   - and Lara is standing still (speed == 0 and fallspeed == 0), or, with
//     fallspeed == 0, in one of the slow states: WALK, STOP, TURN_R, TURN_L,
//     BACK, FASTTURN, STEPRIGHT, STEPLEFT (the hook's state table, 0x100c037a).
// Anything else - running, jumping, falling onto them - hurts as stock.
static bool NGTeethSpikesSpareLara(ITEM_INFO *item, MOD_LEVEL_OBJECT_CUSTOMIZATION *cust) {
	if ((item->trigger_flags & 0x3f) != 20 || !(cust->enemy_extra_flags & 1)) {
		return false;
	}
	if (lara_item->speed == 0 && lara_item->fallspeed == 0) {
		return true;
	}
	if (lara_item->fallspeed != 0) {
		return false;
	}
	switch (lara_item->current_anim_state) {
		case AS_WALK: case AS_STOP: case AS_TURN_R: case AS_TURN_L:
		case AS_BACK: case AS_FASTTURN: case AS_STEPRIGHT: case AS_STEPLEFT:
			return true;
		default:
			return false;
	}
}

void ControlScaledSpike(int16_t item_number) {
	ITEM_INFO* item;

	int16_t* bounds;
	int16_t* larabounds;
	int32_t dx, dy, dz, num;
	int16_t room_number, yt, yb, iyb1, iyb2, hit;

	item = &items[item_number];

	MOD_LEVEL_OBJECT_CUSTOMIZATION *mod_object_customization = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, TEETH_SPIKES);
	MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(gfCurrentLevel);

	if (!TriggerActive(item) || item->item_flags[2]) {
		if (TriggerActive(item)) {
			item->item_flags[0] += (item->item_flags[0] >> 3) + 32;
			item->item_flags[1] -= item->item_flags[0];

			if (item->item_flags[1] < 0) {
				item->item_flags[0] = 1024;
				item->item_flags[1] = 0;
				item->status = ITEM_INVISIBLE;
			}

			if (item->trigger_flags & 32)
				item->item_flags[2] = 1;
			else if (item->item_flags[2])
				item->item_flags[2]--;
		} else if (!item->timer) {
			item->item_flags[0] += (item->item_flags[0] >> 3) + 32;

			if (item->item_flags[1] > 0) {
				item->item_flags[1] -= item->item_flags[0];

				if (item->item_flags[1] < 0)
					item->item_flags[1] = 0;
			}
		}
	} else {
		if (misc_info->enable_teeth_spikes_kill_enemies) {
			JeepBaddieCollision(item);
		}

		// AoD Redux / Himalayan Mysteries (0x415ED0 stub, log 785): no sound
		// from spikes with OCB bit 16.
		// TRNG (patch 0xAD at 0x415EC9, 1.3.0.7 0x100d6e31): no sound in the first 15 frames
		// after a level entry or a load, where every running spike starts again at 1024 (log 1060).
		if (item->item_flags[0] == 1024 && !(NGFlepExePatches()->teeth_spike_ocb16_silent && (item->trigger_flags & 16)) &&
		        !(ng_script_is_trng && ng_frames_since_entry < 15))
			SoundEffect(SFX_TEETH_SPIKES, &item->pos, SFX_DEFAULT);

		item->status = ITEM_ACTIVE;
		hit = (int16_t)TestBoundsCollideTeethSpikes(item);

		if (lara_item->hit_points > 0 && hit) {
			bounds = GetBestFrame(item);
			larabounds = GetBestFrame(lara_item);
			num = 0;

			if ((item->item_flags[0] > 1024 || lara_item->gravity_status) && (item->trigger_flags & 7) > 2 && (item->trigger_flags & 7) < 6) {
				if (lara_item->fallspeed > 6 || item->item_flags[0] > 1024) {
					lara_item->hit_points = -1;
					num = 20;
				}
			} else {
				// TRNG (patch 0x2B at 0x415F7D, 1.3.0.7 0x100d45c0): the touch is recorded for the
				// "Lara touches <slot>" conditions before the baby steps are asked. Mists of Avalon's
				// basement hurts Lara through it (log 1060).
				if (ng_script_is_trng)
					NGAddLaraItemCollision(item, NG_COLLISION_TYPE_BOUNDS | NG_COLLISION_TYPE_PUSH);

				if (NGTeethSpikesSpareLara(item, mod_object_customization)) {
					num = 0;
				} else {
					// AoD Redux (0x415F79 and its stub, log 785): its own damage, and
					// none at all below a speed of Lara's - she can walk through.
					const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

					if (lara_item->speed >= flep->teeth_spike_min_speed)
						lara_item->hit_points -= flep->teeth_spike_damage >= 0 ? flep->teeth_spike_damage : mod_object_customization->damage_1;

					num = (GetRandomControl() & 3) + 2;
				}
			}

			// LARA's height (0x415F93), not the spikes': over a pit of spikes the blood came out
			// at the wrong height (log 1057).
			yt = int16_t(lara_item->pos.y_pos + larabounds[2]);
			yb = int16_t(lara_item->pos.y_pos + larabounds[3]);

			if ((item->trigger_flags & 0xF) == 8 || !(item->trigger_flags & 0xF)) {
				iyb1 = -bounds[3];
				iyb2 = -bounds[2];
			} else {
				iyb1 = bounds[2];
				iyb2 = bounds[3];
			}

			if (yt < item->pos.y_pos + iyb1)
				yt = int16_t(iyb1 + item->pos.y_pos);

			if (yb > item->pos.y_pos + iyb2)
				yb = int16_t(iyb2 + item->pos.y_pos);

			dy = abs(yt - yb) + 1;

			if ((item->trigger_flags & 7) == 2 || (item->trigger_flags & 7) == 6)
				num >>= 1;

			while (num > 0) {
				dx = (GetRandomControl() & 0x7F) + lara_item->pos.x_pos - 64;
				dz = (GetRandomControl() & 0x7F) + lara_item->pos.z_pos - 64;
				// AoD Redux (0x416078 stub, log 785): no blood below that speed either.
				if (lara_item->speed >= NGFlepExePatches()->teeth_spike_min_speed)
					TriggerBlood(dx, yb - GetRandomControl() % dy, dz, GetRandomControl() << 1, 1);
				num--;
			}

			if (lara_item->hit_points <= 0) {
				room_number = lara_item->room_number;
				dy = GetHeight(GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, &room_number),
				               lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

				if (item->pos.y_pos >= lara_item->pos.y_pos && (dy - lara_item->pos.y_pos < 50 || misc_info->lara_impales_on_spikes ||
				        NGFlepExePatches()->spikes_impale_any_height)) {
					lara_item->anim_number = LARA_ANIM_SPIKED;
					lara_item->frame_number = anims[LARA_ANIM_SPIKED].frame_base;
					lara_item->current_anim_state = AS_DEATH;
					lara_item->goal_anim_state = AS_DEATH;
					lara_item->gravity_status = 0;
				}
			}
		}

		item->item_flags[0] += 128;
		item->item_flags[1] += item->item_flags[0];

		if (item->item_flags[1] >= 5120) {
			item->item_flags[1] = 5120;

			if (item->item_flags[0] <= 1024) {
				item->item_flags[0] = 0;

				if (!(item->trigger_flags & 16) && lara_item->hit_points > 0)
					item->item_flags[2] = 64;
			} else
				item->item_flags[0] = -item->item_flags[0] >> 1;
		}
	}
}

void FlameEmitter3Control(int16_t item_number) {
	ITEM_INFO* item, * item2;
	PHD_3DPOS pos;
	PHD_VECTOR s, d;
	int32_t x, z, distance, r, g, b;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->trigger_flags) {
		SoundEffect(SFX_ELEC_ARCING_LOOP, &item->pos, SFX_DEFAULT);
		// Five operands of this routine are a hand patch's in Quest of Gold
		// (log 784): the green base, and the joint arcs' size, life and variation.
		const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
		g = (GetRandomControl() & 0x3F) + fp->flame3_green_base;
		b = (GetRandomControl() & 0x3F) + 192;
		s.x = item->pos.x_pos;
		s.y = item->pos.y_pos;
		s.z = item->pos.z_pos;

		if (!(GlobalCounter & 3) && (item->trigger_flags == 2 || item->trigger_flags == 4)) {
			d.x = item->pos.x_pos + (2048 * phd_sin(item->pos.y_rot - 0x8000) >> W2V_SHIFT);
			d.y = item->pos.y_pos;
			d.z = item->pos.z_pos + (2048 * phd_cos(item->pos.y_rot - 0x8000) >> W2V_SHIFT);

			if (GetRandomControl() & 3)
				TriggerLightning(&s, &d, (GetRandomControl() & 0x1F) + 64, RGBA(0, g, b, 24), 0, 32, 3);
			else
				TriggerLightning(&s, &d, (GetRandomControl() & 0x1F) + 96, RGBA(0, g, b, 32), 1, 32, 3);
		}

		if (item->trigger_flags >= 3 && !(GlobalCounter & 1)) {
			d.x = 0;
			d.y = -64;
			d.z = 20;
			item2 = &items[item->item_flags[2 + (GlobalCounter >> 2 & 1)]];
			GetJointAbsPosition(item2, &d, 0);

			if (!(GlobalCounter & 3)) {
				if (GetRandomControl() & 3)
					TriggerLightning(&s, &d, (GetRandomControl() & 0x1F) + 64, RGBA(0, g, b, fp->flame3_joint_life_a), 0, fp->flame3_joint_size, 5);
				else
					TriggerLightning(&s, &d, (GetRandomControl() & 0x1F) + fp->flame3_joint_var_b, RGBA(0, g, b, fp->flame3_joint_life_b), 1, fp->flame3_joint_size, 5);
			}

			if (item->trigger_flags != 3 || item2->trigger_flags)
				TriggerLightningGlow(d.x, d.y, d.z, RGBA(0, g, b, 64));
		}

		if ((GlobalCounter & 3) == 2) {
			s.x = item->pos.x_pos;
			s.y = item->pos.y_pos;
			s.z = item->pos.z_pos;
			d.x = s.x + (GetRandomControl() & 0x1FF) - 256;
			d.y = s.y + (GetRandomControl() & 0x1FF) - 256;
			d.z = s.z + (GetRandomControl() & 0x1FF) - 256;
			TriggerLightning(&s, &d, (GetRandomControl() & 0xF) + 16, RGBA(0, g, b, 24), 3, 32, 3);
			TriggerLightningGlow(s.x, s.y, s.z, RGBA(0, g, b, 64));   // 0x414A5F (the decomp: 32 - log 1054)
		}
	} else {
		if (!item->item_flags[0]) {
			item->item_flags[0] = (GetRandomControl() & 3) + 8;
			distance = GetRandomControl() & 0x3F;
			item->item_flags[1] = int16_t(distance == item->item_flags[1] ? (distance + 13) & 0x3F : distance);
		} else
			item->item_flags[0]--;

		if (!(wibble & 4)) {
			x = 16 * (Flame3xzoffs[item->item_flags[1] & 7][0] - 32);
			z = 16 * (Flame3xzoffs[item->item_flags[1] & 7][1] - 32);
			TriggerFireFlame(item->pos.x_pos + x, item->pos.y_pos, item->pos.z_pos + z, -1, 2);
		}

		if (wibble & 4) {
			x = 16 * (Flame3xzoffs[(item->item_flags[1] >> 3) + 8][0] - 32);
			z = 16 * (Flame3xzoffs[(item->item_flags[1] >> 3) + 8][1] - 32);
			TriggerFireFlame(item->pos.x_pos + x, item->pos.y_pos, item->pos.z_pos + z, -1, 2);
		}

		SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SFX_DEFAULT);
		distance = GetRandomControl();
		r = (distance & 0x3F) + 192;
		g = (distance >> 4 & 0x1F) + 96;
		TriggerDynamic(x, item->pos.y_pos, z, 12, r, g, 0);
		pos.x_pos = item->pos.x_pos;
		pos.y_pos = item->pos.y_pos;
		pos.z_pos = item->pos.z_pos;

		if (ItemNearLara(&pos, 600) && !lara.burn) {
			lara_item->hit_points -= get_game_mod_enemy_damage(FLAME_EMITTER3, 1, 5);
			lara_item->hit_status = 1;
			x = lara_item->pos.x_pos - pos.x_pos;
			z = lara_item->pos.z_pos - pos.z_pos;
			distance = SQUARE(x) + SQUARE(z);

			if (distance < 202500)
				LaraBurn();
		}
	}
}

void FlameControl(int16_t fx_number) {
	FX_INFO* fx;
	int32_t r, g, b, wh;

	if (lara.water_status == LW_FLYCHEAT) {
		KillEffect(fx_number);
		lara.burn = 0;
		return;
	}

	fx = &effects[fx_number];

	// Joints 14 to 0 (0x414C8F `dec edi / jns`): the hips burn too, and the water
	// is tested at them - the last joint asked (log 1054).
	for (int32_t i = 14; i >= 0; i--) {
		if (!(wibble & 0xC)) {
			fx->pos.x_pos = 0;
			fx->pos.y_pos = 0;
			fx->pos.z_pos = 0;
			GetLaraJointPos((PHD_VECTOR*)&fx->pos, i);
			TriggerFireFlame(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, -1, 255 - lara.BurnGreen);
		}
	}

	if (lara.BurnGreen) {
		r = GetRandomControl() & 0x3F;
		g = (GetRandomControl() & 0x3F) + 192;
		b = (GetRandomControl() & 0x1F) + 96;
		TriggerDynamic(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, 13, r, g, b);
	} else {
		r = (GetRandomControl() & 0x3F) + 192;
		g = (GetRandomControl() & 0x1F) + 96;
		TriggerDynamic(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, 13, r, g, 0);
	}

	if (lara_item->room_number != fx->room_number)
		EffectNewRoom(fx_number, lara_item->room_number);

	wh = GetWaterHeight(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, fx->room_number);

	if (wh != NO_HEIGHT && fx->pos.y_pos > wh) {
		KillEffect(fx_number);
		lara.burn = 0;
		return;
	}

	SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &fx->pos, SFX_DEFAULT);
	lara_item->hit_points -= get_game_mod_enemy_damage(FLAME_EMITTER, 1, NGFlepExePatches()->lara_burn_damage);   // 7; AoD Redux 20 (0x414D64, log 785)
	lara_item->hit_status = 1;
}

void FlameEmitter2Control(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t r, g;
	int16_t room_number;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->trigger_flags < 0) {
		if (!item->item_flags[0]) {
			FlipMap(-item->trigger_flags);
			flipmap[-item->trigger_flags] ^= IFL_CODEBITS;
			item->item_flags[0] = 1;
		}

		return;
	}

	if (item->trigger_flags != 2) {
		if (item->trigger_flags == 123)
			AddFire(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 1, item->room_number, item->item_flags[3]);
		else
			AddFire(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 1 - item->trigger_flags, item->room_number, item->item_flags[3]);
	}

	if (!item->trigger_flags || item->trigger_flags == 2) {
		r = (GetRandomControl() & 0x3F) + 192;
		g = (GetRandomControl() & 0x1F) + 96;

		if (item->item_flags[3]) {
			r = (r * item->item_flags[3]) >> 8;
			g = (g * item->item_flags[3]) >> 8;
		}

		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 10, r, g, 0);
	}

	if (item->trigger_flags == 2) {
		item->pos.x_pos += phd_sin(item->pos.y_rot + 0x8000) >> 11;
		item->pos.z_pos += phd_cos(item->pos.y_rot + 0x8000) >> 11;
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

		if (room[room_number].flags & ROOM_UNDERWATER) {
			FlashFadeR = 255;
			FlashFadeG = 128;
			FlashFadeB = 0;
			FlashFader = 32;
			KillItem(item_number);
			return;
		}

		if (item->room_number != room_number)
			ItemNewRoom(item_number, room_number);

		item->pos.y_pos = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (wibble & 7)
			TriggerFireFlame(item->pos.x_pos, item->pos.y_pos - 32, item->pos.z_pos, -1, 1);
	}

	SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SFX_DEFAULT);
}

void LaraBurn() {
	int16_t fx_number;

	if (!lara.burn && !lara.BurnGreen) {
		fx_number = CreateEffect(lara_item->room_number);

		if (fx_number != NO_ITEM) {
			effects[fx_number].object_number = FLAME;
			lara.burn = 1;
		}
	}
}

void LavaBurn(ITEM_INFO* item) {
	FLOOR_INFO* floor;
	int16_t room_number;

	if (item->hit_points >= 0 && lara.water_status != LW_FLYCHEAT) {
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, 32000, item->pos.z_pos, &room_number);

		if (item->floor == GetHeight(floor, item->pos.x_pos, 32000, item->pos.z_pos)) {
			item->hit_status = 1;
			item->hit_points = -1;
			LaraBurn();
		}
	}
}

int32_t TestBoundsCollideTeethSpikes(ITEM_INFO* item) {
	int16_t* bounds;
	int32_t x, y, z, rad, xMin, xMax, zMin, zMax;

	if (item->trigger_flags & 8) {
		x = item->pos.x_pos & ~0x3FF | 0x200;
		z = (item->pos.z_pos + SPxzoffs[item->trigger_flags & 7]) & ~0x3FF | 0x200;
	} else {
		x = (item->pos.x_pos - SPxzoffs[item->trigger_flags & 7]) & ~0x3FF | 0x200;
		z = item->pos.z_pos & ~0x3FF | 0x200;
	}

	if (item->trigger_flags & 1)
		rad = 300;
	else
		rad = 480;

	y = item->pos.y_pos + SPDETyoffs[item->trigger_flags & 7];
	bounds = GetBestFrame(lara_item);

	if (lara_item->pos.y_pos + bounds[2] > y || lara_item->pos.y_pos + bounds[3] < y - 900)
		return 0;

	xMin = lara_item->pos.x_pos + bounds[0];
	xMax = lara_item->pos.x_pos + bounds[1];
	zMin = lara_item->pos.z_pos + bounds[4];
	zMax = lara_item->pos.z_pos + bounds[5];
	return xMin <= x + rad && xMax >= x - rad && zMin <= z + rad && zMax >= z - rad;
}

const int32_t MAX_ROLLING_BALL_VALID_ROOMS = 22;

int32_t GetRollingBallRooms(ITEM_INFO* item, int16_t* valid_rooms) {
	int16_t* doors;
	int32_t j;
	int16_t room_count;

	room_count = 1;
	valid_rooms[0] = item->room_number;
	doors = room[item->room_number].door;

	if (doors) {
		for (int32_t i = *doors++; i > 0; i--, doors += 16) {
			for (j = 0; j < room_count; j++) {
				if (valid_rooms[j] == *doors)
					break;
			}

			if (j == room_count) {
				valid_rooms[room_count] = *doors;
				room_count++;
			}
		}
	}

	return room_count;
}

void RollingBallBaddieCollision(ITEM_INFO* rolling_ball, int16_t* valid_rooms, int32_t valid_room_count) {
	ITEM_INFO* item;
	OBJECT_INFO* obj;
	int32_t dx, dy, dz;
	int16_t item_number;

	for (int32_t i = 0; i < valid_room_count; i++) {
		for (item_number = room[valid_rooms[i]].item_number; item_number != NO_ITEM; item_number = item->next_item) {
			item = &items[item_number];

			if (item->collidable && item->status != ITEM_INVISIBLE && item != lara_item && item != rolling_ball) {
				obj = &objects[item->object_number];

				if (obj->collision && obj->intelligent) {
					dx = rolling_ball->pos.x_pos - item->pos.x_pos;
					dy = rolling_ball->pos.y_pos - item->pos.y_pos;
					dz = rolling_ball->pos.z_pos - item->pos.z_pos;

					if (dx > -2048 && dx < 2048 && dz > -2048 && dz < 2048 && dy > -2048 && dy < 2048) {
						if (TestBoundsCollide(item, rolling_ball, 550)) {   // 0x226 (0x467DBA; 500 until log 1054)
							DoLotsOfBlood(item->pos.x_pos, rolling_ball->pos.y_pos - 256, item->pos.z_pos, (GetRandomControl() & 3) + 8,
							              rolling_ball->pos.y_rot, item->room_number, 3);
							item->hit_points = 0;
						}
					}
				}
			}
		}
	}

	return;
}

void RollingBallCollideStaticObjects(int32_t x, int32_t y, int32_t z, int32_t height, int16_t *valid_rooms, int32_t valid_room_count) {
	MESH_INFO* mesh;
	STATIC_INFO* sinfo;
	ROOM_INFO* r;
	PHD_VECTOR pos;
	int32_t j;
	static int32_t RollingBallBounds[6] = { 0, 0, 0, 0, 0, 0 };
	static int32_t CollidedStaticBounds[6] = { 0, 0, 0, 0, 0, 0 };

	pos.x = x;
	pos.y = y;
	pos.z = z;
	RollingBallBounds[0] = x + CLICK_SIZE;
	RollingBallBounds[1] = x - CLICK_SIZE;
	RollingBallBounds[2] = y;
	RollingBallBounds[3] = y - height;
	RollingBallBounds[4] = z + CLICK_SIZE;
	RollingBallBounds[5] = z - CLICK_SIZE;

	int32_t i = 0;
	for (int32_t i = 0; i < valid_room_count; i++) {
		r = &room[valid_rooms[i]];
		mesh = r->mesh;

		for (j = r->num_meshes; j > 0; j--, mesh++) {
			sinfo = &static_objects[mesh->static_number];

			if (mesh->Flags & 1) {
				MOD_LEVEL_STATIC_INFO *static_info = &get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number];
				// This routine is the motorbike's BikeCollideStaticObjects, which is what
				// TRNG calls for the ball (same box: 256 to each side, 512 up, the ball's
				// room and its neighbours). A "shatter specific" static always breaks
				// (see NGShatterSpecificAllowsSweep, log 840).
				if (static_info->large_objects_can_shatter && NGShatterSpecificAllowsSweep(mesh)) {
					CollidedStaticBounds[2] = mesh->y + sinfo->y_maxc;
					CollidedStaticBounds[3] = mesh->y + sinfo->y_minc;

					if (mesh->y_rot == -0x8000) {
						CollidedStaticBounds[0] = mesh->x - sinfo->x_minc;
						CollidedStaticBounds[1] = mesh->x - sinfo->x_maxc;
						CollidedStaticBounds[4] = mesh->z - sinfo->z_minc;
						CollidedStaticBounds[5] = mesh->z - sinfo->z_maxc;
					} else if (mesh->y_rot == -0x4000) {
						CollidedStaticBounds[0] = mesh->x - sinfo->z_minc;
						CollidedStaticBounds[1] = mesh->x - sinfo->z_maxc;
						CollidedStaticBounds[4] = mesh->z + sinfo->x_maxc;
						CollidedStaticBounds[5] = mesh->z + sinfo->x_minc;
					} else if (mesh->y_rot == 0x4000) {
						CollidedStaticBounds[0] = mesh->x + sinfo->z_maxc;
						CollidedStaticBounds[1] = mesh->x + sinfo->z_minc;
						CollidedStaticBounds[4] = mesh->z - sinfo->x_minc;
						CollidedStaticBounds[5] = mesh->z - sinfo->x_maxc;
					} else {
						CollidedStaticBounds[0] = mesh->x + sinfo->x_maxc;
						CollidedStaticBounds[1] = mesh->x + sinfo->x_minc;
						CollidedStaticBounds[4] = mesh->z + sinfo->z_maxc;
						CollidedStaticBounds[5] = mesh->z + sinfo->z_minc;
					}

					if (RollingBallBounds[0] > CollidedStaticBounds[1] &&
					        RollingBallBounds[1] < CollidedStaticBounds[0] &&
					        RollingBallBounds[2] > CollidedStaticBounds[3] &&
					        RollingBallBounds[3] < CollidedStaticBounds[2] &&
					        RollingBallBounds[4] > CollidedStaticBounds[5] &&
					        RollingBallBounds[5] < CollidedStaticBounds[4]) {
						ShatterObject(0, mesh, -128, valid_rooms[i], 0);
						if (static_info->shatter_sound_id >= 0) {
							SoundEffect(static_info->shatter_sound_id, (PHD_3DPOS*)&pos, SFX_DEFAULT);
						}
						SmashedMeshRoom[SmashedMeshCount] = valid_rooms[i];
						SmashedMesh[SmashedMeshCount] = mesh;
						SmashedMeshCount++;
						mesh->Flags &= ~1;
						// A rolling ball smashing a static should fire the same
						// shatter-triggered heavy trigger as Lara shooting one
						// (control.cpp's GetTargetOnLOS) - this path never did,
						// an asymmetry that silently dropped "boulder shatters
						// pot, revealing X" style setups entirely.
						// (Log 819: no immediate NGShatterFireHeavyTriggers here any more. The
						// static is on the SmashedMesh list, and ControlPhase's stock drain
						// runs the heavy triggers of its sector once, this same frame;
						// the extra call ran them a second time.)
						NGShatterRevealNearbyContent(mesh->x, mesh->y, mesh->z, mesh->static_number, gfCurrentLevel);
					}
				}
			}
		}
		i++;
	}
}

void ControlRollingBall(int16_t item_number) {
	ITEM_INFO* item;
	uint16_t tyrot, destyrot;
	int16_t room_number, velnotadjusted;
	int32_t h, fx, fz, fh, fhf, bz, bh, bhf, rx, rh, rhf, lx, lh, lhf;

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	// TEMP DEBUG (switch repro): trace active rolling balls.
	// Value "1": sample every 15th call. Value "<id>": every call for that item.
	if (const char* dbg_ball = T4P_GETENV("T4P_DEBUG_BALL")) {
		static int32_t dbg_cnt = 0;
		int32_t dbg_filter = atoi(dbg_ball);
		if (dbg_filter > 1 ? (item_number == dbg_filter) : (++dbg_cnt % 15 == 0)) {
			fprintf(stderr, "BALL %d: pos=(%d,%d,%d) room=%d fall=%d vel=(%d,%d) ocb=%d\n",
			        item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        item->room_number, item->fallspeed,
			        item->item_flags[0], item->item_flags[1], item->trigger_flags);
			fflush(stderr);
		}
	}

	item->fallspeed += 6;
	item->pos.x_pos += item->item_flags[0] >> 5;
	item->pos.y_pos += item->fallspeed;
	item->pos.z_pos += item->item_flags[1] >> 5;
	room_number = item->room_number;
	h = GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) - 512;

	if (item->pos.y_pos > h) {
		if (abs(item->fallspeed) > 16) {
			fz = phd_sqrt(SQUARE(camera.pos.x - item->pos.x_pos) + SQUARE(camera.pos.y - item->pos.y_pos) + SQUARE(camera.pos.z - item->pos.z_pos));

			// NGLE: This flag silences the RollingBall.
			if (!(item->trigger_flags & 0x01) || !global_info->trng_rollingball_extended_ocb) {
				if (fz < 0x4000)
					camera.bounce = -(((0x4000 - fz) * abs(item->fallspeed)) >> W2V_SHIFT);

				SoundEffect(SFX_BOULDER_FALL, &item->pos, SFX_DEFAULT);
			}
		}

		if (item->pos.y_pos - h < 512)
			item->pos.y_pos = h;

		if (item->fallspeed > 64)
			item->fallspeed = -(item->fallspeed >> 2);
		else {
			if (abs(item->speed) <= 512 || GetRandomControl() & 0x1F)
				item->fallspeed = 0;
			else
				item->fallspeed = -(GetRandomControl() % (item->speed >> 3));
		}
	}

	fx = item->pos.x_pos;
	fz = item->pos.z_pos + 128;
	bz = item->pos.z_pos - 128;
	rx = item->pos.x_pos + 128;
	lx = item->pos.x_pos - 128;
	fh = GetHeight(GetFloor(fx, item->pos.y_pos, fz, &room_number), fx, item->pos.y_pos, fz) - 512;
	bh = GetHeight(GetFloor(fx, item->pos.y_pos, bz, &room_number), fx, item->pos.y_pos, bz) - 512;
	rh = GetHeight(GetFloor(rx, item->pos.y_pos, bz + 128, &room_number), rx, item->pos.y_pos, bz + 128) - 512;
	lh = GetHeight(GetFloor(lx, item->pos.y_pos, bz + 128, &room_number), lx, item->pos.y_pos, bz + 128) - 512;
	fx = item->pos.x_pos;
	fz = item->pos.z_pos + 512;
	bz = item->pos.z_pos - 512;
	rx = item->pos.x_pos + 512;
	lx = item->pos.x_pos - 512;
	fhf = GetHeight(GetFloor(fx, item->pos.y_pos, fz, &room_number), fx, item->pos.y_pos, fz) - HALF_BLOCK_SIZE;
	bhf = GetHeight(GetFloor(fx, item->pos.y_pos, bz, &room_number), fx, item->pos.y_pos, bz) - HALF_BLOCK_SIZE;
	rhf = GetHeight(GetFloor(rx, item->pos.y_pos, bz + HALF_BLOCK_SIZE, &room_number), rx, item->pos.y_pos, bz + HALF_BLOCK_SIZE) - HALF_BLOCK_SIZE;
	lhf = GetHeight(GetFloor(lx, item->pos.y_pos, bz + HALF_BLOCK_SIZE, &room_number), lx, item->pos.y_pos, bz + HALF_BLOCK_SIZE) - HALF_BLOCK_SIZE;

	if (item->pos.y_pos - h > -CLICK_SIZE || item->pos.y_pos - fhf >= HALF_BLOCK_SIZE || item->pos.y_pos - rhf >= HALF_BLOCK_SIZE ||
	        item->pos.y_pos - bhf >= HALF_BLOCK_SIZE || item->pos.y_pos - lhf >= HALF_BLOCK_SIZE) {
		velnotadjusted = 0;

		if (fh - h <= CLICK_SIZE) {
			if (fhf - h < -BLOCK_SIZE || fh - h < -CLICK_SIZE) {
				if (item->item_flags[1] <= 0) {
					if (!item->item_flags[1] && item->item_flags[0])
						item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				} else {
					item->item_flags[1] = -item->item_flags[1] >> 1;
					item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				}
			} else if (fh == h)
				velnotadjusted++;
			else
				item->item_flags[1] += int16_t((fh - h) >> 1);
		}

		if (bh - h > 256)
			velnotadjusted++;
		else if (bhf - h < -BLOCK_SIZE || bh - h < -CLICK_SIZE) {
			if (item->item_flags[1] >= 0) {
				if (!item->item_flags[1] && item->item_flags[0])
					item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
			} else {
				item->item_flags[1] = -item->item_flags[1] >> 1;
				item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
			}
		} else if (bh == h)
			velnotadjusted++;
		else
			item->item_flags[1] -= (int16_t)((bh - h) >> 1);

		if (velnotadjusted == 2) {
			if (abs(item->item_flags[1]) <= QUARTER_CLICK_SIZE)
				item->item_flags[1] = 0;
			else
				item->item_flags[1] -= item->item_flags[1] >> 6;
		}

		velnotadjusted = 0;

		if (lh - h <= CLICK_SIZE) {
			if (lhf - h < -BLOCK_SIZE || lh - h < -CLICK_SIZE) {
				if (item->item_flags[0] >= 0) {
					if (!item->item_flags[0] && item->item_flags[1])
						item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				} else {
					item->item_flags[0] = -item->item_flags[0] >> 1;
					item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				}
			} else if (lh == h)
				velnotadjusted++;
			else
				item->item_flags[0] -= (int16_t)((lh - h) >> 1);
		}

		if (rh - h <= CLICK_SIZE) {
			if (rhf - h < -BLOCK_SIZE || rh - h < -CLICK_SIZE) {
				if (item->item_flags[0] <= 0) {
					if (!item->item_flags[0] && item->item_flags[1])
						item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				} else {
					item->item_flags[0] = -item->item_flags[0] >> 1;
					item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				}
			} else if (rh == h)
				velnotadjusted++;
			else
				item->item_flags[0] += (int16_t)((rh - h) >> 1);
		}

		if (velnotadjusted == 2) {
			if (abs(item->item_flags[0]) <= QUARTER_CLICK_SIZE)
				item->item_flags[0] = 0;
			else
				item->item_flags[0] -= item->item_flags[0] >> 6;
		}
	}

	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (item->room_number != room_number)
		ItemNewRoom(item_number, room_number);

	if (item->item_flags[0] > 3072)
		item->item_flags[0] = 3072;
	else if (item->item_flags[0] < -3072)
		item->item_flags[0] = -3072;

	if (item->item_flags[1] > 3072)
		item->item_flags[1] = 3072;
	else if (item->item_flags[1] < -3072)
		item->item_flags[1] = -3072;

	tyrot = item->pos.y_rot;

	if (item->item_flags[1] || item->item_flags[0])
		destyrot = uint16_t(phd_atan(item->item_flags[1], item->item_flags[0]));
	else
		destyrot = item->pos.y_rot;

	if (tyrot != destyrot) {
		if (((destyrot - tyrot) & 0x7FFF) >= HALF_BLOCK_SIZE) {
			if (destyrot <= tyrot || destyrot - tyrot >= 0x8000)
				item->pos.y_rot = tyrot - HALF_BLOCK_SIZE;
			else
				item->pos.y_rot = tyrot + HALF_BLOCK_SIZE;
		} else
			item->pos.y_rot = destyrot;
	}

	item->pos.x_rot -= (abs(item->item_flags[0]) + abs(item->item_flags[1])) >> 1;
	GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	TestTriggers(trigger_index, true, 0);

	// T4Plus: test for either NGLE extended OCB or TREP smash and kill setting.
	bool always_smash_and_kill = get_game_mod_level_misc_info(gfCurrentLevel)->enable_smashing_and_killing_rolling_balls;
	if (global_info->trng_rollingball_extended_ocb || always_smash_and_kill) {
		// TRNG's patch 0x5F asks the two OCB bits only while the ball has a speed
		// (0x100d5b16: item_flags[0] | item_flags[1]); a ball at rest neither kills
		// nor breaks. TREP's "smash and kill" setting is not TRNG's and keeps its rule.
		const bool ocb_bits = global_info->trng_rollingball_extended_ocb && (item->item_flags[0] || item->item_flags[1]);
		const bool ocb_kill = ocb_bits && (item->trigger_flags & 0x02);
		const bool ocb_shatter = ocb_bits && (item->trigger_flags & 0x10);
		if (ocb_kill || ocb_shatter || always_smash_and_kill) {
			int16_t valid_rooms[MAX_ROLLING_BALL_VALID_ROOMS];
			int32_t valid_room_count = GetRollingBallRooms(item, valid_rooms);

			// Enemy collision
			if (ocb_kill || always_smash_and_kill) {
				RollingBallBaddieCollision(item, valid_rooms, valid_room_count);
			}

			// Shatter object collision
			if (ocb_shatter || always_smash_and_kill) {
				RollingBallCollideStaticObjects(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 512, valid_rooms, valid_room_count);
			}
		}

		if (global_info->trng_rollingball_extended_ocb) {
			// Water Splash (TODO)
			if (item->trigger_flags & 0x20) {

			}

			// NGLE: can activate regular triggers with this OCB code.
			if (item->trigger_flags & 0x40) {
				// Levels park silent balls (OCB 0x41) in sealed rooms so they
				// roll over condition triggers forever, which is how they poll
				// a condition every frame. That makes "which ball is standing
				// on which sector, and since when" the whole story when such a
				// condition fires at the wrong moment.
				if (T4P_GETENV("T4P_DEBUG_MOVE_ACTIONS")) {
					fprintf(stderr, "BALLPOLL: gc=%u ball=%d room=%d sector=(%d,%d) pos=(%d,%d,%d) ocb=%d vel=(%d,%d) fall=%d\n",
					        (uint32_t)GlobalCounter, item_number, (int32_t)item->room_number,
					        item->pos.x_pos >> 10, item->pos.z_pos >> 10,
					        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
					        (int32_t)item->trigger_flags, item->item_flags[0], item->item_flags[1],
					        item->fallspeed);
					fflush(stderr);
				}
				// TRNG's own wrapper around this call, transcribed from
				// Tomb_NextGeneration.dll 0x100D5AC5:
				//
				//     mov  byte [0x101D7E75], 1   ; "a BALL is firing these"
				//     mov  eax, 0x80DF04
				//     movzx ecx, word [eax]       ; save FlagsLara/FlagsLara2
				//     push ecx
				//     push 0 / push 0 / push trigger_index
				//     call 0x44A1F0               ; TestTriggers(data, 0, 0)
				//     mov  eax, 0x80DF04
				//     pop  ecx
				//     mov  word [eax], cx         ; restore
				//     mov  byte [0x101D7E75], 0
				//
				// Both halves matter and neither is redundant. The MARKER stops
				// TestTriggers clearing (and re-deriving) Lara's floor state for
				// a caller that is not Lara - TRNG hooks all three sites, see
				// control.cpp. The save/restore additionally puts back the word
				// that holds CanMonkeySwing / Unused2 / OnBeetleFloor, so that
				// anything the trigger list itself does to them is undone too.
				// climb_status (0x80DECE) is a separate global and is covered by
				// the marker alone, exactly as in the DLL.
				uint16_t saved_monkey = lara.CanMonkeySwing;
				uint16_t saved_unused2 = lara.Unused2;
				uint16_t saved_beetle = lara.OnBeetleFloor;

				ng_rollingball_firing_triggers = true;
				TestTriggers(trigger_index, false, 0);
				ng_rollingball_firing_triggers = false;

				lara.CanMonkeySwing = saved_monkey;
				lara.Unused2 = saved_unused2;
				lara.OnBeetleFloor = saved_beetle;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// TRNG pushable rolling ball (ROLLINGBALL OCB bit 4 = RB_PUSHING_ACTIVATION,
// bit 8 = RB_PUSHING_MULTIPLE): Lara walks up to a boulder, presses ACTION and
// shoves it into motion with the big-pushable-button animation.
//
// The reach test below is transcribed from Tomb_NextGeneration.dll
// (collision hook 0x100d5b7e -> the push attempt at 0x100c5e64). It is NOT a
// TestLaraPosition box - TRNG projects a point `Distance` units ahead of Lara
// along her facing and requires the ball to sit within a click of it
// horizontally, with a HALF-BLOCK vertical window measured against the ball's
// CENTRE (item->pos.y_pos + 512), not its origin:
//
//     px = lara.x + Distance * sin(lara.y_rot)
//     pz = lara.z + Distance * cos(lara.y_rot)
//     |px - ball.x| <= 128 && |lara.y - (ball.y + 512)| <= 512 && |pz - ball.z| <= 128
//
// The port previously used an invented box { -700,700, -512,512, -700,700 }
// measured against the ball's ORIGIN. A rolling ball's origin sits 512 above
// the floor it rests on, so Lara standing on that same floor is always ~640
// below it - outside a +-512 window. The test could therefore never pass for a
// ball standing on Lara's own floor, which is every pushable ball there is:
// TRBiohazard "The Castle - Lowerfloors" room 190 (items 589/590, OCB 4)
// measured Lara at y 6400 against a ball at y 5760, i.e. dy 640 vs a 512
// bound, and the push was simply dead.
//
// The customize record CUST_ROLLINGBALL_PUSHING can override all seven
// numbers; no installed level uses it, so the DLL's own defaults are used
// here. They come from the customize-defaults initialiser at 0x100ba3f3,
// which writes the StrRollingPush block at +0x0a of the customize struct
// (0x104c54c8): Animation 316, AnimFallito 120, FrameStartPush 20,
// FrameStartActivation 50, Distance 600, FrameInvulnerabile 30, Speed 6.
// ---------------------------------------------------------------------------

// Tomb_NextGeneration.h "costanti per ocb di rollingball".
#define NG_RB_OCB_SILENT              0x0001
#define NG_RB_OCB_KILL_ENEMIES        0x0002
#define NG_RB_OCB_PUSHING_ACTIVATION  0x0004
#define NG_RB_OCB_PUSHING_MULTIPLE    0x0008
#define NG_RB_OCB_DESTROY_SHATTERS    0x0010
#define NG_RB_OCB_CHECK_WATER         0x0020
#define NG_RB_OCB_ENABLE_TRIGGERS     0x0040

// The values are TRNG's defaults; a level's Customize=CUST_ROLLINGBALL_PUSHING
// replaces them (log 802 - Mists of Avalon's level 5 reaches 650).
#define NG_RB_PUSH_ANIM             NGCustRollingBallPush(1, LARA_ANIM_BLOCKSWITCH) // 316 - "PushAnim"
#define NG_RB_PUSH_FAILED_ANIM      NGCustRollingBallPush(2, LARA_ANIM_PPREADY)     // 120 - "FailedAnim"
#define NG_RB_PUSH_FRAME_MOVING     NGCustRollingBallPush(3, 20)  // ball follows Lara passively from here
#define NG_RB_PUSH_FRAME_ACTIVATION NGCustRollingBallPush(4, 50)  // ball is launched from here
#define NG_RB_PUSH_DISTANCE         NGCustRollingBallPush(0, 600) // Lara-to-ball-centre reach
#define NG_RB_PUSH_INVULN_FRAMES    ((uint32_t)NGCustRollingBallPush(5, 30))  // grace after the push animation
#define NG_RB_PUSH_SPEED            NGCustRollingBallPush(6, 6)   // passive move per frame

// Set while Lara is playing the push animation, then counted down, so the ball
// she just shoved cannot crush her at point blank range. TRNG does the same in
// two places: its kill hook returns early when Lara's animation IS the push
// animation (0x100d5b6a), and CUST_ROLLINGBALL_PUSHING's FrameInvulnerabile
// covers the frames just after it.
static uint32_t ng_rollingball_push_invulnerable_until = 0;

static bool NGRollingBallPushInvulnerable(void) {
	if (lara_item->anim_number == NG_RB_PUSH_ANIM)
		return true;

	// GlobalCounter restarts on a level change, so an expiry set in the last
	// level would otherwise still be "in the future". Only honour a deadline
	// that is within the window it was set from.
	uint32_t now = (uint32_t)GlobalCounter;
	return now < ng_rollingball_push_invulnerable_until &&
	       ng_rollingball_push_invulnerable_until - now <= NG_RB_PUSH_INVULN_FRAMES;
}

// DLL 0x100c5e8d: the point Distance units ahead of Lara must land on the ball.
static bool NGRollingBallPushInReach(ITEM_INFO* item, ITEM_INFO* l) {
	int32_t px = l->pos.x_pos + ((NG_RB_PUSH_DISTANCE * phd_sin(l->pos.y_rot)) >> W2V_SHIFT);
	int32_t pz = l->pos.z_pos + ((NG_RB_PUSH_DISTANCE * phd_cos(l->pos.y_rot)) >> W2V_SHIFT);

	return abs(px - item->pos.x_pos) <= CLICK_SIZE &&
	       abs(l->pos.y_pos - (item->pos.y_pos + HALF_BLOCK_SIZE)) <= HALF_BLOCK_SIZE &&
	       abs(pz - item->pos.z_pos) <= CLICK_SIZE;
}

// DLL 0x100c5ca6: one block beyond the ball, along Lara's facing, must be
// clear. Anything else standing there blocks the shove - except a HAMMER or a
// TWOBLOCK_PLATFORM, which the DLL skips by slot number.
static bool NGRollingBallPushBlocked(ITEM_INFO* item, int16_t angle) {
	ITEM_INFO** itemlist = (ITEM_INFO**)&tsv_buffer[0];

	int32_t saved_x = item->pos.x_pos;
	int32_t saved_z = item->pos.z_pos;
	item->pos.x_pos += (BLOCK_SIZE * phd_sin(angle)) >> W2V_SHIFT;
	item->pos.z_pos += (BLOCK_SIZE * phd_cos(angle)) >> W2V_SHIFT;
	int32_t count = GetCollidedObjects(item, HALF_BLOCK_SIZE, 1, itemlist, NULL, 0);
	item->pos.x_pos = saved_x;
	item->pos.z_pos = saved_z;

	for (int32_t i = 0; i < count && itemlist[i]; i++) {
		if (itemlist[i] == item)
			continue;
		if (itemlist[i]->object_number == HAMMER || itemlist[i]->object_number == TWOBLOCK_PLATFORM)
			continue;
		return true;
	}

	return false;
}

void RollingBallPush(int16_t item_number, ITEM_INFO* l) {
	ITEM_INFO* item;
	item = &items[item_number];

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
	if (!global_info->trng_rollingball_extended_ocb)
		return;

	// T4P_DEBUG_RBPUSH - one line per collision call with every term of the
	// reach test. "Lara is standing right there and nothing happens" is the
	// only symptom this feature has, and the test is three inequalities.
	if (T4P_GETENV("T4P_DEBUG_RBPUSH")) {
		int32_t px = l->pos.x_pos + ((NG_RB_PUSH_DISTANCE * phd_sin(l->pos.y_rot)) >> W2V_SHIFT);
		int32_t pz = l->pos.z_pos + ((NG_RB_PUSH_DISTANCE * phd_cos(l->pos.y_rot)) >> W2V_SHIFT);
		fprintf(stderr, "RBPUSH: item=%d ocb=%#x flags=%#x ball=(%d,%d,%d) lara=(%d,%d,%d) yrot=%d "
		        "probe=(%d,%d) dx=%d dy=%d dz=%d action=%d gun=%d anim=%d state=%d vel=(%d,%d) reach=%d\n",
		        (int32_t)item_number, item->trigger_flags, item->flags,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->pos.y_rot, px, pz,
		        abs(px - item->pos.x_pos), abs(l->pos.y_pos - (item->pos.y_pos + HALF_BLOCK_SIZE)),
		        abs(pz - item->pos.z_pos), (int32_t)((input & IN_ACTION) != 0), lara.gun_status,
		        l->anim_number, l->current_anim_state, item->item_flags[0], item->item_flags[1],
		        (int32_t)NGRollingBallPushInReach(item, l));
		fflush(stderr);
	}

	// Lara is mid-shove: carry the ball with her, then launch it. Between
	// FrameStartPush and FrameStartActivation the ball is moved passively at
	// SpeedPushing per frame; from FrameStartActivation it gets the velocity
	// that ControlRollingBall reads out of item_flags[0]/[1].
	if (lara.GeneralPtr == item_number) {
		if (l->anim_number == NG_RB_PUSH_ANIM) {
			ng_rollingball_push_invulnerable_until = (uint32_t)GlobalCounter + NG_RB_PUSH_INVULN_FRAMES;
			int16_t quadrant = uint16_t(l->pos.y_rot + 0x2000) / 0x4000;

			if (l->frame_number >= anims[l->anim_number].frame_base + NG_RB_PUSH_FRAME_MOVING &&
			    l->frame_number < anims[l->anim_number].frame_base + NG_RB_PUSH_FRAME_ACTIVATION) {
				switch (quadrant) {
					case NORTH:
						item->pos.z_pos += NG_RB_PUSH_SPEED;
						break;
					case EAST:
						item->pos.x_pos += NG_RB_PUSH_SPEED;
						break;
					case SOUTH:
						item->pos.z_pos -= NG_RB_PUSH_SPEED;
						break;
					case WEST:
						item->pos.x_pos -= NG_RB_PUSH_SPEED;
						break;
				}
			} else if (l->frame_number >= anims[l->anim_number].frame_base + NG_RB_PUSH_FRAME_ACTIVATION) {
				switch (quadrant) {
					case NORTH:
						if (item->item_flags[1] <= 64)
							item->item_flags[1] = 64;
						item->item_flags[1] += NG_RB_PUSH_SPEED << 1;
						break;
					case EAST:
						if (item->item_flags[0] <= 64)
							item->item_flags[0] = 64;
						item->item_flags[0] += NG_RB_PUSH_SPEED << 1;
						break;
					case SOUTH:
						if (item->item_flags[1] >= -64)
							item->item_flags[1] = -64;
						item->item_flags[1] -= NG_RB_PUSH_SPEED << 1;
						break;
					case WEST:
						if (item->item_flags[0] >= -64)
							item->item_flags[0] = -64;
						item->item_flags[0] -= NG_RB_PUSH_SPEED << 1;
						break;
				}
			}
		} else {
			lara.GeneralPtr = NULL;
		}
	}

	// DLL 0x100d5b7e: the ball must carry one of the two pushing OCB bits and
	// must not already be rolling (item_flags[0]/[1] are its velocity).
	if (!(item->trigger_flags & (NG_RB_OCB_PUSHING_ACTIVATION | NG_RB_OCB_PUSHING_MULTIPLE)))
		return;
	if (item->item_flags[0] || item->item_flags[1])
		return;

	if (lara.GeneralPtr == item_number)
		return;
	if (!(input & IN_ACTION) || lara.gun_status != LG_NO_ARMS ||
	    l->current_anim_state != AS_STOP || l->anim_number != LARA_ANIM_BREATH)
		return;

	// RB_PUSHING_ACTIVATION is one-shot: once the ball's trigger code bits are
	// all set it has been used up. RB_PUSHING_MULTIPLE has no such gate.
	if ((item->trigger_flags & NG_RB_OCB_PUSHING_ACTIVATION) && (item->flags & IFL_CODEBITS) == IFL_CODEBITS)
		return;

	if (!NGRollingBallPushInReach(item, l))
		return;

	// 0x100c5f65: a ball within reach is the item Lara uses, pushed or not (log 1206).
	NGStoreItemIndexUsedByLara(item_number);

	if (NGRollingBallPushBlocked(item, l->pos.y_rot)) {
		// Nowhere for the ball to go: Lara leans into it and gives up.
		l->anim_number = NG_RB_PUSH_FAILED_ANIM;
		l->frame_number = anims[l->anim_number].frame_base;
		l->current_anim_state = anims[l->anim_number].current_anim_state;
		l->goal_anim_state = AS_STOP;
		lara.IsMoving = 0;
		lara.head_y_rot = 0;
		lara.head_x_rot = 0;
		lara.torso_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.gun_status = LG_HANDS_BUSY;
		return;
	}

	l->current_anim_state = AS_SWITCHON;
	l->anim_number = NG_RB_PUSH_ANIM;
	item->goal_anim_state = 0;

	l->goal_anim_state = AS_STOP;
	l->frame_number = anims[l->anim_number].frame_base;
	lara.IsMoving = 0;
	lara.head_y_rot = 0;
	lara.head_x_rot = 0;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	lara.gun_status = LG_HANDS_BUSY;
	lara.GeneralPtr = item_number;
	ng_rollingball_push_invulnerable_until = (uint32_t)GlobalCounter + NG_RB_PUSH_INVULN_FRAMES;

	T4PlusActivateItem(item_number, false);
}

void RollingBallCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	// Tomb4Plus
	if (lara.water_status == LW_FLYCHEAT) {
		return;
	}

	ITEM_INFO* item;

	item = &items[item_number];

	// NGLE
	RollingBallPush(item_number, lara_item);

	if (!TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l))
		return;

	// TRNG (0x100d5b6a) skips the crush while Lara's animation IS the push
	// animation, and CUST_ROLLINGBALL_PUSHING's FrameInvulnerabile covers the
	// frames right after it - without that a ball shoved from a standstill
	// kills Lara on the frame it starts moving, since she is standing against
	// it.
	if (TriggerActive(item) && (item->item_flags[0] || item->fallspeed) &&
	    !(get_game_mod_global_info()->trng_rollingball_extended_ocb && NGRollingBallPushInvulnerable())) {
		lara_item->anim_number = LARA_ANIM_RBALL_DEATH;
		lara_item->frame_number = anims[LARA_ANIM_RBALL_DEATH].frame_base;
		lara_item->current_anim_state = AS_DEATH;
		lara_item->goal_anim_state = AS_DEATH;
		lara_item->gravity_status = 0;
	} else
		ObjectCollision(item_number, l, coll);
}

// ---------------------------------------------------------------------------
// FLEP "classic rolling ball" (TR1/2/3-style animated boulder)
//
// Plugin_FLEP's AssignSlot ObjType 22..37 turn an otherwise-inert EXTRA slot
// into a classic rolling ball (its rollingball_object[16] table). This is NOT
// the TR4 rolling ball above (ControlRollingBall / slot 130): the classic one
// is animation-driven -- it rolls forward at its rolling animation's velocity
// in the direction it faces, falls under gravity down slopes, and when it meets
// a wall or a low ceiling plays its smash animation (which ends in ACMD_KILL).
// AnotherBloodyChristmas L3 "Cartin' Around The Christmas Trees" uses one as
// the barrel Lara kicks (SWITCH_TYPE5 -> GlobalTrigger activates the ball).
//
// Transcribed from the readable C source embedded in the level's patches.dll
// (FLEP InitialiseRollingBall / RollingBallControl / RollingBallCollision).
//
// SAVEGAMES: position, flags and animation, the three save bits FLEP's source
// sets, since log 1312. Until then the slot had none: a ball that had been set
// going stood at its start again after a load, and its record - a bare word - put
// Windows' reader, which expects the three, out of step (and the port's with a
// savegame of Windows). A file with such a record is told by trying
// (NGFlepRollingBallsUsePre1312Bits, RestoreLevelData).
// ---------------------------------------------------------------------------

void InitialiseClassicRollingBall(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	GAME_VECTOR* pos = (GAME_VECTOR*)game_malloc(sizeof(GAME_VECTOR));
	item->data = pos;
	pos->x = item->pos.x_pos;
	pos->y = item->pos.y_pos;
	pos->z = item->pos.z_pos;
	pos->room_number = item->room_number;
}

void ClassicRollingBallControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	if (item->status == ITEM_ACTIVE) {
		// Already smashing (hit a wall): just play the smash -> KILL animation.
		if (item->goal_anim_state == 2) {
			AnimateItem(item);
			return;
		}

		int16_t room_number = item->room_number;
		FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		int32_t oldy = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (item->pos.y_pos >= oldy) {
			if (!item->current_anim_state)
				item->goal_anim_state = 1;
		} else if (!item->gravity_status) {
			item->fallspeed = -10;
			item->gravity_status = 1;
		}

		int32_t oldx = item->pos.x_pos;
		int32_t oldz = item->pos.z_pos;
		AnimateItem(item);

		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (item->room_number != room_number) {
			// OCB bit 0x20: splash when the ball rolls from a dry room into water.
			if (item->trigger_flags & 0x20 && room[room_number].flags & ROOM_UNDERWATER &&
			    !(room[item->room_number].flags & ROOM_UNDERWATER)) {
				int16_t fallspeed = item->fallspeed;
				item->fallspeed = 400;
				Splash(item);
				item->fallspeed = fallspeed;
			}

			ItemNewRoom(item_number, room_number);
		}

		TestTriggers(trigger_index, true, 0);

		if (item->pos.y_pos >= item->floor - 256) {
			item->gravity_status = 0;
			item->fallspeed = 0;
			item->pos.y_pos = item->floor;

			// OCB bit 0x1 silences the ball; otherwise it shakes the camera when near.
			if (!(item->trigger_flags & 0x1)) {
				int32_t dx = camera.mike_pos.x - item->pos.x_pos;
				int32_t dz = camera.mike_pos.z - item->pos.z_pos;

				if (abs(dx) < 32000 && abs(dz) < 32000) {
					int32_t dist = phd_sqrt(SQUARE(dx) + SQUARE(dz));
					if (dist < 10240)
						camera.bounce = 40 * (dist - 10240) / 10240;
				}
			}
		}

		// Probe one ball-radius ahead in the facing direction: if a wall floor is
		// higher than the ball or a ceiling lower than its top, stop and smash.
		int16_t* bounds = GetBoundsAccurate(item);
		int32_t reach = bounds[5];
		int32_t height = bounds[3] - bounds[2];
		int32_t x = item->pos.x_pos + ((reach * phd_sin(item->pos.y_rot)) >> W2V_SHIFT);
		int32_t z = item->pos.z_pos + ((reach * phd_cos(item->pos.y_rot)) >> W2V_SHIFT);
		floor = GetFloor(x, item->pos.y_pos, z, &room_number);
		int32_t h = GetHeight(floor, x, item->pos.y_pos, z);
		room_number = item->room_number;
		floor = GetFloor(x, item->pos.y_pos - height, z, &room_number);
		int32_t c = GetCeiling(floor, x, item->pos.y_pos - height, z);

		if (h < item->pos.y_pos || c > item->pos.y_pos - height) {
			item->pos.x_pos = oldx;
			item->pos.z_pos = oldz;

			if (item->pos.y_pos < item->floor)
				return;

			item->goal_anim_state = 2;
			item->pos.y_pos = oldy;
			item->fallspeed = 0;
			item->speed = 0;
			item->touch_bits = 0;
		}
	} else if (item->status == ITEM_DEACTIVATED && !TriggerActive(item)) {
		// Smash animation reached ACMD_KILL (status -> DEACTIVATED): reset the ball
		// to the origin captured at InitialiseClassicRollingBall and stand down.
		item->status = ITEM_INACTIVE;
		GAME_VECTOR* pos = (GAME_VECTOR*)item->data;
		item->pos.x_pos = pos->x;
		item->pos.y_pos = pos->y;
		item->pos.z_pos = pos->z;

		if (item->room_number != pos->room_number)
			ItemNewRoom(item_number, pos->room_number);

		OBJECT_INFO* obj = &objects[item->object_number];
		item->anim_number = obj->anim_index;
		item->frame_number = anims[item->anim_number].frame_base;
		item->current_anim_state = anims[item->anim_number].current_anim_state;
		item->goal_anim_state = item->current_anim_state;
		RemoveActiveItem(item_number);
	}
}

void ClassicRollingBallCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];

	if (item->status == ITEM_ACTIVE) {
		if (!TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l))
			return;

		// FLEP's ball squashes Lara on ANY grounded contact, which instakills the
		// kicker: the switch-driven "kick a barrel" gag activates the ball right as
		// Lara's follow-through lunges into its spawn, and the ball rolls AWAY from
		// her (she is behind it). A boulder rolling away cannot run her over -- kill
		// only when Lara is in the ball's forward path. `forward` is the component
		// of the ball->Lara vector along the ball's heading (its travel direction):
		// > 0 means Lara is ahead of the rolling ball, <= 0 means beside or behind.
		int32_t forward = ((l->pos.x_pos - item->pos.x_pos) * phd_sin(item->pos.y_rot) +
		                   (l->pos.z_pos - item->pos.z_pos) * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

		if (l->gravity_status) {
			// Lara airborne: shove her aside, hurt her, spray blood at the contact.
			if (coll->enable_baddie_push)
				ItemPushLara(item, l, coll, coll->enable_spaz, 1);

			l->hit_points -= 100;
			int32_t x = l->pos.x_pos - item->pos.x_pos;
			int32_t y = l->pos.y_pos - item->pos.y_pos + 162;
			int32_t z = l->pos.z_pos - item->pos.z_pos;
			int32_t d = phd_sqrt(SQUARE(x) + SQUARE(y) + SQUARE(z));

			if (d < 512)
				d = 512;

			x = item->pos.x_pos + 512 * x / d;
			y = item->pos.y_pos + 512 * y / d - 512;
			z = item->pos.z_pos + 512 * z / d;
			DoBloodSplat(x, y, z, item->speed, item->pos.y_rot, item->room_number);
		} else if (forward <= 0) {
			// Lara grounded but not in the ball's path (she just kicked it, so she
			// is behind it): keep the ball a solid object that nudges her clear as
			// it rolls off, rather than squashing her.
			ObjectCollision(item_number, l, coll);
		} else {
			// Lara on the ground and in the ball's path: the classic squash death.
			l->hit_status = 1;

			if (l->hit_points <= 0)
				return;

			l->hit_points = -1;
			l->pos.x_rot = 0;
			l->pos.y_rot = item->pos.y_rot;
			l->pos.z_rot = 0;
			l->anim_number = LARA_ANIM_RBALL_DEATH;
			l->frame_number = anims[LARA_ANIM_RBALL_DEATH].frame_base;
			l->current_anim_state = AS_SPECIAL;
			l->goal_anim_state = AS_SPECIAL;
			camera.flags = 1;
			camera.target_angle = 30940;
			camera.target_elevation = -4550;

			for (int32_t i = 0; i < 15; i++) {
				int32_t x = l->pos.x_pos + (GetRandomControl() - 0x4000) / 256;
				int32_t y = l->pos.y_pos - GetRandomControl() / 64;
				int32_t z = l->pos.z_pos + (GetRandomControl() - 0x4000) / 256;
				int16_t ang = (int16_t)(item->pos.y_rot + (GetRandomControl() - 0x4000) / 8);
				DoBloodSplat(x, y, z, 2 * item->speed, ang, item->room_number);
			}
		}
	} else if (item->status != ITEM_INVISIBLE) {
		ObjectCollision(item_number, l, coll);
	}
}

static uint8_t flep_ball_bits_before[NUMBER_OBJECTS];   // the slot's own save bits: 1 position, 2 flags, 4 animation

// What FLEP's cbInitObjects gives a slot of its object types 22 - 37 (trng_flep_objects.cpp calls it for a bound, loaded slot, before
// the level's items are initialised and a savegame is read).
void NGFlepSetupRollingBall(int32_t slot) {
	OBJECT_INFO* obj = &objects[slot];
	obj->initialise = InitialiseClassicRollingBall;
	obj->control = ClassicRollingBallControl;
	obj->collision = ClassicRollingBallCollision;
	flep_ball_bits_before[slot] = (obj->save_position ? 1 : 0) | (obj->save_flags ? 2 : 0) | (obj->save_anim ? 4 : 0);
	obj->save_position = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;
}

bool NGFlepIsRollingBall(int16_t object_number) {
	return object_number >= 0 && object_number < NUMBER_OBJECTS && objects[object_number].control == ClassicRollingBallControl;
}

void NGFlepRollingBallsUsePre1312Bits(bool old) {
	for (int32_t slot = 0; slot < NUMBER_OBJECTS; slot++) {
		if (!NGFlepIsRollingBall((int16_t)slot))
			continue;
		const uint8_t bits = old ? flep_ball_bits_before[slot] : 7;
		objects[slot].save_position = bits & 1;
		objects[slot].save_flags = (bits >> 1) & 1;
		objects[slot].save_anim = (bits >> 2) & 1;
	}
}

void DartsControl(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t x, z, speed;
	int16_t room_num;

	item = &items[item_number];

	if (T4P_GETENV("T4P_DEBUG_DART")) {
		static int32_t dart_log = 0;
		if (dart_log < 60) {
			dart_log++;
			fprintf(stderr, "DART: item=%d pos=(%d,%d,%d) speed=%d xrot=%d yrot=%d touch=%#x\n",
			        item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        item->speed, item->pos.x_rot, item->pos.y_rot, item->touch_bits);
			fflush(stderr);
		}
	}

	MOD_LEVEL_OBJECT_CUSTOMIZATION *mod_object_customization = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, DARTS);

	if (item->touch_bits) {
		lara_item->hit_points -= mod_object_customization->damage_1;
		lara_item->hit_status = 1;
		if (ng_script_is_trng) {
			// TRNG's patch 0xF3: CUST_DARTS' TriggerGroup and poison flags (log 882).
			NGCustDartsHitLara(item);
		} else if (get_game_mod_level_misc_info(gfCurrentLevel)->darts_poison_fix) {
			lara.dpoisoned += 160;
		} else {
			lara.poisoned += 160;
		}
		DoBloodSplat(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (GetRandomControl() & 3) + 4, lara_item->pos.y_rot, lara_item->room_number);
		KillItem(item_number);
	} else {
		x = item->pos.x_pos;
		z = item->pos.z_pos;
		if (!NGCustDartsStep(item)) {   // TRNG 1.2.2.7 on makes its own step (patch 0x143, log 882)
			speed = (item->speed * phd_cos(item->pos.x_rot)) >> W2V_SHIFT;
			item->pos.x_pos += (speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
			item->pos.y_pos -= (item->speed * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;
			item->pos.z_pos += (speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
		}
		room_num = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num);

		if (item->room_number != room_num)
			ItemNewRoom(item_number, room_num);

		item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		// TRNG's patch 0xF4 (log 882): DRT_NO_SMOKE at the floor, DRT_ADD_EFFECT in the air.
		const NG_CUST_DARTS *rec = ng_script_is_trng ? NGCustDartsForDart(item) : NULL;

		if (item->pos.y_pos >= item->floor) {
			if (!rec || !(rec->flags & NG_DRT_NO_SMOKE)) {
				for (int32_t i = 0; i < 4; i++)
					TriggerDartSmoke(x, item->pos.y_pos, z, 0, 0, 1);
			}

			if (NGCustDartsTrace())
				fprintf(stderr, "DARTS: gc=%u dart %d at the floor (%d,%d,%d) floor %d room %d, record %d%s\n", (uint32_t)GlobalCounter, item_number,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->floor, item->room_number, rec ? rec->id : -1,
				        rec && (rec->flags & NG_DRT_NO_SMOKE) ? ", no smoke" : "");
			KillItem(item_number);
		} else if (rec && (rec->flags & NG_DRT_ADD_EFFECT)) {
			if (NGCustDartsTrace())
				fprintf(stderr, "DARTS: gc=%u dart %d at (%d,%d,%d): AddEffect %d\n", (uint32_t)GlobalCounter, item_number,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (uint16_t)rec->add_effect);
			NGEmitAddEffectOnce(item_number, (uint16_t)rec->add_effect);
		}
	}
}

void DartEmitterControl(int16_t item_number) {
	MOD_LEVEL_OBJECTS_INFO* mod_level_object_info = get_game_mod_level_objects_info(gfCurrentLevel);

	ITEM_INFO* item;
	ITEM_INFO* dart;
	int32_t x, z, xLimit, zLimit, xv, zv, rand;
	int16_t num;

	item = &items[item_number];

	// TRNG replaces this routine (patch 0xF2, log 882): the same, with the CUST_DARTS
	// record the emitter's OCB asks for.
	const NG_CUST_DARTS *rec = ng_script_is_trng ? NGCustDartsForEmitter(item_number) : NULL;

	if (item->active) {
		if (item->timer > 0) {
			item->timer--;
			return;
		}

		item->timer = rec ? rec->timer : mod_level_object_info->darts_interval;
	}

	num = CreateItem();

	if (num != NO_ITEM) {
		x = 0;
		z = 0;
		dart = &items[num];
		dart->object_number = DARTS;
		dart->room_number = item->room_number;

		if (!item->pos.y_rot)
			z = HALF_BLOCK_SIZE;
		else if (item->pos.y_rot == 0x4000)
			x = HALF_BLOCK_SIZE;
		else if (item->pos.y_rot == -0x4000)
			x = -HALF_BLOCK_SIZE;
		else if (item->pos.y_rot == -0x8000)
			z = -HALF_BLOCK_SIZE;

		dart->pos.x_pos = x + item->pos.x_pos;
		dart->pos.y_pos = item->pos.y_pos - HALF_BLOCK_SIZE;
		dart->pos.z_pos = z + item->pos.z_pos;
		InitialiseItem(num);
		dart->pos.x_rot = 0;
		dart->pos.y_rot = item->pos.y_rot + 0x8000;
		dart->speed = rec ? rec->speed : mod_level_object_info->darts_speed;
		// TRNG: the dart remembers its emitter - every later look at the record goes through it.
		if (ng_script_is_trng)
			dart->trigger_flags = rec ? item_number : -1;
		xLimit = 0;
		zLimit = 0;

		if (x)
			xLimit = abs(x << 1) - 1;
		else
			zLimit = abs(z << 1) - 1;

		for (int32_t i = 0; i < 5; i++) {
			rand = -GetRandomControl();

			if (z >= 0)
				zv = zLimit & rand;
			else
				zv = -(zLimit & rand);

			if (x >= 0)
				xv = xLimit & rand;
			else
				xv = -(xLimit & rand);

			if (!rec || !(rec->flags & NG_DRT_NO_SMOKE))
				TriggerDartSmoke(dart->pos.x_pos, dart->pos.y_pos, dart->pos.z_pos, xv, zv, 0);
		}

		AddActiveItem(num);
		dart->status = ITEM_ACTIVE;
		if (!rec || !(rec->flags & NG_DRT_NO_SMOKE))
			SoundEffect(SFX_DART_SPITT, &dart->pos, SFX_DEFAULT);

		if (NGCustDartsTrace())
			fprintf(stderr, "DARTS: gc=%u emitter %d (ocb %d) fires dart %d at (%d,%d,%d) y_rot %d: record %d, speed %d, timer %d, dart ocb %d\n",
			        (uint32_t)GlobalCounter, item_number, item->trigger_flags, num, dart->pos.x_pos, dart->pos.y_pos, dart->pos.z_pos,
			        dart->pos.y_rot, rec ? rec->id : -1, dart->speed, item->timer, dart->trigger_flags);
	}
}

void FallingCeiling(int16_t item_number) {
	ITEM_INFO* item;
	int16_t room_number;

	item = &items[item_number];

	MOD_LEVEL_OBJECT_CUSTOMIZATION* mod_object_customization = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, FALLING_CEILING);

	if (!item->current_anim_state) {
		item->gravity_status = 1;
		item->goal_anim_state = 1;
	} else if (item->current_anim_state == 1 && item->touch_bits) {
		lara_item->hit_points -= mod_object_customization->damage_1;
		lara_item->hit_status = 1;
	}

	AnimateItem(item);

	if (item->status == ITEM_DEACTIVATED)
		RemoveActiveItem(item_number);
	else {
		room_number = item->room_number;
		item->floor = GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
		                        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (room_number != item->room_number)
			ItemNewRoom(item_number, room_number);

		if (item->current_anim_state == 1 && item->pos.y_pos >= item->floor) {
			item->pos.y_pos = item->floor;
			item->goal_anim_state = 2;
			item->gravity_status = 0;
			item->fallspeed = 0;
		}
	}
}

void ControlSmashableBikeWall(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (!TriggerActive(item) || lara.vehicle == NO_ITEM)
		return;

	if (TestBoundsCollide(item, &items[lara.vehicle], BLOCK_SIZE)) {
		SoundEffect(SFX_BIKE_HIT_OBJECTS, &item->pos, SFX_DEFAULT);
		item->mesh_bits = -2;
		ExplodingDeath2(item_number, -1, 0x901);
		item->mesh_bits = 0;
		TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 1, 0);
		KillItem(item_number);
	}
}

void ControlFallingBlock2(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->pos.y_pos == lara_item->pos.y_pos && OnTwoBlockPlatform(item, lara_item->pos.x_pos, lara_item->pos.z_pos) && lara.vehicle != NO_ITEM) {
		SoundEffect(SFX_BIKE_HIT_OBJECTS, &item->pos, SFX_DEFAULT);
		item->mesh_bits = -2;
		ExplodingDeath2(item_number, -1, 417);
		KillItem(item_number);
	}
}

void FallingBlockCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	int32_t tx, tz;

	tx = x ^ item->pos.x_pos;
	tz = z ^ item->pos.z_pos;

	if (tx & ~(BLOCK_SIZE - 1) || tz & ~(BLOCK_SIZE - 1))
		return;

	if (y > item->pos.y_pos)
		*height = item->pos.y_pos + CLICK_SIZE;
}

void FallingBlockFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	int32_t tx, tz;

	tx = x ^ item->pos.x_pos;
	tz = z ^ item->pos.z_pos;

	if (tx & ~(BLOCK_SIZE - 1) || tz & ~(BLOCK_SIZE - 1))
		return;

	if (y <= item->pos.y_pos) {
		*height = item->pos.y_pos;
		height_type = WALL;
		OnObject = 1;
	}
}

void FallingBlock(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (item->item_flags[0] <= 1) {
		item->mesh_bits = -2;
		ExplodingDeath2(item_number, -1, 2465);
		KillItem(item_number);
	} else {
		item->pos.x_rot = (GetRandomControl() & 0x3FF) - 512;
		item->pos.z_rot = (GetRandomControl() & 0x3FF) - 512;
		item->item_flags[0]--;
	}
}

void FallingBlockCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	MOD_LEVEL_OBJECTS_INFO* mod_level_object_info = get_game_mod_level_objects_info(gfCurrentLevel);

	ITEM_INFO* item;
	int32_t x, z, tx, tz;

	item = &items[item_number];
	x = l->pos.x_pos;
	z = l->pos.z_pos;
	tx = item->pos.x_pos;
	tz = item->pos.z_pos;

	if (!item->item_flags[0]
	        && !item->trigger_flags
	        && item->pos.y_pos == l->pos.y_pos
	        && !((tx ^ x) & ~mod_level_object_info->falling_block_tremble)
	        && !((z ^ tz) & ~mod_level_object_info->falling_block_tremble)) {
		SoundEffect(SFX_ROCK_FALL_CRUMBLE, &item->pos, SFX_DEFAULT);
		AddActiveItem(item_number);
		item->item_flags[0] = mod_level_object_info->falling_block_timer;
		item->status = ITEM_ACTIVE;
		item->flags |= IFL_CODEBITS;
	}
}

// FLEP "Change floor / ceiling trapdoor fixed camera" (log 913): the routine both
// stubs call, patches.dll's AdjustForcedFixedCamera (INJECT 0x0091007D), from the
// C source the game ships. When the camera's point is not between the floor and
// the ceiling of its own sector, the camera is brought back along the line from
// the trapdoor to it, as far as that line is free.
static void NGFlepAdjustForcedFixedCamera(ITEM_INFO* item, int16_t room_number) {
	FLOOR_INFO* floor;
	GAME_VECTOR start;
	int32_t height, ceiling;
	int16_t r;

	r = ForcedFixedCamera.room_number;
	floor = GetFloor(ForcedFixedCamera.x, ForcedFixedCamera.y, ForcedFixedCamera.z, &r);
	height = GetHeight(floor, ForcedFixedCamera.x, ForcedFixedCamera.y, ForcedFixedCamera.z);
	ceiling = GetCeiling(floor, ForcedFixedCamera.x, ForcedFixedCamera.y, ForcedFixedCamera.z);

	if (ForcedFixedCamera.y < ceiling || ForcedFixedCamera.y > height) {
		start.x = item->pos.x_pos;
		start.y = item->pos.y_pos;
		start.z = item->pos.z_pos;
		start.room_number = room_number;
		mgLOS(&start, &ForcedFixedCamera, abs(ForcedFixedCamera.y - start.y));
	}

	if (T4P_GETENV("T4P_DEBUG_TRAPDOOR_CAMERA")) {
		fprintf(stderr, "TRAPDOOR_CAMERA: gc=%u item %d (%d,%d,%d) Lara's room %d -> camera (%d,%d,%d) room %d, sector floor %d ceiling %d\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number,
		        ForcedFixedCamera.x, ForcedFixedCamera.y, ForcedFixedCamera.z, ForcedFixedCamera.room_number, height, ceiling);
		fflush(stderr);
	}
}

static void NGFlepTraceTrapdoorCameraOff(ITEM_INFO* item, ITEM_INFO* l) {
	if (T4P_GETENV("T4P_DEBUG_TRAPDOOR_CAMERA")) {
		fprintf(stderr, "TRAPDOOR_CAMERA: gc=%u item %d switches the camera off (Lara's state %d, the trapdoor's %d)\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), l->current_anim_state, item->current_anim_state);
		fflush(stderr);
	}
}

void CeilingTrapDoorCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

	item = &items[item_number];

	// FLEP "Fix ceiling trapdoor bug" (0x4AB34C, log 743): the bounds' y minimum.
	CeilingTrapDoorBounds[2] = NGFlepExePatches()->ceiling_trapdoor_min_y;

	if (input & IN_ACTION && item->status != ITEM_ACTIVE && !NGAkyVMix01UseDisabled(item) && l->current_anim_state == AS_UPJUMP &&
	        l->gravity_status && lara.gun_status == LG_NO_ARMS && TestLaraPosition(CeilingTrapDoorBounds, item, l)) {
		AlignLaraPosition(&CeilingTrapDoorPos, item, l);
		lara.head_x_rot = 0;
		lara.head_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.torso_y_rot = 0;
		lara.gun_status = LG_HANDS_BUSY;
		l->gravity_status = 0;
		l->fallspeed = 0;
		l->anim_number = LARA_ANIM_PULLTRAP;
		l->frame_number = anims[LARA_ANIM_PULLTRAP].frame_base;
		l->current_anim_state = AS_PULLTRAP;
		AddActiveItem(item_number);
		item->status = ITEM_ACTIVE;
		item->goal_anim_state = 1;
		UseForcedFixedCamera = flep->ceiling_trapdoor_no_camera ? 0 : 1;   // FLEP, 0x413995 (log 743)
		ForcedFixedCamera.x = item->pos.x_pos - ((BLOCK_SIZE * phd_sin(item->pos.y_rot)) >> W2V_SHIFT);
		ForcedFixedCamera.y = item->pos.y_pos + (flep->ceiling_trapdoor_camera_fix ? flep->ceiling_trapdoor_camera_height : BLOCK_SIZE);
		ForcedFixedCamera.z = item->pos.z_pos - ((BLOCK_SIZE * phd_cos(item->pos.y_rot)) >> W2V_SHIFT);

		if (flep->ceiling_trapdoor_camera_fix) {
			// FLEP "Change ceiling trapdoor fixed camera" (stub 0x84D580, log 913)
			ForcedFixedCamera.room_number = l->room_number;
			item->item_flags[0] = 1;
			NGFlepAdjustForcedFixedCamera(item, l->room_number);
		} else
			ForcedFixedCamera.room_number = item->room_number;
	} else if (flep->ceiling_trapdoor_camera_fix) {
		// The same patch (0x413A03, stub 0x84D59F): the camera this trapdoor
		// switched on stays until Lara has left the pulling state. Stock ends it
		// as soon as the trapdoor is in its open state - and so does every OPEN
		// trapdoor near her on every frame, whoever switched the camera on.
		if (item->item_flags[0] == 1 && l->current_anim_state != AS_PULLTRAP) {
			UseForcedFixedCamera = 0;
			item->item_flags[0] = 0;
			NGFlepTraceTrapdoorCameraOff(item, l);
		}
	} else if (item->current_anim_state == 1)
		UseForcedFixedCamera = 0;
}

void FloorTrapDoorCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int32_t y;
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

	item = &items[item_number];

	if (input & IN_ACTION && item->status != ITEM_ACTIVE && !NGAkyVMix01UseDisabled(item) && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH
	        && lara.gun_status == LG_NO_ARMS || lara.IsMoving && lara.GeneralPtr == item_number) {
		if (TestLaraPosition(FloorTrapDoorBounds, item, l)) {
			if (MoveLaraPosition(&FloorTrapDoorPos, item, l)) {
				l->anim_number = LARA_ANIM_LIFTTRAP;
				l->frame_number = anims[LARA_ANIM_LIFTTRAP].frame_base;
				l->current_anim_state = AS_LIFTTRAP;
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.gun_status = LG_HANDS_BUSY;
				AddActiveItem(item_number);
				item->goal_anim_state = 1;
				item->status = ITEM_ACTIVE;
				UseForcedFixedCamera = flep->floor_trapdoor_no_camera ? 0 : 1;   // FLEP, 0x4137EA (log 743)
				ForcedFixedCamera.x = item->pos.x_pos - ((2048 * phd_sin(item->pos.y_rot) >> W2V_SHIFT));
				ForcedFixedCamera.z = item->pos.z_pos - ((2048 * phd_cos(item->pos.y_rot) >> W2V_SHIFT));

				if (flep->floor_trapdoor_camera_fix) {
					// FLEP "Change floor trapdoor fixed camera" (0x413858, stub
					// 0x84D520, log 913): the height is the patch's, it is NOT held
					// under the room's highest ceiling, the camera is in Lara's
					// room and AdjustForcedFixedCamera brings it out of a wall.
					ForcedFixedCamera.y = item->pos.y_pos - flep->floor_trapdoor_camera_height;
					ForcedFixedCamera.room_number = l->room_number;
					item->item_flags[0] = 1;
					NGFlepAdjustForcedFixedCamera(item, l->room_number);
				} else {
					y = item->pos.y_pos - 2048;

					if (y < room[item->room_number].maxceiling)
						y = room[item->room_number].maxceiling;

					ForcedFixedCamera.y = y;
					ForcedFixedCamera.room_number = item->room_number;
				}
			} else
				lara.GeneralPtr = item_number;
		}
	} else if (flep->floor_trapdoor_camera_fix) {
		// The same patch (0x41387B, stub 0x84D53E): see CeilingTrapDoorCollision.
		if (l->current_anim_state != AS_LIFTTRAP && item->item_flags[0] == 1) {
			UseForcedFixedCamera = 0;
			item->item_flags[0] = 0;
			NGFlepTraceTrapdoorCameraOff(item, l);
		}
	} else if (item->current_anim_state == 1)
		UseForcedFixedCamera = 0;
}

void OpenTrapDoor(ITEM_INFO* item) {
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	uint16_t pitsky;

	pitsky = item->item_flags[3];
	r = &room[item->room_number];
	floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];

	if (item->pos.y_pos == r->minfloor) {
		floor->pit_room = pitsky & 0xFF;
		r = &room[floor->pit_room];
		floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];
		floor->sky_room = pitsky >> 8;
	} else {
		floor->sky_room = pitsky >> 8;
		r = &room[floor->sky_room];
		floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];
		floor->pit_room = pitsky & 0xFF;
	}

	item->item_flags[2] = 0;

	// TRNG numeric patch 0x61 sits at the head of this routine: a pushable
	// standing exactly on the trapdoor falls with it.
	NGWakePushablesOnTrapdoor(item);
}

void CloseTrapDoor(ITEM_INFO* item) {
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	uint16_t pitsky;

	r = &room[item->room_number];
	floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];

	if (item->pos.y_pos == r->minfloor) {
		pitsky = floor->pit_room;
		floor->pit_room = 255;
		r = &room[pitsky];
		floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];
		pitsky |= floor->sky_room << 8;
		floor->sky_room = 255;
		item->item_flags[2] = 1;
		item->item_flags[3] = pitsky;
	} else if (item->pos.y_pos == r->maxceiling) {
		pitsky = floor->sky_room;
		floor->sky_room = 255;
		r = &room[pitsky];
		floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + r->x_size * ((item->pos.x_pos - r->x) >> WALL_SHIFT)];
		pitsky <<= 8;
		pitsky |= floor->pit_room;
		floor->pit_room = 255;
		item->item_flags[2] = 1;
		item->item_flags[3] = pitsky;
	} else {
		item->item_flags[2] = 1;
		item->item_flags[3] = 0;
	}
}

void TrapDoorControl(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (TriggerActive(item)) {
		if (!item->current_anim_state && item->trigger_flags >= 0)
			item->goal_anim_state = 1;
	} else if (item->current_anim_state == 1)
		item->goal_anim_state = 0;

	AnimateItem(item);

	if (item->current_anim_state == 1 && item->item_flags[2])
		OpenTrapDoor(item);
	else if (!item->current_anim_state && !item->item_flags[2])
		CloseTrapDoor(item);
}

void ControlObelisk(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* pulley;
	ITEM_INFO* pyramid;
	ITEM_INFO* disc;
	PHD_VECTOR s;
	PHD_VECTOR d;
	int32_t stop, rad;
	int16_t r, g, b;

	item = &items[item_number];

	if (TriggerActive(item)) {
		if (item->item_flags[3] > 346)
			return;

		item->item_flags[3]++;
		r = (GetRandomControl() & 0x1F) + 224;
		g = r - (GetRandomControl() & 0x1F) - 32;
		b = g - (GetRandomControl() & 0x1F) - 128;

		if (!(GlobalCounter & 1)) {
			rad = 0x2000;

			if (item->item_flags[3] >= 256 || GetRandomControl() & 1) {
				if (item->item_flags[3] < 256 && !(GlobalCounter & 3)) {
					SoundEffect(SFX_ELEC_ONE_SHOT, &item->pos, SFX_DEFAULT);
					rad = (GetRandomControl() & 0xFFF) + 3456;
				}

				s.x = item->pos.x_pos + ((3456 * phd_sin(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);
				s.y = item->pos.y_pos - 256;
				s.z = item->pos.z_pos + ((3456 * phd_cos(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);

				d.x = item->pos.x_pos + ((rad * phd_sin(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);
				d.y = item->pos.y_pos;
				d.z = item->pos.z_pos + ((rad * phd_cos(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);

				if (abs(s.x - lara_item->pos.x_pos) < 20480 && abs(s.y - lara_item->pos.y_pos) < 20480 && abs(s.z - lara_item->pos.z_pos) < 20480 &&
				        abs(d.x - lara_item->pos.x_pos) < 20480 && abs(d.y - lara_item->pos.y_pos) < 20480 && abs(d.z - lara_item->pos.z_pos) < 20480) {
					if (!(GlobalCounter & 3))
						TriggerLightning(&s, &d, (GetRandomControl() & 0x1F) + 32, RGBA(r, g, b, 24), 1, 32, 5);

					TriggerLightningGlow(s.x, s.y, s.z, RGBA(r, g, b, 48));
				}
			}
		}

		if (item->item_flags[3] >= 256 && item->trigger_flags == 2) {
			s.x = item->pos.x_pos + ((0x2000 * phd_sin(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);
			s.y = item->pos.y_pos;
			s.z = item->pos.z_pos + ((0x2000 * phd_cos(item->pos.y_rot + 0x4000)) >> W2V_SHIFT);
			SoundEffect(SFX_ELEC_ARCING_LOOP, (PHD_3DPOS*)&s, SFX_DEFAULT);

			if (GlobalCounter & 1) {
				d.x = (GetRandomControl() & 0x3FF) + s.x - HALF_BLOCK_SIZE;
				d.y = (GetRandomControl() & 0x3FF) + s.y - HALF_BLOCK_SIZE;
				d.z = (GetRandomControl() & 0x3FF) + s.z - HALF_BLOCK_SIZE;

				if (abs(s.x - lara_item->pos.x_pos) < (BLOCK_SIZE * 20) && abs(s.y - lara_item->pos.y_pos) < (BLOCK_SIZE * 20) && abs(s.z - lara_item->pos.z_pos) < (BLOCK_SIZE * 20) &&
				        abs(d.x - lara_item->pos.x_pos) < (BLOCK_SIZE * 20) && abs(d.y - lara_item->pos.y_pos) < (BLOCK_SIZE * 20) && abs(d.z - lara_item->pos.z_pos) < (BLOCK_SIZE * 20)) {
					if (item->item_flags[2] != NO_ITEM) {
						pyramid = &items[item->item_flags[2]];
						ExplodeItemNode(pyramid, 0, 0, 128);
						KillItem(item->item_flags[2]);
						TriggerExplosionSparks(s.x, s.y, s.z, 3, -2, 0, pyramid->room_number);
						TriggerExplosionSparks(s.x, s.y, s.z, 3, -1, 0, pyramid->room_number);
						item->item_flags[2] = NO_ITEM;

						disc = find_an_item_with_object_type(PUZZLE_ITEM1_COMBO1);
						disc->status = ITEM_INACTIVE;
						SoundEffect(SFX_EXPLOSION1, &disc->pos, SFX_DEFAULT);
						SoundEffect(SFX_EXPLOSION2, &disc->pos, SFX_DEFAULT);
					}

					TriggerLightning(&s, &d, (GetRandomControl() & 0xF) + 16, RGBA(r, g, b, 24), 3, 24, 3);
					TriggerLightningGlow(s.x, s.y, s.z, RGBA(r, g, b, 64));
				}
			}
		}
	} else {
		AnimateItem(item);
		stop = 0;

		if (item->anim_number == objects[item->object_number].anim_index + 2) {	//done going counter-clockwise
			item->pos.y_rot -= 0x4000;

			if (input & IN_ACTION) {
				item->anim_number = objects[item->object_number].anim_index + 1;
				item->frame_number = anims[item->anim_number].frame_base;
			} else
				stop = 1;
		}

		if (item->anim_number == objects[item->object_number].anim_index + 6) {	//done going clockwise
			item->pos.y_rot += 0x4000;

			if (input & IN_ACTION) {
				item->anim_number = objects[item->object_number].anim_index + 5;
				item->frame_number = anims[item->anim_number].frame_base;
			} else
				stop = 1;
		}

		if (stop) {
			item->anim_number = objects[item->object_number].anim_index + 3;
			item->frame_number = anims[item->anim_number].frame_base;
		}

		if (item->trigger_flags == 2) {
			for (int32_t i = 0; i < level_items; i++) {
				pulley = &items[i];

				if (pulley->object_number == PULLEY) {
					if (item->pos.y_rot == -0x4000 && items[item->item_flags[0]].pos.y_rot == 0x4000 && !items[item->item_flags[1]].pos.y_rot)
						pulley->item_flags[1] = 0;
					else
						pulley->item_flags[1] = 1;

					break;
				}
			}
		}
	}
}

#include "../tomb4/pch.h"
#include "control.h"
#include "trng/trng_particlesystem.h"
#include "trng/trng_harpoon.h"
#include "pickup.h"
#include "../specific/function_stubs.h"
#include "../specific/input.h"
#include "newinv.h"
#include "../specific/LoadSave.h"
#include "../specific/3dmath.h"
#include "../specific/trng_background.h"
#include "trng/trng_meditation.h"
#include "trng/trng_tokyosu.h"
#include "trng/trng_kitten.h"
#include "trng/trng_deserteagle.h"
#include "trng/trng_scale_item.h"
#include "trng/trng_automaticfov.h"

#include "objects/creatures/voncroy.h"

#include "objects/effects/locusts.h"
#include "objects/effects/scarabs.h"

#include "effect2.h"
#include "tomb4fx.h"
#include "items.h"
#include "box.h"
#include "laramisc.h"
#include "sound.h"
#include "hair.h"
#include "debris.h"
#include "text.h"
#include "effects.h"
#include "spotcam.h"
#include "camera.h"
#include "objects.h"
#include "trng/trng_cutscene_actor.h"
#include "traps.h"
#include "moveblok.h"
#include "switch.h"
#include "lara_states.h"
#include "../specific/audio.h"
#include "lot.h"
#include "../specific/output.h"
#include "gameflow.h"
#include "../tomb4/tomb4.h"
#include "lara1gun.h"
#include "sphere.h"
#include "collide.h"
#include "draw.h"
#include "larafire.h"
#include "rope.h"
#include "../specific/gamemain.h"
#include "lara.h"
#include "deltapak.h"
#include "health.h"
#include "../specific/dxshell.h"
#include "savegame.h"
#include "../specific/file.h"
#include "../specific/platform.h"

#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_savegame.h"
#include "trng/trng.h"
#include "trng/trng_akyvmix02_tools.h"
#include "trng/trng_standby.h"              // NGStandbyFreezesEnemies
#include "trng/trng_progressive_action.h"   // NGFreezeAllActive
#include "trng/trng_add_effect.h"
#include "trng/trng_keypad.h"
#include "trng/trng_elevator.h"
#include "trng/trng_vscroll.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_flipeffect.h"
#include "trng/trng_extra_state.h"
#include "trng/trng_condition.h"
#include "trng/trng_diary.h"
#include "trng/trng_action.h"
#include "trng/trng_akyvmix.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_flep_triggers.h"
#include "trng/trng_cutscene_camera.h"
#include "trng/trng_input_box.h"
#include "trng/trng_binoculars.h"
#include "trng/trng_demo.h"
#include "trng/trng_fmv.h"
#include "trng/trng_speech.h"
#include "trng/trng_globaltrigger.h"
#include "trep/furr.h"
#include "objects/vehicles/bike.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "trng/trng_vehicle_collision.h"
#include "trng/trng_cinv_savedata.h"
#include "trng/trng_plugin_camera.h"   // Plugin_Camera's CB_LARA_CONTROL (log 1112)
#include "trep/trep_extras.h"

#include <execinfo.h>

// See TestTriggers' heavy default case: the real engine's torch module holds
// a context global at 4 while its ignition fires the emitter-sector triggers.
bool FireTriggerTest = false;

size_t vanilla_item_malloc_offset = 0;

ITEM_INFO* items;
ANIM_STRUCT* anims;
ROOM_INFO* room;
int16_t** meshes;
int32_t* bones;
int32_t num_bones;
int32_t level_items;
int16_t number_rooms;

int16_t* OutsideRoomOffsets;
int8_t* OutsideRoomTable;
int16_t IsRoomOutsideNo;

MESH_INFO* SmashedMesh[16];
int16_t SmashedMeshRoom[16];
int16_t SmashedMeshCount = 0;

int32_t flipmap[MAX_FLIPMAPS];
int32_t flip_stats[MAX_FLIPMAPS];
int32_t flip_status;
int32_t flipeffect = -1;
int32_t fliptimer = 0;

int16_t *trigger_index;
int32_t tiltxoff;
int32_t tiltyoff;
int32_t OnObject;
int32_t height_type;
// TRNG's TestBridgeSlide (log 1007): a steep bridge floor (objects.cpp, NGBridgeFloorAt) gave the
// last GetHeight its height; GetCollisionInfo then takes Lara's tilt from tiltyoff / tiltxoff.
int32_t NGBridgeSlide;

bool InItemControlLoop = false;
int16_t ItemNewRooms[MAX_ROOMS][2];
int16_t ItemNewRoomNo = 0;

uint8_t CurrentAtmosphere;
bool IsAtmospherePlaying;
int8_t cd_flags[128];

uint32_t FmvSceneTriggered;
uint32_t CutSceneTriggered;
bool SetDebounce;
int32_t framecount = 0;
int32_t reset_flag = 0;
extern bool ng_cinv_exit_to_title;   // newinv.cpp
int32_t WeaponDelay = 0;
int32_t LaserSightX;
int32_t LaserSightY;
int32_t LaserSightZ;
uint16_t GlobalCounter = 0;
int16_t XSoff1;
int16_t XSoff2;
int16_t YSoff1;
int16_t YSoff2;
int16_t ZSoff1;
int16_t ZSoff2;
int16_t FXType;
int8_t PoisonFlag;
int8_t TriggerTimer = 0;
int8_t LaserSightActive = 0;
int8_t DeathMenuActive;

static PHD_VECTOR ClosestCoord;
static int32_t ClosestItem;
static int32_t ClosestDist;

static int32_t number_los_rooms = 0;
#define MAX_LOS_ROOMS 20
static int16_t los_rooms[MAX_LOS_ROOMS];

static int16_t cdtrack = -1;

static int32_t S_Death() {
	int32_t ret;
	bool skip_render_frame = false;

	CreateMonoScreen();
	ret = 0;
	DeathMenuActive = 1;

	// Belt-and-braces alongside the DeathMenuActive checks inside
	// NGDrawMeditationLevelCard/NGDrawCardImage/NGDrawPopupImage: those alone did not stop a
	// still-active card from bleeding through this screen in testing (a real
	// screenshot and a matching headless repro both still showed it with the
	// guards in place), most likely because whatever renders this modal
	// screen's frames keeps compositing from state set independent of
	// exactly when DeathMenuActive flips. Clearing the queued state itself
	// leaves nothing for any path to draw.
	NGHideMeditationLevelCard();
	NGHideCardImage();
	NGResetPopupImage();

	while (!ret) {
		skip_render_frame = false;

		S_InitialisePolyList();
		SetDebounce = true;
		S_UpdateInput();
		UpdatePulseColour();
		lara.death_count++;
		S_DisplayMonoScreen();

		if (MainThread.ended)
			return 4;

		if (Gameflow->LoadSaveEnabled) {
			// The original engine does not show a "Game Over" / "Load Game" /
			// "Exit to Title" choice screen at all on death - it goes straight
			// to the standard load-game list (confirmed against the real
			// Windows/TRNG build: dying opens the load list directly, over the
			// last game frame; pressing Escape from there goes to the main
			// title menu, not back to a choice screen). By the time S_Death()
			// is even called, ControlPhase() has already held on the death
			// animation for lara.death_count frames, so there is nothing left
			// to wait for here. This also happens to route death entirely
			// around this file's own MonoScreen/scroll rendering path, which
			// had an unexplained, unreproducible-by-code-changes text-bleed
			// issue that going through the
			// well-exercised go_and_load_game()/S_LoadSave() path sidesteps.
			lara.death_count = 0;
			ret = go_and_load_game();

			if (ret > 0) {
				ret = 2;
			} else if (ret < 0) {
				// Cancelled (Escape) with nothing to resume to - go to the
				// title menu, reusing the same return code the old "Exit to
				// Title" choice used.
				ret = 1;
			} else {
				ret = 0;
			}
			skip_render_frame = true;
		} else {
			PrintString(phd_centerx, phd_centery, 3, GetFixedStringForTextID(TXT_GAME_OVER), FF_CENTER);

			if (lara.death_count > 300 || (lara.death_count > 150 && input != IN_NONE)) {
				NGInventoryBackgroundMusicEnd();   // this way out leaves the mono screen on
				return 1;
			}
		}

		if (!skip_render_frame) {
			NGAkyVMix02ScreenFrame(AKY02_SCREEN_LEVEL, false);
			S_OutputPolyList();
			camera.number_frames = S_DumpScreen();
		}
	}

	DeathMenuActive = 0;
	FreeMonoScreen();
	return ret;
}

// ---------------------------------------------------------------------------
// T4P_DEBUG_SHATTER (see control.h for what question this answers)
// ---------------------------------------------------------------------------

bool T4PDebugShatterEnabled() {
	static int32_t enabled = -1;

	if (enabled < 0) {
		enabled = T4P_GETENV("T4P_DEBUG_SHATTER") ? 1 : 0;
	}

	return enabled != 0;
}

// A MESH_INFO* on its own says nothing about where it lives, and the room a
// shot resolves to is not necessarily the room that owns the mesh, so find
// the owner by pointer range. That also yields the mesh's index inside its
// room, which is what the level file's own static list is indexed by and
// therefore the only identifier that can be cross-referenced offline.
static bool T4PDebugShatterLocate(const MESH_INFO* mesh, int32_t* out_room, int32_t* out_index) {
	for (int32_t i = 0; i < number_rooms; i++) {
		ROOM_INFO* r = &room[i];

		if (r->mesh && mesh >= r->mesh && mesh < r->mesh + r->num_meshes) {
			*out_room = i;
			*out_index = (int32_t)(mesh - r->mesh);
			return true;
		}
	}

	return false;
}

void T4PDebugShatterLogHit(const char* site, MESH_INFO* mesh, int16_t los_room, bool shatterable,
                           int32_t hit_x, int32_t hit_y, int32_t hit_z) {
	if (!T4PDebugShatterEnabled() || !mesh) {
		return;
	}

	int32_t owner_room = -1;
	int32_t mesh_index = -1;
	T4PDebugShatterLocate(mesh, &owner_room, &mesh_index);

	fprintf(stderr,
	        "SHATTERHIT: %s static=%d shatterable=%d flags=0x%04x owner_room=%d mesh=%d los_room=%d "
	        "mesh_pos=(%d,%d,%d) hit=(%d,%d,%d) lara=(%d,%d,%d) room=%d gun=%d frame=%u\n",
	        site, mesh->static_number, shatterable ? 1 : 0, (uint16_t)mesh->Flags, owner_room, mesh_index,
	        (int32_t)los_room, mesh->x, mesh->y, mesh->z, hit_x, hit_y, hit_z,
	        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, (int32_t)lara_item->room_number,
	        (int32_t)lara.gun_type, (uint32_t)GlobalCounter);
	fflush(stderr);
}

// T4P_DEBUG_SHOOT_AT="x,y,z[,frame]" fires one synthetic bullet from Lara at
// a world point through the real GetTargetOnLOS path, so a "shoot that object"
// repro can be run headlessly from a savegame instead of by hand.
static void T4PDebugSyntheticShot() {
	static const char* spec = T4P_GETENV("T4P_DEBUG_SHOOT_AT");

	if (!spec || !lara_item) {
		return;
	}

	// "x,y,z,frame" or several such shots separated by ';', so a sequential
	// puzzle (shoot one thing, which reveals the next) can be driven to
	// completion in one headless run.
	static int32_t next_shot = 0;
	int32_t tx = 0, ty = 0, tz = 0, at_frame = 60;
	const char* cur = spec;

	for (int32_t skip = 0; skip < next_shot; skip++) {
		cur = strchr(cur, ';');
		if (!cur) {
			return;
		}
		cur++;
	}

	int32_t parsed = sscanf(cur, "%d,%d,%d,%d", &tx, &ty, &tz, &at_frame);

	if (parsed < 3 || (int32_t)GlobalCounter < at_frame) {
		return;
	}

	next_shot++;

	GAME_VECTOR src, dest;
	src.x = lara_item->pos.x_pos;
	src.y = lara_item->pos.y_pos - 768;
	src.z = lara_item->pos.z_pos;
	src.room_number = lara_item->room_number;
	dest.x = tx;
	dest.y = ty;
	dest.z = tz;
	dest.room_number = lara_item->room_number;

	// T4P_DEBUG_SHOOT_FROM="x,y,z,room": the muzzle, instead of Lara's - a
	// static can then be shot at without bringing her to it (log 833).
	if (const char* from = T4P_GETENV("T4P_DEBUG_SHOOT_FROM")) {
		int32_t fx, fy, fz, fr;

		if (sscanf(from, "%d,%d,%d,%d", &fx, &fy, &fz, &fr) == 4 && fr >= 0 && fr < number_rooms) {
			src.x = fx;
			src.y = fy;
			src.z = fz;
			src.room_number = (int16_t)fr;
			dest.room_number = (int16_t)fr;
		}
	}

	fprintf(stderr, "SHATTERSHOT: firing from (%d,%d,%d) room %d at (%d,%d,%d) frame=%u\n",
	        src.x, src.y, src.z, (int32_t)src.room_number, tx, ty, tz, (uint32_t)GlobalCounter);
	fflush(stderr);

	// T4P_DEBUG_SHOOT_GUN=<1..6>: the shot is fired as if Lara held that
	// weapon (TRNG's shatter rules ask what is in her hands - log 833).
	const char* gun = T4P_GETENV("T4P_DEBUG_SHOOT_GUN");
	const auto held = lara.gun_type;

	if (gun)
		lara.gun_type = (decltype(lara.gun_type))atoi(gun);

	GetTargetOnLOS(&src, &dest, 0, 1);
	lara.gun_type = held;
}

void T4PDebugShatterWatch(const char* where) {
	T4PDebugSyntheticShot();

	if (!T4PDebugShatterEnabled()) {
		return;
	}

	// Per-level state must re-arm on a level change, not latch on first use:
	// a function-static "initialised" flag set on the title level leaves the
	// hook silently watching nothing, and "no output" then reads as "nothing
	// happened". Rebuild whenever the level, the room count or the room array
	// itself changes.
	static uint8_t* snapshot = nullptr;
	static size_t snapshot_size = 0;
	static int32_t armed_level = -1;
	static int16_t armed_rooms = -1;
	static const ROOM_INFO* armed_room_array = nullptr;

	if (!room || number_rooms <= 0) {
		return;
	}

	size_t total = 0;
	for (int32_t i = 0; i < number_rooms; i++) {
		total += (size_t)(room[i].num_meshes > 0 ? room[i].num_meshes : 0);
	}

	bool rearm = (armed_level != gfCurrentLevel) || (armed_rooms != number_rooms) ||
	             (armed_room_array != room) || (snapshot_size != total) || !snapshot;

	if (rearm) {
		free(snapshot);
		snapshot = total ? (uint8_t*)malloc(total) : nullptr;
		snapshot_size = total;
		armed_level = gfCurrentLevel;
		armed_rooms = number_rooms;
		armed_room_array = room;

		if (snapshot) {
			size_t k = 0;
			for (int32_t i = 0; i < number_rooms; i++) {
				for (int32_t j = 0; j < room[i].num_meshes; j++) {
					snapshot[k++] = (uint8_t)(room[i].mesh[j].Flags & 1);
				}
			}
		}

		// Report the shatterability actually in force, not the stock rule:
		// a TRNG level can move the range with Customize=CUST_SHATTER_RANGE,
		// so "this slot is a SHATTER slot" and "this slot breaks when shot"
		// are separate questions and only the second one matters here.
		char shootable[256];
		size_t used = 0;
		shootable[0] = 0;
		for (int32_t s = 0; s < NUMBER_STATIC_OBJECTS && used + 8 < sizeof(shootable); s++) {
			if (get_game_mod_level_statics_info(gfCurrentLevel)->static_info[s].lara_guns_can_shatter) {
				used += snprintf(shootable + used, sizeof(shootable) - used, "%s%d", used ? "," : "", s);
			}
		}

		fprintf(stderr, "SHATTERWATCH: armed for %zu static(s) across %d room(s), level %d; "
		                "slots breakable by gunfire: [%s]\n",
		        total, (int32_t)number_rooms, gfCurrentLevel, shootable);
		fflush(stderr);
		return;
	}

	if (!snapshot) {
		return;
	}

	size_t k = 0;
	for (int32_t i = 0; i < number_rooms; i++) {
		for (int32_t j = 0; j < room[i].num_meshes; j++, k++) {
			uint8_t now = (uint8_t)(room[i].mesh[j].Flags & 1);

			if (now == snapshot[k]) {
				continue;
			}

			snapshot[k] = now;

			fprintf(stderr, "SHATTERWATCH: room=%d mesh=%d static=%d flags=0x%04x %s at=%s frame=%u\n",
			        i, j, room[i].mesh[j].static_number, (uint16_t)room[i].mesh[j].Flags,
			        now ? "hidden -> VISIBLE" : "visible -> hidden", where, (uint32_t)GlobalCounter);

			// Only the re-show direction needs a culprit: hiding is what a
			// shatter is supposed to do, showing again after that is the
			// symptom being chased.
			if (now) {
				void* frames[24];
				int32_t frame_count = backtrace(frames, 24);
				backtrace_symbols_fd(frames, frame_count, fileno(stderr));
			}

			fflush(stderr);
		}
	}
}

// Adds to / takes from the frame counter, which one frame of the game takes two from: run every frame, the game goes at double / two
// thirds of its speed. Two SPEEDUP in one frame leave the counter where it was and the original never comes out of ControlPhase's
// loop ("engine will hang", FlexiblePatcher's manual): here the second does nothing (log 1311).
void ChangeGameSpeed(int32_t by) {
	static uint32_t frame = 0xffffffff;
	static int32_t gained = 0;
	if (frame != (uint32_t)GlobalCounter) {
		frame = (uint32_t)GlobalCounter;
		gained = 0;
	}
	if (by > 0 && gained > 0)
		return;
	gained += by;
	framecount += by;
}

int32_t ControlPhase(int32_t nframes, int32_t demo_mode) {
	ITEM_INFO* item;
	FX_INFO* fx;
	FLOOR_INFO* floor;
	MESH_INFO* mesh;
	int16_t item_num, nex, fx_num;
	bool spotcam_skip_flag = false;

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	// TEMP DEBUG (pot-shatter repro): one-shot dump of every loaded item's
	// object_number/room/position/status so the training-yard puzzle's actual
	// item layout (pots, key pickups, animal enemies, boulder, fence/platform)
	// can be cross-referenced against the level's SCRIPT.DAT trigger data.
	{
		static int32_t dumped_items_for_level = -1;
		if (dumped_items_for_level != gfCurrentLevel && T4P_GETENV("T4P_DEBUG_DUMP_ITEMS")) {
			dumped_items_for_level = gfCurrentLevel;
			for (int32_t i = 0; i < level_items; i++) {
				ITEM_INFO* dbg_item = &items[i];
				// mesh_bits/anim/frame added while chasing Movement At The
				// Monastery's pulley chain: a "why is this drawn / drawn like
				// that" question needs the mesh mask and the animation, and
				// WATCHMOVE only reports items that actually move.
				fprintf(stderr, "ITEMDUMP: idx=%d object_number=%d room=%d pos=(%d,%d,%d) status=%d active=%d flags=%#x ocb=%d after_death=%d fade=%d mesh_bits=%#x anim=%d frame=%d\n",
				        i, dbg_item->object_number, dbg_item->room_number,
				        dbg_item->pos.x_pos, dbg_item->pos.y_pos, dbg_item->pos.z_pos,
				        dbg_item->status, dbg_item->active, dbg_item->flags, dbg_item->trigger_flags, (int32_t)dbg_item->after_death, (int32_t)NGGetFadeOverride(i),
				        (uint32_t)dbg_item->mesh_bits, dbg_item->anim_number,
				        dbg_item->anim_number >= 0 ? dbg_item->frame_number - anims[dbg_item->anim_number].frame_base : -1);
				if (const char* dbg_bounds = T4P_GETENV("T4P_DEBUG_DUMP_ITEM_BOUNDS")) {
					// How TALL is this object actually drawn? The mesh count and
					// the frame's own bounding box answer "is that hanging chain
					// part of this object's model" without parsing the .tr4.
					if (atoi(dbg_bounds) == i) {
						int16_t* b = GetBestFrame(dbg_item);
						fprintf(stderr, "ITEMBOUNDS: idx=%d obj=%d nmeshes=%d bounds x[%d,%d] y[%d,%d] z[%d,%d] (height=%d)\n",
						        i, dbg_item->object_number, objects[dbg_item->object_number].nmeshes,
						        b[0], b[1], b[2], b[3], b[4], b[5], b[3] - b[2]);
					}
				}
			}
			// Items created at runtime (a dropped torch or flare, restored
			// from a save by CreateItem) live above level_items.
			for (int32_t i = level_items; i < ITEM_COUNT; i++) {
				ITEM_INFO* dbg_item = &items[i];
				if (!dbg_item->active)
					continue;
				fprintf(stderr, "ITEMDUMP: dynamic idx=%d object_number=%d room=%d pos=(%d,%d,%d) status=%d speed=%d fallspeed=%d\n",
				        i, dbg_item->object_number, dbg_item->room_number,
				        dbg_item->pos.x_pos, dbg_item->pos.y_pos, dbg_item->pos.z_pos,
				        dbg_item->status, dbg_item->speed, dbg_item->fallspeed);
			}
			fflush(stderr);
		}
	}

	// T4P_DEBUG_INV_DUMP - one-shot dump, per level, of everything Lara is
	// carrying (resolved to the LEVEL's own names) plus the two waterskin
	// counters and every inventory slot flagged as a dirt/petrol pour item.
	// Written for the Mists of Avalon chalice investigation: "which of these
	// two receptacles did she actually feed, and with what" is an INVENTORY
	// question first, and the object slot alone does not answer it.
	{
		static int32_t inv_dumped_for_level = -1;
		if (inv_dumped_for_level != gfCurrentLevel && T4P_GETENV("T4P_DEBUG_INV_DUMP")) {
			inv_dumped_for_level = gfCurrentLevel;
			fprintf(stderr, "INVDUMP: small_skin=%d big_skin=%d pickupitems=%#x pickupcombo=%#x keyitems=%#x keycombo=%#x questitems=%#x puzzlecombo=%#x\n",
			        (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin,
			        (uint32_t)lara.pickupitems, (uint32_t)lara.pickupitemscombo,
			        (uint32_t)lara.keyitems, (uint32_t)lara.keyitemscombo,
			        (uint32_t)lara.questitems, (uint32_t)lara.puzzleitemscombo);
			for (int32_t i = 0; i < 12; i++)
				if (lara.puzzleitems[i]) fprintf(stderr, "INVDUMP: puzzleitem[%d]=%d\n", i, (int32_t)lara.puzzleitems[i]);
			extern void T4PDebugDumpInventory(void);
			T4PDebugDumpInventory();
			fflush(stderr);
		}
	}

	// TEMP DEBUG (TRBiohazard typewriter repro): force a comma-separated list of
	// items out of ITEM_INVISIBLE once per level, so "what does this object
	// actually look like" can be answered with a screenshot instead of a guess.
	{
		static int32_t forced_vis_for_level = -1;
		if (const char* dbg_vis = T4P_GETENV("T4P_DEBUG_FORCE_ITEM_VISIBLE")) {
			if (forced_vis_for_level != gfCurrentLevel) {
				forced_vis_for_level = gfCurrentLevel;
				for (const char* p = dbg_vis; p && *p; ) {
					int32_t idx = atoi(p);
					if (idx >= 0 && idx < level_items) {
						items[idx].status = ITEM_INACTIVE;
						fprintf(stderr, "FORCEVIS: item=%d obj=%d forced to ITEM_INACTIVE\n",
						        idx, items[idx].object_number);
					}
					p = strchr(p, ',');
					if (p) p++;
				}
				fflush(stderr);
			}
		}
	}

	// TEMP DEBUG (pot-shatter repro): periodic snapshot of the training-yard's
	// pot/key/animal/boulder item cluster (idx 655-700), so a before/after
	// comparison across the moment a pot is shot can reveal ANY state change
	// at all (status/active/flags/mesh_bits) even if nothing becomes visible -
	// distinguishing "nothing happens" from "something happens but isn't
	// rendered".
	if (const char* dbg_range = T4P_GETENV("T4P_DEBUG_DUMP_ITEM_RANGE_PERIODIC")) {
		static int32_t last_dump_gc = -999999;
		if ((int32_t)GlobalCounter - last_dump_gc >= 15) {
			last_dump_gc = (int32_t)GlobalCounter;
			int32_t lo, hi;
			if (sscanf(dbg_range, "%d:%d", &lo, &hi) == 2) {
				for (int32_t i = lo; i <= hi && i < level_items; i++) {
					ITEM_INFO* dbg_item = &items[i];
					fprintf(stderr, "ITEMSNAP: gc=%u idx=%d object_number=%d status=%d active=%d flags=%#x mesh_bits=%#x hit_points=%d anim=%d state=%d goal=%d frame=%d pos=(%d,%d,%d) yrot=%d\n",
					        (uint32_t)GlobalCounter, i, dbg_item->object_number,
					        dbg_item->status, dbg_item->active, dbg_item->flags, dbg_item->mesh_bits, dbg_item->hit_points,
					        dbg_item->anim_number, dbg_item->current_anim_state, dbg_item->goal_anim_state, dbg_item->frame_number,
					        dbg_item->pos.x_pos, dbg_item->pos.y_pos, dbg_item->pos.z_pos, dbg_item->pos.y_rot);
				}
				fflush(stderr);
			}
		}
	}

	// TEMP DEBUG (horseman no-damage repro): T4P_DEBUG_FORCE_WEAPON="<gc>:<weapon>"
	// requests a weapon switch through lara.request_gun_type at the given frame -
	// the same route the original's number-key shortcuts take - so a savegame
	// captured holding the wrong weapon can be re-tested with another one
	// headlessly.
	// T4P_DEBUG_FORCE_BINOCULARS=<gc> (log 972): at that GlobalCounter, look
	// through the binoculars as using them from the inventory does (newinv.cpp:
	// BinocularRange 128, the camera to go back to, Lara busy) - the ring
	// cannot be driven headlessly. DRAW leaves them as usual.
	if (const char* dbg_bin = T4P_GETENV("T4P_DEBUG_FORCE_BINOCULARS")) {
		static bool bin_done = false;
		if (!bin_done && lara_item && (int32_t)GlobalCounter >= atoi(dbg_bin)) {
			bin_done = true;
			BinocularRange = 128;
			BinocularOldCamera = camera.old_type;
			lara.Busy = 1;
			fprintf(stderr, "FORCEBINOCULARS: gc=%u BinocularRange=128\n", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
	}
	// T4P_DEBUG_FORCE_FIXED_CAMERA="<gc>:<camera>,<seconds>" (log 972): at that
	// GlobalCounter, the level's fixed camera <camera> for <seconds>, set as a
	// camera trigger sets it (TestTriggers' TO_CAMERA: number, timer, speed 1,
	// FIXED_CAMERA).
	// (Re-asserted every frame of the window, as a trigger Lara stands on does.)
	if (const char* dbg_fc = T4P_GETENV("T4P_DEBUG_FORCE_FIXED_CAMERA")) {
		int32_t fc_gc = 0, fc_cam = 0, fc_secs = 0;
		if (lara_item && sscanf(dbg_fc, "%d:%d,%d", &fc_gc, &fc_cam, &fc_secs) == 3 && fc_cam >= 0 && fc_cam < number_cameras &&
		    (int32_t)GlobalCounter >= fc_gc && (int32_t)GlobalCounter < fc_gc + fc_secs * NG_TICKS_PER_SECOND) {
			if ((int32_t)GlobalCounter == fc_gc) {
				fprintf(stderr, "FORCEFIXEDCAMERA: gc=%u camera %d for %d s\n", (uint32_t)GlobalCounter, fc_cam, fc_secs);
				fflush(stderr);
			}
			camera.number = (int16_t)fc_cam;
			camera.speed = 1;
			camera.type = FIXED_CAMERA;
		}
	}
	if (const char* dbg_fw = T4P_GETENV("T4P_DEBUG_FORCE_WEAPON")) {
		static int32_t fw_done = 0;
		int32_t fw_gc = 0, fw_weapon = 0;
		if (!fw_done && sscanf(dbg_fw, "%d:%d", &fw_gc, &fw_weapon) == 2 &&
		        (int32_t)GlobalCounter >= fw_gc) {
			fw_done = 1;
			lara.request_gun_type = (int16_t)fw_weapon;
			fprintf(stderr, "FORCEWEAPON: gc=%u request_gun_type=%d (was in_hands=%d)\n",
			        (uint32_t)GlobalCounter, fw_weapon, (int32_t)lara.gun_type);
			fflush(stderr);
		}
	}

	// TEMP DEBUG: log Lara's animation transitions. Condition triggers in this
	// level gate on "Lara is performing animation N", so when such a condition
	// fires at the wrong moment the question is how she got into that
	// animation - and the sequence leading up to it is the evidence.
	if (T4P_GETENV("T4P_DEBUG_MOVE_ACTIONS")) {
		static int16_t last_anim = -1;
		static int16_t last_state = -1;
		if (lara_item->anim_number != last_anim || lara_item->current_anim_state != last_state) {
			fprintf(stderr, "LARAANIM: gc=%u anim %d->%d state %d->%d goal=%d frame=%d gun=%d water=%d\n",
			        (uint32_t)GlobalCounter, (int32_t)last_anim, (int32_t)lara_item->anim_number,
			        (int32_t)last_state, (int32_t)lara_item->current_anim_state,
			        (int32_t)lara_item->goal_anim_state, (int32_t)lara_item->frame_number,
			        (int32_t)lara.gun_status, (int32_t)lara.water_status);
			fflush(stderr);
			last_anim = lara_item->anim_number;
			last_state = lara_item->current_anim_state;
		}
	}

	// TEMP DEBUG: report every frame in which a WATCHED item's position or
	// room changes, together with the state that could explain it. Answers
	// "what is moving this thing?" for an item nothing is supposed to move -
	// pair it with T4P_DEBUG_TG_BRIEF to see which trigger group fired on the
	// same frame. T4P_DEBUG_WATCH_ITEM="368" (comma list, same as the
	// AddActiveItem watch in items.cpp).
	if (const char* dbg_watch = T4P_GETENV("T4P_DEBUG_WATCH_ITEM")) {
		// Capacity was 8, which silently truncated the CSV and made "only item N
		// moved" a false conclusion more than once - the arm line below reports
		// the count actually armed, so compare it against what you passed.
		static const int32_t WATCH_MAX = 256;
		static int32_t watch_ids[WATCH_MAX];
		static PHD_3DPOS watch_last[WATCH_MAX];
		static int16_t watch_last_room[WATCH_MAX];
		static int32_t watch_count = -1;
		// Re-arm whenever the loaded level changes. ControlPhase first runs on
		// the title level, where a high item index does not exist yet, so a
		// once-only init would latch an empty watch list and silently never
		// watch anything - which is exactly what happened the first time.
		static int32_t watch_level = -1;
		static int32_t watch_level_items = -1;
		if (watch_count < 0 || watch_level != gfCurrentLevel || watch_level_items != level_items) {
			watch_level = gfCurrentLevel;
			watch_level_items = level_items;
			watch_count = 0;
			char spec[256];
			strncpy(spec, dbg_watch, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* tok = strtok(spec, ","); tok && watch_count < WATCH_MAX; tok = strtok(NULL, ",")) {
				int32_t idx = atoi(tok);
				// Up to ITEM_COUNT, not level_items: a dropped torch or any other
				// item made during play lives above it (log 1022).
				if (idx >= 0 && idx < ITEM_COUNT) {
					watch_ids[watch_count] = idx;
					watch_last[watch_count] = items[idx].pos;
					watch_last_room[watch_count] = items[idx].room_number;
					watch_count++;
				}
			}
			fprintf(stderr, "WATCHMOVE: armed for %d item(s) on level %d (level_items=%d)\n",
			        watch_count, gfCurrentLevel, level_items);
			for (int32_t w = 0; w < watch_count; w++) {
				fprintf(stderr, "WATCHMOVE:   item %d obj=%d start=(%d,%d,%d) room=%d\n",
				        watch_ids[w], items[watch_ids[w]].object_number,
				        watch_last[w].x_pos, watch_last[w].y_pos, watch_last[w].z_pos,
				        (int32_t)watch_last_room[w]);
			}
			fflush(stderr);
		}
		for (int32_t w = 0; w < watch_count; w++) {
			ITEM_INFO* wi = &items[watch_ids[w]];
			if (wi->pos.x_pos != watch_last[w].x_pos || wi->pos.y_pos != watch_last[w].y_pos ||
			    wi->pos.z_pos != watch_last[w].z_pos || wi->room_number != watch_last_room[w]) {
				// lara.vehicle is in here on purpose: if it names this item,
				// the item is being driven as Lara's ride, which is a very
				// different fault from something writing its position.
				fprintf(stderr, "WATCHMOVE: gc=%u item=%d obj=%d (%d,%d,%d)r%d -> (%d,%d,%d)r%d delta=(%d,%d,%d) active=%d status=%d gravity=%d fallspeed=%d speed=%d anim=%d lara.vehicle=%d\n",
				        (uint32_t)GlobalCounter, watch_ids[w], wi->object_number,
				        watch_last[w].x_pos, watch_last[w].y_pos, watch_last[w].z_pos, (int32_t)watch_last_room[w],
				        wi->pos.x_pos, wi->pos.y_pos, wi->pos.z_pos, (int32_t)wi->room_number,
				        wi->pos.x_pos - watch_last[w].x_pos, wi->pos.y_pos - watch_last[w].y_pos,
				        wi->pos.z_pos - watch_last[w].z_pos,
				        wi->active, wi->status, wi->gravity_status, wi->fallspeed, wi->speed, wi->anim_number,
				        (int32_t)lara.vehicle);
				fflush(stderr);
				watch_last[w] = wi->pos;
				watch_last_room[w] = wi->room_number;
			}
		}
	}

	RegeneratePickups();

	if (nframes > 10) {
		nframes = 10;
	}

	if (bTrackCamInit) {
		NGDebugSpotCamStop("bTrackCamInit (SP_TRACKCAMERA handshake)");
		bUseSpotCam = 0;
	}

	SetDebounce = true;

	for (framecount += nframes; framecount > 0; framecount -= 2) {
		// An open diary, or the message of flipeffects 148 / 149: TRNG waits for the reader INSIDE
		// the first routine of its cycle (1.3.0.7 0x1007b5fd -> 0x1005f6eb -> 0x100245d0, a loop of its
		// own; 0x1007b85e), so nothing of a cycle runs meanwhile: no timer, no pending level change,
		// no cutscene camera, no plugin, no key GlobalTrigger, and GlobalCounter stands. The port
		// tested for both in mid-cycle until log 1256, and all of that ran on behind the page.
		// Do NOT draw from here: the outer loop draws once per ControlPhase.
		if (NGCycleWaits()) {
			RPC_Update();

			if (S_UpdateInput() == IN_ALL)
				return 0;

			NGDiaryProcess();
			if (!NGDiaryIsOpen())
				NGWaitEscapeProcess();

			input = 0;
			dbinput = 0;

			if (T4P_GETENV("T4P_DEBUG_FRAMESKIP_TRACE")) {
				fprintf(stderr, "FRAMESKIP: gc=%u gfCurrentLevel=%d reason=%s\n", (uint32_t)GlobalCounter, gfCurrentLevel,
				        NGDiaryIsOpen() ? "DiaryOpen" : NGCycleWaits() ? "WaitEscapeFreeze" : "ReaderDone");
				fflush(stderr);
			}
			continue;
		}

		GlobalCounter++;
		SpotCamFinishCut();   // the fly-by that ended in the last frame, now drawn (log 1213)
		// TRNG's cutscene camera takes its frame HERE, before anything of the
		// frame has run: the original's per-frame cycle is hooked on this very
		// increment (numeric patch stub 0x100c476b: `inc word [0x4BF2D2]`, then
		// 0x1007b4b3, whose first act after the plugins' callbacks is the
		// camera's routine). Log 930.
		NGStepCutsceneCamera();
		NGStepSpeech();   // the cycle's next act, 0x1007b56c (log 1211)
		NGDebugSpeechTwin();
		NGDebugInputBoxTwin();
		NGDebugBinocularsTwin();

		// FLEP's HK (log 753, stub at 0x448B61): the three ammo counts are one.
		if (NGFlepExePatches()->hk_gun) {
			lara.num_crossbow_ammo2 = lara.num_crossbow_ammo1;
			lara.num_crossbow_ammo3 = lara.num_crossbow_ammo1;

			// T4P_DEBUG_FLEP_HK_CARRIED=<bits>: force crossbow_type_carried, i.e.
			// the fire mode (1 = carried, 4 = laser sight, 8 / 16 / 32 = the
			// ammo type selected) - the inventory cannot be driven headlessly.
			if (const char* dbg_carried = T4P_GETENV("T4P_DEBUG_FLEP_HK_CARRIED"))
				lara.crossbow_type_carried = (uint8_t)atoi(dbg_carried);
		}
		// T4P_DEBUG_CROSSBOW_TYPE=<bits>: the same for any game, once the crossbow
		// is carried: 9 = present + ammo 1, 17 = + ammo 2 (poison), 33 = + ammo 3
		// (explosive). Log 944.
		if (const char* dbg_type = T4P_GETENV("T4P_DEBUG_CROSSBOW_TYPE")) {
			if (lara.crossbow_type_carried & W_PRESENT)
				lara.crossbow_type_carried = (uint8_t)atoi(dbg_type);
		}
		// T4P_DEBUG_SIXSHOOTER_TYPE=<bits>: the same for the revolver, e.g. 13 =
		// present + laser sight + ammo (log 972: the WTEXT laser-sight wait).
		if (const char* dbg_six = T4P_GETENV("T4P_DEBUG_SIXSHOOTER_TYPE")) {
			if (lara.sixshooter_type_carried & W_PRESENT)
				lara.sixshooter_type_carried = (uint8_t)atoi(dbg_six);
		}

		T4PDebugShatterWatch("frame-start");
		NGFrameStart();
		// Advance any in-flight PARAM_SCALE_ITEM growth (flipeffect 352).
		NGStepScaleItems();
		NGKittenCycleBegin(); // Plugin_Kitten CB_CYCLE_BEGIN
		NGDesertEagleCycleBegin(); // Plugin_DesertEagle's: the left holster while the revolver is in use (log 1128)
		NGCinvStatisticsFrame(); // Plugin_ClassicInventory's StatisticsSystem (log 1103)

		// TRNG's still collision notes where Lara stands at the TOP of the
		// pass, after the plugins' cycle callbacks and before input, items or
		// her own control (DLL 0x1007b60c inside the cycle routine the exe's
		// patch at 0x448B55 calls); a stop puts her back there. It sat at the
		// start of LaraControl until log 969, after the items' control.
		if (lara_item)
			NGStillCollisionBeginFrame();

		// TRNG pushable gravity: a settled pushable is woken to fall ONLY by a
		// trapdoor opening under it - see NGWakePushablesOnTrapdoor, called
		// from OpenTrapDoor. (A per-frame "is anything unsupported?" scan used
		// to live here; TRNG has none, and a level's own script may be the
		// thing that moves such a block - CC2's jail-cell crate.)
		NGSyncPushablePlatforms();

		NGFlepVertexShaderCycle();   // FLEP's conditional colour rules: 0x448B5C, behind TRNG's cycle start (log 1322)

		// T4P_DEBUG_LARA_HP_WATCH=1: every change of Lara's hit points since the
		// last frame, with her water status, air, room, vehicle and animation -
		// "who hurt her" for damage that no routine's own trace names (log 989).
		if (T4P_GETENV("T4P_DEBUG_LARA_HP_WATCH") && lara_item) {
			static int32_t dbg_last_hp = -100000;

			if (dbg_last_hp != -100000 && lara_item->hit_points != dbg_last_hp) {
				fprintf(stderr, "LARA_HP: gc=%u %d -> %d water_status=%d air=%d room=%d vehicle=%d anim=%d state=%d burn=%d poisoned=%d\n",
				        (uint32_t)GlobalCounter, dbg_last_hp, (int32_t)lara_item->hit_points, (int32_t)lara.water_status,
				        (int32_t)lara.air, (int32_t)lara_item->room_number, (int32_t)lara.vehicle,
				        (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state, (int32_t)lara.burn,
				        (int32_t)lara.poisoned);
				fflush(stderr);
			}

			dbg_last_hp = lara_item->hit_points;
		}

		// T4P_DEBUG_SPAWN_ITEM="<frame>:<slot>[;<frame>:<slot>…]" - create an item
		// of the given object slot at Lara via the normal runtime spawn path
		// (CreateItem + InitialiseItem + AddActiveItem), the same route
		// FireCrossbow uses, and IN-FRAME (after NGFrameStart's per-frame reset,
		// before the GlobalTrigger pass) so it is seen exactly as a real spawn
		// is. Written to verify the TRNG GT_CREATED_NEW_ITEM GlobalTrigger
		// (spawning a CROSSBOW_BOLT should run its perform group) without
		// choreographing weapon selection and fire input; a keeper diagnostic,
		// the create counterpart to T4P_DEBUG_KILL_ITEM.
		if (const char* dbg_spawn = T4P_GETENV("T4P_DEBUG_SPAWN_ITEM")) {
			static int32_t dbg_spawn_frames = 0;
			static int32_t dbg_spawn_entry = 0;
			dbg_spawn_frames++;

			const char* entry = dbg_spawn;
			for (int32_t skip = 0; entry && skip < dbg_spawn_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			// An optional third field is written to item_flags[3] - for a torch,
			// "burning" ("30:247:1" = a lit torch at Lara's feet; log 925); an
			// optional fourth to hit_points - for a GRENADE, its fuse in frames
			// ("30:365:0:3" explodes at Lara's feet three frames on; log 988).
			int32_t sframe, sslot, sflags3 = 0, shp = 0;
			const int32_t sfields = entry && *entry ? sscanf(entry, "%d:%d:%d:%d", &sframe, &sslot, &sflags3, &shp) : 0;
			if (sfields >= 2 &&
			        dbg_spawn_frames > sframe && sslot >= 0 && sslot < NUMBER_OBJECTS) {
				dbg_spawn_entry++;
				int16_t sp = CreateItem();
				if (sp != NO_ITEM) {
					ITEM_INFO* si = &items[sp];
					si->object_number = (int16_t)sslot;
					si->room_number = lara_item->room_number;
					si->pos.x_pos = lara_item->pos.x_pos;
					si->pos.y_pos = lara_item->pos.y_pos - 256;
					si->pos.z_pos = lara_item->pos.z_pos;
					si->pos.y_rot = lara_item->pos.y_rot;
					InitialiseItem(sp);
					AddActiveItem(sp);
					si->status = ITEM_ACTIVE;
					if (sfields >= 3)
						si->item_flags[3] = (int16_t)sflags3;
					if (sfields >= 4)
						si->hit_points = (int16_t)shp;
					fprintf(stderr, "T4P_DEBUG_SPAWN_ITEM: gc=%u created item %d slot %d\n",
					        (uint32_t)GlobalCounter, sp, sslot);
					fflush(stderr);
				}
			}
		}

		// T4P_DEBUG_FREE_ITEM="<frame>:<item>[;<frame>:<item>…]" - free an item created
		// during play (index >= level_items) with KillItem, the way a spent flare or a
		// landed bolt is freed: its slot goes back on the free list with its object
		// number left as it was. Frames count like T4P_DEBUG_SPAWN_ITEM's. Written for
		// log 897 (the typed cheat DOOR must not act on such a slot).
		if (const char* dbg_free = T4P_GETENV("T4P_DEBUG_FREE_ITEM")) {
			static int32_t dbg_free_frames = 0;
			static int32_t dbg_free_entry = 0;
			dbg_free_frames++;

			const char* entry = dbg_free;
			for (int32_t skip = 0; entry && skip < dbg_free_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			int32_t fframe, fidx;
			if (entry && *entry && sscanf(entry, "%d:%d", &fframe, &fidx) == 2 && dbg_free_frames > fframe) {
				dbg_free_entry++;
				if (fidx >= level_items && fidx < ITEM_COUNT) {
					fprintf(stderr, "T4P_DEBUG_FREE_ITEM: gc=%u item %d (obj %d) freed\n",
					        (uint32_t)GlobalCounter, fidx, items[fidx].object_number);
					fflush(stderr);
					KillItem((int16_t)fidx);
				}
			}
		}

		// T4P_DEBUG_SET_ITEM_TIMER="<frame>:<item>:<timer>[;...]" - set an
		// item's `timer` (frames; negative = TR4's count-up form) once per
		// entry, at most 32. Added for action 52's countdowns (log 951): two
		// items counting down at once without the level's own triggers.
		if (const char* dbg_tm = T4P_GETENV("T4P_DEBUG_SET_ITEM_TIMER")) {
			static int32_t dbg_tm_frames = 0;
			static uint32_t dbg_tm_done = 0;
			dbg_tm_frames++;
			int32_t idx = 0;
			for (const char *p = dbg_tm; p && *p && idx < 32;
			     p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL, idx++) {
				int32_t tf = 0, ti = 0, tv = 0;
				if ((dbg_tm_done & (1u << idx)) || sscanf(p, "%d:%d:%d", &tf, &ti, &tv) != 3) {
					continue;
				}
				if (dbg_tm_frames > tf && ti >= 0 && ti < level_items) {
					dbg_tm_done |= 1u << idx;
					fprintf(stderr, "T4P_DEBUG_SET_ITEM_TIMER: gc=%u item %d (obj %d) timer %d -> %d\n",
					        (uint32_t)GlobalCounter, ti, items[ti].object_number, (int32_t)items[ti].timer, tv);
					fflush(stderr);
					items[ti].timer = (int16_t)tv;
				}
			}
		}

		// T4P_DEBUG_SET_ITEM_HP="<frame>:<item>:<hp>" - set a target item's
		// hit_points once. The companion to T4P_DEBUG_EXPLODE_AT_ITEM for
		// exercising the explosion-KILL path on a high-HP enemy: lower the HP
		// under the blast damage first, then detonate (KILL_ITEM would run the
		// normal death-animation path instead). Since log 866 a schedule:
		// entries separated by ';' (at most 32), each applied once - a single
		// entry behaves as before.
		if (const char* dbg_hp = T4P_GETENV("T4P_DEBUG_SET_ITEM_HP")) {
			static int32_t dbg_hp_frames = 0;
			static uint32_t dbg_hp_done = 0;
			dbg_hp_frames++;
			int32_t idx = 0;
			for (const char *p = dbg_hp; p && *p && idx < 32;
			     p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL, idx++) {
				int32_t hf = 0, hi = 0, hv = 0;
				if ((dbg_hp_done & (1u << idx)) || sscanf(p, "%d:%d:%d", &hf, &hi, &hv) != 3) {
					continue;
				}
				if (hi == -1)
					hi = lara.item_number;   // -1 = Lara, whatever her index in this level
				if (dbg_hp_frames > hf && hi >= 0 && hi < level_items) {
					dbg_hp_done |= 1u << idx;
					fprintf(stderr, "T4P_DEBUG_SET_ITEM_HP: item %d (obj %d) hp %d -> %d\n",
					        hi, items[hi].object_number, (int32_t)items[hi].hit_points, hv);
					fflush(stderr);
					items[hi].hit_points = (int16_t)hv;
				}
			}
		}

		// T4P_DEBUG_SET_ITEM_HIT="<frame>:<item>" (log 863) - mark an item as hit
		// (hit_status 1) once, before the item controls run, so a creature's
		// "every frame it is hit" branch runs without a shot; its AnimateItem
		// clears the flag again.
		if (const char* dbg_hit = T4P_GETENV("T4P_DEBUG_SET_ITEM_HIT")) {
			static int32_t dbg_hit_frames = 0;
			static bool dbg_hit_done = false;
			int32_t hf = 0, hi = 0;
			dbg_hit_frames++;
			if (!dbg_hit_done && sscanf(dbg_hit, "%d:%d", &hf, &hi) == 2 && dbg_hit_frames > hf && hi >= 0 &&
			    hi < level_items) {
				dbg_hit_done = true;
				items[hi].hit_status = 1;
				fprintf(stderr, "T4P_DEBUG_SET_ITEM_HIT: gc=%u item %d (obj %d) marked as hit\n",
				        (uint32_t)GlobalCounter, hi, (int32_t)items[hi].object_number);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_SET_ITEM_ANIM="<frame>:<item>:<animation, counted from the
		// object's first>" - put an item on one of its animations once, and
		// print its animation on every later frame it changes. Made for the
		// save test of log 773 (an object with more than 128 animations).
		// Since log 865 a schedule: entries separated by ';' (at most 32), each
		// applied once; the animation of the FIRST entry's item is printed.
		// Since log 874 an entry may end in ":<state>" - the item's current and
		// goal state are then that state, not the animation's own (to hold the
		// Lizard's gas state on an animation long enough to reach its gas frames).
		if (const char* dbg_an = T4P_GETENV("T4P_DEBUG_SET_ITEM_ANIM")) {
			static int32_t dbg_an_frames = 0, dbg_an_last = -32768, dbg_an_item = -1;
			static uint32_t dbg_an_done = 0;
			dbg_an_frames++;
			int32_t idx = 0;
			for (const char *p = dbg_an; p && *p && idx < 32;
			     p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL, idx++) {
				int32_t af = 0, ai = 0, av = 0, as = -1;
				const int32_t an_fields = sscanf(p, "%d:%d:%d:%d", &af, &ai, &av, &as);
				if (an_fields < 3 || ai < 0 || ai >= level_items) {
					continue;
				}
				if (dbg_an_item < 0) {
					dbg_an_item = ai;
				}
				ITEM_INFO *it = &items[ai];
				const int32_t base = objects[it->object_number].anim_index;
				if (!(dbg_an_done & (1u << idx)) && dbg_an_frames > af && base + av >= 0 && base + av < num_anims) {
					dbg_an_done |= 1u << idx;
					it->anim_number = (int16_t)(base + av);
					it->frame_number = anims[it->anim_number].frame_base;
					it->current_anim_state = an_fields == 4 ? (int16_t)as : anims[it->anim_number].current_anim_state;
					it->goal_anim_state = it->current_anim_state;
				}
			}
			if (dbg_an_item >= 0) {
				const int32_t ai = dbg_an_item;
				ITEM_INFO *it = &items[ai];
				const int32_t base = objects[it->object_number].anim_index;
				if (it->anim_number != dbg_an_last) {
					dbg_an_last = it->anim_number;
					fprintf(stderr, "T4P_DEBUG_SET_ITEM_ANIM: gc=%u item %d (obj %d, first animation %d) is on animation %d = its %d\n",
					        (uint32_t)GlobalCounter, ai, (int32_t)it->object_number, base, (int32_t)it->anim_number,
					        (int32_t)it->anim_number - base);
					fflush(stderr);
				}
			}
		}

		// T4P_DEBUG_TOMO_WEATHER_SET="<frame>:<value>" - the "tomo" weather
		// flipeffect's work (1 rain, 2 snow, 3 off) at a frame of the session,
		// and T4P_DEBUG_BIKE_EXPLODE=<frame> - BikeExplode on the level's first
		// MOTORBIKE as it stands (log 784; expect Lara to die where the game's
		// exe kills item 0 with the bike - run it under a watchdog).
		if (const char* dbg_tw = T4P_GETENV("T4P_DEBUG_TOMO_WEATHER_SET")) {
			static int32_t dbg_tw_frames = 0;
			static bool dbg_tw_done = false;
			int32_t tf = 0, tv = 0;
			dbg_tw_frames++;
			if (!dbg_tw_done && sscanf(dbg_tw, "%d:%d", &tf, &tv) == 2 && dbg_tw_frames > tf) {
				dbg_tw_done = true;
				T4PlusTomoWeatherSet(tv);
				fprintf(stderr, "T4P_DEBUG_TOMO_WEATHER_SET: gc=%u level %d -> %d (rain type %d, snow type %d)\n", (uint32_t)GlobalCounter,
				        gfCurrentLevel, T4PlusTomoWeatherGet(), (int32_t)t4p_rain_type, (int32_t)t4p_snow_type);
				fflush(stderr);
			}
		}
		if (const char* dbg_be = T4P_GETENV("T4P_DEBUG_BIKE_EXPLODE")) {
			static int32_t dbg_be_frames = 0;
			static bool dbg_be_done = false;
			dbg_be_frames++;
			if (!dbg_be_done && dbg_be_frames > atoi(dbg_be)) {
				dbg_be_done = true;
				for (int32_t i = 0; i < level_items; i++) {
					if (items[i].object_number == MOTORBIKE) {
						fprintf(stderr, "T4P_DEBUG_BIKE_EXPLODE: gc=%u item %d; item 0 is slot %d, hp %d, mesh_bits %#x before\n",
						        (uint32_t)GlobalCounter, i, (int32_t)items[0].object_number, (int32_t)items[0].hit_points, (uint32_t)items[0].mesh_bits);
						BikeExplode(&items[i]);
						fprintf(stderr, "T4P_DEBUG_BIKE_EXPLODE: after: item 0 hp %d, mesh_bits %#x, flags %#x; lara hp %d\n",
						        (int32_t)items[0].hit_points, (uint32_t)items[0].mesh_bits, (uint32_t)(uint16_t)items[0].flags, (int32_t)lara_item->hit_points);
						fflush(stderr);
						break;
					}
				}
			}
		}

		// T4P_DEBUG_PLAY_SFX="<frame>:<sfx>[:<period>]" - play sound effect
		// <sfx> at Lara from <frame> on, once or every <period> frames. Made for
		// the reverb work (log 756): a headless scene is often a silent one.
		if (const char* dbg_sfx = T4P_GETENV("T4P_DEBUG_PLAY_SFX")) {
			static int32_t dbg_sfx_frames = 0;
			int32_t sf = 0, sid = 0, sp = 0;
			dbg_sfx_frames++;
			if (sscanf(dbg_sfx, "%d:%d:%d", &sf, &sid, &sp) >= 2 && lara_item &&
			        (dbg_sfx_frames == sf || (sp > 0 && dbg_sfx_frames > sf && (dbg_sfx_frames - sf) % sp == 0))) {
				// -1 = the level's first LOOPED effect that is not a no-pan one
				// (a looped sound must be asked for every frame: period 1).
				for (int32_t k = 0; sid == -1 && k < sample_lut_size; k++) {
					const int32_t lut = sample_lut[k];
					if (lut >= 0 && lut < sample_info_count && (sample_infos[lut].flags & 3) == 3 && !(sample_infos[lut].flags & 0x1000))
						sid = k;
				}
				const int32_t r = SoundEffect(sid, &lara_item->pos, SFX_DEFAULT);
				if (sp != 1 || dbg_sfx_frames == sf + 1)
					fprintf(stderr, "T4P_DEBUG_PLAY_SFX: frame %d sfx %d -> %d (camera room %d)\n", dbg_sfx_frames, sid, r, (int32_t)camera.pos.room_number);
			}
		}

		// T4P_DEBUG_EXPLODE_AT_ITEM="<frame>:<item>" - detonate a grenade at a
		// target item's position (creates a GRENADE with hit_points=1 so it
		// explodes next frame), exercising the real grenade explosion + area-damage
		// gate without choreographing weapon aim/fire. Pairs with T4P_DEBUG_GRENADE_DMG.
		if (const char* dbg_ex = T4P_GETENV("T4P_DEBUG_EXPLODE_AT_ITEM")) {
			static int32_t dbg_ex_frames = 0;
			static bool dbg_ex_done = false;
			int32_t ef = 0, ei = 0;
			dbg_ex_frames++;
			if (!dbg_ex_done && sscanf(dbg_ex, "%d:%d", &ef, &ei) == 2 &&
			        dbg_ex_frames > ef && ei >= 0 && ei < level_items) {
				dbg_ex_done = true;
				ITEM_INFO* tgt = &items[ei];
				int16_t gn = CreateItem();
				if (gn != NO_ITEM) {
					ITEM_INFO* g = &items[gn];
					g->object_number = GRENADE;
					g->room_number = tgt->room_number;
					g->pos.x_pos = tgt->pos.x_pos;
					g->pos.y_pos = tgt->pos.y_pos - 256;
					g->pos.z_pos = tgt->pos.z_pos;
					g->pos.x_rot = 0;
					g->pos.y_rot = 0;
					g->pos.z_rot = 0;
					InitialiseItem(gn);
					g->speed = 0;
					g->fallspeed = 0;
					g->hit_points = 1; // explodes next frame
					AddActiveItem(gn);
					g->status = ITEM_ACTIVE;
					fprintf(stderr, "T4P_DEBUG_EXPLODE_AT_ITEM: grenade item %d at item %d (obj %d) pos=(%d,%d,%d)\n",
					        gn, ei, tgt->object_number, tgt->pos.x_pos, tgt->pos.y_pos, tgt->pos.z_pos);
					fflush(stderr);
				}
			}
		}

		// T4P_DEBUG_TEST_SFX="<sfx>[,<sfx>…]" - once the level has settled (frame
		// 60), print each SFX's sample_lut mapping and force-play it at Lara. A
		// keeper diagnostic for "is this sound effect even loaded on this level?"
		// questions (sample_lut[sfx] == -1 means the level's sound map has no
		// sample for that effect, so it is silent no matter what triggers it).
		if (const char* dbg_sfx = T4P_GETENV("T4P_DEBUG_TEST_SFX")) {
			static int32_t dbg_sfx_frames = 0;
			static bool dbg_sfx_done = false;
			dbg_sfx_frames++;
			if (!dbg_sfx_done && dbg_sfx_frames > 60 && lara_item) {
				dbg_sfx_done = true;
				const char* p = dbg_sfx;
				while (p && *p) {
					int32_t sfx = atoi(p);
					int16_t lut = (sfx >= 0 && sample_lut) ? sample_lut[sfx] : -99;
					int32_t rc = SoundEffect(sfx, &lara_item->pos, SFX_ALWAYS);
					fprintf(stderr, "T4P_DEBUG_TEST_SFX: sfx=%d sample_lut=%d SoundEffect_rc=%d\n", sfx, (int32_t)lut, rc);
					fflush(stderr);
					p = strchr(p, ',');
					if (p) p++;
				}
			}
		}

		// T4P_DEBUG_ITEM_STATE=<item>[,<item>...] - one line per frame with a
		// named item's ACTIVATION state (flags/timer/status/active) next to its
		// animation and position. The "why did this door/gate close again?"
		// diagnostic: a trigger timer counting down in `timer=` is visible here
		// long before the item's animation shows it (Coyote Creek 2 log entry -
		// a gate opened with timer=120 and shut four seconds later).
		if (const char *dbg_it = T4P_GETENV("T4P_DEBUG_ITEM_STATE")) {
			for (const char *q = dbg_it; q; q = (q = strchr(q, ',')) ? q + 1 : NULL) {
				int32_t idx = atoi(q);
				if (idx < 0 || idx >= ITEM_COUNT) continue;
				ITEM_INFO *it = &items[idx];
				fprintf(stderr, "ITEMSTATE: gc=%u item=%d obj=%d flags=%#x timer=%d status=%d active=%d anim=%d frame=%d state=%d goal=%d pos=(%d,%d,%d) room=%d yrot=%d hp=%d lara_hp=%d xrot=%d iflags=%d/%d/%d/%d swap=%#x ai=%#x fired=%d\n",
				        (uint32_t)GlobalCounter, idx, it->object_number, (uint32_t)(uint16_t)it->flags,
				        (int32_t)it->timer, (int32_t)it->status, (int32_t)it->active,
				        it->anim_number, it->frame_number, it->current_anim_state, it->goal_anim_state,
				        it->pos.x_pos, it->pos.y_pos, it->pos.z_pos, it->room_number, (int32_t)it->pos.y_rot,
				        (int32_t)it->hit_points, lara_item ? (int32_t)lara_item->hit_points : 0, (int32_t)it->pos.x_rot,
				        (int32_t)it->item_flags[0], (int32_t)it->item_flags[1], (int32_t)it->item_flags[2], (int32_t)it->item_flags[3],
				        (uint32_t)it->meshswap_meshbits, (uint32_t)it->ai_bits, (int32_t)it->fired_weapon);
			}
			fflush(stderr);
		}

		// T4P_DEBUG_LARA_STATE - one line per frame with Lara's animation number,
		// current/goal state, frame, facing and position + gun_status. A keeper
		// diagnostic for "why won't Lara interact?" questions (switch/pickup
		// collisions gate on an exact anim_number and facing bounds).
		if (T4P_GETENV("T4P_DEBUG_LARA_STATE") && lara_item) {
			fprintf(stderr, "LARASTATE: gc=%u anim=%d state=%d goal=%d frame=%d yrot=%d pos=(%d,%d,%d) room=%d gun=%d gun_type=%d target=%d climb=%d xrot=%d\n",
			        (uint32_t)GlobalCounter, lara_item->anim_number, lara_item->current_anim_state,
			        lara_item->goal_anim_state, lara_item->frame_number, lara_item->pos.y_rot,
			        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
			        lara_item->room_number, lara.gun_status, lara.gun_type,
			        lara.target ? (int32_t)(lara.target - items) : -1, (int32_t)lara.climb_status, lara_item->pos.x_rot);
			fprintf(stderr, "  LARAHANDS: IsMoving=%d MoveCount=%d GeneralPtr=%d IsClimbing=%d RopePtr=%d vehicle=%d flare_left=%d air=%d flare_age=%d flares=%d\n",
			        (int32_t)lara.IsMoving, (int32_t)lara.MoveCount, (int32_t)lara.GeneralPtr,
			        (int32_t)lara.IsClimbing, (int32_t)lara.RopePtr, (int32_t)lara.vehicle,
			        (int32_t)lara.flare_control_left, (int32_t)lara.air, (int32_t)lara.flare_age, (int32_t)lara.num_flares);
			// The lasersight: whether the sight is engaged (LOOK with a
			// revolver/crossbow that CARRIES it), and where its dot landed.
			// "Why won't the lasersight fire?" is usually one of these three.
			fprintf(stderr, "  LARASIGHT: LaserSight=%d BinocularRange=%d sixshooter_carried=%#x crossbow_carried=%#x head_x=%d torso_x=%d cam=(%d,%d,%d) dot=(%d,%d,%d)\n",
			        (int32_t)LaserSight, (int32_t)BinocularRange,
			        (uint32_t)lara.sixshooter_type_carried, (uint32_t)lara.crossbow_type_carried,
			        (int32_t)lara.head_x_rot, (int32_t)lara.torso_x_rot,
			        camera.pos.x, camera.pos.y, camera.pos.z,
			        LaserSightX, LaserSightY, LaserSightZ);
			// Jump physics: an ACMD_JUMPVEL launch (springboards, TRNG forced
			// jump animations) is only visible here - anim and state alone
			// cannot tell a launch that fired from one that was overridden.
			fprintf(stderr, "  LARAVEL: fallspeed=%d speed=%d gravity=%d calc_fallspeed=%d\n",
			        (int32_t)lara_item->fallspeed, (int32_t)lara_item->speed,
			        (int32_t)lara_item->gravity_status, (int32_t)lara.calc_fallspeed);
			if (lara.gun_type == WEAPON_GRENADE) {
				fprintf(stderr, "  GRENADE_AMMO: grenade_type_carried=%#x ammo1=%d ammo2=%d ammo3=%d\n",
				        lara.grenade_type_carried,
				        lara.num_grenade_ammo1, lara.num_grenade_ammo2, lara.num_grenade_ammo3);
				const char *n1 = GetFixedStringForTextID(TXT_Grenadegun_Normal_Ammo);
				const char *n2 = GetFixedStringForTextID(TXT_Grenadegun_Super_Ammo);
				const char *n3 = GetFixedStringForTextID(TXT_Grenadegun_Flash_Ammo);
				fprintf(stderr, "  GRENADE_NAMES: AMMO1='%s' AMMO2='%s' AMMO3='%s'\n",
				        n1 ? n1 : "(null)", n2 ? n2 : "(null)", n3 ? n3 : "(null)");
			}
			fflush(stderr);
		}

		UpdateSky();
		RPC_Update();

		ng_key_global_triggers_armed = true;   // TRNG's key GlobalTriggers run on this read (log 1037)
		const int32_t input_read = S_UpdateInput();
		ng_key_global_triggers_armed = false;

		if (input_read == IN_ALL) {
			return 0;
		}

		if (bDisableLaraControl) {
			// A forced spotcam (SPOTCAM flag 0x400) disables ordinary Lara
			// control by wiping dbinput - but a TRNG "wait for Escape" text
			// prompt (flipeffects 148/149) is routinely triggered ALONGSIDE
			// exactly this kind of fixed cutscene camera (dialogue shown over
			// a held camera angle), and its only dismissal path while
			// freezing is NGWaitEscapeProcess() below, which needs to see
			// IN_DESELECT. Wiping it unconditionally here meant the box could
			// never close - and since the freeze's own "continue" (below)
			// skips CalculateSpotCams() every tick it stays up, the camera
			// sequence could never finish either, so bDisableLaraControl
			// itself never cleared: a permanent deadlock, camera and dialogue
			// both frozen forever (Kitten Adventure's gorilla conversation,
			// 2026-08-21). Keep every other action bit gated as before.
			if (gfCurrentLevel) {
				dbinput &= IN_DESELECT;
			}

			input &= IN_LOOK;
		}

		// T4P_DEBUG_INPUT_STATE - one line per frame with the composed input
		// words AFTER every gate that can wipe them, plus each gate's state.
		// "Lara ignores injected/real input" splits cleanly into which word
		// died and which flag killed it.
		if (T4P_GETENV("T4P_DEBUG_INPUT_STATE")) {
			fprintf(stderr, "INPUTSTATE: gc=%u input=%#x dbinput=%#x disableLara=%d ng_disable=%#x spotcam=%d\n",
			        (uint32_t)GlobalCounter, (uint32_t)input, (uint32_t)dbinput,
			        (int32_t)bDisableLaraControl, (uint32_t)ng_input_to_disable, (int32_t)bUseSpotCam);
			fflush(stderr);
		}

		// Flipeffects 97/98 queue a backup save or restore; both need a moment
		// where the game is between frames rather than part-way through a
		// trigger list. A restore has rebuilt the savegame state, so the level
		// loop must end with the same status the load-game menu returns.
		int32_t backup_status = NGProcessBackupRequest();
		if (backup_status) {
			if (T4P_GETENV("T4P_DEBUG_FRAMESKIP_TRACE")) {
				fprintf(stderr, "FRAMESKIP: gc=%u gfCurrentLevel=%d reason=BackupStatus(%d)\n", (uint32_t)GlobalCounter, gfCurrentLevel, backup_status);
				fflush(stderr);
			}
			return backup_status;
		}

		// The prompts that do not hold the game (flipeffects 209 / 210); those that do wait at
		// the top of the loop.
		NGWaitEscapeProcess();

		if (cutseq_trig) {
			if (IsKeyPressed(T4P_KEY_ESCAPE)
				&& !ScreenFading && !bDoCredits && tomb4.cutseq_skipper) {
				cutseq_trig = 3;
			}

			input = 0;

			if (cutseq_num == 27) {
				input = IN_ACTION;
			}
		}

		// A TRNG "wait Escape" text prompt (flipeffects 209/210) owns the
		// Escape key while it is on screen: it means "close this", not
		// "inventory", so the press has to be swallowed here - before the
		// IN_OPTION check below - exactly as the real engine does.
		if (NGConsumeEscapeForTextPrompt()) {
			input &= ~IN_OPTION;
			dbinput &= ~IN_OPTION;
		}

		SetDebounce = false;

		// TEMP DEBUG (inventory scale repro): force inventory entry.
		if (T4P_GETENV("T4P_DEBUG_FORCE_EXAMINE") || T4P_GETENV("T4P_DEBUG_OPEN_INVENTORY")) {
			static int32_t dbg_force_examine_frames = 0;
			if (++dbg_force_examine_frames == 90) {
				GLOBAL_enterinventory = 0;
			}
		}

		if (T4P_GETENV("T4P_DEBUG_FRAMESKIP_TRACE")) {
			fprintf(stderr, "INVENTORY_GATE: gc=%u level=%d dbinput=%#x GLOBAL_enterinventory=%d cutseq_trig=%d hp=%d\n",
			        (uint32_t)GlobalCounter, gfCurrentLevel, dbinput, GLOBAL_enterinventory, cutseq_trig,
			        lara_item ? lara_item->hit_points : -1);
			fflush(stderr);
		}
		// TRNG's numeric patch 0xCC (exe 0x448C08, DLL 0x100d8032): while a black
		// screen or cinema bars run (flipeffects 367 / 369) and for twelve frames
		// after, a request for the inventory is refused, and it takes the frame's
		// keys with it - `input`'s low word, `dbinput` and `inputBusy` are zeroed
		// and the save / load / pause tests below see no key (log 927).
		bool ng_inventory_refused = false;
		if (gfCurrentLevel && (dbinput & IN_OPTION || GLOBAL_enterinventory != -1) && !cutseq_trig && lara_item->hit_points > 0
		        && NGCurtainRefusesInventory()) {
			ng_inventory_refused = true;
			input &= ~0xffff;
			dbinput = 0;
			inputBusy = 0;
			if (T4P_GETENV("T4P_DEBUG_CURTAIN")) {
				fprintf(stderr, "CURTAIN: gc=%u the inventory is refused\n", (uint32_t)GlobalCounter);
				fflush(stderr);
			}
		}
		if (trep_extras.diary_key && !(dbinput & IN_OPTION) && TrepDiaryKeyPressed())
			GLOBAL_enterinventory = MEMCARD_LOAD_INV_ITEM;   // the diary's key (log 1300)
		if (!ng_inventory_refused && gfCurrentLevel && (dbinput & IN_OPTION || GLOBAL_enterinventory != -1) && !cutseq_trig && lara_item->hit_points > 0) {
			if (S_CallInventory2()) {
				if (T4P_GETENV("T4P_DEBUG_FRAMESKIP_TRACE")) {
					fprintf(stderr, "FRAMESKIP: gc=%u gfCurrentLevel=%d reason=S_CallInventory2\n", (uint32_t)GlobalCounter, gfCurrentLevel);
					fflush(stderr);
				}
				return 2;
			}
			// ClassicInventory: "Exit to title" chosen on a passport page
			// (action::exit_to_title) - the same way out as the pause menu's.
			if (ng_cinv_exit_to_title) {
				ng_cinv_exit_to_title = false;
				return 1;
			}
		}

		// T4P_DEBUG_LEVEL_JUMP="<from level>:<frame>:<to level>[;...]" - walk
		// out of a level without finding its exit trigger. Setting
		// gfLevelComplete is exactly what a TO_LEVELJUMP floordata trigger
		// does, so this takes the real transition path: sgSaveLevel() on the
		// way out, sgRestoreLevel() on the way in.
		//
		// It exists because the hub round trip (leave a level, come back, find
		// the level's state intact) is otherwise only reachable by playing to
		// two exits. Each entry fires once, and is keyed on the level it fires
		// IN as well as the frame - GlobalCounter is not comparable across a
		// level load, so a bare frame would fire in whichever level got there
		// first.
		if (const char *jump_spec = T4P_GETENV("T4P_DEBUG_LEVEL_JUMP")) {
			static uint32_t fired_mask = 0;
			const char *p = jump_spec;
			for (int32_t entry = 0; entry < 32 && *p; entry++) {
				int32_t from = 0, frame = 0, to = 0;
				if (sscanf(p, "%d:%d:%d", &from, &frame, &to) == 3 &&
				    !(fired_mask & (1u << entry)) &&
				    gfCurrentLevel == from && (int32_t)GlobalCounter >= frame) {
					fired_mask |= (1u << entry);
					fprintf(stderr, "LEVEL_JUMP: gc=%u level %d -> %d\n",
					        (uint32_t)GlobalCounter, from, to);
					fflush(stderr);
					gfLevelComplete = to;
				}
				const char *next = strchr(p, ';');
				if (!next) {
					break;
				}
				p = next + 1;
			}
		}

		if (gfLevelComplete) {
			// TEMP DEBUG (sleigh/teleporter repro)
			if (T4P_GETENV("T4P_DEBUG_LEVELCOMPLETE_TRACE")) {
				fprintf(stderr, "LEVELCOMPLETE_RETURN3: gc=%u gfCurrentLevel=%d gfLevelComplete=%d\n",
				        (uint32_t)GlobalCounter, gfCurrentLevel, gfLevelComplete);
				fflush(stderr);
			}
			return 3;
		}

		// TEMP DEBUG (subtitle system repro): force-show a specific subtitle
		// slot (string_id,print_text_id pair) at an exact frame, using the
		// real (string_id=10, print_text_id=1) pair this level's own script
		// uses (TriggerGroup 968, flip 363) - lets the pipeline (parser ->
		// NGGetString -> position scaling -> PrintString) be exercised
		// without needing to navigate to the exact in-game trigger location.
		// Format: ';'-separated "frame:string_id[:print_text_id]" entries;
		// print_text_id omitted (or "-1") calls NGHideSubtitle instead of
		// NGShowSubtitle - e.g. "60:16:1;90:16;90:27:1" shows string 16 at
		// frame 60, then at frame 90 hides 16 and shows 27, simulating a
		// real show/hide/show script sequence.
		if (const char* dbg_sched = T4P_GETENV("T4P_DEBUG_FORCE_SUBTITLE_AT")) {
			static int32_t next_entry = 0;
			const char* entry = dbg_sched;
			for (int32_t skip = 0; entry && skip < next_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry) entry++;
			}

			if (entry && *entry) {
				int32_t at_frame, string_id, print_text_id;
				int32_t parsed = sscanf(entry, "%d:%d:%d", &at_frame, &string_id, &print_text_id);

				if (parsed >= 2 && (int32_t)GlobalCounter >= at_frame) {
					next_entry++;

					if (parsed >= 3 && print_text_id >= 0) {
						NGShowSubtitle((uint8_t)string_id, (uint8_t)print_text_id);
						const NG_PRINT_TEXT *rec = (print_text_id < MAX_NG_PRINT_TEXTS) ? &current_print_texts[print_text_id] : NULL;
						fprintf(stderr, "T4P_DEBUG_FORCE_SUBTITLE_AT: show string_id=%d print_text_id=%d text=\"%s\" record(color_cl=%d,font_type_ft=%#x,duration=%d,x=%d,y=%d)\n",
						        string_id, print_text_id, NGGetString((int16_t)(string_id | 0x8000)),
						        rec ? rec->color_cl : -1, rec ? rec->font_type_ft : 0, rec ? rec->duration_seconds : -1,
						        rec ? rec->x_position : -1, rec ? rec->y_position : -1);
					} else {
						NGHideSubtitle((uint8_t)string_id);
						fprintf(stderr, "T4P_DEBUG_FORCE_SUBTITLE_AT: hide string_id=%d\n", string_id);
					}
					fflush(stderr);
				}
			}
		}

		// TEMP DEBUG (WindowsFont font-name resolution research): dump the
		// STANDARD string table (not ng_strings[]) for a range, to check
		// whether WindowFontName resolves through NGGetString's positive
		// (standard-table) branch instead.
		if (const char* dbg_range = T4P_GETENV("T4P_DEBUG_DUMP_STD_STRINGS")) {
			static bool fired = false;
			int32_t lo, hi;
			if (!fired && sscanf(dbg_range, "%d:%d", &lo, &hi) == 2) {
				fired = true;
				for (int32_t i = lo; i <= hi; i++) {
					char *s = NGGetString((int16_t)i);
					fprintf(stderr, "std_strings[%d] = \"%s\"\n", i, s ? s : "(null)");
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (subtitle color regression repro): dump raw bytes of a
		// range of ng_strings[] to check for embedded sub-0x20 control
		// bytes (PrintStringScaled treats any char <20 as an inline
		// "col = s-1" color override, which would silently clobber
		// NG_SUBTITLE_COLOR).
		if (const char* dbg_range = T4P_GETENV("T4P_DEBUG_DUMP_NG_STRINGS")) {
			static bool fired = false;
			int32_t lo, hi;
			if (!fired && sscanf(dbg_range, "%d:%d", &lo, &hi) == 2) {
				fired = true;
				for (int32_t i = lo; i <= hi; i++) {
					char *s = NGGetString((int16_t)(i | 0x8000));
					if (!s) continue;
					fprintf(stderr, "ng_strings[%d] len=%zu bytes:", i, strlen(s));
					for (const unsigned char *p = (const unsigned char*)s; *p; p++) {
						if (*p < 0x20) fprintf(stderr, " [%02x]", *p);
					}
					fprintf(stderr, " text=\"%s\"\n", s);
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (subtitle-color repro): dump every populated
		// PARAM_PRINT_TEXT record (duration_seconds != -1 sentinel) once per
		// level, with its resolved string and CL_ color, to find which real
		// narration lines use which colors.
		if (T4P_GETENV("T4P_DEBUG_DUMP_PRINT_TEXTS")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				for (int32_t i = 0; i < MAX_NG_PRINT_TEXTS; i++) {
					const NG_PRINT_TEXT &pt = current_print_texts[i];
					if (pt.duration_seconds != -1) {
						fprintf(stderr, "PRINT_TEXT[%d]: color_cl=%u font_type_ft=%#x blink_time=%d duration=%d x=%d y=%d\n",
						        i, pt.color_cl, pt.font_type_ft, pt.blink_time, pt.duration_seconds, pt.x_position, pt.y_position);
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG ("Meet with Yeshe the monk." repro): scan EVERY trigger
		// group's flipeffect entries for ANY (regardless of flip number)
		// whose raw 15-bit timer value exactly equals a given target - i.e.
		// look for a flip that takes a full, un-split string index as its
		// whole parameter, rather than splitting into (string_id,
		// print_text_id) bytes the way the NGShowSubtitle family does.
		if (const char* dbg_val = T4P_GETENV("T4P_DEBUG_FIND_RAW_TIMER_VALUE")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				int32_t target = atoi(dbg_val);
				for (int32_t slot = 0; slot < ng_trigger_group_pool_count; slot++) {
					int32_t tg_id = ng_trigger_group_id_for_slot[slot];
					NG_TRIGGER_GROUP &tg = ng_trigger_group_pool[slot];
					for (int32_t di = 0; di < tg.data_size; di++) {
						uint16_t raw_timer = tg.data[di].timer;
						uint16_t full_timer = raw_timer & 0x7fff;
						uint16_t obj = tg.data[di].object;
						uint16_t plugin_id = tg.data[di].plugin_id;
						bool match_timer = (full_timer == (uint16_t)target) || (raw_timer == (uint16_t)target);
						bool match_object = (obj == (uint16_t)target);
						bool match_plugin = (plugin_id == (uint16_t)target);
						if (match_timer || match_object || match_plugin) {
							const char* kind = (tg.data[di].flags & TGROUP_FLIPEFFECT) ? "FLIPEFFECT" :
							                   (tg.data[di].flags & TGROUP_ACTION) ? "ACTION" :
							                   (tg.data[di].flags & TGROUP_CONDITION_TRIGGER) ? "CONDITION" : "OTHER";
							fprintf(stderr, "FIND_RAW_TIMER_VALUE: trigger_group=%d data_index=%d kind=%s flags=%#06x plugin_id=%u object=%u raw_timer=%u full_timer=%u match_timer=%d match_object=%d match_plugin=%d\n",
							        tg_id, di, kind, tg.data[di].flags, plugin_id, obj, raw_timer, full_timer, match_timer, match_object, match_plugin);
						}
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG ("Meet with Yeshe the monk." repro): dump every
		// populated plugin slot (declared for this level) - id, resolved
		// name, enabled state, and whether it resolved to a T4Plus-native
		// implementation - to identify which real plugin drives the
		// plugin_id=4/flip591 calls found in trigger_group 833.
		if (T4P_GETENV("T4P_DEBUG_DUMP_NG_PLUGINS")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
					if (!ng_plugins[i].is_enabled && ng_plugins[i].ng_plugin_string_id == 0) continue;
					char *name = NGGetPluginString((int16_t)i);
					fprintf(stderr, "NG_PLUGIN[%d]: string_id=%d name=\"%s\" is_enabled=%d t4plus_plugin=%d\n",
					        i, ng_plugins[i].ng_plugin_string_id, name ? name : "(null)", ng_plugins[i].is_enabled, ng_plugins[i].t4plus_plugin);
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG ("Meet with Yeshe the monk." repro): scan EVERY trigger
		// group for any flip 64/65/203/207/208/363 (NGShowSubtitle-family)
		// entry referencing a specific string_id (comma-separated list), to
		// find what (if anything) is actually scripted to show it -
		// independent of which Organizer/mechanism ends up invoking it.
		if (const char* dbg_ids = T4P_GETENV("T4P_DEBUG_FIND_STRING_ID_USAGE")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				int32_t wanted[16];
				int32_t wanted_count = 0;
				{
					const char* p = dbg_ids;
					while (*p && wanted_count < 16) {
						wanted[wanted_count++] = atoi(p);
						p = strchr(p, ',');
						if (!p) break;
						p++;
					}
				}
				for (int32_t slot = 0; slot < ng_trigger_group_pool_count; slot++) {
					int32_t tg_id = ng_trigger_group_id_for_slot[slot];
					NG_TRIGGER_GROUP &tg = ng_trigger_group_pool[slot];
					for (int32_t di = 0; di < tg.data_size; di++) {
						if (!(tg.data[di].flags & TGROUP_FLIPEFFECT) || tg.data[di].plugin_id != 0) continue;
						uint16_t flip_num = tg.data[di].object;
						if (flip_num != 363 && flip_num != 203 && flip_num != 64 && flip_num != 65 && flip_num != 207 && flip_num != 208) continue;
						uint16_t full_timer = tg.data[di].timer & 0x7fff;
						uint8_t string_id = full_timer & 0xff;
						for (int32_t w = 0; w < wanted_count; w++) {
							if (string_id == (uint8_t)wanted[w]) {
								uint8_t print_text_id = (full_timer >> 8) & 0xff;
								fprintf(stderr, "FIND_STRING_ID_USAGE: trigger_group=%d data_index=%d flip=%u string_id=%u print_text_id=%u text=\"%s\"\n",
								        tg_id, di, flip_num, string_id, print_text_id, NGGetString((int16_t)(string_id | 0x8000)));
							}
						}
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (Organizer letter-sequence repro): raw, unfiltered dump
		// of every data entry in a given range of trigger groups, to see
		// exactly what a group contains when it doesn't match any known
		// NGShowSubtitle-family flip number. Format: "lo:hi" (inclusive).
		// Resolve every NGLE static id to the room, index-within-room and
		// static slot it names - the static counterpart of
		// T4P_DEBUG_DUMP_NGLE, which only covers moveables. Script triggers
		// address statics purely by this id, so without it a trigger-group
		// dump naming "static 4594" cannot be joined to anything in the
		// level file. One-shot, after the level is up.
		if (T4P_GETENV("T4P_DEBUG_DUMP_NG_STATICS")) {
			static int32_t dumped_for_level = -1;
			if (dumped_for_level != gfCurrentLevel && (int32_t)GlobalCounter >= 30) {
				dumped_for_level = gfCurrentLevel;
				int32_t found = 0;
				for (int32_t id = 0; id < NG_STATIC_ID_TABLE_SIZE; id++) {
					NGStaticTableEntry* entry = &ng_static_id_table[id];
					int32_t rn = ng_room_remap_table[entry->remapped_room_index].room_index;
					if (rn < 0 || rn >= number_rooms || entry->mesh_id < 0 || entry->mesh_id >= room[rn].num_meshes) {
						continue;
					}
					MESH_INFO* m = &room[rn].mesh[entry->mesh_id];
					fprintf(stderr, "NGSTATIC %u: room=%d mesh=%d slot=%d flags=0x%04x pos=(%d,%d,%d) yrot=%d\n",
					        id, rn, (int32_t)entry->mesh_id, m->static_number, (uint16_t)m->Flags, m->x, m->y, m->z, (int32_t)m->y_rot);
					found++;
				}
				fprintf(stderr, "NGSTATIC: %d resolvable static id(s) for level %d\n", found, gfCurrentLevel);
				fflush(stderr);
			}
		}

		if (const char* dbg_range = T4P_GETENV("T4P_DEBUG_DUMP_TRIGGER_GROUP_RANGE")) {
			static bool fired = false;
			int32_t lo, hi;
			if (!fired && (int32_t)GlobalCounter >= 30 && sscanf(dbg_range, "%d:%d", &lo, &hi) == 2) {
				fired = true;
				for (int32_t tg_id = lo; tg_id <= hi && tg_id < MAX_NG_TRIGGER_GROUP_ID; tg_id++) {
					NG_TRIGGER_GROUP &tg = *NGGetTriggerGroupOrEmpty(tg_id);
					fprintf(stderr, "TRIGGER_GROUP[%d]: data_size=%d\n", tg_id, tg.data_size);
					for (int32_t di = 0; di < tg.data_size; di++) {
						fprintf(stderr, "  [%d] plugin_id=%u flags=%#06x object=%u timer=%#06x\n",
						        di, tg.data[di].plugin_id, tg.data[di].flags, tg.data[di].object, tg.data[di].timer);
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (Organizer letter-sequence repro): dump every populated
		// Organizer's full appointment list (time + trigger_group), and for
		// each referenced trigger_group, decode any flip 64/65/67/203/363/364
		// (NGShowSubtitle-family) entry it contains - lets the COMPILED,
		// ground-truth sequence of narration calls be compared directly
		// against what actually plays out at runtime.
		// TEMP DEBUG (bell-finale repro): resolve a comma-separated list of
		// NGLE ids through the script-id table, so a script condition that
		// references one can be checked against a real item.
		if (const char* dbg_ngle = T4P_GETENV("T4P_DEBUG_DUMP_NGLE")) {
			// Re-arm per level rather than latching once: the old guard was
			// `level_items > 100`, meant to skip the title level's smaller
			// table while waiting for a savegame reload, but that also made
			// the hook permanently silent ON the title level - which has its
			// own NG script and its own NGLE ids worth resolving.
			static int32_t ngle_dumped_level = -1;
			if (ngle_dumped_level != gfCurrentLevel && (int32_t)GlobalCounter >= 150 && level_items > 0) {
				ngle_dumped_level = gfCurrentLevel;
				char spec[256];
				strncpy(spec, dbg_ngle, sizeof(spec) - 1);
				spec[sizeof(spec) - 1] = 0;
				for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
					int32_t ngle_id = atoi(tok);
					if (ngle_id < 0 || ngle_id >= NG_SCRIPT_ID_TABLE_SIZE) {
						fprintf(stderr, "NGLE[%d]: out of table range\n", ngle_id);
						continue;
					}
					int32_t item_index = ng_script_id_table[ngle_id].script_index;
					fprintf(stderr, "NGLE[%d]: script_index=%d", ngle_id, item_index);
					if (item_index >= 0 && item_index < level_items) {
						ITEM_INFO* it = &items[item_index];
						fprintf(stderr, " -> obj=%d room=%d pos=(%d,%d,%d) status=%d fade_override=%d",
						        it->object_number, it->room_number, it->pos.x_pos, it->pos.y_pos, it->pos.z_pos,
						        it->status, NGGetFadeOverride(item_index));
					} else {
						fprintf(stderr, " -> NO SUCH ITEM (level_items=%d)", level_items);
					}
					fprintf(stderr, "\n");
				}
				fflush(stderr);
			}
		}

		// T4P_DEBUG_FLIPMAP also dumps the WHOLE flip state once the level has
		// settled, not just the toggles. A savegame carries `flip_stats[]` in,
		// so "which flips were already on when I loaded" is a question no
		// toggle-only trace can answer - and in Movement At The Monastery a
		// single wrong flip (4) decides whether the endgame arms at all.
		if (T4P_GETENV("T4P_DEBUG_FLIPMAP")) {
			static int32_t flip_dumped_level = -1;
			if (flip_dumped_level != gfCurrentLevel && (int32_t)GlobalCounter >= 30) {
				flip_dumped_level = gfCurrentLevel;
				fprintf(stderr, "FLIPSTATE: level %d at gc=%u —", gfCurrentLevel, (uint32_t)GlobalCounter);
				for (int32_t f = 0; f < MAX_FLIPMAPS; f++) {
					if (flip_stats[f] || (flipmap[f] & IFL_CODEBITS)) {
						fprintf(stderr, "  flip %d=%s(codebits %#06x)", f,
						        flip_stats[f] ? "ON" : "off", (uint32_t)(flipmap[f] & IFL_CODEBITS));
					}
				}
				fprintf(stderr, "\n");
				fflush(stderr);
			}
		}

		if (T4P_GETENV("T4P_DEBUG_DUMP_ORGANIZERS")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				for (int32_t oid = 0; oid < MAX_NG_ORGANIZERS; oid++) {
					NG_ORGANIZER &org = current_organizers[oid];
					if (org.appointment_count == 0) continue;
					fprintf(stderr, "ORGANIZER[%d]: flags=%#x appointment_count=%u\n", oid, org.flags, org.appointment_count);
					for (uint32_t ai = 0; ai < org.appointment_count; ai++) {
						int32_t tg_id = org.appointments[ai].trigger_group;
						fprintf(stderr, "  appt[%u]: time=%d trigger_group=%d", ai, org.appointments[ai].time, tg_id);
						if (NG_TRIGGER_GROUP *tg_ptr = NGGetTriggerGroup(tg_id)) {
							NG_TRIGGER_GROUP &tg = *tg_ptr;
							for (int32_t di = 0; di < tg.data_size; di++) {
								if ((tg.data[di].flags & TGROUP_FLIPEFFECT) && tg.data[di].plugin_id == 0) {
									uint16_t flip_num = tg.data[di].object;
									if (flip_num == 363 || flip_num == 203 || flip_num == 64 || flip_num == 65 || flip_num == 67 || flip_num == 364) {
										uint16_t full_timer = tg.data[di].timer & 0x7fff;
										uint8_t string_id = full_timer & 0xff;
										uint8_t print_text_id = (full_timer >> 8) & 0xff;
										char *text = NGGetString((int16_t)(string_id | 0x8000));
										fprintf(stderr, " -> flip%u(string_id=%u,print_text_id=%u text=\"%s\")",
										        flip_num, string_id, print_text_id, text ? text : "(null)");
									}
								}
							}
						}
						fprintf(stderr, "\n");
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (PARAM_WTEXT/WindowsFont binding research): dump every
		// populated WindowsFont record (id != 0xffff sentinel) once per level.
		if (T4P_GETENV("T4P_DEBUG_DUMP_WINDOWS_FONTS")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= 30) {
				fired = true;
				for (int32_t i = 0; i < MAX_NG_WINDOWS_FONTS; i++) {
					const NG_WINDOWS_FONT &wf = current_windows_fonts[i];
					if (wf.window_font_name != 0xffff || wf.size_font != 0) {
						char *name = (wf.window_font_name != 0xffff) ? NGGetString((int16_t)wf.window_font_name) : NULL;
						fprintf(stderr, "WINDOWS_FONT[%d]: name_id=%u name=\"%s\" flags=%#x size=%u color_rgb_id=%u shadow_id=%u\n",
						        i, wf.window_font_name, name ? name : "(null)", wf.windows_font_flags, wf.size_font, wf.color_rgb_id, wf.shadow_color_rgb_id);
					}
				}
				for (int32_t i = 0; i < MAX_NG_COLOR_RGB; i++) {
					const NG_COLOR_RGB &c = current_color_rgbs[i];
					if (c.r || c.g || c.b) {
						fprintf(stderr, "COLOR_RGB[%d]: r=%u g=%u b=%u\n", i, c.r, c.g, c.b);
					}
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (death-screen HUD-leak repro): force Lara's death at an
		// exact frame without needing to navigate to real fall/damage.
		if (const char* dbg_frame = T4P_GETENV("T4P_DEBUG_FORCE_DEATH_AT")) {
			static bool fired = false;
			if (!fired && (int32_t)GlobalCounter >= atoi(dbg_frame)) {
				fired = true;
				lara_item->hit_points = 0;
				fprintf(stderr, "T4P_DEBUG_FORCE_DEATH_AT: killed Lara at frame=%u\n", (uint32_t)GlobalCounter);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_MUSIC_OPTIONS_AT=<gc>: what the options' music row does to
		// the music, every frame from <gc> for 10 frames (logs 968, 1168) -
		// without opening the options, whose panels a run must not be driven
		// into. The calls of LoadSave.cpp's row, but Plugin_BASS's.
		if (const char* dbg_frame = T4P_GETENV("T4P_DEBUG_MUSIC_OPTIONS_AT")) {
			const int32_t at = atoi(dbg_frame);
			if ((int32_t)GlobalCounter >= at && (int32_t)GlobalCounter < at + 10) {
				ACMSetVolume();
				S_NGMusicOptionsVolume();
				S_TrepMusicOptionsVolume();
			}
		}

		if (T4P_GETENV("T4P_DEBUG_FRAMESKIP_TRACE")) {
			fprintf(stderr, "GAMEOVER_CHECK: gc=%u level=%d gameover=%d reset_flag=%d death_count=%d input=%#x MainThreadEnded=%d\n",
			        (uint32_t)GlobalCounter, gfCurrentLevel, (int32_t)tomb4.gameover, reset_flag, lara.death_count, input, (int32_t)MainThread.ended);
			fflush(stderr);
		}
		// FLEP's flipeffect 9 (log 1311): it makes the game a demo disc and asks for a reset, which ends the program here.
		if (NGFlepExitGameAsked()) {
			reset_flag = 0;
			gfLoadRoom = 255;   // no loading picture
			return 4;
		}

		// A title demo in which Lara dies goes back to the title, as the exe does - the port's own menu
		// is for a player (log 1236).
		if (tomb4.gameover && !NGDemoIsTitles()) {
			if (reset_flag) {
				reset_flag = 0;
				return 1;
			}

			// The exe's own numbers (0x448C3B): 300 frames, or a key after 60. Upstream's
			// menu waited for 90 (log 1041).
			if (lara.death_count > 300 || lara.death_count > 60 && input) {
				reset_flag = 0;
				if (NGDemoIsPlaying())   // a level's demo: its keys are not for that menu
					NGDemoStop();
				return S_Death();
			}
		} else {
			if (reset_flag || lara.death_count > 300 || lara.death_count > 60 && input) {
				if (Gameflow->DemoDisc && reset_flag) {
					reset_flag = 0;
					return 4;
				}

				reset_flag = 0;
				return 1;
			}
		}

		if (demo_mode && input == IN_ALL) {
			input = 0;
		}

		// TEMP DEBUG (mid-session NG-state-loss repro): at in-level frame N,
		// load slot S exactly the way the in-game load menu path does
		// (S_LoadGame + return status 2), no menu interaction needed.
		if (const char* dbg_reload = T4P_GETENV("T4P_DEBUG_RELOAD")) {
			static bool dbg_reloaded = false;
			int32_t dbg_reload_frame = 0, dbg_reload_slot = 0;
			if (!dbg_reloaded && sscanf(dbg_reload, "%d:%d", &dbg_reload_frame, &dbg_reload_slot) == 2 &&
			        (int32_t)GlobalCounter >= dbg_reload_frame) {
				dbg_reloaded = true;
				S_LoadGame(dbg_reload_slot);
				fprintf(stderr, "T4P_DEBUG_RELOAD: loaded slot %d at GlobalCounter=%u\n",
				        dbg_reload_slot, (uint32_t)GlobalCounter);
				fflush(stderr);
				return 2;
			}
		}

		if (!FadeScreenHeight && !ng_inventory_refused) {
			if (input & IN_SAVE && lara_item->hit_points > 0) {
				S_LoadSave(IN_SAVE, 0, 0);
			} else if (input & IN_LOAD) {
				if (S_LoadSave(IN_LOAD, 0, 0) >= 0) {
					return 2;
				}
			}

			if (input & IN_PAUSE && gfGameMode == GF_GAME_MODE_LEVEL && lara_item->hit_points > 0) {
				if (S_PauseMenu() == 8) {
					return 1;
				}
			}
		}

		if (MainThread.ended) {
			return 4;
		}

		// TRNG's numeric patch 0xEC (0x448CDD, DLL 0x100d8a90): with the harpoon
		// ready and its laser sight not forbidden, floating still under water
		// counts like standing (log 781).
		const NG_HARPOON* harpoon = NGHarpoon();
		const bool harpoon_sight = harpoon->enabled && !(harpoon->flags & NG_HRP_DISABLE_LASER_SIGHT) &&
		                           lara_item->current_anim_state == AS_TREAD && NGHarpoonInHand();

		if (input & IN_LOOK && (harpoon_sight || lara_item->current_anim_state == AS_STOP && lara_item->anim_number == LARA_ANIM_BREATH ||
		                        (lara.IsDucked && !(input & IN_DUCK) && lara_item->anim_number == LARA_ANIM_DUCKBREATHE && lara_item->goal_anim_state == AS_DUCK))) {
			if (!BinocularRange) {
				if (lara.gun_type == WEAPON_REVOLVER && lara.sixshooter_type_carried & W_LASERSIGHT && lara.gun_status == LG_READY) {
					BinocularRange = 128;
					BinocularOldCamera = camera.old_type;
					lara.Busy = 1;
					LaserSight = 1;
				} else if (lara.gun_type == WEAPON_CROSSBOW && lara.crossbow_type_carried & W_LASERSIGHT && lara.gun_status == LG_READY) {
					BinocularRange = 128;
					BinocularOldCamera = camera.old_type;
					lara.Busy = 1;
					LaserSight = 1;
				}
			}
		} else if (BinocularRange) {
			if (LaserSight) {
				BinocularRange = 0;
				LaserSight = 0;
				AlterFOV(NGAutomaticFovNormal());
				lara_item->mesh_bits = -1;
				lara.Busy = 0;
				camera.type = BinocularOldCamera;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				BinocularOn = -8;
			} else {
				input |= IN_LOOK;
			}
		}

		ClearDynamics();
		// The lamp lives for one frame like the dynamic lights: whoever has one calls
		// LaraTorch every frame. The exe only clears it where a lamp is switched off,
		// which leaves it burning in the air after a death or a cut to another camera.
		bLaraTorch = 0;
		ClearFires();
		GotLaraSpheres = 0;
		InItemControlLoop = true;
		item_num = next_item_active;

		// TRNG steps these at the END of the pass (exe 0x4491DA, EseguiInGame),
		// after the items and Lara's control; here they run before them. For
		// the one place where that order shows - a move of Lara under TRNG's
		// still collision - the note is moved with her (log 1138).
		{
			const int32_t mover_x0 = lara_item ? lara_item->pos.x_pos : 0;
			const int32_t mover_z0 = lara_item ? lara_item->pos.z_pos : 0;
			// TRNG's cage control reads the cage before it steps it (log 1157).
			NGElevatorNoteCagesBeforeMovers();
			NGUpdateAllItems();
			if (lara_item)
				NGStillCollisionNoteMoverStep(lara_item->pos.x_pos - mover_x0, lara_item->pos.z_pos - mover_z0);
		}
		NGUpdateAllStatics();
		// Right after NGUpdateAllItems(), so the elevator FSM sees the cage
		// after this frame's step (its crush test) and, beside the height
		// noted before it, tests arrival as TRNG does (log 1164). Unconditional,
		// not gated on the active-items list - frame items/doors/the keypad
		// item have no guarantee of being on it.
		NGUpdateAllElevators();
		// After ClearDynamics() above - dynamic lights only live for one frame.
		NGUpdateAddEffects();
	// These sit OUTSIDE the frame loop, so the `continue` that freezes the game
	// behind a flipeffect-148/149 message does not reach them - without this
	// guard a spinning object would keep turning and timed effects keep counting
	// down while the game is supposed to be held still.
	if (!NGIsWaitEscapeFreezingGame()) {
		NGUpdateStaticRotations();
		NGUpdateItemRotations();
		NGUpdateTemporaryFreeHands();   // flipeffect 212's countdown
		NGUpdateStaticColors();
		NGUpdateFogPulse();
	}

		while (item_num != -1) {
			item = &items[item_num];
			nex = item->next_active;

			if (T4ObjectControlRoutine(item->object_number, item_num)) {
				if (item->after_death < 128 || !get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies) { // T4Plus: Unsure if we should keep processing dead enemies.
					if (objects[item->object_number].control) {
						const int16_t ng_watch_la = lara_item->anim_number;
						if (NGIsCutsceneActor(item_num))   // action 86 (log 1238)
							ControlAnimatingSlots(item_num);
						else
							objects[item->object_number].control(item_num);
						if (lara_item->anim_number != ng_watch_la && lara.vehicle != NO_ITEM) {
							char where[96];
							snprintf(where, sizeof(where), "item %d control (obj %d) changed Lara's anim from %d", item_num, (int32_t)item->object_number, (int32_t)ng_watch_la);
							NGLaraAnimWatchCheckpoint(where);
						}
					}
				} else {
					KillItem(item_num);
				}
			}
			item_num = nex;
		}

		InItemControlLoop = false;
		KillMoveItems();
		InItemControlLoop = true;
		fx_num = next_fx_active;

		while (fx_num != -1) {
			fx = &effects[fx_num];
			nex = fx->next_active;

			if (T4P_GETENV("T4P_DEBUG_FX")) {
				static int32_t fx_log = 0;
				if (fx_log < 80) {
					fx_log++;
					fprintf(stderr, "FX: num=%d obj=%d pos=(%d,%d,%d) speed=%d yrot=%d frame=%d\n",
					        fx_num, fx->object_number, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos,
					        fx->speed, fx->pos.y_rot, fx->frame_number);
					fflush(stderr);
				}
			}

			if (objects[fx->object_number].control) {
				objects[fx->object_number].control(fx_num);
			}

			fx_num = nex;
		}

		InItemControlLoop = false;
		KillMoveEffects();

		if (KillEverythingFlag) {
			KillEverything();
		}

		if (SmokeCountL) {
			SmokeCountL--;
		}

		if (SmokeCountR) {
			SmokeCountR--;
		}

		if (SplashCount) {
			SplashCount--;
		}

		if (WeaponDelay) {
			WeaponDelay--;
		}

		if (lara.blindTimer) {
			lara.blindTimer--;
		}

		if (lara.has_fired && !(wibble & 0x7F)) {
			AlertNearbyGuards(lara_item);
			lara.has_fired = 0;
		}

		XSoff1 += 150;
		YSoff1 += 230;
		ZSoff1 += 660;
		XSoff2 += 270;
		YSoff2 += 440;
		ZSoff2 += 160;

		if (lara.poisoned && !GLOBAL_playing_cutseq) {
			if (lara.poisoned > 4096) {
				lara.poisoned = 4096;
			} else if (lara.dpoisoned) {
				lara.dpoisoned++;
			}

			if (lara.poisoned >= 256 && !(wibble & 0xFF)) {
				lara_item->hit_points -= lara.poisoned >> 8;
				PoisonFlag = 16;
			}
		}

		InItemControlLoop = true;

		if (!GLOBAL_playing_cutseq && gfGameMode == GF_GAME_MODE_LEVEL) {
			if (T4P_GETENV("T4P_DEBUG_INPUT_STATE")) {
				fprintf(stderr, "INPUTSTATE: gc=%u prelara input=%#x busy=%d moving=%d locpad=%d\n",
				        (uint32_t)GlobalCounter, (uint32_t)input,
				        (int32_t)lara.Busy, (int32_t)lara.IsMoving, (int32_t)lara.locationPad);
				fflush(stderr);
			}
			// T4P_DEBUG_USE_INV_ITEM="<object slot>:<GlobalCounter frame>" - "use"
			// an inventory object from a script, exactly as choosing it in the
			// ring does (the ring writes GLOBAL_inventoryitemchosen and
			// UseInventoryItems consumes it on Lara's next frame). Written for
			// the Coyote Creek 2 scales: the waterskin pour cannot be reached by
			// T4P_DEBUG_INPUT reliably, and this is one line instead of a ring drive.
			if (const char* use_dbg = T4P_GETENV("T4P_DEBUG_USE_INV_ITEM")) {
				int32_t use_slot = -1, use_frame = -1;
				// Several, with a semicolon between them (log 1318).
				while (sscanf(use_dbg, "%d:%d", &use_slot, &use_frame) == 2 && (uint32_t)use_frame != (uint32_t)GlobalCounter && strchr(use_dbg, ';'))
					use_dbg = strchr(use_dbg, ';') + 1;
				if (sscanf(use_dbg, "%d:%d", &use_slot, &use_frame) == 2 && (uint32_t)use_frame == (uint32_t)GlobalCounter) {
					fprintf(stderr, "USEINV: gc=%u choosing slot %d (lara anim=%d gun_status=%d small_skin=%d big_skin=%d)\n",
					        (uint32_t)GlobalCounter, use_slot, (int32_t)lara_item->anim_number, (int32_t)lara.gun_status,
					        (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin);
					fflush(stderr);
					GLOBAL_inventoryitemchosen = use_slot;
				}
			}
			{
				const int16_t ng_watch_la = lara_item->anim_number;
				// Plugin_TokyoSU's CB_LARA_CONTROL / CBT_FIRST callback, Cleopatra's
				// build only (log 874): keeps the Lizard's gas poison from growing.
				NGTokyoSUBeforeLaraControl();
				LaraControl(0);
				// Plugin_TokyoSU's CB_LARA_CONTROL / CBT_AFTER callback (the
				// rocket's flinch); idle unless a TokyoSU projectile armed it.
				NGTokyoSUAfterLaraControl();
				// Plugin_Camera's CB_LARA_CONTROL / CBT_AFTER callback (log 1112): while
				// its camera is on, no fixed, look or combat camera.
				NGPluginCameraAfterLaraControl();
				if (lara_item->anim_number != ng_watch_la && lara.vehicle != NO_ITEM) {
					char where[96];
					snprintf(where, sizeof(where), "LaraControl changed Lara's anim from %d", (int32_t)ng_watch_la);
					NGLaraAnimWatchCheckpoint(where);
				}
			}
		} else if (gfGameMode == GF_GAME_MODE_TITLE && global_info->show_lara_in_title) {
			// TRLE: Activate Lara if we have 'show_lara_in_title' flag set.
			AnimateLara(lara_item);
		}

		InItemControlLoop = false;

		while (SmashedMeshCount) {
			SmashedMeshCount--;
			mesh = SmashedMesh[SmashedMeshCount];
			floor = GetFloor(mesh->x, mesh->y, mesh->z, &SmashedMeshRoom[SmashedMeshCount]);
			GetHeight(floor, mesh->x, mesh->y, mesh->z);
			TestTriggers(trigger_index, true, 0);
			floor->stopper = 0;
			SmashedMesh[SmashedMeshCount] = 0;
		}

		if (NGIsUsingNGNewTriggers()) {
			const int16_t ng_watch_la = lara_item->anim_number;
			NGExecuteFlipEffects();
			if (lara_item->anim_number != ng_watch_la && lara.vehicle != NO_ITEM) {
				char where[96];
				snprintf(where, sizeof(where), "NGExecuteFlipEffects changed Lara's anim from %d", (int32_t)ng_watch_la);
				NGLaraAnimWatchCheckpoint(where);
			}
			const int16_t ng_watch_lb = lara_item->anim_number;
			NGProcessScannedActions();
			if (lara_item->anim_number != ng_watch_lb && lara.vehicle != NO_ITEM) {
				char where[96];
				snprintf(where, sizeof(where), "NGProcessScannedActions changed Lara's anim from %d", (int32_t)ng_watch_lb);
				NGLaraAnimWatchCheckpoint(where);
			}
		}

		KillMoveItems();

		if (GLOBAL_inventoryitemchosen != NO_ITEM) {
			// T4P_DEBUG_TG_BRIEF: the end-of-frame "nothing consumed the chosen
			// item" refusal - which slot, and the frame.
			if (T4P_GETENV("T4P_DEBUG_TG_BRIEF")) {
				fprintf(stderr, "SAYNO: gc=%u chosen item slot %d was not consumed this frame\n",
				        (uint32_t)GlobalCounter, GLOBAL_inventoryitemchosen);
				fflush(stderr);
			}
			SayNo();
			GLOBAL_inventoryitemchosen = NO_ITEM;
		}

		if (!GLOBAL_playing_cutseq) {
			ControlLaraHair(nullptr);
		}

		if (GLOBAL_playing_cutseq) {
			camera.type = CINEMATIC_CAMERA;
			CalculateCamera();
		} else if (bUseSpotCam) {
			CalculateSpotCams();
			// Not once the fly-by is over: the level's own Escape key
			// (CUST_ESCAPE_FLY_CAMERA, log 1213) has just ended it, and the
			// skipper would run sixty frames of the game behind it.
			if (bUseSpotCam && tomb4.cutseq_skipper && IsKeyPressed(T4P_KEY_ESCAPE) && gfCurrentLevel) {
				if (!spotcam_skip_flag) {
					spotcam_skip_flag = true;
					nframes *= 60;
					framecount *= 60;
				}
			}
		} else if (!bVoncroyCutScene) {
			CalculateCamera();
		}

		// TRLE
		LaraBreath(lara_item);

		CamRot.y = (mGetAngle(camera.pos.z, camera.pos.x, camera.target.z, camera.target.x) >> 4) & 0xFFF;
		wibble = (wibble + 4) & 0xFC;
		TriggerLaraDrips();
		UpdateSparks();
		UpdateFireSparks();
		UpdateSmokeSparks();
		UpdateBubbles();
		UpdateSplashes();
		UpdateDebris();
		UpdateBlood();
		UpdateDrips();
		UpdateGunShells();
		// TRNG's patches at 0x403850 / 0x40E2F0: both swarm updates return at
		// once while its freeze byte is set (flipeffect 347, StandBy - log 909).
		if (!NGFreezeAllActive() && !NGStandbyFreezesEnemies()) {
			UpdateScarabs();
			UpdateLocusts();
		}
		UpdateShockwaves();
		UpdateLightning();
		// Plugin_ParticleSystem patches this call (0x4491D1): UpdateLightning,
		// then its own ControlParticles (log 790).
		NGParticleSystemControl();
		AnimateWaterfalls();
		UpdatePulseColour();
		SoundEffects();
		// TRNG's stub on this call (DLL 0x100c4316) runs SoundEffects and then
		// its end-of-pass routine, whose static contact handler applies the
		// contact OCBs of the static Lara touched last (log 971).
		NGStaticContactFrameEnd();

		// TREP's LOAD_GAME / SHOW_INVENTORY chose a save inside a flipeffect: load it
		// as ControlPhase's own load does (log 889).
		// Its SHOW_STATS (or a CALL of the pause menu) ended with "Exit to Title":
		// as the pause menu's own (log 1322).
		if (const int32_t end = furr_take_pending_end())
			return end;
		health_bar_timer--;

		if (gfGameMode == GF_GAME_MODE_LEVEL) {
			GameTimer++;

			if (savegame.Level.Timer) {
				if (!GLOBAL_playing_cutseq)
					savegame.Level.Timer++;
			}

			// TEMP DEBUG (ABC L2 missing "01:00" repro): report the classic
			// screen-timer state - the GF_TIMER display gate and whether
			// Level.Timer has been seeded nonzero - once per ~half-second while
			// either is active, plus a one-shot line the first frame the level
			// runs so "GF_TIMER never set" is distinguishable from "never seeded".
			if (T4P_GETENV("T4P_DEBUG_SCREEN_TIMER_TRACE")) {
				static int32_t last_level = -1;
				if (gfCurrentLevel != last_level) {
					last_level = gfCurrentLevel;
					fprintf(stderr, "SCREENTIMER: level %d entered, gfLevelFlags=%#x GF_TIMER=%s Level.Timer=%d\n",
					        gfCurrentLevel, (uint32_t)gfLevelFlags,
					        (gfLevelFlags & GF_TIMER) ? "SET" : "clear", savegame.Level.Timer);
				}
				if ((gfLevelFlags & GF_TIMER) || savegame.Level.Timer) {
					if ((GameTimer % 15) == 0)
						fprintf(stderr, "SCREENTIMER: gc=%u GF_TIMER=%s Level.Timer=%d cutseq=%d\n",
						        (uint32_t)GlobalCounter, (gfLevelFlags & GF_TIMER) ? "SET" : "clear",
						        savegame.Level.Timer, (int32_t)GLOBAL_playing_cutseq);
				}
			}
		}

		UpdateFadeClip();

		T4PDebugShatterWatch("frame-end");

		// Plugin_AutomaticFov CB_CYCLE_END - TRBiohazard's build holds the FOV
		// at its own aspect value for the whole of gameplay, Another Bloody
		// Christmas's carries out a pending flipeffect 1 / 2 (log 1119). A no-op
		// unless the game ships or declares the plugin. See trng_automaticfov.h.
		NGAutomaticFovCycleEnd();

		// Plugin_AkyVMix02 CB_CYCLE_END - flipeffect 598's flare-arm release.
		NGAkyVMix02CycleEnd();

		// Plugin_Kitten CB_CYCLE_END - Lara's pitch a degree toward 0 above water (log 1130).
		NGKittenCycleEnd();

		furr_debug_test_frame();   // T4P_DEBUG_FURR_TEST (log 889)
		NGPreFrameFinish();
		NGFrameFinish(); // NGLE
		if (NGDemoTakeExit())   // a demo leaves the title or the level (log 1236)
			return 3;
		if (NGFmvIsDue())       // a video: what is left of this call's frames is dropped (log 1268)
			return 0;
	}

	return 0;
}

void FlipMap(int32_t FlipNumber) {
	ROOM_INFO* r;
	ROOM_INFO* flipped;
	CREATURE_INFO* cinfo;
	ROOM_INFO temp;

	for (int32_t i = 0; i < number_rooms; i++) {
		r = &room[i];

		if (r->flipped_room >= 0 && r->FlipNumber == FlipNumber) {
			// FLEP's "Fix flipmap lighting" (0x44BD1A): the items of a flipped
			// room forget their light list, so they take the new room's
			// lights. The exe leaves it; upstream did it for every game (739).
			if (NGFlepExePatches()->flipmap_light_reset) {
				for (int32_t j = r->item_number; j != NO_ITEM; j = items[j].next_item) {
					items[j].il.room_number = 0xff;
				}
			}

			RemoveRoomFlipItems(r);
			flipped = &room[r->flipped_room];
			memcpy(&temp, r, sizeof(temp));
			memcpy(r, flipped, sizeof(ROOM_INFO));
			memcpy(flipped, &temp, sizeof(ROOM_INFO));
			r->flipped_room = flipped->flipped_room;
			flipped->flipped_room = -1;
			r->item_number = flipped->item_number;
			r->fx_number = flipped->fx_number;
			AddRoomFlipItems(r);
		}
	}

	flip_stats[FlipNumber] = !flip_stats[FlipNumber];
	flip_status = flip_stats[FlipNumber];

	for (int16_t slot = 0; slot < MAXIMUM_BADDIES; slot++) {
		cinfo = &baddie_slots[slot];
		cinfo->LOT.target_box = NO_BOX;
	}
}

// The inactive half of a flip pair lives in the slot its partner's `flipped_room`
// names: FlipMap swaps the two ROOM_INFOs and then keeps `flipped_room` on the
// base slot and -1 on the other, in BOTH flip states. So "is this slot named by
// anyone's flipped_room" is the test, and it needs no knowledge of flip_stats.
//
// Such a room still carries the level's authored geometry and portals, so a scan
// "which room contains this point" matches it as readily as its live twin - and
// nothing is ever IN it: items stay linked to the base slot across a flip. Three
// searches each carried this loop inline or lacked it (2026-11-13, log 708).
bool IsRoomFlippedOut(int32_t room_number) {
	for (int32_t other = 0; other < number_rooms; other++) {
		if (room[other].flipped_room == room_number) {
			return true;
		}
	}
	return false;
}

void RemoveRoomFlipItems(ROOM_INFO* r) {
	ITEM_INFO* item;

	for (int16_t item_num = r->item_number; item_num != NO_ITEM; item_num = item->next_item) {
		item = &items[item_num];

		// TRNG (patch 0x73 at 0x44BD0A, AnalisiOggettoRimosso, 1.3.0.7 0x100d5ea8): a climbable
		// pushable in a room that flips out takes its floor raise back; its collision puts it up
		// again when the room returns. Ours also reaches into the room above (log 1060).
		if (ng_script_is_trng && item->object_number >= PUSHABLE_OBJECT1 && item->object_number <= PUSHABLE_OBJECT5) {
			const int32_t height = GetMoveableBlockHeight(item_num);

			if (height > 0 && NGClimbablePushableFloorIsRaised(item_num))
				NGClimbablePushableUnraise(item_num, height);
		}

		if (item->flags & IFL_INVISIBLE && objects[item->object_number].intelligent) {
			if (item->hit_points <= 0 && item->hit_points != INFINITE_HEALTH) {
				KillItem(item_num);
			}
		}
	}
}

void AddRoomFlipItems(ROOM_INFO* r) {
	ITEM_INFO* item;

	for (int16_t item_num = r->item_number; item_num != NO_ITEM; item_num = item->next_item) {
		item = &items[item_num];

		if (items[item_num].object_number == RAISING_BLOCK1 && item->item_flags[1]) {
			AlterFloorHeight(item, -BLOCK_SIZE);
		}

		if (item->object_number == RAISING_BLOCK2 && item->item_flags[1]) {
			AlterFloorHeight(item, -(BLOCK_SIZE * 2));
		}
	}
}

// TRNG 0x101D7E75. Set only while an OCB-0x40 rolling ball is firing normal
// triggers on its own sector (ControlRollingBall). See control.h.
bool ng_rollingball_firing_triggers = false;

void TestTriggers(int16_t* data, bool heavy, int32_t heavy_flags) {
	ITEM_INFO* item;
	ITEM_INFO* camera_item;
	int32_t switch_off, flip, flip_available, neweffect, key, quad;
	int16_t camera_flags, camera_timer, type, trigger, value, flags, state;
	// 16 bits, as in the TRNG-patched exe: TRNG reads the trigger timer as a
	// WORD (0x44A594, "patch per estrarre dimensione word per timer") so a
	// TIMERFIELD's signed 10-bit value (-512..511 s) survives. An int8 turned
	// TR Requiem's -315 s Grail countdown into -59 s (log 663).
	int16_t timer;

	switch_off = 0;
	flip = -1;
	flip_available = 0;
	neweffect = -1;
	key = 0;

	// TRNG replaces this whole reset with a marker-guarded copy (its hook at
	// Tomb_NextGeneration.dll 0x100817EE: `cmp byte [0x101D7E75], 0 / jne ret`
	// in front of the stock `and word [0x80DF04], 0xFE3F` + `mov word
	// [0x80DECE], 0`). The reset exists to recompute LARA's floor flags from
	// the sector SHE stands on, and every stock caller of the non-heavy form is
	// Lara; a rolling ball polling its own sector is not, so it must not clear
	// her monkey/climb/beetle state. Without this guard an OCB-0x41 poller ball
	// - parked in a sealed room to re-evaluate a condition every frame - wipes
	// those flags every frame, and since the item loop runs BEFORE LaraControl
	// she never reads a set one. In TRBiohazard "The Mines" that disabled every
	// ladder in the level (balls 31/33): Lara hung on the shaft ladder with
	// climb_status pinned to 0 and could neither climb down nor mount it.
	if (!heavy && !ng_rollingball_firing_triggers) {
		lara.CanMonkeySwing = 0;
		lara.Unused2 = 0;
		lara.OnBeetleFloor = 0;
		// AkyVMix01 flipeffect 529 makes every wall climbable. climb_status is
		// recomputed from the CLIMB_TYPE floordata entry below, so forcing it
		// here is the whole feature.
		lara.climb_status = NGAkyVMix01AreAllWallsClimbable() ? 1 : 0;
	}

	if (!data) {
		return;
	}

	// NGLE
	NGStoreLastFloorAddress(data);

	if ((*data & 0x1F) == LAVA_TYPE) {
		// Marker-guarded in TRNG too (0x100D9878 jumps past the burn to
		// 0x44A268) - a ball rolling over a death square must not burn Lara.
		if (!heavy && !ng_rollingball_firing_triggers &&
		        (lara_item->pos.y_pos == lara_item->floor || lara.water_status != LW_ABOVE_WATER)) {
			LavaBurn(lara_item);
		}

		if (*data & 0x8000) {
			return;
		}

		data++;
	}

	if ((*data & 0x1F) == CLIMB_TYPE) {
		// Marker-guarded in TRNG (0x100D5A2F skips straight past the quadrant
		// test): the ball must not SET climb_status either, only leave whatever
		// Lara's own call computed.
		if (!heavy && !ng_rollingball_firing_triggers) {
			quad = uint16_t(lara_item->pos.y_rot + (BLOCK_SIZE * 8)) >> W2V_SHIFT;

			if ((1 << (quad + 8)) & *data) {
				lara.climb_status = 1;
			}
		}

		if (*data & 0x8000) {
			return;
		}

		data++;
	}

	if ((*data & 0x1F) == MONKEY_TYPE) {
		if (!heavy) {
			lara.CanMonkeySwing = 1;
		}

		if (*data & 0x8000) {
			return;
		}

		data++;
	}

	if ((*data & 0x1F) == TRIGTRIGGER_TYPE) {
		if (!(*data & 0x20) || *data & 0x8000) {
			return;
		}

		data++;
	}

	if ((*data & 0x1F) == MINER_TYPE) {
		if (!heavy) {
			lara.OnBeetleFloor = 1;
		}

		if (*data & 0x8000) {
			return;
		}

		data++;
	}

	// NGLE
	NGStoreFloorTriggerNow(data);
	NGStoreIsHeavyTesting(heavy);
	NGStoreItemIndexEnabledTrigger(NGGetLastMovedItemIndex());

	// Which item satisfied a HEAVY trigger - the generic TRIGACT trace only
	// reports heavy=1, never WHICH item's movement caused the test. The engine
	// already tracks it for NGLE's own bookkeeping, so this is just a window
	// onto NGGetLastMovedItemIndex(). Kept: it is what identified a rolling
	// ball (not Lara) as the actuator behind Kitten4's door-trap encounter,
	// and levels using a ball as a remote trigger button are not rare.
	if (heavy && T4P_GETENV("T4P_DEBUG_HEAVY_ITEM")) {
		fprintf(stderr, "HEAVY_ITEM: gc=%u item=%d\n", (uint32_t)GlobalCounter, (int32_t)NGGetLastMovedItemIndex());
		fflush(stderr);
	}

	type = (*data++ >> 8) & 0x3F;
	flags = *data++;
	timer = (int8_t)(flags & 0xff);   // the classic field: a signed BYTE, as before

	// A TriggerGroup's camera is left alone, as a heavy one is (log 923): see
	// NGTriggerGroupCameraHolds.
	if (camera.type != HEAVY_CAMERA && !NGTriggerGroupCameraHolds()) {
		RefreshCamera(type, data);
	}

	if (heavy) {
		switch (type) {
			case HEAVY:
			case HEAVYANTITRIGGER:
				break;

			case HEAVYSWITCH:
				if (!heavy_flags)
					return;

				if (heavy_flags >= 0) {
					if ((flags & IFL_CODEBITS) != heavy_flags) {
						return;
					}
				} else {
					flags |= IFL_CODEBITS;
					flags += (int16_t)heavy_flags;
				}

				break;

			default:
				// The real tomb4.exe accepts EVERY trigger type in a heavy
				// test made by a torch IGNITION: its TestTriggers (0x44A1F0)
				// falls through to `cmp word [0x80DEC2], 4` instead of
				// rejecting unknown types outright - a context global the
				// torch module (GetFlameTorch 0x41F940 and the ignition path
				// near 0x41F84D) holds at 4 for its trigger test. That is how
				// lighting an emitter fires the plain TRIGGER and DUMMY
				// floordata on the emitter's own sector (the classic
				// torch-lights-a-sconce-opens-a-door mechanism); the check is
				// in the UNPATCHED image, so the decompilation simply lost
				// it. Movement At The Monastery's hanging-bowl cutscene
				// depends on it. Gated on the IGNITION TEST specifically -
				// gating on "Lara holds the torch" was tried first and let
				// load-time heavy re-tests fire teleport triggers wholesale.
				if (!FireTriggerTest) {
					return;
				}
				break;
		}
	} else {
		switch (type) {
			case PAD:
			case ANTIPAD:
				if (lara_item->pos.y_pos != lara_item->floor) {
					return;
				}

				break;

			case SWITCH:
				value = *data++ & 0x3FF;

				if (flags & IFL_INVISIBLE) {
					items[value].item_flags[0] = 1;
				}

				if (!SwitchTrigger(value, timer)) {
					return;
				}

				switch_off = items[value].current_anim_state == 1;
				break;

			case KEY:
				value = *data++ & 0x3FF;
				key = KeyTrigger(value);

				if (key != -1) {
					break;
				}

				return;

			case PICKUP:
				value = *data++ & 0x3FF;

				if (PickupTrigger(value)) {
					break;
				}

				return;

			case HEAVY:
			case DUMMY:
			case HEAVYSWITCH:
			case HEAVYANTITRIGGER:
				return;

			case COMBAT:
				if (lara.gun_status == LG_READY) {
					break;
				}

				return;

			case MONKEY:
				if (NGIsUsingNGNewTriggers()) {
					//value = *data++ & 0x3FF;
					NGStoreSaveTriggerButtons(flags);
					int32_t result = NGRunConditionTrigger((uint16_t *)data-1);
					flags = NGGetSaveTriggerButtons();

					if (!result) {
						return;
					}

					// NGLE shapes the condition word like an action-list entry
					// (type 13 in bits 10-13), and when the trigger has NO
					// actions it sets the **end-of-list bit** on that word. Read
					// it BEFORE consuming, and stop if it is set: otherwise we
					// consume the condition word, enter the action loop anyway,
					// and read the NEXT SECTOR's floordata header as an action.
					//
					// That is not theoretical. Movement At The Monastery has five
					// such sectors — room 78, (90..94, 46) — and the word we
					// over-read each time is the following sector's trigger
					// header `0x8c04`, which as an action entry decodes as
					// `TO_FLIPMAP value=4` with the end bit. Five sectors, each
					// carrying mask 0x1f, therefore handed `flipmap[4]` all five
					// code bits and switched flipmap 4 ON — a flip nothing in the
					// level ever legitimately sets, and the one that decides
					// whether that level's endgame choreography arms at all
					// (engineering log entries 250-254).
					uint16_t ng_condition_word = *(uint16_t *)data;

					data++;

					// I don't know if this is the correct way of handling this, but it seems to fix some
					// bugs in some pre 1.3 levels at least.
					timer = 0;

					if (ng_condition_word & 0x8000) {
						return;
					}
				} else {
					state = lara_item->current_anim_state;

					if (state >= AS_HANG2 && (state <= AS_MONKEY180 || state == AS_HANGTURNL || state == AS_HANGTURNR)) {
						break;
					}

					return;
				}
		}
	}

	NGClearFloorTriggerTimer();
	if (NGIsUsingNGTimerfields()) {
		timer = (int16_t)NGCalculateTriggerTimer(data, timer);
	}

	camera_item = 0;

	do {
		trigger = *data++;
		value = trigger & 0x3FF;

		// TEMP DEBUG (sleigh/teleporter repro)
		if (T4P_GETENV("T4P_DEBUG_TRIGGER_ACTIONS")) {
			fprintf(stderr, "TRIGACT: gc=%u type=%d obj=%d value=%d end=%d heavy=%d\n",
			        (uint32_t)GlobalCounter, type, (int32_t)((trigger & 0x3FFF) >> 10), value,
			        (trigger & 0x8000) != 0, (int32_t)heavy);
			fflush(stderr);
		}

		switch ((trigger & 0x3FFF) >> 10) {
			case TO_OBJECT:
				item = &items[value];

				// TEMP DEBUG (pot-shatter repro): trace every TO_OBJECT entry
				// processed during a heavy (shatter) test, in case the pots use
				// classic item-activation rather than a TO_ACTION trigger.
				if (heavy && T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
					fprintf(stderr, "TO_OBJECT(heavy): value=%d object_number=%d status=%d active=%d flags=%#x\n",
					        value, item->object_number, item->status, item->active, item->flags);
					fflush(stderr);
				}

				if (key >= 2 || ((type == ANTIPAD || type == ANTITRIGGER || type == HEAVYANTITRIGGER) && item->flags & IFL_ANTITRIGGER_ONESHOT) ||
					(type == SWITCH && item->flags & IFL_SWITCH_ONESHOT) ||
					(type != SWITCH && type != ANTIPAD && type != ANTITRIGGER && type != HEAVYANTITRIGGER && item->flags & IFL_INVISIBLE) ||
					((type != ANTIPAD && type != ANTITRIGGER && type != HEAVYANTITRIGGER) && (item->object_number == DART_EMITTER && item->active))) {
					break;
				}

				item->timer = timer;

				if (timer != 1) {
					item->timer *= 30;
				}

				if (type == SWITCH || type == HEAVYSWITCH) {
					if (heavy_flags >= 0) {
						item->flags ^= flags & IFL_CODEBITS;

						if (flags & IFL_INVISIBLE) {
							item->flags |= IFL_SWITCH_ONESHOT;
						}
					} else if (((item->flags ^ flags) & IFL_CODEBITS) == IFL_CODEBITS) {
						item->flags ^= (flags & IFL_CODEBITS);

						if (flags & IFL_INVISIBLE) {
							item->flags |= IFL_SWITCH_ONESHOT;
						}
					}
				} else if (type == ANTIPAD || type == ANTITRIGGER || type == HEAVYANTITRIGGER) {
					if (item->object_number == EARTHQUAKE) {
						item->item_flags[0] = 0;
						item->item_flags[1] = 100;
					}

					item->flags &= ~(IFL_CODEBITS | IFL_REVERSE);

					if (flags & IFL_INVISIBLE) {
						item->flags |= IFL_ANTITRIGGER_ONESHOT;
					}
				} else if (flags & IFL_CODEBITS) {
					item->flags |= flags & IFL_CODEBITS;
				}

				if ((item->flags & IFL_CODEBITS) != IFL_CODEBITS) {
					break;
				}

				item->flags |= IFL_TRIGGERED;

				if (flags & IFL_INVISIBLE) {
					item->flags |= IFL_INVISIBLE;
				}

				if (!item->active) {
					if (objects[item->object_number].intelligent) {
						if (item->status == ITEM_INACTIVE) {
							item->touch_bits = 0;
							item->status = ITEM_ACTIVE;
							AddActiveItem(value);
							EnableBaddieAI(value, 1);
						} else if (item->status == ITEM_INVISIBLE) {
							item->touch_bits = 0;

							if (EnableBaddieAI(value, 0)) {
								item->status = ITEM_ACTIVE;
							} else {
								item->status = ITEM_INVISIBLE;
							}

							AddActiveItem(value);
						}
					} else if (NGIsBridgeSlot(item->object_number) &&
					           get_game_mod_global_info()->trng_new_triggers) {
						// TRNG numeric patch 0x127, installed at 0x44A740 - "se
						// l'oggetto che sta per essere attivato e' un bridge non
						// fare nulla" (Patch_127 in NumericalTrngPatchesCode.txt;
						// the same instructions are in every installed
						// Tomb_NextGeneration.dll). For slots 336..338 and 495..497
						// it jumps past the whole activation: no touch_bits reset,
						// no AddActiveItem, no ITEM_ACTIVE. The code bits and the
						// trigger flag set above are kept. A bridge is therefore
						// never activated by an object trigger, and one placed
						// invisible - the pure collision helper NGLE levels put on
						// furniture - stays unseen.
						//
						// Until log 708 this was a rule of our own, inferred from
						// one level (Delca's Louvre Galleries, whose benches drew
						// their placeholder plank): "FLAT..TILT2, if invisible
						// before, stay invisible; otherwise ITEM_ACTIVE". It missed
						// TILT3, TILT4 and BRIDGE_CUSTOM, and it activated a
						// visible bridge.
					} else {
						item->touch_bits = 0;
						AddActiveItem(value);
						item->status = ITEM_ACTIVE;
					}
				}

				break;

			case TO_CAMERA:
				trigger = *data++;
				camera_flags = trigger;
				camera_timer = trigger & 0xFF;

				if (key == 1 || camera.fixed[value].flags & IFL_INVISIBLE)
					break;

				camera.number = value;
				if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
					fprintf(stderr, "CAMSET: gc=%u TestTriggers TO_CAMERA -> number=%d (trigger_type=%d heavy=%d timer_byte=%d)\n",
					        (uint32_t)GlobalCounter, (int32_t)value, (int32_t)type, (int32_t)heavy, (int32_t)camera_timer);
					fflush(stderr);
				}

				if ((camera.type == LOOK_CAMERA || camera.type == COMBAT_CAMERA) && !(camera.fixed[camera.number].flags & 1) ||
					type == COMBAT || type == SWITCH && timer && switch_off) {
					break;
				}

				if (camera.number != camera.last || type == SWITCH) {
					camera.timer = camera_timer * NG_TICKS_PER_SECOND;

					if (camera_flags & IFL_INVISIBLE) {
						camera.fixed[camera.number].flags |= IFL_INVISIBLE;
					}

					camera.speed = ((camera_flags & IFL_CODEBITS) >> 6) + 1;

					if (heavy) {
						camera.type = HEAVY_CAMERA;
					} else {
						camera.type = FIXED_CAMERA;
					}
				}

				break;

			case TO_SINK:
				lara.current_active = value + 1;
				break;

			case TO_FLIPMAP:
				flip_available = 1;
				if (value < MAX_FLIPMAPS) {
					if (flipmap[value] & IFL_INVISIBLE)
						break;

					if (type == SWITCH) {
						flipmap[value] ^= flags & IFL_CODEBITS;
					} else if (flags & IFL_CODEBITS) {
						flipmap[value] |= flags & IFL_CODEBITS;
					}

					if ((flipmap[value] & IFL_CODEBITS) == IFL_CODEBITS) {
						if (flags & IFL_INVISIBLE) {
							flipmap[value] |= IFL_INVISIBLE;
						}

						if (!flip_stats[value]) {
							flip = value;
						}
					} else if (flip_stats[value]) {
						flip = value;
					}

					// Log the code-bit accumulation too, not just the flip. A
					// FLIPMAP combination spread over several sectors only acts
					// once every bit is in, so "which bits have I collected" is
					// the state that decides whether a later FLIPOFF can work.
					if (T4P_GETENV("T4P_DEBUG_FLIPMAP")) {
						fprintf(stderr, "FLIPMAP: gc=%u flip %d FLIPMAP entry  codebits now %#06x (need %#06x) state=%s   lara room=%d sector=(%d,%d)\n",
						        (uint32_t)GlobalCounter, value,
						        (uint32_t)(flipmap[value] & IFL_CODEBITS), (uint32_t)IFL_CODEBITS,
						        flip_stats[value] ? "ON" : "off",
						        lara_item ? (int32_t)lara_item->room_number : -1,
						        lara_item ? lara_item->pos.x_pos >> 10 : 0,
						        lara_item ? lara_item->pos.z_pos >> 10 : 0);
						fflush(stderr);
					}
				} else {
					Log(2, "Invalid value for flipmap!");
				}
				break;

			case TO_FLIPON:
				flip_available = 1;

				if (value < MAX_FLIPMAPS) {
					if ((flipmap[value] & IFL_CODEBITS) == IFL_CODEBITS && !flip_stats[value]) {
						flip = value;
					}
				} else {
					Log(2, "Invalid value for flipmap!");
				}

				break;

			case TO_FLIPOFF:
				flip_available = 1;

				if (value < MAX_FLIPMAPS) {
					if ((flipmap[value] & IFL_CODEBITS) == IFL_CODEBITS && flip_stats[value]) {
						flip = value;
					} else if (T4P_GETENV("T4P_DEBUG_FLIPMAP")) {
						// A FLIPOFF that DECLINES is silent otherwise, and that
						// silence is itself the bug shape: TO_FLIPOFF is a no-op
						// unless all five code bits of flipmap[value] are set, so
						// a level whose code-bit combination was never completed
						// can never switch a flipmap back off, and the state
						// sticks for the rest of the level.
						fprintf(stderr, "FLIPMAP: gc=%u flip %d FLIPOFF DECLINED  codebits=%#06x (need %#06x) state=%s   lara room=%d sector=(%d,%d)\n",
						        (uint32_t)GlobalCounter, value,
						        (uint32_t)(flipmap[value] & IFL_CODEBITS), (uint32_t)IFL_CODEBITS,
						        flip_stats[value] ? "ON" : "off",
						        lara_item ? (int32_t)lara_item->room_number : -1,
						        lara_item ? lara_item->pos.x_pos >> 10 : 0,
						        lara_item ? lara_item->pos.z_pos >> 10 : 0);
						fflush(stderr);
					}
				} else {
					Log(2, "Invalid value for flipmap!");
				}

				break;

			case TO_TARGET:
				camera_item = &items[value];
				break;

			case TO_FINISH:
				// TEMP DEBUG (teleporter repro)
				fprintf(stderr, "TO_FINISH: level=%d timer=%d trigger_type=%d heavy=%d\n",
				        value, timer, type, (int32_t)heavy);
				fflush(stderr);
				gfLevelComplete = (int8_t)value;
				gfRequiredStartPos = timer & 0xff;
				break;

			case TO_CD:
				TriggerCDTrack(value, flags, type);
				break;

			case TO_FLIPEFFECT:
				TriggerTimer = timer;
				neweffect = value;

				if (NGIsUsingNGNewTriggers()) {
					uint32_t current_trigger_floordata_offset = (uint32_t)((data - floor_data) * sizeof(uint16_t)) - sizeof(uint16_t);

					trigger = *data++;
					NGCaptureFlipEffect(value, (trigger & 0x7fff), current_trigger_floordata_offset);
				} else if (NGFlepExePatches()->trep_flipeffect_two_words) {
					// T4Larson's exes (log 1299): their levels are built with NGLE, which puts a second word behind a
					// flipeffect. The exe skips it, and its top bit ends the list - in a level built without it too.
					trigger = *data++;
				}
				break;

			case TO_SECRET:
				// Plugin_Kitten (Kitten Adventure) JMP-hooks the START of this
				// very case in tomb4.exe (0x44AAAF, installed from its
				// CB_INIT_LEVEL) and dispatches on the secret NUMBER before
				// falling through to the stock secret code: the game's level
				// progression is driven by SECRET triggers (secret 3 = "load
				// next level", fired by an offstage rolling-ball event chain).
				// See NGKittenOnSecretTrigger for the decoded dispatcher.
				NGKittenOnSecretTrigger(value);
				T4PTriggerSecret(value); // TRLE
				break;
			case TO_ACTION:
				if (NGIsUsingNGNewTriggers()) {
					uint32_t current_trigger_floordata_offset = (uint32_t)((data - floor_data) * sizeof(uint16_t)) - sizeof(uint16_t);

					trigger = *data++;
					NGCaptureAction(value, (trigger & 0x7fff), current_trigger_floordata_offset);
				}
				break;
			case TO_FLYBY:
				trigger = *data++;
				camera_flags = trigger;
				camera_timer = trigger & 0xFF;

				if (T4P_GETENV("T4P_DEBUG_SPOTCAM_INIT")) {
					fprintf(stderr, "TO_FLYBY: seq=%d flags=%04x key=%d type=%d oneshot=%d\n",
					        value, camera_flags, key, type, (SpotCam[value].flags & SP_FLYBYONESHOT) != 0);
					fflush(stderr);
				}

				if (key == 1)
					break;

				if (type == ANTIPAD || type == ANTITRIGGER || type == HEAVYANTITRIGGER) {
					bUseSpotCam = 0;
					break;
				}

				if (SpotCam[value].flags & SP_FLYBYONESHOT) {
					break;
				}

				if (camera_flags & IFL_INVISIBLE) {
					SpotCam[value].flags |= SP_FLYBYONESHOT;
				}

				if (bUseSpotCam) {
					if (get_game_mod_global_info()->tr_level_editor && gfCurrentLevel > 0) {
						break;
					} else if (!get_game_mod_global_info()->tr_level_editor) {
						break;
					}
				}

				// InitialiseSpotCam silently no-ops a sequence >= CAMERA_COUNT
				// (out-of-range for SpotRemap/CameraCnt). Check the same guard
				// here BEFORE flipping bUseSpotCam - otherwise a rejected
				// sequence leaves bUseSpotCam stuck on with whatever spline
				// state happened to be lying around (e.g. a previous level's,
				// or the title screen's), freezing the camera forever since
				// CalculateCamera() never runs again while bUseSpotCam is set.
				if (value >= CAMERA_COUNT) {
					break;
				}

				bUseSpotCam = 1;

				if (LastSequence != value)
					bTrackCamInit = 0;

				InitialiseSpotCam(value);
				break;

			case TO_CUTSCENE:

				if (value == 32) {
					if (!(FmvSceneTriggered & 0x80)) {
						DEL_playingamefmv = 1;
					}
				} else if (!cutseq_trig && !CheckCutPlayed(value)) {
					if (value == 8) {
						SetCutPlayed(8);
					} else if (value >= 17 && value <= 20) {
						if (lara.highest_location == value - 17) {
							cutseq_num = value;
						}
					} else if (value == 27) {
						if (lara_item->room_number == 55) {
							cutseq_num = 27;
						}
					} else if (value == 7) {
						if (CheckCutPlayed(8)) {
							cutseq_num = 8;
						} else {
							cutseq_num = 7;
							SetCutPlayed(8);
						}
					} else
						cutseq_num = value;
				}

				break;
			case TO_FMV:
				// TRNG's own: in its trigger list, whatever kind of trigger it is (its patch 7 at
				// 0x44AB46, body 0x100d3c95; log 1269).
				if (NGIsUsingNGNewTriggers()) {
					NGFmvTrigger(value);
				}
				break;
			default:
				break;
		}
	} while (!(trigger & 0x8000));

	if (camera_item && (camera.type == FIXED_CAMERA || camera.type == HEAVY_CAMERA)) {
		camera.item = camera_item;
	}

	if (flip != -1) {
		// T4P_DEBUG_FLIPMAP=1 (or a comma list of flip numbers): one line per
		// flipmap toggle, with WHERE Lara was standing when it fired.
		//
		// Flip rooms swap which FLOORDATA a sector has, so a flipmap decides
		// which triggers exist at all. Movement At The Monastery uses that as a
		// state machine along the stupa's push route: room 114's sector (60,31)
		// carries no floordata whatsoever, while its flipped twin room 126 has
		// the ONESHOT that arms the poller ball behind the whole endgame
		// choreography. Whether that choreography ever arms therefore depends
		// entirely on the flip state at the moment Lara pushes past — which is
		// invisible without this trace. (`T4P_DEBUG_FLIPALT` only covers
		// flipeffect 333's continuous alternation, not ordinary toggles.)
		if (const char* dbg_flip = T4P_GETENV("T4P_DEBUG_FLIPMAP")) {
			bool want = !strcmp(dbg_flip, "1") || !strcmp(dbg_flip, "all");
			if (!want) {
				char spec[128];
				strncpy(spec, dbg_flip, sizeof(spec) - 1);
				spec[sizeof(spec) - 1] = 0;
				for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
					if (atoi(tok) == flip) { want = true; break; }
				}
			}
			if (want) {
				fprintf(stderr, "FLIPMAP: gc=%u flip %d  %s -> %s   lara room=%d sector=(%d,%d) pos=(%d,%d,%d) anim=%d\n",
				        (uint32_t)GlobalCounter, flip,
				        flip_stats[flip] ? "ON" : "off", flip_stats[flip] ? "off" : "ON",
				        lara_item ? (int32_t)lara_item->room_number : -1,
				        lara_item ? lara_item->pos.x_pos >> 10 : 0,
				        lara_item ? lara_item->pos.z_pos >> 10 : 0,
				        lara_item ? lara_item->pos.x_pos : 0,
				        lara_item ? lara_item->pos.y_pos : 0,
				        lara_item ? lara_item->pos.z_pos : 0,
				        lara_item ? (int32_t)lara_item->anim_number : -1);
				fflush(stderr);
			}
		}

		FlipMap(flip);
	}

	if (neweffect != -1 && (flip || !flip_available)) {
		flipeffect = FurrTriggeredFlipeffect(neweffect);   // a spent FURR one-shot is -1 (log 785)
		fliptimer = 0;
	}
}

int16_t GetDoor(FLOOR_INFO* floor) {
	int16_t* data;
	int16_t type;

	if (!floor->index)
		return 255;

	data = &floor_data[floor->index];
	type = *data++;

	if ((type & 0x1F) == TILT_TYPE || (type & 0x1F) == SPLIT1 || (type & 0x1F) == SPLIT2 || (type & 0x1F) == NOCOLF1B ||
	        (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF2B || (type & 0x1F) == NOCOLF2T) {
		if (type & 0x8000) {
			return 255;
		}

		data++;
		type = *data++;
	}

	if ((type & 0x1F) == ROOF_TYPE || (type & 0x1F) == SPLIT3 || (type & 0x1F) == SPLIT4 || (type & 0x1F) == NOCOLC1B ||
	        (type & 0x1F) == NOCOLC1T || (type & 0x1F) == NOCOLC2B || (type & 0x1F) == NOCOLC2T) {
		if (type & 0x8000) {
			return 255;
		}

		data++;
		type = *data++;
	}

	if ((type & 0x1F) == DOOR_TYPE) {
		return *data;
	}

	return 255;
}

int32_t CheckNoColFloorTriangle(FLOOR_INFO* floor, int32_t x, int32_t z) {
	int16_t type;

	if (!floor->index) {
		return 0;
	}

	type = floor_data[floor->index] & 0x1F;

	if (type == NOCOLF1T || type == NOCOLF1B || type == NOCOLF2T || type == NOCOLF2B) {
		x &= 0x3FF;
		z &= 0x3FF;

		switch (type) {
			case NOCOLF1T:
				if (x <= BLOCK_SIZE - z) {
					return -1;
				}

				break;

			case NOCOLF1B:
				if (x > BLOCK_SIZE - z) {
					return -1;
				}

				break;

			case NOCOLF2T:
				if (x <= z) {
					return -1;
				}

				break;

			case NOCOLF2B:
				if (x > z) {
					return -1;
				}

				break;
		}

		return 1;
	}

	return 0;
}

int32_t CheckNoColCeilingTriangle(FLOOR_INFO* floor, int32_t x, int32_t z) {
	int16_t* data;
	int16_t type;

	if (!floor->index) {
		return 0;
	}

	data = &floor_data[floor->index];
	type = *data & 0x1F;

	if (type == TILT_TYPE || type == SPLIT1 || type == SPLIT2 || type == NOCOLF1T || type == NOCOLF1B || type == NOCOLF2T || type == NOCOLF2B) {
		if (*data & 0x8000) {
			return 0;
		}

		type = data[2] & 0x1F;
	}

	if (type == NOCOLC1T || type == NOCOLC1B || type == NOCOLC2T || type == NOCOLC2B) {
		x &= 0x3FF;
		z &= 0x3FF;

		switch (type) {
			case NOCOLC1T:
				if (x <= BLOCK_SIZE - z) {
					return -1;
				}

				break;
			case NOCOLC1B:
				if (x > BLOCK_SIZE - z) {
					return -1;
				}

				break;
			case NOCOLC2T:
				if (x <= z) {
					return -1;
				}

				break;
			case NOCOLC2B:
				if (x > z) {
					return -1;
				}

				break;
		}

		return 1;
	}

	return 0;
}

// The top of a sector's floor / the bottom of its ceiling, as GetFloor and the
// water routines compare against. The TRLE exe uses the sector's HEIGHT BYTE
// (`movsx reg,byte [floor+5 / +7]; shl reg,8`: GetFloor 0x449920.., GetWaterDepth
// 0x432802 / 0x432886); FLEP's "Fix sector boundaries" hooks every one of those
// compares to call GetMaximumFloor / GetMinimumCeiling, which know slopes and
// split sectors. Upstream had the patched form for every game (log 739).
int32_t SectorFloorTop(FLOOR_INFO* floor, int32_t x, int32_t z) {
	return NGFlepExePatches()->sector_boundary_fix ? GetMaximumFloor(floor, x, z) : floor->floor << 8;
}

int32_t SectorCeilingBottom(FLOOR_INFO* floor, int32_t x, int32_t z) {
	return NGFlepExePatches()->sector_boundary_fix ? GetMinimumCeiling(floor, x, z) : floor->ceiling << 8;
}

FLOOR_INFO* GetFloor(int32_t x, int32_t y, int32_t z, int16_t* room_number) {
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	int32_t x_floor, y_floor;
	int16_t door;

	r = &room[*room_number];

	do {
		x_floor = (z - r->z) >> WALL_SHIFT;
		y_floor = (x - r->x) >> WALL_SHIFT;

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

		int32_t floor_index = x_floor + (y_floor * r->x_size);
		if (floor_index < 0 || floor_index >= (r->x_size * r->y_size)) {
			// Out of range.
			return nullptr;
		}

		floor = &r->floor[x_floor + y_floor * r->x_size];
		door = GetDoor(floor);

		if (door == 0xff) {
			break;
		}

		*room_number = door;
		r = &room[door];

	} while (door != 0xff);

	// The exe also stops at a no-collision triangle's OTHER half (the routine
	// answers -1) when y is still inside the room's own height range
	// (0x449955 / 0x4499E5, against room.minfloor / room.maxceiling); FLEP's
	// "Fix sector boundaries" turns both `jne` into `jmp`, dropping that test.
	const bool sector_fix = NGFlepExePatches()->sector_boundary_fix;
	int32_t nocol;

	if (y < SectorFloorTop(floor, x, z)) {
		if (y < SectorCeilingBottom(floor, x, z) && floor->sky_room != 255) {
			do {
				nocol = CheckNoColCeilingTriangle(floor, x, z);

				if (nocol == 1 || (!sector_fix && nocol == -1 && y >= r->maxceiling)) {
					break;
				}

				*room_number = floor->sky_room;
				r = &room[floor->sky_room];
				floor = &r->floor[((z - r->z) >> WALL_SHIFT) + r->x_size * ((x - r->x) >> WALL_SHIFT)];

				if (y >= SectorCeilingBottom(floor, x, z)) {
					break;
				}

			} while (floor->sky_room != 255);
		}
	} else if (floor->pit_room != 255) {
		while (1) {
			nocol = CheckNoColFloorTriangle(floor, x, z);

			if (nocol == 1 || (!sector_fix && nocol == -1 && y < r->minfloor)) {
				break;
			}

			*room_number = floor->pit_room;
			r = &room[floor->pit_room];
			floor = &r->floor[((z - r->z) >> WALL_SHIFT) + r->x_size * ((x - r->x) >> WALL_SHIFT)];

			if (y < SectorFloorTop(floor, x, z)) {
				break;
			}

			if (floor->pit_room == 0xff) {
				return floor;
			}
		}
	}

	return floor;
}

int32_t GetWaterHeight(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	int32_t x_floor, y_floor;
	int16_t data;

	r = &room[room_number];

	do {
		x_floor = (z - r->z) >> WALL_SHIFT;
		y_floor = (x - r->x) >> WALL_SHIFT;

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

		floor = &r->floor[x_floor + y_floor * r->x_size];
		data = GetDoor(floor);

		if (data != 0xff) {
			room_number = data;
			r = &room[data];
		}

	} while (data != 0xff);

	if (r->flags & ROOM_UNDERWATER || T4PlusIsRoomSwamp(r)) {
		while (floor->sky_room != 0xff) {
			if (CheckNoColCeilingTriangle(floor, x, z) == 1) {
				break;
			}

			r = &room[floor->sky_room];

			if (!(r->flags & ROOM_UNDERWATER || T4PlusIsRoomSwamp(r))) {
				// The exe answers with the air room's own `minfloor` here
				// (0x449B55); the patch sends this exit to the one below.
				if (!NGFlepExePatches()->sector_boundary_fix)
					return r->minfloor;

				break;
			}

			floor = &r->floor[((z - r->z) >> WALL_SHIFT) + r->x_size * ((x - r->x) >> WALL_SHIFT)];
		}

		// The exe: the topmost water room's `maxceiling` (0x449B4D). FLEP's "Fix
		// sector boundaries": the water sector's real ceiling (log 739).
		return NGFlepExePatches()->sector_boundary_fix ? GetMinimumCeiling(floor, x, z) : r->maxceiling;
	} else {
		while (floor->pit_room != 255) {
			if (CheckNoColFloorTriangle(floor, x, z) == 1) {
				break;
			}

			r = &room[floor->pit_room];

			if (r->flags & ROOM_UNDERWATER || T4PlusIsRoomSwamp(r)) {
				// The exe: the water room's `maxceiling` (0x449BC4); patched: the
				// real floor of the air sector above it.
				return NGFlepExePatches()->sector_boundary_fix ? GetMaximumFloor(floor, x, z) : r->maxceiling;
			}

			floor = &r->floor[((z - r->z) >> WALL_SHIFT) + r->x_size * ((x - r->x) >> WALL_SHIFT)];
		}
	}

	return NO_HEIGHT;
}

// One NON-OBJECT entry of a trigger's list, as the original's height walks
// treat it. tomb4's GetHeight (0x449FD0) and GetCeiling (0x44B0CD) read a word,
// apply an object's floor / ceiling when its type is 0, and hand every other
// word to TRNG: numeric patch 0x42 for the floor (1.3.0.7 0x100d5151), 0x43 for
// the ceiling (0x100d51bb) - the same code on other registers:
//
//   type 1 (camera)                            -> one more word
//   level without NG triggers                  -> type 12 (flyby) one more word
//   type 13 (a condition) with the end bit     -> nothing; the list ends
//   type 13, TestConDummy FALSE                -> one more word
//   types 9 (flipeffect), 11 (action), 12      -> one more word
//
// and the end bit is then taken from the LAST word read. Three things follow
// from "one more word", and they are the original's:
//   - a false condition skips whatever word comes next, RAW. An object entry
//     is skipped whole and its floor never applies - that is how a fragment
//     condition shapes a bridge. Of a two-word entry only the first word is
//     skipped, and its extra word is then read as an entry of its own:
//     Movement At The Monastery's flying platform sits behind
//     `condition 9, flipeffect 118 + extra 41, object 138`; the condition is
//     never valid here (see NGIsValidConditionForDummy), the skip eats the
//     flipeffect word, the 41 reads as "object 41" (an ANIMATING with no floor
//     routine) and object 138 applies. Had the object followed the condition
//     directly, the platform would have no floor in the original.
//   - the test runs for ANY word tagged 13, with the word before it as its
//     setup word, whatever the trigger's type.
//   - 1.2.2.6's ceiling patch (0x100a2bc9) compares the type with 0 where
//     every later build has 11: there the extra word of an ACTION entry is not
//     skipped in a ceiling walk and is read as an entry.
// `dummy_result` receives the outcome of the last condition test (trace only).
static uint16_t NGHeightWalkNonObjectEntry(int16_t *&data, uint16_t trigger, int32_t x, int32_t y, int32_t z, bool ceiling,
        int32_t *dummy_result) {
	const int32_t entry_type = (trigger >> 10) & 0xF;
	bool one_more_word = false;

	if (entry_type == TO_CAMERA) {
		one_more_word = true;
	} else if (!NGIsUsingNGNewTriggers()) {
		one_more_word = entry_type == TO_FLYBY;
	} else if (entry_type == 13) {
		if (trigger & 0x8000) {
			return trigger;
		}

		NGStoreIsInsideDummyTrigger(true);
		const bool condition_true = NGAnalyzeDummyConditionAt((uint16_t*)data - 2, x, y, z);
		NGStoreIsInsideDummyTrigger(false);

		if (dummy_result) {
			*dummy_result = condition_true;
		}

		one_more_word = !condition_true;
	} else if (entry_type == TO_FLIPEFFECT || entry_type == TO_FLYBY) {
		one_more_word = true;
	} else if (entry_type == TO_ACTION) {
		one_more_word = !ceiling || is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
	}

	if (one_more_word) {
		trigger = *data++;
	}

	return trigger;
}

int32_t GetHeight(FLOOR_INFO* floor, int32_t x, int32_t y, int32_t z) {
	ITEM_INFO* item;
	ROOM_INFO* r; // NGLE;
	int16_t* data;
	int32_t height;
	uint16_t trigger;
	int16_t type, dx, dz, xoff, yoff, tilt, hadj, tilt0, tilt1, tilt2, tilt3;

	tiltxoff = 0;
	tiltyoff = 0;
	OnObject = 0;
	height_type = WALL;
	NGBridgeSlide = 0;   // TRNG's patch 0x124 at GetHeight's head (exe 0x449BD0)

	if (!floor) {
		platform_fatal_error("NULL floordata passed into GetHeight function.");
		return 0;
	}

	while (floor->pit_room != 0xff) {
		if (CheckNoColFloorTriangle(floor, x, z) == 1) {
			break;
		}

		r = &room[floor->pit_room];
		floor = &r->floor[((z - r->z) >> WALL_SHIFT) + ((x - r->x) >> WALL_SHIFT) * r->x_size];
	}

	height = floor->floor << 8;

	// Clear trigger_index BEFORE the NO_HEIGHT early-return, not after. Stock
	// TR4/TRNG (GetHeight @0x449BD0) reset it only past this check, so querying a
	// NO_HEIGHT sector - a wall, or the sector a switch is mounted high on -
	// leaves trigger_index pointing at whatever sector was resolved last. Every
	// heavy-trigger caller then does `GetHeight(...); TestTriggers(trigger_index,
	// true, ...)` (26 such sites in the exe, all identical), so it fires THAT
	// stale sector's actions. In ABC L1 this ran KILL_OBJECT "Hide" on the
	// library cannon (item 181, room 117) when Lara shot the bell: a rolling-ball
	// GetHeight in the 44-ball "ball-machine" room had just left trigger_index on
	// the sector (169:25,5) whose HEAVY trigger hides the cannon, and the switch's
	// own sector is NO_HEIGHT, so the stale index survived and the cannon vanished
	// - softlocking its raising-block puzzle. Clearing it here makes a NO_HEIGHT
	// query fire nothing, the only well-defined outcome (a floorless sector has no
	// floor trigger); the stale value depends on unspecified query ordering, so no
	// level can rely on it. Deliberate, verified deviation from the exe's byte
	// order. See engineering log + docs/port-changes.md.
	trigger_index = NULL;

	if (height == NO_HEIGHT) {
		return height;
	}

	// TRNG's vehicle collision (AdvGetHeight, hook at exe 0x44A082, which every path but
	// the wall's early return reaches): while Lara's vehicle runs its control routine, an
	// object standing here lifts the floor to its own top (log 1065).
	if (!floor->index) {
		return ng_vehicle_collision_on ? NGVehicleCollisionFloor(height, x, y, z) : height;
	}

	data = &floor_data[floor->index];

	do {
		type = *data++;

		switch (type & 0x1F) {
			case DOOR_TYPE:
			case ROOF_TYPE:
			case SPLIT3:
			case SPLIT4:
			case NOCOLC1T:
			case NOCOLC1B:
			case NOCOLC2T:
			case NOCOLC2B:
				data++;
				break;

			case TILT_TYPE:
				xoff = *data >> 8;
				yoff = *(int8_t*)data;
				tiltxoff = xoff;
				tiltyoff = yoff;

				if (abs(xoff) > 2 || abs(yoff) > 2) {
					height_type = BIG_SLOPE;
				} else {
					height_type = SMALL_SLOPE;
				}

				if (xoff < 0) {
					height -= xoff * (z & (BLOCK_SIZE - 1)) >> 2;
				} else {
					height += xoff * ((-1 - z) & (BLOCK_SIZE - 1)) >> 2;
				}

				if (yoff < 0) {
					height -= yoff * (x & (BLOCK_SIZE - 1)) >> 2;
				} else {
					height += yoff * ((-1 - x) & (BLOCK_SIZE - 1)) >> 2;
				}

				data++;
				break;

			case TRIGGER_TYPE: {

				if (!trigger_index)
					trigger_index = data - 1;

				// The condition word of a TRNG condition trigger is an ENTRY of
				// this list (type 13) and is handled with the other non-object
				// entries - see NGHeightWalkNonObjectEntry.
				bool dbg_fo_pending = false;
				int32_t dbg_fo_before = 0;
				int32_t dbg_dummy_result = -1;
				int16_t trigger_type = (type >> 8) & 0x3F;
				data++;   // the setup word

				do {
					trigger = *data++;

					if ((trigger & 0x3C00) != (TO_OBJECT << 10)) {
						trigger = NGHeightWalkNonObjectEntry(data, trigger, x, y, z, false, &dbg_dummy_result);
						continue;
					}

					item = &items[trigger & 0x3FF];

					// T4P_DEBUG_FLOOROBJ="<csv of item indices>" - why is this
					// object not holding Lara up? Every gate between "the
					// sector's floordata names this item" and "its floor
					// function changed the height" is on one line: whether a
					// TRNG condition vetoed it, whether the slot even has a
					// floor function, and what the height was before and after.
					// Rate-limited per game frame so a height query storm does
					// not bury the answer.
					if (const char *dbg_fo = T4P_GETENV("T4P_DEBUG_FLOOROBJ")) {
						char needle[16], haystack[256];
						snprintf(needle, sizeof(needle), ",%d,", (int32_t)(trigger & 0x3FF));
						snprintf(haystack, sizeof(haystack), ",%s,", dbg_fo);
						if (strstr(haystack, needle)) {
							{
								int32_t before = height;
								bool has_floor = objects[item->object_number].floor != NULL;
								fprintf(stderr, "FLOOROBJ: gc=%u item=%d obj=%d trigger_type=%d cond_ok=%d has_floor=%d "
								        "flags=%#x status=%d mesh_bits=%#x itempos=(%d,%d,%d) yrot=%d | query=(%d,%d,%d) height_before=%d\n",
								        (uint32_t)GlobalCounter, (int32_t)(trigger & 0x3FF), (int32_t)item->object_number,
								        (int32_t)trigger_type, dbg_dummy_result, (int32_t)has_floor,
								        (uint32_t)item->flags, (int32_t)item->status, (uint32_t)item->mesh_bits,
								        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
								        x, y, z, before);
								fprintf(stderr, "FLOOROBJ:   lara room=%d pos=(%d,%d,%d) fallspeed=%d anim_state=%d floor=%d\n",
								        (int32_t)lara_item->room_number, lara_item->pos.x_pos, lara_item->pos.y_pos,
								        lara_item->pos.z_pos, (int32_t)lara_item->fallspeed,
								        (int32_t)lara_item->current_anim_state, lara_item->floor);
								fflush(stderr);
								dbg_fo_pending = true;
								dbg_fo_before = before;
							}
						}
					}

					// An object entry that is reached is applied; tomb4's loop
					// branches to it before TRNG's patch is asked (0x449FE2). A
					// false condition keeps an object out by SKIPPING its word
					// (above), never by a test here.
					if (objects[item->object_number].floor && !(item->flags & 0x8000)) {
						objects[item->object_number].floor(item, x, y, z, &height);
					}

					if (dbg_fo_pending) {
						dbg_fo_pending = false;
						fprintf(stderr, "FLOOROBJ:   -> height %d -> %d  (%s)\n",
						        dbg_fo_before, height,
						        height != dbg_fo_before ? "APPLIED" : "no change");
						fflush(stderr);
					}

				} while (!(trigger & 0x8000));

				break;
			}

			case LAVA_TYPE:
				trigger_index = data - 1;
				break;

			case CLIMB_TYPE:
			case MONKEY_TYPE:
			case TRIGTRIGGER_TYPE:
			case MINER_TYPE:
				if (!trigger_index) {
					trigger_index = data - 1;
				}

				break;

			case SPLIT1:
			case SPLIT2:
			case NOCOLF1T:
			case NOCOLF1B:
			case NOCOLF2T:
			case NOCOLF2B:
				tilt = *data;
				tilt0 = tilt & 0xF;
				tilt1 = (tilt >> 4) & 0xF;
				tilt2 = (tilt >> 8) & 0xF;
				tilt3 = (tilt >> 12) & 0xF;
				dx = x & (BLOCK_SIZE - 1);
				dz = z & (BLOCK_SIZE - 1);
				height_type = SPLIT_TRI;

				if ((type & 0x1F) == SPLIT1 || (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF1B) {
					if (dx > (BLOCK_SIZE - dz)) {
						hadj = (type >> 5) & 0x1F;

						if ((type >> 5) & 0x10) {
							hadj |= 0xFFF0;
						}

						height += hadj << 8;
						xoff = tilt3 - tilt0;
						yoff = tilt3 - tilt2;
					} else {
						hadj = (type >> 10) & 0x1F;

						if ((type >> 10) & 0x10)
							hadj |= 0xFFF0;

						height += hadj << 8;
						xoff = tilt2 - tilt1;
						yoff = tilt0 - tilt1;
					}
				} else {
					if (dx > dz) {
						hadj = (type >> 5) & 0x1F;

						if ((type >> 5) & 0x10) {
							hadj |= 0xFFF0;
						}

						height += hadj << 8;
						xoff = tilt3 - tilt0;
						yoff = tilt0 - tilt1;
					} else {
						hadj = (type >> 10) & 0x1F;

						if ((type >> 10) & 0x10) {
							hadj |= 0xFFF0;
						}

						height += hadj << 8;
						xoff = tilt2 - tilt1;
						yoff = tilt3 - tilt2;
					}
				}

				tiltxoff = xoff;
				tiltyoff = yoff;

				if (abs(xoff) > 2 || abs(yoff) > 2) {
					height_type = DIAGONAL;
				}

				if (xoff >= 0) {
					height += xoff * ((-1 - z) & (BLOCK_SIZE - 1)) >> 2;
				} else {
					height -= xoff * (z & (BLOCK_SIZE - 1)) >> 2;
				}

				if (yoff >= 0) {
					height += yoff * ((-1 - x) & (BLOCK_SIZE - 1)) >> 2;
				} else {
					height -= yoff * (x & (BLOCK_SIZE - 1)) >> 2;
				}

				data++;
				break;

			default:
				Log(0, "GetHeight(): Unknown type");
				break;
		}

	} while (!(type & 0x8000));

	return ng_vehicle_collision_on ? NGVehicleCollisionFloor(height, x, y, z) : height;
}

int32_t GetCeiling(FLOOR_INFO* floor, int32_t x, int32_t y, int32_t z) {
	ITEM_INFO* item;
	ROOM_INFO* r;
	FLOOR_INFO* f;
	int32_t xoff, yoff, height, h1, h2;
	int16_t* data, type, trigger, dx, dz, t0, t1, t2, t3, hadj, ended;

	f = floor;

	while (f->sky_room != 0xff) {
		if (CheckNoColCeilingTriangle(floor, x, z) == 1) {
			break;
		}

		r = &room[f->sky_room];
		xoff = (z - r->z) >> WALL_SHIFT;
		yoff = (x - r->x) >> WALL_SHIFT;
		f = &r->floor[xoff + r->x_size * yoff];
	}

	height = f->ceiling << 8;

	if (height == NO_HEIGHT) {
		return NO_HEIGHT;
	}

	if (f->index) {
		data = &floor_data[f->index];
		type = *data++;
		ended = 0;

		if ((type & 0x1F) == TILT_TYPE || (type & 0x1F) == SPLIT1 || (type & 0x1F) == SPLIT2 || (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF1B || (type & 0x1F) == NOCOLF2T || (type & 0x1F) == NOCOLF2B) {
			data++;

			if (type & 0x8000) {
				ended = 1;
			}

			type = *data++;
		}

		if (!ended) {
			h1 = 0;
			h2 = 0;

			if ((type & 0x1F) != ROOF_TYPE) {
				if ((type & 0x1F) == SPLIT3 || (type & 0x1F) == SPLIT4 || (type & 0x1F) == NOCOLC1T || (type & 0x1F) == NOCOLC1B || (type & 0x1F) == NOCOLC2T || (type & 0x1F) == NOCOLC2B) {
					dx = x & 0x3FF;
					dz = z & 0x3FF;
					t0 = -(*data & 0xF);
					t1 = -(*data >> 4 & 0xF);
					t2 = -(*data >> 8 & 0xF);
					t3 = -(*data >> 12 & 0xF);

					if ((type & 0x1F) == SPLIT3 || (type & 0x1F) == NOCOLC1T || (type & 0x1F) == NOCOLC1B) {
						if (dx <= BLOCK_SIZE - dz) {
							hadj = type >> 10 & 0x1F;

							if (hadj & 0x10) {
								hadj |= 0xFFF0;
							}

							height += hadj << 8;
							h1 = t2 - t1;
							h2 = t3 - t2;
						} else {
							hadj = type >> 5 & 0x1F;

							if (hadj & 0x10) {
								hadj |= 0xFFF0;
							}

							height += hadj << 8;
							h1 = t3 - t0;
							h2 = t0 - t1;
						}
					} else {
						if (dx <= dz) {
							hadj = type >> 10 & 0x1F;

							if (hadj & 0x10) {
								hadj |= 0xFFF0;
							}

							height += hadj << 8;
							h1 = t2 - t1;
							h2 = t0 - t1;
						} else {
							hadj = type >> 5 & 0x1F;

							if (hadj & 0x10) {
								hadj |= 0xFFF0;
							}

							height += hadj << 8;
							h1 = t3 - t0;
							h2 = t3 - t2;
						}
					}
				}
			} else {
				h1 = *data >> 8;
				h2 = *(int8_t*)data;
			}

			if (h1 < 0) {
				height += (z & 0x3FF) * h1 >> 2;
			} else {
				height -= (-1 - z & 0x3FF) * h1 >> 2;
			}

			if (h2 < 0) {
				height += (-1 - x & 0x3FF) * h2 >> 2;
			} else {
				height -= (x & 0x3FF) * h2 >> 2;
			}
		}
	}

	while (floor->pit_room != 0xff) {
		if (CheckNoColFloorTriangle(floor, x, z) == 1) {
			break;
		}

		r = &room[floor->pit_room];
		xoff = (z - r->z) >> WALL_SHIFT;
		yoff = (x - r->x) >> WALL_SHIFT;
		floor = &r->floor[xoff + r->x_size * yoff];
	}

	if (floor->index) {
		data = &floor_data[floor->index];

		do {
			type = *data++;

			switch (type & 0x1F) {
				case DOOR_TYPE:
				case TILT_TYPE:
				case ROOF_TYPE:
				case SPLIT1:
				case SPLIT2:
				case SPLIT3:
				case SPLIT4:
				case NOCOLF1T:
				case NOCOLF1B:
				case NOCOLF2T:
				case NOCOLF2B:
				case NOCOLC1T:
				case NOCOLC1B:
				case NOCOLC2T:
				case NOCOLC2B:
					data++;
					break;

				case TRIGGER_TYPE: {

					// The same walk as GetHeight's, through the ceiling's twin of
					// the patch (0x43) - see NGHeightWalkNonObjectEntry. Until log
					// 771 this tested the condition at LARA's position and kept
					// every object of the trigger out when it was false.
					data++;   // the setup word

					do {
						trigger = *data++;

						if ((trigger & 0x3C00) != (TO_OBJECT << 10)) {
							trigger = NGHeightWalkNonObjectEntry(data, trigger, x, y, z, true, NULL);
							continue;
						}

						item = &items[trigger & 0x3FF];

						if (objects[item->object_number].ceiling && !(item->flags & 0x8000)) {
							objects[item->object_number].ceiling(item, x, y, z, &height);
						}
					} while (!(trigger & 0x8000));
					break;
				}

				case LAVA_TYPE:
				case CLIMB_TYPE:
				case MONKEY_TYPE:
				case TRIGTRIGGER_TYPE:
				case MINER_TYPE:
					break;

				default:
					Log(0, "GetCeiling(): Unknown type");
					break;
			}
		} while (!(type & 0x8000));
	}

	return height;
}

void AlterFloorHeight(ITEM_INFO* item, int32_t height) {
	FLOOR_INFO* floor;
	FLOOR_INFO* ceiling;
	int16_t room_num;

	room_num = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num);
	ceiling = GetFloor(item->pos.x_pos, item->pos.y_pos + height - BLOCK_SIZE, item->pos.z_pos, &room_num);

	if (floor->floor == -127) {
		floor->floor = ceiling->ceiling + int8_t(height >> 8);
	} else {
		floor->floor += int8_t(height >> 8);

		if (floor->floor == ceiling->ceiling) {
			floor->floor = -127;
		}
	}

	if (boxes[floor->box].overlap_index & BLOCKABLE) {
		if (height >= 0) {
			boxes[floor->box].overlap_index &= ~BLOCKED;
		} else {
			boxes[floor->box].overlap_index |= BLOCKED;
		}
	}
}

void InterpolateAngle(int16_t dest, int16_t* src, int16_t* diff, int16_t speed) {
	int32_t adiff;

	adiff = (uint16_t)dest - (uint16_t)*src;

	if (adiff > 0x8000) {
		adiff -= 0x10000;
	} else if (adiff < -0x8000) {
		adiff += 0x10000;
	}

	if (diff) {
		diff[0] = (int16_t)adiff;
	}

	*src += int16_t(adiff >> speed);
}

void TranslateItem(ITEM_INFO* item, int16_t x, int16_t y, int16_t z) {
	int32_t s, c;

	c = phd_cos(item->pos.y_rot);
	s = phd_sin(item->pos.y_rot);
	item->pos.x_pos += (z * s + x * c) >> W2V_SHIFT;
	item->pos.y_pos += y;
	item->pos.z_pos += (z * c - x * s) >> W2V_SHIFT;
}

int32_t GetChange(ITEM_INFO* item, ANIM_STRUCT* anim) {
	CHANGE_STRUCT* change;
	RANGE_STRUCT* range;

	if (item->current_anim_state == item->goal_anim_state || anim->number_changes <= 0) {
		return 0;
	}

	change = &changes[anim->change_index];

	for (int32_t i = 0; i < anim->number_changes; i++, change++) {
		if (change->goal_anim_state == item->goal_anim_state && change->number_ranges > 0) {
			range = &ranges[change->range_index];

			for (int32_t j = 0; j < change->number_ranges; j++, range++) {
				if (item->frame_number >= range->start_frame && item->frame_number <= range->end_frame) {
					// The Quest of Gold's Vaudou1 and Esprit name animation -1 here (log 1048).
					if (range->link_anim_num < 0 || range->link_anim_num >= num_anims)
						continue;

					item->anim_number = range->link_anim_num;
					item->frame_number = range->link_frame_num;
					NGFitLinkedFrame(item);   // flipeffect 393 (log 1241)
					return 1;
				}
			}
		}
	}

	return 0;
}

void UpdateSky() {
	if (gfLevelFlags & GF_LAYER1) {
		SkyPos += gfLayer1Vel;

		if (SkyPos > 0x2C00) {
			SkyPos -= 0x2C00;
		} else if (SkyPos < 0) {
			SkyPos += 0x2C00;
		}
	}

	if (gfLevelFlags & GF_LAYER2) {
		SkyPos2 += gfLayer2Vel;

		if (SkyPos2 > 0x2C00) {
			SkyPos2 -= 0x2C00;
		} else if (SkyPos2 < 0) {
			SkyPos2 += 0x2C00;
		}
	}
}

void KillMoveEffects() {
	for (int32_t i = 0; i < ItemNewRoomNo; i++) {
		if (ItemNewRooms[i][0] & 0x8000) {
			KillEffect(ItemNewRooms[i][0] & 0x7FFF);
		} else {
			EffectNewRoom(ItemNewRooms[i][0], ItemNewRooms[i][1]);
		}
	}

	ItemNewRoomNo = 0;
}

void KillMoveItems() {
	for (int32_t i = 0; i < ItemNewRoomNo; i++) {
		if (ItemNewRooms[i][0] & 0x8000) {
			KillItem(ItemNewRooms[i][0] & 0x7FFF);
		} else {
			ItemNewRoom(ItemNewRooms[i][0], ItemNewRooms[i][1]);
		}
	}

	ItemNewRoomNo = 0;
}

void RefreshCamera(int16_t type, int16_t* data) {
	int16_t trigger, value, target_ok;

	target_ok = 2;
	// FLEP "Enable gliding camera" (log 750): the speed from the camera
	// trigger's move timer; the patch keeps it in a variable of its own.
	static int16_t glide_speed = 1;

	do {
		trigger = *data++;
		value = trigger & 0x3FF;

		// NG floordata carries a SECOND word for TO_FLYBY (always) and for
		// TO_FLIPEFFECT / TO_ACTION on a level built with NG triggers, exactly
		// as GetHeight's walk handles. Without this, the loop reads a
		// parameter word as if it were a fresh action entry: the walk
		// desyncs, `camera.number` can be set from garbage, and the
		// end-of-list bit is taken from the wrong word.
		//
		// That is not theoretical - Movement At The Monastery's plunge into
		// the lake ends up held by camera **54**, a camera no floordata
		// trigger and no script action in the level ever names.
		//
		// A CORRECTION of the original (log 1160): the exe's RefreshCamera
		// (0x44A0C0) has no such skip, and no TRNG build an installed game
		// ships adds one - TRNG made this same correction only in 2021
		// (`patch_SkipExtraWords`, numeric patches 0x16B / 0x16C at 0x44A18E /
		// 0x44A0D9, Paolone's source ListTr4Patch.cpp), and none of the five
		// shipped DLLs holds those addresses. docs/deliberate-deviations.md.
		//
		// The end of the list is the bit of the LAST word an entry takes, as TestTriggers reads it (log 1323). For a
		// camera the exe takes its first word's, which never has it, and walks on into the floor data behind the list: in
		// 4305 of the 6787 lists with a camera of the installed levels. A "target" met there turned the camera to an
		// object that has nothing to do with it (five places), a "camera" there dropped the camera's target. The newer
		// FLEP mends it (FlexiblePatcher 326, 0x44A140 -> 0x84D960: Another Bloody Christmas, Cleopatra's Tomb); here in
		// every game. docs/deliberate-deviations.md.
		if (((trigger >> 10) & 0xF) == TO_FLYBY) {
			trigger = *data++;
			continue;
		}

		if (NGIsUsingNGNewTriggers() &&
		        (((trigger >> 10) & 0xF) == TO_FLIPEFFECT || ((trigger >> 10) & 0xF) == TO_ACTION)) {
			trigger = *data++;
			continue;
		}

		if (((trigger >> 10) & 0xF) == TO_CAMERA) {
			// Either word: the list TRNG makes of a TriggerGroup's camera (NGTriggerGroupCameraRecord) has the bit on
			// the first, as the exe reads it. In floor data a camera's first word never has it.
			trigger = (int16_t)(*data++ | (trigger & 0x8000));

			if (value == camera.last) {
				camera.number = value;
				if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
					fprintf(stderr, "CAMSET: gc=%u RefreshCamera -> number=%d (camera.last=%d)\n",
					        (uint32_t)GlobalCounter, (int32_t)value, (int32_t)camera.last);
					fflush(stderr);
				}

				// `& 1`: exe 0x44A16D is `test byte [camera + 0Eh], 1` in every installed
				// game's exe (tools/exe_bytes_per_game.py). The decompilation had `& 3`
				// until log 923, which let a camera with flag 2 alone outlast LOOK and
				// drawn weapons; no camera of an installed level has it (log 1028).
				if (camera.timer >= 0 && (camera.type != LOOK_CAMERA && camera.type != COMBAT_CAMERA || camera.fixed[camera.number].flags & 1)) {
					glide_speed = int16_t((((int32_t)data[-1] >> 6) & 0xF8) + 1);   // stub behind 0x44A174
					camera.type = FIXED_CAMERA;
					target_ok = 1;
					continue;
				}

				if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
					fprintf(stderr, "CAMSET: gc=%u RefreshCamera ends camera %d: timer %d -> -1 (camera.type %d)\n",
					        (uint32_t)GlobalCounter, (int32_t)camera.number, (int32_t)camera.timer, (int32_t)camera.type);
					fflush(stderr);
				}
				camera.timer = -1;
			}

			target_ok = 0;
		} else if (((trigger >> 10) & 0xF) == TO_TARGET) {
			if (camera.type != LOOK_CAMERA && camera.type != COMBAT_CAMERA || camera.number == NO_ITEM || camera.fixed[camera.number].flags & 1) {
				camera.item = &items[value];
			}
		}

	} while (!(trigger & 0x8000));

	if (camera.item) {
		if (!target_ok || target_ok == 2 && camera.item->looked_at && camera.item != camera.last_item) {
			camera.item = 0;
		}
	}

	// Stub behind 0x44A1C5.
	if (NGFlepExePatches()->gliding_camera && target_ok == 1 && !camera.item && glide_speed != 1)
		camera.speed = glide_speed;

	// ... unless FLEP's 326 lets it run out its time (0x44A1D3 `ret`, log 1323).
	if (camera.number == -1 && camera.timer > 0 && !NGFlepExePatches()->camera_time_kept) {
		if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
			fprintf(stderr, "CAMSET: gc=%u RefreshCamera: no camera is set and the timer is %d -> -1\n", (uint32_t)GlobalCounter,
			        (int32_t)camera.timer);
			fflush(stderr);
		}
		camera.timer = -1;
	}
}

bool TriggerActive(ITEM_INFO* item) {
	bool reverse;

	reverse = (item->flags & IFL_REVERSE) ? true : false;

	if ((item->flags & IFL_CODEBITS) != IFL_CODEBITS) {
		return reverse;
	}

	if (!item->timer) {
		return !reverse;
	}

	if (item->timer > 0) {
		item->timer--;

		if (!item->timer) {
			item->timer = -1;
		}
	} else if (item->timer < -1) {
		item->timer++;

		if (item->timer == -1) {
			item->timer = 0;
		}
	}

	if (item->timer <= -1) {
		return reverse;
	}

	return !reverse;
}

void TriggerNormalCDTrack(int16_t value, int16_t flags, int16_t type) {
	int32_t code;

	MOD_LEVEL_AUDIO_INFO *audio_info = get_game_mod_level_audio_info(gfCurrentLevel);

	if (value >= audio_info->first_looped_audio_track && value <= audio_info->last_looped_audio_track || value == 102 || value == 97) {
		if (CurrentAtmosphere != value) {
			CurrentAtmosphere = (uint8_t)value;

			if (IsAtmospherePlaying) {
				S_CDPlay(value, 1);
			}
		}
	} else {
		code = (flags >> 8) & 0x3F;	//(IFL_CODEBITS | IFL_INVISIBLE)= 0x3F00, then >> 8, 3F

		if ((cd_flags[value] & code) != code) {
			cd_flags[value] |= code;
			S_CDPlay(value, 0);
			if (IsUsingOldCDTriggerMode()) {
				IsAtmospherePlaying = false;
			}
		}
	}
}

void TriggerCDTrack(int16_t value, int16_t flags, int16_t type) {
	if (value < 128) {
		TriggerNormalCDTrack(value, flags, type);
	}
}

int32_t ClipTarget(GAME_VECTOR* start, GAME_VECTOR* target) {
	GAME_VECTOR src;
	int32_t dx, dy, dz;
	int16_t room_no;

	room_no = target->room_number;

	if (target->y > GetHeight(GetFloor(target->x, target->y, target->z, &room_no), target->x, target->y, target->z)) {
		src.x = (7 * (target->x - start->x) >> 3) + start->x;
		src.y = (7 * (target->y - start->y) >> 3) + start->y;
		src.z = (7 * (target->z - start->z) >> 3) + start->z;

		for (int32_t i = 3; i > 0; i--) {
			dx = ((target->x - src.x) * i >> 2) + src.x;
			dy = ((target->y - src.y) * i >> 2) + src.y;
			dz = ((target->z - src.z) * i >> 2) + src.z;

			if (dy < GetHeight(GetFloor(dx, dy, dz, &room_no), dx, dy, dz)) {
				break;
			}
		}

		target->x = dx;
		target->y = dy;
		target->z = dz;
		target->room_number = room_no;
		return 0;
	}

	room_no = target->room_number;

	if (target->y < GetCeiling(GetFloor(target->x, target->y, target->z, &room_no), target->x, target->y, target->z)) {
		src.x = (7 * (target->x - start->x) >> 3) + start->x;
		src.y = (7 * (target->y - start->y) >> 3) + start->y;
		src.z = (7 * (target->z - start->z) >> 3) + start->z;

		for (int32_t i = 3; i > 0; i--) {
			dx = ((target->x - src.x) * i >> 2) + src.x;
			dy = ((target->y - src.y) * i >> 2) + src.y;
			dz = ((target->z - src.z) * i >> 2) + src.z;

			if (dy > GetCeiling(GetFloor(dx, dy, dz, &room_no), dx, dy, dz)) {
				break;
			}
		}

		target->x = dx;
		target->y = dy;
		target->z = dz;
		target->room_number = room_no;
		return 0;
	}

	return 1;
}

int32_t xLOS(GAME_VECTOR* start, GAME_VECTOR* target) {
	FLOOR_INFO* floor;
	int32_t dx, dy, dz, x, y, z;
	int16_t room_number, last_room;

	dx = target->x - start->x;

	if (!dx)
		return 1;

	dy = BLOCK_SIZE * (target->y - start->y) / dx;
	dz = BLOCK_SIZE * (target->z - start->z) / dx;
	number_los_rooms = 1;
	los_rooms[0] = start->room_number;
	room_number = start->room_number;
	last_room = start->room_number;

	if (dx < 0) {
		x = start->x & ~(BLOCK_SIZE - 1);
		y = ((x - start->x) * dy >> WALL_SHIFT) + start->y;
		z = ((x - start->x) * dz >> WALL_SHIFT) + start->z;

		while (x > target->x) {
			floor = GetFloor(x, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z) || y < GetCeiling(floor, x, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = room_number;
				return -1;
			}

			floor = GetFloor(x - 1, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x - 1, y, z) || y < GetCeiling(floor, x - 1, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = last_room;
				return 0;
			}

			x -= BLOCK_SIZE;
			y -= dy;
			z -= dz;
		}
	} else {
		x = start->x | (BLOCK_SIZE - 1);
		y = ((x - start->x) * dy >> WALL_SHIFT) + start->y;
		z = ((x - start->x) * dz >> WALL_SHIFT) + start->z;

		while (x < target->x) {
			floor = GetFloor(x, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z) || y < GetCeiling(floor, x, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = room_number;
				return -1;
			}

			floor = GetFloor(x + 1, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x + 1, y, z) || y < GetCeiling(floor, x + 1, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = last_room;
				return 0;
			}

			x += BLOCK_SIZE;
			y += dy;
			z += dz;
		}
	}

	target->room_number = room_number;
	return 1;
}

int32_t zLOS(GAME_VECTOR* start, GAME_VECTOR* target) {
	FLOOR_INFO* floor;
	int32_t dx, dy, dz, x, y, z;
	int16_t room_number, last_room;

	dz = target->z - start->z;

	if (!dz)
		return 1;

	dx = BLOCK_SIZE * (target->x - start->x) / dz;
	dy = BLOCK_SIZE * (target->y - start->y) / dz;
	number_los_rooms = 1;
	los_rooms[0] = start->room_number;
	room_number = start->room_number;
	last_room = start->room_number;

	if (dz < 0) {
		z = start->z & ~(BLOCK_SIZE - 1);
		x = ((z - start->z) * dx >> WALL_SHIFT) + start->x;
		y = ((z - start->z) * dy >> WALL_SHIFT) + start->y;

		while (z > target->z) {
			floor = GetFloor(x, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z) || y < GetCeiling(floor, x, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = room_number;
				return -1;
			}

			floor = GetFloor(x, y, z - 1, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z - 1) || y < GetCeiling(floor, x, y, z - 1)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = last_room;
				return 0;
			}

			z -= BLOCK_SIZE;
			x -= dx;
			y -= dy;
		}
	} else {
		z = start->z | (BLOCK_SIZE - 1);
		x = ((z - start->z) * dx >> WALL_SHIFT) + start->x;
		y = ((z - start->z) * dy >> WALL_SHIFT) + start->y;

		while (z < target->z) {
			floor = GetFloor(x, y, z, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z) || y < GetCeiling(floor, x, y, z)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = room_number;
				return -1;
			}

			floor = GetFloor(x, y, z + 1, &room_number);

			if (room_number != last_room) {
				last_room = room_number;
				if (number_los_rooms < MAX_LOS_ROOMS)
					los_rooms[number_los_rooms++] = room_number;
			}

			if (y > GetHeight(floor, x, y, z + 1) || y < GetCeiling(floor, x, y, z + 1)) {
				target->x = x;
				target->y = y;
				target->z = z;
				target->room_number = last_room;
				return 0;
			}

			z += BLOCK_SIZE;
			x += dx;
			y += dy;
		}
	}

	target->room_number = room_number;
	return 1;
}

int32_t LOS(GAME_VECTOR* start, GAME_VECTOR* target) {
	int32_t los1, los2;

	target->room_number = start->room_number;

	if (abs(target->z - start->z) > abs(target->x - start->x)) {
		los1 = xLOS(start, target);
		los2 = zLOS(start, target);
	} else {
		los1 = zLOS(start, target);
		los2 = xLOS(start, target);
	}

	if (los2) {
		GetFloor(target->x, target->y, target->z, &target->room_number);

		if (ClipTarget(start, target) && los1 == 1 && los2 == 1)
			return 1;
	}

	return 0;
}

void FireCrossBowFromLaserSight(GAME_VECTOR* start, GAME_VECTOR* target) {
	PHD_3DPOS pos;
	int16_t angles[2];

	phd_GetVectorAngles(target->x - start->x, target->y - start->y, target->z - start->z, angles);
	pos.x_pos = start->x;
	pos.y_pos = start->y;
	pos.z_pos = start->z;
	pos.x_rot = angles[1];
	pos.y_rot = angles[0];
	pos.z_rot = 0;
	FireCrossbow(&pos);
}

int32_t ExplodeItemNode(ITEM_INFO* item, int32_t Node, int32_t NoXZVel, int32_t bits) {
	OBJECT_INFO* object;
	int16_t** meshpp;

	if (!(item->mesh_bits & (1 << Node))) {
		return 0;
	}

	if (bits == 256) {
		bits = -64;
	} else {
		SoundEffect(SFX_HIT_ROCK, &item->pos, SFX_DEFAULT);
	}

	GetSpheres(item, Slist, 3);
	// FLEP's vertex shader (0x44D535, log 898): the debris' stamp - this node
	// of this slot.
	if (NGFlepExePatches()->vertex_shader_base)
		ng_flep_vs.stamp = NGFlepVSStamp(item->object_number, Node);
	object = &objects[item->object_number];
	meshpp = &meshes[object->mesh_index + Node * 2];
	ShatterItem.Bit = 1 << Node;
	ShatterItem.meshp = *meshpp;
	ShatterItem.Sphere.x = Slist[Node].x;
	ShatterItem.Sphere.y = Slist[Node].y;
	ShatterItem.Sphere.z = Slist[Node].z;
	ShatterItem.YRot = item->pos.y_rot;
	ShatterItem.il = &item->il;
	ShatterItem.Flags = item->object_number != CROSSBOW_BOLT ? 0 : 0x400;
	ShatterObject(&ShatterItem, 0, (int16_t)bits, item->room_number, NoXZVel);
	item->mesh_bits &= ~ShatterItem.Bit;
	return 1;
}

int32_t IsRoomOutside(int32_t x, int32_t y, int32_t z) {
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	uint8_t* pTable;
	int32_t h, c;
	int16_t offset, room_no;

	if (x < 0 || z < 0) {
		return -2;
	}

	offset = OutsideRoomOffsets[27 * (x >> 12) + (z >> 12)];

	if (offset == -1) {
		return -2;
	}

	if (offset < 0) {
		r = &room[offset & 0x7FFF];

		if (y >= r->maxceiling && y <= r->minfloor &&
		        z >= r->z + BLOCK_SIZE && z <= ((r->x_size - 1) << 10) + r->z &&
		        x >= r->x + BLOCK_SIZE && x <= ((r->y_size - 1) << 10) + r->x) {
			IsRoomOutsideNo = offset & 0x7FFF;
			room_no = IsRoomOutsideNo;
			floor = GetFloor(x, y, z, &room_no);
			h = GetHeight(floor, x, y, z);
			c = GetCeiling(floor, x, y, z);

			if (h == NO_HEIGHT || y > h || y < c) {
				return -2;
			}

			if (r->flags & (ROOM_UNDERWATER | ROOM_NOT_INSIDE)) {
				return 1;
			} else {
				return -3;
			}
		}
	} else {
		pTable = (uint8_t*)&OutsideRoomTable[offset];

		while (*pTable != 255) {
			r = &room[*pTable];

			if (y >= r->maxceiling && y <= r->minfloor &&
			        z >= r->z + BLOCK_SIZE && z <= ((r->x_size - 1) << 10) + r->z &&
			        x >= r->x + BLOCK_SIZE && x <= ((r->y_size - 1) << 10) + r->x) {
				IsRoomOutsideNo = *pTable;
				room_no = IsRoomOutsideNo;
				floor = GetFloor(x, y, z, &room_no);
				h = GetHeight(floor, x, y, z);
				c = GetCeiling(floor, x, y, z);

				if (h == NO_HEIGHT || y > h || y < c) {
					return -2;
				}

				if (r->flags & (ROOM_UNDERWATER | ROOM_NOT_INSIDE)) {
					return 1;
				} else {
					return -3;
				}
			}

			pTable++;
		}
	}

	return -2;
}

// TRNG's patch 0x144 (the exe's 0x44C317; 1.3.0.7 global 0x103de69d): while it asks whether a creature can see Lara the
// creature itself is no obstacle, and Lara, whom the exe's routine never reports, counts as a hit. NULL: the exe's rule.
ITEM_INFO* object_on_los_viewer = NULL;

int32_t ObjectOnLOS2(GAME_VECTOR* start, GAME_VECTOR* target, PHD_VECTOR* Coord, MESH_INFO** StaticMesh) {
	ITEM_INFO* item;
	MESH_INFO* mesh;
	ROOM_INFO* r;
	PHD_3DPOS ItemPos;
	int16_t* bounds;
	int32_t dx, dy, dz;
	int16_t item_number;

	dx = target->x - start->x;
	dy = target->y - start->y;
	dz = target->z - start->z;
	ClosestItem = 999;
	ClosestDist = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

	for (int32_t i = 0; i < number_los_rooms; i++) {
		r = &room[los_rooms[i]];

		for (item_number = r->item_number; item_number != NO_ITEM; item_number = item->next_item) {
			item = &items[item_number];

			if (item->status != ITEM_DEACTIVATED && item->status != ITEM_INVISIBLE && item != object_on_los_viewer &&
			        (object_on_los_viewer || item->object_number != T4PlusGetLaraSlotID())) {
				// T4Plus: Animation safety check
				if (item->anim_number < 0 || item->anim_number >= num_anims) {
					continue;
				}

				bounds = GetBoundsAccurate(item);
				ItemPos.x_pos = item->pos.x_pos;
				ItemPos.y_pos = item->pos.y_pos;
				ItemPos.z_pos = item->pos.z_pos;
				ItemPos.y_rot = item->pos.y_rot;

				if (DoRayBox(start, target, bounds, &ItemPos, Coord, item_number)) {
					target->room_number = los_rooms[i];
				}
			}
		}

		for (int32_t j = 0; j < r->num_meshes; j++) {
			mesh = &r->mesh[j];

			if (mesh->Flags & 1) {
				ItemPos.x_pos = mesh->x;
				ItemPos.y_pos = mesh->y;
				ItemPos.z_pos = mesh->z;
				ItemPos.y_rot = mesh->y_rot;

				bounds = &static_objects[mesh->static_number].x_minc;

				// TRNG's numeric patch 0x11F (0x44C3F1): a static scaled by its OCB is
				// hit where it is drawn - as in CollideStaticObjects (log 1056).
				int16_t scaled_bounds[6];
				const int32_t scale = mesh->Flags & NG_STATIC_OCB_SCALE ? mesh->Flags & NG_STATIC_OCB_SCALE_MASK : 0;

				if (scale > 0 && scale != NG_STATIC_OCB_SCALE_IDENTITY) {
					for (int32_t k = 0; k < 6; k++)
						scaled_bounds[k] = int16_t((int32_t)bounds[k] * scale / NG_STATIC_OCB_SCALE_IDENTITY);

					bounds = scaled_bounds;
				}

				if (DoRayBox(start, target, bounds, &ItemPos, Coord, -1 - mesh->static_number)) {
					*StaticMesh = mesh;
					target->room_number = los_rooms[i];
				}
			}
		}
	}

	Coord->x = ClosestCoord.x;
	Coord->y = ClosestCoord.y;
	Coord->z = ClosestCoord.z;
	return ClosestItem;
}

int32_t GetTargetOnLOS(GAME_VECTOR* src, GAME_VECTOR* dest, int32_t DrawTarget, int32_t firing) {
	ITEM_INFO* shotitem;
	MESH_INFO* Mesh;
	GAME_VECTOR target;
	PHD_VECTOR v;
	int16_t item_no, hit, ricochet, room_number, TriggerItems[8], NumTrigs;

	hit = 0;
	target.x = dest->x;
	target.y = dest->y;
	target.z = dest->z;
	ricochet = (int16_t)LOS(src, &target);
	GetFloor(target.x, target.y, target.z, &target.room_number);

	if (firing && LaserSight) {
		if (lara.gun_type == WEAPON_REVOLVER) {
			SoundEffect(SFX_DESERT_EAGLE_FIRE, 0, SFX_DEFAULT);
		}
	}

	item_no = (int16_t)ObjectOnLOS2(src, dest, &v, &Mesh);

	// TEMP DEBUG (horseman no-damage repro): which item/static actually
	// swallowed the bullet. los_intercept=1 in FIRETRACE only says "something
	// did"; a fight against a rider needs to know whether the horse or the
	// horseman won the ray.
	if (firing && item_no != 999 && T4P_GETENV("T4P_DEBUG_FIRE_TRACE")) {
		fprintf(stderr, "FIRETRACE:   LOS winner: %s=%d obj=%d\n",
		        item_no >= 0 ? "item" : "static",
		        item_no >= 0 ? item_no : -1 - item_no,
		        item_no >= 0 ? items[item_no].object_number : -1);
		fflush(stderr);
	}

	if (item_no != 999) {
		target.x = v.x - ((v.x - src->x) >> 5);
		target.y = v.y - ((v.y - src->y) >> 5);
		target.z = v.z - ((v.z - src->z) >> 5);

		// The laser sight does not make what it points at Lara's target (the exe
		// 0x44CFE3, log 1041) - half a dozen enemies act on being her target. Only
		// for the port's own enemy-bar option, off by default, which shows its bar.
		if (tomb4.enemy_bars && item_no >= 0 && DrawTarget)
			lara.target = &items[item_no];

		if (firing) {
			// FLEP's HK (log 753): the crossbow is a gun, its laser-sight
			// shot a bullet (0x44CFE3 jumps past TRNG's own crossbow test).
			if (lara.gun_type != WEAPON_CROSSBOW || NGFlepExePatches()->hk_gun) {
				if (item_no < 0) {
					MOD_LEVEL_STATIC_INFO* static_info = &get_game_mod_level_statics_info(gfCurrentLevel)->static_info[Mesh->static_number];
					// Trace every shot static hit, shatterable or not: a static
					// the bullet never reaches and a static it reaches but
					// cannot break look identical from the player's side.
					T4PDebugShatterLogHit("gunfire", Mesh, target.room_number, static_info->lara_guns_can_shatter != 0,
					                      target.x, target.y, target.z);
					// TRNG: a static flagged NG_STATIC_OCB_SHATTER_SPECIFIC
					// breaks only by the ammo listed in
					// Customize=CUST_SHATTER_SPECIFIC (ABC: revolver only).
					if (static_info->lara_guns_can_shatter && NGShatterSpecificAllowsGunfire(Mesh)) {
						// The room the static stands in: ObjectOnLOS2 left it in `dest`. The exe (0x44D01D, 0x44D038) takes
						// the room where the shot would have ended BEHIND it - its debris and the heavy triggers on its
						// square then belonged to another room. Mended by the newer FLEP (FlexiblePatcher 338, Easter
						// Gardens), here in every game (log 1323).
						ShatterObject(0, Mesh, 128, dest->room_number, 0);
						SmashedMeshRoom[SmashedMeshCount] = dest->room_number;
						SmashedMesh[SmashedMeshCount] = Mesh;
						SmashedMeshCount++;
						Mesh->Flags &= ~1;
						// AoD Redux (0x44D063 stub, log 785): a SHOT shatter static
						// from a given number on has a sample of its own.
						{
							int32_t shatter_sfx = static_info->shatter_sound_id;

							if (NGFlepExePatches()->shot_shatter_alt_sfx > 0 && Mesh->static_number >= NGFlepExePatches()->shot_shatter_alt_first)
								shatter_sfx = NGFlepExePatches()->shot_shatter_alt_sfx;

							// where the shot struck, as the exe (0x44D068, log 1056)
							if (shatter_sfx >= 0)
								SoundEffect(shatter_sfx, (PHD_3DPOS*)&target, SFX_DEFAULT);
						}
						// Query at the static's OWN position, exactly as the stock
						// SmashedMesh drain in ControlPhase does, and as every other
						// caller of this helper already did.
						//
						// This once used the bullet's impact point instead, on the
						// theory that a mesh's origin need not share a sector with its
						// visible surface. That theory was for the shootable-pot puzzle,
						// which was later proven not to be floor-trigger-based at all -
						// so the change fixed nothing and actively broke this level's
						// kitchen lift: shooting the wooden window on the balcony put
						// the impact point one sector WEST of the window, onto a HEAVY
						// trigger belonging to the ledge Lara stands on. That trigger
						// starts the lift descending, so the bridge Lara was about to
						// walk onto slid out from under her and dropped her into the
						// kitchen - and it fired the puzzle's own actions on the
						// pushable long before the player had touched it.
						// (Log 819: no immediate NGShatterFireHeavyTriggers here any more. The
						// static is on the SmashedMesh list, and ControlPhase's stock drain
						// runs the heavy triggers of its sector once, this same frame;
						// the extra call ran them a second time.)
						// Reveal-nearby-content search uses the static's OWN
						// recorded position, not the impact point above: the
						// decoy items this targets are placed relative to the
						// static's own placement coordinate.
						NGShatterRevealNearbyContent(Mesh->x, Mesh->y, Mesh->z, Mesh->static_number, gfCurrentLevel);
					}

					// TRLE - added gun ricochet sound effect. Not when the game's own
					// FLEP patch is detected: that one sounds inside
					// TriggerRicochetSpark, and both together played it twice (log 738).
					if (get_game_mod_level_misc_info(gfCurrentLevel)->enable_ricochet_sound_effect &&
					        NGFlepExePatches()->ricochet_spark_sfx < 0) {
						SoundEffect(SFX_LARA_RICOCHET, (PHD_3DPOS*)&target, SFX_DEFAULT);
					}

					TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, 0);
					TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, 0);
				} else {
					shotitem = &items[item_no];

					// TEMP DEBUG (pot-shatter repro): trace every shot ITEM (as
					// opposed to room static) hit, and which of the three branches
					// below it takes - note the explodable-mesh branch has no
					// heavy-trigger-firing call at all, unlike the static-mesh path.
					if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
						fprintf(stderr, "SHATTER_ITEM: object_number=%d explodable_meshbits=%#x ShatterItem.Bit=%#x LaserSight=%d pos=(%d,%d,%d) room=%d\n",
						        shotitem->object_number, objects[shotitem->object_number].explodable_meshbits, ShatterItem.Bit, LaserSight,
						        shotitem->pos.x_pos, shotitem->pos.y_pos, shotitem->pos.z_pos, shotitem->room_number);
						fflush(stderr);
					}

					if (shotitem->object_number != SWITCH_TYPE7 && shotitem->object_number != SWITCH_TYPE8) {
						// FLEP's vertex shader (0x44D0E4, log 898): the stamp of the
						// debris a laser shot may break off - the hit mesh (the
						// lowest bit of ShatterItem.Bit) and the item's slot.
						if (NGFlepExePatches()->vertex_shader_base && ShatterItem.Bit)
							ng_flep_vs.stamp = NGFlepVSStamp(shotitem->object_number, __builtin_ctz((uint32_t)ShatterItem.Bit));

						if (objects[shotitem->object_number].explodable_meshbits & ShatterItem.Bit && LaserSight &&
						        NGTokyoSULaserShotKills(shotitem)) {
							// Plugin_ObjectHelper's stub at 0x44D102 (mask9 0x020, log 875):
							// Cleopatra's human types - one point left, and the hit takes it.
							shotitem->hit_points = 1;
							HitTarget(shotitem, &target, 1, 0);
						} else if (objects[shotitem->object_number].explodable_meshbits & ShatterItem.Bit && LaserSight) {
							ShatterObject(&ShatterItem, 0, 128, shotitem->room_number, 0);   // as 338 (0x44D102, log 1323)
							shotitem->mesh_bits &= ~ShatterItem.Bit;
							TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, 0);
						} else if (DrawTarget && lara.gun_type == WEAPON_REVOLVER) {
							if (objects[shotitem->object_number].intelligent) {
								HitTarget(shotitem, &target, weapons[lara.gun_type].damage, 0);
							}
						} else if (NGTokyoSUHitSkipped(shotitem)) {
							// Plugin_ObjectHelper's stub at 0x44D194 (mask9 bit 4)
							// jumps to 0x44D3E9: a hit, with no blood, sparks or
							// damage - a Spear Guardian still all stone (log 872).
						} else {
							if (objects[shotitem->object_number].HitEffect == 1) {
								DoBloodSplat(target.x, target.y, target.z, (GetRandomControl() & 3) + 3, shotitem->pos.y_rot, shotitem->room_number);
							} else if (objects[shotitem->object_number].HitEffect == 2) {
								TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, -5);
							} else if (objects[shotitem->object_number].HitEffect == 3) {
								TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, 0);
							}

							shotitem->hit_status = 1;

							if (!objects[shotitem->object_number].undead) {
								shotitem->hit_points -= weapons[lara.gun_type].damage;
							}
						}
					} else {
						if (ShatterItem.Bit == 1 << (objects[shotitem->object_number].nmeshes - 1) && !(shotitem->flags & IFL_SWITCH_ONESHOT)) {
							if (shotitem->object_number == SWITCH_TYPE7) {
								ExplodeItemNode(shotitem, objects[shotitem->object_number].nmeshes - 1, 0, 64);
							}

							if (shotitem->flags & IFL_CODEBITS && (shotitem->flags & IFL_CODEBITS) != IFL_CODEBITS) {
								room_number = shotitem->room_number;
								GetHeight(GetFloor(shotitem->pos.x_pos, shotitem->pos.y_pos - CLICK_SIZE, shotitem->pos.z_pos, &room_number), shotitem->pos.x_pos, shotitem->pos.y_pos - CLICK_SIZE, shotitem->pos.z_pos);
								TestTriggers(trigger_index, true, shotitem->flags & IFL_CODEBITS);
							} else {
								NumTrigs = (int16_t)GetSwitchTrigger(shotitem, TriggerItems, 1);

								for (int32_t i = NumTrigs - 1; i >= 0; i--) {
									AddActiveItem(TriggerItems[i]);
									items[TriggerItems[i]].status = ITEM_ACTIVE;
									items[TriggerItems[i]].flags |= IFL_CODEBITS;
								}
							}

							AddActiveItem(item_no);
							shotitem->status = ITEM_ACTIVE;
							shotitem->flags |= IFL_SWITCH_ONESHOT | IFL_CODEBITS;
						}

						TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_los, 0);
					}
				}
			} else if (LaserSight) {
				FireCrossBowFromLaserSight(src, &target);
			}
		}

		hit = 1;
	} else if (lara.gun_type != WEAPON_CROSSBOW || NGFlepExePatches()->hk_gun) {   // 0x44D3FB NOPed by the HK patch
		target.x -= (target.x - src->x) >> 5;
		target.y -= (target.y - src->y) >> 5;
		target.z -= (target.z - src->z) >> 5;

		if (firing && !ricochet) {
			// TRLE - added gun ricochet sound effect (see above for the FLEP test).
			if (get_game_mod_level_misc_info(gfCurrentLevel)->enable_ricochet_sound_effect &&
			        NGFlepExePatches()->ricochet_spark_sfx < 0) {
				SoundEffect(SFX_LARA_RICOCHET, (PHD_3DPOS*)&target, SFX_DEFAULT);
			}
			TriggerRicochetSpark(&target, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks, 0);
		}
	} else if (firing && LaserSight) {
		FireCrossBowFromLaserSight(src, &target);
	}

	if (DrawTarget && (hit || !ricochet)) {
		LaserSightActive = 1;
		LaserSightX = target.x;
		LaserSightY = target.y;
		LaserSightZ = target.z;
		TriggerDynamic(target.x, target.y, target.z, 16, 32, 0, 0);
	}

	return hit;
}

// T4Plus
void UpdateItemRoom(int16_t item_number, int16_t y_test_offset) {
	ITEM_INFO* item;
	item = &items[item_number];

	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_info = GetFloor(item->pos.x_pos, item->pos.y_pos + y_test_offset, item->pos.z_pos, &room_number);
	if (floor_data) {
		if (item->room_number != room_number) {
			ItemNewRoom(item_number, room_number);
		}
	}
}

// TRNG's item re-home (Tomb_NextGeneration.dll 0x10082a15 in 1.3.0.7,
// 0x10084724 in TR Requiem's 2015 build): probe the sector at y + offset, store
// item->floor = GetHeight(...) at the item's own y, then move rooms if needed.
// TRNG's movers and its 0x8006 savegame reader (0x100cbb25, offset -256) both
// go through it, and the FLOOR store is visible to levels - it is field 0 of
// the Selected Item memory zone. TR Requiem's Vatican chandelier (log 655)
// bounds its two pulleys on it: without the store a raised BRIDGE_FLAT still
// reported its authored height and the "lower" pulley refused to move it.
// UpdateItemRoom above is the room half only and stays that way for the
// pushables that share it.
void NGRehomeItem(int16_t item_number, int16_t y_test_offset) {
	ITEM_INFO* item = &items[item_number];
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_info = GetFloor(item->pos.x_pos, item->pos.y_pos + y_test_offset, item->pos.z_pos, &room_number);
	item->floor = GetHeight(floor_info, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->room_number != room_number)
		ItemNewRoom(item_number, room_number);
}

// T4Plus
void ApplyItemGravity(ITEM_INFO* item) {
	if (item->fallspeed < 128) {
		item->fallspeed += 6;
	} else {
		item->fallspeed++;
	}

	item->pos.y_pos += item->fallspeed;
}

// ... and a HYDRA's with a later build of FLEP's "Keep dead enemies" (0x44937F -> 0x84D880, log 1323): one that is
// gone at the end of its animation is not kept - the count starts at 127, where a kept enemy's stands still at 1.
int16_t NGCorpseFadeStartValue();
static int16_t CorpseFadeStartValueOf(const ITEM_INFO* item) {
	const int16_t start = NGCorpseFadeStartValue();
	return item->object_number == HYDRA && NGFlepExePatches()->dead_hydra_goes ? 127 : start;
}

int16_t NGCorpseFadeStartValue() {
	// See control.h: TRNG patches this constant, it does not gate the readers.
	if (trep_extras.corpses_stay)   // the same two immediates, in a hand-patched exe (log 1300)
		return 0;
	return get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies ? 1 : 0;
}

static void NGLaraAnimWatchAfterAnimate(ITEM_INFO* item, int16_t before) {
	if (item != lara_item || lara.vehicle == NO_ITEM || item->anim_number == before)
		return;
	int32_t base = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
	if (item->anim_number < base || item->anim_number > base + 28) {
		char where[96];
		snprintf(where, sizeof(where), "AnimateItem (was %d)", (int32_t)before);
		NGLaraAnimWatchReport(where);
	}
}

void AnimateItem(ITEM_INFO* item) {
	const int16_t ng_watch_before = item->anim_number;
	struct NGWatchScope { ITEM_INFO* it; int16_t b; ~NGWatchScope() { NGLaraAnimWatchAfterAnimate(it, b); } } ng_watch_scope{item, ng_watch_before};
	ANIM_STRUCT* anim;
	int16_t* cmd;
	int32_t speed, speed2;
	uint16_t type, num;

	anim = &anims[item->anim_number];
	item->touch_bits = 0;
	item->hit_status = 0;
	item->frame_number++;

	if (anim->number_changes > 0) {
		if (GetChange(item, anim)) {
			anim = &anims[item->anim_number];
			item->current_anim_state = anim->current_anim_state;

			if (item->required_anim_state == item->current_anim_state) {
				item->required_anim_state = 0;
			}
		}
	}

	if (item->frame_number > anim->frame_end) {
		if (NGTokyoSUAnimationEndKills(item)) {
			// Plugin_ObjectHelper's hook at 0x4492F5 (`mov ebx, 1 / jmp
			// 44936F`): ONE command is run, and it is KILL - the same body as
			// ACMD_KILL below. Plugin_TokyoSU asks for it for its Evil Lara in
			// Lara's death state, whose animations carry no KILL of their own.
			if (objects[item->object_number].intelligent && item->after_death == 0) {
				item->after_death = CorpseFadeStartValueOf(item);
			}
			item->status = ITEM_DEACTIVATED;
		} else if (anim->number_commands > 0) {
			cmd = &commands[anim->command_index];

			// (a damaged animation's commands stop at the table's end, log 1048)
			for (int32_t i = anim->number_commands; i > 0 && cmd < commands + num_command_words; i--) {
				switch (*cmd++) {
					case ACMD_SETPOS:
						if (NGAnimCommandIsTrigger(cmd)) {   // TRNG
							cmd += 3;
							break;
						}

						TranslateItem(item, cmd[0], cmd[1], cmd[2]);
						cmd += 3;
						break;

					case ACMD_JUMPVEL:
						item->fallspeed = cmd[0];
						item->speed = cmd[1];
						item->gravity_status = 1;
						cmd += 2;
						break;

					case ACMD_KILL:
						// Starting the corpse fade. `after_death` counts 1..128 in
						// the draw loop and the item is KillItem()'d at 128.
						//
						// Two details transcribed from tomb4.exe 0x44936F, which
						// this had wrong:
						//
						// (1) The original only starts the count when it is not
						//     already running (`CMP WORD PTR [ESI+30h],0 / JNZ`).
						//     Setting it unconditionally restarts the fade every
						//     time the command fires, and a death animation that
						//     loops on itself - HORSEMAN's anim_index+21 has
						//     next_anim pointing at itself - fires it once per
						//     loop, so the counter could never reach 128 and the
						//     corpse could never be disposed of.
						//
						// (2) `Customize=CUST_KEEP_DEAD_ENEMIES, ENABLED` is
						//     implemented by TRNG as the DELETION of this very
						//     instruction. Paolone's own listing marks the line
						//     "attiva scomparsa di nemico morto ... per patch
						//     nemici morti eliminare questo" - activates the dead
						//     enemy's disappearance; for the dead-enemies patch,
						//     remove this. So the flag must suppress the SOURCE,
						//     not just the consumers: `after_death` is read by the
						//     corpse's shadow (specificfx.cpp, ungated), by the
						//     savegame writer's cleared-body test, and by the
						//     control loop, none of which should see a corpse
						//     counting up in a level that keeps its dead.
						if (objects[item->object_number].intelligent && item->after_death == 0) {
							item->after_death = CorpseFadeStartValueOf(item);
						}

						item->status = ITEM_DEACTIVATED;
						break;

					case ACMD_PLAYSFX:
					case ACMD_FLIPEFFECT:
						cmd += 2;
						break;
				}
			}
		}

		item->anim_number = anim->jump_anim_num;
		item->frame_number = anim->jump_frame_num;
		NGFitLinkedFrame(item);   // flipeffect 393 (log 1241)
		anim = &anims[item->anim_number];

		if (item->current_anim_state != anim->current_anim_state) {
			item->current_anim_state = anim->current_anim_state;
			item->goal_anim_state = anim->current_anim_state;
		}

		if (item->required_anim_state == item->current_anim_state) {
			item->required_anim_state = 0;
		}
	}

	if (anim->number_commands > 0) {
		cmd = &commands[anim->command_index];

		for (int32_t i = anim->number_commands; i > 0 && cmd < commands + num_command_words; i--) {
			switch (*cmd++) {
				case ACMD_SETPOS: {
					if (NGAnimCommandIsTrigger(cmd)) {   // TRNG
						const uint32_t swaps = NGAnimSwapSerial();
						NGRunAnimCommandTrigger(item, cmd, item->frame_number - anim->frame_base);
						if (swaps != NGAnimSwapSerial())   // it exchanged animations (log 1241): the item went with its own
							anim = &anims[item->anim_number];
					}

					cmd += 3;
					break;
				}

				case ACMD_JUMPVEL:
					cmd += 2;
					break;

				case ACMD_PLAYSFX:

					if (item->frame_number == *cmd) {
						num = cmd[1] & 0x3FFF;
						type = cmd[1] & 0xC000;

						// TRNG (patch 0x10E at 0x449440, IsSuonoDaSaltarexStanza): with CUST_FIX_BUGS
						// BUGF_LAND_WATER_SFX_ENEMIES a land-only sound is not played in a water room, nor a
						// water-only one in a dry room - Moonlight Temple's crocodile (log 1060).
						if (type && item->room_number != 255 && NGFixBugsLandWaterSfx(gfCurrentLevel) &&
						        ((room[item->room_number].flags & ROOM_UNDERWATER) ? !(type & 0x8000) : !(type & 0x4000))) {
							cmd += 2;
							break;
						}

						if (objects[item->object_number].water_creature) {
							if (room[item->room_number].flags & ROOM_UNDERWATER) {
								SoundEffect(num, &item->pos, SFX_WATER);
							} else {
								SoundEffect(num, &item->pos, SFX_DEFAULT);
							}
						} else if (item->room_number == 255) {
							item->pos.x_pos = lara_item->pos.x_pos;
							item->pos.y_pos = lara_item->pos.y_pos - LARA_STANDARD_HEIGHT;
							item->pos.z_pos = lara_item->pos.z_pos;
							SoundEffect(num, &item->pos, SFX_DEFAULT);
						} else if (room[item->room_number].flags & ROOM_UNDERWATER) {
							if (type == SFX_LANDANDWATER || type == SFX_WATERONLY) {
								SoundEffect(num, &item->pos, SFX_DEFAULT);
							}
						} else if (type == SFX_LANDANDWATER || type == SFX_LANDONLY) {
							SoundEffect(num, &item->pos, SFX_DEFAULT);
						}
					}

					cmd += 2;
					break;

				case ACMD_FLIPEFFECT:

					if (item->frame_number == *cmd) {
						FXType = cmd[1] & 0xC000;
						// A FURR game (TREP; AoD Redux, Himalayan Mysteries) runs the
						// routine of the COMMAND's number here (exe 0x4308DC /
						// 0x449563 -> table 0xC12F44); void_effect would run the
						// trigger's running effect instead (log 785).
						if (!ng_script_is_trng && (cmd[1] & 0x3FFF) >= FIRST_FURR_FLIPEFFECT && (cmd[1] & 0x3FFF) < LAST_FURR_FLIPEFFECT)
							furr_run_from_animation(cmd[1] & 0x3FFF);
						else if ((cmd[1] & 0x3FFF) < num_effect_routines)
							effect_routines[cmd[1] & 0x3FFF](item);
					}

					cmd += 2;
					break;
			}
		}
	}

	NGDebugInjectAnimCommand(item);   // T4P_DEBUG_ANIM_COMMAND (log 1190)

	speed2 = 0;

	if (item->gravity_status) {
		ApplyItemGravity(item);
	} else {
		speed = anim->velocity;

		if (anim->acceleration) {
			speed += anim->acceleration * (item->frame_number - anim->frame_base);
		}

		item->speed = speed >> 16;

		speed2 = anim->Xvelocity;

		if (anim->Xacceleration) {
			speed2 += anim->Xacceleration * (item->frame_number - anim->frame_base);
		}

		speed2 >>= 16;
	}

	item->pos.x_pos += (item->speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.z_pos += (item->speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.x_pos += (speed2 * phd_sin(item->pos.y_rot + 0x4000)) >> W2V_SHIFT;
	item->pos.z_pos += (speed2 * phd_cos(item->pos.y_rot + 0x4000)) >> W2V_SHIFT;
}

int32_t RayBoxIntersect(PHD_VECTOR* min, PHD_VECTOR* max, PHD_VECTOR* origin, PHD_VECTOR* dir, PHD_VECTOR* Coord) {
#define MAX_PLANES 3
	int32_t planes[MAX_PLANES];
	int32_t dists[MAX_PLANES];
	int32_t plane;
	int8_t quad[MAX_PLANES];
	int8_t inside;

	inside = 1;

	if (origin->x < min->x) {
		quad[0] = 1;
		planes[0] = min->x;
		inside = 0;
	} else if (origin->x > max->x) {
		quad[0] = 0;
		planes[0] = max->x;
		inside = 0;
	} else {
		quad[0] = 2;
	}

	if (origin->y < min->y) {
		quad[1] = 1;
		planes[1] = min->y;
		inside = 0;
	} else if (origin->y > max->y) {
		quad[1] = 0;
		planes[1] = max->y;
		inside = 0;
	} else {
		quad[1] = 2;
	}

	if (origin->z < min->z) {
		quad[2] = 1;
		planes[2] = min->z;
		inside = 0;
	} else if (origin->z > max->z) {
		quad[2] = 0;
		planes[2] = max->z;
		inside = 0;
	} else {
		quad[2] = 2;
	}

	if (inside) {
		Coord->x = origin->x >> 16;
		Coord->y = origin->y >> 16;
		Coord->z = origin->z >> 16;
		return 1;
	}

	if (quad[0] == 2 || !dir->x) {
		dists[0] = -0x10000;
	} else {
		dists[0] = ((planes[0] - origin->x) / (dir->x >> 8)) << 8;
	}

	if (quad[1] == 2 || !dir->y) {
		dists[1] = -0x10000;
	} else {
		dists[1] = ((planes[1] - origin->y) / (dir->y >> 8)) << 8;
	}

	if (quad[2] == 2 || !dir->z) {
		dists[2] = -0x10000;
	} else {
		dists[2] = ((planes[2] - origin->z) / (dir->z >> 8)) << 8;
	}

	plane = 0;

	for (int32_t i = 1; i < MAX_PLANES; i++) {
		if (dists[plane] < dists[i]) {
			plane = i;
		}
	}

	if (dists[plane] < 0) {
		return 0;
	}

	if (!plane) {
		Coord->x = planes[0];
	} else {
		Coord->x = origin->x + (((int64_t)dir->x * (int64_t)dists[plane]) >> 16);

		if ((!quad[0] && Coord->x < min->x) || (quad[0] == 1 && Coord->x > max->x)) {
			return 0;
		}
	}

	if (plane == 1) {
		Coord->y = planes[1];
	} else {
		Coord->y = origin->y + (((int64_t)dir->y * (int64_t)dists[plane]) >> 16);

		if ((!quad[1] && Coord->y < min->y) || (quad[1] == 1 && Coord->y > max->y)) {
			return 0;
		}
	}

	if (plane == 2) {
		Coord->z = planes[2];
	} else {
		Coord->z = origin->z + (((int64_t)dir->z * (int64_t)dists[plane]) >> 16);

		if ((!quad[2] && Coord->z < min->z) || (quad[2] == 1 && Coord->z > max->z)) {
			return 0;
		}
	}

	Coord->x >>= 16;
	Coord->y >>= 16;
	Coord->z >>= 16;
	return 1;
}

int32_t DoRayBox(GAME_VECTOR* start, GAME_VECTOR* target, int16_t* bounds, PHD_3DPOS* ItemPos, PHD_VECTOR* Coord, int16_t item_number) {
	ITEM_INFO* item;
	OBJECT_INFO* obj;
	SPHERE* sphere;
	PHD_VECTOR min, max, origin, dir;
	PHD_VECTOR spos, tpos, s, t, sp, pos;
	int16_t** meshpp;
	int16_t* ClosestMesh;
	int32_t x, y, z, ClosestNode, ClosestBit, bit, r, r0, r1, dist, max_dist;

	min.x = bounds[0] << 16;
	min.y = bounds[2] << 16;
	min.z = bounds[4] << 16;

	max.x = bounds[1] << 16;
	max.y = bounds[3] << 16;
	max.z = bounds[5] << 16;

	phd_PushUnitMatrix();
	phd_RotY(-ItemPos->y_rot);

	x = target->x - ItemPos->x_pos;
	y = target->y - ItemPos->y_pos;
	z = target->z - ItemPos->z_pos;
	tpos.x = int32_t(mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z);
	tpos.y = int32_t(mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z);
	tpos.z = int32_t(mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z);

	x = start->x - ItemPos->x_pos;
	y = start->y - ItemPos->y_pos;
	z = start->z - ItemPos->z_pos;
	spos.x = int32_t(mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z);
	spos.y = int32_t(mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z);
	spos.z = int32_t(mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z);

	phd_PopMatrix();

	dir.x = (tpos.x - spos.x) << 16;
	dir.y = (tpos.y - spos.y) << 16;
	dir.z = (tpos.z - spos.z) << 16;
	origin.x = spos.x << 16;
	origin.y = spos.y << 16;
	origin.z = spos.z << 16;
	Normalise(&dir);
	dir.x <<= 8;
	dir.y <<= 8;
	dir.z <<= 8;

	if (!RayBoxIntersect(&min, &max, &origin, &dir, Coord)) {
		return 0;
	}

	if (Coord->x < bounds[0] || Coord->x > bounds[1] ||
		Coord->y < bounds[2] || Coord->y > bounds[3] ||
		Coord->z < bounds[4] || Coord->z > bounds[5]) {
		return 0;
	}

	phd_PushUnitMatrix();
	phd_RotY(ItemPos->y_rot);

	x = int32_t(mMXPtr[M00] * Coord->x + mMXPtr[M01] * Coord->y + mMXPtr[M02] * Coord->z);
	y = int32_t(mMXPtr[M10] * Coord->x + mMXPtr[M11] * Coord->y + mMXPtr[M12] * Coord->z);
	z = int32_t(mMXPtr[M20] * Coord->x + mMXPtr[M21] * Coord->y + mMXPtr[M22] * Coord->z);
	Coord->x = x;
	Coord->y = y;
	Coord->z = z;

	phd_PopMatrix();
	max_dist = 0x7FFFFFFF;
	ClosestMesh = 0;
	ClosestBit = 0;
	item = 0;

	if (item_number < 0) {
		ClosestNode = -1;
	} else {
		item = &items[item_number];
		obj = &objects[item->object_number];
		meshpp = &meshes[obj->mesh_index];

		GetSpheres(item, Slist, 1);
		bit = 1;
		ClosestNode = -2;

		for (int32_t i = 0; i < obj->nmeshes; i++, meshpp += 2, bit <<= 1) {
			if (!(item->mesh_bits & bit)) {
				continue;
			}

			sphere = &Slist[i];
			s.x = start->x;
			s.y = start->y;
			s.z = start->z;

			t.x = target->x;
			t.y = target->y;
			t.z = target->z;

			sp.x = sphere->x;
			sp.y = sphere->y;
			sp.z = sphere->z;

			r0 = ((sp.x - s.x) * (t.x - s.x)) + ((sp.y - s.y) * (t.y - s.y)) + ((sp.z - s.z) * (t.z - s.z));
			r1 = SQUARE(t.x - s.x) + SQUARE(t.y - s.y) + SQUARE(t.z - s.z);

			if ((r0 >= 0 || r1 >= 0) && (r1 <= 0 || r0 <= 0) || (abs(r0) > abs(r1))) {
				continue;
			}

			r1 >>= 16;

			if (r1) {
				r = r0 / r1;
			} else {
				r = 0;
			}

			pos.x = s.x + ((r * (t.x - s.x)) >> 16);
			pos.y = s.y + ((r * (t.y - s.y)) >> 16);
			pos.z = s.z + ((r * (t.z - s.z)) >> 16);

			if (SQUARE(pos.x - sp.x) + SQUARE(pos.y - sp.y) + SQUARE(pos.z - sp.z) < SQUARE(sphere->r)) {
				dist = SQUARE(sphere->x - start->x) + SQUARE(sphere->y - start->y) + SQUARE(sphere->z - start->z);

				if (dist < max_dist) {
					max_dist = dist;
					ClosestMesh = *meshpp;
					ClosestBit = bit;
					ClosestNode = i;
				}
			}
		}
	}

	if (ClosestNode >= -1) {
		dist = SQUARE(Coord->x + ItemPos->x_pos - start->x) +
		       SQUARE(Coord->y + ItemPos->y_pos - start->y) +
		       SQUARE(Coord->z + ItemPos->z_pos - start->z);

		if (dist < ClosestDist) {
			ClosestCoord.x = Coord->x + ItemPos->x_pos;
			ClosestCoord.y = Coord->y + ItemPos->y_pos;
			ClosestCoord.z = Coord->z + ItemPos->z_pos;
			ClosestItem = item_number;
			ClosestDist = dist;

			if (ClosestNode >= 0) {
				GetSpheres(item, Slist, 3);
				ShatterItem.YRot = item->pos.y_rot;
				ShatterItem.meshp = ClosestMesh;
				ShatterItem.Sphere.x = Slist[ClosestNode].x;
				ShatterItem.Sphere.y = Slist[ClosestNode].y;
				ShatterItem.Sphere.z = Slist[ClosestNode].z;
				ShatterItem.Bit = ClosestBit;
				ShatterItem.il = &item->il;
				ShatterItem.Flags = 0;
			}

			return 1;
		}
	}

	return 0;
}

int32_t GetMaximumFloor(FLOOR_INFO* floor, int32_t x, int32_t z) {
	int32_t height, h1, h2;
	int16_t* data, type, dx, dz, t0, t1, t2, t3, hadj;

	height = floor->floor << 8;

	if (height != NO_HEIGHT && floor->index) {
		data = &floor_data[floor->index];
		type = *data++;
		h1 = 0;
		h2 = 0;

		if ((type & 0x1F) != TILT_TYPE) {
			if ((type & 0x1F) == SPLIT1 || (type & 0x1F) == SPLIT2 || (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF1B || (type & 0x1F) == NOCOLF2T || (type & 0x1F) == NOCOLF2B) {
				dx = x & 0x3FF;
				dz = z & 0x3FF;
				t0 = *data & 0xF;
				t1 = *data >> 4 & 0xF;
				t2 = *data >> 8 & 0xF;
				t3 = *data >> 12 & 0xF;

				if ((type & 0x1F) == SPLIT1 || (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF1B) {
					if (dx <= BLOCK_SIZE - dz) {
						hadj = type >> 10 & 0x1F;
						h1 = t2 - t1;
						h2 = t0 - t1;
					} else {
						hadj = type >> 5 & 0x1F;
						h1 = t3 - t0;
						h2 = t3 - t2;
					}
				} else {
					if (dx <= dz) {
						hadj = type >> 10 & 0x1F;
						h1 = t2 - t1;
						h2 = t3 - t2;
					} else {
						hadj = type >> 5 & 0x1F;
						h1 = t3 - t0;
						h2 = t0 - t1;
					}
				}

				if (hadj & 0x10) {
					hadj |= 0xFFF0;
				}

				height += hadj << 8;
			}
		} else {
			h1 = *data >> 8;
			h2 = *(int8_t*)data;
		}

		height += CLICK_SIZE * (abs(h1) + abs(h2));
	}

	return height;
}

int32_t GetMinimumCeiling(FLOOR_INFO* floor, int32_t x, int32_t z) {
	int32_t height, h1, h2;
	int16_t* data, type, dx, dz, t0, t1, t2, t3, hadj, ended;

	height = floor->ceiling << 8;

	if (height != NO_HEIGHT && floor->index) {
		data = &floor_data[floor->index];
		type = *data++;
		ended = 0;

		if ((type & 0x1F) == TILT_TYPE || (type & 0x1F) == SPLIT1 || (type & 0x1F) == SPLIT2 || (type & 0x1F) == NOCOLF1T || (type & 0x1F) == NOCOLF1B || (type & 0x1F) == NOCOLF2T || (type & 0x1F) == NOCOLF2B) {
			data++;

			if (type & 0x8000) {
				ended = 1;
			}

			type = *data++;
		}

		if (!ended) {
			h1 = 0;
			h2 = 0;

			if ((type & 0x1F) != ROOF_TYPE) {
				if ((type & 0x1F) == SPLIT3 || (type & 0x1F) == SPLIT4 || (type & 0x1F) == NOCOLC1T || (type & 0x1F) == NOCOLC1B || (type & 0x1F) == NOCOLC2T || (type & 0x1F) == NOCOLC2B) {
					dx = x & 0x3FF;
					dz = z & 0x3FF;
					t0 = -(*data & 0xF);
					t1 = -(*data >> 4 & 0xF);
					t2 = -(*data >> 8 & 0xF);
					t3 = -(*data >> 12 & 0xF);

					if ((type & 0x1F) == SPLIT3 || (type & 0x1F) == NOCOLC1T || (type & 0x1F) == NOCOLC1B) {
						if (dx <= BLOCK_SIZE - dz) {
							hadj = type >> 10 & 0x1F;
							h1 = t2 - t1;
							h2 = t3 - t2;
						} else {
							hadj = type >> 5 & 0x1F;
							h1 = t3 - t0;
							h2 = t0 - t1;
						}
					} else {
						if (dx <= dz) {
							hadj = type >> 10 & 0x1F;
							h1 = t2 - t1;
							h2 = t0 - t1;
						} else {
							hadj = type >> 5 & 0x1F;
							h1 = t3 - t0;
							h2 = t3 - t2;
						}
					}

					if (hadj & 0x10) {
						hadj |= 0xFFF0;
					}

					height += hadj << 8;
				}
			} else {
				h1 = *data >> 8;
				h2 = *(int8_t*)data;
			}

			height -= CLICK_SIZE * (abs(h1) + abs(h2));
		}
	}

	return height;
}
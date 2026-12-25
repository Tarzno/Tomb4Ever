// The minecart in this file is transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../../../tomb4/pch.h"
#include "../../../tomb4/legacy_saves.h"
#include "minecart.h"
#include "quadbike.h"
#include "submarine.h"

#include "../../../specific/function_stubs.h"
#include "../../../specific/file.h"
#include "../../../specific/3dmath.h"
#include "../../../specific/input.h"
#include "../../objects.h"
#include "../../items.h"
#include "../../lara.h"
#include "../../lara_states.h"
#include "../../laraflar.h"
#include "../../collide.h"
#include "../../control.h"
#include "../../traps.h"
#include "../../draw.h"
#include "../../switch.h"
#include "../../pickup.h"
#include "../../camera.h"
#include "../../sound.h"
#include "../../effects.h"
#include "../../effect2.h"
#include "../../sphere.h"
#include "../../delstuff.h"
#include "../../gameflow.h"
#include "../../trng/trng_script_parser.h"
#include "../../trng/trng.h"   // NGAddItemMoved (persist the cart's position via chunk 0x8006)
#include "../../../tomb4/tomb4plus/t4plus_objects.h"   // T4PlusRiderAnimMirrors

// TR3-style rideable minecart. This is NOT a stock TRNG object: it is injected by
// the FLEP plugin (patches.dll) as compiled C, which the level declares (ABC
// declares Plugin_FLEP, ships flep.dll). The functions below are a faithful port
// of that plugin source; the mechanics are TR3's minecart, driven along a track
// of invisible marker items ("mapper" slot) rather than by OCB.
//
// The per-level configuration (which slots are the cart / rider-anims / mapper /
// hazards, and the SFX ids) comes from the level's FLEP `Customize=` command,
// parsed in trng_script_parser.cpp and handed here via NGMineCartRegisterConfig /
// NGMineCartRegisterRollingball. For ABC "Baby It's Cold Inside": minecart=504,
// vehicle_anim=505, mapper=161 (TRIPWIRE, 41 markers), hazards=130/506.
//
// CARTINFO->Flags bits: 0x01 right-hand released, 0x02 turning-left, 0x04
// turning-right, 0x08 dismount side, 0x10 cart armed/running (gates MoveCart),
// 0x20 stopped-at-station, 0x40 crashing/dead, 0x80 custom-camera suppressed.
//
// SAVEGAMES (log 1051): as FLEP's source has it, so a save of a minecart level can
// go to the Windows original and back. Three slots have save bits - the cart
// (position, flags, animation), the mapper markers (position, with the heading a
// junction's trigger has turned them to) and the junction levers (flags,
// animation) - and a cart's record in the item stream ends with its CARTINFO, 30
// bytes (SaveMineCart / RestoreMineCart, hooked in at exe 0x459F93 / 0x45AD68,
// ahead of the motorbike's). Until 1051 the port set none of them, which broke the
// item stream for the other engine both ways; such a save is recognised and read
// as it was written (NGMineCartSlotsUsePre1051Bits). Chunk 0x8451 still holds the
// ride in progress.

#define MC_WALL_MASK (BLOCK_SIZE - 1)
// What a hazard takes from Lara when its record gives no amount: the source's
// reset value (`mine_cart_health[i] = 8`). Until log 826 this was 100 and the
// record's own amount was not read at all.
#define MC_DEFAULT_HAZARD_HEALTH 8

// ---- per-level configuration (from the FLEP Customize=) --------------------
struct MineCartLevelConfig {
	bool configured;
	int16_t minecart, vehicle_anim, mapper, animating2;
	int16_t sfx_clunk, sfx_impact, sfx_brake, sfx_track, sfx_pully;
	int16_t rollingball[16];
	int16_t rollingball_health[16];
	bool hazards_initialised;
	int8_t alignment;
};
static MineCartLevelConfig mc_level_config[MAX_NG_LEVELS];

// ---- active configuration for the current level (FLEP source globals) ------
static int16_t mine_cart_slot_minecart = -1;
static int16_t mine_cart_slot_vehicle_anim = -1;
static int16_t mine_cart_slot_mapper = -1;
static int16_t mine_cart_slot_animating2 = -1;
static int16_t mine_cart_sfx_mine_cart_clunk_start = -1;
static int16_t mine_cart_sfx_quad_front_impact = -1;
static int16_t mine_cart_sfx_mine_cart_sreech_brake = -1;
static int16_t mine_cart_sfx_mine_cart_track_loop = -1;
static int16_t mine_cart_sfx_mine_cart_pully_loop = -1;
static int16_t mine_cart_slot_rollingball[16];
static int16_t mine_cart_health[16];
static int8_t mine_cart_alignment = 0;

static bool mc_debug() { return T4P_GETENV("T4P_DEBUG_MINECART") != nullptr; }

// NOTE on thrown-switch timing (log 355/357): a cart-thrown animating2 switch
// only takes effect when the sector's SWITCH trigger consumes ITEM_DEACTIVATED
// - tested at the CART's position - so the cart must still be on the authored
// patch when the ~14-frame throw animation completes. At terminal downhill
// speed that race is LOSABLE (jinglehellrock wreath 677: ~13.3 frames of patch
// vs 14 of animation), and the 39-frame swing cycle vs 33-37-frame wreath
// spacing means consecutive wreaths cannot even be swung at unbraked. This is
// the ORIGINAL engine's behaviour (SwitchTrigger @0x460CE0, MoveCart physics
// and frame order all verified byte-identical) and the author's design assumes
// a braked approach - confirmed in play. A "late consume" rescue that
// fired a completed-but-unconsumed switch's own sector was added (log 355) and
// then deliberately REVERTED (log 357) for faithfulness: do not
// re-add leniency here; brake (JUMP) is the intended play.

void NGMineCartRegisterConfig(int32_t level, int16_t minecart, int16_t vehicle_anim, int16_t mapper, int16_t animating2,
                              int16_t sfx_clunk, int16_t sfx_impact, int16_t sfx_brake, int16_t sfx_track, int16_t sfx_pully) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	if (T4P_GETENV("T4P_DEBUG_MINECART"))
		fprintf(stderr, "MINECART: REGISTER level %d cart=%d anim=%d mapper=%d anim2=%d\n",
		        (int32_t)level, (int32_t)minecart, (int32_t)vehicle_anim, (int32_t)mapper, (int32_t)animating2);
	MineCartLevelConfig* c = &mc_level_config[level];
	c->configured = true;
	c->minecart = minecart;
	c->vehicle_anim = vehicle_anim;
	c->mapper = mapper;
	c->animating2 = animating2;
	c->sfx_clunk = sfx_clunk;
	c->sfx_impact = sfx_impact;
	c->sfx_brake = sfx_brake;
	c->sfx_track = sfx_track;
	c->sfx_pully = sfx_pully;
}

static void MineCartInitHazards(MineCartLevelConfig* c) {
	if (c->hazards_initialised)
		return;

	c->hazards_initialised = true;

	for (int i = 0; i < 16; i++) {
		c->rollingball[i] = -1;
		c->rollingball_health[i] = MC_DEFAULT_HAZARD_HEALTH;
	}
}

// The tenth value of the cart's Customize record (`mine_cart_alignment`): the
// cart also rolls with the track's cross slope. -1 leaves it off.
void NGMineCartRegisterAlignment(int32_t level, int16_t alignment) {
	if (level < 0 || level >= MAX_NG_LEVELS || alignment == -1)
		return;

	mc_level_config[level].alignment = (int8_t)alignment;
}

// FLEP Customize category 5, exactly as the plugin's source reads it (log 826):
// ONE record of up to sixteen PAIRS - a hazard's slot and what it takes from
// Lara - written from index 0 of the table on every record:
//
//     for (i = 0; i < 32; i++)
//         if (NumberOfItems > i && pItemArray[i] != -1)
//             (i even ? slot : health)[i / 2] = pItemArray[i];
//
// So a script that spreads its hazards over SEVERAL records (Another Bloody
// Christmas: "130, 1000" / "506, 1000" / ...) ends with the LAST record's slot
// alone - that is what the original runs with, and what is reproduced here.
void NGMineCartRegisterHazards(int32_t level, int32_t count, const int16_t* values) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;

	MineCartLevelConfig* c = &mc_level_config[level];

	MineCartInitHazards(c);

	for (int32_t i = 0; i < 32 && i < count; i++) {
		if (values[i] == -1)
			continue;

		if (!(i % 2))
			c->rollingball[i / 2] = values[i];
		else
			c->rollingball_health[i / 2] = values[i];
	}

	if (T4P_GETENV("T4P_DEBUG_MINECART"))
		fprintf(stderr, "MINECART: HAZARDS level %d: record of %d values -> slot[0]=%d takes %d\n", (int32_t)level, count,
		        (int32_t)c->rollingball[0], (int32_t)c->rollingball_health[0]);
}

// The plugin's own look for a rider of the cart, of a quad bike or of a submarine (`VehicleLook`, hooked at the head of
// LaraAboveWater, exe 0x420996, of LaraSurface and of LaraUnderWater): LOOK with LEFT / RIGHT turns her head two
// degrees a frame up to 44, and takes the key away from the ride.
void NGFlepVehicleLook() {
	const bool on_cart = lara.vehicle != NO_ITEM && mine_cart_slot_minecart != -1 && mine_cart_slot_vehicle_anim != -1 &&
	                     mine_cart_slot_mapper != -1 && items[lara.vehicle].object_number == mine_cart_slot_minecart;

	if (!on_cart && !IsOnQuadBike() && !IsOnSubmarine())
		return;

	if (!(input & IN_LOOK) || !lara.look)
		return;

	camera.type = LOOK_CAMERA;

	if (input & IN_LEFT) {
		input -= IN_LEFT;

		if (lara.head_y_rot > -8008)
			lara.head_y_rot -= 364;
	} else if (input & IN_RIGHT) {
		input -= IN_RIGHT;

		if (lara.head_y_rot < 8008)
			lara.head_y_rot += 364;
	}
}

int16_t NGMineCartSlot() { return mine_cart_slot_minecart; }

// --- mid-ride save/restore (NG savegame chunk 0x8451) ---
// The ride's turn state (TurnX/TurnZ pivot, TurnLen angle, TurnRot, the turn bit
// in Flags) and speed live in the malloc'd CARTINFO, which the item stream does
// NOT save. Without it a save taken mid-bend reloaded with a fresh CARTINFO:
// MineCartStart cleared the turn, and because the cart was already past the
// curve's entry marker (turn detection needs a mapper marker within 512 units
// AND !turning) it could not re-enter the turn - it drove straight into the wall
// and killed Lara. trng_savegame.cpp now writes the CARTINFO to chunk 0x8451 and,
// on load, hands it here; MineCartStart applies it in place of the fresh reset so
// the ride resumes exactly (turn continues, speed preserved).
static CARTINFO ng_restore_cart;
static int16_t ng_restore_cart_item = -1;

void NGMineCartSetRestoreState(int16_t item_index, const CARTINFO* c) {
	ng_restore_cart_item = item_index;
	ng_restore_cart = *c;
}

// Per level, as NGKayakDiscardRestoreState (log 774).
void NGMineCartDiscardRestoreState() {
	ng_restore_cart_item = -1;
}

// Silence the ride's looping SFX (track rumble / pulley / brake screech). Called
// when the inventory opens mid-ride: gameplay freezes, so MoveCart stops
// refreshing the loops - but a looping sample keeps playing on its channel until
// explicitly stopped, which is why the cart kept rumbling under the paused menu.
// MoveCart re-triggers them when play resumes on close. No-op outside a minecart
// level (the slot ids are all -1 there).
void NGMineCartStopLoopingSounds() {
	if (mc_debug())
		fprintf(stderr, "MINECART: stop looping SFX (menu opened) track=%d pully=%d brake=%d\n",
		        (int32_t)mine_cart_sfx_mine_cart_track_loop, (int32_t)mine_cart_sfx_mine_cart_pully_loop,
		        (int32_t)mine_cart_sfx_mine_cart_sreech_brake);
	if (mine_cart_sfx_mine_cart_track_loop != -1)
		StopSoundEffect(mine_cart_sfx_mine_cart_track_loop);
	if (mine_cart_sfx_mine_cart_pully_loop != -1)
		StopSoundEffect(mine_cart_sfx_mine_cart_pully_loop);
	if (mine_cart_sfx_mine_cart_sreech_brake != -1)
		StopSoundEffect(mine_cart_sfx_mine_cart_sreech_brake);
}

// ---------------------------------------------------------------------------
void MineCartInitialise(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	item->data = game_malloc(sizeof(CARTINFO));
	if (mc_debug())
		fprintf(stderr, "MINECART: init item %d at (%d,%d,%d) room %d trig_flags %d\n",
		        (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)item->trigger_flags);
}

void MineCartMapperInitialise(int16_t item_number) {
	items[item_number].flags |= IFL_CODEBITS;
}

static int32_t GetInMineCart(ITEM_INFO* item, ITEM_INFO* l, COLL_INFO* coll) {
	FLOOR_INFO* floor;
	int32_t dx, dz, dist, h;
	int16_t room_number, ang;
	if (!(input & IN_ACTION) || lara.gun_status != LG_NO_ARMS || l->gravity_status ||
	        !TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l))
		return 0;
	dx = l->pos.x_pos - item->pos.x_pos;
	dz = l->pos.z_pos - item->pos.z_pos;
	dist = SQUARE(dx) + SQUARE(dz);
	if (dist > 200000)
		return 0;
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	if (h < -32000)
		return 0;
	ang = (int16_t)(phd_atan(item->pos.z_pos - lara_item->pos.z_pos, item->pos.x_pos - lara_item->pos.x_pos) - item->pos.y_rot);
	if (ang > -24586 && ang < -8206) {
		ang = lara_item->pos.y_rot - item->pos.y_rot;
		if (ang > -24586 && ang < -8206)
			return 1;
	} else if (ang > 8190 && ang < 24570) {
		ang = lara_item->pos.y_rot - item->pos.y_rot;
		if (ang > 8190 && ang < 24570)
			return 1;
	}
	return 0;
}

void MineCartCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	CARTINFO* cart;
	int16_t ang;
	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;
	item = &items[item_number];
	if (!GetInMineCart(item, l, coll)) {
		ObjectCollision(item_number, l, coll);
		return;
	}
	lara.vehicle = item_number;
	// Persist the cart's position across saves: mark it a "moved item" so TRNG's
	// COORDINATES chunk (0x8006) saves/restores its position + rotation + room.
	// The cart has no save_position flag (that would desync pre-minecart saves),
	// so without this it reverts to its authored spawn on reload - after the ride
	// the parked cart at the dismount station would vanish. Dedup'd, so once is
	// enough; the ride's in-flight CARTINFO is a separate chunk (0x8451).
	NGAddItemMoved(item_number);
	if (lara.gun_type == WEAPON_FLARE) {
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
	}
	lara.gun_status = LG_HANDS_BUSY;
	ang = (int16_t)(mGetAngle(item->pos.x_pos, item->pos.z_pos, l->pos.x_pos, l->pos.z_pos) - item->pos.y_rot);
	if (ang > -0x1FFE && ang < 0x5FFA)
		l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 46;
	else
		l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index;
	l->frame_number = anims[l->anim_number].frame_base;
	l->current_anim_state = 0;
	l->goal_anim_state = 0;
	l->pos.x_pos = item->pos.x_pos;
	l->pos.y_pos = item->pos.y_pos;
	l->pos.z_pos = item->pos.z_pos;
	l->pos.x_rot = item->pos.x_rot;
	l->pos.y_rot = item->pos.y_rot;
	l->pos.z_rot = item->pos.z_rot;
	cart = (CARTINFO*)item->data;
	cart->Flags = 0;
	cart->Speed = 0;
	cart->YVel = 0;
	cart->Gradient = 0;
	item->flags |= IFL_TRIGGERED;
	if (mc_debug())
		fprintf(stderr, "MINECART: MOUNT item %d laraAnim %d\n", (int32_t)item_number, (int32_t)l->anim_number);
}

static int32_t CanGetOut(int32_t lr) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c;
	int16_t ang, room_number;
	item = &items[lara.vehicle];
	if (lr < 0)
		ang = item->pos.y_rot + 0x4000;
	else
		ang = item->pos.y_rot - 0x4000;
	x = item->pos.x_pos - ((330 * phd_sin(ang)) >> W2V_SHIFT);
	y = item->pos.y_pos;
	z = item->pos.z_pos - ((330 * phd_cos(ang)) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);
	if (height_type != BIG_SLOPE && height_type != DIAGONAL && h != NO_HEIGHT && abs(h - item->pos.y_pos) <= 512) {
		c = GetCeiling(floor, x, y, z);
		if (c - item->pos.y_pos <= -762 && h - c >= 762)
			return 1;
	}
	return 0;
}

static void CartToBaddieCollision(ITEM_INFO* cart) {
	ITEM_INFO* item;
	OBJECT_INFO* obj;
	int16_t* doors;
	int32_t dx, dy, dz, flag;
	int16_t roomies[20];
	int16_t room_count, item_number, frame;
	room_count = 1;
	roomies[0] = cart->room_number;
	doors = room[cart->room_number].door;
	if (doors) {
		for (int i = *doors++; i > 0; i--, doors += 16) {
			roomies[room_count] = *doors;
			room_count++;
			if (room_count >= 20)
				break;
		}
	}
	for (int i = 0; i < room_count; i++) {
		for (item_number = room[roomies[i]].item_number; item_number != NO_ITEM; item_number = item->next_item) {
			item = &items[item_number];
			if (!item->collidable || item->status == ITEM_INVISIBLE)
				continue;
			obj = &objects[item->object_number];
			if (!obj->collision)
				continue;
			flag = 0;
			if (!obj->intelligent && item->object_number != mine_cart_slot_animating2) {
				for (int j = 0; j < 16; j++) {
					if (item->object_number == mine_cart_slot_rollingball[j]) {
						flag = j + 1;
						break;
					}
				}
			}
			if (obj->intelligent || item->object_number == mine_cart_slot_animating2 || flag) {
				dx = cart->pos.x_pos - item->pos.x_pos;
				dy = cart->pos.y_pos - item->pos.y_pos;
				dz = cart->pos.z_pos - item->pos.z_pos;
				// "Why won't the cart throw this junction switch?" — logs every throw
				// precondition as the cart passes an animating2 lever (bnd =
				// TestBoundsCollide; the reach fires only when rel is in [12,22] AND
				// laraState==18 AND laraAnim==want). This is how the null-collision
				// skip (the lever never reaching this code at all) was found.
				if (item->object_number == mine_cart_slot_animating2 && abs(dx) < 1024 && abs(dz) < 1024 && mc_debug()) {
					int rel = lara_item->frame_number - anims[lara_item->anim_number].frame_base;
					fprintf(stderr, "MINECART: NEARSWITCH item=%d dx=%d dy=%d dz=%d bnd=%d status=%d flags=0x%x collidable=%d laraState=%d laraAnim=%d(want %d) rel=%d\n",
					        (int32_t)item_number, (int32_t)dx, (int32_t)dy, (int32_t)dz,
					        (int32_t)TestBoundsCollide(item, cart, 256), (int32_t)item->status, (uint32_t)item->flags,
					        (int32_t)item->collidable, (int32_t)lara_item->current_anim_state,
					        (int32_t)lara_item->anim_number, (int32_t)(objects[mine_cart_slot_vehicle_anim].anim_index + 6), rel);
				}
				if (dx > -2048 && dx < 2048 && dz > -2048 && dz < 2048 && dy > -2048 && dy < 2048 && TestBoundsCollide(item, cart, 256)) {
					if (item->object_number == mine_cart_slot_animating2) {
						if (item->status == ITEM_INACTIVE && !(item->flags & IFL_INVISIBLE) && lara_item->current_anim_state == 18 &&
						        lara_item->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 6) {
							frame = lara_item->frame_number - anims[lara_item->anim_number].frame_base;
							if (frame >= 12 && frame <= 22) {
								item->goal_anim_state = !item->current_anim_state;
								AddActiveItem(item_number);
								item->status = ITEM_ACTIVE;
								AnimateItem(item);
								if (mc_debug())
									fprintf(stderr, "MINECART: THREW switch item %d (goal_state=%d)\n", (int32_t)item_number, (int32_t)item->goal_anim_state);
							}
						}
						continue;
					}
					if (obj->intelligent) {
						DoLotsOfBlood(item->pos.x_pos, cart->pos.y_pos - 256, item->pos.z_pos, cart->speed, cart->pos.y_rot, item->room_number, 3);
						item->hit_points = 0;
						continue;
					}
					if (lara_item->hit_points > 0) {
						DoLotsOfBlood(lara_item->pos.x_pos, lara_item->pos.y_pos - 512, lara_item->pos.z_pos,
						              (GetRandomControl() & 3) + 8, lara_item->pos.y_rot, lara_item->room_number, 5);
						lara_item->hit_points -= mine_cart_health[flag - 1];
						lara_item->hit_status = 1;
						if (mc_debug())
							fprintf(stderr, "MINECART: HAZARD gc=%u item %d (slot %d, hazard %d) dx=%d dy=%d dz=%d takes %d -> hp %d\n",
							        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->object_number, (int32_t)flag,
							        (int32_t)dx, (int32_t)dy, (int32_t)dz, (int32_t)mine_cart_health[flag - 1],
							        (int32_t)lara_item->hit_points);
					}
				}
			}
		}
	}
}

static int16_t GetCollision(ITEM_INFO* item, int16_t ang, int32_t dist, int16_t* c) {
	FLOOR_INFO* floor;
	int32_t x, y, z, h;
	int16_t room_number;
	x = item->pos.x_pos + ((dist * phd_sin(ang)) >> W2V_SHIFT);
	y = item->pos.y_pos - 762;
	z = item->pos.z_pos + ((dist * phd_cos(ang)) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);
	*c = (int16_t)GetCeiling(floor, x, y, z);
	if (h != NO_HEIGHT)
		h -= item->pos.y_pos;
	return (int16_t)h;
}

static int32_t TestHeight(ITEM_INFO* item, int32_t x, int32_t z) {
	PHD_VECTOR pos;
	FLOOR_INFO* floor;
	int32_t s, c, h;
	int16_t room_number;
	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	pos.x = item->pos.x_pos + ((x * c + z * s) >> W2V_SHIFT);
	pos.y = (item->pos.y_pos + ((x * phd_sin(item->pos.z_rot)) >> W2V_SHIFT)) - ((z * phd_sin(item->pos.x_rot)) >> W2V_SHIFT);
	pos.z = item->pos.z_pos + ((z * c - x * s) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(pos.x, pos.y, pos.z, &room_number);
	h = GetHeight(floor, pos.x, pos.y, pos.z);
	return h;
}

static void DoUserInput(ITEM_INFO* item, ITEM_INFO* l, CARTINFO* cart) {
	ITEM_INFO* item2;
	OBJECT_INFO* obj;
	ITEM_INFO* itemlist[256];
	MESH_INFO* meshlist[256];
	PHD_VECTOR pos;
	int32_t damage, collided, flag;
	int16_t h, c;
	switch (l->current_anim_state) {
	case 0:
		if (l->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 5 && l->frame_number == anims[l->anim_number].frame_base + 20 &&
		        !cart->Flags) {
			lara.mesh_ptrs[LM_RHAND] = meshes[objects[mine_cart_slot_vehicle_anim].mesh_index + 2 * LM_RHAND];
			cart->Flags |= 1;
		}
		break;
	case 1:
		if (l->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 7) {
			if (l->frame_number == anims[objects[mine_cart_slot_vehicle_anim].anim_index + 7].frame_base + 20 && cart->Flags & 1) {
				lara.mesh_ptrs[LM_RHAND] = meshes[objects[LARA].mesh_index + 2 * LM_RHAND];
				cart->Flags &= ~1;
			}
			if (cart->Flags & 8)
				l->goal_anim_state = 3;
			else
				l->goal_anim_state = 2;
		}
		break;
	case 2:
		if (l->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 1 && l->frame_number == anims[l->anim_number].frame_end) {
			pos.x = 0;
			pos.y = 640;
			pos.z = 0;
			GetLaraJointPos(&pos, LMX_HIPS);
			l->pos.x_pos = pos.x;
			l->pos.y_pos = pos.y;
			l->pos.z_pos = pos.z;
			l->pos.x_rot = 0;
			l->pos.y_rot = item->pos.y_rot + 0x4000;
			l->pos.z_rot = 0;
			l->anim_number = LARA_ANIM_STOP;
			l->frame_number = anims[l->anim_number].frame_base;
			l->current_anim_state = 2;
			l->goal_anim_state = 2;
			lara.vehicle = NO_ITEM;
			lara.gun_status = LG_NO_ARMS;
		}
		break;
	case 3:
		if (l->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 47 && l->frame_number == anims[l->anim_number].frame_end) {
			pos.x = 0;
			pos.y = 640;
			pos.z = 0;
			GetLaraJointPos(&pos, LMX_HIPS);
			l->pos.x_pos = pos.x;
			l->pos.y_pos = pos.y;
			l->pos.z_pos = pos.z;
			l->pos.x_rot = 0;
			l->pos.y_rot = item->pos.y_rot - 0x4000;
			l->pos.z_rot = 0;
			l->anim_number = LARA_ANIM_STOP;
			l->frame_number = anims[l->anim_number].frame_base;
			l->current_anim_state = 2;
			l->goal_anim_state = 2;
			lara.vehicle = NO_ITEM;
			lara.gun_status = LG_NO_ARMS;
		}
		break;
	case 4:
		if (!(cart->Flags & 0x10)) {
			if (mine_cart_sfx_mine_cart_clunk_start != -1)
				SoundEffect(mine_cart_sfx_mine_cart_clunk_start, &item->pos, SFX_ALWAYS);
			cart->StopDelay = 1;
			cart->Flags |= 0x10;
		}
		if (input & (IN_ROLL | IN_JUMP) && cart->Flags & 0x20) {
			if (input & IN_LEFT && CanGetOut(-1)) {
				l->goal_anim_state = 1;
				cart->Flags &= ~8;
			} else if (input & IN_RIGHT && CanGetOut(1)) {
				l->goal_anim_state = 1;
				cart->Flags |= 8;
			}
		}
		if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (cart->Speed > 32)
			l->goal_anim_state = 6;
		break;
	case 5:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		else if (!(input & IN_DUCK))
			l->goal_anim_state = 4;
		break;
	case 6:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		else if (cart->Speed == 32 || cart->Flags & 0x20)
			l->goal_anim_state = 4;
		else if (cart->Gradient < -128)
			l->goal_anim_state = 12;
		else if (cart->Gradient > 128)
			l->goal_anim_state = 13;
		else if (input & IN_LEFT)
			l->goal_anim_state = 9;
		else if (input & IN_RIGHT)
			l->goal_anim_state = 7;
		break;
	case 7:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		if (!(input & IN_RIGHT))
			l->goal_anim_state = 6;
		break;
	case 9:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		if (!(input & IN_LEFT))
			l->goal_anim_state = 6;
		break;
	case 11:
		l->goal_anim_state = 19;
		break;
	case 12:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		else if (cart->Gradient > -128)
			l->goal_anim_state = 6;
		break;
	case 13:
		if (input & IN_ACTION)
			l->goal_anim_state = 18;
		else if (input & IN_DUCK)
			l->goal_anim_state = 5;
		else if (input & IN_JUMP)
			l->goal_anim_state = 11;
		else if (cart->Gradient < 128)
			l->goal_anim_state = 6;
		break;
	case 14:
		camera.target_elevation = -8190;
		camera.target_distance = 2048;
		h = GetCollision(item, item->pos.y_rot, 512, &c);
		if (h > -256 && h < 256) {
			if (mine_cart_sfx_quad_front_impact != -1 && !(wibble & 7))
				SoundEffect(mine_cart_sfx_quad_front_impact, &item->pos, SFX_ALWAYS);
			item->pos.x_pos += 128 * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
			item->pos.z_pos += 128 * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
		} else if (l->anim_number == objects[mine_cart_slot_vehicle_anim].anim_index + 30) {
			cart->Flags |= 0x40;
			l->hit_points = -1;
		}
		break;
	case 16:
		camera.target_elevation = -4550;
		camera.target_distance = 4096;
		break;
	case 18:
		l->goal_anim_state = 6;
		break;
	case 19:
		if (input & IN_DUCK) {
			l->goal_anim_state = 5;
			if (mine_cart_sfx_mine_cart_sreech_brake != -1)
				StopSoundEffect(mine_cart_sfx_mine_cart_sreech_brake);
		} else if (!(input & IN_JUMP) || cart->Flags & 0x20) {
			l->goal_anim_state = 6;
			if (mine_cart_sfx_mine_cart_sreech_brake != -1)
				StopSoundEffect(mine_cart_sfx_mine_cart_sreech_brake);
		} else {
			cart->Speed -= 1536;
			if (mine_cart_sfx_mine_cart_sreech_brake != -1)
				SoundEffect(mine_cart_sfx_mine_cart_sreech_brake, &l->pos, SFX_ALWAYS);
		}
		break;
	}
	if (lara.vehicle != NO_ITEM && !(cart->Flags & 0x40)) {
		// A script forced Lara into an animation that is not one of the cart's
		// while she rides (see BikeControl's guard and T4PlusRiderAnimMirrors):
		// the mirror below would index anims[] in front of the table. Same
		// answer as the bike's: she keeps the forced animation where the
		// script put her, the cart stops where it is (log 762).
		if (!T4PlusRiderAnimMirrors(mine_cart_slot_minecart, mine_cart_slot_vehicle_anim)) {
			Log(1, "MineCartControl: Lara's animation %d is not one of the cart's rider set (from %d) - a script moved her off the cart; dismounting (log 762)",
			    (int32_t)l->anim_number, (int32_t)objects[mine_cart_slot_vehicle_anim].anim_index);
			NGLaraAnimWatchReport("MineCartControl guard");
			// The brake wrench is Lara's right hand while it is in use.
			lara.mesh_ptrs[LM_RHAND] = meshes[objects[LARA].mesh_index + 2 * LM_RHAND];
			cart->Speed = 0;
			item->speed = 0;
			lara.vehicle = NO_ITEM;
			lara.gun_status = LG_NO_ARMS;
			lara.hit_direction = -1;
			return;
		}

		AnimateItem(l);
		if (T4PlusRiderAnimMirrors(mine_cart_slot_minecart, mine_cart_slot_vehicle_anim)) {
			item->anim_number = l->anim_number + objects[mine_cart_slot_minecart].anim_index - objects[mine_cart_slot_vehicle_anim].anim_index;
			item->frame_number = l->frame_number + anims[item->anim_number].frame_base - anims[l->anim_number].frame_base;
		}
	}
	if (l->current_anim_state == 14 || l->current_anim_state == 16)
		return;
	if (l->current_anim_state != 17 && l->hit_points <= 0) {
		l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 49;
		l->frame_number = anims[l->anim_number].frame_base;
		l->current_anim_state = 17;
		l->goal_anim_state = 17;
	}
	if (item->pos.z_rot > 4096 || item->pos.z_rot < -4096) {
		l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 31;
		l->frame_number = anims[l->anim_number].frame_base;
		l->current_anim_state = 14;
		l->goal_anim_state = 14;
		cart->Flags = (cart->Flags & 0x4F) | 0xA0;
		item->speed = 0;
		cart->Speed = 0;
		if (mc_debug())
			fprintf(stderr, "MINECART: TIPPED gc=%u zrot=%d lean=%d\n", (uint32_t)GlobalCounter, (int32_t)item->pos.z_rot,
			        (int32_t)item->item_flags[0]);
		return;
	}
	h = GetCollision(item, item->pos.y_rot, 512, &c);
	if (h < -512) {
		l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 23;
		l->frame_number = anims[l->anim_number].frame_base;
		l->current_anim_state = 16;
		l->goal_anim_state = 16;
		cart->Flags = (cart->Flags & ~0xB0) | 0xA0;
		item->speed = 0;
		cart->Speed = 0;
		l->hit_points = -1;
		return;
	}
	if (l->current_anim_state != 5 && l->current_anim_state != 17) {
		item->pos.y_pos -= 384;
		GetCollidedObjects(item, 256, 1, itemlist, meshlist, 0);
		item->pos.y_pos += 384;
		collided = meshlist[0] ? 1 : 0;
		if (!collided) {
			for (int i = 0; itemlist[i]; i++) {
				item2 = itemlist[i];
				obj = &objects[item2->object_number];
				if (obj->draw_routine && !obj->intelligent && obj->collision != PickUpCollision && item2->object_number != mine_cart_slot_animating2) {
					flag = 0;
					for (int j = 0; j < 16; j++) {
						if (item2->object_number == mine_cart_slot_rollingball[j]) {
							flag = 1;
							break;
						}
					}
					if (!flag) {
						collided = 1;
						break;
					}
				}
			}
		}
		if (collided) {
			l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 34;
			l->frame_number = anims[l->anim_number].frame_base;
			l->current_anim_state = 17;
			l->goal_anim_state = 17;
			DoLotsOfBlood(l->pos.x_pos, l->pos.y_pos - 768, l->pos.z_pos, item->speed, item->pos.y_rot, l->room_number, 3);
			damage = 25 * ((uint16_t)cart->Speed >> 11);
			if (damage < 20)
				damage = 20;
			l->hit_points -= (int16_t)damage;
			if (mc_debug())
				fprintf(stderr, "MINECART: CRASH gc=%u into %s %d (slot %d) Speed=%d takes %d -> hp %d\n", (uint32_t)GlobalCounter,
				        meshlist[0] ? "static" : "item",
				        meshlist[0] ? (int32_t)meshlist[0]->static_number : (int32_t)(item2 - items),
				        meshlist[0] ? -1 : (int32_t)item2->object_number, (int32_t)cart->Speed,
				        (int32_t)damage, (int32_t)l->hit_points);
			return;
		}
	}
	if (h > 576 && !cart->YVel)
		cart->YVel = -1024;
	CartToBaddieCollision(item);
}

static void MoveCart(ITEM_INFO* item, ITEM_INFO* l, CARTINFO* cart) {
	ITEM_INFO* item2;
	int32_t x, z, dx, dy, dz;
	uint16_t rot, quad, deg;
	int16_t ang, item_number;
	uint8_t MineL, MineR;
	MineL = 0;
	MineR = 0;
	for (item_number = room[item->room_number].item_number; item_number != NO_ITEM; item_number = item2->next_item) {
		item2 = &items[item_number];
		if (item2->object_number == mine_cart_slot_mapper && item2->trigger_flags == item->trigger_flags) {
			dx = item2->pos.x_pos - item->pos.x_pos;
			dy = item2->pos.y_pos - item->pos.y_pos;
			dz = item2->pos.z_pos - item->pos.z_pos;
			if (abs(dx) < 512 && abs(dy) < 512 && abs(dz) < 512) {
				switch ((((uint16_t)(item2->pos.y_rot + 0x2000) >> W2V_SHIFT) - ((uint16_t)(item->pos.y_rot + 0x2000) >> W2V_SHIFT)) & 3) {
				case 0:
					MineL = 1;
					MineR = 1;
					break;
				case 1:
					MineL = 1;
					MineR = 0;
					break;
				case 3:
					MineL = 0;
					MineR = 1;
					break;
				}
				break;
			}
		}
	}
	dx = item->pos.x_pos & 0x380;
	dz = item->pos.z_pos & 0x380;
	if ((dx == 384 || dx == 512) && (dz == 384 || dz == 512)) {
		if (MineL && MineR && !cart->StopDelay && cart->Speed < 0xF000) {
			cart->Flags |= 0x30;
			item->speed = 0;
			cart->Speed = 0;
			return;
		}
	} else if (cart->StopDelay)
		cart->StopDelay = 0;
	if ((MineL || MineR) && !(MineL && MineR) && cart->Speed < 0xF000 && !(cart->Flags & 6)) {
		rot = (uint16_t)((MineL << 2) | ((uint16_t)item->pos.y_rot >> 14));
		switch (rot) {
		case 0:
			cart->TurnX = (item->pos.x_pos + 4096) & ~MC_WALL_MASK;
			cart->TurnZ = item->pos.z_pos & ~MC_WALL_MASK;
			break;
		case 1:
			cart->TurnX = item->pos.x_pos & ~MC_WALL_MASK;
			cart->TurnZ = (item->pos.z_pos - 4096) | MC_WALL_MASK;
			break;
		case 2:
			cart->TurnX = (item->pos.x_pos - 4096) | MC_WALL_MASK;
			cart->TurnZ = item->pos.z_pos | MC_WALL_MASK;
			break;
		case 3:
			cart->TurnX = item->pos.x_pos | MC_WALL_MASK;
			cart->TurnZ = (item->pos.z_pos + 4096) & ~MC_WALL_MASK;
			break;
		case 4:
			cart->TurnX = (item->pos.x_pos - 4096) | MC_WALL_MASK;
			cart->TurnZ = item->pos.z_pos & ~MC_WALL_MASK;
			break;
		case 5:
			cart->TurnX = item->pos.x_pos & ~MC_WALL_MASK;
			cart->TurnZ = (item->pos.z_pos + 4096) & ~MC_WALL_MASK;
			break;
		case 6:
			cart->TurnX = (item->pos.x_pos + 4096) & ~MC_WALL_MASK;
			cart->TurnZ = item->pos.z_pos | MC_WALL_MASK;
			break;
		case 7:
			cart->TurnX = item->pos.x_pos | MC_WALL_MASK;
			cart->TurnZ = (item->pos.z_pos - 4096) | MC_WALL_MASK;
			break;
		}
		ang = mGetAngle(item->pos.x_pos, item->pos.z_pos, cart->TurnX, cart->TurnZ) & 0x3FFF;
		if (rot >= 4 && ang)
			ang = 0x4000 - ang;
		cart->TurnRot = item->pos.y_rot;
		cart->TurnLen = ang;
		cart->Flags |= MineL ? 2 : 4;
	}
	if (cart->Speed < 2560)
		cart->Speed = 2560;
	cart->Speed += -4 * cart->Gradient;
	item->speed = (int16_t)(cart->Speed >> 8);
	if (item->speed < 32) {
		item->speed = 32;
		if (mine_cart_sfx_mine_cart_track_loop != -1)
			StopSoundEffect(mine_cart_sfx_mine_cart_track_loop);
		if (mine_cart_sfx_mine_cart_pully_loop != -1) {
			if (cart->YVel)
				StopSoundEffect(mine_cart_sfx_mine_cart_pully_loop);
			else
				SoundEffect(mine_cart_sfx_mine_cart_pully_loop, &item->pos, SFX_ALWAYS);
		}
	} else {
		if (mine_cart_sfx_mine_cart_pully_loop != -1)
			StopSoundEffect(mine_cart_sfx_mine_cart_pully_loop);
		if (mine_cart_sfx_mine_cart_track_loop != -1) {
			if (cart->YVel)
				StopSoundEffect(mine_cart_sfx_mine_cart_track_loop);
			else
				SoundEffect(mine_cart_sfx_mine_cart_track_loop, &item->pos, (item->speed << 15) + 0x1000000 | SFX_SETPITCH | SFX_ALWAYS);
		}
	}
	if (cart->Flags & 6) {
		cart->TurnLen += 3 * item->speed;
		if (cart->TurnLen > 0x3FFC) {
			if (cart->Flags & 2)
				item->pos.y_rot = cart->TurnRot - 0x4000;
			else
				item->pos.y_rot = cart->TurnRot + 0x4000;
			cart->Flags &= ~6;
		} else {
			if (cart->Flags & 2)
				item->pos.y_rot = cart->TurnRot - cart->TurnLen;
			else
				item->pos.y_rot = cart->TurnRot + cart->TurnLen;
		}
		if (cart->Flags & 6) {
			quad = (uint16_t)item->pos.y_rot >> W2V_SHIFT;
			deg = item->pos.y_rot & 0x3FFF;
			switch (quad) {
			case 0:
				x = -phd_cos(deg);
				z = phd_sin(deg);
				break;
			case 1:
				x = phd_sin(deg);
				z = phd_cos(deg);
				break;
			case 2:
				x = phd_cos(deg);
				z = -phd_sin(deg);
				break;
			default:
				x = -phd_sin(deg);
				z = -phd_cos(deg);
				break;
			}
			if (cart->Flags & 2) {
				x = -x;
				z = -z;
			}
			item->pos.x_pos = cart->TurnX + ((3584 * x) >> W2V_SHIFT);
			item->pos.z_pos = cart->TurnZ + ((3584 * z) >> W2V_SHIFT);
		}
	} else {
		item->pos.x_pos += (item->speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
		item->pos.z_pos += (item->speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	}
	cart->MidPos = TestHeight(item, 0, 0);
	if (!cart->YVel) {
		cart->FrontPos = TestHeight(item, 0, 256);
		cart->Gradient = (int16_t)(cart->MidPos - cart->FrontPos);
		item->pos.y_pos = cart->MidPos;
	} else if (item->pos.y_pos > cart->MidPos) {
		if (mine_cart_sfx_quad_front_impact != -1 && cart->YVel > 0)
			SoundEffect(mine_cart_sfx_quad_front_impact, &item->pos, SFX_ALWAYS);
		item->pos.y_pos = cart->MidPos;
		cart->YVel = 0;
	} else {
		cart->YVel += 1025;
		if (cart->YVel > 0x3F00)
			cart->YVel = 0x3F00;
		item->pos.y_pos += cart->YVel >> 8;
	}
	item->pos.x_rot = cart->Gradient << 5;
	ang = item->pos.y_rot & 0x3FFF;
	if (cart->Flags & 6) {
		if (cart->Flags & 4)
			item->item_flags[0] = -(item->speed * ang) >> 9;
		else
			item->item_flags[0] = (item->speed * (0x4000 - ang)) >> 9;
	} else
		item->item_flags[0] -= item->item_flags[0] >> 3;
	item->pos.z_rot = item->item_flags[0];
	if (mine_cart_alignment)
		item->pos.z_rot += (int16_t)(TestHeight(item, 128, 0) - TestHeight(item, -128, 0)) << 5;
}

bool MineCartControl() {
	ITEM_INFO* item;
	ITEM_INFO* l;
	CARTINFO* cart;
	FLOOR_INFO* floor;
	int16_t room_number;
	if (lara.vehicle == NO_ITEM)
		return false;
	l = lara_item;
	// DoUserInput can end the ride (a dismount, or the guard for a forced
	// animation) and clears lara.vehicle; the cart's own number is kept for
	// the room change below, which used to pass that -1 on.
	const int16_t cart_number = lara.vehicle;
	item = &items[cart_number];
	cart = (CARTINFO*)item->data;
	DoUserInput(item, l, cart);
	if (cart->Flags & 0x10)
		MoveCart(item, l, cart);
	// The ride, one line a frame (log 1172): the bank is the track's sideways
	// slope (mine_cart_alignment), z_rot minus the turn's own lean in
	// item_flags[0]; |z_rot| > 4096 tips the cart over on the next frame.
	if (mc_debug())
		fprintf(stderr, "MINECART: RIDE gc=%u pos=(%d,%d,%d) room=%d yrot=%d xrot=%d zrot=%d lean=%d bank=%d speed=%d Speed=%d grad=%d yvel=%d flags=0x%x state=%d anim=%d hp=%d head=%d cam=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)item->pos.x_pos, (int32_t)item->pos.y_pos, (int32_t)item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)item->pos.y_rot, (int32_t)item->pos.x_rot, (int32_t)item->pos.z_rot,
		        (int32_t)item->item_flags[0], (int32_t)(int16_t)(item->pos.z_rot - item->item_flags[0]), (int32_t)item->speed,
		        (int32_t)cart->Speed, (int32_t)cart->Gradient, (int32_t)cart->YVel, (uint32_t)cart->Flags,
		        (int32_t)l->current_anim_state, (int32_t)(l->anim_number - objects[mine_cart_slot_vehicle_anim].anim_index),
		        (int32_t)l->hit_points, (int32_t)lara.head_y_rot, (int32_t)camera.type);
	if (lara.vehicle != NO_ITEM) {
		l->pos.x_pos = item->pos.x_pos;
		l->pos.y_pos = item->pos.y_pos;
		l->pos.z_pos = item->pos.z_pos;
		l->pos.x_rot = item->pos.x_rot;
		l->pos.y_rot = item->pos.y_rot;
		l->pos.z_rot = item->pos.z_rot;
	}
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	if (room_number != item->room_number) {
		ItemNewRoom(cart_number, room_number);
		if (lara.vehicle != NO_ITEM)
			ItemNewRoom(lara.item_number, room_number);
	}
	TestTriggers(trigger_index, 1, 0);
	TestTriggers(trigger_index, 0, 0);
	if (!(cart->Flags & 0x80)) {
		camera.target_elevation = -8190;
		camera.target_distance = 2048;
	}

	return lara.vehicle != NO_ITEM;
}

// Re-seat Lara after a savegame restore.
void MineCartStart(ITEM_INFO* item, ITEM_INFO* l) {
	CARTINFO* cart = (CARTINFO*)item->data;
	lara.gun_status = LG_HANDS_BUSY;
	lara.hit_direction = -1;
	l->goal_anim_state = 4;
	l->current_anim_state = 4;
	l->anim_number = objects[mine_cart_slot_vehicle_anim].anim_index + 45;
	l->frame_number = anims[l->anim_number].frame_base;
	l->gravity_status = 0;
	item->anim_number = objects[mine_cart_slot_minecart].anim_index + (l->anim_number - objects[mine_cart_slot_vehicle_anim].anim_index);
	item->frame_number = l->frame_number + anims[item->anim_number].frame_base - anims[l->anim_number].frame_base;
	item->flags |= IFL_TRIGGERED;
	if (cart) {
		if (ng_restore_cart_item == (int16_t)(item - items)) {
			// Mid-ride save: restore the exact ride state (turn pivot/angle +
			// speed), so a save taken on a bend continues the turn instead of
			// driving straight into the wall.
			*cart = ng_restore_cart;
			ng_restore_cart_item = -1;
			item->speed = (int16_t)(cart->Speed >> 8);
		} else {
			cart->Flags = 0x10; // already armed and seated (fresh mount / no saved state)
			cart->Speed = 0;
			cart->YVel = 0;
			cart->Gradient = 0;
			cart->StopDelay = 1;
		}
	}
}

// The save bits of the three slots - see SAVEGAMES at the top. Bits: 1 position,
// 2 hit points, 4 flags, 8 animation (setup_mine_cart in FLEP's source).
static int16_t mine_cart_save_slot[3] = { -1, -1, -1 };   // cart, mapper, junction lever
#if T4P_LEGACY_SAVES
static uint8_t mine_cart_old_bits[3];                      // what the port had before log 1051
#endif
static const uint8_t MINE_CART_SAVE_BITS[3] = { 1 | 4 | 8, 1, 4 | 8 };

#if T4P_LEGACY_SAVES
static uint8_t MineCartPackSaveBits(const OBJECT_INFO* obj) {
	return (obj->save_position ? 1 : 0) | (obj->save_hitpoints ? 2 : 0) | (obj->save_flags ? 4 : 0) | (obj->save_anim ? 8 : 0);
}
#endif

// The setup calls this with false in every build: that is what gives the slots their bits.
void NGMineCartSlotsUsePre1051Bits(bool old) {
	for (int32_t i = 0; i < 3; i++) {
		if (mine_cart_save_slot[i] < 0)
			continue;
#if T4P_LEGACY_SAVES
		const uint8_t bits = old ? mine_cart_old_bits[i] : MINE_CART_SAVE_BITS[i];
#else
		(void)old;
		const uint8_t bits = MINE_CART_SAVE_BITS[i];
#endif
		OBJECT_INFO* obj = &objects[mine_cart_save_slot[i]];
		obj->save_position = (bits & 1) != 0;
		obj->save_hitpoints = (bits & 2) != 0;
		obj->save_flags = (bits & 4) != 0;
		obj->save_anim = (bits & 8) != 0;
	}
}

#if T4P_LEGACY_SAVES
bool NGMineCartSlotHasSaveBits(int16_t object_number) {
	for (int32_t i = 0; i < 3; i++) {
		if (mine_cart_save_slot[i] >= 0 && mine_cart_save_slot[i] == object_number)
			return true;
	}
	return false;
}
#endif

// A marker never leaves its place, so the position its record holds is the level's.
bool NGMineCartIsMapper(int16_t object_number) {
	return mine_cart_save_slot[1] >= 0 && mine_cart_save_slot[1] == object_number;
}

bool NGMineCartSaved(const ITEM_INFO* item) {
	return mine_cart_slot_minecart >= 0 && item->object_number == mine_cart_slot_minecart && objects[mine_cart_slot_minecart].save_flags;
}

// Called from InitialiseObjects. Activates the minecart for the current level if
// the FLEP Customize= configured one and the slots are loaded.
void MineCartSetup() {
	// reset active config
	mine_cart_slot_minecart = -1;
	mine_cart_slot_vehicle_anim = -1;
	mine_cart_slot_mapper = -1;
	mine_cart_slot_animating2 = -1;
	mine_cart_sfx_mine_cart_clunk_start = -1;
	mine_cart_sfx_quad_front_impact = -1;
	mine_cart_sfx_mine_cart_sreech_brake = -1;
	mine_cart_sfx_mine_cart_track_loop = -1;
	mine_cart_sfx_mine_cart_pully_loop = -1;
	for (int i = 0; i < 16; i++) {
		mine_cart_slot_rollingball[i] = -1;
		mine_cart_health[i] = MC_DEFAULT_HAZARD_HEALTH;
	}
	mine_cart_alignment = 0;
	ng_restore_cart_item = -1;   // drop any stale mid-ride restore state
	for (int32_t i = 0; i < 3; i++)
		mine_cart_save_slot[i] = -1;

	int32_t level = gfCurrentLevel;
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	MineCartLevelConfig* c = &mc_level_config[level];
	if (!c->configured)
		return;
	if (c->minecart < 0 || c->minecart >= NUMBER_OBJECTS || c->vehicle_anim < 0 || c->vehicle_anim >= NUMBER_OBJECTS ||
	        c->mapper < 0 || c->mapper >= NUMBER_OBJECTS)
		return;
	if (!objects[c->minecart].loaded || !objects[c->vehicle_anim].loaded || !objects[c->mapper].loaded)
		return;

	mine_cart_slot_minecart = c->minecart;
	mine_cart_slot_vehicle_anim = c->vehicle_anim;
	mine_cart_slot_mapper = c->mapper;
	// animating2 = the track-junction switches. Throwing one (Lara reaches out,
	// CartToBaddieCollision flips it) must reach ITEM_DEACTIVATED under
	// SwitchControl so its SWITCH floordata trigger fires: that trigger runs an
	// NG TURN_IMMEDIATELY action that rotates the junction mapper marker ±90°, and
	// MoveCart then reads the marker's new facing and steers onto the branch (the
	// redirect is level floordata, not code; RE'd from patches.dll + the .tr4).
	// Save-safe: the stock ANIMATING setup already gave slot 430 save_flags/anim,
	// so swapping its control to SwitchControl changes no item-stream layout.
	mine_cart_slot_animating2 = c->animating2;
	if (mine_cart_slot_animating2 >= 0 && mine_cart_slot_animating2 < NUMBER_OBJECTS && objects[mine_cart_slot_animating2].loaded) {
		objects[mine_cart_slot_animating2].control = SwitchControl;
		// The junction-lever slot must have a collision routine, because
		// CartToBaddieCollision only *considers* an item for the reach-throw when
		// objects[slot].collision != null (it uses it as a "solid object" gate).
		// The generic ANIMATING1..12 setup already hands slot 430 an ObjectCollision
		// (coldinside's lever), but christmastrees/jinglehellrock/violentnight use
		// NEW_SLOT6 (507), a custom slot outside that range whose collision stays
		// null - so the cart never saw the lever and the switch could never be
		// thrown (Lara reached, but the item was skipped). Give it the same
		// ObjectCollision the ANIMATING levers get. Save-neutral: the collision
		// pointer is not part of the savegame stream (unlike save_flags).
		if (!objects[mine_cart_slot_animating2].collision)
			objects[mine_cart_slot_animating2].collision = ObjectCollision;
		if (T4P_GETENV("T4P_DEBUG_MINECART"))
			fprintf(stderr, "MINECART: animating2 slot=%d loaded=%d collision=%p control=%p\n",
			        (int32_t)mine_cart_slot_animating2, (int32_t)objects[mine_cart_slot_animating2].loaded,
			        (void*)objects[mine_cart_slot_animating2].collision, (void*)objects[mine_cart_slot_animating2].control);
	} else {
		mine_cart_slot_animating2 = -1;
	}
	mine_cart_sfx_mine_cart_clunk_start = c->sfx_clunk;
	mine_cart_sfx_quad_front_impact = c->sfx_impact;
	mine_cart_sfx_mine_cart_sreech_brake = c->sfx_brake;
	mine_cart_sfx_mine_cart_track_loop = c->sfx_track;
	mine_cart_sfx_mine_cart_pully_loop = c->sfx_pully;
	if (c->hazards_initialised) {
		for (int i = 0; i < 16; i++) {
			mine_cart_slot_rollingball[i] = c->rollingball[i];
			mine_cart_health[i] = c->rollingball_health[i];
		}
	}

	mine_cart_alignment = c->alignment;

	// Cart model: solid + mountable. control is 0 - the ride is driven from
	// lara.cpp (LaraControl) while lara.vehicle is the cart, like the jeep/bike.
	OBJECT_INFO* obj = &objects[mine_cart_slot_minecart];
	obj->initialise = MineCartInitialise;
	obj->collision = MineCartCollision;
	obj->control = nullptr;

	// Mapper markers: invisible, non-colliding; initialise flags each one.
	obj = &objects[mine_cart_slot_mapper];
	obj->initialise = MineCartMapperInitialise;
	obj->collision = nullptr;
	obj->control = nullptr;
	obj->draw_routine = nullptr;

	const int16_t save_slots[3] = { mine_cart_slot_minecart, mine_cart_slot_mapper, mine_cart_slot_animating2 };
	for (int32_t i = 0; i < 3; i++) {
		mine_cart_save_slot[i] = save_slots[i];
#if T4P_LEGACY_SAVES
		mine_cart_old_bits[i] = save_slots[i] >= 0 ? MineCartPackSaveBits(&objects[save_slots[i]]) : 0;
#endif
	}
	NGMineCartSlotsUsePre1051Bits(false);

	if (T4P_GETENV("T4P_DEBUG_MINECART"))
		fprintf(stderr, "MINECART: setup level %d - cart=%d anim=%d mapper=%d hazards[%d] sfx=%d/%d/%d/%d/%d\n",
		        level, mine_cart_slot_minecart, mine_cart_slot_vehicle_anim, mine_cart_slot_mapper, (int32_t)mine_cart_slot_rollingball[0],
		        mine_cart_sfx_mine_cart_clunk_start, mine_cart_sfx_quad_front_impact, mine_cart_sfx_mine_cart_sreech_brake,
		        mine_cart_sfx_mine_cart_track_loop, mine_cart_sfx_mine_cart_pully_loop);
}

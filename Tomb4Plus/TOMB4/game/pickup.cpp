#include "../tomb4/pch.h"
#include "pickup.h"
#include "lara_states.h"
#include "collide.h"
#include "items.h"
#include "health.h"
#include "objects.h"
#include "newinv.h"
#include "control.h"
#include "draw.h"
#include "camera.h"
#include "../specific/input.h"
#include "larafire.h"
#include "laraflar.h"
#include "flmtorch.h"
#include "lara.h"
#include "../tomb4/tomb4.h"
#include "deltapak.h"
#include "../specific/3dmath.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"   // NG_STATIC_OCB_SCALE
#include "trng/trng_akyvmix.h"   // NGAkyVMix01UseDisabled (log 1302)

int32_t NumRPickups;
int16_t RPickups[MAX_RPICKUPS];
int8_t KeyTriggerActive = 0;

static int16_t SarcophagusBounds[12] = { -512, 512, -100, 100, -512, 0, -1820, 1820, -5460, 5460, 0, 0 };
static int16_t KeyHoleBounds[12] = { -256, 256, 0, 0, 0, 412, -1820, 1820, -5460, 5460, -1820, 1820 };
static int16_t HiddenPickUpBounds[12] = { -256, 256, -100, 100, -800, -256, -1820, 1820, -5460, 5460, 0, 0 };
static int16_t CrowbarPickUpBounds[12] = { -256, 256, -100, 100, 200, 512, -1820, 1820, -5460, 5460, 0, 0 };
static int16_t PlinthPickUpBounds[12] = { -256, 256, -640, 640, -511, 0, -1820, 1820, -5460, 5460, 0, 0 };
static int16_t PickUpBounds[12] = { -256, 256, -200, 200, -256, 256, -1820, 1820, 0, 0, 0, 0 };
static int16_t PickUpBoundsUW[12] = { -512, 512, -512, 512, -512, 512, -8190, 8190, -8190, 8190, -8190, 8190 };
static int16_t PuzzleBounds[12] = { 0, 0, -256, 256, 0, 0, -1820, 1820, -5460, 5460, -1820, 1820 };
static PHD_VECTOR  SarcophagusPos = { 0, 0, -300 };
static PHD_VECTOR KeyHolePosition = { 0, 0, 362 };
static PHD_VECTOR HiddenPickUpPosition = { 0, 0, -690 };
static PHD_VECTOR CrowbarPickUpPosition = { 0, 0, 215 };
static PHD_VECTOR PlinthPickUpPosition = { 0, 0, -460 };
static PHD_VECTOR PickUpPosition = { 0, 0, -100 };
static PHD_VECTOR PickUpPositionUW = { 0, -200, -350 };

// Lara's place and pose against the window above. While she is on all fours or crouches
// her lean with the slope does not count (log 1042): in the original she is level there,
// and the stock window allows ten degrees of pitch and no roll at all - leaning, she
// could pick nothing up on a slope.
static int16_t* GetPickUpBounds();
static int32_t TestLaraAtPickUp(ITEM_INFO* item, ITEM_INFO* l) {
	if (!tomb4.crawltilt || (l->current_anim_state != AS_ALL4S && l->current_anim_state != AS_DUCK))
		return TestLaraPosition(GetPickUpBounds(), item, l);

	const int16_t x_rot = l->pos.x_rot, z_rot = l->pos.z_rot;
	l->pos.x_rot = 0;
	l->pos.z_rot = 0;
	const int32_t at = TestLaraPosition(GetPickUpBounds(), item, l);
	l->pos.x_rot = x_rot;
	l->pos.z_rot = z_rot;
	return at;
}

// PickUpBounds as the game's FLEP image has them (patch 332 widens the x/z
// rotation window so a crawl-tilted Lara still passes), else the stock table.
static int16_t* GetPickUpBounds() {
	NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	return flep->pickup_bounds_patched ? flep->pickup_bounds : PickUpBounds;
}

// Plugin_FlexiblePatcher's AlignCrawlPickupPosition (thunk 0x9100EB), the crawl
// pickup's alignment: with patch 332 the item takes Lara's x/z tilt while she is
// aligned to it. The restore writes the item's original X rotation into z_rot -
// the plugin's own slip, kept; PickUpCollision restores all three rotations on
// its way out anyway.
static void AlignCrawlPickupPosition(PHD_VECTOR* pos, ITEM_INFO* item, ITEM_INFO* l) {
	const bool tilt = NGFlepExePatches()->pickup_bounds_patched;
	int16_t xrot = 0, zrot = 0;

	if (tilt) {
		xrot = item->pos.x_rot;
		zrot = item->pos.x_rot;
		item->pos.x_rot = l->pos.x_rot;
		item->pos.z_rot = l->pos.z_rot;
	}

	AlignLaraPosition(pos, item, l);

	if (tilt) {
		item->pos.x_rot = xrot;
		item->pos.z_rot = zrot;
	}
}

// AddDisplayPickup for a pickup Lara collects - and, with FLEP's stack pickup
// (FlexiblePatcher patch 228, routine 0x84BDE0), every other pickup lying with it:
// same room, within +-radius on x/z and +-128 on y, collidable as a pickup, not a
// flare or a torch, no OCB 0x102, still inactive. Each is shown, then made
// invisible (OCB 0xC0) or killed, exactly as the item Lara reached for.
static void AddDisplayPickupStack(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	const int32_t r = NGFlepExePatches()->stack_pickup_radius;

	AddDisplayPickup(item->object_number);

	if (!r || item->trigger_flags & 0x102)
		return;

	for (int16_t i = room[item->room_number].item_number, next; i != NO_ITEM; i = next) {
		ITEM_INFO* other = &items[i];
		next = other->next_item;

		if (other == item ||
		        other->pos.x_pos < item->pos.x_pos - r || other->pos.x_pos > item->pos.x_pos + r ||
		        other->pos.z_pos < item->pos.z_pos - r || other->pos.z_pos > item->pos.z_pos + r ||
		        other->pos.y_pos < item->pos.y_pos - 128 || other->pos.y_pos > item->pos.y_pos + 128 ||
		        objects[other->object_number].collision != PickUpCollision ||
		        other->object_number == BURNING_TORCH_ITEM || other->object_number == FLARE_ITEM ||
		        other->trigger_flags & 0x102 || other->status != ITEM_INACTIVE)
			continue;

		AddDisplayPickup(other->object_number);

		if (other->trigger_flags & 0xC0) {
			other->item_flags[3] = 1;
			other->flags |= IFL_TRIGGERED;
			other->status = ITEM_INVISIBLE;
		} else
			KillItem(i);
	}
}

void SarcophagusCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	ITEM_INFO* pickup;
	int16_t pickup_num;

	item = &items[item_number];

	// T4P_DEBUG_SARCOPHAGUS_TRACE=<item index> - print every gate of the search
	// (ACTION held, item idle, Lara stopped in the breath anim, hands empty),
	// then TestLaraPosition itself, then - at the frame-113 reveal - every
	// candidate pickup the room walk considered.
	//
	// Written for the TRBiohazard level 3 "cupboard does nothing" report, where
	// every gate passed and only test=0 remained: Lara was standing flush
	// against the locker, 134 units INSIDE the near edge of SarcophagusBounds'
	// z window. "ACTION does nothing" has two very different causes - a gate
	// that never opens, and a position test that never passes - and this
	// separates them in one run.
	if (const char* dbg_st = T4P_GETENV("T4P_DEBUG_SARCOPHAGUS_TRACE")) {
		if (atoi(dbg_st) == item_number) {
			static int32_t dbg_last = -99;
			int32_t gate = (!!(input & IN_ACTION)) | ((item->status != ITEM_ACTIVE) << 1) |
			               ((l->current_anim_state == AS_STOP) << 2) | ((l->anim_number == LARA_ANIM_BREATH) << 3) |
			               ((lara.gun_status == LG_NO_ARMS) << 4) | ((!!lara.IsMoving) << 5);
			int32_t test = TestLaraPosition(SarcophagusBounds, item, l);
			const int32_t dbg_key = gate | (test << 8) | (item->status << 16);
			if (dbg_key != dbg_last) {
				fprintf(stderr, "SARCOTRACE: item=%d gate=%#x (action=%d notactive=%d stop=%d breath=%d noarms=%d moving=%d) "
				        "lara=(%d,%d,%d) yrot=%d item=(%d,%d,%d) yrot=%d status=%d test=%d anim=%d frm=%d\n",
				        item_number, gate, !!(input & IN_ACTION), item->status != ITEM_ACTIVE,
				        l->current_anim_state == AS_STOP, l->anim_number == LARA_ANIM_BREATH,
				        lara.gun_status == LG_NO_ARMS, !!lara.IsMoving,
				        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->pos.y_rot,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
				        item->status, test, l->anim_number, l->frame_number - anims[l->anim_number].frame_base);
				fflush(stderr);
				dbg_last = dbg_key;
			}
		}
	}

	if (input & IN_ACTION && item->status != ITEM_ACTIVE && !NGAkyVMix01UseDisabled(item) && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH &&
	        lara.gun_status == LG_NO_ARMS || lara.IsMoving && lara.GeneralPtr == item_number) {
		if (TestLaraPosition(SarcophagusBounds, item, l)) {
			if (MoveLaraPosition(&SarcophagusPos, item, l)) {
				l->anim_number = LARA_ANIM_SARCOPHAGUS;
				l->frame_number = anims[LARA_ANIM_SARCOPHAGUS].frame_base;
				l->current_anim_state = AS_CONTROLLED;
				item->flags |= IFL_CODEBITS;
				item->status = ITEM_ACTIVE;
				AddActiveItem(item_number);
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.gun_status = LG_HANDS_BUSY;
			} else
				lara.GeneralPtr = item_number;
		} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
			lara.IsMoving = 0;
			lara.gun_status = LG_NO_ARMS;
		}
	} else if (l->anim_number == LARA_ANIM_SARCOPHAGUS && l->frame_number == anims[LARA_ANIM_SARCOPHAGUS].frame_base + 113 &&
	           (item->status == ITEM_ACTIVE || !NGFlepExePatches()->sarcophagus_own_frame)) {
		// Log 739: the exe tests only LARA's frame (0x457D8E), so every
		// sarcophagus whose collision runs that frame hands out its pickups -
		// the stock bug FLEP's "Fix Sarcophagus pickups" removes by testing the
		// sarcophagus's OWN animation frame instead. ABC carries that patch.
		// The two guards of log 290 (this sarcophagus must be the ACTIVE one; a
		// pickup is handed out once) were written for ABC before the patch was
		// known, have the patch's effect and were play-tested, so they stand in
		// for it - and apply with the patch only. A game without it gets the
		// exe's behaviour.
		//
		// (Log 290:) Reveal ONLY the sarcophagus Lara actually opened. This collision runs
		// for every sarcophagus in range, and the frame-113 gate keys on LARA's
		// animation, not on which one she is searching - so without the
		// item->status == ITEM_ACTIVE guard (set the moment a search starts, on
		// this sarcophagus alone) a single search revealed the contents of every
		// nearby sarcophagus too, in a room of six giving the same key/medipack/
		// floppy from any of them. `item_flags[3]` guards against handing over a
		// pickup a second time: the co-located pickups start ITEM_INVISIBLE
		// (hidden in the cupboard), so status cannot distinguish taken from
		// waiting - the search sets item_flags[3] = 1 when it takes one.
		for (pickup_num = room[item->room_number].item_number; pickup_num != NO_ITEM; pickup_num = pickup->next_item) {
			pickup = &items[pickup_num];

			if (T4P_GETENV("T4P_DEBUG_SARCOPHAGUS_TRACE") || T4P_GETENV("T4P_DEBUG_SARCOPHAGUS")) {
				fprintf(stderr, "SARCOSCAN: sarco=%d cand=%d obj=%d pos=(%d,%d,%d) status=%d flags3=%d isPickUpColl=%d\n",
				        item_number, pickup_num, pickup->object_number,
				        pickup->pos.x_pos, pickup->pos.y_pos, pickup->pos.z_pos, pickup->status,
				        (int32_t)pickup->item_flags[3],
				        (int32_t)(objects[pickup->object_number].collision == PickUpCollision));
				fflush(stderr);
			}
			if (item != pickup && item->pos.x_pos == pickup->pos.x_pos && item->pos.z_pos == pickup->pos.z_pos) {
				if (objects[pickup->object_number].collision == PickUpCollision &&
				        (pickup->item_flags[3] != 1 || !NGFlepExePatches()->sarcophagus_own_frame)) {
					if (T4P_GETENV("T4P_DEBUG_SARCOPHAGUS")) {
						fprintf(stderr, "SARCO: gc=%u sarco item %d (%d,%d,%d) reveals pickup %d obj %d (%d,%d,%d)\n",
						        (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
						        pickup_num, pickup->object_number, pickup->pos.x_pos, pickup->pos.y_pos, pickup->pos.z_pos);
						fflush(stderr);
					}
					AddDisplayPickup(pickup->object_number);
					pickup->item_flags[3] = 1;
					pickup->status = ITEM_INVISIBLE;
				}
			}
		}
	} else
		ObjectCollision(item_number, l, coll);
}

// The keypad of T4Larson's TREP games stands on the keyhole's numbers (0x4ADBBC, 0x4ADBD4; log 1300).
int32_t KeyHoleReached(ITEM_INFO* item, ITEM_INFO* l) { return TestLaraPosition(KeyHoleBounds, item, l); }
int32_t KeyHoleWalkTo(ITEM_INFO* item, ITEM_INFO* l) { return MoveLaraPosition(&KeyHolePosition, item, l); }

void KeyHoleCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int16_t key, hole;

	item = &items[item_number];

	if ((input & IN_ACTION || GLOBAL_inventoryitemchosen != NO_ITEM) && !BinocularRange && lara.gun_status == LG_NO_ARMS &&
	        l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH || lara.IsMoving && lara.GeneralPtr == item_number) {
		key = int16_t(GLOBAL_inventoryitemchosen - KEY_ITEM1);
		hole = item->object_number - KEY_HOLE1;

		if (TestLaraPosition(KeyHoleBounds, item, l)) {
			if (!lara.IsMoving) {
				// Any status: a lock that has had its key takes no second one (0x4575A7
				// `test [edi+15EAh], 6`; the decomp asked for INVISIBLE only - log 1054).
				if (item->status != ITEM_INACTIVE)
					return;

				if (GLOBAL_inventoryitemchosen == NO_ITEM) {
					if (have_i_got_object(hole + KEY_ITEM1))
						GLOBAL_enterinventory = hole + KEY_ITEM1;

					return;
				}

				if (key != hole)
					return;
			}

			if (MoveLaraPosition(&KeyHolePosition, item, l)) {
				remove_inventory_item(hole + KEY_ITEM1);
				l->anim_number = LARA_ANIM_USEKEY;
				l->frame_number = anims[l->anim_number].frame_base;
				l->current_anim_state = AS_USEKEY;
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.gun_status = LG_HANDS_BUSY;
				item->status = ITEM_ACTIVE;
			} else
				lara.GeneralPtr = item_number;

			GLOBAL_inventoryitemchosen = NO_ITEM;
		} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
			lara.IsMoving = 0;
			lara.gun_status = LG_NO_ARMS;
		}
	} else if (item->object_number <= KEY_HOLE6)
		ObjectCollision(item_number, l, coll);
}

void PuzzleDoneCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	if (items[item_num].trigger_flags != 999)
		ObjectCollision(item_num, l, coll);
}

void PuzzleDone(ITEM_INFO* item, int16_t item_number) {
	item->object_number += 12;
	item->anim_number = objects[item->object_number].anim_index;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = anims[item->anim_number].current_anim_state;
	item->goal_anim_state = item->current_anim_state;
	item->required_anim_state = 0;
	AddActiveItem(item_number);
	item->flags |= IFL_CODEBITS;
	item->status = ITEM_ACTIVE;
}

void AnimatingPickUp(int16_t item_number) {
	if ((items[item_number].trigger_flags & 0x3F) == 2)
		AnimateItem(&items[item_number]);
}

int16_t* FindPlinth(ITEM_INFO* item) {
	ITEM_INFO* plinth;
	ROOM_INFO* r;
	MESH_INFO* mesh;
	int16_t* p;
	int16_t* o;
	int32_t i;
	int16_t item_num;

	o = 0;
	r = &room[item->room_number];
	mesh = r->mesh;

	for (i = r->num_meshes; i > 0; i--) {
		if (mesh->Flags & 1 && item->pos.x_pos == mesh->x && item->pos.z_pos == mesh->z) {
			p = GetBestFrame(item);
			o = &static_objects[mesh->static_number].x_minc;

			// TRNG (patch 0x120 at 0x457402, 1.3.0.7 0x100d9dd9): a static scaled by its OCB is
			// a pedestal of its scaled size - tested and handed back so (log 1060).
			if (mesh->Flags & NG_STATIC_OCB_SCALE) {
				static int16_t scaled[6];
				const int32_t units = mesh->Flags & NG_STATIC_OCB_SCALE_MASK;

				if (units > 0 && units != NG_STATIC_OCB_SCALE_IDENTITY) {
					for (int32_t b = 0; b < 6; b++)
						scaled[b] = (int16_t)(((int32_t)o[b] * units) / NG_STATIC_OCB_SCALE_IDENTITY);

					o = scaled;
				}
			}

			if (p[0] <= o[1] && p[1] >= o[0] && p[4] <= o[5] && p[5] >= o[4] && (o[0] || o[1]))
				break;
		}

		mesh++;
	}

	if (i)
		return o;

	item_num = r->item_number;

	while (1) {
		plinth = &items[item_num];

		if (item != plinth && objects[plinth->object_number].collision != PickUpCollision &&
		        item->pos.x_pos == plinth->pos.x_pos && item->pos.y_pos <= plinth->pos.y_pos && item->pos.z_pos == plinth->pos.z_pos)
			break;

		item_num = plinth->next_item;

		if (item_num == NO_ITEM)
			return 0;
	}

	return GetBestFrame(&items[item_num]);
}

int32_t KeyTrigger(int16_t item_num) {
	ITEM_INFO* item;
	int32_t oldkey;

	item = &items[item_num];

	if ((item->status != ITEM_ACTIVE || lara.gun_status == LG_HANDS_BUSY) && (!KeyTriggerActive || lara.gun_status != LG_HANDS_BUSY))
		return -1;

	oldkey = KeyTriggerActive;

	if (!KeyTriggerActive)
		item->status = ITEM_DEACTIVATED;

	KeyTriggerActive = 0;
	return oldkey;
}

int32_t PickupTrigger(int16_t item_num) {
	ITEM_INFO* item;

	item = &items[item_num];

	if (item->flags & IFL_CLEARBODY || item->status != ITEM_INVISIBLE || item->item_flags[3] != 1 || item->trigger_flags & 128)
		return 0;

	KillItem(item_num);
	return 1;
}

void RegeneratePickups() {
	ITEM_INFO* item;
	int16_t* ammo;
	int16_t objnum;

	for (int32_t i = 0; i < NumRPickups; i++) {
		item = &items[RPickups[i]];

		if (item->status == ITEM_INVISIBLE) {
			objnum = item->object_number;

			if (objnum >= CROSSBOW_AMMO1_ITEM && objnum <= CROSSBOW_AMMO3_ITEM) {
				ammo = &lara.num_crossbow_ammo1;

				if (!ammo[objnum - CROSSBOW_AMMO1_ITEM])
					item->status = ITEM_INACTIVE;
			} else if (objnum >= GRENADE_GUN_AMMO1_ITEM && objnum <= GRENADE_GUN_AMMO3_ITEM) {
				ammo = &lara.num_grenade_ammo1;

				if (!ammo[objnum - GRENADE_GUN_AMMO1_ITEM])
					item->status = ITEM_INACTIVE;
			} else if (objnum >= SHOTGUN_AMMO1_ITEM && objnum <= SHOTGUN_AMMO2_ITEM) {
				ammo = &lara.num_shotgun_ammo1;

				if (!ammo[objnum - SHOTGUN_AMMO1_ITEM])
					item->status = ITEM_INACTIVE;
			} else if (objnum == SIXSHOOTER_AMMO_ITEM) {
				ammo = &lara.num_revolver_ammo;

				if (!*ammo)
					item->status = ITEM_INACTIVE;
			} else if (objnum == UZI_AMMO_ITEM && NGFlepExePatches()->regenerating_uzi_ammo) {   // FLEP's, 0x84D120 (log 1322)
				if (!lara.num_uzi_ammo)
					item->status = ITEM_INACTIVE;
			}
		}
	}
}

void PickUpCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	ITEM_INFO* itemme;
	int16_t* bounds;
	int32_t flag;
	int16_t rotx, roty, rotz, ocb;

	item = &items[item_number];

	if (item->status == ITEM_INVISIBLE || (item->object_number == CLOCKWORK_BEETLE && item->item_flags[0] == 1 && item->item_flags[2] != 5) ||
	        (item->object_number == FLARE_ITEM && lara.gun_type == WEAPON_FLARE))
		return;

	rotx = item->pos.x_rot;
	roty = item->pos.y_rot;
	rotz = item->pos.z_rot;
	ocb = item->trigger_flags & 0x3F;
	item->pos.y_rot = l->pos.y_rot;
	item->pos.z_rot = 0;

	if (lara.water_status == LW_ABOVE_WATER || lara.water_status == LW_WADE) {
		if ((input & IN_ACTION || (GLOBAL_inventoryitemchosen != NO_ITEM && ocb == 2)) && !BinocularRange &&
		        ((l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && lara.gun_status == LG_NO_ARMS) ||
		         (l->current_anim_state == AS_DUCK && l->anim_number == LARA_ANIM_DUCKBREATHE && lara.gun_status == LG_NO_ARMS) ||
		         (l->current_anim_state == AS_ALL4S && l->anim_number == LARA_ANIM_ALL4S)) || lara.IsMoving && lara.GeneralPtr == item_number) {
			flag = 0;
			item->pos.x_rot = 0;

			switch (ocb) {
				case 1:
					item->pos.y_rot = roty;

					if (!lara.IsDucked && TestLaraPosition(HiddenPickUpBounds, item, l)) {
						if (MoveLaraPosition(&HiddenPickUpPosition, item, l)) {
							l->anim_number = LARA_ANIM_HIDDENPICKUP;
							l->current_anim_state = AS_HIDDENPICKUP;
							flag = 1;
						}

						lara.GeneralPtr = item_number;
					} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
						lara.IsMoving = 0;
						lara.gun_status = LG_NO_ARMS;
					}

					break;

				case 2:
					item->pos.y_rot = roty;

					if (!lara.IsDucked && TestLaraPosition(CrowbarPickUpBounds, item, l)) {
						if (!lara.IsMoving) {
							if (GLOBAL_inventoryitemchosen == NO_ITEM) {
								if (have_i_got_object(CROWBAR_ITEM))
									GLOBAL_enterinventory = CROWBAR_ITEM;

								break;
							}

							if (GLOBAL_inventoryitemchosen != CROWBAR_ITEM)
								break;

							GLOBAL_inventoryitemchosen = NO_ITEM;
						}

						if (MoveLaraPosition(&CrowbarPickUpPosition, item, l)) {
							l->anim_number = LARA_ANIM_CROWBAR;
							l->current_anim_state = AS_PICKUP;
							item->status = ITEM_ACTIVE;
							AddActiveItem(item_number);
							AnimateItem(item);
							flag = 1;
						}

						lara.GeneralPtr = item_number;
					} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
						lara.IsMoving = 0;
						lara.gun_status = LG_NO_ARMS;
					}

					break;

				case 3:
				case 4:
					bounds = FindPlinth(item);

					if (bounds) {
						PlinthPickUpBounds[0] = bounds[0];
						PlinthPickUpBounds[1] = bounds[1];
						PlinthPickUpBounds[5] = bounds[5] + 320;
						PlinthPickUpPosition.z = -200 - bounds[5];
					}

					PlinthPickUpBounds[3] = int16_t(l->pos.y_pos - item->pos.y_pos + 100);
					// FLEP "Fix pedestal pickup bug" (0x45702A, log 742): a cap, 1024.
					if (NGFlepExePatches()->plinth_reach_cap && PlinthPickUpBounds[3] >= NGFlepExePatches()->plinth_reach_cap)
						PlinthPickUpBounds[3] = NGFlepExePatches()->plinth_reach_cap;

					if (TestLaraPosition(PlinthPickUpBounds, item, l) && !lara.IsDucked) {
						if (item->pos.y_pos == l->pos.y_pos)
							PlinthPickUpPosition.y = 0;
						else
							PlinthPickUpPosition.y = l->pos.y_pos - item->pos.y_pos;

						if (MoveLaraPosition(&PlinthPickUpPosition, item, l)) {
							if (ocb == 3)
								l->anim_number = LARA_ANIM_PLINTHHI;
							else
								l->anim_number = LARA_ANIM_PLINTHLO;

							l->current_anim_state = AS_PICKUP;
							flag = 1;
						}

						lara.GeneralPtr = item_number;
					} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
						lara.IsMoving = 0;
						lara.gun_status = LG_NO_ARMS;
					}

					break;

				default:

					if (TestLaraAtPickUp(item, l)) {
						PickUpPosition.y = l->pos.y_pos - item->pos.y_pos;

						if (l->current_anim_state == AS_DUCK) {
							AlignLaraPosition(&PickUpPosition, item, l);

							if (item->object_number == FLARE_ITEM) {
								l->anim_number = LARA_ANIM_DUCKPICKUPF;
								l->current_anim_state = AS_FLAREPICKUP;
							} else {
								l->anim_number = LARA_ANIM_DUCKPICKUP;
								l->current_anim_state = AS_PICKUP;
							}

							flag = 1;
						} else if (l->current_anim_state == AS_ALL4S) {
							// FLEP crawl pickup (0x457101): anything but a flare or a
							// torch is picked up without leaving the crawl.
							const int16_t crawl_anim = NGFlepExePatches()->crawl_pickup_anim;

							const bool crawl_all_items = NGFlepExePatches()->crawl_pickup_all_items;

							if (crawl_anim > 0 && (crawl_all_items || (item->object_number != FLARE_ITEM && item->object_number != BURNING_TORCH_ITEM))) {
								const int16_t x_rot = l->pos.x_rot, z_rot = l->pos.z_rot;

								if (crawl_all_items)
									AlignLaraPosition(&PickUpPosition, item, l);
								else
									AlignCrawlPickupPosition(&PickUpPosition, item, l);

								if (tomb4.crawltilt) {   // she keeps her lean (log 1042; lara_default_col goes on with it)
									l->pos.x_rot = x_rot;
									l->pos.z_rot = z_rot;
								}

								l->anim_number = crawl_anim;
								l->current_anim_state = AS_PICKUP;
								flag = 1;
							} else
								l->goal_anim_state = AS_DUCK;
						}
						else if (MoveLaraPosition(&PickUpPosition, item, l)) {
							if (item->object_number == FLARE_ITEM) {
								l->anim_number = LARA_ANIM_PICKUPF;
								l->current_anim_state = AS_FLAREPICKUP;
							} else {
								l->anim_number = LARA_ANIM_PICKUP;
								l->current_anim_state = AS_PICKUP;
							}

							flag = 1;
						}

						lara.GeneralPtr = item_number;
					} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
						lara.IsMoving = 0;
						lara.gun_status = LG_NO_ARMS;
					}

					break;
			}

			if (flag) {
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				l->frame_number = anims[l->anim_number].frame_base;
				lara.IsMoving = 0;
				lara.gun_status = LG_HANDS_BUSY;
			}
		} else if (lara.GeneralPtr == item_number && (l->current_anim_state == AS_PICKUP || l->current_anim_state == AS_HIDDENPICKUP)) {
			if (l->frame_number == anims[LARA_ANIM_PICKUP].frame_base + 15 ||
			        l->frame_number == anims[LARA_ANIM_DUCKPICKUP].frame_base + 22 ||
			        l->frame_number == anims[LARA_ANIM_DUCKPICKUP].frame_base + 20 ||
			        l->frame_number == anims[LARA_ANIM_PLINTHLO].frame_base + 29 ||
			        l->frame_number == anims[LARA_ANIM_PLINTHHI].frame_base + 45 ||
			        l->frame_number == anims[LARA_ANIM_HIDDENPICKUP].frame_base + 42 ||
			        (l->anim_number == LARA_ANIM_CROWBAR && l->frame_number == anims[LARA_ANIM_CROWBAR].frame_base + 123) ||
			        NGFlepIsCrawlPickupFrame(l->frame_number)) {
				if (item->object_number == BURNING_TORCH_ITEM) {
					AddDisplayPickup(BURNING_TORCH_ITEM);
					GetFlameTorch();
					lara.LitTorch = item->item_flags[3] & 1;
					KillItem(item_number);
				} else {
					if (item->object_number != FLARE_ITEM) {
						AddDisplayPickupStack(item_number);

						if (item->trigger_flags & 0x100) {
							for (int32_t i = 0; i < level_items; i++) {
								itemme = &items[i];

								if (itemme->object_number == item->object_number)
									KillItem(i);
							}
						}
					}

					if (!(item->trigger_flags & 0xC0))
						KillItem(item_number);
					else {
						item->item_flags[3] = 1;
						item->flags |= IFL_TRIGGERED;
						item->status = ITEM_INVISIBLE;
					}
				}
			}
		} else if (lara.GeneralPtr == item_number && l->current_anim_state == AS_FLAREPICKUP) {
			if ((l->anim_number == LARA_ANIM_DUCKPICKUPF && l->frame_number == anims[LARA_ANIM_DUCKPICKUPF].frame_base + 22) ||
			        l->frame_number == anims[LARA_ANIM_PICKUPF].frame_base + 58) {
				lara.request_gun_type = WEAPON_FLARE;
				lara.gun_type = WEAPON_FLARE;
				InitialiseNewWeapon();
				lara.gun_status = LG_FLARE;
				lara.flare_age = (int16_t)(size_t(item->data) & 0x7FFF);
				KillItem(item_number);
			}
		}
	} else if (lara.water_status == LW_UNDERWATER) {
		item->pos.x_rot = -4550;

		if (input & IN_ACTION && item->object_number != BURNING_TORCH_ITEM && l->current_anim_state == AS_TREAD &&
		        lara.gun_status == LG_NO_ARMS && TestLaraPosition(PickUpBoundsUW, item, l) ||
		        lara.IsMoving && lara.GeneralPtr == item_number) {
			if (TestLaraPosition(PickUpBoundsUW, item, l)) {
				if (MoveLaraPosition(&PickUpPositionUW, item, l)) {
					if (item->object_number == FLARE_ITEM) {
						l->anim_number = LARA_ANIM_PICKUPF_UW;
						l->current_anim_state = AS_FLAREPICKUP;
						l->fallspeed = 0;
					} else {
						l->anim_number = LARA_ANIM_PICKUP_UW;
						l->current_anim_state = AS_PICKUP;
					}

					l->goal_anim_state = AS_TREAD;
					l->frame_number = anims[l->anim_number].frame_base;
					lara.IsMoving = 0;
					lara.gun_status = LG_HANDS_BUSY;
				}

				lara.GeneralPtr = item_number;
			} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
				lara.IsMoving = 0;
				lara.gun_status = LG_NO_ARMS;
			}
		} else if (lara.GeneralPtr == item_number && l->current_anim_state == AS_PICKUP &&
		           l->frame_number == anims[LARA_ANIM_PICKUP_UW].frame_base + 18) {
			AddDisplayPickupStack(item_number);

			if (!(item->trigger_flags & 0xC0))
				KillItem(item_number);
			else {
				item->item_flags[3] = 1;
				item->flags |= IFL_TRIGGERED;
				item->status = ITEM_INVISIBLE;
			}
		} else if (lara.GeneralPtr == item_number && l->current_anim_state == AS_FLAREPICKUP &&
		           l->frame_number == anims[LARA_ANIM_PICKUPF_UW].frame_base + 20) {
			lara.request_gun_type = WEAPON_FLARE;
			lara.gun_type = WEAPON_FLARE;
			InitialiseNewWeapon();
			lara.gun_status = LG_FLARE;
			lara.flare_age = (int16_t)(size_t(item->data) & 0x7FFF);
			draw_flare_meshes();
			KillItem(item_number);
		}
	}

	item->pos.x_rot = rotx;
	item->pos.y_rot = roty;
	item->pos.z_rot = rotz;
}

void PuzzleHoleCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	int16_t* bounds;
	int32_t PuzzleType, hole, puzzle;
	int16_t yrot;

	PuzzleType = 0;
	item = &items[item_num];

	if (item->trigger_flags < 0)
		PuzzleType = 1;
	else if (item->trigger_flags > 1024)
		PuzzleType = 2;
	else if (item->trigger_flags && item->trigger_flags != 999)
		PuzzleType = 3;

	// T4P_DEBUG_PUZZLEHOLE=<item_num>|-1 - "why won't Lara place this puzzle item?"
	// (the receptacle/pedestal sibling of T4P_DEBUG_LARA_STATE's switch-arc case).
	// One line per frame with the gate inputs, then (once inside the outer gate)
	// a second line with the resolved PuzzleBounds, item/Lara position+rotation,
	// and TestLaraPosition's verdict - the rotation arc (bounds[8..9], default
	// +/-5460 = 30 deg around item->pos.y_rot) is checked BEFORE position and is
	// the one a "she's standing right there" report usually trips.
	if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_PUZZLEHOLE")) {
		if (atoi(dbg_spec) == item_num || atoi(dbg_spec) == -1) {
			int32_t dbg_hole = item->object_number - PUZZLE_HOLE1;
			fprintf(stderr, "PUZZLEHOLE: gc=%u item=%d type=%d trigflags=%d action=%d chosen=%d binoc=%d gun_status=%d anim_state=%d(want %d) anim=%d(want %d) ismoving=%d genptr=%d hole=%d wants=%d have_it=%d\n",
			        (uint32_t)GlobalCounter, item_num, PuzzleType, item->trigger_flags,
			        (input & IN_ACTION) != 0, (int32_t)GLOBAL_inventoryitemchosen, BinocularRange,
			        lara.gun_status, l->current_anim_state, AS_STOP, l->anim_number, LARA_ANIM_BREATH,
			        lara.IsMoving, lara.GeneralPtr, dbg_hole, dbg_hole + PUZZLE_ITEM1,
			        have_i_got_object(int16_t(dbg_hole + PUZZLE_ITEM1)));
			fflush(stderr);
		}
	}

	if (((input & IN_ACTION || GLOBAL_inventoryitemchosen != NO_ITEM) &&
	        (!BinocularRange && lara.gun_status == LG_NO_ARMS && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH)) ||
	        (lara.IsMoving && lara.GeneralPtr == item_num)) {
		bounds = GetBoundsAccurate(item);
		yrot = item->pos.y_rot;
		PuzzleBounds[0] = bounds[0] - CLICK_SIZE;
		PuzzleBounds[1] = bounds[1] + CLICK_SIZE;
		PuzzleBounds[4] = bounds[4] - CLICK_SIZE;
		PuzzleBounds[5] = bounds[5] + CLICK_SIZE;

		if (PuzzleType == 2) {
			PuzzleBounds[0] -= BLOCK_SIZE;
			PuzzleBounds[1] += BLOCK_SIZE;
			PuzzleBounds[4] -= BLOCK_SIZE;
			PuzzleBounds[5] += BLOCK_SIZE;
			item->pos.y_rot = l->pos.y_rot;
		}

		if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_PUZZLEHOLE")) {
			if (atoi(dbg_spec) == item_num || atoi(dbg_spec) == -1) {
				int32_t test = TestLaraPosition(PuzzleBounds, item, l);
				fprintf(stderr, "PUZZLEHOLE: gc=%u item=%d bounds=[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d] "
				        "item_pos=(%d,%d,%d) item_rot=(%d,%d,%d) lara_pos=(%d,%d,%d) lara_rot=(%d,%d,%d) test=%d\n",
				        (uint32_t)GlobalCounter, item_num,
				        PuzzleBounds[0], PuzzleBounds[1], PuzzleBounds[2], PuzzleBounds[3],
				        PuzzleBounds[4], PuzzleBounds[5], PuzzleBounds[6], PuzzleBounds[7],
				        PuzzleBounds[8], PuzzleBounds[9], PuzzleBounds[10], PuzzleBounds[11],
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
				        item->pos.x_rot, item->pos.y_rot, item->pos.z_rot,
				        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos,
				        l->pos.x_rot, l->pos.y_rot, l->pos.z_rot, test);
				fflush(stderr);
			}
		}

		if (TestLaraPosition(PuzzleBounds, item, l)) {
			pos.x = 0;
			pos.y = 0;
			pos.z = 0;
			hole = item->object_number - PUZZLE_HOLE1;
			puzzle = GLOBAL_inventoryitemchosen - PUZZLE_ITEM1;

			if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_PUZZLEHOLE")) {
				if (atoi(dbg_spec) == item_num || atoi(dbg_spec) == -1) {
					fprintf(stderr, "PUZZLEHOLE: gc=%u item=%d INSIDE bounds, hole=%d wants_puzzleitem=%d have_it=%d chosen=%d\n",
					        (uint32_t)GlobalCounter, item_num, hole, hole + PUZZLE_ITEM1,
					        have_i_got_object(int16_t(hole + PUZZLE_ITEM1)), (int32_t)GLOBAL_inventoryitemchosen);
					fflush(stderr);
				}
			}

			if (!lara.IsMoving) {
				if (GLOBAL_inventoryitemchosen == NO_ITEM) {
					if (have_i_got_object(int16_t(hole + PUZZLE_ITEM1)))
						GLOBAL_enterinventory = hole + PUZZLE_ITEM1;

					item->pos.y_rot = yrot;
					return;
				}

				if (puzzle != hole) {
					item->pos.y_rot = yrot;
					return;
				}
			}

			pos.z = bounds[4] - 100;

			if ((PuzzleType == 2 && item->trigger_flags != 1036) || MoveLaraPosition(&pos, item, l)) {
				remove_inventory_item(int16_t(hole + PUZZLE_ITEM1));

				if (PuzzleType == 1) {
					l->anim_number = -item->trigger_flags;
					l->current_anim_state = AS_CONTROLLED;

					if (l->anim_number != 423)
						PuzzleDone(item, item_num);
				} else if (PuzzleType == 2) {
					cutseq_num = item->trigger_flags - 1024;
					PuzzleDone(item, item_num);
				} else {
					l->anim_number = LARA_ANIM_USEPUZZLE;
					l->current_anim_state = AS_USEPUZZLE;
					item->item_flags[0] = 1;
				}

				l->frame_number = anims[l->anim_number].frame_base;
				lara.IsMoving = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.gun_status = LG_HANDS_BUSY;
				item->flags |= IFL_TRIGGERED;
			}

			lara.GeneralPtr = item_num;
			GLOBAL_inventoryitemchosen = NO_ITEM;
		} else if (lara.IsMoving && lara.GeneralPtr == item_num) {
			lara.IsMoving = 0;
			lara.gun_status = LG_NO_ARMS;
		}

		item->pos.y_rot = yrot;
	} else {
		if (lara.GeneralPtr == item_num && l->current_anim_state == AS_USEPUZZLE &&
		        l->frame_number == anims[LARA_ANIM_USEPUZZLE].frame_base + 80 && item->item_flags[0]) {
			if (PuzzleType == 3)
				l->item_flags[0] = item->trigger_flags;
			else
				l->item_flags[0] = 0;

			PuzzleDone(item, item_num);
			item->item_flags[0] = 0;
		} else if (lara.GeneralPtr == item_num && l->current_anim_state == AS_CONTROLLED &&
		           l->anim_number == 423 && l->frame_number == anims[423].frame_base + 180)
			PuzzleDone(item, item_num);
		else if (l->current_anim_state != AS_CONTROLLED && PuzzleType != 2)
			ObjectCollision(item_num, l, coll);
	}
}

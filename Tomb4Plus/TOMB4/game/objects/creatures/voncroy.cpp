#include "../../../tomb4/pch.h"
#include "voncroy.h"
#include "../../camera.h"
#include "../../../specific/3dmath.h"
#include "../../control.h"
#include "../../lara_states.h"
#include "../../../specific/audio.h"
#include "../../tomb4fx.h"
#include "../../objects.h"
#include "../../items.h"
#include "../../../specific/function_stubs.h"
#include "../../box.h"
#include "../../lot.h"
#include "../../effects.h"
#include "../../switch.h"
#include "../../spotcam.h"
#include "../../../specific/input.h"
#include "../../lara.h"
#include "../../savegame.h"
#include "../../../specific/file.h"
#include "../../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../trng/trng_flep_patches.h"

static BITE_INFO voncroy_hit = { 0, 35, 130, 18 };

static uint8_t VonCroyCutIndices[68] = {	//indices in VonCroyCutscenes depending on lara.locationPad
	1, 2, 255, 0, 3, 255, 0, 4, 0, 0, 0, 0, 5, 6, 0, 0, 0, 255, 0, 0, 7, 0, 255, 255, 0, 8, 0, 255, 255, 255, 255, 255, 255, 255,
	9, 0, 10, 255, 255, 255, 255, 255, 255, 0, 255, 255, 0, 0, 11, 12, 255, 255, 255, 0, 255, 255, 0, 0, 13, 14, 255, 0, 0, 0, 0, 0, 0, 0
};

static VonCroyCutData VonCroyCutscenes[15] = {
	{ {256, -386, 256}, {0, 0, 0}, 0x20050 },
	{ {8845, 453, 83931}, {0, 0, 0}, 0x40000 },
	{ {0, -1024, 0}, {0, 0, 0}, 0x20000 },
	{ {17435, 2500, 61472}, {0, 0, 0}, 0x40000 },
	{ {30199, 1029, 51933}, {0, 0, 0}, 0x60000 },
	{ {38047, 468, 52008}, {27190, 1280, 60752}, 0xC0000 },
	{ {37130, 314, 61563}, {41883, -1291, 59413}, 0xC0000 },
	{ {55203, -3083, 53155}, {0, 0, 0}, 0x40000 },
	{ {60944, 601, 50535}, {62163, -432, 47405}, 0xC0000 },
	{ {94354, 366, 65718}, {92461, -432, 60717}, 0xC0000 },
	{ {94567, -2081, 63235}, {0, 0, 0}, 0x60000 },
	{ {79376, 219, 30345}, {0, 0, 0}, 0x40000 },
	{ {78067, -3375, 36470}, {0, 0, 0}, 0x40000 },
	{ {72648, 195, 41947}, {0, 0, 0}, 0x40000 },
	{ {66935, -3372, 40726}, {0, 0, 0}, 0x40000 }
};

static int16_t VonCroyCutTracks[61] = {	// the exe's 61 words at 0x4AB440 (log 1147)
	31, 62, -1, 30, 24, -1, 17, 44, 1, 46, 3, 11, 10, 45, 13, 4, 39, -1, 67, 34, 61, -1, -1, -1, 70, 28, -1, -1, -1, -1, -1, -1,
	-1, -1, 68, 26, 43, -1, -1, -1, -1, -1, -1, 37, -1, -1, 36, 21, 25, 23, -1, -1, -1, 38, -1, -1, 36, 21, 25, 23, -1
};

uint8_t VonCroyCutFlags[MAX_VONCROY_FLAGS];	//flags cut played
int8_t bVoncroyCutScene;

// The three tables above are tomb4's own level 1 written into the exe: the
// index is Von Croy's AI-node counter (item_flags[3]) or the number of the
// "Lara location" pad she last stood on, and nothing in the exe tests either
// against the table - a custom level whose numbers pass the end reads and WRITES
// whatever lies behind the arrays. Outside the tables there is no track, the
// cut counts as played, and nothing is recorded (review round 2, entry 20).
// Log 1147: the exe's track table (0x4AB440) and pad table (0x4AB4BC) have 61
// entries each, pads 0-60; the 62nd track word is alignment padding (0, so
// pad 61 would play track 0), the pad table's 7 padding bytes are the zeros at
// 61-67 above, and the cut-played flags (0x7FE180) are 64 bytes followed by
// other globals (0x7FE1C0 on). No installed game numbers past 29 (The Cursed
// Conundrum's last route point) and none uses the pad flipeffect 45, so the
// pad is -128 from Lara's first frame on - the reads past the end are never reached.
static int16_t VonCroyTrackAt(int32_t location) {
	return (location >= 0 && location < (int32_t)(sizeof(VonCroyCutTracks) / sizeof(VonCroyCutTracks[0]))) ?
	       VonCroyCutTracks[location] : (int16_t)-1;
}

static bool VonCroyCutPlayed(int32_t location) {
	return (location >= 0 && location < MAX_VONCROY_FLAGS) ? VonCroyCutFlags[location] != 0 : true;
}

static void VonCroySetCutPlayed(int32_t location) {
	if (location >= 0 && location < MAX_VONCROY_FLAGS) {
		VonCroyCutFlags[location] = 1;
	}
}

static PHD_VECTOR actualCameraPos;
static PHD_VECTOR actualCameraTarget;
static int32_t actualFOV;
static int32_t actualRoomNumber;

void SetCutSceneCamera(ITEM_INFO* item) {
	VonCroyCutData* cut;
	int32_t f;

	bVoncroyCutScene = 1;
	camera.old_type = FIXED_CAMERA;
	camera.type = CHASE_CAMERA;
	camera.speed = 1;
	CalculateCamera();
	actualCameraTarget.x = camera.target.x;
	actualCameraTarget.y = camera.target.y;
	actualCameraTarget.z = camera.target.z;
	actualFOV = CurrentFov;
	actualRoomNumber = camera.pos.room_number;
	camera.underwater = 0;
	actualCameraPos.x = camera.pos.x;
	actualCameraPos.y = camera.pos.y;
	actualCameraPos.z = camera.pos.z;
	// Pads without a cut hold 255 in the index table, and the pad number
	// itself can lie outside it: an empty record leaves the camera where it is.
	static VonCroyCutData no_cut = { {0, 0, 0}, {0, 0, 0}, 0 };
	const int32_t pad = lara.locationPad;
	const int32_t cut_index = (pad >= 0 && pad < (int32_t)sizeof(VonCroyCutIndices)) ? VonCroyCutIndices[pad] : 255;
	cut = cut_index < (int32_t)(sizeof(VonCroyCutscenes) / sizeof(VonCroyCutscenes[0])) ? &VonCroyCutscenes[cut_index] : &no_cut;
	f = cut->f;

	if (f & 0xFFFF)
		AlterFOV(DEGREES_TO_ROTATION((f & 0xFFFF)));

	if (f & 0x40000) {
		camera.pos.x = cut->CameraPos.x;
		camera.pos.y = cut->CameraPos.y;
		camera.pos.z = cut->CameraPos.z;
	} else {
		camera.pos.x += cut->CameraPos.x;
		camera.pos.y += cut->CameraPos.y;
		camera.pos.z += cut->CameraPos.z;
	}

	if (f & 0x80000) {
		camera.target.x = cut->CameraTarget.x;
		camera.target.y = cut->CameraTarget.y;
		camera.target.z = cut->CameraTarget.z;
	} else {
		camera.target.x += cut->CameraTarget.x;
		camera.target.y += cut->CameraTarget.y;
		camera.target.z += cut->CameraTarget.z;
	}

	if (f & 0x20000) {
		camera.target.x = item->pos.x_pos;
		camera.target.y = item->pos.y_pos - CLICK_SIZE;
		camera.target.z = item->pos.z_pos;
	}

	if (IsRoomOutside(camera.pos.x, camera.pos.y, camera.pos.z) == -2) {
		camera.pos.x = actualCameraPos.x;
		camera.pos.y = actualCameraPos.y;
		camera.pos.z = actualCameraPos.z;
		camera.pos.room_number = (int16_t)actualRoomNumber;
	} else
		camera.pos.room_number = IsRoomOutsideNo;

	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);
}

void ClearCutSceneCamera() {
	camera.pos.x = actualCameraPos.x;
	camera.pos.y = actualCameraPos.y;
	camera.pos.z = actualCameraPos.z;
	camera.target.x = actualCameraTarget.x;
	camera.target.y = actualCameraTarget.y;
	camera.target.z = actualCameraTarget.z;
	camera.pos.room_number = (int16_t)actualRoomNumber;
	camera.speed = 1;
	camera.old_type = FIXED_CAMERA;
	camera.type = CHASE_CAMERA;
	bVoncroyCutScene = 0;
	AlterFOV((int16_t)actualFOV);
}

void GetAIEnemy(CREATURE_INFO* info, int32_t tfl) {
	AIOBJECT* ai;

	for (int32_t i = 0; i < nAIObjects; i++) {
		ai = &AIObjects[i];

		if (ai->trigger_flags == tfl && ai->room_number != 255) {
			info->enemy = &info->ai_target;
			info->ai_target.object_number = ai->object_number;
			info->ai_target.room_number = ai->room_number;
			info->ai_target.pos.x_pos = ai->x;
			info->ai_target.pos.y_pos = ai->y;
			info->ai_target.pos.z_pos = ai->z;
			info->ai_target.pos.y_rot = ai->y_rot;
			info->ai_target.flags = ai->flags;
			info->ai_target.trigger_flags = ai->trigger_flags;
			info->ai_target.box_number = ai->box_number;

			if (!(info->ai_target.flags & IFL_TRIGGERED)) {
				info->ai_target.pos.x_pos += (256 * phd_sin(info->ai_target.pos.y_rot)) >> W2V_SHIFT;
				info->ai_target.pos.z_pos += (256 * phd_cos(info->ai_target.pos.y_rot)) >> W2V_SHIFT;
			}
		}
	}
}

void DoVonCroyCutscene(ITEM_INFO* item, CREATURE_INFO* info) {
	FLOOR_INFO* floor;
	int32_t h;
	int16_t ang, room_number;

	if (lara.locationPad != 8 && lara.locationPad != 15)
		item->item_flags[3] = lara.locationPad;

	if (lara.locationPad == 20 && lara_item->current_anim_state != AS_SURFTREAD)
		return;

	item->pos.z_rot = 0;

	if (item->item_flags[3] == 8 || item->item_flags[3] == 15) {
		if (lara_item->current_anim_state == AS_HANG || lara_item->current_anim_state == AS_HANGLEFT || lara_item->current_anim_state == AS_HANGRIGHT) {
			S_CDPlay(VonCroyTrackAt(item->item_flags[3]), 0);
			VonCroySetCutPlayed(item->item_flags[3]);
			item->item_flags[2] = 2;
		}

		AnimateItem(item);
		return;
	}

	switch (item->trigger_flags) {
		case 0:
			SetFadeClip(24, 1);
			//empty func call here
			ScreenFading = 1;
			dScreenFade = 255;
			ScreenFade = 255;
			ScreenFadeSpeed = 16;
			ScreenFadeBack = 0;
			ScreenFadedOut = 1;
			bDisableLaraControl = 1;
			item->trigger_flags++;
			input = 0;

			if (item->item_flags[3] == 14) {
				item->anim_number = objects[VON_CROY].anim_index + 43;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 27;
				item->goal_anim_state = 30;
			} else {
				item->anim_number = objects[VON_CROY].anim_index + 4;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 1;
				item->goal_anim_state = 1;
			}

			GetAIEnemy(info, lara.locationPad);
			// No AI node carries this pad's number: the exe reads through NULL
			// here. He plays the cut where he stands (review round 2, entry 20).
			if (info->enemy) {
				item->pos.x_pos = info->enemy->pos.x_pos;
				item->pos.y_pos = info->enemy->pos.y_pos;
				item->pos.z_pos = info->enemy->pos.z_pos;
			}
			ang = (int16_t)phd_atan(lara_item->pos.z_pos - item->pos.z_pos, lara_item->pos.x_pos - item->pos.x_pos);

			if (item->item_flags[3] == 14 || item->item_flags[3] == 3) {
				if (info->enemy)
					item->pos.y_rot = info->enemy->pos.y_rot;
				info->LOT.is_jumping = true;
				info->maximum_turn = 0;
			} else if (item->item_flags[3] == 43 || item->item_flags[3] == 53) {
				info->maximum_turn = 0;
				item->pos.y_rot = -0x6000;
			} else
				item->pos.y_rot = ang;

			IsRoomOutsideNo = -1;
			IsRoomOutside(item->pos.x_pos, item->pos.y_pos - QUARTER_CLICK_SIZE, item->pos.z_pos);

			if (IsRoomOutsideNo != item->room_number && IsRoomOutsideNo != -1)
				ItemNewRoom(int16_t(item - items), IsRoomOutsideNo);

			lara_item->pos.y_rot = ang + 0x8000;

			if (lara_item->current_anim_state != AS_SURFTREAD) {
				room_number = lara_item->room_number;
				floor = GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, &room_number);
				h = GetHeight(floor, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
				lara_item->pos.y_pos = h;
				lara_item->anim_number = LARA_ANIM_STOP;
				lara_item->frame_number = anims[LARA_ANIM_STOP].frame_base;
				lara_item->current_anim_state = AS_STOP;
				lara_item->goal_anim_state = AS_STOP;
				lara_item->speed = 0;
				lara_item->fallspeed = 0;
				lara_item->gravity_status = 0;
			}

			break;

		case 1:

			if (ScreenFadedOut) {
				SetCutSceneCamera(item);
				ScreenFading = 0;
				SetScreenFadeIn(16);
				item->trigger_flags++;
				S_StartSyncedAudio(VonCroyTrackAt(item->item_flags[3]));
			}

			break;

		case 2:

			if (input & IN_LOOK && item->item_flags[3] != 43 && item->item_flags[3] != 53) {
				item->meshswap_meshbits &= ~0x8000;
				item->trigger_flags = 3;

				if (item->item_flags[3] != 14)
					item->goal_anim_state = 1;
			} else {
				if (LegacyTrack != VonCroyTrackAt(item->item_flags[3]))
					item->trigger_flags = 3;

				if (item->current_anim_state == 1) {
					if (info->enemy && info->enemy->flags == 36)
						item->goal_anim_state = 11;
					else
						item->goal_anim_state = GetRandomControl() % 3 + 8;
				} else if (item->current_anim_state != 27) {
					if (info->enemy && info->enemy->flags == 36)
						info->enemy->flags = 255;

					item->goal_anim_state = 1;
				}
			}

			break;

		case 3:
			ClearCutSceneCamera();
			S_CDStop();
			S_CDPlay(CurrentAtmosphere, 1);
			IsAtmospherePlaying = true;
			bDisableLaraControl = 0;
			SetFadeClip(0, 1);
			item->trigger_flags = 0;
			VonCroySetCutPlayed(item->item_flags[3]);
			ang = info->enemy ? info->enemy->pos.y_rot - item->pos.y_rot : 0;	// the exe has no test

			if (ang > 0x400)
				item->required_anim_state = 22;
			else if (ang < -0x400)
				item->required_anim_state = 35;

			item->goal_anim_state = 1;
			item->item_flags[2] = 2;
			break;
	};

	AnimateItem(item);

	if (item->current_anim_state == 11) {
		if (item->frame_number == anims[item->anim_number].frame_base + 32)
			item->meshswap_meshbits |= 0x8000;
		else if (item->frame_number == anims[item->anim_number].frame_base + 216)
			item->meshswap_meshbits &= ~0x8000;
	}
}

void InitialiseVoncroy(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	InitialiseCreature(item_number);
	item->anim_number = objects[VON_CROY].anim_index + 11;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = 6;
	item->goal_anim_state = 6;
	item->meshswap_meshbits = 0x40080;
	memset(VonCroyCutFlags, 0, MAX_VONCROY_FLAGS);
}

// Log 1146 - Von Croy without a node. Both controls read his node through the pointer
// GetAITarget leaves in `enemy`. It is NULL for one frame whenever he had none and finds
// none for his current number (item_flags[3]): the first frame after his AI slot is set up
// (InitialiseSlot - his first frame, or a slot taken back from a farther creature), after a
// load that did not bring his node back, and the frame after he passes his last node (`ifl3`
// clears it at the bottom). The exe tests the pointer at a few sites only (0x419490: EBX at
// 0x419CD4, 0x41A31F, 0x41A357, 0x41A47A; 0x41ADA0: EDI against EBP at 0x41B134, 0x41B680,
// 0x41B6B4, 0x41B890) - the `enemy &&` / `oEnemy &&` kept below - and reads through NULL
// everywhere else, an access violation on Windows as here. At those sites the port reads
// Lara instead: CreatureAIInfo writes her into the same pointer in the same frame (its own
// `if (!enemy) enemy = lara_item`), this frame's AI info describes her, and from the next
// frame on the routine reads her there itself - so the result is what the original does one
// frame later. A copy of the node's position or facing into Von Croy (a jump onto the node's
// spot) is left out instead: with no node he stays where he stands, as DoVonCroyCutscene's
// own guards already do. The exe's NULL tests and every other site are unchanged.
//
// T4P_DEBUG_VONCROY_DROP_NODE="<gc>[,<gc>...]" drops his node at those GlobalCounter frames
// before GetAITarget, as InitialiseSlot does, and then prints a line each time a control
// reads Lara in its place - the way to reach that frame headlessly in any state.
static void VonCroyDebugDropNode(int16_t item_number, CREATURE_INFO* VonCroy, const char* routine) {
	const char* frames = T4P_GETENV("T4P_DEBUG_VONCROY_DROP_NODE");
	static const char* last_routine = NULL;

	if (!frames)
		return;

	if (routine != last_routine) {
		fprintf(stderr, "VONCROY: gc=%u item=%d runs %s\n", (uint32_t)GlobalCounter, (int32_t)item_number, routine);
		last_routine = routine;
	}

	for (const char* q = frames; q; q = (q = strchr(q, ',')) ? q + 1 : NULL) {
		if ((uint32_t)strtoul(q, NULL, 0) == (uint32_t)GlobalCounter) {
			fprintf(stderr, "VONCROY: gc=%u item=%d state=%d iflags3=%d: node dropped (was %s)\n",
			        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)items[item_number].current_anim_state,
			        (int32_t)items[item_number].item_flags[3],
			        !VonCroy->enemy ? "none" : VonCroy->enemy == lara_item ? "Lara" : VonCroy->enemy == &VonCroy->ai_target ? "his node" : "an item");
			VonCroy->enemy = NULL;
			return;
		}
	}
}

static ITEM_INFO* VonCroyEnemyOrLara(int16_t item_number, ITEM_INFO* enemy) {
	if (enemy)
		return enemy;

	if (T4P_GETENV("T4P_DEBUG_VONCROY_DROP_NODE"))
		fprintf(stderr, "VONCROY: gc=%u item=%d state=%d goal=%d iflags2=%d iflags3=%d: no node - Lara read in its place\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)items[item_number].current_anim_state,
		        (int32_t)items[item_number].goal_anim_state, (int32_t)items[item_number].item_flags[2],
		        (int32_t)items[item_number].item_flags[3]);

	return lara_item;
}

void VoncroyRaceControl(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* oEnemy;
	CREATURE_INFO* VonCroy;
	FLOOR_INFO* floor;
	AI_INFO info;
	int32_t Xoffset, Zoffset, x, y, z, nearheight, midheight, farheight, dx, dz, distance, ahead = 0, iAngle, h, c;
	int16_t tilt, angle, torso_x, torso_y, head, room_number, jump_ahead, long_jump_ahead, ifl3;

	if (!CreatureActive(item_number))
		return;

	item = &items[item_number];
	VonCroy = (CREATURE_INFO*)item->data;
	tilt = 0;
	angle = 0;
	head = 0;
	torso_x = 0;
	torso_y = 0;
	ifl3 = 0;
	room_number = item->room_number;
	Xoffset = 808 * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
	Zoffset = 808 * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
	x = item->pos.x_pos + Xoffset;
	y = item->pos.y_pos;
	z = item->pos.z_pos + Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	nearheight = GetHeight(floor, x, y, z);
	room_number = item->room_number;
	x += Xoffset;
	z += Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	midheight = GetHeight(floor, x, y, z);
	room_number = item->room_number;
	x += Xoffset;
	z += Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	farheight = GetHeight(floor, x, y, z);

	if (y >= nearheight - (CLICK_SIZE + HALF_CLICK_SIZE) || y >= midheight + CLICK_SIZE || y <= midheight - CLICK_SIZE)
		jump_ahead = 0;
	else
		jump_ahead = 1;

	if (y >= nearheight - (CLICK_SIZE + HALF_CLICK_SIZE) || y >= midheight - (CLICK_SIZE + HALF_CLICK_SIZE) || y >= farheight + CLICK_SIZE || y <= farheight - CLICK_SIZE)
		long_jump_ahead = 0;
	else
		long_jump_ahead = 1;

	// FLEP "Fix hurt Von Croy bug" (stub behind 0x41AF2E, log 743).
	if (NGFlepExePatches()->voncroy_never_hurt) {
		item->ai_bits = FOLLOW;
		VonCroy->hurt_by_lara = 0;
	}

	VonCroyDebugDropNode(item_number, VonCroy, "VoncroyRaceControl (0x41ADA0)");
	GetAITarget(VonCroy);
	oEnemy = VonCroy->enemy;

	if (item->anim_number == objects[VON_CROY].anim_index + 36 || item->anim_number == objects[VON_CROY].anim_index + 52) {
		item->pos.x_pos += Xoffset;
		item->pos.z_pos += Zoffset;
		room_number = item->room_number;
		GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &item->room_number);

		if (item->frame_number == anims[item->anim_number].frame_base + 1)
			CreateZone(item);

		CreatureAIInfo(item, &info);
		item->room_number = room_number;
		item->pos.z_pos -= Zoffset;
		item->pos.x_pos -= Xoffset;
	} else
		CreatureAIInfo(item, &info);

	GetCreatureMood(item, &info, true);
	CreatureMood(item, &info, true);

	// Log 1146: where the exe reads oEnemy (EDI) untested, a NULL one reads as Lara -
	// see VonCroyEnemyOrLara above.
	auto node = [&]() { return VonCroyEnemyOrLara(item_number, oEnemy); };

	if (VonCroy->enemy == lara_item) {
		iAngle = info.angle;
		distance = info.distance;
	} else {
		dx = lara_item->pos.x_pos - item->pos.x_pos;
		dz = lara_item->pos.z_pos - item->pos.z_pos;
		iAngle = int16_t(phd_atan(dz, dx) - item->pos.y_rot);   // 16 bits, as the exe (0x41B04A, log 1054)

		if (iAngle > -FRONT_ARC && iAngle < FRONT_ARC)
			ahead = 1;
		else
			ahead = 0;

		distance = SQUARE(dx) + SQUARE(dz);
	}

	angle = CreatureTurn(item, VonCroy->maximum_turn);

	// A "talking head" block used to stand here: while track 80 played under a
	// flyby it swapped Von Croy's and Lara's head meshes for the speech heads,
	// and otherwise wrote Lara's plain head and Von Croy's first-seen head mesh
	// back EVERY frame. tomb4.exe has none of it - its routine (0x41ADA0) goes
	// from CreatureTurn (0x41B08E) straight to the state switch (0x41B0B5),
	// calls GetRandomControl nowhere, and the block's frame numbers (565, 705,
	// 927, 580, 693) occur nowhere in the program. It undid any head mesh swap
	// while a Von Croy was active and kept a mesh pointer in a function-static
	// that belonged to the first level it ran in. Removed in log 722 (review
	// round 2, entry 6).

	switch (item->current_anim_state) {
		case 1:
			VonCroy->LOT.is_jumping = false;
			VonCroy->LOT.is_monkeying = false;
			VonCroy->flags = 0;
			VonCroy->maximum_turn = 0;
			head = info.angle >> 1;

			if (info.ahead) {
				torso_x = info.x_angle >> 1;
				torso_y = info.angle >> 1;
			}

			if (lara.location < item->item_flags[3] || LegacyTrack == 80 && (LegacyTrackFlag == 6 || LegacyTrackFlag == 5)) {
				item->goal_anim_state = 1;
				break;
			}

			if (VonCroy->reached_goal) {
				// The exe's condition (0x41B134): `(oEnemy && flags && C) || D`, so a true
				// `lara.location > item_flags[3]` (D) enters with no node and the exe's switch
				// reads through NULL. reached_goal with no node needs a load that did not bring
				// the node back (savegame.cpp rebuilds it). Until log 1146 the port tested
				// oEnemy around the whole condition; now the switch reads Lara, as at every
				// other untested site (VonCroyEnemyOrLara). The pit-jump lives in `case 12`.
				if (oEnemy && oEnemy->flags && (distance < 0x900000 || !objects[BAT].loaded) || lara.location > item->item_flags[3]) {
					if (item->item_flags[2] != 6)
						item->item_flags[2] = 0;

					switch (node()->flags) {
						case 0:
						case 32:
							ifl3 = -1;
							break;

						case 2:
							item->current_anim_state = 29;
							item->anim_number = objects[VON_CROY].anim_index + 37;
							item->frame_number = anims[item->anim_number].frame_base;
							if (oEnemy)   // log 1146: no node, no jump onto it
								item->pos = oEnemy->pos;
							ifl3 = 1;
							break;

						case 4:
							item->current_anim_state = 26;
							item->anim_number = objects[VON_CROY].anim_index + 36;
							item->frame_number = anims[item->anim_number].frame_base;
							VonCroy->LOT.is_jumping = true;
							if (oEnemy)   // log 1146: no node, no jump onto it
								item->pos = oEnemy->pos;
							ifl3 = 1;
							break;

						case 6:

							if (lara.location > item->item_flags[3])
								ifl3 = 1;
							else if (item->meshswap_meshbits & 0x40080)
								item->goal_anim_state = 6;
							else
								item->goal_anim_state = 31;

							break;

						case 8:

							if (lara.location > item->item_flags[3])
								ifl3 = 1;
							else
								item->goal_anim_state = 20;

							break;

						case 10:

							if (lara.location > item->item_flags[3])
								ifl3 = 1;
							else
								item->goal_anim_state = 7;

							break;

						// No case 12 here: the aligned jump over a pit (0x419EAC) is the LEVEL-1 control's,
						// 0x419490, VoncroyControl below. The exe's table for this routine (0x41BD2C) sends
						// 12 to the default. It stood here from 2026-08 to log 1057 for Another Bloody
						// Christmas, whose exe uses the level-1 control everywhere (log 743).
						case 34:

							if (lara.location > item->item_flags[3])
								ifl3 = 2;
							else
								item->goal_anim_state = 32;

							break;

						case 36:

							if (lara.location > item->item_flags[3])
								ifl3 = 1;
							else
								item->goal_anim_state = 11;

							break;

						case 40:

							if (item->item_flags[2] == 6)
								item->goal_anim_state = 3;
							else {
								item->goal_anim_state = 34;
								if (oEnemy)   // log 1146: no node, no jump onto it
									item->pos = oEnemy->pos;
							}

							break;
					}
				} else
					ifl3 = 1;
			} else if (jump_ahead || long_jump_ahead) {
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 22;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 15;

				if (long_jump_ahead)
					item->goal_anim_state = 16;
				else
					item->goal_anim_state = 15;

				VonCroy->LOT.is_jumping = true;
			} else if (VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536)
					item->goal_anim_state = 4;
				else
					item->goal_anim_state = 2;
			} else if (oEnemy != lara_item || info.distance > 0x64000)
				item->goal_anim_state = 2;

			break;

		case 2:
			VonCroy->LOT.is_jumping = false;
			VonCroy->LOT.is_monkeying = false;
			VonCroy->maximum_turn = DEGREES_TO_ROTATION(6);

			if (ahead)
				head = (int16_t)iAngle;
			else if (info.ahead)
				head = info.angle;

			if (!savegame.Level.Timer)
				savegame.Level.Timer = 1;

			if (lara.location < item->item_flags[3])
				item->goal_anim_state = 1;
			else if (jump_ahead || long_jump_ahead) {
				VonCroy->maximum_turn = 0;
				item->goal_anim_state = 1;
			} else if (VonCroy->monkey_ahead)
				item->goal_anim_state = 1;
			else if (!VonCroy->reached_goal) {
				if (info.distance < 0x64000 && node()->flags != 32)
					item->goal_anim_state = 1;
				else if (info.distance > 0x900000)
					item->goal_anim_state = 3;
			} else if (node()->flags == 32)
				ifl3 = -1;
			else
				item->goal_anim_state = 1;

			break;

		case 3:

			if (info.ahead)
				head = info.angle;

			if (item->frame_number == anims[item->anim_number].frame_base) {
				VonCroy->LOT.is_jumping = false;
				VonCroy->maximum_turn = DEGREES_TO_ROTATION(8);
			}

			tilt = angle >> 1;

			if (item->item_flags[2] == 6) {
				VonCroy->maximum_turn = 0;
				item->goal_anim_state = 16;
			} else if (lara.location < item->item_flags[3] || jump_ahead)
				item->goal_anim_state = 1;
			else if (long_jump_ahead) {
				VonCroy->maximum_turn = 0;
				item->goal_anim_state = 16;
			} else if (VonCroy->monkey_ahead)
				item->goal_anim_state = 1;
			else if (VonCroy->reached_goal) {
				if (node()->flags == 32)
					ifl3 = -1;
				else if (info.distance >= 0x4000)
					item->goal_anim_state = 1;
				else if (node()->flags == 40) {
					VonCroy->maximum_turn = 0;
					if (oEnemy)   // log 1146
						item->pos.y_rot = oEnemy->pos.y_rot;
					item->goal_anim_state = 16;
					item->item_flags[2] = 6;
				}
			} else if (info.distance < 0x64000 && node()->flags != 32 && node()->flags != 40)
				item->goal_anim_state = 1;

			break;

		case 4:
			VonCroy->maximum_turn = 0;

			if (item->box_number == VonCroy->LOT.target_box || !VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536)
					item->goal_anim_state = 1;
			} else
				item->goal_anim_state = 5;

			break;

		case 5:
			VonCroy->LOT.is_jumping = true;
			VonCroy->LOT.is_monkeying = true;
			VonCroy->maximum_turn = DEGREES_TO_ROTATION(6);

			if (item->box_number == VonCroy->LOT.target_box || !VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536)
					item->goal_anim_state = 4;
			}

			break;

		case 6:

			if (item->frame_number == anims[item->anim_number].frame_base + 28) {
				if (item->meshswap_meshbits & 0x40080)
					item->meshswap_meshbits &= ~0x40080;
				else
					item->meshswap_meshbits |= 0x40080;
			}

			break;

		case 15:

			if (item->anim_number == objects[VON_CROY].anim_index + 23)
				item->goal_anim_state = 3;

			break;

		case 16:

			if (item->anim_number == objects[VON_CROY].anim_index + 25 || item->frame_number > anims[item->anim_number].frame_base + 7)
				VonCroy->LOT.is_jumping = true;
			else if (jump_ahead)
				item->goal_anim_state = 15;
			else if (!objects[BAT].loaded)
				item->goal_anim_state = 3;

			if (item->item_flags[2] == 6)
				item->goal_anim_state = 33;

			break;

		case 20:

			if (item->frame_number == anims[item->anim_number].frame_base)
				if (oEnemy)   // log 1146: no node, no jump onto it
					item->pos = oEnemy->pos;
			else if (item->frame_number == anims[item->anim_number].frame_base + 120)
				ifl3 = -1;

			break;

		case 22:
		case 35:
			VonCroy->maximum_turn = 0;

			if (item->item_flags[2])
				CreatureYRot(&item->pos, node()->pos.y_rot - item->pos.y_rot, HALF_BLOCK_SIZE);
			else
				CreatureYRot(&item->pos, (int16_t)iAngle, HALF_BLOCK_SIZE);

			break;

		case 31:

			if (info.ahead) {
				head = info.angle >> 1;
				torso_y = info.angle >> 1;
				torso_x = info.x_angle >> 1;
			}

			VonCroy->maximum_turn = 0;

			if (abs(info.angle) < DEGREES_TO_ROTATION(6))
				item->pos.y_rot += info.angle;
			else if (info.angle < 0)
				item->pos.y_rot -= DEGREES_TO_ROTATION(6);
			else
				item->pos.y_rot += DEGREES_TO_ROTATION(6);

			if (oEnemy && oEnemy->flags == 6 && item->frame_number > anims[item->anim_number].frame_base + 21)
				ifl3 = -1;
			else if (!VonCroy->flags && oEnemy) {
				if (item->frame_number > anims[item->anim_number].frame_base + 15 && item->frame_number < anims[item->anim_number].frame_base + 26) {
					if (abs(oEnemy->pos.x_pos - item->pos.x_pos) < HALF_BLOCK_SIZE &&
					        abs(oEnemy->pos.y_pos - item->pos.y_pos) <= HALF_BLOCK_SIZE &&
					        abs(oEnemy->pos.z_pos - item->pos.z_pos) < HALF_BLOCK_SIZE) {
						oEnemy->hit_points -= 20;
						oEnemy->hit_status = 1;
						VonCroy->flags = 1;
						CreatureEffectT(item, &voncroy_hit, 8, -1, DoBloodSplat);
					}
				}
			}

			break;

		case 33:

			if (item->anim_number == objects[VON_CROY].anim_index + 52 && item->frame_number == anims[item->anim_number].frame_base)
				ifl3 = 1;

			item->goal_anim_state = 2;
			item->item_flags[2] = 0;
			break;

		case 34:
			item->item_flags[2] = 6;
			break;

		case 36:
		case 37:
			VonCroy->maximum_turn = 0;
			MoveCreature3DPos(&item->pos, &node()->pos, 8, node()->pos.y_rot - item->pos.y_rot, HALF_BLOCK_SIZE);
			break;
	}

	if (ifl3 == -1 && oEnemy) {
		room_number = oEnemy->room_number;
		floor = GetFloor(oEnemy->pos.x_pos, oEnemy->pos.y_pos, oEnemy->pos.z_pos, &room_number);
		GetHeight(floor, oEnemy->pos.x_pos, oEnemy->pos.y_pos, oEnemy->pos.z_pos);
		TestTriggers(trigger_index, true, 0);
		ifl3 = 1;
	}

	if (ifl3) {
		VonCroy->reached_goal = false;
		VonCroy->enemy = NULL;
		item->item_flags[3] += ifl3;
		item->ai_bits = FOLLOW;
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso_y);
	CreatureJoint(item, 1, torso_x);
	CreatureJoint(item, 2, head);
	CreatureJoint(item, 3, torso_x);

	if (item->current_anim_state >= 15 || item->current_anim_state == 5)
		CreatureAnimation(item_number, angle, 0);
	else {
		switch (CreatureVault(item_number, angle, 2, 260)) {
			case -4:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 35;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 25;
				break;

			case -3:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 41;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 24;
				break;

			case -2:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 42;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 23;
				break;

			case 2:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 29;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 19;
				break;

			case 3:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 28;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 18;
				break;

			case 4:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 27;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 17;
				break;
		}
	}
}

void VoncroyControl(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* enemy;
	ITEM_INFO* target;
	ITEM_INFO* candidate;
	CREATURE_INFO* VonCroy;
	CREATURE_INFO* baddie;
	FLOOR_INFO* floor;
	static AI_INFO VonCroyAI;
	static AI_INFO VonCroyLaraAI;
	int32_t Xoffset, Zoffset, x, y, z, nearheight, midheight, farheight, dx, dz, dist, max_dist, h, c;
	int16_t tilt, angle, torso_x, torso_y, head, room_number, jump_ahead, long_jump_ahead, ifl3;

	if (!CreatureActive(item_number))
		return;

	item = &items[item_number];
	VonCroy = (CREATURE_INFO*)item->data;

	tilt = 0;
	angle = 0;
	head = 0;
	torso_x = 0;
	torso_y = 0;
	ifl3 = 0;

	room_number = item->room_number;
	Xoffset = 808 * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
	Zoffset = 808 * phd_cos(item->pos.y_rot) >> W2V_SHIFT;

	x = item->pos.x_pos + Xoffset;
	y = item->pos.y_pos;
	z = item->pos.z_pos + Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	nearheight = GetHeight(floor, x, y, z);

	room_number = item->room_number;
	x += Xoffset;
	z += Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	midheight = GetHeight(floor, x, y, z);

	room_number = item->room_number;
	x += Xoffset;
	z += Zoffset;
	floor = GetFloor(x, y, z, &room_number);
	farheight = GetHeight(floor, x, y, z);

	jump_ahead = y < nearheight - (CLICK_SIZE + HALF_CLICK_SIZE) && y < midheight + CLICK_SIZE && y > midheight - CLICK_SIZE;
	long_jump_ahead = y < nearheight - (CLICK_SIZE + HALF_CLICK_SIZE) && y < midheight - (CLICK_SIZE + HALF_CLICK_SIZE) && y < farheight + CLICK_SIZE && y > farheight - CLICK_SIZE;

	item->ai_bits = FOLLOW;
	if (NGFlepExePatches()->voncroy_never_hurt)   // stub behind 0x419631
		VonCroy->hurt_by_lara = 0;
	VonCroyDebugDropNode(item_number, VonCroy, "VoncroyControl (0x419490)");
	GetAITarget(VonCroy);
	target = 0;

	if (lara.location <= item->item_flags[3]) {
		max_dist = 0x7FFFFFFF;

		for (int32_t i = 0; i < MAXIMUM_BADDIES; i++) {
			baddie = &baddie_slots[i];

			if (baddie->item_num == NO_ITEM || baddie->item_num == item_number)
				continue;

			candidate = &items[baddie->item_num];

			if (candidate->object_number != VON_CROY) {
				dx = candidate->pos.x_pos - item->pos.x_pos;
				dz = candidate->pos.z_pos - item->pos.z_pos;
				dist = SQUARE(dx) + SQUARE(dz);

				if (abs(dx) <= (BLOCK_SIZE * 5) && abs(dz) <= (BLOCK_SIZE * 5) && dist < max_dist) {
					VonCroy->reached_goal = false;
					target = candidate;
					max_dist = dist;
					item->item_flags[2] = 0;
				}
			}
		}
	}

	enemy = VonCroy->enemy;

	if (target)
		VonCroy->enemy = target;

	if (item->anim_number == objects[VON_CROY].anim_index + 36 || item->anim_number == objects[VON_CROY].anim_index + 52) {
		item->pos.x_pos += Xoffset;
		item->pos.z_pos += Zoffset;
		room_number = item->room_number;
		GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &item->room_number);

		if (item->frame_number == anims[item->anim_number].frame_base + 1)
			CreateZone(item);

		CreatureAIInfo(item, &VonCroyAI);
		item->room_number = room_number;
		item->pos.z_pos -= Zoffset;
		item->pos.x_pos -= Xoffset;
	} else
		CreatureAIInfo(item, &VonCroyAI);

	GetCreatureMood(item, &VonCroyAI, true);
	CreatureMood(item, &VonCroyAI, true);

	if (VonCroy->enemy == lara_item)
		memcpy(&VonCroyLaraAI, &VonCroyAI, sizeof(VonCroyLaraAI));
	else {
		dx = lara_item->pos.x_pos - item->pos.x_pos;
		dz = lara_item->pos.z_pos - item->pos.z_pos;
		VonCroyLaraAI.angle = int16_t(phd_atan(dz, dx) - item->pos.y_rot);
		VonCroyLaraAI.ahead = VonCroyLaraAI.angle > -FRONT_ARC && VonCroyLaraAI.angle < FRONT_ARC;
		VonCroyLaraAI.enemy_facing = VonCroyLaraAI.angle + 0x8000 - lara_item->pos.y_rot;

		if (dx > 32000 || dx < -32000 || dz > 32000 || dz < -32000)
			VonCroyLaraAI.distance = 0x7FFFFFFF;
		else
			VonCroyLaraAI.distance = SQUARE(dx) + SQUARE(dz);

		dx = abs(dx);
		dz = abs(dz);

		if (dx > dz)
			VonCroyLaraAI.x_angle = (int16_t)phd_atan(dx + (dz >> 1), item->pos.y_pos - lara_item->pos.y_pos);
		else
			VonCroyLaraAI.x_angle = (int16_t)phd_atan(dz + (dx >> 1), item->pos.y_pos - lara_item->pos.y_pos);
	}

	VonCroyLaraAI.bite = VonCroyLaraAI.angle > -0x1800 && VonCroyLaraAI.angle < 0x1800 && VonCroyLaraAI.distance < 0x100000;
	angle = CreatureTurn(item, VonCroy->maximum_turn);

	if (target) {
		VonCroy->enemy = enemy;
		enemy = target;
	}

	// Log 1146: where the exe reads `enemy` (EBX) untested, a NULL one reads as Lara -
	// see VonCroyEnemyOrLara above. With a target `enemy` is never NULL.
	auto node = [&]() { return VonCroyEnemyOrLara(item_number, enemy); };

	if (item->item_flags[3] == 43 && savegame.Game.Secrets > 7) {
		VonCroy->reached_goal = false;
		VonCroy->enemy = NULL;
		item->ai_bits = FOLLOW;
		item->item_flags[3] = 53;
		lara.location = 53;
	}

	if ((lara.locationPad == 9 || lara.locationPad == 10) && item->item_flags[3] == 11)
		lara.locationPad = 11;
	else if (lara.locationPad == 10 && item->item_flags[3] == 12 &&
	         (item->item_flags[0] || lara_item->anim_number == objects[T4PlusGetLaraSlotID()].anim_index + 90 && lara_item->frame_number == anims[lara_item->anim_number].frame_end)) {
		lara.locationPad = (int8_t)item->item_flags[3];
		item->item_flags[0] = 1;
	} else if (lara.locationPad == 43 && (item->item_flags[3] == 43 || item->item_flags[3] == 53)) {
		lara.locationPad = (int8_t)item->item_flags[3];
		lara.location = lara.locationPad;
	} else if (lara.location == 43 && (item->item_flags[3] == 44 || item->item_flags[3] == 54 || item->item_flags[3] == 44 || item->item_flags[3] == 54))
		lara.location = (int8_t)item->item_flags[3];

	if (!VonCroyCutPlayed(item->item_flags[3])) {
		if (VonCroy->reached_goal && item->item_flags[3] == lara.locationPad && VonCroyTrackAt(item->item_flags[3]) != -1 ||
		        item->trigger_flags > 0 || lara.locationPad >= item->item_flags[3] &&
		        !VonCroyCutPlayed(lara.locationPad) && VonCroyTrackAt(lara.locationPad) != -1) {
			CreatureJoint(item, 0, VonCroyLaraAI.angle >> 1);
			CreatureJoint(item, 1, VonCroyLaraAI.x_angle >> 1);
			CreatureJoint(item, 2, VonCroyLaraAI.angle >> 1);
			CreatureJoint(item, 3, VonCroyLaraAI.x_angle >> 1);
			DoVonCroyCutscene(item, VonCroy);
			return;
		}
	}

	switch (item->current_anim_state) {
		case 1:
			VonCroy->LOT.is_jumping = false;
			VonCroy->LOT.is_monkeying = false;
			VonCroy->flags = 0;
			VonCroy->maximum_turn = 0;
			head = VonCroyAI.angle >> 1;

			if (VonCroyAI.ahead) {
				torso_x = VonCroyAI.x_angle >> 1;
				torso_y = VonCroyAI.angle >> 1;
			}

			if (item->required_anim_state)
				item->goal_anim_state = item->required_anim_state;
			else if (item->item_flags[2] == 2) {
				if (node()->pos.y_rot - item->pos.y_rot < -0x400)
					item->goal_anim_state = 35;
				else if (node()->pos.y_rot - item->pos.y_rot > 0x400)
					item->goal_anim_state = 22;
				else {
					item->item_flags[2] = 0;

					if (!node()->flags)
						ifl3 = 1;
				}
			} else if (lara.location < item->item_flags[3] && VonCroy->reached_goal)
				item->goal_anim_state = 1;
			else if (target && VonCroyAI.distance < 0x900000 && item->meshswap_meshbits & 0x40080)
				item->goal_anim_state = 6;
			else if (target && VonCroyAI.distance < 0x100000) {
				if (VonCroyAI.bite)
					item->goal_anim_state = 31;
				else if (enemy->hit_points > 0 && VonCroyAI.ahead) {
					if (abs(enemy->pos.y_pos + HALF_BLOCK_SIZE - item->pos.y_pos) < HALF_BLOCK_SIZE)
						item->goal_anim_state = 21;
				}
			} else if (target && enemy != lara_item && VonCroyAI.distance > 0x64000)
				item->goal_anim_state = 2;
			else if (VonCroy->reached_goal) {
				if (VonCroyAI.distance > 0x4000 && node()->flags && item->item_flags[2] != 6) {
					VonCroy->maximum_turn = 0;

					if (VonCroyAI.ahead)
						item->required_anim_state = 36;
					else
						item->required_anim_state = 37;

					break;
				}

				if (lara.location > item->item_flags[3] || enemy && enemy->flags && (lara.locationPad == item->item_flags[3] ||
				        VonCroyTrackAt(item->item_flags[3]) == -1 && lara.location == item->item_flags[3] && VonCroyLaraAI.distance < 0x900000)) {
					if (node()->flags > 32) {
						switch (node()->flags) {
							case 34:

								if (lara.location > item->item_flags[3])
									ifl3 = 2;
								else
									item->goal_anim_state = 32;

								break;

							case 36:

								if (lara.location > item->item_flags[3])
									ifl3 = 1;
								else
									item->goal_anim_state = 1;

								break;

							case 40:

								if (item->item_flags[2] == 6)
									item->goal_anim_state = 3;
								else {
									item->goal_anim_state = 34;
									if (enemy)   // log 1146: no node, no jump onto it
										item->pos = enemy->pos;
								}

								break;

							case 48:
								ifl3 = -1;
								break;

							case 255:
								ifl3 = 1;
								break;
						}
					} else if (node()->flags == 32)
						ifl3 = -1;
					else {
						switch (node()->flags) {
							case 0:
								ifl3 = -1;
								break;

							case 2:
								item->anim_number = objects[VON_CROY].anim_index + 37;
								item->frame_number = anims[item->anim_number].frame_base;
								item->current_anim_state = 29;
								if (enemy)   // log 1146: no node, no jump onto it
									item->pos = enemy->pos;
								ifl3 = 1;
								break;

							case 4:
								item->anim_number = objects[VON_CROY].anim_index + 36;
								item->frame_number = anims[item->anim_number].frame_base;
								item->current_anim_state = 26;
								VonCroy->LOT.is_jumping = true;
								if (enemy)   // log 1146: no node, no jump onto it
									item->pos = enemy->pos;
								ifl3 = 1;
								break;

							case 8:
								item->goal_anim_state = 20;
								break;

							case 10:
								item->goal_anim_state = 7;
								break;

							case 12:
								VonCroy->maximum_turn = 0;
								item->anim_number = objects[VON_CROY].anim_index + 22;
								item->frame_number = anims[item->anim_number].frame_base;
								item->current_anim_state = 15;

								if (long_jump_ahead)
									item->goal_anim_state = 16;
								else
									item->goal_anim_state = 15;

								VonCroy->LOT.is_jumping = true;
								if (enemy)   // log 1146: no node, no jump onto it
									item->pos = enemy->pos;
								ifl3 = 1;
								break;
						}
					}
				} else if (enemy && enemy->flags && VonCroyLaraAI.distance >= 0x900000)
					item->goal_anim_state = 1;
				else if (item->item_flags[2]) {
					if (item->item_flags[2] != 1)
						ifl3 = 1;
					else if (GetRandomControl() & 0xF)
						item->item_flags[2] = 0;
					else if (VonCroyLaraAI.distance >= 0x900000)
						item->goal_anim_state = 13;
					else
						item->goal_anim_state = 14;
				} else if (VonCroyLaraAI.angle > 0x400)
					item->goal_anim_state = 35;
				else if (VonCroyLaraAI.angle < -0x400)
					item->goal_anim_state = 22;
				else
					item->item_flags[2] = 1;
			} else if (VonCroyLaraAI.bite)
				item->goal_anim_state = 1;
			else if (VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536) {
					if (item->meshswap_meshbits & 0x40080)
						item->goal_anim_state = 4;
					else
						item->goal_anim_state = 6;
				} else
					item->goal_anim_state = 2;
			} else if (target && VonCroyAI.distance < 0x900000 && item->meshswap_meshbits & 0x40080)
				item->goal_anim_state = 6;
			else if (target && VonCroyAI.distance < 0x100000) {
				if (VonCroyAI.bite)
					item->goal_anim_state = 31;
				else if (enemy->hit_points > 0 && VonCroyAI.ahead) {
					if (abs(enemy->pos.y_pos + HALF_BLOCK_SIZE - item->pos.y_pos) < HALF_BLOCK_SIZE)
						item->goal_anim_state = 21;
				}
			} else if (VonCroyAI.distance > 0x64000 && VonCroyLaraAI.distance < 0x1900000 || lara.location >= item->item_flags[3])
				item->goal_anim_state = 2;

			break;

		case 2:
			VonCroy->LOT.is_jumping = false;
			VonCroy->LOT.is_monkeying = false;
			VonCroy->maximum_turn = DEGREES_TO_ROTATION(6);

			if (VonCroyLaraAI.ahead)
				head = VonCroyLaraAI.angle;
			else if (VonCroyAI.ahead)
				head = VonCroyAI.angle;

			if (item->required_anim_state)
				item->goal_anim_state = item->required_anim_state;
			else if (lara.location < item->item_flags[3] && VonCroyLaraAI.distance > 0x1900000 || VonCroyLaraAI.bite)
				item->goal_anim_state = 1;
			else if (VonCroy->monkey_ahead)
				item->goal_anim_state = 1;
			else if (VonCroy->reached_goal) {
				if (node()->flags == 32)
					ifl3 = -1;
				else
					item->goal_anim_state = 1;
			} else if (!target || VonCroyAI.distance >= 0x200000 && (item->meshswap_meshbits & 0x40080 || VonCroyAI.distance >= 0x900000)) {
				if (VonCroyAI.distance < 0x64000 && node()->flags != 32)
					item->goal_anim_state = 1;
				else if (VonCroyAI.distance > 0x900000 && lara.location >= item->item_flags[3])
					item->goal_anim_state = 3;
			} else
				item->goal_anim_state = 1;

			break;

		case 3:

			if (VonCroyAI.ahead)
				head = VonCroyAI.angle;

			if (item->frame_number == anims[item->anim_number].frame_base) {
				VonCroy->LOT.is_jumping = false;
				VonCroy->maximum_turn = DEGREES_TO_ROTATION(8);
			}

			tilt = angle >> 1;

			if (item->item_flags[2] == 6) {
				VonCroy->maximum_turn = 0;
				item->goal_anim_state = 16;
			} else if (lara.location < item->item_flags[3] || jump_ahead || VonCroyLaraAI.bite)
				item->goal_anim_state = 1;
			else if (VonCroy->monkey_ahead)
				item->goal_anim_state = 1;
			else if (VonCroy->reached_goal) {
				if (node()->flags == 32)
					ifl3 = -1;
				else  if (VonCroyAI.distance >= HALF_BLOCK_SIZE)
					item->goal_anim_state = 1;
				else if (node()->flags == 40) {
					VonCroy->maximum_turn = 0;
					if (enemy)   // log 1146
						item->pos.y_rot = enemy->pos.y_rot;
					item->goal_anim_state = 16;
					item->item_flags[2] = 6;
				}
			} else if (VonCroyAI.distance < 0x64000 && node()->flags != 32 && node()->flags != 40)
				item->goal_anim_state = 1;

			break;

		case 4:
			VonCroy->maximum_turn = 0;

			if (item->box_number == VonCroy->LOT.target_box || !VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536)
					item->goal_anim_state = 1;
			} else
				item->goal_anim_state = 5;

			break;

		case 5:
			VonCroy->LOT.is_jumping = true;
			VonCroy->LOT.is_monkeying = true;
			VonCroy->maximum_turn = DEGREES_TO_ROTATION(6);

			if (item->box_number == VonCroy->LOT.target_box || !VonCroy->monkey_ahead) {
				floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
				h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

				if (c == h - 1536)
					item->goal_anim_state = 4;
			}

			break;

		case 6:

			if (item->frame_number == anims[item->anim_number].frame_base + 28) {
				if (item->meshswap_meshbits & 0x40080)
					item->meshswap_meshbits &= ~0x40080;
				else
					item->meshswap_meshbits |= 0x40080;
			}

			break;

		case 7:

			if (item->frame_number == anims[item->anim_number].frame_base) {
				if (enemy)   // log 1146: no node, no jump onto it
					item->pos = enemy->pos;

				if (item->item_flags[3] == 6) {
					VonCroy->maximum_turn = 0;
					item->anim_number = objects[VON_CROY].anim_index + 22;
					item->frame_number= anims[item->anim_number].frame_base;
					item->current_anim_state = 15;
					item->goal_anim_state = 16;
					VonCroy->LOT.is_jumping = true;
				}

				ifl3 = 1;
			}

			break;

		case 16:

			if (item->anim_number == objects[VON_CROY].anim_index + 25 || item->frame_number > anims[item->anim_number].frame_base + 5)
				VonCroy->LOT.is_jumping = true;
			else if (jump_ahead)
				item->goal_anim_state = 15;

			if (item->item_flags[2] == 6)
				item->goal_anim_state = 33;

			break;

		case 20:

			if (item->frame_number == anims[item->anim_number].frame_base)
				if (enemy)   // log 1146: no node, no jump onto it
					item->pos = enemy->pos;
			else if (item->frame_number == anims[item->anim_number].frame_base + 120)
				ifl3 = -1;

			break;

		case 21:

			if (VonCroyAI.ahead) {
				torso_y = VonCroyAI.angle >> 1;
				head = VonCroyAI.angle >> 1;
				torso_x = VonCroyAI.x_angle >> 1;
			}

			VonCroy->maximum_turn = 0;
			CreatureYRot(&item->pos, VonCroyAI.angle, DEGREES_TO_ROTATION(6));

			if (!VonCroy->flags && enemy &&
			        item->frame_number > anims[item->anim_number].frame_base + 20 && item->frame_number < anims[item->anim_number].frame_base + 45) {
				if (abs(enemy->pos.x_pos - item->pos.x_pos) < HALF_BLOCK_SIZE &&
				        abs(enemy->pos.y_pos + (HALF_BLOCK_SIZE + CLICK_SIZE) - item->pos.y_pos) <= HALF_BLOCK_SIZE &&
				        abs(enemy->pos.z_pos - item->pos.z_pos) < HALF_BLOCK_SIZE) {
					enemy->hit_points -= 40;

					if (enemy->hit_points <= 0)
						item->ai_bits = FOLLOW;

					enemy->hit_status = 1;
					VonCroy->flags = 1;
					CreatureEffectT(item, &voncroy_hit, 2, -1, DoBloodSplat);
				}
			}

			break;

		case 22:
		case 35:
			VonCroy->maximum_turn = 0;

			if (item->item_flags[2])
				CreatureYRot(&item->pos, node()->pos.y_rot - item->pos.y_rot, HALF_BLOCK_SIZE);
			else
				CreatureYRot(&item->pos, VonCroyLaraAI.angle, HALF_BLOCK_SIZE);

			break;

		case 27:
			VonCroy->LOT.is_jumping = true;
			VonCroy->maximum_turn = 0;

			if (VonCroy->reached_goal) {
				item->goal_anim_state = 30;
				ifl3 = 1;
			} else
				item->goal_anim_state = 28;

			break;

		case 28:
			VonCroy->LOT.is_jumping = true;
			VonCroy->maximum_turn = 0;
			break;

		case 31:

			if (VonCroyAI.ahead) {
				torso_y = VonCroyAI.angle >> 1;
				head = VonCroyAI.angle >> 1;
				torso_x = VonCroyAI.x_angle >> 1;
			}

			VonCroy->maximum_turn = 0;
			CreatureYRot(&item->pos, VonCroyAI.angle, DEGREES_TO_ROTATION(6));

			if (enemy && enemy->flags == 6 && item->frame_number > anims[item->anim_number].frame_base + 21) {
				ifl3 = -1;
				VonCroy->flags = 1;
			} else if (!VonCroy->flags && enemy &&
			           item->frame_number > anims[item->anim_number].frame_base + 15 && item->frame_number < anims[item->anim_number].frame_base + 26) {
				if (abs(enemy->pos.x_pos - item->pos.x_pos) < HALF_BLOCK_SIZE &&
				        abs(enemy->pos.y_pos - item->pos.y_pos) <= HALF_BLOCK_SIZE &&
				        abs(enemy->pos.z_pos - item->pos.z_pos) < HALF_BLOCK_SIZE) {
					enemy->hit_points -= 20;

					if (enemy->hit_points <= 0)
						item->ai_bits = FOLLOW;

					enemy->hit_status = 1;
					VonCroy->flags = 1;
					CreatureEffectT(item, &voncroy_hit, 8, -1, DoBloodSplat);
				}
			}

			break;

		case 32:

			if (VonCroyAI.ahead) {
				torso_y = VonCroyAI.angle >> 1;
				head = VonCroyAI.angle >> 1;
				torso_x = VonCroyAI.x_angle;
			}

			VonCroy->maximum_turn = 0;
			CreatureYRot(&item->pos, VonCroyAI.angle, DEGREES_TO_ROTATION(6));

			if (item->anim_number == objects[VON_CROY].anim_index + 47) {
				if (item->frame_number == anims[item->anim_number].frame_base)
					ifl3 = 1;
			} else if (!(GetRandomControl() & 0x1F)) {
				ifl3 = 1;
				item->goal_anim_state = 1;
			}

			break;

		case 33:

			if (item->anim_number == objects[VON_CROY].anim_index + 52 && item->frame_number == anims[item->anim_number].frame_base)
				ifl3 = 1;

			item->goal_anim_state = 2;
			item->required_anim_state = 3;
			item->item_flags[2] = 0;
			break;

		case 34:
			item->item_flags[2] = 6;
			break;

		case 36:
		case 37:
			VonCroy->maximum_turn = 0;
			MoveCreature3DPos(&item->pos, &node()->pos, 15, node()->pos.y_rot - item->pos.y_rot, HALF_BLOCK_SIZE);
			break;
	}

	if (ifl3 == -1) {
		enemy = &VonCroy->ai_target;
		TestTriggersAtXYZ(VonCroy->ai_target.pos.x_pos, VonCroy->ai_target.pos.y_pos, VonCroy->ai_target.pos.z_pos,
		                  VonCroy->ai_target.room_number, 1, 0);
		ifl3 = 1;
	}

	if (ifl3) {
		VonCroy->reached_goal = false;
		VonCroy->enemy = NULL;
		item->ai_bits = FOLLOW;
		item->item_flags[3] += ifl3;
	}

	CreatureTilt(item, tilt);
	CreatureJoint(item, 0, torso_y);
	CreatureJoint(item, 1, torso_x);
	CreatureJoint(item, 2, head);
	CreatureJoint(item, 3, torso_x);

	if (item->current_anim_state >= 15 || item->current_anim_state == 5) {
		CreatureAnimation(item_number, angle, 0);
	} else {
		switch (CreatureVault(item_number, angle, 2, 260)) {
			case -4:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 35;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 25;
				break;

			case -3:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 41;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 24;
				break;

			case -2:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 42;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 23;
				break;

			case 2:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 29;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 19;
				break;

			case 3:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 28;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 18;
				break;

			case 4:
				VonCroy->maximum_turn = 0;
				item->anim_number = objects[VON_CROY].anim_index + 27;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 17;
				break;
		}
	}
}

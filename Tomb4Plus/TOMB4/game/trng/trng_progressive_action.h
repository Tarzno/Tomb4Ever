#pragma once

enum NGProgressiveActionType {
	AZ_NONE,
	AZ_ROTATE_ITEM_HORIZONTAL,
	AZ_ROTATE_ITEM_VERTICAL,
	AZ_RESET_DISABLED_INPUT,
	AZ_RESET_SIMULATED_INPUT,
	AZ_HIDE_SCREEN,
	AZ_FORCE_VOLUMETRIC_FX,
	AZ_PRINT_STRING,
	AZ_SOUND_SAMPLE,
	AZ_TURN_FACING_HORIZONTAL,
	AZ_TURN_FACING_VERTICAL,
	AZ_DELAY_TRIGGER,
	AZ_ADD_EFFECT,
	AZ_MOVE_ANIMATING,
	AZ_BLINK_MIRROR,
	AZ_LARA_TRANSPARENT,
	AZ_LARA_IMMORTAL,
	AZ_PREPARE_MOVIE,
	AZ_TEXTURE_SEQUENCE,
	AZ_MOVE_ROLLINGBALL,
	AZ_MIST_ROLLINGBALL,
	AZ_TRAP_PUSHABLE,
	AZ_PUSH_PUSHABLE,
	AZ_CAMERA_TARGET,
	AZ_CAMERA_AXIS,
	AZ_CAMERA_EFFECT,
	AZ_CHANGE_LAYER_COLOR,
	AZ_MOVE_ADVANCED,
	AZ_WAIT_KILL,
	AZ_MOVE_STATIC,
	AZ_MOVE_MOVEABLE,
	AZ_ROTATE_STATIC,
	AZ_ROTATE_MOVEABLE,
	AZ_CHANGE_COLOR_STATIC,
	AZ_CHANGE_COLOR_MOVEABLE,
	AZ_TRIGGER_GROUP_CONTINUOUS,
	AZ_SHOW_TIMER_ITEM,
	AZ_PLAY_CD_RESTORE,
	AZ_CHANGE_FOG_DISTANCE,
	AZ_PULSE_FOG_DISTANCE,
	AZ_SCROLLING_VTEXT,
	AZ_SCROLLING_HTEXT,
	AZ_TEMP_FREE_HANDS,
	AZ_SET_CAMERA,
	AZ_SHOW_FLARE_LIGHT,
	AZ_TRANSPARENT_ENEMY,
	AZ_CHANGE_FOG_DENSITY,
	AZ_TIMER_TRNG,
	AZ_SHOW_TIMER_TRNG,
	AZ_RESUME_FROZEN,
	AZ_SHOW_CUSTOM_BAR,
	AZ_ALTERNATE_FLIPMAP,
	// 52-55 continue TRNG's own list (the names are the SDK's, see
	// resources/PLUGIN_SDK_STORE/.../Tomb_NextGeneration.h). Only
	// AZ_H_CIRCULAR_ROTATE has a handler here; the other three are present so
	// the numbering - which the savegame's chunk 0x8007 stores raw - stays
	// TRNG's.
	AZ_SEQUENZA_SHOT,
	AZ_FLOOD_WATER,
	AZ_FREEZE_ALL,
	AZ_H_CIRCULAR_ROTATE,
	AZ_SCALE_STATIC,           // 56 - names only, to keep the numbering (SDK)
	AZ_ENABLE_FREEZE_TRASP,    // 57
	AZ_HARPY_LOADING_EFFECT,   // 58
	AZ_SHOW_SPRITE,            // 59
	AZ_PUSH_AWAY,              // 60
	AZ_LIGHTNING,              // 61 = 0x3d, flipeffect 359's record (log 637)
	AZ_PRINT_WINDOWS_STRING,   // 62 - names only, to keep the numbering (SDK)
	AZ_PRINT_WINDOWS_TEXT,     // 63
	AZ_CROSS_FADE_IMAGE,       // 64
	AZ_CURTAIN_FADE_EFFECT,    // 65 = 0x41, the black screen and the cinema bars (flipeffects 367-369, log 927)
	// From here on TRNG 1.3.1.0 (66, AZ_CAMERA_INFINITE, is older; the port keeps that one in chunk 0x8459).
	AZ_TURN_CAMERA = 67,       // 0x43, a turn of the camera (flipeffects 426 - 429, log 1250)
	AZ_RIPPLING_CAMERA = 68,   // 0x44, its sway and shake (430 / 431)
	AZ_CHAIN_TEXTS = 69,       // 0x45, the chain of texts (flipeffects 432 / 433, log 1249)
	AZ_SCALE_MOV_ITEM = 70,    // 0x46, a slot growing or shrinking (flipeffect 437, log 1251): +2 is the SLOT
	AZ_TRANSFORM_ITEM = 71,    // 0x47, an object turning into another (action 102, log 1252): +2 is the PARAM_TRANSFORMER id
};

#define NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT 6

struct NGProgressiveAction {
	NGProgressiveActionType type;
	int16_t item_index;
	uint16_t duration;
	union {
		uint16_t argument1_u16;
		uint8_t argument1_u8[2];
	};
	union {
		float argument2_f32[6];

		uint32_t argument2_u32[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT];
		int32_t  argument2_i32[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT];
		uint16_t argument2_u16[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT * 2];
		int16_t argument2_s16[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT * 2];
		uint8_t argument2_u8[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT * 4];
		int8_t argument2_s8[NG_PROGRESSIVE_ACTION_ARGUMENT_2_COUNT * 4];
	};
};

#define NG_MAX_PROGRESSIVE_ACTIONS 100

extern NGProgressiveAction progressive_actions[NG_MAX_PROGRESSIVE_ACTIONS];
extern int32_t progressive_action_count;

extern NGProgressiveAction *NGCreateProgressiveAction();
// Flipeffect 193 (log 1053).
extern void NGPlayCdWithRestore(uint8_t track, uint8_t channel);

// The horizontal offset TRNG's own circular-motion helper produces
// (Tomb_NextGeneration.dll 0x1005731f, reached through the thunk at
// 0x10002b9e): `*dx = sin(angle) * distance`, `*dz = cos(angle) * distance`,
// taken from tomb4.exe's `MatriceOrientamento` sin/cos table at 0x4B34D0,
// whose entries are scaled to 4096. Shared by the AZ_H_CIRCULAR_ROTATE setup
// (NG action 80) and its per-frame tick.
extern void NGCircularOffset(uint16_t angle, int32_t distance, int32_t *dx, int32_t *dz);
// Action 81's stops at a compass point land exactly on it up to this speed (a lap in 8 frames or more);
// above it the steps stay whole, as TRNG's (log 1196, the port's ruling).
#define NG_CIRCLE_EXACT_STOP_MAX_SPEED 0x2000
extern void NGExecuteProgressiveActions();

// Flipeffects 432 / 433 (1.3.1.0 0x100af89d, log 1249): Extra NG strings from `first_string` on, one after
// another, each for its length times `frames_per_letter` frames, until one is missing, empty or "END".
extern void NGChainTextsStart(uint16_t first_string, uint8_t frames_per_letter);

// The camera turned about the line it looks along (TRNG 1.3.1.0's CamRotation, log 1250): clockwise, 65536
// a full turn. The view of the game's camera and of the look camera takes it (patches 0x169 / 0x16A at exe
// 0x442C71 / 0x443E5B); fly-bys, binoculars and cutscenes have their own. Script variable 0x5F. By the
// port's ruling it is saved (chunk 0x8464) and every level starts with 0; TRNG does neither.
extern int16_t NGGetCameraTurn();
extern void NGSetCameraTurn(int16_t angle);
// Flipeffects 426 - 431.
extern void NGCameraTurnFlipeffect(int32_t number, uint8_t amount, uint8_t e);

// Flipeffect 88 (1.3.0.7 0x1009e50e, log 1242), "Mirror. (E)Enable/Disable mirror with <&>hidden room": 0 = off,
// 1 = on, 2 = on with a flicker of two seconds (type 14 here), if it is off and not flickering already.
extern void NGSwitchMirror(int32_t hidden_room, int32_t how);

// CreateCrossFadeAction (1.3.0.7 0x1009b6ac) and its AZ_CROSS_FADE_IMAGE record (log 1212): a
// picture with IF_EFFECT_CROSS_FADE that stops the game. The screen darkens for 32 frames while
// the game goes on without the player's keys, then the picture opens. `seconds` is flipeffect
// 217's (E), or NG_CROSS_FADE_INPUT_BOX for flipeffect 409.
#define NG_CROSS_FADE_INPUT_BOX 1000
extern void NGCrossFadeImageStart(int16_t image_command_id, uint16_t seconds);
// No key counts meanwhile. TRNG puts "all" into its mask of disabled keys and the old mask back
// afterwards - but a second picture's fade keeps the "all" as the old mask, and a timed lock that
// ends during the fade comes back for good: either way the keys never return. Here the mask is
// left alone and the record itself blocks them.
extern bool NGCrossFadeHoldsKeys();

// "Freeze all enemies" (flipeffects 347 / 348, log 909) - TRNG's freeze byte
// 0x10237A12, which StandBy='s FSB_FREEZE_ENEMIES borrows. While it is set the
// control routine of every item is skipped except the flames, the ropes and the
// smoke emitters, and the locusts and beetles stand still.
extern void NGFreezeAllStart(uint8_t seconds, uint8_t mode);
extern void NGFreezeAllStop();

// "Set current CAMERA as follow camera on <&> axis until (E)" and its stop
// (flipeffects 119 / 120, log 922) - TRNG's AZ_CAMERA_AXIS record.
extern void NGCameraAxisStart(uint16_t axis, uint16_t until);
extern void NGCameraRecordsStop();
// A loaded game: the CAMERA of a running axis / effect record where it was
// when the game was saved (log 1035).
extern void NGCameraRecordsAfterLoad();
// "Use current CAMERA to perform <&> effect at (E) distance from target"
// (flipeffect 123, log 923) - TRNG's AZ_CAMERA_EFFECT record.
extern void NGCameraEffectStart(uint16_t effect, uint16_t distance_index);
// The record a TriggerGroup with camera actions (41 / 42) leaves behind - TRNG's
// AZ_CAMERA_TARGET (log 923). `words` is a floordata-style list of CAMERA and
// TARGET triggers, ended by 0x8000 on the last trigger's first word.
#define NG_CAMERA_TARGET_RECORD_WORDS 8
// True while the camera that is on is one a TriggerGroup's record keeps.
extern bool NGTriggerGroupCameraHolds();
extern void NGCameraTargetRecordMake(const int16_t *words, int32_t count, int16_t camera_number, int32_t target_item);
// TRNG's angle from an item to a point (DLL 0x10041639), in trng_inventory.cpp.
extern uint16_t NGAngleTowardPoint(int32_t x, int32_t z, const ITEM_INFO *from);
extern void NGFreezeAllReset();
extern bool NGFreezeAllActive();

// The black screen and the cinema bars (flipeffects 367 / 368 / 369, log 927) -
// TRNG's AZ_CURTAIN_FADE_EFFECT record (type 0x41, tick at DLL 0x1004c7e5): its
// item word is a bar height, which it writes into the exe's FadeScreenHeight
// every frame. 150 is the black screen; the cinema bars are 10..90.
#define NG_CURTAIN_BLACK_HEIGHT 150
// `frames` 0xffff = until it is removed.
extern void NGCurtainStart(int16_t height, uint16_t frames);
// Remove the black-screen records (`black`) or every other one (the cinema bars).
extern void NGCurtainStop(bool black);
// TRNG's numeric patch 0xCC (exe 0x448C08, DLL 0x100d8032): the inventory does
// not open while such a record runs, nor in the twelve frames after its last.
extern bool NGCurtainRefusesInventory();
extern void NGCurtainReset();
extern bool NGFreezeAllSkipsSlot(int32_t object_number);

// Flipeffects 359/362, the PARAM_LIGHTNING bolt (trng_flipeffect.cpp).
extern void NGStartLightning(uint8_t param_id, uint8_t ticks);
struct NG_LIGHTNING;
extern void NGStartLightningBetween(const NG_LIGHTNING &bolt, ITEM_INFO *source, ITEM_INFO *target, uint8_t ticks);   // a plugin's own
extern void NGStopEndlessLightning(uint8_t param_id);
extern void NGTickLightning(NGProgressiveAction *rec);
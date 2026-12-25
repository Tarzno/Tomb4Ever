#pragma once
#include "../global/types.h"

#define INFINITE_HEALTH -16384

int32_t ControlPhase(int32_t nframes, int32_t demo_mode);
void FlipMap(int32_t FlipNumber);
// True for a room slot that currently holds the INACTIVE half of a flip pair.
// Nothing is ever in such a room; a search over rooms must skip it. See control.cpp.
bool IsRoomFlippedOut(int32_t room_number);
void RemoveRoomFlipItems(ROOM_INFO* r);
void AddRoomFlipItems(ROOM_INFO* r);
extern bool FireTriggerTest;
void TestTriggers(int16_t* data, bool heavy, int32_t heavy_flags);

// TRNG's `Tomb_NextGeneration.dll` byte at 0x101D7E75: "the non-heavy
// TestTriggers running right now belongs to a ROLLING BALL, not to Lara".
// An OCB-0x40 ball fires normal triggers by calling TestTriggers with
// heavy=0, and TRNG hooks the three places where that form touches LARA's
// own per-frame floor state so none of them run for the ball. See
// NGRollingballTriggersLaraGuard and TestTriggers.
extern bool ng_rollingball_firing_triggers;
int16_t GetDoor(FLOOR_INFO* floor);
int32_t CheckNoColFloorTriangle(FLOOR_INFO* floor, int32_t x, int32_t z);
int32_t CheckNoColCeilingTriangle(FLOOR_INFO* floor, int32_t x, int32_t z);
FLOOR_INFO* GetFloor(int32_t x, int32_t y, int32_t z, int16_t* room_number);
int32_t GetWaterHeight(int32_t x, int32_t y, int32_t z, int16_t room_number);
int32_t GetHeight(FLOOR_INFO* floor, int32_t x, int32_t y, int32_t z);
int32_t GetCeiling(FLOOR_INFO* floor, int32_t x, int32_t y, int32_t z);
void AlterFloorHeight(ITEM_INFO* item, int32_t height);
void InterpolateAngle(int16_t dest, int16_t* src, int16_t* diff, int16_t speed);
void TranslateItem(ITEM_INFO* item, int16_t x, int16_t y, int16_t z);
int32_t GetChange(ITEM_INFO* item, ANIM_STRUCT* anim);
void UpdateSky();
void KillMoveEffects();
void KillMoveItems();
void RefreshCamera(int16_t type, int16_t* data);
bool TriggerActive(ITEM_INFO* item);
void TriggerNormalCDTrack(int16_t value, int16_t flags, int16_t type);
void TriggerCDTrack(int16_t value, int16_t flags, int16_t type);
int32_t ClipTarget(GAME_VECTOR* start, GAME_VECTOR* target);
int32_t xLOS(GAME_VECTOR* start, GAME_VECTOR* target);
int32_t zLOS(GAME_VECTOR* start, GAME_VECTOR* target);
int32_t LOS(GAME_VECTOR* start, GAME_VECTOR* target);
void FireCrossBowFromLaserSight(GAME_VECTOR* start, GAME_VECTOR* target);
int32_t ExplodeItemNode(ITEM_INFO* item, int32_t Node, int32_t NoXZVel, int32_t bits);
int32_t IsRoomOutside(int32_t x, int32_t y, int32_t z);
int32_t ObjectOnLOS2(GAME_VECTOR* start, GAME_VECTOR* target, PHD_VECTOR* Coord, MESH_INFO** StaticMesh);
extern ITEM_INFO* object_on_los_viewer;
int32_t GetTargetOnLOS(GAME_VECTOR* src, GAME_VECTOR* dest, int32_t DrawTarget, int32_t firing);
void UpdateItemRoom(int16_t item_number, int16_t y_test_offset);
void NGRehomeItem(int16_t item_number, int16_t y_test_offset);
void ApplyItemGravity(ITEM_INFO* item);
void AnimateItem(ITEM_INFO* item);
int32_t RayBoxIntersect(PHD_VECTOR* min, PHD_VECTOR* max, PHD_VECTOR* mid, PHD_VECTOR* dir, PHD_VECTOR* Coord);
int32_t DoRayBox(GAME_VECTOR* start, GAME_VECTOR* target, int16_t* bounds, PHD_3DPOS* ItemPos, PHD_VECTOR* Coord, int16_t item_number);
int32_t GetMaximumFloor(FLOOR_INFO* floor, int32_t x, int32_t z);
int32_t SectorFloorTop(FLOOR_INFO* floor, int32_t x, int32_t z);
int32_t SectorCeilingBottom(FLOOR_INFO* floor, int32_t x, int32_t z);
int32_t GetMinimumCeiling(FLOOR_INFO* floor, int32_t x, int32_t z);

// T4P_DEBUG_SHATTER: diagnostics for "a breakable static that never breaks".
// A shattered static is hidden purely by clearing bit 0 of MESH_INFO::Flags,
// and every shatter call site does that, so a static that survives a shot has
// to be either (a) never reaching a shatter call at all, or (b) getting its
// visible bit put back by something else. These two hooks separate those
// cases in a single play session: the hit log says what the bullet actually
// found and whether the shatter branch ran, and the watchdog reports every
// visibility transition of every room static, with a backtrace on the
// hidden -> visible direction, which nothing should produce after a shot.
// The watchdog is called at the start and end of each frame; `where` labels
// which. Add further calls to bisect a frame when a change lands between the
// two (the flip-190 re-show that this hook was written for happened in the
// NG frame-finish path, i.e. after "frame-end" and before the next
// "frame-start").
//
// It also drives T4P_DEBUG_SHOOT_AT="x,y,z[,frame][;...]", which fires
// synthetic bullets from Lara through the real gunfire path so a
// shoot-this-object repro runs headlessly from a savegame.
bool T4PDebugShatterEnabled();
void T4PDebugShatterLogHit(const char* site, MESH_INFO* mesh, int16_t los_room, bool shatterable,
                           int32_t hit_x, int32_t hit_y, int32_t hit_z);
void T4PDebugShatterWatch(const char* where);

#define MAX_ROOMS 256

extern size_t vanilla_item_malloc_offset;

// The value written to `item->after_death` to START the corpse fade - 1
// normally, 0 when the level runs `Customize=CUST_KEEP_DEAD_ENEMIES, ENABLED`.
//
// This is literally how TRNG implements that setting. It does not gate any
// consumer: it patches the IMMEDIATE of the four `MOV WORD PTR [reg+30h],1h`
// instructions that start the count, at tomb4.exe 0x449386 (AnimateItem's
// ACMD_KILL), 0x4082b4 (the horseman zeroing its horse), 0x44183d
// (CreatureFloat's drowned path) and 0x40f8a5 (WHEEL_OF_FORTUNE). The DLL
// carries their addresses as a patch descriptor at .data 0x1014f0c8, each
// pointing at the `01 00` immediate, with the stub `mov ax,0xBE / jmp
// [TrngPatcher]`. Paolone's own listing labels the first of them "attiva
// scomparsa di nemico morto ... per patch nemici morti eliminare questo".
//
// Suppressing the SOURCE rather than the consumers matters: `after_death` is
// also read by the corpse's shadow (specificfx.cpp), by the savegame writer's
// cleared-body test and by the item-control loop, none of which should see a
// corpse counting up in a level that keeps its dead.
extern int16_t NGCorpseFadeStartValue();

extern ITEM_INFO* items;
extern ANIM_STRUCT* anims;
extern ROOM_INFO* room;
extern int16_t** meshes;
extern int32_t* bones;
extern int32_t num_bones;
extern int32_t level_items;
extern int16_t number_rooms;

extern int16_t* OutsideRoomOffsets;
extern int8_t* OutsideRoomTable;
extern int16_t IsRoomOutsideNo;

extern MESH_INFO* SmashedMesh[16];
extern int16_t SmashedMeshRoom[16];
extern int16_t SmashedMeshCount;

#define MAX_FLIPMAPS 32 // bumped from 10

extern int32_t flipmap[MAX_FLIPMAPS];
extern int32_t flip_stats[MAX_FLIPMAPS];
extern int32_t flip_status;
extern int32_t flipeffect;
extern int32_t fliptimer;

extern int16_t *trigger_index;
extern int32_t tiltxoff;
extern int32_t tiltyoff;
extern int32_t OnObject;
extern int32_t height_type;
extern int32_t NGBridgeSlide;

extern bool InItemControlLoop;
extern int16_t ItemNewRooms[MAX_ROOMS][2];
extern int16_t ItemNewRoomNo;

extern uint8_t CurrentAtmosphere;
extern bool IsAtmospherePlaying;
extern int8_t cd_flags[128];

extern uint32_t FmvSceneTriggered;
extern uint32_t CutSceneTriggered;
extern bool SetDebounce;
extern int32_t framecount;
// SPEEDUP (1) and SPEEDDN (-1), FLEP's flipeffects 10 / 11 and TREP's script commands: see control.cpp.
void ChangeGameSpeed(int32_t by);
extern int32_t reset_flag;
extern int32_t WeaponDelay;
extern int32_t LaserSightX;
extern int32_t LaserSightY;
extern int32_t LaserSightZ;
extern uint16_t GlobalCounter;
extern int16_t XSoff1;
extern int16_t XSoff2;
extern int16_t YSoff1;
extern int16_t YSoff2;
extern int16_t ZSoff1;
extern int16_t ZSoff2;
extern int16_t FXType;
extern int8_t PoisonFlag;
extern int8_t TriggerTimer;
extern int8_t LaserSightActive;
extern int8_t DeathMenuActive;

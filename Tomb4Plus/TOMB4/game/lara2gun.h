#pragma once
#include "../global/types.h"

void undraw_pistol_mesh_left(int32_t weapon_type);
void undraw_pistol_mesh_right(int32_t weapon_type);
void ready_pistols(int32_t weapon_type);
void draw_pistol_meshes(int32_t weapon_type);
void draw_pistols(int32_t weapon_type);
void undraw_pistols(int32_t weapon_type);
void AnimatePistols(int32_t weapon_type);
void PistolHandler(int32_t weapon_type);
// The per-level frames of PistolTable (TRNG's CUST_WEAPON, log 948).
void ResetPistolTableFrames();
void SetPistolTableFrames(int32_t weapon_type, int8_t draw1_anim2, int8_t draw1_anim, int8_t draw2_anim, int8_t recoil_anim);
const PISTOL_DEF *GetPistolTableEntry(int32_t weapon_type);

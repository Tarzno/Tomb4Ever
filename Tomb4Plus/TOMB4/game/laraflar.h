#pragma once
#include "../global/types.h"

void DrawFlareInAir(ITEM_INFO* item);
void draw_flare_meshes();
void undraw_flare_meshes();
// `caller_value`: what the exe's caller leaves in eax - the light's "random" number in a game whose exe has the
// GetRandomControl call removed (log 784); see the routine.
int32_t DoFlareLight(PHD_VECTOR* pos, int32_t flare_age, int32_t caller_value);
void NGFlareBlinkLight(const PHD_VECTOR* pos, int32_t falloff, int32_t r, int32_t g, int32_t b);
void DoFlareInHand(int32_t flare_age);
void CreateFlare(int16_t object, int32_t thrown);
void set_flare_arm(int32_t frame);
void ready_flare();
void draw_flare();
void undraw_flare();
void FlareControl(int16_t item_number);

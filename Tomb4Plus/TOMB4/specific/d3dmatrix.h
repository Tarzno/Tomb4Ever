#pragma once
#include "../global/types.h"

GFXMATRIX* D3DIdentityMatrix(GFXMATRIX* mx);
void SetD3DMatrix(GFXMATRIX* mx, float* imx);
void SetD3DViewMatrix();
void D3DTransform(GFXVECTOR* vec, GFXMATRIX* mx);
GFXVECTOR* D3DNormalise(GFXVECTOR* vec);
void S_InitD3DMatrix();
GFXMATRIX*D3DMultMatrix(GFXMATRIX *d, GFXMATRIX *a, GFXMATRIX *b);

extern GFXMATRIX D3DMView;
extern GFXMATRIX D3DLightMatrix;
// The inverse of the 3 x 3 the meshes' matrices are built on (the matrix stack's first after
// mGenerateW2V - scaled by Lara's poison, where mW2V keeps rows 0 and 2 unscaled): where a
// mesh stands in the level, ResetLighting (log 1084). [row][column].
extern float mW2VStackInverse[3][3];
// The same 3 x 3 forward, and mW2V's (the exe's w2v_matrix, 0x753C30: with Lara's poison rows 0 and 2 unscaled) - [row][column].
// A light is placed for a mesh's lighting with them (lighting.cpp ResetLighting, log 1088).
extern float mW2VStack[3][3];
extern float mW2VRot[3][3];
extern GFXMATRIX D3DInvCameraMatrix;

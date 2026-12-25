#pragma once
#include "../global/types.h"

// CreateSkinningData marks a mesh whose vertices are supplied entirely by the
// skinning code (Lara's fully-matched skin joints, and the three hair meshes) by
// shifting its vertex count into the header word's HIGH byte - the encoding
// ProcessMeshData then reads back as "no vertices of its own". That trick is the
// ONLY legitimate reason for a mesh header word with a zero low byte, so the set
// of meshes it was applied to is recorded here: any OTHER mesh with a zero low
// byte is a genuine high-vertex mesh (512, 768, ...) and must be read as a full
// 16-bit count. Recorded and consulted as raw mesh pointers, because the two
// sides index meshes[] differently (the loader stores each pointer twice).
void NoteSkinShiftedMesh(const int16_t* mesh_ptr);
bool IsSkinShiftedMesh(const int16_t* mesh_ptr);

// A BROADER set, and a different question: which meshes have polygons that index
// vertices the mesh does not own? Every one of Lara's 14 joint meshes does. A
// fully-matched joint is the shifted case above (nVerts 0, every vertex supplied
// by the skinning code), but a BENDING joint - the two knees and the two elbows,
// whose stock mesh is a 15-vertex sleeve of three 5-vertex rings - keeps its
// middle ring as its own vertices and takes the other two rings from the limb
// meshes above and below it. OptomiseSkinningData rewrites such a mesh to hold
// only that middle ring (nVerts 5) while its polygons still index 0..14, the
// upper 10 being written into MyVertexBuffer by SkinVerticesToScratch just
// before the mesh is drawn. Those indices are therefore CORRECT and must be
// bounds-checked against MyVertexBuffer's capacity, not against nVerts.
void NoteSkinSuppliedMesh(const int16_t* mesh_ptr);
bool IsSkinSuppliedMesh(const int16_t* mesh_ptr);

void ResetSkinShiftedMeshes();

void PushXYZ();
void PopXYZ();
void CreateSkinningData();
void OptomiseSkinningData();

#pragma once
#include <stdint.h>

// FLEP Customize category 6: `horizon_rotation_speed` - a single field, the
// per-frame Y-rotation increment applied to the level's horizon/sky mesh.
// ABC authors it on L7/L8 ("violentnight"/"killingsantaclaus", speed -50) so
// the end-game sky slowly spins; every other level leaves it unset. Field
// order and behaviour are a verbatim transcription of `cbCustomizeMine`
// case 6 and `rotate_horizon` in the C source embedded in the level's
// patches.dll (the same FLEP/libtcc source recipe as the minecart and the
// Lucille's crossbow-grenade table). See port-changes.md "FLEP horizon
// rotation".
void NGFlepRegisterHorizonRotationSpeed(int32_t level, int16_t speed);

// Publishes the current level's speed and resets the rotation accumulator to
// 0 - call from InitialiseObjects, like MineCartSetup. The reset on every
// call (including a savegame restore) is faithful: `horizon_rotation` is not
// part of the TRNG savegame format, so the original resets it right along
// with `horizon_rotation_speed` whenever its own per-level init runs.
void NGFlepHorizonRotationSetup();

// True when the current level authored a nonzero category-6 record.
bool NGFlepHorizonRotationActive();

// rotate_horizon, verbatim: phd_RotY(horizon_rotation) then advance the
// accumulator by the configured speed. Call once per frame the horizon sky
// mesh is drawn, inside its matrix and before phd_PutPolygonSkyMesh.
void NGFlepRotateHorizon();

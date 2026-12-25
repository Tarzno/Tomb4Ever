#pragma once

#include <cstdint>

struct NG_FLEP_IMAGE;

// eSSe, TREP's per-level settings (log 785). AoD Redux and Himalayan Mysteries
// ship SCRIPT2.DAT: one 2791-byte record per level, and a routine hooked at
// the start of S_LoadLevelFile (exe 0x474B23 -> 0xC42010) that copies the
// record of the level being loaded into about 125 exe operands and data
// words. So for those addresses the bytes of the exe ON DISK are not what
// runs. See esse.cpp.

// Start of a level load: picks the level's record, has the exe detectors run
// again over an image with the record written in, and applies what no
// detector stands for (item names, creature damages, the TREP bar).
void EsseLevelLoad(int32_t level_file_number);

// Writes the current record into a freshly loaded exe image (called by the
// image loader for every exe image).
void EssePatchImage(NG_FLEP_IMAGE *image);

// The level's Volumetric FX (log 905): the loader writes record +8 over the
// setup dialog's setting (0x753941) at every level load, so the player's
// choice never reaches a level. 1 = volumetric, 0 = distance fog, -1 = no
// record (not an eSSe game).
int32_t EsseVolumetric();

// The record's loading picture ("screens\peru.bmp"), or NULL.
const char *EsseLoadingPicture();
// The picture TREP's load screen shows for a SCRIPT level number (exe
// 0xC45B80 indexes the records by the new level's number, not by the level
// file's as the loader does). NULL without eSSe.
const char *EsseLoadingPictureForLevel(int32_t level);

// A string of STRINGS2.DAT (TREP's own texts), or NULL.
const char *TrepExtraString(int32_t index);

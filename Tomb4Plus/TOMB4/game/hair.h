#pragma once
#include "../global/types.h"

enum LaraHairUpdateType {
	LARA_HAIR_UPDATE_TYPE_BRAID,
	LARA_HAIR_UPDATE_TYPE_PIGTAILS_LEFT,
	LARA_HAIR_UPDATE_TYPE_PIGTAILS_RIGHT,
};

// Which hair Lara wears: the level's flags word (GF_YOUNGLARA: two pigtails, else the braid) or the game's own
// choice (`Customize= CUST_HAIR_TYPE`, a manifest's "hair_type"). Fixed when the level's flags are read, as
// TRNG's 0x4A6E6C (patches 0xAA / 0xAB), which the exe's six hair sites test in place of the flags word -
// the skin's hair vertices among them (0x43115C). Log 1226.
void SetLaraHairForLevel();
bool LaraHairIsPigtails();
void ControlLaraHair(int16_t* cutscene_frame);

void InitialiseHair();
void HairControl(bool in_cutscene, LaraHairUpdateType lara_hair_update_type, int16_t* cutscenething);
void GetCorrectStashPoints(int32_t pigtail, int32_t hair_node, int32_t skin_node);
void DrawHair();

extern HAIR_STRUCT hairs[2][7];

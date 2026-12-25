#pragma once
#include "../../global/types.h"
#include "../trng/trng_flep_image.h"

// What T4Larson's TREP exes (Henschel Mysteries, The Jerusalem Project; the earlier one of Wessely's Last Will, log 1326,
// has about half of it) change besides their scripts (log 1300):
// the diary in the LOAD GAME item, the keypad (slot 258), Lara's health carried on, the title's logo on call, and
// a dozen small ones. Every field is read from the game's own exe; in any other game all of them are off.
// The exe sites are listed in docs/trep-esse-games.md, last section.
struct TREP_EXTRAS {
	// The inventory
	bool no_save_item;           // 0x43C3BA: NOPs - no SAVE GAME item, the LOAD GAME item has all three options
	int32_t diary_label;         // 0x43D20B -> 0xC48E80: STRINGS2 number of the third option's text, -1: the usual "Examine"
	bool diary_screen;           // 0x43EC91 -> 0xC41930
	bool diary_key;              // 0x448BEF -> 0xC4A000: TAB opens the diary
	bool examine1_own;           // 0x43EA74 ff.: INV_EXAMINE1 with angles and distance of its own
	int16_t examine1_scale, examine1_xrot, examine1_yrot, examine1_zrot;
	bool pickup_text;            // 0x47D981 -> 0xC41D30: STRINGS2 string 0 under the picture of the SAVE GAME item
	bool pistols_counted;        // 0x43E3E3 ff.: the pistols' ammunition is counted, and an item of its own
	int16_t pistols_pickup;
	bool empty_gun_asks_pistols; // 0x42D81C -> 0xC49942: pistols only when she has them loaded, else no weapon

	// The level
	bool keypad;                 // 0x457575 -> 0xC459D0: slot 258 is a keypad, its OCB the code
	bool corpses_stay;           // 0x44938A, 0x441841: a dead creature's count is not started
	bool holes_position_saved;   // 0x45D8F6, 0x45D913: puzzle holes keep their place in a savegame
	bool scenery_position_saved; // 0x45D949: so do the ANIMATING slots
	bool pulse_light_ocb;        // 0x456878 -> 0xC49510: the pulsing light's speed, size and colour from its OCB
	bool baboon_stays_dead;      // 0x401F12: NOPs
	bool guide_from_swap3;       // 0x45BA0D ff.: the Guide's open mouth from MESHSWAP3
	bool beetle_plain;           // 0x44548F ff.: the clockwork beetle does not wobble or hop; used up, it bursts at once
	int32_t creature_flags[7];   // the setup's flag words of seven creatures (TrepExtrasObjectFlags), -1 as stock

	// The view
	bool far_rooms_drawn;        // 0x44F018: a room behind a door beyond the far plane is entered all the same
	bool far_objects_hidden;     // 0x47DD22: an object beyond it is left out with a sky in view too
	bool credits_left;           // 0x4520FD, 0x452143: the credits' lines begin at the middle

	// The jeep (The Jerusalem Project's camel)
	bool jeep_no_lean;           // 0x466927
	int32_t jeep_spares_slot;    // 0x467C51 -> 0xC49B00: what it does not run over, -1 none

	// The title (The Jerusalem Project)
	bool title_logo_on_call;     // 0x45153D -> 0xC4A256 and the others: the logo waits for SHOW_TITLE_LOGO
	bool title_menu_small;       // 0x4518B9 -> 0xC4A200: the menu in the half-height letters
	float small_font_factor;     // 0x4A7294

	// Between the levels (The Jerusalem Project)
	bool health_carried;         // 0x45120E -> 0xC49F00, 0x451E17 -> 0xC49F14
	int16_t health_least;

	// eSSe's tail, per level (0x451D76 -> 0xC49600)
	bool esse_tail;
	uint8_t rope_sprite[16];
	int16_t rope_sound[16];
	bool wraith_straight;        // +0xB17: a wraith goes straight for any target
	bool jeep_no_heavy;          // +0xB18: no HEAVY triggers from the jeep
	bool jeep_silent;            // +0xD38: no speedometer, exhaust smoke or brake light
	bool jeep_hits_balls;        // +0xD3E
	bool jeep_hits_spikes;       // +0xD3F
};

TREP_EXTRAS TrepExtrasOff();   // as in every other game
extern TREP_EXTRAS trep_extras;

bool TrepT4LAnimationGuard(const NG_FLEP_IMAGE &img);
void TrepExtrasDetect(const NG_FLEP_IMAGE &img);
void TrepExtrasEsseTail(const uint8_t *record, size_t size);   // the level's record, or NULL
void TrepExtrasObjectFlags();                                  // after the slots' setup

// The diary
void TrepDrawDiary(int32_t shade);
bool TrepDiaryKeyPressed();

// The keypad
void TrepKeypadCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll);

// Lara's health, kept as a level ends and put back as the next begins
void TrepHealthKeep();
void TrepHealthPutBack();

// The title
void TrepTitleReset();
int32_t TrepTitleLogoAlpha();   // 0: not shown (yet); steps by one a call

// T4P_DEBUG_TREP_KEYS="<frame>:<key>[;...]" (up, down, left, right, select, option): a key press in the keypad and,
// counted from its opening, in the inventory of these games.
void TrepDebugKeys(int32_t frame);

#pragma once

#define MAX_PICKUP_DISPLAYABLE_LIFETIME 45

extern void T4PlusSetValidLaraGunType();

extern int32_t T4PlusGetInventoryCount(int16_t object_number);
extern void T4PlusSetInventoryCount(int16_t object_number, int32_t count, bool update_weapon_state);
// show_name captions the notifier with the item's inventory name. Only TRNG
// flipeffect 48 with (E)=1 asks for it, in a game whose manifest sets
// caption_scripted_pickups (Kitten Adventure); a real floor pickup never does.
extern void T4ShowObjectPickup(int32_t object_number, int16_t displayable_lifetime, bool show_name = false, int16_t inv_index = -1);
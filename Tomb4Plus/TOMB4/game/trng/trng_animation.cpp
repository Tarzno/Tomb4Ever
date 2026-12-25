#include "../../tomb4/pch.h"
#include "../gameflow.h"
#include "trng_script_parser.h"
#include "trng_animation.h"
#include "../../specific/input.h"
#include "../lara.h"
#include "trng_env_condition.h"
#include "trng_triggergroup.h"
#include "trng.h"
#include "trng_test_position.h"
#include "trng_keypad.h"
#include "trng_flipeffect.h"
#include "trng_condition.h"
#include "../items.h"
#include "../objects.h"
#include "../control.h"
#include "../collide.h"
#include "../effects.h"
#include "../lara_states.h"
#include "../../specific/3dmath.h"
#include "../../tomb4/mod_config.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../objects/general/parallel_bars.h"
#include "../tomb4fx.h"
#include "../laraflar.h"
#include "../traps.h"
#include "../senet.h"
#include "../moveblok.h"
#include "../../specific/specificfx.h"
#include "../../specific/function_stubs.h"
#include "../../specific/file.h"
#include <vector>

// T4P_DEBUG_NG_ANIMATION_TRACE=1 - trace every Animation= record's gates, so a
// "pressing ACTION does nothing" report can be split into "the record never
// matched" vs "it matched and something later undid it".
static bool ng_anim_trace_enabled() {
	static int32_t cached = -1;
	if (cached < 0)
		cached = T4P_GETENV("T4P_DEBUG_NG_ANIMATION_TRACE") ? 1 : 0;
	return cached != 0;
}

// The alignment runs once a frame for as long as the key is held, so both of
// the traces below would otherwise write a line every frame for as long as the
// player leans on ACTION. Print only when something actually changed.
static bool ng_anim_trace_changed(int32_t key) {
	static int32_t last[2] = { -1, -1 };
	int32_t slot = (key & 0x40000000) ? 1 : 0;
	if (last[slot] == key)
		return false;
	last[slot] = key;
	return true;
}

// The KEY1_RELEASED bit ($8000) inverts the key test ("true only when the
// keys are NOT DOWN"). NG_Center also accepts it inside the Key2 field
// (e.g. KEY1_RELEASED+KEY2_DUCK), so each field honours its own bit;
// the bit in Key1 applies to both fields per the manual.
#define NG_ANIM_TEST_INPUT(animation_flag, input_flag, key_number, return_variable) \
if (animation->key_number & animation_flag) { \
	if ((animation->key_1 & KEY1_RELEASED) || (animation->key_number & KEY1_RELEASED)) {\
		if (input & input_flag) { \
			return_variable = false; \
		} \
	} else { \
		if (!(input & input_flag)) { \
			return_variable = false; \
		} \
	} \
}

// Scan codes (FAN_KEYS_AS_SCANCODE): Key1 and Key2 are one keyboard code each; KEY1_RELEASED in Key1 turns both around.
static bool NGAnimationScancodesOk(const NG_ANIMATION *animation) {
	const bool released = (animation->key_1 & KEY1_RELEASED) != 0;
	const uint16_t keys[2] = { (uint16_t)(animation->key_1 & (KEY1_RELEASED - 1)), animation->key_2 };
	for (int32_t i = 0; i < 2; i++) {
		if (keys[i] && NGScancodeIsDown(keys[i]) == released)   // 0: not given (the parser makes IGNORE 0)
			return false;
	}
	return true;
}

static int16_t ng_animation_slot_group_kept[ITEM_COUNT];
static bool ng_animation_slot_trace_enabled();

// One Animation= record (item = Lara) or AnimationSlot= record (item = a creature or other object of its slot; log 1209),
// in TRNG's order (EseguireAnimazioneScript, 1.3.0.7 0x10055a58; Paolone's source 21213): is its animation running
// already, the keys, then the state / animation list, then the environment conditions. Returns true when all held -
// TRNG's "true", whether the record then starts its animation at once or first walks Lara into place - and
// GestioneAnimazioni (0x10056a81..0x10056b3a) tests no further record of Lara's that frame (log 1181).
static bool NGTestAnimation(NG_ANIMATION *animation, ITEM_INFO *item) {
	if (animation) {
		const bool is_lara = item == lara_item;
		const int32_t item_number = is_lara ? lara.item_number : (int32_t)(item - items);
		const int32_t first_animation = is_lara ? 0 : objects[item->object_number].anim_index;
		const int32_t own_animation = item->anim_number - first_animation;
		const int32_t wanted_animation = (int16_t)animation->animation_index;
		const bool performs_group = (animation->fan_flags & FAN_PERFORM_TRIGGER_GROUP) != 0;

		// The record's own animation is running: refused before anything else, and the next record gets its turn
		// (0x10055aa8-0x10055b3f). Until log 1209 the port took it for a match while the keys were held - the animation did
		// not start again, but no later record was tested and the record's hand and state flags were set every frame.
		if (!performs_group) {
			if (animation->fan_flags & FAN_RANDOM) {
				if (own_animation >= wanted_animation && own_animation < wanted_animation + animation->environment.extra)
					return false;
			} else if (own_animation == wanted_animation) {
				return false;
			}
		}

		// The keys first (1.3.0.7 0x10055cdc-0x10055f10).
		bool keys_ok = true;
		if (animation->fan_flags & FAN_KEYS_AS_SCANCODE) {
			keys_ok = NGAnimationScancodesOk(animation);
		} else {
			NG_ANIM_TEST_INPUT(KEY1_UP, IN_FORWARD, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_DOWN, IN_BACK, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_LEFT, IN_LEFT, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_RIGHT, IN_RIGHT, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_JUMP, IN_JUMP, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_DRAW_WEAPON, IN_DRAW, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_ACTION, IN_ACTION, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_WALK, IN_WALK, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_LOOK, IN_LOOK, key_1, keys_ok);
			NG_ANIM_TEST_INPUT(KEY1_ROLL, IN_ROLL, key_1, keys_ok);

			NG_ANIM_TEST_INPUT(KEY2_USE_FLARE, IN_FLARE, key_2, keys_ok);
			NG_ANIM_TEST_INPUT(KEY2_DUCK, IN_DUCK, key_2, keys_ok);
			NG_ANIM_TEST_INPUT(KEY2_DASH, IN_SPRINT, key_2, keys_ok);
		}

		// A record that performs a TriggerGroup performs it once per press: TRNG keeps the group it
		// last performed from a record (TriggerGroupInProgress, 1.3.0.7 0x1023b5d8, written at
		// 0x10056826), refuses that record again while it is the one kept (0x10055f53-0x10055f79), and
		// forgets it when that record's keys are not held (0x10055f20-0x10055f43) or a level starts
		// (InizializzaStartLivello, 0x100b40f5). A record without keys therefore performs its group
		// once, until another record performs another group (log 1181).
		// TRNG has ONE such number for Lara and every creature; here each creature has its own (the port's ruling, log
		// 1209) - with two creatures in different situations they would undo each other's and both groups run every frame.
		int16_t &group_in_progress = is_lara ? ng_animation_trigger_group_in_progress : ng_animation_slot_group_kept[item_number];
		const bool group_kept = performs_group && (int16_t)animation->animation_index == group_in_progress;
		if (!keys_ok) {
			if (group_kept)
				group_in_progress = -1;
		}

		// Then the state / animation list (0x10055f7e-0x10056093): a positive value is a state id, any
		// other an animation (0 is animation 0). When the list names states, one of them must be
		// Lara's; when it names animations, one of them must be hers - both, if it names both.
		bool is_valid = false;
		if (keys_ok && !group_kept) {
			bool lists_state = false, lists_animation = false;
			bool state_matches = false, animation_matches = false;
			for (int32_t i = 0; i < animation->state_or_animation_condition_count; i++) {
				const int32_t value = animation->state_or_animation_condition_array[i];
				if (value > 0) {
					lists_state = true;
					if (item->current_anim_state == value)
						state_matches = true;
				} else {
					lists_animation = true;
					if (own_animation == -value)
						animation_matches = true;
				}
			}
			is_valid = (!lists_state || state_matches) && (!lists_animation || animation_matches);
		}

		if (is_lara && ng_anim_trace_enabled()) {
			static int32_t last_key = -1;
			int32_t key = (int32_t)animation->animation_index | (is_valid ? 0x10000 : 0) |
			              (lara_item->anim_number << 17);
			if (key != last_key) {
				last_key = key;
				fprintf(stderr, "NGANIM: rec anim/group=%d fan=%#x env=%d dist=%d "
				        "lara anim=%d state=%d water=%d pos=(%d,%d,%d) yrot=%d -> after cond/keys is_valid=%d%s\n",
				        (int32_t)animation->animation_index, (uint32_t)animation->fan_flags,
				        (int32_t)animation->environment.env_condition,
				        (int32_t)animation->environment.distance_for_env,
				        (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state,
				        (int32_t)lara.water_status, lara_item->pos.x_pos, lara_item->pos.y_pos,
				        lara_item->pos.z_pos, (int32_t)lara_item->pos.y_rot, (int32_t)is_valid,
				        group_kept ? " (group kept: performed once already)" : "");
				fflush(stderr);
			}
		}

		if (!is_valid)
			return false;

		if (is_valid) {
			ng_env_position.written = false;
			// An environment word of 0 is "no condition" (TRNG: `if (pAnimazione->Environment)`); the parser makes IGNORE 0.
			TestEnvConditionTripletResult result;
			if (animation->environment.env_condition == 0) {
				result.is_valid = true;
			} else {
				result = TestEnvConditionTriplet(&animation->environment, animation->fan_flags & FAN_ALIGN_TO_ENV_POS, is_lara ? -1 : item_number);
			}

			if (is_lara && ng_anim_trace_enabled() && ng_anim_trace_changed(
			            (int32_t)result.is_valid | (result.seek_item << 1))) {
				fprintf(stderr, "NGANIM:   env result=%d seek_item=%d test_pos=%d\n",
				        (int32_t)result.is_valid, (int32_t)result.seek_item,
				        (int32_t)result.test_position_id);
				fflush(stderr);
			}

			if (!result.is_valid)
				return false;

			if (result.is_valid) {
				if (!is_lara) {
					// A creature is put there at once, also after a test position (0x100563a1). Where the flags want ITSELF to
					// stand: TRNG's routine reads Lara and would put the creature on her spot (the port's ruling, log 1209).
					if ((animation->fan_flags & FAN_ALIGN_TO_ENV_POS) && ng_env_position.written) {
						item->pos.x_pos = ng_env_position.x;
						item->pos.y_pos = ng_env_position.y;
						item->pos.z_pos = ng_env_position.z;
						item->pos.y_rot = ng_env_position.orient;
					}
				} else if (animation->fan_flags & FAN_ALIGN_TO_ENV_POS) {
					if (!is_mod_trng_version_equal_or_greater_than_target(1, 1, 9, 8)) {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGTestAnimation: unknown behaviour for FAN_ALIGN_TO_ENV_POS in current engine version!");
					}

					ng_animation_target_item = result.seek_item;
					ng_animation_target_test_position = result.test_position_id;

					if (ng_animation_target_item >= 0 && ng_animation_target_test_position >= 0) {
						NG_TEST_POSITION* test_position = &current_test_positions[ng_animation_target_test_position];
						PHD_VECTOR target_position = NGCalculatePositionForTestPosition(test_position);

						lara.GeneralPtr = 0;

						{
							ITEM_INFO* target = T4PlusGetItemInfoForID(ng_animation_target_item);
							if (NGTestPositionPlaceRound(test_position, lara_item)) {
								// TPOS_ROUND_HORIENT: she is there at once, nothing to walk to.
								ng_animation_target_item = -1;
								ng_animation_target_test_position = -1;
							} else if (target) {
								bool fast_alignment = test_position->flags != 0xffff && (test_position->flags & TPOS_FAST_ALIGNMENT);
								// Align against the facing the test matched (TPOS_*_HORIENT).
								const int16_t own_yrot = NGTestPositionTurnItem(target);
								int16_t facing = 0;
								const bool own_facing = NGTestPositionOwnFacing(test_position, target, &facing);
								if (fast_alignment) {
									// TPOS_FAST_ALIGNMENT: snap Lara straight onto the
									// position instead of walking her into place.
									AlignLaraPosition(&target_position, target, lara_item);
									target->pos.y_rot = own_yrot;
									if (own_facing)
										lara_item->pos.y_rot = facing;
								} else if (!NGTestLaraDistance(&target_position, target, lara_item)) {
									target->pos.y_rot = own_yrot;
									if (!NGMoveLara(false)) {
										result.is_valid = false;
									}
								} else {
									AlignLaraPosition(&target_position, target, lara_item);
									target->pos.y_rot = own_yrot;
									if (own_facing)
										lara_item->pos.y_rot = facing;
								}
							}
						}
					} else if (ng_env_position.written) {
						// No test position matched: TRNG puts Lara at once where the ENV_POS_* flags of the
						// record's conditions want her - x, y, z and facing (1.3.0.7 0x100563ae; Paolone's
						// source 21547, "farlo in modo immediato"). With HORTOGONAL alone that only squares her
						// facing; a strip or corner also moves her onto its line within the sector (log 1145).
						const int32_t from_x = lara_item->pos.x_pos, from_z = lara_item->pos.z_pos;
						const int16_t from_rot = lara_item->pos.y_rot;
						lara_item->pos.x_pos = ng_env_position.x;
						lara_item->pos.y_pos = ng_env_position.y;
						lara_item->pos.z_pos = ng_env_position.z;
						lara_item->pos.y_rot = ng_env_position.orient;
						if (ng_anim_trace_enabled()) {
							fprintf(stderr, "NGANIM:   align to env position: (%d,%d) yrot=%d -> (%d,%d) yrot=%d\n",
							        from_x, from_z, (int32_t)from_rot, lara_item->pos.x_pos, lara_item->pos.z_pos,
							        (int32_t)lara_item->pos.y_rot);
							fflush(stderr);
						}
					}
					// else: none of the record's conditions carries a position flag. TRNG would use the place the
					// last such condition stored - any earlier test, any frame before - and move Lara there; the
					// port leaves her where she is (a deviation, log 1145; no installed record has this shape).
				}

				if (is_lara && ng_anim_trace_enabled() && ng_anim_trace_changed(
				            0x40000000 | (int32_t)result.is_valid | (lara_item->pos.x_pos << 1))) {
					fprintf(stderr, "NGANIM:   after alignment is_valid=%d lara anim=%d pos=(%d,%d,%d) "
					        "rot=(%d,%d,%d) IsMoving=%d MoveCount=%d\n",
					        (int32_t)result.is_valid, (int32_t)lara_item->anim_number,
					        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
					        (int32_t)lara_item->pos.x_rot, (int32_t)lara_item->pos.y_rot,
					        (int32_t)lara_item->pos.z_rot,
					        (int32_t)lara.IsMoving, (int32_t)lara.MoveCount);
					fflush(stderr);
				}

				// A negative index is a record for TRNG's diagnostics only: it starts nothing, and
				// GestioneAnimazioni goes on to the next record (0x10056ade-0x10056b27).
				if (wanted_animation < 0)
					return false;

				if (result.is_valid) {
					if (is_lara) {
						ng_animation_target_item = -1;
						ng_animation_target_test_position = -1;
					}

					// An ENV_ITEM_TEST_POSITION condition is a SEARCH: it walks
					// the room for the item Lara is positioned against. That
					// item is the group's "found item", and a TriggerGroup
					// performed from here reaches it through
					// TGROUP_USE_FOUND_ITEM_INDEX - TRBiohazard's breakable
					// underwater wall is exactly that shape (condition 14
					// "found item not yet active", then an action on the same
					// found item). The search itself notes it (trng_env_condition.cpp,
					// log 1253).

					int32_t started = wanted_animation;
					if (performs_group) {
						NGTriggerGroupFunction(animation->animation_index, 0);
						group_in_progress = (int16_t)animation->animation_index;
					} else {
						// FAN_RANDOM: one of <extra> animations from this one on (0x10056846).
						if ((animation->fan_flags & FAN_RANDOM) && animation->environment.extra)
							started += GetRandomControl() % animation->environment.extra;
						if (is_lara || first_animation + started < num_anims) {
							// A creature keeps the speed it has (EseguiAnimNemico, source 25201).
							NGSetItemAnimation((uint16_t)item_number, started, true, !(animation->fan_flags & FAN_KEEP_NEXT_STATEID), is_lara, false);
						} else {
							NGLog(NG_LOG_TYPE_ERROR, "AnimationSlot=: slot %d has no animation %d", (int32_t)item->object_number, started);
							return true;
						}
					}

					if (!is_lara && ng_animation_slot_trace_enabled()) {
						fprintf(stderr, "ANIM_SLOT: gc=%u item %d (slot %d) anim %d -> %s %d (fan %#x env %#x) now anim %d frame %d state %d goal %d pos=(%d,%d,%d) yrot=%d\n",
						        (uint32_t)GlobalCounter, item_number, (int32_t)item->object_number, own_animation, performs_group ? "group" : "anim",
						        started, (uint32_t)animation->fan_flags, (uint32_t)animation->environment.env_condition,
						        (int32_t)(item->anim_number - first_animation), (int32_t)(item->frame_number - anims[item->anim_number].frame_base),
						        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
						        (int32_t)item->pos.y_rot);
						fflush(stderr);
					}

					// The flags from here on are tested outside that branch, in the order of 0x100568ee-0x10056a4e. The hand
					// flags are Lara's also in a creature's record (it can free or tie up her hands), and so is her place.
					if (animation->fan_flags & FAN_SET_FREE_HANDS) {
						lara.gun_status = LG_NO_ARMS;
					}
					// FAN_SET_FREE_HANDS_TEMP makes the free-hands record of flipeffect 211 - SospendiHardCoded(AnimIndex, -1):
					// gun_status, gun_type, request_gun_type and Lara's flag byte cleared, put back on the first frame Lara is
					// not in this animation (log 1001; until then only gun_status, from a variable no save kept).
					if (animation->fan_flags & FAN_SET_FREE_HANDS_TEMP) {
						NGSetTemporaryFreeHandsUntilAnimation(animation->animation_index);
					}
					if (animation->fan_flags & FAN_SET_BUSY_HANDS) {
						lara.gun_status = LG_HANDS_BUSY;
					}

					// TRNG sets Lara's state also for a creature's record; here the creature's (the port's ruling, log 1209).
					if (animation->fan_flags & FAN_SET_NEUTRAL_STATE_ID) {
						item->current_anim_state = 69;
					}

					// FAN_SET_LARA_PLACE: Lara is in her new place from the START of the animation, in every DLL generation
					// (1.3.0.7 0x10056981, 1.2.2.6 0x100440bc, Requiem's 0x1004dadd) and like the exe's own climb out of the water
					// (LaraTestWaterClimbOut). Extra is the PLACE_ constant, numbered as lara.water_status. Until log 1210 the port
					// set it on the first frame she was out of the animation, from a variable no save kept: a save made during the
					// climb from the water onto a ladder threw her off the ladder when the climb ended.
					if (animation->fan_flags & FAN_SET_LARA_PLACE) {
						const bool from_water = lara.water_status == LW_SURFACE || lara.water_status == LW_UNDERWATER;
						lara.water_status = animation->environment.extra;

						// From the water onto a ladder her hands are busy, as after any grab of one and as in the exe's climb out
						// of the water. No installed record says so (FAN_SET_BUSY_HANDS), so on Windows she can draw on that
						// ladder, and when she lets go the pistols stay in her hands (the port's ruling, log 1210). A weapon still
						// out - the harpoon, pistols on their way to the holsters - is put away at once. Every way off a ladder
						// frees her hands again.
						if (is_lara && from_water && lara.water_status == LW_ABOVE_WATER && lara.climb_status &&
						        !(animation->fan_flags & (FAN_SET_FREE_HANDS | FAN_SET_FREE_HANDS_TEMP))) {
							LaraHolsterDrawnWeaponsAtOnce("a climb from the water onto a ladder");
							if (lara.gun_status == LG_NO_ARMS || (lara.gun_status == LG_READY && lara.gun_type == WEAPON_FLARE))
								lara.gun_status = LG_HANDS_BUSY;
						}
					}

					if (animation->fan_flags & FAN_START_FROM_EXTRA_FRAME) {
						item->frame_number += animation->environment.extra;
					}

					// FAN_SET_ADDEFFECT (1.3.0.7 0x100569b9-0x10056a00; Paolone's source 21740): the object
					// becomes the current item and flipeffect 87 runs with Extra - 1 as its whole timer
					// word - AddEffect record (Extra - 1) & 0xff + 1 for ((Extra - 1) >> 8) & 0x7f
					// seconds, 0 = until removed. After the animation or the TriggerGroup alike, as the
					// flag tests in TRNG sit outside that branch (log 1191).
					if (animation->fan_flags & FAN_SET_ADDEFFECT) {
						NGStoreItemIndexCurrent((int16_t)item_number);
						NGExecuteFlipEffect(0, 87, (int16_t)(uint16_t)(animation->environment.extra - 1),
						                    SCANF_DIRECT_CALL);
					}

					if ((animation->fan_flags & FAN_DISABLE_GRAVITY) && (animation->fan_flags & FAN_ENABLE_GRAVITY)) {
						NGLog(NG_LOG_TYPE_ERROR, "NGTestAnimation: contradictory gravity flags!");
						item->gravity_status = 0;
					} else {
						if (animation->fan_flags & FAN_DISABLE_GRAVITY) {
							item->gravity_status = 0;
						} else if (animation->fan_flags & FAN_ENABLE_GRAVITY) {
							item->gravity_status = 1;
						}
					}
				}
			}
		}
		return true;
	}
	return false;
}

// TRNG's patch 0x137 at exe 0x447121 (ItemPushLara): the whole "Lara was
// shoved" reaction - hit direction, the push-away animations 125-128, the
// injury sound - is skipped when the level has
// Customize=CUST_DISABLE_PUSH_AWAY_ANIMATION, or while Lara plays an animation
// whose Animation= record carries FAN_DISABLE_PUSHAWAY (DLL 0x1007b0f5, list
// 0x103daa0e). The push out of the enemy's box itself stays.
bool NGDisablePushAway() {
	if (!ng_script_is_trng || gfCurrentLevel >= MAX_NG_LEVELS)
		return false;
	if (ng_disable_push_away[gfCurrentLevel])
		return true;
	if (ng_levels[gfCurrentLevel].records && lara_item) {
		const int32_t lara_anim = lara_item->anim_number - objects[LARA].anim_index;
		const int32_t animation_count = ng_levels[gfCurrentLevel].records->animation_count;
		for (int32_t i = 0; i < animation_count; i++) {
			const int32_t record_id = ng_levels[gfCurrentLevel].records->animation_table[i].record_id;
			const NG_ANIMATION *animation = &ng_levels[gfCurrentLevel].records->animation_table[record_id].record;
			if ((animation->fan_flags & FAN_DISABLE_PUSHAWAY) && animation->animation_index == lara_anim)
				return true;
		}
	}
	return false;
}

// T4P_DEBUG_ANIM_RECORD="anim,key1,key2,fan,env,dist" (numbers in C notation): one more Animation= record, tested after
// the level's own every frame, no state condition - to run a record shape no installed level gives a handy place for
// (log 1145: FAN_ALIGN_TO_ENV_POS with ENV_POS_* flags; e.g. "9999,0x200,0,0x4800,0x1800,0" = on LOOK, perform the
// absent TriggerGroup 9999 after putting Lara on IN_THE_MIDDLE + HORTOGONAL's spot).
static NG_ANIMATION *NGDebugAnimationRecord() {
	static int32_t parsed = -1;
	static NG_ANIMATION record;
	if (parsed < 0) {
		parsed = 0;
		if (const char *spec = T4P_GETENV("T4P_DEBUG_ANIM_RECORD")) {
			unsigned long v[7] = {};
			char *end = (char *)spec;
			int32_t n = 0;
			while (n < 7 && *end) {
				v[n++] = strtoul(end, &end, 0);
				if (*end == ',') end++;
				else break;
			}
			if (n == 6 || n == 7) {
				record.animation_index = (uint16_t)v[0];
				record.key_1 = (uint16_t)v[1];
				record.key_2 = (uint16_t)v[2];
				record.fan_flags = (uint16_t)v[3];
				record.environment.env_condition = (uint16_t)v[4];
				record.environment.distance_for_env = (int16_t)v[5];
				record.environment.extra = (uint16_t)v[6];
				parsed = 1;
				fprintf(stderr, "ANIM_RECORD: anim=%u key1=%#x key2=%#x fan=%#x env=%#x dist=%d extra=%u\n",
				        record.animation_index, record.key_1, record.key_2, record.fan_flags,
				        record.environment.env_condition, (int32_t)record.environment.distance_for_env,
				        (uint32_t)record.environment.extra);
			} else {
				fprintf(stderr, "ANIM_RECORD: need six or seven numbers, got \"%s\"\n", spec);
			}
		}
	}
	return parsed ? &record : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// AnimationSlot= records (script block 0x28; log 1209): an Animation= record for the objects of a SLOT - a creature's own
// animation rules. TRNG keeps up to 512 a level (StrAnimObjScript, count 0x103cb7bd, 0x56 bytes each: slot, action type, an
// Animation= record) and tests them from its numeric patch 0x12F at the head of the exe's object drawing (0x44F609 ->
// 0x100d0615; AnalisiDrawAnimating, source 23341). So:
//  * a creature's records are tested once a frame, and only while its room is drawn and it is not invisible;
//  * ALL its records are tested in order - no "first match only" as for Lara -, each seeing what the one before it did;
//  * the new animation is on screen in the same frame;
//  * an object the engine draws with another routine (a flare, a dart, a missile, the spikes) is never asked.
// The second field, ActionType, is read and used for nothing but TRNG's diagnostics; the manual's "negative number = the old
// animation to replace, at its first frame" is built in no version. Ignored here as well (the port's ruling, log 1209).
struct NG_ANIMATION_SLOT {
	int16_t slot = -1;
	int16_t action_type = 0;
	NG_ANIMATION animation = {};
};

#define MAX_NG_ANIMATION_SLOTS 512
static std::vector<NG_ANIMATION_SLOT> ng_animation_slots[MAX_NG_LEVELS];
static bool ng_animation_slots_due = false;

static bool ng_animation_slot_trace_enabled() {
	static const bool enabled = T4P_GETENV("T4P_DEBUG_ANIM_SLOT_TRACE") != nullptr;
	return enabled;
}

void NGAnimationSlotsClear(int32_t level) {
	if (level >= 0 && level < MAX_NG_LEVELS)
		ng_animation_slots[level].clear();
}

void NGAnimationSlotAdd(int32_t level, int16_t slot, int16_t action_type, const NG_ANIMATION &animation) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	if (ng_animation_slots[level].size() >= MAX_NG_ANIMATION_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "AnimationSlot=: more than %d records in level %d", MAX_NG_ANIMATION_SLOTS, level);
		return;
	}
	ng_animation_slots[level].push_back({ slot, action_type, animation });
	NGLog(NG_LOG_TYPE_PRINT, "AnimationSlot= (level %d): slot %d, action type %d, %s %d, flags %#x, environment %#x, distance %d, extra %u, %u states / animations",
	      level, (int32_t)slot, (int32_t)action_type, (animation.fan_flags & FAN_PERFORM_TRIGGER_GROUP) ? "TriggerGroup" : "animation",
	      (int32_t)(int16_t)animation.animation_index, (uint32_t)animation.fan_flags, (uint32_t)animation.environment.env_condition,
	      (int32_t)animation.environment.distance_for_env, (uint32_t)animation.environment.extra,
	      (uint32_t)animation.state_or_animation_condition_count);
}

void NGAnimationSlotsStartLevel() {
	for (int16_t &kept : ng_animation_slot_group_kept)
		kept = -1;
	ng_animation_slots_due = false;
}

void NGAnimationSlotItemCreated(int16_t item_number) {
	if (item_number >= 0 && item_number < ITEM_COUNT)
		ng_animation_slot_group_kept[item_number] = -1;
}

// T4P_DEBUG_ANIM_SLOT="slot,action,anim,key1,key2,fan,env,dist,extra[,state or -animation ...][;slot,...]" (numbers in C notation,
// as the script stores them: 0xffff = IGNORE): more AnimationSlot= records for the level played - no installed script has one.
static std::vector<NG_ANIMATION_SLOT> &NGDebugAnimationSlots() {
	static std::vector<NG_ANIMATION_SLOT> records;
	static bool parsed = false;
	if (parsed)
		return records;
	parsed = true;
	const char *p = T4P_GETENV("T4P_DEBUG_ANIM_SLOT");
	while (p && *p) {
		std::vector<int32_t> v;
		char *end = (char *)p;
		while (*end && *end != ';') {
			const char *from = end;
			v.push_back((int32_t)strtol(from, &end, 0));
			if (end == from)
				break;
			if (*end == ',')
				end++;
		}
		if (v.size() < 9 || (*end && *end != ';')) {
			fprintf(stderr, "ANIM_SLOT: need nine numbers or more, got \"%s\"\n", p);
			break;
		}
		const auto or_zero = [](int32_t word) { return (uint16_t)((uint16_t)word == 0xffff ? 0 : word); };
		NG_ANIMATION_SLOT r;
		r.slot = (int16_t)v[0];
		r.action_type = (int16_t)v[1];
		r.animation.animation_index = (uint16_t)v[2];
		r.animation.key_1 = or_zero(v[3]);
		r.animation.key_2 = or_zero(v[4]);
		r.animation.fan_flags = or_zero(v[5]);
		r.animation.environment.env_condition = or_zero(v[6]);
		r.animation.environment.distance_for_env = (int16_t)v[7];
		r.animation.environment.extra = or_zero(v[8]);
		for (size_t i = 9; i < v.size() && i - 9 < NG_ANIMATION_CONDTION_MAX_SIZE; i++)
			r.animation.state_or_animation_condition_array[r.animation.state_or_animation_condition_count++] = (int16_t)v[i];
		records.push_back(r);
		p = *end == ';' ? end + 1 : end;
	}
	return records;
}

// Does the exe draw an object of this kind through 0x44F600, where TRNG's patch sits? The vehicles' and TokyoSU's own routines do.
static bool NGIsDrawnAsAnimating(const OBJECT_INFO *obj) {
	const auto draw = obj->draw_routine;
	return draw && draw != (void(*)(ITEM_INFO *))1 && draw != DrawFlareInAir && draw != DrawWeaponMissile && draw != DrawScaledSpike &&
	       draw != DrawGodHead && draw != DrawPlanetEffect && draw != DrawLensFlares && draw != S_DrawDarts;
}

// Called by DrawRooms with the rooms it is about to draw the objects of. TRNG tests each object as it comes to be drawn; here
// all of them just before the first, in the same order, so that a TriggerGroup a record performs (it may kill, move or make
// objects) never changes an object list while it is walked.
void NGProcessAnimationSlots(const int16_t *rooms, int32_t room_count) {
	if (!ng_animation_slots_due)
		return;   // the scene is drawn again without a game cycle between (the picture behind an inventory)
	ng_animation_slots_due = false;
	if (!ng_script_is_trng || gfCurrentLevel >= MAX_NG_LEVELS)
		return;
	std::vector<NG_ANIMATION_SLOT> *const lists[2] = { &ng_animation_slots[gfCurrentLevel], &NGDebugAnimationSlots() };
	if (lists[0]->empty() && lists[1]->empty())
		return;

	static int16_t drawn[ITEM_COUNT];
	int32_t drawn_count = 0;
	for (int32_t i = 0; i < room_count; i++) {
		for (int16_t n = room[rooms[i]].item_number; n != NO_ITEM && drawn_count < ITEM_COUNT; n = items[n].next_item) {
			const ITEM_INFO *item = &items[n];
			if (item != lara_item && item->status != ITEM_INVISIBLE && NGIsDrawnAsAnimating(&objects[item->object_number]))
				drawn[drawn_count++] = n;
		}
	}

	const int16_t executor = NGGetItemIndexEnabledTrigger();
	for (int32_t i = 0; i < drawn_count; i++) {
		ITEM_INFO *item = &items[drawn[i]];
		const int16_t slot = item->object_number;
		for (std::vector<NG_ANIMATION_SLOT> *list : lists) {
			for (NG_ANIMATION_SLOT &record : *list) {
				// Asked again for every record: the one before may have made the object something else, or nothing.
				if (record.slot != slot || item->object_number != slot || item->status == ITEM_INVISIBLE ||
				        item->anim_number < 0 || item->anim_number >= num_anims)
					continue;
				// The manual promises the creature as the "executor" of the groups its record runs; TRNG never sets it (the
				// port's ruling, log 1209).
				NGStoreItemIndexEnabledTrigger(drawn[i]);
				NGTestAnimation(&record.animation, item);
			}
		}
	}
	NGStoreItemIndexEnabledTrigger(executor);
}

void NGProcessAnimations() {
	NGMoveLara(true);

	// T4P_DEBUG_PB_ACTION (log 1181): the ACTION Lara's own routines saw this
	// frame reaches the level's Animation= records too - TRNG tests them
	// against the same input word later in the frame (GestioneAnimazioni from
	// its per-cycle routine) - and is taken away again after them.
	const bool dbg_pb_action = ng_debug_pb_action_for_records && lara_item->hit_points > 0 && !(input & IN_ACTION);
	ng_debug_pb_action_for_records = false;
	if (dbg_pb_action)
		input |= IN_ACTION;


	// The first record that matches is the only one TRNG performs in a frame (GestioneAnimazioni,
	// 1.3.0.7 0x10056b2b-0x10056b38: `if (TestEsito==true) break;`), and it tests none while its
	// keypad is up (0x10056a71). Until log 1181 the port went on through the list, so a second
	// record could fire in the same frame on the animation the first had just started.
	bool matched = false;
	if (ng_levels[gfCurrentLevel].records) {
		int32_t animation_count = ng_levels[gfCurrentLevel].records->animation_count;
		const bool keypad_up = NGIsKeypadActive();
		for (int32_t i = 0; i < animation_count && !matched && !keypad_up; i++) {
			int32_t record_id = ng_levels[gfCurrentLevel].records->animation_table[i].record_id;
			matched = NGTestAnimation(&ng_levels[gfCurrentLevel].records->animation_table[record_id].record, lara_item);
		}
	}
	if (NG_ANIMATION *debug_record = NGDebugAnimationRecord()) {
		if (!matched)
			NGTestAnimation(debug_record, lara_item);
	}

	if (dbg_pb_action)
		input &= ~IN_ACTION;

	ng_animation_slots_due = true;
}

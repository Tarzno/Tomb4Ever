#if defined(__APPLE__) || defined(__linux__)
#include <execinfo.h>
#endif
#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "../../specific/audio.h"
#include <vector>
#include "../spotcam.h"
#include "trng_whirlpool.h"
#include "../sphere.h"
#include "../traps.h"
#include "../../specific/function_stubs.h"
#include "../../specific/input.h"
#include "../../specific/dxshell.h"   // keymap - the typed cheats' key reader
#include "../control.h"
#include "../deltapak.h"
#include "../effects.h"
#include "../objects.h"
#include "../lara.h"
#include "../lot.h"
#include "../items.h"
#include "../gameflow.h"
#include "trng.h"
#include "trng_standby.h"
#include "trng_demo.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../tomb4/tomb4plus/t4plus_mirror.h"
#include "trng_extra_state.h"
#include "trng_flep_patches.h"
#include "trng_harpoon.h"
#include "../newinv.h"   // NGInvOptionsLevelReset (log 1188)
#include "../laraswim.h"
#include "../../tomb4/tomb4plus/t4plus_environment.h"
#include "trng_globaltrigger.h"
#include "trng_script_parser.h"
#include "trng_classic_inventory.h"
#include "trng_inventory.h"   // NGWeaponCycleEnd (log 1223)
#include "trng_akyvmix02_savedata.h"
#include "trng_akyvmix03_savedata.h"
#include "trng_akyvmix03_tools.h"
#include "trng_akyvmix01_savedata.h"
#include "trng_tokyosu_savedata.h"
#include "trng_flep_savedata.h"
#include "trng_particlesystem.h"
#include "trng_cinv_savedata.h"

#include "../../tomb4/mod_config.h"
#include "../../specific/file.h"
#include "../../specific/trng_background.h"
#include "../../specific/3dmath.h"
#include "trng_animation.h"
#include "trng_triggergroup.h"
#include "trng_organizer.h"
#include "trng_keypad.h"
#include "trng_custom_bar.h"
#include "trng_elevator.h"
#include "trng_tokyosu.h"
#include "trng_blade.h"
#include "trng_rollingball.h"
#include "trng_chocolatefanflaresfx.h"
#include "trng_flipeffect.h"
#include "trng_cleaner_robot.h"
#include "trng_cranes.h"
#include "trng_drones.h"
#include "../footprnt.h"   // NGFootprintsPluginDataWritable (log 1111)
#include "trng_flep_triggers.h"
#include "trng_plugin_camera.h"   // Plugin_Camera (log 1112)
#include "trng_plugin_bass.h"     // Plugin_BASS (log 1121)
#include "trng_deserteagle.h"     // Plugin_DesertEagle (log 1128)
#include "trng_plugin_template_data.h"
#include "trng_chocolatefan.h"   // NGChocolateFanTR1DataWritable (log 1117)
#include "trng_automaticfov.h"   // NGAutomaticFovLevelStart, NGAutomaticFovDataWritable (log 1118)
#include "trng_action.h"
#include "trng_condition.h"
#include "trng_progressive_action.h"
#include "trng_akyvmix.h"
#include "../tomb4fx.h"
#include "trng_show_sprite.h"
#include "trng_scale_item.h"
#include "trng_anim_texture.h"
#include "trng_diary.h"
#include "trng_savegame_panel.h"
#include "trng_savegame_shot.h"
#include "trng_add_effect.h"
#include "trng_vscroll.h"
#include "trng_weather.h"
#include "trng_kitten.h"
#include "trng_freeclimbing.h"   // NGFreeclimbPluginDataWritable (log 1125)
#include "trng_cutscene_actor.h"
#include "trng_cutscene_camera.h"
#include "trng_speech.h"
#include "../camera.h"
#include "trng_meditation.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../objects/vehicles/kayak.h"
#include "../objects/vehicles/minecart.h"
#include "trng_fmv.h"

T4PLevelTable<NGLevelInfo, NG_LEVEL_FILE_COUNT> ng_level_info;

int32_t ng_floor_id_size = 0;
char *ng_floor_id_table = NULL;

int32_t ng_level_plugin_count = 0;
NGLevelPlugin ng_level_plugins[NG_MAX_LEVEL_PLUGINS];

int32_t ng_total_flip_rooms = 0;
int16_t ng_flip_rooms[NG_MAX_FLIP_ROOMS];

NGAnimatedTexture ng_animated_texture;
std::vector<NGTailRemap> ng_tail_remap;
std::vector<NGPartialTexture> ng_partial_textures;

int32_t ng_script_id_count = 0;
NGScriptIDTableEntry ng_script_id_table[NG_SCRIPT_ID_TABLE_SIZE];

int32_t ng_room_remap_count = 0;
uint8_t ng_room_water_intensity[NG_ROOM_WATER_INTENSITY_SIZE];   // level chunk 0x8009 (log 800)
NGRoomRemapTableEntry ng_room_remap_table[NG_ROOM_REMAP_TABLE_SIZE];

int32_t ng_static_id_count = 0;
NGStaticTableEntry ng_static_id_table[NG_STATIC_ID_TABLE_SIZE];

// TRNG's FLT_EXTRA_SOUND_TABLE (GlobTomb4.FlagsLevelTr4 & 2; 1.3.0.7 word
// 0x1037b64a): the level carries the global sound map of 2048 entries, not
// 370. TRNG sets it from chunk 0x800d's flags and again from the word the
// stock engine steps over before the sound map (Patch_62, DLL 0x100d5c47 -
// "LoadSizeDemoData"; LoadCinematic here). With it, some objects take other
// sound ids (InizializzaSuoni). It also gives chunk 0x8024's flags their bit 3
// (VER_GLOBAL_SOUND_MAP, log 1139).
void NGLevelSetGlobalSoundMap(int32_t level) {
	if (level < 0 || level >= NG_LEVEL_FILE_COUNT)
		return;
	ng_level_info[level].is_using_global_sound_map = true;

	get_game_mod_level_audio_info(level)->motorboat_idle_sfx_id = 1053;
	get_game_mod_level_audio_info(level)->motorboat_moving_sfx_id = 1055;

	get_game_mod_level_audio_info(level)->rubber_boat_idle_sfx_id = 1423;
	get_game_mod_level_audio_info(level)->rubber_boat_moving_sfx_id = 1425;
}

void NGPreloadLevelInfo(int32_t current_level, FILE *level_fp) {
	int32_t ngle_ident = 0;
	int32_t ngle_offset = 0;

	if (current_level < 0 || current_level >= NG_LEVEL_FILE_COUNT) {
		return;
	}

	// Check footer for NGLE info
	fseek(level_fp, -8L, SEEK_END);
	fread(&ngle_ident, 1, sizeof(int32_t), level_fp);
	fread(&ngle_offset, 1, sizeof(int32_t), level_fp);

	if (ngle_ident == NGLE_END_SIGNATURE) {
		ng_level_info[current_level].ngle_footer_found = true;
		fseek(level_fp, -ngle_offset, SEEK_END);

		uint16_t start_ident = 0;
		fread(&start_ident, 1, sizeof(int16_t), level_fp);
		if (start_ident == NGLE_START_SIGNATURE) {
			ng_level_info[current_level].is_ngle_level = true;
			while (1) {
				uint16_t chunk_size = 0;
				fread(&chunk_size, 1, sizeof(uint16_t), level_fp);
				uint16_t chunk_ident = 0;
				fread(&chunk_ident, 1, sizeof(uint16_t), level_fp);

				if (chunk_size == 0 || chunk_ident == 0) {
					break;
				}

				switch (chunk_ident) {
					// Level Flags
					case 0x800d: {
						uint32_t flags;
						fread(&flags, 1, sizeof(uint32_t), level_fp);
						if (flags & 0x01) {
							ng_level_info[current_level].is_using_ngle_triggers = true;
						}
						if (flags & 0x02) {
							NGLevelSetGlobalSoundMap(current_level);
						}
						break;
						default: {
							fseek(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), SEEK_CUR);
							break;
						}
					}
				}
			}
		} else {
			return;
		}
	}
}

void NGPreloadAllLevelInfo(uint32_t valid_level_count) {
	char name[80];

	for (uint32_t i = 0; i < valid_level_count && i < NG_LEVEL_FILE_COUNT; i++) {
		int16_t level_filename_id = gfLevelFilenames[i];
		if (level_filename_id >= 0) {
			snprintf(name, sizeof(name), "%s.TR4", &gfFilenameWad[gfFilenameOffset[level_filename_id]]);

			for (char *c = name; *c; c++) {
				*c = (*c == '\\') ? '/' : (char)tolower((uint8_t)*c);
			}

			FILE *level_fp = T4PFileOpen((const char *)name);
			if (level_fp) {
				NGPreloadLevelInfo(i, level_fp);
				// Until log 1225 every level's file stayed open for the whole
				// session; macOS gives a program 256 handles by default.
				fclose(level_fp);
			}
		}
	}
}

// Read one fixed-size NGLE id table out of the level, never past the end of the
// table, and always leave the stream at the end of the chunk so the walk in
// NGLoadLevelInfo stays aligned. Returns how many entries were actually stored.
//
// The reads used to be unbounded `fread(&table, 1, chunk_bytes, fp)`. No
// installed level overflows any of the three (the largest chunk seen is 6000
// entries against tables of 8192/8192/2048), but a level that did would have
// written straight past the array - and clamping without seeking the remainder
// would desync the chunk walk instead, which is why the seek is not optional.
static int32_t NGReadIdTableChunk(FILE *level_fp, void *table, size_t capacity_bytes,
                                  int32_t chunk_bytes, size_t entry_bytes, const char *what) {
	if (chunk_bytes < 0)
		chunk_bytes = 0;

	int32_t read_bytes = chunk_bytes;
	if ((size_t)read_bytes > capacity_bytes) {
		read_bytes = (int32_t)capacity_bytes;
		NGLog(NG_LOG_TYPE_ERROR,
		      "%s: level declares %d bytes (%d entries) but the table holds %d - "
		      "storing the first %d and ignoring the rest",
		      what, chunk_bytes, (int32_t)(chunk_bytes / entry_bytes),
		      (int32_t)(capacity_bytes / entry_bytes), (int32_t)(read_bytes / entry_bytes));
	}

	if (read_bytes > 0)
		fread(table, 1, read_bytes, level_fp);
	if (chunk_bytes > read_bytes)
		fseek(level_fp, chunk_bytes - read_bytes, SEEK_CUR);

	return (int32_t)(read_bytes / entry_bytes);
}

// A chunk of one count word and that many fixed-size records. Takes what the chunk
// really holds and leaves the stream at its end.
template <typename RECORD>
static void NGReadCountedRecords(FILE *level_fp, int32_t chunk_bytes, std::vector<RECORD> &out) {
	out.clear();
	int32_t remaining = chunk_bytes;
	uint16_t count = 0;
	if (remaining >= (int32_t)sizeof(count)) {
		fread(&count, 1, sizeof(count), level_fp);
		remaining -= sizeof(count);
		const int32_t fits = remaining / (int32_t)sizeof(RECORD);
		out.resize(count < fits ? count : fits);
		if (!out.empty()) {
			fread(out.data(), sizeof(RECORD), out.size(), level_fp);
			remaining -= (int32_t)(out.size() * sizeof(RECORD));
		}
	}
	if (remaining > 0)
		fseek(level_fp, remaining, SEEK_CUR);
}

void NGLoadLevelInfo(FILE* level_fp) {
	// Clear each id table to the SAME value its own chunk stores for an entry
	// the level does not define, so an id PAST the end of a chunk reads exactly
	// like an undefined id INSIDE it - which is the case every reader already
	// has to handle, and handles constantly: TRBiohazard's level3 has 5,865
	// undefined moveable ids and 5,209 unassigned statics inside its chunks.
	//
	// Two bugs lived in what this used to be:
	//  * `memset(&ng_static_id_table, 0x00, NG_STATIC_ID_TABLE_SIZE * sizeof(int16_t))`
	//    sized the clear by int16_t while NGStaticTableEntry is FOUR bytes, so
	//    only the first half of that table was ever cleared and the upper half
	//    carried the PREVIOUS level's statics into the next one.
	//  * the script table was zero-filled, so an id past its chunk resolved to
	//    item 0 - a real item - rather than "no item".
	// The sentinels below are the ones the files themselves use, read out of
	// TRBiohazard level3's chunks: 0x8005 stores -1, 0x8037 stores -1, and
	// 0x8021 stores {remapped_room_index 0, mesh_id -1} (NOT {-1,-1}).
	for (int32_t i = 0; i < NG_SCRIPT_ID_TABLE_SIZE; i++) {
		ng_script_id_table[i].script_index = NO_ITEM;
	}
	for (int32_t i = 0; i < NG_ROOM_REMAP_TABLE_SIZE; i++) {
		ng_room_remap_table[i].room_index = -1;
	}
	for (int32_t i = 0; i < NG_STATIC_ID_TABLE_SIZE; i++) {
		ng_static_id_table[i].remapped_room_index = 0;
		ng_static_id_table[i].mesh_id = -1;
	}
	memset(&ng_animated_texture, 0x00, sizeof(NGAnimatedTexture));
	ng_tail_remap.clear();
	ng_partial_textures.clear();

	ng_script_id_count = 0;
	ng_room_remap_count = 0;
	ng_static_id_count = 0;
	memset(ng_room_water_intensity, 0, sizeof(ng_room_water_intensity));

	int32_t level_version = 0;
	int32_t ngle_ident = 0;
	int32_t ngle_offset = 0;

	ng_floor_id_size = 0;
	ng_floor_id_table = NULL;
	ng_level_plugin_count = 0;

	// Check footer for NGLE info
	fseek(level_fp, -8L, SEEK_END);
	fread(&ngle_ident, 1, sizeof(int32_t), level_fp);
	fread(&ngle_offset, 1, sizeof(int32_t), level_fp);

	if (ngle_ident == NGLE_END_SIGNATURE) {
		fseek(level_fp, -ngle_offset, SEEK_END);

		uint16_t start_ident = 0;
		fread(&start_ident, 1, sizeof(int16_t), level_fp);
		if (start_ident == NGLE_START_SIGNATURE) {
			while (1) {
				const long chunk_start = ftell(level_fp);
				uint16_t chunk_size = 0;
				fread(&chunk_size, 1, sizeof(uint16_t), level_fp);
				uint16_t chunk_ident = 0;
				fread(&chunk_ident, 1, sizeof(uint16_t), level_fp);

				if (chunk_size == 0 || chunk_ident == 0) {
					break;
				}

				switch (chunk_ident) {
					// Animated Textures
					case 0x8002: {
						;
						if (chunk_size == ((sizeof(NGAnimatedTexture) / 2) + sizeof(int16_t))) {
							fread(&ng_animated_texture, sizeof(NGAnimatedTexture), 1, level_fp);
							ng_animated_texture.test = true;
						} else {
							memset(&ng_animated_texture, 0, sizeof(NGAnimatedTexture));
							fseek(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), SEEK_CUR);
						}
						break;
					}
					// Moveables Table
					case 0x8005: {
						int32_t target_offset = (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2);
						ng_script_id_count = NGReadIdTableChunk(level_fp, &ng_script_id_table,
						                                       sizeof(ng_script_id_table), target_offset,
						                                       sizeof(NGScriptIDTableEntry), "Moveables table (0x8005)");
						break;
					}
					// Extra room flags
					case 0x8009: {
						uint16_t room_count;
						fread(&room_count, 1, sizeof(uint16_t), level_fp);

						// Eight bytes a room (TRNG's StrExtraInfoRoom); the first is the
						// room's rain / snow intensity, 0..3 (reader 0x100c4e36 of 1.3.0.7).
						for (int32_t i = 0; i < room_count; i++) {
							uint8_t flags[8];
							fread(&flags, sizeof(flags), sizeof(uint8_t), level_fp);
							if (i < NG_ROOM_WATER_INTENSITY_SIZE)
								ng_room_water_intensity[i] = flags[0];
						}
						break;
					}
					// Level Flags
					case 0x800d: {
						fseek(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), SEEK_CUR);
						break;
					}
					// Tex Partial
					case 0x8017: {
						NGReadCountedRecords(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), ng_partial_textures);
						break;
					}
					// Remap Tails
					case 0x8018: {
						NGReadCountedRecords(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), ng_tail_remap);
						break;
					}
					// Statics Table
					case 0x8021: {
						int32_t target_offset = (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2);
						ng_static_id_count = NGReadIdTableChunk(level_fp, &ng_static_id_table,
						                                       sizeof(ng_static_id_table), target_offset,
						                                       sizeof(NGStaticTableEntry), "Statics table (0x8021)");
						break;
					}
					// Level version
					case 0x8024: {
						uint16_t version_info[4] = {};
						for (int32_t i = 0; i < 4; i++) {
							fread(&version_info[i], 1, sizeof(uint16_t), level_fp);
						}
						break;
					}
					// TOM version
					case 0x8025: {
						uint16_t version_info[4] = {};
						for (int32_t i = 0; i < 4; i++) {
							fread(&version_info[i], 1, sizeof(uint16_t), level_fp);
						}
						break;
					}
					// Room remap table
					case 0x8037: {
						int32_t target_offset = (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2);
						ng_room_remap_count = NGReadIdTableChunk(level_fp, &ng_room_remap_table,
						                                        sizeof(ng_room_remap_table), target_offset,
						                                        sizeof(NGRoomRemapTableEntry), "Room remap table (0x8037)");
						break;
					}
					// Plugin Names: the level's own plugin list (log 844). A word
					// count, then 0x58-byte records {dword id; char name[84]} - the
					// id NGLE gave the plugin when it built the map. TRNG (1.3.0.7
					// 0x100c4c0e) copies the records and gives every loaded plugin
					// whose name matches one (case-insensitive, 0x10144770) that
					// record's id; a floordata plugin trigger is found through it
					// (0x10038810, mode 2 "ngle/tr4"). Was skipped until log 844.
					case 0x8047: {
						int32_t remaining = (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2);
						if (remaining >= (int32_t)sizeof(uint16_t)) {
							uint16_t count = 0;
							fread(&count, 1, sizeof(uint16_t), level_fp);
							remaining -= sizeof(uint16_t);
							for (int32_t i = 0; i < count; i++) {
								if (remaining < 0x58) {
									NGLog(NG_LOG_TYPE_ERROR, "Plugin names (0x8047): %d records announced, the chunk holds %d", (int32_t)count, i);
									break;
								}
								uint8_t record[0x58];
								fread(record, 1, sizeof(record), level_fp);
								remaining -= sizeof(record);
								if (ng_level_plugin_count < NG_MAX_LEVEL_PLUGINS) {
									NGLevelPlugin *plugin = &ng_level_plugins[ng_level_plugin_count++];
									memcpy(&plugin->id, record, sizeof(int32_t));
									memcpy(plugin->name, record + 4, NG_LEVEL_PLUGIN_NAME_SIZE);
									plugin->name[NG_LEVEL_PLUGIN_NAME_SIZE - 1] = 0;
								}
							}
						}
						if (remaining > 0) {
							fseek(level_fp, remaining, SEEK_CUR);
						}
						break;
					}
					// Floor ID table: a word count, then that many BYTES, one per
					// floordata word (TRNG 1.3.0.7 0x100c4b68: the count, then
					// memcpy(table + 4, chunk + 2, count)). Until log 844 the count
					// word was read as the table's first two bytes, so every entry
					// was two words off; no installed level has a nonzero entry.
					case 0x8048: {
						int32_t remaining = (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2);
						if (remaining >= (int32_t)sizeof(uint16_t)) {
							uint16_t count = 0;
							fread(&count, 1, sizeof(uint16_t), level_fp);
							remaining -= sizeof(uint16_t);
							int32_t bytes = count;
							if (bytes > remaining) {
								NGLog(NG_LOG_TYPE_ERROR, "Floor ID table (0x8048): %d bytes announced, the chunk holds %d", bytes, remaining);
								bytes = remaining;
							}
							if (bytes > 0) {
								ng_floor_id_table = (char*)game_malloc(sizeof(int8_t) * bytes);
								fread(ng_floor_id_table, 1, bytes, level_fp);
								ng_floor_id_size = bytes;
								remaining -= bytes;
							}
						}
						if (remaining > 0) {
							fseek(level_fp, remaining, SEEK_CUR);
						}
						break;
					}
					// Remap Plugin IDs
					case 0x804e: {
						fseek(level_fp, (chunk_size * sizeof(int16_t)) - (sizeof(int16_t) * 2), SEEK_CUR);
						break;
					}
					default: {
						NGLog(NG_LOG_TYPE_PRINT, "NGLoadInfo: Unknown NG level chunk ident: 0x%04x", chunk_ident);
						break;
					}
				}

				// The next chunk, whatever the case above read. Until log 1038 each
				// case had to come out exactly at the end, and 0x8025 (ten bytes,
				// read as eight) did not: 0x8018 behind it was never seen.
				fseek(level_fp, chunk_start + (long)(chunk_size * sizeof(int16_t)), SEEK_SET);
			}
		}
	} else {
		return;
	}

	// T4P_DEBUG_NG_ID_TABLES - what the three NGLE id tables hold after a load,
	// and proof that everything past this level's own chunks reads as the
	// file's own "not defined" sentinel. The tail count MUST be 0. Before
	// 2026-08-29 it was 8192-6000 = 2192 for the moveables table (zero-filled,
	// so every one of those ids read as item 0) and the same for statics
	// (`{0, 0}` - mesh 0 of whatever room remap entry 0 names).
	if (T4P_GETENV("T4P_DEBUG_NG_ID_TABLES")) {
		int32_t script_tail = 0, static_tail = 0, remap_tail = 0;
		for (int32_t i = ng_script_id_count; i < NG_SCRIPT_ID_TABLE_SIZE; i++) {
			if (ng_script_id_table[i].script_index != NO_ITEM)
				script_tail++;
		}
		for (int32_t i = ng_static_id_count; i < NG_STATIC_ID_TABLE_SIZE; i++) {
			if (ng_static_id_table[i].mesh_id != -1 || ng_static_id_table[i].remapped_room_index != 0)
				static_tail++;
		}
		for (int32_t i = ng_room_remap_count; i < NG_ROOM_REMAP_TABLE_SIZE; i++) {
			if (ng_room_remap_table[i].room_index != -1)
				remap_tail++;
		}
		int32_t script_defined = 0, static_defined = 0;
		for (int32_t i = 0; i < ng_script_id_count; i++) {
			if (ng_script_id_table[i].script_index != NO_ITEM)
				script_defined++;
		}
		for (int32_t i = 0; i < ng_static_id_count; i++) {
			if (ng_static_id_table[i].mesh_id != -1)
				static_defined++;
		}
		fprintf(stderr,
		        "NG_ID_TABLES: level %d | moveables %d/%d entries, %d defined | statics %d/%d entries, %d assigned | "
		        "room remap %d/%d entries || non-sentinel PAST each chunk: moveables=%d statics=%d remap=%d\n",
		        (int32_t)gfCurrentLevel,
		        ng_script_id_count, NG_SCRIPT_ID_TABLE_SIZE, script_defined,
		        ng_static_id_count, NG_STATIC_ID_TABLE_SIZE, static_defined,
		        ng_room_remap_count, NG_ROOM_REMAP_TABLE_SIZE,
		        script_tail, static_tail, remap_tail);
		fflush(stderr);
	}
}

// Move the item in a direction by the number of units
void NGMoveItemByUnits(uint16_t item_id, NG_DIRECTIONS direction, int32_t units) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		switch (direction) {
			case NG_NORTH: {
				item->pos.z_pos += units;
				return;
			}
			case NG_EAST: {
				item->pos.x_pos += units;
				return;
			}
			case NG_SOUTH: {
				item->pos.z_pos -= units;
				return;
			}
			case NG_WEST: {
				item->pos.x_pos -= units;
				return;
			}
			case NG_UP: {
				item->pos.y_pos -= units;
				return;
			}
			case NG_DOWN: {
				item->pos.y_pos += units;
				return;
			}
		}
	}
}

// Move the item in an angle by the number of units
void NGMoveItemHorizontalByUnits(uint16_t item_id, int16_t angle, int32_t units) {
	int32_t c = (int32_t)units * phd_cos(angle) >> W2V_SHIFT;
	int32_t s = (int32_t)units * phd_sin(angle) >> W2V_SHIFT;

	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		item->pos.x_pos += s;
		item->pos.z_pos += c;
	}
}

// Move the item up or down by the number of units
void NGMoveItemVerticalByUnits(uint16_t item_id, int32_t units) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		item->pos.y_pos += units;
	}
}

void NGRotateItemX(uint16_t item_id, int16_t rotation) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		item->pos.x_rot += rotation;
	}
}

void NGRotateItemY(uint16_t item_id, int16_t rotation) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		item->pos.y_rot += rotation;
	}
}

MESH_INFO *NGResolveStaticMesh(uint32_t static_id, int32_t *room_number_out) {
	if (room_number_out) {
		*room_number_out = -1;
	}

	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		return NULL;
	}

	const NGStaticTableEntry *entry = &ng_static_id_table[static_id];

	// Unassigned: the level's own 0x8021 chunk writes mesh_id -1 here, and so
	// does our clear for ids past the end of that chunk.
	if (entry->mesh_id < 0) {
		return NULL;
	}

	if (entry->remapped_room_index < 0 || entry->remapped_room_index >= NG_ROOM_REMAP_TABLE_SIZE) {
		return NULL;
	}

	int32_t room_number = ng_room_remap_table[entry->remapped_room_index].room_index;
	if (room_number < 0 || room_number >= number_rooms) {
		return NULL;
	}

	if (entry->mesh_id >= room[room_number].num_meshes) {
		return NULL;
	}

	if (room_number_out) {
		*room_number_out = room_number;
	}

	return &room[room_number].mesh[entry->mesh_id];
}

// Move the item in a direction by the number of units
void NGStaticItemByUnits(uint16_t static_id, NG_DIRECTIONS direction, int32_t units) {
	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh) {
		switch (direction) {
			case NG_NORTH: {
				mesh->z += units;
				return;
			}
			case NG_EAST: {
				mesh->x += units;
				return;
			}
			case NG_SOUTH: {
				mesh->z -= units;
				return;
			}
			case NG_WEST: {
				mesh->x -= units;
				return;
			}
			case NG_UP: {
				mesh->y -= units;
				return;
			}
			case NG_DOWN: {
				mesh->y += units;
				return;
			}
		}
	}
}

void NGMoveStaticHorizontalByUnits(uint16_t static_id, int16_t angle, int32_t units) {
	int32_t c = (int32_t)units * phd_cos(angle) >> W2V_SHIFT;
	int32_t s = (int32_t)units * phd_sin(angle) >> W2V_SHIFT;

	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh) {
		mesh->x += s;
		mesh->z += c;
	}
}

void NGMoveStaticVerticalByUnits(uint16_t static_id, int32_t units) {
	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh) {
		mesh->y += units;

		// TEMP DEBUG (switch repro): trace vertical static movement.
		if (T4P_GETENV("T4P_DEBUG_STATIC")) {
			fprintf(stderr, "STATIC %d: room=%d mesh=%d y=%d (moved %d)\n",
			        static_id, room_number, (int32_t)(mesh - room[room_number].mesh), mesh->y, units);
			fflush(stderr);
		}
	}
}

// A static that does not resolve answers (0, 0, 0) in room 0 - every field set,
// so a caller that hands the room to TestTriggersAtXYZ never indexes room[] with
// whatever was on the stack (the room and box fields were left unwritten until
// log 711). Callers that act on the position should check NGResolveStaticMesh.
GAME_VECTOR NGGetGameVectorForStatic(uint16_t static_id) {
	GAME_VECTOR game_vector = {};
	game_vector.x = 0;
	game_vector.y = 0;
	game_vector.z = 0;
	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh) {
		game_vector.x = mesh->x;
		game_vector.y = mesh->y;
		game_vector.z = mesh->z;
		game_vector.room_number = room_number;
	}
	return game_vector;
}

void NGRotateStaticX(uint16_t static_id, int16_t rotation) {
	NGStaticTableEntry* entry = &ng_static_id_table[static_id];
	int32_t room_number = ng_room_remap_table[entry->remapped_room_index].room_index;
	if (room_number >= 0 && room_number < number_rooms) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGRotateStaticX unimplemented!");
	}
}

void NGRotateStaticY(uint16_t static_id, int16_t rotation) {
	int32_t room_number = -1;
	MESH_INFO* mesh = NGResolveStaticMesh(static_id, &room_number);
	if (mesh) {
		mesh->y_rot += rotation;
	}
}

int32_t NGFloat2Int(float x) {
	return (int32_t)(x > 0.0 ? x + 0.5 : x - 0.5);
}

bool NGIsSourcePositionNearTargetPos(PHD_3DPOS *source_pos, PHD_3DPOS *target_pos, int32_t distance, bool ignore_y) {
	int32_t diff;

	diff = target_pos->x_pos - source_pos->x_pos;
	if (diff < -distance || diff > distance)
		return false;

	if (!ignore_y) {
		diff = target_pos->y_pos - source_pos->y_pos;
		if (diff < -distance || diff > distance)
			return false;
	}

	diff = target_pos->z_pos - source_pos->z_pos;
	if (diff < -distance || diff > distance)
		return false;

	return true;

}

bool NGIsSourcePositionLessThanDistanceToTargetPosition(PHD_3DPOS *source_pos, PHD_3DPOS *target_pos, int32_t distance, bool ignore_y) {
	int32_t diffX, diffY, diffZ;

	if (!NGIsSourcePositionNearTargetPos(source_pos, target_pos, distance, ignore_y))
		return false;

	diffX = (int32_t)target_pos->x_pos - (int32_t)source_pos->x_pos;
	if (ignore_y) {
		diffY = 0;
	} else {
		diffY = (int32_t)target_pos->y_pos - (int32_t)source_pos->y_pos;
	}
	diffZ = (int32_t)target_pos->z_pos - (int32_t)source_pos->z_pos;

	// TRNG's DistanzaDaLaraEntro (1.3.0.7 0x10081de2) squares and adds in 32-bit
	// ints that wrap: a square past 2^31 reads negative and the answer is "no";
	// a SUM past it is a negative int whose sqrt is NaN, which Float2Int turns
	// into 0x80000000 and the UNSIGNED compare (`ja`, 0x10081ec4) into "farther".
	// Written out with unsigned arithmetic here - signed overflow is undefined in
	// C++, and (int)NaN is 0 on arm64, which made that case "near" (log 1205).
	diffX = (int32_t)((uint32_t)diffX * (uint32_t)diffX);
	diffY = (int32_t)((uint32_t)diffY * (uint32_t)diffY);
	diffZ = (int32_t)((uint32_t)diffZ * (uint32_t)diffZ);

	if (diffX < 0 || diffY < 0 || diffZ < 0)
		return false;

	const int32_t sum = (int32_t)((uint32_t)diffX + (uint32_t)diffY + (uint32_t)diffZ);
	if (sum < 0)
		return false;

	const uint32_t total = (uint32_t)NGFloat2Int((float)sqrt((double)sum));
	return total <= (uint32_t)distance;
}

void NGSetItemAnimation(uint16_t item_id,
                        uint32_t animation,
                        bool update_state_id,
                        bool update_next_state_id,
                        bool update_speed,
                        bool force_reset) {

	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		int16_t new_animation = objects[item->object_number].anim_index + animation;

		if (!force_reset && item->anim_number == new_animation) {
			return;
		}

		// TRNG's helper for Lara (0x100552ec: flipeffects 169 - 171, Animation=, position tests) leaves her
		// as she is when the animation has no frames, with a line in its log; one past the level's last
		// animation, which it reads all the same, is refused with it (log 1248). `update_speed` is that helper.
		if (new_animation < 0 || new_animation >= num_anims ||
		    (update_speed && !(anims[new_animation].interpolation & 0xFF00))) {
			// An Animation= record can ask for it on every frame.
			static int32_t reported = -1;
			if (reported != new_animation)
				NGLog(NG_LOG_TYPE_ERROR, "Performing animation %d of slot %d: the level has no such animation", (int32_t)animation, (int32_t)item->object_number);
			reported = new_animation;
			return;
		}

		item->anim_number = new_animation;
		item->frame_number = anims[new_animation].frame_base;
		if (item == lara_item && lara.vehicle != NO_ITEM)
			NGLaraAnimWatchReport("NGSetItemAnimation");

		if (update_state_id) {
			item->current_anim_state = anims[item->anim_number].current_anim_state;
		}

		if (update_next_state_id) {
			item->goal_anim_state = anims[item->anim_number].current_anim_state;
		}

		if (update_speed) {
			item->speed = int16_t(anims[item->anim_number].velocity & 0xffff);
		}
	}
}

// Flipeffect 54's hidden screen at a level start (log 885; the port's decision). TRNG's flag
// (0x10377d45) has no writer in its level start - only a backup load clears it there (0x1007b84d) - so a hide
// carries into the next level and ends at flipeffect 55. Two DEVIATIONS, the port's rulings: (1) TRNG's level
// start zeroes every timed action (0x10044d9f), so a TIMED hide that was running stays on for good; here its
// remaining time runs on in the new level (literal: T4P_DEBUG_HIDE_SCREEN_DLL_TIMER=1). (2) The title and a
// loaded savegame - the backup load of flipeffect 98 among them - always start shown; TRNG keeps the flag there
// too, so a quit or a load while hidden showed an invisible title or game. `before` / `frames_left` are what the
// old level left (read before NGSetupLevelExtraState and the action reset clear them).
static void NGCarryHiddenScreen(NG_DRAW_STATE before, int32_t frames_left) {
	if (!ng_script_is_trng || before == NG_DRAW_STATE_ACTIVE)
		return;
	const bool shown = gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME;
	const bool keep_timer = frames_left > 0 && !T4P_GETENV("T4P_DEBUG_HIDE_SCREEN_DLL_TIMER");
	if (!shown) {
		ng_drawing_state = before;
		if (keep_timer) {
			if (NGProgressiveAction *action = NGCreateProgressiveAction()) {
				action->type = AZ_HIDE_SCREEN;
				action->duration = (uint16_t)frames_left;
			}
		}
	}
	if (T4P_GETENV("T4P_DEBUG_BACKUP") || T4P_GETENV("T4P_DEBUG_HIDE_SCREEN")) {
		fprintf(stderr, "HIDE_SCREEN: level %d starts %s (the old level left state %d, %d frames of its time)%s\n",
		        (int32_t)gfCurrentLevel, shown ? "SHOWN (title or a loaded savegame)" : "HIDDEN", (int32_t)before, frames_left,
		        shown ? "" : keep_timer ? ", the time runs on" : frames_left > 0 ? ", its time dropped as TRNG" : ", no time limit");
		fflush(stderr);
	}
}

// The input filter's key-array blank and the "dummy false" forward block
// (NGFilterReadInput, NGArmDummyForwardBlock below), reset by NGLevelSetup.
static bool ng_numpad8_blanked = false;
static bool ng_dummy_forward_blocked = false;

void NGLevelSetup() {
	ng_frames_since_entry = 0;   // TRNG's StartFromGame: a level entry or a load (log 1060)
	NGFmvLevelStart();           // before the hidden screen is looked at: a video's is not carried over (log 1268)
	// What flipeffect 54 left (NGCarryHiddenScreen): the drawing state and the shortest time still running.
	const NG_DRAW_STATE hide_state_before = ng_drawing_state;
	int32_t hide_frames_left = 0;
	for (int32_t i = 0; i < progressive_action_count && i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		if (progressive_actions[i].type == AZ_HIDE_SCREEN && progressive_actions[i].duration > 0 &&
		    (hide_frames_left == 0 || progressive_actions[i].duration < hide_frames_left))
			hide_frames_left = progressive_actions[i].duration;
	}

	NGCustLevelItemsReset();
	NGWhirlpoolLevelReset();
	NGCinvHealthLevelStart();   // its items that heal over time: cbInitLoadNewLevel frees the progressive actions (log 1259)
	NGCinvMapLevelStart();      // ClassicInventory's map items: their MapData is built with the level (log 895)
	NGCinvDebugLevelStart();    // and what its debug view changed goes with the old level's entities (log 945)
	NGCinvLightingLevelStart(); // the ring's default lighting spot, the brightest room's floor (log 958)
	if (const char *still = T4P_GETENV("T4P_DEBUG_STILL_FLAGS"))   // CUST_SET_STILL_COLLISION's COLL_ flags, for a level without them
		get_game_mod_level_misc_info(gfCurrentLevel)->still_collision_flags = (int32_t)strtol(still, nullptr, 0);
	NGLoadTablesForLevel(gfCurrentLevel);
	// TRNG puts the item option flags back at every level start, before the
	// level's CUST_HARPOON changes them (inventory memory field 9, log 1188).
	if (ng_script_is_trng)
		NGInvOptionsLevelReset();
	NGApplyWeaponCustomization();
	NGApplyWindowTitle();
	NGSetupLevelExtraState();
	// Mirrors the plugin's cbInitLoadNewLevel, which re-seeds the three
	// plugin-private item quantities to 1 on every level load. The level's own
	// GlobalTrigger re-applies any removal immediately afterwards, which is why
	// this state needs no savegame chunk.
	// Global to the adventure, not per level (see trng_classic_inventory.h):
	// reset for the title level - every New Game passes through it - and
	// before a savegame restore, which then applies chunk 0x8465; a level
	// change keeps what the last level left (log 724).
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME) {
		NGCinvResetItemQuantities();
		NGCinvResetNewItemQtys();   // plugin-made items: none until the adventure gives them (chunk 0x8466 on a load)
		NGCinvResetMapMarkers();    // the maps' last markers, global too (chunk 0x8470 on a load, log 895)
		NGCinvSaveDataGlobalReset(); // the plugin's GLOBAL statistics and item_qty[] (chunk 0x8046 on a load, log 1103)
	}
	if (T4P_GETENV("T4P_DEBUG_SMALL_STATE")) {
		int32_t qty[3];
		NGCinvGetPrivateQtys(qty);
		fprintf(stderr, "NGLevelSetup: level %d, ClassicInventory compass=%d load=%d save=%d%s\n", (int32_t)gfCurrentLevel,
		        qty[0], qty[1], qty[2], gfGameMode == GF_GAME_MODE_SAVEGAME ? " (savegame load: reset, chunk 0x8465 follows)" : "");
		fflush(stderr);
	}
	NGCinvResetSelectedInvItem();
	NGCinvSaveDataLevelStart();   // the plugin's LOCAL statistics (log 1103)
	NGResetSetCamera();
	NGResetFlipmapAlternation();
	NGKeypadReset();
	NGResetDamageState();
	NGResetColdWaterState();
	NGAkyVMix02ResetVariables();
	NGAkyVMix02InitLevel(gfGameMode == GF_GAME_MODE_SAVEGAME);   // cbInitLevel's LevelNow / LevelOld (log 1104)
	NGAky02PluginDataWritable();   // reads the DLL once: the load log names TRNG's number for the plugin (log 1104)
	NGAky03PluginDataWritable();   // the same for AkyVMix03 (log 1105)
	NGAky01PluginDataWritable();   // and for AkyVMix01 (log 1106)
	NGAky01LevelSetup();           // its GLOBAL "game started" byte (log 1106)
	NGTsuPluginDataWritable();     // and for TokyoSU (log 1107)
	NGFlepPluginDataWritable();    // and for FLEP (log 1108)
	NGParticlePluginDataWritable(); // and for ParticleSystem (log 1109)
	NGCranesPluginDataWritable();   // and for Cranes (log 1110)
	NGFootprintsPluginDataWritable(); // and for footprints (log 1111)
	NGPluginCameraLevelStart();       // Plugin_Camera's cbInitLoadNewLevel: its camera off (log 1112)
	NGPluginCameraDataWritable();     // and its number (log 1112)
	NGObjectHelperDataWritable();     // Plugin_ObjectHelper's chunk 0x8046 and its number (log 1113)
	NGVideoDataWritable();            // and Plugin_Video's (log 1114)
	NGAODfanChroniclesDataWritable(); // and Plugin_AODfanChocolateFanChronicles' (log 1115)
	NGBladeDataWritable();            // and Plugin_Blade's (log 1116)
	NGRollingballDataWritable();      // and Plugin_Rollingball's (log 1124)
	NGFreeclimbPluginDataWritable();  // and Plugin_Freeclimbing_Krystian's (log 1125)
	NGFogDataWritable();              // and Plugin_Fog's (log 1126)
	NGMechWarriorDataWritable();      // and Plugin_MechWarrior's (log 1319)
	NGSwRobotDataWritable();          // and Plugin_SW_Robot's (log 1320)
	NGCleanerDataWritable();          // and Plugin_Cleaner's (log 1321)
	NGFlexPatcherDataWritable();      // and Plugin_FlexiblePatcher's (log 1127)
	NGFlexPatcherLevelStart();        // its cbInitLoadNewLevel: the state bytes the port keeps as read (log 1127)
	NGFlepTriggersLevelStart();       // and what its flipeffects 9 - 16 set (log 1311)
	NGDesertEagleDataWritable();      // and Plugin_DesertEagle's (log 1128)
	NGDesertEagleLevelStart();        // its cbInitLoadNewLevel: LOCAL zeroed (log 1128)
	NGChocolateFanTR1DataWritable();  // and Plugin_AODfanChocolateFanTR1's (log 1117)
	NGAutomaticFovLevelStart();       // Plugin_AutomaticFov's cbInitLoadNewLevel: its switches 1 and 0 (log 1118)
	NGPluginBassLevelStart();         // Plugin_BASS's cbInitLoadNewLevel: its channels fade out, its block 0 (log 1121)
	NGAutomaticFovDataWritable();     // and its chunk 0x8046 (log 1118)
	NGAkyVMix02ResetCheckpoints();
	NGResetFarViewOverride();
	NGSetCameraTurn(0);
	// An "Infinite" flash (flipeffect 355 with an odd counter) belongs to the
	// session that started it: without this it carried over into a load of a
	// save made before it. Chunk 0x8464 restores one that was saved (log 723).
	if (FlashFader & 1)
		FlashFader = 0;
	NGTokyoSUResetEvilLaraFalling();
	NGAkyVMix03ResetSoundSlots();
	NGAkyVMix03ResetEnemyBars();
	NGAkyVMix03ToolsLevelStart();
	NGClearInfiniteCameraLock();
	// The plugin's panels are GAME data: kept across a level change (log 1104).
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME)
		NGAkyVMix02ResetPanels();
	NGAkyVMix02ResetSpriteOverlays();
	NGAkyVMix02ResetLensDrops();
	NGResetShowSprites();
	NGResetScaleItems();
	NGResetSlotScales();
	NGResetDiaries();
	NGSavegamePanelReset();
	NGResetInnerScreenshotCache();
	NGAkyVMix01ResetFlyCheat();
	NGAkyVMix01ResetVehicleExit();
	NGResetStaticRotations();
	NGResetStaticColors();
	NGKittenResetCounters();
	NGResetFogPulse();
	NGFogLevelStart();
	NGResetItemRotations();
	NGResetTemporaryFreeHands();
	NGResetSwappedHorizonMeshes();
	NGResetSwappedSlotPairs();
	NGResetObjectMeshSwaps();   // TRNG 0x1006cc12, at a level start
	NGResetPopupImage();        // TRNG 0x1006cc1c: TestPopUp = false (log 1014)
	NGResetSkinBackupSlots();
	NGCranesResetLevel();
	NGCleanerResetLevel();  // Plugin_Cleaner's cbInitLoadNewLevel (log 1321)
	NGDronesLevelStart();   // Plugin_Drones' cbInitLoadNewLevel (log 1318)
	NGDronesDataWritable(); // and its number
	NGResetTextBlink();
	NGResetBackupRequest();
	NGResetPrintStyles();
	NGResetVerticalScroll();
	NGResetAddEffects();
	NGResetLaraMeshSwaps();
	NGResetLaraWeaponsDisabled();
	NGAkyVMix01ResetEarthquake();
	NGAkyVMix01ResetInvulnerableEnemy();
	NGAkyVMix01ResetInfiniteAmmoBaddy();
	NGAkyVMix01ResetMutantRage();
	NGAkyVMix01ResetLights();
	NGAkyVMix01ResetObjects();   // its flipeffects on objects (log 1271)
	NGResetCutsceneCamera();
	NGResetCutsceneActors();   // log 1237
	NGResetSpeech(gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME);
	if (ng_script_is_trng)
		NGDemoLevelSetup();
	NGClearLaraInvulnerable();
	NGClearLaraOpacity();
	NGResetTypedCheats();

	// T4P_DEBUG_CINV_DUMP also fires here, at level load, not only when the
	// inventory is opened: verifying a parsed ClassicInventory config
	// headlessly is otherwise impossible, since an injected OPTION does not
	// reliably open the ring.
	if (T4P_GETENV("T4P_DEBUG_CINV_DUMP")) {
		NGCinvDebugDump();
	}

	// Loaded from a savegame
	if (gfGameMode == GF_GAME_MODE_SAVEGAME) {
		ng_loaded_savegame = true;
		ng_after_reloading_variables = true;
	} else {
		ng_loaded_savegame = false;
		ng_after_reloading_variables = false;
	}

	stored_condition_count = 0;
	stored_is_inside_dummy_trigger = false;
	stored_last_floor_address = nullptr;
	stored_base_floor_trigger_now = nullptr;
	stored_is_heavy_testing = false;
	stored_last_item_index = -1;
	stored_item_index_enabled_trigger = -1;
	stored_item_index_current = -1;
	// TRNG resets neither this nor ItemIndexCurrent at a level start (its reset of
	// the anim-command owner is commented out in the source, and both start at 0 -
	// item 0 - after the DLL's memset): an index left from the previous level, or
	// from before a load, names an unrelated object here. The port starts each
	// level with none (log 1190, docs/deliberate-deviations.md).
	stored_item_index_anim_command = -1;
	stored_item_index_conditional = -1;
	ng_last_static_found = -1;
	// TRNG clears the item Lara uses at a level start (0x100b3f2c) - log 1206.
	stored_item_index_used_by_lara = -1;
	ng_item_index_tgroup = -1;
	stored_last_trigger_timer = 0;
	NGClearFloorTriggerTimer();
	stored_test_conditions_found = false;
	stored_save_trigger_buttons = 0;
	stored_test_dummy_failed = false;
	// GlobTomb4.TestDummyBlockForward, cleared at level start (0x100b3e1b).
	ng_dummy_forward_blocked = false;
	ng_numpad8_blanked = false;

	// Flipeffects
	scanned_flipeffect_count = 0;
	for (int32_t i = 0; i < NG_MAX_SCANNED_FLIPEFFECTS; i++) {
		memset(&scanned_flipeffects[i], 0, sizeof(NGScannedFlipEffect));
	}
	old_flipeffect_count = 0;
	for (int32_t i = 0; i < NG_MAX_OLD_FLIPEFFECTS; i++) {
		memset(&old_flipeffects[i], 0, sizeof(NGOldTrigger));
	}

	// Actions
	scanned_action_count = 0;
	for (int32_t i = 0; i < NG_MAX_SCANNED_ACTIONS; i++) {
		memset(&scanned_actions[i], 0, sizeof(NGScannedAction));
	}
	old_action_count = 0;
	for (int32_t i = 0; i < NG_MAX_OLD_ACTIONS; i++) {
		memset(&old_actions[i], 0, sizeof(NGOldTrigger));
	}

	// Conditions
	old_condition_count = 0;
	for (int32_t i = 0; i < NG_MAX_OLD_CONDITIONS; i++) {
		memset(&old_conditions[i], 0, sizeof(NGOldTrigger));
	}

	// Progressive Actions
	NGFreezeAllReset();   // TRNG's level-load reset of its freeze byte, 0x100b3f67
	NGCurtainReset();
	progressive_action_count = 0;
	for (int32_t i = 0; i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		memset(&progressive_actions[i], 0, sizeof(NGProgressiveAction));
	}
	NGCarryHiddenScreen(hide_state_before, hide_frames_left);

	// Resumed TriggerGroups
	resumed_trigger_group_count = 0;
	for (int32_t i = 0; i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		resumed_trigger_groups[i] = -1;
	}

	// Performed TriggerGroups
	last_performed_trigger_group = -1;
	for (int32_t i = 0; i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		performed_trigger_groups[i] = -1;
	}

	// Moved item indicies
	moved_item_indicies_count = 0;
	for (int32_t i = 0; i < NG_MAX_SAVED_COORDINATES; i++) {
		moved_item_indicies[i] = -1;
	}

	// Position slots (NG actions 55/56/57) live in TRNG's savegame memory: they
	// persist across frames and across save/load, and reset only with the level.
	// This call sat in NGFrameStart() until 2026-08-05, wiping them 30 times a
	// second - an action-55 save survived exactly one frame, so the action-57
	// restore in Movement At The Monastery's Buddha cutscene read zeroes and
	// teleported the sleeping-Lara actor into the void (the "screen goes black
	// after the cutscene" report). A save made mid-sequence was empty for the
	// same reason, so the persistence chunk never had anything to preserve.
	NGResetPositionSlots();

	// Clear the idle-"screensaver" clock and the sleeping flag — see NGResetStandby().
	NGResetStandby();
	NGStandbyLevelStart();

	NGInitializeFlipMaps();

	// TokyoSU ambush NPCs (e.g. AnotherBloodyChristmas's bar): keep them
	// hidden until their spawn trigger fires. Scan builds the per-level set;
	// hide applies it now (fresh start). On a savegame load the restore runs
	// after this and re-instates the saved status, so the hide is re-applied
	// from sgRestoreGame too. See trng_tokyosu.cpp.
	NGTokyoSUDiscardRestoredHitPoints();
	// The mid-ride state of a kayak or minecart a save handed over and no
	// *Start routine took: not for this level.
	NGKayakDiscardRestoreState();
	NGMineCartDiscardRestoreState();
	NGTokyoSUScanDeferredNPCs();
	NGTokyoSUHideUntriggeredNPCs(true);

	// See trng_action.h - the savegame cleared-body heal's per-level "this
	// slot was genuinely script-killed" set.
	NGResetScriptKilledSlots();
	if (T4P_GETENV("T4P_DEBUG_SCRIPT_KILL")) {
		fprintf(stderr, "SCRIPTKILL: reset at level init\n");
		fflush(stderr);
	}

	// Plugin_Blade (e.g. AnotherBloodyChristmas level 5): repurpose the
	// CATWALK_BLADE slot into the plugin's spinning instant-kill blade. The
	// object table is rebuilt per level, so re-assert the override here; a
	// no-op unless the level declares Plugin_Blade. See trng_blade.cpp.
	NGBladeSetupSlot();

	// Plugin_Rollingball (Kitten Adventure, TRBiohazard, TR1 Reimagined):
	// drive the CLASSIC_ROLLINGBALL slot with the plugin's TR1-style rolling
	// boulder — control/collision/initialise plus the placed items' re-init.
	// A no-op unless the level declares or ships the plugin. See
	// trng_rollingball.cpp.
	NGRollingballSetupSlot();

	// Plugin_ChocolateFanFlareSFX (Kitten Adventure): its cbInitLoadNewLevel -
	// the six sounds none, the five switches 0, before a savegame's or a hub
	// block's data (its chunk 0x8046 brings them back, log 1122) - and, for a
	// level that declares it, the thrown flare's control after FlareControl.
	// Kitten's script sets them from GlobalTriggers 700 and 1000 (single shot).
	// See trng_chocolatefanflaresfx.h.
	NGChocolateFanFlareSFXSetup();

	// Elevator= (TRBiohazard, TheTeam-CoyoteCreek2, Titak-MistsOfAvalon-final):
	// resolve every parsed record's NGLE ids, auto-discover doors, capture
	// base_y fresh and install the cage-slot control-override trampoline. A
	// no-op unless the level declares Elevator=. See trng_elevator.cpp.
	NGElevatorSetupLevel();
}

// Flipeffect 330, "Collision. Set the <&>Side of closed sector as
// non-hangable from Lara" (DLL 1.3.0.7 handler 0x100a553b): bit <&> of a mask
// (0x101d866b) with a life of two cycles (0x101d866d, counted down at
// 0x1007b6ab; the mask is cleared when it runs out) - the trigger is meant to
// sit under Lara and renew it. While Lara faces a marked side, within an
// eighth of a turn (0x1007f433: facing 0xC000 = bit 0, 0 = bit 1, 0x4000 =
// bit 2, 0x8000 = bit 3):
//   - ACTION is taken out of the input in states 10, 11, 19, 28, 30, 31, 96
//     (hang, reach, climb up, jump up, shimmy left / right, 96) - 0x10080f62,
//     a block of TRNG's input filter: NGFilterReadInput below;
//   - the three-click vault is refused - numeric patch 0x18, exe 0x42240A.
// No installed level uses it; headless only (log 836). Until log 887 the ACTION
// drop ran from NGFrameStart, BEFORE S_UpdateInput read the keys again, so it
// was overwritten every frame and never reached Lara.
static uint16_t ng_non_hangable_mask = 0;
static uint16_t ng_non_hangable_life = 0;

void NGNonHangableSide(int32_t side) {
	if (side < 0 || side > 15)
		return;

	ng_non_hangable_mask |= (uint16_t)(1 << side);
	ng_non_hangable_life = 2;
}

bool NGLaraFacesNonHangableSide() {
	if (!ng_non_hangable_mask || !lara_item)
		return false;

	static const struct { uint16_t facing; uint16_t bit; } sides[4] = {
		{ 0xC000, 1 }, { 0x0000, 2 }, { 0x4000, 4 }, { 0x8000, 8 },
	};

	for (const auto &s : sides) {
		if (abs((int16_t)((uint16_t)lara_item->pos.y_rot - s.facing)) < 0x2000)
			return (ng_non_hangable_mask & s.bit) != 0;
	}

	return false;
}

static void NGNonHangableFrame() {
	if (const char *force = T4P_GETENV("T4P_DEBUG_NON_HANGABLE"))
		NGNonHangableSide(atoi(force));

	if (!ng_non_hangable_life)
		ng_non_hangable_mask = 0;
	else
		ng_non_hangable_life--;
}

static bool ng_left_alt_blanked = false;

// A GT_KEYBOARD_CODE GlobalTrigger with FGT_REMOVE_INPUT zeroes its key's byte
// (0x10080a91): one key, until the next read.
static int32_t ng_removed_key = -1;

// The bytes of the exe's key array 0x01..0x1f that the filter's head zeroes (NGFilterViewKeys
// below; log 1214): bit n = DIK code n.
static uint32_t ng_low_keys_blanked = 0;

// A new read of the keyboard: every byte is the key's own again, before the GlobalTriggers look.
void NGClearRemovedKeys() {
	ng_removed_key = -1;
	ng_low_keys_blanked = 0;
	ng_left_alt_blanked = false;
	ng_numpad8_blanked = false;
}

void NGRemoveKeyUntilNextRead(int32_t t4p_key) {
	ng_removed_key = t4p_key;
}

bool NGKeyBlankedByTRNG(int32_t t4p_key) {
	return (t4p_key > 0 && t4p_key < 32 && ((ng_low_keys_blanked >> t4p_key) & 1)) ||
	       (t4p_key == T4P_KEY_LALT && ng_left_alt_blanked) ||
	       (t4p_key == T4P_KEY_NUMPAD8 && ng_numpad8_blanked) ||
	       (t4p_key >= 0 && t4p_key == ng_removed_key);
}

// The forward block of a "dummy false" floor (log 950). A conditional dummy
// (a condition trigger with entries after it, log 771) whose condition reads
// FALSE in a height query sets TRNG's byte 0x101d7c51 (GlobTomb4.TestDummyFalse,
// the port's stored_test_dummy_failed, cleared every frame). When that byte is
// set and Lara stands or stops with WALK and FORWARD held, TRNG sets byte
// 0x101d7c52 (GlobTomb4.TestDummyBlockForward), and its input filter then takes
// FORWARD away for as long as both keys stay down - she stands at the edge
// instead of starting a walk the floor will refuse her again. The two arming
// points are numeric patches in the exe (lara.cpp):
//   0x1A  lara_as_stop 0x424975 (DLL 1.3.0.7 stub 0x100d3fd6), out of a swamp,
//         after the FORWARD / BACK floor probes: WALK + FORWARD held;
//   0x125 LaraCollideStop's default case 0x42286E (stub 0x100d9ee0): a stopped
//         WALK.
// The byte is cleared at level start (0x100b3e1b, from stub 0x100d3c5d). The
// same code, under other addresses, is in 1.2.2.6 (CC2: 0x101acd7c / 7d, filter
// 0x1006f74b, arming 0x100a1a80) and 1.2.2.7. Flag: ng_dummy_forward_blocked.
static bool NGDebugDummyForward() {
	static const bool on = T4P_GETENV("T4P_DEBUG_DUMMY_FORWARD") != nullptr;
	return on;
}

void NGArmDummyForwardBlock(const char *site) {
	if (!stored_test_dummy_failed)
		return;

	if (NGDebugDummyForward() && !ng_dummy_forward_blocked) {
		fprintf(stderr, "T4P_DEBUG_DUMMY_FORWARD: armed by %s, frame %d, Lara (%d,%d,%d) room %d state %d\n",
		        site, GlobalCounter, lara_item ? lara_item->pos.x_pos : 0, lara_item ? lara_item->pos.y_pos : 0,
		        lara_item ? lara_item->pos.z_pos : 0, lara_item ? (int32_t)lara_item->room_number : -1,
		        lara_item ? (int32_t)lara_item->current_anim_state : -1);
		fflush(stderr);
	}

	ng_dummy_forward_blocked = true;
}

// The head of TRNG's input filter (ControllaInput1 in Paolone's source; 1.3.0.7 0x10080abd ..
// 0x10080f30, 1.2.2.7 0x100828a5 .. 0x10082c15, found in log 1214 - log 887 had read the filter
// from its third block on). What the player's keys may do in the state the last frame left:
//  - in a fly-by, on the title, in the inventory and the menus, and while flipeffect 107 has the
//    weapons off: no number key - weapons (2..7 of the key array) and medipacks (to 11); with the
//    weapons off only the former, in a fly-by too;
//  - through the binoculars: the inventory and the pause key take them down. TRNG takes the key's
//    own bit away for this read only, so a key down for a second frame - any normal press - opened
//    its screen as well. Corrected (the port's ruling, log 1257): the key is spent until let go;
//  - through the laser sight: those two keys do nothing, and no number key;
//  - on a vehicle: no weapon key.
// TRNG 1.2.2.6 (Coyote Creek 2, 0x1006f567 .. 0x1006f614) has neither the binoculars and the
// sight nor the inventory. The flash TRNG ends here with a view's tint: NGEndViewPictureTint.
static int32_t ng_view_keys_spent = 0;   // IN_OPTION / IN_PAUSE: took the binoculars down, still held

static int32_t NGFilterViewKeys(int32_t linput) {
	const uint32_t weapon_keys = 0xFC;     // codes 2..7
	const uint32_t number_keys = 0xFFC;    // codes 2..11
	const bool from_1227 = is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
	const bool weapons_off = NGAreLaraWeaponsDisabled();

	if (bUseSpotCam || !gfCurrentLevel || (from_1227 && InventoryActive) || weapons_off)
		ng_low_keys_blanked |= weapons_off ? weapon_keys : number_keys;

	ng_view_keys_spent &= linput;
	linput &= ~ng_view_keys_spent;

	if (from_1227 && lara_item && BinocularRange && !LaserSight && (linput & (IN_OPTION | IN_PAUSE))) {
		const int32_t keys = linput & (IN_OPTION | IN_PAUSE);
		if (keys & IN_OPTION)
			ng_low_keys_blanked |= 1u << T4P_KEY_ESCAPE;
		if (keys & IN_PAUSE)
			ng_low_keys_blanked |= 1u << T4P_KEY_P;

		BinocularRange = 0;
		ng_view_keys_spent |= keys;
		linput &= ~keys;
		dbinput &= ~keys;
		inputBusy &= ~keys;
		lara.Busy = 0;
		lara.head_x_rot = 0;
		lara.head_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.torso_y_rot = 0;
		AlterFOV(NGAutomaticFovNormal());
		FlashFader = 0;
		lara_item->mesh_bits = -1;

		if (T4P_GETENV("T4P_DEBUG_BINOCULARS")) {
			fprintf(stderr, "BINOCULARS: gc=%u taken down by the %s key\n", (uint32_t)GlobalCounter, (keys & IN_OPTION) ? "inventory" : "pause");
			fflush(stderr);
		}
	}

	if (from_1227 && LaserSight && (linput & IN_LOOK)) {
		if (linput & IN_PAUSE)
			ng_low_keys_blanked |= 1u << T4P_KEY_P;
		linput &= ~(IN_OPTION | IN_PAUSE);
		dbinput &= ~(IN_OPTION | IN_PAUSE);
		ng_low_keys_blanked |= number_keys | (1u << T4P_KEY_ESCAPE);
	}

	if (lara.vehicle != NO_ITEM)
		ng_low_keys_blanked |= weapon_keys;

	// T4P_DEBUG_DEAD_KEYS=1 - "the number keys do nothing": which are dead and why, at each change.
	static const bool trace = T4P_GETENV("T4P_DEBUG_DEAD_KEYS") != nullptr;
	if (trace) {
		static uint32_t last = 0;
		if (ng_low_keys_blanked != last) {
			last = ng_low_keys_blanked;
			fprintf(stderr, "DEADKEYS: gc=%u key codes %#x (fly-by %d, title %d, menu %d, weapons off %d, binoculars %d, sight %d, vehicle %d)\n",
			        (uint32_t)GlobalCounter, last, bUseSpotCam ? 1 : 0, gfCurrentLevel ? 0 : 1, InventoryActive ? 1 : 0, weapons_off ? 1 : 0,
			        BinocularRange && !LaserSight ? 1 : 0, LaserSight ? 1 : 0, lara.vehicle != NO_ITEM ? 1 : 0);
			fflush(stderr);
		}
	}

	return linput;
}

int32_t NGFilterReadInput(int32_t linput) {
	linput = NGFilterViewKeys(linput);

	// 0x10080f62 .. 0x1008100e: flipeffect 330.
	if (ng_non_hangable_mask && lara_item) {
		switch (lara_item->current_anim_state) {
			case 10: case 11: case 19: case 28: case 30: case 31: case 96:
				if (NGLaraFacesNonHangableSide()) {
					if (T4P_GETENV("T4P_DEBUG_NON_HANGABLE") && (linput & IN_ACTION)) {
						fprintf(stderr, "[NON-HANGABLE] ACTION dropped, state %d facing %d mask 0x%x\n",
						        lara_item->current_anim_state, lara_item->pos.y_rot, ng_non_hangable_mask);
						fflush(stderr);
					}

					linput &= ~IN_ACTION;
				}
				break;
		}
	}

	// 0x1008100e .. 0x1008108b: HRP_NO_SWIM_UNDERWATER. With the harpoon on,
	// the flag set, Lara under water or on the surface (water_status 1 / 2,
	// table +0x58 = 0x80decc) and the harpoon ready in her hands (0x1005aeba(6):
	// gun_status 4, request_gun_type 6), the DLL takes JUMP out of the input
	// word (table +0x74 = 0x535780) and zeroes byte 0x38 of the exe's key array
	// (table +0x7c = VetInputKeyboard 0x754260, indexed by DIK code: 0x38 is
	// the LEFT Alt key - the default Jump key is the right Alt, 0xB8, and the
	// exe's key test 0x475890 takes either Alt for it). JUMP is the stroke
	// under water and the dive from the surface, so she can only drift, turn
	// and roll under water and swim along the surface. The array is refilled
	// at the next input read (exe 0x475A95); the port's array is SDL's own
	// and read-only, so the byte is a flag the two raw-scancode readers ask.
	ng_left_alt_blanked = false;
	if (NGHarpoonNoSwim()) {
		if (T4P_GETENV("T4P_DEBUG_HARPOON") && (linput & IN_JUMP)) {
			fprintf(stderr, "T4P_DEBUG_HARPOON: no swim - JUMP dropped, water status %d, state %d\n",
			        (int32_t)lara.water_status, lara_item ? (int32_t)lara_item->current_anim_state : -1);
			fflush(stderr);
		}

		linput &= ~IN_JUMP;
		ng_left_alt_blanked = true;
	}

	// 0x1008108b .. 0x100810df: the forward block of a "dummy false" floor
	// (NGArmDummyForwardBlock above). While WALK and FORWARD are both held,
	// FORWARD is taken out of the input word and byte 0x48 of the exe's key
	// array is zeroed; once either key is let go the block ends. 0x48 is
	// DIK_NUMPAD8 - the Up arrow, the default Forward key, is 0xC8 (extended
	// bit), so TRNG's key-array write looks like a slip; it only reaches what
	// reads the raw key afterwards (condition 12, a plugin) and is kept as is.
	ng_numpad8_blanked = false;
	if (ng_dummy_forward_blocked) {
		if ((linput & (IN_WALK | IN_FORWARD)) == (IN_WALK | IN_FORWARD)) {
			linput &= ~IN_FORWARD;
			ng_numpad8_blanked = true;
		} else {
			if (NGDebugDummyForward()) {
				fprintf(stderr, "T4P_DEBUG_DUMMY_FORWARD: released, frame %d\n", GlobalCounter);
				fflush(stderr);
			}

			ng_dummy_forward_blocked = false;
		}
	}

	return linput;
}

void NGFrameStart() {
	NGPrepareBackgroundPictures();   // TRNG loads them at the top of its cycle (0x1007b59b, log 1214)
	NGFrameStartExtraState();
	NGCinvHealthFrame();   // ClassicInventory's progressive actions: health and air (log 1259)
	// AkyVMix02's delayed flipeffects (592 / 594): after the line above, so
	// that the level number flipeffect 82 queued a frame ago is the engine's
	// before the door's last step runs - the original's order (log 933).
	NGAkyVMix02CycleBegin();
	NGAkyVMix02LensCycle();    // 596's drops: binoculars, statics in reach, Lara dripping (log 1310)
	NGAkyVMix01CycleBegin();   // the colour a pulse of the sky or the sun that has ended leaves (log 1267)
	NGNonHangableFrame();
	NGKeepLaraHpFrame();
	NGRollBoatsFrame();
	NGWhirlpoolDebugFrame();

	// Start a fresh "items created this frame" set for GT_CREATED_NEW_ITEM
	// (type 40). This runs at the top of the frame, before item and Lara
	// control spawn anything, and the GlobalTrigger pass at NGFrameFinish reads
	// what accumulated - so any items restored via CreateItem during a savegame
	// load are cleared here before the first gameplay frame, never firing.
	NGResetCreatedItemsForFrame();

	NGResetScanActions();
	NGResetScanFlipEffects();

	// TRNG's cycle routine (0x1007b4b3) clears the item that set off the last trigger
	// (0x1007b699) and the TriggerGroups' chosen item (0x1007b826) every frame (log 1206).
	stored_item_index_enabled_trigger = -1;
	ng_item_index_tgroup = -1;

	//

	NGStoreTestDummyFailed(false);

	//

	NGStoreTestConditionsFound(false);

	//
}

void NGPreFrameFinish() {
	NGProcessTriggerGroups();

	NGExecuteProgressiveActions();
	// Plugin_Cranes' own progressive action (CB_PROGR_ACTION_MINE), log 894.
	NGCranesTickFallingItems();
	NGCranesDebugFrame();
	NGCleanerFrame();  // Plugin_Cleaner's: the sparks of its robots' cables (log 1321)
	NGDronesFrame();   // Plugin_Drones': a drone being laid down, its camera tilting (log 1318)
}

namespace {


bool ng_standby_is_sleeping = false;

// Idle-"screensaver"-flyby audio bookkeeping.
//
// The idle sequence's own script work starts its own background music (in
// Movement At The Monastery: ENV_PLAYER_IS_SLEEPING fires a trigger group
// that plays track 109 in LOOP mode on CD channel 1), but the level's
// script never stops it again - not when the flyby camera ends, and not
// when the player wakes up. Because the area's own music sits on the OTHER
// CD channel (the level starts track 124 looping on channel 2), the two
// then play on top of each other for the rest of the session, and every
// later idle flyby re-arms the same overlap. Snapshot both channels the
// moment the idle sequence begins and put them back when it ends, so the
// flyby's music behaves like the temporary cutscene music it is and the
// scene's own music (if any) comes back.
//
// The same snapshot also drives the ducking in NGNoteStandbyCdPlay: the
// overlap is not only a leak that outlives the sequence, it is audible
// DURING it wherever the scene's own music sits on the channel the sequence
// does not take.
struct NGStandbyChannelState {
	int32_t track;
	bool active;
	bool looping;
};

const int32_t NG_STANDBY_CD_CHANNELS = 2;
NGStandbyChannelState ng_standby_audio_snapshot[NG_STANDBY_CD_CHANNELS];
bool ng_standby_audio_snapshot_valid = false;
bool ng_standby_saw_flyby = false;
// Set when the idle sequence itself plays a track on a channel (see
// NGNoteStandbyCdPlay). Needed to tell "the scene's music" apart from a
// previous idle flyby's music left looping on the same channel - the
// latter looks identical to a legitimate pre-existing track in a snapshot,
// including one restored from a savegame written while it was playing.
bool ng_standby_channel_played_by_sequence[NG_STANDBY_CD_CHANNELS];
// Set when THIS code silenced a channel for the duration of the idle sequence
// (see NGNoteStandbyCdPlay). Only used to make the ducking one-shot; the
// restore path needs no extra state, because a stopped channel reports track
// -1 and so already reads as "changed" there.
bool ng_standby_channel_ducked[NG_STANDBY_CD_CHANNELS];

void NGStandbySnapshotAudio() {
	for (int32_t i = 0; i < NG_STANDBY_CD_CHANNELS; i++) {
		ng_standby_audio_snapshot[i].track = S_CDGetTrackID((uint8_t)i);
		ng_standby_audio_snapshot[i].active = S_CDGetChannelIsActive((uint8_t)i);
		ng_standby_audio_snapshot[i].looping = S_CDGetChannelIsLooping((uint8_t)i);
		ng_standby_channel_played_by_sequence[i] = false;
		ng_standby_channel_ducked[i] = false;
	}
	ng_standby_audio_snapshot_valid = true;
	ng_standby_saw_flyby = false;

	if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
		fprintf(stderr, "STANDBY_TRACE: audio snapshot ch0=(track=%d active=%d loop=%d) ch1=(track=%d active=%d loop=%d)\n",
		        ng_standby_audio_snapshot[0].track, ng_standby_audio_snapshot[0].active, ng_standby_audio_snapshot[0].looping,
		        ng_standby_audio_snapshot[1].track, ng_standby_audio_snapshot[1].active, ng_standby_audio_snapshot[1].looping);
		fflush(stderr);
	}
}

void NGStandbyRestoreAudio(const char* reason) {
	if (!ng_standby_audio_snapshot_valid) {
		return;
	}
	ng_standby_audio_snapshot_valid = false;
	ng_standby_saw_flyby = false;

	for (int32_t i = 0; i < NG_STANDBY_CD_CHANNELS; i++) {
		const NGStandbyChannelState& saved = ng_standby_audio_snapshot[i];
		bool played_by_sequence = ng_standby_channel_played_by_sequence[i];
		bool track_changed = S_CDGetTrackID((uint8_t)i) != saved.track;

		if (!track_changed && !played_by_sequence) {
			continue; // untouched by the idle sequence
		}

		// The idle sequence played this channel but the track never changed:
		// it re-started the track already playing there, which means that
		// track was this same sequence's music left over from an earlier
		// idle flyby, not the scene's own. Silence it rather than "restore"
		// it, or the overlap survives forever (and across savegames).
		bool restore = saved.active && !(played_by_sequence && !track_changed);

		if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
			fprintf(stderr, "STANDBY_TRACE: audio restore (%s) ch%d: track %d -> %s (snapshot active=%d loop=%d played_by_sequence=%d)\n",
			        reason, i, S_CDGetTrackID((uint8_t)i), restore ? "snapshot" : "silence",
			        saved.active, saved.looping, played_by_sequence);
			fflush(stderr);
		}

		if (restore) {
			S_CDPlayExt((uint8_t)saved.track, (uint8_t)i, saved.looping, false);
		} else {
			S_CDStopExt((uint8_t)i);
		}
	}
}
} // namespace

// The idle-"screensaver" state is per level and MUST be cleared when one is
// loaded. Everything above lives in file-scope statics that were initialised
// once at program start and never again, so the AFK clock — and the "player is
// sleeping" flag itself — carried straight across a level change or a savegame
// load. Time spent in the load menu or the inventory counts as idle, so a
// player who takes a moment to choose a slot arrives in the new level with the
// counter already at or past the 60-second threshold; `ENV_PLAYER_IS_SLEEPING`
// then fires within a frame or two and the level's idle sequence starts talking
// over whatever the scene was scripted to say. In Movement At The Monastery
// that is Barry's "off to the shop" line landing on top of Yeshe as Lara mounts
// the winged horse for the boss fight.
//
// The audio snapshot is dropped rather than restored: it describes CD channels
// in the level we have just left, and putting it back would stop or restart
// tracks in the new one.
void NGResetStandby() {
	ng_standby_is_sleeping = false;
	ng_standby_saw_flyby = false;
	ng_standby_audio_snapshot_valid = false;
	for (int32_t i = 0; i < NG_STANDBY_CD_CHANNELS; i++) {
		ng_standby_channel_played_by_sequence[i] = false;
		ng_standby_channel_ducked[i] = false;
	}
}

void NGProcessStandby() {
	bool dbg_trace = T4P_GETENV("T4P_DEBUG_STANDBY_TRACE") != nullptr;

	// Report every change of the CD channels while tracing: the idle flyby's
	// music is the thing most often lost here, and a per-change line makes it
	// obvious which event killed it.
	if (dbg_trace) {
		static int32_t last_track[NG_STANDBY_CD_CHANNELS] = {-2, -2};
		static int32_t last_active[NG_STANDBY_CD_CHANNELS] = {-1, -1};
		static uint64_t last_pos[NG_STANDBY_CD_CHANNELS] = {0, 0};
		for (int32_t i = 0; i < NG_STANDBY_CD_CHANNELS; i++) {
			int32_t track = S_CDGetTrackID((uint8_t)i);
			int32_t active = S_CDGetChannelIsActive((uint8_t)i) ? 1 : 0;
			uint64_t pos = S_CDGetChannelPosition((uint8_t)i);
			bool changed = (track != last_track[i] || active != last_active[i]);
			// Report the position every 30 frames too: `active` stays true for
			// a one-shot that has already run out, so only a position that is
			// still advancing proves the channel is actually audible.
			if (changed || ((GlobalCounter % 30) == 0)) {
				fprintf(stderr, "STANDBY_TRACE: cd ch%d track=%d active=%d looping=%d pos=%llu (advanced=%llu) frame=%u sleeping=%d%s\n",
				        i, track, active, (int32_t)S_CDGetChannelIsLooping((uint8_t)i),
				        (unsigned long long)pos, (unsigned long long)(pos - last_pos[i]),
				        (uint32_t)GlobalCounter, (int32_t)ng_standby_is_sleeping, changed ? "  <== CHANGED" : "");
				fflush(stderr);
				last_pos[i] = pos;
			}
			last_track[i] = track;
			last_active[i] = active;
		}
	}

	// Watch the idle flyby's camera for its own end, before any of the
	// early-outs below: the sequence shows subtitles while it plays, which
	// trips the narration suppression further down, and its music must
	// outlive that - it belongs to the flyby, not to the idle clock.
	if (ng_standby_audio_snapshot_valid) {
		if (bUseSpotCam) {
			ng_standby_saw_flyby = true;
		} else if (ng_standby_saw_flyby) {
			NGStandbyRestoreAudio("flyby ended");
			// The idle clock started anew with the flyby's frames (log 1020):
			// the next sleep is a new one, with a snapshot of its own.
			ng_standby_is_sleeping = false;
		}
	}

	// Waking up. The idle clock itself is TRNG's (trng_standby.cpp, DLL
	// 0x1005FC80) since log 687; what is left here is the flyby-music
	// bookkeeping, which TRNG does not have.
	if (raw_input_this_frame != 0 && ng_standby_is_sleeping) {
		if (dbg_trace) {
			fprintf(stderr, "STANDBY_TRACE: frame=%u raw_input=0x%x woke up\n",
			        (uint32_t)GlobalCounter, raw_input_this_frame);
			fflush(stderr);
		}
		// Waking up only takes the flyby's music with it if the flyby is
		// actually ending. Pressing Look does end it; pressing ESC does
		// NOT - that opens the inventory and the sequence carries on
		// playing behind it. Restoring here regardless cut the flyby's
		// own music mid-sequence, and when the area has no music of its
		// own the snapshot to restore is "nothing playing", so the player
		// came back from the inventory to a still-running flyby in
		// silence. While the camera is still up, leave the audio alone
		// and let the "flyby ended" path above restore it when the
		// sequence really finishes.
		if (!bUseSpotCam) {
			NGStandbyRestoreAudio("woke up");
		}
		ng_standby_is_sleeping = false;
	}
}

namespace {
// -1 = invulnerable until explicitly removed, 0 = not invulnerable.
int32_t ng_lara_invulnerable_frames = 0;
int32_t ng_lara_invulnerable_hp = 0;

// Flipeffect 91's (E) visual: Lara drawn semi-transparent while protected.
// Decoded from Tomb_NextGeneration.dll (handler *(0x100a8633+4*(91-47)) =
// 0x1009e815): effect 1 is a STEADY alpha of 0x80; effects 2..5 ("blinking
// transparency" fast/middle/slow/very slow) start at alpha 0xFF and store a
// negated per-frame delta taken from the dword table at 0x10159ad8 =
// {., ., 64, 32, 16, 4}. The step turns at 0xff and below 0x80, so the wave
// runs 0xff..0x7f (Tomb_NextGeneration.cpp 18043; the port clamped at 128
// until log 1132) - it never drops below half visibility, which a walkthrough
// video had shown. MatM's leap-of-faith secret (TG 859) uses effect 5 with
// time 127.
const int32_t NG_INVULNERABLE_BLINK_DELTA[6] = { 0, 0, 64, 32, 16, 4 };

// TRNG's ONE transparency record, type 15 (AZ_LARA_TRANSPARENT; log 1132). Flipeffect 91 with an (E) effect and
// flipeffect 411 both write it - the later trigger replaces the earlier (the DLL looks for the record and reuses it),
// 411 with <&> 255 and flipeffect 93 free it. Its tick (Tomb_NextGeneration.cpp 18024, DLL 0x1004f7e5) ends it when
// Lara's hit points reach 0 or its frames run out, steps a blink, and hands DrawLara its intensity
// (GlobTomb4.TestChangeTransparencyLara / TransparencyLaraIntensity - ng_lara_transparency_shown*). Until log 1132 the
// port kept 91's blink and 411's opacity apart and drew the more transparent of the two.
int32_t ng_lara_transparency_frames = 0;       // 0 = no record, -1 = 0xffff (until removed), else frames left
int32_t ng_lara_transparency_effect = 0;       // ItemIndex: 1..5 = flipeffect 91's (E), -1 = flipeffect 411
int32_t ng_lara_transparency_intensity = 255;  // Arg2 (0 = invisible, 255 = opaque)
int32_t ng_lara_transparency_delta = 0;        // VetArg[0], the blink's signed step
bool ng_lara_transparency_shown = false;       // TestChangeTransparencyLara
int32_t ng_lara_transparency_shown_intensity = 255;

void NGSetLaraTransparencyRecord(int32_t frames, int32_t effect, int32_t intensity, int32_t delta) {
	ng_lara_transparency_frames = frames;
	ng_lara_transparency_effect = effect;
	ng_lara_transparency_intensity = intensity < 0 ? 0 : (intensity > 255 ? 255 : intensity);
	ng_lara_transparency_delta = delta;
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_TRANSPARENCY: gc=%u record set: effect %d intensity %d step %d frames %d\n",
		        (uint32_t)GlobalCounter, effect, ng_lara_transparency_intensity, delta, frames);
		fflush(stderr);
	}
}

// Every way the record goes: its time, Lara's death, flipeffect 93, flipeffect 411 with 255, a level start. TRNG
// clears TestChangeTransparencyLara with it; DrawLara's look fade then brings her back by 8 a drawn frame.
void NGEndLaraTransparency(const char *why) {
	if ((ng_lara_transparency_frames || ng_lara_transparency_shown) && T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_TRANSPARENCY: gc=%u record ends (%s) at intensity %d\n", (uint32_t)GlobalCounter, why,
		        ng_lara_transparency_intensity);
		fflush(stderr);
	}
	ng_lara_transparency_frames = 0;
	ng_lara_transparency_effect = 0;
	ng_lara_transparency_delta = 0;
	ng_lara_transparency_shown = false;
}
}

static int16_t NGFindLaraFlame();

// TRNG's protection is a progressive-action record, type 0x10 (AZ_LARA_IMMORTAL; flipeffect
// 91 = 0x1009e815, its tick 0x1004f948 - log 949), and it works THROUGH Lara's burn bit
// (FlagsLara 0x80df04 & 8, the SDK's FL_IS_BURNING = lara.burn):
//  - flipeffect 91 does nothing while the bit is set: a burning Lara is not made
//    invulnerable (Peak Pyramid and Magic Amulet of Bastet put flipeffect 92 just before
//    91), and since the record sets the bit every frame, a second 91 during the protection
//    neither restarts nor extends it;
//  - every frame the record sets the bit, so every fire source of the exe leaves her alone
//    (flame emitter 0x414BC2, burning floor 0x41647C, LaraBurn 0x414D90 - flipeffect 63 too
//    - fire sparks, a burning static), and the other "!lara.burn" tests treat her as
//    burning: the guardian holds its laser, a locust swarm dies away, the hydra's beak and
//    TRNG's fish do not bite, a damage room's bar stands still. It also gives her hit points
//    back, and turns a fatal landing into a crouch (below);
//  - its end - the time, or flipeffect 93 - clears the bit.
// A flame Lara already has keeps burning throughout: FlameControl (exe 0x414C30) tests
// nothing but water, so it costs 7 hit points a frame again once the protection is over,
// in TRNG as here, until water or flipeffect 92. The bell ramp's TriggerGroup 916 gives
// flipeffect 63 right after 91, before the record's first frame, so she does burn there.
void NGSetLaraInvulnerable(int32_t seconds, int32_t effect) {
	if (lara.burn) {
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NG_INVULNERABLE: gc=%u flipeffect 91 refused - Lara's burn bit is set (%s)\n",
			        (uint32_t)GlobalCounter, ng_lara_invulnerable_frames ? "already invulnerable" : "burning");
			fflush(stderr);
		}
		return;
	}
	ng_lara_invulnerable_frames = (seconds <= 0) ? -1 : seconds * NG_TICKS_PER_SECOND;
	ng_lara_invulnerable_hp = lara_item ? lara_item->hit_points : 1000;

	// The (E) effect is the transparency record, with the protection's time (trng_flipeffects.cpp 3683): 1 a steady
	// 0x80, 2-5 a blink from 0xff by VetIncTrasparenza[E]. (E) 0 leaves the record alone - a 411 opacity stays.
	if (effect == 1) {
		NGSetLaraTransparencyRecord(ng_lara_invulnerable_frames, 1, 0x80, ng_lara_transparency_delta);
	} else if (effect >= 2 && effect <= 5) {
		NGSetLaraTransparencyRecord(ng_lara_invulnerable_frames, effect, 0xff, -NG_INVULNERABLE_BLINK_DELTA[effect]);
	} else if (effect > 5) {
		NGSetLaraTransparencyRecord(ng_lara_invulnerable_frames, effect, 0xff, 0);   // TRNG reads past its table here
	}
}

void NGClearLaraInvulnerable() {
	ng_lara_invulnerable_frames = 0;
}

// Flipeffect 93 (0x1009eaf6): every record of type 0x10 and of type 0x0f (91's blink, and
// flipeffect 411's opacity, which TRNG keeps in the same record type) is freed, Lara's burn
// bit cleared - also when she is burning for real, as TRNG does - and GODS's marker with it
// (the caller).
void NGEndLaraInvulnerable() {
	NGClearLaraInvulnerable();
	NGClearLaraOpacity();
	lara.burn = 0;
}

bool NGIsLaraInvulnerable() {
	return ng_lara_invulnerable_frames != 0;
}

int32_t NGGetLaraInvulnerableFrames() {
	return ng_lara_invulnerable_frames;
}

// The private chunk 0x8436 still carries flipeffect 91's effect and the record's intensity: 0 and 255 when the record
// is 411's or absent.
int32_t NGGetLaraInvulnerableEffect() {
	return (ng_lara_transparency_frames && ng_lara_transparency_effect >= 1) ? ng_lara_transparency_effect : 0;
}

int32_t NGGetLaraInvulnerableAlpha() {
	return NGGetLaraInvulnerableEffect() ? ng_lara_transparency_intensity : 255;
}

// Chunk 0x8436 (read after 0x8007): the protection; and its blink, for a save of ours from before log 1051 that has
// no record 15 in 0x8007 - a record 0x8007 gave stays.
void NGRestoreLaraInvulnerableFrames(int32_t frames, int32_t effect, int32_t alpha) {
	ng_lara_invulnerable_frames = frames;
	ng_lara_invulnerable_hp = lara_item ? lara_item->hit_points : 1000;
#if T4P_LEGACY_SAVES
	if (effect >= 1 && effect <= 5 && frames && !ng_lara_transparency_frames) {
		const int32_t step = effect >= 2 ? -NG_INVULNERABLE_BLINK_DELTA[effect] : 0;
		const int32_t start = effect == 1 ? 0x80 : 0xff;
		NGSetLaraTransparencyRecord(frames, effect, (alpha >= 0 && alpha <= 255) ? alpha : start, step);
	}
#else
	(void)alpha;
	if (effect >= 1 && effect <= 5 && frames && !ng_lara_transparency_frames)
		T4POldSaveForm("the blink of Lara's protection without TRNG's record of it (before log 1051)");
#endif
}

// TRNG's progressive records for flipeffects 91 and 411 (log 1051; makers DLL
// 0x1009e815 / 0x100a8469, ticks 0x1004f948 / 0x1004f7e5):
//   16 (AZ_LARA_INVULNERABLE)  +4 frames (0xffff = until removed), +6 hit points
//   15 (AZ_LARA_TRANSPARENT)   +2 91's effect 1..5, or -1 for 411's opacity;
//                              +4 frames, +6 the alpha, +8 the signed step
// TRNG has ONE record 15, the last trigger's; the port keeps 91's blink and 411's
// opacity apart and draws the more transparent - the blink is the one written.
int32_t NGSynthesizeLaraProtectionRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	if (ng_lara_invulnerable_frames && n < max_out) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_LARA_IMMORTAL;
		r->duration = ng_lara_invulnerable_frames < 0 ? 0xffff : (uint16_t)ng_lara_invulnerable_frames;
		r->argument1_u16 = (uint16_t)ng_lara_invulnerable_hp;
	}
	if (ng_lara_transparency_frames && n < max_out) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_LARA_TRANSPARENT;
		r->item_index = (int16_t)ng_lara_transparency_effect;
		r->duration = ng_lara_transparency_frames < 0 ? 0xffff : (uint16_t)ng_lara_transparency_frames;
		r->argument1_u16 = (uint16_t)ng_lara_transparency_intensity;
		r->argument2_i32[0] = ng_lara_transparency_delta;
	}
	return n;
}

// The inverse. A blink (record 15 with an effect) belongs to a protection, its
// record 16 always ahead of it in the list (flipeffect 91 makes it first); a
// blink whose protection is gone stays as a plain opacity here.
void NGRestoreLaraProtectionRecord(const NGProgressiveAction *rec) {
	const int32_t frames = rec->duration == 0xffff ? -1 : (int32_t)rec->duration;
	if (!frames)
		return;
	if (rec->type == AZ_LARA_IMMORTAL) {
		NGRestoreLaraInvulnerableFrames(frames, 0, 255);
	} else {
		// Record 15 as written, by TRNG or by us (since 1051 ours wrote 91's blink in preference to 411's opacity).
		// A blink whose step is missing gets its table's.
		const int32_t effect = rec->item_index;
		int32_t step = rec->argument2_i32[0];
		if (effect >= 2 && effect <= 5 && !step)
			step = -NG_INVULNERABLE_BLINK_DELTA[effect];
		NGSetLaraTransparencyRecord(frames, effect, rec->argument1_u16 > 255 ? 255 : rec->argument1_u16, step);
	}
}

void NGProcessLaraInvulnerability() {
	// T4P_DEBUG_NG_TRACE: one line whenever the protection, the burn bit or Lara's flame
	// changes (log 949) - the bit has no other trace.
	if (lara_item && T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		static int32_t last_key = -1;
		const bool flame = NGFindLaraFlame() != NO_ITEM;
		const int32_t key = (ng_lara_invulnerable_frames ? 1 : 0) | (lara.burn ? 2 : 0) | (flame ? 4 : 0) | (lara.BurnGreen ? 8 : 0);
		if (key != last_key) {
			last_key = key;
			fprintf(stderr, "NG_BURN: gc=%u invulnerable=%d (frames %d) burn=%d flame=%d green=%d hp=%d anim=%d\n",
			        (uint32_t)GlobalCounter, ng_lara_invulnerable_frames ? 1 : 0, ng_lara_invulnerable_frames,
			        (int32_t)lara.burn, flame ? 1 : 0, (int32_t)lara.BurnGreen, (int32_t)lara_item->hit_points,
			        (int32_t)lara_item->anim_number);
			fflush(stderr);
		}
	}

	if (!ng_lara_invulnerable_frames || !lara_item) {
		return;
	}

	// The record's tick (0x1004f948): its frames run down unless it lasts until removed,
	// and at 0 it clears the burn bit and is freed - nothing else happens that frame. Flipeffect
	// 91's blink is the transparency record, with its own count of the same frames
	// (NGProcessLaraTransparency): it ends there, and clears GODS's marker (log 1132).
	if (ng_lara_invulnerable_frames > 0 && --ng_lara_invulnerable_frames == 0) {
		lara.burn = 0;
		return;
	}

	// Otherwise it SETS the bit (see NGSetLaraInvulnerable).
	lara.burn = 1;

	// The hit points. TRNG writes back the value the record took at flipeffect 91, every
	// frame - a medipack (or a recharge flipeffect) used meanwhile is spent and undone. The
	// port keeps a HIGHER value as the new baseline instead: an error of the original
	// corrected, the port's ruling (log 949). Restoring health rather than
	// patching every damage site is TRNG's own way.
	if (lara_item->hit_points < ng_lara_invulnerable_hp) {
		lara_item->hit_points = ng_lara_invulnerable_hp;
		lara_item->hit_status = 0;
	} else {
		ng_lara_invulnerable_hp = lara_item->hit_points;
	}

	// A fatal landing: animation 25 (state 8, the death after a long fall) becomes the crouch
	// (222, state 71) - TRNG's 0x100552ec with flag 0: the animation, its first frame, its
	// state and its speed, the goal state left alone - with the CUST_SFX sound
	// TS_AFTER_FALLING_AS_INVULNERABLE (default 1) at Lara, flag 2, and a camera bounce of
	// -146 (exe EarthQuake 0x7FE738). The manual: "When Lara is invulnerable and she falls
	// from a great height, she will not die but touches the floor and comes back to a stand
	// up position after a short animation." Before log 949 she stayed in the death pose here,
	// alive.
	if (lara_item->anim_number == 25) {
		NGSetItemAnimation(lara.item_number, 222, true, false, true, false);
		SoundEffect(NGCustSfx(NG_TS_AFTER_FALLING_AS_INVULNERABLE), &lara_item->pos, SFX_ALWAYS);
		camera.bounce = -146;
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NG_INVULNERABLE: gc=%u fatal landing -> anim %d state %d, sound %d, hp %d\n",
			        (uint32_t)GlobalCounter, (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state,
			        NGCustSfx(NG_TS_AFTER_FALLING_AS_INVULNERABLE), (int32_t)lara_item->hit_points);
			fflush(stderr);
		}
	}

}

// ---------------------------------------------------------------------------
// Flipeffect 411: "Lara. Set <&> opacity level of Lara for (E) seconds" (handler 0x100a8469; trng_flipeffects.cpp
// 8025): the transparency record, reused if there is one, with <&> as its intensity, no blink (ItemIndex -1) and
// (E) * 30 frames, (E) 0 = 0xffff (until removed). <&> 255 frees the record instead. Saved as TRNG saves it, the
// type-15 record of chunk 0x8007 (log 1051).
void NGSetLaraOpacity(int32_t alpha, int32_t seconds) {
	NGSetLaraTransparencyRecord((seconds <= 0) ? -1 : seconds * NG_TICKS_PER_SECOND, -1, alpha, 0);
}

bool NGLaraIsTransparent() {
	return ng_lara_transparency_frames != 0;
}

// Flipeffect 411 with 255, flipeffect 93, a level start: the record is freed.
void NGClearLaraOpacity() {
	NGEndLaraTransparency("removed");
}

// The record's tick (Tomb_NextGeneration.cpp 18024, DLL 0x1004f7e5), once per game frame. Its end clears StatusNG
// bit 8, GODS's marker (0x1004f807 / 0x1004f869; log 897).
void NGProcessLaraTransparency() {
	if (!ng_lara_transparency_frames || !lara_item)
		return;
	if (lara_item->hit_points <= 0) {
		NGEndLaraTransparency("Lara's hit points 0");
		NGTypedCheatSetGodsMarker(false);
		return;
	}
	if (ng_lara_transparency_frames > 0 && --ng_lara_transparency_frames == 0) {
		NGEndLaraTransparency("time");
		NGTypedCheatSetGodsMarker(false);
		return;
	}
	// A blink: the step reverses at 0xff and below 0x80, so it runs 0xff..0x7f.
	if (ng_lara_transparency_effect >= 2 && ng_lara_transparency_effect <= 5) {
		ng_lara_transparency_intensity += ng_lara_transparency_delta;
		if (ng_lara_transparency_intensity >= 0xff) {
			ng_lara_transparency_intensity = 0xff;
			ng_lara_transparency_delta = -NG_INVULNERABLE_BLINK_DELTA[ng_lara_transparency_effect];
		}
		if (ng_lara_transparency_intensity < 0x80)
			ng_lara_transparency_delta = NG_INVULNERABLE_BLINK_DELTA[ng_lara_transparency_effect];
	}
	ng_lara_transparency_shown = true;
	ng_lara_transparency_shown_intensity = ng_lara_transparency_intensity;

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE") && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "NG_TRANSPARENCY: gc=%u effect %d intensity %d step %d frames %d\n", (uint32_t)GlobalCounter,
		        ng_lara_transparency_effect, ng_lara_transparency_intensity, ng_lara_transparency_delta,
		        ng_lara_transparency_frames);
		fflush(stderr);
	}
}

// DrawLara (patch 0x59 at 0x41D0B8, DLL 0x100d5975): while the record has been ticked, her look-fade value is its
// intensity, and the look itself is not asked.
bool NGLaraTransparencyShown(int32_t *intensity) {
	if (!ng_lara_transparency_shown)
		return false;
	*intensity = ng_lara_transparency_shown_intensity;
	return true;
}

// Patch 0x113 at 0x44E5FA (DLL 0x100d9ac3), in the 1.3.0.7 builds read (Peak Pyramid, Dark Secrets of Abydos, the
// Monastery, Mists of Avalon ...): an intensity of 0 does not draw Lara at all - not her shadow nor her gun flashes;
// the mirrors still run. 1.2.2.7 (Requiem) and 1.2.2.6 (Coyote Creek 2) have no such test: she is drawn at alpha 0.
bool NGLaraTransparencyHidesLara() {
	return ng_lara_transparency_shown && ng_lara_transparency_shown_intensity == 0 && ng_script_is_trng &&
	       is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0);
}

// Lara's flame, as TRNG finds it (0x10099e47): the first active effect of FLAME (0x8e) with
// the shade CreateEffect gives (0x4210) - LaraBurn makes it - or NO_ITEM; the walk stops
// when the list comes back to its start.
static int16_t NGFindLaraFlame() {
	const int16_t first = next_fx_active;
	for (int16_t fx_number = first; fx_number != NO_ITEM; ) {
		if (fx_number < 0 || fx_number >= 24)   // InitialiseFXArray's 24 effects
			return NO_ITEM;
		const FX_INFO &fx = effects[fx_number];
		if (fx.object_number == FLAME && (uint16_t)fx.shade == 0x4210)
			return fx_number;
		fx_number = fx.next_active;
		if (fx_number == first)
			return NO_ITEM;
	}
	return NO_ITEM;
}

// Flipeffect 92 (0x1009ea20). Without a flame on Lara it does nothing at all. With one: that
// flame is killed, the green-fire bit cleared (FlagsLara2 & 2, the SDK's FL2_IS_BURNING =
// lara.BurnGreen), and the burn bit too unless the protection holds it (a record of type
// 0x10 exists); the caller then clears GODS's marker. Before log 949 the port killed every
// FLAME effect and cleared both bits and the marker in any case.
bool NGRemoveLaraFlame() {
	const int16_t fx_number = NGFindLaraFlame();
	if (fx_number == NO_ITEM)
		return false;
	KillEffect(fx_number);
	lara.BurnGreen = 0;
	if (!NGIsLaraInvulnerable())
		lara.burn = 0;
	return true;
}

bool NGLaraBurnForSave() {
	if (NGIsLaraInvulnerable())
		return NGFindLaraFlame() != NO_ITEM;
	return lara.burn != 0;
}

// Set by RestoreLaraData for a TRNG game's file restore; read once the TRNG chunks are in.
static bool ng_lara_relight_pending = false;

void NGDeferLaraRelight() {
	ng_lara_relight_pending = true;
}

// TRNG's patch 0xCB (DLL 0x100d800d): the burn bit stays set and nothing is lit while a
// record of type 0x10 exists (0x100cd7ea); otherwise the bit is cleared and LaraBurn runs,
// the exe's own restore. Here the protection comes from chunk 0x8436, so the test waits for
// NGReadNGSavegameInfo. The port's saves write the bit as NGLaraBurnForSave gives it.
void NGRestoreLaraBurnAfterLoad() {
	if (!ng_lara_relight_pending)
		return;
	ng_lara_relight_pending = false;
	if (NGIsLaraInvulnerable()) {
		lara.burn = 1;
	} else {
		lara.burn = 0;
		LaraBurn();
	}
}

void NGNoteStandbyCdPlay(uint8_t channel_id) {
	if (!ng_standby_audio_snapshot_valid || channel_id >= NG_STANDBY_CD_CHANNELS) {
		return;
	}

	ng_standby_channel_played_by_sequence[channel_id] = true;

	// The idle sequence has just established music of its own, so silence the
	// scene's music on the OTHER channel for as long as the sequence runs.
	// TRNG's two CD channels (background/foreground) play simultaneously by
	// design, and levels do layer them - Movement At The Monastery's bell
	// parcours loops track 127 "waterfall" on channel 1 and track 18 on
	// channel 2 together. The idle flyby's own trigger group only replaces
	// channel 1 (track 109), so without this the parcours layer keeps playing
	// underneath the flyby's music.
	//
	// JUDGEMENT CALL, not decoded behaviour: nothing in the level's script
	// stops the other channel, so a bit-faithful engine would let the two
	// overlap. It is the same call already made for this sequence's HUD (see
	// NGAkyVMix02DrawPanels) and for restoring the music afterwards, and it
	// is what TRNG's own StandBy= command does by default - its FSB_OVERLAP_
	// AUDIO flag exists precisely to opt back IN to overlapping, the manual
	// warning that two music tracks at once is a mistake. Ducking on the
	// sequence's first play (rather than the moment it starts) keeps an idle
	// sequence that brings no music of its own from cutting the scene to
	// silence.
	for (int32_t other = 0; other < NG_STANDBY_CD_CHANNELS; other++) {
		if (other == (int32_t)channel_id || ng_standby_channel_ducked[other] ||
		        ng_standby_channel_played_by_sequence[other] || !ng_standby_audio_snapshot[other].active) {
			continue;
		}

		ng_standby_channel_ducked[other] = true;
		S_CDStopExt((uint8_t)other);

		if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
			fprintf(stderr, "STANDBY_TRACE: audio duck ch%d (track %d) - idle sequence took ch%d\n",
			        other, ng_standby_audio_snapshot[other].track, (int32_t)channel_id);
			fflush(stderr);
		}
	}
}

// ENV_PLAYER_IS_SLEEPING (TRNG 0x1005840E): the idle clock - frames since the
// last game command or movement, the clock StandBy= runs on - has reached the
// condition's own DistanceForEnv (tick frames; Movement At The Monastery: 1800).
// The first time it holds, the scene's music is snapshotted for the flyby that
// usually follows (our bookkeeping, not TRNG's).
bool NGIsPlayerSleeping(int32_t frames) {
	// T4P_DEBUG_STANDBY_THRESHOLD=<frames> overrides the level's value, so a
	// test need not wait a minute.
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_STANDBY_THRESHOLD"))
		frames = atoi(dbg);
	const bool sleeping = NGStandbyIdleFrames() >= (uint32_t)(int32_t)(int16_t)frames;
	if (sleeping && !ng_standby_is_sleeping) {
		if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
			fprintf(stderr, "STANDBY_TRACE: entering SLEEPING at idle_frames=%u (param %d)\n",
			        NGStandbyIdleFrames(), frames);
			fflush(stderr);
		}
		if (!ng_standby_audio_snapshot_valid) {
			NGStandbySnapshotAudio();
		}
		ng_standby_is_sleeping = true;
	}
	return sleeping;
}

// The fly-by an idle sequence started is on screen (Movement At The Monastery). The
// snapshot lives from the first "asleep" to that fly-by's end, a key pressed meanwhile
// (Escape's inventory) included.
bool NGIdleFlybyRuns() {
	return bUseSpotCam && ng_standby_audio_snapshot_valid;
}

// ENV_PLAYER_WOKE_UP (TRNG 0x1005843D): any game command this frame - TRNG
// tests its extended input word (pInputExtGameCommands) for non-zero.
bool NGDidPlayerJustWakeUp() {
	return input != 0;
}

// ---------------------------------------------------------------------------
// TRNG's typed cheats (log 897) - the "cheats" step of TRNG's frame routine.
// Read in Tomb_NextGeneration.dll 1.3.0.7 (The Cursed Conundrum's):
//  - the frame routine 0x1005fc80 calls 0x1005cdfe (at 0x10060094, right after the
//    GlobalTrigger pass) only when the script's FlyCheat bit ([pScriptMainFlags] & 1 =
//    Gameflow->CheatEnabled) AND FlagOptions bit 0 (Diagnostic=ENABLED, 0x1037b5a2) are
//    set - the manual's remark under DGX_CHEATS. SET_DISABLE_CHEATS does not gate them.
//  - a counter (0x1023b4ce) counts frames; from 15 on, the key reader 0x1005cd41 gives the
//    first held key among DirectInput codes 0x10..0x32 (the three letter rows) of the
//    exe's key array, else 0. A key, or 30 frames without one (then 0), is shifted into a
//    four-byte buffer (0x1023b4ca) and the counter restarts. The buffer as a little-endian
//    dword is compared with six words:
//      KILL 0x26261725  KillActiveBaddies(0) (exe 0x437380)
//      ROOM 0x32181813  FlipMap(i) (exe 0x44BBF0) for i < 32 (10 for a script that is not
//                       TRNG's, byte 0x101bd87d - never here: the step needs a TRNG script)
//      IAIR 0x13171e17  StatusNG |= 1: infinite air, the bit flipeffect 104 sets
//      GODS 0x1f201822  StatusNG bit 8 set: flipeffect 93; else flipeffect 91 with <&> 0,
//                       (E) 5 (invulnerable until removed, the slowest blink) and bit 8 set
//      DOOR 0x13181820  0x100cb71c: action 26 with (E) 1 (open) for every item of the
//                       trapdoor (122-129) or door (322-334) slots, SCANF_DIRECT_CALL
//      STAR 0x131e141f  removes the first AZ_SHOW_FLARE_LIGHT (44) record, or, with none,
//                       adds one on Lara with duration 0xffff (0x1005cd7f)
//  - the buffer and the counter are zeroed at level start (0x100b3ffa).
// DGX_CHEATS only SHOWS the buffer ("CHEATS: ", 0x10048361) on the diagnostic screen,
// which this port does not draw.
// DOOR's bound is StrGlobAddress +0x20c, TotItemsMax in this build: set to the level's item count at load
// (0x100dc480), raised by every CreateItem (TRNG's patch 0x145 at the exe's 0x453889 -> 0x100da5b2) and lowered
// only when TRNG's plugin service frees the top slot (0x1002f625, which also sets that slot's object to 0). So DOOR
// sees the level's items and every item created during play. Here: the level's items and every created slot that
// is not on the free list - the same set, except that a slot tomb4's KillItem freed below TRNG's bound is skipped:
// it keeps its object number, and activating it would put a free-list item into the active list.
namespace {
uint8_t ng_typed_cheat_keys[4] = {};
uint32_t ng_typed_cheat_counter = 0;
bool ng_typed_cheat_gods = false;

// T4P_DEBUG_TRNG_CHEAT_TYPE="<gc>:<WORD>[;<gc>:<WORD>...]" - from GlobalCounter <gc> on, each
// call of the key reader (one per sample) returns the next letter of WORD instead of the
// keyboard. Only the cheat sees these keys; the game's input does not.
uint8_t NGTypedCheatDebugKey() {
	static const char* spec = nullptr;
	static bool parsed = false;
	static int32_t entry_gc[8];
	static char entry_word[8][8];
	static int32_t entry_pos[8];
	static int32_t entries = 0;
	if (!parsed) {
		parsed = true;
		spec = T4P_GETENV("T4P_DEBUG_TRNG_CHEAT_TYPE");
		for (const char* p = spec; p && *p && entries < 8; ) {
			int32_t gc = 0;
			char word[8] = {};
			if (sscanf(p, "%d:%7[A-Za-z]", &gc, word) == 2) {
				entry_gc[entries] = gc;
				for (int32_t k = 0; k < 8; k++)
					entry_word[entries][k] = (char)toupper((unsigned char)word[k]);
				entry_pos[entries] = 0;
				entries++;
			}
			const char* next = strchr(p, ';');
			p = next ? next + 1 : nullptr;
		}
	}
	// DirectInput codes of A..Z.
	static const uint8_t dik_letter[26] = {
		0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
		0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c,
	};
	for (int32_t e = 0; e < entries; e++) {
		if ((int32_t)GlobalCounter < entry_gc[e] || !entry_word[e][entry_pos[e]])
			continue;
		const char c = entry_word[e][entry_pos[e]++];
		return (c >= 'A' && c <= 'Z') ? dik_letter[c - 'A'] : 0;
	}
	return 0;
}

// For the trace: the creatures KillActiveBaddies would take.
int32_t NGTypedCheatCountActiveCreatures() {
	int32_t n = 0;
	for (int16_t i = next_item_active; i != NO_ITEM; i = items[i].next_active) {
		if (objects[items[i].object_number].intelligent || NGTokyoSUIsDrivenNPCSlot(items[i].object_number))
			n++;
	}
	return n;
}

// 0x1005cd41.
uint8_t NGTypedCheatReadKey() {
	if (const uint8_t injected = NGTypedCheatDebugKey())
		return injected;
	if (!keymap)
		return 0;
	for (int32_t dik = 0x10; dik < 0x33; dik++) {
		const int32_t scancode = convert_tomb_keycode_to_sdl_scancode(dik);
		if (scancode != SDL_SCANCODE_UNKNOWN && keymap[scancode])
			return (uint8_t)dik;
	}
	return 0;
}
}

void NGResetTypedCheats() {
	memset(ng_typed_cheat_keys, 0, sizeof(ng_typed_cheat_keys));
	ng_typed_cheat_counter = 0;
	ng_typed_cheat_gods = false;
}

bool NGTypedCheatGodsMarker() {
	return ng_typed_cheat_gods;
}

void NGTypedCheatSetGodsMarker(bool on) {
	ng_typed_cheat_gods = on;
}

void NGProcessTypedCheats() {
	static_assert(TRAPDOOR1 == 0x7a && SCALING_TRAPDOOR == 0x81, "DOOR's trapdoor range (0x100cb769)");
	static_assert(DOOR_TYPE1 == 0x142 && UNDERWATER_DOOR == 0x14e, "DOOR's door range (0x100cb787)");

	// T4P_DEBUG_TRNG_CHEATS=1: as if the script had FlyCheat=ENABLED and Diagnostic=ENABLED
	// (no installed script has either).
	const bool forced = T4P_GETENV("T4P_DEBUG_TRNG_CHEATS") != nullptr;
	if (!ng_script_is_trng || !lara_item)
		return;
	if (!forced && (!Gameflow->CheatEnabled || !NGScriptDiagnosticsEnabled()))
		return;

	if (++ng_typed_cheat_counter < 15)
		return;
	const uint8_t key = NGTypedCheatReadKey();
	if (!key && ng_typed_cheat_counter < 30)
		return;
	ng_typed_cheat_counter = 0;

	ng_typed_cheat_keys[0] = ng_typed_cheat_keys[1];
	ng_typed_cheat_keys[1] = ng_typed_cheat_keys[2];
	ng_typed_cheat_keys[2] = ng_typed_cheat_keys[3];
	ng_typed_cheat_keys[3] = key;
	const uint32_t typed = (uint32_t)ng_typed_cheat_keys[0] | ((uint32_t)ng_typed_cheat_keys[1] << 8) |
	                       ((uint32_t)ng_typed_cheat_keys[2] << 16) | ((uint32_t)ng_typed_cheat_keys[3] << 24);

	const bool trace = T4P_GETENV("T4P_DEBUG_TRNG_CHEATS") || T4P_GETENV("T4P_DEBUG_TRNG_CHEAT_TYPE");
	if (trace && key) {
		fprintf(stderr, "TRNG_CHEAT: gc=%u key 0x%02x buffer %08x\n", (uint32_t)GlobalCounter, key, typed);
		fflush(stderr);
	}

	const char* word = nullptr;
	switch (typed) {
		case 0x26261725: { // KILL
			word = "KILL";
			const int32_t before = trace ? NGTypedCheatCountActiveCreatures() : 0;
			KillActiveBaddies(NULL);
			if (trace) {
				fprintf(stderr, "TRNG_CHEAT: KILL active creatures %d -> %d\n", before, NGTypedCheatCountActiveCreatures());
				fflush(stderr);
			}
			break;
		}
		case 0x32181813: { // ROOM
			word = "ROOM";
			const int32_t groups = ng_script_is_trng ? 32 : 10;
			uint32_t before = 0, after = 0;
			for (int32_t i = 0; i < groups; i++)
				before |= flip_stats[i] ? (1u << i) : 0;
			for (int32_t i = 0; i < groups; i++)
				FlipMap(i);
			for (int32_t i = 0; i < groups; i++)
				after |= flip_stats[i] ? (1u << i) : 0;
			if (trace) {
				fprintf(stderr, "TRNG_CHEAT: ROOM flip groups set 0x%08x -> 0x%08x\n", before, after);
				fflush(stderr);
			}
			break;
		}
		case 0x13171e17: { // IAIR
			word = "IAIR";
			ng_lara_infinite_air = true;
			break;
		}
		case 0x1f201822: { // GODS
			word = "GODS";
			if (ng_typed_cheat_gods) {
				NGPerformTRNGFlipEffect(LARA_REMOVE_INVULNERABLE_STATUS, 0, SCANF_DIRECT_CALL);
			} else {
				NGPerformTRNGFlipEffect(LARA_INVULNERABLE_FOR_X_TIME_WITH_EFFECT, 0x500, SCANF_DIRECT_CALL);
				ng_typed_cheat_gods = true;
			}
			break;
		}
		case 0x13181820: { // DOOR
			word = "DOOR";
			static uint8_t slot_is_free[ITEM_COUNT];
			GetFreeItemSlots(slot_is_free);
			for (int32_t i = 0; i < ITEM_COUNT; i++) {
				if (i >= level_items && slot_is_free[i])
					continue;
				const int16_t obj = items[i].object_number;
				if ((obj >= TRAPDOOR1 && obj <= SCALING_TRAPDOOR) || (obj >= DOOR_TYPE1 && obj <= UNDERWATER_DOOR))
					NGPerformTRNGAction(0x11a, (uint16_t)i, SCANF_DIRECT_CALL);
			}
			break;
		}
		case 0x131e141f: { // STAR
			word = "STAR";
			int32_t i = 0;
			for (; i < progressive_action_count; i++) {
				if (progressive_actions[i].type == AZ_SHOW_FLARE_LIGHT) {
					progressive_actions[i].type = AZ_NONE;
					break;
				}
			}
			if (i == progressive_action_count) {
				if (NGProgressiveAction* rec = NGCreateProgressiveAction()) {
					rec->type = AZ_SHOW_FLARE_LIGHT;
					rec->item_index = lara.item_number;
					rec->duration = 0xffff;
				}
			}
			break;
		}
		default:
			break;
	}

	if (word && trace) {
		fprintf(stderr, "TRNG_CHEAT: gc=%u %s (infinite air %d, gods %d, invulnerable %d)\n",
		        (uint32_t)GlobalCounter, word, (int32_t)ng_lara_infinite_air, (int32_t)ng_typed_cheat_gods,
		        (int32_t)NGIsLaraInvulnerable());
		fflush(stderr);
	}
}

uint32_t ng_game_counter = 0;
uint32_t ng_frames_since_entry = 0;

void NGFrameFinish() {
	// TEMP DEBUG (sleigh/teleporter repro)
	if (T4P_GETENV("T4P_DEBUG_FRAMEFINISH_TRACE")) {
		fprintf(stderr, "NGFrameFinish: gc=%u gfCurrentLevel=%d\n", (uint32_t)GlobalCounter, gfCurrentLevel);
		fflush(stderr);
	}
	NGFmvFrame();   // the title's video (log 1268)

	// TODO: Singleshot resumed stuff

	// TODO: Store Lara's last HP Value

	// TODO: diagnostics

	NGProcessCreatedItems();

	// TRNG steps it here, ahead of its GlobalTriggers and organizers.
	ng_game_counter++;
	ng_frames_since_entry++;

	// FlagsKeysOld = InputExtGameCommands (0x1005fe3f), and further down the
	// same routine (0x1005ff3a) TestShootingInProgress cleared when the fire key
	// is not in it: CUST_WEAPON's WEAP_DISABLE_AUTO_SHOT (log 1223).
	NGWeaponCycleEnd();

	// TODO: roll boats

	// TRNG's TrovaItemUsedByLara (0x1005fe56), log 1206.
	NGFindItemUsedByLara();

	// TODO: set time of last command

	// TODO: Store health again (?)

	NGProcessStandby();
	NGStandbyUpdate();

	// TODO: Control Death Creatures

	// TODO: Test old CD triggers

	// The demo player: the title's waiting time, and the ways out of the title and of a
	// title demo's level - the cycle ends here then (0x1005ffc1; log 1236).
	if (ng_script_is_trng && NGDemoCycleEnd())
		return;

	// A video is due: the cycle ends here, and the game's loop shows it after the next picture
	// (`return 0x80` ahead of the GlobalTriggers; log 1268).
	if (NGFmvIsDue())
		return;

	// Must run right before the GlobalTrigger pass: the keypad's
	// GT_KEYPAD_SHOWED/REMOVED events last exactly one pass.
	NGKeypadUpdate();

	//
	NGProcessGlobalTriggers(NO_ITEM);

	NGKeypadClearEvents();
	NGElevatorClearEvents();

	// TRNG's typed cheats - the frame routine's next step after its GlobalTrigger
	// pass (0x10060094; log 897).
	NGProcessTypedCheats();

	// TODO: static collision

	// TODO: adaptive far view

	//
	NGProcessOrganizers();

	NGProcessCutsceneLevel();

	// TRNG damage rooms (Damage= command; e.g. toxic gas floods).
	NGProcessDamageRooms();

	// TRNG cold water rooms - the freeze bar drains while Lara swims in ice
	// water and drains her health once empty.
	NGProcessColdWater();

	// Must run after everything that can damage Lara this frame (flipeffect
	// 91, see trng.h).
	NGProcessLaraInvulnerability();
	NGProcessLaraTransparency();

	NGDebugCutsceneShotList();   // T4P_DEBUG_SHOT_LIST

	// TEMP DEBUG (bell-ramp scripted-fire repro): T4P_DEBUG_BURN_TEST=<frame>
	// replays trigger group 916's shape - make Lara invulnerable, then set
	// her on fire - and traces her health, so the "scripted fire must not
	// kill her" behaviour can be checked without reaching the bell ramp.
	if (const char* dbg_burn = T4P_GETENV("T4P_DEBUG_BURN_TEST")) {
		static int32_t dbg_burn_frame = -1;
		if (dbg_burn_frame < 0)
			dbg_burn_frame = atoi(dbg_burn);
		int32_t rel = (int32_t)GlobalCounter - dbg_burn_frame;
		if (rel == 0) {
			NGSetLaraInvulnerable(0, 0);
			LaraBurn();
			fprintf(stderr, "BURN_TEST: gc=%u invulnerable + burning, hp=%d\n", (uint32_t)GlobalCounter, lara_item->hit_points);
			fflush(stderr);
		} else if (rel > 0 && rel % 30 == 0 && rel <= 300) {
			fprintf(stderr, "BURN_TEST: gc=%u burn=%d hp=%d\n", (uint32_t)GlobalCounter, (int32_t)lara.burn, lara_item->hit_points);
			fflush(stderr);
		} else if (rel == 330) {
			NGRemoveLaraFlame();        // flipeffect 92, then 93
			NGEndLaraInvulnerable();
			fprintf(stderr, "BURN_TEST: gc=%u flames removed, burn=%d hp=%d\n", (uint32_t)GlobalCounter, (int32_t)lara.burn, lara_item->hit_points);
			fflush(stderr);
		} else if (rel > 330 && rel % 30 == 0 && rel <= 450) {
			fprintf(stderr, "BURN_TEST: gc=%u (after) burn=%d hp=%d\n", (uint32_t)GlobalCounter, (int32_t)lara.burn, lara_item->hit_points);
			fflush(stderr);
		}
	}

	// Hand-authored AkyVMix02 cutscene sequencer (see trng_akyvmix.h).
	NGAkyVMix02Update();

	// AkyVMix01's earthquake has to re-assert the camera shake every frame.
	NGAkyVMix01UpdateEarthquake();
	NGAkyVMix01UpdateInvulnerableEnemy();
	NGAkyVMix01UpdateInfiniteAmmoBaddy();
	NGAkyVMix01UpdateMutantRage();
	// AkyVMix01's sun mover and pulsing object colours (log 926).
	NGAkyVMix01UpdateLights();
	// AkyVMix03's enemy health bars are placed afresh every frame.
	NGAkyVMix03UpdateEnemyBars();
	NGAkyVMix03ToolsFrame();   // its other displays, the walking mode, the clips .. (log 1309)
	NGUpdateSetCamera();

	// TEMP DEBUG (spike-door repro): T4P_DEBUG_SPIKE_DOOR_TEST=<frame> - at
	// GlobalCounter frame/f+30/f+60 simulate the first three hole switches
	// (fd flip 118 way-single on TGs 245/253/216), at f+90 the fourth (fd
	// flip 127 enabling organizer 144), then trace the exit door item so
	// TG 837 -> TG 244's activation of it is observable headlessly.
	if (const char* dbg_spike = T4P_GETENV("T4P_DEBUG_SPIKE_DOOR_TEST")) {
		static int32_t dbg_spike_frame = -1;
		if (dbg_spike_frame < 0) {
			dbg_spike_frame = atoi(dbg_spike);
		}
		int32_t rel = (int32_t)GlobalCounter - dbg_spike_frame;
		if (rel == 0 || rel == 30 || rel == 60) {
			uint16_t tg[3] = {245, 253, 216};
			fprintf(stderr, "SPIKEDOOR_TEST: gc=%u pulling hole %d (TG %u)\n", (uint32_t)GlobalCounter, rel / 30 + 1, tg[rel / 30]);
			NGExecuteFlipEffect(0, 118, (int16_t)((1 << 8) | tg[rel / 30]), SCANF_SCRIPT_TRIGGER);
			fflush(stderr);
		} else if (rel == 90) {
			fprintf(stderr, "SPIKEDOOR_TEST: gc=%u pulling hole 4 (organizer 144)\n", (uint32_t)GlobalCounter);
			NGExecuteFlipEffect(0, 127, (int16_t)144, SCANF_SCRIPT_TRIGGER);
			fflush(stderr);
		} else if (rel > 90 && rel % 30 == 0 && rel <= 300) {
			ITEM_INFO* dbg_door = T4PlusGetItemInfoForID(469);
			if (dbg_door) {
				fprintf(stderr, "SPIKEDOOR_TEST: gc=%u door469 status=%d active=%d flags=%#x\n",
				        (uint32_t)GlobalCounter, dbg_door->status, dbg_door->active, dbg_door->flags);
				fflush(stderr);
			}
		}
	}

	// Movement At The Monastery's meditation rank-up card (see trng_meditation.h).
	if (!T4P_GETENV("T4P_DEBUG_DISABLE_MEDITATION_CARD")) {
		NGProcessMeditationLevelUpdate();
	}

	NGAkyVMix02DebugDumpVariables();
	NGAkyVMix02DebugSelfTest();
	// TRNG counts its on-screen records where it draws them, so a frame that does not draw
	// them does not count them either (log 1231). Here, behind UpdateFadeClip and the
	// camera, the tests give what they will give when this frame is drawn.
	NGNoteFlybyEnd();
	NGDebugTextPassTrace();
	NGCustomBarUpdate();        // flipeffect 331's on-screen duration
	NGCountTimerDisplays();     // flipeffect 270's
	if (NGTextPassRuns())
		NGUpdateVerticalScroll();
	NGDebugForceLaraMeshSwap();
	NGDebugDumpSlotMeshes();
	NGDebugForceExtraLegend();
	NGDebugStringFontAudit();

	// TODO: animation change stuff

	//
	NGProcessAnimations();

	// Continuous flipmap alternation (FE 333/334, e.g. blinking laser rooms).
	NGProcessFlipmapAlternation();

	// Mirrors: place each MirrorEffect= clone animating at the mirror image of
	// its twin. TRNG does this at the same point in its own cycle (0x1006038d,
	// called from its per-cycle routine at 0x10060108).
	T4PUpdateMirrorAnimatings();

	// TODO: keypad stuff

	// TODO: detector stuff

	// TODO: operation switch

	NGFrameFinishExtraState();
}

bool NGIsUsingNGNewTriggers() {
	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	return global_info->trng_new_triggers && ng_level_info[gfCurrentLevel].is_using_ngle_triggers;
}

// TRNG's damage rooms and cold water rooms (the Damage= command), TRNG 1.3.0.7
// 0x10054bdc, called once for each bar on every frame (0x100600ec / 0x100600f6).
// Rewritten from the DLL in log 912; before it the port counted the bar in frames
// of its own, took 75 hit points a SECOND from Lara once the bar was empty and
// refilled a bar invisibly where the original resets it.
//
// One record per bar (0x1037b668 damage, 0x1037b688 cold water; NG_ROOM_BAR keeps
// the three fields that live): the value runs 10000 (full) .. 0, the state word
// is NG_RBS_*. The two steps are what 0x100691d5 makes of the Damage= seconds:
// 10000 / (seconds * 30), TRUNCATED and at least 1 - so a bar lasts LONGER than
// its nominal seconds (16 -> 16.7, 85 -> 111, 170 -> 333), which is what every
// author saw while tuning a room and therefore what the port gives.
//
//   Lara is "in the room" when her room has the damage flag (and, with
//   DMG_ONLY_PAD, her feet are on its floor), or - cold bar - is a cold room
//   that is also a water room.
//   In the room: DMG_POISON_LARA poisons her at once (dpoisoned 256, when she is
//   not poisoned already). Without DMG_INDIRECT_BAR there is no bar: she loses
//   step / 10 hit points a frame. With it the bar loses one step a frame; at 0
//   the bar is EMPTY and from the next frame she loses 11 HIT POINTS A FRAME -
//   three seconds from full health, "Lara will be damaged faster" in the manual
//   - or, with DMG_BURNING_DEATH, she is set on fire instead.
//   Out of the room: with DMG_SLOW_DISAPPEARING the bar stays on screen and
//   climbs one restore step a frame until it is full; WITHOUT it the bar is
//   full again the moment she leaves.
//   The bar blinks (its colour inverted every 15 frames, with a beep under
//   DMG_ALERT_BEEP) from the frame its percentage is at or below the Damage=
//   BlinkPercentage until it is restored.
//
//   The bar's NAME (record +8, log 1233) is not part of the bar: on her first
//   frame in the room it is put on screen as a print string with no end (0x100549e8;
//   state 0x80), with or without a bar, and taken down (0x10054ac1) when the bar goes.
//
// Nothing here runs while Lara burns or is invulnerable (FL_IS_BURNING): the bar is
// not drawn then, its name stays. The two sounds are Customize=CUST_SFX types 8 and 9
// (defaults 30 and 112, 0x100bb07b / 0x100bb087).
NG_ROOM_BAR ng_damage_bar = { NG_ROOM_BAR_FULL, 0, 0 };
NG_ROOM_BAR ng_cold_bar = { NG_ROOM_BAR_FULL, 0, 0 };

void NGResetDamageState() {
	ng_damage_bar = { NG_ROOM_BAR_FULL, 0, 0 };
}

void NGResetColdWaterState() {
	ng_cold_bar = { NG_ROOM_BAR_FULL, 0, 0 };
}

// 0x100691d5. Seconds are the script's word as it stands: 0 (or less) empties
// the bar in one frame, IGNORE (65535) makes the step 1.
static int32_t NGRoomBarDrainStep(const NG_DAMAGE_SETUP *setup) {
	int32_t seconds = setup->seconds_for_death;

	if (seconds <= 0) {
		return NG_ROOM_BAR_FULL;
	}

	int32_t step = NG_ROOM_BAR_FULL / (seconds * 30);
	return step < 1 ? 1 : step;
}

static int32_t NGRoomBarRestoreStep(const NG_DAMAGE_SETUP *setup) {
	int32_t seconds = setup->seconds_for_restore;

	// The original divides by zero here (0x100691eb, no test): no shipped level
	// can have a restore time of 0, and a bar that refills at once is what the
	// number says.
	if (seconds <= 0) {
		return NG_ROOM_BAR_FULL;
	}

	int32_t step = NG_ROOM_BAR_FULL / (seconds * 30);
	return step < 1 ? 1 : step;
}

// What the bar shows, 0..100 (record +0x16): value / 100, counted the other way
// round under DMG_INCREASE_BAR.
int32_t NGRoomBarPercent(const NG_ROOM_BAR *bar, const NG_DAMAGE_SETUP *setup) {
	int32_t percent = bar->value * 10 / 1000;

	if (setup->flags & DMG_INCREASE_BAR) {
		percent = 100 - percent;
	}

	return percent;
}

// Flipeffects 111 / 112, "Lara. (Health) Decrease Damage Bar of Damage room" /
// "... Cold bar of Cold room of <&>units in (E)way" - TRNG 1.3.0.7 0x1009f758 and
// 0x1009f7ab (log 910), one shape on the two bar records:
//
//     bar += NGRechargeUnits(<&>, 1000) * 10;   if (bar > 10000) bar = 10000;
//
// ONE UNIT IS A THOUSANDTH OF THE BAR whatever the Damage= seconds are, and <&>
// above 200 is a percentage of the whole bar (210 = all of it). The name says
// "decrease" because what decreases is the DAMAGE: the value that grows is what
// Lara has left.
//
// (E) is not read here. It is the trigger's ANSWER (0 = perform again on every
// frame Lara stands there, 1 = once while she stays), which the caller returns
// as it does for flipeffect 110.
static void NGRechargeBar(NG_ROOM_BAR *bar, int32_t recharge, const char *name, bool trace) {
	const int32_t before = bar->value;

	if (recharge > 0) {
		bar->value += recharge * 10;
		if (bar->value > NG_ROOM_BAR_FULL) {
			bar->value = NG_ROOM_BAR_FULL;
		}
	}

	if (trace) {
		fprintf(stderr, "%s_RECHARGE: gc=%u recharge=%d/1000 -> bar %d -> %d of %d state=0x%x\n", name,
		        (uint32_t)GlobalCounter, recharge, before, bar->value, NG_ROOM_BAR_FULL, bar->state);
		fflush(stderr);
	}
}

void NGRechargeDamageBar(int32_t recharge) {
	NGRechargeBar(&ng_damage_bar, recharge, "DAMAGE", T4P_GETENV("T4P_DEBUG_DAMAGE_BAR") != nullptr);
}

void NGRechargeColdBar(int32_t recharge) {
	NGRechargeBar(&ng_cold_bar, recharge, "COLD", T4P_GETENV("T4P_DEBUG_COLD_BAR") != nullptr);
}

static void NGRoomBarHurtLara(int32_t hit_points) {
	int32_t left = (int32_t)lara_item->hit_points - hit_points;
	// The original lets the word run below zero and keeps subtracting from a
	// dead Lara; the port stops at 0 (and NGProcessRoomBar at her death).
	lara_item->hit_points = left > 0 ? (int16_t)left : 0;
}

// 0x10054b30 (1.2.2.6 0x100427a3, 1.2.2.7 0x1004be21), log 1233: the room has killed a
// Lara who swims at the SURFACE. Her death there is animation 132; a level whose Lara
// has none (the frame size is 0) gets the death under water - she becomes a diver in
// the swimming animation, whose state then finds her without hit points. Every Lara of
// the installed games has the animation.
static void NGRoomBarSurfaceDeath() {
	if (lara_item->hit_points > 0 || lara.water_status != LW_SURFACE)
		return;
	if (((uint16_t)anims[LARA_ANIM_SURF_DEATH].interpolation >> 8) != 0)
		return;
	lara.water_status = LW_UNDERWATER;
	lara_item->anim_number = LARA_ANIM_SWIM;
	lara_item->frame_number = anims[LARA_ANIM_SWIM].frame_base;
	lara_item->current_anim_state = anims[LARA_ANIM_SWIM].current_anim_state;
}

static void NGProcessRoomBar(bool cold, NG_ROOM_BAR *bar, const NG_DAMAGE_SETUP *setup, bool in_room) {
	const uint16_t flags = setup->flags;
	// FBAR_DRAW_ALWAYS: the bar never goes, and neither does a name once it is there.
	const bool always = NGBarDrawAlways(cold ? BAR_COLD : BAR_DAMAGE);

	if (lara.burn) {
		return;
	}

	bar->state &= ~NG_RBS_BURNT;

	if (in_room) {
		if ((flags & DMG_POISON_LARA) && !lara.poisoned && !lara.dpoisoned) {
			lara.dpoisoned = 256;
		}

		if (setup->bar_name_string != 0xffff && !(bar->state & NG_RBS_NAMED)) {
			NGShowRoomBarName(cold, setup->bar_name_string, (flags & DMG_LITTLE_TEXT) != 0);
			bar->state |= NG_RBS_NAMED;
		}

		if (!(flags & DMG_INDIRECT_BAR)) {
			NGRoomBarHurtLara(NGRoomBarDrainStep(setup) / 10);

			if (!(flags & DMG_BURNING_DEATH)) {
				NGRoomBarSurfaceDeath();
			} else if (lara_item->hit_points <= 0) {
				lara_item->hit_points = 5;
				LaraBurn();
				bar->state |= NG_RBS_BURNT;
			}

			return;
		}

		if (bar->state & NG_RBS_EMPTY) {
			NGRoomBarHurtLara(11);
			NGRoomBarSurfaceDeath();
			return;
		}
	} else if (!(flags & DMG_INDIRECT_BAR)) {
		// An error of the original, corrected (log 1233): without a bar it returns here
		// (0x10054ef3) before the line that takes the name down, so the name of a room
		// Lara has left stays on screen for the rest of the level.
		if ((bar->state & NG_RBS_NAMED) && !always) {
			NGRemoveRoomBarName(cold);
			bar->state &= ~NG_RBS_NAMED;
		}
		return;
	}

	// The bar goes, and its name with it.
	auto bar_goes = [&]() {
		if (!always && (bar->state & NG_RBS_NAMED))
			NGRemoveRoomBarName(cold);
		bar->state = always ? bar->state & NG_RBS_NAMED : 0;
	};

	if (!in_room && !(bar->state & NG_RBS_RESTORING)) {
		if (bar->value >= NG_ROOM_BAR_FULL || !(flags & DMG_SLOW_DISAPPEARING)) {
			bar_goes();
			bar->value = NG_ROOM_BAR_FULL;
			bar->blink_timer = 0;
			return;
		}

		bar->state |= NG_RBS_RESTORING;
	}

	bar->state |= NG_RBS_SHOWN;

	if (in_room) {
		bar->state &= ~NG_RBS_RESTORING;
		bar->value -= NGRoomBarDrainStep(setup);

		if (bar->value <= 0) {
			bar->value = 0;

			if (flags & DMG_BURNING_DEATH) {
				bar->state |= NG_RBS_BURNT;
				LaraBurn();
				if (flags & DMG_BURNING_SCREAM) {
					SoundEffect(NGCustSfx(NG_TS_DAMAGE_ROOM_SCREAM_BURNING), 0, SFX_DEFAULT);
				}
			} else {
				bar->state |= NG_RBS_EMPTY;
			}
		}
	}

	if (bar->state & NG_RBS_RESTORING) {
		bar->state &= ~NG_RBS_EMPTY;
		bar->value += NGRoomBarRestoreStep(setup);

		if (bar->value >= NG_ROOM_BAR_FULL) {
			bar->value = NG_ROOM_BAR_FULL;
			bar_goes();
		}
	}

	// The blink tests the percentage as the bar HOLDS it, before DMG_INCREASE_BAR
	// turns it round for the screen (0x100550de .. 0x100551fc).
	if (bar->value * 10 / 1000 <= (int32_t)setup->blink_percentage && !(bar->state & (NG_RBS_BLINKING | NG_RBS_RESTORING))) {
		bar->state |= NG_RBS_BLINKING;
		bar->blink_timer = 15;
	}

	if (bar->state & NG_RBS_BLINKING) {
		if (bar->state & NG_RBS_RESTORING) {
			bar->state &= ~(NG_RBS_BLINKING | NG_RBS_BLINK_PHASE);
			bar->blink_timer = 30;
		}

		if (--bar->blink_timer <= 0) {
			bar->state ^= NG_RBS_BLINK_PHASE;
			bar->blink_timer = 15;
			if (flags & DMG_ALERT_BEEP) {
				SoundEffect(NGCustSfx(NG_TS_DAMAGE_ROOM_BEEP_ALERT), 0, SFX_ALWAYS);
			}
		}
	}
}

static void NGTraceRoomBar(const char *name, bool trace, const NG_ROOM_BAR *bar, bool in_room, int32_t *last_value, int32_t *last_hp, int32_t *last_state) {
	if (!trace) {
		return;
	}

	// One line per change of the bar, of Lara's health or of where she is.
	const int32_t state = (int32_t)bar->state | (in_room ? 0x10000 : 0) | ((int32_t)lara_item->room_number << 17);

	if (bar->value == *last_value && (int32_t)lara_item->hit_points == *last_hp && state == *last_state) {
		return;
	}

	*last_value = bar->value;
	*last_hp = (int32_t)lara_item->hit_points;
	*last_state = state;
	fprintf(stderr, "%s_BAR: gc=%u room=%d in_room=%d bar=%d/%d state=0x%x hp=%d\n", name, (uint32_t)GlobalCounter,
	        lara_item->room_number, in_room ? 1 : 0, bar->value, NG_ROOM_BAR_FULL, bar->state, (int32_t)lara_item->hit_points);
	fflush(stderr);
}

void NGProcessDamageRooms() {
	if (!lara_item || lara_item->hit_points <= 0) {
		return;
	}

	const NG_DAMAGE_SETUP *setup = &current_damage_room_setup;
	bool in_room = (room[lara_item->room_number].flags & ROOM_DAMAGE) != 0;

	// DMG_ONLY_PAD: "an electric floor" - only while her feet are on it.
	if (in_room && (setup->flags & DMG_ONLY_PAD) && lara_item->pos.y_pos != lara_item->floor) {
		in_room = false;
	}

	NGProcessRoomBar(false, &ng_damage_bar, setup, in_room);

	static int32_t last_value = -1, last_hp = -1, last_state = -1;
	NGTraceRoomBar("DAMAGE", T4P_GETENV("T4P_DEBUG_DAMAGE_BAR") != nullptr, &ng_damage_bar, in_room, &last_value, &last_hp, &last_state);
}

// TRNG Cold Water Rooms (NGLE room type "cold", on a water room): the second
// bar of the routine above, with its own Damage=DMG_COLD_WATER settings.
//
// ROOM_COLD alone is NOT enough to freeze: a winter level (e.g. Another Bloody
// Christmas) flags nearly every room ROOM_COLD purely for the cosmetic cold
// breath (T4PlusDoesRoomCauseColdBreath keys off the same bit). TRNG's test is
// the room Lara is in: cold AND water, both bits (0x10054cdb). Until log 912 the
// port asked for her water status as well.
void NGProcessColdWater() {
	if (!lara_item || lara_item->hit_points <= 0) {
		return;
	}

	const int32_t cold_water = ROOM_COLD | ROOM_UNDERWATER;
	bool in_room = (room[lara_item->room_number].flags & cold_water) == cold_water;

	NGProcessRoomBar(true, &ng_cold_bar, &current_cold_water_setup, in_room);

	static int32_t last_value = -1, last_hp = -1, last_state = -1;
	NGTraceRoomBar("COLD", T4P_GETENV("T4P_DEBUG_COLD_BAR") != nullptr, &ng_cold_bar, in_room, &last_value, &last_hp, &last_state);
}

// TRNG: a destroyed shatter static activates HEAVY triggers placed on its
// sector (used e.g. for "shoot the case, then the pickup inside becomes
// collectable" setups).
void NGShatterFireHeavyTriggers(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	if (!NGIsUsingNGNewTriggers()) {
		// TEMP DEBUG (pot-shatter repro)
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NGSHATTER: skipped - NGIsUsingNGNewTriggers() is false\n");
			fflush(stderr);
		}
		return;
	}

	int16_t trigger_room = room_number;
	FLOOR_INFO *floor = GetFloor(x, y, z, &trigger_room);
	GetHeight(floor, x, y, z);

	// TEMP DEBUG (pot-shatter repro): trace whether a heavy trigger was found on
	// this static's sector at all, and its raw first floor-data word if so.
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NGSHATTER: pos=(%d,%d,%d) trigger_room=%d floor_index=%d trigger_index=%p first_word=%#x\n",
		        x, y, z, trigger_room, floor ? floor->index : -1, (void*)trigger_index,
		        trigger_index ? (uint16_t)trigger_index[0] : 0);
		fflush(stderr);
	}

	if (trigger_index) {
		TestTriggers(trigger_index, true, 0);
	}
}

// Tomb4Plus addition, not a reimplemented TRNG mechanism: exhaustive
// investigation (Movement At The Monastery's shootable-pot puzzle) found no
// code path in this engine - nor, as far as could be determined, in the
// real TRNG scripting format itself - that connects a shattered static to
// revealing a nearby hidden item. This implements the well-established
// genre convention directly: shooting a "shatter" static (SHATTER0-9,
// identified via record_shatter_state_in_savegames, which the engine
// already sets for exactly those slots in SetupDefaultStaticsInfoForLevel)
// searches for hidden puzzle/key/pickup items and intelligent creatures
// placed at roughly the same spot and reveals them.
//
// Picks at most ONE creature and at most ONE collectible (the closest of
// each within its own radius) rather than revealing every match: the
// decoy-item layout observed in practice stacks MULTIPLE candidate
// collectibles at the same position (e.g. two different key types, both
// within ~55 units of the static), and revealing all of them handed out
// duplicate keys from a single pot - cosmetically odd, and a real risk of
// unexpected behaviour anywhere else this ever fires. Collectibles and
// creatures use separate, deliberately different radii because the
// observed placement offsets differ by an order of magnitude: key/pickup
// decoys sit within ~55 units of the static's own recorded position, while
// animal decoys sit further out (~380 units, offset lower - presumably so
// the creature's feet rest on the floor rather than at the static's own
// height).
void NGShatterRevealNearbyContent(int32_t x, int32_t y, int32_t z, int16_t static_number, int32_t level) {
	MOD_LEVEL_STATIC_INFO *static_info = &get_game_mod_level_statics_info(level)->static_info[static_number];
	if (!static_info->record_shatter_state_in_savegames) {
		return;
	}

	// Creature offsets measured in practice range up to ~516 units (mostly
	// vertical - presumably so the creature's feet rest on the floor rather
	// than at the static's own recorded height); 450 was tuned to a shorter
	// eagle-decoy sample and came in just under a crocodile decoy's real
	// offset, silently excluding it. Collectible (key/pickup) offsets are
	// much smaller, under ~55 units in every sample measured.
	const int64_t creature_radius_sq = (int64_t)600 * 600;
	const int64_t collectible_radius_sq = (int64_t)150 * 150;

	int32_t best_creature = NO_ITEM;
	int64_t best_creature_dist_sq = creature_radius_sq;
	int32_t best_collectible = NO_ITEM;
	int64_t best_collectible_dist_sq = collectible_radius_sq;
	// A static can end up shattered more than once before it's fully gone
	// (multiple pellets/shots landing before it stops being a valid target) -
	// each shatter call runs this search independently, so without this
	// guard a second call would happily reveal a second, different nearby
	// decoy (e.g. the OTHER key type) once the first one is already active,
	// looking like "this one pedestal had both keys". If a matching item is
	// already active nearby, treat that spot as already resolved instead.
	bool creature_already_revealed_nearby = false;
	bool collectible_already_revealed_nearby = false;

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO *item = &items[i];

		bool is_creature = objects[item->object_number].intelligent != 0;
		bool is_collectible = !is_creature && item->object_number >= PUZZLE_ITEM1 && item->object_number <= PICKUP_ITEM4_COMBO2;
		if (!is_creature && !is_collectible) {
			continue;
		}

		int64_t dx = item->pos.x_pos - x;
		int64_t dy = item->pos.y_pos - y;
		int64_t dz = item->pos.z_pos - z;
		int64_t dist_sq = dx * dx + dy * dy + dz * dz;

		if (is_creature) {
			if (item->active) {
				if (dist_sq <= creature_radius_sq) {
					creature_already_revealed_nearby = true;
				}
				continue;
			}
			if (item->status != ITEM_INVISIBLE) {
				continue;
			}
			if (dist_sq < best_creature_dist_sq) {
				best_creature_dist_sq = dist_sq;
				best_creature = i;
			}
		} else {
			if (item->active) {
				if (dist_sq <= collectible_radius_sq) {
					collectible_already_revealed_nearby = true;
				}
				continue;
			}
			if (item->status != ITEM_INVISIBLE) {
				continue;
			}
			if (dist_sq < best_collectible_dist_sq) {
				best_collectible_dist_sq = dist_sq;
				best_collectible = i;
			}
		}
	}

	if (creature_already_revealed_nearby) {
		best_creature = NO_ITEM;
	}
	if (collectible_already_revealed_nearby) {
		best_collectible = NO_ITEM;
	}

	int32_t chosen[2] = { best_creature, best_collectible };
	for (int32_t n = 0; n < 2; n++) {
		if (chosen[n] == NO_ITEM) {
			continue;
		}

		int16_t item_number = (int16_t)chosen[n];
		ITEM_INFO *item = &items[item_number];
		item->touch_bits = 0;

		if (objects[item->object_number].intelligent) {
			if (EnableBaddieAI(item_number, 0)) {
				item->status = ITEM_ACTIVE;
			} else {
				item->status = ITEM_INVISIBLE;
			}
		} else {
			item->status = ITEM_ACTIVE;
		}
		AddActiveItem(item_number);

		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NGSHATTER_REVEAL: item=%d object_number=%d status=%d\n", item_number, item->object_number, item->status);
			fflush(stderr);
		}
	}
}

// A ridden bike or jeep in water (log 788; corrects the suppression of log
// 37-40's era, which credited TRNG with removing the reaction).
//
// Stock tomb4 blows the vehicle up, and Lara with it, the moment the
// vehicle's room is a water room: AnimateBike 0x465B04 / the jeep's 0x4687B1,
// `test byte [room.flags], 1; je <skip>`. The TRNG-patched exe KEEPS that and
// widens the test to `5` - water or swamp (Tomb4PatchedCode.txt, both sites).
//
// What skips it in shallow water is FLEP's "Motorbike and Jeep explosion in
// water" (ABC, Movement At The Monastery, TRBiohazard): the instruction after
// the room test jumps to a stub (bike 0x818B30, jeep 0x818B60) that calls
// GetWaterDepth(item x, y, z, item room) and leaves without the explosion
// while `depth <= parameter` - a SIGNED compare, so a NO_HEIGHT answer also
// leaves. The parameters are the stub's own immediates, one per vehicle (256
// by default; Movement At The Monastery sets 1024 for its winged horse, a
// JEEP standing in a 256-unit pool).
//
// Until log 788 this port skipped the explosion at ANY depth in every level
// with NGLE triggers: a rider could drive into a lake and sit on its floor
// (the quad bike in TRBiohazard's lake).
// The save writer's "is this body gone" test, tomb4.exe 0x459ABF..0x459AE7 as
// TRNG patched it (log 791/792). Stock: any running `after_death`, or
// IFL_CLEARBODY. TRNG:
//  * patch 0x11A (0x459ACA): a counting item is dropped only once fully faded
//    (`after_death > 7Fh`), the senet pieces never;
//  * patch 0xBE (0x459ADC, DLL 1.3.0.7 0x100d71d4): an item WITH the flag is
//    still saved whole when the level has CUST_KEEP_DEAD_ENEMIES (customize
//    struct +0x530), its slot after the AssignSlot substitution (0x100d386d) is
//    SKELETON..AHMET_MIP, it has meshes left (low byte of mesh_bits - a body
//    blown apart has none), and the slot is not an exploding kind (0x100bf7ca:
//    the slot's `undead` bit, or its Enemy= record has NEF_EXPLODE,
//    NEF_EXPLODE_AFTER or NEF_ONLY_EXPLODE).
//    The patch also compares the word at item +5Eh with C000h; that is lighting
//    data (hit points are at +22h) and never matches, so it is left out.
// The `intelligent` condition on the count is the port's own (savegame.cpp): the
// port keeps TRNG fade overrides in `after_death` of items that are no corpses.
static const char *NGSaveClearedBodyReason(ITEM_INFO *item) {
	OBJECT_INFO *obj = &objects[item->object_number];
	bool senet = item->object_number >= GAME_PIECE1 && item->object_number <= ENEMY_PIECE;

	if (!ng_script_is_trng)
		return ((item->flags & IFL_CLEARBODY) || (item->after_death && obj->intelligent && !senet)) ? "stock rule" : nullptr;

	if (obj->intelligent && !senet && (uint16_t)item->after_death > 0x7F)
		return "fully faded";
	if (!(item->flags & IFL_CLEARBODY))
		return nullptr;
	if (get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies)
		return "level does not keep its dead";

	int32_t slot = item->object_number;
	if (slot >= 0 && slot < NUMBER_OBJECTS) {
		int32_t type = get_game_mod_level_objects_info(gfCurrentLevel)->slot_override[slot];
		if (type >= 0 && type < NUMBER_OBJECTS)
			slot = type;
	}
	if (slot < SKELETON || slot > AHMET_MIP)
		return "slot is no stock creature";
	if (!(item->mesh_bits & 0xFF))
		return "no meshes left";
	// The port's own correction of an error of the original (log 792). The
	// bodies patch 0xBE means are the ones CreatureDie(item, 0) left lying:
	// off the active list, still in their room. An item KillItem took out of
	// its room is gone from the world, and a whole record would put it back
	// on the next load - which is what the original does to an enemy blown up
	// by a grenade after save, load, save, load: the cleared record restores
	// it with all its meshes, so the second save keeps it and the second load
	// stands it at its starting place. The same applies to every body an
	// older save of this port holds as "cleared".
	{
		bool in_room = false;
		if (item->room_number >= 0 && item->room_number < number_rooms) {
			int32_t guard = 0;
			for (int16_t n = room[item->room_number].item_number; n != NO_ITEM && guard < ITEM_COUNT; n = items[n].next_item, guard++) {
				if (&items[n] == item) {
					in_room = true;
					break;
				}
			}
		}
		if (!in_room)
			return "removed from its room";
	}
	if (objects[slot].undead)
		return "slot is undead";
	if (get_game_mod_level_objects_info(gfCurrentLevel)->object_customization[slot].nef_flags &
	        (NEF_EXPLODE | NEF_EXPLODE_AFTER | NEF_ONLY_EXPLODE))
		return "Enemy= makes the slot explode";
	return nullptr;
}

// T4P_DEBUG_SAVE_BODIES=1: one line per item that carries IFL_CLEARBODY or a
// running after_death when a save is written - kept whole, or dropped and why.
bool NGSaveWritesClearedBody(ITEM_INFO *item) {
	const char *reason = NGSaveClearedBodyReason(item);
	if (((item->flags & IFL_CLEARBODY) || item->after_death) && T4P_GETENV("T4P_DEBUG_SAVE_BODIES")) {
		fprintf(stderr, "SAVEBODY: item=%d slot=%d flags=%#x after_death=%d mesh_bits=%#x status=%d -> %s%s\n",
		        (int32_t)(item - items), (int32_t)item->object_number, (uint32_t)(uint16_t)item->flags,
		        (int32_t)item->after_death, (uint32_t)item->mesh_bits, (int32_t)item->status,
		        reason ? "dropped: " : "saved whole", reason ? reason : "");
		fflush(stderr);
	}
	return reason != nullptr;
}

// TRNG's patch 0x94 (exe 0x451D76 in PlayLevel, DLL 0x100cc821 - present in
// every installed DLL build): once the level is loaded, a room that is swamp
// (flag 4) loses its water flag (1). A room an author ticked as both is a
// swamp and nothing else - Coyote Creek 2 has six, TR Requiem three (log 835).
//
// A save keeps each room's flags (chunk 0x801C). One this port wrote before
// log 835 gives such a room its water flag back, which a save of the original
// cannot hold unless a trigger set it after the load - so the reader calls
// NGSwampRoomKeepsNoWaterFlag for the rooms this routine cleaned, and the
// next save is written the way the original writes it.
static std::vector<bool> ng_swamp_room_cleaned;

#if T4P_LEGACY_SAVES
// `room_index` is the room AS BUILT (the level's own number, before any flip).
bool NGSwampRoomKeepsNoWaterFlag(int32_t room_index) {
	return room_index >= 0 && room_index < (int32_t)ng_swamp_room_cleaned.size() && ng_swamp_room_cleaned[room_index];
}
#endif

void NGSwampRoomsAreNotWater() {
	ng_swamp_room_cleaned.assign(number_rooms > 0 ? number_rooms : 0, false);

	if (!ng_script_is_trng)
		return;

	for (int32_t i = 0; i < number_rooms; i++) {
		if ((room[i].flags & ROOM_SWAMP) && (room[i].flags & ROOM_UNDERWATER)) {
			room[i].flags &= ~ROOM_UNDERWATER;
			ng_swamp_room_cleaned[i] = true;

			if (T4P_GETENV("T4P_DEBUG_SWAMP")) {
				fprintf(stderr, "[SWAMP] room %d: water flag removed (flags now 0x%x)\n", i, (uint32_t)room[i].flags);
				fflush(stderr);
			}
		}
	}
}

// TRNG's "feet in quicksand" (DLL 0x100cc782, kept in a global once a frame):
// the room at Lara's x / z and the height of her mesh 3 is swamp.
bool NGLaraFeetInQuicksand() {
	if (!lara_item)
		return false;

	PHD_VECTOR foot = { 0, 0, 0 };
	int16_t room_number = lara_item->room_number;

	GetJointAbsPosition(lara_item, &foot, 3);
	GetFloor(lara_item->pos.x_pos, foot.y, lara_item->pos.z_pos, &room_number);
	return (room[room_number].flags & ROOM_SWAMP) != 0;
}

bool NGVehicleExplodesInWater(ITEM_INFO *item, bool is_jeep) {
	ROOM_INFO *r = &room[item->room_number];
	bool wet = (r->flags & ROOM_UNDERWATER) != 0;

	if (!wet && ng_script_is_trng && T4PlusIsRoomSwamp(r))
		wet = true;
	if (!wet)
		return false;

	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	if (flep->vehicle_water_depth) {
		const int32_t limit = is_jeep ? flep->jeep_water_depth : flep->bike_water_depth;
		const int32_t depth = GetWaterDepth(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		if (depth <= limit)
			return false;
	}
	return true;
}

bool NGIsUsingNGAnimCommands() {
	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	return global_info->trng_anim_commands_enabled && ng_level_info[gfCurrentLevel].is_using_ngle_triggers;
}

bool NGIsUsingNGTimerfields() {
	MOD_GLOBAL_INFO* global_info = get_game_mod_global_info();

	return global_info->trng_timerfields_enabled && ng_level_info[gfCurrentLevel].is_using_ngle_triggers;
}

int32_t NGFindIndexForLaraStartPosWithMatchingOCB(uint32_t ocb) {
	for (int32_t i = 0; i < nAIObjects; i++) {
		if (AIObjects[i].object_number == LARA_START_POS && ocb == AIObjects[i].trigger_flags) {
			return i;
		}
	}

	return -1;
}

bool NGLaraHasInfiniteAir() {
	return ng_lara_infinite_air;
}

bool NGTestSelectedInventoryObjectAndManagementReplaced(int32_t inventory_object_id) {
	return NGProcessGlobalTriggers(inventory_object_id);
}

void NGSetUsedSmallMedipack() {
	ng_used_small_medipack = true;
	NGAkyVMix01NoteMedipack(false);   // its statistics (log 1305)
}

void NGSetUsedLargeMedipack() {
	ng_used_large_medipack = true;
	NGAkyVMix01NoteMedipack(true);
}

void NGInit() {
}

void NGCleanup() {
	NGScriptCleanup();
}

bool ng_log_silent = false;

void NGLog(NGLogType type, const char* s, ...) {
	if (ng_log_silent)
		return;
#ifndef DEBUG
	if (type == NG_LOG_TYPE_POSSIBLE_INACCURACY)
		return;
#endif

	// A NOTE is printed at verbosity 3 and the default is 2: do not format
	// what Log() is about to drop.
	if (type == NG_LOG_TYPE_NOTE && 3 > T4PLogLevelThreshold())
		return;

	va_list list;
	char buf[8192];

	va_start(list, s);
	vsnprintf(buf, sizeof(buf), s, list);
	va_end(list);

	switch (type) {
		case NG_LOG_TYPE_PRINT: {
			Log(0, "NGLogPrint: %s", buf);
			break;
		}
		case NG_LOG_TYPE_UNIMPLEMENTED_FEATURE: {
			Log(0, "NGLogUnimplementedFeature: %s", buf);
			break;
		}
		case NG_LOG_TYPE_POSSIBLE_INACCURACY: {
			Log(0, "NGLogPossibleInaccuracy: %s", buf);
			break;
		}
		case NG_LOG_TYPE_ERROR: {
			Log(0, "NGLogError: %s", buf);
			break;
		}
		case NG_LOG_TYPE_NOTE: {
			Log(3, "NGLogNote: %s", buf);
			break;
		}
	}
}

int32_t stored_condition_count = 0;
bool stored_is_inside_dummy_trigger = false;
int16_t *stored_last_floor_address = nullptr;
int16_t *stored_base_floor_trigger_now = nullptr;
bool stored_is_heavy_testing = false;
int16_t stored_last_item_index = -1;
int16_t stored_item_index_enabled_trigger = -1;
int16_t stored_item_index_current = -1;
// TRNG's ItemIndexAnimCommand (1.3.0.7 0x1036c198): the moveable whose animation
// command ran last - written only by EseguiNgAnimCommand (0x10081cdf), read by
// flipeffect 102 and TGROUP_USE_OWNER_ANIM_ITEM_INDEX (log 1190).
int16_t stored_item_index_anim_command = -1;
int16_t stored_item_index_conditional = -1;
int16_t stored_item_index_used_by_lara = -1;
int16_t ng_item_index_tgroup = -1;
int16_t ng_last_static_found = -1;
int32_t stored_last_trigger_timer = 0;
bool stored_test_conditions_found = false;
uint32_t stored_save_trigger_buttons = 0;
bool stored_test_dummy_failed = false;


void NGStoreLastFloorAddress(int16_t *p_floor_last_address) {
	stored_last_floor_address = p_floor_last_address;
}

int16_t *NGGetLastFloorAddress() {
	return stored_last_floor_address;
}

void NGStoreFloorTriggerNow(int16_t *p_trigger_now) {
	stored_base_floor_trigger_now = p_trigger_now;
}

int16_t* NGGetFloorTriggerNow() {
	return stored_base_floor_trigger_now;
}

void NGStoreIsHeavyTesting(bool p_is_heavy_testing) {
	stored_is_heavy_testing = p_is_heavy_testing;
}

bool NGGetIsHeavyTesting() {
	return stored_is_heavy_testing;
}

void NGStoreLastItemMovedIndex(int16_t item_num) {
	stored_last_item_index = item_num;
}

int16_t NGGetLastMovedItemIndex() {
	return stored_last_item_index;
}

void NGStoreItemIndexEnabledTrigger(int16_t item_num) {
	stored_item_index_enabled_trigger = item_num;
}

int16_t NGGetItemIndexEnabledTrigger() {
	return stored_item_index_enabled_trigger;
}

void NGStoreItemIndexCurrent(int16_t item_num) {
	stored_item_index_current = item_num;
}

int16_t NGGetItemIndexCurrent() {
	return stored_item_index_current;
}

void NGStoreItemIndexAnimCommand(int16_t item_num) {
	stored_item_index_anim_command = item_num;
}

int16_t NGGetItemIndexAnimCommand() {
	return stored_item_index_anim_command;
}

void NGStoreItemIndexUsedByLara(int16_t item_num) {
	// T4P_DEBUG_TG_ITEM=1: each change of the item Lara uses (log 1206).
	if (item_num != stored_item_index_used_by_lara && T4P_GETENV("T4P_DEBUG_TG_ITEM")) {
		fprintf(stderr, "USEDBYLARA: gc=%u %d -> %d (slot %d)\n", (uint32_t)GlobalCounter, (int32_t)stored_item_index_used_by_lara,
		        (int32_t)item_num, item_num >= 0 && item_num < ITEM_COUNT ? (int32_t)items[item_num].object_number : -1);
		fflush(stderr);
	}
	stored_item_index_used_by_lara = item_num;
}

int16_t NGGetItemIndexUsedByLara() {
	return stored_item_index_used_by_lara;
}

// TRNG's TrovaItemUsedByLara (1.3.0.7 0x1005f438), called once a pass from the end-of-pass
// routine (0x1005fe56, after the roll boats): the vehicle Lara drives, else the keypad on show;
// otherwise the value stays what the switch, rope, pole, pushable, parallel-bar or rolling-ball
// hook last wrote (log 1206).
void NGFindItemUsedByLara() {
	if (lara.vehicle != NO_ITEM) {
		NGStoreItemIndexUsedByLara(lara.vehicle);
		return;
	}
	if (NGIsKeypadActive())
		NGStoreItemIndexUsedByLara(NGKeypadItemNumber());
}

void NGStoreItemIndexConditional(int16_t index) {
	stored_item_index_conditional = index;
}

int16_t NGGetItemIndexConditional() {
	return stored_item_index_conditional;
}

void NGStoreInsideConditionCount(int32_t count) {
	stored_condition_count = count;
}

int32_t NGGetInsideConditionCount() {
	return stored_condition_count;
}

void NGStoreIsInsideDummyTrigger(bool is_inside_dummy) {
	stored_is_inside_dummy_trigger = is_inside_dummy;
}

bool NGGetIsInsideDummyTrigger() {
	return stored_is_inside_dummy_trigger;
}

void NGStoreLastTriggerTimer(int32_t timer) {
	stored_last_trigger_timer = timer;
}

int32_t NGGetLastTriggerTimer() {
	return stored_last_trigger_timer;
}

void NGStoreTestConditionsFound(bool found) {
	stored_test_conditions_found = found;
}

bool NGGetTestConditionsFound() {
	return stored_test_conditions_found;
}

void NGStoreSaveTriggerButtons(uint32_t trigger_buttons) {
	stored_save_trigger_buttons = trigger_buttons;
}

uint32_t NGGetSaveTriggerButtons() {
	return stored_save_trigger_buttons;
}

void NGStoreTestDummyFailed(bool failed) {
	stored_test_dummy_failed = failed;
}

bool NGGetTestDummyFailed() {
	return stored_test_dummy_failed;
}

// The time a floor trigger gives the ACTIONS on it (26, 41, 43, 44 and flipeffects
// 145 / 146 read it; log 1239). TRNG 1.3.0.7 (CalcolaTimerTrigger, 0x100c4420) has one
// cell for the whole engine (0x1037169f): the trigger's TIMERFIELD, else the timer byte
// of its button word, written by every trigger tested and read when the frame's actions
// are performed. Two errors of it are corrected here (the port's rulings):
//  - the byte is often not a time at all. When a flipeffect or an action stands first on
//    the trigger, NGLE leaves that entry's own low byte in it - the action's number, the
//    flipeffect's <&>: of the installed levels' 13,338 such triggers 9,000 hold 0 and
//    4,338 exactly that, none anything else. TRNG reads an "activate for good" (action 43,
//    (E) 0) as 43 seconds. Here such a byte is no time.
//  - one cell: two triggers that fire in one frame both got the last one's time. Here
//    each scanned trigger keeps its own, and the cell the actions read
//    (NGGetLastTriggerTimer) holds it only while that trigger is performed.
// The classic entries of the trigger (objects, cameras) go on using the byte as it is,
// as the exe does.
static int32_t stored_floor_trigger_timer = 0;

int32_t NGGetFloorTriggerTimer() {
	return stored_floor_trigger_timer;
}

void NGClearFloorTriggerTimer() {
	stored_floor_trigger_timer = 0;
}

int32_t NGCalculateTriggerTimer(int16_t* data, int32_t timer) {
	int16_t trigger;
	stored_floor_trigger_timer = timer;
	// Only when the entry is the trigger's very first word: in front of a lever's, keyhole's
	// or pickup's actions stands that item, and the byte is its time.
	if (NGIsUsingNGNewTriggers() && data == NGGetFloorTriggerNow() + 2) {
		const int32_t first = (data[0] & 0x3FFF) >> 10;
		if ((first == TO_ACTION || first == TO_FLIPEFFECT) && (data[1] & 0xff) == (timer & 0xff))
			stored_floor_trigger_timer = 0;
	}
	do {
		trigger = *data++;
		int16_t value = trigger & 0x3FF;

		switch ((trigger & 0x3FFF) >> 10) {
			case TO_ACTION:
				if (NGIsUsingNGNewTriggers()) {
					trigger = *data++;
				}
				break;
			case TO_FLIPEFFECT:
				if (NGIsUsingNGNewTriggers()) {
					trigger = *data++;
				}
				break;
			case TO_CAMERA:
				trigger = *data++;
				break;
			case TO_TIMERFIELD:
				timer = (value & 0x3ff);

				if (timer & 0x200) {
					timer |= 0xFFFFFC00;
				}

				stored_floor_trigger_timer = timer;
				return timer;

				break;
			default:
				break;
		}
	} while (!(trigger & 0x8000));

	return timer;
}

bool NGUsingLegacyNGTriggerBehaviour() {
	return get_game_mod_global_info()->trng_legacy_ng_trigger_behaviour;
}

int32_t moved_item_indicies_count = 0;
int16_t moved_item_indicies[NG_MAX_SAVED_COORDINATES];

void NGAddItemMoved(int32_t item_id) {
	for (int32_t i = 0; i < moved_item_indicies_count; i++) {
		if (moved_item_indicies[i] == item_id) {
			return;
		}
	}

	moved_item_indicies[moved_item_indicies_count] = item_id;
	if (moved_item_indicies_count < NG_MAX_SAVED_COORDINATES - 1) {
		moved_item_indicies_count++;
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "Moved item indicies overflow");
	}
}

// TRNG's room resolver (DLL 0x1005c40c; its four callers are flipeffects 115 and
// 116 and the writer and reader of savegame chunk 0x801C). A room NUMBER in a
// trigger names the room as the author built it, and after FlipMap() swapped a
// pair that room's data sits in the OTHER slot - so:
//   * a flip ALTERNATE is refused (-1): the table below is indexed by the
//     alternate and holds its base room, and any entry at all means "skip";
//   * a base room whose flipmap is on answers with its `flipped_room`, the slot
//     its own data was swapped into;
//   * everything else answers with itself.
// Until log 711 the table was filled the other way round (indexed by the BASE
// room), which refused every room that HAS an alternate - three installed games
// set a room type on such a room and got "Room number overflow!" - and accepted
// the alternates TRNG ignores.
int32_t NGFindIndexForRoom(int32_t room_index) {
	if (room_index < 0 || room_index >= NG_MAX_FLIP_ROOMS || room_index >= number_rooms) {
		return -1;
	}

	if (ng_flip_rooms[room_index] != -1) {
		return -1;
	}

	ROOM_INFO* current_room = &room[room_index];

	if (current_room->flipped_room == -1) {
		return room_index;
	}

	// `[StrGlobAddress + 0x104]` = Remap.pVetEnabledFlipMaps, i.e. flip_stats[]
	// ("is this map flipped now") - NOT flipmap[], the code-bit accumulator, which
	// is non-zero for a map that has only some of its five bits.
	uint8_t flipmap_index = current_room->FlipNumber;

	if (flipmap_index < MAX_FLIPMAPS && flip_stats[flipmap_index]) {
		return current_room->flipped_room;
	}

	return room_index;
}

// True when `room_index` is the alternate half of a flip pair as the level was
// built (whichever slot its data is in right now).
bool NGIsFlipAlternateRoom(int32_t room_index) {
	return room_index >= 0 && room_index < NG_MAX_FLIP_ROOMS && ng_flip_rooms[room_index] != -1;
}

// DLL 0x100b12ce, run at level load: `table[room[i].flipped_room] = i`.
void NGInitializeFlipMaps() {
	ng_total_flip_rooms = number_rooms;

	for (int32_t i = 0; i < NG_MAX_FLIP_ROOMS; i++) {
		ng_flip_rooms[i] = -1;
	}

	for (int32_t i = 0; i < ng_total_flip_rooms && i < NG_MAX_FLIP_ROOMS; i++) {
		int32_t alternate = room[i].flipped_room;
		if (alternate >= 0 && alternate < NG_MAX_FLIP_ROOMS) {
			ng_flip_rooms[alternate] = (int16_t)i;
		}
	}
}

// T4P_DEBUG_LARA_ANIM_WATCH=1 (log 649): name the writer when Lara's animation leaves the
// bike set while she is mounted. Called from every path that can set lara_item->anim_number.
void NGLaraAnimWatchReport(const char *where) {
	static int cached = -1;
	if (cached < 0) cached = T4P_GETENV("T4P_DEBUG_LARA_ANIM_WATCH") ? 1 : 0;
	if (!cached) return;
	fprintf(stderr, "LARA_ANIM_WATCH: %s -> lara anim=%d state=%d goal=%d vehicle=%d gc=%u\n", where,
	        (int32_t)lara_item->anim_number, (int32_t)lara_item->current_anim_state, (int32_t)lara_item->goal_anim_state,
	        (int32_t)lara.vehicle, (uint32_t)GlobalCounter);
#if defined(__APPLE__) || defined(__linux__)
	void* frames[24]; int n = backtrace(frames, 24); char** syms = backtrace_symbols(frames, n);
	if (syms) { for (int i = 1; i < n && i < 10; i++) fprintf(stderr, "   bt[%d] %s\n", i, syms[i]); free(syms); }
#endif
	fflush(stderr);
}

// Checkpoint form of the watch: report only when Lara's animation now lies OUTSIDE the mounted
// vehicle's Lara set (the bike's 29-animation range) - a plain in-set change is normal riding.
void NGLaraAnimWatchCheckpoint(const char *where) {
	static int cached = -1;
	if (cached < 0) cached = T4P_GETENV("T4P_DEBUG_LARA_ANIM_WATCH") ? 1 : 0;
	if (!cached || lara.vehicle == NO_ITEM) return;
	int32_t base = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
	if (lara_item->anim_number >= base && lara_item->anim_number <= base + 28) return;
	NGLaraAnimWatchReport(where);
}

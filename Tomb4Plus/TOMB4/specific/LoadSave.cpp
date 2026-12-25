#include "../tomb4/pch.h"
#include "../game/trng/trng_demo.h"
#include "../game/trng/trng_drones.h"
#include "../game/trng/trng_akyvmix02_tools.h"
#include "../game/trng/trng_plugin_bass.h"   // Plugin_BASS (log 1121)
#include "LoadSave.h"
#include "../game/trng/trng_kitten.h"
#include "../game/trng/trng_arithmetic.h"   // NGPlayerMovedVolume (log 1307)
#include "../game/trng/trng_flep_patches.h"
#include "../game/text.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/sound.h"
#include "audio.h"
#include "dxsound.h"
#include "input.h"
#include "function_table.h"
#include "drawroom.h"
#include "polyinsert.h"
#include "winmain.h"
#include "output.h"
#include "../game/gameflow.h"
#include "../game/savegame.h"
#include "gamemain.h"
#include "specificfx.h"
#include "time.h"
#include "dxshell.h"
#include "function_stubs.h"
#include "texture.h"
#include "../game/newinv.h"
#include "../game/camera.h"
#include "3dmath.h"
#include "../game/control.h"
#include "../game/lara.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/troyestuff.h"
#include "drawbars.h"
#include "bgfx.h"
#include "trng_background.h"

#include "../specific/input.h"
#include "../tomb4/mod_config.h"
#include "file.h"
#include "platform.h"
#include "trng_background.h"
#include "../game/trng/trng_savegame_panel.h"
#include "../game/trng/trng_savegame.h"
#include "../game/trng/trng_savegame_shot.h"
#include "../game/trng/trng_default_font.h"
#include <sys/stat.h>

int32_t sfx_frequencies[3] = { 11025, 22050, 44100 };
int32_t SoundQuality = 1;
int32_t MusicVolume = 40;
int32_t SFXVolume = 80;
int32_t ControlMethod;
bool MonoScreenOn;

static MONOSCREEN_STRUCT MonoScreen;
LEGACY_SAVEFILE_INFO SaveGames[MAX_SAVEGAMES] = {};

// DoOptions' page (0 = sound, else the controls; 200 = the port's extras page),
// its selection and the waiting-for-a-key flag. File statics since log 895, so
// that ClassicInventory's OPTIONS / CONTROLS action can do what the plugin does
// to the exe's own (render.cpp draw_options): TestOpzioneComandi 0x5B7368 is
// `menu != 0`, 0x5B736C the waiting flag, IndiceOptionNow 0x5B7360 ControlMethod.
static int32_t options_menu;
static uint32_t options_sel = 1;
static bool options_waiting_for_key = 0;

bool DoOptionsShowsKeys() {
	return options_menu != 0;
}

void DoOptionsInventoryBegin(bool controls_only) {
	// The first frame: FlagAltriTasti = 0, IndiceOptionNow = 0,
	// TestInventarioAttivo = 1, and for CONTROLS TestOpzioneComandi = 1.
	dbinput = 0;
	ControlMethod = 0;
	if (controls_only) {
		options_menu = 1;
	}
}

bool DoOptionsInventoryDone(bool controls_only) {
	// The inventory key, unless a page below the first is up - for CONTROLS,
	// unless a key is being bound.
	if ((dbinput & IN_OPTION) && (!options_menu || (controls_only && !options_waiting_for_key))) {
		ControlMethod = 0;
		options_waiting_for_key = 0;
		options_menu = 0;
		dbinput = 0;
		return true;
	}
	return false;
}

void DoOptions() {
	char** keyboard_buttons;
	char* txt;
	int32_t &menu = options_menu;
	uint32_t &sel = options_sel;	//selection
	static uint32_t sel2;		//selection for when mapping keys
	static int32_t mSliderCol = 0xFF3F3F3F;
	static int32_t sSliderCol = 0xFF3F3F3F;
	static int32_t sfx_bak;
	static int32_t sfx_quality_bak;
	static int32_t sfx_breath_db = -1;
	uint32_t nMask;
	int32_t f, y, i, lp;
	static int8_t sfx_backup_flag;	//have we backed sfx stuff up?
	bool &waiting_for_key = options_waiting_for_key;

	if (!(sfx_backup_flag & 1)) {
		sfx_backup_flag |= 1;
		sfx_bak = SFXVolume;
	}

	if (!(sfx_backup_flag & 2)) {
		sfx_backup_flag |= 2;
		sfx_quality_bak = SoundQuality;
	}

	f = font_height - 4;

	if (menu) { //controls menu
		if (menu == 200) {
			TroyeMenu(f, menu, sel);
			return;
		}

		if (Gameflow->Language == GERMAN)
			keyboard_buttons = (char**)GermanKeyboard;
		else
			keyboard_buttons = (char**)KeyboardButtons;

		nMask = 17;
		small_font = 1;
		NGTextSite site(NG_TEXT_SITE_OPTION_KEYS);
		PrintString(phd_centerx >> 2, f, sel & 1 ? 1 : 2, GetFixedStringForTextID(TXT_Control_Method), 0);

		y = 1;
		i = 1;

		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, "\x18", 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, "\x1A", 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, "\x19", 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, "\x1B", 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Duck), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Dash), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Walk), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Jump), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Action), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Draw_Weapon), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Use_Flare), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Look), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Roll), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Inventory), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Step_Left), 0);
		PrintString(phd_centerx >> 2, f + y++ * font_height, sel & (1 << i++) ? 1 : 2, GetFixedStringForTextID(TXT_Step_Right), 0);

		if (!ControlMethod)
			PrintString(phd_centerx + (phd_centerx >> 2), f, sel2 & 1 ? 1 : 6, GetFixedStringForTextID(TXT_Keyboard), 0);
		else if (ControlMethod == 1)
			PrintString(phd_centerx + (phd_centerx >> 2), f, sel2 & 1 ? 1 : 6, GetFixedStringForTextID(TXT_Joystick), 0);
		else if (ControlMethod == 2)
			PrintString(phd_centerx + (phd_centerx >> 2), f, sel2 & 1 ? 1 : 6, GetFixedStringForTextID(TXT_Reset), 0);

		y = 1;
		i = 1;

		for (lp = 0; lp < 16; lp++) {
			int32_t dik = keyboard_layout[1][lp];

			txt = (waiting_for_key && sel2 & (1 << i)) ? GetFixedStringForTextID(TXT_Waiting) : keyboard_buttons[dik];
			if (txt)
				PrintString(phd_centerx + (phd_centerx >> 2), f + y++ * font_height, sel2 & (1 << i++) ? 1 : 6, txt, 0);
			else
				PrintString(phd_centerx + (phd_centerx >> 2), f + y++ * font_height, sel2 & (1 << i++) ? 1 : 6, "???", 0);
		}

		small_font = 0;

		if (ControlMethod < 2 && !waiting_for_key) {
			if (dbinput & IN_FORWARD) {
				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
				sel >>= 1;
			}

			if (dbinput & IN_BACK) {
				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
				sel <<= 1;
			}
		}

		if (waiting_for_key) {
			i = 0;

			if (keymap[SDL_SCANCODE_ESCAPE]) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				sel2 = 0;
				dbinput = 0;
				waiting_for_key = 0;
				return;
			}

			for (lp = 0; lp < keymap_count; lp++) {
				int16_t tomb4_scancode = (int16_t)convert_sdl_scancode_to_tomb_keycode(lp);
				if (keymap[lp] && keyboard_buttons[tomb4_scancode]) {
					if (tomb4_scancode != T4P_KEY_RETURN && tomb4_scancode != T4P_KEY_LEFT && tomb4_scancode != T4P_KEY_RIGHT && tomb4_scancode != T4P_KEY_UP && tomb4_scancode != T4P_KEY_DOWN) {
						waiting_for_key = 0;

						sel2 >>= 2;

						while (sel2) {
							i++;
							sel2 >>= 1;
						}

						sel2 = 0;

						keyboard_layout[1][i] = tomb4_scancode;
					}
				}
			}
			if (ControlMethod == 1) {
			}

			CheckKeyConflicts();
			dbinput = 0;
		}

		if (dbinput & IN_SELECT && sel > 1 && ControlMethod < 2) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			sel2 = sel;
			waiting_for_key = 1;
		}

		if (dbinput & IN_SELECT && ControlMethod == 2) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			ControlMethod = 0;
			// The default layout into the custom one: ONE row. The stock 72
			// bytes were two rows of the exe's 18 keys and wrote past the end of
			// this 2 x 19 table into the globals behind it (log 1011).
			memcpy(keyboard_layout[1], keyboard_layout[0], sizeof(keyboard_layout[0]));
		}

		if (sel & 1) {
			if (dbinput & IN_LEFT) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				ControlMethod--;
			}

			if (dbinput & IN_RIGHT) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				ControlMethod++;
			}

			if (ControlMethod > 2)
				ControlMethod = 2;

			if (ControlMethod < 0)
				ControlMethod = 0;

			if (ControlMethod == 1) {
#if 0
				joy.dwSize = sizeof(JOYINFOEX);

				if (joyGetPosEx(0, &joy) == JOYERR_UNPLUGGED) {
					if (dbinput & IN_LEFT)
						ControlMethod = 0;

					if (dbinput & IN_RIGHT)
						ControlMethod = 2;
				}
#endif
			}
		}

		if (!sel)
			sel = 1;

		if (sel > uint32_t(1 << (nMask - 1)))
			sel = 1 << (nMask - 1);

		if (dbinput & IN_DESELECT) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);

			if (ControlMethod < 2)
				menu = 0;

			dbinput = 0;
			sel = 1;
		}
	} else { //'main' menu
		nMask = 6;
		f = 3 * font_height;
		PrintString(phd_centerx, f, 6, GetFixedStringForTextID(TXT_Options), FF_CENTER);
		NGTextSite site(NG_TEXT_SITE_OPTION_SETTINGS);   // from the second text on (the range 0x47A244)
		PrintString(phd_centerx, f + font_height + (font_height >> 1), sel & 1 ? 1 : 2, GetFixedStringForTextID(TXT_Control_Configuration), FF_CENTER);
		PrintString(phd_centerx >> 2, f + 3 * font_height, sel & 0x2 ? 1 : 2, GetFixedStringForTextID(TXT_Music_Volume), 0);
		PrintString(phd_centerx >> 2, f + 4 * font_height, sel & 0x4 ? 1 : 2, GetFixedStringForTextID(TXT_SFX_Volume), 0);
		PrintString(phd_centerx >> 2, f + 5 * font_height, sel & 0x8 ? 1 : 2, GetFixedStringForTextID(TXT_Sound_Quality), 0);
		PrintString(phd_centerx >> 2, f + 6 * font_height, sel & 0x10 ? 1 : 2, GetFixedStringForTextID(TXT_Targeting), 0);
		DoSlider(400, 3 * font_height - (font_height >> 1) + f + 4, 200, 16, MusicVolume, (int32_t)NGFlepExePatches()->slider_colour_back_music, NGFlepExePatches()->slider_colour_music, mSliderCol);   // 0xFF3F3FFF (0x47A365, log 745)
		DoSlider(400, f + 4 * font_height + 4 - (font_height >> 1), 200, 16, SFXVolume, (int32_t)NGFlepExePatches()->slider_colour_back_sfx, NGFlepExePatches()->slider_colour_sfx, sSliderCol);

		if (!SoundQuality)
			PrintString(phd_centerx + (phd_centerx >> 2), f + 5 * font_height, sel & 8 ? 1 : 6, GetFixedStringForTextID(TXT_Low), 0);
		else if (SoundQuality == 1)
			PrintString(phd_centerx + (phd_centerx >> 2), f + 5 * font_height, sel & 8 ? 1 : 6, GetFixedStringForTextID(TXT_Medium), 0);
		else if (SoundQuality == 2)
			PrintString(phd_centerx + (phd_centerx >> 2), f + 5 * font_height, sel & 8 ? 1 : 6, GetFixedStringForTextID(TXT_High), 0);

		if (App.AutoTarget)
			PrintString(phd_centerx + (phd_centerx >> 2), f + 6 * font_height, sel & 0x10 ? 1 : 6, GetFixedStringForTextID(TXT_Automatic), 0);
		else
			PrintString(phd_centerx + (phd_centerx >> 2), f + 6 * font_height, sel & 0x10 ? 1 : 6, GetFixedStringForTextID(TXT_Manual), 0);

		PrintString(phd_centerx, (font_height >> 1) + f + 7 * font_height, sel & 0x20 ? 1 : 2, "tomb4 options", FF_CENTER);

		if (dbinput & IN_FORWARD) {
			SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			sel >>= 1;
		}

		if (dbinput & IN_BACK) {
			SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			sel <<= 1;
		}

		if (dbinput & IN_SELECT && sel & 1) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			menu = 1;
		}

		if (dbinput & IN_SELECT && sel & 0x20) {
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			sel = 1;
			menu = 200;
		}

		if (!sel)
			sel = 1;

		if (sel > uint32_t(1 << (nMask - 1)))
			sel = 1 << (nMask - 1);

		// One constant in the exe (0x47A5AB); the two re-assignments below are the
		// same register (log 784: Quest of Gold makes it yellow).
		mSliderCol = (int32_t)NGFlepExePatches()->slider_colour_idle;
		sSliderCol = (int32_t)NGFlepExePatches()->slider_colour_idle;

		if (sel & 2) {
			sfx_bak = SFXVolume;

			if (linput & (IN_LEFT | IN_RIGHT))
				NGPlayerMovedVolume(0);

			if (linput & IN_LEFT)
				MusicVolume--;

			if (linput & IN_RIGHT)
				MusicVolume++;

			if (MusicVolume > 100)
				MusicVolume = 100;
			else if (MusicVolume < 0)
				MusicVolume = 0;

			sSliderCol = (int32_t)NGFlepExePatches()->slider_colour_idle;
			mSliderCol = 0xFF7F7F7F;
			ACMSetVolume();
			S_NGMusicOptionsVolume();     // TRNG's SetVolumeBass over ACMSetVolume (log 1168)
			S_TrepMusicOptionsVolume();   // TREP's hook in ACMSetVolume (log 968)
			NGPluginBassOptionsVolume();  // Plugin_BASS's patch over the row's JMP ACMSetVolume (log 1121)
		} else if (sel & 4) {
			if (linput & (IN_LEFT | IN_RIGHT))
				NGPlayerMovedVolume(1);

			if (linput & IN_LEFT)
				SFXVolume--;

			if (linput & IN_RIGHT)
				SFXVolume++;

			if (SFXVolume > 100)
				SFXVolume = 100;
			else if (SFXVolume < 0)
				SFXVolume = 0;

			if (SFXVolume != sfx_bak) {
				if (sfx_breath_db == -1 || !DSIsChannelPlaying(0)) {
					S_SoundStopAllSamples();
					sfx_bak = SFXVolume;
					sfx_breath_db = SoundEffect(SFX_LARA_BREATH, 0, SFX_ALWAYS);
					DSChangeVolume(0, -100 * ((100 - SFXVolume) >> 1));
				} else if (sfx_breath_db != -1 && DSIsChannelPlaying(0))
					DSChangeVolume(0, -100 * ((100 - SFXVolume) >> 1));
			}

			mSliderCol = (int32_t)NGFlepExePatches()->slider_colour_idle;
			sSliderCol = 0xFF7F7F7F;
		} else if (sel & 8) {
			sfx_bak = SFXVolume;

			if (dbinput & IN_LEFT)
				SoundQuality--;

			if (dbinput & IN_RIGHT)
				SoundQuality++;

			if (SoundQuality > 2)
				SoundQuality = 2;
			else if (SoundQuality < 0)
				SoundQuality = 0;

			if (SoundQuality != sfx_quality_bak) {
				S_SoundStopAllSamples();
				DXChangeOutputFormat(sfx_frequencies[SoundQuality], 0);
				sfx_quality_bak = SoundQuality;
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}
		} else if (sel & 16) {
			if (dbinput & IN_LEFT) {
				if (App.AutoTarget)
					App.AutoTarget = 0;

				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}

			if (dbinput & IN_RIGHT) {
				if (!App.AutoTarget)
					App.AutoTarget = 1;

				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}

			savegame.AutoTarget = App.AutoTarget;
		}
	}
}

void DisplayGameStats() {
	int32_t sec, days, hours, min, y;
	char buf[40];

	// Kitten Adventure replaces this screen wholesale from its own plugin
	// (Plugin_Kitten's routine around 0x100017C0, installed by a raw binary
	// patch): the stock four rows, then one "Level N (Paws/Heads)" row per
	// counted level, then a secrets line that totals the paws and golden heads
	// across the whole game rather than the stock per-level secret count. The
	// same totals decide whether the bonus level is reached, so this is the
	// player's only view of how close they are. Everything below is the stock
	// screen with those rows spliced in; no other game sees any difference.
	const bool kitten_stats = NGKittenPluginPresent();
	const int32_t extra_rows = kitten_stats ? NG_KITTEN_COUNTED_LEVELS : 0;

	// Keep the block vertically centred as it grows.
	y = phd_centery - (font_height << 2) - ((extra_rows * font_height) >> 1);
	PrintString(phd_centerx, y, 6, GetFixedStringForTextID(TXT_Statistics), FF_CENTER);
	NGTextSite site(NG_TEXT_SITE_STATISTICS);   // all but the title
	PrintString(phd_centerx, y + 2 * font_height, 2, GetCustomStringForTextID(gfLevelNames[gfCurrentLevel]), FF_CENTER);
	PrintString(phd_centerx >> 2, y + 3 * font_height, 2, GetFixedStringForTextID(TXT_Time_Taken), 0);
	PrintString(phd_centerx >> 2, y + 4 * font_height, 2, GetFixedStringForTextID(TXT_Distance_Travelled), 0);
	PrintString(phd_centerx >> 2, y + 5 * font_height, 2, GetFixedStringForTextID(TXT_Ammo_Used), 0);
	PrintString(phd_centerx >> 2, y + 6 * font_height, 2, GetFixedStringForTextID(TXT_Health_Packs_Used), 0);
	for (int32_t i = 0; i < extra_rows; i++) {
		sprintf(buf, "Level %d (Paws/Heads)", i + 1);
		PrintString(phd_centerx >> 2, y + (7 + i) * font_height, 2, buf, 0);
	}
	PrintString(phd_centerx >> 2, y + (7 + extra_rows) * font_height, 2, GetFixedStringForTextID(TXT_Secrets_Found), 0);

	sec = GameTimer / 30;
	days = sec / 86400;
	hours = (sec % 86400) / 3600;
	min = (sec / 60) % 60;
	sec = (sec % 60);

	sprintf(buf, "%02d:%02d:%02d", (days * 24) + hours, min, sec);
	PrintString(phd_centerx + (phd_centerx >> 2), y + 3 * font_height, 6, buf, 0);

	sprintf(buf, "%dm", savegame.Game.Distance / 419);
	PrintString(phd_centerx + (phd_centerx >> 2), y + 4 * font_height, 6, buf, 0);

	// Quest of Gold's exe adds the hit count (log 702).
	if (NGFlepExePatches()->stats_ammo_hits)
		sprintf(buf, "%d (%d hits)", savegame.Game.AmmoUsed, savegame.Game.AmmoHits);
	else
		sprintf(buf, "%d", savegame.Game.AmmoUsed);
	PrintString(phd_centerx + (phd_centerx >> 2), y + 5 * font_height, 6, buf, 0);

	sprintf(buf, "%d", savegame.Game.HealthUsed);
	PrintString(phd_centerx + (phd_centerx >> 2), y + 6 * font_height, 6, buf, 0);


	for (int32_t i = 0; i < extra_rows; i++) {
		sprintf(buf, "%d / %d", NGKittenGetLevelPaws(i + 1), NGKittenGetLevelHeads(i + 1));
		PrintString(phd_centerx + (phd_centerx >> 2), y + (7 + i) * font_height, 6, buf, 0);
	}

	if (kitten_stats) {
		// The game-wide paw + head total, against the 140 that a full run
		// collects - the number the bonus-level gate compares against 130.
		int32_t collected = NGKittenGetCollectedTotal();
		int32_t possible = 0;
		for (int32_t level = 1; level <= NG_KITTEN_COUNTED_LEVELS; level++)
			possible += NG_KITTEN_PAWS_PER_LEVEL + NG_KITTEN_HEADS_PER_LEVEL;
		sprintf(buf, "%d / %d", collected, possible);
	} else {
		sprintf(buf, "%d / %d", savegame.Game.Secrets, get_game_mod_level_stat_info(gfCurrentLevel)->secret_count);
	}
	PrintString(phd_centerx + (phd_centerx >> 2), y + (7 + extra_rows) * font_height, 6, buf, 0);

	// Quest of Gold's exe adds a row under the secrets (log 702): the LEVEL's
	// kill count, under the exe's own label ("Kills (level)"). The block is not
	// re-centred for it, as in the exe.
	const char *kills_label = NGFlepExePatches()->stats_kills_label;
	if (kills_label[0]) {
		sprintf(buf, "%d", (int16_t)savegame.Level.Kills);
		PrintString(phd_centerx + (phd_centerx >> 2), y + (8 + extra_rows) * font_height, 6, buf, 0);
		PrintString(phd_centerx >> 2, y + (8 + extra_rows) * font_height, 2, kills_label, 0);
	}
}

// Which sub-screen of the pause menu is showing: 0 = the menu itself, 1 =
// Options, 2 = Statistics. Hoisted out of S_DisplayPauseMenu (where it was a
// function-static) so the loop that drives it can see when the player leaves a
// sub-screen. TRNG's flipeffect 223 needs exactly that - it drives the same
// loop but must return to gameplay the moment the statistics screen closes,
// rather than falling back to the pause menu. Read it via S_GetPauseMenuLevel.
static int32_t pause_menu_level;

int32_t S_GetPauseMenuLevel() {
	return pause_menu_level;
}

int32_t S_DisplayPauseMenu(int32_t reset_selection, int32_t reset_menu) {
	static int32_t selection = 1;
	int32_t y;
	int32_t &menu = pause_menu_level;

	if (!menu) {
		if (reset_selection) {
			selection = reset_selection;
			menu = 0;
			if (reset_menu >= 0) {
				menu = reset_menu;
			}
		} else {
			y = phd_centery - font_height;
			NGTextSite site(NG_TEXT_SITE_PAUSE);
			PrintString(phd_centerx, y - ((3 * font_height) >> 1), 6, GetFixedStringForTextID(TXT_Paused), FF_CENTER);
			PrintString(phd_centerx, y, selection & 1 ? 1 : 2, GetFixedStringForTextID(TXT_Statistics), FF_CENTER);
			PrintString(phd_centerx, y + font_height, selection & 2 ? 1 : 2, GetFixedStringForTextID(TXT_Options), FF_CENTER);
			PrintString(phd_centerx, y + 2 * font_height, selection & 4 ? 1 : 2, GetFixedStringForTextID(TXT_Exit_to_Title), FF_CENTER);

			if (dbinput & IN_FORWARD) {
				if (selection > 1)
					selection >>= 1;

				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			}

			if (dbinput & IN_BACK) {
				if (selection < 4)
					selection <<= 1;

				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			}

			if (dbinput & IN_DESELECT) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
				return 1;
			}

			if (dbinput & IN_SELECT && !keymap[SDL_SCANCODE_LALT]) {
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);

				if (selection & 1)
					menu = 2;
				else if (selection & 2)
					menu = 1;
				else if (selection & 4)
					return 8;
			}
		}
	} else if (menu == 1) {
		DoOptions();

		if (dbinput & IN_DESELECT) {
			menu = 0;
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
		}
	} else if (menu == 2) {
		DisplayGameStats();

		if (dbinput & IN_DESELECT) {
			menu = 0;
			SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);

			if (get_game_mod_level_misc_info(gfCurrentLevel)->always_exit_from_statistics_screen)
				return 1;
		}
	}

	return 0;
}

int32_t DoLoadSave(int32_t LoadSave) {
	// A level that sets TRNG's `SavegamePanel=` replaces this whole screen with
	// its own - background picture, layout frames and WindowsFont text. See
	// game/trng/trng_savegame_panel.cpp.
	if (NGSavegamePanelActive()) {
		return NGSavegamePanelDo(LoadSave);
	}

	// Tomb4Plus: handling for increased savegame count.

	LEGACY_SAVEFILE_INFO* pSave;
	static int32_t selection;
	int32_t txt;
	size_t l;
	uint8_t color;
	char string[80];
	char name[41];

	if (LoadSave & IN_SAVE)
		txt = TXT_Save_Game;
	else
		txt = TXT_Load_Game;

	// Paginate the list like classic TR4 (15 rows per page) instead of
	// squeezing all MAX_SAVEGAMES rows onto the screen at once.
	const int32_t rows_per_page = 15;
	// (With DefaultWindowsFont= tomb4's own row distance: its texts are placed for that one.)
	float font_scale = NGDefaultWindowsFontActive() ? 1.0f : 1.06f;
	int32_t scaled_font_height = (int32_t)(savegame_font_height * font_scale);

	// Normalize for the current level's custom font like PrintString does;
	// without this, custom fonts (e.g. Himalayan Mysteries) draw oversized
	// glyphs that overlap the tightly-spaced savegame rows.
	// TextFormat's SizeCharacterMenu applies to this list as to every menu
	// text (log 591) - the same factor PrintString folds in.
	float glyph_norm_width = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * NGMenuSizeScaleW();
	float glyph_norm_height = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * NGMenuSizeScaleH();

	// Fit the font's tallest glyph span into the row pitch so rows never
	// overlap regardless of the level's custom font metrics. The rows are
	// drawn with small_font (0.75) and scaled by font_scale below. The
	// original engine lets glyphs fill the whole pitch (dense look), so cap
	// at 1.0 rather than leaving extra padding.
	float drawn_span = (float)GetFontGlyphSpan() * glyph_norm_height * font_scale * 0.75F;
	float row_pitch = (float)scaled_font_height * 0.75F;
	if (drawn_span > row_pitch) {
		float fit = row_pitch / drawn_span;
		glyph_norm_width *= fit;
		glyph_norm_height *= fit;
	}

	// And the WIDTH: the widest level name must end before the time column.
	// The columns sit on a 4:3 band derived from the window height (below),
	// while a level's NG font scales its glyphs with the window WIDTH, so at
	// 16:9 a long name ("Movement at the Monastery") ran into "0 days" (log
	// 590). Shrink uniformly - never the width alone, which would distort.
	// TRNG's line (Patch_C3 at 0x478B06, 1.3.0.7 0x100d7d23, the same in 1.2.2.6 / 1.2.2.7): the slot
	// number and the name as ONE string, "%03d  %s", at the number's column (-310 of a 640-wide
	// screen, scaled by the window's WIDTH), and the time against the window's right edge, half a row
	// in. The port's ruling (log 1060): follow it. Mists of Avalon's SavegamePanel=
	// draws its own list elsewhere.
	const bool ng_save_line = ng_script_is_trng;
	const int32_t ng_line_x = phd_centerx - int32_t((float)phd_winwidth / 640.0F * 310.0F);
	const int32_t ng_time_margin = scaled_font_height / 2;

	if (ng_save_line) {
		// The same uniform shrink as below, for this geometry: the widest line must end
		// a gap before the widest time.
		int32_t widest_line = 0, widest_time = 0;
		for (int32_t i = 0; i < MAX_SAVEGAMES; i++) {
			if (!SaveGames[i].valid)
				continue;
			char line[64];
			snprintf(line, sizeof(line), "%03d  %.40s", SaveGames[i].num, SaveGames[i].name);
			int32_t w = GetStringLengthScaled(line, 0, 0, glyph_norm_width, glyph_norm_height * font_scale);
			if (w > widest_line)
				widest_line = w;
			snprintf(line, sizeof(line), "%d %s %02d:%02d:%02d", SaveGames[i].days, GetFixedStringForTextID(TXT_days),
			         SaveGames[i].hours, SaveGames[i].minutes, SaveGames[i].seconds);
			w = GetStringLengthScaled(line, 0, 0, glyph_norm_width, glyph_norm_height * font_scale);
			if (w > widest_time)
				widest_time = w;
		}
		const int32_t available = phd_winwidth - ng_time_margin - widest_time - int32_t((float)phd_winwidth / 640.0F * 12.0F) - ng_line_x;
		if (available > 0 && widest_line > available) {
			float fit = (float)available / (float)widest_line;
			glyph_norm_width *= fit;
			glyph_norm_height *= fit;
		}
	} else {
		// From the name column (-270) to the time column (+135), less a gap.
		const float content_scale = (float)phd_winheight * (4.0F / 3.0F) / 640.0F;
		const int32_t available = int32_t(content_scale * (270.0F + 135.0F - 12.0F));
		int32_t widest = 0;
		for (int32_t i = 0; i < MAX_SAVEGAMES; i++) {
			if (!SaveGames[i].valid)
				continue;
			int32_t w = GetStringLengthScaled(SaveGames[i].name, 0, 0, glyph_norm_width, glyph_norm_height * font_scale);
			if (w > widest)
				widest = w;
		}
		if (widest > available && widest > 0) {
			float fit = (float)available / (float)widest;
			glyph_norm_width *= fit;
			glyph_norm_height *= fit;
		}
		// The slot number too: its column (-310) is 40 units ahead of the name's.
		const int32_t number_available = int32_t(content_scale * (40.0F - 6.0F));
		int32_t widest_number = 0;
		for (int32_t i = 0; i < MAX_SAVEGAMES; i++) {
			if (!SaveGames[i].valid)
				continue;
			char num[8];
			sprintf(num, "%03d", SaveGames[i].num);
			int32_t w = GetStringLengthScaled(num, 0, 0, glyph_norm_width, glyph_norm_height * font_scale);
			if (w > widest_number)
				widest_number = w;
		}
		if (widest_number > number_available && widest_number > 0) {
			float fit = (float)number_available / (float)widest_number;
			glyph_norm_width *= fit;
			glyph_norm_height *= fit;
		}
	}

	// A save this game refuses (Settings= SET_BLIND_SAVEGAMES, log 953) says why
	// in place of the title while it is the selected row - the one line that
	// is always on screen. A level with TRNG's SavegamePanel= (Mists of Avalon)
	// shows it in its information frame instead.
	if (!(LoadSave & IN_SAVE) && selection >= 0 && selection < MAX_SAVEGAMES &&
	        SaveGames[selection].valid && SaveGames[selection].refused) {
		small_font = 1;
		PrintString(phd_centerx, savegame_font_height, 1, NGSavegameRefusedLine(), FF_CENTER);
		small_font = 0;
	} else {
		NGTextSite site(NG_TEXT_SITE_LOAD_GAME_TITLE);
		PrintString(phd_centerx, savegame_font_height, 6, GetFixedStringForTextID(txt), FF_CENTER);
	}

	// Keep the selection roughly centered while scrolling through pages.
	int32_t first_row = selection - rows_per_page / 2;
	if (first_row > MAX_SAVEGAMES - rows_per_page)
		first_row = MAX_SAVEGAMES - rows_per_page;
	if (first_row < 0)
		first_row = 0;

	// Scroll indicators.
	NGTextSite list_site(NG_TEXT_SITE_LOAD_GAME_LIST);
	small_font = 0;
	if (first_row > 0)
		PrintString(phd_centerx, savegame_font_height + scaled_font_height, 6, "\x18", FF_CENTER);
	if (first_row + rows_per_page < MAX_SAVEGAMES)
		PrintString(phd_centerx, savegame_font_height + scaled_font_height * (rows_per_page + 2), 6, "\x1a", FF_CENTER);

	for (int32_t row = 0; row < rows_per_page; row++) {
		int32_t i = first_row + row;
		pSave = &SaveGames[i];
		color = 2;

		if (i == selection)
			color = 1;

		memset(name, ' ', 40);
		l = strlen(pSave->name);

		if (l > 40)
			l = 40;

		strncpy(name, pSave->name, l);
		name[40] = 0;
		small_font = 1;

		if (pSave->valid && ng_save_line) {
			const uint8_t ng_color = (uint8_t)NGTextTypeColor(i == selection ? NG_TT_SAVEGAME_DESCRIPTION_ON : NG_TT_SAVEGAME_DESCRIPTION_OFF, color);
			const int32_t y = savegame_font_height + scaled_font_height * (row + 2);
			char line[64];
			snprintf(line, sizeof(line), "%03d  %s", pSave->num, name);
			PrintStringScaled(ng_line_x, y, ng_color, line, 0, glyph_norm_width, glyph_norm_height * font_scale);
			sprintf(string, "%d %s %02d:%02d:%02d", pSave->days, GetFixedStringForTextID(TXT_days), pSave->hours, pSave->minutes, pSave->seconds);
			const int32_t time_w = GetStringLengthScaled(string, 0, 0, glyph_norm_width, glyph_norm_height * font_scale);
			PrintStringScaled(phd_winwidth - ng_time_margin - time_w, y, ng_color, string, 0, glyph_norm_width, glyph_norm_height * font_scale);
		} else if (pSave->valid) {
			// Anchor the columns to a 4:3 content band derived from the
			// window height; scaling by the full window width pushes them
			// to the screen edges on widescreen resolutions.
			float content_scale = (float)phd_winheight * (4.0F / 3.0F) / 640.0F;
			sprintf(string, "%03d", pSave->num);
			PrintStringScaled(phd_centerx - int32_t(content_scale * 310.0F), savegame_font_height + scaled_font_height * (row + 2), color, string, 0, glyph_norm_width, glyph_norm_height * font_scale);
			PrintStringScaled(phd_centerx - int32_t(content_scale * 270.0F), savegame_font_height + scaled_font_height * (row + 2), color, name, 0, glyph_norm_width, glyph_norm_height * font_scale);
			sprintf(string, "%d %s %02d:%02d:%02d", pSave->days, GetFixedStringForTextID(TXT_days), pSave->hours, pSave->minutes, pSave->seconds);
			PrintStringScaled(phd_centerx - int32_t(content_scale * -135.0F), savegame_font_height + scaled_font_height * (row + 2), color, string, 0, glyph_norm_width, glyph_norm_height * font_scale);
		} else {
			sprintf(string, "%s", pSave->name);
			PrintStringScaled(phd_centerx, savegame_font_height + scaled_font_height * (row + 2), color, string, FF_CENTER, glyph_norm_width, glyph_norm_height * font_scale);
		}

		small_font = 0;
	}

	if (dbinput & IN_FORWARD) {
		selection--;
		SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
	}

	if (dbinput & IN_BACK) {
		selection++;
		SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
	}

	if (selection < 0)
		selection = 0;
	else if (selection >= MAX_SAVEGAMES)
		selection = MAX_SAVEGAMES - 1;

	if (dbinput & IN_SELECT) {
		if ((SaveGames[selection].valid && !SaveGames[selection].refused) || LoadSave == IN_SAVE)
			return selection;

		SoundEffect(SFX_LARA_NO, 0, SFX_ALWAYS);
	}

	return -1;
}

int32_t S_LoadSave(int32_t load_or_save, int32_t mono, int32_t inv_active) {
	int32_t fade, ret;

	// Recorded keys are never let at the player's saves (log 1236).
	if (NGDemoIsPlaying())
		return -1;

	// Lara flies her drone: its list needs keys that fly it (log 1318).
	struct DroneKeys {
		DroneKeys() { NGDronesPanel(true); }
		~DroneKeys() { NGDronesPanel(false); }
	} drone_keys;

	fade = 0;

	if (!mono)
		CreateMonoScreen();

	GetSaveLoadFiles();

	if (!inv_active)
		InventoryActive = 1;

	while (1) {
		S_InitialisePolyList();

		if (fade)
			dbinput = 0;
		else
			S_UpdateInput();

		SetDebounce = true;
		// Same as the pause loop: freeze the world into the offscreen scene FB.
		// It is what a level's Customize=CUST_INNER_SCREENSHOT picture is taken
		// from, and it is captured HERE - when the screen opens - so that
		// writing a save never has to wait on the GPU.
		NGCaptureGameSceneToMonoFB();
		S_DisplayMonoScreen();
		ret = DoLoadSave(load_or_save);
		UpdatePulseColour();
		// The exe's S_LoadSave raises TRNG's grey-screen state (0x47AE8E) and its
		// frame goes through S_OutputPolyList (patch 62): a WINDOWS FONT line with
		// WTF_OVER_INVENTORY stays over the list, every other one waits (log 1009).
		NGDrawWTextOverModalScreen(NG_WTEXT_SCREEN_LOAD_SAVE);
		if (inv_active && !DeathMenuActive)
			NGAkyVMix02ScreenFrame(load_or_save & IN_SAVE ? AKY02_SCREEN_INVENTORY_SAVE : AKY02_SCREEN_INVENTORY_LOAD, fade || (ret >= 0 && !(load_or_save & IN_SAVE)));
		else
			NGAkyVMix02ScreenFrame(load_or_save & IN_SAVE ? AKY02_SCREEN_SAVE : AKY02_SCREEN_LOAD, fade || (ret >= 0 && !(load_or_save & IN_SAVE)));
		S_OutputPolyList();
		S_DumpScreen();

		if (ret >= 0) {
			if (load_or_save & IN_SAVE) {
				// TRNG's Customize=CUST_INNER_SCREENSHOT: the picture that goes
				// INSIDE the save. Taken from the frozen game scene this screen
				// is drawn over, which is what the original stores; a level
				// that asks for none makes this a no-op.
				NGCaptureInnerScreenshot();
				sgSaveGame();
				S_SaveGame(ret);
				NGClearPendingInnerScreenshot();
				GetSaveLoadFiles();
				// The slot just written has a new picture; drop the cached
				// SELECTION so the panel re-reads it instead of showing its
				// predecessor. The texture page itself is kept - it is filled
				// in place, and a fresh one per save would grow Textures[].
				NGForgetInnerScreenshotSlot();
				break;
			}

			fade = ret + 1;
			S_LoadGame(ret);

			if (!DeathMenuActive)
				SetFade(0, 255);

			ret = -1;
		}

		if (fade && DoFade == 2) {
			ret = fade - 1;
			break;
		}

		if (input & IN_OPTION) {
			ret = -1;
			break;
		}

		if (MainThread.ended)
			break;
	}

	TIME_Init();

	if (!mono)
		FreeMonoScreen();

	if (!inv_active)
		InventoryActive = 0;

	return ret;
}

// The backdrop as a layer of its own, flushed before anything the screen draws on
// it, and UNFOGGED (log 977). TRNG's background is a GDI blit and the exe's backdrop
// tiles carry a fog alpha of 0xFF; the shader's distance fog, which works by depth,
// had laid the level's fog over these quads at z 5000 - Ashes Beyond Time's
// FogRange -3,30 dimmed its picture to 0.77 with a red-brown cast - and over the
// captured scene, which already holds its own fog. Every caller runs this right
// after S_InitialisePolyList (the scene capture flushes its own lists), so only
// the backdrop is in the list here. A layer of its own also keeps a blended picture
// (drawtype 3) behind the items' additive faces; the ring flushed its backdrop this
// way already (NGCinvDrawRing3D). The loading picture goes this way too (log 1217).
void S_FlushBackdropLayer() {
	AddBGFXDrawCommand(false, false);
	SortPolyList(SortCount, SortList);
	bgfx_sort_unfogged = true;
	AddBGFXSortList(false);
	bgfx_sort_unfogged = false;
	AddBGFXDrawCommand(false, true);
	InitialiseSortList();
}

void S_DisplayMonoScreen() {
	S_NGBackgroundMusicTick();

	// Prefer the authentic TR4 backdrop - the frozen game scene captured into the
	// offscreen framebuffer - whenever the level wants it and a frame has been
	// captured (see NGInventoryShouldShowGameScene and the newinv.cpp capture on
	// the first inventory/pause frame). Otherwise fall back to TRNG's flat
	// CUST_BACKGROUND picture, which is what levels that set one expect.
	//
	// A kept screen with a BKGDF_SEMI_TRANSPARENT picture gets that picture blended
	// over it, as TRNG composites it (log 977); without a capture yet it is blended
	// over nothing rather than stretched opaque. So does a picture with holes (log 1216).
	if (NGInventoryShouldShowGameScene()) {
		if (BGFXHasMonoSceneCapture())
			NGDrawMonoSceneBackdrop();
		NGDrawInventoryBackgroundPicture();
	} else {
		NGDrawInventoryBackground();
	}

	S_FlushBackdropLayer();
}

void CreateMonoScreen() {
	MonoScreenOn = true;
	// Make sure the offscreen scene framebuffer exists and force a fresh capture:
	// the world has moved since the last time the inventory/pause was opened.
	BGFXGetMonoSceneFramebuffer();
	BGFXInvalidateMonoSceneCapture();
	NGResetMonoSceneTint();   // the exe's CreateMonoScreen of AoD Redux: `mov [tint],0`
	NGInventoryBackgroundMusicStart();
}

void FreeMonoScreen() {
	NGInventoryBackgroundMusicEnd();
	MonoScreenOn = false;
	// Keep the framebuffer and its last capture allocated - a load/save screen
	// opened from the inventory reuses the same still without re-rendering.
}

void RGBM_Mono(uint8_t * r, uint8_t * g, uint8_t * b) {
	uint8_t c;

	if (tomb4.inv_bg_mode != INV_BG_MODE_CLEAR) {
		c = (*r + *b) >> 1;
		*r = c;
		*g = c;
		*b = c;
	}
}

static void BitMaskGetNumberOfBits(uint32_t bitMask, uint32_t& bitDepth, uint32_t& bitOffset) {
	int32_t i;

	if (!bitMask) {
		bitOffset = 0;
		bitDepth = 0;
		return;
	}

	for (i = 0; !(bitMask & 1); i++)
		bitMask >>= 1;

	bitOffset = i;

	for (i = 0; bitMask != 0; i++)
		bitMask >>= 1;

	bitDepth = i;
}

void CheckKeyConflicts() {
	int16_t key;

	for (int32_t i = 0; i < INPUT_ACTION_COUNT - 1; i++) {
		key = keyboard_layout[0][i];
		conflict[i] = 0;

		for (int32_t j = 0; j < INPUT_ACTION_COUNT - 1; j++) {
			if (key == keyboard_layout[1][j]) {
				conflict[i] = 1;
				break;
			}
		}
	}
}

// exit_when_submenu_closed reproduces TRNG flipeffect 223 ("Show Statistics
// Screen"). Its handler in Tomb_NextGeneration.dll (0x1009b773, reached from
// the flipeffect dispatcher's case 223 at 0x100a353b) is this same loop with
// two differences: it writes the menu level directly before entering, so
// S_DisplayPauseMenu takes its sub-screen branch on the first call, and its
// loop condition is "cmp [menu], 2 / jne exit" - leaving the statistics screen
// ends the loop and resumes gameplay instead of dropping back to the pause
// menu. Everything else - CreateMonoScreen, the poly-list frame, the ret == 8
// fade to title, TIME_Init/FreeMonoScreen - matches instruction for
// instruction against the SDK's tomb4.exe address map.
int32_t S_PauseMenu(int32_t force_menu, bool exit_when_submenu_closed) {
	int32_t fade, ret;

	fade = 0;
	CreateMonoScreen();
	S_DisplayPauseMenu(1, force_menu);
	InventoryActive = 1;
	S_SetReverbType(1);

	do {
		S_InitialisePolyList();

		if (fade)
			dbinput = 0;
		else
			S_UpdateInput();

		SetDebounce = true;
		// Freeze the game scene behind the pause menu (captured once), same as the
		// ring inventory - otherwise the menu sits on TRNG's flat picture or black.
		NGCaptureGameSceneToMonoFB();
		S_DisplayMonoScreen();
		ret = S_DisplayPauseMenu(0);
		UpdatePulseColour();
		// TRNG's overlay runs here too (S_PauseMenu -> S_OutputPolyList, patch
		// 62) under the grey-screen state the exe's S_PauseMenu raises
		// (0x47ADC3): a WINDOWS FONT line with WTF_OVER_INVENTORY stays, every
		// other one waits - the manual's "shown over the inventory and pause
		// screen" (log 1009; log 962 had the pause raise no state).
		NGDrawWTextOverModalScreen(NG_WTEXT_SCREEN_PAUSE);
		NGAkyVMix02ScreenFrame(pause_menu_level == 0 ? AKY02_SCREEN_PAUSE : pause_menu_level == 2 ? AKY02_SCREEN_STATISTICS :
		                       options_menu ? AKY02_SCREEN_KEYS : AKY02_SCREEN_OPTIONS, fade || ret == 8);
		S_OutputPolyList();
		S_DumpScreen();

		// Checked after the frame is drawn and before the return-code tests,
		// which is where the DLL checks it.
		if (exit_when_submenu_closed && S_GetPauseMenuLevel() != force_menu) {
			ret = 0;
			break;
		}

		if (ret == 1)
			break;

		if (ret == 8) {
			fade = 8;
			ret = 0;
			SetFade(0, 255);
		}

		if (fade && DoFade == 2) {
			ret = fade;
			break;
		}

	} while (!MainThread.ended);

	TIME_Init();
	FreeMonoScreen();
	InventoryActive = 0;
	return ret;
}

int32_t GetSaveLoadFiles() {
	FILE* file;
	LEGACY_SAVEFILE_INFO *pSave;
	LEGACY_SAVEGAME_INFO save_info;
	static int32_t nSaves;
	char name[75];

	SaveCounter = 0;

	for (int32_t i = 0; i < MAX_SAVEGAMES; i++) {
		pSave = &SaveGames[i];
		sprintf(name, "savegame.%d", i);

		std::string full_path = savegame_dir_path + name;

		file = platform_fopen(full_path.c_str(), "rb");

		pSave->refused = 0;

		if (!file) {
			pSave->valid = 0;
			strcpy(pSave->name, GetFixedStringForTextID(TXT_Empty_Slot));
			continue;
		}

		// Every read is CHECKED (2026-11-13, log 707). None was: a zero-length
		// file - what a crash in the middle of a save used to leave behind -
		// read nothing at all, so the slot kept the name and counter of
		// whatever the list held there before, `save_info` stayed all zero,
		// and an all-zero struct PASSES the byte-sum checksum. The slot listed
		// as a valid save under a stale name. A header that is not all there
		// (75 + 4 + 4 * 2 bytes), a classic area that cannot be read, or one
		// that is nothing but zeros is not a savegame.
		bool readable = fread(&pSave->name, sizeof(char), 75, file) == 75;
		readable = readable && fread(&pSave->num, sizeof(int32_t), 1, file) == 1;
		readable = readable && fread(&pSave->days, sizeof(int16_t), 1, file) == 1;
		readable = readable && fread(&pSave->hours, sizeof(int16_t), 1, file) == 1;
		readable = readable && fread(&pSave->minutes, sizeof(int16_t), 1, file) == 1;
		readable = readable && fread(&pSave->seconds, sizeof(int16_t), 1, file) == 1;
		// Size-tolerant, and it ZEROES the struct first: `save_info` is a local,
		// so a save with a smaller struct than ours used to leave the tail as
		// stack garbage and fail the checksum below - every older slot would have
		// listed as empty.
		readable = readable && ReadLegacySavegameStruct(file, &save_info);
		// Settings= SET_BLIND_SAVEGAMES: a save whose TRNG tamper copy disagrees
		// is listed, and refused when chosen (log 953, the port's decision).
		const bool refused = readable && NGSavegameFileRefused(file, &save_info);

		// Close before validating: skipping fclose on the checksum path leaked
		// one file descriptor per invalid slot every time the list was built.
		fclose(file);

		if (readable) {
			const uint8_t* bytes = (const uint8_t*)&save_info;
			size_t first_set = 0;
			while (first_set < sizeof(save_info) && !bytes[first_set])
				first_set++;
			readable = first_set < sizeof(save_info);
		}

		if (!readable || !CheckSumValid((char*)&save_info)) {
			Log(1, "GetSaveLoadFiles: %s is not a readable savegame (%s) - listed as an empty slot",
			    name, readable ? "checksum" : "truncated or empty file");
			pSave->valid = 0;
			pSave->num = 0;
			strcpy(pSave->name, GetFixedStringForTextID(TXT_Empty_Slot));
			continue;
		}

		if (pSave->num > SaveCounter)
			SaveCounter = pSave->num;

		// Kept for the TRNG SavegamePanel= information frame; harmless (and
		// cheap) to fill even when no level configures one.
		pSave->distance = save_info.Game.Distance;
		pSave->secrets = save_info.Game.Secrets;
		pSave->num_small_medipack = save_info.Lara.num_small_medipack;
		pSave->num_large_medipack = save_info.Lara.num_large_medipack;
		pSave->num_flares = save_info.Lara.num_flares;
		pSave->weapons_carried[0] = save_info.Lara.pistols_type_carried;
		pSave->weapons_carried[1] = save_info.Lara.uzis_type_carried;
		pSave->weapons_carried[2] = save_info.Lara.shotgun_type_carried;
		pSave->weapons_carried[3] = save_info.Lara.crossbow_type_carried;
		pSave->weapons_carried[4] = save_info.Lara.grenade_type_carried;
		pSave->weapons_carried[5] = save_info.Lara.sixshooter_type_carried;

		struct stat slot_stat;
		pSave->modified_time = (stat(full_path.c_str(), &slot_stat) == 0)
		                     ? (int64_t)slot_stat.st_mtime : 0;

		pSave->valid = 1;
		pSave->refused = refused ? 1 : 0;
		nSaves++;
	}

	SaveCounter++;
	return nSaves;
}

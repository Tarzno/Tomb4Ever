#include "../tomb4/pch.h"
#include "tomb4.h"
#include "../specific/registry.h"
#ifdef USE_DISCORD_RPC
#include "libs/discordRPC/discord_rpc.h"
#endif
#include "../game/lara.h"
#include "../game/gameflow.h"
#include "mod_config.h"
#include "../specific/function_stubs.h"

tomb4_options tomb4;

void init_tomb4_stuff() {
	char buf[40];
	bool first;

	OpenRegistry("tomb4");
	first = REG_KeyWasCreated();

	if (first) {	//key was created = no settings found, write defaults
		sprintf(buf, "footprints");
		tomb4.footprints = 1;								//footprints on
		REG_WriteBool(buf, tomb4.footprints);

		// The shadow follows the game by default since log 739 (stock octagon, or
		// what the game's own patch draws). The key was renamed with the default
		// - it was "shadow", written as "faded circle" on every first run - so a
		// settings file from before does not keep a choice nobody made.
		sprintf(buf, "shadow_style");
		tomb4.shadow_mode = SHADOW_MODE_GAME;
		REG_WriteLong(buf, tomb4.shadow_mode);

		sprintf(buf, "crawltilt");
		tomb4.crawltilt = 1;								//crawl tilt on
		REG_WriteBool(buf, tomb4.crawltilt);

		sprintf(buf, "flex_crawl");
		tomb4.flexible_crawling = 1;						//on
		REG_WriteBool(buf, tomb4.flexible_crawling);

		// "No climb-up delay": off by default since log 739 - the exe makes Lara
		// wait for frame 21 of the grab, and a game that wants otherwise carries
		// FLEP's "Disable ledge climb delay", honoured whatever this says. Key
		// renamed with the default (was "climbup", written as on).
		sprintf(buf, "no_climb_up_delay");
		tomb4.fix_climb_up_delay = 0;
		REG_WriteBool(buf, tomb4.fix_climb_up_delay);

		sprintf(buf, "gameover");
		tomb4.gameover = 1;									//on
		REG_WriteBool(buf, tomb4.gameover);

		sprintf(buf, "barMode");
		tomb4.bar_mode = BAR_MODE_CUSTOM;					//custom
		REG_WriteLong(buf, tomb4.bar_mode);

		sprintf(buf, "bar_pos");
		tomb4.bars_pos = BARS_POS_CUSTOM;					//custom
		REG_WriteLong(buf, tomb4.bars_pos);

		sprintf(buf, "enemy_bar");
		tomb4.enemy_bars = 0;								//off
		REG_WriteBool(buf, tomb4.enemy_bars);

		sprintf(buf, "cutseq_skipper");
		tomb4.cutseq_skipper = 0;							//off
		REG_WriteBool(buf, tomb4.cutseq_skipper);

		sprintf(buf, "cheats");
		tomb4.cheats = 0;									//off
		REG_WriteBool(buf, tomb4.cheats);

		sprintf(buf, "loadtxt");
		tomb4.loadingtxt = 1;								//on
		REG_WriteBool(buf, tomb4.loadingtxt);

		sprintf(buf, "inv_bgM");
		tomb4.inv_bg_mode = INV_BG_MODE_ORIGINAL;			//original
		REG_WriteLong(buf, tomb4.inv_bg_mode);

		sprintf(buf, "tr5LB");
		tomb4.tr5_loadbar = 0;								//off
		REG_WriteBool(buf, tomb4.tr5_loadbar);

		sprintf(buf, "ltransparency");
		tomb4.look_transparency = LOOK_TRANSPARENCY_DEFAULT;//default
		REG_WriteLong(buf, tomb4.look_transparency);

		sprintf(buf, "ammo_counter");
		tomb4.ammo_counter = 0;								//off
		REG_WriteBool(buf, tomb4.ammo_counter);

		sprintf(buf, "ammotype_hotkeys");
		tomb4.ammotype_hotkeys = 1;							//on
		REG_WriteBool(buf, tomb4.ammotype_hotkeys);

		sprintf(buf, "combat_tilt");
		tomb4.combat_cam_tilt = 1;							//on
		REG_WriteBool(buf, tomb4.combat_cam_tilt);

		sprintf(buf, "inv_hpbar");
		tomb4.hpbar_inv = 0;								//off
		REG_WriteBool(buf, tomb4.hpbar_inv);

		// "Light Static Objects". OFF by default since log 737: stock tomb4 puts
		// no dynamic light on statics, and a game that wants it carries FLEP's
		// "Add dynamic lighting to statics", which is honoured whatever this says.
		// The key was renamed with the default (it was "static_lighting", written
		// as true on every first run), so a config from before follows the new
		// default instead of keeping a choice nobody made.
		sprintf(buf, "light_static_objects");
		tomb4.static_lighting = 0;							//off
		REG_WriteBool(buf, tomb4.static_lighting);

		// Reverb follows the game since log 756: stock tomb4 has none, six
		// installed games carry FLEP's reverb patch. The key was renamed with the
		// default - it was "reverb", written as "Lara room" on every first run
		// for an effect this build never played.
		sprintf(buf, "reverb_mode");
		tomb4.reverb = REVERB_GAME;
		REG_WriteLong(buf, tomb4.reverb);

		sprintf(buf, "minimum_clip_range");
		tomb4.minimum_clip_range = 0;					//default is 0
		REG_WriteLong(buf, tomb4.minimum_clip_range);

		sprintf(buf, "UIScale");
		tomb4.GUI_Scale = 1.0F;								//default is 1.0F
		REG_WriteFloat(buf, tomb4.GUI_Scale);

		sprintf(buf, "hang_game_thread");
		tomb4.hang_game_thread = 1;							//on
		REG_WriteBool(buf, tomb4.hang_game_thread);

		sprintf(buf, "pickup_lighting");
		tomb4.pickup_lighting = PICKUP_LIGHTING_DEFAULT;	// default
		REG_WriteLong(buf, tomb4.pickup_lighting);

		sprintf(buf, "volumetric_flash_grenades");
		tomb4.volumetric_flash_grenades = VOLUMETRIC_FLASH_GRENADES_DEFAULT;	// default
		REG_WriteLong(buf, tomb4.pickup_lighting);

		sprintf(buf, "narration_font");
		tomb4.narration_font = NARRATION_FONT_AUTO;			// per level: bundled font page -> classic
		REG_WriteLong(buf, tomb4.narration_font);
	} else {	//Key already exists, settings already written, read them. also falls back to default if any of them missing
		sprintf(buf, "footprints");
		REG_ReadBool(buf, tomb4.footprints, 1);

		sprintf(buf, "shadow_style");
		uint32_t shadow_mode;
		REG_ReadLong(buf, shadow_mode, SHADOW_MODE_GAME);
		tomb4.shadow_mode = (shadow_mode <= SHADOW_MODE_NULL || shadow_mode >= SHADOW_MODE_ENUM_SIZE)
			? SHADOW_MODE_GAME : (shadow_mode_enum)shadow_mode;

		sprintf(buf, "crawltilt");
		REG_ReadBool(buf, tomb4.crawltilt, 1);

		sprintf(buf, "flex_crawl");
		REG_ReadBool(buf, tomb4.flexible_crawling, 1);

		sprintf(buf, "no_climb_up_delay");
		REG_ReadBool(buf, tomb4.fix_climb_up_delay, 0);

		sprintf(buf, "gameover");
		REG_ReadBool(buf, tomb4.gameover, 1);

		sprintf(buf, "barMode");
		uint32_t bar_mode;
		REG_ReadLong(buf, bar_mode, BAR_MODE_CUSTOM);
		tomb4.bar_mode = (bar_mode_enum)bar_mode;

		sprintf(buf, "bar_pos");
		uint32_t bars_pos;
		REG_ReadLong(buf, bars_pos, BARS_POS_CUSTOM);
		tomb4.bars_pos = (bars_pos_enum)bars_pos;

		sprintf(buf, "enemy_bar");
		REG_ReadBool(buf, tomb4.enemy_bars, 0);

		sprintf(buf, "cutseq_skipper");
		REG_ReadBool(buf, tomb4.cutseq_skipper, 0);

		sprintf(buf, "cheats");
		REG_ReadBool(buf, tomb4.cheats, 0);

		sprintf(buf, "loadtxt");
		REG_ReadBool(buf, tomb4.loadingtxt, 1);

		sprintf(buf, "inv_bgM");
		uint32_t inv_bg_mode;
		REG_ReadLong(buf, inv_bg_mode, 1);
		tomb4.inv_bg_mode = (inv_bg_mode_enum)inv_bg_mode;

		sprintf(buf, "tr5LB");
		REG_ReadBool(buf, tomb4.tr5_loadbar, 0);

		uint32_t ltransparency;
		sprintf(buf, "ltransparency");
		REG_ReadLong(buf, ltransparency, LOOK_TRANSPARENCY_DEFAULT);
		tomb4.look_transparency = (look_transparency_enum)ltransparency;

		sprintf(buf, "ammo_counter");
		REG_ReadBool(buf, tomb4.ammo_counter, 0);

		sprintf(buf, "ammotype_hotkeys");
		REG_ReadBool(buf, tomb4.ammotype_hotkeys, 1);

		sprintf(buf, "combat_tilt");
		REG_ReadBool(buf, tomb4.combat_cam_tilt, 1);

		sprintf(buf, "inv_hpbar");
		REG_ReadBool(buf, tomb4.hpbar_inv, 0);

		sprintf(buf, "light_static_objects");
		REG_ReadBool(buf, tomb4.static_lighting, 0);

		sprintf(buf, "reverb_mode");
		uint32_t reverb;
		REG_ReadLong(buf, reverb, REVERB_GAME);
		tomb4.reverb = (reverb <= REVERB_NULL || reverb >= REVERB_ENUM_SIZE) ? REVERB_GAME : (reverb_enum)reverb;

		sprintf(buf, "minimum_clip_range");
		REG_ReadLong(buf, tomb4.minimum_clip_range, 0);

		sprintf(buf, "UIScale");
		REG_ReadFloat(buf, tomb4.GUI_Scale, 1.0F);

		sprintf(buf, "hang_game_thread");
		REG_ReadBool(buf, tomb4.hang_game_thread, 1);

		uint32_t pickup_lighting;
		sprintf(buf, "pickup_lighting");
		REG_ReadLong(buf, pickup_lighting, PICKUP_LIGHTING_DEFAULT);
		tomb4.pickup_lighting = (pickup_lighting_enum)pickup_lighting;

		uint32_t volumetric_flash_grenades;
		sprintf(buf, "volumetric_flash_grenades");
		REG_ReadLong(buf, volumetric_flash_grenades, VOLUMETRIC_FLASH_GRENADES_DEFAULT);
		tomb4.volumetric_flash_grenades = (volumetric_flash_grenades_enum) volumetric_flash_grenades;

		sprintf(buf, "narration_font");
		uint32_t narration_font;
		REG_ReadLong(buf, narration_font, NARRATION_FONT_AUTO);
		tomb4.narration_font = (narration_font_enum) narration_font;
		// Write it straight back, so the key MATERIALISES in an existing
		// config.ini instead of only living as a read default. A setting a
		// player cannot see in the file is a setting they cannot change; this
		// is the one option with no in-game menu entry.
		REG_WriteLong(buf, tomb4.narration_font);
	}

	CloseRegistry();

	// The player's choice of narration font for THIS game (log 963), made in the settings
	// window: config.ini [game:<game_user_dir_name>] narration_font, the values above. No key
	// = none, the general choice applies. Only read: a game nobody chose for gets no section.
	tomb4.narration_font_game = NARRATION_FONT_NONE;
	if (game_mod_config.global_info.game_user_dir_name) {
		uint32_t narration_font_game;
		OpenGameRegistry(game_mod_config.global_info.game_user_dir_name);
		REG_ReadLong((char *)"narration_font", narration_font_game, NARRATION_FONT_NONE);
		CloseRegistry();
		if (narration_font_game >= NARRATION_FONT_AUTO && narration_font_game <= NARRATION_FONT_TRUETYPE)
			tomb4.narration_font_game = (narration_font_enum)narration_font_game;
	}
	Log(2, "Narration font: %d for every game, %d for this game (1 automatic, 2 the game's own, 3 TrueType; "
	       "0 none)", (int)tomb4.narration_font, (int)tomb4.narration_font_game);
}

void save_new_tomb4_settings() {
	char buf[40];

	OpenRegistry("tomb4");

	sprintf(buf, "narration_font");
	REG_WriteLong(buf, tomb4.narration_font);

	sprintf(buf, "footprints");
	REG_WriteBool(buf, tomb4.footprints);

	sprintf(buf, "shadow_style");
	REG_WriteLong(buf, tomb4.shadow_mode);

	sprintf(buf, "crawltilt");
	REG_WriteLong(buf, tomb4.crawltilt);

	sprintf(buf, "flex_crawl");
	REG_WriteBool(buf, tomb4.flexible_crawling);

	sprintf(buf, "no_climb_up_delay");
	REG_WriteBool(buf, tomb4.fix_climb_up_delay);

	sprintf(buf, "gameover");
	REG_WriteBool(buf, tomb4.gameover);

	sprintf(buf, "barMode");
	REG_WriteLong(buf, tomb4.bar_mode);

	sprintf(buf, "bar_pos");
	REG_WriteLong(buf, tomb4.bars_pos);

	sprintf(buf, "enemy_bar");
	REG_WriteBool(buf, tomb4.enemy_bars);

	sprintf(buf, "cutseq_skipper");
	REG_WriteBool(buf, tomb4.cutseq_skipper);

	sprintf(buf, "cheats");
	REG_WriteBool(buf, tomb4.cheats);

	sprintf(buf, "loadtxt");
	REG_WriteBool(buf, tomb4.loadingtxt);

	sprintf(buf, "inv_bgM");
	REG_WriteLong(buf, tomb4.inv_bg_mode);

	sprintf(buf, "tr5LB");
	REG_WriteBool(buf, tomb4.tr5_loadbar);

	sprintf(buf, "ltransparency");
	REG_WriteLong(buf, tomb4.look_transparency);

	sprintf(buf, "ammo_counter");
	REG_WriteBool(buf, tomb4.ammo_counter);

	sprintf(buf, "ammotype_hotkeys");
	REG_WriteBool(buf, tomb4.ammotype_hotkeys);

	sprintf(buf, "combat_tilt");
	REG_WriteBool(buf, tomb4.combat_cam_tilt);

	sprintf(buf, "inv_hpbar");
	REG_WriteBool(buf, tomb4.hpbar_inv);

	sprintf(buf, "light_static_objects");
	REG_WriteBool(buf, tomb4.static_lighting);

	sprintf(buf, "reverb_mode");
	REG_WriteLong(buf, tomb4.reverb);

	sprintf(buf, "minimum_clip_range");
	REG_WriteLong(buf, tomb4.minimum_clip_range);

	sprintf(buf, "UIScale");
	REG_WriteFloat(buf, tomb4.GUI_Scale);

	sprintf(buf, "hang_game_thread");
	REG_WriteBool(buf, tomb4.hang_game_thread);

	sprintf(buf, "pickup_lighting");
	REG_WriteLong(buf, tomb4.pickup_lighting);

	sprintf(buf, "volumetric_flash_grenades");
	REG_WriteLong(buf, tomb4.volumetric_flash_grenades);

	CloseRegistry();
}

void RPC_Init() {
#ifdef UNSTUBBED
	DiscordEventHandlers handlers;

	memset(&handlers, 0, sizeof(handlers));
	Discord_Initialize("946240885866262598", &handlers, 1, 0);
#endif
}

const char* RPC_GetLevelName() {
	if (!gfCurrentLevel) {
		if (bDoCredits)
			return "In Credits";
		else
			return "In Title";
	} else
		return GetCustomStringForTextID(gfLevelNames[gfCurrentLevel]);
}

const char* RPC_GetTimer() {
	int32_t sec, days, hours, min;
	static char buf[64];

	sec = GameTimer / 30;
	days = sec / 86400;
	hours = (sec % 86400) / 3600;
	min = (sec / 60) % 60;
	sec = (sec % 60);
	sprintf(buf, "Time Taken: %02d:%02d:%02d", (days * 24) + hours, min, sec);
	return buf;
}

const char* RPC_GetLevelPic() {
	switch (gfCurrentLevel) {
		case 1:
			return "angkor";

		case 2:
			return "iris";

		case 3:
			return "seth";

		case 4:
			return "chamber";

		case 5:
			return "valley";

		case 6:
			return "kv5";

		case 7:
			return "karnak";

		case 8:
			return "hypostyle";

		case 9:
			return "lake";

		//10 doesnt exist

		case 11:
			return "senet";

		case 12:
			return "guardian";

		case 13:
			return "train";

		case 14:
			return "alexandria";

		case 15:
			return "coastal";

		case 16:
			return "isis";

		case 17:
			return "cleopetra";

		case 18:
			return "catacomb";

		case 19:
			return "poseidon";

		case 20:
			return "library";

		case 21:
			return "demi";

		case 22:
			return "city";

		case 23:
			return "trenches";

		case 24:
			return "tulun";

		case 25:
			return "bazaar";

		case 26:
			return "gate";

		case 27:
			return "citadel";

		case 28:
			return "sphinx";

		//29 doesn't exist

		case 30:
			return "under";

		case 31:
			return "menkaure";

		case 32:
			return "inmenkaure";

		case 33:
			return "mastabas";

		case 34:
			return "great";

		case 35:
			return "khufu";

		case 36:
			return "ingreat";

		case 37:
			return "horusa";

		case 38:
			return "horusb";

		default:
			return "default";
	}
}

const char* RPC_GetHealthPic() {
	if (lara_item->hit_points > 666)
		return "green";

	if (lara_item->hit_points > 333)
		return "yellow";

	return "red";
}

const char* RPC_GetHealthPercentage() {
	static char buf[32];

	sprintf(buf, "Health: %i%%", lara_item->hit_points / 10);
	return buf;
}

void RPC_Update() {
#ifdef USE_DISCORD_RPC
	DiscordRichPresence RPC;

	memset(&RPC, 0, sizeof(RPC));

	RPC.details = RPC_GetLevelName();
	RPC.largeImageKey = RPC_GetLevelPic();
	RPC.largeImageText = RPC.details;

	RPC.smallImageKey = RPC_GetHealthPic();
	RPC.smallImageText = RPC_GetHealthPercentage();

	RPC.state = RPC_GetTimer();

	RPC.instance = 1;
	Discord_UpdatePresence(&RPC);
#endif
}

void RPC_close() {
#ifdef USE_DISCORD_RPC
	Discord_Shutdown();
#endif
}

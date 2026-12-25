#include "../../tomb4/pch.h"
#include "trng_automaticfov.h"
#include "trng.h"
#include "../../specific/3dmath.h"
#include "../../global/types.h"
#include "../../specific/file.h"
#include "../camera.h"
#include "../control.h"
#include "../gameflow.h"
#include "../deltapak.h"
#include "../spotcam.h"
#include "trng_script_parser.h"
#include "trng_flep_patches.h"
#include "../../specific/function_stubs.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll, the token helpers (log 1118)

#include <cstring>
#include <vector>

// The plugin's GLOBAL struct in Another Bloody Christmas's build (log 1118, the savegame section at the bottom):
// byte 0 flipeffect 3 sets it, 4 clears it; byte 1 flipeffect 5 sets it, 6 clears it; every level start makes them
// 1 and 0. Read by NGAutomaticFovAlterByWidth / NGAutomaticFovRefusesRing (log 1264) and kept in the savegame.
static uint16_t afov_global = 0x0001;

// Which CB_CYCLE_END the game's build of the plugin has (log 1119; read further down, beside the savegame section's
// build checks): TRBiohazard's 1.0.0.0 holds its aspect FOV every gameplay frame, Another Bloody Christmas's later
// build only carries out a pending flipeffect.
enum { AFOV_VIEW_UNREAD = -1, AFOV_VIEW_HOLD = 0, AFOV_VIEW_REQUESTS = 1, AFOV_VIEW_NOT_LOADED = 2 };
static int32_t AfovViewBuild(void);
static bool AfovHasHooks(void); // the plugin's two hooks in AlterFOV (log 1264), beside AfovViewBuild

// Flipeffect 1's and 2's pending requests (Another Bloody Christmas's build: the degrees at 0x10008418, the aspect
// request at 0x1000841c), carried out by CB_CYCLE_END and cleared at every level start (cbInitLoadNewLevel).
static int32_t afov_request_degrees = 0;
static bool afov_request_aspect = false;

// The angle the level chose last (log 1264; the header): 0 none or 80 degrees, else flipeffect 1's degrees, or
// AFOV_NORMAL_ASPECT for flipeffect 2. In a savegame the LOCAL byte of the plugin's data.
enum { AFOV_NORMAL_ASPECT = 255 };
static int32_t afov_normal = 0;

// See trng_automaticfov.h for the full decode. The one behaviour a level can
// actually observe from these triggers is the FOV value itself; both setters
// funnel through the engine's own AlterFOV exactly as the DLL calls the exe's
// (0x48d660, value in degrees * 182).

// The plugin's aspect formula, in degrees as the DLL computes it (fild/fidiv of
// the screen width and height, * 30.0, + 40.0, truncated toward zero):
// 4:3 -> 80, 16:9 -> 93.
static int32_t NGAutomaticFovDegrees(void) {
	if (phd_winheight <= 0) {
		return DEFAULT_FOV;
	}

	int32_t degrees = (int32_t)(((double)phd_winwidth / (double)phd_winheight) * 30.0 + 40.0);
	if (degrees < 40) degrees = 40;
	if (degrees > 179) degrees = 179;
	return degrees;
}

bool NGAutomaticFovIsInstalled(void) {
	// The DLL in the game folder, as TRNG loads it - not the script's `Plugin=` declaration. Until log 1119 a declaration
	// counted too, for Louvre Galleries, which declares the plugin and ships it only inside plugins.parc (the ruling of
	// 2026-11-27); the port's rulings (log 1119) make Louvre's view and its inventory ring as shipped, so a
	// declaration without the DLL runs no part of the plugin.
	// The file probe is cached: the callers run per frame (and, for the
	// inventory ring, per drawn item per frame), and every miss re-walked the
	// game folder and opened the DLL. The DLL sits beside tomb4.exe for the
	// whole run, so one answer is enough.
	static int32_t cached_file_present = -1;
	if (cached_file_present < 0)
		cached_file_present = T4PFileExists("Plugin_AutomaticFov.dll") ? 1 : 0;

	// Say once why a script's declaration does nothing (the parser's own note is below the default verbosity).
	static bool declared_logged = false;
	if (cached_file_present == 0 && !declared_logged && NGLevelDeclaresPlugin("Plugin_AutomaticFov")) {
		declared_logged = true;
		NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: declared by the script, no Plugin_AutomaticFov.dll in the game folder - TRNG "
		      "loads none, so neither its FOV nor its ClassicInventory filter runs (the port's rulings, log 1119)");
	}
	return cached_file_present != 0;
}

bool NGAutomaticFovHasFlipEffects(void) {
	return NGAutomaticFovIsInstalled() && AfovHasHooks();
}

bool NGAutomaticFovHasOwnNormal(void) {
	return afov_normal != 0;
}

int16_t NGAutomaticFovNormal(void) {
	const int32_t degrees = afov_normal == 0 ? DEFAULT_FOV : afov_normal == AFOV_NORMAL_ASPECT ? NGAutomaticFovDegrees() : afov_normal;
	return (int16_t)(degrees * ONE_DEGREE);
}

static void AfovChooseNormal(int32_t choice) {
	if (!AfovHasHooks()) {
		return; // TRBiohazard's build has no flipeffects
	}
	const bool had = afov_normal != 0;
	afov_normal = choice == DEFAULT_FOV ? 0 : choice;
	if (had && afov_normal == 0 && bUseSpotCam) {
		SpotcamForgetFOV();
	}
}

// Switch byte 0 at 0 (flipeffect 4): the hooks at 0x48D660 and 0x48D6CF run the plugin's copy of TRNG's code (patch 0x67,
// the window's width at 0x753C60) instead of returning into the exe's own at 0x48D66B / 0x48D6DB. That is another rule only
// where the exe's own is FLEP's "TR2Main widescreen" - the port's AlterFOV; without the patch the two are the same code, and
// the port's wider view of a widescreen window (docs/deliberate-deviations.md) stays. TRNG's squash of the picture (4/3 over
// the window's shape while the game runs in a window, none in full screen) is not brought in, as everywhere in the port.
bool NGAutomaticFovAlterByWidth(void) {
	return (afov_global & 0x00ff) == 0 && AfovHasHooks() && NGFlepExePatches()->tr2main_widescreen;
}

// Switch byte 1 at 0 (a level start's, flipeffect 6): the hook at 0x48D660 returns at once when its caller is inside
// Plugin_ClassicInventory.dll (0x10001110: the module's address range, taken at CB_INIT_GAME).
bool NGAutomaticFovRefusesRing(void) {
	return (afov_global & 0xff00) == 0 && AfovHasHooks();
}

void NGAutomaticFovCycleEnd(void) {
	if (!NGAutomaticFovIsInstalled()) {
		return;
	}

	// Another Bloody Christmas's build (CB_CYCLE_END 0x10001df0, log 1119) holds nothing: it carries out a pending
	// flipeffect 1 (its degrees * 182) or 2 (the aspect formula * 182) once, with no guard, through the exe's AlterFOV.
	// In that game the exe's AlterFOV is FLEP's "TR2Main widescreen" code (patches.bin: the width is height * 320 / 240,
	// the aspect correction 1.0) - which is the port's own AlterFOV, so the request goes there. Between requests the
	// game keeps the engine's 80 degrees. (TRBiohazard's build has no flipeffects; a request there is carried out too,
	// and the hold below follows it.)
	if (afov_request_degrees != 0) {
		AlterFOV((int16_t)(afov_request_degrees * ONE_DEGREE));
		if (T4P_GETENV("T4P_DEBUG_AUTOFOV")) {
			fprintf(stderr, "AUTOFOV: CB_CYCLE_END carries out flipeffect 1: %d degrees\n", afov_request_degrees);
		}
		AfovChooseNormal(afov_request_degrees);
		afov_request_degrees = 0;
	}
	if (afov_request_aspect) {
		AlterFOV((int16_t)(NGAutomaticFovDegrees() * ONE_DEGREE));
		if (T4P_GETENV("T4P_DEBUG_AUTOFOV")) {
			fprintf(stderr, "AUTOFOV: CB_CYCLE_END carries out flipeffect 2: %d degrees (window %dx%d)\n",
			        NGAutomaticFovDegrees(), phd_winwidth, phd_winheight);
		}
		AfovChooseNormal(AFOV_NORMAL_ASPECT);
		afov_request_aspect = false;
	}
	if (AfovViewBuild() != AFOV_VIEW_HOLD) {
		return;
	}

	// TRBiohazard's build (1.0.0.0, CB_CYCLE_END 0x10001600; its source is in Louvre Galleries' plugins.parc): the
	// hold. The DLL's guard is `Get(INFO_LARA); if (GET.LaraInfo.SkipPhaseFlags == enumSKIP.NONE)` (the source's
	// cbCycleEnd; in the DLL `call 0x100050d0` and a compare of two words), and SKIP_NONE is plain gameplay. The port
	// has no SkipPhaseFlags, so this is the closest equivalent from our own state: the ordinary game
	// loop, no cutscene, no scripted camera, no binocular/lasersight zoom.
	//
	// The guard is not a detail: it leaves a fly-by's own FOV standing during the fly-by ("without overwriting flyby's
	// FOV", the plugin's own description).
	if (gfGameMode != GF_GAME_MODE_LEVEL || GLOBAL_playing_cutseq || bUseSpotCam || SpotCamCutPending() ||
	    camera.type == CINEMATIC_CAMERA || BinocularRange) {
		return;
	}

	// Computed once and re-applied every frame, as the DLL does (its cached
	// value lives in a global at 0x10009376 that nothing else writes and
	// nothing ever clears). Keyed on the window size so a resize recomputes -
	// the original never rechecks, but it also cannot be resized mid-run.
	static int32_t cached_fov = 0;
	static int32_t cached_for_width = 0;
	static int32_t cached_for_height = 0;
	if (cached_fov == 0 || cached_for_width != phd_winwidth || cached_for_height != phd_winheight) {
		cached_for_width = phd_winwidth;
		cached_for_height = phd_winheight;
		cached_fov = NGAutomaticFovDegrees() * 192;
		Log(2, "AutomaticFov: CB_CYCLE_END will hold the FOV at %d degrees * 192 = %d (window %dx%d)",
		    NGAutomaticFovDegrees(), cached_fov, phd_winwidth, phd_winheight);
	}

	AlterFOVVanillaHorizontal((int16_t)cached_fov);
}

bool NGAutomaticFovFlipEffect(int32_t flip_number, int32_t param) {
	switch (flip_number) {
		case 1: {
			// Set the FOV to <param> degrees: Another Bloody Christmas's build
			// (handler 0x10001b90) stores ((Extra << 8) | Timer) as a request,
			// which its CB_CYCLE_END carries out at the end of the cycle when it
			// is not 0 (NGAutomaticFovCycleEnd). ABC's eleven uses all pass 80,
			// the engine's default.
			int32_t degrees = param & 0x7fff;
			if (degrees == 0) {
				return true;   // the plugin's CB_CYCLE_END skips a request of 0
			}
			if (degrees >= 180) {
				// The plugin would hand AlterFOV degrees * 182 truncated to 16 bits
				// - a negative or a wrapped angle. Refused, with a line.
				NGLog(NG_LOG_TYPE_ERROR, "AutomaticFov: flip 1 with out-of-range FOV %d ignored", degrees);
				return true;
			}
			afov_request_degrees = degrees;
			if (T4P_GETENV("T4P_DEBUG_AUTOFOV")) {
				fprintf(stderr, "AUTOFOV: flip 1 -> request %d degrees\n", degrees);
			}
			return true;
		}

		case 2: {
			// Set the aspect-appropriate FOV: Another Bloody Christmas's build
			// stores a request (0x1000841c); its CB_CYCLE_END then calls
			// 0x100010a0: trunc(width / height * 30 + 40) * 182 (4:3 -> 80,
			// 16:9 -> 93) into the exe's AlterFOV - * 182, not the * 192 of
			// TRBiohazard's hold (log 1119; only ABC's build has flipeffects).
			afov_request_aspect = true;
			if (T4P_GETENV("T4P_DEBUG_AUTOFOV")) {
				fprintf(stderr, "AUTOFOV: flip 2 -> request (win %dx%d)\n", phd_winwidth, phd_winheight);
			}
			return true;
		}

		case 3:
		case 4:
		case 5:
		case 6:
			// The plugin's two switches (the header): 4 sends AlterFOV through
			// the plugin's copy of TRNG's own width-based code instead of the
			// exe's (in ABC FLEP's widescreen), 3 back; 5 lets the
			// ClassicInventory ring's AlterFOV through, 6 refuses it again. The
			// switches are the plugin's GLOBAL struct, which a savegame carries
			// (log 1118: Another Bloody Christmas's build, flipeffect handler
			// 0x10001b90): 3 / 4 set / clear byte 0, 5 / 6 byte 1. The view
			// itself does not change here: the next AlterFOV does it (a level
			// puts flipeffect 1 or 2 after 3 / 4). Acted on since log 1264.
			if (flip_number == 3 || flip_number == 4) {
				afov_global = (uint16_t)((afov_global & 0xff00) | (flip_number == 3 ? 1 : 0));
			} else {
				afov_global = (uint16_t)((afov_global & 0x00ff) | (flip_number == 5 ? 0x0100 : 0));
			}
			if (T4P_GETENV("T4P_DEBUG_AUTOFOV")) {
				fprintf(stderr, "AUTOFOV: flip %d -> switches %d %d: AlterFOV measured across the window's %s, the ring's own FOV %s\n",
				        flip_number, afov_global & 0xff, afov_global >> 8,
				        NGAutomaticFovAlterByWidth() ? "WIDTH (the plugin's copy of TRNG's code)" : "height (the exe's own code)",
				        NGAutomaticFovRefusesRing() ? "refused" : "let through");
			}
			return true;

		default:
			return false;
	}
}

// ---------------------------------------------------------------------------------------------------------
// The plugin's savegame data in TRNG's chunk 0x8046 (log 1118). Read in the two builds the installed games ship - no
// source, no .trg (Louvre Galleries declares the plugin and ships no DLL: TRNG loads none there, so no chunk):
//
//   31,744 bytes md5 d1a5092b.. (Another Bloody Christmas, number 7 on its files) - built with the newer Plugin SDK
//     CB_INIT_PROGRAM      0x100013d0   memset(the data, 0, 0xfbf)
//     CB_INIT_GAME         0x10001400   the pix / pixalt folders by aspect ratio, GLOBAL = 1, 0
//     cbSaveMyData         0x100017a0
//     cbLoadMyData         0x10001930
//     cbInitLoadNewLevel   0x10001aa0   LOCAL 0, the actions none, flipeffect 1's and 2's pending requests none -
//                          and GLOBAL = 1, 0 (0x10001b79: mov word [GLOBAL], 1)
//     cbFlipEffectMine     0x10001b90   (table 0x10001c18) 1 and 2 leave a request CB_CYCLE_END (0x10001df0) carries
//                          out once; 3 / 4 set / clear GLOBAL byte 0, 5 / 6 byte 1
//     GLOBAL 0x10008420 (two bytes), LOCAL 0x10008422, actions: count 0x10008423, next 0x10008427, 100 records of 32
//     bytes from 0x1000842b
//   Its chunk: {3, 2, LOCAL byte + heap byte} {3, 1, 0} {3, 3, the GLOBAL word} {0, 0}. GLOBAL is the plugin's two
//   switches: byte 0 is read by its hooks in AlterFOV (0x10001347, 0x1000139e) - 1 the exe's TRNG-patched code from
//   0x48d66b / 0x48d6db, 0 the plugin's own with another width (0x753c60) - and byte 1 by its caller filter
//   (0x10001320): 0 refuses an AlterFOV called from Plugin_ClassicInventory.dll. Nothing else gives them a value; the
//   LOCAL byte and the actions are the template's (every reference in the four routines; CB_PROGR_ACTION_MINE is the
//   SDK's empty `ret`). Another Bloody Christmas performs only flipeffect 1 (eleven times), so its saves hold 1, 0 -
//   as all six Windows saves of it at hand do (0007 0003 0002 0000 0003 0001 0000 0003 0003 0001 0000 0000).
//
//   32,768 bytes md5 b04f7c3f.. (TRBiohazard, number 2) - an older build, with the "bugged" Plugin SDK
//     CB_INIT_PROGRAM      0x10001010   memset(the data, 0, 0xfc0)
//     cbSaveMyData         0x10001040
//     cbLoadMyData         0x100011d0
//     cbInitLoadNewLevel   0x10001340   LOCAL 0, the actions none
//     GLOBAL 0x100083b8, LOCAL 0x100083b9 (one byte each; nothing but these routines and the memset uses either),
//     actions: count 0x100083ba, next 0x100083be, 100 records of 32 bytes from 0x100083c2
//   This SDK's AddNGToken (0x10004e00; the SDK's "Plugin_Source_bugged" trng.cpp, line 2971) rounds a one-byte struct
//   DOWN: it writes {2, tag}, copies the byte into the next word and does not count it - so the next token, or the
//   final zeros, overwrite it. cbSaveMyData's GLOBAL token is the same inline (after the SDK's "not even" error line).
//   Its chunk is therefore {2, 2} {3, 1, 0} {2, 3} {0, 0}, and its load reads each byte from the word after the
//   token's tag: LOCAL 3 (the next token's size word), GLOBAL 0 - neither used. No savegame of
//   TRBiohazard written on Windows was at hand.
//
// The port writes the two forms as the builds do: the switches as the flipeffects left them (nothing else changes
// them). Its load keeps a save's switches, as the plugin's does, before InitialiseCamera's AlterFOV. LOCAL, which the
// plugin saves, loads and never uses, is 0 as Windows writes it - or the level's own normal angle (log 1264): Windows reads
// such a save and keeps the byte (log 1118's fixture, LOCAL 5). T4P_DEBUG_AUTOFOV_SAVEDATA=1 prints each chunk written and
// read.

namespace {

const char *const AFOV_DLL = "Plugin_AutomaticFov.dll";
const uint16_t AFOV_GLOBAL_START = 0x0001; // byte 0 1, byte 1 0 - every level start's
enum { AFOV_UNREAD = -1, AFOV_NONE = 0, AFOV_SWITCHES = 1, AFOV_OLD_SDK = 2 };
int32_t afov_build = AFOV_UNREAD;

bool AfovDebug() {
	return T4P_GETENV("T4P_DEBUG_AUTOFOV_SAVEDATA") != NULL;
}

int32_t AfovNumber() {
	return NGTrngPluginNumber(AFOV_DLL);
}

// The one place the pattern is in the DLL, or -1 (none, or more than one); -1 in the pattern matches any byte.
int64_t AfovFindOnce(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
	int64_t found = -1;
	for (size_t i = 0; i + n <= dll.size(); i++) {
		size_t k = 0;
		while (k < n && (pat[k] < 0 || dll[i + k] == (uint8_t)pat[k])) {
			k++;
		}
		if (k == n) {
			if (found >= 0) {
				return -1;
			}
			found = (int64_t)i;
		}
	}
	return found;
}

uint32_t AfovAddress(const std::vector<uint8_t> &dll, int64_t at, int32_t offset) {
	const size_t i = (size_t)at + (size_t)offset;
	if (at < 0 || i + 4 > dll.size()) {
		return 0;
	}
	return (uint32_t)dll[i] | ((uint32_t)dll[i + 1] << 8) | ((uint32_t)dll[i + 2] << 16) | ((uint32_t)dll[i + 3] << 24);
}

int32_t AfovBuild() {
	if (afov_build != AFOV_UNREAD) {
		return afov_build;
	}
	afov_build = AFOV_NONE;
	if (!ng_script_is_trng || AfovNumber() <= 0) {
		return afov_build;
	}
	// Both builds: the actions (push <records>; push 20h; push edx; push 1; mov [next],0; mov [count],edx), their load
	// (count << 5 bytes to the records) and cbInitLoadNewLevel (mov eax,[count]; push ebx; xor ebx,ebx; push esi;
	// push edi; mov [LOCAL],bl).
	static const int16_t save_actions[] = {0x68, -1,   -1,   -1, -1, 0x6A, 0x20, 0x52, 0x6A, 0x01, 0xC7,
	                                       0x05, -1,   -1,   -1, -1, 0x00, 0x00, 0x00, 0x00, 0x89, 0x15};
	static const int16_t load_actions[] = {0x0F, 0xB7, 0x5C, 0x46, 0x02, 0x8B, 0xD3, 0xC1, 0xE2, 0x05,
	                                       0x52, 0x8D, 0x44, 0x46, 0x04, 0x50, 0x68, -1,   -1,   -1,   -1};
	static const int16_t init_level[] = {0xA1, -1, -1, -1, -1, 0x53, 0x33, 0xDB, 0x56, 0x57, 0x88, 0x1D, -1, -1, -1, -1};
	// Another Bloody Christmas's: CB_INIT_PROGRAM (push 0FBFh; push 0; push <data>); the LOCAL token (mov dword
	// [eax+2],00020003h; mov dl,[LOCAL]; mov [eax+6],dl); the GLOBAL token (mov dword [eax+esi*2],00030003h; mov dx,
	// [GLOBAL]; mov [eax+esi*2+4],dx; add esi,3); the load's GLOBAL word and LOCAL byte; cbInitLoadNewLevel's GLOBAL
	// (mov [flip 2's request],bl; mov word [GLOBAL],1; pop ebx; ret); flipeffects 3-6.
	static const int16_t a_init_program[] = {0x68, 0xBF, 0x0F, 0x00, 0x00, 0x6A, 0x00, 0x68, -1, -1, -1, -1};
	static const int16_t a_save_local[] = {0xC7, 0x40, 0x02, 0x03, 0x00, 0x02, 0x00, 0x8A, 0x15, -1, -1, -1, -1, 0x88, 0x50, 0x06};
	static const int16_t a_save_global[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x66, 0x8B, 0x15, -1,
	                                        -1,   -1,   -1,   0x66, 0x89, 0x54, 0x70, 0x04, 0x83, 0xC6, 0x03};
	static const int16_t a_load[] = {0x0F, 0xB7, 0x0C, 0x46, 0x49, 0x74, 0x2D, 0x49, 0x74, 0x17, 0x49, 0x75, 0x4D, 0x66, 0x8B,
	                                 0x44, 0x46, 0x02, 0x03, 0xFA, 0x66, 0xA3, -1,   -1,   -1,   -1,   0x89, 0x7D, 0xFC, 0x8B,
	                                 0xD7, 0xEB, 0xB4, 0x8A, 0x4C, 0x46, 0x02, 0x03, 0xFA, 0x88, 0x0D, -1,   -1,   -1,   -1};
	static const int16_t a_level_global[] = {0x88, 0x1D, -1, -1, -1, -1, 0x66, 0xC7, 0x05, -1, -1, -1, -1, 0x01, 0x00, 0x5B, 0xC3};
	static const int16_t a_flips[] = {0xC6, 0x05, -1,   -1,   -1,   -1,   0x01, 0xEB, 0x29, 0xC6, 0x05, -1,   -1,
	                                  -1,   -1,   0x00, 0xEB, 0x20, 0xC6, 0x05, -1,   -1,   -1,   -1,   0x01, 0xEB,
	                                  0x17, 0xC6, 0x05, -1,   -1,   -1,   -1,   0x00, 0xEB, 0x0E};
	// TRBiohazard's: CB_INIT_PROGRAM (push 0FC0h ...); the LOCAL token through AddNGToken (push edx; push <LOCAL>;
	// push esi; push NO_ARRAY; push 2; call); AddNGToken's one-struct branch (TotBytes / 2 words, an odd byte only
	// logged) and its end (add esi,[ebp+0Ch] - nothing for the odd byte); the GLOBAL token inline (mov ecx,2;
	// mov [eax+esi*2],cx; mov edx,3; mov [eax+esi*2+2],dx; add esi,ecx; mov cl,[GLOBAL]; mov [eax+esi*2],cl); the
	// load (the SDK template's: GLOBAL byte, LOCAL byte).
	static const int16_t b_init_program[] = {0x68, 0xC0, 0x0F, 0x00, 0x00, 0x6A, 0x00, 0x68, -1, -1, -1, -1};
	static const int16_t b_save_local[] = {0x52, 0x68, -1, -1, -1, -1, 0x56, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02, 0xE8};
	static const int16_t b_token_odd[] = {0x8B, 0x45, 0x10, 0x8B, 0xD8, 0xD1, 0xEB, 0x89, 0x5D, 0x0C, 0x83, 0xC3, 0x02, 0xA8, 0x01, 0x74};
	static const int16_t b_token_end[] = {0x83, 0xC4, 0x0C, 0x03, 0x75, 0x0C, 0x89, 0x3D};
	static const int16_t b_save_global[] = {0xB9, 0x02, 0x00, 0x00, 0x00, 0x66, 0x89, 0x0C, 0x70, 0xBA, 0x03, 0x00, 0x00, 0x00, 0x66,
	                                        0x89, 0x54, 0x70, 0x02, 0x03, 0xF1, 0x8A, 0x0D, -1,   -1,   -1,   -1,   0x88, 0x0C, 0x70};
	static const int16_t b_load[] = {0x0F, 0xB7, 0x0C, 0x46, 0x49, 0x74, 0x2B, 0x49, 0x74, 0x15, 0x49, 0x75, 0x4B, 0x8A,
	                                 0x44, 0x46, 0x02, 0x03, 0xFA, 0xA2, -1,   -1,   -1,   -1,   0x89, 0x7D, 0xFC, 0x8B,
	                                 0xD7, 0xEB, 0xB6, 0x8A, 0x4C, 0x46, 0x02, 0x03, 0xFA, 0x88, 0x0D, -1,   -1,   -1,   -1};
	std::vector<uint8_t> dll;
	if (NGPluginReadDll(AFOV_DLL, dll)) {
		const int64_t s_act = AfovFindOnce(dll, save_actions, sizeof(save_actions) / 2);
		const int64_t l_act = AfovFindOnce(dll, load_actions, sizeof(load_actions) / 2);
		const int64_t init = AfovFindOnce(dll, init_level, sizeof(init_level) / 2);
		if (dll.size() == 31744) {
			const int64_t prog = AfovFindOnce(dll, a_init_program, sizeof(a_init_program) / 2);
			const int64_t s_loc = AfovFindOnce(dll, a_save_local, sizeof(a_save_local) / 2);
			const int64_t s_glob = AfovFindOnce(dll, a_save_global, sizeof(a_save_global) / 2);
			const int64_t load = AfovFindOnce(dll, a_load, sizeof(a_load) / 2);
			const int64_t lev = AfovFindOnce(dll, a_level_global, sizeof(a_level_global) / 2);
			const int64_t flips = AfovFindOnce(dll, a_flips, sizeof(a_flips) / 2);
			// The pieces address ONE struct: GLOBAL's two bytes at the data's start, LOCAL after them, then the action
			// count, the next index and the records.
			const uint32_t g = AfovAddress(dll, prog, 8);
			if (g != 0 && s_act >= 0 && l_act >= 0 && init >= 0 && s_loc >= 0 && s_glob >= 0 && load >= 0 && lev >= 0 &&
			    flips >= 0 && AfovAddress(dll, s_glob, 10) == g && AfovAddress(dll, load, 22) == g &&
			    AfovAddress(dll, lev, 9) == g && AfovAddress(dll, flips, 2) == g && AfovAddress(dll, flips, 11) == g &&
			    AfovAddress(dll, flips, 20) == g + 1 && AfovAddress(dll, flips, 29) == g + 1 &&
			    AfovAddress(dll, s_loc, 9) == g + 2 && AfovAddress(dll, load, 41) == g + 2 &&
			    AfovAddress(dll, init, 12) == g + 2 && AfovAddress(dll, init, 1) == g + 3 &&
			    AfovAddress(dll, s_act, 22) == g + 3 && AfovAddress(dll, s_act, 12) == g + 7 &&
			    AfovAddress(dll, s_act, 1) == g + 0xb && AfovAddress(dll, l_act, 17) == g + 0xb) {
				afov_build = AFOV_SWITCHES;
			}
		} else if (dll.size() == 32768) {
			const int64_t prog = AfovFindOnce(dll, b_init_program, sizeof(b_init_program) / 2);
			const int64_t s_loc = AfovFindOnce(dll, b_save_local, sizeof(b_save_local) / 2);
			const int64_t odd = AfovFindOnce(dll, b_token_odd, sizeof(b_token_odd) / 2);
			const int64_t odd_end = AfovFindOnce(dll, b_token_end, sizeof(b_token_end) / 2);
			const int64_t s_glob = AfovFindOnce(dll, b_save_global, sizeof(b_save_global) / 2);
			const int64_t load = AfovFindOnce(dll, b_load, sizeof(b_load) / 2);
			const uint32_t g = AfovAddress(dll, prog, 8);
			if (g != 0 && s_act >= 0 && l_act >= 0 && init >= 0 && s_loc >= 0 && odd >= 0 && odd_end >= 0 && s_glob >= 0 &&
			    load >= 0 && AfovAddress(dll, s_glob, 23) == g && AfovAddress(dll, load, 20) == g &&
			    AfovAddress(dll, s_loc, 2) == g + 1 && AfovAddress(dll, load, 39) == g + 1 &&
			    AfovAddress(dll, init, 12) == g + 1 && AfovAddress(dll, init, 1) == g + 2 &&
			    AfovAddress(dll, s_act, 22) == g + 2 && AfovAddress(dll, s_act, 12) == g + 6 &&
			    AfovAddress(dll, s_act, 1) == g + 0xa && AfovAddress(dll, l_act, 17) == g + 0xa) {
				afov_build = AFOV_OLD_SDK;
			}
		}
	}
	if (afov_build == AFOV_NONE) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AutomaticFov: %s is a build the port has not read - its chunk 0x8046 is left out",
		      AFOV_DLL);
		return afov_build;
	}
	NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: savegame data in TRNG's chunk 0x8046 as plugin %d (%s)", AfovNumber(),
	      afov_build == AFOV_SWITCHES ? "its two switches of flipeffects 3-6; LOCAL a byte no code uses; no progressive action"
	                                  : "an older Plugin SDK's: two one-byte structs no code uses, each an empty token; no "
	                                    "progressive action");
	return afov_build;
}

void AfovDebugWords(const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	fprintf(stderr, "AUTOFOV_SAVEDATA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (int32_t i = 1; i < count; i++) {
		fprintf(stderr, " %04x", (uint32_t)words[i]);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

} // namespace

// Which CB_CYCLE_END the game's build has (log 1119), read once from its CODE - the view does not follow from the
// savegame layout AfovBuild() checks:
//   Another Bloody Christmas's (0x10001df0): mov eax,[degrees]; test; je; imul eax,eax,0B6h; push eax; mov eax,48D660h;
//     call eax; add esp,4; mov [degrees],0; cmp byte [aspect],0; je; call <0x100010a0>; mov byte [aspect],0;
//     xor eax,eax; ret - flipeffect 1's and 2's requests, carried out once: AFOV_VIEW_REQUESTS.
//   TRBiohazard's (0x10001600): the cached word, trunc(aspect * 30 + 40) * 192 (lea eax,[esi+esi*2]; add esp,18h;
//     shl eax,6; mov [cached],ax; movzx ecx,ax; push ecx; mov edx,48D660h; call edx) every gameplay frame:
//     AFOV_VIEW_HOLD.
//   A DLL that cannot be read: AFOV_VIEW_NOT_LOADED, no hold. (A game WITHOUT the DLL never gets here -
//     NGAutomaticFovIsInstalled() is the file in the folder since log 1119. Louvre Galleries declares the plugin and ships
//     it only inside plugins.parc - TRBiohazard's build, byte for byte, md5 b04f7c3f; its exe has FLEP's widescreen
//     AlterFOV, so that build's hold would have widened the view twice there (113.9 x 81.7 at 1920x1080), and the port
//     held it across the width (98.2 x 66.0) from log 500 to 1119a. The port's rulings: as shipped.)
// Another build: named in the log, and the hold - what the port did in every game before log 1119.
static int32_t AfovViewBuild(void) {
	static int32_t view = AFOV_VIEW_UNREAD;
	if (view != AFOV_VIEW_UNREAD) {
		return view;
	}
	static const int16_t requests[] = {0xA1, -1,   -1,   -1,   -1,   0x85, 0xC0, 0x74, 0x1B, 0x69, 0xC0, 0xB6, 0x00,
	                                   0x00, 0x00, 0x50, 0xB8, 0x60, 0xD6, 0x48, 0x00, 0xFF, 0xD0, 0x83, 0xC4, 0x04,
	                                   0xC7, 0x05, -1,   -1,   -1,   -1,   0x00, 0x00, 0x00, 0x00, 0x80, 0x3D, -1,
	                                   -1,   -1,   -1,   0x00, 0x74, 0x0C, 0xE8, -1,   -1,   -1,   -1,   0xC6, 0x05,
	                                   -1,   -1,   -1,   -1,   0x00, 0x33, 0xC0, 0xC3};
	static const int16_t hold[] = {0x8D, 0x04, 0x76, 0x83, 0xC4, 0x18, 0xC1, 0xE0, 0x06, 0x66, 0xA3, -1,  -1,
	                               -1,   -1,   0x0F, 0xB7, 0xC8, 0x51, 0xBA, 0x60, 0xD6, 0x48, 0x00, 0xFF, 0xD2};
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(AFOV_DLL, dll)) {
		view = AFOV_VIEW_NOT_LOADED;
		NGLog(NG_LOG_TYPE_ERROR, "AutomaticFov: %s could not be read - no FOV held", AFOV_DLL);
		return view;
	}
	view = AFOV_VIEW_HOLD;
	const int64_t r = AfovFindOnce(dll, requests, sizeof(requests) / 2);
	const int64_t h = AfovFindOnce(dll, hold, sizeof(hold) / 2);
	if (r >= 0 && h < 0 && AfovAddress(dll, r, 1) == AfovAddress(dll, r, 28) &&
	    AfovAddress(dll, r, 38) == AfovAddress(dll, r, 52)) {
		view = AFOV_VIEW_REQUESTS;
		NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: CB_CYCLE_END of Another Bloody Christmas's build - it carries out a "
		      "pending flipeffect 1 / 2 once and holds no FOV (log 1119)");
	} else if (h >= 0 && r < 0) {
		NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: CB_CYCLE_END of TRBiohazard's build (1.0.0.0) - its aspect FOV held every "
		      "gameplay frame");
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AutomaticFov: CB_CYCLE_END of a build the port has not read - run as "
		      "TRBiohazard's hold");
	}
	return view;
}

// The plugin's two hooks in AlterFOV, which read the switches (log 1264): at 0x48D660 (0x10001310) the caller filter -
//   cmp byte [byte 1],0; jne; mov eax,[esp]; push eax; call <0x10001110>; add esp,4; test al,al; je; ret - then
//   mov eax,[esp+4]; push esi; mov edx,7F57D4h; mov [edx],ax; cmp byte [byte 0],0; jne <the exe's own code>;
// at 0x48D6CF (0x10001390) mov edx,753C1Ch; fdiv [edx]; mov edx,753C08h; fstp [edx]; cmp byte [byte 0],0; jne;
//   mov edx,753C60h; fild [edx]; mov edx,48D6E1h; jmp edx. Found once each, the two bytes side by side.
// TRBiohazard's build (1.0.0.0) has neither, and no flipeffects to set a switch.
static bool AfovHasHooks(void) {
	static int32_t hooks = -1;
	if (hooks >= 0) {
		return hooks != 0;
	}
	hooks = 0;
	if (!NGAutomaticFovIsInstalled()) {
		return false;
	}
	static const int16_t entry[] = {0x80, 0x3D, -1,   -1,   -1,   -1,   0x00, 0x75, 0x11, 0x8B, 0x04, 0x24, 0x50, 0xE8,
	                                -1,   -1,   -1,   -1,   0x83, 0xC4, 0x04, 0x84, 0xC0, 0x74, 0x01, 0xC3, 0x8B, 0x44,
	                                0x24, 0x04, 0x56, 0xBA, 0xD4, 0x57, 0x7F, 0x00, 0x66, 0x89, 0x02, 0x80, 0x3D, -1,
	                                -1,   -1,   -1,   0x00, 0x75};
	static const int16_t aspect[] = {0xBA, 0x1C, 0x3C, 0x75, 0x00, 0xD8, 0x32, 0xBA, 0x08, 0x3C, 0x75, 0x00, 0xD9, 0x1A,
	                                 0x80, 0x3D, -1,   -1,   -1,   -1,   0x00, 0x75, -1,   0xBA, 0x60, 0x3C, 0x75, 0x00,
	                                 0xDB, 0x02, 0xBA, 0xE1, 0xD6, 0x48, 0x00, 0xFF, 0xE2};
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(AFOV_DLL, dll)) {
		return false;
	}
	const int64_t e = AfovFindOnce(dll, entry, sizeof(entry) / 2);
	const int64_t a = AfovFindOnce(dll, aspect, sizeof(aspect) / 2);
	const uint32_t byte0 = AfovAddress(dll, e, 41);
	if (e >= 0 && a >= 0 && byte0 != 0 && AfovAddress(dll, e, 2) == byte0 + 1 && AfovAddress(dll, a, 16) == byte0) {
		hooks = 1;
		NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: this build refuses the inventory ring's own FOV until flipeffect 5, and "
		      "flipeffect 4 measures the view across the window's width%s (log 1264)",
		      NGFlepExePatches()->tr2main_widescreen ? "" : " - as this game's exe does anyway, so nothing changes");
	} else {
		NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: this build has no hook in AlterFOV - the inventory ring keeps its own FOV "
		      "(log 1264)");
	}
	return hooks != 0;
}

void NGAutomaticFovLevelStart() {
	afov_global = AFOV_GLOBAL_START; // cbInitLoadNewLevel (0x10001b79), before a savegame's or a hub block's data
	afov_request_degrees = 0;        // and flipeffect 1's and 2's pending requests (0x10001aa0)
	afov_request_aspect = false;
	afov_normal = 0;                 // LOCAL 0: the standard 80 degrees
}

int32_t NGAutomaticFovNumber() {
	return AfovNumber();
}

bool NGAutomaticFovDataWritable() {
	return AfovBuild() != AFOV_NONE;
}

int32_t NGAutomaticFovDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	const int32_t build = AfovBuild();
	if (build == AFOV_NONE) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)AfovNumber());
	if (with_local) {
		if (build == AFOV_SWITCHES) {
			w.push_back(3); // LOCAL: its byte - the level's own normal angle, 0 for none (log 1264) -, and 0 for the heap's
			w.push_back(2);
			w.push_back((uint16_t)afov_normal);
		} else {
			w.push_back(2); // the old SDK's one-byte LOCAL: the tag alone, its byte overwritten by what follows
			w.push_back(2);
		}
		w.push_back(3); // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		if (build == AFOV_SWITCHES) {
			w.push_back(3); // GLOBAL: the two switches
			w.push_back(3);
			w.push_back(afov_global);
		} else {
			w.push_back(2); // the old SDK's one-byte GLOBAL: the tag alone
			w.push_back(3);
		}
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (AfovDebug()) {
		AfovDebugWords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		               (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadAutomaticFovData(const uint16_t *words, int32_t count, bool hub_block) {
	const int32_t build = AfovBuild();
	if (build == AFOV_NONE || count < 1) {
		return false;
	}
	// TRNG hands a chunk to a plugin by its number alone.
	if (words[0] != (uint16_t)AfovNumber()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	// The forms the build writes: one word each (Another Bloody Christmas's), none (TRBiohazard's; one word is taken as
	// well - its load reads the word after the tag either way).
	const int32_t max_bytes = 2;
	const int32_t min_bytes = build == AFOV_SWITCHES ? 2 : 0;
	int32_t local = -1;   // the LOCAL byte, -1 when the chunk has none (or its token is empty)
	int32_t global = -1;  // the GLOBAL word (TRBiohazard's: its byte)
	bool has_local = false, has_global = false;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes < min_bytes || t.bytes > max_bytes) {
				return false;
			}
			has_local = true;
			local = t.bytes ? (t.data[0] & 0xff) : -1;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes < min_bytes || t.bytes > max_bytes) {
				return false;
			}
			has_global = true;
			global = t.bytes ? (build == AFOV_SWITCHES ? t.data[0] : (t.data[0] & 0xff)) : -1;
			break;
		default:
			return false;
		}
	}
	if (!has_local && !has_global) {
		return false;
	}
	if (AfovDebug()) {
		AfovDebugWords("read", words, count, hub_block);
	}
	if (build == AFOV_SWITCHES && global >= 0) {
		// The plugin's load copies the switches in, and its hooks read them from then on; so does the port.
		afov_global = (uint16_t)global;
		if (global != AFOV_GLOBAL_START) {
			NGLog(NG_LOG_TYPE_PRINT,
			      "AutomaticFov: chunk 0x8046%s, plugin %u, holds the switches %u (byte 0, flipeffects 3 / 4) and %u (byte 1, 5 "
			      "/ 6) - not a level start's 1 and 0; kept, and written again",
			      hub_block ? " (hub block)" : "", (uint32_t)words[0], (uint32_t)(global & 0xff), (uint32_t)(global >> 8));
		}
	} else if (global > 0) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "AutomaticFov: chunk 0x8046%s, plugin %u, holds GLOBAL byte %d - no code of this build reads it; the port writes "
		      "its empty token",
		      hub_block ? " (hub block)" : "", (uint32_t)words[0], global);
	}
	if (build == AFOV_SWITCHES && has_local && (local < 180 || local == AFOV_NORMAL_ASPECT)) {
		AfovChooseNormal(local > 0 ? local : 0);
		if (afov_normal != 0) {
			NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: chunk 0x8046%s, plugin %u: the level's own view angle, %d degrees, is its "
			      "normal one (LOCAL byte %d; the port's use of it, log 1264)", hub_block ? " (hub block)" : "",
			      (uint32_t)words[0], (int32_t)NGAutomaticFovNormal() / ONE_DEGREE, local);
		}
	} else if (local > 0) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "AutomaticFov: chunk 0x8046%s, plugin %u, holds LOCAL byte %d - no code of the plugin reads it or makes anything "
		      "but 0; the port writes %s",
		      hub_block ? " (hub block)" : "", (uint32_t)words[0], local, build == AFOV_SWITCHES ? "0" : "its empty token");
	}
	NGLog(NG_LOG_TYPE_PRINT, "AutomaticFov: its data read from chunk 0x8046%s, plugin %u (%s)", hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], has_local ? (has_global ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

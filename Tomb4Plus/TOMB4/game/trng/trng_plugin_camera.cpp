// Plugin_Camera (log 1112) - its camera, its five flipeffects, its CB_LARA_CONTROL callback and its
// savegame data, from the one build the Beyond the Basics games ship (Plugin_Camera.dll, 27,648
// bytes, sha1 0ea639589f..; no source, no .trg). Addresses are that DLL's.
//
//   cbInitLoadNewLevel (0x100014c0, tail 0x10001595): the switch off, axis 0, distance 0x0c00,
//     divisor 7 - at every level load, before a savegame's or a hub block's data.
//   cbFlipEffectMine (0x100015b0, table 0x10001634): 1 axis = Timer (the word as it is),
//     2 distance = (Timer + 1) << 7 (a word: 256 makes 0x8000), 3 divisor = Timer (0 -> 1),
//     4 switch on, 5 off. The answer is the SDK template's: PERFORM_ONCE_AND_GO, NEVER_MORE
//     with the trigger's one-shot button.
//   The patch (installer 0x10001a40, TRNG's service type 0x12 at 0x444491): the operand of
//     CalculateCamera's `CALL ChaseCamera` (0x444490, its only caller) -> 0x10001000. Off, that
//     calls ChaseCamera(item). On: the camera's target, moved by the distance along the axis
//     (0 z -, 1 x -, 2 z +, 3 x +, anything else not at all; the height is the target's), is the
//     point the camera moves 1/divisor of the way towards (idiv: towards zero), in x, y and z;
//     IsRoomOutsideNo = -1, IsRoomOutside (0x44c050) at the new place, and its room taken when it
//     found one; phd_LookAt (0x48dd90) from the camera at its target. No collision, no MoveCamera
//     (no shake, no listener move), the room only from the outside-room table.
//   CB_LARA_CONTROL, CBT_AFTER (0x10001810): while on, UseForcedFixedCamera (TestCameraAlternate,
//     0x7FE7A0) = 0 and camera.type (ModeCameraNext, StrGlobAddress +0xf8) = CHASE_CAMERA, so that
//     CalculateCamera takes the branch with the call - neither a fixed, look nor combat camera.
//   Its action and condition callbacks are the SDK's empty ones; it keeps the script's Customize= /
//     Parameters= records and reads none of them.
//
// No installed level performs one of its flipeffects (log 911's census): it is off in every
// installed game. T4P_DEBUG_PLUGIN_FLIPEFFECT="<frame>:tg,<level plugin id>,<1-5>,<timer word>"
// performs one; T4P_DEBUG_PLUGIN_CAMERA=1 prints each frame of its camera and its save data.

#include "../../tomb4/pch.h"
#include "trng_plugin_camera.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll / NGPluginDllHas, the token helpers
#include "trng_script_parser.h"
#include "../control.h"
#include "../camera.h"
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"

#include <strings.h>
#include <vector>

static const char* const PLUGIN_CAMERA_DLL = "Plugin_Camera.dll";

// Its LOCAL struct (packed, 7 bytes at 0x100073a9) and GLOBAL one (a byte at 0x100073a8 no code
// writes but CB_INIT_PROGRAM's memset and cbLoadMyData).
static int16_t pc_axis;       // 0x100073a9
static int16_t pc_distance;   // 0x100073ab
static int16_t pc_divisor;    // 0x100073ad
static uint8_t pc_on;         // 0x100073af

static int32_t pc_known = -1; // -1 unread, 0 absent / disabled / another build, 1 this build

static bool PluginCameraDebug() {
	return T4P_GETENV("T4P_DEBUG_PLUGIN_CAMERA") != NULL;
}

int32_t NGPluginCameraNumber() {
	return NGTrngPluginNumber(PLUGIN_CAMERA_DLL);
}

bool NGIsPluginCameraName(const char* plugin_string) {
	return plugin_string && (!strcasecmp(plugin_string, "Plugin_Camera") || !strcasecmp(plugin_string, "Plugin_Camera.dll"));
}

bool NGPluginCameraPresent() {
	if (pc_known >= 0) {
		return pc_known > 0;
	}
	pc_known = 0;
	if (!ng_script_is_trng || NGPluginCameraNumber() <= 0) {
		return false;
	}
	// The pieces the port reproduces, as this build has them. cbSaveMyData's LOCAL token, inline:
	// mov dword [eax+2],00020006h; mov edx,[axis]; mov [eax+6],edx; mov cx,[divisor];
	// mov [eax+0Ah],cx; mov dl,[on]; mov [eax+0Ch],dl - and its GLOBAL token and its actions'.
	static const int16_t save_local[] = {0xC7, 0x40, 0x02, 0x06, 0x00, 0x02, 0x00, 0x8B, 0x15, -1,   -1,   -1, -1,
	                                     0x89, 0x50, 0x06, 0x66, 0x8B, 0x0D, -1,   -1,   -1,   -1,   0x66, 0x89, 0x48,
	                                     0x0A, 0x8A, 0x15, -1,   -1,   -1,   -1,   0x88, 0x50, 0x0C};
	static const int16_t save_global[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, -1,
	                                      -1,   -1,   -1,   0x88, 0x54, 0x70, 0x04, 0x83, 0xC6, 0x03};
	static const int16_t save_actions[] = {0x6A, 0x20, 0x52, 0x6A, 0x01};
	// cbLoadMyData's LOCAL case: the dword, the word, the byte.
	static const int16_t load_local[] = {0x8B, 0x4C, 0x46, 0x02, 0x89, 0x0D, -1,   -1,   -1,   -1,   0x66, 0x8B, 0x4C, 0x46, 0x06, 0x66,
	                                     0x89, 0x0D, -1,   -1,   -1,   -1,   0x8A, 0x44, 0x46, 0x08, 0x03, 0xFA, 0xA2};
	// cbInitLoadNewLevel's defaults: the switch off, axis 0 and distance 0x0c00 as one dword, divisor 7 (edx).
	static const int16_t defaults[] = {0x88, 0x1D, -1, -1, -1, -1, 0xC7, 0x05, -1, -1, -1, -1, 0x00, 0x00, 0x00, 0x0C, 0x66, 0x89, 0x15};
	static const int16_t default_7[] = {0xBA, 0x07, 0x00, 0x00, 0x00};
	// The flipeffects 1-5.
	static const int16_t flips[] = {0x66, 0x8B, 0x45, 0x0C, 0x66, 0xA3, -1,   -1,   -1,   -1,   0xEB, 0x45, 0x8B, 0x4D, 0x0C, 0x41,
	                                0xC1, 0xE1, 0x07, 0x66, 0x89, 0x0D, -1,   -1,   -1,   -1,   0xEB, 0x35, 0x8B, 0x45, 0x0C, 0x66,
	                                0x85, 0xC0, 0x75, 0x05, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x66, 0xA3, -1,   -1,   -1,   -1,   0xEB,
	                                0x20, 0xC6, 0x05, -1,   -1,   -1,   -1,   0x01, 0xEB, 0x17, 0xC6, 0x05, -1,   -1,   -1,   -1,
	                                0x00};
	// The camera: the axis switch (cmp ecx,3; ja), the four moves by the distance, the three idivs by
	// the divisor, IsRoomOutsideNo = -1, IsRoomOutside, the room taken unless -1, phd_LookAt.
	static const int16_t axis[] = {0x0F, 0xBF, 0x0D, -1, -1, -1, -1, 0x57, 0x89, 0x75, 0xF8, 0x83, 0xF9, 0x03, 0x77};
	static const int16_t moves[] = {0x0F, 0xBF, 0x0D, -1,   -1,   -1,   -1,   0x29, 0x4D, 0xF8, 0xEB, 0x20, 0x0F, 0xBF, 0x0D, -1,
	                                -1,   -1,   -1,   0x2B, 0xC1, 0xEB, 0x15, 0x0F, 0xBF, 0x0D, -1,   -1,   -1,   -1,   0x01, 0x4D,
	                                0xF8, 0xEB, 0x09, 0x0F, 0xBF, 0x0D, -1,   -1,   -1,   -1,   0x03, 0xC1};
	static const int16_t ease[] = {0x8B, 0x0E, 0x2B, 0xC1, 0x99, 0x53, 0x0F, 0xBF, 0x1D, -1,   -1,   -1,   -1,   0xF7, 0xFB, 0x03, 0xC1,
	                               0x8B, 0x4E, 0x04, 0x89, 0x06, 0x0F, 0xBF, 0x1D, -1,   -1,   -1,   -1,   0x8B, 0x45, 0xF4, 0x2B, 0xC1,
	                               0x99, 0xF7, 0xFB, 0x03, 0xC1, 0x8B, 0x4E, 0x08, 0x89, 0x46, 0x04, 0x8B, 0x45, 0xF8, 0x0F, 0xBF,
	                               0x1D, -1,   -1,   -1,   -1,   0x2B, 0xC1, 0x99, 0xF7, 0xFB, 0x83, 0xCA, 0xFF, 0x03, 0xC1, 0x89,
	                               0x46, 0x08, 0x66, 0x89, 0x15, 0xC2, 0xE6, 0x7F, 0x00};
	static const int16_t room[] = {0xB8, 0x50, 0xC0, 0x44, 0x00, 0xFF, 0xD0, 0x0F, 0xB7, 0x05, 0xC2, 0xE6, 0x7F, 0x00,
	                               0x83, 0xC4, 0x0C, 0x5B, 0x66, 0x83, 0xF8, 0xFF, 0x74, 0x04, 0x66, 0x89, 0x46, 0x0C};
	static const int16_t look[] = {0x6A, 0x00, 0x51, 0x8B, 0x4E, 0x08, 0x52, 0x8B, 0x56, 0x04, 0x50, 0x8B, 0x06,
	                               0x51, 0x52, 0x50, 0xB9, 0x90, 0xDD, 0x48, 0x00, 0xFF, 0xD1};
	// CB_LARA_CONTROL: cmp byte [on],0; je; mov eax,[Trng]; mov byte [7FE7A0h],0;
	// mov ecx,[eax+19344Ah]; mov edx,[ecx+0F8h]; mov dword [edx],0.
	static const int16_t lara_control[] = {0x80, 0x3D, -1,   -1,   -1,   -1,   0x00, 0x74, 0x1E, 0xA1, -1,   -1,   -1,   -1,
	                                       0xC6, 0x05, 0xA0, 0xE7, 0x7F, 0x00, 0x00, 0x8B, 0x88, 0x4A, 0x34, 0x19, 0x00, 0x8B,
	                                       0x91, 0xF8, 0x00, 0x00, 0x00, 0xC7, 0x02, 0x00, 0x00, 0x00, 0x00};
	// The patch: [ebp-4] = 444491h, [ebp-8] = the routine, [ebp-10h] = type 12h.
	static const int16_t patch[] = {0xC7, 0x45, 0xFC, 0x91, 0x44, 0x44, 0x00, 0xC7, 0x45, 0xF4, 0x00, 0x00, 0x00, 0x00,
	                                0xC7, 0x45, 0xF8, -1,   -1,   -1,   -1,   0xC7, 0x45, 0xF0, 0x12, 0x00, 0x00, 0x00};
	struct Piece { const int16_t* pat; size_t n; };
	const Piece pieces[] = {{save_local, sizeof(save_local) / 2}, {save_global, sizeof(save_global) / 2},
	                        {save_actions, sizeof(save_actions) / 2}, {load_local, sizeof(load_local) / 2},
	                        {defaults, sizeof(defaults) / 2}, {default_7, sizeof(default_7) / 2}, {flips, sizeof(flips) / 2},
	                        {axis, sizeof(axis) / 2}, {moves, sizeof(moves) / 2}, {ease, sizeof(ease) / 2},
	                        {room, sizeof(room) / 2}, {look, sizeof(look) / 2}, {lara_control, sizeof(lara_control) / 2},
	                        {patch, sizeof(patch) / 2}};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(PLUGIN_CAMERA_DLL, dll);
	for (const Piece& p : pieces) {
		known = known && NGPluginDllHas(dll, p.pat, p.n);
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Plugin_Camera: Plugin_Camera.dll is a build the port has not read - its camera, flipeffects 1-5 and chunk 0x8046 "
		      "are left out");
		return false;
	}
	pc_known = 1;
	NGLog(NG_LOG_TYPE_PRINT,
	      "Plugin_Camera: its camera and flipeffects 1-5 (off until flipeffect 4); savegame data in TRNG's chunk 0x8046 as plugin %d "
	      "(the axis, distance, divisor and switch)",
	      NGPluginCameraNumber());
	return true;
}

void NGPluginCameraLevelStart() {
	// 0x100014c0 clears the struct, then 0x10001595 sets the switch, axis + distance (one dword
	// 0x0c000000) and the divisor. Its Customize= / Parameters= copies are freed there too.
	pc_on = 0;
	pc_axis = 0;
	pc_distance = 0x0c00;
	pc_divisor = 7;
}

bool NGPluginCameraFlipEffect(int32_t flip_number, int32_t timer) {
	switch (flip_number) {
	case 1:
		pc_axis = (int16_t)timer;
		break;
	case 2:
		pc_distance = (int16_t)(uint16_t)((uint32_t)(timer + 1) << 7);
		break;
	case 3:
		pc_divisor = (int16_t)(timer ? timer : 1);
		break;
	case 4:
		pc_on = 1;
		break;
	case 5:
		pc_on = 0;
		break;
	default:
		// The plugin's warning (0x100060b8), and the answer it gives every number.
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_Camera: flipeffect %d is none of the plugin's (1-5) - nothing done", flip_number);
		return false;
	}
	if (PluginCameraDebug()) {
		fprintf(stderr, "PLUGIN_CAMERA: flipeffect %d timer %d -> on %u axis %d distance %d divisor %d\n", flip_number, timer,
		        (uint32_t)pc_on, (int32_t)pc_axis, (int32_t)pc_distance, (int32_t)pc_divisor);
		fflush(stderr);
	}
	return true;
}

void NGPluginCameraAfterLaraControl() {
	if (!pc_on || !NGPluginCameraPresent()) {
		return;
	}
	UseForcedFixedCamera = 0;
	camera.type = CHASE_CAMERA;
}

static int32_t PluginCameraEase(int32_t pos, int32_t goal, int32_t divisor) {
	// sub; cdq; idiv; add - 32-bit, the quotient towards zero.
	const int32_t diff = (int32_t)((uint32_t)goal - (uint32_t)pos);
	return (int32_t)((uint32_t)pos + (uint32_t)(diff / divisor));
}

bool NGPluginCameraChase(ITEM_INFO* item) {
	(void)item; // only the switched-off path (ChaseCamera) takes the item
	if (!pc_on || !NGPluginCameraPresent()) {
		return false;
	}
	int32_t x = camera.target.x;
	const int32_t y = camera.target.y;
	int32_t z = camera.target.z;
	const int32_t d = pc_distance;
	switch ((uint32_t)(int32_t)pc_axis) {   // movsx; cmp ecx,3; ja - unsigned
	case 0: z -= d; break;
	case 1: x -= d; break;
	case 2: z += d; break;
	case 3: x += d; break;
	default: break;
	}
	// A divisor of 0 comes only from a save (flipeffect 3 makes it 1); the plugin would divide by it.
	const int32_t divisor = pc_divisor ? pc_divisor : 1;
	camera.pos.x = PluginCameraEase(camera.pos.x, x, divisor);
	camera.pos.y = PluginCameraEase(camera.pos.y, y, divisor);
	camera.pos.z = PluginCameraEase(camera.pos.z, z, divisor);

	IsRoomOutsideNo = -1;
	// IsRoomOutside indexes a 27 x 27 table by x >> 12 and z >> 12 (negatives it refuses): a place
	// past its end the exe would read beyond the table for; here it finds no room.
	if (camera.pos.x < 0 || camera.pos.z < 0 || 27 * (camera.pos.x >> 12) + (camera.pos.z >> 12) < 27 * 27) {
		IsRoomOutside(camera.pos.x, camera.pos.y, camera.pos.z);
	}
	if (IsRoomOutsideNo != -1) {
		camera.pos.room_number = IsRoomOutsideNo;
	}
	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);

	if (PluginCameraDebug()) {
		fprintf(stderr, "PLUGIN_CAMERA: gc=%u goal (%d,%d,%d) camera (%d,%d,%d) room %d target (%d,%d,%d) room %d\n",
		        (uint32_t)GlobalCounter, x, y, z, camera.pos.x, camera.pos.y, camera.pos.z, (int32_t)camera.pos.room_number,
		        camera.target.x, camera.target.y, camera.target.z, (int32_t)camera.target.room_number);
		fflush(stderr);
	}
	return true;
}

// ---------------------------------------------------------------------------
// TRNG's chunk 0x8046 (docs/trng_savegame_format.md, "Plugin_Camera's chunk"). cbSaveMyData
// (0x10001190): LOCAL (tag 2) its 7-byte struct - axis, distance, divisor (words), the switch
// (a byte) - in a token of 8 bytes, {6, 2, ...}: the eighth byte is the heap's (a realloc), 0 in
// every Windows save at hand; the progressive actions (tag 1) - none, no code makes one: {3, 1, 0};
// GLOBAL (tag 3) its one byte, {3, 3, byte} with the heap's high byte. cbLoadMyData (0x10001340)
// copies the 7 bytes and the byte back.
// ---------------------------------------------------------------------------

bool NGPluginCameraDataWritable() {
	return NGPluginCameraPresent();
}

static void PluginCameraDebugWords(const char* what, const uint16_t* words, int32_t count, bool hub_block) {
	std::vector<NGPluginTokenRef> toks;
	NGPluginParseTokens(words, count, toks);
	fprintf(stderr, "PLUGIN_CAMERA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (const NGPluginTokenRef& t : toks) {
		fprintf(stderr, " {tag %u, %d bytes}", (uint32_t)t.tag, t.bytes);
		if (t.tag == 2 && t.bytes == 8) {
			fprintf(stderr, " axis %d distance %d divisor %d switch %u (byte 8: %u)", (int32_t)(int16_t)t.data[0],
			        (int32_t)(int16_t)t.data[1], (int32_t)(int16_t)t.data[2], (uint32_t)(t.data[3] & 0xff),
			        (uint32_t)(t.data[3] >> 8));
		}
		if (t.tag == 3 && t.bytes == 2) {
			fprintf(stderr, " word %#06x", (uint32_t)t.data[0]);
		}
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

int32_t NGPluginCameraDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGPluginCameraDataWritable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGPluginCameraNumber());
	if (with_local) {
		const std::vector<uint8_t> local = {(uint8_t)((uint16_t)pc_axis & 0xff),     (uint8_t)((uint16_t)pc_axis >> 8),
		                                    (uint8_t)((uint16_t)pc_distance & 0xff), (uint8_t)((uint16_t)pc_distance >> 8),
		                                    (uint8_t)((uint16_t)pc_divisor & 0xff),  (uint8_t)((uint16_t)pc_divisor >> 8),
		                                    pc_on,
		                                    0}; // the heap's byte
		NGPluginAppendToken(w, 2, local);
		w.push_back(3); // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);
		w.push_back(3);
		w.push_back(0); // the struct's byte (cleared at CB_INIT_PROGRAM, 0x10001160), and 0 for the heap's
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (PluginCameraDebug()) {
		PluginCameraDebugWords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		                       (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadPluginCameraData(const uint16_t* words, int32_t count, bool hub_block) {
	if (!NGPluginCameraDataWritable() || count < 1) {
		return false;
	}
	// TRNG hands a chunk to a plugin by its number alone.
	if (words[0] != (uint16_t)NGPluginCameraNumber()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const NGPluginTokenRef* local = nullptr;
	bool global = false;
	for (const NGPluginTokenRef& t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 8) {
				return false; // the plugin's load copies 7 bytes whatever the token holds
			}
			local = &t;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 2) {
				return false;
			}
			global = true; // its byte means nothing to any code of the plugin
			break;
		default:
			return false;
		}
	}
	if (!local && !global) {
		return false;
	}
	if (PluginCameraDebug()) {
		PluginCameraDebugWords("read", words, count, hub_block);
	}
	if (local) {
		pc_axis = (int16_t)local->data[0];
		pc_distance = (int16_t)local->data[1];
		pc_divisor = (int16_t)local->data[2];
		pc_on = (uint8_t)(local->data[3] & 0xff);
		if (!pc_divisor) {
			NGLog(NG_LOG_TYPE_ERROR, "Plugin_Camera: the save's divisor is 0 (the plugin would divide by it) - its camera moves at once");
		}
	}
	NGLog(NG_LOG_TYPE_PRINT, "Plugin_Camera: its data read from chunk 0x8046%s, plugin %u - %s, axis %d, distance %d, divisor %d%s",
	      hub_block ? " (hub block)" : "", (uint32_t)words[0], local ? (pc_on ? "on" : "off") : "GLOBAL only", (int32_t)pc_axis,
	      (int32_t)pc_distance, (int32_t)pc_divisor, local ? "" : " (as the level start left them)");
	return true;
}

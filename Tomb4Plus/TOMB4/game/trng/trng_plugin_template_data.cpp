// The savegame data in TRNG's chunk 0x8046 of the plugins whose data is the Plugin SDK template's
// and nothing else: Plugin_ObjectHelper (log 1113), Plugin_Video (log 1114),
// Plugin_AODfanChocolateFanChronicles (log 1115), Plugin_Blade (log 1116), Plugin_Rollingball (log 1124),
// Plugin_Fog (log 1126), Plugin_MechWarrior (log 1319) and Plugin_SW_Robot (log 1320) - and Plugin_Cleaner's (log
// 1321), the template's too, but with progressive actions in it.
// Read in every build the installed games ship - no source, no .trg:
//
//   Plugin_ObjectHelper    30,720 bytes (md5 7fe56c51..: the Beyond the Basics games, Another Bloody
//                          Christmas, Kitten, Lair of the Monkey King) / Cleopatra's Tomb's 33,792 (md5 da161b50..)
//     CB_INIT_PROGRAM      0x10001cc0 / 0x10002720   memset(the data, 0, 0xfbe)
//     cbSaveMyData         0x10001d10 / 0x10002780
//     cbLoadMyData         0x10001ea0 / 0x10002910
//     cbInitLoadNewLevel   0x10002010 / 0x10002a80   the LOCAL byte 0, the actions none
//     the SDK's empty ret  0x10002480 / 0x10002770
//     GLOBAL byte 0x10008bf8, LOCAL byte 0x10008bf9, actions: count 0x10008bfa, next 0x10008bfe, 100
//     records of 32 bytes from 0x10008c02 (Cleopatra's each 0x10 higher)
//
//   Plugin_Video           27,136 bytes, md5 7d602ff5.. (Lair of the Monkey King, six Beyond the Basics
//                          games) / 27,136 bytes, md5 e1379ef6.. (ten Beyond the Basics games, Kitten, Louvre,
//                          The Cursed Conundrum) / 28,160 bytes, md5 1fd2e8d5.. (Another Bloody Christmas,
//                          Cleopatra's Tomb) and 28f1ce7a.. (Easter Gardens: the same code, 6 header bytes apart)
//     CB_INIT_PROGRAM      0x100010c0 / 0x10001010 / 0x10001140   memset(the data, 0, 0xfbe), then the
//                          plugin's own work, all of it for Windows (log 529): d3dim.dll's 2048 limit lifted
//                          (every build), separate VMode / WMode registry values (all but e1379ef6), DPI
//                          awareness (the 28,160-byte builds)
//     cbSaveMyData         0x10001170 / 0x100010b0 / 0x100011f0
//     cbLoadMyData         0x10001300 / 0x10001240 / 0x10001380
//     cbInitLoadNewLevel   0x10001470 / 0x100013b0 / 0x100014f0
//     the SDK's empty ret  0x10001730 / 0x10001670 / 0x100017b0
//     in every build: GLOBAL byte 0x10007398, LOCAL byte 0x10007399, actions: count 0x1000739a, next
//     0x1000739e, 100 records of 32 bytes from 0x100073a2
//     Its flipeffect, action and condition callbacks are the SDK's "has not been handled" warnings.
//
//   Plugin_AODfanChocolateFanChronicles   29,184 bytes, md5 f3244389.. (Cleopatra's Tomb, Another Bloody
//                          Christmas)
//     CB_INIT_PROGRAM      0x10001040   memset(the data, 0, 0xfbe) and nothing else
//     cbSaveMyData         0x10001070
//     cbLoadMyData         0x10001200
//     cbInitLoadNewLevel   0x10001370   as the others', its registers saved in another order (push ebx /
//                          push edi, no push esi before the LOCAL byte's store) - the second form below
//     the SDK's empty ret  0x10001880 (CB 3, 0x10, 0xa, 0xe)
//     GLOBAL byte 0x100074c8, LOCAL byte 0x100074c9, actions: count 0x100074ca, next 0x100074ce, 100
//     records of 32 bytes from 0x100074d2
//     Its flipeffect, action and condition callbacks are the SDK's "has not been handled" warnings. What
//     it does is give objects to the slots an AssignSlot= names (CB_ASSIGN_SLOT_MINE 0x10001790 fills a
//     table at 0x100073d8, CB_INIT_OBJECTS 0x10001ce0 sets the slots up, with Customize= values at
//     0x10007368) - neither game has an AssignSlot=, Customize= or Parameters= record for it, so in both
//     it does nothing. That state is not saved.
//
//   Plugin_Blade          27,648 bytes, md5 99c4bc26.. (Another Bloody Christmas)
//     CB_INIT_PROGRAM      0x10001010   memset(the data, 0, 0xfbe) and nothing else
//     cbSaveMyData         0x10001040
//     cbLoadMyData         0x100011d0
//     cbInitLoadNewLevel   0x10001340
//     the SDK's empty ret  0x10001600 (CB 3, 0x10, 0xa, 0xe)
//     GLOBAL byte 0x100073b0, LOCAL byte 0x100073b1, actions: count 0x100073b2, next 0x100073b6, 100
//     records of 32 bytes from 0x100073ba
//     Its flipeffect, action and condition callbacks are the SDK's warnings. What it does is
//     CB_INIT_OBJECTS 0x100017d0: CATWALK_BLADE's initialise, control and collision, and its flag word
//     0x368 (trng_blade.cpp - the save bits are the item stream's layout, log 1116). That is not saved
//     here.
//
//   Plugin_Rollingball    41,472 bytes, md5 20e11178.. (Kitten Adventure, number 8 on this disk; TRBiohazard -
//                          one build in both, dated 2017-11-19 there and 2023-09-08 in Kitten's folder)
//     CB_INIT_PROGRAM      0x10001010   memset(the data, 0, 0xfbe) and nothing else
//     cbSaveMyData         0x10001040
//     cbLoadMyData         0x100011d0
//     cbInitLoadNewLevel   0x10001340
//     the SDK's empty ret  0x10001600 (CB 3, 0x10, 0xa, 0xe)
//     GLOBAL byte 0x1000a3e8, LOCAL byte 0x1000a3e9, actions: count 0x1000a3ea, next 0x1000a3ee, 100
//     records of 32 bytes from 0x1000a3f2
//     Its flipeffect, action and condition callbacks are the SDK's warnings. What it does is
//     CB_INIT_OBJECTS 0x10001f90 (a jump to 0x10001f10): CLASSIC_ROLLINGBALL's initialise, control and
//     collision, and its flag word = 0x378 (trng_rollingball.cpp). That is not saved here. Unlike the
//     other four, this build links the SDK's Get() (0x10005ee0) and Find() (0x10006e60) whole, so the
//     actions have two more readers: Get's GET_PROGRESSIVE_ACTION case calls the template's
//     FindFreeProgressive (0x10005df0, the only routine outside the four that writes the count) - but
//     the plugin's enumGET.PROGRESSIVE_ACTION (0x1000eee8) is written once at start-up (0x10003c84)
//     and never read, and its 18 calls of Get() ask GET_LARA, _ITEM, _ITEM_COLL_BOX, _MY_CUSTOMIZE_COMMAND,
//     _SLOT and _ANIMATION only; Find()'s scan of the records (0x10006f37) only reads them. So no action
//     is ever made here either. The original's own Windows saves agree: Kitten's re-saves of log 1123
//     (four savegames) each hold plugin 8 as
//     {3, 2, 0} {3, 1, 0} {3, 3, 0 + heap byte 0x00 / 0xff / 0x0f} {0, 0}.
//
//   Plugin_Fog            27,136 bytes, md5 4ea619e2.. (Easter Gardens)
//     CB_INIT_PROGRAM      0x10001010   memset(the data, 0, 0xfbe), then it rewrites two calls inside
//                          Tomb_NextGeneration.dll (the diary's music fade - log 682; not saved)
//     cbSaveMyData         0x100010a0
//     cbLoadMyData         0x10001230
//     cbInitLoadNewLevel   0x100013a0
//     the SDK's empty ret  0x10001660 (CB 3, 0xa, 0xe, 0xd)
//     GLOBAL byte 0x10007398, LOCAL byte 0x10007399, actions: count 0x1000739a, next 0x1000739e, 100
//     records of 32 bytes from 0x100073a2 - Plugin_Video's addresses, and its size
//     Its flipeffect, action and condition callbacks are the SDK's warnings. Its CB_INIT_LEVEL (0x10001090)
//     stores the fog bulbs' distance into the exe (log 682: polyinsert.cpp's FogBulbMaxDistanceSq) - not
//     saved. No Windows save of Easter Gardens is at hand: the chunk is read from the DLL alone.
//
//   Plugin_MechWarrior    no installed game; the SDK's two builds, with their source: 43,520 bytes, md5 ba496292..
//                          (2016-12-13, "Plugin Setup Files") and 45,056 bytes, md5 e48e642a.. (2017-01-26, "Release")
//     CB_INIT_PROGRAM      0x10001010
//     cbSaveMyData         0x10002df0 in both: the 2016 build calls the SDK's AddNGToken (0x100070a0) for the two bytes,
//                          the 2017 one has it inlined, as the plugins above
//     GLOBAL byte 0x1000a3e8 / LOCAL 0x1000a3e9 / count 0x1000a3ea / next 0x1000a3ee / records 0x1000a3f2 in the 2016
//     build. The source defines both structs empty and makes no action. What it does is trng_mechwarrior.cpp.
//
//   Plugin_SW_Robot       no installed game; the SDK's two builds, with their source: 45,568 bytes, md5 bc448c01..
//                          (2016-12-13, "Plugin Setup Files") and 46,592 bytes, md5 6161cab6.. (2017-01-26, "Release")
//     cbSaveMyData         0x100024e0 in both, in MechWarrior's two forms. The source defines both structs empty and makes no
//                          action. What it does is trng_sw_robot.cpp.
//
//   Plugin_Cleaner        no installed game; the SDK's two builds, with their source: 41,984 bytes, md5 03fb8aeb..
//                          (2016-12-13, "Plugin Setup Files") and 42,496 bytes, md5 73ee466d.. (2017-01-26, "Release")
//     cbSaveMyData         0x10001040 in both, in MechWarrior's two forms. Both structs empty, but its actions are the sparks of
//                          its robot's cables: 32 bytes each, type 1. What it does is trng_cleaner_robot.cpp.
//
// The two bytes are the template's empty StrSavegameGlobalData / StrSavegameLocalData (one byte each in
// MSVC; the action count follows the LOCAL byte at once). Every reference to them and to the actions is
// in the four routines above (no lea-and-offset one either; what follows the records from +0xc8a is the
// template's script-command lists, not saved) - in Rollingball's build also the two SDK routines its
// entry names, which make no action: no code of these plugins gives a byte a value or reads
// one, and none makes an action - CB_PROGR_ACTION_MINE (14) is registered to the SDK's empty `ret`
// (shared with CB_INIT_GAME, CB_CYCLE_BEGIN, CB_INIT_LEVEL but in Fog, and in ObjectHelper, Video and Fog
// CB_INIT_OBJECTS). The load copies a save's
// bytes back, the save writes them again. So the chunk is {3, 2, byte + heap byte} {3, 1, 0}
// {3, 3, byte + heap byte} {0, 0} with both struct bytes 0 in every save play can make - as every Windows
// save at hand has it (ObjectHelper: Another Bloody Christmas, Ashes Beyond Time x2, the Dark Pyramid x4,
// Cleopatra's Tomb; Video: the same and The Cursed Conundrum's shipped save; AODfanChocolateFanChronicles:
// Another Bloody Christmas x2, Cleopatra's Tomb; Blade: Another Bloody Christmas x2; Rollingball: Kitten
// x4; Fog: none at hand; the GLOBAL word's high byte is the heap's: 0x00, 0x09, 0x0f, 0x10, 0x16, 0x1a, 0xb7, 0xff). What ObjectHelper DOES - its services to Plugin_TokyoSU - is
// trng_tokyosu.cpp's.
//
// T4P_DEBUG_OBJECTHELPER_SAVEDATA=1 / T4P_DEBUG_VIDEO_SAVEDATA=1 / T4P_DEBUG_AODFANCHRONICLES_SAVEDATA=1 /
// T4P_DEBUG_BLADE_SAVEDATA=1 / T4P_DEBUG_ROLLINGBALL_SAVEDATA=1 / T4P_DEBUG_FOG_SAVEDATA=1 print each chunk
// written and read.

#include "../../tomb4/pch.h"
#include "trng_plugin_template_data.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll, the token helpers
#include "trng_cleaner_robot.h"
#include "trng_script_parser.h"

#include <vector>

namespace {

struct TemplatePlugin {
	const char *dll;          // the file TRNG loads
	const char *name;         // the log lines' prefix
	bool (*debug)();          // its T4P_DEBUG_..._SAVEDATA switch (T4P_GETENV caches per call site: one each)
	const char *debug_tag;
	uint32_t sizes[2];        // the builds read
	int32_t known;            // -1 unread, 0 absent / disabled / another build, 1 one of the builds read
	int32_t (*write_actions)(std::vector<uint16_t> &) = nullptr;   // the progressive actions it makes, 32 bytes each: how many
	bool (*read_actions)(const uint16_t *, int32_t) = nullptr;
};

bool ObjectHelperDebug() {
	return T4P_GETENV("T4P_DEBUG_OBJECTHELPER_SAVEDATA") != NULL;
}

bool VideoDebug() {
	return T4P_GETENV("T4P_DEBUG_VIDEO_SAVEDATA") != NULL;
}

bool AODfanChroniclesDebug() {
	return T4P_GETENV("T4P_DEBUG_AODFANCHRONICLES_SAVEDATA") != NULL;
}

bool BladeDebug() {
	return T4P_GETENV("T4P_DEBUG_BLADE_SAVEDATA") != NULL;
}

bool RollingballDebug() {
	return T4P_GETENV("T4P_DEBUG_ROLLINGBALL_SAVEDATA") != NULL;
}

bool FogDebug() {
	return T4P_GETENV("T4P_DEBUG_FOG_SAVEDATA") != NULL;
}

bool MechWarriorDebug() {
	return T4P_GETENV("T4P_DEBUG_MECHWARRIOR_SAVEDATA") != NULL;
}

bool SwRobotDebug() {
	return T4P_GETENV("T4P_DEBUG_SW_ROBOT_SAVEDATA") != NULL;
}

bool CleanerDebug() {
	return T4P_GETENV("T4P_DEBUG_CLEANER_SAVEDATA") != NULL;
}

TemplatePlugin tpl_objecthelper = {"Plugin_ObjectHelper.dll", "ObjectHelper", ObjectHelperDebug, "OBJECTHELPER_SAVEDATA",
                                   {30720, 33792}, -1};
TemplatePlugin tpl_video = {"Plugin_Video.dll", "Video", VideoDebug, "VIDEO_SAVEDATA", {27136, 28160}, -1};
TemplatePlugin tpl_aodfanchronicles = {"Plugin_AODfanChocolateFanChronicles.dll", "AODfanChocolateFanChronicles",
                                       AODfanChroniclesDebug, "AODFANCHRONICLES_SAVEDATA", {29184, 0}, -1};
TemplatePlugin tpl_blade = {"Plugin_Blade.dll", "Blade", BladeDebug, "BLADE_SAVEDATA", {27648, 0}, -1};
TemplatePlugin tpl_rollingball = {"Plugin_Rollingball.dll", "Rollingball", RollingballDebug, "ROLLINGBALL_SAVEDATA",
                                  {41472, 0}, -1};
TemplatePlugin tpl_fog = {"Plugin_Fog.dll", "Fog", FogDebug, "FOG_SAVEDATA", {27136, 0}, -1};
TemplatePlugin tpl_mechwarrior = {"Plugin_MechWarrior.dll", "MechWarrior", MechWarriorDebug, "MECHWARRIOR_SAVEDATA", {43520, 45056}, -1};
TemplatePlugin tpl_sw_robot = {"Plugin_SW_Robot.dll", "SW_Robot", SwRobotDebug, "SW_ROBOT_SAVEDATA", {45568, 46592}, -1};
TemplatePlugin tpl_cleaner = {"Plugin_Cleaner.dll", "Cleaner", CleanerDebug, "CLEANER_SAVEDATA", {41984, 42496}, -1, NGCleanerWriteSparks, NGCleanerReadSparks};

int32_t TemplateNumber(const TemplatePlugin &p) {
	return NGTrngPluginNumber(p.dll);
}

// The one place the pattern is in the DLL, or -1 (none, or more than one); -1 in the pattern matches
// any byte (an absolute address).
int64_t TemplateFindOnce(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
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

// The 32-bit operand at a found piece's offset (save_actions' count lies just past its pattern).
uint32_t TemplateAddress(const std::vector<uint8_t> &dll, int64_t at, int32_t offset) {
	const size_t i = (size_t)at + (size_t)offset;
	if (i + 4 > dll.size()) {
		return 0;
	}
	return (uint32_t)dll[i] | ((uint32_t)dll[i + 1] << 8) | ((uint32_t)dll[i + 2] << 16) | ((uint32_t)dll[i + 3] << 24);
}

bool TemplateWritable(TemplatePlugin &p) {
	if (p.known >= 0) {
		return p.known > 0;
	}
	p.known = 0;
	if (!ng_script_is_trng || TemplateNumber(p) <= 0) {
		return false;
	}
	// cbSaveMyData's LOCAL token: mov dword [eax+2],00020003h; mov dl,[LOCAL]; mov [eax+6],dl.
	static const int16_t save_local[] = {0xC7, 0x40, 0x02, 0x03, 0x00, 0x02, 0x00, 0x8A, 0x15, -1, -1, -1, -1, 0x88, 0x50, 0x06};
	// Its actions: push <records>; push 20h; push edx; push 1; mov [next],0; mov [count],edx.
	static const int16_t save_actions[] = {0x68, -1,   -1,   -1, -1, 0x6A, 0x20, 0x52, 0x6A, 0x01, 0xC7,
	                                       0x05, -1,   -1,   -1, -1, 0x00, 0x00, 0x00, 0x00, 0x89, 0x15};
	// Its GLOBAL token: mov dword [eax+esi*2],00030003h; mov dl,[GLOBAL]; mov [eax+esi*2+4],dl; add esi,3.
	static const int16_t save_global[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, -1,
	                                      -1,   -1,   -1,   0x88, 0x54, 0x70, 0x04, 0x83, 0xC6, 0x03};
	// The same two where AddNGToken is called, not inlined (MechWarrior's older build): push <the byte>; push its size 1;
	// push NO_ARRAY; push <tag>; call.
	static const int16_t save_local_b[] = {0x68, -1, -1, -1, -1, 0x56, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02, 0xE8};
	static const int16_t save_global_b[] = {0x68, -1, -1, -1, -1, 0x6A, 0x01, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x03, 0xE8};
	// cbLoadMyData's three cases: GLOBAL byte, LOCAL byte, the records (count << 5 bytes).
	static const int16_t load[] = {0x0F, 0xB7, 0x0C, 0x46, 0x49, 0x74, 0x2B, 0x49, 0x74, 0x15, 0x49, 0x75, 0x4B, 0x8A, 0x44,
	                               0x46, 0x02, 0x03, 0xFA, 0xA2, -1,   -1,   -1,   -1,   0x89, 0x7D, 0xFC, 0x8B, 0xD7, 0xEB,
	                               0xB6, 0x8A, 0x4C, 0x46, 0x02, 0x03, 0xFA, 0x88, 0x0D, -1,   -1,   -1,   -1,   0x89, 0x7D,
	                               0xFC, 0x8B, 0xD7, 0xEB, 0xA3, 0x0F, 0xB7, 0x5C, 0x46, 0x02, 0x8B, 0xD3, 0xC1, 0xE2, 0x05};
	// cbInitLoadNewLevel: mov eax,[count]; push ebx; xor ebx,ebx; push esi; push edi; mov [LOCAL],bl - or,
	// in AODfanChocolateFanChronicles, the same without the push esi (it comes after the store).
	static const int16_t init_level[] = {0xA1, -1, -1, -1, -1, 0x53, 0x33, 0xDB, 0x56, 0x57, 0x88, 0x1D, -1, -1, -1, -1};
	static const int16_t init_level_b[] = {0xA1, -1, -1, -1, -1, 0x53, 0x33, 0xDB, 0x57, 0x88, 0x1D, -1, -1, -1, -1};
	// CB_INIT_PROGRAM: push 0FBEh; push 0; push <the data>.
	static const int16_t init_program[] = {0x68, 0xBE, 0x0F, 0x00, 0x00, 0x6A, 0x00, 0x68, -1, -1, -1, -1};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(p.dll, dll);
	// "No code gives the bytes a value" was read in these builds only - another with the same save code
	// could use them.
	known = known && (dll.size() == p.sizes[0] || dll.size() == p.sizes[1]);
	int64_t at[6] = {-1, -1, -1, -1, -1, -1};
	int32_t init_level_local = 12; // where init_level's LOCAL operand lies in the form found
	int32_t save_operand = 9;      // and the byte's in the two save pieces
	if (known) {
		at[0] = TemplateFindOnce(dll, save_local, sizeof(save_local) / 2);
		at[1] = TemplateFindOnce(dll, save_actions, sizeof(save_actions) / 2);
		at[2] = TemplateFindOnce(dll, save_global, sizeof(save_global) / 2);
		if (at[0] < 0 && at[2] < 0) {
			at[0] = TemplateFindOnce(dll, save_local_b, sizeof(save_local_b) / 2);
			at[2] = TemplateFindOnce(dll, save_global_b, sizeof(save_global_b) / 2);
			save_operand = 1;
		}
		at[3] = TemplateFindOnce(dll, load, sizeof(load) / 2);
		at[4] = TemplateFindOnce(dll, init_level, sizeof(init_level) / 2);
		const int64_t at_b = TemplateFindOnce(dll, init_level_b, sizeof(init_level_b) / 2);
		if (at[4] < 0 && at_b >= 0) {
			at[4] = at_b;
			init_level_local = 11;
		} else if (at_b >= 0) {
			at[4] = -1; // both forms: not a build read
		}
		at[5] = TemplateFindOnce(dll, init_program, sizeof(init_program) / 2);
		for (int64_t a : at) {
			known = known && a >= 0;
		}
	}
	if (known) {
		// The six pieces address ONE template struct, the two save structs one byte each: GLOBAL at the
		// data's start, LOCAL after it, then the action count, the next index and the records.
		const uint32_t global = TemplateAddress(dll, at[5], 8);
		known = TemplateAddress(dll, at[2], save_operand) == global && TemplateAddress(dll, at[3], 20) == global &&
		        TemplateAddress(dll, at[0], save_operand) == global + 1 && TemplateAddress(dll, at[3], 39) == global + 1 &&
		        TemplateAddress(dll, at[4], init_level_local) == global + 1 && TemplateAddress(dll, at[4], 1) == global + 2 &&
		        TemplateAddress(dll, at[1], 22) == global + 2 && TemplateAddress(dll, at[1], 12) == global + 6 &&
		        TemplateAddress(dll, at[1], 1) == global + 10;
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "%s: %s is a build the port has not read - its chunk 0x8046 is left out", p.name,
		      p.dll);
		return false;
	}
	p.known = 1;
	NGLog(NG_LOG_TYPE_PRINT,
	      "%s: savegame data in TRNG's chunk 0x8046 as plugin %d (two one-byte structs no code of the plugin uses, %s)",
	      p.name, TemplateNumber(p), p.write_actions ? "its progressive actions" : "no progressive action");
	return true;
}

void TemplateDebugWords(const TemplatePlugin &p, const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	std::vector<NGPluginTokenRef> toks;
	NGPluginParseTokens(words, count, toks);
	fprintf(stderr, "%s: %s plugin %u%s, %d words:", p.debug_tag, what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (const NGPluginTokenRef &t : toks) {
		fprintf(stderr, " {tag %u, %d bytes%s", (uint32_t)t.tag, t.bytes, t.bytes == 2 ? "" : "}");
		if (t.bytes == 2) {
			fprintf(stderr, ": 0x%04x}", (uint32_t)t.data[0]);
		}
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

int32_t TemplateDataWords(TemplatePlugin &p, uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!TemplateWritable(p)) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)TemplateNumber(p));
	if (with_local) {
		w.push_back(3); // LOCAL: its byte, 0 (only cbInitLoadNewLevel and a load set it), and 0 for the heap's
		w.push_back(2);
		w.push_back(0);
		std::vector<uint16_t> actions;
		const int32_t n = p.write_actions ? p.write_actions(actions) : 0;
		w.push_back((uint16_t)(3 + actions.size())); // the progressive actions: how many (none but Cleaner's), and they
		w.push_back(1);
		w.push_back((uint16_t)n);
		w.insert(w.end(), actions.begin(), actions.end());
	}
	if (with_global) {
		w.push_back(3); // GLOBAL: its byte, 0 (only CB_INIT_PROGRAM and a load set it), and 0 for the heap's
		w.push_back(3);
		w.push_back(0);
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (p.debug()) {
		TemplateDebugWords(p, with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		                   (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool TemplateRead(TemplatePlugin &p, const uint16_t *words, int32_t count, bool hub_block) {
	if (!TemplateWritable(p) || count < 1) {
		return false;
	}
	// TRNG hands a chunk to a plugin by its number alone.
	if (words[0] != (uint16_t)TemplateNumber(p)) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	int32_t local = -1;  // the struct bytes (the token's low byte), -1 when the chunk has none
	int32_t global = -1;
	const uint16_t *actions = nullptr;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 2) {
				return false; // the plugin writes its one byte in a one-word token
			}
			local = t.data[0] & 0xff;
			break;
		case 1:
			if (p.read_actions) {
				if (t.bytes < 2 || t.bytes != 2 + 32 * (int32_t)t.data[0]) {
					return false;
				}
				actions = t.data;
			} else if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 2) {
				return false;
			}
			global = t.data[0] & 0xff;
			break;
		default:
			return false;
		}
	}
	if (local < 0 && global < 0) {
		return false;
	}
	if (actions && !p.read_actions(actions + 1, actions[0])) {
		return false;
	}
	if (p.debug()) {
		TemplateDebugWords(p, "read", words, count, hub_block);
	}
	// Nothing else to apply: the plugin's load would copy the two bytes and its next save write them back,
	// and no code reads them. Play makes them 0; a save holding another value is named, and not kept.
	if (local > 0 || global > 0) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "%s: chunk 0x8046%s, plugin %u, holds LOCAL byte %d, GLOBAL byte %d - no code of the plugin reads them or makes "
		      "anything but 0; the port writes 0",
		      p.name, hub_block ? " (hub block)" : "", (uint32_t)words[0], local, global);
	}
	NGLog(NG_LOG_TYPE_PRINT, "%s: its data read from chunk 0x8046%s, plugin %u (%s)", p.name, hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], local >= 0 ? (global >= 0 ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

} // namespace

int32_t NGObjectHelperNumber() {
	return TemplateNumber(tpl_objecthelper);
}

bool NGObjectHelperDataWritable() {
	return TemplateWritable(tpl_objecthelper);
}

int32_t NGObjectHelperDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_objecthelper, out, max_words, with_local, with_global);
}

bool NGReadObjectHelperData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_objecthelper, words, count, hub_block);
}

int32_t NGVideoNumber() {
	return TemplateNumber(tpl_video);
}

bool NGVideoDataWritable() {
	return TemplateWritable(tpl_video);
}

int32_t NGVideoDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_video, out, max_words, with_local, with_global);
}

bool NGReadVideoData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_video, words, count, hub_block);
}

int32_t NGAODfanChroniclesNumber() {
	return TemplateNumber(tpl_aodfanchronicles);
}

bool NGAODfanChroniclesDataWritable() {
	return TemplateWritable(tpl_aodfanchronicles);
}

int32_t NGAODfanChroniclesDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_aodfanchronicles, out, max_words, with_local, with_global);
}

bool NGReadAODfanChroniclesData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_aodfanchronicles, words, count, hub_block);
}

int32_t NGBladeNumber() {
	return TemplateNumber(tpl_blade);
}

bool NGBladeDataWritable() {
	return TemplateWritable(tpl_blade);
}

int32_t NGBladeDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_blade, out, max_words, with_local, with_global);
}

bool NGReadBladeData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_blade, words, count, hub_block);
}

int32_t NGRollingballNumber() {
	return TemplateNumber(tpl_rollingball);
}

bool NGRollingballDataWritable() {
	return TemplateWritable(tpl_rollingball);
}

int32_t NGRollingballDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_rollingball, out, max_words, with_local, with_global);
}

bool NGReadRollingballData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_rollingball, words, count, hub_block);
}

int32_t NGFogNumber() {
	return TemplateNumber(tpl_fog);
}

bool NGFogDataWritable() {
	return TemplateWritable(tpl_fog);
}

int32_t NGFogDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_fog, out, max_words, with_local, with_global);
}

bool NGReadFogData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_fog, words, count, hub_block);
}

int32_t NGMechWarriorNumber() {
	return TemplateNumber(tpl_mechwarrior);
}

bool NGMechWarriorDataWritable() {
	return TemplateWritable(tpl_mechwarrior);
}

int32_t NGMechWarriorDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_mechwarrior, out, max_words, with_local, with_global);
}

bool NGReadMechWarriorData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_mechwarrior, words, count, hub_block);
}

int32_t NGSwRobotNumber() {
	return TemplateNumber(tpl_sw_robot);
}

bool NGSwRobotDataWritable() {
	return TemplateWritable(tpl_sw_robot);
}

int32_t NGSwRobotDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_sw_robot, out, max_words, with_local, with_global);
}

bool NGReadSwRobotData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_sw_robot, words, count, hub_block);
}

int32_t NGCleanerNumber() {
	return TemplateNumber(tpl_cleaner);
}

bool NGCleanerDataWritable() {
	return TemplateWritable(tpl_cleaner);
}

int32_t NGCleanerDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	return TemplateDataWords(tpl_cleaner, out, max_words, with_local, with_global);
}

bool NGReadCleanerData(const uint16_t *words, int32_t count, bool hub_block) {
	return TemplateRead(tpl_cleaner, words, count, hub_block);
}

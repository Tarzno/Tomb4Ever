#pragma once
// Tomb4Plus port of Plugin_ParticleSystem (log 790).
//
// This header stands where the plugin's StdAfx.h, definitions/*.h and
// trng/trng.h stood. The plugin reaches tomb4 through raw exe addresses
// (`#define items (*(Tr4ItemInfo**)(0x7FE16C))`) and through structures in the
// exe's 32-bit layout; the engine has the same routines and globals under the
// decompilation's names, so most of the plugin's code compiles against them
// once its type names are mapped. What differs is noted where it differs.
#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <limits>
#include <type_traits>
#include <vector>

#include "../../../tomb4/pch.h"
#include "../../../global/types.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/3dmath.h"
#include "../../../specific/output.h"
#include "../../../specific/file.h"
#include "../../../specific/gamemain.h"
#include "../../../specific/polyinsert.h"
#include "../../../specific/specificfx.h"
#include "../../../specific/drawroom.h"
#include "../../../specific/lighting.h"
#include "../../../specific/function_table.h"
#include "../../control.h"
#include "../../draw.h"
#include "../../items.h"
#include "../../objects.h"
#include "../../lara.h"
#include "../../lara_states.h"
#include "../../sphere.h"
#include "../../effect2.h"
#include "../../effects.h"
#include "../../tomb4fx.h"
#include "../../debris.h"
#include "../../sound.h"
#include "../../text.h"
#include "../../gameflow.h"
#include "../../delstuff.h"
#include "../../camera.h"
#include "../../collide.h"
#include "../../traps.h"
#include "../../../specific/platform.h"
#include "../trng.h"
#include "../trng_extra_state.h"
#include "../trng_triggergroup.h"
#include "../trng_script_parser.h"
#include "ps_slots.h"

// ---- the plugin's basic types. `ulong` is 32 bits in its build (MSVC) and
// its hash arithmetic wraps at 32 bits.
typedef unsigned char uchar;
typedef unsigned short ushort;
typedef uint32_t ulong;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef uint8_t BYTE;

// ---- structure names
typedef ITEM_INFO Tr4ItemInfo;
typedef ITEM_INFO StrItemTr4;
typedef FLOOR_INFO Tr4FloorInfo;
typedef OBJECT_INFO Tr4ObjectInfo;
typedef ROOM_INFO Tr4RoomInfo;
typedef SHATTER_ITEM Tr4ShatterItem;
typedef SPHERE MeshSphere;
typedef SPRITESTRUCT SpriteStruct;
typedef TEXTURESTRUCT TextureStruct;
typedef GFXTLVERTEX D3DTLVERTEX;
typedef MESH_DATA Tr4MeshData;
typedef PHD_VECTOR StrTripla;
typedef PHD_VECTOR StrMovePosition;

// The plugin's phd_vector has a constructor; PHD_VECTOR is its layout.
struct phd_vector {
	int x, y, z;
	phd_vector() : x(0), y(0), z(0) {}
	phd_vector(int a, int b, int c) : x(a), y(b), z(c) {}
};

// ---- constants (definitions/constants_mine.h, macros_mine.h)
#define RGBA(r, g, b, a) ((b) | ((g) << 8) | ((r) << 16) | ((a) << 24))
#define MAX_SPRITEPARTS 4096
#define MAX_MESHPARTS 1024
#define MAX_PARTGROUPS 1024
#define MAX_MODULES 1024
#define MAX_MESHES_OBJ 32
#define MAX_FUNCREFS 1024
#define MAX_LEVEL_SCRIPTS 64
#define MAX_DRAWDIST 20480
#define HALF_ANGLE 32768
#define SIN_PI_6 0.5f
#define COS_PI_6 0.86602540378f
#ifndef NO_MESH
#define NO_MESH (char(-1))
#endif
#define CUST_LEVEL_SCRIPTS 1
#define CUST_SCRIPT_INTEGRITY 2

// ---- names that differ
#define rooms room
#define lara_info lara

// ---- TRNG services the plugin calls through its SDK (trng/trng.cpp)
static inline int FromNgleIndexToTomb4Index(int ngle_index) {
	return NGScriptItemIndex(ngle_index);
}
static inline int PerformTriggerGroup(int id) {
	return NGTriggerGroupFunction((uint32_t)id, TRIGGER_GROUP_EXECUTION_MULTIPLE) ? 1 : 0;
}

// ---- what the plugin keeps in its own main file / TRNG's memory
namespace PSPort
{
	// StrMyData::Save::Global::gameTick - saved with the game.
	extern uint32_t gameTick;

	// Customize=CUST_SCRIPT_INTEGRITY, as the plugin's main file holds it.
	extern bool GlobalScriptIntegrityDefined, GlobalScriptIntegrity, LocalScriptIntegrityDefined, LocalScriptIntegrity;

	// TRNG's variables in the layout the plugin's Lua wrapper reads
	// (StrBaseVarAll: Globals = numeric block, four 80-character texts, the
	// store block, last input, Current Value, the big text; Locals = numeric
	// block). The engine keeps them as separate values, so the wrapper works
	// on a copy: TrngVarsLoad() fills it, TrngVarsStore() writes it back.
	struct NumBlock {
		union {
			int VetNumeriLong[4];
			short VetNumeriShort[8];
			uint8_t VetNumeriByte[16];
		};
	};
	struct Text80 {
		char Text[80];
	};
	struct TrngVars {
		struct {
			NumBlock NumWar;
			Text80 VetTextVar[4];
			union {
				int VetStoreLong[16];
				short VetStoreShort[32];
				uint8_t VetStoreByte[64];
			};
			char LastInputText[80];
			int LastInputNumber;
			int CurrentValue;
			char TextBig[320];
		} Globals;
		NumBlock Locals;
	};
	TrngVars* TrngVarsLoad();
	void TrngVarsStore();
}

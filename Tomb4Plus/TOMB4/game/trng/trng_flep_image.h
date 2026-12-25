#pragma once
#include <stdint.h>
#include <stddef.h>

// The FLEP-patched tomb4.exe a game runs with, as a read-only image addressed
// by VIRTUAL ADDRESS. Nothing here is executed: the detectors in
// trng_flep_patches.cpp read it to learn which patches the author chose and
// with which parameters, and the engine then does the same thing natively.
//
// Two carriers exist:
//  * patches.bin - a pre-patched exe image shipped by the game. Exe code and
//    data sit at VA - 0x400000; the FLEP patch area (VA 0x800000..0x914000) at
//    VA - 0x750000.
//  * patches.fpd - Plugin_FlexiblePatcher's selection file. The plugin applies
//    its patches at load (`ApplyPatches`), so the image is SYNTHESISED here the
//    same way: the game's own tomb4.exe mapped at its section VAs, then every
//    selected patch's code bytes and parameter bytes copied in, in patch
//    order. The patch tables are read out of Plugin_FlexiblePatcher.dll, whose
//    `ApplyPatches` names each one as an instruction operand - the DLL every
//    such game must ship, and whose version always matches its own .fpd.
//    tools/fpd_patches.py is the offline twin of this loader.
//  * the game's own exe - patches written straight into it. Mapped at its
//    section VAs. Two kinds:
//    - an exe FLEP patched in place: it has a `.flep` section at VA
//      0x814000..0x914000, the patch area's own addresses, and the game ships
//      no patches.bin (TRBiohazard, TR Requiem, Shadow of Darkness). Read
//      AUTOMATICALLY when neither patches.bin nor patches.fpd exists (log 738).
//    - an exe patched by other tools, with the patch code in caves of its own
//      (The Quest of Gold: `.yiff` at VA 0xC13000). OPT-IN through the
//      manifest's `flep_exe_file`, because the engine cannot guess the exe's
//      name and other games carry patches this way that their manifests were
//      never checked against (docs/quest-of-gold-patches.md).
enum NG_FLEP_IMAGE_SOURCE {
	NG_FLEP_IMAGE_NONE,
	NG_FLEP_IMAGE_PATCHES_BIN,
	NG_FLEP_IMAGE_FPD,
	NG_FLEP_IMAGE_EXE,
};

struct NG_FLEP_IMAGE {
	NG_FLEP_IMAGE_SOURCE source;
	uint8_t *data;   // whole buffer - also what the signature searches scan
	size_t size;

	// patches.fpd only: the plugin version and which FLEP patches are on.
	// The plugin's own C hooks test this map at runtime (`pPatchMap[N]`), so
	// behaviour that never shows in the image is keyed on it.
	uint16_t fpd_version;
	int32_t fpd_patch_count;
	uint8_t *fpd_selected;

	// `n` bytes at virtual address `va`, or NULL when they are not all inside
	// the image.
	const uint8_t *At(uint32_t va, size_t n) const;
};

// Loads the manifest's `flep_exe_file` if it names one, else patches.bin, else
// synthesises the image from patches.fpd, else maps a tomb4.exe that has a
// `.flep` section - all from the current game folder. Returns false (source
// NONE) when the game carries none of them or the .fpd cannot be applied; the
// reason is logged.
bool NGLoadFlepImage(NG_FLEP_IMAGE *image);
// The game folder's own tomb4.exe mapped as an image (source EXE), for a game
// that has NO FLEP image at all (no patches.bin, no patches.fpd, no `.flep`
// section): its exe can still be hand-patched. Silent when there is no such
// file. Only patches that are safe to read by address there use it - see the
// callers.
bool NGLoadGameExeImage(NG_FLEP_IMAGE *image);
void NGFreeFlepImage(NG_FLEP_IMAGE *image);

// A plugin that pokes a FLOAT into tomb4.exe does it as `fld dword [k]; fstp
// dword [exe_va]` (D9 05 k / D9 1D exe_va). Finds that pair in the game
// folder's `dll_name` and returns the constant at k. False when the DLL is
// missing or carries no such store. (Plugin_Fog: Val_FloatMaxDistanceFogBulb.)
bool NGReadPluginFloatStore(const char *dll_name, uint32_t exe_va, float *out);

// The two addresses TRNG stores in a "timer shown" progressive-action record
// (type 0x30, +8): its own placeholder texts "#0073" (global timer) and "#0033"
// (local timer). They are operands of the record's creator and differ per DLL
// build - 0x1015a3e0/e8 in both 1.3.0.7 builds, 0x101374e0/e8 in TR Requiem's
// 1.2.2.7, 0x101130e8/f0 in Coyote Creek 2's 1.2.2.6 - so they are read out of
// the game folder's own Tomb_NextGeneration.dll. False when the DLL is missing
// or the creator is not found.
bool NGReadTrngTimerTextPointers(uint32_t *global_va, uint32_t *local_va);

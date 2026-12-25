#include "../../tomb4/pch.h"
#include "../mod_config.h"
#include "../../game/savegame.h"
#include "../../game/gameflow.h"
#include "../../specific/audio.h"
#include "../../game/trng/trng_flep_patches.h"

void T4PTriggerSecret(int32_t secret_number) {
	if (!(savegame.Level.Secrets & 1 << secret_number)) {
		MOD_LEVEL_AUDIO_INFO *mod_audio_info = get_game_mod_level_audio_info(gfCurrentLevel);

		if (mod_audio_info->secret_track >= 0) {
			// The exe's own track where a game changed it (0x44AACB; log 745).
			S_CDPlay(NGFlepExePatches()->secret_track != 5 ? NGFlepExePatches()->secret_track : mod_audio_info->secret_track, 0);
		}
		savegame.Level.Secrets |= 1 << secret_number;
		savegame.Game.Secrets++;
	}
}

// TRNG's flipeffect 404 (Tomb_NextGeneration.dll 0x100a8157, log 810). Unlike
// the exe's floordata case above (0x44AAAF, a BYTE test, so a number from 8
// counts every time), the DLL reads and writes the mask as a WORD at
// Level.Secrets - the low byte is the exe's mask, the high byte is
// Level.HealthUsed, which nothing in the TRNG-patched exe writes. `shl edx,cl`
// then `mov word,dx`: numbers 0..15 are remembered, 16..31 give a zero bit and
// count on every pass, as in the original. The track is the DLL's literal 5,
// not the exe operand a FLEP game may have changed.
void T4PTriggerSecretWide(int32_t secret_number) {
	uint16_t bit = (uint16_t)(1u << (secret_number & 31));
	uint16_t mask = (uint16_t)(savegame.Level.Secrets | (savegame.Level.HealthUsed << 8));

	if (mask & bit)
		return;
	MOD_LEVEL_AUDIO_INFO *mod_audio_info = get_game_mod_level_audio_info(gfCurrentLevel);
	if (mod_audio_info->secret_track >= 0)
		S_CDPlay(mod_audio_info->secret_track, 0);
	mask |= bit;
	savegame.Level.Secrets = (uint8_t)(mask & 0xff);
	savegame.Level.HealthUsed = (uint8_t)(mask >> 8);
	savegame.Game.Secrets++;
}

#include "../tomb4/pch.h"
#include "sound.h"
#include "../specific/3dmath.h"
#include "../specific/dxsound.h"
#include "../specific/function_stubs.h"
#include "camera.h"
#include "gameflow.h"
#include "control.h"
#include "trng/trng_flep_patches.h"

SAMPLE_INFO* sample_infos;
SoundSlot LaSlot[32];
int16_t* sample_lut;
int32_t sample_lut_size;
int32_t sample_info_count;
bool sound_active = false;

void GetPanVolume(SoundSlot* slot) {
	int32_t dx, dy, dz, radius, distance, nPan, nVolume;

	if (slot->distance || slot->pos.x || slot->pos.y || slot->pos.z) {
		dx = slot->pos.x - camera.pos.x;
		dy = slot->pos.y - camera.pos.y;
		dz = slot->pos.z - camera.pos.z;
		// FLEP "Fix sound radius bug" (0x45EA0C, log 742): one block more, the
		// radius SoundEffect starts the sound with.
		radius = (sample_infos[slot->nSampleInfo].radius + (NGFlepExePatches()->sound_radius_fix ? 1 : 0)) << 10;

		if (dx < -radius || dx > radius || dy < -radius || dy > radius || dz < -radius || dz > radius) {
			slot->distance = 0;
			slot->nPan = 0;
			slot->nVolume = 0;
		} else {
			// The squares - the radius's too - and both tests are UNSIGNED in the exe (0x45EA73 `jbe`, 0x45EA87 `jae`), as in
			// SoundEffect. Until log 1083 they were int here: see there.
			const uint32_t square = (uint32_t)dx * (uint32_t)dx + (uint32_t)dy * (uint32_t)dy + (uint32_t)dz * (uint32_t)dz;

			if (square <= (uint32_t)radius * (uint32_t)radius) {
				if (square >= 0x100000)
					distance = phd_sqrt(square) - BLOCK_SIZE;
				else
					distance = 0;

				nPan = (CamRot.y << 4) + phd_atan(dz, dx);
				nVolume = slot->OrigVolume;

				if (distance)
					nVolume = (nVolume * ((BLOCK_SIZE * 4) - (phd_sin(int32_t(((uint32_t)distance << W2V_SHIFT) / (uint32_t)radius)) >> 2))) >> 12;   // `div` (0x45EAD3)

				if (nVolume > 0) {
					if (nVolume > 0x7FFF)
						nVolume = 0x7FFF;

					slot->nVolume = nVolume;
					slot->nPan = nPan & 0xFFFF;   // the low word, as the exe (0x45EB1B; read only as an int16)
					slot->distance = distance;
				} else {
					slot->distance = 0;
					slot->nPan = 0;
					slot->nVolume = 0;
				}
			} else {
				slot->distance = 0;
				slot->nPan = 0;
				slot->nVolume = 0;
			}
		}
	}
}

// Is the given soundmap SFX audible right now? The per-voice bookkeeping
// (LaSlot[].nSampleInfo, a sample_infos index) identifies WHICH effect a voice
// carries - the same range test StopSoundEffect uses - and the platform check
// confirms the voice is still live. TRNG condition 85 ("Sound. The <#>Sfx
// Sound effect is playing") is the consumer; it passes the SOUNDMAP id, which
// never matches the raw wave-sample numbers the mixer tracks, so comparing at
// the mixer layer was structurally wrong.
bool SoundEffectIsPlaying(int32_t sfx) {
	if (!sound_active || sfx < 0 || sfx >= sample_lut_size) {
		return false;
	}

	int32_t lut = sample_lut[sfx];
	if (lut < 0) {
		return false;
	}

	int32_t count = (sample_infos[lut].flags >> 2) & 0xF;
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (LaSlot[i].nSampleInfo >= lut && LaSlot[i].nSampleInfo < lut + count) {
			if (S_SoundSampleIsPlayingOnChannel(i)) {
				return true;
			}
		}
	}

	return false;
}

// Once a frame, after the sounds of the frame are started (the exe's 0x45EB40, which SoundEffects jumps to): a one-shot that
// has ended frees its slot, one still playing follows its source (GetPanVolume); a looped sound that nothing kept alive this
// frame (its volume left at 0) is stopped, one that was is set to what SoundEffect left in its slot, and its volume put to 0.
void SOUND_EndScene() {
	SoundSlot* slot;

	if (!sound_active)
		return;

	for (int32_t i = 0; i < MAX_VOICES; i++) {
		slot = &LaSlot[i];

		if (slot->nSampleInfo < 0)
			continue;

		if ((sample_infos[slot->nSampleInfo].flags & 3) != 3) {
			if (!S_SoundSampleIsPlayingOnChannel(i))
				slot->nSampleInfo = -1;
			else {
				GetPanVolume(slot);
				S_SoundSetPanAndVolume(i, (int16_t)slot->nPan, (uint16_t)slot->nVolume);
			}
		} else {
			if (!slot->nVolume) {
				S_SoundStopSample(i);
				slot->nSampleInfo = -1;
			} else {
				S_SoundSetPanAndVolume(i, (int16_t)slot->nPan, (uint16_t)slot->nVolume);
				S_SoundSetPitch(i, slot->nPitch);
				slot->nVolume = 0;
			}
		}
	}
}

void StopSoundEffect(int32_t sfx) {
	int32_t lut;

	// A sound id from a script or a plugin record is not a checked index (the
	// exe has no test either; its table is simply followed by other data).
	if (sound_active && sfx >= 0 && sfx < sample_lut_size) {
		lut = sample_lut[sfx];

		// A sound the level has no sample for (-1, or -2 once SoundEffect has met it) has no voice. The exe (0x45EBF0) reads
		// the record before the table for it and stops the free voices that record's count happens to cover; here nothing
		// is read and nothing stopped (log 1089).
		if (lut < 0)
			return;

		for (int32_t i = 0; i < MAX_VOICES; i++) {
			if (LaSlot[i].nSampleInfo >= lut && LaSlot[i].nSampleInfo < (lut + ((sample_infos[lut].flags >> 2) & 0xF))) {
				S_SoundStopSample(i);
				LaSlot[i].nSampleInfo = -1;
			}
		}
	}
}

// TRNG's FermaSoundEffect (Tomb_NextGeneration.dll 1.3.0.7 0x1004a4fb, its voice search 0x1004a46b; the same in 89e32926;
// Coyote Creek 2's build 0x1003a8a9, Requiem's 0x1004284e): the FIRST voice whose sample info is the sound's own
// (`sample_lut[sfx]`) is stopped and freed - one voice, and no other sound-info entry, where the exe's StopSoundEffect above
// stops every voice on the entries from `lut` to `lut` + the entry's variant count, which are other sounds' entries. TRNG
// calls it at a lift's arrival (log 1158) and when a flipeffect 70 / 71 timed sound runs out (log 1159); its flipeffects
// 72 / 73 call the exe's. Returns the voice stopped, -1 for none.
int32_t NGStopSoundEffect(int32_t sfx) {
	if (!sound_active || !sample_lut || sfx < 0 || sfx >= sample_lut_size)
		return -1;

	const int32_t lut = sample_lut[sfx];

	if (lut < 0)
		return -1;

	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (LaSlot[i].nSampleInfo == lut) {
			S_SoundStopSample(i);
			LaSlot[i].nSampleInfo = -1;
			return i;
		}
	}

	return -1;
}

void SOUND_Init() {
	//empty func call here

	for (int32_t i = 0; i < MAX_VOICES; i++)
		LaSlot[i].nSampleInfo = -1;

	sound_active = true;
}

void SOUND_Stop() {
	if (sound_active) {
		S_SoundStopAllSamples();

		for (int32_t i = 0; i < MAX_VOICES; i++)
			LaSlot[i].nSampleInfo = -1;
	}
}

int32_t SoundEffect(int32_t sfx, PHD_3DPOS* pos, int32_t flags) {
	SAMPLE_INFO* info;
	PHD_3DPOS pos2;
	int32_t lut, radius, pan, dx, dy, dz, distance, volume, OrigVolume, pitch, rnd, sample, flag, vol, slot;

	if (sfx == SFX_LARA_NO) {
		switch (Gameflow->Language) {
			case 1:
				sfx = SFX_LARA_NO_FRENCH;
				break;

			case 2:
			case 3:
			case 4:
				sfx = SFX_LARA_NO;
				break;

			case 6:
				sfx = SFX_LARA_NO_JAPAN;
				break;
		}
	}

	// TEMP DEBUG (savegame-load silent-audio repro): trace every early-return
	// reason so we can see exactly why sound stops after loading a save.
	if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
		static int32_t dbg_call_count = 0;
		dbg_call_count++;
		bool water_mismatch = !(flags & SFX_ALWAYS) && (flags & SFX_WATER) != (room[camera.pos.room_number].flags & ROOM_UNDERWATER);
		if (!sound_active || water_mismatch) {
			fprintf(stderr, "SOUNDEFFECT_SKIP: call=%d sfx=%d flags=%#x sound_active=%d cam_room=%d room_flags=%#x water_mismatch=%d\n",
			        dbg_call_count, sfx, flags, (int32_t)sound_active, camera.pos.room_number,
			        room[camera.pos.room_number].flags, (int32_t)water_mismatch);
			fflush(stderr);
		} else if (dbg_call_count % 20 == 0) {
			fprintf(stderr, "SOUNDEFFECT_OK: call=%d sfx=%d flags=%#x cam_room=%d\n", dbg_call_count, sfx, flags, camera.pos.room_number);
			fflush(stderr);
		}
	}

	if (!sound_active || !(flags & SFX_ALWAYS) && (flags & SFX_WATER) != (room[camera.pos.room_number].flags & ROOM_UNDERWATER))
		return 0;

	if (sfx < 0 || sfx >= sample_lut_size)
		return 0;

	lut = sample_lut[sfx];

	if (lut == -1) {
		//empty func call here
		sample_lut[sfx] = -2;
		return 0;
	}

	if (lut == -2) {
		if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
			fprintf(stderr, "SOUNDEFFECT_SKIP: sfx=%d lut=-2 (no sample data for this effect)\n", sfx);
			fflush(stderr);
		}
		return 0;
	}

	info = &sample_infos[lut];

	if (info->randomness) {
		if ((GetRandomDraw() & 0xFF) > info->randomness)
			return 0;
	}

	radius = (info->radius + 1) << 10;
	pan = 0;

	if (pos) {
		dx = pos->x_pos - camera.pos.x;
		dy = pos->y_pos - camera.pos.y;
		dz = pos->z_pos - camera.pos.z;

		if (dx < -radius || dx > radius || dy < -radius || dy > radius || dz < -radius || dz > radius)
			return 0;

		// The squares - the radius's too - and both tests are UNSIGNED in the exe (0x45E59B `ja`, 0x45E5A3 `jae`; log 1083). A
		// sound 46341 units or more away has a square past 2^31, and so has a radius of 46 blocks or more (radius byte 45 up).
		// Until log 1083 they were int here: a sound with such a radius was silent wherever the camera was nearer than 46341
		// (MatM's sound 283, radius 60; Another Bloody Christmas level 5's 76, radius 50; Peak Pyramid's 234, radius 200; The
		// Lair of the Monkey King's 606 and 754), and one whose square stayed under 2^31 (a radius of 26 to 44; Kitten's 100 and
		// TRBiohazard's 99 after the wrap) was heard at FULL volume from 46341 on, inside its box. A square past 2^32 wraps here
		// as in the exe: a radius of 63 or more is what the author heard it as.
		// The exe's phd_sqrt answers 0 for a square past 2^31, so there a sound 46341 or more away with a radius past 45 blocks
		// gets the distance -1024, which the unsigned division below turns into a volume that no longer falls with distance (a
		// fraction set by the radius alone: MatM's 60, 72 per cent): an error of the original, not followed - ours's phd_sqrt
		// gives the distance (3dmath.cpp; docs/deliberate-deviations.md).
		const uint32_t square = (uint32_t)dx * (uint32_t)dx + (uint32_t)dy * (uint32_t)dy + (uint32_t)dz * (uint32_t)dz;

		if (square > (uint32_t)radius * (uint32_t)radius)
			return 0;

		if (square >= 0x100000)
			distance = phd_sqrt(square) - BLOCK_SIZE;
		else
			distance = 0;

		if (!(info->flags & 0x1000))
			pan = (CamRot.y << 4) + phd_atan(dz, dx);
	} else {
		distance = 0;
		pos2.x_pos = 0;
		pos2.y_pos = 0;
		pos2.z_pos = 0;
		pos = &pos2;
	}

	volume = info->volume << 6;

	// exe 0x45E61A with FLEP's patch 314 ("Classic vehicles"); the submarine alone uses it (log 1317)
	if (flags & SFX_SETVOL)
		volume = (volume * ((flags >> 8) & 0x1F)) >> 5;

	if (info->flags & 0x4000)
		volume -= GetRandomDraw() << 12 >> 15;

	OrigVolume = volume;

	if (distance)
		// `div`, unsigned (0x45E64C): ours's distance is never negative, the exe's is -1024 past 2^31 (see above)
		volume = (volume * ((BLOCK_SIZE * 4) - (phd_sin(int32_t(((uint32_t)distance << W2V_SHIFT) / (uint32_t)radius)) >> 2))) >> 12;

	if (volume <= 0)
		return 0;

	if (volume > 0x7FFF)
		volume = 0x7FFF;

	if (flags & SFX_SETPITCH)
		pitch = (flags >> 8) & (flags & SFX_SETVOL ? 0xFFFF00 : 0xFFFFFF);
	else
		pitch = 0x10000;

	pitch += info->pitch << 9;

	if (info->flags & 0x2000)
		pitch += ((6000 * GetRandomDraw()) >> W2V_SHIFT) - 6000;

	if (info->number < 0)
		return 0;

	rnd = (info->flags >> 2) & 0xF;

	if (rnd == 1)
		sample = info->number;
	else
		sample = info->number + ((rnd * GetRandomDraw()) >> 15);

	flag = info->flags & 3;

	switch (flag) {
		case 1:

			for (int32_t i = 0; i < MAX_VOICES; i++) {
				if (LaSlot[i].nSampleInfo == lut) {
					if (S_SoundSampleIsPlayingOnChannel(i))
						return 0;

					LaSlot[i].nSampleInfo = -1;
				}
			}

			break;

		case 2:

			for (int32_t i = 0; i < MAX_VOICES; i++) {
				if (LaSlot[i].nSampleInfo == lut) {
					S_SoundStopSample(i);
					LaSlot[i].nSampleInfo = -1;
					break;
				}
			}

			break;

		case 3:

			for (int32_t i = 0; i < MAX_VOICES; i++) {
				if (LaSlot[i].nSampleInfo == lut) {
					if (volume > LaSlot[i].nVolume) {
						LaSlot[i].OrigVolume = OrigVolume;
						LaSlot[i].nVolume = volume;
						LaSlot[i].nPan = pan & 0xFFFF;   // the exe keeps the low word (0x45E7F2 `and esi, 0xffff`)
						LaSlot[i].nPitch = pitch;
						LaSlot[i].distance = distance;
						LaSlot[i].pos.x = pos->x_pos;
						LaSlot[i].pos.y = pos->y_pos;
						LaSlot[i].pos.z = pos->z_pos;
						return 1;
					}

					return 0;
				}
			}

			break;
	}

	if (flag == 3)
		dx = S_SoundPlaySampleLooped(sample, (uint16_t)volume, pitch, (int16_t)pan);
	else
		dx = S_SoundPlaySample(sample, (uint16_t)volume, pitch, (int16_t)pan);

	if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
		fprintf(stderr, "SOUNDEFFECT_PLAY: sfx=%d sample=%d volume=%d pitch=%d pan=%d flag=%d -> channel=%d\n",
		        sfx, sample, volume, pitch, pan, flag, dx);
		fflush(stderr);
	}

	if (dx >= 0) {
		LaSlot[dx].OrigVolume = OrigVolume;
		LaSlot[dx].nVolume = volume;
		LaSlot[dx].nPan = pan & 0xFFFF;
		LaSlot[dx].nPitch = pitch;
		LaSlot[dx].nSampleInfo = lut;
		LaSlot[dx].distance = distance;
		LaSlot[dx].pos.x = pos->x_pos;
		LaSlot[dx].pos.y = pos->y_pos;
		LaSlot[dx].pos.z = pos->z_pos;
		return 1;
	}

	if (dx == -1) {
		vol = 0x8000000;
		slot = -1;

		for (int32_t i = 1; i < MAX_VOICES; i++) {
			if ((LaSlot[i].nSampleInfo >= 0) && (LaSlot[i].nVolume <= vol)) {
				vol = LaSlot[i].nVolume;
				slot = i;
			}
		}

		// An equal volume steals too: the exe leaves only when the new sound is QUIETER (0x45E928 `cmp; jl`). Until log 1083
		// this was `>`, and a sound as loud as the quietest of 32 voices was dropped.
		if (volume >= vol) {
			S_SoundStopSample(slot);
			LaSlot[slot].nSampleInfo = -1;

			if (flag == 3)
				dx = S_SoundPlaySampleLooped(sample, (uint16_t)volume, pitch, (int16_t)pan);
			else
				dx = S_SoundPlaySample(sample, (uint16_t)volume, pitch, (int16_t)pan);

			if (dx >= 0) {
				LaSlot[dx].OrigVolume = OrigVolume;
				LaSlot[dx].nVolume = volume;
				LaSlot[dx].nPan = pan & 0xFFFF;
				LaSlot[dx].nPitch = pitch;
				LaSlot[dx].nSampleInfo = lut;
				LaSlot[dx].distance = distance;
				LaSlot[dx].pos.x = pos->x_pos;
				LaSlot[dx].pos.y = pos->y_pos;
				LaSlot[dx].pos.z = pos->z_pos;
				return 1;
			}
		}

		return 0;
	}

//	if (sample >= 0)
	//empty func call here

	info->number = -1;
	return 0;
}

void SayNo() {
	int32_t fx;

	fx = SFX_LARA_NO;

	if (Gameflow->Language == FRENCH)
		fx = SFX_LARA_NO_FRENCH;
	else if (Gameflow->Language == JAPAN)
		fx = SFX_LARA_NO_JAPAN;

	SoundEffect(fx, 0, SFX_ALWAYS);
}

/*
 * DirectSound's I3DL2 reverb DMO, emulated.
 *
 * The delay network, its tap positions, every gain and the coefficient
 * formulas below are taken from OpenMPT's
 *     soundlib/plugins/dmo/I3DL2Reverb.cpp
 *     "Implementation of the DMO I3DL2Reverb DSP (for non-Windows platforms)"
 * by the OpenMPT developers, who reverse-engineered Microsoft's dsdmo.dll. That
 * file is under the BSD licence reproduced here; what was changed for this port
 * is the framing only (no plugin host, parameters in DirectSound's own units,
 * a mono entry point, no exceptions).
 *
 * Copyright (c) 2004-2026, OpenMPT Project Developers and Contributors
 * Copyright (c) 1997-2003, Olivier Lapicque
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the OpenMPT project nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * NOT KNOWN, and decided here (log 756):
 *  - what the DMO does on a ONE-channel buffer. tomb4's sound buffers are mono;
 *    OpenMPT only ever runs the effect in stereo. ProcessMono feeds the sample
 *    to both sides and returns the mean of the two outputs.
 *  - whether DirectSound clears the effect's delay lines when a buffer is
 *    stopped and played again. This port starts every sound with clear lines.
 */
#include "i3dl2reverb.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
const float kPi = 3.14159265358979323846f;

enum QualityFlags {
	kMoreDelayLines = 0x01,
	kFullSampleRate = 0x02,
};

// dsound.h's I3DL2_ENVIRONMENT_PRESET_* in DSFX_I3DL2_ENVIRONMENT_PRESET_ order.
struct PRESET {
	const char* name;
	I3DL2_REVERB_PARAMS p;
};
const PRESET kPresets[30] = {
	{"DEFAULT",         {-1000,  -100, 0.0f,  1.49f, 0.83f,  -2602, 0.007f,   200, 0.011f, 100.0f, 100.0f, 5000.0f}},
	{"GENERIC",         {-1000,  -100, 0.0f,  1.49f, 0.83f,  -2602, 0.007f,   200, 0.011f, 100.0f, 100.0f, 5000.0f}},
	{"PADDEDCELL",      {-1000, -6000, 0.0f,  0.17f, 0.10f,  -1204, 0.001f,   207, 0.002f, 100.0f, 100.0f, 5000.0f}},
	{"ROOM",            {-1000,  -454, 0.0f,  0.40f, 0.83f,  -1646, 0.002f,    53, 0.003f, 100.0f, 100.0f, 5000.0f}},
	{"BATHROOM",        {-1000, -1200, 0.0f,  1.49f, 0.54f,   -370, 0.007f,  1030, 0.011f, 100.0f,  60.0f, 5000.0f}},
	{"LIVINGROOM",      {-1000, -6000, 0.0f,  0.50f, 0.10f,  -1376, 0.003f, -1104, 0.004f, 100.0f, 100.0f, 5000.0f}},
	{"STONEROOM",       {-1000,  -300, 0.0f,  2.31f, 0.64f,   -711, 0.012f,    83, 0.017f, 100.0f, 100.0f, 5000.0f}},
	{"AUDITORIUM",      {-1000,  -476, 0.0f,  4.32f, 0.59f,   -789, 0.020f,  -289, 0.030f, 100.0f, 100.0f, 5000.0f}},
	{"CONCERTHALL",     {-1000,  -500, 0.0f,  3.92f, 0.70f,  -1230, 0.020f,    -2, 0.029f, 100.0f, 100.0f, 5000.0f}},
	{"CAVE",            {-1000,     0, 0.0f,  2.91f, 1.30f,   -602, 0.015f,  -302, 0.022f, 100.0f, 100.0f, 5000.0f}},
	{"ARENA",           {-1000,  -698, 0.0f,  7.24f, 0.33f,  -1166, 0.020f,    16, 0.030f, 100.0f, 100.0f, 5000.0f}},
	{"HANGAR",          {-1000, -1000, 0.0f, 10.05f, 0.23f,   -602, 0.020f,   198, 0.030f, 100.0f, 100.0f, 5000.0f}},
	{"CARPETEDHALLWAY", {-1000, -4000, 0.0f,  0.30f, 0.10f,  -1831, 0.002f, -1630, 0.030f, 100.0f, 100.0f, 5000.0f}},
	{"HALLWAY",         {-1000,  -300, 0.0f,  1.49f, 0.59f,  -1219, 0.007f,   441, 0.011f, 100.0f, 100.0f, 5000.0f}},
	{"STONECORRIDOR",   {-1000,  -237, 0.0f,  2.70f, 0.79f,  -1214, 0.013f,   395, 0.020f, 100.0f, 100.0f, 5000.0f}},
	{"ALLEY",           {-1000,  -270, 0.0f,  1.49f, 0.86f,  -1204, 0.007f,    -4, 0.011f, 100.0f, 100.0f, 5000.0f}},
	{"FOREST",          {-1000, -3300, 0.0f,  1.49f, 0.54f,  -2560, 0.162f,  -613, 0.088f,  79.0f, 100.0f, 5000.0f}},
	{"CITY",            {-1000,  -800, 0.0f,  1.49f, 0.67f,  -2273, 0.007f, -2217, 0.011f,  50.0f, 100.0f, 5000.0f}},
	{"MOUNTAINS",       {-1000, -2500, 0.0f,  1.49f, 0.21f,  -2780, 0.300f, -2014, 0.100f,  27.0f, 100.0f, 5000.0f}},
	{"QUARRY",          {-1000, -1000, 0.0f,  1.49f, 0.83f, -10000, 0.061f,   500, 0.025f, 100.0f, 100.0f, 5000.0f}},
	{"PLAIN",           {-1000, -2000, 0.0f,  1.49f, 0.50f,  -2466, 0.179f, -2514, 0.100f,  21.0f, 100.0f, 5000.0f}},
	{"PARKINGLOT",      {-1000,     0, 0.0f,  1.65f, 1.50f,  -1363, 0.008f, -1153, 0.012f, 100.0f, 100.0f, 5000.0f}},
	{"SEWERPIPE",       {-1000, -1000, 0.0f,  2.81f, 0.14f,    429, 0.014f,   648, 0.021f,  80.0f,  60.0f, 5000.0f}},
	{"UNDERWATER",      {-1000, -4000, 0.0f,  1.49f, 0.10f,   -449, 0.007f,  1700, 0.011f, 100.0f, 100.0f, 5000.0f}},
	{"SMALLROOM",       {-1000,  -600, 0.0f,  1.10f, 0.83f,   -400, 0.005f,   500, 0.010f, 100.0f, 100.0f, 5000.0f}},
	{"MEDIUMROOM",      {-1000,  -600, 0.0f,  1.30f, 0.83f,  -1000, 0.010f,  -200, 0.020f, 100.0f, 100.0f, 5000.0f}},
	{"LARGEROOM",       {-1000,  -600, 0.0f,  1.50f, 0.83f,  -1600, 0.020f, -1000, 0.040f, 100.0f, 100.0f, 5000.0f}},
	{"MEDIUMHALL",      {-1000,  -600, 0.0f,  1.80f, 0.70f,  -1300, 0.015f,  -800, 0.030f, 100.0f, 100.0f, 5000.0f}},
	{"LARGEHALL",       {-1000,  -600, 0.0f,  1.80f, 0.70f,  -2000, 0.030f, -1400, 0.060f, 100.0f, 100.0f, 5000.0f}},
	{"PLATE",           {-1000,  -200, 0.0f,  1.30f, 0.90f,      0, 0.002f,     0, 0.010f, 100.0f,  75.0f, 5000.0f}},
};
}

bool I3DL2ReverbParamsValid(const I3DL2_REVERB_PARAMS* p) {
	// !(a >= lo && a <= hi) so that a NaN is refused too.
	if (p->lRoom < -10000 || p->lRoom > 0) return false;
	if (p->lRoomHF < -10000 || p->lRoomHF > 0) return false;
	if (!(p->flRoomRolloffFactor >= 0.0f && p->flRoomRolloffFactor <= 10.0f)) return false;
	if (!(p->flDecayTime >= 0.1f && p->flDecayTime <= 20.0f)) return false;
	if (!(p->flDecayHFRatio >= 0.1f && p->flDecayHFRatio <= 2.0f)) return false;
	if (p->lReflections < -10000 || p->lReflections > 1000) return false;
	if (!(p->flReflectionsDelay >= 0.0f && p->flReflectionsDelay <= 0.3f)) return false;
	if (p->lReverb < -10000 || p->lReverb > 2000) return false;
	if (!(p->flReverbDelay >= 0.0f && p->flReverbDelay <= 0.1f)) return false;
	if (!(p->flDiffusion >= 0.0f && p->flDiffusion <= 100.0f)) return false;
	if (!(p->flDensity >= 0.0f && p->flDensity <= 100.0f)) return false;
	if (!(p->flHFReference >= 20.0f && p->flHFReference <= 20000.0f)) return false;
	return true;
}

bool I3DL2ReverbPreset(uint32_t preset, I3DL2_REVERB_PARAMS* out) {
	if (preset >= 30)
		return false;
	*out = kPresets[preset].p;
	return true;
}

const char* I3DL2ReverbPresetName(uint32_t preset) {
	return preset < 30 ? kPresets[preset].name : "(none)";
}

void I3DL2Reverb::DelayLine::Init(int32_t ms, int32_t padding, uint32_t sample_rate, int32_t delay_tap) {
	m_length = (int32_t)(((int64_t)sample_rate * ms) / 1000) + padding;
	m_position = 0;
	m_delayPosition = 0;
	SetDelayTap(delay_tap);
	m_data.assign((size_t)(m_length > 0 ? m_length : 1), 0.0f);
}

void I3DL2Reverb::DelayLine::SetDelayTap(int32_t delay_tap) {
	if (m_length > 0) {
		m_delayPosition = (delay_tap + m_position + m_length) % m_length;
		if (m_delayPosition < 0)
			m_delayPosition += m_length;
	}
}

void I3DL2Reverb::DelayLine::Clear() {
	std::fill(m_data.begin(), m_data.end(), 0.0f);
}

void I3DL2Reverb::Init(uint32_t sample_rate, uint32_t quality) {
	m_sampleRate = sample_rate;
	m_quality = quality & 3;
	m_effectiveSampleRate = (float)(sample_rate / ((m_quality & kFullSampleRate) ? 1u : 2u));
	// The DMO's own starting values (DSFX_I3DL2REVERB_*_DEFAULT).
	m_p = kPresets[0].p;
	m_ok = sample_rate >= 2000;
	if (!m_ok)
		return;
	// The taps must exist before the lines are laid out, as in OpenMPT's Resume().
	Recalculate();
	InitDelayLines();
}

void I3DL2Reverb::InitDelayLines() {
	const uint32_t sr = (uint32_t)m_effectiveSampleRate;
	m_delayLines[0].Init(67, 5, sr, m_delayTaps[0]);
	m_delayLines[1].Init(62, 5, sr, m_delayTaps[1]);
	m_delayLines[2].Init(53, 5, sr, m_delayTaps[2]);
	m_delayLines[3].Init(43, 5, sr, m_delayTaps[3]);
	m_delayLines[4].Init(32, 5, sr, m_delayTaps[4]);
	m_delayLines[5].Init(22, 5, sr, m_delayTaps[5]);
	m_delayLines[6].Init(75, 5, sr, m_delayTaps[6]);
	m_delayLines[7].Init(69, 5, sr, m_delayTaps[7]);
	m_delayLines[8].Init(60, 5, sr, m_delayTaps[8]);
	m_delayLines[9].Init(48, 5, sr, m_delayTaps[9]);
	m_delayLines[10].Init(36, 5, sr, m_delayTaps[10]);
	m_delayLines[11].Init(25, 5, sr, m_delayTaps[11]);
	m_delayLines[12].Init(0, 0, 0);  // dummy, keeps the indices of taps and coefficients aligned
	m_delayLines[13].Init(3, 0, sr, m_delayTaps[13]);
	m_delayLines[14].Init(3, 0, sr, m_delayTaps[14]);
	m_delayLines[15].Init(407, 1, sr);
	m_delayLines[16].Init(400, 1, sr);
	m_delayLines[17].Init(10, 0, sr, -1);
	m_delayLines[18].Init(10, 0, sr, -1);
	memset(m_filterHist, 0, sizeof(m_filterHist));
	m_prevL = m_prevR = 0.0f;
	m_remain = false;
}

void I3DL2Reverb::Clear() {
	for (DelayLine& line : m_delayLines)
		line.Clear();
	memset(m_filterHist, 0, sizeof(m_filterHist));
	m_prevL = m_prevR = 0.0f;
	m_remain = false;
}

void I3DL2Reverb::SetParams(const I3DL2_REVERB_PARAMS& p) {
	m_p = p;
	if (m_ok)
		Recalculate();
}

void I3DL2Reverb::Recalculate() {
	// Diffusion
	m_diffusion = m_p.flDiffusion * (0.618034f / 100.0f);
	// Early Reflection Level
	m_ERLevel = std::min(std::pow(10.0f, (float)(m_p.lRoom + m_p.lReflections) / (100.0f * 20.0f)), 1.0f) * 0.761f;

	// Room Filter
	float roomHF = std::pow(10.0f, (float)m_p.lRoomHF / 100.0f / 10.0f);
	if (roomHF == 1.0f) {
		m_roomFilter = 0.0f;
	} else {
		float freq = std::min(std::cos(m_p.flHFReference * (2.0f * kPi) / m_effectiveSampleRate), 0.9999f);
		float roomFilter = (freq * (roomHF + roomHF) - 2.0f + std::sqrt(freq * (roomHF * roomHF * freq * 4.0f) + roomHF * 8.0f - roomHF * roomHF * 4.0f - roomHF * freq * 8.0f)) / (roomHF + roomHF - 2.0f);
		// (a NaN from the square root falls to 0, as OpenMPT's Clamp leaves it there)
		m_roomFilter = (roomFilter >= 0.0f) ? std::min(roomFilter, 1.0f) : 0.0f;
	}

	SetDelayTaps();
	SetDecayCoeffs();
}

void I3DL2Reverb::SetDelayTaps() {
	// Early reflections
	static const float delays[] = {
		1.0000f, 1.0000f, 0.0000f, 0.1078f, 0.1768f, 0.2727f,
		0.3953f, 0.5386f, 0.6899f, 0.8306f, 0.9400f, 0.9800f,
	};

	const float sampleRate = m_effectiveSampleRate;
	const float reflectionsDelay = m_p.flReflectionsDelay;
	const float reverbDelay = std::max(m_p.flReverbDelay, 5.0f / 1000.0f);
	m_earlyTaps[0][0] = (int32_t)((reverbDelay + reflectionsDelay + 7.0f / 1000.0f) * sampleRate);
	for (uint32_t i = 1; i < 12; i++)
		m_earlyTaps[i % 2u][i / 2u] = (int32_t)((reverbDelay * delays[i] + reflectionsDelay) * sampleRate);

	// Late reflections
	float density = std::min((m_p.flDensity / 100.0f + 0.1f) * 0.9091f, 1.0f);
	float delayL = density * 67.0f / 1000.0f * sampleRate;
	float delayR = density * 75.0f / 1000.0f * sampleRate;
	for (int i = 0, power = 0; i < 6; i++) {
		power += i;
		float factor = std::pow(0.93f, (float)power);
		m_delayTaps[i + 0] = (int32_t)(delayL * factor);
		m_delayTaps[i + 6] = (int32_t)(delayR * factor);
	}
	m_delayTaps[12] = (int32_t)(10.0f / 1000.0f * sampleRate);
	// Early reflections (extra delay lines)
	m_delayTaps[13] = (int32_t)(3.25f / 1000.0f * sampleRate);
	m_delayTaps[14] = (int32_t)(3.53f / 1000.0f * sampleRate);

	for (int d = 0; d < 15; d++)
		m_delayLines[d].SetDelayTap(m_delayTaps[d]);
}

void I3DL2Reverb::SetDecayCoeffs() {
	float levelLtmp = 1.0f, levelRtmp = 1.0f;
	float levelL = 0.0f, levelR = 0.0f;

	levelLtmp *= CalcDecayCoeffs(5);
	levelRtmp *= CalcDecayCoeffs(11);
	levelL += levelLtmp * 0.0225f;
	levelR += levelRtmp * 0.0225f;

	levelLtmp *= CalcDecayCoeffs(4);
	levelRtmp *= CalcDecayCoeffs(10);
	levelL += levelLtmp * 0.04f;
	levelR += levelRtmp * 0.04f;

	if (m_quality & kMoreDelayLines) {
		levelLtmp *= CalcDecayCoeffs(3);
		levelRtmp *= CalcDecayCoeffs(9);
		levelL += levelLtmp * 0.1225f;
		levelR += levelRtmp * 0.1225f;

		levelLtmp *= CalcDecayCoeffs(2);
		levelRtmp *= CalcDecayCoeffs(8);
		levelL += levelLtmp * 0.1444f;
		levelR += levelRtmp * 0.1444f;
	}
	CalcDecayCoeffs(12);
	levelLtmp *= m_delayCoeffs[12][0] * m_delayCoeffs[12][0];
	levelRtmp *= m_delayCoeffs[12][0] * m_delayCoeffs[12][0];

	levelLtmp *= CalcDecayCoeffs(1);
	levelRtmp *= CalcDecayCoeffs(7);
	levelL += levelRtmp * 0.1444f;
	levelR += levelLtmp * 0.1444f;

	levelLtmp *= CalcDecayCoeffs(0);
	levelRtmp *= CalcDecayCoeffs(6);
	levelL += levelLtmp * 0.1444f;
	levelR += levelRtmp * 0.1444f;

	// Final Reverb Level
	float level = std::min(std::pow(10.0f, (float)(m_p.lRoom + m_p.lReverb) / (100.0f * 20.0f)), 1.0f);
	float monoInv = 1.0f - ((levelLtmp + levelRtmp) * 0.5f);
	m_ReverbLevelL = level * std::sqrt(monoInv / levelL);
	m_ReverbLevelR = level * std::sqrt(monoInv / levelR);
}

float I3DL2Reverb::CalcDecayCoeffs(int32_t index) {
	float hfRef = (2.0f * kPi) / m_effectiveSampleRate * m_p.flHFReference;
	float decayHFRatio = m_p.flDecayHFRatio;
	if (decayHFRatio > 1.0f)
		hfRef = kPi;

	float c1 = std::pow(10.0f, (((float)m_delayTaps[index] / m_effectiveSampleRate) * -60.0f / m_p.flDecayTime) / 20.0f);
	float c2 = 0.0f;

	float c21 = (std::pow(c1, 2.0f - 2.0f / decayHFRatio) - 1.0f) / (1.0f - std::cos(hfRef));
	if (c21 != 0 && std::isfinite(c21)) {
		float c22 = -2.0f * c21 - 2.0f;
		float c23sq = c22 * c22 - c21 * c21 * 4.0f;
		float c23 = c23sq > 0.0f ? std::sqrt(c23sq) : 0.0f;
		c2 = (c23 - c22) / (c21 + c21);
		if (std::abs(c2) > 1.0f)
			c2 = (-c22 - c23) / (c21 + c21);
		if (std::isnan(c2))
			c2 = 0.0f;
	}
	m_delayCoeffs[index][0] = c1;
	m_delayCoeffs[index][1] = c2;

	c1 *= c1;
	float diff2 = m_diffusion * m_diffusion;
	return diff2 + c1 / (1.0f - diff2 * c1) * (1.0f - diff2) * (1.0f - diff2);
}

void I3DL2Reverb::Process(const float* in_l, const float* in_r, float* out_l, float* out_r, uint32_t numFrames) {
	if (!m_ok) {
		memset(out_l, 0, numFrames * sizeof(float));
		memset(out_r, 0, numFrames * sizeof(float));
		return;
	}

	const float* in[2] = {in_l, in_r};
	float* out[2] = {out_l, out_r};

	uint32_t frames = numFrames;
	if (!(m_quality & kFullSampleRate) && m_remain && frames > 0) {
		// Remaining frame from previous render call
		frames--;
		*(out[0]++) = m_prevL;
		*(out[1]++) = m_prevR;
		in[0]++;
		in[1]++;
		m_remain = false;
	}

	while (frames > 0) {
		// Apply room filter and insert into early reflection delay lines
		const float inL = *(in[0]++);
		const float inRoomL = (m_filterHist[12] - inL) * m_roomFilter + inL;
		m_filterHist[12] = inRoomL;
		m_delayLines[15].Set(inRoomL);

		const float inR = *(in[1]++);
		const float inRoomR = (m_filterHist[13] - inR) * m_roomFilter + inR;
		m_filterHist[13] = inRoomR;
		m_delayLines[16].Set(inRoomR);

		// Early reflections (left)
		float earlyL = m_delayLines[15].Get(m_earlyTaps[0][1]) * 0.68f
			- m_delayLines[15].Get(m_earlyTaps[0][2]) * 0.5f
			- m_delayLines[15].Get(m_earlyTaps[0][3]) * 0.62f
			- m_delayLines[15].Get(m_earlyTaps[0][4]) * 0.5f
			- m_delayLines[15].Get(m_earlyTaps[0][5]) * 0.62f;
		if (m_quality & kMoreDelayLines) {
			float earlyL2 = earlyL;
			earlyL = m_delayLines[13].Get() + earlyL * 0.618034f;
			m_delayLines[13].Set(earlyL2 - earlyL * 0.618034f);
		}
		const float earlyRefOutL = earlyL * m_ERLevel;
		m_filterHist[15] = m_delayLines[15].Get(m_earlyTaps[0][0]) + m_filterHist[15];
		m_filterHist[16] = m_delayLines[16].Get(m_earlyTaps[1][0]) + m_filterHist[16];

		// Lots of slightly different copy-pasta ahead
		float reverbL1, reverbL2, reverbL3, reverbR1, reverbR2, reverbR3;

		reverbL1 = -m_filterHist[15] * 0.707f;
		reverbL2 = m_filterHist[16] * 0.707f + reverbL1;
		reverbR2 = reverbL1 - m_filterHist[16] * 0.707f;

		m_filterHist[5] = (m_filterHist[5] - m_delayLines[5].Get()) * m_delayCoeffs[5][1] + m_delayLines[5].Get();
		reverbL1 = m_filterHist[5] * m_delayCoeffs[5][0] + reverbL2 * m_diffusion;
		m_delayLines[5].Set(reverbL2 - reverbL1 * m_diffusion);
		reverbL2 = reverbL1;
		reverbL3 = -0.15f * reverbL1;

		m_filterHist[4] = (m_filterHist[4] - m_delayLines[4].Get()) * m_delayCoeffs[4][1] + m_delayLines[4].Get();
		reverbL1 = m_filterHist[4] * m_delayCoeffs[4][0] + reverbL2 * m_diffusion;
		m_delayLines[4].Set(reverbL2 - reverbL1 * m_diffusion);
		reverbL2 = reverbL1;
		reverbL3 -= reverbL1 * 0.2f;

		if (m_quality & kMoreDelayLines) {
			m_filterHist[3] = (m_filterHist[3] - m_delayLines[3].Get()) * m_delayCoeffs[3][1] + m_delayLines[3].Get();
			reverbL1 = m_filterHist[3] * m_delayCoeffs[3][0] + reverbL2 * m_diffusion;
			m_delayLines[3].Set(reverbL2 - reverbL1 * m_diffusion);
			reverbL2 = reverbL1;
			reverbL3 += 0.35f * reverbL1;

			m_filterHist[2] = (m_filterHist[2] - m_delayLines[2].Get()) * m_delayCoeffs[2][1] + m_delayLines[2].Get();
			reverbL1 = m_filterHist[2] * m_delayCoeffs[2][0] + reverbL2 * m_diffusion;
			m_delayLines[2].Set(reverbL2 - reverbL1 * m_diffusion);
			reverbL2 = reverbL1;
			reverbL3 -= reverbL1 * 0.38f;
		}
		m_delayLines[17].Set(reverbL2);

		reverbL1 = m_delayLines[17].Get() * m_delayCoeffs[12][0];
		m_filterHist[17] = (m_filterHist[17] - reverbL1) * m_delayCoeffs[12][1] + reverbL1;

		m_filterHist[1] = (m_filterHist[1] - m_delayLines[1].Get()) * m_delayCoeffs[1][1] + m_delayLines[1].Get();
		reverbL1 = m_filterHist[17] * m_diffusion + m_filterHist[1] * m_delayCoeffs[1][0];
		m_delayLines[1].Set(m_filterHist[17] - reverbL1 * m_diffusion);
		reverbL2 = reverbL1;
		float reverbL4 = reverbL1 * 0.38f;

		m_filterHist[0] = (m_filterHist[0] - m_delayLines[0].Get()) * m_delayCoeffs[0][1] + m_delayLines[0].Get();
		reverbL1 = m_filterHist[0] * m_delayCoeffs[0][0] + reverbL2 * m_diffusion;
		m_delayLines[0].Set(reverbL2 - reverbL1 * m_diffusion);
		reverbL3 -= reverbL1 * 0.38f;
		m_filterHist[15] = reverbL1;

		// Early reflections (right)
		float earlyR = m_delayLines[16].Get(m_earlyTaps[1][1]) * 0.707f
			- m_delayLines[16].Get(m_earlyTaps[1][2]) * 0.6f
			- m_delayLines[16].Get(m_earlyTaps[1][3]) * 0.5f
			- m_delayLines[16].Get(m_earlyTaps[1][4]) * 0.6f
			- m_delayLines[16].Get(m_earlyTaps[1][5]) * 0.5f;
		if (m_quality & kMoreDelayLines) {
			float earlyR2 = earlyR;
			earlyR = m_delayLines[14].Get() + earlyR * 0.618034f;
			m_delayLines[14].Set(earlyR2 - earlyR * 0.618034f);
		}
		const float earlyRefOutR = earlyR * m_ERLevel;

		m_filterHist[11] = (m_filterHist[11] - m_delayLines[11].Get()) * m_delayCoeffs[11][1] + m_delayLines[11].Get();
		reverbR1 = m_filterHist[11] * m_delayCoeffs[11][0] + reverbR2 * m_diffusion;
		m_delayLines[11].Set(reverbR2 - reverbR1 * m_diffusion);
		reverbR2 = reverbR1;

		m_filterHist[10] = (m_filterHist[10] - m_delayLines[10].Get()) * m_delayCoeffs[10][1] + m_delayLines[10].Get();
		reverbR1 = m_filterHist[10] * m_delayCoeffs[10][0] + reverbR2 * m_diffusion;
		m_delayLines[10].Set(reverbR2 - reverbR1 * m_diffusion);
		reverbR3 = reverbL4 - reverbR2 * 0.15f - reverbR1 * 0.2f;
		reverbR2 = reverbR1;

		if (m_quality & kMoreDelayLines) {
			m_filterHist[9] = (m_filterHist[9] - m_delayLines[9].Get()) * m_delayCoeffs[9][1] + m_delayLines[9].Get();
			reverbR1 = m_filterHist[9] * m_delayCoeffs[9][0] + reverbR2 * m_diffusion;
			m_delayLines[9].Set(reverbR2 - reverbR1 * m_diffusion);
			reverbR2 = reverbR1;
			reverbR3 += reverbR1 * 0.35f;

			m_filterHist[8] = (m_filterHist[8] - m_delayLines[8].Get()) * m_delayCoeffs[8][1] + m_delayLines[8].Get();
			reverbR1 = m_filterHist[8] * m_delayCoeffs[8][0] + reverbR2 * m_diffusion;
			m_delayLines[8].Set(reverbR2 - reverbR1 * m_diffusion);
			reverbR2 = reverbR1;
			reverbR3 -= reverbR1 * 0.38f;
		}
		m_delayLines[18].Set(reverbR2);

		reverbR1 = m_delayLines[18].Get() * m_delayCoeffs[12][0];
		m_filterHist[18] = (m_filterHist[18] - reverbR1) * m_delayCoeffs[12][1] + reverbR1;

		m_filterHist[7] = (m_filterHist[7] - m_delayLines[7].Get()) * m_delayCoeffs[7][1] + m_delayLines[7].Get();
		reverbR1 = m_filterHist[18] * m_diffusion + m_filterHist[7] * m_delayCoeffs[7][0];
		m_delayLines[7].Set(m_filterHist[18] - reverbR1 * m_diffusion);
		reverbR2 = reverbR1;

		float lateRevOutL = (reverbL3 + reverbR1 * 0.38f) * m_ReverbLevelL;

		m_filterHist[6] = (m_filterHist[6] - m_delayLines[6].Get()) * m_delayCoeffs[6][1] + m_delayLines[6].Get();
		reverbR1 = m_filterHist[6] * m_delayCoeffs[6][0] + reverbR2 * m_diffusion;
		m_delayLines[6].Set(reverbR2 - reverbR1 * m_diffusion);
		m_filterHist[16] = reverbR1;

		float lateRevOutR = (reverbR3 - reverbR1 * 0.38f) * m_ReverbLevelR;

		float outL = earlyRefOutL + lateRevOutL;
		float outR = earlyRefOutR + lateRevOutR;

		for (int d = 0; d < 19; d++) {
			if (d != 12)
				m_delayLines[d].Advance();
		}

		if (!(m_quality & kFullSampleRate)) {
			*(out[0]++) = (outL + m_prevL) * 0.5f;
			*(out[1]++) = (outR + m_prevR) * 0.5f;
			m_prevL = outL;
			m_prevR = outR;
			in[0]++;
			in[1]++;
			if (frames-- == 1) {
				m_remain = true;
				break;
			}
		}
		*(out[0]++) = outL;
		*(out[1]++) = outR;
		frames--;
	}
}

void I3DL2Reverb::ProcessMono(const float* in, float* out, uint32_t frames) {
	float l[256], r[256];
	while (frames) {
		uint32_t n = frames < 256 ? frames : 256;
		Process(in, in, l, r, n);
		for (uint32_t i = 0; i < n; i++)
			out[i] = (l[i] + r[i]) * 0.5f;
		in += n;
		out += n;
		frames -= n;
	}
}

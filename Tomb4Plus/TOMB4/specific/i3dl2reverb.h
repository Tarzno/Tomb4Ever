#pragma once
#include <cstdint>
#include <vector>

// DirectSound's "I3DL2 reverb" effect (GUID_DSFX_STANDARD_I3DL2REVERB), for the
// games whose FLEP "Reverb base" patch puts it on every sound (log 756).
//
// The signal path and every constant in it are OpenMPT's emulation of that DMO
// (soundlib/plugins/dmo/I3DL2Reverb.cpp), adapted to stand alone - see the
// licence text at the top of i3dl2reverb.cpp. The effect's output is WET ONLY:
// early reflections plus late reverb, no dry signal - which is why the patch
// plays a second buffer beside the dry one instead of replacing it.

// DSFXI3DL2Reverb, field for field (48 bytes - a game's own parameter set is
// this struct in its patch area).
struct I3DL2_REVERB_PARAMS {
	int32_t lRoom;               // mB, -10000..0
	int32_t lRoomHF;             // mB, -10000..0
	float   flRoomRolloffFactor; // 0..10 (does nothing)
	float   flDecayTime;         // s, 0.1..20
	float   flDecayHFRatio;      // 0.1..2
	int32_t lReflections;        // mB, -10000..1000
	float   flReflectionsDelay;  // s, 0..0.3
	int32_t lReverb;             // mB, -10000..2000
	float   flReverbDelay;       // s, 0..0.1
	float   flDiffusion;         // %, 0..100
	float   flDensity;           // %, 0..100
	float   flHFReference;       // Hz, 20..20000
};

// What IDirectSoundFXI3DL2Reverb::SetAllParameters accepts; outside these
// ranges the call fails and the effect keeps what it had.
bool I3DL2ReverbParamsValid(const I3DL2_REVERB_PARAMS* p);
// IDirectSoundFXI3DL2Reverb::SetPreset: DSFX_I3DL2_ENVIRONMENT_PRESET_* 0..29.
// false for any other number, as the call fails.
bool I3DL2ReverbPreset(uint32_t preset, I3DL2_REVERB_PARAMS* out);
const char* I3DL2ReverbPresetName(uint32_t preset);

class I3DL2Reverb {
public:
	// quality as IDirectSoundFXI3DL2Reverb::SetQuality: bit 0 = more delay
	// lines, bit 1 = run at the full sample rate (else at half, interpolated).
	void Init(uint32_t sample_rate, uint32_t quality);
	void SetParams(const I3DL2_REVERB_PARAMS& p);
	void Clear();
	// in may equal nothing else; outputs must not alias the inputs.
	void Process(const float* in_l, const float* in_r, float* out_l, float* out_r, uint32_t frames);
	// A mono buffer: both inputs are the sample, the output is the mean of the
	// two sides (what the DMO does with one channel is not known - see the .cpp).
	void ProcessMono(const float* in, float* out, uint32_t frames);
	uint32_t SampleRate() const { return m_sampleRate; }

private:
	class DelayLine {
	public:
		void Init(int32_t ms, int32_t padding, uint32_t sample_rate, int32_t delay_tap = 0);
		void SetDelayTap(int32_t delay_tap);
		void Clear();
		inline void Advance() {
			if (--m_position < 0)
				m_position += m_length;
			if (--m_delayPosition < 0)
				m_delayPosition += m_length;
		}
		inline void Set(float value) { m_data[m_position] = value; }
		inline float Get(int32_t offset) const {
			offset = (offset + m_position) % m_length;
			if (offset < 0)
				offset += m_length;
			return m_data[offset];
		}
		inline float Get() const { return m_data[m_delayPosition]; }
		int32_t Length() const { return m_length; }
	private:
		std::vector<float> m_data;
		int32_t m_length = 0;
		int32_t m_position = 0;
		int32_t m_delayPosition = 0;
	};

	void Recalculate();
	void SetDelayTaps();
	void SetDecayCoeffs();
	float CalcDecayCoeffs(int32_t index);
	void InitDelayLines();

	I3DL2_REVERB_PARAMS m_p = {};
	uint32_t m_sampleRate = 0;
	uint32_t m_quality = 0;
	float m_effectiveSampleRate = 0.0f;
	float m_diffusion = 0.0f;
	float m_roomFilter = 0.0f;
	float m_ERLevel = 0.0f;
	float m_ReverbLevelL = 0.0f;
	float m_ReverbLevelR = 0.0f;

	int32_t m_delayTaps[15] = {};  // 6*L + 6*R + LR + Early L + Early R
	int32_t m_earlyTaps[2][6] = {};
	float m_delayCoeffs[13][2] = {};

	DelayLine m_delayLines[19];
	float m_filterHist[19] = {};

	// Remaining frame for the half-rate reverb
	float m_prevL = 0.0f;
	float m_prevR = 0.0f;
	bool m_remain = false;
	bool m_ok = false;
};

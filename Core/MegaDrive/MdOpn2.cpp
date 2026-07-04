#include "pch.h"
#include "MegaDrive/MdOpn2.h"
#include "Shared/Audio/SoundMixer.h"
#include "Shared/Emulator.h"
#include "Utilities/Serializer.h"

namespace
{
	//YM2612 generates one new stereo sample every 144 of its own input clocks (6 (its fixed
	//internal prescaler) * 24 (6 FM channels * 4 operators) - see ymfm_fm.h's sample_rate(),
	//which computes exactly this divisor). Matches Core/NES/Epsm.cpp's identical constant for
	//the same underlying reason (both wrap chips built on ymfm's shared fm_engine_base).
	constexpr int ClocksPerSample = 144;
}

MdOpn2::MdOpn2(Emulator* emu, uint32_t masterClockRate)
{
	_emu = emu;
	_clockRate = masterClockRate / 7;
	_emu->GetSoundMixer()->RegisterAudioProvider(this);
}

MdOpn2::~MdOpn2()
{
	_emu->GetSoundMixer()->UnregisterAudioProvider(this);
}

void MdOpn2::Run(uint64_t cpuCycleCount)
{
	while(_clockCounter < cpuCycleCount) {
		_clockCounter++;
		_interface.Exec();

		if(++_sampleClockCounter == ClocksPerSample) {
			_interface.GenerateSamples(_samples);
			_sampleClockCounter = 0;
		}
	}
}

void MdOpn2::MixAudio(int16_t* out, uint32_t sampleCount, uint32_t sampleRate)
{
	_resampler.SetSampleRates(_interface.GetSampleRate(_clockRate), sampleRate);
	_resampler.Resample<true>(_samples.data(), (uint32_t)_samples.size() / 2, out, sampleCount, true);
	_samples.clear();
}

void MdOpn2::Serialize(Serializer& s)
{
	SV(_clockRate);
	SV(_clockCounter);
	SV(_sampleClockCounter);

	SV(_interface);
}

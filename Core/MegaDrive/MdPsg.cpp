#include "pch.h"
#include "MegaDrive/MdPsg.h"
#include "Shared/Emulator.h"
#include "Utilities/Serializer.h"

namespace
{
	//One iteration of the loop in MdPsg::Run represents one full chip-internal shift-register
	//step: 15 raw master-clock units to get from the Mega Drive's master clock down to the
	//PSG's actual input clock (the same /15 divisor used for the Z80), times 16 for the chip's
	//own internal prescaler (matching SmsPsg's per-iteration "+= 16", which for the SMS's PSG
	//is fed directly by its input clock with no extra outer divider). A channel's Timer counts
	//down from its 10-bit reload value and toggles Output once per iteration, so a full period
	//is 2*N iterations, giving a tone frequency of masterClock / (15*16*2*N) =
	//masterClock/15/32/N - the documented SN76489 tone-channel formula.
	constexpr uint64_t ClockStep = 15 * 16;
}

MdPsg::MdPsg(Emulator* emu, uint32_t masterClockRate)
{
	_soundMixer = emu->GetSoundMixer();
	_masterClockRate = masterClockRate;

	_soundBuffer = new int16_t[MdPsg::MaxSamples * 2];
	memset(_soundBuffer, 0, MdPsg::MaxSamples * 2 * sizeof(int16_t));

	_leftChannel = blip_new(MdPsg::MaxSamples);
	_rightChannel = blip_new(MdPsg::MaxSamples);

	blip_clear(_leftChannel);
	blip_clear(_rightChannel);

	blip_set_rates(_leftChannel, _masterClockRate, MdPsg::SampleRate);
	blip_set_rates(_rightChannel, _masterClockRate, MdPsg::SampleRate);
}

MdPsg::~MdPsg()
{
	blip_delete(_leftChannel);
	blip_delete(_rightChannel);
	delete[] _soundBuffer;
}

void MdPsg::RunNoise()
{
	NoiseChannelState& noise = _state.Noise;
	if(noise.Timer == 0 || --noise.Timer == 0) {
		noise.LfsrInputBit ^= 1;
		switch(noise.Control & 0x03) {
			case 0: noise.Timer = 0x10; break;
			case 1: noise.Timer = 0x20; break;
			case 2: noise.Timer = 0x40; break;
			case 3: noise.Timer = _state.Tone[2].ReloadValue; break;
		}

		if(noise.LfsrInputBit) {
			bool useBit3 = noise.Control & 0x04;
			uint16_t newBit = (noise.Lfsr & 0x01) ^ (useBit3 & ((noise.Lfsr >> 3) & 0x01));
			noise.Lfsr = (newBit << 15) | (noise.Lfsr >> 1);
			noise.Output = noise.Lfsr & 0x01;
		}
	}
}

void MdPsg::Run(uint64_t targetMasterClock)
{
	while(_masterClock + ClockStep <= targetMasterClock) {
		int16_t output = 0;
		int16_t channelOutput;
		for(int i = 0; i < 3; i++) {
			ToneChannelState& tone = _state.Tone[i];
			if(tone.Timer == 0 || --tone.Timer == 0) {
				tone.Output ^= 1;
				tone.Timer = tone.ReloadValue;
			}

			channelOutput = tone.Output * _volumeLut[tone.Volume];
			output += channelOutput;
		}

		RunNoise();
		channelOutput = _state.Noise.Output * _volumeLut[_state.Noise.Volume];
		output += channelOutput;

		_clockCounter += ClockStep;
		_masterClock += ClockStep;

		if(_prevOutput != output) {
			blip_add_delta(_leftChannel, _clockCounter, output - _prevOutput);
			blip_add_delta(_rightChannel, _clockCounter, output - _prevOutput);
			_prevOutput = output;
		}
	}

	if(_clockCounter >= 20000) {
		PlayQueuedAudio();
	}
}

void MdPsg::PlayQueuedAudio()
{
	blip_end_frame(_leftChannel, _clockCounter);
	blip_end_frame(_rightChannel, _clockCounter);

	uint32_t sampleCount = (uint32_t)blip_read_samples(_leftChannel, _soundBuffer, MdPsg::MaxSamples, 1);
	blip_read_samples(_rightChannel, _soundBuffer + 1, MdPsg::MaxSamples, 1);

	_soundMixer->PlayAudioBuffer(_soundBuffer, sampleCount, MdPsg::SampleRate);
	_clockCounter = 0;
}

void MdPsg::Write(uint8_t value)
{
	if(value & 0x80) {
		_state.SelectedReg = (value >> 4) & 0x07;
	}

	uint8_t channel = (_state.SelectedReg >> 1) & 0x03;
	bool volReg = _state.SelectedReg & 0x01;

	switch(channel) {
		case 0:
		case 1:
		case 2:
			if(volReg) {
				_state.Tone[channel].Volume = value & 0x0F;
			} else {
				if(value & 0x80) {
					_state.Tone[channel].ReloadValue = (_state.Tone[channel].ReloadValue & 0x3F0) | (value & 0x0F);
				} else {
					_state.Tone[channel].ReloadValue = (_state.Tone[channel].ReloadValue & 0x0F) | ((value & 0x3F) << 4);
				}
			}
			break;

		case 3:
			if(volReg) {
				_state.Noise.Volume = value & 0x0F;
			} else {
				_state.Noise.Control = value & 0x07;
				_state.Noise.Lfsr = 0x8000;
			}
			break;
	}
}

void MdPsg::Serialize(Serializer& s)
{
	//Unlike SmsPsg::Serialize, this doesn't flush pending audio (call Run()) before saving -
	//MdMemoryManager doesn't yet expose a way to get "the current master clock position" to
	//an ISerializable::Serialize() call, and save states aren't wired up for the Mega Drive
	//yet regardless (see MdConsole::Serialize's comment) - so this is currently unexercised.
	if(!s.IsSaving()) {
		_clockCounter = 0;
		blip_clear(_leftChannel);
		blip_clear(_rightChannel);
	}

	SV(_state.SelectedReg);

	SV(_state.Noise.Timer);
	SV(_state.Noise.Lfsr);
	SV(_state.Noise.LfsrInputBit);
	SV(_state.Noise.Control);
	SV(_state.Noise.Output);
	SV(_state.Noise.Volume);

	for(int i = 0; i < 3; i++) {
		SVI(_state.Tone[i].ReloadValue);
		SVI(_state.Tone[i].Timer);
		SVI(_state.Tone[i].Output);
		SVI(_state.Tone[i].Volume);
	}

	if(s.GetFormat() != SerializeFormat::Map) {
		SV(_masterClock);
		SV(_clockCounter);
		SV(_prevOutput);
	}
}

#pragma once
#include "pch.h"
#include "Shared/Audio/SoundMixer.h"
#include "Utilities/ISerializable.h"
#include "Utilities/Audio/blip_buf.h"

class Emulator;
class Serializer;

// Sega/Texas Instruments SN76489 PSG - on real Mega Drive hardware this chip is physically
// embedded on the VDP die (unlike the Master System, where it's a separate part), reachable
// through the VDP's own $C00010-$C00017 write-only port (see MdVdp::Write) - but the chip
// itself (tone/noise channel generation, volume LUT, shift-register noise) is identical
// hardware to the one already emulated for SMS (Core/SMS/SmsPsg.h/.cpp). This is a copy of
// that implementation adapted for the Mega Drive: no Game Gear stereo panning register (the
// Mega Drive's PSG output is a single mono signal, duplicated to both output channels), and
// clocked at masterClock/15 (the same divisor used for the Z80) rather than SMS's timing -
// see MdPsg.cpp's Run() for the resulting tone-frequency formula.
class MdPsg final : public ISerializable
{
private:
	static constexpr int SampleRate = 96000;
	static constexpr int MaxSamples = 4000;
	static constexpr int16_t _volumeLut[16] = { 8192, 6507, 5168, 4105, 3261, 2590, 2058, 1642, 1298, 1031, 819, 651, 517, 410, 326, 0 };

	struct ToneChannelState
	{
		uint16_t ReloadValue = 0;
		uint16_t Timer = 0;
		uint8_t Output = 0;
		uint8_t Volume = 0x0F;
	};

	struct NoiseChannelState
	{
		uint16_t Timer = 0;
		uint16_t Lfsr = 0x8000;
		uint8_t LfsrInputBit = 0;
		uint8_t Control = 0;
		uint8_t Output = 0;
		uint8_t Volume = 0x0F;
	};

	struct State
	{
		ToneChannelState Tone[3] = {};
		NoiseChannelState Noise = {};
		uint8_t SelectedReg = 0;
	};

	int16_t* _soundBuffer = nullptr;
	blip_t* _leftChannel = nullptr;
	blip_t* _rightChannel = nullptr;

	SoundMixer* _soundMixer = nullptr;

	State _state = {};
	uint32_t _masterClockRate = 0;
	uint64_t _masterClock = 0;
	uint64_t _clockCounter = 0;
	int16_t _prevOutput = 0;

	void RunNoise();

public:
	MdPsg(Emulator* emu, uint32_t masterClockRate);
	~MdPsg();

	//Advance the PSG up to the given cumulative master-clock position (same clock domain as
	//MdVdp's own _masterClock, i.e. cpuCycleCount * 7) and flush any queued audio.
	void Run(uint64_t targetMasterClock);
	void PlayQueuedAudio();

	void Write(uint8_t value);

	void Serialize(Serializer& s) override;
};

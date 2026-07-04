#pragma once
#include "pch.h"
#include "Shared/Interfaces/IAudioProvider.h"
#include "Utilities/Audio/HermiteResampler.h"
#include "Utilities/Audio/ymfm/ymfm_opn.h"
#include "Utilities/ISerializable.h"
#include "Utilities/Serializer.h"

class Emulator;

// ymfm::ymfm_interface implementation wrapping a real ymfm::ym2612 chip instance - see
// Core/NES/OpnInterface.h for the pattern this is based on (that class wraps ymfm::ymf288,
// a different chip in the same OPN family; this is the same shape targeting ym2612 instead).
//
// Two differences from OpnInterface, both because they don't apply to a real Genesis
// YM2612: no external ADPCM memory (ymfm_external_read is left unimplemented/unused - the
// YM2612 has no ADPCM capability at all), and no IRQ wiring (ymfm_update_irq is left at its
// ymfm_interface default no-op) - the YM2612's /IRQ pin exists and does reflect its
// timer-overflow status bits (readable via the status port), but it is simply not connected
// to anything on real Mega Drive hardware, so games never receive FM-timer interrupts.
class MdOpnInterface : public ymfm::ymfm_interface, public ISerializable
{
private:
	ymfm::ym2612 _opn;
	uint32_t _timers[2] = {};
	uint32_t _busyCounter = 0;

public:
	MdOpnInterface() : _opn(*this)
	{
		_opn.reset();
	}

	void ymfm_set_busy_end(uint32_t clocks) override
	{
		_busyCounter = clocks;
	}

	bool ymfm_is_busy() override
	{
		return _busyCounter != 0;
	}

	void ymfm_set_timer(uint32_t timerId, int32_t duration) override
	{
		_timers[timerId] = duration < 0 ? 0 : (uint32_t)duration;
	}

	void Exec()
	{
		if(_busyCounter) {
			_busyCounter--;
		}

		if(_timers[0] && --_timers[0] == 0) {
			m_engine->engine_timer_expired(0);
		}

		if(_timers[1] && --_timers[1] == 0) {
			m_engine->engine_timer_expired(1);
		}
	}

	uint8_t Read(uint8_t offset)
	{
		return _opn.read(offset);
	}

	void Write(uint8_t offset, uint8_t value)
	{
		_opn.write(offset, value);
	}

	uint32_t GetSampleRate(uint32_t clockRate)
	{
		return _opn.sample_rate(clockRate);
	}

	void GenerateSamples(vector<int16_t>& samples)
	{
		ymfm::ym2612::output_data output;
		_opn.generate(&output, 1);

		//ym2612::generate() already applies each FM channel's L/R panning bits (set via
		//registers $B4-$B6) and sums into a stereo pair, unlike ymf288 (OpnInterface's chip)
		//which needs its extra SSG output folded in manually - nothing else to add here.
		samples.push_back(output.data[0]);
		samples.push_back(output.data[1]);
	}

	void Serialize(Serializer& s) override
	{
		vector<uint8_t> opnData;
		ymfm::ymfm_saved_state state = ymfm::ymfm_saved_state(opnData, s.IsSaving());

		SVArray(_timers, 2);
		SV(_busyCounter);

		if(s.IsSaving()) {
			_opn.save_restore(state);
			SVVector(opnData);
		} else {
			SVVector(opnData);
			_opn.save_restore(state);
		}
	}
};

// Drives the YM2612 FM synth chip from the 68000's own clock - on real Mega Drive hardware
// the YM2612 is clocked at masterClock/7, the same divisor used for the 68000 itself (see
// ares/md/opn2/opn2.cpp), so its input clock exactly matches MdMemoryManager's own
// GetCpuCycleCount() unit and Run() below can advance it 1:1 against that count with no
// separate ratio bookkeeping (contrast with Core/NES/Epsm.cpp's GetTargetClock(), which
// needs one because the EPSM's 8MHz clock doesn't line up with the NES CPU clock).
//
// Follows the same three-layer shape as Core/NES/Epsm.h/.cpp: interface class above (talks
// to ymfm) + this clock-driven wrapper (paces sample generation, resamples, and feeds
// Mesen's SoundMixer via IAudioProvider). Both the 68000 (through MdMemoryManager's
// $A00000-$A0FFFF Z80-bus window) and the Z80 (directly, at its own $4000-$5FFF) reach this
// same instance - see MdMemoryManager::GetOpn2() and MdZ80::BusReadInternal/BusWriteInternal.
class MdOpn2 final : public IAudioProvider, public ISerializable
{
private:
	Emulator* _emu = nullptr;
	MdOpnInterface _interface;

	uint32_t _clockRate = 0;   //YM2612 input clock = masterClock/7
	uint64_t _clockCounter = 0;
	uint8_t _sampleClockCounter = 0;

	vector<int16_t> _samples;
	HermiteResampler _resampler;

public:
	MdOpn2(Emulator* emu, uint32_t masterClockRate);
	~MdOpn2();

	uint8_t Read(uint8_t offset) { return _interface.Read(offset); }
	void Write(uint8_t offset, uint8_t value) { _interface.Write(offset, value); }

	//Advances the chip up to the given cumulative 68k cycle count (the YM2612's own clock
	//domain, see class comment above) - called from MdMemoryManager's Idle/Wait hooks,
	//mirroring how the VDP and Z80 are advanced from the same hooks.
	void Run(uint64_t cpuCycleCount);

	void MixAudio(int16_t* out, uint32_t sampleCount, uint32_t sampleRate) override;

	void Serialize(Serializer& s) override;
};

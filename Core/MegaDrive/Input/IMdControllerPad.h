#pragma once
#include "pch.h"

//Minimal interface exposed by Genesis/Mega Drive controller-port peripherals (3-button and
//6-button pads) so MdControlManager can drive the TH-multiplexed protocol without going through
//BaseControlDevice's generic byte-addressed ReadRam/WriteRam interface (which models consoles -
//NES, SMS, PCE - whose pads are addressed by a fixed bus location). The Genesis pad protocol
//instead depends entirely on the TH output line (bit 6 of the port's data register) and, for
//6-button pads, a rolling counter tied to how many times TH has toggled and how much real time
//has passed since the last toggle - see control-pad.cpp/fighting-pad.cpp in ares' md/controller/
//for the reference implementation this mirrors.
class IMdControllerPad
{
public:
	virtual ~IMdControllerPad() {}

	//Returns the 6 meaningful (already active-low) data bits for the requested TH state, exactly
	//as they'd appear on the pad's DE-9 pins. Bits 6-7 aren't part of this - MdControlManager
	//composites those in separately based on the port's control (direction) register and the
	//last value written to the data register (see MdControlManager::ReadDataRegister).
	virtual uint8_t ReadData(bool th) = 0;

	//Called every time the 68000 writes the port's data register, with TH decoded from bit 6 of
	//that write and the current 68000 cycle count. cpuCycle is only meaningful to Md6ButtonPad,
	//which uses it to time out its TH-cycle counter back to 0 after ~1.6ms of inactivity (see
	//Md6ButtonPad.h) - MdControlPad ignores it entirely.
	virtual void WriteTH(bool th, uint64_t cpuCycle) = 0;
};

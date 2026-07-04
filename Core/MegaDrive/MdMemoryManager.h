#pragma once
#include "pch.h"
#include "MegaDrive/MdCpu.h"
#include "MegaDrive/MdCart.h"
#include "Debugger/AddressInfo.h"
#include "Utilities/ISerializable.h"

class Emulator;
class MdControlManager;
class MdOpn2;
class MdVdp;
class MdZ80;
class Serializer;
struct MdHeaderInfo;

// Implements the Mega Drive 68000 bus decode (cartridge ROM, 64KB work RAM, the Z80/bus
// arbitration registers at $A00000-$A1FFFF, and open-bus placeholders for the remaining
// I/O/expansion regions added in later phases).
//
// This inherits MdCpu directly rather than holding a separate MdCpu instance:
// MdCpu's bus hooks (Idle/Wait/Read/Write) are pure virtual by design (see MdCpu.h),
// and since implementing them *is* the memory manager's entire job, combining the
// two avoids an unnecessary adapter class - the same shape ares uses for its own
// "CPU" class (M68000 + bus glue combined).
class MdMemoryManager : public MdCpu, public ISerializable
{
private:
	//Cartridge ROM banking + optional battery SRAM (see MdCart.h) - a plain value member (not
	//heap-allocated like MdZ80/MdOpn2 below) since it holds no large fixed-size aggregates of its
	//own, just a couple of vectors and small fixed arrays.
	MdCart _cart;

	uint8_t _workRam[0x10000] = {};

	uint64_t _cpuCycleCount = 0;

	MdVdp* _vdp = nullptr;
	MdControlManager* _controlManager = nullptr;

	//Heap-allocated (rather than a plain value member) deliberately: MdMemoryManager already
	//embeds MdCpu's large 65536-entry instruction dispatch table, and co-locating MdZ80's own
	//constructor-initialized sub-objects (see MdZ80.h's Register16) inside that same very large
	//aggregate triggered a miscompilation under -O3 (the Register16 members' pointer fields
	//were left null at runtime despite correct source, reproducible and fixed by this change) -
	//giving MdZ80 its own independent heap allocation avoids it. Matches the ownership shape
	//already used for MdVdp elsewhere (owned by MdConsole, referenced here by pointer).
	unique_ptr<MdZ80> _z80;

	//Same heap-allocation reasoning as _z80 above; also needs an Emulator* (for SoundMixer
	//registration) and the console's master clock rate, neither of which this class knows
	//about until SetEmulator() is called (see MdConsole::LoadRom) - constructed in PowerOn().
	Emulator* _emu = nullptr;
	uint32_t _masterClockRate = 0;
	unique_ptr<MdOpn2> _opn2;

	uint16_t OpenBus() { return 0xFFFF; }

	uint8_t ReadByteInternal(uint32_t addr);
	uint8_t ReadByte(uint32_t addr);
	void WriteByte(uint32_t addr, uint8_t value);

public:
	MdMemoryManager();
	~MdMemoryManager();

	void LoadRom(vector<uint8_t>& romData, const MdHeaderInfo& headerInfo);
	void PowerOn();

	void SaveBattery() { _cart.SaveBattery(); }

	void SetVdp(MdVdp* vdp) { _vdp = vdp; }
	void SetControlManager(MdControlManager* controlManager) { _controlManager = controlManager; }
	void AddDmaCycles(uint32_t cycles) { _cpuCycleCount += cycles; }

	//Called once from MdConsole::LoadRom before PowerOn() - the YM2612 wrapper (constructed
	//in PowerOn) needs both an Emulator* (to reach SoundMixer) and the console's fixed master
	//clock rate (its own input clock is masterClock/7, see MdOpn2's header comment).
	void SetEmulator(Emulator* emu, uint32_t masterClockRate) { _emu = emu; _masterClockRate = masterClockRate; }

	uint64_t GetCpuCycleCount() { return _cpuCycleCount; }

	MdZ80* GetZ80() { return _z80.get(); }
	MdOpn2* GetOpn2() { return _opn2.get(); }
	MdCart* GetCart() { return &_cart; }

	//Debugger hooks (Phase 8)
	uint8_t* GetWorkRam() { return _workRam; }
	uint32_t GetWorkRamSize() { return sizeof(_workRam); }
	//Bypasses cheat codes (which only intercept the live CPU/DMA read path in ReadByte below) so
	//the debugger's memory viewer shows the real underlying data, matching SNES's Peek() convention.
	uint8_t DebugRead(uint32_t addr) { return ReadByteInternal(addr & 0xFFFFFF); }
	void DebugWrite(uint32_t addr, uint8_t value) { WriteByte(addr & 0xFFFFFF, value); }
	AddressInfo GetAbsoluteAddress(uint32_t addr);

	//Byte-granularity access to the 68k bus, used by the Z80 core for its $7F00-$7FFF (VDP)
	//and $8000-$FFFF (bank window) address ranges - see MdZ80::BusReadInternal/WriteInternal.
	//Functionally correct data movement is what matters here; this does not model bus
	//contention/wait-state timing between the two CPUs (an intentional simplification, see
	//MdMemoryManager.cpp).
	uint8_t Read68kBusByte(uint32_t address);
	void Write68kBusByte(uint32_t address, uint8_t value);

	void Idle(uint32_t clocks) override;
	void Wait(uint32_t clocks) override;
	uint16_t Read(bool upper, bool lower, uint32_t address, uint16_t data = 0) override;
	void Write(bool upper, bool lower, uint32_t address, uint16_t data) override;

	void Serialize(Serializer& s) override;
};

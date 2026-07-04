#include "pch.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/MdControlManager.h"
#include "MegaDrive/MdOpn2.h"
#include "MegaDrive/MdVdp.h"
#include "MegaDrive/MdZ80.h"
#include "Shared/Emulator.h"
#include "Shared/MemoryType.h"
#include "Shared/CheatManager.h"
#include "Utilities/Serializer.h"

//Defined here (rather than defaulted inline in the header) because MdZ80 is only
//forward-declared there - unique_ptr's destructor needs the complete type, which is only
//visible once MdZ80.h is included above.
MdMemoryManager::MdMemoryManager()
{
}

MdMemoryManager::~MdMemoryManager()
{
}

void MdMemoryManager::LoadRom(vector<uint8_t>& romData, const MdHeaderInfo& headerInfo)
{
	//_emu must already be set (see MdConsole::LoadRom, which now calls SetEmulator() before
	//LoadRom() specifically so the cartridge's SRAM battery file can be loaded here)
	_cart.Init(_emu, romData, headerInfo);
}

void MdMemoryManager::PowerOn()
{
	MdCpu::PowerOn();
	_cpuCycleCount = 0;
	memset(_workRam, 0, sizeof(_workRam));
	_cart.PowerOn();

	_z80 = std::make_unique<MdZ80>();
	_z80->Init(this);
	_z80->PowerOn();

	_opn2 = std::make_unique<MdOpn2>(_emu, _masterClockRate);

	//Simulate the 68000's built-in reset sequence: fetch the initial SP/PC from the
	//reset vector table at $000000-$000007, then prime the prefetch queue - mirrors
	//ares' CPU::main() handling of a pending Reset interrupt (ares/md/cpu/cpu.cpp)
	r.a[7] = ((uint32_t)Read(true, true, 0) << 16) | Read(true, true, 2);
	r.pc = ((uint32_t)Read(true, true, 4) << 16) | Read(true, true, 6);
	Prefetch();
	Prefetch();

	//Debugger hooks (Phase 8): register the raw backing buffers for the memory viewer/CDL/etc.
	//Purely additive - RegisterMemory() just records a pointer+size pair for the debugger and has
	//no effect at all when no debugger is attached (see Emulator::RegisterMemory/GetMemory).
	if(_emu) {
		_emu->RegisterMemory(MemoryType::MdCartRom, _cart.GetRomBuffer(), _cart.GetRomSize());
		if(_cart.HasSram()) {
			_emu->RegisterMemory(MemoryType::MdCartRam, _cart.GetSramBuffer(), _cart.GetSramSize());
		}
		_emu->RegisterMemory(MemoryType::MdWorkRam, _workRam, sizeof(_workRam));
		_emu->RegisterMemory(MemoryType::MdZ80Ram, _z80->GetRamBuffer(), _z80->GetRamBufferSize());
	}
}

void MdMemoryManager::Idle(uint32_t clocks)
{
	_cpuCycleCount += clocks;
	if(_vdp) {
		_vdp->Run(_cpuCycleCount);
	}
	_z80->Run(_cpuCycleCount);
	if(_opn2) {
		_opn2->Run(_cpuCycleCount);
	}
}

void MdMemoryManager::Wait(uint32_t clocks)
{
	_cpuCycleCount += clocks;
	if(_vdp) {
		_vdp->Run(_cpuCycleCount);
	}
	_z80->Run(_cpuCycleCount);
	if(_opn2) {
		_opn2->Run(_cpuCycleCount);
	}
}

uint8_t MdMemoryManager::Read68kBusByte(uint32_t address)
{
	//Reuses the same word-oriented Read() the 68000 itself uses (see ares' md/apu/bus.cpp
	//APU::readExternal(), which does the equivalent odd/even byte-lane selection)
	address &= 0xFFFFFF;
	bool odd = (address & 1) != 0;
	uint16_t word = Read(!odd, odd, address & ~1u);
	return odd ? (uint8_t)word : (uint8_t)(word >> 8);
}

void MdMemoryManager::Write68kBusByte(uint32_t address, uint8_t value)
{
	address &= 0xFFFFFF;
	bool odd = (address & 1) != 0;
	uint16_t data = ((uint16_t)value << 8) | value;
	Write(!odd, odd, address & ~1u, data);
}

uint16_t MdMemoryManager::Read(bool upper, bool lower, uint32_t address, uint16_t data)
{
	address &= 0xFFFFFF;
	if(_vdp && address >= 0xC00000 && address < 0xE00000) {
		//VDP data/control ports + HV counter (word-oriented device)
		return _vdp->Read(upper, lower, address, data);
	}

	uint16_t result = 0;
	if(upper) {
		result |= (uint16_t)ReadByte(address & ~1u) << 8;
	}
	if(lower) {
		result |= (uint16_t)ReadByte(address | 1u);
	}
	return result;
}

void MdMemoryManager::Write(bool upper, bool lower, uint32_t address, uint16_t data)
{
	address &= 0xFFFFFF;
	if(_vdp && address >= 0xC00000 && address < 0xE00000) {
		_vdp->Write(upper, lower, address, data);
		return;
	}

	if(upper) {
		WriteByte(address & ~1u, (uint8_t)(data >> 8));
	}
	if(lower) {
		WriteByte(address | 1u, (uint8_t)data);
	}
}

uint8_t MdMemoryManager::ReadByte(uint32_t addr)
{
	uint8_t value = ReadByteInternal(addr);
	if(_emu && _emu->GetCheatManager()->HasCheats<CpuType::M68k>()) {
		_emu->GetCheatManager()->ApplyCheat<CpuType::M68k>(addr, value);
	}
	return value;
}

uint8_t MdMemoryManager::ReadByteInternal(uint32_t addr)
{
	if(addr < 0x400000) {
		//Cartridge ROM (bank-switched) + optional SRAM - see MdCart
		return _cart.ReadByte(addr);
	}

	if(addr >= 0xA130F0 && addr <= 0xA130FF) {
		//SSF2-style bank-switch/SRAM-enable registers (see MdCart.h). Other pirate mappers
		//(Realtec/Game Genie, out of scope for this phase) use other offsets within the broader
		//$A13000-$A13FFF window; only $A130F0-$A130FE are implemented here.
		return _cart.ReadRegister(addr & 0xFF);
	}

	if(addr >= 0xE00000) {
		//64KB work RAM, mirrored throughout $E00000-$FFFFFF
		return _workRam[addr & 0xFFFF];
	}

	if(addr >= 0xA00000 && addr <= 0xA0FFFF) {
		//68k's view of the Z80's own address space. Real hardware only lets this through once
		//the 68k has requested (and been granted) the bus - reads return garbage otherwise -
		//but per this phase's documented simplification we let it always pass through (real
		//games always request the bus before touching Z80 RAM anyway). Mirrors ares' bit-15
		//masking: only $0000-$7FFF of the Z80's map (RAM/YM2612/bank register) is reachable
		//this way, never the $8000-$FFFF 68k window.
		return _z80->BusRead((uint16_t)((addr - 0xA00000) & 0x7FFF));
	}

	if(addr >= 0xA10000 && addr <= 0xA100FF) {
		//Controller port data/control registers ($A10002/$A10004 data, $A10008/$A1000A control)
		//plus their unused extension-port/serial siblings, mirrored every 0x20 bytes up to
		//$A100FF (real hardware only decodes address bits 0-4 here - see ares' CPU::readIO,
		//which does the equivalent `address.bit(5,7) = 0`). Reads mirror the same byte onto both
		//the upper and lower half of a word read (matching readIO's `data.byte(1)=data.byte(0)`),
		//so odd/even addressing doesn't matter here the way it does for writes. `& 0x1E` (not
		//0x1F) deliberately drops the odd/even bit so both byte lanes of a given word resolve to
		//the same register identity - ares' own register map (CPU::readIO/writeIO) is expressed
		//in terms of the even/word-aligned address (e.g. $A10002), never its odd companion byte.
		return _controlManager ? _controlManager->ReadIoRegister(addr & 0x1E) : (OpenBus() & 0xFF);
	}

	if(addr >= 0xA11100 && addr <= 0xA111FF) {
		//$A11100 bus request/status register (word register; only the upper byte/bit 8 is
		//meaningful). Bit 8 = 1 while the Z80 hasn't relinquished the bus yet, 0 once granted -
		//this phase grants the bus immediately on request rather than modeling the real short
		//grant latency (see MdZ80::IsBusGranted).
		if((addr & 1) == 0) {
			return _z80->IsBusGranted() ? 0x00 : 0x01;
		}
		return OpenBus() & 0xFF;
	}

	if(addr >= 0xA11200 && addr <= 0xA112FF) {
		//$A11200 Z80 reset register - write-only on real hardware; reads are open bus
		return OpenBus() & 0xFF;
	}

	//$400000-$9FFFFF, $A10100-$A10FFF (unused I/O), $A14000+ (TMSS), VDP ($C00000-$DFFFFF), and
	//unmapped/expansion (Mega CD/32X) regions - all added in later phases; treated as open bus
	//for now
	return OpenBus() & 0xFF;
}

AddressInfo MdMemoryManager::GetAbsoluteAddress(uint32_t addr)
{
	addr &= 0xFFFFFF;

	if(addr < 0x400000) {
		return _cart.GetAbsoluteAddress(addr);
	}

	if(addr >= 0xE00000) {
		return { (int32_t)(addr & 0xFFFF), MemoryType::MdWorkRam };
	}

	if(addr >= 0xA00000 && addr <= 0xA0FFFF) {
		uint16_t z80Addr = (uint16_t)((addr - 0xA00000) & 0x7FFF);
		if(z80Addr < 0x2000) {
			return { z80Addr, MemoryType::MdZ80Ram };
		}
	}

	//SRAM-enable/bank-switch registers, controller I/O, Z80 bus-arbitration registers, VDP ports,
	//and unmapped/expansion regions don't correspond to a fixed byte in a debugger-visible buffer
	return { -1, MemoryType::None };
}

void MdMemoryManager::WriteByte(uint32_t addr, uint8_t value)
{
	if(addr < 0x400000) {
		//Cartridge ROM (writes ignored, see MdCart::WriteByte) + optional SRAM
		_cart.WriteByte(addr, value);
		return;
	}

	if(addr >= 0xA130F0 && addr <= 0xA130FF) {
		_cart.WriteRegister(addr & 0xFF, value);
		return;
	}

	if(addr >= 0xE00000) {
		_workRam[addr & 0xFFFF] = value;
		return;
	}

	if(addr >= 0xA00000 && addr <= 0xA0FFFF) {
		_z80->BusWrite((uint16_t)((addr - 0xA00000) & 0x7FFF), value);
		return;
	}

	if(addr >= 0xA10000 && addr <= 0xA100FF) {
		//Only odd-address (lower byte) writes take effect on real hardware - a 68k word write's
		//upper byte is silently ignored here (see ares' CPU::writeIO: `if(!lower) return`)
		if((addr & 1) != 0 && _controlManager) {
			//`& 0x1E`, same reasoning as the read side above - the register identity is the
			//word-aligned address even though the actual triggering write is always to the odd
			//(lower) byte of that word
			_controlManager->WriteIoRegister(addr & 0x1E, value);
		}
		return;
	}

	if(addr >= 0xA11100 && addr <= 0xA111FF) {
		//Upper byte write only (68k word write to $A11100); bit 0 of that byte is bit 8 of the
		//word, i.e. the busreq line
		if((addr & 1) == 0) {
			_z80->SetBusRequest((value & 0x01) != 0);
		}
		return;
	}

	if(addr >= 0xA11200 && addr <= 0xA112FF) {
		if((addr & 1) == 0) {
			_z80->SetResetLine((value & 0x01) != 0);
		}
		return;
	}

	//Remaining I/O/VDP/expansion writes are no-ops until their owning phases add real handling
}

void MdMemoryManager::Serialize(Serializer& s)
{
	//68000 register file (this class *is* the CPU - see MdCpu inheritance above). MdCpu is
	//deliberately kept free of any Serializer dependency (it's validated standalone against
	//SingleStepTests), so its public register struct is streamed here rather than in MdCpu.
	//The prefetch queue (irc/ir/ird) is part of the architectural state and must be saved so
	//execution resumes mid-instruction-stream correctly; the dispatch table is rebuilt at
	//construction and is not state.
	SVArray(r.d, 8);
	SVArray(r.a, 8);
	SV(r.sp); SV(r.pc);
	SV(r.c); SV(r.v); SV(r.z); SV(r.n); SV(r.x);
	SV(r.i); SV(r.s); SV(r.t);
	SV(r.irc); SV(r.ir); SV(r.ird);
	SV(r.stop); SV(r.reset);

	SVArray(_workRam, sizeof(_workRam));
	SV(_cpuCycleCount);

	//Cartridge (bank registers/SRAM-enable/SRAM contents), Z80 (+ its RAM/bank/arbitration
	//lines) and the YM2612. The VDP and control manager are owned by MdConsole and serialized
	//there. MdCart holds no cached pointers, so no post-load mapping refresh is needed.
	SV(_cart);
	SV(_z80);
	SV(_opn2);
}

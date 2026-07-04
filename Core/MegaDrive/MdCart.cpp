#include "pch.h"
#include "MegaDrive/MdCart.h"
#include "Shared/Emulator.h"
#include "Shared/BatteryManager.h"
#include "Utilities/Serializer.h"

void MdCart::Init(Emulator* emu, vector<uint8_t>& romData, const MdHeaderInfo& headerInfo)
{
	_emu = emu;
	_prgRom = romData;

	uint32_t size = (uint32_t)_prgRom.size();
	uint32_t pow2 = 1;
	while(pow2 < size) {
		pow2 <<= 1;
	}
	_romSizeMask = pow2 - 1;

	_sramPresent = headerInfo.HasSram;
	_sramBattery = headerInfo.SramBattery;
	_sramType = headerInfo.SramType;
	_sramStart = headerInfo.SramStart;
	_sramEnd = headerInfo.SramEnd;

	if(_sramPresent) {
		uint32_t rangeSize = _sramEnd - _sramStart + 1;
		//Word-wide SRAM has independent data on every byte lane; byte-wide SRAM (odd/even-only)
		//only has real data every other byte, so its backing store is half the declared address
		//range (see MdCart.h's ares board.hpp reference for the uram/lram/wram distinction)
		uint32_t dataSize = (_sramType == MdSramType::Word) ? rangeSize : (rangeSize + 1) / 2;
		_sram.resize(dataSize, 0xFF);
		LoadBattery();
	}
}

void MdCart::PowerOn()
{
	//Identity bank mapping: switchable window N defaults to physical 512KB segment N. Combined
	//with MapRomAddress()'s mirroring, this reproduces the old flat/mirrored ROM behavior exactly
	//for any cartridge that never writes to the bank-switch registers.
	for(int i = 0; i < 8; i++) {
		_romBank[i] = (uint8_t)i;
	}

	//Real cartridges essentially never leave $A130F0 unwritten while still expecting SRAM to work
	//(many boards don't wire the enable line's inverse - the register is more of a formality than
	//a real gate - see ares' banked.cpp comment on the sibling "writable" bit). Since there's no
	//game database here to special-case known SRAM titles the way ares' per-game manifest does,
	//defaulting SRAM enabled whenever the header declares it present is the safer choice for
	//header-only auto-detection: it matches what most non-database-driven emulators do, and a
	//title that actually disables SRAM via $A130F0 will still work correctly once it does so.
	_ramEnabled = _sramPresent;
}

uint32_t MdCart::MapRomAddress(uint32_t addr)
{
	uint8_t bank = _romBank[(addr >> 19) & 0x07];
	uint32_t physAddr = ((uint32_t)bank << 19) | (addr & 0x7FFFF);

	//Mirror into the actual (possibly non-power-of-2) ROM size - identical formula to the flat
	//implementation this mapper replaces, applied to the bank-remapped physical address instead
	//of the raw 68k address (a no-op remap reproduces the exact old behavior)
	uint32_t offset = physAddr & _romSizeMask;
	if(offset >= _prgRom.size()) {
		offset %= (uint32_t)_prgRom.size();
	}
	return offset;
}

uint32_t MdCart::SramIndex(uint32_t addr)
{
	uint32_t rel = addr - _sramStart;
	return _sramType == MdSramType::Word ? rel : (rel >> 1);
}

uint8_t MdCart::ReadSram(uint32_t addr)
{
	uint32_t index = SramIndex(addr);
	if(index >= _sram.size()) {
		return 0xFF;
	}
	//Byte-wide SRAM (odd/even-only wiring) only has 8 real data lines, mirrored onto both byte
	//lanes of the 68k's data bus on reads regardless of which lane's address was used to access
	//it (see ares standard.cpp/banked.cpp's "* 0x0101" word-read duplication) - naturally reproduced
	//here since SramIndex() collapses both lanes of a byte-wide pair onto the same backing byte
	return _sram[index];
}

void MdCart::WriteSram(uint32_t addr, uint8_t value)
{
	bool isOdd = (addr & 1) != 0;
	if(_sramType == MdSramType::ByteOdd && !isOdd) {
		//Wrong lane for an odd-wired chip - the real chip's data pins simply aren't connected here
		return;
	}
	if(_sramType == MdSramType::ByteEven && isOdd) {
		return;
	}

	uint32_t index = SramIndex(addr);
	if(index < _sram.size()) {
		_sram[index] = value;
	}
}

uint8_t MdCart::ReadByte(uint32_t addr)
{
	if(_prgRom.empty()) {
		return 0xFF;
	}

	if(_ramEnabled && IsSramAddress(addr)) {
		return ReadSram(addr);
	}

	return _prgRom[MapRomAddress(addr)];
}

void MdCart::WriteByte(uint32_t addr, uint8_t value)
{
	if(_ramEnabled && IsSramAddress(addr)) {
		WriteSram(addr, value);
	}

	//Plain ROM writes are ignored - SSF2-style carts only reprogram banks via the $A130Fx I/O
	//registers below, never via writes to the ROM address space itself
}

uint8_t MdCart::ReadRegister(uint32_t addr)
{
	//$A130F0-$A130FE are write-only latches on real hardware (ares' readIO() for these boards
	//just returns the data already on the bus, unchanged) - open bus from here, same as the
	//memory manager's other open-bus regions
	(void)addr;
	return 0xFF;
}

void MdCart::WriteRegister(uint32_t addr, uint8_t value)
{
	//Only the odd (lower-byte) half of a word write takes effect on real hardware - same
	//pattern as the controller I/O registers (see MdMemoryManager::WriteByte)
	if((addr & 1) == 0) {
		return;
	}

	switch(addr & 0xFE) {
		case 0xF0:
			_ramEnabled = (value & 0x01) != 0;
			//The "writable" bit (0x02) is deliberately not enforced - ares' banked.cpp notes that
			//real games essentially never wire it to the SRAM chip's /WE line, so honoring it would
			//just break compatibility for no real benefit
			break;

		case 0xF2: _romBank[1] = value & 0x3F; break;
		case 0xF4: _romBank[2] = value & 0x3F; break;
		case 0xF6: _romBank[3] = value & 0x3F; break;
		case 0xF8: _romBank[4] = value & 0x3F; break;
		case 0xFA: _romBank[5] = value & 0x3F; break;
		case 0xFC: _romBank[6] = value & 0x3F; break;
		case 0xFE: _romBank[7] = value & 0x3F; break;
		default: break;
	}
}

AddressInfo MdCart::GetAbsoluteAddress(uint32_t addr)
{
	if(_prgRom.empty()) {
		return { -1, MemoryType::None };
	}

	if(_ramEnabled && IsSramAddress(addr)) {
		uint32_t index = SramIndex(addr);
		if(index < _sram.size()) {
			return { (int32_t)index, MemoryType::MdCartRam };
		}
		return { -1, MemoryType::None };
	}

	return { (int32_t)MapRomAddress(addr), MemoryType::MdCartRom };
}

void MdCart::LoadBattery()
{
	if(!_sramPresent || !_sramBattery || !_emu) {
		return;
	}
	_emu->GetBatteryManager()->LoadBattery(".sav", _sram.data(), (uint32_t)_sram.size());
}

void MdCart::SaveBattery()
{
	if(!_sramPresent || !_sramBattery || !_emu) {
		return;
	}
	_emu->GetBatteryManager()->SaveBattery(".sav", _sram.data(), (uint32_t)_sram.size());
}

void MdCart::Serialize(Serializer& s)
{
	//Only the mutable mapper state is saved: the ROM buffer, its size mask, and the SRAM
	//presence/type/range are all re-derived from the ROM/header by Init() (which runs before any
	//save state is loaded), so they never change and don't belong in the state. The runtime-mutable
	//state is the SRAM-enable register ($A130F0), the 7 switchable bank registers ($A130F2-FE),
	//and the SRAM contents.
	SV(_ramEnabled);
	SVArray(_romBank, 8);
	if(_sramPresent) {
		SVArray(_sram.data(), (uint32_t)_sram.size());
	}
}

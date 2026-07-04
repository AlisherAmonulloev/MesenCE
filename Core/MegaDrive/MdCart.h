#pragma once
#include "pch.h"
#include "MegaDrive/MdTypes.h"
#include "Debugger/AddressInfo.h"
#include "Utilities/ISerializable.h"

class Emulator;
class Serializer;

// Implements Sega Genesis/Mega Drive cartridge ROM banking + optional battery-backed SRAM as a
// single flexible mapper, matching the combined behavior of ares' "standard" and "banked" cartridge
// boards (ares/md/cartridge/board/standard.cpp, banked.cpp - deliberately near-identical there,
// merged into one implementation here): 7 switchable 512KB (0x80000-byte) ROM banking windows at
// $080000-$3FFFFF selected via 7 registers at $A130F2/F4/F6/F8/FA/FC/FE (the first window,
// $000000-$07FFFF, is always fixed to physical bank 0), plus an enable register at $A130F0, plus
// SRAM whose presence/type/address range is auto-detected from the ROM header's "RA" signature at
// $1B0-$1BB (see MdConsole::ParseHeader) - there's no game database in this codebase to draw that
// information from instead, unlike ares' per-game manifest-driven approach.
//
// Cartridges that never touch the bank-switch/SRAM registers (the majority of games) naturally
// degrade to plain mirrored-ROM behavior: PowerOn() installs an identity bank mapping (bank N of
// the switchable windows maps to physical 512KB segment N), which combined with MapRomAddress()'s
// same size-mirroring formula the old flat implementation used, reproduces the exact previous
// behavior for any ROM that doesn't reprogram the banks.
//
// Out of scope for this phase (see Phase 7 notes): SVP (Virtua Racing's DSP coprocessor), J-Cart
// (extra controller ports wired through cart space), Realtec/Game Genie (pirate/cheat-cart
// mappers), I2C EEPROM (M24C - ares/component/serial/m24c/). All are rare/single-game-specific
// relative to plain ROM banking + SRAM, which cover the vast majority of licensed cartridges.
class MdCart : public ISerializable
{
private:
	vector<uint8_t> _prgRom;
	uint32_t _romSizeMask = 0;

	uint8_t _romBank[8] = {};

	bool _sramPresent = false;
	bool _sramBattery = false;
	MdSramType _sramType = MdSramType::None;
	uint32_t _sramStart = 0;
	uint32_t _sramEnd = 0;
	vector<uint8_t> _sram;

	bool _ramEnabled = false;

	Emulator* _emu = nullptr;

	uint32_t MapRomAddress(uint32_t addr);
	bool IsSramAddress(uint32_t addr) { return _sramPresent && addr >= _sramStart && addr <= _sramEnd; }
	uint32_t SramIndex(uint32_t addr);

	uint8_t ReadSram(uint32_t addr);
	void WriteSram(uint32_t addr, uint8_t value);

public:
	void Init(Emulator* emu, vector<uint8_t>& romData, const MdHeaderInfo& headerInfo);
	void PowerOn();

	//Cartridge ROM/SRAM address space ($000000-$3FFFFF)
	uint8_t ReadByte(uint32_t addr);
	void WriteByte(uint32_t addr, uint8_t value);

	//Bank-switch/SRAM-enable registers ($A130F0-$A130FE)
	uint8_t ReadRegister(uint32_t addr);
	void WriteRegister(uint32_t addr, uint8_t value);

	void LoadBattery();
	void SaveBattery();

	//Debugger hooks (Phase 8) - read-only accessors for MemoryDumper buffer registration
	//(MdCartRom/MdCartRam) and for CPU-address -> absolute-address translation. Purely additive;
	//no existing behavior is changed.
	uint8_t* GetRomBuffer() { return _prgRom.empty() ? nullptr : _prgRom.data(); }
	uint32_t GetRomSize() { return (uint32_t)_prgRom.size(); }
	uint8_t* GetSramBuffer() { return _sram.empty() ? nullptr : _sram.data(); }
	uint32_t GetSramSize() { return (uint32_t)_sram.size(); }
	bool HasSram() { return _sramPresent; }

	AddressInfo GetAbsoluteAddress(uint32_t addr);

	void Serialize(Serializer& s) override;
};

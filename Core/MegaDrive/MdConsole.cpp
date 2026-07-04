#include "pch.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdControlManager.h"
#include "MegaDrive/MdDefaultVideoFilter.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/MdVdp.h"
#include "Shared/Emulator.h"
#include "Shared/MessageManager.h"
#include "Utilities/VirtualFile.h"
#include "Utilities/Serializer.h"
#include "Utilities/StringUtilities.h"
#include "Utilities/HexUtilities.h"

MdConsole::MdConsole(Emulator* emu)
{
	_emu = emu;
}

MdConsole::~MdConsole()
{
}

void MdConsole::DeinterleaveSmd(vector<uint8_t>& romData)
{
	//Super Magic Drive format: 512-byte header followed by 16kb blocks, each block storing
	//all even bytes in its first half and all odd bytes in its second half
	if(romData.size() <= 512) {
		return;
	}

	romData.erase(romData.begin(), romData.begin() + 512);

	constexpr uint32_t blockSize = 0x4000;
	vector<uint8_t> output(romData.size());
	for(uint32_t offset = 0; offset < romData.size(); offset += blockSize) {
		uint32_t size = std::min(blockSize, (uint32_t)romData.size() - offset);
		uint32_t half = size / 2;
		for(uint32_t i = 0; i < half; i++) {
			output[offset + i * 2 + 1] = romData[offset + i];
			output[offset + i * 2] = romData[offset + half + i];
		}
	}

	romData = std::move(output);
}

void MdConsole::ParseHeader(const vector<uint8_t>& romData)
{
	_headerInfo = {};
	if(romData.size() < 0x200) {
		return;
	}

	auto readField = [&](uint32_t offset, uint32_t length) {
		return StringUtilities::Trim(StringUtilities::GetString((uint8_t*)romData.data() + offset, length));
	};

	_headerInfo.SystemType = readField(0x100, 16);
	_headerInfo.DomesticName = readField(0x120, 48);
	_headerInfo.OverseasName = readField(0x150, 48);
	_headerInfo.SerialNumber = readField(0x180, 14);
	_headerInfo.Checksum = (romData[0x18E] << 8) | romData[0x18F];
	_headerInfo.RegionCode = readField(0x1F0, 16);

	//Cartridge SRAM info: a 12-byte "extra memory" field at $1B0-$1BB, per the Sega Genesis
	//Software Manual - "RA" signature, a 1-byte RAM type code, a fixed $20 byte, then big-endian
	//32-bit start/end addresses. Type byte values (verified against Genesis technical references,
	//e.g. plutiedev.com/rom-header, rather than assumed from ares' manifest-driven code path,
	//which reads this from a per-game database instead of the header directly):
	//  $A0 = 16-bit, not battery-backed      $E0 = 16-bit, battery-backed
	//  $B0 = 8-bit even bytes, not backed    $F0 = 8-bit even bytes, battery-backed
	//  $B8 = 8-bit odd bytes, not backed     $F8 = 8-bit odd bytes, battery-backed
	if(romData.size() >= 0x1BC && romData[0x1B0] == 'R' && romData[0x1B1] == 'A') {
		uint8_t sramTypeByte = romData[0x1B2];
		uint32_t start = ((uint32_t)romData[0x1B4] << 24) | ((uint32_t)romData[0x1B5] << 16) | ((uint32_t)romData[0x1B6] << 8) | romData[0x1B7];
		uint32_t end = ((uint32_t)romData[0x1B8] << 24) | ((uint32_t)romData[0x1B9] << 16) | ((uint32_t)romData[0x1BA] << 8) | romData[0x1BB];

		MdSramType type = MdSramType::None;
		bool battery = false;
		switch(sramTypeByte) {
			case 0xA0: type = MdSramType::Word; battery = false; break;
			case 0xE0: type = MdSramType::Word; battery = true; break;
			case 0xB0: type = MdSramType::ByteEven; battery = false; break;
			case 0xF0: type = MdSramType::ByteEven; battery = true; break;
			case 0xB8: type = MdSramType::ByteOdd; battery = false; break;
			case 0xF8: type = MdSramType::ByteOdd; battery = true; break;
			default: break;
		}

		//Sanity-check the address range (some ROMs have garbage/placeholder values here) - if it
		//doesn't look like a valid non-empty range within the 24-bit address bus, treat the
		//cartridge as having no SRAM (the safe default)
		if(type != MdSramType::None && end > start && end <= 0xFFFFFF) {
			_headerInfo.HasSram = true;
			_headerInfo.SramBattery = battery;
			_headerInfo.SramType = type;
			_headerInfo.SramStart = start;
			_headerInfo.SramEnd = end;
		}
	}
}

LoadRomResult MdConsole::LoadRom(VirtualFile& romFile)
{
	vector<uint8_t> romData;
	romFile.ReadFile(romData);

	string ext = romFile.GetFileExtension();
	if(ext == ".smd" || ((romData.size() % 0x4000) == 0x200)) {
		DeinterleaveSmd(romData);
	}

	if(romData.size() < 0x200) {
		return LoadRomResult::Failure;
	}

	_filename = romFile.GetFileName();
	_romFormat = RomFormat::Genesis;

	ParseHeader(romData);

	//Region auto-detection based on the cartridge header's region code, as documented in the
	//Sega Genesis Software Manual - real hardware/games rely on this same field
	string regionCode = _headerInfo.RegionCode;
	if(regionCode.find('U') != string::npos || regionCode.find('4') != string::npos) {
		_region = ConsoleRegion::Ntsc;
	} else if(regionCode.find('E') != string::npos || regionCode.find('8') != string::npos) {
		_region = ConsoleRegion::Pal;
	} else if(regionCode.find('J') != string::npos || regionCode.find('1') != string::npos) {
		_region = ConsoleRegion::NtscJapan;
	} else {
		_region = ConsoleRegion::Ntsc;
	}

	_controlManager.reset(new MdControlManager(_emu));

	_memoryManager.reset(new MdMemoryManager());
	_vdp.reset(new MdVdp());

	//SetEmulator() before LoadRom(): the cartridge mapper's SRAM battery load (triggered from
	//within LoadRom(), see MdMemoryManager::LoadRom/MdCart::Init) needs an Emulator* to reach
	//BatteryManager. GetMasterClockRate() only depends on _region, already set above, so this
	//reordering from the original SetEmulator-after-LoadRom sequence is safe.
	_memoryManager->SetEmulator(_emu, GetMasterClockRate());
	_memoryManager->LoadRom(romData, _headerInfo);
	_memoryManager->SetVdp(_vdp.get());
	_memoryManager->SetControlManager(_controlManager.get());
	_controlManager->SetMemoryManager(_memoryManager.get());
	_vdp->SetRegion(_region);
	_vdp->Init(_emu, this, _memoryManager.get());
	_memoryManager->PowerOn();

	//BaseControlManager's constructor already called UpdateControlDevices() once, but since that
	//happens before MdControlManager finishes constructing, virtual dispatch resolved to the
	//base (no-op) implementation rather than this class' override - refresh devices now that
	//everything (config, memory manager) is wired up. Mirrors SmsConsole's LoadRom, which relies
	//on SmsControlManager's own constructor argument list being fully available up front; here
	//we call it explicitly instead since MdControlManager is constructed before MdMemoryManager.
	_controlManager->UpdateControlDevices();

	string title = !_headerInfo.OverseasName.empty() ? _headerInfo.OverseasName : _headerInfo.DomesticName;
	MessageManager::Log("[MegaDrive] Loaded: " + title + " (serial: " + _headerInfo.SerialNumber + ", region: " + _headerInfo.RegionCode + ")");
	MessageManager::Log(
		"[MegaDrive] CPU reset: PC=$" + HexUtilities::ToHex24(_memoryManager->r.pc) +
		" SP=$" + HexUtilities::ToHex(_memoryManager->r.a[7])
	);

	return LoadRomResult::Success;
}

void MdConsole::Reset()
{
	_emu->ReloadRom(true);
}

void MdConsole::RunFrame()
{
	//Derive the frame boundary from the VDP's own frame counter (the VDP is advanced by
	//the CPU's memory-access cycles). After each instruction, check whether a pending VDP
	//interrupt (VBlank/HBlank) is now allowed by the 68000 interrupt mask.
	//
	//Phase 8 (debugger): ProcessInstruction<CpuType::M68k>() is a no-op unless a debugger is
	//attached (see Emulator::ProcessInstruction) - this is the per-instruction hook MdDebugger
	//uses for disassembly/CDL/call-stack tracking, stepping and (execute) breakpoints. It has to
	//be called from here (rather than from inside MdCpu::Instruction() itself, which is
	//deliberately kept free of any Emulator/debugger dependency) because r.pc always points 4
	//bytes past the instruction about to run (see MdDebugger::GetCurrentPc) - reading it *before*
	//Instruction() executes is what makes that computation valid.
	uint32_t frame = _vdp->GetFrameCount();
	while(frame == _vdp->GetFrameCount()) {
		_emu->ProcessInstruction<CpuType::M68k>();
		_memoryManager->Instruction();
		_vdp->PollIrq();
	}

	_frameCount = _vdp->GetFrameCount();
}

void MdConsole::SaveBattery()
{
	if(_memoryManager) {
		_memoryManager->SaveBattery();
	}
}

BaseControlManager* MdConsole::GetControlManager()
{
	return _controlManager.get();
}

ConsoleRegion MdConsole::GetRegion()
{
	return _region;
}

ConsoleType MdConsole::GetConsoleType()
{
	return ConsoleType::MegaDrive;
}

vector<CpuType> MdConsole::GetCpuTypes()
{
	return { CpuType::M68k, CpuType::MdZ80 };
}

RomFormat MdConsole::GetRomFormat()
{
	return _romFormat;
}

double MdConsole::GetFps()
{
	return _region == ConsoleRegion::Pal ? 49.701460 : 59.922743;
}

PpuFrameInfo MdConsole::GetPpuFrame()
{
	PpuFrameInfo frame = {};
	frame.FirstScanline = 0;
	frame.FrameCount = _vdp ? _vdp->GetFrameCount() : _frameCount;
	frame.Width = _vdp ? _vdp->GetFrameWidth() : 320;
	frame.Height = _vdp ? _vdp->GetFrameHeight() : 224;
	frame.ScanlineCount = _vdp ? _vdp->GetScanlineCount() : (_region == ConsoleRegion::Pal ? 313 : 262);
	frame.CycleCount = 3420;
	frame.FrameBufferSize = frame.Width * frame.Height * sizeof(uint16_t);
	frame.FrameBuffer = _vdp ? (uint8_t*)_vdp->GetScreenBuffer() : nullptr;
	return frame;
}

uint32_t MdConsole::GetFrameCount()
{
	return _vdp ? _vdp->GetFrameCount() : _frameCount;
}

BaseVideoFilter* MdConsole::GetVideoFilter(bool getDefaultFilter)
{
	return new MdDefaultVideoFilter(_emu);
}

uint64_t MdConsole::GetMasterClock()
{
	return _memoryManager ? _memoryManager->GetCpuCycleCount() * 7 : 0;
}

uint32_t MdConsole::GetMasterClockRate()
{
	//NTSC/PAL master clock rates used by the 68000's /7 CPU clock divider and the VDP
	return _region == ConsoleRegion::Pal ? 53203424 : 53693175;
}

AudioTrackInfo MdConsole::GetAudioTrackInfo()
{
	return AudioTrackInfo();
}

void MdConsole::ProcessAudioPlayerAction(AudioPlayerActionParams p)
{
}

AddressInfo MdConsole::GetAbsoluteAddress(uint32_t relAddress)
{
	return _memoryManager->GetAbsoluteAddress(relAddress);
}

AddressInfo MdConsole::GetAbsoluteAddress(AddressInfo& relAddress)
{
	if(relAddress.Type != MemoryType::MdMemory || relAddress.Address < 0) {
		//Already an absolute (device-specific) address - e.g. MdVideoRam/MdCram/MdVsram/
		//MdWorkRam/MdCartRom/MdCartRam/MdZ80Ram - or invalid
		return relAddress;
	}

	return GetAbsoluteAddress((uint32_t)relAddress.Address);
}

AddressInfo MdConsole::GetRelativeAddress(AddressInfo& absAddress, CpuType cpuType)
{
	if(cpuType == CpuType::MdZ80) {
		if(absAddress.Type == MemoryType::MdZ80Ram && absAddress.Address >= 0) {
			return { absAddress.Address, MemoryType::MdMemory };
		}
		return { -1, MemoryType::MdMemory };
	}

	switch(absAddress.Type) {
		case MemoryType::MdCartRom:
			//Best-effort: assumes the default/identity bank mapping (accurate for any ROM that
			//never reprograms the SSF2-style bank-switch registers - see MdCart::PowerOn - which
			//covers the vast majority of titles). Titles that actively bank-switch may not have
			//their ROM addresses round-trip back to a CPU address perfectly.
			if(absAddress.Address >= 0 && absAddress.Address < 0x400000) {
				return { absAddress.Address, MemoryType::MdMemory };
			}
			return { -1, MemoryType::MdMemory };

		case MemoryType::MdWorkRam:
			if(absAddress.Address >= 0) {
				return { (int32_t)(0xE00000 + (absAddress.Address & 0xFFFF)), MemoryType::MdMemory };
			}
			return { -1, MemoryType::MdMemory };

		default:
			//MdVideoRam/MdCram/MdVsram/MdCartRam/MdZ80Ram aren't reachable via a fixed CPU address
			return { -1, MemoryType::MdMemory };
	}
}

MdState MdConsole::GetState()
{
	MdState state;
	state.FrameCount = _frameCount;
	if(_memoryManager) {
		for(int i = 0; i < 8; i++) {
			state.Cpu.D[i] = _memoryManager->r.d[i];
			state.Cpu.A[i] = _memoryManager->r.a[i];
		}
		state.Cpu.Sp = _memoryManager->r.a[7];
		state.Cpu.Pc = _memoryManager->r.pc;
		state.Cpu.Sr = _memoryManager->ReadSR();
		state.Cpu.CycleCount = _memoryManager->GetCpuCycleCount();
	}
	return state;
}

void MdConsole::GetConsoleState(BaseState& state, ConsoleType consoleType)
{
	(MdState&)state = GetState();
}

void MdConsole::Serialize(Serializer& s)
{
	SV(_frameCount);

	//The memory manager owns (and cascades serialization to) the 68000 CPU, work RAM, the
	//cartridge mapper/SRAM, the Z80 sub-CPU + its RAM, and the YM2612. The VDP (which in turn
	//serializes the PSG) and the control manager are owned here. All of these are created during
	//LoadRom/PowerOn, which always runs before a save state can be loaded, so the pointers are
	//guaranteed valid here.
	if(_memoryManager) {
		SV(*_memoryManager);
	}
	if(_vdp) {
		SV(*_vdp);
	}
	if(_controlManager) {
		SV(*_controlManager);
	}
}

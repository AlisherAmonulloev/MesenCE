#pragma once
#include "pch.h"
#include "Shared/BaseState.h"

enum class MdRegion
{
	Ntsc = 0,
	Pal = 1,
	NtscJapan = 2
};

//Access width of a cartridge's header-declared SRAM, per the Sega Genesis Software Manual's "RA"
//header field (see MdConsole::ParseHeader): most cartridges use Word (a genuine 16-bit-wide SRAM
//chip, every byte independently addressable); some wire an 8-bit-wide chip so it only appears on
//the odd or even byte lane of each word (the other lane reads back whatever the missing data lines
//float to, and ignores writes) - ByteOdd/ByteEven model that.
enum class MdSramType
{
	None = 0,
	Word,
	ByteEven,
	ByteOdd
};

struct MdHeaderInfo
{
	string SystemType;
	string DomesticName;
	string OverseasName;
	string SerialNumber;
	string RegionCode;
	uint16_t Checksum = 0;

	//Cartridge SRAM presence/type/address range, auto-detected from the header's "RA" signature at
	//$1B0-$1BB (see MdConsole::ParseHeader) - no game database is used, matching what many
	//standalone/non-database-driven emulators do. Defaults to "no SRAM" when the header doesn't
	//cleanly indicate it, which is the safe choice since most ROMs don't have SRAM.
	bool HasSram = false;
	bool SramBattery = false;
	MdSramType SramType = MdSramType::None;
	uint32_t SramStart = 0;
	uint32_t SramEnd = 0;
};

struct MdCpuState : public BaseState
{
	uint32_t D[8] = {};
	uint32_t A[8] = {};
	uint32_t Sp = 0;
	uint32_t Pc = 0;
	uint16_t Sr = 0;
	uint64_t CycleCount = 0;
};

struct MdState : public BaseState
{
	uint32_t FrameCount = 0;
	MdCpuState Cpu;
};

//Debugger-facing snapshot of MdVdp's internal register file - see MdVdp::GetState(). Kept as a
//separate (BaseState-derived) struct rather than exposing MdVdp's private "Registers" struct
//directly, mirroring the same pattern other consoles use (e.g. SmsVdpState) for the generic
//IDebugger::GetPpuState()/SetPpuState() API and PpuTools implementations.
struct MdVdpState : public BaseState
{
	uint32_t Scanline = 0;
	uint32_t Cycle = 0;
	uint32_t FrameCount = 0;
	bool InVBlank = false;

	bool HIntEnable = false;
	bool LeftColumnBlank = false;
	bool CounterLatch = false;

	bool VideoMode5 = false;
	bool Overscan = false;
	bool DmaEnable = false;
	bool VIntEnable = false;
	bool DisplayEnable = false;
	bool VramMode128k = false;

	uint16_t PlaneANametable = 0;
	uint16_t PlaneBNametable = 0;
	uint16_t WindowNametable = 0;
	uint16_t SpriteTable = 0;
	uint16_t SpriteGenBase = 0;
	uint16_t PlaneAGenBase = 0;
	uint16_t PlaneBGenBase = 0;

	uint8_t BackgroundColor = 0;
	uint8_t HIntFrequency = 0;

	uint8_t HScrollMode = 0;
	bool VScrollMode = false;
	bool ExtIntEnable = false;

	bool H40 = false;
	uint8_t InterlaceMode = 0;
	bool ShadowHighlight = false;

	uint16_t HScrollAddress = 0;
	uint8_t NametableWidth = 0;
	uint8_t NametableHeight = 0;

	uint16_t WindowHOffset = 0;
	bool WindowHDir = false;
	uint16_t WindowVOffset = 0;
	bool WindowVDir = false;

	uint16_t DmaLength = 0;
	uint32_t DmaSource = 0;
	uint8_t DmaMode = 0;

	bool SpriteOverflow = false;
	bool SpriteCollision = false;
	bool DmaPending = false;

	uint32_t FrameWidth = 320;
	uint32_t FrameHeight = 224;
};

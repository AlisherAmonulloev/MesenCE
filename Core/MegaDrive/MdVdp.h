#pragma once
#include "pch.h"
#include "MegaDrive/MdPsg.h"
#include "MegaDrive/MdTypes.h"
#include "Shared/SettingTypes.h"
#include "Utilities/ISerializable.h"

// Sega Mega Drive / Genesis VDP (Yamaha YM7101).
//
// This is a *scanline-accurate* reimplementation, ported in spirit (register
// semantics, memory layout, control-port command protocol, DMA behaviour and the
// layer/sprite compositing rules) from the ares emulator's per-dot VDP
// (ares/md/vdp/*), but deliberately simplified:
//
//  - Rendering is done one full scanline at a time (not dot-by-dot / slot-by-slot).
//  - DMA (68k->VRAM/CRAM/VSRAM, VRAM fill, VRAM->VRAM copy) is functionally correct
//    and charges an approximate number of CPU cycles, but does not model FIFO depth
//    or per-word bus contention.
//  - VBlank / HBlank interrupts fire at the correct scanline boundaries.
//
// Known simplifications vs. ares: no interlace modes, no shadow/highlight priority
// mode (always "normal"), no exact sprite pixel-overflow/masking edge cases, and no
// mid-scanline register/H32-H40 latching.

class Emulator;
class MdConsole;
class MdMemoryManager;
class Serializer;

class MdVdp final : public ISerializable
{
public:
	static constexpr uint32_t MaxWidth = 320;
	static constexpr uint32_t MaxHeight = 240;

private:
	Emulator* _emu = nullptr;
	MdConsole* _console = nullptr;
	MdMemoryManager* _cpu = nullptr;  //MdMemoryManager inherits MdCpu; used to raise interrupts + service DMA source reads

	ConsoleRegion _region = ConsoleRegion::Ntsc;

	//Video memory
	uint8_t _vram[0x10000] = {};    //64KB, stored big-endian (even byte = high byte of the VDP word)
	uint16_t _cram[64] = {};        //64 colours, each a 9-bit BGR value (bit0-2 R, bit3-5 G, bit6-8 B)
	uint16_t _vsram[40] = {};       //40 vertical-scroll entries (11-bit)

	//Control-port command state (two-word protocol, see ares io.cpp)
	struct Command {
		bool latch = false;      //true once the first control word has been latched
		uint8_t target = 0;      //CD0-CD5: memory select + read/write flag
		uint32_t address = 0;    //current VRAM/CRAM/VSRAM access address (byte address)
		uint8_t increment = 0;   //auto-increment amount added after each data-port access
		bool pending = false;    //DMA pending (CD5)
	} _cmd;

	//Register file (only the fields the renderer/IRQ logic needs)
	struct Registers {
		//Mode register 1 ($00)
		bool hIntEnable = false;
		bool leftColumnBlank = false;
		bool counterLatch = false;
		//Mode register 2 ($01)
		bool videoMode5 = false;
		bool overscan = false;      //0 = 224 lines, 1 = 240 lines
		bool dmaEnable = false;
		bool vIntEnable = false;
		bool displayEnable = false;
		bool vramMode128k = false;
		//Plane / table base addresses (all in VRAM word units)
		uint16_t planeANametable = 0;
		uint16_t planeBNametable = 0;
		uint16_t windowNametable = 0;
		uint16_t spriteTable = 0;
		uint16_t spriteGenBase = 0;   //bit15 of sprite pattern base (128KB mode only)
		uint16_t planeAGenBase = 0;
		uint16_t planeBGenBase = 0;
		//Background colour ($07): 6-bit CRAM index (palette<<4 | colour)
		uint8_t backgroundColor = 0;
		//HBlank interrupt frequency ($0A)
		uint8_t hIntFrequency = 0;
		//Mode register 3 ($0B)
		uint8_t hscrollMode = 0;      //0=full,1=(invalid),2=per-cell,3=per-line
		bool vscrollMode = false;     //false=full screen, true=per 2-cell column
		bool extIntEnable = false;
		//Mode register 4 ($0C)
		bool h40 = false;             //false = H32 (256px), true = H40 (320px)
		uint8_t interlaceMode = 0;
		bool shadowHighlight = false;
		//Scroll data ($0D)
		uint16_t hscrollAddress = 0;  //VRAM word address of the horizontal-scroll table
		//Plane size ($10)
		uint8_t nametableWidth = 0;
		uint8_t nametableHeight = 0;
		//Window position ($11/$12)
		uint16_t windowHOffset = 0;
		bool windowHDir = false;
		uint16_t windowVOffset = 0;
		bool windowVDir = false;
		//DMA ($13-$17)
		uint16_t dmaLength = 0;
		uint32_t dmaSource = 0;       //22-bit word source
		uint8_t dmaMode = 0;          //0/1 = 68k->VDP, 2 = VRAM fill, 3 = VRAM copy
	} _reg;

	//Interrupt state
	bool _vIntPending = false;
	bool _hIntPending = false;
	bool _extIntPending = false;
	uint8_t _hIntCounter = 0;

	//Status flags (readable via control port)
	bool _spriteOverflow = false;
	bool _spriteCollision = false;

	//Timing
	uint64_t _masterClock = 0;   //VDP master-clock position (cpuCycles * 7)
	uint32_t _scanline = 0;      //current scanline (0 = first visible line)
	uint32_t _frameCount = 0;
	bool _inVBlank = false;

	//Per-frame latched geometry (constant for the whole frame being rendered)
	uint32_t _scanlineCount = 262;
	uint32_t _frameWidth = 320;
	uint32_t _frameHeight = 224;
	uint32_t _renderWidth = 320;    //width of the buffer currently being drawn into
	uint32_t _renderHeight = 224;

	//Double-buffered output. Each pixel holds a 9-bit CRAM colour value (0-511).
	uint16_t _outputBuffers[2][MaxWidth * MaxHeight] = {};
	uint16_t* _currentBuffer = nullptr;   //buffer being drawn into
	uint16_t* _completedBuffer = nullptr; //last finished frame (returned to the video pipeline)

	//SN76489 PSG - physically embedded on the VDP die on real hardware, reachable through the
	//write-only port at $C00010-$C00017 (mirrored), which falls inside this class's own
	//$C00000-$DFFFFF bus window - see Write() below. Owned here (rather than by
	//MdMemoryManager, unlike the YM2612) to match that hardware reality.
	unique_ptr<MdPsg> _psg;

	//io.cpp-equivalent
	uint16_t ReadDataPort();
	void WriteDataPort(uint16_t data);
	uint16_t ReadControlPort();
	void WriteControlPort(uint16_t data);
	void WriteRegister(uint8_t reg, uint8_t value);

	//memory helpers
	uint16_t ReadVramWord(uint32_t wordAddr) const;
	void WriteVramByte(uint32_t byteAddr, uint8_t value);
	void WriteCram(uint8_t index, uint16_t data);
	void WriteVsram(uint8_t index, uint16_t data);

	//dma.cpp-equivalent
	void RunDma();
	void DmaCopy();

	//timing
	void ProcessScanline();
	void SendFrame();

	//rendering (MdVdpRender.cpp)
	void RenderScanline(uint32_t y);
	void RenderPlaneLine(bool planeA, uint32_t y, uint8_t* colorOut, uint8_t* prioOut);
	void RenderSprites(uint32_t y, uint8_t* colorOut, uint8_t* prioOut);

	uint32_t PlanePixelWidth() const { return (32 * (1 + _reg.nametableWidth)) * 8; }
	uint32_t PlanePixelHeight() const { return (32 * (1 + _reg.nametableHeight)) * 8; }

public:
	void Init(Emulator* emu, MdConsole* console, MdMemoryManager* cpu);
	void PowerOn();
	~MdVdp() {}

	void SetRegion(ConsoleRegion region);

	//Advance the VDP up to the given cumulative 68k cycle count.
	void Run(uint64_t cpuCycleCount);

	//Check pending interrupts against the 68k interrupt mask and raise if allowed.
	void PollIrq();

	//68k bus access for the $C00000-$DFFFFF window (data/control ports + HV counter)
	uint16_t Read(bool upper, bool lower, uint32_t address, uint16_t data);
	void Write(bool upper, bool lower, uint32_t address, uint16_t data);

	uint32_t GetFrameCount() { return _frameCount; }
	uint32_t GetScanline() { return _scanline; }
	uint32_t GetScanlineCount() { return _scanlineCount; }
	uint32_t GetFrameWidth() { return _frameWidth; }
	uint32_t GetFrameHeight() { return _frameHeight; }
	uint16_t* GetScreenBuffer() { return _completedBuffer; }

	//Debugger hooks (Phase 8) - purely additive read-only/snapshot accessors, no effect on
	//emulation when unused. GetCycle() approximates the horizontal dot position within the
	//current scanline (same formula as the HV counter read in Read()).
	uint32_t GetCycle() const;
	MdVdpState GetState();
	void SetState(MdVdpState& state);

	void Serialize(Serializer& s) override;
};

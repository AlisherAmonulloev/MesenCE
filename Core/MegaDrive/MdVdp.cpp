#include "pch.h"
#include "MegaDrive/MdVdp.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdControlManager.h"
#include "MegaDrive/MdPsg.h"
#include "Shared/Emulator.h"
#include "Shared/EventType.h"
#include "Shared/RenderedFrame.h"
#include "Shared/NotificationManager.h"
#include "Shared/RewindManager.h"
#include "Shared/Video/VideoDecoder.h"
#include "Shared/MemoryType.h"
#include "Utilities/Serializer.h"

namespace
{
	//One scanline is 3420 master-clock cycles on both NTSC and PAL (H32 and H40).
	constexpr uint64_t MclksPerLine = 3420;
}

void MdVdp::Init(Emulator* emu, MdConsole* console, MdMemoryManager* cpu)
{
	_emu = emu;
	_console = console;
	_cpu = cpu;
	_psg = std::make_unique<MdPsg>(emu, console->GetMasterClockRate());
	PowerOn();
}

void MdVdp::PowerOn()
{
	memset(_vram, 0, sizeof(_vram));
	memset(_cram, 0, sizeof(_cram));
	memset(_vsram, 0, sizeof(_vsram));
	memset(_outputBuffers, 0, sizeof(_outputBuffers));

	_cmd = {};
	_reg = {};
	_vIntPending = _hIntPending = _extIntPending = false;
	_hIntCounter = 0;
	_spriteOverflow = _spriteCollision = false;

	_masterClock = 0;
	_scanline = 0;
	_frameCount = 0;
	_inVBlank = false;

	_currentBuffer = _outputBuffers[0];
	_completedBuffer = _outputBuffers[1];

	SetRegion(_region);
	_renderWidth = _frameWidth;
	_renderHeight = _frameHeight;

	//Debugger hooks (Phase 8): register the raw backing buffers for the memory viewer/tools.
	//Purely additive - has no effect at all when no debugger is attached.
	if(_emu) {
		_emu->RegisterMemory(MemoryType::MdVideoRam, _vram, sizeof(_vram));
		_emu->RegisterMemory(MemoryType::MdCram, _cram, sizeof(_cram));
		_emu->RegisterMemory(MemoryType::MdVsram, _vsram, sizeof(_vsram));
	}
}

void MdVdp::SetRegion(ConsoleRegion region)
{
	_region = region;
	_scanlineCount = (region == ConsoleRegion::Pal) ? 313 : 262;
	_frameWidth = _reg.h40 ? 320 : 256;
	_frameHeight = _reg.overscan ? 240 : 224;
}

//----------------------------------------------------------------------------------
// Timing
//----------------------------------------------------------------------------------

void MdVdp::Run(uint64_t cpuCycleCount)
{
	uint64_t target = cpuCycleCount * 7;
	while(_masterClock + MclksPerLine <= target) {
		_masterClock += MclksPerLine;
		ProcessScanline();
	}

	//Ticked here (rather than only once per scanline) so the PSG gets driven at the same
	//granularity as this function is called (every 68k Idle/Wait), not just once every 3420
	//master clocks - matters for accurate tone-channel timing at high frequencies.
	if(_psg) {
		_psg->Run(target);
	}
}

void MdVdp::ProcessScanline()
{
	uint32_t activeHeight = _renderHeight;
	bool inVBlankNow = _scanline >= activeHeight;

	//Render the visible portion of the frame one scanline at a time.
	if(_scanline < activeHeight) {
		RenderScanline(_scanline);
	}

	//Horizontal-blank interrupt counter: reloaded every line during vertical blank,
	//otherwise counts down and raises an interrupt when it underflows (ares main.cpp vtick).
	if(inVBlankNow) {
		_hIntCounter = _reg.hIntFrequency;
	} else {
		if(_hIntCounter-- == 0) {
			_hIntCounter = _reg.hIntFrequency;
			_hIntPending = true;
		}
	}

	//Vertical-blank starts on the first line past the visible area.
	if(_scanline == activeHeight) {
		_inVBlank = true;
		_vIntPending = true;
		_extIntPending = false;
	}

	_scanline++;
	if(_scanline >= _scanlineCount) {
		//End of frame: publish the completed buffer and latch geometry for the next frame.
		_completedBuffer = _currentBuffer;
		_frameWidth = _renderWidth;
		_frameHeight = _renderHeight;

		_currentBuffer = (_completedBuffer == _outputBuffers[0]) ? _outputBuffers[1] : _outputBuffers[0];

		_scanline = 0;
		_inVBlank = false;
		_frameCount++;

		SendFrame();

		//Latch the geometry that will be used for the frame we are about to draw.
		_scanlineCount = (_region == ConsoleRegion::Pal) ? 313 : 262;
		_renderWidth = _reg.h40 ? 320 : 256;
		_renderHeight = _reg.overscan ? 240 : 224;
	}
}

void MdVdp::SendFrame()
{
	_emu->ProcessEvent(EventType::EndFrame, CpuType::M68k);
	_emu->GetNotificationManager()->SendNotification(ConsoleNotificationType::PpuFrameDone);

	RenderedFrame frame(_completedBuffer, _frameWidth, _frameHeight, 1.0, _frameCount);
	bool rewinding = _emu->GetRewindManager()->IsRewinding();
	_emu->GetVideoDecoder()->UpdateFrame(frame, rewinding, rewinding);

	_emu->ProcessEndOfFrame();
	_console->GetControlManager()->ProcessEndOfFrame();

	//Latch controller input once per frame (mirrors SmsConsole::ProcessEndOfFrame, which does the
	//same pairing at its own vblank-equivalent point) - added in the controller support phase, no
	//other console behavior here is affected.
	_console->GetControlManager()->UpdateControlDevices();
	_console->GetControlManager()->UpdateInputState();
}

void MdVdp::PollIrq()
{
	//Priority comparison against the 68000 interrupt mask (r.i). Level 6 (VBlank) beats
	//Level 4 (HBlank); an interrupt is only taken when its level exceeds the current mask.
	if(_reg.vIntEnable && _vIntPending && 6 > _cpu->r.i) {
		_vIntPending = false;
		_cpu->Interrupt(MdCpu::MdVector::Level6, 6);
	} else if(_reg.hIntEnable && _hIntPending && 4 > _cpu->r.i) {
		_hIntPending = false;
		_cpu->Interrupt(MdCpu::MdVector::Level4, 4);
	}
}

//----------------------------------------------------------------------------------
// 68k bus access ($C00000-$DFFFFF)
//----------------------------------------------------------------------------------

uint16_t MdVdp::Read(bool upper, bool lower, uint32_t address, uint16_t data)
{
	uint32_t offset = address & 0x1F;
	if(offset <= 0x03) {
		return ReadDataPort();
	} else if(offset <= 0x07) {
		return ReadControlPort();
	} else if(offset <= 0x0F) {
		//HV counter (approximate horizontal position within the scanline)
		uint32_t pos = (uint32_t)(_masterClock % MclksPerLine);
		uint8_t hcounter = (uint8_t)(pos * 256 / MclksPerLine);
		uint8_t vcounter = (uint8_t)_scanline;
		return (vcounter << 8) | hcounter;
	}
	return data;
}

void MdVdp::Write(bool upper, bool lower, uint32_t address, uint16_t data)
{
	uint32_t offset = address & 0x1F;
	if(offset <= 0x03) {
		WriteDataPort(data);
	} else if(offset <= 0x07) {
		WriteControlPort(data);
	} else if(offset >= 0x10 && offset <= 0x17) {
		//SN76489 PSG (mirrored 8x). The chip is only connected to the lower 8 bits of the
		//68k's data bus (D0-D7), so byte or word writes both simply hand it the low byte -
		//MdCpu's byte-write path (see MdCpu.EffectiveAddress.inc's templated Write<>)
		//duplicates a byte value into both halves of `data`, so this is correct for either.
		if(_psg) {
			_psg->Write((uint8_t)data);
		}
	}
	//Other offsets ($C00018-$C0001F) are unused/open bus; ignored.
}

//----------------------------------------------------------------------------------
// Data / control ports (see ares io.cpp)
//----------------------------------------------------------------------------------

uint16_t MdVdp::ReadDataPort()
{
	_cmd.latch = false;

	uint16_t result = 0;
	switch(_cmd.target) {
		case 0:  //VRAM read
		case 12:
			result = ReadVramWord((_cmd.address >> 1) & 0x7FFF);
			break;
		case 8: {  //CRAM read
			uint16_t c = _cram[(_cmd.address >> 1) & 0x3F];
			//Reconstruct the 16-bit CRAM word: 0000 BBB0 GGG0 RRR0
			result = ((c & 0x7) << 1) | (((c >> 3) & 0x7) << 5) | (((c >> 6) & 0x7) << 9);
			break;
		}
		case 4:  //VSRAM read
			result = _vsram[(_cmd.address >> 1) % 40];
			break;
	}
	_cmd.address += _cmd.increment;
	return result;
}

void MdVdp::WriteDataPort(uint16_t data)
{
	_cmd.latch = false;

	//VRAM fill DMA (mode 2) is armed by the control port and kicked off by this write.
	if(_cmd.pending && _reg.dmaEnable && _reg.dmaMode == 2) {
		//Initial word lands normally at the current address, then the high byte is
		//repeated across the fill length (documented VRAM-fill behaviour).
		WriteVramByte(_cmd.address ^ 1, data & 0xFF);
		WriteVramByte(_cmd.address, data >> 8);
		_cmd.address += _cmd.increment;

		uint32_t count = _reg.dmaLength ? _reg.dmaLength : 0x10000;
		for(uint32_t i = 0; i < count; i++) {
			switch(_cmd.target) {
				case 1: WriteVramByte(_cmd.address ^ 1, (uint8_t)(data >> 8)); break;
				case 3: WriteCram((_cmd.address >> 1) & 0x3F, data); break;
				case 5: WriteVsram((_cmd.address >> 1) & 0x3F, data); break;
			}
			_cmd.address += _cmd.increment;
		}
		_reg.dmaLength = 0;
		_cmd.pending = false;
		if(_cpu) _cpu->AddDmaCycles(count);
		return;
	}

	switch(_cmd.target) {
		case 1:  //VRAM write
			WriteVramByte(_cmd.address ^ 1, data & 0xFF);
			WriteVramByte(_cmd.address, data >> 8);
			break;
		case 3:  //CRAM write
			WriteCram((_cmd.address >> 1) & 0x3F, data);
			break;
		case 5:  //VSRAM write
			WriteVsram((_cmd.address >> 1) & 0x3F, data);
			break;
	}
	_cmd.address += _cmd.increment;
}

uint16_t MdVdp::ReadControlPort()
{
	_cmd.latch = false;

	uint16_t result = 0;
	uint32_t pos = (uint32_t)(_masterClock % MclksPerLine);
	uint32_t activeDots = _reg.h40 ? 320 : 256;
	uint32_t totalDots = _reg.h40 ? 420 : 342;
	bool hblank = (pos * totalDots / MclksPerLine) >= activeDots;

	if(_region == ConsoleRegion::Pal) result |= (1 << 0);   //PAL
	if(_cmd.pending) result |= (1 << 1);                    //DMA busy
	if(hblank) result |= (1 << 2);                          //HBlank
	if(_inVBlank || !_reg.displayEnable) result |= (1 << 3);//VBlank
	if(_spriteCollision) result |= (1 << 5);
	if(_spriteOverflow) result |= (1 << 6);
	if(_vIntPending) result |= (1 << 7);
	//bit8 (FIFO full) left 0, bit9 (FIFO empty) set to 1 - the FIFO is never modelled as busy
	result |= (1 << 9);

	_spriteCollision = false;
	_spriteOverflow = false;
	return result;
}

void MdVdp::WriteControlPort(uint16_t data)
{
	if(_cmd.latch) {
		//Second command word: completes the address + target and may launch a DMA.
		_cmd.latch = false;
		_cmd.address = (_cmd.address & 0x3FFF) | ((uint32_t)(data & 0x7) << 14);
		_cmd.target = (uint8_t)((_cmd.target & 0x3) | ((data >> 4) & 0x3) << 2);
		_cmd.pending |= ((data >> 7) & 1) && _reg.dmaEnable;

		if(_cmd.pending && _reg.dmaEnable) {
			if(_reg.dmaMode <= 1) {
				RunDma();       //68k -> VDP transfer
			} else if(_reg.dmaMode == 3) {
				DmaCopy();      //VRAM -> VRAM copy
			}
			//mode 2 (VRAM fill) waits for the next data-port write
		}
		return;
	}

	_cmd.target = (uint8_t)((_cmd.target & ~0x3) | ((data >> 14) & 0x3));

	if(((data >> 14) & 0x3) != 2) {
		//First command word (address low + read/write target low bits)
		_cmd.address = (_cmd.address & ~0x3FFF) | (data & 0x3FFF);
		_cmd.latch = true;
		return;
	}

	//Register write ($8x xx): register in bits 8-12, value in bits 0-7.
	uint8_t reg = (data >> 8) & 0x1F;
	WriteRegister(reg, (uint8_t)data);
}

void MdVdp::WriteRegister(uint8_t reg, uint8_t value)
{
	switch(reg) {
		case 0x00:  //Mode register 1
			_reg.counterLatch = (value & 0x02) != 0;
			_reg.hIntEnable = (value & 0x10) != 0;
			_reg.leftColumnBlank = (value & 0x20) != 0;
			break;

		case 0x01:  //Mode register 2
			_reg.videoMode5 = (value & 0x04) != 0;
			_reg.overscan = (value & 0x08) != 0;
			_reg.dmaEnable = (value & 0x10) != 0;
			_reg.vIntEnable = (value & 0x20) != 0;
			_reg.displayEnable = (value & 0x40) != 0;
			_reg.vramMode128k = (value & 0x80) != 0;
			break;

		case 0x02:  //Plane A nametable (word address bits 12-15 <- value bits 3-6)
			_reg.planeANametable = (uint16_t)((value & 0x78) << 9);
			break;

		case 0x03:  //Window nametable (word address bits 10-15 <- value bits 1-6)
			_reg.windowNametable = (uint16_t)((value & 0x7E) << 9);
			break;

		case 0x04:  //Plane B nametable (word address bits 12-15 <- value bits 0-3)
			_reg.planeBNametable = (uint16_t)((value & 0x0F) << 12);
			break;

		case 0x05:  //Sprite attribute table (word address bits 8-15 <- value bits 0-7)
			_reg.spriteTable = (uint16_t)(value << 8);
			break;

		case 0x06:  //Sprite pattern generator base (bit 15, 128KB mode)
			_reg.spriteGenBase = (uint16_t)(((value >> 5) & 1) << 15);
			break;

		case 0x07:  //Background colour (6-bit CRAM index)
			_reg.backgroundColor = value & 0x3F;
			break;

		case 0x0A:  //HBlank interrupt frequency
			_reg.hIntFrequency = value;
			break;

		case 0x0B:  //Mode register 3
			_reg.hscrollMode = value & 0x03;
			_reg.vscrollMode = (value & 0x04) != 0;
			_reg.extIntEnable = (value & 0x08) != 0;
			break;

		case 0x0C:  //Mode register 4
			_reg.h40 = (value & 0x01) != 0;
			_reg.interlaceMode = (value >> 1) & 0x03;
			_reg.shadowHighlight = (value & 0x08) != 0;
			break;

		case 0x0D:  //Horizontal scroll data address (word address bits 9-15 <- value bits 0-6)
			_reg.hscrollAddress = (uint16_t)((value & 0x7F) << 9);
			break;

		case 0x0E:  //Plane pattern generator base (128KB mode)
			_reg.planeAGenBase = (uint16_t)((value & 0x01) << 15);
			_reg.planeBGenBase = (uint16_t)((((value >> 4) & 1) && (value & 0x01)) << 15);
			break;

		case 0x0F:  //Data-port auto-increment
			_cmd.increment = value;
			break;

		case 0x10:  //Plane size
			_reg.nametableWidth = value & 0x03;
			_reg.nametableHeight = (value >> 4) & 0x03;
			break;

		case 0x11:  //Window horizontal position
			_reg.windowHOffset = (uint16_t)((value & 0x1F) << 4);
			_reg.windowHDir = (value & 0x80) != 0;
			break;

		case 0x12:  //Window vertical position
			_reg.windowVOffset = (uint16_t)((value & 0x1F) << 3);
			_reg.windowVDir = (value & 0x80) != 0;
			break;

		case 0x13:  //DMA length (low)
			_reg.dmaLength = (_reg.dmaLength & 0xFF00) | value;
			break;

		case 0x14:  //DMA length (high)
			_reg.dmaLength = (_reg.dmaLength & 0x00FF) | (value << 8);
			break;

		case 0x15:  //DMA source (low)
			_reg.dmaSource = (_reg.dmaSource & ~0xFFu) | value;
			break;

		case 0x16:  //DMA source (mid)
			_reg.dmaSource = (_reg.dmaSource & ~0xFF00u) | (value << 8);
			break;

		case 0x17:  //DMA source (high) + mode
			_reg.dmaSource = (_reg.dmaSource & ~0x3F0000u) | ((uint32_t)(value & 0x3F) << 16);
			_reg.dmaMode = (value >> 6) & 0x03;
			break;
	}
}

//----------------------------------------------------------------------------------
// Memory helpers
//----------------------------------------------------------------------------------

uint16_t MdVdp::ReadVramWord(uint32_t wordAddr) const
{
	uint32_t b = (wordAddr << 1) & 0xFFFF;
	return ((uint16_t)_vram[b] << 8) | _vram[b | 1];
}

void MdVdp::WriteVramByte(uint32_t byteAddr, uint8_t value)
{
	_vram[byteAddr & 0xFFFF] = value;
}

void MdVdp::WriteCram(uint8_t index, uint16_t data)
{
	//16-bit CRAM word (0000 BBB0 GGG0 RRR0) -> packed 9-bit value (R:0-2 G:3-5 B:6-8)
	uint16_t value = (uint16_t)(((data >> 1) & 0x7) | (((data >> 5) & 0x7) << 3) | (((data >> 9) & 0x7) << 6));
	_cram[index & 0x3F] = value;
}

void MdVdp::WriteVsram(uint8_t index, uint16_t data)
{
	if(index < 40) {
		_vsram[index] = data & 0x7FF;
	}
}

//----------------------------------------------------------------------------------
// DMA (see ares dma.cpp)
//----------------------------------------------------------------------------------

void MdVdp::RunDma()
{
	//68k -> VDP transfer (DMA modes 0/1)
	uint32_t count = _reg.dmaLength ? _reg.dmaLength : 0x10000;
	uint32_t source = _reg.dmaSource;

	for(uint32_t i = 0; i < count; i++) {
		uint32_t byteAddr = (((_reg.dmaMode & 1) << 23) | (source << 1)) & 0xFFFFFF;
		uint16_t word = _cpu ? _cpu->Read(true, true, byteAddr) : 0;

		switch(_cmd.target) {
			case 1:  //VRAM
				WriteVramByte(_cmd.address ^ 1, word & 0xFF);
				WriteVramByte(_cmd.address, word >> 8);
				break;
			case 3:  //CRAM
				WriteCram((_cmd.address >> 1) & 0x3F, word);
				break;
			case 5:  //VSRAM
				WriteVsram((_cmd.address >> 1) & 0x3F, word);
				break;
		}

		source = (source & ~0xFFFFu) | ((source + 1) & 0xFFFF);  //only low 16 bits wrap
		_cmd.address += _cmd.increment;
	}

	_reg.dmaSource = source;
	_reg.dmaLength = 0;
	_cmd.pending = false;
	if(_cpu) _cpu->AddDmaCycles(count * 2);
}

void MdVdp::DmaCopy()
{
	//VRAM -> VRAM copy (DMA mode 3)
	uint32_t count = _reg.dmaLength ? _reg.dmaLength : 0x10000;
	uint32_t source = _reg.dmaSource;

	for(uint32_t i = 0; i < count; i++) {
		uint8_t value = _vram[(source ^ 1) & 0xFFFF];
		WriteVramByte(_cmd.address ^ 1, value);

		source = (source & ~0xFFFFu) | ((source + 1) & 0xFFFF);
		_cmd.address += _cmd.increment;
	}

	_reg.dmaSource = source;
	_reg.dmaLength = 0;
	_cmd.pending = false;
	if(_cpu) _cpu->AddDmaCycles(count * 2);
}

//----------------------------------------------------------------------------------
// Debugger hooks (Phase 8)
//----------------------------------------------------------------------------------

uint32_t MdVdp::GetCycle() const
{
	return (uint32_t)(_masterClock % MclksPerLine);
}

MdVdpState MdVdp::GetState()
{
	MdVdpState state = {};
	state.Scanline = _scanline;
	state.Cycle = GetCycle();
	state.FrameCount = _frameCount;
	state.InVBlank = _inVBlank;

	state.HIntEnable = _reg.hIntEnable;
	state.LeftColumnBlank = _reg.leftColumnBlank;
	state.CounterLatch = _reg.counterLatch;

	state.VideoMode5 = _reg.videoMode5;
	state.Overscan = _reg.overscan;
	state.DmaEnable = _reg.dmaEnable;
	state.VIntEnable = _reg.vIntEnable;
	state.DisplayEnable = _reg.displayEnable;
	state.VramMode128k = _reg.vramMode128k;

	state.PlaneANametable = _reg.planeANametable;
	state.PlaneBNametable = _reg.planeBNametable;
	state.WindowNametable = _reg.windowNametable;
	state.SpriteTable = _reg.spriteTable;
	state.SpriteGenBase = _reg.spriteGenBase;
	state.PlaneAGenBase = _reg.planeAGenBase;
	state.PlaneBGenBase = _reg.planeBGenBase;

	state.BackgroundColor = _reg.backgroundColor;
	state.HIntFrequency = _reg.hIntFrequency;

	state.HScrollMode = _reg.hscrollMode;
	state.VScrollMode = _reg.vscrollMode;
	state.ExtIntEnable = _reg.extIntEnable;

	state.H40 = _reg.h40;
	state.InterlaceMode = _reg.interlaceMode;
	state.ShadowHighlight = _reg.shadowHighlight;

	state.HScrollAddress = _reg.hscrollAddress;
	state.NametableWidth = _reg.nametableWidth;
	state.NametableHeight = _reg.nametableHeight;

	state.WindowHOffset = _reg.windowHOffset;
	state.WindowHDir = _reg.windowHDir;
	state.WindowVOffset = _reg.windowVOffset;
	state.WindowVDir = _reg.windowVDir;

	state.DmaLength = _reg.dmaLength;
	state.DmaSource = _reg.dmaSource;
	state.DmaMode = _reg.dmaMode;

	state.SpriteOverflow = _spriteOverflow;
	state.SpriteCollision = _spriteCollision;
	state.DmaPending = _cmd.pending;

	state.FrameWidth = _frameWidth;
	state.FrameHeight = _frameHeight;

	return state;
}

void MdVdp::SetState(MdVdpState& state)
{
	//Best-effort write-back of the subset of fields that are safe to poke from the debugger UI
	//(register viewer "edit value" support) - DMA-in-progress/timing fields are intentionally
	//left untouched since they don't correspond to a single VDP register write.
	_reg.hIntEnable = state.HIntEnable;
	_reg.leftColumnBlank = state.LeftColumnBlank;
	_reg.counterLatch = state.CounterLatch;
	_reg.videoMode5 = state.VideoMode5;
	_reg.overscan = state.Overscan;
	_reg.dmaEnable = state.DmaEnable;
	_reg.vIntEnable = state.VIntEnable;
	_reg.displayEnable = state.DisplayEnable;
	_reg.vramMode128k = state.VramMode128k;
	_reg.planeANametable = state.PlaneANametable;
	_reg.planeBNametable = state.PlaneBNametable;
	_reg.windowNametable = state.WindowNametable;
	_reg.spriteTable = state.SpriteTable;
	_reg.spriteGenBase = state.SpriteGenBase;
	_reg.planeAGenBase = state.PlaneAGenBase;
	_reg.planeBGenBase = state.PlaneBGenBase;
	_reg.backgroundColor = state.BackgroundColor;
	_reg.hIntFrequency = state.HIntFrequency;
	_reg.hscrollMode = state.HScrollMode;
	_reg.vscrollMode = state.VScrollMode;
	_reg.extIntEnable = state.ExtIntEnable;
	_reg.h40 = state.H40;
	_reg.interlaceMode = state.InterlaceMode;
	_reg.shadowHighlight = state.ShadowHighlight;
	_reg.hscrollAddress = state.HScrollAddress;
	_reg.nametableWidth = state.NametableWidth;
	_reg.nametableHeight = state.NametableHeight;
	_reg.windowHOffset = state.WindowHOffset;
	_reg.windowHDir = state.WindowHDir;
	_reg.windowVOffset = state.WindowVOffset;
	_reg.windowVDir = state.WindowVDir;
	_spriteOverflow = state.SpriteOverflow;
	_spriteCollision = state.SpriteCollision;
}

//----------------------------------------------------------------------------------
// Serialization
//----------------------------------------------------------------------------------

void MdVdp::Serialize(Serializer& s)
{
	SVArray(_vram, sizeof(_vram));
	SVArray(_cram, 64);
	SVArray(_vsram, 40);

	SV(_masterClock); SV(_scanline); SV(_frameCount); SV(_inVBlank);
	SV(_scanlineCount); SV(_frameWidth); SV(_frameHeight); SV(_renderWidth); SV(_renderHeight);
	SV(_vIntPending); SV(_hIntPending); SV(_extIntPending); SV(_hIntCounter);
	SV(_spriteOverflow); SV(_spriteCollision);

	SV(_cmd.latch); SV(_cmd.target); SV(_cmd.address); SV(_cmd.increment); SV(_cmd.pending);

	SV(_reg.hIntEnable); SV(_reg.leftColumnBlank); SV(_reg.counterLatch);
	SV(_reg.videoMode5); SV(_reg.overscan); SV(_reg.dmaEnable); SV(_reg.vIntEnable);
	SV(_reg.displayEnable); SV(_reg.vramMode128k);
	SV(_reg.planeANametable); SV(_reg.planeBNametable); SV(_reg.windowNametable);
	SV(_reg.spriteTable); SV(_reg.spriteGenBase); SV(_reg.planeAGenBase); SV(_reg.planeBGenBase);
	SV(_reg.backgroundColor); SV(_reg.hIntFrequency);
	SV(_reg.hscrollMode); SV(_reg.vscrollMode); SV(_reg.extIntEnable);
	SV(_reg.h40); SV(_reg.interlaceMode); SV(_reg.shadowHighlight);
	SV(_reg.hscrollAddress); SV(_reg.nametableWidth); SV(_reg.nametableHeight);
	SV(_reg.windowHOffset); SV(_reg.windowHDir); SV(_reg.windowVOffset); SV(_reg.windowVDir);
	SV(_reg.dmaLength); SV(_reg.dmaSource); SV(_reg.dmaMode);

	if(_psg) {
		SV(_psg);
	}
}

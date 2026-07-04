#include "pch.h"
#include "MegaDrive/Debugger/MdEventManager.h"
#include "MegaDrive/MdVdp.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdTypes.h"
#include "Debugger/DebugTypes.h"
#include "Debugger/Debugger.h"
#include "Debugger/DebugBreakHelper.h"
#include "Debugger/BaseEventManager.h"

MdEventManager::MdEventManager(Debugger* debugger, MdConsole* console, MdVdp* vdp)
{
	_debugger = debugger;
	_console = console;
	_vdp = vdp;
}

MdEventManager::~MdEventManager()
{
}

void MdEventManager::AddEvent(DebugEventType type, MemoryOperationInfo& operation, int32_t breakpointId)
{
	DebugEventInfo evt = {};
	evt.Type = type;
	evt.Flags = (uint32_t)EventFlags::ReadWriteOp;
	evt.Operation = operation;
	evt.Scanline = (int16_t)_vdp->GetScanline();
	evt.Cycle = (uint16_t)_vdp->GetCycle();
	evt.BreakpointId = breakpointId;
	evt.DmaChannel = -1;

	if(evt.Operation.Type == MemoryOperationType::Write) {
		switch(evt.Operation.MemType) {
			case MemoryType::MdVideoRam:
				evt.Flags |= (uint32_t)EventFlags::WithTargetMemory;
				evt.TargetMemory.MemType = MemoryType::MdVideoRam;
				evt.TargetMemory.Address = (int32_t)evt.Operation.Address;
				evt.TargetMemory.Value = evt.Operation.Value;
				evt.TargetMemory.Type = evt.Operation.Type;
				break;

			case MemoryType::MdCram:
				evt.Flags |= (uint32_t)EventFlags::WithTargetMemory;
				evt.TargetMemory.MemType = MemoryType::MdCram;
				evt.TargetMemory.Address = (int32_t)evt.Operation.Address;
				evt.TargetMemory.Value = evt.Operation.Value;
				evt.TargetMemory.Type = evt.Operation.Type;
				break;

			case MemoryType::MdVsram:
				evt.Flags |= (uint32_t)EventFlags::WithTargetMemory;
				evt.TargetMemory.MemType = MemoryType::MdVsram;
				evt.TargetMemory.Address = (int32_t)evt.Operation.Address;
				evt.TargetMemory.Value = evt.Operation.Value;
				evt.TargetMemory.Type = evt.Operation.Type;
				break;

			default:
				break;
		}
	}

	evt.ProgramCounter = _debugger->GetProgramCounter(CpuType::M68k, true);
	_debugEvents.push_back(evt);
}

void MdEventManager::AddEvent(DebugEventType type)
{
	DebugEventInfo evt = {};
	evt.Type = type;
	evt.Scanline = (int16_t)_vdp->GetScanline();
	evt.Cycle = (uint16_t)_vdp->GetCycle();
	evt.BreakpointId = -1;
	evt.DmaChannel = -1;
	evt.ProgramCounter = _debugger->GetProgramCounter(CpuType::M68k, true);
	_debugEvents.push_back(evt);
}

DebugEventInfo MdEventManager::GetEvent(uint16_t y, uint16_t x)
{
	auto lock = _lock.AcquireSafe();

	int32_t rawX = x, rawY = y;

	for(DebugEventInfo& evt : _sentEvents) {
		int32_t evtX = evt.Cycle, evtY = evt.Scanline;
		ConvertScanlineCycleToRowColumn(evtX, evtY);
		if(std::abs(evtX - rawX) <= 2 && evtY == rawY) {
			return evt;
		}
	}

	DebugEventInfo empty = {};
	empty.ProgramCounter = 0xFFFFFFFF;
	return empty;
}

bool MdEventManager::ShowPreviousFrameEvents()
{
	return _config.ShowPreviousFrameEvents;
}

void MdEventManager::SetConfiguration(BaseEventViewerConfig& config)
{
	_config = (MdEventViewerConfig&)config;
}

EventViewerCategoryCfg MdEventManager::GetEventConfig(DebugEventInfo& evt)
{
	switch(evt.Type) {
		default: return {};
		case DebugEventType::Breakpoint: return _config.MarkedBreakpoints;
		case DebugEventType::Irq: return _config.Irq;
		case DebugEventType::Register:
			switch(evt.Operation.MemType) {
				case MemoryType::MdVideoRam: return _config.VdpVramWrite;
				case MemoryType::MdCram: return _config.VdpCramWrite;
				case MemoryType::MdVsram: return _config.VdpVsramWrite;
				default: return _config.VdpRegisterWrite;
			}
	}
}

void MdEventManager::ConvertScanlineCycleToRowColumn(int32_t& x, int32_t& y)
{
	//Event data (evt.Cycle) is stored in raw master-clock ticks (0-3419, see MdVdp::GetCycle()) -
	//scale down to the display buffer's width for visualization only.
	x = x * (int32_t)_displayWidth / (int32_t)MclksPerLine;
}

uint32_t MdEventManager::TakeEventSnapshot(bool forAutoRefresh)
{
	DebugBreakHelper breakHelper(_debugger);
	auto lock = _lock.AcquireSafe();

	_snapshotCurrentFrame = _debugEvents;
	_snapshotPrevFrame = _prevDebugEvents;
	_snapshotScanline = (int16_t)_vdp->GetScanline();
	_snapshotCycle = (uint16_t)_vdp->GetCycle();
	_forAutoRefresh = forAutoRefresh;
	_scanlineCount = _vdp->GetScanlineCount();
	_displayWidth = _vdp->GetFrameWidth();
	return _scanlineCount;
}

FrameInfo MdEventManager::GetDisplayBufferSize()
{
	FrameInfo size;
	size.Width = _displayWidth;
	size.Height = _scanlineCount;
	return size;
}

void MdEventManager::DrawScreen(uint32_t* buffer)
{
	//Best-effort ARGB conversion of the VDP's completed frame (9-bit packed R/G/B CRAM values,
	//see MdVdp.h) into the event viewer's display buffer. Rows/columns beyond the VDP's current
	//frame size (e.g. H32 mode, or before the first frame completes) are left black.
	uint16_t* src = _vdp->GetScreenBuffer();
	uint32_t frameWidth = _vdp->GetFrameWidth();
	uint32_t frameHeight = _vdp->GetFrameHeight();

	memset(buffer, 0, _displayWidth * _scanlineCount * sizeof(uint32_t));
	if(!src) {
		return;
	}

	for(uint32_t y = 0; y < frameHeight && y < _scanlineCount; y++) {
		for(uint32_t x = 0; x < frameWidth && x < _displayWidth; x++) {
			uint16_t color = src[y * frameWidth + x];
			uint8_t r = (color & 0x07) * 255 / 7;
			uint8_t g = ((color >> 3) & 0x07) * 255 / 7;
			uint8_t b = ((color >> 6) & 0x07) * 255 / 7;
			buffer[y * _displayWidth + x] = 0xFF000000 | (r << 16) | (g << 8) | b;
		}
	}
}

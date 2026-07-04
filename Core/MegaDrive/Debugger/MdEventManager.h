#pragma once
#include "pch.h"
#include "Debugger/DebugTypes.h"
#include "Debugger/BaseEventManager.h"
#include "Utilities/SimpleLock.h"

enum class DebugEventType;
struct DebugEventInfo;
class MdMemoryManager;
class MdVdp;
class MdConsole;
class Debugger;

struct MdEventViewerConfig : public BaseEventViewerConfig
{
	EventViewerCategoryCfg Irq;
	EventViewerCategoryCfg MarkedBreakpoints;

	EventViewerCategoryCfg VdpVramWrite;
	EventViewerCategoryCfg VdpCramWrite;
	EventViewerCategoryCfg VdpVsramWrite;
	EventViewerCategoryCfg VdpRegisterWrite;

	bool ShowPreviousFrameEvents;
};

// Event viewer for the Mega Drive's 68000 bus - tracks VDP register/VRAM/CRAM/VSRAM writes plus
// IRQs against a per-scanline/per-master-clock-cycle grid, following the same
// AddEvent()/DrawScreen()/GetEvent() contract as SmsEventManager. The coordinate system used for
// the event grid is the VDP's own "dot clock" (0-3419 master-clock ticks per scanline, see
// MdVdp::GetCycle()) rather than a display-pixel-scaled one, so event timing stays exact;
// DrawScreen()/ConvertScanlineCycleToRowColumn() handle mapping that down to the (smaller)
// on-screen display buffer for visualization only.
class MdEventManager final : public BaseEventManager
{
private:
	static constexpr uint32_t MclksPerLine = 3420;

	MdEventViewerConfig _config;

	MdVdp* _vdp;
	MdConsole* _console;
	Debugger* _debugger;

	uint32_t _scanlineCount = 262;
	uint32_t _displayWidth = 320;

protected:
	bool ShowPreviousFrameEvents() override;
	void ConvertScanlineCycleToRowColumn(int32_t& x, int32_t& y) override;
	void DrawScreen(uint32_t* buffer) override;

public:
	MdEventManager(Debugger* debugger, MdConsole* console, MdVdp* vdp);
	~MdEventManager();

	void AddEvent(DebugEventType type, MemoryOperationInfo& operation, int32_t breakpointId = -1) override;
	void AddEvent(DebugEventType type) override;

	EventViewerCategoryCfg GetEventConfig(DebugEventInfo& evt) override;

	uint32_t TakeEventSnapshot(bool forAutoRefresh) override;
	DebugEventInfo GetEvent(uint16_t y, uint16_t x) override;

	FrameInfo GetDisplayBufferSize() override;
	void SetConfiguration(BaseEventViewerConfig& config) override;
};

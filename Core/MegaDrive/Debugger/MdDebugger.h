#pragma once
#include "pch.h"
#include "Debugger/DebugTypes.h"
#include "Debugger/IDebugger.h"
#include "MegaDrive/MdTypes.h"

class Disassembler;
class Debugger;
class MdTraceLogger;
class MdConsole;
class MdMemoryManager;
class CallstackManager;
class MemoryAccessCounter;
class BreakpointManager;
class EmuSettings;
class MdAssembler;
class Emulator;
class CodeDataLogger;
class MdVdp;
class MdVdpTools;
class MdEventManager;
class DummyMdCpu;

enum class MemoryOperationType;

// IDebugger implementation for the Mega Drive's 68000 main CPU - the debugger "hub" for M68k,
// following SmsDebugger's overall shape (SMS being the closest single-bus-owner template) but
// split from the Z80 sub-CPU's own debugger (MdZ80Debugger), mirroring how SNES splits
// SnesDebugger/SpcDebugger for its own two-CPU-types-sharing-one-console case.
//
// Documented gap: MdMemoryManager's bus decode (Read/Write) doesn't call into the generic
// Debugger::ProcessMemoryRead/Write hooks the way every other console's memory manager does -
// wiring that up is out of scope for this phase (kept minimal/low-risk given how central that
// code path is - see MdMemoryManager.cpp). Practical effect: read/write breakpoints and the
// memory-access-driven parts of the event viewer/uninitialized-read detection don't fire during
// normal Run(); execute breakpoints (via ProcessInstruction, below) and step-over/step-out's
// predictive breakpoint check (via DummyMdCpu, which is fully self-contained and doesn't depend
// on that wiring) both work normally.
class MdDebugger final : public IDebugger
{
	Debugger* _debugger;
	Emulator* _emu;
	MdMemoryManager* _cpu;
	MdVdp* _vdp;
	MdConsole* _console;
	Disassembler* _disassembler;
	MemoryAccessCounter* _memoryAccessCounter;
	EmuSettings* _settings;

	unique_ptr<MdEventManager> _eventManager;
	unique_ptr<MdVdpTools> _ppuTools;
	unique_ptr<CallstackManager> _callstackManager;
	unique_ptr<CodeDataLogger> _codeDataLogger;
	unique_ptr<BreakpointManager> _breakpointManager;
	unique_ptr<MdAssembler> _assembler;
	unique_ptr<MdTraceLogger> _traceLogger;
	unique_ptr<DummyMdCpu> _dummyCpu;

	uint16_t _prevOpCode = 0x4E71; //NOP
	uint32_t _prevStackPointer = 0;
	uint32_t _prevProgramCounter = 0;

	string _cdlFile;

	//MdCpu's live register storage (MdCpu::Registers, see MdCpu.h) has a different layout than
	//the debugger-facing MdCpuState (MdTypes.h) - unlike e.g. SmsCpu, whose own live state
	//already *is* the BaseState-derived SmsCpuState. GetState() refreshes this shadow copy from
	//the live registers on every call; external edits (Debugger::SetCpuState's memcpy) are
	//written back into the live registers by CommitCpuState(), which Debugger::SetCpuState calls
	//right after copying into this struct (see Debugger.cpp's CpuType::M68k case).
	MdCpuState _cpuState = {};

	__forceinline uint8_t GetPrevOpCodeSize();
	__forceinline void ProcessCallStackUpdates(AddressInfo& destAddr, uint32_t destPc, uint32_t sp);

public:
	MdDebugger(Debugger* debugger);
	~MdDebugger();

	void OnBeforeBreak(CpuType cpuType) override;
	void Reset() override;

	void ProcessInstruction();
	void ProcessRead(uint32_t addr, uint8_t value, MemoryOperationType type);
	void ProcessWrite(uint32_t addr, uint8_t value, MemoryOperationType type);

	void ProcessInterrupt(uint32_t originalPc, uint32_t currentPc, bool forNmi) override;

	void Run() override;
	void Step(int32_t stepCount, StepType type) override;
	StepBackConfig GetStepBackConfig() override;

	void DrawPartialFrame() override;

	bool SaveRomToDisk(string filename, bool saveAsIps, CdlStripOption stripOption);

	void ProcessInputOverrides(DebugControllerState inputOverrides[8]) override;

	void SetProgramCounter(uint32_t addr, bool updateDebuggerOnly = false) override;
	uint32_t GetProgramCounter(bool getInstPc) override;
	uint64_t GetCpuCycleCount(bool forProfiler) override;
	void ResetPrevOpCode() override;

	DebuggerFeatures GetSupportedFeatures() override;

	BaseEventManager* GetEventManager() override;
	IAssembler* GetAssembler() override;
	CallstackManager* GetCallstackManager() override;
	BreakpointManager* GetBreakpointManager() override;
	ITraceLogger* GetTraceLogger() override;
	PpuTools* GetPpuTools() override;
	ISerializable* GetSerializableCpu() override;

	BaseState& GetState() override;
	void GetPpuState(BaseState& state) override;
	void SetPpuState(BaseState& state) override;

	//Called by Debugger::SetCpuState right after it copies edited register values into whatever
	//GetState() returned - pushes those edits into MdCpu's actual live registers (see this
	//class' _cpuState member comment).
	void CommitCpuState();
};

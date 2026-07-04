#pragma once
#include "pch.h"
#include "Debugger/DebugTypes.h"
#include "Debugger/IDebugger.h"

class Debugger;
class Emulator;
class MdConsole;
class MdZ80;
class MdVdp;
class CallstackManager;
class BreakpointManager;
class MdAssembler;
class MdEventManager;
class MdZ80TraceLogger;

// IDebugger implementation for the Mega Drive's Z80 sound sub-CPU.
//
// Deliberately reduced scope, matching MdZ80.h's own header comment ("Full debugger integration
// -  instruction/interrupt hooks, disassembler dummy-CPU mode - is intentionally left for a
// later phase, so this class has no Emulator/console dependency and no DUMMYCPU build"): nothing
// calls into a per-instruction/per-access hook for the Z80 the way MdConsole::RunFrame does for
// the 68000 (via Emulator::ProcessInstruction<CpuType::M68k>()) - Debugger::ProcessInstruction<T>()
// has no CpuType::MdZ80 case at all (see Debugger.cpp), so this class doesn't implement a
// ProcessInstruction() method the way MdDebugger/SmsDebugger do.
//
// Practical effect: register/cycle-count state inspection, the (mostly static, CDL-less)
// disassembly view, and manual "set program counter" all work; breakpoints, stepping,
// call-stack tracking and the trace logger don't currently fire since nothing drives them for
// this CPU. A future phase can add the missing hook(s) into MdZ80.cpp's Exec() without needing
// any further changes to this class.
class MdZ80Debugger final : public IDebugger
{
	Debugger* _debugger;
	Emulator* _emu;
	MdZ80* _z80;
	MdConsole* _console;

	unique_ptr<MdEventManager> _eventManager;
	unique_ptr<CallstackManager> _callstackManager;
	unique_ptr<BreakpointManager> _breakpointManager;
	unique_ptr<MdAssembler> _assembler;
	unique_ptr<MdZ80TraceLogger> _traceLogger;

public:
	MdZ80Debugger(Debugger* debugger);
	~MdZ80Debugger();

	void Reset() override;

	void Run() override;
	void Step(int32_t stepCount, StepType type) override;

	void SetProgramCounter(uint32_t addr, bool updateDebuggerOnly = false) override;
	uint32_t GetProgramCounter(bool getInstPc) override;
	uint64_t GetCpuCycleCount(bool forProfiler) override;

	BaseEventManager* GetEventManager() override;
	IAssembler* GetAssembler() override;
	CallstackManager* GetCallstackManager() override;
	BreakpointManager* GetBreakpointManager() override;
	ITraceLogger* GetTraceLogger() override;
	ISerializable* GetSerializableCpu() override;

	BaseState& GetState() override;
};

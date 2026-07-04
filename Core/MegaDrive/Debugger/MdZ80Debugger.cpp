#include "pch.h"
#include "MegaDrive/Debugger/MdZ80Debugger.h"
#include "MegaDrive/Debugger/MdAssembler.h"
#include "MegaDrive/Debugger/MdEventManager.h"
#include "MegaDrive/Debugger/MdTraceLogger.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/MdZ80.h"
#include "MegaDrive/MdVdp.h"
#include "Debugger/Debugger.h"
#include "Debugger/CallstackManager.h"
#include "Debugger/BreakpointManager.h"
#include "Debugger/StepBackManager.h"
#include "Shared/Emulator.h"

MdZ80Debugger::MdZ80Debugger(Debugger* debugger) : IDebugger(debugger->GetEmulator())
{
	_debugger = debugger;
	_emu = debugger->GetEmulator();
	_console = (MdConsole*)debugger->GetConsole();
	_z80 = _console->GetMemoryManager()->GetZ80();

	_traceLogger.reset(new MdZ80TraceLogger(debugger, this, _console->GetVdp()));

	_stepBackManager.reset(new StepBackManager(_emu, this));
	_eventManager.reset(new MdEventManager(debugger, _console, _console->GetVdp()));
	_callstackManager.reset(new CallstackManager(debugger, this));
	_breakpointManager.reset(new BreakpointManager(debugger, this, CpuType::MdZ80, _eventManager.get()));
	_step.reset(new StepRequest());
	_assembler.reset(new MdAssembler(debugger->GetLabelManager()));
}

MdZ80Debugger::~MdZ80Debugger()
{
}

void MdZ80Debugger::Reset()
{
	_callstackManager->Clear();
}

void MdZ80Debugger::Run()
{
	_step.reset(new StepRequest());
}

void MdZ80Debugger::Step(int32_t stepCount, StepType type)
{
	//See this class' header comment - nothing currently drives per-instruction stepping for the
	//Z80 sub-CPU, so this just records the request without any enforcement.
	StepRequest step(type);
	switch(type) {
		case StepType::Step: step.StepCount = stepCount; break;
		case StepType::CpuCycleStep: step.CpuCycleStepCount = stepCount; break;
		default: break;
	}
	_step.reset(new StepRequest(step));
}

void MdZ80Debugger::SetProgramCounter(uint32_t addr, bool updateDebuggerOnly)
{
	if(!updateDebuggerOnly) {
		_z80->GetState().PC = (uint16_t)addr;
	}
}

uint32_t MdZ80Debugger::GetProgramCounter(bool getInstPc)
{
	return _z80->GetState().PC;
}

uint64_t MdZ80Debugger::GetCpuCycleCount(bool forProfiler)
{
	return _z80->GetCycleCount();
}

BaseEventManager* MdZ80Debugger::GetEventManager()
{
	return _eventManager.get();
}

IAssembler* MdZ80Debugger::GetAssembler()
{
	return _assembler.get();
}

CallstackManager* MdZ80Debugger::GetCallstackManager()
{
	return _callstackManager.get();
}

BreakpointManager* MdZ80Debugger::GetBreakpointManager()
{
	return _breakpointManager.get();
}

ITraceLogger* MdZ80Debugger::GetTraceLogger()
{
	return _traceLogger.get();
}

ISerializable* MdZ80Debugger::GetSerializableCpu()
{
	//MdZ80 isn't ISerializable yet (see MdZ80.h's header comment).
	return nullptr;
}

BaseState& MdZ80Debugger::GetState()
{
	return _z80->GetState();
}

#include "pch.h"
#include "MegaDrive/Debugger/MdDebugger.h"
#include "MegaDrive/Debugger/MdAssembler.h"
#include "MegaDrive/Debugger/MdDisUtils.h"
#include "MegaDrive/Debugger/MdEventManager.h"
#include "MegaDrive/Debugger/MdTraceLogger.h"
#include "MegaDrive/Debugger/MdVdpTools.h"
#include "MegaDrive/Debugger/DummyMdCpu.h"
#include "MegaDrive/Input/MdControlPad.h"
#include "MegaDrive/MdConsole.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/MdVdp.h"
#include "MegaDrive/MdControlManager.h"
#include "Debugger/DisassemblyInfo.h"
#include "Debugger/Disassembler.h"
#include "Debugger/CallstackManager.h"
#include "Debugger/BreakpointManager.h"
#include "Debugger/Debugger.h"
#include "Debugger/MemoryAccessCounter.h"
#include "Debugger/ExpressionEvaluator.h"
#include "Debugger/MemoryDumper.h"
#include "Debugger/CodeDataLogger.h"
#include "Debugger/BaseEventManager.h"
#include "Debugger/StepBackManager.h"
#include "Utilities/Patches/IpsPatcher.h"
#include "Utilities/HexUtilities.h"
#include "Shared/EmuSettings.h"
#include "Shared/Emulator.h"
#include "Shared/BaseControlManager.h"
#include "Shared/MemoryOperationType.h"

MdDebugger::MdDebugger(Debugger* debugger) : IDebugger(debugger->GetEmulator())
{
	_debugger = debugger;
	_emu = debugger->GetEmulator();

	_disassembler = debugger->GetDisassembler();
	_memoryAccessCounter = debugger->GetMemoryAccessCounter();

	_console = ((MdConsole*)debugger->GetConsole());

	_cpu = _console->GetMemoryManager();
	_vdp = _console->GetVdp();

	_settings = debugger->GetEmulator()->GetSettings();

	_codeDataLogger.reset(new CodeDataLogger(debugger, MemoryType::MdCartRom, _emu->GetMemory(MemoryType::MdCartRom).Size, CpuType::M68k, _emu->GetCrc32()));
	_cdlFile = _codeDataLogger->GetCdlFilePath(_emu->GetRomInfo().RomFile.GetFileName());
	_codeDataLogger->LoadCdlFile(_cdlFile, _settings->GetDebugConfig().AutoResetCdl);

	_traceLogger.reset(new MdTraceLogger(debugger, this, _vdp));
	_ppuTools.reset(new MdVdpTools(debugger, _emu, _console));

	_stepBackManager.reset(new StepBackManager(_emu, this));
	_eventManager.reset(new MdEventManager(debugger, _console, _vdp));
	_callstackManager.reset(new CallstackManager(debugger, this));
	_breakpointManager.reset(new BreakpointManager(debugger, this, CpuType::M68k, _eventManager.get()));
	_step.reset(new StepRequest());
	_assembler.reset(new MdAssembler(debugger->GetLabelManager()));

	_dummyCpu.reset(new DummyMdCpu());
	_dummyCpu->Init(_cpu);
}

MdDebugger::~MdDebugger()
{
	_codeDataLogger->SaveCdlFile(_cdlFile);
}

void MdDebugger::OnBeforeBreak(CpuType cpuType)
{
}

void MdDebugger::Reset()
{
	_callstackManager->Clear();
	ResetPrevOpCode();
}

uint8_t MdDebugger::GetPrevOpCodeSize()
{
	return MdDisUtils::GetOpSize((uint8_t)(_prevOpCode >> 8), _prevProgramCounter, MemoryType::MdMemory, _debugger->GetMemoryDumper());
}

void MdDebugger::ProcessCallStackUpdates(AddressInfo& destAddr, uint32_t destPc, uint32_t sp)
{
	if(MdDisUtils::IsJumpToSub(_prevOpCode) && destPc != _prevProgramCounter + GetPrevOpCodeSize()) {
		//JSR/BSR/TRAP, and PC doesn't match the next instruction, so the call was (probably) done
		uint8_t opSize = GetPrevOpCodeSize();
		uint32_t returnPc = _prevProgramCounter + opSize;
		AddressInfo src = _console->GetAbsoluteAddress(_prevProgramCounter);
		AddressInfo ret = _console->GetAbsoluteAddress(returnPc);
		_callstackManager->Push(src, _prevProgramCounter, destAddr, destPc, ret, returnPc, _prevStackPointer, StackFrameFlags::None);
	} else if(MdDisUtils::IsReturnInstruction(_prevOpCode)) {
		if(destPc != _prevProgramCounter + GetPrevOpCodeSize()) {
			//RTS/RTE/RTR used, and PC doesn't match the next instruction, so the return was (probably) taken
			_callstackManager->Pop(destAddr, destPc, sp);
		}

		if(_step->BreakAddress == (int32_t)destPc && _step->BreakStackPointer == (int32_t)sp) {
			//RTS - if we're on the expected return address, break immediately (for step over/step out)
			_step->Break(BreakSource::CpuStep);
		}
	}
}

void MdDebugger::ProcessInstruction()
{
	//See MdConsole::RunFrame's header comment: r.pc always points 4 bytes past the instruction
	//about to run at this point (2 words already prefetched into r.ir/r.irc), and r.ir (not
	//r.ird, which still holds the *previous* instruction until MdCpu::Instruction() itself runs)
	//holds the opcode about to execute.
	MdCpu::Registers& r = _cpu->r;
	uint32_t pc = r.pc - 4;
	uint16_t opCode = r.ir;

	AddressInfo addressInfo = _console->GetAbsoluteAddress(pc);
	MemoryOperationInfo operation(pc, opCode >> 8, MemoryOperationType::ExecOpCode, MemoryType::MdMemory);
	InstructionProgress.LastMemOperation = operation;
	InstructionProgress.StartCycle = _cpu->GetCpuCycleCount();

	if(addressInfo.Address >= 0) {
		if(addressInfo.Type == MemoryType::MdCartRom) {
			_codeDataLogger->SetCode(addressInfo.Address, MdDisUtils::GetOpFlags(_prevOpCode, pc, _prevProgramCounter, GetPrevOpCodeSize()));
		}
		_disassembler->BuildCache(addressInfo, 0, CpuType::M68k);
	}

	ProcessCallStackUpdates(addressInfo, pc, r.a[7]);

	_prevOpCode = opCode;
	_prevProgramCounter = pc;
	_prevStackPointer = r.a[7];

	_step->ProcessCpuExec();

	if(_step->StepCount != 0 && _breakpointManager->HasBreakpoints() && _settings->GetDebugConfig().UsePredictiveBreakpoints) {
		_dummyCpu->SetDummyState(r);
		_dummyCpu->Exec();
		for(uint32_t i = 0; i < _dummyCpu->GetOperationCount(); i++) {
			MemoryOperationInfo memOp = _dummyCpu->GetOperationInfo(i);
			if(_breakpointManager->HasBreakpointForType(memOp.Type)) {
				AddressInfo absAddr = _console->GetAbsoluteAddress(memOp.Address);
				_debugger->ProcessPredictiveBreakpoint(CpuType::M68k, _breakpointManager.get(), memOp, absAddr);
			}
		}
	}

	_debugger->ProcessBreakConditions(CpuType::M68k, *_step.get(), _breakpointManager.get(), operation, addressInfo);
}

void MdDebugger::ProcessRead(uint32_t addr, uint8_t value, MemoryOperationType type)
{
	//Documented gap: not currently called - see this class' header comment. Kept implemented
	//(rather than removed) so a future phase can wire it into MdMemoryManager's bus decode with
	//no further changes needed here.
	AddressInfo addressInfo = _console->GetAbsoluteAddress(addr);
	MemoryOperationInfo operation(addr, value, type, MemoryType::MdMemory);
	InstructionProgress.LastMemOperation = operation;

	if(_traceLogger->IsEnabled()) {
		_traceLogger->LogNonExec(operation, addressInfo);
	}

	_memoryAccessCounter->ProcessMemoryRead(addressInfo, _console->GetMasterClock());
	_step->ProcessCpuCycle();
	_debugger->ProcessBreakConditions(CpuType::M68k, *_step.get(), _breakpointManager.get(), operation, addressInfo);
}

void MdDebugger::ProcessWrite(uint32_t addr, uint8_t value, MemoryOperationType type)
{
	//See ProcessRead's comment - not currently called.
	AddressInfo addressInfo = _console->GetAbsoluteAddress(addr);
	MemoryOperationInfo operation(addr, value, type, MemoryType::MdMemory);
	InstructionProgress.LastMemOperation = operation;

	if(addressInfo.Type == MemoryType::MdWorkRam || addressInfo.Type == MemoryType::MdCartRam) {
		_disassembler->InvalidateCache(addressInfo, CpuType::M68k);
	}

	if(_traceLogger->IsEnabled()) {
		_traceLogger->LogNonExec(operation, addressInfo);
	}

	_memoryAccessCounter->ProcessMemoryWrite(addressInfo, _console->GetMasterClock());
	_step->ProcessCpuCycle();
	_debugger->ProcessBreakConditions(CpuType::M68k, *_step.get(), _breakpointManager.get(), operation, addressInfo);
}

void MdDebugger::ProcessInterrupt(uint32_t originalPc, uint32_t currentPc, bool forNmi)
{
	//Documented gap: MdCpu doesn't call into this (see MdCpu.h's header comment - no debugger
	//dependency is wired into its exception/interrupt handling this phase), so RunToIrq/RunToNmi
	//and interrupt-triggered call-stack tracking aren't currently exercised. Implemented anyway
	//so a future phase can call it directly with no further changes needed here.
	AddressInfo ret = _console->GetAbsoluteAddress(originalPc);
	AddressInfo dest = _console->GetAbsoluteAddress(currentPc);

	if(dest.Type == MemoryType::MdCartRom && dest.Address >= 0) {
		_codeDataLogger->SetCode(dest.Address, CdlFlags::SubEntryPoint);
	}

	uint32_t originalSp = _cpu->r.a[7];
	_prevStackPointer = originalSp;

	ProcessCallStackUpdates(ret, originalPc, originalSp);
	ResetPrevOpCode();

	_debugger->InternalProcessInterrupt(CpuType::M68k, *this, *_step.get(), ret, originalPc, dest, currentPc, ret, originalPc, originalSp, forNmi);
}

void MdDebugger::Run()
{
	_step.reset(new StepRequest());
}

void MdDebugger::Step(int32_t stepCount, StepType type)
{
	StepRequest step(type);

	switch(type) {
		case StepType::Step: step.StepCount = stepCount; break;
		case StepType::StepOut:
			step.BreakAddress = _callstackManager->GetReturnAddress();
			step.BreakStackPointer = _callstackManager->GetReturnStackPointer();
			break;

		case StepType::StepOver:
			if(MdDisUtils::IsJumpToSub(_prevOpCode)) {
				step.BreakAddress = _prevProgramCounter + GetPrevOpCodeSize();
				step.BreakStackPointer = _prevStackPointer;
			} else {
				//For any other instruction, step over is the same as step into
				step.StepCount = 1;
			}
			break;

		case StepType::CpuCycleStep: step.CpuCycleStepCount = stepCount; break;
		case StepType::PpuStep: step.PpuStepCount = stepCount; break;
		case StepType::PpuScanline: step.PpuStepCount = 3420 * stepCount; break;
		case StepType::PpuFrame: step.PpuStepCount = 3420 * _vdp->GetScanlineCount() * stepCount; break;
		case StepType::SpecificScanline: step.BreakScanline = stepCount; break;
	}

	_step.reset(new StepRequest(step));
}

StepBackConfig MdDebugger::GetStepBackConfig()
{
	return {
		_cpu->GetCpuCycleCount() * 7,
		3420 * 2,
		3420u * 2 * _vdp->GetScanlineCount()
	};
}

void MdDebugger::DrawPartialFrame()
{
	//Documented gap: MdVdp doesn't expose a partial-frame preview hook this phase (unlike e.g.
	//SmsVdp::DebugSendFrame()) - the "show current in-progress frame while paused" debugger
	//feature just shows the last fully completed frame instead.
}

bool MdDebugger::SaveRomToDisk(string filename, bool saveAsIps, CdlStripOption stripOption)
{
	vector<uint8_t> output;

	uint8_t* prgRom = _debugger->GetMemoryDumper()->GetMemoryBuffer(MemoryType::MdCartRom);
	uint32_t prgRomSize = _debugger->GetMemoryDumper()->GetMemorySize(MemoryType::MdCartRom);
	vector<uint8_t> rom = vector<uint8_t>(prgRom, prgRom + prgRomSize);

	if(saveAsIps) {
		vector<uint8_t> originalRom;
		_emu->GetRomInfo().RomFile.ReadFile(originalRom);

		output = IpsPatcher::CreatePatch(originalRom, rom);
	} else {
		if(stripOption != CdlStripOption::StripNone) {
			_codeDataLogger->StripData(rom.data(), stripOption);
		}
		output = rom;
	}

	ofstream file(filename, ios::out | ios::binary);
	if(file) {
		file.write((char*)output.data(), output.size());
		file.close();
		return true;
	}
	return false;
}

void MdDebugger::ProcessInputOverrides(DebugControllerState inputOverrides[8])
{
	BaseControlManager* controlManager = _console->GetControlManager();
	for(int i = 0; i < 8; i++) {
		shared_ptr<BaseControlDevice> controller = controlManager->GetControlDeviceByIndex(i);
		if(controller && inputOverrides[i].HasPressedButton()) {
			controller->SetBitValue(MdControlPad::Buttons::Up, inputOverrides[i].Up);
			controller->SetBitValue(MdControlPad::Buttons::Down, inputOverrides[i].Down);
			controller->SetBitValue(MdControlPad::Buttons::Left, inputOverrides[i].Left);
			controller->SetBitValue(MdControlPad::Buttons::Right, inputOverrides[i].Right);
			controller->SetBitValue(MdControlPad::Buttons::A, inputOverrides[i].A);
			controller->SetBitValue(MdControlPad::Buttons::B, inputOverrides[i].B);
			controller->SetBitValue(MdControlPad::Buttons::C, inputOverrides[i].X);
			controller->SetBitValue(MdControlPad::Buttons::Start, inputOverrides[i].Start);
		}
	}
	controlManager->RefreshHubState();
}

void MdDebugger::SetProgramCounter(uint32_t addr, bool updateDebuggerOnly)
{
	if(!updateDebuggerOnly) {
		//Reset the prefetch queue to match - the next Instruction() call will decode/execute
		//starting at addr (mirrors MdMemoryManager::PowerOn's own reset-vector prefetch sequence).
		_cpu->r.pc = addr;
		_cpu->Prefetch();
		_cpu->Prefetch();
	}
	_prevOpCode = _cpu->r.ir;
	_prevProgramCounter = addr;
	_prevStackPointer = _cpu->r.a[7];
}

uint32_t MdDebugger::GetProgramCounter(bool getInstPc)
{
	return getInstPc ? _prevProgramCounter : (_cpu->r.pc - 4);
}

uint64_t MdDebugger::GetCpuCycleCount(bool forProfiler)
{
	return _cpu->GetCpuCycleCount();
}

void MdDebugger::ResetPrevOpCode()
{
	_prevOpCode = 0x4E71; //NOP
}

BaseEventManager* MdDebugger::GetEventManager()
{
	return _eventManager.get();
}

IAssembler* MdDebugger::GetAssembler()
{
	return _assembler.get();
}

CallstackManager* MdDebugger::GetCallstackManager()
{
	return _callstackManager.get();
}

BreakpointManager* MdDebugger::GetBreakpointManager()
{
	return _breakpointManager.get();
}

BaseState& MdDebugger::GetState()
{
	MdCpu::Registers& r = _cpu->r;
	for(int i = 0; i < 8; i++) {
		_cpuState.D[i] = r.d[i];
		_cpuState.A[i] = r.a[i];
	}
	_cpuState.Sp = r.a[7];
	_cpuState.Pc = r.pc;
	_cpuState.Sr = _cpu->ReadSR();
	_cpuState.CycleCount = _cpu->GetCpuCycleCount();
	return _cpuState;
}

void MdDebugger::CommitCpuState()
{
	MdCpu::Registers& r = _cpu->r;
	for(int i = 0; i < 8; i++) {
		r.d[i] = _cpuState.D[i];
		r.a[i] = _cpuState.A[i];
	}
	r.a[7] = _cpuState.Sp;
	r.pc = _cpuState.Pc;
	_cpu->WriteSR(_cpuState.Sr);
}

void MdDebugger::GetPpuState(BaseState& state)
{
	(MdVdpState&)state = _vdp->GetState();
}

void MdDebugger::SetPpuState(BaseState& state)
{
	_vdp->SetState((MdVdpState&)state);
}

ITraceLogger* MdDebugger::GetTraceLogger()
{
	return _traceLogger.get();
}

PpuTools* MdDebugger::GetPpuTools()
{
	return _ppuTools.get();
}

ISerializable* MdDebugger::GetSerializableCpu()
{
	//MdCpu/MdMemoryManager isn't ISerializable yet - see MdConsole::Serialize's own comment
	//("CPU/memory manager state isn't save-state-serializable yet"). Nothing to return here.
	return nullptr;
}

DebuggerFeatures MdDebugger::GetSupportedFeatures()
{
	DebuggerFeatures features = {};
	features.RunToIrq = false; //see ProcessInterrupt's comment - not wired up this phase
	features.RunToNmi = false;
	features.StepOver = true;
	features.StepOut = true;
	features.StepBack = true;
	features.CallStack = true;
	features.CpuCycleStep = true;
	features.ChangeProgramCounter = AllowChangeProgramCounter;

	//68000 exception vector table offsets (VectorType::Indirect - the CPU reads a 32-bit address
	//from this offset in the vector table and jumps there, unlike e.g. the Z80's fixed jump
	//targets). See MdCpu::MdVector for the full byte-offset list; only the most relevant subset
	//fits DebuggerFeatures::CpuVectors' 16-entry array.
	features.CpuVectors[0] = { "Bus Error", 0x08, VectorType::Indirect };
	features.CpuVectors[1] = { "Addr Error", 0x0C, VectorType::Indirect };
	features.CpuVectors[2] = { "Illegal Op", 0x10, VectorType::Indirect };
	features.CpuVectors[3] = { "Zero Divide", 0x14, VectorType::Indirect };
	features.CpuVectors[4] = { "CHK", 0x18, VectorType::Indirect };
	features.CpuVectors[5] = { "TRAPV", 0x1C, VectorType::Indirect };
	features.CpuVectors[6] = { "Privilege", 0x20, VectorType::Indirect };
	features.CpuVectors[7] = { "Trace", 0x24, VectorType::Indirect };
	features.CpuVectors[8] = { "IRQ 1", 0x64, VectorType::Indirect };
	features.CpuVectors[9] = { "IRQ 2", 0x68, VectorType::Indirect };
	features.CpuVectors[10] = { "IRQ 3", 0x6C, VectorType::Indirect };
	features.CpuVectors[11] = { "IRQ 4 (HBlank)", 0x70, VectorType::Indirect };
	features.CpuVectors[12] = { "IRQ 5", 0x74, VectorType::Indirect };
	features.CpuVectors[13] = { "IRQ 6 (VBlank)", 0x78, VectorType::Indirect };
	features.CpuVectors[14] = { "IRQ 7", 0x7C, VectorType::Indirect };
	features.CpuVectorCount = 15;

	return features;
}

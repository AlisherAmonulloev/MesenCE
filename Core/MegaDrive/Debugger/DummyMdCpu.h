#pragma once
#include "pch.h"
#include "MegaDrive/MdCpu.h"
#include "Debugger/DebugTypes.h"

class MdMemoryManager;

// Side-effect-free re-execution of a single 68000 instruction, used by MdDebugger's step-over/
// step-out predictive-breakpoint check (mirrors SMS/Debugger/DummySmsCpu.h's role for SmsCpu).
//
// Unlike DummySmsCpu (which is literally SmsCpu recompiled with a DUMMYCPU macro - SmsCpu.h/.cpp
// were written with #ifdef DUMMYCPU branches baked in from the start), MdCpu has no such macro
// story, and this phase's scope explicitly excludes modifying MdCpu.cpp/MdCpu.*.inc. Instead, this
// class relies on the seam MdCpu was already designed with: Idle/Wait/Read/Write are pure virtual
// (see MdCpu.h's header comment - "All bus and timing access goes through virtual methods that the
// memory manager (and the test harness) override"), so a second, independent subclass can safely
// re-run MdCpu::Instruction() against a copy of the CPU registers without touching real emulation
// state:
//   - Idle/Wait are no-ops (no VDP/Z80/OPN2 timing advance - this class only cares about the
//     addresses touched, not accurate cycle timing).
//   - Read() is satisfied via MdMemoryManager::DebugRead(), which is already side-effect-free
//     (it never reaches MdVdp's control/data ports - see MdMemoryManager::ReadByte, which treats
//     $C00000-$DFFFFF as open bus; that window is only handled by the *real* CPU's word-level
//     Read()/MdMemoryManager::Read(), never by ReadByte/DebugRead).
//   - Write() is intercepted and never applied to real memory - only logged, exactly like
//     DummySmsCpu's own write handling.
//
// Documented simplification: MdCpu's bus interface doesn't tag *why* a given Read()/Write() call is
// happening (opcode fetch vs. extension word vs. operand access - see MdDisUtils.h's header comment
// making the same observation for GetEffectiveAddress), so every access recorded here is generically
// tagged Read/Write rather than ExecOpCode/ExecOperand. This is enough for MdDebugger's predictive
// breakpoint check (which only cares about Read/Write breakpoints on the addresses the *next*
// instruction would touch), but isn't precise enough for CDL/opcode-fetch classification.
class DummyMdCpu : public MdCpu
{
private:
	MdMemoryManager* _memoryManager = nullptr;

	uint32_t _memOpCounter = 0;
	MemoryOperationInfo _memOperations[64] = {};

	void LogMemoryOperation(uint32_t addr, uint8_t value, MemoryOperationType type);

public:
	void Init(MdMemoryManager* memoryManager);

	void SetDummyState(MdCpu::Registers& state);
	void Exec();

	uint32_t GetOperationCount();
	MemoryOperationInfo GetOperationInfo(uint32_t index);

	void Idle(uint32_t clocks) override;
	void Wait(uint32_t clocks) override;
	uint16_t Read(bool upper, bool lower, uint32_t address, uint16_t data = 0) override;
	void Write(bool upper, bool lower, uint32_t address, uint16_t data) override;
};

#pragma once
#include "pch.h"
#include "Debugger/BaseTraceLogger.h"
#include "MegaDrive/MdTypes.h"
#include "MegaDrive/MdZ80.h"

class DisassemblyInfo;
class Debugger;
class MdVdp;

// Trace logger for the Mega Drive's 68000 main CPU. D0-D7/A0-A7 are mapped onto
// BaseTraceLogger's generic R0-R15 slots (8 data + 8 address registers = 16, exactly matching
// the slots already used by e.g. the SNES GSU's own general-purpose registers) rather than
// adding new RowDataType entries - only this class' own GetFormatTagType()/GetTraceRow() need
// to know about the mapping, so it's fully self-contained and needs no shared-file changes.
class MdTraceLogger : public BaseTraceLogger<MdTraceLogger, MdCpuState>
{
private:
	MdVdp* _vdp = nullptr;

protected:
	RowDataType GetFormatTagType(string& tag) override;

public:
	MdTraceLogger(Debugger* debugger, IDebugger* cpuDebugger, MdVdp* vdp);

	void GetTraceRow(string& output, MdCpuState& cpuState, TraceLogPpuState& ppuState, DisassemblyInfo& disassemblyInfo);
	void LogPpuState();

	__forceinline uint32_t GetProgramCounter(MdCpuState& state) { return state.Pc; }
	__forceinline uint64_t GetCycleCount(MdCpuState& state) { return state.CycleCount; }
	__forceinline uint8_t GetStackPointer(MdCpuState& state) { return (uint8_t)state.Sp; }
};

// Trace logger for the Mega Drive's Z80 sound sub-CPU - register set/format tags mirror
// SmsTraceLogger exactly, since MdZ80 is a direct port of SmsCpu (see MdZ80.h).
class MdZ80TraceLogger : public BaseTraceLogger<MdZ80TraceLogger, MdZ80State>
{
private:
	MdVdp* _vdp = nullptr;

protected:
	RowDataType GetFormatTagType(string& tag) override;

public:
	MdZ80TraceLogger(Debugger* debugger, IDebugger* cpuDebugger, MdVdp* vdp);

	void GetTraceRow(string& output, MdZ80State& cpuState, TraceLogPpuState& ppuState, DisassemblyInfo& disassemblyInfo);
	void LogPpuState();

	__forceinline uint32_t GetProgramCounter(MdZ80State& state) { return state.PC; }
	__forceinline uint64_t GetCycleCount(MdZ80State& state) { return state.CycleCount; }
	__forceinline uint8_t GetStackPointer(MdZ80State& state) { return (uint8_t)state.SP; }
};

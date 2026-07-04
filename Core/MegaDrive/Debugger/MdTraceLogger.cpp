#include "pch.h"
#include "MegaDrive/Debugger/MdTraceLogger.h"
#include "MegaDrive/MdVdp.h"
#include "MegaDrive/MdTypes.h"
#include "Debugger/DisassemblyInfo.h"
#include "Debugger/Debugger.h"
#include "Debugger/DebugTypes.h"
#include "Utilities/HexUtilities.h"

MdTraceLogger::MdTraceLogger(Debugger* debugger, IDebugger* cpuDebugger, MdVdp* vdp) : BaseTraceLogger(debugger, cpuDebugger, CpuType::M68k)
{
	_vdp = vdp;
}

RowDataType MdTraceLogger::GetFormatTagType(string& tag)
{
	if(tag == "D0") return RowDataType::R0;
	if(tag == "D1") return RowDataType::R1;
	if(tag == "D2") return RowDataType::R2;
	if(tag == "D3") return RowDataType::R3;
	if(tag == "D4") return RowDataType::R4;
	if(tag == "D5") return RowDataType::R5;
	if(tag == "D6") return RowDataType::R6;
	if(tag == "D7") return RowDataType::R7;
	if(tag == "A0") return RowDataType::R8;
	if(tag == "A1") return RowDataType::R9;
	if(tag == "A2") return RowDataType::R10;
	if(tag == "A3") return RowDataType::R11;
	if(tag == "A4") return RowDataType::R12;
	if(tag == "A5") return RowDataType::R13;
	if(tag == "A6") return RowDataType::R14;
	if(tag == "A7" || tag == "SP") return RowDataType::R15;
	if(tag == "SR") return RowDataType::PS;
	return RowDataType::Text;
}

void MdTraceLogger::GetTraceRow(string& output, MdCpuState& cpuState, TraceLogPpuState& ppuState, DisassemblyInfo& disassemblyInfo)
{
	for(RowPart& rowPart : _rowParts) {
		switch(rowPart.DataType) {
			case RowDataType::R0: WriteIntValue(output, cpuState.D[0], rowPart); break;
			case RowDataType::R1: WriteIntValue(output, cpuState.D[1], rowPart); break;
			case RowDataType::R2: WriteIntValue(output, cpuState.D[2], rowPart); break;
			case RowDataType::R3: WriteIntValue(output, cpuState.D[3], rowPart); break;
			case RowDataType::R4: WriteIntValue(output, cpuState.D[4], rowPart); break;
			case RowDataType::R5: WriteIntValue(output, cpuState.D[5], rowPart); break;
			case RowDataType::R6: WriteIntValue(output, cpuState.D[6], rowPart); break;
			case RowDataType::R7: WriteIntValue(output, cpuState.D[7], rowPart); break;
			case RowDataType::R8: WriteIntValue(output, cpuState.A[0], rowPart); break;
			case RowDataType::R9: WriteIntValue(output, cpuState.A[1], rowPart); break;
			case RowDataType::R10: WriteIntValue(output, cpuState.A[2], rowPart); break;
			case RowDataType::R11: WriteIntValue(output, cpuState.A[3], rowPart); break;
			case RowDataType::R12: WriteIntValue(output, cpuState.A[4], rowPart); break;
			case RowDataType::R13: WriteIntValue(output, cpuState.A[5], rowPart); break;
			case RowDataType::R14: WriteIntValue(output, cpuState.A[6], rowPart); break;
			case RowDataType::R15: WriteIntValue(output, cpuState.Sp, rowPart); break;
			case RowDataType::PS: WriteIntValue(output, cpuState.Sr, rowPart); break;
			default: ProcessSharedTag(rowPart, output, cpuState, ppuState, disassemblyInfo); break;
		}
	}
}

void MdTraceLogger::LogPpuState()
{
	_ppuState[_currentPos] = {
		_vdp->GetCycle(),
		_vdp->GetCycle(),
		(int32_t)_vdp->GetScanline(),
		_vdp->GetFrameCount()
	};
}

MdZ80TraceLogger::MdZ80TraceLogger(Debugger* debugger, IDebugger* cpuDebugger, MdVdp* vdp) : BaseTraceLogger(debugger, cpuDebugger, CpuType::MdZ80)
{
	_vdp = vdp;
}

RowDataType MdZ80TraceLogger::GetFormatTagType(string& tag)
{
	if(tag == "A") return RowDataType::A;
	if(tag == "B") return RowDataType::B;
	if(tag == "C") return RowDataType::C;
	if(tag == "D") return RowDataType::D;
	if(tag == "E") return RowDataType::E;
	if(tag == "F") return RowDataType::F;
	if(tag == "H") return RowDataType::H;
	if(tag == "L") return RowDataType::L;
	if(tag == "A'") return RowDataType::AltA;
	if(tag == "B'") return RowDataType::AltB;
	if(tag == "C'") return RowDataType::AltC;
	if(tag == "D'") return RowDataType::AltD;
	if(tag == "E'") return RowDataType::AltE;
	if(tag == "F'") return RowDataType::AltF;
	if(tag == "H'") return RowDataType::AltH;
	if(tag == "L'") return RowDataType::AltL;
	if(tag == "I") return RowDataType::I;
	if(tag == "R") return RowDataType::R;
	if(tag == "IX") return RowDataType::IX;
	if(tag == "IY") return RowDataType::IY;
	if(tag == "PS") return RowDataType::PS;
	if(tag == "SP") return RowDataType::SP;
	return RowDataType::Text;
}

void MdZ80TraceLogger::GetTraceRow(string& output, MdZ80State& cpuState, TraceLogPpuState& ppuState, DisassemblyInfo& disassemblyInfo)
{
	constexpr char activeStatusLetters[8] = { 'S', 'Z', '5', 'H', '3', 'P', 'N', 'C' };
	constexpr char inactiveStatusLetters[8] = { 's', 'z', '-', 'h', '-', 'p', 'n', 'c' };

	for(RowPart& rowPart : _rowParts) {
		switch(rowPart.DataType) {
			case RowDataType::A: WriteIntValue(output, cpuState.A, rowPart); break;
			case RowDataType::B: WriteIntValue(output, cpuState.B, rowPart); break;
			case RowDataType::C: WriteIntValue(output, cpuState.C, rowPart); break;
			case RowDataType::D: WriteIntValue(output, cpuState.D, rowPart); break;
			case RowDataType::E: WriteIntValue(output, cpuState.E, rowPart); break;
			case RowDataType::F: WriteIntValue(output, cpuState.Flags, rowPart); break;
			case RowDataType::H: WriteIntValue(output, cpuState.H, rowPart); break;
			case RowDataType::L: WriteIntValue(output, cpuState.L, rowPart); break;
			case RowDataType::I: WriteIntValue(output, cpuState.I, rowPart); break;
			case RowDataType::R: WriteIntValue(output, cpuState.R, rowPart); break;
			case RowDataType::AltA: WriteIntValue(output, cpuState.AltA, rowPart); break;
			case RowDataType::AltB: WriteIntValue(output, cpuState.AltB, rowPart); break;
			case RowDataType::AltC: WriteIntValue(output, cpuState.AltC, rowPart); break;
			case RowDataType::AltD: WriteIntValue(output, cpuState.AltD, rowPart); break;
			case RowDataType::AltE: WriteIntValue(output, cpuState.AltE, rowPart); break;
			case RowDataType::AltF: WriteIntValue(output, cpuState.AltFlags, rowPart); break;
			case RowDataType::AltH: WriteIntValue(output, cpuState.AltH, rowPart); break;
			case RowDataType::AltL: WriteIntValue(output, cpuState.AltL, rowPart); break;
			case RowDataType::IX: WriteIntValue(output, (uint16_t)(cpuState.IXL | (cpuState.IXH << 8)), rowPart); break;
			case RowDataType::IY: WriteIntValue(output, (uint16_t)(cpuState.IYL | (cpuState.IYH << 8)), rowPart); break;
			case RowDataType::SP: WriteIntValue(output, cpuState.SP, rowPart); break;
			case RowDataType::PS: GetStatusFlag(activeStatusLetters, inactiveStatusLetters, output, cpuState.Flags, rowPart, 8); break;
			default: ProcessSharedTag(rowPart, output, cpuState, ppuState, disassemblyInfo); break;
		}
	}
}

void MdZ80TraceLogger::LogPpuState()
{
	_ppuState[_currentPos] = {
		_vdp->GetCycle(),
		_vdp->GetCycle(),
		(int32_t)_vdp->GetScanline(),
		_vdp->GetFrameCount()
	};
}

#pragma once
#include "pch.h"
#include "Debugger/DebugTypes.h"

class LabelManager;
class EmuSettings;
class MemoryDumper;
class MdConsole;
struct MdCpuState;

// 68000 disassembler for the Mega Drive's main CPU.
//
// This is a brand-new, independent decoder (MdCpu itself has no disassembly support by design -
// see MdCpu.h's header comment) that re-derives the same opcode -> mnemonic/operand mapping as
// MdCpu::BuildTable() (Core/MegaDrive/MdCpu.cpp), but for text generation instead of execution.
// Every bit pattern used below was cross-checked against the exact `pattern("...")` strings in
// BuildTable() to make sure the two stay in agreement.
//
// Coverage: every opcode MdCpu.h declares an instructionXXX() handler for is decoded to a real
// mnemonic. A handful of rarely-used or ambiguous combinations may not be pixel-perfect (see
// MdDisUtils.cpp's comments), and any opcode that doesn't decode to a known instruction (or any
// instruction whose full operand encoding - e.g. two 4-byte extended addressing modes on the same
// MOVE - would exceed DisassemblyInfo's shared 8-byte byte-code buffer) falls back to a raw
// ".dw $xxxx" display rather than crashing or producing garbage text.
class MdDisUtils
{
public:
	static void GetDisassembly(DisassemblyInfo& info, string& out, uint32_t memoryAddr, LabelManager* labelManager, EmuSettings* settings);
	static EffectiveAddressInfo GetEffectiveAddress(DisassemblyInfo& info, MdConsole* console, MdCpuState& state);

	//opCode here is only the high byte of the 16-bit opcode word - the low byte (and any further
	//extension words needed to determine size) is fetched from memoryDumper, mirroring how
	//SmsDisUtils::GetOpSize reads past its own first byte for ED/CB/DD/FD-prefixed instructions.
	static uint8_t GetOpSize(uint8_t opCode, uint32_t cpuAddress, MemoryType memType, MemoryDumper* memoryDumper);

	static bool IsJumpToSub(uint32_t opCode);
	static bool IsReturnInstruction(uint32_t opCode);
	static bool IsUnconditionalJump(uint32_t opCode);
	static bool IsConditionalJump(uint32_t opCode);
	static CdlFlags::CdlFlags GetOpFlags(uint32_t opCode, uint32_t pc, uint32_t prevPc, uint8_t prevOpSize);
};

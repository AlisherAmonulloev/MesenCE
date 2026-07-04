#include "pch.h"
#include "MegaDrive/Debugger/MdDisUtils.h"
#include "MegaDrive/MdCpu.h"
#include "MegaDrive/MdTypes.h"
#include "Debugger/DisassemblyInfo.h"
#include "Debugger/LabelManager.h"
#include "Debugger/MemoryDumper.h"
#include "Shared/MemoryType.h"
#include "Shared/EmuSettings.h"
#include "Utilities/FastString.h"
#include "Utilities/HexUtilities.h"

//See MdDisUtils.h for an overview. Every mask/value pair below was derived by hand from the
//`pattern("...")` bit strings in MdCpu::BuildTable() (Core/MegaDrive/MdCpu.cpp) - the comment next
//to each check names the instruction and (where not obvious) the BuildTable() comment it matches.

namespace {
	constexpr const char* _conditions[16] = {
		"t ", "f ", "hi", "ls", "cc", "cs", "ne", "eq",
		"vc", "vs", "pl", "mi", "ge", "lt", "le", "gt",
	};

	//MdCpu::EffectiveAddress remaps {mode=7, reg=0..4} to {mode=7..11} - see MdCpu.h. Mirrored
	//here so mode numbers agree with MdCpu's own AbsoluteShortIndirect..Immediate enum values.
	inline uint32_t RemapMode(uint32_t mode, uint32_t reg)
	{
		return mode == 7 ? mode + reg : mode;
	}

	//Number of extra 16-bit words a given (already-remapped) addressing mode consumes.
	inline uint32_t EaExtraWords(uint32_t mode, bool isLong)
	{
		switch(mode) {
			case MdCpu::AddressRegisterIndirectWithDisplacement: return 1; //d16(An)
			case MdCpu::AddressRegisterIndirectWithIndex: return 1;        //d8(An,Xn)
			case MdCpu::AbsoluteShortIndirect: return 1;                   //abs.W
			case MdCpu::AbsoluteLongIndirect: return 2;                    //abs.L
			case MdCpu::ProgramCounterIndirectWithDisplacement: return 1;  //d16(PC)
			case MdCpu::ProgramCounterIndirectWithIndex: return 1;         //d8(PC,Xn)
			case MdCpu::Immediate: return isLong ? 2 : 1;                  //#imm
			default: return 0;                                            //Dn, An, (An), (An)+, -(An)
		}
	}

	struct M68kDecoded {
		uint32_t extraWords = 0;
		bool jumpToSub = false;
		bool isReturn = false;
		bool uncondJump = false;
		bool condJump = false;
		bool valid = true;
	};

	//Pure bit-level decode (no memory access) - shared by GetOpSize() and the classification
	//predicates (IsJumpToSub/IsReturnInstruction/IsUnconditionalJump/IsConditionalJump). `op` must
	//be the full 16-bit opcode word.
	M68kDecoded DecodeSize(uint16_t op)
	{
		M68kDecoded d;
		uint32_t nibble = (op >> 12) & 0xF;
		uint32_t mode = (op >> 3) & 7;
		uint32_t reg = op & 7;
		uint32_t remapped = RemapMode(mode, reg);
		uint32_t size2 = (op >> 6) & 3; //0=byte,1=word,2=long (3 = "invalid"/used as a marker by some groups)

		switch(nibble) {
			case 0x0: {
				if(op == 0x003C || op == 0x007C || op == 0x0A3C || op == 0x0A7C) { d.extraWords = 1; return d; } //ORI/EORI to CCR/SR
				if((op & 0xF138) == 0x0108) { d.extraWords = 1; return d; } //MOVEP (always 1 displacement word)
				if((op & 0xFF00) == 0x0000 || (op & 0xFF00) == 0x0200 || (op & 0xFF00) == 0x0400 ||
					(op & 0xFF00) == 0x0600 || (op & 0xFF00) == 0x0A00 || (op & 0xFF00) == 0x0C00) {
					//ORI/ANDI/SUBI/ADDI/EORI/CMPI - immediate word(s) + EA extension
					if(mode == 1 && (op & 0xFF00) != 0x0C00) { d.valid = false; return d; }
					d.extraWords = (size2 == 2 ? 2 : 1) + EaExtraWords(remapped, size2 == 2);
					return d;
				}
				if((op & 0xF1C0) == 0x0100 || (op & 0xF1C0) == 0x0140 || (op & 0xF1C0) == 0x0180 || (op & 0xF1C0) == 0x01C0) {
					//BTST/BCHG/BCLR/BSET (register form) - bit number in Dn, no extra immediate
					d.extraWords = EaExtraWords(remapped, false);
					return d;
				}
				if((op & 0xFFC0) == 0x0800 || (op & 0xFFC0) == 0x0840 || (op & 0xFFC0) == 0x0880 || (op & 0xFFC0) == 0x08C0) {
					//BTST/BCHG/BCLR/BSET (immediate form) - 1 word for the bit number + EA extension
					d.extraWords = 1 + EaExtraWords(remapped, false);
					return d;
				}
				d.valid = false;
				return d;
			}

			case 0x1: case 0x2: case 0x3: {
				//MOVE/MOVEA - size is the top nibble itself (1=byte,3=word,2=long)
				uint32_t sizeField = nibble;
				uint32_t destMode = (op >> 6) & 7;
				uint32_t destReg = (op >> 9) & 7;
				uint32_t srcRemapped = remapped;
				uint32_t destRemapped = RemapMode(destMode, destReg);
				bool isLong = sizeField == 2;
				d.extraWords = EaExtraWords(srcRemapped, isLong);
				if(destMode != 1) {
					d.extraWords += EaExtraWords(destRemapped, isLong);
				}
				return d;
			}

			case 0x4: {
				if(op == 0x4AFC) { return d; } //ILLEGAL
				if(op == 0x4E70 || op == 0x4E71 || op == 0x4E76) { return d; } //RESET/NOP/TRAPV
				if(op == 0x4E72) { d.extraWords = 1; return d; } //STOP
				if(op == 0x4E73 || op == 0x4E75 || op == 0x4E77) { d.isReturn = true; d.uncondJump = (op == 0x4E75); return d; } //RTE/RTS/RTR
				if((op & 0xFFF0) == 0x4E60) { return d; } //MOVE USP
				if((op & 0xFFF8) == 0x4E50) { d.extraWords = 1; return d; } //LINK
				if((op & 0xFFF8) == 0x4E58) { return d; } //UNLK
				if((op & 0xFFF0) == 0x4E40) { d.jumpToSub = true; return d; } //TRAP
				if((op & 0xFFC0) == 0x4E80) { d.extraWords = EaExtraWords(remapped, false); d.jumpToSub = true; return d; } //JSR
				if((op & 0xFFC0) == 0x4EC0) { d.extraWords = EaExtraWords(remapped, false); d.uncondJump = true; return d; } //JMP
				if((op & 0xF1C0) == 0x41C0) { d.extraWords = EaExtraWords(remapped, true); return d; } //LEA
				if((op & 0xF1C0) == 0x4180) { d.extraWords = EaExtraWords(remapped, false); return d; } //CHK
				if((op & 0xFFF8) == 0x4840) { return d; } //SWAP (mode field fixed to Dn - checked before PEA)
				if((op & 0xFFB8) == 0x4880) { return d; } //EXT (mode field fixed to Dn - checked before MOVEM)
				if((op & 0xFFC0) == 0x4840) { d.extraWords = EaExtraWords(remapped, true); return d; } //PEA
				if((op & 0xFFC0) == 0x4800) { d.extraWords = EaExtraWords(remapped, false); return d; } //NBCD
				if((op & 0xFFC0) == 0x4AC0) { d.extraWords = EaExtraWords(remapped, false); return d; } //TAS
				if((op & 0xFF80) == 0x4880) { d.extraWords = 1 + EaExtraWords(remapped, (op & 0x40) != 0); return d; } //MOVEM to mem
				if((op & 0xFF80) == 0x4C80) { d.extraWords = 1 + EaExtraWords(remapped, (op & 0x40) != 0); return d; } //MOVEM to reg
				if((op & 0xFF00) == 0x4000 && size2 != 3) { d.extraWords = EaExtraWords(remapped, size2 == 2); return d; } //NEGX
				if((op & 0xFF00) == 0x4200 && size2 != 3) { d.extraWords = EaExtraWords(remapped, size2 == 2); return d; } //CLR
				if((op & 0xFF00) == 0x4400 && size2 != 3) { d.extraWords = EaExtraWords(remapped, size2 == 2); return d; } //NEG
				if((op & 0xFFC0) == 0x40C0) { d.extraWords = EaExtraWords(remapped, false); return d; } //MOVE from SR
				if((op & 0xFFC0) == 0x44C0) { d.extraWords = EaExtraWords(remapped, false); return d; } //MOVE to CCR
				if((op & 0xFFC0) == 0x46C0) { d.extraWords = EaExtraWords(remapped, false); return d; } //MOVE to SR
				if((op & 0xFF00) == 0x4600 && size2 != 3) { d.extraWords = EaExtraWords(remapped, size2 == 2); return d; } //NOT
				if((op & 0xFF00) == 0x4A00 && size2 != 3) { d.extraWords = EaExtraWords(remapped, size2 == 2); return d; } //TST
				d.valid = false;
				return d;
			}

			case 0x5: {
				if((op & 0x00F8) == 0x00C8) { d.extraWords = 1; d.condJump = true; return d; } //DBcc
				if((op & 0x00C0) == 0x00C0) { d.extraWords = EaExtraWords(remapped, false); d.condJump = true; return d; } //Scc
				d.extraWords = EaExtraWords(remapped, size2 == 2); //ADDQ/SUBQ
				return d;
			}

			case 0x6: {
				uint32_t cond = (op >> 8) & 0xF;
				uint32_t disp = op & 0xFF;
				d.extraWords = disp == 0 ? 1 : 0;
				if(cond == 0) { d.uncondJump = true; } //BRA
				else if(cond == 1) { d.jumpToSub = true; } //BSR
				else { d.condJump = true; } //Bcc
				return d;
			}

			case 0x7: {
				if(op & 0x0100) { d.valid = false; } //MOVEQ requires bit8=0
				return d;
			}

			case 0x8: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, false); return d; } //DIVU/DIVS
				if((op & 0x01F0) == 0x0100) { return d; } //SBCD
				d.extraWords = EaExtraWords(remapped, size2 == 2); //OR
				return d;
			}

			case 0x9: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, (op & 0x0100) != 0); return d; } //SUBA
				if((op & 0x0130) == 0x0100) { return d; } //SUBX
				d.extraWords = EaExtraWords(remapped, size2 == 2); //SUB
				return d;
			}

			case 0xA: {
				return d; //Line-A: unimplemented on the plain 68000
			}

			case 0xB: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, (op & 0x0100) != 0); return d; } //CMPA
				if((op & 0x0138) == 0x0108) { return d; } //CMPM
				d.extraWords = EaExtraWords(remapped, size2 == 2); //CMP/EOR
				return d;
			}

			case 0xC: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, false); return d; } //MULU/MULS
				if((op & 0x01F0) == 0x0100) { return d; } //ABCD
				if((op & 0x01F8) == 0x0140 || (op & 0x01F8) == 0x0148 || (op & 0x01F8) == 0x0188) { return d; } //EXG
				d.extraWords = EaExtraWords(remapped, size2 == 2); //AND
				return d;
			}

			case 0xD: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, (op & 0x0100) != 0); return d; } //ADDA
				if((op & 0x0130) == 0x0100) { return d; } //ADDX
				d.extraWords = EaExtraWords(remapped, size2 == 2); //ADD
				return d;
			}

			case 0xE: {
				if(size2 == 3) { d.extraWords = EaExtraWords(remapped, false); return d; } //shift/rotate memory form
				return d; //shift/rotate register-target forms (immediate or register count) - no extra words
			}

			case 0xF: {
				return d; //Line-F: unimplemented on the plain 68000
			}
		}

		d.valid = false;
		return d;
	}
}

uint8_t MdDisUtils::GetOpSize(uint8_t opCodeHi, uint32_t cpuAddress, MemoryType memType, MemoryDumper* memoryDumper)
{
	uint16_t op = (uint16_t)((opCodeHi << 8) | memoryDumper->GetMemoryValue(memType, cpuAddress + 1));
	M68kDecoded d = DecodeSize(op);
	uint32_t size = 2 + d.extraWords * 2;
	//DisassemblyInfo's shared byte-code buffer is 8 bytes - see MdDisUtils.h's header comment.
	return (uint8_t)std::min<uint32_t>(size, 8);
}

bool MdDisUtils::IsJumpToSub(uint32_t opCode)
{
	return DecodeSize((uint16_t)opCode).jumpToSub;
}

bool MdDisUtils::IsReturnInstruction(uint32_t opCode)
{
	return DecodeSize((uint16_t)opCode).isReturn;
}

bool MdDisUtils::IsUnconditionalJump(uint32_t opCode)
{
	return DecodeSize((uint16_t)opCode).uncondJump;
}

bool MdDisUtils::IsConditionalJump(uint32_t opCode)
{
	return DecodeSize((uint16_t)opCode).condJump;
}

CdlFlags::CdlFlags MdDisUtils::GetOpFlags(uint32_t opCode, uint32_t pc, uint32_t prevPc, uint8_t prevOpSize)
{
	M68kDecoded d = DecodeSize((uint16_t)opCode);
	if(d.jumpToSub) {
		return (pc != prevPc + prevOpSize) ? CdlFlags::SubEntryPoint : CdlFlags::None;
	}
	if(d.uncondJump || d.condJump) {
		return (pc != prevPc + prevOpSize) ? CdlFlags::JumpTarget : CdlFlags::None;
	}
	return CdlFlags::None;
}

//----------------------------------------------------------------------------------
// Text formatting
//----------------------------------------------------------------------------------

namespace {
	//Cursor over the already-fetched byte-code buffer (big-endian words, matches MdMemoryManager's
	//byte layout - see DisassemblyInfo::Initialize()).
	struct Cursor {
		uint8_t* bytes;
		int pos; //word index (0 = the opcode word itself)

		uint16_t Word(int index) const
		{
			return (uint16_t)((bytes[index * 2] << 8) | bytes[index * 2 + 1]);
		}

		uint16_t Next()
		{
			return Word(pos++);
		}

		uint32_t NextLong()
		{
			uint32_t hi = Next();
			uint32_t lo = Next();
			return (hi << 16) | lo;
		}
	};

	void WriteHex24(FastString& str, uint32_t addr)
	{
		str.WriteAll('$', HexUtilities::ToHex24(addr & 0xFFFFFF));
	}

	string DataRegName(uint32_t reg) { return "D" + std::to_string(reg); }
	string AddrRegName(uint32_t reg) { return reg == 7 ? "SP" : ("A" + std::to_string(reg)); }

	//Formats one already-remapped effective address, consuming extension words from the cursor as
	//needed. `isLong` only matters for immediate operands (mode 11).
	void WriteEa(FastString& str, Cursor& cursor, uint32_t mode, uint32_t reg, bool isLong)
	{
		switch(mode) {
			case MdCpu::DataRegisterDirect: str.WriteAll(DataRegName(reg)); break;
			case MdCpu::AddressRegisterDirect: str.WriteAll(AddrRegName(reg)); break;
			case MdCpu::AddressRegisterIndirect: str.WriteAll('(', AddrRegName(reg), ')'); break;
			case MdCpu::AddressRegisterIndirectWithPostIncrement: str.WriteAll('(', AddrRegName(reg), ")+"); break;
			case MdCpu::AddressRegisterIndirectWithPreDecrement: str.WriteAll("-(", AddrRegName(reg), ')'); break;

			case MdCpu::AddressRegisterIndirectWithDisplacement: {
				int16_t disp = (int16_t)cursor.Next();
				str.WriteAll('$', HexUtilities::ToHex(disp), '(', AddrRegName(reg), ')');
				break;
			}

			case MdCpu::AddressRegisterIndirectWithIndex: {
				uint16_t ext = cursor.Next();
				bool isAddrReg = (ext & 0x8000) != 0;
				uint32_t xreg = (ext >> 12) & 7;
				bool xLong = (ext & 0x0800) != 0;
				int8_t disp = (int8_t)ext;
				str.WriteAll('$', HexUtilities::ToHex(disp), '(', AddrRegName(reg), ',', (isAddrReg ? AddrRegName(xreg) : DataRegName(xreg)), (xLong ? ".l" : ".w"), ')');
				break;
			}

			case MdCpu::AbsoluteShortIndirect: {
				uint16_t addr = cursor.Next();
				str.WriteAll('$', HexUtilities::ToHex(addr), ".w");
				break;
			}

			case MdCpu::AbsoluteLongIndirect: {
				uint32_t addr = cursor.NextLong();
				WriteHex24(str, addr);
				break;
			}

			case MdCpu::ProgramCounterIndirectWithDisplacement: {
				int16_t disp = (int16_t)cursor.Next();
				str.WriteAll('$', HexUtilities::ToHex(disp), "(PC)");
				break;
			}

			case MdCpu::ProgramCounterIndirectWithIndex: {
				uint16_t ext = cursor.Next();
				bool isAddrReg = (ext & 0x8000) != 0;
				uint32_t xreg = (ext >> 12) & 7;
				bool xLong = (ext & 0x0800) != 0;
				int8_t disp = (int8_t)ext;
				str.WriteAll('$', HexUtilities::ToHex(disp), "(PC,", (isAddrReg ? AddrRegName(xreg) : DataRegName(xreg)), (xLong ? ".l" : ".w"), ')');
				break;
			}

			case MdCpu::Immediate: {
				if(isLong) {
					uint32_t imm = cursor.NextLong();
					str.WriteAll("#$", HexUtilities::ToHex(imm));
				} else {
					uint16_t imm = cursor.Next();
					str.WriteAll("#$", HexUtilities::ToHex(imm));
				}
				break;
			}

			default:
				str.Write("???");
				break;
		}
	}

	const char* SizeSuffix(uint32_t size2)
	{
		return size2 == 0 ? ".b" : (size2 == 1 ? ".w" : ".l");
	}
}

void MdDisUtils::GetDisassembly(DisassemblyInfo& info, string& out, uint32_t memoryAddr, LabelManager* labelManager, EmuSettings* settings)
{
	FastString str(settings->GetDebugConfig().UseLowerCaseDisassembly);
	uint8_t* bytes = info.GetByteCode();
	Cursor cursor { bytes, 1 };

	uint16_t op = (uint16_t)((bytes[0] << 8) | bytes[1]);
	uint32_t nibble = (op >> 12) & 0xF;
	uint32_t mode = RemapMode((op >> 3) & 7, op & 7);
	uint32_t reg = op & 7;
	uint32_t size2 = (op >> 6) & 3;

	auto branchTarget = [&](uint8_t disp8) -> uint32_t {
		if(disp8 != 0) {
			return (uint32_t)(memoryAddr + (int8_t)disp8 + 2);
		}
		int16_t disp16 = (int16_t)cursor.Next();
		return (uint32_t)(memoryAddr + disp16 + 2);
	};

	auto writeLabelOrHex = [&](uint32_t addr) {
		AddressInfo addrInfo { (int32_t)(addr & 0xFFFFFF), MemoryType::MdMemory };
		string label = labelManager ? labelManager->GetLabel(addrInfo) : "";
		if(label.empty()) {
			WriteHex24(str, addr);
		} else {
			str.Write(label, true);
		}
	};

	switch(nibble) {
		case 0x0: {
			if(op == 0x003C) { str.Write("ORI #$"); str.WriteAll(HexUtilities::ToHex((uint8_t)cursor.Next())); str.Write(",CCR"); break; }
			if(op == 0x007C) { str.Write("ORI #$"); str.WriteAll(HexUtilities::ToHex(cursor.Next())); str.Write(",SR"); break; }
			if(op == 0x0A3C) { str.Write("EORI #$"); str.WriteAll(HexUtilities::ToHex((uint8_t)cursor.Next())); str.Write(",CCR"); break; }
			if(op == 0x0A7C) { str.Write("EORI #$"); str.WriteAll(HexUtilities::ToHex(cursor.Next())); str.Write(",SR"); break; }
			if((op & 0xF138) == 0x0108) {
				bool toMem = (op & 0x0080) != 0;
				bool isLong = (op & 0x0040) != 0;
				uint32_t dreg = (op >> 9) & 7;
				uint32_t areg = op & 7;
				int16_t disp = (int16_t)cursor.Next();
				str.WriteAll("MOVEP", isLong ? ".l" : ".w", ' ');
				if(toMem) {
					str.WriteAll(DataRegName(dreg), ",$", HexUtilities::ToHex(disp), '(', AddrRegName(areg), ')');
				} else {
					str.WriteAll('$', HexUtilities::ToHex(disp), '(', AddrRegName(areg), "),", DataRegName(dreg));
				}
				break;
			}
			if((op & 0xFF00) == 0x0000 || (op & 0xFF00) == 0x0200 || (op & 0xFF00) == 0x0400 || (op & 0xFF00) == 0x0600 || (op & 0xFF00) == 0x0A00 || (op & 0xFF00) == 0x0C00) {
				const char* mnem = (op & 0xFF00) == 0x0000 ? "ORI" : (op & 0xFF00) == 0x0200 ? "ANDI" : (op & 0xFF00) == 0x0400 ? "SUBI" : (op & 0xFF00) == 0x0600 ? "ADDI" : (op & 0xFF00) == 0x0A00 ? "EORI" : "CMPI";
				bool isLong = size2 == 2;
				uint32_t imm = isLong ? cursor.NextLong() : cursor.Next();
				str.WriteAll(mnem, SizeSuffix(size2), " #$", HexUtilities::ToHex(imm), ',');
				WriteEa(str, cursor, mode, reg, isLong);
				break;
			}
			if((op & 0xF1C0) == 0x0100 || (op & 0xFFC0) == 0x0800) { str.Write("BTST "); if((op&0xFFC0)==0x0800) { str.WriteAll("#$", HexUtilities::ToHex((uint8_t)cursor.Next()), ','); } else { str.WriteAll(DataRegName((op>>9)&7), ','); } WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xF1C0) == 0x0140 || (op & 0xFFC0) == 0x0840) { str.Write("BCHG "); if((op&0xFFC0)==0x0840) { str.WriteAll("#$", HexUtilities::ToHex((uint8_t)cursor.Next()), ','); } else { str.WriteAll(DataRegName((op>>9)&7), ','); } WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xF1C0) == 0x0180 || (op & 0xFFC0) == 0x0880) { str.Write("BCLR "); if((op&0xFFC0)==0x0880) { str.WriteAll("#$", HexUtilities::ToHex((uint8_t)cursor.Next()), ','); } else { str.WriteAll(DataRegName((op>>9)&7), ','); } WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xF1C0) == 0x01C0 || (op & 0xFFC0) == 0x08C0) { str.Write("BSET "); if((op&0xFFC0)==0x08C0) { str.WriteAll("#$", HexUtilities::ToHex((uint8_t)cursor.Next()), ','); } else { str.WriteAll(DataRegName((op>>9)&7), ','); } WriteEa(str, cursor, mode, reg, false); break; }
			str.Write(".dw $"); str.WriteAll(HexUtilities::ToHex(op));
			break;
		}

		case 0x1: case 0x2: case 0x3: {
			uint32_t destMode = RemapMode((op >> 6) & 7, (op >> 9) & 7);
			uint32_t destReg = (op >> 9) & 7;
			bool isLong = nibble == 2;
			if((op >> 6 & 7) == 1) {
				//MOVEA
				str.WriteAll("MOVEA", nibble == 3 ? ".w" : ".l", ' ');
				WriteEa(str, cursor, mode, reg, isLong);
				str.WriteAll(',', AddrRegName(destReg));
			} else {
				str.WriteAll("MOVE", SizeSuffix(nibble == 1 ? 0 : (nibble == 3 ? 1 : 2)), ' ');
				WriteEa(str, cursor, mode, reg, isLong);
				str.Write(',');
				WriteEa(str, cursor, destMode, destReg, isLong);
			}
			break;
		}

		case 0x4: {
			if(op == 0x4AFC) { str.Write("ILLEGAL"); break; }
			if(op == 0x4E70) { str.Write("RESET"); break; }
			if(op == 0x4E71) { str.Write("NOP"); break; }
			if(op == 0x4E72) { str.WriteAll("STOP #$", HexUtilities::ToHex(cursor.Next())); break; }
			if(op == 0x4E73) { str.Write("RTE"); break; }
			if(op == 0x4E75) { str.Write("RTS"); break; }
			if(op == 0x4E76) { str.Write("TRAPV"); break; }
			if(op == 0x4E77) { str.Write("RTR"); break; }
			if((op & 0xFFF0) == 0x4E60) {
				uint32_t areg = op & 7;
				if(op & 8) { str.WriteAll("MOVE USP,", AddrRegName(areg)); } else { str.WriteAll("MOVE ", AddrRegName(areg), ",USP"); }
				break;
			}
			if((op & 0xFFF8) == 0x4E50) { str.WriteAll("LINK ", AddrRegName(op & 7), ",#$", HexUtilities::ToHex((int16_t)cursor.Next())); break; }
			if((op & 0xFFF8) == 0x4E58) { str.WriteAll("UNLK ", AddrRegName(op & 7)); break; }
			if((op & 0xFFF0) == 0x4E40) { str.WriteAll("TRAP #", std::to_string(op & 0xF)); break; }
			if((op & 0xFFC0) == 0x4E80) { str.Write("JSR "); WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xFFC0) == 0x4EC0) { str.Write("JMP "); WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xF1C0) == 0x41C0) { str.WriteAll("LEA "); WriteEa(str, cursor, mode, reg, true); str.WriteAll(',', AddrRegName((op >> 9) & 7)); break; }
			if((op & 0xF1C0) == 0x4180) { str.Write("CHK "); WriteEa(str, cursor, mode, reg, false); str.WriteAll(',', DataRegName((op >> 9) & 7)); break; }
			if((op & 0xFFF8) == 0x4840) { str.WriteAll("SWAP ", DataRegName(op & 7)); break; }
			if((op & 0xFFB8) == 0x4880) { str.WriteAll("EXT", (op & 0x40) ? ".l " : ".w ", DataRegName(op & 7)); break; }
			if((op & 0xFFC0) == 0x4840) { str.Write("PEA "); WriteEa(str, cursor, mode, reg, true); break; }
			if((op & 0xFFC0) == 0x4800) { str.Write("NBCD "); WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xFFC0) == 0x4AC0) { str.Write("TAS "); WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xFF80) == 0x4880 || (op & 0xFF80) == 0x4C80) {
				bool toMem = (op & 0x0400) == 0;
				bool isLong = (op & 0x40) != 0;
				uint16_t list = cursor.Next();
				str.WriteAll("MOVEM", isLong ? ".l " : ".w ");
				if(toMem) {
					bool first = true;
					for(uint32_t i = 0; i < 8; i++) { if(list & (1 << i)) { if(!first) str.Write('/'); str.WriteAll(DataRegName(i)); first = false; } }
					for(uint32_t i = 0; i < 8; i++) { if(list & (1 << (8 + i))) { if(!first) str.Write('/'); str.WriteAll(AddrRegName(i)); first = false; } }
					str.Write(',');
					WriteEa(str, cursor, mode, reg, false);
				} else {
					WriteEa(str, cursor, mode, reg, false);
					str.Write(',');
					bool first = true;
					for(uint32_t i = 0; i < 8; i++) { if(list & (1 << i)) { if(!first) str.Write('/'); str.WriteAll(DataRegName(i)); first = false; } }
					for(uint32_t i = 0; i < 8; i++) { if(list & (1 << (8 + i))) { if(!first) str.Write('/'); str.WriteAll(AddrRegName(i)); first = false; } }
				}
				break;
			}
			if((op & 0xFF00) == 0x4000 && size2 != 3) { str.WriteAll("NEGX", SizeSuffix(size2), ' '); WriteEa(str, cursor, mode, reg, size2 == 2); break; }
			if((op & 0xFF00) == 0x4200 && size2 != 3) { str.WriteAll("CLR", SizeSuffix(size2), ' '); WriteEa(str, cursor, mode, reg, size2 == 2); break; }
			if((op & 0xFF00) == 0x4400 && size2 != 3) { str.WriteAll("NEG", SizeSuffix(size2), ' '); WriteEa(str, cursor, mode, reg, size2 == 2); break; }
			if((op & 0xFFC0) == 0x40C0) { str.Write("MOVE SR,"); WriteEa(str, cursor, mode, reg, false); break; }
			if((op & 0xFFC0) == 0x44C0) { str.Write("MOVE "); WriteEa(str, cursor, mode, reg, false); str.Write(",CCR"); break; }
			if((op & 0xFFC0) == 0x46C0) { str.Write("MOVE "); WriteEa(str, cursor, mode, reg, false); str.Write(",SR"); break; }
			if((op & 0xFF00) == 0x4600 && size2 != 3) { str.WriteAll("NOT", SizeSuffix(size2), ' '); WriteEa(str, cursor, mode, reg, size2 == 2); break; }
			if((op & 0xFF00) == 0x4A00 && size2 != 3) { str.WriteAll("TST", SizeSuffix(size2), ' '); WriteEa(str, cursor, mode, reg, size2 == 2); break; }
			str.Write(".dw $"); str.WriteAll(HexUtilities::ToHex(op));
			break;
		}

		case 0x5: {
			uint32_t test = (op >> 8) & 0xF;
			if((op & 0x00F8) == 0x00C8) {
				int16_t disp = (int16_t)cursor.Next();
				str.WriteAll("DB", _conditions[test], ' ', DataRegName(op & 7), ",$");
				WriteHex24(str, memoryAddr + 2 + disp);
				break;
			}
			if((op & 0x00C0) == 0x00C0) { str.WriteAll('S', _conditions[test], ' '); WriteEa(str, cursor, mode, reg, false); break; }
			{
				uint32_t data = (op >> 9) & 7;
				if(data == 0) data = 8;
				bool isSub = (op & 0x0100) != 0;
				str.WriteAll(isSub ? "SUBQ" : "ADDQ", SizeSuffix(size2), " #", std::to_string(data), ',');
				if(mode == MdCpu::AddressRegisterDirect) { str.WriteAll(AddrRegName(reg)); } else { WriteEa(str, cursor, mode, reg, size2 == 2); }
			}
			break;
		}

		case 0x6: {
			uint32_t cond = (op >> 8) & 0xF;
			uint32_t disp8 = op & 0xFF;
			uint32_t target = branchTarget((uint8_t)disp8);
			if(cond == 0) { str.Write("BRA "); }
			else if(cond == 1) { str.Write("BSR "); }
			else { str.WriteAll('B', _conditions[cond], ' '); }
			writeLabelOrHex(target);
			break;
		}

		case 0x7: {
			uint32_t dreg = (op >> 9) & 7;
			int8_t imm = (int8_t)(op & 0xFF);
			str.WriteAll("MOVEQ #$", HexUtilities::ToHex((uint8_t)imm), ',', DataRegName(dreg));
			break;
		}

		case 0x8: {
			uint32_t dreg = (op >> 9) & 7;
			if(size2 == 3) { str.WriteAll((op & 0x0100) ? "DIVS " : "DIVU "); WriteEa(str, cursor, mode, reg, false); str.WriteAll(',', DataRegName(dreg)); break; }
			if((op & 0x01F0) == 0x0100) {
				bool memForm = (op & 8) != 0;
				str.Write("SBCD ");
				if(memForm) { str.WriteAll("-(", AddrRegName(op & 7), "),-(", AddrRegName(dreg), ')'); } else { str.WriteAll(DataRegName(op & 7), ',', DataRegName(dreg)); }
				break;
			}
			bool toEa = (op & 0x0100) != 0;
			str.WriteAll("OR", SizeSuffix(size2), ' ');
			if(toEa) { str.WriteAll(DataRegName(dreg), ','); WriteEa(str, cursor, mode, reg, size2 == 2); } else { WriteEa(str, cursor, mode, reg, size2 == 2); str.WriteAll(',', DataRegName(dreg)); }
			break;
		}

		case 0x9: case 0xD: {
			bool isAdd = nibble == 0xD;
			uint32_t dreg = (op >> 9) & 7;
			if(size2 == 3) {
				bool isLong = (op & 0x0100) != 0;
				str.WriteAll(isAdd ? "ADDA" : "SUBA", isLong ? ".l " : ".w "); WriteEa(str, cursor, mode, reg, isLong); str.WriteAll(',', AddrRegName(dreg));
				break;
			}
			if((op & 0x0130) == 0x0100) {
				bool memForm = (op & 8) != 0;
				str.WriteAll(isAdd ? "ADDX" : "SUBX", SizeSuffix(size2), ' ');
				if(memForm) { str.WriteAll("-(", AddrRegName(op & 7), "),-(", AddrRegName(dreg), ')'); } else { str.WriteAll(DataRegName(op & 7), ',', DataRegName(dreg)); }
				break;
			}
			bool toEa = (op & 0x0100) != 0;
			str.WriteAll(isAdd ? "ADD" : "SUB", SizeSuffix(size2), ' ');
			if(toEa) { str.WriteAll(DataRegName(dreg), ','); WriteEa(str, cursor, mode, reg, size2 == 2); } else { WriteEa(str, cursor, mode, reg, size2 == 2); str.WriteAll(',', DataRegName(dreg)); }
			break;
		}

		case 0xA: { str.WriteAll("DCW $", HexUtilities::ToHex(op)); break; }

		case 0xB: {
			uint32_t dreg = (op >> 9) & 7;
			if(size2 == 3) {
				bool isLong = (op & 0x0100) != 0;
				str.WriteAll("CMPA", isLong ? ".l " : ".w "); WriteEa(str, cursor, mode, reg, isLong); str.WriteAll(',', AddrRegName(dreg));
				break;
			}
			if((op & 0x0138) == 0x0108) { str.WriteAll("CMPM", SizeSuffix(size2), " (", AddrRegName(op & 7), ")+,(", AddrRegName(dreg), ")+"); break; }
			bool isEor = (op & 0x0100) != 0;
			str.WriteAll(isEor ? "EOR" : "CMP", SizeSuffix(size2), ' ');
			if(isEor) { str.WriteAll(DataRegName(dreg), ','); WriteEa(str, cursor, mode, reg, size2 == 2); } else { WriteEa(str, cursor, mode, reg, size2 == 2); str.WriteAll(',', DataRegName(dreg)); }
			break;
		}

		case 0xC: {
			uint32_t dreg = (op >> 9) & 7;
			if(size2 == 3) { str.WriteAll((op & 0x0100) ? "MULS " : "MULU "); WriteEa(str, cursor, mode, reg, false); str.WriteAll(',', DataRegName(dreg)); break; }
			if((op & 0x01F0) == 0x0100) {
				bool memForm = (op & 8) != 0;
				str.Write("ABCD ");
				if(memForm) { str.WriteAll("-(", AddrRegName(op & 7), "),-(", AddrRegName(dreg), ')'); } else { str.WriteAll(DataRegName(op & 7), ',', DataRegName(dreg)); }
				break;
			}
			if((op & 0x01F8) == 0x0140) { str.WriteAll("EXG ", DataRegName(dreg), ',', DataRegName(op & 7)); break; }
			if((op & 0x01F8) == 0x0148) { str.WriteAll("EXG ", AddrRegName(dreg), ',', AddrRegName(op & 7)); break; }
			if((op & 0x01F8) == 0x0188) { str.WriteAll("EXG ", DataRegName(dreg), ',', AddrRegName(op & 7)); break; }
			bool toEa = (op & 0x0100) != 0;
			str.WriteAll("AND", SizeSuffix(size2), ' ');
			if(toEa) { str.WriteAll(DataRegName(dreg), ','); WriteEa(str, cursor, mode, reg, size2 == 2); } else { WriteEa(str, cursor, mode, reg, size2 == 2); str.WriteAll(',', DataRegName(dreg)); }
			break;
		}

		case 0xE: {
			if(size2 == 3) {
				constexpr const char* memMnemonics[8] = { "ASR", "ASL", "LSR", "LSL", "ROXR", "ROXL", "ROR", "ROL" };
				str.WriteAll(memMnemonics[(op >> 8) & 7], ' ');
				WriteEa(str, cursor, mode, reg, false);
				break;
			}
			bool left = (op & 0x0100) != 0;
			bool useReg = (op & 0x0020) != 0;
			uint32_t type = (op >> 3) & 3; //0=AS,1=LS,2=ROX,3=RO
			constexpr const char* names[4] = { "AS", "LS", "ROX", "RO" };
			uint32_t dreg = op & 7;
			uint32_t countOrReg = (op >> 9) & 7;
			str.WriteAll(names[type], left ? "L" : "R", SizeSuffix(size2), ' ');
			if(useReg) { str.WriteAll(DataRegName(countOrReg), ','); } else { if(countOrReg == 0) countOrReg = 8; str.WriteAll('#', std::to_string(countOrReg), ','); }
			str.WriteAll(DataRegName(dreg));
			break;
		}

		case 0xF: { str.WriteAll("DCW $", HexUtilities::ToHex(op)); break; }
	}

	out += str.ToString();
}

EffectiveAddressInfo MdDisUtils::GetEffectiveAddress(DisassemblyInfo& info, MdConsole* console, MdCpuState& state)
{
	//Not implemented in this phase - see MdDisUtils.h's header comment. Reliably recovering the
	//runtime effective address of an arbitrary M68k instruction (register-indirect/indexed modes
	//depend on live register values) needs a side-effect-free re-execution similar to
	//SmsDisUtils::GetEffectiveAddress's DummySmsCpu use, but distinguishing "this was the real
	//operand access" from "this was just prefetch" isn't possible from MdCpu's Read()/Write()
	//virtual hooks alone (no access-purpose tag is passed through them - see DummyMdCpu.h).
	return {};
}

#pragma once

// Zilog Z80 interpreter used as the Mega Drive's sound sub-CPU.
//
// Ported from Mesen's own Sega Master System Z80 core (Core/SMS/SmsCpu.h/.cpp) into a
// new, independent class - the opcode dispatch/algorithm bodies are a straight port (the
// Z80 ISA itself doesn't change between systems), but the bus, cycle-driving, and
// power-on/reset behavior are rewritten for the Mega Drive's memory map and its 68000/Z80
// bus arbitration handshake (see MdMemoryManager.h/.cpp for the $A00000-$A1FFFF glue).
//
// Unlike SmsCpu (which is driven every system tick and always runs), the Mega Drive Z80
// can be halted at reset and have its bus stolen by the 68000 at any time - see
// IsRunnable()/Run() below. Full debugger integration (instruction/interrupt hooks,
// disassembler dummy-CPU mode) is intentionally left for a later phase, so this class has
// no Emulator/console dependency and no DUMMYCPU build.

#include "pch.h"
#include "Shared/BaseState.h"
#include "Utilities/ISerializable.h"

class MdMemoryManager;
class Serializer;
class MdZ80ParityTable;

struct MdZ80State : public BaseState
{
	uint64_t CycleCount = 0;
	uint16_t PC = 0;
	uint16_t SP = 0;

	uint8_t A = 0;
	uint8_t Flags = 0;

	uint8_t B = 0;
	uint8_t C = 0;
	uint8_t D = 0;
	uint8_t E = 0;

	uint8_t H = 0;
	uint8_t L = 0;

	uint8_t IXL = 0;
	uint8_t IXH = 0;

	uint8_t IYL = 0;
	uint8_t IYH = 0;

	uint8_t I = 0;
	uint8_t R = 0;

	uint8_t AltA = 0;
	uint8_t AltFlags = 0;
	uint8_t AltB = 0;
	uint8_t AltC = 0;
	uint8_t AltD = 0;
	uint8_t AltE = 0;
	uint8_t AltH = 0;
	uint8_t AltL = 0;

	bool Halted = false;

	bool IFF1 = false;
	bool IFF2 = false;

	uint8_t IM = 0;

	//Internal flag needed to properly emulate the behavior of the undocumented F3/F5 flags
	uint8_t FlagsChanged = 0;
	uint16_t WZ = 0;
};

namespace MdZ80Flags
{
	enum MdZ80Flags
	{
		Carry = 0x01,
		AddSub = 0x02,
		Parity = 0x04,
		F3 = 0x08,
		HalfCarry = 0x10,
		F5 = 0x20,
		Zero = 0x40,
		Sign = 0x80,
	};
}

class MdZ80ParityTable
{
private:
	uint8_t _parityTable[0x100];

public:
	MdZ80ParityTable()
	{
		for(int i = 0; i < 256; i++) {
			int count = 0;
			for(int j = 0; j < 8; j++) {
				count += (i & (1 << j)) ? 1 : 0;
			}
			_parityTable[i] = count & 0x01 ? 0 : 1;
		}
	}

	__forceinline bool CheckParity(uint8_t val)
	{
		return _parityTable[val];
	}
};

class MdZ80 final : public ISerializable
{
private:
	static MdZ80ParityTable _parity;

	class Register16
	{
		uint8_t* _high;
		uint8_t* _low;

	public:
		Register16(uint8_t* high, uint8_t* low) : _high(high), _low(low) {}

		void Write(uint16_t value)
		{
			*_high = (uint8_t)(value >> 8);
			*_low = (uint8_t)value;
		}

		uint16_t Read() { return (*_high << 8) | *_low; }
		void Inc() { Write(Read() + 1); }
		void Dec() { Write(Read() - 1); }
		operator uint16_t() { return Read(); }
	};

	MdMemoryManager* _memoryManager = nullptr;

	int32_t _cbAddress = -1;
	MdZ80State _state = {};

	Register16 _regAF = Register16(&_state.A, &_state.Flags);
	Register16 _regBC = Register16(&_state.B, &_state.C);
	Register16 _regDE = Register16(&_state.D, &_state.E);
	Register16 _regHL = Register16(&_state.H, &_state.L);
	Register16 _regIX = Register16(&_state.IXH, &_state.IXL);
	Register16 _regIY = Register16(&_state.IYH, &_state.IYL);

	//Mega Drive-specific bus/arbitration state - see MdZ80.cpp's "Mega Drive bus glue" section
	uint8_t _ram[0x2000] = {};
	uint16_t _bankReg = 0;

	bool _resetLine = false;  //false = held in reset (68k has not released $A11200 bit8 yet)
	bool _busReqLine = false; //true = 68k has requested (and, in this simplified model, immediately holds) the bus

	bool _intLine = false;    //level-sensitive /INT input - not yet driven by the VDP (see header comment)

	template<uint8_t prefix>
	void ExecOpCode(uint8_t opCode);

	__forceinline void ExecCycles(uint8_t cycles);
	__forceinline uint8_t ReadOpCode();
	__forceinline uint8_t ReadNextOpCode();
	__forceinline uint8_t ReadCode();
	__forceinline uint16_t ReadCodeWord();

	__forceinline uint8_t Read(uint16_t addr);

	__forceinline void Write(uint16_t addr, uint8_t value);

	__forceinline uint8_t ReadPort(uint8_t port);
	__forceinline void WritePort(uint8_t port, uint8_t value);

	template<uint8_t mask>
	void SetStandardFlags(uint8_t value);

	bool CheckFlag(uint8_t flag);
	void SetFlag(uint8_t flag);
	void ClearFlag(uint8_t flag);
	void SetFlagState(uint8_t flag, bool state);

	void PushByte(uint8_t value);
	void PushWord(uint16_t value);
	uint16_t PopWord();

	void LD(uint8_t& dst, uint8_t value);
	void LD_IR(uint8_t& dst, uint8_t value);
	void LD(uint16_t& dst, uint16_t value);
	void LD(Register16& dst, uint16_t value);
	void LD_Indirect(uint16_t dst, uint8_t value);
	void LDA_Address(uint16_t addr);
	void LD_Indirect_A(uint16_t dst);
	void LD_IndirectImm(uint16_t dst);
	void LD_Indirect16(uint16_t dst, uint16_t value);
	void LDReg_Indirect16(uint16_t& dst, uint16_t addr);
	void LDReg_Indirect16(Register16& dst, uint16_t addr);

	void INC(uint8_t& dst);
	void INC(Register16& dst);
	void INC_SP();
	void INC_Indirect(uint16_t addr);
	void DEC(uint8_t& dst);
	void DEC(Register16& dst);
	void DEC_Indirect(uint16_t addr);
	void DEC_SP();

	void ADD(uint8_t value);
	void ADD(Register16& reg, uint16_t value);
	void ADC(uint8_t value);
	void ADC16(uint16_t value);
	void SUB(uint8_t value);

	void SBC(uint8_t value);
	void SBC16(uint16_t value);

	void AND(uint8_t value);
	void OR(uint8_t value);
	void XOR(uint8_t value);

	void UpdateLogicalOpFlags(uint8_t value);

	void CP(uint8_t value);

	void NOP();
	void HALT();

	void CPL();

	void RL(uint8_t& dst);
	void RL_Indirect(uint16_t addr);
	void RLC(uint8_t& dst);
	void RLC_Indirect(uint16_t addr);
	void RR(uint8_t& dst);
	void RR_Indirect(uint16_t addr);
	void RRC(uint8_t& dst);
	void RRC_Indirect(uint16_t addr);
	void RRA();
	void RRCA();
	void RLCA();
	void RLA();
	void SRL(uint8_t& dst);
	void SRL_Indirect(uint16_t addr);
	void SRA(uint8_t& dst);
	void SRA_Indirect(uint16_t addr);
	void SLA(uint8_t& dst);
	void SLA_Indirect(uint16_t addr);
	void SLL(uint8_t& dst);
	void SLL_Indirect(uint16_t dst);

	template<uint8_t bit>
	void BIT(uint8_t src);

	template<uint8_t bit>
	void BIT_Indirect(Register16& src);

	template<uint8_t bit>
	void RES(uint8_t& dst);

	template<uint8_t bit>
	void RES_Indirect(uint16_t addr);

	template<uint8_t bit>
	void SET(uint8_t& dst);

	template<uint8_t bit>
	void SET_Indirect(uint16_t addr);

	void DAA();

	void JP(uint16_t dstAddr);
	void JP(bool condition, uint16_t dstAddr);
	void JR(int8_t offset);
	void JR(bool condition, int8_t offset);

	void CALL(uint16_t dstAddr);
	void CALL(bool condition, uint16_t dstAddr);
	void RET();
	void RET(bool condition);
	void RETI();
	void RST(uint8_t value);

	void POP(Register16& reg);
	void PUSH(Register16& reg);
	void POP_AF();

	void SCF();
	void CCF();

	void IM(uint8_t mode);
	void EI();
	void DI();

	template<uint8_t prefix>
	void PREFIX_CB();

	uint8_t GetCbValue(uint8_t dst);
	void SetCbValue(uint8_t& dst, uint8_t val);

	void PREFIX_ED();

	void EXX();
	void ExchangeAf();
	void ExchangeSp(Register16& reg);
	void ExchangeDeHl();
	void DJNZ();
	void OUT(uint8_t src, uint8_t port);
	void OUT_Imm(uint8_t port);
	void IN(uint8_t& dst, uint8_t port);
	uint8_t IN(uint8_t port);
	void IN_Imm(uint8_t port);

	void NEG();

	void RRD();
	void RLD();

	template<bool forInc = false>
	void LDD();
	void LDDR();
	void LDI();
	void LDIR();

	template<bool forInc = false>
	void CPD();
	void CPDR();
	void CPI();
	void CPIR();

	template<bool forInc = false>
	void OUTD();
	void OTDR();
	void OUTI();
	void OTIR();

	template<bool forInc = false>
	void IND();
	void INDR();
	void INI();
	void INIR();

	void UpdateInOutRepeatFlags();

	void IncrementR();

	void ResetCpu();

	//Mega Drive Z80 address space decode ($0000-$FFFF) - see MdZ80.cpp
	uint8_t BusReadInternal(uint16_t addr);
	void BusWriteInternal(uint16_t addr, uint8_t value);

public:
	void Init(MdMemoryManager* memoryManager);
	void PowerOn();

	MdZ80State& GetState() { return _state; }

	uint64_t GetCycleCount() { return _state.CycleCount; }

	void SetIntLine(bool level) { _intLine = level; }

	//Runs instructions until the Z80's internal cycle count has caught up with
	//masterCpuCycles68k (expressed in 68k cycle units, i.e. MdMemoryManager::GetCpuCycleCount())
	//converted to the Z80's own clock (masterClock/15 vs. the 68k's masterClock/7) - called from
	//MdMemoryManager's Idle/Wait hooks, mirroring how the VDP is advanced from the same hooks.
	void Run(uint64_t masterCpuCycles68k);

	bool IsRunnable() const { return _resetLine && !_busReqLine; }

	//$A11100/$A11200 68k-side control registers (see MdMemoryManager::ReadByte/WriteByte)
	void SetBusRequest(bool requested) { _busReqLine = requested; }
	bool IsBusGranted() const { return _busReqLine; }
	void SetResetLine(bool running);

	//68k access to the Z80's own address space via $A00000-$A0FFFF (mirrors $0000-$7FFF only,
	//matching real hardware/ares - see MdMemoryManager)
	uint8_t BusRead(uint16_t addr) { return BusReadInternal(addr); }
	void BusWrite(uint16_t addr, uint8_t value) { BusWriteInternal(addr, value); }

	void Exec();

	//Debugger hooks (Phase 8) - read-only accessor for MemoryDumper buffer registration
	//(MdZ80Ram) and disassembly/register-viewer support. Purely additive.
	uint8_t* GetRamBuffer() { return _ram; }
	uint32_t GetRamBufferSize() { return sizeof(_ram); }

	void Serialize(Serializer& s) override;
};

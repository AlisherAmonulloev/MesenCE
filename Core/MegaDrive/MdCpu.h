#pragma once

// Motorola MC68000 interpreter.
//
// Ported from the ares emulator's mature, well-tested M68000 core
// (ares/ares/component/processor/m68000) into Mesen's coding style, translating
// nall's fixed-width auto-truncating integer types (n1/n3/n8/n16/n24/n32/...) to
// plain standard C++ with explicit masking.
//
// The class is intentionally self-contained (no other Mesen dependencies) so it can
// be validated in isolation against the SingleStepTests m68000 suite before it is
// wired into MdConsole / MdMemoryManager in a later phase. All bus and timing access
// goes through virtual methods that the memory manager (and the test harness) override.

#include <cstdint>
#include <functional>
#include <utility>

class MdCpu
{
public:
	enum : uint32_t { Byte, Word, Long };
	enum : bool { Reverse = 1 };
	enum : bool { Extend = 1 };
	enum : bool { Hold = 1 };
	enum : bool { Fast = 1 };

	enum : uint32_t {
		/* 0,n */ DataRegisterDirect,
		/* 1,n */ AddressRegisterDirect,
		/* 2,n */ AddressRegisterIndirect,
		/* 3,n */ AddressRegisterIndirectWithPostIncrement,
		/* 4,n */ AddressRegisterIndirectWithPreDecrement,
		/* 5,n */ AddressRegisterIndirectWithDisplacement,
		/* 6,n */ AddressRegisterIndirectWithIndex,
		/* 7,0 */ AbsoluteShortIndirect,
		/* 7,1 */ AbsoluteLongIndirect,
		/* 7,2 */ ProgramCounterIndirectWithDisplacement,
		/* 7,3 */ ProgramCounterIndirectWithIndex,
		/* 7,4 */ Immediate,
	};

	struct MdException
	{
		enum : uint32_t {
			Illegal,
			DivisionByZero,
			BoundsCheck,
			Overflow,
			Unprivileged,

			Trap,
			Interrupt,
		};
	};

	struct MdVector
	{
		enum : uint32_t {
			ResetSP = 0,             //0x00
			ResetPC = 1,             //0x04
			BusError = 2,            //0x08
			AddressError = 3,        //0x0c
			IllegalInstruction = 4,  //0x10
			DivisionByZero = 5,      //0x14
			BoundsCheck = 6,         //0x18
			Overflow = 7,            //0x1c
			Unprivileged = 8,        //0x20
			Trace = 9,               //0x24
			IllegalLineA = 10,       //0x28
			IllegalLineF = 11,       //0x2c
			Spurious = 24,           //0x60
			Level1 = 25,             //0x64
			Level2 = 26,             //0x68
			Level3 = 27,             //0x6c
			Level4 = 28,             //0x70
			Level5 = 29,             //0x74
			Level6 = 30,             //0x78
			Level7 = 31,             //0x7c
			Trap = 32,               //0x80-0xbc (#0-#15)
		};
	};

	struct DataRegister
	{
		explicit DataRegister(uint32_t number_) : number(number_ & 7) {}
		uint8_t number;
	};

	struct AddressRegister
	{
		explicit AddressRegister(uint32_t number_) : number(number_ & 7) {}
		uint8_t number;
	};

	struct EffectiveAddress
	{
		EffectiveAddress(uint32_t mode_, uint32_t reg_) : mode(mode_), reg(reg_ & 7)
		{
			//optimization: convert modes {7; 0-4} to {7-11}
			if(mode == 7) {
				mode += reg;
			}
		}

		uint8_t mode;
		uint8_t reg;
		bool valid = false;
		uint32_t address = 0;
	};

	struct Registers
	{
		uint32_t d[8];  //data registers
		uint32_t a[8];  //address registers (a7 = s ? ssp : usp)
		uint32_t sp;    //inactive stack pointer (s ? usp : ssp)
		uint32_t pc;    //program counter

		bool c;      //carry
		bool v;      //overflow
		bool z;      //zero
		bool n;      //negative
		bool x;      //extend
		uint8_t i;   //interrupt mask (3 bits)
		bool s;      //supervisor mode
		bool t;      //trace mode

		uint16_t irc;  //instruction prefetched from external memory
		uint16_t ir;   //instruction currently being decoded
		uint16_t ird;  //instruction currently being executed

		bool stop;
		bool reset;
	} r;

	std::function<void()> _instructionTable[65536];

	MdCpu();
	virtual ~MdCpu() {}

	//bus/timing interface - overridden by MdMemoryManager (later phase) or the test harness
	virtual void Idle(uint32_t clocks) = 0;
	virtual void Wait(uint32_t clocks) = 0;
	virtual uint16_t Read(bool upper, bool lower, uint32_t address, uint16_t data = 0) = 0;
	virtual void Write(bool upper, bool lower, uint32_t address, uint16_t data) = 0;
	virtual bool Lockable() { return true; }

	//MdCpu.cpp
	void PowerOn();
	bool Supervisor();
	void RaiseException(uint32_t exception, uint32_t vector, uint32_t priority = 0);
	void Interrupt(uint32_t vector, uint32_t priority = 0);
	void Instruction();
	void BuildTable();

	uint16_t GetIrd() const { return r.ird; }
	uint16_t GetIrc() const { return r.irc; }

	//traits
	template<uint32_t Size> static constexpr uint32_t Bytes() { return Size == Byte ? 1 : Size == Word ? 2 : 4; }
	template<uint32_t Size> static constexpr uint32_t Bits() { return Size == Byte ? 8 : Size == Word ? 16 : 32; }
	template<uint32_t Size> static constexpr uint32_t Lsb() { return 1; }
	template<uint32_t Size> static constexpr uint32_t Msb() { return Size == Byte ? 0x80 : Size == Word ? 0x8000 : 0x80000000; }
	template<uint32_t Size> static constexpr uint32_t Mask() { return Size == Byte ? 0xff : Size == Word ? 0xffff : 0xffffffff; }

	template<uint32_t Size> static uint32_t Clip(uint32_t data)
	{
		if constexpr(Size == Byte) { return (uint8_t)data; }
		if constexpr(Size == Word) { return (uint16_t)data; }
		return data;
	}

	template<uint32_t Size> static int32_t Sign(uint32_t data)
	{
		if constexpr(Size == Byte) { return (int8_t)data; }
		if constexpr(Size == Word) { return (int16_t)data; }
		return (int32_t)data;
	}

	static uint32_t PopCount(uint32_t x)
	{
		uint32_t count = 0;
		while(x) {
			x &= x - 1;
			count++;
		}
		return count;
	}

	//registers (MdCpu.EffectiveAddress.inc)
	template<uint32_t Size = Long> uint32_t Read(DataRegister reg);
	template<uint32_t Size = Long> void Write(DataRegister reg, uint32_t data);
	template<uint32_t Size = Long> uint32_t Read(AddressRegister reg);
	template<uint32_t Size = Long> void Write(AddressRegister reg, uint32_t data);

	uint8_t ReadCCR();
	uint16_t ReadSR();
	void WriteCCR(uint8_t ccr);
	void WriteSR(uint16_t sr);

	//memory (MdCpu.EffectiveAddress.inc)
	template<uint32_t Size> uint32_t Read(uint32_t addr);
	template<uint32_t Size, bool Order = false> void Write(uint32_t addr, uint32_t data);
	template<uint32_t Size> uint32_t Extension();
	uint16_t Prefetch();
	uint16_t Prefetched();
	template<uint32_t Size> uint32_t Pop();
	template<uint32_t Size> void Push(uint32_t data);

	//effective address (MdCpu.EffectiveAddress.inc)
	uint32_t Prefetched(EffectiveAddress& ea);
	template<uint32_t Size> uint32_t Fetch(EffectiveAddress& ea);
	template<uint32_t Size, bool HoldV = false, bool FastV = false> uint32_t Read(EffectiveAddress& ea);
	template<uint32_t Size, bool HoldV = false> void Write(EffectiveAddress& ea, uint32_t data);

	//conditions (MdCpu.Algorithms.inc)
	bool Condition(uint8_t condition);

	//algorithms (MdCpu.Algorithms.inc)
	template<uint32_t Size, bool ExtendV = false> uint32_t ADD(uint32_t source, uint32_t target);
	template<uint32_t Size> uint32_t AND(uint32_t source, uint32_t target);
	template<uint32_t Size> uint32_t ASL(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t ASR(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t CMP(uint32_t source, uint32_t target);
	template<uint32_t Size> uint32_t EOR(uint32_t source, uint32_t target);
	template<uint32_t Size> uint32_t LSL(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t LSR(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t OR(uint32_t source, uint32_t target);
	template<uint32_t Size> uint32_t ROL(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t ROR(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t ROXL(uint32_t result, uint32_t shift);
	template<uint32_t Size> uint32_t ROXR(uint32_t result, uint32_t shift);
	template<uint32_t Size, bool ExtendV = false> uint32_t SUB(uint32_t source, uint32_t target);

	//instructions (MdCpu.Instructions.inc)
	void instructionABCD(EffectiveAddress from, EffectiveAddress with);
	template<uint32_t Size> void instructionADD(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionADD(DataRegister from, EffectiveAddress with);
	template<uint32_t Size> void instructionADDA(EffectiveAddress from, AddressRegister with);
	template<uint32_t Size> void instructionADDI(EffectiveAddress with);
	template<uint32_t Size> void instructionADDQ(uint8_t immediate, EffectiveAddress with);
	template<uint32_t Size> void instructionADDQ(uint8_t immediate, AddressRegister with);
	template<uint32_t Size> void instructionADDX(EffectiveAddress from, EffectiveAddress with);
	template<uint32_t Size> void instructionAND(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionAND(DataRegister from, EffectiveAddress with);
	template<uint32_t Size> void instructionANDI(EffectiveAddress with);
	void instructionANDI_TO_CCR();
	void instructionANDI_TO_SR();
	template<uint32_t Size> void instructionASL(uint8_t count, DataRegister modify);
	template<uint32_t Size> void instructionASL(DataRegister from, DataRegister modify);
	void instructionASL(EffectiveAddress modify);
	template<uint32_t Size> void instructionASR(uint8_t count, DataRegister modify);
	template<uint32_t Size> void instructionASR(DataRegister from, DataRegister modify);
	void instructionASR(EffectiveAddress modify);
	void instructionBCC(uint8_t test, uint8_t displacement);
	template<uint32_t Size> void instructionBCHG(DataRegister bit, EffectiveAddress with);
	template<uint32_t Size> void instructionBCHG(EffectiveAddress with);
	template<uint32_t Size> void instructionBCLR(DataRegister bit, EffectiveAddress with);
	template<uint32_t Size> void instructionBCLR(EffectiveAddress with);
	void instructionBRA(uint8_t displacement);
	template<uint32_t Size> void instructionBSET(DataRegister bit, EffectiveAddress with);
	template<uint32_t Size> void instructionBSET(EffectiveAddress with);
	void instructionBSR(uint8_t displacement);
	template<uint32_t Size> void instructionBTST(DataRegister bit, EffectiveAddress with);
	template<uint32_t Size> void instructionBTST(EffectiveAddress with);
	void instructionCHK(DataRegister compare, EffectiveAddress maximum);
	template<uint32_t Size> void instructionCLR(EffectiveAddress with);
	template<uint32_t Size> void instructionCMP(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionCMPA(EffectiveAddress from, AddressRegister with);
	template<uint32_t Size> void instructionCMPI(EffectiveAddress with);
	template<uint32_t Size> void instructionCMPM(EffectiveAddress from, EffectiveAddress with);
	void instructionDBCC(uint8_t condition, DataRegister with);
	void instructionDIVS(EffectiveAddress from, DataRegister with);
	void instructionDIVU(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionEOR(DataRegister from, EffectiveAddress with);
	template<uint32_t Size> void instructionEORI(EffectiveAddress with);
	void instructionEORI_TO_CCR();
	void instructionEORI_TO_SR();
	void instructionEXG(DataRegister x, DataRegister y);
	void instructionEXG(AddressRegister x, AddressRegister y);
	void instructionEXG(DataRegister x, AddressRegister y);
	template<uint32_t Size> void instructionEXT(DataRegister with);
	void instructionILLEGAL(uint16_t code);
	void instructionJMP(EffectiveAddress from);
	void instructionJSR(EffectiveAddress from);
	void instructionLEA(EffectiveAddress from, AddressRegister to);
	void instructionLINK(AddressRegister with);
	template<uint32_t Size> void instructionLSL(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionLSL(DataRegister from, DataRegister with);
	void instructionLSL(EffectiveAddress with);
	template<uint32_t Size> void instructionLSR(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionLSR(DataRegister from, DataRegister with);
	void instructionLSR(EffectiveAddress with);
	template<uint32_t Size> void instructionMOVE(EffectiveAddress from, EffectiveAddress to);
	template<uint32_t Size> void instructionMOVEA(EffectiveAddress from, AddressRegister to);
	template<uint32_t Size> void instructionMOVEM_TO_MEM(EffectiveAddress to);
	template<uint32_t Size> void instructionMOVEM_TO_REG(EffectiveAddress from);
	template<uint32_t Size> void instructionMOVEP(DataRegister from, EffectiveAddress to);
	template<uint32_t Size> void instructionMOVEP(EffectiveAddress from, DataRegister to);
	void instructionMOVEQ(uint8_t immediate, DataRegister to);
	void instructionMOVE_FROM_SR(EffectiveAddress to);
	void instructionMOVE_TO_CCR(EffectiveAddress from);
	void instructionMOVE_TO_SR(EffectiveAddress from);
	void instructionMOVE_FROM_USP(AddressRegister to);
	void instructionMOVE_TO_USP(AddressRegister from);
	void instructionMULS(EffectiveAddress from, DataRegister with);
	void instructionMULU(EffectiveAddress from, DataRegister with);
	void instructionNBCD(EffectiveAddress with);
	template<uint32_t Size> void instructionNEG(EffectiveAddress with);
	template<uint32_t Size> void instructionNEGX(EffectiveAddress with);
	void instructionNOP();
	template<uint32_t Size> void instructionNOT(EffectiveAddress with);
	template<uint32_t Size> void instructionOR(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionOR(DataRegister from, EffectiveAddress with);
	template<uint32_t Size> void instructionORI(EffectiveAddress with);
	void instructionORI_TO_CCR();
	void instructionORI_TO_SR();
	void instructionPEA(EffectiveAddress from);
	void instructionRESET();
	template<uint32_t Size> void instructionROL(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionROL(DataRegister from, DataRegister with);
	void instructionROL(EffectiveAddress with);
	template<uint32_t Size> void instructionROR(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionROR(DataRegister from, DataRegister with);
	void instructionROR(EffectiveAddress with);
	template<uint32_t Size> void instructionROXL(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionROXL(DataRegister from, DataRegister with);
	void instructionROXL(EffectiveAddress with);
	template<uint32_t Size> void instructionROXR(uint8_t count, DataRegister with);
	template<uint32_t Size> void instructionROXR(DataRegister from, DataRegister with);
	void instructionROXR(EffectiveAddress with);
	void instructionRTE();
	void instructionRTR();
	void instructionRTS();
	void instructionSBCD(EffectiveAddress from, EffectiveAddress with);
	void instructionSCC(uint8_t test, EffectiveAddress to);
	void instructionSTOP();
	template<uint32_t Size> void instructionSUB(EffectiveAddress from, DataRegister with);
	template<uint32_t Size> void instructionSUB(DataRegister from, EffectiveAddress with);
	template<uint32_t Size> void instructionSUBA(EffectiveAddress from, AddressRegister with);
	template<uint32_t Size> void instructionSUBI(EffectiveAddress with);
	template<uint32_t Size> void instructionSUBQ(uint8_t immediate, EffectiveAddress with);
	template<uint32_t Size> void instructionSUBQ(uint8_t immediate, AddressRegister with);
	template<uint32_t Size> void instructionSUBX(EffectiveAddress from, EffectiveAddress with);
	void instructionSWAP(DataRegister with);
	void instructionTAS(EffectiveAddress with);
	void instructionTRAP(uint8_t vector);
	void instructionTRAPV();
	template<uint32_t Size> void instructionTST(EffectiveAddress from);
	void instructionUNLK(AddressRegister with);
};

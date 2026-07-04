// Motorola MC68000 interpreter - ported from ares' M68000 core into Mesen style.
//
// This is the single translation unit for the CPU: it pulls in the algorithm,
// effective-address and instruction implementations (kept in .inc files so the
// makefile's `find Core -name '*.cpp'` glob does not compile them a second time,
// while still keeping the whole templated std::function opcode table in one TU as
// ares does). The state-save/debugger hooks are intentionally omitted for this
// phase and are added when the CPU is wired into MdConsole/MdMemoryManager.

#include "MegaDrive/MdCpu.h"

#include "MegaDrive/MdCpu.Algorithms.inc"
#include "MegaDrive/MdCpu.EffectiveAddress.inc"
#include "MegaDrive/MdCpu.Instructions.inc"

namespace
{
	//equivalent to nall's bit::test(): '0'/'1' are literal bits, ' '/'_' are ignored,
	//any other character ('-'/'+') contributes a 0 bit
	constexpr uint32_t Pattern(const char* s)
	{
		uint32_t sum = 0;
		for(; *s; s++) {
			if(*s == '0' || *s == '1') {
				sum = (sum << 1) | (uint32_t)(*s - '0');
			} else if(*s == ' ' || *s == '_') {
				continue;
			} else {
				sum = sum << 1;
			}
		}
		return sum;
	}
}

void MdCpu::PowerOn()
{
	for(auto& dr : r.d) {
		dr = 0;
	}
	for(auto& ar : r.a) {
		ar = 0;
	}
	r.sp = 0;
	r.pc = 0;

	r.c = 0;
	r.v = 0;
	r.z = 0;
	r.n = 0;
	r.x = 0;
	r.i = 7;
	r.s = 1;
	r.t = 0;

	r.irc = 0x4e71;  //nop
	r.ir = 0x4e71;   //nop
	r.ird = 0x4e71;  //nop

	r.stop = false;
	r.reset = false;
}

bool MdCpu::Supervisor()
{
	if(r.s) {
		return true;
	}

	RaiseException(MdException::Unprivileged, MdVector::Unprivileged);
	return false;
}

void MdCpu::RaiseException(uint32_t exception, uint32_t vector, uint32_t priority)
{
	//When an interrupt wakes the CPU from STOP, the prefetch queue was never advanced past the
	//STOP instruction: instructionSTOP intentionally omits ares' extension()+prefetch() to match
	//the hardware STOP cycle count (a single 'n' transaction), which leaves r.pc pointing at the
	//instruction *following* STOP rather than STOP+8. Every normally-executed instruction instead
	//leaves r.pc at nextInstr+4 (the prefetch queue runs two words ahead), which is exactly what
	//the "r.pc - 4" below assumes. Capture the stopped state before clearing it so the correct
	//return address is stacked; otherwise the stacked PC is the STOP opcode itself and the RTE at
	//the end of the interrupt handler re-enters STOP forever (any game that uses STOP to idle
	//until VBlank would hang).
	bool wasStopped = r.stop;
	r.stop = false;

	// register setup (+6 cyc)
	Idle(6);
	uint32_t pc = wasStopped ? r.pc : r.pc - 4;
	uint32_t sr = ReadSR();
	if(!r.s) {
		std::swap(r.a[7], r.sp);
	}
	r.s = 1;
	r.t = 0;

	// push pc low (+4 cyc)
	Push<Word>(pc & 0x0000ffff);

	// external interrupt handling
	if(exception == MdException::Interrupt) {
		// IACK vector number acquisition & justify (autovector cycles, approximated for Mega Drive)
		Idle(14 + 4);
		r.i = priority & 7;
	}

	// push pc high & sr (+8 cyc)
	Push<Long>(sr << 16 | pc >> 16);

	// read vector address (+8 cyc)
	r.pc = Read<Long>(vector << 2);

	// prefetch (+8 cyc)
	Prefetch();
	if(exception == MdException::Interrupt) {
		Idle(2);  // dead cycles (+2 cyc)
	}
	Prefetch();
}

void MdCpu::Interrupt(uint32_t vector, uint32_t priority)
{
	return RaiseException(MdException::Interrupt, vector, priority);
}

void MdCpu::Instruction()
{
	if(!r.stop) {
		r.ird = r.ir;
		_instructionTable[r.ird]();
	} else {
		Wait(1);
	}
}

MdCpu::MdCpu()
{
	BuildTable();
}

void MdCpu::BuildTable()
{
#define bind(id, name, ...) { _instructionTable[id] = [=] { instruction##name(__VA_ARGS__); }; }
#define unbind(id) { _instructionTable[id] = nullptr; }
#define pattern(s) Pattern(s)

	//ABCD
	for(uint32_t treg = 0; treg < 8; treg++)
	for(uint32_t sreg = 0; sreg < 8; sreg++) {
		auto opcode = pattern("1100 ---1 0000 ----") | treg << 9 | sreg << 0;

		EffectiveAddress dataWith{DataRegisterDirect, treg};
		EffectiveAddress dataFrom{DataRegisterDirect, sreg};
		bind(opcode | 0 << 3, ABCD, dataFrom, dataWith);

		EffectiveAddress addressWith{AddressRegisterIndirectWithPreDecrement, treg};
		EffectiveAddress addressFrom{AddressRegisterIndirectWithPreDecrement, sreg};
		bind(opcode | 1 << 3, ABCD, addressFrom, addressWith);
	}

	//ADD
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1101 ---0 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		EffectiveAddress from{mode, reg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ADD<Byte>, from, with);
		bind(opcode | 1 << 6, ADD<Word>, from, with);
		bind(opcode | 2 << 6, ADD<Long>, from, with);

		if(mode == 1) unbind(opcode | 0 << 6);
	}

	//ADD
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1101 ---1 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister from{dreg};
		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, ADD<Byte>, from, with);
		bind(opcode | 1 << 6, ADD<Word>, from, with);
		bind(opcode | 2 << 6, ADD<Long>, from, with);
	}

	//ADDA
	for(uint32_t areg = 0; areg < 8; areg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1101 ---+ 11-- ----") | areg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		AddressRegister with{areg};
		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 8, ADDA<Word>, from, with);
		bind(opcode | 1 << 8, ADDA<Long>, from, with);
	}

	//ADDI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 0110 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, ADDI<Byte>, with);
		bind(opcode | 1 << 6, ADDI<Word>, with);
		bind(opcode | 2 << 6, ADDI<Long>, with);
	}

	//ADDQ
	for(uint32_t data = 0; data < 8; data++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0101 ---0 ++-- ----") | data << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 2) continue;

		uint8_t immediate = data ? (uint8_t)data : (uint8_t)8;
		if(mode != 1) {
			EffectiveAddress with{mode, reg};
			bind(opcode | 0 << 6, ADDQ<Byte>, immediate, with);
			bind(opcode | 1 << 6, ADDQ<Word>, immediate, with);
			bind(opcode | 2 << 6, ADDQ<Long>, immediate, with);
		} else {
			AddressRegister with{reg};
			bind(opcode | 1 << 6, ADDQ<Word>, immediate, with);
			bind(opcode | 2 << 6, ADDQ<Long>, immediate, with);
		}
	}

	//ADDX
	for(uint32_t xreg = 0; xreg < 8; xreg++)
	for(uint32_t yreg = 0; yreg < 8; yreg++) {
		auto opcode = pattern("1101 ---1 ++00 ----") | xreg << 9 | yreg << 0;

		EffectiveAddress dataWith{DataRegisterDirect, xreg};
		EffectiveAddress dataFrom{DataRegisterDirect, yreg};
		bind(opcode | 0 << 6 | 0 << 3, ADDX<Byte>, dataFrom, dataWith);
		bind(opcode | 1 << 6 | 0 << 3, ADDX<Word>, dataFrom, dataWith);
		bind(opcode | 2 << 6 | 0 << 3, ADDX<Long>, dataFrom, dataWith);

		EffectiveAddress addressWith{AddressRegisterIndirectWithPreDecrement, xreg};
		EffectiveAddress addressFrom{AddressRegisterIndirectWithPreDecrement, yreg};
		bind(opcode | 0 << 6 | 1 << 3, ADDX<Byte>, addressFrom, addressWith);
		bind(opcode | 1 << 6 | 1 << 3, ADDX<Word>, addressFrom, addressWith);
		bind(opcode | 2 << 6 | 1 << 3, ADDX<Long>, addressFrom, addressWith);
	}

	//AND
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1100 ---0 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		EffectiveAddress from{mode, reg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, AND<Byte>, from, with);
		bind(opcode | 1 << 6, AND<Word>, from, with);
		bind(opcode | 2 << 6, AND<Long>, from, with);
	}

	//AND
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1100 ---1 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister from{dreg};
		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, AND<Byte>, from, with);
		bind(opcode | 1 << 6, AND<Word>, from, with);
		bind(opcode | 2 << 6, AND<Long>, from, with);
	}

	//ANDI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 0010 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, ANDI<Byte>, with);
		bind(opcode | 1 << 6, ANDI<Word>, with);
		bind(opcode | 2 << 6, ANDI<Long>, with);
	}

	//ANDI_TO_CCR
	{ auto opcode = pattern("0000 0010 0011 1100");
		bind(opcode, ANDI_TO_CCR);
	}

	//ANDI_TO_SR
	{ auto opcode = pattern("0000 0010 0111 1100");
		bind(opcode, ANDI_TO_SR);
	}

	//ASL (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++00 0---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ASL<Byte>, count, with);
		bind(opcode | 1 << 6, ASL<Word>, count, with);
		bind(opcode | 2 << 6, ASL<Long>, count, with);
	}

	//ASL (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++10 0---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ASL<Byte>, from, with);
		bind(opcode | 1 << 6, ASL<Word>, from, with);
		bind(opcode | 2 << 6, ASL<Long>, from, with);
	}

	//ASL (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0001 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ASL, with);
	}

	//ASR (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++00 0---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ASR<Byte>, count, with);
		bind(opcode | 1 << 6, ASR<Word>, count, with);
		bind(opcode | 2 << 6, ASR<Long>, count, with);
	}

	//ASR (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++10 0---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ASR<Byte>, from, with);
		bind(opcode | 1 << 6, ASR<Word>, from, with);
		bind(opcode | 2 << 6, ASR<Long>, from, with);
	}

	//ASR (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0000 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ASR, with);
	}

	//BCC
	for(uint32_t test = 0; test < 16; test++)
	for(uint32_t displacement = 0; displacement < 256; displacement++) {
		if(test <= 1) continue;

		auto opcode = pattern("0110 ---- ---- ----") | test << 8 | displacement << 0;
		bind(opcode, BCC, test, displacement);
	}

	//BCHG (register)
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 ---1 01-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister bit{dreg};
		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BCHG<Long>, bit, with);
		if(mode != 0) bind(opcode, BCHG<Byte>, bit, with);
	}

	//BCHG (immediate)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1000 01-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BCHG<Long>, with);
		if(mode != 0) bind(opcode, BCHG<Byte>, with);
	}

	//BCLR (register)
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 ---1 10-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister bit{dreg};
		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BCLR<Long>, bit, with);
		if(mode != 0) bind(opcode, BCLR<Byte>, bit, with);
	}

	//BCLR (immediate)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1000 10-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BCLR<Long>, with);
		if(mode != 0) bind(opcode, BCLR<Byte>, with);
	}

	//BRA
	for(uint32_t displacement = 0; displacement < 256; displacement++) {
		auto opcode = pattern("0110 0000 ---- ----") | displacement << 0;
		bind(opcode, BRA, displacement);
	}

	//BSET (register)
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 ---1 11-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister bit{dreg};
		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BSET<Long>, bit, with);
		if(mode != 0) bind(opcode, BSET<Byte>, bit, with);
	}

	//BSET (immediate)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1000 11-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BSET<Long>, with);
		if(mode != 0) bind(opcode, BSET<Byte>, with);
	}

	//BSR
	for(uint32_t displacement = 0; displacement < 256; displacement++) {
		auto opcode = pattern("0110 0001 ---- ----") | displacement << 0;
		bind(opcode, BSR, displacement);
	}

	//BTST (register)
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 ---1 00-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister bit{dreg};
		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BTST<Long>, bit, with);
		if(mode != 0) bind(opcode, BTST<Byte>, bit, with);
	}

	//BTST (immediate)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1000 00-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 4)) continue;

		EffectiveAddress with{mode, reg};
		if(mode == 0) bind(opcode, BTST<Long>, with);
		if(mode != 0) bind(opcode, BTST<Byte>, with);
	}

	//CHK
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 ---1 10-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister compare{dreg};
		EffectiveAddress maximum{mode, reg};
		bind(opcode, CHK, compare, maximum);
	}

	//CLR
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0010 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, CLR<Byte>, with);
		bind(opcode | 1 << 6, CLR<Word>, with);
		bind(opcode | 2 << 6, CLR<Long>, with);
	}

	//CMP
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1011 ---0 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		DataRegister with{dreg};
		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 6, CMP<Byte>, from, with);
		bind(opcode | 1 << 6, CMP<Word>, from, with);
		bind(opcode | 2 << 6, CMP<Long>, from, with);

		if(mode == 1) unbind(opcode | 0 << 6);
	}

	//CMPA
	for(uint32_t areg = 0; areg < 8; areg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1011 ---+ 11-- ----") | areg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		AddressRegister with{areg};
		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 8, CMPA<Word>, from, with);
		bind(opcode | 1 << 8, CMPA<Long>, from, with);
	}

	//CMPI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1100 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, CMPI<Byte>, with);
		bind(opcode | 1 << 6, CMPI<Word>, with);
		bind(opcode | 2 << 6, CMPI<Long>, with);
	}

	//CMPM
	for(uint32_t xreg = 0; xreg < 8; xreg++)
	for(uint32_t yreg = 0; yreg < 8; yreg++) {
		auto opcode = pattern("1011 ---1 ++00 1---") | xreg << 9 | yreg << 0;

		EffectiveAddress with{AddressRegisterIndirectWithPostIncrement, xreg};
		EffectiveAddress from{AddressRegisterIndirectWithPostIncrement, yreg};
		bind(opcode | 0 << 6, CMPM<Byte>, from, with);
		bind(opcode | 1 << 6, CMPM<Word>, from, with);
		bind(opcode | 2 << 6, CMPM<Long>, from, with);
	}

	//DBCC
	for(uint32_t condition = 0; condition < 16; condition++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("0101 ---- 1100 1---") | condition << 8 | dreg << 0;

		DataRegister with{dreg};
		bind(opcode, DBCC, condition, with);
	}

	//DIVS
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1000 ---1 11-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister with{dreg};
		EffectiveAddress from{mode, reg};
		bind(opcode, DIVS, from, with);
	}

	//DIVU
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1000 ---0 11-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister with{dreg};
		EffectiveAddress from{mode, reg};
		bind(opcode, DIVU, from, with);
	}

	//EOR
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1011 ---1 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister from{dreg};
		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, EOR<Byte>, from, with);
		bind(opcode | 1 << 6, EOR<Word>, from, with);
		bind(opcode | 2 << 6, EOR<Long>, from, with);
	}

	//EORI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 1010 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, EORI<Byte>, with);
		bind(opcode | 1 << 6, EORI<Word>, with);
		bind(opcode | 2 << 6, EORI<Long>, with);
	}

	//EORI_TO_CCR
	{ auto opcode = pattern("0000 1010 0011 1100");
		bind(opcode, EORI_TO_CCR);
	}

	//EORI_TO_SR
	{ auto opcode = pattern("0000 1010 0111 1100");
		bind(opcode, EORI_TO_SR);
	}

	//EXG
	for(uint32_t xreg = 0; xreg < 8; xreg++)
	for(uint32_t yreg = 0; yreg < 8; yreg++) {
		auto opcode = pattern("1100 ---1 0100 0---") | xreg << 9 | yreg << 0;

		DataRegister x{xreg};
		DataRegister y{yreg};
		bind(opcode, EXG, x, y);
	}

	//EXG
	for(uint32_t xreg = 0; xreg < 8; xreg++)
	for(uint32_t yreg = 0; yreg < 8; yreg++) {
		auto opcode = pattern("1100 ---1 0100 1---") | xreg << 9 | yreg << 0;

		AddressRegister x{xreg};
		AddressRegister y{yreg};
		bind(opcode, EXG, x, y);
	}

	//EXG
	for(uint32_t xreg = 0; xreg < 8; xreg++)
	for(uint32_t yreg = 0; yreg < 8; yreg++) {
		auto opcode = pattern("1100 ---1 1000 1---") | xreg << 9 | yreg << 0;

		DataRegister x{xreg};
		AddressRegister y{yreg};
		bind(opcode, EXG, x, y);
	}

	//EXT
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("0100 1000 1+00 0---") | dreg << 0;

		DataRegister with{dreg};
		bind(opcode | 0 << 6, EXT<Word>, with);
		bind(opcode | 1 << 6, EXT<Long>, with);
	}

	//ILLEGAL
	{ auto opcode = pattern("0100 1010 1111 1100");
		bind(opcode, ILLEGAL, opcode);
	}

	//JMP
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1110 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 3 || mode == 4 || (mode == 7 && reg >= 4)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode, JMP, from);
	}

	//JSR
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1110 10-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 3 || mode == 4 || (mode == 7 && reg >= 4)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode, JSR, from);
	}

	//LEA
	for(uint32_t areg = 0; areg < 8; areg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 ---1 11-- ----") | areg << 9 | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 3 || mode == 4 || (mode == 7 && reg >= 4)) continue;

		AddressRegister to{areg};
		EffectiveAddress from{mode, reg};
		bind(opcode, LEA, from, to);
	}

	//LINK
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0100 1110 0101 0---") | areg << 0;

		AddressRegister with{areg};
		bind(opcode, LINK, with);
	}

	//LSL (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++00 1---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, LSL<Byte>, count, with);
		bind(opcode | 1 << 6, LSL<Word>, count, with);
		bind(opcode | 2 << 6, LSL<Long>, count, with);
	}

	//LSL (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++10 1---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, LSL<Byte>, from, with);
		bind(opcode | 1 << 6, LSL<Word>, from, with);
		bind(opcode | 2 << 6, LSL<Long>, from, with);
	}

	//LSL (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0011 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, LSL, with);
	}

	//LSR (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++00 1---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, LSR<Byte>, count, with);
		bind(opcode | 1 << 6, LSR<Word>, count, with);
		bind(opcode | 2 << 6, LSR<Long>, count, with);
	}

	//LSR (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++10 1---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, LSR<Byte>, from, with);
		bind(opcode | 1 << 6, LSR<Word>, from, with);
		bind(opcode | 2 << 6, LSR<Long>, from, with);
	}

	//LSR (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0010 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, LSR, with);
	}

	//MOVE
	for(uint32_t toReg = 0; toReg < 8; toReg++)
	for(uint32_t toMode = 0; toMode < 8; toMode++)
	for(uint32_t fromMode = 0; fromMode < 8; fromMode++)
	for(uint32_t fromReg = 0; fromReg < 8; fromReg++) {
		auto opcode = pattern("00++ ---- ---- ----") | toReg << 9 | toMode << 6 | fromMode << 3 | fromReg << 0;
		if(toMode == 1 || (toMode == 7 && toReg >= 2)) continue;
		if(fromMode == 7 && fromReg >= 5) continue;

		EffectiveAddress to{toMode, toReg};
		EffectiveAddress from{fromMode, fromReg};
		bind(opcode | 1 << 12, MOVE<Byte>, from, to);
		bind(opcode | 3 << 12, MOVE<Word>, from, to);
		bind(opcode | 2 << 12, MOVE<Long>, from, to);

		if(fromMode == 1) unbind(opcode | 1 << 12);
	}

	//MOVEA
	for(uint32_t areg = 0; areg < 8; areg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("00++ ---0 01-- ----") | areg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		AddressRegister to{areg};
		EffectiveAddress from{mode, reg};
		bind(opcode | 3 << 12, MOVEA<Word>, from, to);
		bind(opcode | 2 << 12, MOVEA<Long>, from, to);
	}

	//MOVEM
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1000 1+-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 3 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress to{mode, reg};
		bind(opcode | 0 << 6, MOVEM_TO_MEM<Word>, to);
		bind(opcode | 1 << 6, MOVEM_TO_MEM<Long>, to);
	}

	//MOVEM
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1100 1+-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 4 || (mode == 7 && reg >= 4)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 6, MOVEM_TO_REG<Word>, from);
		bind(opcode | 1 << 6, MOVEM_TO_REG<Long>, from);
	}

	//MOVEP
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0000 ---1 1+00 1---") | dreg << 9 | areg << 0;

		DataRegister from{dreg};
		EffectiveAddress to{AddressRegisterIndirectWithDisplacement, areg};
		bind(opcode | 0 << 6, MOVEP<Word>, from, to);
		bind(opcode | 1 << 6, MOVEP<Long>, from, to);
	}

	//MOVEP
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0000 ---1 0+00 1---") | dreg << 9 | areg << 0;

		DataRegister to{dreg};
		EffectiveAddress from{AddressRegisterIndirectWithDisplacement, areg};
		bind(opcode | 0 << 6, MOVEP<Word>, from, to);
		bind(opcode | 1 << 6, MOVEP<Long>, from, to);
	}

	//MOVEQ
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t immediate = 0; immediate < 256; immediate++) {
		auto opcode = pattern("0111 ---0 ---- ----") | dreg << 9 | immediate << 0;

		DataRegister to{dreg};
		bind(opcode, MOVEQ, immediate, to);
	}

	//MOVE_FROM_SR
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0000 11-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress to{mode, reg};
		bind(opcode, MOVE_FROM_SR, to);
	}

	//MOVE_TO_CCR
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0100 11-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode, MOVE_TO_CCR, from);
	}

	//MOVE_TO_SR
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0110 11-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode, MOVE_TO_SR, from);
	}

	//MOVE_FROM_USP
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0100 1110 0110 1---") | areg << 0;

		AddressRegister to{areg};
		bind(opcode, MOVE_FROM_USP, to);
	}

	//MOVE_TO_USP
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0100 1110 0110 0---") | areg << 0;

		AddressRegister from{areg};
		bind(opcode, MOVE_TO_USP, from);
	}

	//MULS
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1100 ---1 11-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister with{dreg};
		EffectiveAddress from{mode, reg};
		bind(opcode, MULS, from, with);
	}

	//MULU
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1100 ---0 11-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		DataRegister with{dreg};
		EffectiveAddress from{mode, reg};
		bind(opcode, MULU, from, with);
	}

	//NBCD
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1000 00-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, NBCD, with);
	}

	//NEG
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0100 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, NEG<Byte>, with);
		bind(opcode | 1 << 6, NEG<Word>, with);
		bind(opcode | 2 << 6, NEG<Long>, with);
	}

	//NEGX
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0000 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, NEGX<Byte>, with);
		bind(opcode | 1 << 6, NEGX<Word>, with);
		bind(opcode | 2 << 6, NEGX<Long>, with);
	}

	//NOP
	{ auto opcode = pattern("0100 1110 0111 0001");
		bind(opcode, NOP);
	}

	//NOT
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 0110 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, NOT<Byte>, with);
		bind(opcode | 1 << 6, NOT<Word>, with);
		bind(opcode | 2 << 6, NOT<Long>, with);
	}

	//OR
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1000 ---0 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 5)) continue;

		EffectiveAddress from{mode, reg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, OR<Byte>, from, with);
		bind(opcode | 1 << 6, OR<Word>, from, with);
		bind(opcode | 2 << 6, OR<Long>, from, with);
	}

	//OR
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1000 ---1 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister from{dreg};
		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, OR<Byte>, from, with);
		bind(opcode | 1 << 6, OR<Word>, from, with);
		bind(opcode | 2 << 6, OR<Long>, from, with);
	}

	//ORI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 0000 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, ORI<Byte>, with);
		bind(opcode | 1 << 6, ORI<Word>, with);
		bind(opcode | 2 << 6, ORI<Long>, with);
	}

	//ORI_TO_CCR
	{ auto opcode = pattern("0000 0000 0011 1100");
		bind(opcode, ORI_TO_CCR);
	}

	//ORI_TO_SR
	{ auto opcode = pattern("0000 0000 0111 1100");
		bind(opcode, ORI_TO_SR);
	}

	//PEA
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1000 01-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || mode == 3 || mode == 4 || (mode == 7 && reg >= 4)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode, PEA, from);
	}

	//RESET
	{ auto opcode = pattern("0100 1110 0111 0000");
		bind(opcode, RESET);
	}

	//ROL (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++01 1---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROL<Byte>, count, with);
		bind(opcode | 1 << 6, ROL<Word>, count, with);
		bind(opcode | 2 << 6, ROL<Long>, count, with);
	}

	//ROL (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++11 1---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROL<Byte>, from, with);
		bind(opcode | 1 << 6, ROL<Word>, from, with);
		bind(opcode | 2 << 6, ROL<Long>, from, with);
	}

	//ROL (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0111 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ROL, with);
	}

	//ROR (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++01 1---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROR<Byte>, count, with);
		bind(opcode | 1 << 6, ROR<Word>, count, with);
		bind(opcode | 2 << 6, ROR<Long>, count, with);
	}

	//ROR (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++11 1---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROR<Byte>, from, with);
		bind(opcode | 1 << 6, ROR<Word>, from, with);
		bind(opcode | 2 << 6, ROR<Long>, from, with);
	}

	//ROR (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0110 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ROR, with);
	}

	//ROXL (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++01 0---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROXL<Byte>, count, with);
		bind(opcode | 1 << 6, ROXL<Word>, count, with);
		bind(opcode | 2 << 6, ROXL<Long>, count, with);
	}

	//ROXL (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---1 ++11 0---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROXL<Byte>, from, with);
		bind(opcode | 1 << 6, ROXL<Word>, from, with);
		bind(opcode | 2 << 6, ROXL<Long>, from, with);
	}

	//ROXL (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0101 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ROXL, with);
	}

	//ROXR (immediate)
	for(uint32_t immediate = 0; immediate < 8; immediate++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++01 0---") | immediate << 9 | dreg << 0;

		uint8_t count = immediate ? (uint8_t)immediate : (uint8_t)8;
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROXR<Byte>, count, with);
		bind(opcode | 1 << 6, ROXR<Word>, count, with);
		bind(opcode | 2 << 6, ROXR<Long>, count, with);
	}

	//ROXR (register)
	for(uint32_t sreg = 0; sreg < 8; sreg++)
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("1110 ---0 ++11 0---") | sreg << 9 | dreg << 0;

		DataRegister from{sreg};
		DataRegister with{dreg};
		bind(opcode | 0 << 6, ROXR<Byte>, from, with);
		bind(opcode | 1 << 6, ROXR<Word>, from, with);
		bind(opcode | 2 << 6, ROXR<Long>, from, with);
	}

	//ROXR (effective address)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1110 0100 11-- ----") | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, ROXR, with);
	}

	//RTE
	{ auto opcode = pattern("0100 1110 0111 0011");
		bind(opcode, RTE);
	}

	//RTR
	{ auto opcode = pattern("0100 1110 0111 0111");
		bind(opcode, RTR);
	}

	//RTS
	{ auto opcode = pattern("0100 1110 0111 0101");
		bind(opcode, RTS);
	}

	//SBCD
	for(uint32_t treg = 0; treg < 8; treg++)
	for(uint32_t sreg = 0; sreg < 8; sreg++) {
		auto opcode = pattern("1000 ---1 0000 ----") | treg << 9 | sreg << 0;

		EffectiveAddress dataWith{DataRegisterDirect, treg};
		EffectiveAddress dataFrom{DataRegisterDirect, sreg};
		bind(opcode | 0 << 3, SBCD, dataFrom, dataWith);

		EffectiveAddress addressWith{AddressRegisterIndirectWithPreDecrement, treg};
		EffectiveAddress addressFrom{AddressRegisterIndirectWithPreDecrement, sreg};
		bind(opcode | 1 << 3, SBCD, addressFrom, addressWith);
	}

	//SCC
	for(uint32_t test = 0; test < 16; test++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0101 ---- 11-- ----") | test << 8 | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress to{mode, reg};
		bind(opcode, SCC, test, to);
	}

	//STOP
	{ auto opcode = pattern("0100 1110 0111 0010");
		bind(opcode, STOP);
	}

	//SUB
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1001 ---0 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		EffectiveAddress from{mode, reg};
		DataRegister to{dreg};
		bind(opcode | 0 << 6, SUB<Byte>, from, to);
		bind(opcode | 1 << 6, SUB<Word>, from, to);
		bind(opcode | 2 << 6, SUB<Long>, from, to);

		if(mode == 1) unbind(opcode | 0 << 6);
	}

	//SUB
	for(uint32_t dreg = 0; dreg < 8; dreg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1001 ---1 ++-- ----") | dreg << 9 | mode << 3 | reg << 0;
		if(mode <= 1 || (mode == 7 && reg >= 2)) continue;

		DataRegister from{dreg};
		EffectiveAddress to{mode, reg};
		bind(opcode | 0 << 6, SUB<Byte>, from, to);
		bind(opcode | 1 << 6, SUB<Word>, from, to);
		bind(opcode | 2 << 6, SUB<Long>, from, to);
	}

	//SUBA
	for(uint32_t areg = 0; areg < 8; areg++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("1001 ---+ 11-- ----") | areg << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 5) continue;

		AddressRegister to{areg};
		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 8, SUBA<Word>, from, to);
		bind(opcode | 1 << 8, SUBA<Long>, from, to);
	}

	//SUBI
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0000 0100 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode | 0 << 6, SUBI<Byte>, with);
		bind(opcode | 1 << 6, SUBI<Word>, with);
		bind(opcode | 2 << 6, SUBI<Long>, with);
	}

	//SUBQ
	for(uint32_t data = 0; data < 8; data++)
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0101 ---1 ++-- ----") | data << 9 | mode << 3 | reg << 0;
		if(mode == 7 && reg >= 2) continue;

		uint8_t immediate = data ? (uint8_t)data : (uint8_t)8;
		if(mode != 1) {
			EffectiveAddress with{mode, reg};
			bind(opcode | 0 << 6, SUBQ<Byte>, immediate, with);
			bind(opcode | 1 << 6, SUBQ<Word>, immediate, with);
			bind(opcode | 2 << 6, SUBQ<Long>, immediate, with);
		} else {
			AddressRegister with{reg};
			bind(opcode | 1 << 6, SUBQ<Word>, immediate, with);
			bind(opcode | 2 << 6, SUBQ<Long>, immediate, with);
		}
	}

	//SUBX
	for(uint32_t treg = 0; treg < 8; treg++)
	for(uint32_t sreg = 0; sreg < 8; sreg++) {
		auto opcode = pattern("1001 ---1 ++00 ----") | treg << 9 | sreg << 0;

		EffectiveAddress dataWith{DataRegisterDirect, treg};
		EffectiveAddress dataFrom{DataRegisterDirect, sreg};
		bind(opcode | 0 << 6 | 0 << 3, SUBX<Byte>, dataFrom, dataWith);
		bind(opcode | 1 << 6 | 0 << 3, SUBX<Word>, dataFrom, dataWith);
		bind(opcode | 2 << 6 | 0 << 3, SUBX<Long>, dataFrom, dataWith);

		EffectiveAddress addressWith{AddressRegisterIndirectWithPreDecrement, treg};
		EffectiveAddress addressFrom{AddressRegisterIndirectWithPreDecrement, sreg};
		bind(opcode | 0 << 6 | 1 << 3, SUBX<Byte>, addressFrom, addressWith);
		bind(opcode | 1 << 6 | 1 << 3, SUBX<Word>, addressFrom, addressWith);
		bind(opcode | 2 << 6 | 1 << 3, SUBX<Long>, addressFrom, addressWith);
	}

	//SWAP
	for(uint32_t dreg = 0; dreg < 8; dreg++) {
		auto opcode = pattern("0100 1000 0100 0---") | dreg << 0;

		DataRegister with{dreg};
		bind(opcode, SWAP, with);
	}

	//TAS
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1010 11-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress with{mode, reg};
		bind(opcode, TAS, with);
	}

	//TRAP
	for(uint32_t vector = 0; vector < 16; vector++) {
		auto opcode = pattern("0100 1110 0100 ----") | vector << 0;
		bind(opcode, TRAP, vector);
	}

	//TRAPV
	{ auto opcode = pattern("0100 1110 0111 0110");
		bind(opcode, TRAPV);
	}

	//TST
	for(uint32_t mode = 0; mode < 8; mode++)
	for(uint32_t reg = 0; reg < 8; reg++) {
		auto opcode = pattern("0100 1010 ++-- ----") | mode << 3 | reg << 0;
		if(mode == 1 || (mode == 7 && reg >= 2)) continue;

		EffectiveAddress from{mode, reg};
		bind(opcode | 0 << 6, TST<Byte>, from);
		bind(opcode | 1 << 6, TST<Word>, from);
		bind(opcode | 2 << 6, TST<Long>, from);

		if(mode == 1) unbind(opcode | 0 << 6);
	}

	//UNLK
	for(uint32_t areg = 0; areg < 8; areg++) {
		auto opcode = pattern("0100 1110 0101 1---") | areg << 0;

		AddressRegister with{areg};
		bind(opcode, UNLK, with);
	}

	//ILLEGAL (fill all remaining opcodes)
	for(uint32_t opcode = 0; opcode < 65536; opcode++) {
		if(_instructionTable[opcode]) continue;
		bind(opcode, ILLEGAL, (uint16_t)opcode);
	}

#undef bind
#undef unbind
#undef pattern
}

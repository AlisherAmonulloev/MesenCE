// Instruction implementations. Ported from ares' instructions.cpp.
// Included by MdCpu.cpp - not compiled standalone.

void MdCpu::instructionABCD(EffectiveAddress from, EffectiveAddress with)
{
	uint32_t source = Read<Byte>(from);
	uint32_t target = Read<Byte, Hold, Fast>(with);
	uint32_t result = source + target + r.x;
	bool c = false;
	bool v = false;

	if(((target ^ source ^ result) & 0x10) || (result & 0x0f) >= 0x0a) {
		uint32_t previous = result;
		result += 0x06;
		if((~previous & 0x80) & (result & 0x80)) {
			v = true;
		}
	}

	if(result >= 0xa0) {
		uint32_t previous = result;
		result += 0x60;
		c = true;
		if((~previous & 0x80) & (result & 0x80)) {
			v = true;
		}
	}

	Prefetch();
	Write<Byte>(with, result);
	if(with.mode == DataRegisterDirect) {
		Idle(2);
	}

	r.c = c;
	r.v = v;
	r.z = Clip<Byte>(result) ? 0 : r.z;
	r.n = Sign<Byte>(result) < 0;
	r.x = r.c;
}

template<uint32_t Size> void MdCpu::instructionADD(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	uint32_t result = ADD<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(from.mode == DataRegisterDirect || from.mode == AddressRegisterDirect || from.mode == Immediate) {
			Idle(4);
		} else {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionADD(DataRegister from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = ADD<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionADDA(EffectiveAddress from, AddressRegister with)
{
	uint32_t source = Sign<Size>(Read<Size>(from));
	uint32_t target = Read<Long>(with);
	Prefetch();
	Write<Long>(with, source + target);
	if(Size != Long || from.mode == DataRegisterDirect || from.mode == AddressRegisterDirect || from.mode == Immediate) {
		Idle(4);
	} else {
		Idle(2);
	}
}

template<uint32_t Size> void MdCpu::instructionADDI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = ADD<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionADDQ(uint8_t immediate, EffectiveAddress with)
{
	uint32_t source = immediate;
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = ADD<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

//Size is ignored: always uses Long
template<uint32_t Size> void MdCpu::instructionADDQ(uint8_t immediate, AddressRegister with)
{
	uint32_t result = Read<Long>(with) + immediate;
	Prefetch();
	Write<Long>(with, result);
	Idle(4);
}

template<uint32_t Size> void MdCpu::instructionADDX(EffectiveAddress from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold, Fast>(with);
	uint32_t result = ADD<Size, Extend>(source, target);
	if constexpr(Size == Long) {
		if(with.mode == AddressRegisterIndirectWithPreDecrement) {
			Write<Word>(with, result >> 0);
			Prefetch();
			Write<Word>(with, result >> 16);
		} else {
			Prefetch();
			Write<Long>(with, result);
			Idle(4);
		}
	} else {
		Prefetch();
		Write<Size>(with, result);
	}
}

template<uint32_t Size> void MdCpu::instructionAND(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	uint32_t result = AND<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(from.mode == DataRegisterDirect || from.mode == Immediate) {
			Idle(4);
		} else {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionAND(DataRegister from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = AND<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionANDI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = AND<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

void MdCpu::instructionANDI_TO_CCR()
{
	uint32_t data = Extension<Word>();
	WriteCCR(ReadCCR() & data);
	Idle(8);
	Read<Word>(r.pc);
	Prefetch();
}

void MdCpu::instructionANDI_TO_SR()
{
	if(Supervisor()) {
		uint32_t data = Extension<Word>();
		WriteSR(ReadSR() & data);
		Idle(8);
		Read<Word>(r.pc);
		Prefetch();
	}
}

template<uint32_t Size> void MdCpu::instructionASL(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ASL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionASL(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ASL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionASL(EffectiveAddress with)
{
	uint32_t result = ASL<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionASR(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ASR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionASR(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ASR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionASR(EffectiveAddress with)
{
	uint32_t result = ASR<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

void MdCpu::instructionBCC(uint8_t test, uint8_t displacement)
{
	if(!Condition(test)) {
		Idle(4);
		if(!displacement) {
			Prefetch();
		}
	} else {
		Idle(2);
		int32_t offset = displacement ? (int8_t)displacement : (int16_t)Prefetched() - 2;
		r.pc -= 2;
		r.pc += offset;
		Prefetch();
	}
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionBCHG(DataRegister bit, EffectiveAddress with)
{
	uint32_t index = Read<Size>(bit) & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test ^= (1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 2 : 4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionBCHG(EffectiveAddress with)
{
	uint32_t index = Extension<Word>() & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test ^= (1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 2 : 4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionBCLR(DataRegister bit, EffectiveAddress with)
{
	uint32_t index = Read<Size>(bit) & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test &= ~(1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 4 : 6);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionBCLR(EffectiveAddress with)
{
	uint32_t index = Extension<Word>() & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test &= ~(1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 4 : 6);
		}
	}
}

void MdCpu::instructionBRA(uint8_t displacement)
{
	Idle(2);
	int32_t offset = displacement ? (int8_t)displacement : (int16_t)Prefetched() - 2;
	r.pc -= 2;
	r.pc += offset;
	Prefetch();
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionBSET(DataRegister bit, EffectiveAddress with)
{
	uint32_t index = Read<Size>(bit) & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test |= (1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 2 : 4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionBSET(EffectiveAddress with)
{
	uint32_t index = Extension<Word>() & (Bits<Size>() - 1);
	uint32_t test = Read<Size, Hold>(with);
	r.z = ((test >> index) & 1) == 0;
	test |= (1u << index);
	Prefetch();
	Write<Size>(with, test);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(index < 16 ? 2 : 4);
		}
	}
}

void MdCpu::instructionBSR(uint8_t displacement)
{
	Idle(2);
	int32_t offset = displacement ? (int8_t)displacement : (int16_t)Prefetched() - 2;
	r.pc -= 2;
	Push<Long>(r.pc);
	r.pc += offset;
	Prefetch();
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionBTST(DataRegister bit, EffectiveAddress with)
{
	uint32_t index = Read<Size>(bit) & (Bits<Size>() - 1);
	uint32_t test = Read<Size>(with);
	r.z = ((test >> index) & 1) == 0;
	Prefetch();
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(2);
		}
	}
	if constexpr(Size == Byte) {
		if(with.mode == Immediate) {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionBTST(EffectiveAddress with)
{
	uint32_t index = Extension<Word>() & (Bits<Size>() - 1);
	uint32_t test = Read<Size>(with);
	r.z = ((test >> index) & 1) == 0;
	Prefetch();
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(2);
		}
	}
}

void MdCpu::instructionCHK(DataRegister compare, EffectiveAddress maximum)
{
	uint32_t source = Read<Word>(compare);
	uint32_t target = Read<Word>(maximum);
	CMP<Word>(source, target);
	Idle(2);
	bool bound = r.n || r.v;
	CMP<Word>(0, source);
	Idle(2);

	if(bound) {
		Prefetched();
		return RaiseException(MdException::BoundsCheck, MdVector::BoundsCheck);
	}

	Idle(2);

	if(r.n) {
		Prefetched();
		return RaiseException(MdException::BoundsCheck, MdVector::BoundsCheck);
	}

	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionCLR(EffectiveAddress with)
{
	Read<Size, Hold>(with);
	Prefetch();
	Write<Size>(with, 0);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect || with.mode == AddressRegisterDirect) {
			Idle(2);
		}
	}
	r.c = 0;
	r.v = 0;
	r.z = 1;
	r.n = 0;
}

template<uint32_t Size> void MdCpu::instructionCMP(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	CMP<Size>(source, target);
	Prefetch();
	if constexpr(Size == Long) {
		Idle(2);
	}
}

template<uint32_t Size> void MdCpu::instructionCMPA(EffectiveAddress from, AddressRegister with)
{
	uint32_t source = Sign<Size>(Read<Size>(from));
	uint32_t target = Read<Long>(with);
	CMP<Long>(source, target);
	Prefetch();
	Idle(2);
}

template<uint32_t Size> void MdCpu::instructionCMPI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size>(with);
	CMP<Size>(source, target);
	Prefetch();
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionCMPM(EffectiveAddress from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	CMP<Size>(source, target);
	Prefetch();
}

void MdCpu::instructionDBCC(uint8_t test, DataRegister with)
{
	Idle(2);
	r.pc -= 2;
	if(!Condition(test)) {  // cc false
		int32_t disp = Sign<Word>(r.irc);
		// predict branch
		r.pc += disp;
		Prefetch();
		// decrement register
		uint16_t result = Read<Word>(with);
		Write<Word>(with, result - 1);
		if(result) {
			// branch taken
			Prefetch();
			return;
		} else {
			// branch not taken
			r.pc -= disp;
		}
	} else {  // cc true
		Idle(2);
		r.pc += 2;
	}
	Prefetch();
	Prefetch();
}

void MdCpu::instructionDIVS(EffectiveAddress from, DataRegister with)
{
	uint32_t dividend = Read<Long>(with), odividend = dividend;
	uint32_t divisor = Read<Word>(from) << 16, odivisor = divisor;

	if(divisor == 0) {
		Idle(4);
		Prefetched();
		return RaiseException(MdException::DivisionByZero, MdVector::DivisionByZero);
	}

	if(divisor >> 31) {
		divisor = -divisor;
	}

	if(dividend >> 31) {
		dividend = -dividend;
		Idle(2);
	}

	r.c = 0;
	if((r.v = dividend >= divisor)) {
		r.z = 0;
		r.n = 1;
		Idle(12);
		Prefetch();
		return;
	}

	uint16_t quotient = 0;
	bool carry = 0;
	uint32_t ticks = 12 + 8;
	for(uint32_t index = 0; index < 15; index++) {
		dividend = dividend << 1;
		quotient = quotient << 1 | carry;
		if((carry = dividend >= divisor)) {
			dividend -= divisor;
		}
		ticks += !carry ? 8 : 6;
	}
	quotient = quotient << 1 | carry;
	dividend = dividend << 1;
	if((carry = dividend >= divisor)) {
		dividend -= divisor;
	}
	quotient = quotient << 1 | carry;
	ticks += 4;

	if(odivisor >> 31) {
		ticks += 4;
		if(odividend >> 31) {
			if(quotient >> 15) {
				r.v = 1;
			}
			dividend = -dividend;
		} else {
			quotient = -quotient;
			if(quotient && !(quotient >> 15)) {
				r.v = 1;
			}
		}
	} else if(odividend >> 31) {
		ticks += 6;
		quotient = -quotient;
		if(quotient && !(quotient >> 15)) {
			r.v = 1;
		}
		dividend = -dividend;
	} else {
		ticks += 2;
		if(quotient >> 15) {
			r.v = 1;
		}
	}

	if(r.v) {
		r.z = 0;
		r.n = 1;
		Idle(ticks);
		Prefetch();
		return;
	}

	r.z = Clip<Word>(quotient) == 0;
	r.n = Sign<Word>(quotient) < 0;

	Idle(ticks);
	Write<Long>(with, (dividend & 0xffff0000) | (quotient & 0xffff));
	Prefetch();
}

void MdCpu::instructionDIVU(EffectiveAddress from, DataRegister with)
{
	uint32_t dividend = Read<Long>(with);
	uint32_t divisor = Read<Word>(from) << 16;

	if(divisor == 0) {
		Idle(4);
		Prefetched();
		return RaiseException(MdException::DivisionByZero, MdVector::DivisionByZero);
	}

	r.c = 0;
	if((r.v = dividend >= divisor)) {
		r.z = 0;
		r.n = 1;
		Idle(6);
		Prefetch();
		return;
	}

	uint32_t ticks = 6;
	uint16_t quotient = 0;
	bool carry = 0;
	bool force = dividend >> 31;
	dividend = dividend << 1;
	for(uint32_t index = 0; index < 15; index++) {
		if((carry = force || dividend >= divisor)) {
			dividend -= divisor;
		}
		ticks += !carry ? 8 : !force ? 6 : 4;
		force = dividend >> 31;
		dividend = dividend << 1;
		quotient = quotient << 1 | carry;
	}

	if((carry = force || dividend >= divisor)) {
		dividend -= divisor;
	}
	quotient = quotient << 1 | carry;
	r.z = Clip<Word>(quotient) == 0;
	r.n = Sign<Word>(quotient) < 0;

	Idle(ticks + 6);
	Write<Long>(with, (dividend & 0xffff0000) | (quotient & 0xffff));
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionEOR(DataRegister from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = EOR<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionEORI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = EOR<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

void MdCpu::instructionEORI_TO_CCR()
{
	uint32_t data = Extension<Word>();
	WriteCCR(ReadCCR() ^ data);
	Idle(8);
	Read<Word>(r.pc);
	Prefetch();
}

void MdCpu::instructionEORI_TO_SR()
{
	if(Supervisor()) {
		uint32_t data = Extension<Word>();
		WriteSR(ReadSR() ^ data);
		Idle(8);
		Read<Word>(r.pc);
		Prefetch();
	}
}

void MdCpu::instructionEXG(DataRegister x, DataRegister y)
{
	uint32_t z = Read<Long>(x);
	Write<Long>(x, Read<Long>(y));
	Write<Long>(y, z);
	Prefetch();
	Idle(2);
}

void MdCpu::instructionEXG(AddressRegister x, AddressRegister y)
{
	uint32_t z = Read<Long>(x);
	Prefetch();
	Write<Long>(x, Read<Long>(y));
	Write<Long>(y, z);
	Idle(2);
}

void MdCpu::instructionEXG(DataRegister x, AddressRegister y)
{
	uint32_t z = Read<Long>(x);
	Prefetch();
	Write<Long>(x, Read<Long>(y));
	Write<Long>(y, z);
	Idle(2);
}

template<uint32_t Size> void MdCpu::instructionEXT(DataRegister with)
{
	if constexpr(Size == Word) {
		int32_t result = (int8_t)Read<Byte>(with);
		Prefetch();
		Write<Word>(with, result);

		r.c = 0;
		r.v = 0;
		r.z = Clip<Word>(result) == 0;
		r.n = Sign<Word>(result) < 0;
	} else {
		int32_t result = (int16_t)Read<Word>(with);
		Prefetch();
		Write<Long>(with, result);

		r.c = 0;
		r.v = 0;
		r.z = Clip<Long>(result) == 0;
		r.n = Sign<Long>(result) < 0;
	}
}

void MdCpu::instructionILLEGAL(uint16_t code)
{
	if(((code >> 12) & 0xf) == 0xa) {
		return RaiseException(MdException::Illegal, MdVector::IllegalLineA);
	}
	if(((code >> 12) & 0xf) == 0xf) {
		return RaiseException(MdException::Illegal, MdVector::IllegalLineF);
	}
	return RaiseException(MdException::Illegal, MdVector::IllegalInstruction);
}

void MdCpu::instructionJMP(EffectiveAddress from)
{
	r.pc = Prefetched(from);
	Prefetch();
	Prefetch();
}

void MdCpu::instructionJSR(EffectiveAddress from)
{
	uint32_t ir = Prefetched(from);
	uint32_t pc = r.pc;
	r.pc = ir;
	Prefetch();
	Push<Long>(pc - 2);
	Prefetch();
}

void MdCpu::instructionLEA(EffectiveAddress from, AddressRegister to)
{
	Write<Long>(to, Fetch<Long>(from));
	if(from.mode == AddressRegisterIndirectWithIndex || from.mode == ProgramCounterIndirectWithIndex) {
		Idle(2);
	}
	Prefetch();
}

void MdCpu::instructionLINK(AddressRegister with)
{
	int32_t displacement = (int16_t)Extension<Word>();
	auto sp = AddressRegister{7};
	Push<Long>(Read<Long>(with));
	Write<Long>(with, Read<Long>(sp));
	Write<Long>(sp, Read<Long>(sp) + displacement);
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionLSL(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = LSL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionLSL(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = LSL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionLSL(EffectiveAddress with)
{
	uint32_t result = LSL<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionLSR(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = LSR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionLSR(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = LSR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionLSR(EffectiveAddress with)
{
	uint32_t result = LSR<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionMOVE(EffectiveAddress from, EffectiveAddress to)
{
	uint32_t data = Read<Size>(from);
	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(data) == 0;
	r.n = Sign<Size>(data) < 0;

	if(to.mode == AddressRegisterIndirectWithPreDecrement) {
		Prefetch();
		Write<Size>(to, data);
	} else {
		Write<Size>(to, data);
		Prefetch();
	}
}

template<uint32_t Size> void MdCpu::instructionMOVEA(EffectiveAddress from, AddressRegister to)
{
	uint32_t data = Sign<Size>(Read<Size>(from));
	Write<Long>(to, data);
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionMOVEM_TO_MEM(EffectiveAddress to)
{
	uint32_t list = Extension<Word>();
	uint32_t addr = Fetch<Long>(to);

	for(uint32_t n = 0; n < 16; n++) {
		if(!((list >> n) & 1)) {
			continue;
		}
		//pre-decrement mode traverses registers in reverse order {A7-A0, D7-D0}
		uint32_t index = to.mode == AddressRegisterIndirectWithPreDecrement ? 15 - n : n;

		if(to.mode == AddressRegisterIndirectWithPreDecrement) {
			addr -= Bytes<Size>();
		}
		uint32_t data = index < 8 ? Read<Size>(DataRegister{index}) : Read<Size>(AddressRegister{index});
		if(to.mode == AddressRegisterIndirectWithPreDecrement) {
			//pre-decrement mode writes longwords in reverse-word order (low word before high)
			Write<Size, Reverse>(addr, data);
		} else {
			Write<Size>(addr, data);
		}
		if(to.mode != AddressRegisterIndirectWithPreDecrement) {
			addr += Bytes<Size>();
		}
	}

	AddressRegister with{to.reg};
	if(to.mode == AddressRegisterIndirectWithPreDecrement) {
		Write<Long>(with, addr);
	}
	if(to.mode == AddressRegisterIndirectWithPostIncrement) {
		Write<Long>(with, addr);
	}
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionMOVEM_TO_REG(EffectiveAddress from)
{
	uint32_t list = Extension<Word>();
	uint32_t addr = Fetch<Long>(from);

	for(uint32_t n = 0; n < 16; n++) {
		if(!((list >> n) & 1)) {
			continue;
		}
		uint32_t index = from.mode == AddressRegisterIndirectWithPreDecrement ? 15 - n : n;

		if(from.mode == AddressRegisterIndirectWithPreDecrement) {
			addr -= Bytes<Size>();
		}
		uint32_t data = Read<Size>(addr);
		data = Sign<Size>(data);
		index < 8 ? Write<Long>(DataRegister{index}, data) : Write<Long>(AddressRegister{index}, data);
		if(from.mode != AddressRegisterIndirectWithPreDecrement) {
			addr += Bytes<Size>();
		}
	}

	//spurious extra word read cycle exclusive to MOVEM memory->register
	if(from.mode == AddressRegisterIndirectWithPreDecrement) {
		addr -= 2;
	}
	Read<Word>(addr);

	AddressRegister with{from.reg};
	if(from.mode == AddressRegisterIndirectWithPreDecrement) {
		Write<Long>(with, addr);
	}
	if(from.mode == AddressRegisterIndirectWithPostIncrement) {
		Write<Long>(with, addr);
	}
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionMOVEP(DataRegister from, EffectiveAddress to)
{
	uint32_t address = Fetch<Size>(to);
	uint32_t data = Read<Long>(from);
	uint32_t shift = Bits<Size>();
	for(uint32_t i = 0; i < Bytes<Size>(); i++) {
		shift -= 8;
		Write<Byte>(address, data >> shift);
		address += 2;
	}
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionMOVEP(EffectiveAddress from, DataRegister to)
{
	uint32_t address = Fetch<Size>(from);
	uint32_t data = Read<Long>(to);
	uint32_t shift = Bits<Size>();
	for(uint32_t i = 0; i < Bytes<Size>(); i++) {
		shift -= 8;
		data &= ~(0xffu << shift);
		data |= Read<Byte>(address) << shift;
		address += 2;
	}
	Write<Long>(to, data);
	Prefetch();
}

void MdCpu::instructionMOVEQ(uint8_t immediate, DataRegister to)
{
	Write<Long>(to, Sign<Byte>(immediate));

	r.c = 0;
	r.v = 0;
	r.z = Clip<Byte>(immediate) == 0;
	r.n = Sign<Byte>(immediate) < 0;
	Prefetch();
}

void MdCpu::instructionMOVE_FROM_SR(EffectiveAddress to)
{
	uint32_t data = ReadSR();
	Read<Word, Hold>(to);
	Prefetch();
	Write<Word>(to, data);
	if(to.mode == DataRegisterDirect) {
		Idle(2);
	}
}

void MdCpu::instructionMOVE_TO_CCR(EffectiveAddress from)
{
	uint32_t data = Read<Word>(from);
	Idle(4);
	WriteCCR(data);
	Idle(4);
	Prefetch();
}

void MdCpu::instructionMOVE_TO_SR(EffectiveAddress from)
{
	if(Supervisor()) {
		uint32_t data = Read<Word>(from);
		Idle(4);
		WriteSR(data);
		Idle(4);
		Prefetch();
	}
}

void MdCpu::instructionMOVE_FROM_USP(AddressRegister to)
{
	if(Supervisor()) {
		Write<Long>(to, r.sp);
		Prefetch();
	}
}

void MdCpu::instructionMOVE_TO_USP(AddressRegister from)
{
	if(Supervisor()) {
		r.sp = Read<Long>(from);
		Prefetch();
	}
}

void MdCpu::instructionMULS(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Word>(from);
	uint32_t target = Read<Word>(with);
	int32_t result = (int16_t)source * (int16_t)target;
	Prefetch();
	//+2 cycles per 0<>1 bit transition
	uint32_t cycles = PopCount((uint16_t)((source << 1) ^ source));
	Idle(34 + cycles * 2);
	Write<Long>(with, result);

	r.c = 0;
	r.v = 0;
	r.z = Clip<Long>(result) == 0;
	r.n = Sign<Long>(result) < 0;
}

void MdCpu::instructionMULU(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Word>(from);
	uint32_t target = Read<Word>(with);
	uint32_t result = source * target;
	Prefetch();
	//+2 cycles per bit set
	uint32_t cycles = PopCount(source);
	Idle(34 + cycles * 2);
	Write<Long>(with, result);

	r.c = 0;
	r.v = 0;
	r.z = Clip<Long>(result) == 0;
	r.n = Sign<Long>(result) < 0;
}

void MdCpu::instructionNBCD(EffectiveAddress with)
{
	uint32_t source = Read<Byte, Hold>(with);
	uint32_t target = 0u;
	uint32_t result = target - source - r.x;
	bool c = false;
	bool v = false;

	const bool adjustLo = (target ^ source ^ result) & 0x10;
	const bool adjustHi = result & 0x100;

	if(adjustLo) {
		uint32_t previous = result;
		result -= 0x06;
		c = ((~previous & 0x80) & (result & 0x80)) != 0;
		if((previous & 0x80) & (~result & 0x80)) {
			v = true;
		}
	}

	if(adjustHi) {
		uint32_t previous = result;
		result -= 0x60;
		c = true;
		if((previous & 0x80) & (~result & 0x80)) {
			v = true;
		}
	}

	Prefetch();
	Write<Byte>(with, result);
	if(with.mode == DataRegisterDirect || with.mode == AddressRegisterDirect) {
		Idle(2);
	}

	r.c = c;
	r.v = v;
	r.z = Clip<Byte>(result) ? 0 : r.z;
	r.n = Sign<Byte>(result) < 0;
	r.x = r.c;
}

template<uint32_t Size> void MdCpu::instructionNEG(EffectiveAddress with)
{
	uint32_t result = SUB<Size>(Read<Size, Hold>(with), 0);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect || with.mode == AddressRegisterDirect) {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionNEGX(EffectiveAddress with)
{
	uint32_t result = SUB<Size, Extend>(Read<Size, Hold>(with), 0);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect || with.mode == AddressRegisterDirect) {
			Idle(2);
		}
	}
}

void MdCpu::instructionNOP()
{
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionNOT(EffectiveAddress with)
{
	uint32_t result = ~Read<Size, Hold>(with);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect || with.mode == AddressRegisterDirect) {
			Idle(2);
		}
	}

	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
}

template<uint32_t Size> void MdCpu::instructionOR(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	uint32_t result = OR<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(from.mode == DataRegisterDirect || from.mode == Immediate) {
			Idle(4);
		} else {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionOR(DataRegister from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = OR<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionORI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = OR<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

void MdCpu::instructionORI_TO_CCR()
{
	uint32_t data = Extension<Word>();
	WriteCCR(ReadCCR() | data);
	Idle(8);
	Read<Word>(r.pc);
	Prefetch();
}

void MdCpu::instructionORI_TO_SR()
{
	if(Supervisor()) {
		uint32_t data = Extension<Word>();
		WriteSR(ReadSR() | data);
		Idle(8);
		Read<Word>(r.pc);
		Prefetch();
	}
}

void MdCpu::instructionPEA(EffectiveAddress from)
{
	uint32_t data = Fetch<Long>(from);
	if(from.mode == AddressRegisterIndirectWithIndex || from.mode == ProgramCounterIndirectWithIndex) {
		Idle(2);
	}
	if(from.mode == AbsoluteShortIndirect || from.mode == AbsoluteLongIndirect) {
		Push<Long>(data);
		Prefetch();
	} else {
		Prefetch();
		Push<Long>(data);
	}
}

void MdCpu::instructionRESET()
{
	if(Supervisor()) {
		r.reset = 1;
		Idle(128);
		r.reset = 0;
		Prefetch();
	}
}

template<uint32_t Size> void MdCpu::instructionROL(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROL(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionROL(EffectiveAddress with)
{
	uint32_t result = ROL<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROR(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROR(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionROR(EffectiveAddress with)
{
	uint32_t result = ROR<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROXL(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROXL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROXL(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROXL<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionROXL(EffectiveAddress with)
{
	uint32_t result = ROXL<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROXR(uint8_t count, DataRegister with)
{
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROXR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionROXR(DataRegister from, DataRegister with)
{
	uint32_t count = Read<Long>(from) & 63;
	Prefetch();
	Idle((Size != Long ? 2 : 4) + count * 2);
	uint32_t result = ROXR<Size>(Read<Size>(with), count);
	Write<Size>(with, result);
}

void MdCpu::instructionROXR(EffectiveAddress with)
{
	uint32_t result = ROXR<Word>(Read<Word, Hold>(with), 1);
	Prefetch();
	Write<Word>(with, result);
}

void MdCpu::instructionRTE()
{
	if(Supervisor()) {
		uint32_t sr = Pop<Word>();
		r.pc = Pop<Long>();
		WriteSR(sr);
		Prefetch();
		Prefetch();
	}
}

void MdCpu::instructionRTR()
{
	WriteCCR(Pop<Word>());
	r.pc = Pop<Long>();
	Prefetch();
	Prefetch();
}

void MdCpu::instructionRTS()
{
	r.pc = Pop<Long>();
	Prefetch();
	Prefetch();
}

void MdCpu::instructionSBCD(EffectiveAddress from, EffectiveAddress with)
{
	uint32_t source = Read<Byte>(from);
	uint32_t target = Read<Byte, Hold, Fast>(with);
	uint32_t result = target - source - r.x;
	bool c = false;
	bool v = false;

	const bool adjustLo = (target ^ source ^ result) & 0x10;
	const bool adjustHi = result & 0x100;

	if(adjustLo) {
		uint32_t previous = result;
		result -= 0x06;
		c = ((~previous & 0x80) & (result & 0x80)) != 0;
		if((previous & 0x80) & (~result & 0x80)) {
			v = true;
		}
	}

	if(adjustHi) {
		uint32_t previous = result;
		result -= 0x60;
		c = true;
		if((previous & 0x80) & (~result & 0x80)) {
			v = true;
		}
	}

	Prefetch();
	Write<Byte>(with, result);
	if(with.mode == DataRegisterDirect) {
		Idle(2);
	}

	r.c = c;
	r.v = v;
	r.z = Clip<Byte>(result) ? 0 : r.z;
	r.n = Sign<Byte>(result) < 0;
	r.x = r.c;
}

void MdCpu::instructionSCC(uint8_t test, EffectiveAddress to)
{
	Read<Byte, Hold>(to);
	Prefetch();
	if(!Condition(test)) {
		Write<Byte>(to, 0);
	} else {
		Write<Byte>(to, ~0u);
		if(to.mode == DataRegisterDirect) {
			Idle(2);
		}
	}
}

void MdCpu::instructionSTOP()
{
	if(Supervisor()) {
		//The immediate SR value is already sitting in the prefetch queue (irc). Real hardware
		//loads it, halts, and burns 4 internal cycles - it does NOT refill the prefetch queue
		//while stopped (a single 'n' transaction in the SingleStepTests). This differs from
		//ares, whose instructionSTOP does an extra extension()+prefetch() (8 cycles), which does
		//not match the hardware-derived test vectors; corrected here.
		WriteSR(r.irc);
		r.stop = true;
		Idle(4);
	}
}

template<uint32_t Size> void MdCpu::instructionSUB(EffectiveAddress from, DataRegister with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size>(with);
	uint32_t result = SUB<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(from.mode == DataRegisterDirect || from.mode == AddressRegisterDirect || from.mode == Immediate) {
			Idle(4);
		} else {
			Idle(2);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionSUB(DataRegister from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = SUB<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
}

template<uint32_t Size> void MdCpu::instructionSUBA(EffectiveAddress from, AddressRegister to)
{
	uint32_t source = Sign<Size>(Read<Size>(from));
	uint32_t target = Read<Long>(to);
	Prefetch();
	Write<Long>(to, target - source);
	if(Size != Long || from.mode == DataRegisterDirect || from.mode == AddressRegisterDirect || from.mode == Immediate) {
		Idle(4);
	} else {
		Idle(2);
	}
}

template<uint32_t Size> void MdCpu::instructionSUBI(EffectiveAddress with)
{
	uint32_t source = Extension<Size>();
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = SUB<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

template<uint32_t Size> void MdCpu::instructionSUBQ(uint8_t immediate, EffectiveAddress with)
{
	uint32_t source = immediate;
	uint32_t target = Read<Size, Hold>(with);
	uint32_t result = SUB<Size>(source, target);
	Prefetch();
	Write<Size>(with, result);
	if constexpr(Size == Long) {
		if(with.mode == DataRegisterDirect) {
			Idle(4);
		}
	}
}

//Size is ignored: always uses Long
template<uint32_t Size> void MdCpu::instructionSUBQ(uint8_t immediate, AddressRegister with)
{
	uint32_t result = Read<Long>(with) - immediate;
	Prefetch();
	Write<Long>(with, result);
	Idle(4);
}

template<uint32_t Size> void MdCpu::instructionSUBX(EffectiveAddress from, EffectiveAddress with)
{
	uint32_t source = Read<Size>(from);
	uint32_t target = Read<Size, Hold, Fast>(with);
	uint32_t result = SUB<Size, Extend>(source, target);
	if constexpr(Size == Long) {
		if(with.mode == AddressRegisterIndirectWithPreDecrement) {
			Write<Word>(with, result >> 0);
			Prefetch();
			Write<Word>(with, result >> 16);
		} else {
			Prefetch();
			Write<Long>(with, result);
			Idle(4);
		}
	} else {
		Prefetch();
		Write<Size>(with, result);
	}
}

void MdCpu::instructionSWAP(DataRegister with)
{
	uint32_t result = Read<Long>(with);
	result = result >> 16 | result << 16;
	Write<Long>(with, result);

	r.c = 0;
	r.v = 0;
	r.z = Clip<Long>(result) == 0;
	r.n = Sign<Long>(result) < 0;
	Prefetch();
}

void MdCpu::instructionTAS(EffectiveAddress with)
{
	uint32_t data;

	if(Lockable() || with.mode == DataRegisterDirect) {
		data = Read<Byte, Hold>(with);
		if(with.mode != DataRegisterDirect) {
			Idle(2);
		}
		Write<Byte>(with, data | 0x80);
		Prefetch();
	} else {
		//Mega Drive models 1&2 have a bug that prevents TAS write from taking effect
		//this bugged behavior is required for certain software to function correctly
		data = Read<Byte>(with);
		Idle(2 + 4);  // 2 idle + 4 write (skipped)
		Prefetch();
	}

	r.c = 0;
	r.v = 0;
	r.z = Clip<Byte>(data) == 0;
	r.n = Sign<Byte>(data) < 0;
}

void MdCpu::instructionTRAP(uint8_t vector)
{
	Prefetched();
	return RaiseException(MdException::Trap, 32 + vector, r.i);
}

void MdCpu::instructionTRAPV()
{
	if(r.v) {
		Prefetched();
		return RaiseException(MdException::Overflow, MdVector::Overflow);
	}
	Prefetch();
}

template<uint32_t Size> void MdCpu::instructionTST(EffectiveAddress from)
{
	uint32_t data = Read<Size>(from);
	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(data) == 0;
	r.n = Sign<Size>(data) < 0;
	Prefetch();
}

void MdCpu::instructionUNLK(AddressRegister with)
{
	auto sp = AddressRegister{7};
	Write<Long>(sp, Read<Long>(with));
	Write<Long>(with, Pop<Long>());
	Prefetch();
}

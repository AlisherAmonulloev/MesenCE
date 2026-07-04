// Condition-code testing and the ALU algorithms (ADD/SUB/AND/OR/EOR/CMP/shifts/rotates).
// Ported from ares' conditions.cpp and algorithms.cpp.
// Included by MdCpu.cpp - not compiled standalone.

bool MdCpu::Condition(uint8_t condition)
{
	switch(condition & 0x0f) {
		case 0: return true;             //T
		case 1: return false;            //F
		case 2: return !r.c && !r.z;     //HI
		case 3: return r.c || r.z;       //LS
		case 4: return !r.c;             //CC,HS
		case 5: return r.c;              //CS,LO
		case 6: return !r.z;             //NE
		case 7: return r.z;              //EQ
		case 8: return !r.v;             //VC
		case 9: return r.v;              //VS
		case 10: return !r.n;            //PL
		case 11: return r.n;             //MI
		case 12: return r.n == r.v;      //GE
		case 13: return r.n != r.v;      //LT
		case 14: return r.n == r.v && !r.z;  //GT
		case 15: return r.n != r.v || r.z;   //LE
	}
	return false;
}

template<uint32_t Size, bool ExtendV> uint32_t MdCpu::ADD(uint32_t source, uint32_t target)
{
	target = Clip<Size>(target);
	source = Clip<Size>(source);
	uint32_t result = target + source + (ExtendV ? (uint32_t)r.x : 0);
	uint32_t carries = target ^ source ^ result;
	uint32_t overflow = (target ^ result) & (source ^ result);

	r.c = (carries ^ overflow) & Msb<Size>();
	r.v = overflow & Msb<Size>();
	r.z = Clip<Size>(result) ? 0 : (ExtendV ? r.z : 1);
	r.n = Sign<Size>(result) < 0;
	r.x = r.c;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::AND(uint32_t source, uint32_t target)
{
	uint32_t result = target & source;

	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ASL(uint32_t result, uint32_t shift)
{
	bool carry = false;
	uint32_t overflow = 0;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Msb<Size>();
		uint32_t before = result;
		result <<= 1;
		overflow |= before ^ result;
	}

	r.c = carry;
	r.v = Sign<Size>(overflow) < 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	if(shift) {
		r.x = r.c;
	}

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ASR(uint32_t result, uint32_t shift)
{
	bool carry = false;
	uint32_t overflow = 0;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Lsb<Size>();
		uint32_t before = result;
		result = Sign<Size>(result) >> 1;
		overflow |= before ^ result;
	}

	r.c = carry;
	r.v = Sign<Size>(overflow) < 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	if(shift) {
		r.x = r.c;
	}

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::CMP(uint32_t source, uint32_t target)
{
	target = Clip<Size>(target);
	source = Clip<Size>(source);
	uint32_t result = target - source;
	uint32_t carries = target ^ source ^ result;
	uint32_t overflow = (target ^ result) & (source ^ target);

	r.c = (carries ^ overflow) & Msb<Size>();
	r.v = overflow & Msb<Size>();
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::EOR(uint32_t source, uint32_t target)
{
	uint32_t result = target ^ source;

	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::LSL(uint32_t result, uint32_t shift)
{
	bool carry = false;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Msb<Size>();
		result <<= 1;
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	if(shift) {
		r.x = r.c;
	}

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::LSR(uint32_t result, uint32_t shift)
{
	bool carry = false;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Lsb<Size>();
		result >>= 1;
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	if(shift) {
		r.x = r.c;
	}

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::OR(uint32_t source, uint32_t target)
{
	uint32_t result = target | source;

	r.c = 0;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ROL(uint32_t result, uint32_t shift)
{
	bool carry = false;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Msb<Size>();
		result = result << 1 | carry;
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ROR(uint32_t result, uint32_t shift)
{
	bool carry = false;
	for(uint32_t i = 0; i < shift; i++) {
		carry = result & Lsb<Size>();
		result >>= 1;
		if(carry) {
			result |= Msb<Size>();
		}
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ROXL(uint32_t result, uint32_t shift)
{
	bool carry = r.x;
	for(uint32_t i = 0; i < shift; i++) {
		bool extend = carry;
		carry = result & Msb<Size>();
		result = result << 1 | extend;
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	r.x = r.c;

	return Clip<Size>(result);
}

template<uint32_t Size> uint32_t MdCpu::ROXR(uint32_t result, uint32_t shift)
{
	bool carry = r.x;
	for(uint32_t i = 0; i < shift; i++) {
		bool extend = carry;
		carry = result & Lsb<Size>();
		result >>= 1;
		if(extend) {
			result |= Msb<Size>();
		}
	}

	r.c = carry;
	r.v = 0;
	r.z = Clip<Size>(result) == 0;
	r.n = Sign<Size>(result) < 0;
	r.x = r.c;

	return Clip<Size>(result);
}

template<uint32_t Size, bool ExtendV> uint32_t MdCpu::SUB(uint32_t source, uint32_t target)
{
	target = Clip<Size>(target);
	source = Clip<Size>(source);
	uint32_t result = target - source - (ExtendV ? (uint32_t)r.x : 0);
	uint32_t carries = target ^ source ^ result;
	uint32_t overflow = (target ^ result) & (source ^ target);

	r.c = (carries ^ overflow) & Msb<Size>();
	r.v = overflow & Msb<Size>();
	r.z = Clip<Size>(result) ? 0 : (ExtendV ? r.z : 1);
	r.n = Sign<Size>(result) < 0;
	r.x = r.c;

	return result;
}

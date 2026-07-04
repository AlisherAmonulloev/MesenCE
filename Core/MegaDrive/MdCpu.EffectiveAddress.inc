// Register access, CCR/SR, sized bus reads/writes, prefetch, stack, and effective-address
// calculation. Ported from ares' registers.cpp, memory.cpp and effective-address.cpp.
// Included by MdCpu.cpp - not compiled standalone.
//
// Bus addresses are masked to 24 bits (A1-A23) to match ares' n24 bus parameter.

// -------- data/address register access --------

template<uint32_t Size> uint32_t MdCpu::Read(DataRegister reg)
{
	if constexpr(Size == Byte) { return (uint8_t)r.d[reg.number]; }
	if constexpr(Size == Word) { return (uint16_t)r.d[reg.number]; }
	return r.d[reg.number];
}

template<uint32_t Size> void MdCpu::Write(DataRegister reg, uint32_t data)
{
	if constexpr(Size == Byte) { r.d[reg.number] = (r.d[reg.number] & ~0xffu) | (data & 0xff); }
	if constexpr(Size == Word) { r.d[reg.number] = (r.d[reg.number] & ~0xffffu) | (data & 0xffff); }
	if constexpr(Size == Long) { r.d[reg.number] = data; }
}

template<uint32_t Size> uint32_t MdCpu::Read(AddressRegister reg)
{
	if constexpr(Size == Byte) { return (uint32_t)(int8_t)r.a[reg.number]; }
	if constexpr(Size == Word) { return (uint32_t)(int16_t)r.a[reg.number]; }
	return r.a[reg.number];
}

template<uint32_t Size> void MdCpu::Write(AddressRegister reg, uint32_t data)
{
	if constexpr(Size == Byte) { r.a[reg.number] = (uint32_t)(int8_t)data; }
	if constexpr(Size == Word) { r.a[reg.number] = (uint32_t)(int16_t)data; }
	if constexpr(Size == Long) { r.a[reg.number] = data; }
}

// CCR/SR unused bits cannot be set; always read out as 0

uint8_t MdCpu::ReadCCR()
{
	return (r.c << 0) | (r.v << 1) | (r.z << 2) | (r.n << 3) | (r.x << 4);
}

uint16_t MdCpu::ReadSR()
{
	return (r.c << 0) | (r.v << 1) | (r.z << 2) | (r.n << 3) | (r.x << 4) | (r.i << 8) | (r.s << 13) | (r.t << 15);
}

void MdCpu::WriteCCR(uint8_t ccr)
{
	r.c = (ccr >> 0) & 1;
	r.v = (ccr >> 1) & 1;
	r.z = (ccr >> 2) & 1;
	r.n = (ccr >> 3) & 1;
	r.x = (ccr >> 4) & 1;
}

void MdCpu::WriteSR(uint16_t sr)
{
	WriteCCR((uint8_t)sr);

	//when entering or exiting supervisor mode; swap SSP and USP into A7
	if(r.s != (bool)((sr >> 13) & 1)) {
		std::swap(r.a[7], r.sp);
	}

	r.i = (sr >> 8) & 7;
	r.s = (sr >> 13) & 1;
	r.t = (sr >> 15) & 1;
}

// -------- sized bus access --------
// upper = /UDS (A0=0, D8-D15); lower = /LDS (A0=1, D0-D7)

template<uint32_t Size> uint32_t MdCpu::Read(uint32_t address)
{
	if constexpr(Size == Byte) {
		Wait(4);
		if(address & 1) {
			return Read(false, true, (address & ~1u) & 0xffffff) & 0xff;  /* /LDS */
		} else {
			return (Read(true, false, (address & ~1u) & 0xffffff) >> 8) & 0xff;  /* /UDS */
		}
	}
	if constexpr(Size == Word) {
		Wait(4);
		return Read(true, true, (address & ~1u) & 0xffffff);
	}
	if constexpr(Size == Long) {
		Wait(4);
		uint32_t data = (uint32_t)Read(true, true, ((address + 0) & ~1u) & 0xffffff) << 16;
		Wait(4);
		return data | Read(true, true, ((address + 2) & ~1u) & 0xffffff);
	}
}

template<uint32_t Size, bool Order> void MdCpu::Write(uint32_t address, uint32_t data)
{
	if constexpr(Size == Byte) {
		Wait(4);
		if(address & 1) {
			Write(false, true, (address & ~1u) & 0xffffff, (uint16_t)((data << 8) | (uint8_t)data));  /* /LDS */
		} else {
			Write(true, false, (address & ~1u) & 0xffffff, (uint16_t)((data << 8) | (uint8_t)data));  /* /UDS */
		}
		return;
	}
	if constexpr(Size == Word) {
		Wait(4);
		Write(true, true, (address & ~1u) & 0xffffff, (uint16_t)data);
		return;
	}
	if constexpr(Size == Long) {
		if constexpr(!Order) {
			Wait(4);
			Write(true, true, ((address + 0) & ~1u) & 0xffffff, (uint16_t)(data >> 16));
			Wait(4);
			Write(true, true, ((address + 2) & ~1u) & 0xffffff, (uint16_t)(data >> 0));
		} else {
			Wait(4);
			Write(true, true, ((address + 2) & ~1u) & 0xffffff, (uint16_t)(data >> 0));
			Wait(4);
			Write(true, true, ((address + 0) & ~1u) & 0xffffff, (uint16_t)(data >> 16));
		}
	}
}

template<uint32_t Size> uint32_t MdCpu::Extension()
{
	if constexpr(Size == Byte) {
		Wait(4);
		r.ir = r.irc;
		r.irc = Read(true, true, (r.pc & ~1u) & 0xffffff);
		r.pc += 2;
		return (uint8_t)r.ir;
	}
	if constexpr(Size == Word) {
		Wait(4);
		r.ir = r.irc;
		r.irc = Read(true, true, (r.pc & ~1u) & 0xffffff);
		r.pc += 2;
		return r.ir;
	}
	if constexpr(Size == Long) {
		uint32_t hi = Extension<Word>();
		uint32_t lo = Extension<Word>();
		return hi << 16 | lo << 0;
	}
}

uint16_t MdCpu::Prefetch()
{
	Wait(4);
	r.ir = r.irc;
	r.irc = Read(true, true, (r.pc & ~1u) & 0xffffff);
	r.pc += 2;
	return r.ir;
}

//take the prefetched value without reloading the prefetch (used by JMP/JSR)
uint16_t MdCpu::Prefetched()
{
	r.ir = r.irc;
	r.irc = 0x0000;
	r.pc += 2;
	return r.ir;
}

template<uint32_t Size> uint32_t MdCpu::Pop()
{
	uint32_t data = Read<Size>(r.a[7]);
	r.a[7] += Bytes<Size>();
	return data;
}

template<uint32_t Size> void MdCpu::Push(uint32_t data)
{
	r.a[7] -= Bytes<Size>();
	Write<Size, Reverse>(r.a[7], data);
}

// -------- effective address --------

//used by JMP and JSR: as PC is guaranteed to change, avoid unnecessary prefetches
uint32_t MdCpu::Prefetched(EffectiveAddress& ea)
{
	if(ea.valid) {
		return ea.address;
	}
	ea.valid = true;

	switch(ea.mode) {
		case AddressRegisterIndirect: {
			return ea.address = r.a[ea.reg];
		}

		case AddressRegisterIndirectWithDisplacement: {
			Idle(2);
			return ea.address = r.a[ea.reg] + (int16_t)Prefetched();
		}

		case AddressRegisterIndirectWithIndex: {
			Idle(6);
			uint16_t extension = Prefetched();
			uint32_t index = extension & 0x8000 ? r.a[extension >> 12 & 7] : r.d[extension >> 12 & 7];
			if(!(extension & 0x800)) {
				index = (uint32_t)(int16_t)index;
			}
			return ea.address = r.a[ea.reg] + index + (int8_t)extension;
		}

		case AbsoluteShortIndirect: {
			Idle(2);
			return ea.address = (uint32_t)(int16_t)Prefetched();
		}

		case AbsoluteLongIndirect: {
			uint32_t hi = Prefetch();
			uint32_t lo = Prefetched();
			return ea.address = hi << 16 | lo << 0;
		}

		case ProgramCounterIndirectWithDisplacement: {
			Idle(2);
			uint32_t base = r.pc - 2;
			return ea.address = base + (int16_t)Prefetched();
		}

		case ProgramCounterIndirectWithIndex: {
			Idle(6);
			uint32_t base = r.pc - 2;
			uint16_t extension = Prefetched();
			uint32_t index = extension & 0x8000 ? r.a[extension >> 12 & 7] : r.d[extension >> 12 & 7];
			if(!(extension & 0x800)) {
				index = (uint32_t)(int16_t)index;
			}
			return ea.address = base + index + (int8_t)extension;
		}
	}

	return ea.address = 0;  //should never occur
}

template<uint32_t Size> uint32_t MdCpu::Fetch(EffectiveAddress& ea)
{
	if(ea.valid) {
		return ea.address;
	}
	ea.valid = true;

	switch(ea.mode) {
		case DataRegisterDirect: {
			return ea.address = Read(DataRegister{ea.reg});
		}

		case AddressRegisterDirect: {
			return ea.address = Read(AddressRegister{ea.reg});
		}

		case AddressRegisterIndirect: {
			return ea.address = Read(AddressRegister{ea.reg});
		}

		case AddressRegisterIndirectWithPostIncrement: {
			return ea.address = Read(AddressRegister{ea.reg});
		}

		case AddressRegisterIndirectWithPreDecrement: {
			return ea.address = Read(AddressRegister{ea.reg});
		}

		case AddressRegisterIndirectWithDisplacement: {
			return ea.address = Read(AddressRegister{ea.reg}) + (int16_t)Extension<Word>();
		}

		case AddressRegisterIndirectWithIndex: {
			Idle(2);
			uint32_t data = Extension<Word>();
			uint32_t index = data & 0x8000
				? Read(AddressRegister{data >> 12})
				: Read(DataRegister{data >> 12});
			if(!(data & 0x800)) {
				index = (uint32_t)(int16_t)index;
			}
			return ea.address = Read(AddressRegister{ea.reg}) + index + (int8_t)data;
		}

		case AbsoluteShortIndirect: {
			return ea.address = (uint32_t)(int16_t)Extension<Word>();
		}

		case AbsoluteLongIndirect: {
			return ea.address = Extension<Long>();
		}

		case ProgramCounterIndirectWithDisplacement: {
			uint32_t base = r.pc - 2;
			return ea.address = base + (int16_t)Extension<Word>();
		}

		case ProgramCounterIndirectWithIndex: {
			Idle(2);
			uint32_t base = r.pc - 2;
			uint32_t data = Extension<Word>();
			uint32_t index = data & 0x8000
				? Read(AddressRegister{data >> 12})
				: Read(DataRegister{data >> 12});
			if(!(data & 0x800)) {
				index = (uint32_t)(int16_t)index;
			}
			return ea.address = base + index + (int8_t)data;
		}

		case Immediate: {
			return ea.address = Extension<Size>();
		}
	}

	return ea.address = 0;  //should never occur
}

template<uint32_t Size, bool HoldV, bool FastV> uint32_t MdCpu::Read(EffectiveAddress& ea)
{
	Fetch<Size>(ea);

	switch(ea.mode) {
		case DataRegisterDirect: {
			return Clip<Size>(ea.address);
		}

		case AddressRegisterDirect: {
			return Sign<Size>(ea.address);
		}

		case AddressRegisterIndirect: {
			return Read<Size>(ea.address);
		}

		case AddressRegisterIndirectWithPostIncrement: {
			uint32_t address = ea.address + (ea.reg == 7 && Size == Byte ? Bytes<Word>() : Bytes<Size>());
			uint32_t data = Read<Size>(ea.address);
			if(!HoldV) {
				ea.address = address;
				Write(AddressRegister{ea.reg}, address);
			}
			return data;
		}

		case AddressRegisterIndirectWithPreDecrement: {
			if(!FastV) {
				Idle(2);
			}
			uint32_t address = ea.address - (ea.reg == 7 && Size == Byte ? Bytes<Word>() : Bytes<Size>());
			uint32_t data = Read<Size>(address);
			if(!HoldV) {
				ea.address = address;
				Write(AddressRegister{ea.reg}, address);
			}
			return data;
		}

		case AddressRegisterIndirectWithDisplacement: {
			return Read<Size>(ea.address);
		}

		case AddressRegisterIndirectWithIndex: {
			return Read<Size>(ea.address);
		}

		case AbsoluteShortIndirect: {
			return Read<Size>(ea.address);
		}

		case AbsoluteLongIndirect: {
			return Read<Size>(ea.address);
		}

		case ProgramCounterIndirectWithDisplacement: {
			return Read<Size>(ea.address);
		}

		case ProgramCounterIndirectWithIndex: {
			return Read<Size>(ea.address);
		}

		case Immediate: {
			return Clip<Size>(ea.address);
		}
	}

	return 0;
}

template<uint32_t Size, bool HoldV> void MdCpu::Write(EffectiveAddress& ea, uint32_t data)
{
	Fetch<Size>(ea);

	switch(ea.mode) {
		case DataRegisterDirect: {
			return Write<Size>(DataRegister{ea.reg}, data);
		}

		case AddressRegisterDirect: {
			return Write<Size>(AddressRegister{ea.reg}, data);
		}

		case AddressRegisterIndirect: {
			return Write<Size>(ea.address, data);
		}

		case AddressRegisterIndirectWithPostIncrement: {
			uint32_t address = ea.address + (ea.reg == 7 && Size == Byte ? Bytes<Word>() : Bytes<Size>());
			Write<Size>(ea.address, data);
			if(!HoldV) {
				ea.address = address;
				Write(AddressRegister{ea.reg}, address);
			}
			return;
		}

		case AddressRegisterIndirectWithPreDecrement: {
			uint32_t address = ea.address - (ea.reg == 7 && Size == Byte ? Bytes<Word>() : Bytes<Size>());
			Write<Size, Reverse>(address, data);
			if(!HoldV) {
				ea.address = address;
				Write(AddressRegister{ea.reg}, address);
			}
			return;
		}

		case AddressRegisterIndirectWithDisplacement: {
			return Write<Size>(ea.address, data);
		}

		case AddressRegisterIndirectWithIndex: {
			return Write<Size>(ea.address, data);
		}

		case AbsoluteShortIndirect: {
			return Write<Size>(ea.address, data);
		}

		case AbsoluteLongIndirect: {
			return Write<Size>(ea.address, data);
		}

		case ProgramCounterIndirectWithDisplacement: {
			return Write<Size>(ea.address, data);
		}

		case ProgramCounterIndirectWithIndex: {
			return Write<Size>(ea.address, data);
		}

		case Immediate: {
			return;
		}
	}
}

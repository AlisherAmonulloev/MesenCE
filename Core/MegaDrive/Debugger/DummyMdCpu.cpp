#include "pch.h"
#include "MegaDrive/Debugger/DummyMdCpu.h"
#include "MegaDrive/MdMemoryManager.h"
#include "Shared/MemoryOperationType.h"
#include "Shared/MemoryType.h"

void DummyMdCpu::Init(MdMemoryManager* memoryManager)
{
	_memoryManager = memoryManager;
	PowerOn();
}

void DummyMdCpu::SetDummyState(MdCpu::Registers& state)
{
	_memOpCounter = 0;
	r = state;
	r.stop = false;
	r.reset = false;
}

void DummyMdCpu::Exec()
{
	Instruction();
}

uint32_t DummyMdCpu::GetOperationCount()
{
	return _memOpCounter;
}

void DummyMdCpu::LogMemoryOperation(uint32_t addr, uint8_t value, MemoryOperationType type)
{
	if(_memOpCounter < 64) {
		_memOperations[_memOpCounter] = MemoryOperationInfo(addr, value, type, MemoryType::MdMemory);
		_memOpCounter++;
	}
}

MemoryOperationInfo DummyMdCpu::GetOperationInfo(uint32_t index)
{
	return _memOperations[index];
}

void DummyMdCpu::Idle(uint32_t clocks)
{
	//No timing/side-effect propagation - see this class' header comment
}

void DummyMdCpu::Wait(uint32_t clocks)
{
	//No timing/side-effect propagation - see this class' header comment
}

uint16_t DummyMdCpu::Read(bool upper, bool lower, uint32_t address, uint16_t data)
{
	address &= 0xFFFFFF;

	uint16_t result = 0;
	if(upper) {
		uint8_t value = _memoryManager->DebugRead(address & ~1u);
		LogMemoryOperation(address & ~1u, value, MemoryOperationType::Read);
		result |= (uint16_t)value << 8;
	}
	if(lower) {
		uint8_t value = _memoryManager->DebugRead(address | 1u);
		LogMemoryOperation(address | 1u, value, MemoryOperationType::Read);
		result |= (uint16_t)value;
	}
	return result;
}

void DummyMdCpu::Write(bool upper, bool lower, uint32_t address, uint16_t data)
{
	address &= 0xFFFFFF;

	//Writes are never applied to real memory - only logged (see this class' header comment)
	if(upper) {
		LogMemoryOperation(address & ~1u, (uint8_t)(data >> 8), MemoryOperationType::Write);
	}
	if(lower) {
		LogMemoryOperation(address | 1u, (uint8_t)data, MemoryOperationType::Write);
	}
}

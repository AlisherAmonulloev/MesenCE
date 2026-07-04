#pragma once
#include "pch.h"
#include "Shared/BaseControlManager.h"
#include "Shared/SettingTypes.h"

class Emulator;
class BaseControlDevice;
class MdMemoryManager;
class IMdControllerPad;
enum class ControllerType;

class MdControlManager : public BaseControlManager
{
private:
	MdMemoryManager* _memoryManager = nullptr;
	MdConfig _prevConfig = {};

	//Raw, non-owning pointers into the shared_ptr<BaseControlDevice> instances held by
	//BaseControlManager::_controlDevices - refreshed by UpdateControlDevices() whenever the
	//devices themselves are (re)created. This lets ReadIoRegister/WriteIoRegister reach the
	//Genesis-specific pad protocol (TH multiplexing/6-button counter) without needing a
	//dynamic_pointer_cast on every single 68k bus access.
	IMdControllerPad* _pads[2] = { nullptr, nullptr };

	//Mirrors real hardware's per-port data/control (direction) registers - see
	//ares/md/controller/port.hpp's ControllerPort::control/dataLatch fields. This simplifies
	//that down to just what's needed to multiplex 3-button/6-button pads (no general-purpose
	//peripheral GPIO or serial port emulation - out of scope for this phase, see
	//MdControlManager.cpp's ReadIoRegister/WriteIoRegister).
	uint8_t _control[2] = { 0x00, 0x00 };
	uint8_t _dataLatch[2] = { 0x7F, 0x7F };

	uint8_t ReadDataRegister(uint8_t port);
	void WriteDataRegister(uint8_t port, uint8_t value);

public:
	MdControlManager(Emulator* emu);

	//Called once from MdConsole::LoadRom (mirrors MdMemoryManager::SetVdp) - needed so
	//WriteDataRegister can time the 6-button pad's TH-cycle counter/timeout against real 68000
	//cycles (see Md6ButtonPad::WriteTH).
	void SetMemoryManager(MdMemoryManager* memoryManager) { _memoryManager = memoryManager; }

	shared_ptr<BaseControlDevice> CreateControllerDevice(ControllerType type, uint8_t port) override;
	void UpdateControlDevices() override;

	//68k-side register decode entry points for $A10000-$A100FF (and its $A10020-$A100FF
	//mirrors) - called from MdMemoryManager::ReadByte/WriteByte. reg is the 5-bit offset from
	//$A10000 (i.e. address & 0x1F) - see MdMemoryManager.cpp and ares' CPU::readIO/writeIO for
	//the full register map; only the data ($02/$04) and control ($08/$0A) registers for
	//controller ports 1/2 are implemented here - the extension port and serial registers aren't
	//needed by any supported peripheral yet and read back as open bus.
	uint8_t ReadIoRegister(uint32_t reg);
	void WriteIoRegister(uint32_t reg, uint8_t value);

	void Serialize(Serializer& s) override;
};

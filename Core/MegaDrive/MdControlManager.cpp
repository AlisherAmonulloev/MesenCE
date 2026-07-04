#include "pch.h"
#include "MegaDrive/MdControlManager.h"
#include "MegaDrive/MdMemoryManager.h"
#include "MegaDrive/Input/IMdControllerPad.h"
#include "MegaDrive/Input/MdControlPad.h"
#include "MegaDrive/Input/Md6ButtonPad.h"
#include "Shared/CpuType.h"
#include "Shared/Emulator.h"
#include "Shared/EmuSettings.h"
#include "Utilities/Serializer.h"

MdControlManager::MdControlManager(Emulator* emu) : BaseControlManager(emu, CpuType::M68k)
{
}

shared_ptr<BaseControlDevice> MdControlManager::CreateControllerDevice(ControllerType type, uint8_t port)
{
	shared_ptr<BaseControlDevice> device;

	KeyMappingSet keys;
	switch(port) {
		default:
		case 0: keys = _emu->GetSettings()->GetMdConfig().Port1.Keys; break;
		case 1: keys = _emu->GetSettings()->GetMdConfig().Port2.Keys; break;
	}

	switch(type) {
		default:
		case ControllerType::None: break;
		case ControllerType::MdControlPad: device.reset(new MdControlPad(_emu, port, keys)); break;
		case ControllerType::Md6ButtonPad: device.reset(new Md6ButtonPad(_emu, port, keys)); break;
	}

	return device;
}

void MdControlManager::UpdateControlDevices()
{
	MdConfig& cfg = _emu->GetSettings()->GetMdConfig();
	if(_emu->GetSettings()->IsEqual(_prevConfig, cfg) && _controlDevices.size() > 0) {
		//Do nothing if configuration is unchanged
		return;
	}

	auto lock = _deviceLock.AcquireSafe();

	ClearDevices();
	_pads[0] = _pads[1] = nullptr;

	for(int i = 0; i < 2; i++) {
		shared_ptr<BaseControlDevice> device = CreateControllerDevice(i == 0 ? cfg.Port1.Type : cfg.Port2.Type, i);
		if(device) {
			RegisterControlDevice(device);
			_pads[i] = dynamic_cast<IMdControllerPad*>(device.get());
		}
	}
}

uint8_t MdControlManager::ReadDataRegister(uint8_t port)
{
	//Mirrors ares' ControllerPort::update(): bits configured as outputs (plus TH, which is
	//always forced into the output side via the hardcoded 0x80) reflect the last value written
	//to the data register; bits configured as inputs reflect the connected pad's current state
	//for whichever TH level was last latched.
	uint8_t control = _control[port];
	uint8_t outputMask = 0x80 | control;
	bool th = (_dataLatch[port] & 0x40) != 0;

	uint8_t deviceData = _pads[port] ? (_pads[port]->ReadData(th) & 0x3F) : 0x3F;
	return (deviceData & (uint8_t)~outputMask) | (_dataLatch[port] & outputMask);
}

void MdControlManager::WriteDataRegister(uint8_t port, uint8_t value)
{
	_dataLatch[port] = value;
	if(_pads[port]) {
		uint64_t cycle = _memoryManager ? _memoryManager->GetCpuCycleCount() : 0;
		_pads[port]->WriteTH((value & 0x40) != 0, cycle);
	}
}

uint8_t MdControlManager::ReadIoRegister(uint32_t reg)
{
	switch(reg) {
		case 0x02: return ReadDataRegister(0);
		case 0x04: return ReadDataRegister(1);
		case 0x08: return _control[0];
		case 0x0A: return _control[1];
		default:
			//Extension port ($06/$0C) + serial registers ($0E-$1E) - not implemented, since no
			//supported peripheral needs them yet; reads as open bus
			return 0xFF;
	}
}

void MdControlManager::WriteIoRegister(uint32_t reg, uint8_t value)
{
	switch(reg) {
		case 0x02: WriteDataRegister(0, value); break;
		case 0x04: WriteDataRegister(1, value); break;
		case 0x08: _control[0] = value; break;
		case 0x0A: _control[1] = value; break;
		default: break;
	}
}

void MdControlManager::Serialize(Serializer& s)
{
	BaseControlManager::Serialize(s);

	SVArray(_control, 2);
	SVArray(_dataLatch, 2);

	//Recreate the control devices from the current config before restoring their per-device
	//state below (mirrors SmsControlManager) - this also refreshes the non-owning _pads[]
	//pointers, which UpdateControlDevices() rebuilds from the freshly-created devices.
	if(!s.IsSaving()) {
		UpdateControlDevices();
	}

	for(uint8_t i = 0; i < _controlDevices.size(); i++) {
		SVI(_controlDevices[i]);
	}
}

#pragma once
#include "pch.h"
#include "Shared/Interfaces/IConsole.h"
#include "Shared/SettingTypes.h"
#include "MegaDrive/MdTypes.h"

class Emulator;
class VirtualFile;
class BaseControlManager;
class MdControlManager;
class MdMemoryManager;
class MdVdp;

class MdConsole final : public IConsole
{
private:
	Emulator* _emu = nullptr;
	unique_ptr<MdControlManager> _controlManager;
	unique_ptr<MdMemoryManager> _memoryManager;
	unique_ptr<MdVdp> _vdp;

	RomFormat _romFormat = RomFormat::Genesis;
	ConsoleRegion _region = ConsoleRegion::Ntsc;
	MdHeaderInfo _headerInfo;
	string _filename;
	uint32_t _frameCount = 0;

	void ParseHeader(const vector<uint8_t>& romData);
	static void DeinterleaveSmd(vector<uint8_t>& romData);

public:
	static vector<string> GetSupportedExtensions() { return { ".md", ".gen", ".bin", ".smd" }; }
	static vector<string> GetSupportedSignatures() { return {}; }

	MdConsole(Emulator* emu);
	virtual ~MdConsole();

	Emulator* GetEmulator() { return _emu; }
	const MdHeaderInfo& GetHeaderInfo() { return _headerInfo; }
	MdMemoryManager* GetMemoryManager() { return _memoryManager.get(); }
	MdVdp* GetVdp() { return _vdp.get(); }

	LoadRomResult LoadRom(VirtualFile& romFile) override;

	void Reset() override;
	void RunFrame() override;

	void SaveBattery() override;

	BaseControlManager* GetControlManager() override;
	ConsoleRegion GetRegion() override;
	ConsoleType GetConsoleType() override;
	vector<CpuType> GetCpuTypes() override;
	RomFormat GetRomFormat() override;
	double GetFps() override;
	PpuFrameInfo GetPpuFrame() override;
	uint32_t GetFrameCount() override;
	BaseVideoFilter* GetVideoFilter(bool getDefaultFilter) override;

	uint64_t GetMasterClock() override;
	uint32_t GetMasterClockRate() override;

	AudioTrackInfo GetAudioTrackInfo() override;
	void ProcessAudioPlayerAction(AudioPlayerActionParams p) override;

	AddressInfo GetAbsoluteAddress(uint32_t relAddress);
	AddressInfo GetAbsoluteAddress(AddressInfo& relAddress) override;
	AddressInfo GetRelativeAddress(AddressInfo& absAddress, CpuType cpuType) override;

	MdState GetState();
	void GetConsoleState(BaseState& state, ConsoleType consoleType) override;

	void Serialize(Serializer& s) override;
};

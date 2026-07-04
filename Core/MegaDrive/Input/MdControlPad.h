#pragma once
#include "pch.h"
#include "Shared/BaseControlDevice.h"
#include "Shared/Emulator.h"
#include "Shared/EmuSettings.h"
#include "Shared/InputHud.h"
#include "Utilities/Serializer.h"
#include "MegaDrive/Input/IMdControllerPad.h"

//Standard 3-button Genesis/Mega Drive control pad ("Control Pad" in ares' terminology).
//
//Real hardware protocol (verified against ares/md/controller/control-pad/control-pad.cpp and
//ares/md/controller/port.cpp): the console drives the TH line (bit 6 of the data register) and
//the pad multiplexes 6 data lines (bits 0-5) between two states:
//  TH=0: bit0=Up, bit1=Down, bit2-3=fixed LOW (0,0 - the pad's "a real pad is connected" presence
//        signature; these two lines are actively pulled low by the pad regardless of any button,
//        not just left floating - confirmed by reading control-pad.cpp's readData(), which sets
//        those bits before the final active-low inversion, rather than deriving them from Left/
//        Right), bit4=A, bit5=Start
//  TH=1: bit0=Up, bit1=Down, bit2=Left, bit3=Right, bit4=B, bit5=C
//All 6 bits are active-low (a pressed button pulls its line to 0).
//
//Simplification (documented, acceptable per this phase's validation notes): this does not
//implement the "opposing direction" Up/Down and Left/Right input latch that ares' poll() does
//(holding the last valid direction pair steady if both directions of an axis are pressed at once)
//- pressed state is read directly off the current frame's input state instead.
class MdControlPad : public BaseControlDevice, public IMdControllerPad
{
private:
	uint32_t _turboSpeed = 0;

protected:
	string GetKeyNames() override
	{
		return "UDLRABCS";
	}

	void InternalSetStateFromInput() override
	{
		bool turboOn = IsTurboOn(_turboSpeed);

		for(KeyMapping& keyMapping : _keyMappings) {
			SetPressedState(Buttons::Up, keyMapping.Up);
			SetPressedState(Buttons::Down, keyMapping.Down);
			SetPressedState(Buttons::Left, keyMapping.Left);
			SetPressedState(Buttons::Right, keyMapping.Right);

			//Genesis A/B/Start map onto Mesen's generic KeyMapping A/B/Start fields directly.
			//There's no dedicated "C" field in KeyMapping, so C reuses the next free generic
			//button slot (X) - the same "map extra buttons onto the next available generic
			//field" approach PceAvenuePad6 uses for its 6 face buttons (see
			//Core/PCE/Input/PceAvenuePad6.h).
			SetPressedState(Buttons::A, keyMapping.A);
			SetPressedState(Buttons::B, keyMapping.B);
			SetPressedState(Buttons::C, keyMapping.X);
			SetPressedState(Buttons::Start, keyMapping.Start);

			if(turboOn) {
				SetPressedState(Buttons::A, keyMapping.TurboA);
				SetPressedState(Buttons::B, keyMapping.TurboB);
				SetPressedState(Buttons::C, keyMapping.TurboX);
			}
		}
	}

	void RefreshStateBuffer() override
	{
	}

public:
	enum Buttons
	{
		Up = 0,
		Down,
		Left,
		Right,
		A,
		B,
		C,
		Start
	};

	MdControlPad(Emulator* emu, uint8_t port, KeyMappingSet keyMappings) : BaseControlDevice(emu, ControllerType::MdControlPad, port, keyMappings)
	{
		_turboSpeed = keyMappings.TurboSpeed;
	}

	uint8_t ReadData(bool th) override
	{
		uint8_t value = 0xFF;
		if(!th) {
			value ^= IsPressed(Buttons::Up) ? 0x01 : 0;
			value ^= IsPressed(Buttons::Down) ? 0x02 : 0;
			value &= ~0x0C; //bits 2-3 always read low at TH=0 - see class comment above
			value ^= IsPressed(Buttons::A) ? 0x10 : 0;
			value ^= IsPressed(Buttons::Start) ? 0x20 : 0;
		} else {
			value ^= IsPressed(Buttons::Up) ? 0x01 : 0;
			value ^= IsPressed(Buttons::Down) ? 0x02 : 0;
			value ^= IsPressed(Buttons::Left) ? 0x04 : 0;
			value ^= IsPressed(Buttons::Right) ? 0x08 : 0;
			value ^= IsPressed(Buttons::B) ? 0x10 : 0;
			value ^= IsPressed(Buttons::C) ? 0x20 : 0;
		}
		return value & 0x3F;
	}

	void WriteTH(bool th, uint64_t cpuCycle) override
	{
		//3-button pad behavior depends only on the current TH level, which MdControlManager
		//passes directly into ReadData() on every read - it has no extra state tied to TH edges.
	}

	uint8_t ReadRam(uint16_t addr) override
	{
		//Not used by MdControlManager (which talks to Genesis pads through IMdControllerPad
		//instead - see that header's comment) - implemented for interface completeness/parity
		//with other BaseControlDevice subclasses, in case generic tooling (e.g. Lua scripts)
		//calls it directly. addr is treated as the TH state (0 or non-zero).
		return ReadData(addr != 0);
	}

	void WriteRam(uint16_t addr, uint8_t value) override
	{
		WriteTH((value & 0x40) != 0, 0);
	}

	void InternalDrawController(InputHud& hud) override
	{
		hud.DrawOutline(35, 14);

		hud.DrawButton(5, 3, 3, 3, IsPressed(Buttons::Up));
		hud.DrawButton(5, 9, 3, 3, IsPressed(Buttons::Down));
		hud.DrawButton(2, 6, 3, 3, IsPressed(Buttons::Left));
		hud.DrawButton(8, 6, 3, 3, IsPressed(Buttons::Right));
		hud.DrawButton(5, 6, 3, 3, false);

		hud.DrawButton(22, 8, 3, 3, IsPressed(Buttons::A));
		hud.DrawButton(26, 8, 3, 3, IsPressed(Buttons::B));
		hud.DrawButton(30, 8, 3, 3, IsPressed(Buttons::C));

		hud.DrawButton(15, 9, 5, 2, IsPressed(Buttons::Start));

		hud.DrawNumber(_port + 1, 16, 2);
	}

	vector<DeviceButtonName> GetKeyNameAssociations() override
	{
		return {
			{ "a", Buttons::A },
			{ "b", Buttons::B },
			{ "c", Buttons::C },
			{ "start", Buttons::Start },
			{ "up", Buttons::Up },
			{ "down", Buttons::Down },
			{ "left", Buttons::Left },
			{ "right", Buttons::Right },
		};
	}
};

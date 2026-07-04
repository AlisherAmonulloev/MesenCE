#pragma once
#include "pch.h"
#include "Shared/BaseControlDevice.h"
#include "Shared/Emulator.h"
#include "Shared/EmuSettings.h"
#include "Shared/InputHud.h"
#include "Utilities/Serializer.h"
#include "MegaDrive/Input/IMdControllerPad.h"

//6-button Genesis/Mega Drive "Fighting Pad", adding X/Y/Z/Mode on top of the standard 3-button
//pad's Up/Down/Left/Right/A/B/C/Start.
//
//Real hardware protocol (verified against ares/md/controller/fighting-pad/fighting-pad.cpp): the
//extra buttons are revealed by rapidly cycling the TH line. The pad keeps an internal counter
//(0-4, saturating at 4) that advances by one on every TH 0->1 transition, and resets back to 0 if
//more than ~1.6ms passes without a transition (this is how software tells a 6-button pad apart
//from a 3-button one: a 3-button pad has no such counter and always reports the same two TH-
//dependent states no matter how fast TH is toggled).
//
//At counter==0, 1 or 4: behaves exactly like the 3-button pad (see MdControlPad.h).
//At counter==2 (TH=0 only): bits 0-3 all read LOW (0) - a "6-button pad present" signature.
//At counter==3: TH=0 bits 0-3 all read HIGH (1) (the complementary signature to counter==2);
//               TH=1 bits 0-3 are replaced with Z, Y, X, Mode instead of Up/Down/Left/Right.
//(Both of ares' n8 bitfield sets confirmed by direct source reading - note this is the opposite
//polarity of what a naive reading of the DE-9 pinout tables might suggest; verified directly
//against fighting-pad.cpp's readData()/ControllerPort::update() rather than assumed.)
//
//Simplification: like MdControlPad, this skips the Up/Down and Left/Right "opposing direction"
//input latch ares' poll() implements.
class Md6ButtonPad : public BaseControlDevice, public IMdControllerPad
{
private:
	uint32_t _turboSpeed = 0;

	uint8_t _counter = 0;
	bool _prevTh = true; //TH idles high between polls, matching ControllerPort's dataLatch=0x7f (bit6=1) power-on default
	bool _havePrevTransition = false;
	uint64_t _lastTransitionCycle = 0;

	//~1.6ms in 68000 cycles (NTSC 68k clock = 53693175/7 =~ 7670453Hz, see
	//MdConsole::GetMasterClockRate()) - matches ares' FightingPad::timeout = 1600 (in its
	//internally-clocked 1MHz thread, i.e. 1600us). Games rely on this timing to distinguish a
	//"rapid TH cycling" detection sequence from ordinary, slower polling.
	static constexpr uint64_t kCounterTimeoutCycles = 12273;

protected:
	string GetKeyNames() override
	{
		return "UDLRABCSXYZM";
	}

	void InternalSetStateFromInput() override
	{
		bool turboOn = IsTurboOn(_turboSpeed);

		for(KeyMapping& keyMapping : _keyMappings) {
			SetPressedState(Buttons::Up, keyMapping.Up);
			SetPressedState(Buttons::Down, keyMapping.Down);
			SetPressedState(Buttons::Left, keyMapping.Left);
			SetPressedState(Buttons::Right, keyMapping.Right);

			//8 face/system buttons (A,B,C,X,Y,Z,Start,Mode) map onto KeyMapping's 8 available
			//generic button fields (A,B,X,Y,L,R,Start,Select) - same "next available slot"
			//approach as MdControlPad's C->X mapping.
			SetPressedState(Buttons::A, keyMapping.A);
			SetPressedState(Buttons::B, keyMapping.B);
			SetPressedState(Buttons::C, keyMapping.X);
			SetPressedState(Buttons::X, keyMapping.Y);
			SetPressedState(Buttons::Y, keyMapping.L);
			SetPressedState(Buttons::Z, keyMapping.R);
			SetPressedState(Buttons::Start, keyMapping.Start);
			SetPressedState(Buttons::Mode, keyMapping.Select);

			if(turboOn) {
				SetPressedState(Buttons::A, keyMapping.TurboA);
				SetPressedState(Buttons::B, keyMapping.TurboB);
				SetPressedState(Buttons::C, keyMapping.TurboX);
				SetPressedState(Buttons::X, keyMapping.TurboY);
				SetPressedState(Buttons::Y, keyMapping.TurboL);
				SetPressedState(Buttons::Z, keyMapping.TurboR);
			}
		}
	}

	void RefreshStateBuffer() override
	{
	}

	void Serialize(Serializer& s) override
	{
		BaseControlDevice::Serialize(s);
		SV(_counter);
		SV(_prevTh);
		SV(_havePrevTransition);
		SV(_lastTransitionCycle);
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
		Start,
		X,
		Y,
		Z,
		Mode
	};

	Md6ButtonPad(Emulator* emu, uint8_t port, KeyMappingSet keyMappings) : BaseControlDevice(emu, ControllerType::Md6ButtonPad, port, keyMappings)
	{
		_turboSpeed = keyMappings.TurboSpeed;
	}

	uint8_t ReadData(bool th) override
	{
		uint8_t value = 0xFF;
		if(!th) {
			if(_counter == 2) {
				value &= ~0x0F; //controller-type detection: all 4 direction bits read low
			} else if(_counter == 3) {
				//all 4 direction bits read high - already the default in 'value', nothing to clear
			} else {
				value ^= IsPressed(Buttons::Up) ? 0x01 : 0;
				value ^= IsPressed(Buttons::Down) ? 0x02 : 0;
				value &= ~0x0C; //bits 2-3 fixed low, same as the 3-button pad
			}
			value ^= IsPressed(Buttons::A) ? 0x10 : 0;
			value ^= IsPressed(Buttons::Start) ? 0x20 : 0;
		} else {
			if(_counter == 3) {
				value ^= IsPressed(Buttons::Z) ? 0x01 : 0;
				value ^= IsPressed(Buttons::Y) ? 0x02 : 0;
				value ^= IsPressed(Buttons::X) ? 0x04 : 0;
				value ^= IsPressed(Buttons::Mode) ? 0x08 : 0;
			} else {
				value ^= IsPressed(Buttons::Up) ? 0x01 : 0;
				value ^= IsPressed(Buttons::Down) ? 0x02 : 0;
				value ^= IsPressed(Buttons::Left) ? 0x04 : 0;
				value ^= IsPressed(Buttons::Right) ? 0x08 : 0;
			}
			value ^= IsPressed(Buttons::B) ? 0x10 : 0;
			value ^= IsPressed(Buttons::C) ? 0x20 : 0;
		}
		return value & 0x3F;
	}

	void WriteTH(bool th, uint64_t cpuCycle) override
	{
		if(!_prevTh && th) {
			//0->1 transition
			if(_havePrevTransition && (cpuCycle - _lastTransitionCycle) > kCounterTimeoutCycles) {
				//More than ~1.6ms since the last transition - the real pad's counter would
				//already have decayed back to 0 by now, so start counting again from scratch
				_counter = 0;
			}
			if(_counter < 4) {
				_counter++;
			}
			_lastTransitionCycle = cpuCycle;
			_havePrevTransition = true;
		}
		_prevTh = th;
	}

	uint8_t ReadRam(uint16_t addr) override
	{
		//See MdControlPad::ReadRam - not used by MdControlManager, kept for interface parity only
		return ReadData(addr != 0);
	}

	void WriteRam(uint16_t addr, uint8_t value) override
	{
		//cpuCycle=0 fallback when invoked outside the normal 68k bus path (e.g. Lua/tools) -
		//harmless since those callers aren't relying on the counter/timeout's real timing
		WriteTH((value & 0x40) != 0, 0);
	}

	void InternalDrawController(InputHud& hud) override
	{
		hud.DrawOutline(43, 14);

		hud.DrawButton(5, 3, 3, 3, IsPressed(Buttons::Up));
		hud.DrawButton(5, 9, 3, 3, IsPressed(Buttons::Down));
		hud.DrawButton(2, 6, 3, 3, IsPressed(Buttons::Left));
		hud.DrawButton(8, 6, 3, 3, IsPressed(Buttons::Right));
		hud.DrawButton(5, 6, 3, 3, false);

		hud.DrawButton(22, 3, 3, 3, IsPressed(Buttons::X));
		hud.DrawButton(26, 3, 3, 3, IsPressed(Buttons::Y));
		hud.DrawButton(30, 3, 3, 3, IsPressed(Buttons::Z));

		hud.DrawButton(22, 8, 3, 3, IsPressed(Buttons::A));
		hud.DrawButton(26, 8, 3, 3, IsPressed(Buttons::B));
		hud.DrawButton(30, 8, 3, 3, IsPressed(Buttons::C));

		hud.DrawButton(15, 9, 5, 2, IsPressed(Buttons::Start));
		hud.DrawButton(35, 8, 5, 2, IsPressed(Buttons::Mode));

		hud.DrawNumber(_port + 1, 16, 2);
	}

	vector<DeviceButtonName> GetKeyNameAssociations() override
	{
		return {
			{ "a", Buttons::A },
			{ "b", Buttons::B },
			{ "c", Buttons::C },
			{ "x", Buttons::X },
			{ "y", Buttons::Y },
			{ "z", Buttons::Z },
			{ "start", Buttons::Start },
			{ "mode", Buttons::Mode },
			{ "up", Buttons::Up },
			{ "down", Buttons::Down },
			{ "left", Buttons::Left },
			{ "right", Buttons::Right },
		};
	}
};

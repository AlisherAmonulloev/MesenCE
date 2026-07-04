#include "pch.h"
#include "Debugger/ExpressionEvaluator.h"
#include "MegaDrive/Debugger/MdDebugger.h"
#include "MegaDrive/Debugger/MdZ80Debugger.h"
#include "MegaDrive/MdTypes.h"
#include "MegaDrive/MdZ80.h"

//68000 (main CPU) tokens
unordered_map<string, int64_t>& ExpressionEvaluator::GetMdTokens()
{
	static unordered_map<string, int64_t> supportedTokens = {
		{ "d0", EvalValues::RegD0 },
		{ "d1", EvalValues::RegD1 },
		{ "d2", EvalValues::RegD2 },
		{ "d3", EvalValues::RegD3 },
		{ "d4", EvalValues::RegD4 },
		{ "d5", EvalValues::RegD5 },
		{ "d6", EvalValues::RegD6 },
		{ "d7", EvalValues::RegD7 },

		{ "a0", EvalValues::RegA0 },
		{ "a1", EvalValues::RegA1 },
		{ "a2", EvalValues::RegA2 },
		{ "a3", EvalValues::RegA3 },
		{ "a4", EvalValues::RegA4 },
		{ "a5", EvalValues::RegA5 },
		{ "a6", EvalValues::RegA6 },
		{ "a7", EvalValues::RegA7 },

		{ "sp", EvalValues::RegSP },
		{ "pc", EvalValues::RegPC },
		{ "sr", EvalValues::RegSR },

		{ "carry", EvalValues::RegPS_Carry },
		{ "zero", EvalValues::RegPS_Zero },
		{ "negative", EvalValues::RegPS_Negative },
		{ "overflow", EvalValues::RegPS_Overflow },
		{ "extend", EvalValues::RegPS_Extend },

		{ "frame", EvalValues::PpuFrameCount },
		{ "cycle", EvalValues::PpuCycle },
		{ "scanline", EvalValues::PpuScanline },
	};

	return supportedTokens;
}

int64_t ExpressionEvaluator::GetMdTokenValue(int64_t token, EvalResultType& resultType)
{
	auto ppu = [this]() -> MdVdpState {
		MdVdpState ppu;
		((MdDebugger*)_cpuDebugger)->GetPpuState(ppu);
		return ppu;
	};

	MdCpuState& s = (MdCpuState&)((MdDebugger*)_cpuDebugger)->GetState();
	switch(token) {
		case EvalValues::RegD0: return s.D[0];
		case EvalValues::RegD1: return s.D[1];
		case EvalValues::RegD2: return s.D[2];
		case EvalValues::RegD3: return s.D[3];
		case EvalValues::RegD4: return s.D[4];
		case EvalValues::RegD5: return s.D[5];
		case EvalValues::RegD6: return s.D[6];
		case EvalValues::RegD7: return s.D[7];

		case EvalValues::RegA0: return s.A[0];
		case EvalValues::RegA1: return s.A[1];
		case EvalValues::RegA2: return s.A[2];
		case EvalValues::RegA3: return s.A[3];
		case EvalValues::RegA4: return s.A[4];
		case EvalValues::RegA5: return s.A[5];
		case EvalValues::RegA6: return s.A[6];
		case EvalValues::RegA7: return s.Sp;

		case EvalValues::RegSP: return s.Sp;
		case EvalValues::RegPC: return s.Pc;
		case EvalValues::RegSR: return s.Sr;

		case EvalValues::RegPS_Carry: return ReturnBool(s.Sr & 0x01, resultType);
		case EvalValues::RegPS_Overflow: return ReturnBool(s.Sr & 0x02, resultType);
		case EvalValues::RegPS_Zero: return ReturnBool(s.Sr & 0x04, resultType);
		case EvalValues::RegPS_Negative: return ReturnBool(s.Sr & 0x08, resultType);
		case EvalValues::RegPS_Extend: return ReturnBool(s.Sr & 0x10, resultType);

		case EvalValues::PpuFrameCount: return ppu().FrameCount;
		case EvalValues::PpuCycle: return ppu().Cycle;
		case EvalValues::PpuScanline: return ppu().Scanline;

		default: return 0;
	}
}

//MdZ80 (sub/sound CPU) tokens - same register set as the SMS Z80 core it was ported from
//(see MdZ80.h), so the token names deliberately match SmsDebugger's own set.
unordered_map<string, int64_t>& ExpressionEvaluator::GetMdZ80Tokens()
{
	static unordered_map<string, int64_t> supportedTokens = {
		{ "a", EvalValues::RegA },
		{ "b", EvalValues::RegB },
		{ "c", EvalValues::RegC },
		{ "d", EvalValues::RegD },
		{ "e", EvalValues::RegE },
		{ "f", EvalValues::RegF },
		{ "h", EvalValues::RegH },
		{ "l", EvalValues::RegL },
		{ "af", EvalValues::RegAF },
		{ "bc", EvalValues::RegBC },
		{ "de", EvalValues::RegDE },
		{ "hl", EvalValues::RegHL },
		{ "a'", EvalValues::RegAltA },
		{ "b'", EvalValues::RegAltB },
		{ "c'", EvalValues::RegAltC },
		{ "d'", EvalValues::RegAltD },
		{ "e'", EvalValues::RegAltE },
		{ "f'", EvalValues::RegAltF },
		{ "h'", EvalValues::RegAltH },
		{ "l'", EvalValues::RegAltL },
		{ "af'", EvalValues::RegAltAF },
		{ "bc'", EvalValues::RegAltBC },
		{ "de'", EvalValues::RegAltDE },
		{ "hl'", EvalValues::RegAltHL },
		{ "i", EvalValues::RegI },
		{ "r", EvalValues::RegR },
		{ "ix", EvalValues::RegIX },
		{ "iy", EvalValues::RegIY },
		{ "sp", EvalValues::RegSP },
		{ "pc", EvalValues::RegPC },
	};

	return supportedTokens;
}

int64_t ExpressionEvaluator::GetMdZ80TokenValue(int64_t token, EvalResultType& resultType)
{
	MdZ80State& s = (MdZ80State&)((MdZ80Debugger*)_cpuDebugger)->GetState();
	switch(token) {
		case EvalValues::RegA: return s.A;
		case EvalValues::RegB: return s.B;
		case EvalValues::RegC: return s.C;
		case EvalValues::RegD: return s.D;
		case EvalValues::RegE: return s.E;
		case EvalValues::RegF: return s.Flags;
		case EvalValues::RegH: return s.H;
		case EvalValues::RegL: return s.L;
		case EvalValues::RegAF: return (s.A << 8) | s.Flags;
		case EvalValues::RegBC: return (s.B << 8) | s.C;
		case EvalValues::RegDE: return (s.D << 8) | s.E;
		case EvalValues::RegHL: return (s.H << 8) | s.L;
		case EvalValues::RegAltA: return s.AltA;
		case EvalValues::RegAltB: return s.AltB;
		case EvalValues::RegAltC: return s.AltC;
		case EvalValues::RegAltD: return s.AltD;
		case EvalValues::RegAltE: return s.AltE;
		case EvalValues::RegAltF: return s.AltFlags;
		case EvalValues::RegAltH: return s.AltH;
		case EvalValues::RegAltL: return s.AltL;
		case EvalValues::RegAltAF: return (s.AltA << 8) | s.AltFlags;
		case EvalValues::RegAltBC: return (s.AltB << 8) | s.AltC;
		case EvalValues::RegAltDE: return (s.AltD << 8) | s.AltE;
		case EvalValues::RegAltHL: return (s.AltH << 8) | s.AltL;
		case EvalValues::RegIX: return (s.IXH << 8) | s.IXL;
		case EvalValues::RegIY: return (s.IYH << 8) | s.IYL;
		case EvalValues::RegI: return s.I;
		case EvalValues::RegR: return s.R;
		case EvalValues::RegSP: return s.SP;
		case EvalValues::RegPC: return s.PC;

		default: return 0;
	}
}

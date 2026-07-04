using System;
using System.Runtime.InteropServices;

namespace Mesen.Interop;

public struct MdCpuState : BaseState
{
	[MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
	public UInt32[] D;

	[MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
	public UInt32[] A;

	public UInt32 Sp;
	public UInt32 Pc;
	public UInt16 Sr;
	public UInt64 CycleCount;
}

public struct MdState : BaseState
{
	public UInt32 FrameCount;
	public MdCpuState Cpu;
}

public struct MdVdpState : BaseState
{
	public UInt32 Scanline;
	public UInt32 Cycle;
	public UInt32 FrameCount;
	[MarshalAs(UnmanagedType.I1)] public bool InVBlank;

	[MarshalAs(UnmanagedType.I1)] public bool HIntEnable;
	[MarshalAs(UnmanagedType.I1)] public bool LeftColumnBlank;
	[MarshalAs(UnmanagedType.I1)] public bool CounterLatch;

	[MarshalAs(UnmanagedType.I1)] public bool VideoMode5;
	[MarshalAs(UnmanagedType.I1)] public bool Overscan;
	[MarshalAs(UnmanagedType.I1)] public bool DmaEnable;
	[MarshalAs(UnmanagedType.I1)] public bool VIntEnable;
	[MarshalAs(UnmanagedType.I1)] public bool DisplayEnable;
	[MarshalAs(UnmanagedType.I1)] public bool VramMode128k;

	public UInt16 PlaneANametable;
	public UInt16 PlaneBNametable;
	public UInt16 WindowNametable;
	public UInt16 SpriteTable;
	public UInt16 SpriteGenBase;
	public UInt16 PlaneAGenBase;
	public UInt16 PlaneBGenBase;

	public byte BackgroundColor;
	public byte HIntFrequency;

	public byte HScrollMode;
	[MarshalAs(UnmanagedType.I1)] public bool VScrollMode;
	[MarshalAs(UnmanagedType.I1)] public bool ExtIntEnable;

	[MarshalAs(UnmanagedType.I1)] public bool H40;
	public byte InterlaceMode;
	[MarshalAs(UnmanagedType.I1)] public bool ShadowHighlight;

	public UInt16 HScrollAddress;
	public byte NametableWidth;
	public byte NametableHeight;

	public UInt16 WindowHOffset;
	[MarshalAs(UnmanagedType.I1)] public bool WindowHDir;
	public UInt16 WindowVOffset;
	[MarshalAs(UnmanagedType.I1)] public bool WindowVDir;

	public UInt16 DmaLength;
	public UInt32 DmaSource;
	public byte DmaMode;

	[MarshalAs(UnmanagedType.I1)] public bool SpriteOverflow;
	[MarshalAs(UnmanagedType.I1)] public bool SpriteCollision;
	[MarshalAs(UnmanagedType.I1)] public bool DmaPending;

	public UInt32 FrameWidth;
	public UInt32 FrameHeight;
}

public struct MdZ80State : BaseState
{
	public UInt64 CycleCount;
	public UInt16 PC;
	public UInt16 SP;

	public byte A;
	public byte Flags;

	public byte B;
	public byte C;
	public byte D;
	public byte E;

	public byte H;
	public byte L;

	public byte IXL;
	public byte IXH;

	public byte IYL;
	public byte IYH;

	public byte I;
	public byte R;

	public byte AltA;
	public byte AltFlags;
	public byte AltB;
	public byte AltC;
	public byte AltD;
	public byte AltE;
	public byte AltH;
	public byte AltL;

	[MarshalAs(UnmanagedType.I1)] public bool Halted;

	[MarshalAs(UnmanagedType.I1)] public bool IFF1;
	[MarshalAs(UnmanagedType.I1)] public bool IFF2;

	public byte IM;

	public byte FlagsChanged;
	public UInt16 WZ;
}

[Flags]
public enum MdZ80Flags : byte
{
	Carry = 0x01,
	AddSub = 0x02,
	Parity = 0x04,
	F3 = 0x08,
	HalfCarry = 0x10,
	F5 = 0x20,
	Zero = 0x40,
	Sign = 0x80,
}

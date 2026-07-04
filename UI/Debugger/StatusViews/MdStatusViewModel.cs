using CommunityToolkit.Mvvm.ComponentModel;
using Mesen.Interop;
using Mesen.Utilities;
using System;

namespace Mesen.Debugger.StatusViews
{
	public partial class MdStatusViewModel : BaseConsoleStatusViewModel
	{
		[ObservableProperty] public partial UInt32 D0 { get; set; }
		[ObservableProperty] public partial UInt32 D1 { get; set; }
		[ObservableProperty] public partial UInt32 D2 { get; set; }
		[ObservableProperty] public partial UInt32 D3 { get; set; }
		[ObservableProperty] public partial UInt32 D4 { get; set; }
		[ObservableProperty] public partial UInt32 D5 { get; set; }
		[ObservableProperty] public partial UInt32 D6 { get; set; }
		[ObservableProperty] public partial UInt32 D7 { get; set; }

		[ObservableProperty] public partial UInt32 A0 { get; set; }
		[ObservableProperty] public partial UInt32 A1 { get; set; }
		[ObservableProperty] public partial UInt32 A2 { get; set; }
		[ObservableProperty] public partial UInt32 A3 { get; set; }
		[ObservableProperty] public partial UInt32 A4 { get; set; }
		[ObservableProperty] public partial UInt32 A5 { get; set; }
		[ObservableProperty] public partial UInt32 A6 { get; set; }

		[ObservableProperty] public partial UInt32 RegSp { get; set; }
		[ObservableProperty] public partial UInt32 RegPc { get; set; }
		[ObservableProperty] public partial UInt16 RegSr { get; set; }

		[ObservableProperty] public partial UInt32 Scanline { get; set; }
		[ObservableProperty] public partial UInt32 Cycle { get; set; }
		[ObservableProperty] public partial bool InVBlank { get; set; }

		public MdStatusViewModel()
		{
		}

		protected override void InternalUpdateUiState()
		{
			MdState state = DebugApi.GetConsoleState<MdState>(ConsoleType.MegaDrive);
			MdCpuState cpu = state.Cpu;
			MdVdpState vdp = DebugApi.GetPpuState<MdVdpState>(CpuType.M68k);

			UpdateCycleCount(cpu.CycleCount);

			D0 = cpu.D[0]; D1 = cpu.D[1]; D2 = cpu.D[2]; D3 = cpu.D[3];
			D4 = cpu.D[4]; D5 = cpu.D[5]; D6 = cpu.D[6]; D7 = cpu.D[7];

			A0 = cpu.A[0]; A1 = cpu.A[1]; A2 = cpu.A[2]; A3 = cpu.A[3];
			A4 = cpu.A[4]; A5 = cpu.A[5]; A6 = cpu.A[6];

			RegSp = cpu.Sp;
			RegPc = cpu.Pc;
			RegSr = cpu.Sr;

			Scanline = vdp.Scanline;
			Cycle = vdp.Cycle;
			InVBlank = vdp.InVBlank;
		}

		protected override void InternalUpdateConsoleState()
		{
			MdCpuState cpu = DebugApi.GetCpuState<MdCpuState>(CpuType.M68k);

			cpu.D[0] = D0; cpu.D[1] = D1; cpu.D[2] = D2; cpu.D[3] = D3;
			cpu.D[4] = D4; cpu.D[5] = D5; cpu.D[6] = D6; cpu.D[7] = D7;

			cpu.A[0] = A0; cpu.A[1] = A1; cpu.A[2] = A2; cpu.A[3] = A3;
			cpu.A[4] = A4; cpu.A[5] = A5; cpu.A[6] = A6;
			cpu.A[7] = RegSp;

			cpu.Sp = RegSp;
			cpu.Pc = RegPc;
			cpu.Sr = RegSr;

			DebugApi.SetCpuState(cpu, CpuType.M68k);
		}
	}
}

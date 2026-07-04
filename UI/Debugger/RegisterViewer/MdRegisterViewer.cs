using Mesen.Debugger.ViewModels;
using Mesen.Interop;
using System.Collections.Generic;
using static Mesen.Debugger.ViewModels.RegEntry;

namespace Mesen.Debugger.RegisterViewer;

public class MdRegisterViewer
{
	public static List<RegisterViewerTab> GetTabs(ref MdState mdState, ref MdVdpState vdp)
	{
		List<RegisterViewerTab> tabs = new() {
			GetMdVdpTab(ref vdp),
		};
		return tabs;
	}

	private static RegisterViewerTab GetMdVdpTab(ref MdVdpState vdp)
	{
		List<RegEntry> entries = new List<RegEntry>() {
			new RegEntry("", "State"),
			new RegEntry("", "Cycle (H)", vdp.Cycle),
			new RegEntry("", "Scanline (V)", vdp.Scanline),
			new RegEntry("", "Frame Number", vdp.FrameCount),
			new RegEntry("", "In V-Blank", vdp.InVBlank),

			new RegEntry("", "Mode Registers"),
			new RegEntry("$00", "H interrupt enabled", vdp.HIntEnable),
			new RegEntry("$00", "Left column blank", vdp.LeftColumnBlank),
			new RegEntry("$00", "HV counter latched", vdp.CounterLatch),

			new RegEntry("$01", "Video mode 5 (Genesis mode)", vdp.VideoMode5),
			new RegEntry("$01", "Overscan (V28/V30)", vdp.Overscan),
			new RegEntry("$01", "DMA enabled", vdp.DmaEnable),
			new RegEntry("$01", "V interrupt enabled", vdp.VIntEnable),
			new RegEntry("$01", "Display enabled", vdp.DisplayEnable),
			new RegEntry("$01", "128k VRAM mode", vdp.VramMode128k),

			new RegEntry("$0C", "H40 mode (320px wide)", vdp.H40),
			new RegEntry("$0C", "Shadow/highlight mode", vdp.ShadowHighlight),
			new RegEntry("$0C", "Interlace mode", vdp.InterlaceMode),

			new RegEntry("", "Nametables/scroll"),
			new RegEntry("$02", "Plane A nametable", vdp.PlaneANametable, Format.X16),
			new RegEntry("$03", "Window nametable", vdp.WindowNametable, Format.X16),
			new RegEntry("$04", "Plane B nametable", vdp.PlaneBNametable, Format.X16),
			new RegEntry("$05", "Sprite table", vdp.SpriteTable, Format.X16),
			new RegEntry("$0D", "H scroll table address", vdp.HScrollAddress, Format.X16),
			new RegEntry("$0B", "H scroll mode", vdp.HScrollMode),
			new RegEntry("$0B", "V scroll mode (2-cell)", vdp.VScrollMode),
			new RegEntry("$0B", "External interrupt enabled", vdp.ExtIntEnable),
			new RegEntry("", "Nametable width", vdp.NametableWidth),
			new RegEntry("", "Nametable height", vdp.NametableHeight),

			new RegEntry("", "Window"),
			new RegEntry("$11", "Window H offset", vdp.WindowHOffset),
			new RegEntry("$11", "Window H direction (right)", vdp.WindowHDir),
			new RegEntry("$12", "Window V offset", vdp.WindowVOffset),
			new RegEntry("$12", "Window V direction (down)", vdp.WindowVDir),

			new RegEntry("", "Misc"),
			new RegEntry("$07", "Background color", vdp.BackgroundColor),
			new RegEntry("$0A", "H interrupt frequency", vdp.HIntFrequency),

			new RegEntry("", "DMA"),
			new RegEntry("", "DMA pending", vdp.DmaPending),
			new RegEntry("$13-$14", "DMA length", vdp.DmaLength, Format.X16),
			new RegEntry("$15-$17", "DMA source", vdp.DmaSource, Format.X24),
			new RegEntry("$17", "DMA mode", vdp.DmaMode),

			new RegEntry("", "Sprites"),
			new RegEntry("", "Sprite overflow", vdp.SpriteOverflow),
			new RegEntry("", "Sprite collision", vdp.SpriteCollision),
		};

		return new RegisterViewerTab("VDP", entries, CpuType.M68k);
	}
}

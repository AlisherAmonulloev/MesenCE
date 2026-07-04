using Mesen.Interop;
using CommunityToolkit.Mvvm.ComponentModel;
using System;
using System.Runtime.InteropServices;

namespace Mesen.Config;

public partial class MdConfig : BaseConfig<MdConfig>
{
	[ObservableProperty] public partial ConsoleOverrideConfig ConfigOverrides { get; set; } = new();

	[ObservableProperty] public partial ControllerConfig Port1 { get; set; } = new();
	[ObservableProperty] public partial ControllerConfig Port2 { get; set; } = new();

	public void ApplyConfig()
	{
		ConfigManager.Config.Video.ApplyConfig();

		ConfigApi.SetMdConfig(new InteropMdConfig() {
			Port1 = Port1.ToInterop(),
			Port2 = Port2.ToInterop(),
		});
	}

	internal void InitializeDefaults(DefaultKeyMappingType defaultMappings)
	{
		Port1.InitDefaults(defaultMappings, ControllerType.MdControlPad);
	}
}

[StructLayout(LayoutKind.Sequential)]
public struct InteropMdConfig
{
	public InteropControllerConfig Port1;
	public InteropControllerConfig Port2;
}

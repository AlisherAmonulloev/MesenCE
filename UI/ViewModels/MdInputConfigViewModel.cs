using CommunityToolkit.Mvvm.ComponentModel;
using Mesen.Config;
using System;

namespace Mesen.ViewModels
{
	public partial class MdInputConfigViewModel : DisposableViewModel
	{
		[ObservableProperty] public partial MdConfig Config { get; set; }

		public Enum[] AvailableControllerTypesP12 => new Enum[] {
			ControllerType.None,
			ControllerType.MdControlPad,
			ControllerType.Md6ButtonPad,
		};

		[Obsolete("For designer only")]
		public MdInputConfigViewModel() : this(new MdConfig()) { }

		public MdInputConfigViewModel(MdConfig config)
		{
			Config = config;
		}
	}
}

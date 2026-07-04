using Avalonia.Controls;
using CommunityToolkit.Mvvm.ComponentModel;
using Mesen.Config;
using Mesen.Utilities;

namespace Mesen.ViewModels
{
	public partial class MdConfigViewModel : DisposableViewModel
	{
		[ObservableProperty] public partial MdConfig Config { get; set; }
		[ObservableProperty] public partial MdConfig OriginalConfig { get; set; }
		[ObservableProperty] public partial MdConfigTab SelectedTab { get; set; } = 0;

		public MdInputConfigViewModel Input { get; private set; }

		public MdConfigViewModel()
		{
			Config = ConfigManager.Config.MegaDrive;
			OriginalConfig = Config.Clone();
			Input = new MdInputConfigViewModel(Config);

			if(Design.IsDesignMode) {
				return;
			}

			AddDisposable(Input);
			AddDisposable(ReactiveHelper.RegisterRecursiveObserver(Config, (s, e) => { Config.ApplyConfig(); }));
		}
	}

	public enum MdConfigTab
	{
		Input
	}
}

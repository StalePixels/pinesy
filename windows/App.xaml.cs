// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The app: configuration windows, the recent configurations, Settings
// and the Error Viewer. It ends when its last window has closed and no
// machine runs.

using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.Windows.AppLifecycle;
using Windows.ApplicationModel.Activation;

namespace Pinesy;

public partial class App : Application
{
	private readonly AppActivationArguments? m_activation;
	private readonly List<Window> m_windows = [];
	private RecentWindow? m_recentWindow;
	private SettingsWindow? m_settingsWindow;

	internal static new App? Current { get; private set; }

	internal Core Core { get; }
	internal MachineRunner Runner { get; }
	internal DispatcherQueue Dispatcher { get; }
	internal Updates Updates { get; }

	internal App(AppActivationArguments? activation)
	{
		Current = this;
		m_activation = activation;
		InitializeComponent();
		DispatcherShutdownMode = DispatcherShutdownMode.OnExplicitShutdown;
		Dispatcher = DispatcherQueue.GetForCurrentThread();
		Core = new Core();
		Runner = new MachineRunner(this);
		Updates = new Updates(this);
		Debugger.Install(this);
		Runner.Changed += QuitWhenDone;
		Runner.Failed += (title, code, errors) =>
		{
			string text = errors.Trim();
			if (text.Length == 0)
				text = $"The emulator exited with code {code}.";
			Alert($"{title} stopped with an error", text);
		};
		UnhandledException += (_, e) => Program.Fail(e.Exception);
	}

	protected override void OnLaunched(Microsoft.UI.Xaml.LaunchActivatedEventArgs args)
	{
		if (Program.HeadlessArguments is string[] headless)
		{
			Dispatcher.TryEnqueue(() =>
			{
				Program.ExitCode = MachineRunner.RunHeadless(Core, headless);
				Exit();
			});
			return;
		}

		// The machine list comes from the engine, which must not be asked
		// while a machine runs, so it is built before anything can run.
		_ = Core.Catalogue;
		TakeActivation(m_activation);
		Updates.Start();
	}

	// A launch or an open that another start of Pinesy passed on. It comes
	// on another thread.
	internal void Redirected(AppActivationArguments activation)
	{
		Dispatcher.TryEnqueue(() => TakeActivation(activation));
	}

	private void TakeActivation(AppActivationArguments? activation)
	{
		string? path = activation?.Kind == ExtendedActivationKind.Launch && activation.Data is ILaunchActivatedEventArgs launch
			? OpenedFile(launch.Arguments)
			: null;
		if (path != null)
			OpenFile(path);
		else
			Activate();
	}

	// The file of a "--open <file>" command line, or null.
	private static string? OpenedFile(string? commandLine)
	{
		if (string.IsNullOrEmpty(commandLine))
			return null;
		string[] words = Native.Shell32.Split(commandLine);
		int at = Array.IndexOf(words, Program.OpenSwitch);
		return at >= 0 && at + 1 < words.Length ? words[at + 1] : null;
	}

	// A start with no file to open: the recent configurations or a new
	// configuration when no window is open; else the window used last.
	private void Activate()
	{
		if (m_recentWindow != null)
		{
			m_recentWindow.Activate();
			return;
		}
		if (m_windows.Count > 0)
		{
			m_windows[^1].Activate();
			return;
		}
		var entries = Core.RecentConfigurations;
		if (Native.CoreApi.pinesy_core_launch(0, entries.Count) == Native.CoreApi.LaunchRecent)
		{
			m_recentWindow = new RecentWindow(this, entries);
			m_recentWindow.Window.Closed += (_, _) => m_recentWindow = null;
			Track(m_recentWindow.Window);
			m_recentWindow.Activate();
		}
		else
		{
			NewConfiguration();
		}
	}

	// Every window of the app; the app ends when the last one has closed.
	internal void Track(Window window)
	{
		m_windows.Add(window);
		window.Activated += (_, e) =>
		{
			// the window used last comes last
			if (e.WindowActivationState != WindowActivationState.Deactivated && m_windows.Remove(window))
				m_windows.Add(window);
		};
		window.Closed += (_, _) =>
		{
			m_windows.Remove(window);
			QuitWhenDone();
		};
	}

	private void QuitWhenDone()
	{
		if (m_windows.Count == 0 && !Runner.Running)
			Dispatcher.TryEnqueue(() =>
			{
				if (m_windows.Count == 0 && !Runner.Running)
					Exit();
			});
	}

	internal IEnumerable<ConfigurationWindow> ConfigurationWindows =>
		m_windows.Select(ConfigurationWindow.From).OfType<ConfigurationWindow>();

	private void CloseRecentWindow() => m_recentWindow?.Window.Close();

	internal ConfigurationWindow NewConfiguration()
	{
		var window = new ConfigurationWindow(this);
		window.Activate();
		CloseRecentWindow();
		window.ChooseMachine();
		return window;
	}

	// Opens a .pinesy file: in the window used last when that has no
	// machine and no file yet, else in a new window. Null when the file
	// cannot be read.
	internal ConfigurationWindow? OpenFile(string path)
	{
		foreach (var open in ConfigurationWindows)
			if (string.Equals(open.FilePath, path, StringComparison.OrdinalIgnoreCase))
			{
				open.Activate();
				CloseRecentWindow();
				return open;
			}
		ConfigurationWindow? last = m_windows.Count > 0 ? ConfigurationWindow.From(m_windows[^1]) : null;
		bool fresh = last == null || !last.IsEmpty;
		ConfigurationWindow window = fresh ? new ConfigurationWindow(this) : last!;
		if (window.Load(path, out string error))
		{
			window.Activate();
			CloseRecentWindow();
			return window;
		}
		if (fresh)
			window.Window.Close();
		Alert($"Could not open “{Path.GetFileName(path)}”", error);
		return null;
	}

	internal async void Open(Window owner)
	{
		string? path = await Shell.PickFile(owner, "Open Configuration", Shell.ConfigurationFilter);
		if (path != null)
			OpenFile(path);
	}

	internal void ShowSettings()
	{
		if (m_settingsWindow == null)
		{
			m_settingsWindow = new SettingsWindow(this);
			m_settingsWindow.Window.Closed += (_, _) => m_settingsWindow = null;
			Track(m_settingsWindow.Window);
		}
		m_settingsWindow.Window.Activate();
	}

	internal void ShowErrorViewer() => ErrorViewer.Show(this);

	// Every configuration window asks about unsaved changes as it closes.
	internal void Quit()
	{
		Runner.Stop();
		foreach (Window window in m_windows.ToArray())
			window.Close();
	}

	// An alert on a window, by default the window used last.
	internal async void Alert(string heading, string body, Window? window = null)
	{
		window ??= m_windows.Count > 0 ? m_windows[^1] : null;
		if (window?.Content?.XamlRoot is not XamlRoot root)
		{
			Shell.MessageBox(heading, body);
			return;
		}
		var dialog = new ContentDialog
		{
			Title = heading,
			Content = new TextBlock { Text = body, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true },
			CloseButtonText = "Close",
			XamlRoot = root,
		};
		await Shell.ShowDialog(dialog);
	}
}

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Settings, in pages as Windows Settings shows them: General (the ROM
// folders and the folder where MAME keeps its files) and Debugger (what
// Run with Debugger uses).

using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Pinesy.Native;

namespace Pinesy;

internal sealed class SettingsWindow
{
	private readonly App m_app;
	private readonly StackPanel m_general = new() { Spacing = 4, Padding = new Thickness(24, 0, 24, 24), MaxWidth = 860 };
	private readonly StackPanel m_debugger = new() { Spacing = 4, Padding = new Thickness(24, 0, 24, 24), MaxWidth = 860 };
	private readonly ScrollViewer m_page = new();

	public Window Window { get; }

	public SettingsWindow(App app)
	{
		m_app = app;
		Window = new Window { Title = "Settings – Pinesy", ExtendsContentIntoTitleBar = true };
		Window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		Shell.OpenSize(Window, 820, 600);
		Window.SystemBackdrop = new MicaBackdrop();
		var titleBar = new TitleBar
		{
			Title = "Settings",
			IconSource = new ImageIconSource { ImageSource = new BitmapImage(new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
		};

		var navigation = new NavigationView
		{
			IsBackButtonVisible = NavigationViewBackButtonVisible.Collapsed,
			IsSettingsVisible = false,
			PaneDisplayMode = NavigationViewPaneDisplayMode.Left,
			IsPaneToggleButtonVisible = false,
			OpenPaneLength = 200,
			Content = m_page,
		};
		var general = new NavigationViewItem { Content = "General", Icon = new SymbolIcon(Symbol.Setting), Tag = m_general };
		var debugger = new NavigationViewItem { Content = "Debugger", Icon = new FontIcon { Glyph = "\uEBE8" }, Tag = m_debugger };
		navigation.MenuItems.Add(general);
		navigation.MenuItems.Add(debugger);
		navigation.SelectionChanged += (_, e) =>
		{
			if (e.SelectedItem is NavigationViewItem item)
			{
				navigation.Header = item.Content;
				m_page.Content = item.Tag;
			}
		};
		navigation.SelectedItem = general;

		var root = new Grid();
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.Children.Add(titleBar);
		Grid.SetRow(navigation, 1);
		root.Children.Add(navigation);
		Window.Content = root;
		Window.SetTitleBar(titleBar);

		BuildGeneral();
		BuildDebugger();
		m_app.Core.SettingsChanged += Rebuild;
		Window.Closed += (_, _) => m_app.Core.SettingsChanged -= Rebuild;
	}

	// The folders can change from the General page; the Debugger page's
	// controls keep their own values.
	private void Rebuild() => BuildGeneral();

	private static Border Card(Panel page, string title, string? subtitle, FrameworkElement? control)
	{
		var grid = new Grid { ColumnSpacing = 12, MinHeight = 44 };
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		var texts = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
		texts.Children.Add(new TextBlock { Text = title, TextWrapping = TextWrapping.Wrap });
		if (!string.IsNullOrEmpty(subtitle))
			texts.Children.Add(new TextBlock { Text = subtitle, Opacity = 0.7, TextWrapping = TextWrapping.Wrap,
				Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] });
		grid.Children.Add(texts);
		if (control != null)
		{
			control.VerticalAlignment = VerticalAlignment.Center;
			Grid.SetColumn(control, 1);
			grid.Children.Add(control);
		}
		var card = new Border
		{
			Child = grid,
			Padding = new Thickness(16, 8, 16, 8),
			CornerRadius = new CornerRadius(4),
			BorderThickness = new Thickness(1),
			Background = (Brush)Application.Current.Resources["CardBackgroundFillColorDefaultBrush"],
			BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
		};
		page.Children.Add(card);
		return card;
	}

	private static void Heading(Panel page, string title, string? description = null)
	{
		var texts = new StackPanel { Margin = new Thickness(0, 20, 0, 4) };
		texts.Children.Add(new TextBlock { Text = title, Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"] });
		if (description != null)
			texts.Children.Add(new TextBlock { Text = description, Opacity = 0.7, TextWrapping = TextWrapping.Wrap });
		page.Children.Add(texts);
	}

	private void BuildGeneral()
	{
		m_general.Children.Clear();
		Core core = m_app.Core;

		var add = new Button { Content = "Add Folder…" };
		add.Click += async (_, _) =>
		{
			string? path = await Shell.PickFolder(Window, "Add ROM Folder");
			if (path != null && !core.AddRomFolder(path))
				m_app.Alert("This folder cannot be a ROM folder",
					$"MAME separates ROM folders with “;”, so a folder with “;” in its path cannot be one:\n{path}", Window);
		};
		Heading(m_general, "ROM folders", "Pinesy also looks for ROMs in these folders.");
		var folders = core.RomFolders;
		foreach (string folder in folders)
		{
			var remove = new Button { Content = "Remove" };
			remove.Click += (_, _) => core.RemoveRomFolder(folder);
			Card(m_general, folder, null, remove);
		}
		Card(m_general, folders.Count == 0 ? "No ROM folders" : "Add another folder", null, add);

		string setting = core.DataFolderSetting;
		Heading(m_general, "Data folder", "MAME keeps its files here: the ROMs you add, NVRAM, settings, snapshots.");
		var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
		var choose = new Button { Content = "Choose…" };
		choose.Click += async (_, _) =>
		{
			string? path = await Shell.PickFolder(Window, "Choose Data Folder");
			if (path != null)
				core.SetDataFolder(path);
		};
		buttons.Children.Add(choose);
		if (setting.Length > 0)
		{
			var reset = new Button { Content = "Use Default" };
			reset.Click += (_, _) => core.SetDataFolder("");
			buttons.Children.Add(reset);
		}
		Card(m_general, core.DataFolder, setting.Length == 0 ? "The default" : null, buttons);
	}

	private void BuildDebugger()
	{
		m_debugger.Children.Clear();
		Core core = m_app.Core;
		Heading(m_debugger, "Run with Debugger uses",
			"GDB clients connect to these ports: the Next’s, and the Pi’s when the configuration has a Pi SD card. "
			+ "With Start paused, the Next waits at its first instruction until you continue it.");

		var windows = new RadioButton { Content = "Debugger windows", GroupName = "debugger", IsChecked = core.Debugger == "windows" };
		var stub = new RadioButton { Content = "GDB remote stub", GroupName = "debugger", IsChecked = core.Debugger == "gdbStub" };
		windows.Checked += (_, _) => { if (core.Debugger != "windows") core.Debugger = "windows"; };
		stub.Checked += (_, _) => { if (core.Debugger != "gdbStub") core.Debugger = "gdbStub"; };
		var choice = new StackPanel();
		choice.Children.Add(windows);
		choice.Children.Add(new TextBlock { Text = "MAME’s own debugger for the machine", Opacity = 0.7, Margin = new Thickness(28, -4, 0, 8),
			Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] });
		choice.Children.Add(stub);
		choice.Children.Add(new TextBlock { Text = "For a GDB client on this computer or another", Opacity = 0.7, Margin = new Thickness(28, -4, 0, 0),
			Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] });
		Card(m_debugger, "Debugger", null, choice);

		Card(m_debugger, "GDB port", null, Port(core.GdbPort, port => core.GdbPort = port));
		Card(m_debugger, "Pi GDB port", null, Port(core.PiGdbPort, port => core.PiGdbPort = port));
		var paused = new ToggleSwitch { IsOn = core.StartPaused, OnContent = "On", OffContent = "Off", MinWidth = 0 };
		paused.Toggled += (_, _) => { if (core.StartPaused != paused.IsOn) core.StartPaused = paused.IsOn; };
		Card(m_debugger, "Start paused", null, paused);

		Heading(m_debugger, "Lua channel",
			"Machine > Lua Channel opens the channel at this address: a port number, or the path of a socket. "
			+ "pinesy-lua.exe, beside Pinesy.exe, sends Lua to it.");
		var lua = new TextBox { Text = core.LuaAddress, MinWidth = 140 };
		lua.TextChanged += (_, _) => { if (lua.Text != core.LuaAddress) core.LuaAddress = lua.Text; };
		Card(m_debugger, "Address", null, lua);
	}

	private static NumberBox Port(int value, Action<int> set)
	{
		var box = new NumberBox
		{
			Minimum = CoreApi.MinGdbPort,
			Maximum = CoreApi.MaxGdbPort,
			Value = value,
			SmallChange = 1,
			SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
			MinWidth = 140,
		};
		box.ValueChanged += (_, _) =>
		{
			if (!double.IsNaN(box.Value) && (int)box.Value != value)
				set((int)box.Value);
		};
		return box;
	}
}

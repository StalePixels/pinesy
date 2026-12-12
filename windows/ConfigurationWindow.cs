// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The configuration window: the machine, its hardware, its media and
// its command line. Everything shown comes from the core's summary of
// the document's command line, asked again after every change.

using System.Text;
using System.Text.Json.Nodes;
using Microsoft.UI.Text;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Pinesy.Native;
using Windows.System;

namespace Pinesy;

internal sealed class ConfigurationWindow
{
	private const string Extension = ".pinesy";
	private static readonly Dictionary<Window, ConfigurationWindow> s_windows = [];

	private readonly App m_app;
	private readonly TitleBar m_titleBar;
	private readonly StackPanel m_form = new() { Spacing = 4, Padding = new Thickness(24, 12, 24, 24), MaxWidth = 860 };
	private readonly ScrollViewer m_scroller;
	private readonly FrameworkElement m_empty;
	private readonly FrameworkElement m_waiting;
	private readonly Grid m_content = new();
	private readonly InfoBar m_toast;
	private readonly SplitButton m_runButton;
	private readonly Button m_stopButton;
	private readonly MenuFlyoutSubItem m_recentMenu;
	private readonly List<MenuFlyoutItem> m_runItems = [];
	private readonly MenuFlyoutItem m_copyItem;
	private readonly MenuFlyoutItem m_clearNvramItem;
	private readonly ToggleMenuFlyoutItem m_luaChannelItem;
	private readonly MenuFlyoutItem m_pointerItem;
	private readonly List<MenuFlyoutItem> m_whileRunning = [];
	private TextBlock? m_commandLine;
	// the window's content has loaded, so dialogs can show on it
	private readonly TaskCompletionSource m_loaded = new();

	// the document
	private string m_machine = "";
	private List<string> m_arguments = [];
	private int m_windowSize = CoreApi.WindowFit;
	private bool m_mouse = true;
	private bool m_piPaused;
	private string? m_path;
	private bool m_modified;
	private bool m_closeConfirmed;
	// Custom was chosen for the window size, so the magnification box
	// stays while the user enters a listed magnification in it.
	private bool m_customWindowSize;
	private JsonObject? m_summary;
	// The configuration changed while a machine ran; the engine is asked
	// about it when the run ends.
	private bool m_refreshWaiting;

	public Window Window { get; }

	public string? FilePath => m_path;

	// A window with no machine and no file.
	public bool IsEmpty => m_arguments.Count == 0 && m_path == null;

	public static ConfigurationWindow? From(Window window) => s_windows.GetValueOrDefault(window);

	public ConfigurationWindow(App app)
	{
		m_app = app;
		Window = new Window { ExtendsContentIntoTitleBar = true };
		Window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		Shell.OpenSize(Window, 680, 780);
		if (Window.AppWindow.Presenter is OverlappedPresenter presenter)
		{
			presenter.PreferredMinimumWidth = Scale(420);
			presenter.PreferredMinimumHeight = Scale(320);
		}
		s_windows[Window] = this;

		m_titleBar = new TitleBar
		{
			IconSource = new ImageIconSource { ImageSource = new Microsoft.UI.Xaml.Media.Imaging.BitmapImage(
				new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
		};

		// the menus
		var menuBar = new MenuBar();
		var file = new MenuBarItem { Title = "File" };
		file.Items.Add(Item("New Configuration", () => m_app.NewConfiguration(), VirtualKey.N));
		file.Items.Add(Item("Open…", () => m_app.Open(Window), VirtualKey.O));
		m_recentMenu = new MenuFlyoutSubItem { Text = "Open Recent" };
		file.Items.Add(m_recentMenu);
		file.Items.Add(new MenuFlyoutSeparator());
		file.Items.Add(Item("Save", () => _ = Save(), VirtualKey.S));
		file.Items.Add(Item("Save As…", () => _ = SaveAs(), VirtualKey.S, VirtualKeyModifiers.Shift));
		file.Items.Add(new MenuFlyoutSeparator());
		file.Items.Add(Item("Settings", () => m_app.ShowSettings(), (VirtualKey)0xBC));   // Ctrl+,
		file.Items.Add(new MenuFlyoutSeparator());
		file.Items.Add(Item("Close", () => Window.Close(), VirtualKey.W));
		file.Items.Add(Item("Exit", () => m_app.Quit(), VirtualKey.Q));
		menuBar.Items.Add(file);

		var machine = new MenuBarItem { Title = "Machine" };
		m_runItems.Add(Item("Run", () => Run(false), VirtualKey.R));
		m_runItems.Add(Item("Run with Debugger", () => Run(true), VirtualKey.R, VirtualKeyModifiers.Shift));
		foreach (var item in m_runItems)
			machine.Items.Add(item);
		var stop = Item("Stop", () => m_app.Runner.Stop(), (VirtualKey)0xBE);   // Ctrl+.
		var reset = Item("Reset", () => m_app.Runner.Reset(false));
		var hardReset = Item("Hard Reset", () => m_app.Runner.Reset(true));
		m_pointerItem = Item("Grab Pointer", () => m_app.Runner.TogglePointer());
		m_whileRunning.AddRange([stop, reset, hardReset, m_pointerItem]);
		machine.Items.Add(stop);
		machine.Items.Add(new MenuFlyoutSeparator());
		machine.Items.Add(reset);
		machine.Items.Add(hardReset);
		machine.Items.Add(m_pointerItem);
		machine.Items.Add(new MenuFlyoutSeparator());
		m_clearNvramItem = Item("Clear NVRAM…", () => ClearNvram());
		machine.Items.Add(m_clearNvramItem);
		m_luaChannelItem = new ToggleMenuFlyoutItem { Text = "Lua Channel", IsChecked = m_app.Core.LuaChannel };
		m_luaChannelItem.Click += (_, _) => m_app.Core.LuaChannel = m_luaChannelItem.IsChecked;
		machine.Items.Add(m_luaChannelItem);
		machine.Items.Add(new MenuFlyoutSeparator());
		m_copyItem = Item("Copy Command Line", CopyCommandLine, VirtualKey.C, VirtualKeyModifiers.Shift);
		machine.Items.Add(m_copyItem);
		machine.Items.Add(Item("Error Viewer", () => m_app.ShowErrorViewer(), VirtualKey.E, VirtualKeyModifiers.Shift));
		menuBar.Items.Add(machine);

		// Run (Run with Debugger in its menu), and Stop while a machine runs
		var runFlyout = new MenuFlyout();
		runFlyout.Items.Add(Item("Run with Debugger", () => Run(true)));
		m_runButton = new SplitButton
		{
			Content = Labelled(Symbol.Play, "Run"),
			Flyout = runFlyout,
		};
		ToolTipService.SetToolTip(m_runButton, "Run this configuration");
		Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(m_runButton, "Run");
		m_runButton.Click += (_, _) => Run(false);
		m_stopButton = new Button { Content = Labelled(Symbol.Stop, "Stop"), Visibility = Visibility.Collapsed };
		ToolTipService.SetToolTip(m_stopButton, "Stop the running machine");
		m_stopButton.Click += (_, _) => m_app.Runner.Stop();
		var commands = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center,
			Margin = new Thickness(0, 0, 12, 0) };
		commands.Children.Add(m_runButton);
		commands.Children.Add(m_stopButton);

		var bar = new Grid { Padding = new Thickness(4, 0, 0, 4) };
		bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		bar.Children.Add(menuBar);
		Grid.SetColumn(commands, 1);
		bar.Children.Add(commands);

		// the content: no machine yet, waiting for a run to end, or the form
		m_empty = Status(Symbol.ThreeBars, "No machine", "Choose a machine for this configuration.");
		m_waiting = Status(Symbol.Play, "A machine is running", "This configuration opens when the running machine stops.");
		m_scroller = new ScrollViewer { Content = m_form, HorizontalScrollMode = ScrollMode.Disabled };
		m_form.HorizontalAlignment = HorizontalAlignment.Stretch;
		m_content.Children.Add(m_empty);

		m_toast = new InfoBar
		{
			IsOpen = false,
			Severity = InfoBarSeverity.Success,
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Bottom,
			Margin = new Thickness(12),
		};

		var root = new Grid();
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.Children.Add(m_titleBar);
		Grid.SetRow(bar, 1);
		root.Children.Add(bar);
		var updateBar = new UpdateBar(m_app.Updates, Window).Bar;
		Grid.SetRow(updateBar, 2);
		root.Children.Add(updateBar);
		var body = new Grid();
		body.Children.Add(m_content);
		body.Children.Add(m_toast);
		Grid.SetRow(body, 3);
		root.Children.Add(body);
		Window.Content = root;
		Window.SetTitleBar(m_titleBar);
		Window.SystemBackdrop = new MicaBackdrop();
		root.Loaded += (_, _) => m_loaded.TrySetResult();

		Window.AppWindow.Closing += OnClosing;
		Window.Closed += (_, _) =>
		{
			m_app.Runner.Changed -= OnRunnerChanged;
			m_app.Core.RecentChanged -= UpdateRecentMenu;
			m_app.Core.LuaChannelChanged -= UpdateLuaChannel;
			s_windows.Remove(Window);
		};
		m_app.Runner.Changed += OnRunnerChanged;
		m_app.Core.RecentChanged += UpdateRecentMenu;
		m_app.Core.LuaChannelChanged += UpdateLuaChannel;
		m_app.Track(Window);

		UpdateRecentMenu();
		UpdateTitle();
		UpdateActions();
	}

	public void Activate() => Window.Activate();

	private int Scale(double logical) => (int)Math.Round(logical * Win32.GetDpiForWindow(
		WinRT.Interop.WindowNative.GetWindowHandle(Window)) / 96.0);

	private static MenuFlyoutItem Item(string text, Action action, VirtualKey key = VirtualKey.None,
		VirtualKeyModifiers modifiers = VirtualKeyModifiers.None)
	{
		var item = new MenuFlyoutItem { Text = text };
		item.Click += (_, _) => action();
		if (key != VirtualKey.None)
			item.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = key, Modifiers = VirtualKeyModifiers.Control | modifiers });
		return item;
	}

	private static StackPanel Labelled(Symbol symbol, string text) => new()
	{
		Orientation = Orientation.Horizontal,
		Spacing = 8,
		Children = { new SymbolIcon(symbol), new TextBlock { Text = text } },
	};

	private static FrameworkElement Status(Symbol symbol, string title, string description)
	{
		var panel = new StackPanel { HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, Spacing = 8 };
		panel.Children.Add(new SymbolIcon(symbol) { Opacity = 0.6 });
		panel.Children.Add(new TextBlock { Text = title, Style = (Style)Application.Current.Resources["SubtitleTextBlockStyle"],
			HorizontalAlignment = HorizontalAlignment.Center });
		panel.Children.Add(new TextBlock { Text = description, Opacity = 0.7, HorizontalAlignment = HorizontalAlignment.Center });
		return panel;
	}

	private void Show(FrameworkElement view)
	{
		if (m_content.Children.Count == 1 && m_content.Children[0] == view)
			return;
		m_content.Children.Clear();
		m_content.Children.Add(view);
	}

	//------------------------------------------------------------
	//  The document
	//------------------------------------------------------------

	private string MachineName => m_summary?["machine"]?["name"]?.GetValue<string>() ?? "";

	private string Title
	{
		get
		{
			if (m_path != null)
				return Path.GetFileNameWithoutExtension(m_path);
			return MachineName.Length > 0 ? MachineName : "Untitled";
		}
	}

	private void UpdateTitle()
	{
		string shown = (m_modified ? "• " : "") + Title;
		m_titleBar.Title = shown;
		string machine = MachineName;
		m_titleBar.Subtitle = machine == Title ? "" : machine;
		Window.Title = shown + " – Pinesy";
	}

	private bool CanRun => !m_app.Runner.Running && m_summary?["canRun"]?.GetValue<bool>() == true && !m_refreshWaiting;

	private void UpdateActions()
	{
		bool running = m_app.Runner.Running;
		bool canRun = CanRun;
		m_runButton.IsEnabled = canRun;
		foreach (var item in m_runItems)
			item.IsEnabled = canRun;
		foreach (var item in m_whileRunning)
			item.IsEnabled = running;
		m_copyItem.IsEnabled = m_arguments.Count > 0;
		// MAME writes NVRAM when a machine exits, so it is not cleared while one runs
		m_clearNvramItem.IsEnabled = !running && m_arguments.Count > 0;
		m_stopButton.Visibility = running ? Visibility.Visible : Visibility.Collapsed;
		m_form.IsHitTestVisible = !running;
		m_form.Opacity = running ? 0.5 : 1;
		m_pointerItem.Text = m_app.Runner.PointerHeld ? "Release Pointer" : "Grab Pointer";
		m_pointerItem.KeyboardAccelerators.Clear();
	}

	private void OnRunnerChanged()
	{
		if (!m_app.Runner.Running && m_refreshWaiting)
			Refresh();
		UpdateActions();
	}

	// Machine > Lua Channel in every window shows the one channel, and
	// the command line shows its switch
	private void UpdateLuaChannel()
	{
		m_luaChannelItem.IsChecked = m_app.Core.LuaChannel;
		if (m_commandLine != null)
			m_commandLine.Text = CommandLine();
	}

	private void UpdateRecentMenu()
	{
		m_recentMenu.Items.Clear();
		var entries = m_app.Core.RecentConfigurations;
		foreach (var entry in entries)
		{
			string path = entry?["path"]?.GetValue<string>() ?? "";
			var item = new MenuFlyoutItem { Text = entry?["name"]?.GetValue<string>() ?? path };
			ToolTipService.SetToolTip(item, path);
			item.Click += (_, _) => m_app.OpenFile(path);
			m_recentMenu.Items.Add(item);
		}
		if (entries.Count > 0)
			m_recentMenu.Items.Add(new MenuFlyoutSeparator());
		var clear = new MenuFlyoutItem { Text = "Clear Menu", IsEnabled = entries.Count > 0 };
		clear.Click += (_, _) => m_app.Core.ClearRecent();
		m_recentMenu.Items.Add(clear);
	}

	// Asks for the machine, with the machine picker. A new configuration
	// with no machine closes with its picker.
	public async void ChooseMachine()
	{
		await m_loaded.Task;
		JsonObject? machine = await MachinePicker.Choose(m_app, Window);
		if (machine == null)
		{
			if (IsEmpty)
				Window.Close();
			return;
		}
		m_machine = machine["id"]!.GetValue<string>();
		SetArguments(m_app.Core.NewConfiguration(m_machine));
	}

	// Reads a .pinesy file into this window. False, with the reason in
	// error, when the file cannot be read.
	public bool Load(string path, out string error)
	{
		string text;
		try
		{
			text = File.ReadAllText(path, Encoding.UTF8);
		}
		catch (Exception e) when (e is IOException or UnauthorizedAccessException)
		{
			error = e.Message;
			return false;
		}
		if (JsonNode.Parse(Core.ReadDocument(text) ?? "null") is not JsonObject document)
		{
			error = "The file is not a configuration this version of Pinesy can read.";
			return false;
		}
		m_machine = document["machine"]?.GetValue<string>() ?? "";
		m_arguments = Core.List(document["arguments"]?.ToJsonString());
		m_windowSize = document["windowSize"]?.GetValue<int>() ?? CoreApi.WindowFit;
		m_mouse = document["mouse"]?.GetValue<bool>() ?? true;
		m_piPaused = document["piPaused"]?.GetValue<bool>() ?? false;
		m_path = path;
		m_modified = false;
		m_summary = null;
		error = "";
		Refresh();
		m_app.Core.NoteRecent(path);
		return true;
	}

	private void SetArguments(List<string> arguments)
	{
		if (!arguments.SequenceEqual(m_arguments))
		{
			m_arguments = arguments;
			m_modified = true;
		}
		// also when nothing changed: a choice the engine refused shows the
		// configuration's real value again
		Refresh();
	}

	// Controls are rebuilt after an edit, so the edit runs after the event
	// of the control that asked for it has returned.
	private void Edit(Func<List<string>> change)
	{
		m_app.Dispatcher.TryEnqueue(() =>
		{
			if (s_windows.ContainsKey(Window) && !m_app.Runner.Running)
				SetArguments(change());
		});
	}

	private void Refresh()
	{
		if (m_arguments.Count == 0)
		{
			m_summary = null;
			m_refreshWaiting = false;
			Show(m_empty);
		}
		else if (m_app.Runner.Running)
		{
			// the engine must not be asked while a machine runs
			m_refreshWaiting = true;
			if (m_summary == null)
				Show(m_waiting);
		}
		else
		{
			m_refreshWaiting = false;
			m_summary = m_app.Core.Summary(m_arguments, m_machine);
			string? id = m_summary["machine"]?["id"]?.GetValue<string>();
			if (id != null && id != m_machine)
			{
				m_machine = id;
				m_modified = true;
			}
			BuildForm(m_summary);
			Show(m_scroller);
		}
		UpdateTitle();
		UpdateActions();
	}

	private void Modified()
	{
		m_modified = true;
		UpdateTitle();
	}

	//------------------------------------------------------------
	//  The form
	//------------------------------------------------------------

	private static string Text(JsonNode? node) => node?.GetValue<string>() ?? "";

	private static bool HasUnknownYear(string year) => year.Contains('?');

	private void BuildForm(JsonObject summary)
	{
		m_form.Children.Clear();
		m_commandLine = null;

		string errors = Text(summary["errors"]).TrimEnd();
		string warnings = Text(summary["warnings"]).TrimEnd();
		if (errors.Length > 0)
			m_form.Children.Add(Message("This configuration cannot run", errors, InfoBarSeverity.Error));
		if (warnings.Length > 0)
			m_form.Children.Add(Message("The emulator warns", warnings, InfoBarSeverity.Informational));
		MachineGroup(summary);
		if (summary["hardware"] is JsonArray hardware && hardware.Count > 0)
			HardwareGroup(hardware);
		if (summary["media"] is JsonArray media && media.Count > 0)
			MediaGroup(summary, media);
		CommandLineGroup();
	}

	private static InfoBar Message(string title, string text, InfoBarSeverity severity) => new()
	{
		Title = title,
		Content = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true,
			Margin = new Thickness(0, 0, 0, 12) },
		Severity = severity,
		IsOpen = true,
		IsClosable = false,
		Margin = new Thickness(0, 8, 0, 0),
	};

	private void Heading(string title, string? description = null, FrameworkElement? suffix = null)
	{
		var grid = new Grid { Margin = new Thickness(0, 20, 0, 4) };
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		var texts = new StackPanel();
		texts.Children.Add(new TextBlock { Text = title, Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"],
			TextWrapping = TextWrapping.Wrap });
		if (!string.IsNullOrEmpty(description))
			texts.Children.Add(new TextBlock { Text = description, Opacity = 0.7, TextWrapping = TextWrapping.Wrap });
		grid.Children.Add(texts);
		if (suffix != null)
		{
			Grid.SetColumn(suffix, 1);
			grid.Children.Add(suffix);
		}
		m_form.Children.Add(grid);
	}

	// A row of the form, as Windows Settings draws one: a card with the
	// title (and a subtitle) at the left and the control at the right.
	private Border Card(string title, string? subtitle, FrameworkElement? control, int depth = 0, bool problem = false)
	{
		var grid = new Grid { ColumnSpacing = 12, MinHeight = 44 };
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		var texts = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
		texts.Children.Add(new TextBlock { Text = title, TextWrapping = TextWrapping.Wrap });
		if (!string.IsNullOrEmpty(subtitle))
		{
			var sub = new TextBlock { Text = subtitle, TextWrapping = TextWrapping.Wrap,
				Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] };
			if (problem)
				sub.Foreground = (Brush)Application.Current.Resources["SystemFillColorCriticalBrush"];
			else
				sub.Opacity = 0.7;
			texts.Children.Add(sub);
		}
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
			Margin = new Thickness(24 * depth, 0, 0, 0),
			CornerRadius = new CornerRadius(4),
			BorderThickness = new Thickness(1),
			Background = (Brush)Application.Current.Resources["CardBackgroundFillColorDefaultBrush"],
			BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
		};
		m_form.Children.Add(card);
		return card;
	}

	private static ComboBox Choices(IReadOnlyList<string> labels, int selected, Action<int> chosen)
	{
		var combo = new ComboBox { MinWidth = 200, MaxWidth = 340 };
		foreach (string label in labels)
			combo.Items.Add(label);
		combo.SelectedIndex = selected;
		combo.SelectionChanged += (_, _) =>
		{
			if (combo.SelectedIndex >= 0)
				chosen(combo.SelectedIndex);
		};
		return combo;
	}

	private void MachineGroup(JsonObject summary)
	{
		JsonNode? machine = summary["machine"];
		string name = machine != null ? Text(machine["name"]) : Text(summary["driver"]);
		var lines = new List<string>();
		string detail = "";
		string manufacturer = machine != null ? Text(machine["manufacturer"]) : "";
		if (manufacturer.Length > 0 && !manufacturer.StartsWith('<'))
			detail = manufacturer;
		string year = Text(summary["year"]);
		if (year.Length > 0 && !HasUnknownYear(year))
			detail += (detail.Length == 0 ? "" : ", ") + year;
		if (detail.Length > 0)
			lines.Add(detail);
		if (summary["preliminary"]?.GetValue<bool>() == true)
			lines.Add("The emulation of this machine is not complete.");
		Heading(name, string.Join("\n", lines));

		string driver = Text(summary["driver"]);
		if (summary["models"] is JsonArray models && models.Count > 1)
		{
			var labels = new List<string>();
			int selected = -1;
			foreach (var model in models)
			{
				if (Text(model?["driver"]) == driver)
					selected = labels.Count;
				string modelYear = Text(model?["year"]);
				labels.Add(HasUnknownYear(modelYear) ? Text(model?["label"]) : $"{Text(model?["label"])} ({modelYear})");
			}
			Card("Model", null, Choices(labels, selected, index =>
			{
				string chosen = Text(models[index]?["driver"]);
				if (chosen != driver)
					Edit(() => m_app.Core.SetDriver(m_arguments, chosen));
			}));
		}

		var roms = new List<JsonNode?>();
		if (summary["roms"] is JsonArray own)
			roms.AddRange(own);
		if (summary["variantROMs"] is JsonArray variants)
			roms.AddRange(variants);
		if (roms.Count > 1)
		{
			JsonNode? current = summary["currentROM"];
			int selected = roms.FindIndex(rom => current != null && Text(rom?["driver"]) == Text(current["driver"])
				&& rom?["bios"]?.ToJsonString() == current["bios"]?.ToJsonString());
			Card("ROM", null, Choices(roms.Select(rom => Text(rom?["label"])).ToList(), selected, index =>
			{
				if (index == selected)
					return;
				string romDriver = Text(roms[index]?["driver"]);
				string? bios = roms[index]?["bios"]?.GetValue<string>();
				Edit(() => m_app.Core.SetRom(m_arguments, romDriver, bios));
			}));
		}

		// the window size: the core's choices, and a magnification box for Custom
		var choices = new List<int> { CoreApi.WindowFit, CoreApi.WindowFullScreen };
		var sizes = new List<string> { "Fit to screen", "Full screen" };
		for (int magnification = 1; magnification <= CoreApi.WindowListedMagnifications; magnification++)
		{
			choices.Add(magnification);
			sizes.Add($"{magnification}×");
		}
		choices.Add(CoreApi.WindowCustom);
		sizes.Add("Custom");
		int choice = CoreApi.pinesy_core_window_choice(m_windowSize, m_customWindowSize ? 1 : 0);
		var number = new NumberBox
		{
			Minimum = 1,
			Maximum = int.MaxValue,
			SmallChange = 1,
			SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
			Value = CoreApi.pinesy_core_window_size_for_choice(CoreApi.WindowCustom, m_windowSize),
			MinWidth = 140,
		};
		Border? magnificationCard = null;
		void SetWindowSize(int size)
		{
			if (size == m_windowSize)
				return;
			m_windowSize = size;
			Modified();
		}
		Card("Window size", null, Choices(sizes, choices.IndexOf(choice), index =>
		{
			int chosen = choices[index];
			m_customWindowSize = chosen == CoreApi.WindowCustom;
			SetWindowSize(CoreApi.pinesy_core_window_size_for_choice(chosen, m_windowSize));
			if (m_customWindowSize)
				number.Value = m_windowSize;
			magnificationCard!.Visibility = m_customWindowSize ? Visibility.Visible : Visibility.Collapsed;
		}));
		number.ValueChanged += (_, _) =>
		{
			if (double.IsNaN(number.Value))
				return;
			if (CoreApi.pinesy_core_window_choice(m_windowSize, m_customWindowSize ? 1 : 0) != CoreApi.WindowCustom)
				return;
			SetWindowSize(CoreApi.pinesy_core_window_size_for_choice(CoreApi.WindowCustom, (int)number.Value));
		};
		magnificationCard = Card("Magnification", null, number, 1);
		magnificationCard.Visibility = choice == CoreApi.WindowCustom ? Visibility.Visible : Visibility.Collapsed;

		// the mouse setting, for a machine that takes a mouse
		if (summary["mouse"]?.GetValue<bool>() == true)
		{
			var toggle = new ToggleSwitch { IsOn = m_mouse, OnContent = "On", OffContent = "Off", MinWidth = 0 };
			toggle.Toggled += (_, _) =>
			{
				if (toggle.IsOn == m_mouse)
					return;
				m_mouse = toggle.IsOn;
				Modified();
				if (m_commandLine != null)
					m_commandLine.Text = CommandLine();
			};
			Card("Mouse", null, toggle);
		}
	}

	private void HardwareGroup(JsonArray hardware)
	{
		Heading("Hardware");
		foreach (var row in hardware)
		{
			if (row is not JsonObject item)
				continue;
			int depth = item["depth"]?.GetValue<int>() ?? 0;
			string label = Text(item["label"]);
			JsonNode slot = item["slot"]!;
			string slotName = Text(slot["name"]);
			string current = Text(slot["current"]);
			if (item["fixedText"] is JsonNode fixedText)
			{
				Card(label, null, new TextBlock { Text = fixedText.GetValue<string>(), Opacity = 0.7 }, depth);
			}
			else
			{
				var values = new List<string>();
				var labels = new List<string>();
				foreach (var option in item["choices"] as JsonArray ?? [])
				{
					values.Add(Text(option?["value"]));
					labels.Add(Text(option?["label"]));
				}
				int found = values.IndexOf(current);
				if (found < 0)
				{
					values.Add(current);
					labels.Add(slot["currentdescription"]?.GetValue<string>() ?? current);
					found = values.Count - 1;
				}
				string? meantFor = item["meantFor"]?.GetValue<string>();
				Card(label, meantFor != null ? "Made for: " + meantFor : null, Choices(labels, found, index =>
				{
					string card = values[index];
					if (card != current)
						Edit(() => m_app.Core.SetSlot(m_arguments, slotName, card));
				}), depth);
			}

			if (item["roms"] is JsonArray roms && roms.Count > 0)
			{
				var values = roms.Select(rom => Text(rom?["value"])).ToList();
				string currentRom = Text(item["currentROM"]);
				Card("ROM", null, Choices(roms.Select(rom => Text(rom?["label"])).ToList(), values.IndexOf(currentRom), index =>
				{
					string bios = values[index];
					if (bios != currentRom)
						Edit(() => m_app.Core.SetCardRom(m_arguments, slotName, bios));
				}), depth + 1);
			}
		}
	}

	private void MediaGroup(JsonObject summary, JsonArray media)
	{
		Heading("Media");
		var missingFiles = Core.List(summary["missingFiles"]?.ToJsonString());
		var sdProblems = summary["sdCardProblems"] as JsonObject;
		string piSdCard = Text(summary["piSDCard"]);
		foreach (var row in media)
		{
			if (row?["media"] is not JsonObject device)
				continue;
			string name = Text(device["name"]);
			string current = Text(device["current"]);
			bool mandatory = device["mandatory"]?.GetValue<bool>() == true;
			var extensions = Core.List(device["extensionList"]?.ToJsonString());
			string problem = "";
			if (mandatory && current.Length == 0)
				problem = "This machine needs a file here before it can run.";
			else if (missingFiles.Contains(name))
				problem = "File not found: " + current;
			else if (sdProblems?[name] is JsonNode sd)
				problem = sd.GetValue<string>();
			// a problem is the subtitle, in place of the extensions
			string subtitle = problem.Length > 0 ? problem : string.Join(" ", extensions.Select(e => "." + e));

			var controls = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
			if (problem.Length > 0)
			{
				var icon = new FontIcon { Glyph = "\uE7BA", Foreground = (Brush)Application.Current.Resources["SystemFillColorCriticalBrush"],
					VerticalAlignment = VerticalAlignment.Center };
				ToolTipService.SetToolTip(icon, problem);
				controls.Children.Add(icon);
			}
			var fileName = new TextBlock
			{
				Text = current.Length == 0 ? "Empty" : Path.GetFileName(current),
				TextTrimming = TextTrimming.CharacterEllipsis,
				MaxWidth = 220,
				VerticalAlignment = VerticalAlignment.Center,
				Opacity = current.Length == 0 ? 0.6 : 1,
			};
			if (current.Length > 0)
				ToolTipService.SetToolTip(fileName, current);
			controls.Children.Add(fileName);
			var choose = new Button { Content = "Choose…" };
			string interfaceName = Text(device["interface"]);
			choose.Click += (_, _) => ChooseMedia(name, interfaceName, extensions);
			controls.Children.Add(choose);
			if (current.Length > 0)
			{
				var eject = new Button { Content = new FontIcon { Glyph = "\uF847", FontSize = 14 } };
				ToolTipService.SetToolTip(eject, "Remove the file");
				// an icon has no name of its own for UI Automation
				Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(eject, "Remove the file");
				eject.Click += (_, _) => Edit(() => Core.SetMedia(m_arguments, name, null));
				controls.Children.Add(eject);
			}
			Card(Text(row["label"]), subtitle, controls, 0, problem.Length > 0);

			// the Pi pause setting, next to the Pi's SD card
			if (name == piSdCard)
			{
				var paused = new ToggleSwitch { IsOn = m_piPaused, OnContent = "On", OffContent = "Off", MinWidth = 0 };
				paused.Toggled += (_, _) =>
				{
					if (paused.IsOn == m_piPaused)
						return;
					m_piPaused = paused.IsOn;
					Modified();
				};
				Card("Pi starts paused", "With Run with Debugger, the Pi waits at its first instruction until you continue it.",
					paused, 1);
			}
		}
	}

	private void CommandLineGroup()
	{
		var copy = new Button { Content = new FontIcon { Glyph = "\uE8C8", FontSize = 14 } };
		ToolTipService.SetToolTip(copy, "Copy Command Line");
		Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(copy, "Copy Command Line");
		copy.Click += (_, _) => CopyCommandLine();
		Heading("Command line", null, copy);
		m_commandLine = new TextBlock
		{
			Text = CommandLine(),
			FontFamily = new FontFamily("Cascadia Mono, Consolas"),
			TextWrapping = TextWrapping.Wrap,
			IsTextSelectionEnabled = true,
		};
		m_form.Children.Add(new Border
		{
			Child = m_commandLine,
			Padding = new Thickness(16, 12, 16, 12),
			CornerRadius = new CornerRadius(4),
			BorderThickness = new Thickness(1),
			Background = (Brush)Application.Current.Resources["CardBackgroundFillColorDefaultBrush"],
			BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
		});
	}

	private bool TakesMouse => m_summary?["mouse"]?.GetValue<bool>() == true;

	private string CommandLine() => m_app.Core.CopyCommandLine(m_arguments, false, TakesMouse, m_mouse);

	// "All files" is there because MAME opens files with extensions that
	// its list for the device leaves out, such as .img SD card images.
	private async void ChooseMedia(string name, string interfaceName, List<string> extensions)
	{
		var filters = new List<Shell.Filter>();
		if (extensions.Count > 0)
			filters.Add(new Shell.Filter("Files for this device", extensions));
		filters.Add(new Shell.Filter("All files", []));
		string? path = await Shell.PickFile(Window, "Choose a File", filters);
		if (path == null || !s_windows.ContainsKey(Window))
			return;
		if (interfaceName == "sdcard" && Core.SdCardProblem(path) is string problem && problem.Length > 0)
		{
			m_app.Alert("This SD card image cannot be used", problem, Window);
			return;
		}
		Edit(() => Core.SetMedia(m_arguments, name, path));
	}

	//------------------------------------------------------------
	//  Actions
	//------------------------------------------------------------

	// Runs the configuration, with the debugger when debug is true. It does
	// nothing while a machine runs or when the configuration cannot run.
	public void Run(bool debug)
	{
		if (!CanRun)
			return;
		m_app.Runner.Start(Title, m_arguments, debug, m_windowSize, TakesMouse, m_mouse, m_piPaused);
	}

	private void CopyCommandLine()
	{
		if (m_arguments.Count == 0)
			return;
		Shell.CopyText(CommandLine());
		Toast("Command line copied");
	}

	private async void Toast(string text)
	{
		m_toast.Title = text;
		m_toast.IsOpen = true;
		await Task.Delay(3000);
		if (m_toast.Title == text)
			m_toast.IsOpen = false;
	}

	private bool Write(string path)
	{
		string? text = Core.WriteDocument(m_machine, m_arguments, m_windowSize, m_mouse, m_piPaused);
		try
		{
			File.WriteAllText(path, text ?? "", new UTF8Encoding(false));
		}
		catch (Exception e) when (e is IOException or UnauthorizedAccessException)
		{
			m_app.Alert($"Could not save “{Path.GetFileName(path)}”", e.Message, Window);
			return false;
		}
		m_path = path;
		m_modified = false;
		UpdateTitle();
		m_app.Core.NoteRecent(path);
		return true;
	}

	private async Task<bool> Save()
	{
		if (m_arguments.Count == 0)
			return false;
		if (m_path == null)
			return await SaveAs();
		return Write(m_path);
	}

	private async Task<bool> SaveAs()
	{
		if (m_arguments.Count == 0)
			return false;
		string? path = await Shell.PickSaveFile(Window, "Save Configuration", Shell.ConfigurationFilter, Title + Extension);
		if (path == null || !s_windows.ContainsKey(Window))
			return false;
		if (!path.EndsWith(Extension, StringComparison.OrdinalIgnoreCase))
			path += Extension;
		return Write(path);
	}

	private async void ClearNvram()
	{
		if (m_app.Runner.Running || m_arguments.Count == 0)
			return;
		var dialog = new ContentDialog
		{
			Title = $"Clear the NVRAM of “{Title}”?",
			Content = "The NVRAM that MAME saved for this machine is deleted. You cannot undo this.",
			PrimaryButtonText = "Clear NVRAM",
			CloseButtonText = "Cancel",
			DefaultButton = ContentDialogButton.Close,
			XamlRoot = Window.Content.XamlRoot,
		};
		if (await Shell.ShowDialog(dialog) != ContentDialogResult.Primary || m_app.Runner.Running)
			return;
		if (!m_app.Core.ClearNvram(m_arguments))
			m_app.Alert("The NVRAM could not be cleared", "A file in the NVRAM folder could not be deleted.", Window);
	}

	private async void OnClosing(AppWindow sender, AppWindowClosingEventArgs e)
	{
		if (m_closeConfirmed || !m_modified || m_arguments.Count == 0)
			return;
		e.Cancel = true;
		var dialog = new ContentDialog
		{
			Title = $"Do you want to save changes to “{Title}”?",
			Content = "Your changes are lost if you don’t save them.",
			PrimaryButtonText = "Save",
			SecondaryButtonText = "Don’t Save",
			CloseButtonText = "Cancel",
			DefaultButton = ContentDialogButton.Primary,
			XamlRoot = Window.Content.XamlRoot,
		};
		ContentDialogResult result = await Shell.ShowDialog(dialog);
		if (result == ContentDialogResult.None)
			return;
		if (result == ContentDialogResult.Primary && !await Save())
			return;
		m_closeConfirmed = true;
		Window.Close();
	}
}

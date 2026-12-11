// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// MAME's debugger in WinUI windows: the debugger "windows", which the
// engine hands its stops to (pinesy_set_debugger_host()). The windows
// follow MAME's own debuggers. The console window has the registers,
// the disassembly at the program counter, the console's output and a
// command line, and the Debug menu (Run, the steps, Break, the resets).
// The Windows menu opens memory, disassembly, log and points windows,
// as many as are wanted. Every window closes with the machine.

using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Pinesy.Native;
using Windows.System;

namespace Pinesy;

internal static unsafe class Debugger
{
	private static App? s_app;
	private static ConsoleWindow? s_console;
	private static readonly List<DebuggerWindow> s_windows = [];
	private static long s_lastUpdate;

	// The debugger's host, for every run that follows.
	public static void Install(App app)
	{
		s_app = app;
		var host = new PinesyDebuggerHost
		{
			Stop = &OnStop,
			Pump = &OnPump,
			Update = &OnUpdate,
			End = &OnEnd,
		};
		Engine.SetDebuggerHost(&host);
	}

	public static void Add(DebuggerWindow window)
	{
		s_windows.Add(window);
		window.Window.Closed += (_, _) => s_windows.Remove(window);
	}

	[UnmanagedCallersOnly]
	private static void OnStop(void* context, int first)
	{
		try
		{
			if (s_console == null && s_app != null)
			{
				s_console = new ConsoleWindow(s_app);
				Add(s_console);
				s_console.Window.Closed += (_, _) => s_console = null;
			}
			foreach (DebuggerWindow window in s_windows)
				window.Stopped();
			if (first != 0)
				s_console?.Window.Activate();
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	[UnmanagedCallersOnly]
	private static void OnPump(void* context)
	{
		try
		{
			MachineLoop.PumpOnce();
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	// While the machine runs: the windows' views, about 20 times a second.
	// With -video none no frame pumps the app's events, so this does.
	[UnmanagedCallersOnly]
	private static void OnUpdate(void* context)
	{
		try
		{
			long now = Environment.TickCount64;
			if (now - s_lastUpdate < 50)
				return;
			s_lastUpdate = now;
			foreach (DebuggerWindow window in s_windows.ToArray())
				window.Refresh();
			MachineLoop.PumpOnce();
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	[UnmanagedCallersOnly]
	private static void OnEnd(void* context)
	{
		try
		{
			foreach (DebuggerWindow window in s_windows.ToArray())
				window.CloseWithMachine();
			s_windows.Clear();
			s_console = null;
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	public static string CpuName() => Engine.Text(context => Engine.DebugCpuName(&Engine.ReceiveText, (void*)context));

	public static List<string> Sources(DebugView view, out int current)
	{
		int index = -1;
		string json = Engine.Text(context => index = Engine.DebugViewSources(view.Handle, &Engine.ReceiveText, (void*)context));
		current = index;
		return Core.List(json);
	}
}

// A window of the debugger, with its views.
internal abstract class DebuggerWindow
{
	protected readonly App m_app;
	protected readonly List<DebugView> m_views = [];
	private bool m_closing;

	public Window Window { get; }

	protected DebuggerWindow(App app, string title, int width, int height)
	{
		m_app = app;
		Window = new Window { Title = title + " – Pinesy Debugger", ExtendsContentIntoTitleBar = true };
		Window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		double scale = Win32.GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(Window)) / 96.0;
		Window.AppWindow.Resize(new Windows.Graphics.SizeInt32((int)(width * scale), (int)(height * scale)));
		Window.Closed += (_, _) =>
		{
			foreach (DebugView view in m_views)
				view.Dispose();
			m_views.Clear();
		};
	}

	protected DebugView View(int type)
	{
		var view = new DebugView(type);
		m_views.Add(view);
		return view;
	}

	// The window's content, under a title bar with the window's title.
	protected void Build(string title, UIElement content, UIElement? bar = null)
	{
		var titleBar = new TitleBar
		{
			Title = title,
			IconSource = new ImageIconSource { ImageSource = new BitmapImage(new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
		};
		var root = new Grid();
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.Children.Add(titleBar);
		if (bar != null)
		{
			Grid.SetRow((FrameworkElement)bar, 1);
			root.Children.Add(bar);
		}
		Grid.SetRow((FrameworkElement)content, 2);
		root.Children.Add(content);
		Window.Content = root;
		Window.SetTitleBar(titleBar);
		Window.Activate();
	}

	// A CPU stopped.
	public virtual void Stopped() => Refresh();

	public virtual void Refresh()
	{
		foreach (DebugView view in m_views)
			view.Refresh();
	}

	// The machine has gone: the views go first, then the window.
	public void CloseWithMachine()
	{
		if (m_closing)
			return;
		m_closing = true;
		foreach (DebugView view in m_views)
			view.Dispose();
		m_views.Clear();
		Window.Close();
	}

	protected static MenuFlyoutItem Item(string text, Action action, VirtualKey key = VirtualKey.None,
		VirtualKeyModifiers modifiers = VirtualKeyModifiers.None)
	{
		var item = new MenuFlyoutItem { Text = text };
		item.Click += (_, _) => action();
		if (key != VirtualKey.None)
			item.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = key, Modifiers = modifiers });
		return item;
	}

	// The Windows menu, in every debugger window.
	protected MenuBarItem WindowsMenu()
	{
		var menu = new MenuBarItem { Title = "Windows" };
		menu.Items.Add(Item("New Memory Window", () => Debugger.Add(new MemoryWindow(m_app)), VirtualKey.M, VirtualKeyModifiers.Control));
		menu.Items.Add(Item("New Disassembly Window", () => Debugger.Add(new DisassemblyWindow(m_app)), VirtualKey.D, VirtualKeyModifiers.Control));
		menu.Items.Add(Item("New Error Log Window", () => Debugger.Add(new LogWindow(m_app)), VirtualKey.L, VirtualKeyModifiers.Control));
		menu.Items.Add(Item("New Points Window", () => Debugger.Add(new PointsWindow(m_app)), VirtualKey.B, VirtualKeyModifiers.Control));
		return menu;
	}

	protected static Border Framed(UIElement child) => new()
	{
		Child = child,
		BorderThickness = new Thickness(1),
		BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
		Margin = new Thickness(4),
	};

	// A source list for a view: the CPUs or memory spaces it can show.
	protected static ComboBox SourceList(DebugView view)
	{
		var box = new ComboBox { MinWidth = 220, Margin = new Thickness(4) };
		List<string> names = Debugger.Sources(view, out int shown);
		foreach (string name in names)
			box.Items.Add(name);
		box.SelectedIndex = shown;
		box.SelectionChanged += (_, _) =>
		{
			if (box.SelectedIndex >= 0 && view.Handle != 0)
			{
				Engine.DebugViewSetSource(view.Handle, box.SelectedIndex);
				view.Refresh();
			}
		};
		return box;
	}

	// An expression box: Enter sets the view's address expression.
	protected static TextBox ExpressionBox(DebugView view, string start)
	{
		var box = new TextBox { Text = start, MinWidth = 200, Margin = new Thickness(4), PlaceholderText = "Address" };
		box.KeyDown += (_, e) =>
		{
			if (e.Key != VirtualKey.Enter || view.Handle == 0)
				return;
			Engine.DebugViewSetExpression(view.Handle, box.Text);
			view.Refresh();
			e.Handled = true;
		};
		if (view.Handle != 0)
			Engine.DebugViewSetExpression(view.Handle, start);
		return box;
	}
}

// The console: registers, the disassembly at the PC, the console's
// output and the command line.
internal sealed class ConsoleWindow : DebuggerWindow
{
	private readonly DebugView m_state;
	private readonly DebugView m_disassembly;
	private readonly DebugView m_console;
	private readonly TextBox m_command;
	private readonly List<string> m_history = [];
	private int m_historyIndex;

	public ConsoleWindow(App app) : base(app, "Debugger", 1000, 720)
	{
		m_state = View(Engine.DebugState);
		m_disassembly = View(Engine.DebugDisassembly);
		m_console = View(Engine.DebugConsole);
		Engine.DebugViewSetExpression(m_disassembly.Handle, "curpc");

		var debug = new MenuBarItem { Title = "Debug" };
		debug.Items.Add(Item("Run", () => Command("go"), VirtualKey.F5));
		debug.Items.Add(Item("Run to Next CPU", () => Command("next"), VirtualKey.F6));
		debug.Items.Add(Item("Run until Next Interrupt", () => Command("gint"), VirtualKey.F7));
		debug.Items.Add(Item("Run until VBLANK", () => Command("gvblank"), VirtualKey.F8));
		debug.Items.Add(new MenuFlyoutSeparator());
		debug.Items.Add(Item("Step Into", () => Command("step"), VirtualKey.F11));
		debug.Items.Add(Item("Step Over", () => Command("over"), VirtualKey.F10));
		debug.Items.Add(Item("Step Out", () => Command("out"), VirtualKey.F11, VirtualKeyModifiers.Shift));
		debug.Items.Add(Item("Break", Engine.DebugBreak, VirtualKey.Cancel, VirtualKeyModifiers.Control));
		debug.Items.Add(new MenuFlyoutSeparator());
		debug.Items.Add(Item("Soft Reset", () => Engine.Reset(0), VirtualKey.F3));
		debug.Items.Add(Item("Hard Reset", () => Engine.Reset(1), VirtualKey.F3, VirtualKeyModifiers.Shift));
		var menuBar = new MenuBar();
		menuBar.Items.Add(debug);
		menuBar.Items.Add(WindowsMenu());

		m_command = new TextBox
		{
			FontFamily = new FontFamily("Cascadia Mono, Consolas"),
			PlaceholderText = "Command (help for the list)",
			Margin = new Thickness(4),
		};
		m_command.KeyDown += OnCommandKey;

		var grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(240) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(3, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(2, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		var state = Framed(m_state);
		Grid.SetRowSpan(state, 2);
		grid.Children.Add(state);
		var disassembly = Framed(m_disassembly);
		Grid.SetColumn(disassembly, 1);
		grid.Children.Add(disassembly);
		var console = Framed(m_console);
		Grid.SetColumn(console, 1);
		Grid.SetRow(console, 1);
		grid.Children.Add(console);
		Grid.SetRow(m_command, 2);
		Grid.SetColumnSpan(m_command, 2);
		grid.Children.Add(m_command);

		Build("Debugger", grid, menuBar);
		m_command.Focus(FocusState.Programmatic);
	}

	public override void Stopped()
	{
		// the views follow the CPU the debugger shows
		Engine.DebugViewSetSourceForCpu(m_state.Handle);
		Engine.DebugViewSetSourceForCpu(m_disassembly.Handle);
		Window.Title = $"Debugger: {Debugger.CpuName()} – Pinesy";
		base.Stopped();
	}

	private void Command(string command)
	{
		Engine.DebugCommand(command);
		Refresh();
	}

	// Enter runs the command; an empty line steps, as in MAME's own
	// debuggers. Up and Down go through the commands run before.
	private void OnCommandKey(object sender, KeyRoutedEventArgs e)
	{
		switch (e.Key)
		{
		case VirtualKey.Enter:
			string text = m_command.Text.Trim();
			if (text.Length == 0)
			{
				Command("step");
			}
			else
			{
				m_history.Remove(text);
				m_history.Add(text);
				Command(text);
			}
			m_historyIndex = m_history.Count;
			m_command.Text = "";
			e.Handled = true;
			break;
		case VirtualKey.Up when m_history.Count > 0:
			m_historyIndex = Math.Max(0, m_historyIndex - 1);
			m_command.Text = m_history[m_historyIndex];
			m_command.SelectionStart = m_command.Text.Length;
			e.Handled = true;
			break;
		case VirtualKey.Down when m_history.Count > 0:
			m_historyIndex = Math.Min(m_history.Count, m_historyIndex + 1);
			m_command.Text = m_historyIndex < m_history.Count ? m_history[m_historyIndex] : "";
			m_command.SelectionStart = m_command.Text.Length;
			e.Handled = true;
			break;
		}
	}
}

internal sealed class MemoryWindow : DebuggerWindow
{
	public MemoryWindow(App app) : base(app, "Memory", 720, 520)
	{
		DebugView view = View(Engine.DebugMemory);
		Engine.DebugViewSetSourceForCpu(view.Handle);
		var format = new ComboBox { Margin = new Thickness(4) };
		int[] formats = [1, 2, 4, 8];
		foreach (int bytes in formats)
			format.Items.Add($"{bytes}-byte chunks");
		format.SelectedIndex = 0;
		format.SelectionChanged += (_, _) =>
		{
			if (view.Handle == 0 || format.SelectedIndex < 0)
				return;
			Engine.DebugViewSetMemory(view.Handle, formats[format.SelectedIndex], 16 / formats[format.SelectedIndex], 0, 0);
			view.Refresh();
		};
		var bar = new StackPanel { Orientation = Orientation.Horizontal };
		bar.Children.Add(SourceList(view));
		bar.Children.Add(ExpressionBox(view, "0"));
		bar.Children.Add(format);
		var menuBar = new MenuBar();
		menuBar.Items.Add(WindowsMenu());
		var top = new StackPanel();
		top.Children.Add(menuBar);
		top.Children.Add(bar);
		Build("Memory", Framed(view), top);
	}
}

internal sealed class DisassemblyWindow : DebuggerWindow
{
	public DisassemblyWindow(App app) : base(app, "Disassembly", 720, 520)
	{
		DebugView view = View(Engine.DebugDisassembly);
		Engine.DebugViewSetSourceForCpu(view.Handle);
		var column = new ComboBox { Margin = new Thickness(4) };
		foreach (string name in new[] { "No right column", "Raw opcodes", "Decrypted opcodes", "Comments" })
			column.Items.Add(name);
		column.SelectedIndex = 1;
		column.SelectionChanged += (_, _) =>
		{
			if (view.Handle == 0 || column.SelectedIndex < 0)
				return;
			Engine.DebugViewSetDisassembly(view.Handle, column.SelectedIndex);
			view.Refresh();
		};
		var bar = new StackPanel { Orientation = Orientation.Horizontal };
		bar.Children.Add(SourceList(view));
		bar.Children.Add(ExpressionBox(view, "curpc"));
		bar.Children.Add(column);
		var menuBar = new MenuBar();
		menuBar.Items.Add(WindowsMenu());
		var top = new StackPanel();
		top.Children.Add(menuBar);
		top.Children.Add(bar);
		Build("Disassembly", Framed(view), top);
	}
}

internal sealed class LogWindow : DebuggerWindow
{
	public LogWindow(App app) : base(app, "Error Log", 720, 420)
	{
		var menuBar = new MenuBar();
		menuBar.Items.Add(WindowsMenu());
		Build("Error Log", Framed(View(Engine.DebugLog)), menuBar);
	}
}

// Breakpoints, watchpoints, registerpoints and exception points, one tab
// each.
internal sealed class PointsWindow : DebuggerWindow
{
	public PointsWindow(App app) : base(app, "Points", 720, 420)
	{
		// The tabs are only the strip; the views fill a grid below it, as
		// a tab's own content is only as tall as it asks to be.
		var tabs = new TabView { IsAddTabButtonVisible = false, CanReorderTabs = false };
		var views = new Grid();
		(int type, string name)[] kinds =
		[
			(Engine.DebugBreakpoints, "Breakpoints"),
			(Engine.DebugWatchpoints, "Watchpoints"),
			(Engine.DebugRegisterPoints, "Registerpoints"),
			(Engine.DebugExceptionPoints, "Exception points"),
		];
		foreach ((int type, string name) in kinds)
		{
			tabs.TabItems.Add(new TabViewItem { Header = name, IsClosable = false });
			Border view = Framed(View(type));
			view.Visibility = views.Children.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
			views.Children.Add(view);
		}
		tabs.SelectionChanged += (_, _) =>
		{
			for (int i = 0; i < views.Children.Count; i++)
				views.Children[i].Visibility = i == tabs.SelectedIndex ? Visibility.Visible : Visibility.Collapsed;
		};
		tabs.SelectedIndex = 0;
		var menuBar = new MenuBar();
		menuBar.Items.Add(WindowsMenu());
		var top = new StackPanel();
		top.Children.Add(menuBar);
		top.Children.Add(tabs);
		Build("Points", views, top);
	}
}

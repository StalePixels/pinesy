// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// MAME's debugger in WinUI windows: the debugger "windows", which the
// engine hands its stops to (pinesy_set_debugger_host()). The windows,
// their titles, menus, options and keys follow MAME's Qt debugger
// (src/osd/modules/debugger/qt). The console window has the registers,
// the disassembly at the program counter, the console's output and a
// command line. Every window has the Debug menu, which opens memory,
// disassembly, log, points and devices windows, as many as are wanted,
// and every window closes with the machine.
//
// The windows' layout goes in MAME's debugger configuration, the
// <debugger> element of the machine's .cfg file, as MAME's own debuggers
// keep theirs: a <window> element for each window, with MAME's names
// (src/osd/modules/debugger/xmlconfig.cpp). MAME saves it as the machine
// exits, and the next run with the debugger opens the same windows, at
// the same places and sizes, showing the same things.

using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using System.Xml;
using System.Xml.Linq;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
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
	// the saved layout, until the first stop opens its windows
	private static XElement? s_layout;
	// the text of the last layout given to the engine
	private static nint s_savedText;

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
			SaveLayout = &OnSaveLayout,
			RestoreLayout = &OnRestoreLayout,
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
				XElement? layout = s_layout;
				s_layout = null;
				List<XElement> windows = layout?.Elements("window").ToList() ?? [];
				s_console = new ConsoleWindow(s_app, windows.FirstOrDefault(w => DebuggerWindow.TypeOf(w) == ConsoleWindow.LayoutType));
				Add(s_console);
				s_console.Window.Closed += (_, _) => s_console = null;
				foreach (XElement window in windows)
				{
					DebuggerWindow? opened = DebuggerWindow.TypeOf(window) switch
					{
						MemoryWindow.LayoutType => new MemoryWindow(s_app, window),
						DisassemblyWindow.LayoutType => new DisassemblyWindow(s_app, window),
						LogWindow.LayoutType => new LogWindow(s_app, window),
						PointsWindow.LayoutType => new PointsWindow(s_app, window),
						DevicesWindow.LayoutType => new DevicesWindow(s_app, window),
						DeviceWindow.LayoutType => new DeviceWindow(s_app, window, null),
						_ => null,
					};
					if (opened != null)
						Add(opened);
				}
			}
			// windows hidden by Run and Hide Debugger come back
			foreach (DebuggerWindow window in s_windows.ToArray())
			{
				window.Show();
				window.Stopped();
			}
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
			RefreshAll();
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
			s_layout = null;
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	// The saved layout, as MAME's configuration holds it: the windows open
	// at the first stop.
	[UnmanagedCallersOnly]
	private static void OnRestoreLayout(void* context, byte* xml)
	{
		try
		{
			s_layout = null;
			string? text = Marshal.PtrToStringUTF8((nint)xml);
			if (!string.IsNullOrEmpty(text))
				s_layout = XDocument.Parse(text).Root;
		}
		catch (XmlException)
		{
			s_layout = null;   // a layout that cannot be read opens the console alone
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	// The open windows' layout, the console first, for MAME to save.
	[UnmanagedCallersOnly]
	private static byte* OnSaveLayout(void* context)
	{
		try
		{
			var layout = new XElement("debugger");
			IEnumerable<DebuggerWindow> windows = s_windows.OrderBy(w => w is ConsoleWindow ? 0 : 1);
			foreach (DebuggerWindow window in windows)
				layout.Add(window.Save());
			if (s_savedText != 0)
				Marshal.FreeCoTaskMem(s_savedText);
			s_savedText = Marshal.StringToCoTaskMemUTF8(layout.ToString(SaveOptions.DisableFormatting));
			return (byte*)s_savedText;
		}
		catch (Exception e)
		{
			Program.Fail(e);
			return null;
		}
	}

	public static void RefreshAll()
	{
		foreach (DebuggerWindow window in s_windows.ToArray())
			window.Refresh();
	}

	// A console command, then every view brought up to date.
	public static void Command(string command)
	{
		Engine.DebugCommand(command);
		RefreshAll();
	}

	// Run And Hide Debugger: the windows come back at the next stop.
	public static void RunAndHide()
	{
		Command("go");
		foreach (DebuggerWindow window in s_windows.ToArray())
			window.Hide();
	}

	public static string CpuName() => Engine.Text(context => Engine.DebugCpuName(&Engine.ReceiveText, (void*)context));

	// The console's title, as MAME's Qt debugger gives it: the system's
	// short name, then the name and tag of the CPU the debugger shows.
	public static string ConsoleTitle()
	{
		string tag = CpuName();
		var system = Json(context => Engine.DebugDevice(":", &Engine.ReceiveText, (void*)context)) as JsonObject;
		var cpu = Json(context => Engine.DebugDevice(tag, &Engine.ReceiveText, (void*)context)) as JsonObject;
		return $"Debug: {(string?)system?["shortname"]} - {(string?)cpu?["name"]} '{tag}'";
	}

	public static string Expression(DebugView view) =>
		Engine.Text(context => Engine.DebugViewExpression(view.Handle, &Engine.ReceiveText, (void*)context));

	public static List<string> Sources(DebugView view, out int current)
	{
		int index = -1;
		string json = Engine.Text(context => index = Engine.DebugViewSources(view.Handle, &Engine.ReceiveText, (void*)context));
		current = index;
		return Core.List(json);
	}

	public static JsonNode? Json(Action<nint> call)
	{
		string text = Engine.Text(call);
		return text.Length == 0 ? null : JsonNode.Parse(text);
	}
}

// The commands or expressions typed before, newest first, as MAME's Qt
// debugger keeps them: at most 100, and never the newest twice in a row.
// Up and Down go through them, and Down past the newest gives back what
// was typed before Up.
internal sealed class CommandHistory
{
	private const int Capacity = 100;
	private readonly List<string> m_history = [];   // the newest first
	private string? m_current;
	private int m_position = -1;

	public void Add(string entry)
	{
		if (m_history.Count == 0 || m_history[0] != entry)
		{
			while (m_history.Count >= Capacity)
				m_history.RemoveAt(m_history.Count - 1);
			m_history.Insert(0, entry);
		}
		m_position = 0;
	}

	public string? Previous(string current)
	{
		if (m_position + 1 >= m_history.Count)
			return null;
		if (m_position < 0)
			m_current = current;
		return m_history[++m_position];
	}

	public string? Next()
	{
		if (m_position > 0)
			return m_history[--m_position];
		if (m_position == 0 && m_current != null && m_history[0] != m_current)
		{
			m_position--;
			return m_current;
		}
		return null;
	}

	// The text was edited: Up starts again from the newest.
	public void Edit()
	{
		if (m_position == 0)
			m_position--;
	}

	public void Reset()
	{
		m_position = -1;
		m_current = null;
	}

	// In the layout, oldest first. MAME's configuration files put each item
	// on a line of its own, indented.
	public void Save(XElement element) =>
		element.Add(new XElement("history", Enumerable.Reverse(m_history).Select(entry => new XElement("item", entry))));

	public void Restore(XElement element)
	{
		Reset();
		m_history.Clear();
		foreach (XElement item in element.Element("history")?.Elements("item") ?? [])
		{
			string entry = item.Value.Trim();
			if (entry.Length == 0)
				continue;
			while (m_history.Count >= Capacity)
				m_history.RemoveAt(m_history.Count - 1);
			m_history.Insert(0, entry);
		}
	}
}

// A one-line text box with a history: Enter gives its text, Up and Down
// go through the history, Escape does what the window says.
internal sealed class HistoryBox
{
	private bool m_setting;

	public TextBox Box { get; }
	public CommandHistory History { get; } = new();

	// Enter, with true for the main keyboard's Enter, false for the keypad's
	public Action<bool>? Entered { get; set; }
	public Action? Escaped { get; set; }

	public HistoryBox(string placeholder)
	{
		Box = new TextBox { MinWidth = 200, Margin = new Thickness(4), PlaceholderText = placeholder };
		// TextChanging comes at once, TextChanged later, after a text the
		// window set
		Box.TextChanging += (_, e) =>
		{
			if (!m_setting && e.IsContentChanging)
				History.Edit();
		};
		// before the text box's own keys, which take Up and Down
		Box.PreviewKeyDown += OnKey;
	}

	public string Text
	{
		get => Box.Text;
		set
		{
			m_setting = true;
			Box.Text = value;
			m_setting = false;
		}
	}

	public void SelectAll() => Box.SelectAll();

	private void Recall(string? entry)
	{
		if (entry == null)
			return;
		Text = entry;
		Box.SelectionStart = entry.Length;
	}

	private void OnKey(object sender, KeyRoutedEventArgs e)
	{
		switch (e.Key)
		{
		case VirtualKey.Enter:
			Entered?.Invoke(!e.KeyStatus.IsExtendedKey);
			break;
		case VirtualKey.Escape:
			Escaped?.Invoke();
			History.Reset();
			break;
		case VirtualKey.Up:
			Recall(History.Previous(Box.Text));
			break;
		case VirtualKey.Down:
			Recall(History.Next());
			break;
		default:
			return;
		}
		e.Handled = true;
	}
}

// A radio group of menu items: one value of several, as a menu shows it.
internal sealed class Choice
{
	// RadioMenuFlyoutItem's groups are the app's, not a menu's
	private readonly string m_group = Guid.NewGuid().ToString("N");
	private readonly List<(int Value, RadioMenuFlyoutItem Item)> m_items = [];
	private readonly Action<int> m_changed;

	public int Value { get; private set; }

	public Choice(int initial, Action<int> changed)
	{
		Value = initial;
		m_changed = changed;
	}

	public RadioMenuFlyoutItem Item(string text, int value, VirtualKey key = VirtualKey.None,
		VirtualKeyModifiers modifiers = VirtualKeyModifiers.None)
	{
		var item = new RadioMenuFlyoutItem { Text = text, GroupName = m_group, IsChecked = value == Value };
		item.Click += (_, _) => Choose(value);
		DebuggerWindow.Remember(item, () => Choose(value));
		if (key != VirtualKey.None)
			item.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = key, Modifiers = modifiers });
		m_items.Add((value, item));
		return item;
	}

	// As a click on the item: the window acts on the new value.
	public void Choose(int value)
	{
		Show(value);
		m_changed(value);
	}

	// The value checked, and nothing more.
	public void Show(int value)
	{
		Value = value;
		foreach ((int v, RadioMenuFlyoutItem item) in m_items)
			item.IsChecked = v == value;
	}
}

// A window of the debugger, with its views.
internal abstract unsafe class DebuggerWindow
{
	protected readonly App m_app;
	protected readonly List<DebugView> m_views = [];
	private readonly XElement? m_layout;
	private bool m_closing;

	public Window Window { get; }

	// MAME's number for the kind of window (xmlconfig.h), in the layout.
	protected abstract int Type { get; }

	// A window as the layout had it, or a new one with layout null.
	protected DebuggerWindow(App app, string title, int width, int height, XElement? layout)
	{
		m_app = app;
		m_layout = layout;
		Window = new Window { Title = title, ExtendsContentIntoTitleBar = true };
		Window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		Shell.OpenSize(Window, width, height);
		Window.Closed += (_, _) =>
		{
			foreach (DebugView view in m_views)
				view.Dispose();
			m_views.Clear();
		};
	}

	protected bool Closing => m_closing;

	protected DebugView View(int type)
	{
		var view = new DebugView(type);
		m_views.Add(view);
		return view;
	}

	private TitleBar? m_titleBar;

	// The window's title, in the title bar and on the taskbar.
	protected void SetTitle(string title)
	{
		Window.Title = title;
		if (m_titleBar != null)
			m_titleBar.Title = title;
	}

	// The window's content, under a title bar with the window's title.
	protected void Build(UIElement content, UIElement? bar = null)
	{
		var titleBar = m_titleBar = new TitleBar
		{
			Title = Window.Title,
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
		if (m_layout != null)
			Place(m_layout);
		Window.Activate();
		if (m_layout != null)
		{
			Restore(m_layout);
			SelectionView?.RestoreSelection(m_layout);
		}
	}

	// The menu bar, above the window's own bar when it has one.
	protected static UIElement Top(MenuBar menuBar, UIElement? bar)
	{
		if (bar == null)
			return menuBar;
		var top = new StackPanel();
		top.Children.Add(menuBar);
		top.Children.Add(bar);
		return top;
	}

	//------------------------------------------------------------
	//  The layout
	//------------------------------------------------------------

	public static int TypeOf(XElement window) => Number(window, "type") ?? 0;

	protected static int? Number(XElement element, string name) =>
		int.TryParse((string?)element.Attribute(name), out int value) ? value : null;

	// The window's element in the layout.
	public XElement Save()
	{
		var element = new XElement("window", new XAttribute("type", Type));
		if (Window.AppWindow.Presenter is not OverlappedPresenter { State: OverlappedPresenterState.Minimized })
		{
			element.Add(new XAttribute("position_x", Window.AppWindow.Position.X),
				new XAttribute("position_y", Window.AppWindow.Position.Y),
				new XAttribute("size_x", Window.AppWindow.Size.Width),
				new XAttribute("size_y", Window.AppWindow.Size.Height));
		}
		SaveDetails(element);
		SelectionView?.SaveSelection(element);
		SaveHistory(element);
		return element;
	}

	// The window's place and size from the layout, kept inside the work
	// area of the screen it was on, which can have changed since.
	private void Place(XElement element)
	{
		if (Number(element, "position_x") is not int x || Number(element, "position_y") is not int y
				|| Number(element, "size_x") is not int width || Number(element, "size_y") is not int height
				|| width <= 0 || height <= 0)
			return;
		var saved = new Windows.Graphics.RectInt32(x, y, width, height);
		Windows.Graphics.RectInt32 work = DisplayArea.GetFromRect(saved, DisplayAreaFallback.Nearest).WorkArea;
		width = Math.Min(width, work.Width);
		height = Math.Min(height, work.Height);
		x = Math.Clamp(x, work.X, work.X + work.Width - width);
		y = Math.Clamp(y, work.Y, work.Y + work.Height - height);
		Window.AppWindow.MoveAndResize(new Windows.Graphics.RectInt32(x, y, width, height));
	}

	// The view whose cursor the layout keeps, as MAME's own debuggers do.
	protected virtual DebugView? SelectionView => null;

	// What the window shows, besides its place: in the layout, and back.
	// The history goes after the cursor, as MAME's own debuggers write it.
	protected virtual void SaveDetails(XElement element)
	{
	}

	protected virtual void SaveHistory(XElement element)
	{
	}

	protected virtual void Restore(XElement element)
	{
	}

	// A CPU stopped.
	public virtual void Stopped() => Refresh();

	public virtual void Refresh()
	{
		foreach (DebugView view in m_views)
			view.Refresh();
	}

	public virtual void Hide() => Window.AppWindow.Hide();

	public virtual void Show()
	{
		if (!Window.AppWindow.IsVisible)
			Window.AppWindow.Show(false);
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

	// Close Window (Ctrl+W).
	protected virtual void CloseWindow() => Window.Close();

	// The action of each menu item, for another window that takes the
	// items' keys: a floating dock.
	private static readonly ConditionalWeakTable<MenuFlyoutItem, Action> s_actions = new();

	public static void Remember(MenuFlyoutItem item, Action action) => s_actions.AddOrUpdate(item, action);

	// The keys of the menu bar's items, as accelerators of another
	// element, which act as the items do.
	protected static void MirrorKeys(UIElement element, MenuBar menuBar)
	{
		void Walk(IList<MenuFlyoutItemBase> items)
		{
			foreach (MenuFlyoutItemBase item in items)
			{
				if (item is MenuFlyoutSubItem sub)
					Walk(sub.Items);
				else if (item is MenuFlyoutItem menuItem && s_actions.TryGetValue(menuItem, out Action? action))
				{
					foreach (KeyboardAccelerator key in menuItem.KeyboardAccelerators)
					{
						var copy = new KeyboardAccelerator { Key = key.Key, Modifiers = key.Modifiers };
						copy.Invoked += (_, e) =>
						{
							if (menuItem.IsEnabled)
								action();
							e.Handled = true;
						};
						element.KeyboardAccelerators.Add(copy);
					}
				}
			}
		}
		foreach (MenuBarItem top in menuBar.Items)
			Walk(top.Items);
	}

	// accessKey: the letter that chooses the item in its open menu
	protected static MenuFlyoutItem Item(string text, Action action, VirtualKey key = VirtualKey.None,
		VirtualKeyModifiers modifiers = VirtualKeyModifiers.None, string? accessKey = null)
	{
		var item = new MenuFlyoutItem { Text = text };
		if (accessKey != null)
			item.AccessKey = accessKey;
		item.Click += (_, _) => action();
		Remember(item, action);
		if (key != VirtualKey.None)
			item.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = key, Modifiers = modifiers });
		return item;
	}

	// A menu item that is on or off. Its state is its Tag, apart from
	// IsChecked, so that a click and its key both change it once.
	protected static ToggleMenuFlyoutItem Toggle(string text, bool on, Action<bool> changed, VirtualKey key = VirtualKey.None,
		VirtualKeyModifiers modifiers = VirtualKeyModifiers.None)
	{
		var item = new ToggleMenuFlyoutItem { Text = text, IsChecked = on, Tag = on };
		void Click()
		{
			bool state = !(bool)item.Tag;
			SetToggle(item, state);
			changed(state);
		}
		item.Click += (_, _) => Click();
		Remember(item, Click);
		if (key != VirtualKey.None)
			item.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = key, Modifiers = modifiers });
		return item;
	}

	// A toggle's state, set as it is shown, with no action.
	protected static void SetToggle(ToggleMenuFlyoutItem item, bool on)
	{
		item.Tag = on;
		item.IsChecked = on;
	}

	// The menu bar every debugger window starts with: the Debug menu.
	protected MenuBar Menus()
	{
		var menuBar = new MenuBar();
		menuBar.Items.Add(DebugMenu());
		return menuBar;
	}

	// The Debug menu of MAME's Qt debugger, in every window: the new
	// windows, running, stepping, the resets, and closing.
	private MenuBarItem DebugMenu()
	{
		var debug = new MenuBarItem { Title = "Debug", AccessKey = "D" };
		debug.Items.Add(Item("New Memory Window", OpenMemory, VirtualKey.M, VirtualKeyModifiers.Control, "M"));
		debug.Items.Add(Item("New Disassembly Window", OpenDisassembly, VirtualKey.D, VirtualKeyModifiers.Control, "D"));
		debug.Items.Add(Item("New Error Log Window", () => Open(new LogWindow(m_app, null)), VirtualKey.L, VirtualKeyModifiers.Control, "L"));
		debug.Items.Add(Item("New (Break|Watch)points Window", () => Open(new PointsWindow(m_app, null)), VirtualKey.B, VirtualKeyModifiers.Control, "B"));
		debug.Items.Add(Item("New Devices Window", () => Open(new DevicesWindow(m_app, null)), accessKey: "E"));
		debug.Items.Add(new MenuFlyoutSeparator());
		debug.Items.Add(Item("Run", () => Debugger.Command("go"), VirtualKey.F5));
		debug.Items.Add(Item("Run And Hide Debugger", Debugger.RunAndHide, VirtualKey.F12));
		debug.Items.Add(Item("Run to Next CPU", () => Debugger.Command("next"), VirtualKey.F6));
		debug.Items.Add(Item("Run to Next Interrupt on This CPU", () => Debugger.Command("gint"), VirtualKey.F7));
		debug.Items.Add(Item("Run to Next VBlank", () => Debugger.Command("gvblank"), VirtualKey.F8));
		debug.Items.Add(new MenuFlyoutSeparator());
		debug.Items.Add(Item("Step Into", () => Debugger.Command("step"), VirtualKey.F11));
		debug.Items.Add(Item("Step Over", () => Debugger.Command("over"), VirtualKey.F10));
		debug.Items.Add(Item("Step Out", () => Debugger.Command("out"), VirtualKey.F11, VirtualKeyModifiers.Shift));
		debug.Items.Add(Item("Break", Engine.DebugBreak, VirtualKey.Cancel, VirtualKeyModifiers.Control));
		debug.Items.Add(new MenuFlyoutSeparator());
		// a soft reset, then a step: the CPU stops at the start again
		debug.Items.Add(Item("Soft Reset", () =>
		{
			Engine.Reset(0);
			Debugger.Command("step");
		}, VirtualKey.F3));
		debug.Items.Add(Item("Hard Reset", () => Engine.Reset(1), VirtualKey.F3, VirtualKeyModifiers.Shift));
		debug.Items.Add(new MenuFlyoutSeparator());
		debug.Items.Add(Item("Close Window", CloseWindow, VirtualKey.W, VirtualKeyModifiers.Control, "W"));
		debug.Items.Add(Item("Quit", () => Engine.RequestExit(), VirtualKey.Q, VirtualKeyModifiers.Control, "Q"));
		return debug;
	}

	// A window opened from this one: 100 pixels right of and below it, as
	// in MAME's Qt debugger.
	protected void Open(DebuggerWindow window)
	{
		Debugger.Add(window);
		double scale = Win32.GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(Window)) / 96.0;
		Windows.Graphics.PointInt32 at = Window.AppWindow.Position;
		int offset = (int)Math.Round(100 * scale);
		window.Window.AppWindow.Move(new Windows.Graphics.PointInt32(at.X + offset, at.Y + offset));
		Shell.OpenSize(window.Window, window.Window.AppWindow.Size.Width / scale, window.Window.AppWindow.Size.Height / scale);
	}

	protected virtual void OpenMemory() => Open(new MemoryWindow(m_app, null));

	protected virtual void OpenDisassembly() => Open(new DisassemblyWindow(m_app, null));

	protected static Border Framed(UIElement child) => new()
	{
		Child = child,
		BorderThickness = new Thickness(1),
		BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
		Margin = new Thickness(4),
	};

	// A source list for a view: the CPUs or memory spaces it can show.
	protected static ComboBox SourceList(DebugView view, Action? changed = null)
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
				changed?.Invoke();
				view.Refresh();
			}
		};
		return box;
	}

	// A source list's choice from the layout, when the list has it.
	protected static void RestoreSource(ComboBox box, int? index)
	{
		if (index is int i && i >= 0 && i < box.Items.Count)
			box.SelectedIndex = i;
	}

	// The address box of a memory or disassembly view: Enter sets the
	// view's expression and keeps it in the history; Escape gives back the
	// expression the view has.
	protected static HistoryBox ExpressionBox(DebugView view, string start)
	{
		var box = new HistoryBox("Address");
		box.Entered = _ => SubmitExpression(view, box);
		box.Escaped = () =>
		{
			box.Text = Debugger.Expression(view);
			box.SelectAll();
		};
		box.Text = start;
		if (view.Handle != 0)
			Engine.DebugViewSetExpression(view.Handle, start);
		return box;
	}

	protected static void SubmitExpression(DebugView view, HistoryBox box)
	{
		string expression = box.Text;
		if (view.Handle != 0)
		{
			Engine.DebugViewSetExpression(view.Handle, expression);
			view.Refresh();
		}
		box.SelectAll();
		if (expression.Length > 0)
			box.History.Add(expression);
	}

	// The expression the layout has, as if typed and entered.
	protected static void RestoreExpression(XElement element, DebugView view, HistoryBox box)
	{
		// MAME's configuration files put an element's text on a line of its own
		if (element.Element("expression")?.Value.Trim() is string expression)
		{
			box.Text = expression;
			SubmitExpression(view, box);
		}
	}

	protected static void SaveExpression(XElement element, DebugView view) =>
		element.Add(new XElement("expression", Debugger.Expression(view)));
}

// The Options menu's breakpoint items, for a disassembly view: their text
// and whether they can be used follow the line at the cursor.
internal sealed class BreakpointItems
{
	public MenuFlyoutItem Toggle { get; }
	public MenuFlyoutItem Enable { get; }
	public MenuFlyoutItem RunToCursor { get; }

	public BreakpointItems(Action toggle, Action enable, Action runToCursor)
	{
		Toggle = new MenuFlyoutItem { Text = "Toggle Breakpoint at Cursor" };
		Toggle.Click += (_, _) => toggle();
		DebuggerWindow.Remember(Toggle, toggle);
		Toggle.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = VirtualKey.F9 });
		Enable = new MenuFlyoutItem { Text = "Disable Breakpoint at Cursor" };
		Enable.Click += (_, _) => enable();
		DebuggerWindow.Remember(Enable, enable);
		Enable.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = VirtualKey.F9, Modifiers = VirtualKeyModifiers.Shift });
		RunToCursor = new MenuFlyoutItem { Text = "Run to Cursor" };
		RunToCursor.Click += (_, _) => runToCursor();
		DebuggerWindow.Remember(RunToCursor, runToCursor);
		RunToCursor.KeyboardAccelerators.Add(new KeyboardAccelerator { Key = VirtualKey.F4 });
	}

	// haveCursor: the cursor is on a line the items act on
	public void Update(bool haveCursor, pinesy_debug_cursor_t cursor)
	{
		bool haveBreakpoint = haveCursor && cursor.breakpoint >= 0;
		Toggle.Text = haveBreakpoint ? "Clear Breakpoint at Cursor" : haveCursor ? "Set Breakpoint at Cursor" : "Toggle Breakpoint at Cursor";
		Enable.Text = !haveBreakpoint || cursor.breakpoint_enabled != 0 ? "Disable Breakpoint at Cursor" : "Enable Breakpoint at Cursor";
		Toggle.IsEnabled = haveCursor;
		Enable.IsEnabled = haveBreakpoint;
		RunToCursor.IsEnabled = haveCursor;
	}

	public void AddTo(MenuBarItem menu)
	{
		menu.Items.Add(Toggle);
		menu.Items.Add(Enable);
		menu.Items.Add(RunToCursor);
	}

	// The right column of a disassembly (MAME's disasm_right_column), as
	// MAME's debuggers offer it.
	public static void AddRightColumn(MenuBarItem menu, Choice column)
	{
		menu.Items.Add(column.Item("Raw Opcodes", 1, VirtualKey.R, VirtualKeyModifiers.Control));
		menu.Items.Add(column.Item("Encrypted Opcodes", 2, VirtualKey.E, VirtualKeyModifiers.Control));
		menu.Items.Add(column.Item("Comments", 3, VirtualKey.N, VirtualKeyModifiers.Control));
	}

	public static bool IsRightColumn(int? column) => column is >= 1 and <= 3;
}

// The console: registers, the disassembly at the PC, the console's
// output and the command line.
internal sealed class ConsoleWindow : DebuggerWindow
{
	private readonly DebugView m_state;
	private readonly DebugView m_disassembly;
	private readonly DebugView m_console;
	private readonly HistoryBox m_command;
	private readonly Choice m_rightColumn;
	private readonly BreakpointItems m_breakpoints;
	private readonly MenuBar m_menuBar;
	private readonly Grid m_grid;
	private readonly Dock m_processor = new("processor", vertical: false) { Size = 240 };
	private readonly Dock m_dasm = new("dasm", vertical: true);
	private bool m_closingDocks;
	private const double GripSize = 4;
	private const double MinimumSize = 50;

	// A console dock: a title bar over its view, in the console or
	// floating in a window of its own, as a QDockWidget in the Qt
	// debugger. Its size is the processor dock's width or the dasm dock's
	// height, in effective pixels, kept while it is hidden or floating. The
	// dasm dock takes three fifths of the height until the first layout
	// fixes it; from then on the console takes any change in the window's
	// size, as in the Qt debugger. The floating window's size is in
	// effective pixels, its place in screen pixels.
	private sealed class Dock(string name, bool vertical)
	{
		public readonly string Name = name;
		public readonly bool Vertical = vertical;
		public FrameworkElement Frame = null!;
		public ResizeGrip Grip = null!;
		public ToggleMenuFlyoutItem Item = null!;
		public Window? Float;
		public Grid? FloatRoot;
		public double Size = double.NaN;
		public double FloatWidth = double.NaN;
		public double FloatHeight = double.NaN;
		public int? FloatX;
		public int? FloatY;

		public bool Shown => (bool)Item.Tag;
		public bool Docked => Shown && Float == null;
	}
	private readonly List<MenuFlyoutSubItem> m_images = [];
	private readonly List<MenuFlyoutItem> m_unmount = [];

	public const int LayoutType = 1;
	protected override int Type => LayoutType;
	protected override DebugView SelectionView => m_disassembly;

	public ConsoleWindow(App app, XElement? layout) : base(app, "Debug", 1000, 600, layout)
	{
		m_state = View(Engine.DebugState);
		m_disassembly = View(Engine.DebugDisassembly);
		m_console = View(Engine.DebugConsole);
		Engine.DebugViewSetExpression(m_disassembly.Handle, "curpc");

		var menuBar = Menus();

		var options = new MenuBarItem { Title = "Options", AccessKey = "O" };
		m_breakpoints = new BreakpointItems(ToggleBreakpoint, EnableBreakpoint, RunToCursor);
		m_breakpoints.AddTo(options);
		options.Items.Add(new MenuFlyoutSeparator());
		m_rightColumn = new Choice(1, column =>
		{
			if (m_disassembly.Handle == 0)
				return;
			Engine.DebugViewSetDisassembly(m_disassembly.Handle, column);
			m_disassembly.Refresh();
		});
		BreakpointItems.AddRightColumn(options, m_rightColumn);
		menuBar.Items.Add(options);

		ImagesMenu(menuBar);

		m_command = new HistoryBox("Command (help for the list)");
		m_command.Entered = Execute;
		m_command.Escaped = () => m_command.Text = "";

		// the processor dock at the left, at full height, the dasm dock above
		// the console, each with a grip at its edge that resizes it
		var grid = m_grid = new Grid();
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(m_processor.Size) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(GripSize) });
		grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(3, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(GripSize) });
		grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(2, GridUnitType.Star) });
		grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		m_processor.Frame = DockFrame(m_processor, Framed(m_state));
		Grid.SetRowSpan(m_processor.Frame, 3);
		grid.Children.Add(m_processor.Frame);
		m_processor.Grip = new ResizeGrip(vertical: false);
		AutomationProperties.SetName(m_processor.Grip, "processor size");
		Grid.SetColumn(m_processor.Grip, 1);
		Grid.SetRowSpan(m_processor.Grip, 3);
		grid.Children.Add(m_processor.Grip);
		m_dasm.Frame = DockFrame(m_dasm, Framed(m_disassembly));
		Grid.SetColumn(m_dasm.Frame, 2);
		grid.Children.Add(m_dasm.Frame);
		m_dasm.Grip = new ResizeGrip(vertical: true);
		AutomationProperties.SetName(m_dasm.Grip, "dasm size");
		Grid.SetColumn(m_dasm.Grip, 2);
		Grid.SetRow(m_dasm.Grip, 1);
		grid.Children.Add(m_dasm.Grip);
		var console = Framed(m_console);
		Grid.SetColumn(console, 2);
		Grid.SetRow(console, 2);
		grid.Children.Add(console);
		Grid.SetRow(m_command.Box, 3);
		Grid.SetColumnSpan(m_command.Box, 3);
		grid.Children.Add(m_command.Box);

		var docks = new MenuBarItem { Title = "Docks", AccessKey = "K" };
		docks.Items.Add(m_processor.Item = Toggle("processor", true, _ => Apply(m_processor)));
		docks.Items.Add(m_dasm.Item = Toggle("dasm", true, _ => Apply(m_dasm)));
		menuBar.Items.Add(docks);
		m_menuBar = menuBar;

		m_processor.Grip.Size0 = () => m_processor.Size;
		m_dasm.Grip.Size0 = () => double.IsNaN(m_dasm.Size) ? grid.RowDefinitions[0].ActualHeight : m_dasm.Size;
		foreach (Dock dock in Docks)
		{
			Dock d = dock;
			d.Grip.Moved = size =>
			{
				d.Size = Math.Clamp(size, MinimumSize, MaxSize(d));
				Apply(d);
			};
		}
		grid.SizeChanged += (_, _) =>
		{
			if (double.IsNaN(m_dasm.Size) && m_dasm.Docked && grid.RowDefinitions[0].ActualHeight > 0)
				m_dasm.Size = grid.RowDefinitions[0].ActualHeight;
			foreach (Dock d in Docks)
			{
				if (d.Size > MaxSize(d))
					d.Size = MaxSize(d);
				Apply(d);
			}
		};
		Window.Closed += (_, _) =>
		{
			m_closingDocks = true;
			foreach (Dock d in Docks)
				d.Float?.Close();
		};

		m_disassembly.Updated += UpdateBreakpointItems;
		Build(grid, menuBar);
		m_command.Box.Focus(FocusState.Programmatic);

		// the close button runs the machine and hides the debugger, which
		// comes back at the next stop; Close Window ends the run
		Window.AppWindow.Closing += (_, e) =>
		{
			if (Closing)
				return;
			e.Cancel = true;
			Debugger.RunAndHide();
		};
	}

	protected override void CloseWindow() => Engine.RequestExit();

	// The docks go in attributes of Pinesy's own, which the GTK debugger
	// also uses, as the Qt debugger keeps its docks in its own
	// "qtwindowstate", each named "pinesy<dock>dock<what>", <dock>
	// "processor" or "dasm":
	//   (nothing)            1 shown, 0 hidden
	//   size                 the docked size, in effective pixels
	//   floating             1 floating in a window of its own, 0 docked
	//   floatsize_x, _y      the floating window's size, in effective pixels
	//   floatposition_x, _y  the floating window's place, in screen pixels
	protected override void SaveDetails(XElement element)
	{
		element.Add(new XAttribute("rightbar", m_rightColumn.Value));
		foreach (Dock d in Docks)
		{
			KeepFloat(d);
			string name = "pinesy" + d.Name + "dock";
			element.Add(new XAttribute(name, d.Shown ? 1 : 0));
			if (!double.IsNaN(d.Size))
				element.Add(new XAttribute(name + "size", (int)Math.Round(d.Size)));
			element.Add(new XAttribute(name + "floating", d.Float != null ? 1 : 0));
			if (!double.IsNaN(d.FloatWidth) && !double.IsNaN(d.FloatHeight))
			{
				element.Add(new XAttribute(name + "floatsize_x", (int)Math.Round(d.FloatWidth)));
				element.Add(new XAttribute(name + "floatsize_y", (int)Math.Round(d.FloatHeight)));
			}
			if (d.FloatX is int x && d.FloatY is int y)
			{
				element.Add(new XAttribute(name + "floatposition_x", x));
				element.Add(new XAttribute(name + "floatposition_y", y));
			}
		}
	}

	protected override void SaveHistory(XElement element) => m_command.History.Save(element);

	protected override void Restore(XElement element)
	{
		int? column = Number(element, "rightbar");
		if (BreakpointItems.IsRightColumn(column))
			m_rightColumn.Choose(column!.Value);
		foreach (Dock d in Docks)
		{
			string name = "pinesy" + d.Name + "dock";
			if (Number(element, name) is int shown)
				SetToggle(d.Item, shown != 0);
			if (Number(element, name + "size") is int size && size > 0)
				d.Size = size;
			if (Number(element, name + "floatsize_x") is int width && Number(element, name + "floatsize_y") is int height
					&& width > 0 && height > 0)
			{
				d.FloatWidth = width;
				d.FloatHeight = height;
			}
			if (Number(element, name + "floatposition_x") is int x && Number(element, name + "floatposition_y") is int y)
			{
				d.FloatX = x;
				d.FloatY = y;
			}
			if (Number(element, name + "floating") is int floating)
				SetFloating(d, floating != 0);
			Apply(d);
		}
		m_command.History.Restore(element);
	}

	private Dock[] Docks => [m_processor, m_dasm];

	// A dock's size leaves the console at least MinimumSize, in a drag and
	// when the window gets smaller, as GTK's panes do.
	private double MaxSize(Dock d) => d.Vertical
		? Math.Max(MinimumSize, m_grid.ActualHeight - m_grid.RowDefinitions[3].ActualHeight - GripSize - MinimumSize)
		: Math.Max(MinimumSize, m_grid.ActualWidth - GripSize - MinimumSize);

	// The dock as it is: in the console at its size, floating in its
	// window, which shows with the console, or hidden.
	private void Apply(Dock d)
	{
		bool docked = d.Docked;
		d.Frame.Visibility = docked || d.Float != null ? Visibility.Visible : Visibility.Collapsed;
		d.Grip.Visibility = docked ? Visibility.Visible : Visibility.Collapsed;
		var size = !docked ? new GridLength(0) : double.IsNaN(d.Size) ? new GridLength(3, GridUnitType.Star) : new GridLength(d.Size);
		var grip = new GridLength(docked ? GripSize : 0);
		if (d.Vertical)
		{
			m_grid.RowDefinitions[0].Height = size;
			m_grid.RowDefinitions[1].Height = grip;
		}
		else
		{
			m_grid.ColumnDefinitions[0].Width = size;
			m_grid.ColumnDefinitions[1].Width = grip;
		}
		if (d.Float != null)
		{
			if (d.Shown && Window.AppWindow.IsVisible)
				d.Float.AppWindow.Show(false);
			else
				d.Float.AppWindow.Hide();
		}
	}

	// The dock's frame: a title bar with its name, a Float button and a
	// Close button, over the view. A double click on the title bar floats
	// the dock or docks it again, as on a QDockWidget's title bar.
	private Grid DockFrame(Dock d, FrameworkElement view)
	{
		var bar = new Grid { Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent), Margin = new Thickness(4, 2, 4, 0) };
		bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		bar.Children.Add(new TextBlock { Text = d.Name, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(2, 0, 0, 0) });
		void BarButton(string glyph, string name, int column, Action action)
		{
			var button = new Button
			{
				Content = new FontIcon { Glyph = glyph, FontSize = 10 },
				Padding = new Thickness(6, 4, 6, 4),
				Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
				BorderThickness = new Thickness(0),
				IsTabStop = false,
			};
			AutomationProperties.SetName(button, name);
			ToolTipService.SetToolTip(button, name);
			button.Click += (_, _) => action();
			Grid.SetColumn(button, column);
			bar.Children.Add(button);
		}
		BarButton("\uE8A7", "Float", 1, () => SetFloating(d, d.Float == null));
		BarButton("\uE8BB", "Close", 2, () =>
		{
			SetToggle(d.Item, false);
			Apply(d);
		});
		bar.DoubleTapped += (_, e) =>
		{
			for (var o = e.OriginalSource as DependencyObject; o != null && o != bar; o = VisualTreeHelper.GetParent(o))
			{
				if (o is Button)
					return;
			}
			SetFloating(d, d.Float == null);
			e.Handled = true;
		};

		var frame = new Grid();
		frame.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		frame.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		frame.Children.Add(bar);
		Grid.SetRow(view, 1);
		frame.Children.Add(view);
		return frame;
	}

	private static double Scale(Window window) =>
		Win32.GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(window)) / 96.0;

	// Floats the dock in a window of its own, named as the dock and owned by
	// the console, with the console's keys; or docks it again at its docked
	// size. Closing the floating window hides the dock.
	private void SetFloating(Dock d, bool floating)
	{
		if (floating == (d.Float != null))
			return;
		if (floating)
		{
			if (double.IsNaN(d.FloatWidth) || double.IsNaN(d.FloatHeight))
			{
				d.FloatWidth = Math.Max(d.Frame.ActualWidth, 200);
				d.FloatHeight = Math.Max(d.Frame.ActualHeight, 200);
			}
			m_grid.Children.Remove(d.Frame);
			var root = d.FloatRoot = new Grid();
			MirrorKeys(root, m_menuBar);
			root.Children.Add(d.Frame);
			var window = d.Float = new Window { Title = d.Name, Content = root };
			window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
			Win32.SetWindowLongPtrW(WinRT.Interop.WindowNative.GetWindowHandle(window), Win32.GWLP_HWNDPARENT,
				WinRT.Interop.WindowNative.GetWindowHandle(Window));

			// the saved place, or 100 pixels right of and below the console,
			// inside the work area of its screen
			double scale = Scale(Window);
			int width = (int)Math.Round(d.FloatWidth * scale), height = (int)Math.Round(d.FloatHeight * scale);
			window.AppWindow.ResizeClient(new Windows.Graphics.SizeInt32(width, height));
			Windows.Graphics.SizeInt32 outer = window.AppWindow.Size;
			Windows.Graphics.PointInt32 console = Window.AppWindow.Position;
			int x = d.FloatX ?? console.X + (int)Math.Round(100 * scale);
			int y = d.FloatY ?? console.Y + (int)Math.Round(100 * scale);
			var place = new Windows.Graphics.RectInt32(x, y, outer.Width, outer.Height);
			Windows.Graphics.RectInt32 work = DisplayArea.GetFromRect(place, DisplayAreaFallback.Nearest).WorkArea;
			x = Math.Clamp(x, work.X, Math.Max(work.X, work.X + work.Width - outer.Width));
			y = Math.Clamp(y, work.Y, Math.Max(work.Y, work.Y + work.Height - outer.Height));
			window.AppWindow.Move(new Windows.Graphics.PointInt32(x, y));
			window.AppWindow.Closing += (_, e) =>
			{
				if (m_closingDocks)
					return;
				e.Cancel = true;
				SetToggle(d.Item, false);
				Apply(d);
			};
		}
		else
		{
			KeepFloat(d);
			d.FloatRoot!.Children.Remove(d.Frame);
			Window window = d.Float!;
			d.Float = null;
			d.FloatRoot = null;
			m_closingDocks = true;
			window.Close();
			m_closingDocks = false;
			m_grid.Children.Add(d.Frame);
		}
		Apply(d);
	}

	// The floating window's size and place, as they are now.
	private static void KeepFloat(Dock d)
	{
		if (d.Float == null)
			return;
		double scale = Scale(d.Float);
		d.FloatWidth = d.Float.AppWindow.ClientSize.Width / scale;
		d.FloatHeight = d.Float.AppWindow.ClientSize.Height / scale;
		d.FloatX = d.Float.AppWindow.Position.X;
		d.FloatY = d.Float.AppWindow.Position.Y;
	}

	// The floating docks hide and show with the console, as a floating
	// QDockWidget does with its main window.
	public override void Hide()
	{
		base.Hide();
		foreach (Dock d in Docks)
			Apply(d);
	}

	public override void Show()
	{
		base.Show();
		foreach (Dock d in Docks)
			Apply(d);
	}

	public override void Stopped()
	{
		// the views follow the CPU the debugger shows
		Engine.DebugViewSetSourceForCpu(m_state.Handle);
		Engine.DebugViewSetSourceForCpu(m_disassembly.Handle);
		SetTitle(Debugger.ConsoleTitle());
		base.Stopped();
	}

	// Enter runs the command and clears the line; the keypad's Enter keeps
	// it. An empty line steps, as in MAME's own debuggers.
	private void Execute(bool clear)
	{
		string command = m_command.Text;
		if (command.Length == 0)
		{
			Debugger.Command("step");
			m_command.History.Reset();
			return;
		}
		Debugger.Command(command);
		m_command.History.Add(command);
		if (clear)
		{
			m_command.Text = "";
			m_command.History.Edit();
		}
	}

	//------------------------------------------------------------
	//  The breakpoint at the cursor, on the CPU the debugger shows
	//------------------------------------------------------------

	private bool Cursor(out pinesy_debug_cursor_t cursor)
	{
		cursor = default;
		return m_disassembly.Handle != 0 && Engine.DebugViewCursor(m_disassembly.Handle, out cursor) != 0
			&& cursor.visible != 0 && cursor.visible_cpu != 0;
	}

	private void UpdateBreakpointItems()
	{
		bool haveCursor = Cursor(out pinesy_debug_cursor_t cursor);
		m_breakpoints.Update(haveCursor, cursor);
	}

	private void ToggleBreakpoint()
	{
		if (Cursor(out pinesy_debug_cursor_t cursor))
			Debugger.Command(cursor.breakpoint < 0 ? $"bpset 0x{cursor.address:X}" : $"bpclear 0x{cursor.breakpoint:X}");
	}

	private void EnableBreakpoint()
	{
		if (Cursor(out pinesy_debug_cursor_t cursor) && cursor.breakpoint >= 0)
			Debugger.Command($"{(cursor.breakpoint_enabled != 0 ? "bpdisable" : "bpenable")} 0x{cursor.breakpoint:X}");
	}

	private void RunToCursor()
	{
		if (Cursor(out pinesy_debug_cursor_t cursor))
			Debugger.Command($"go 0x{cursor.address:X}");
	}

	//------------------------------------------------------------
	//  The Images menu: a submenu for each media device
	//------------------------------------------------------------

	private unsafe void ImagesMenu(MenuBar menuBar)
	{
		JsonArray images = Debugger.Json(context => Engine.DebugImages(&Engine.ReceiveText, (void*)context)) as JsonArray ?? [];
		if (images.Count == 0)
			return;
		var menu = new MenuBarItem { Title = "Images", AccessKey = "I" };
		for (int i = 0; i < images.Count; i++)
		{
			int index = i;
			var sub = new MenuFlyoutSubItem();
			sub.Items.Add(Item("Mount...", () => Mount(index)));
			MenuFlyoutItem unmount = Item("Unmount", () =>
			{
				Engine.DebugImageUnmount(index);
				UpdateImages();
				m_console.Refresh();
			});
			sub.Items.Add(unmount);
			menu.Items.Add(sub);
			m_images.Add(sub);
			m_unmount.Add(unmount);
		}
		menuBar.Items.Add(menu);
		UpdateImages();
	}

	private unsafe void UpdateImages()
	{
		JsonArray images = Debugger.Json(context => Engine.DebugImages(&Engine.ReceiveText, (void*)context)) as JsonArray ?? [];
		for (int i = 0; i < m_images.Count && i < images.Count; i++)
		{
			string? file = (string?)images[i]?["file"];
			m_images[i].Text = $"{(string?)images[i]?["name"]} : {file ?? "[empty slot]"}";
			m_unmount[i].IsEnabled = file != null;
		}
	}

	// The dialog opens in the current directory. A dismissed dialog mounts
	// no file, and the console says so, as in MAME's own debuggers.
	private async void Mount(int index)
	{
		string? path = await Shell.PickFile(Window, "Select an image file", [new Shell.Filter("All files (*.*)", [])],
			Environment.CurrentDirectory);
		if (Closing)
			return;
		Engine.DebugImageMount(index, path ?? "");
		UpdateImages();
		m_console.Refresh();
	}
}

internal sealed unsafe class MemoryWindow : DebuggerWindow
{
	private readonly DebugView m_view;
	private readonly ComboBox m_source;
	private readonly HistoryBox m_expression;
	private readonly Choice m_format;
	private readonly Choice m_addressMode;
	private readonly Choice m_radix;
	private readonly ToggleMenuFlyoutItem m_reverse;

	public const int LayoutType = 2;
	protected override int Type => LayoutType;
	protected override DebugView SelectionView => m_view;

	public MemoryWindow(App app, XElement? layout) : base(app, "Debug: Memory View", 800, 400, layout)
	{
		DebugView view = m_view = View(Engine.DebugMemory);
		Engine.DebugViewSetSourceForCpu(view.Handle);
		view.ContextItems = LastPcItem;

		var bar = new StackPanel { Orientation = Orientation.Horizontal };
		m_expression = ExpressionBox(view, "0");
		bar.Children.Add(m_expression.Box);
		bar.Children.Add(m_source = SourceList(view, SourceChanged));

		pinesy_debug_memory_t memory = Memory();
		var options = new MenuBarItem { Title = "Options", AccessKey = "O" };
		m_format = new Choice(memory.format, format => Set(m => m with { format = format }));
		const VirtualKeyModifiers control = VirtualKeyModifiers.Control;
		const VirtualKeyModifiers controlShift = VirtualKeyModifiers.Control | VirtualKeyModifiers.Shift;
		options.Items.Add(m_format.Item("1-byte Chunks (Hex)", 1, VirtualKey.Number1, control));
		options.Items.Add(m_format.Item("2-byte Chunks (Hex)", 2, VirtualKey.Number2, control));
		options.Items.Add(m_format.Item("4-byte Chunks (Hex)", 4, VirtualKey.Number4, control));
		options.Items.Add(m_format.Item("8-byte Chunks (Hex)", 8, VirtualKey.Number8, control));
		options.Items.Add(m_format.Item("1-byte Chunks (Octal)", 12, VirtualKey.Number3, control));
		options.Items.Add(m_format.Item("2-byte Chunks (Octal)", 13, VirtualKey.Number5, control));
		options.Items.Add(m_format.Item("4-byte Chunks (Octal)", 14, VirtualKey.Number7, control));
		options.Items.Add(m_format.Item("8-byte Chunks (Octal)", 15, VirtualKey.Number9, control));
		options.Items.Add(m_format.Item("32-bit Floating Point", 9, VirtualKey.F, controlShift));
		options.Items.Add(m_format.Item("64-bit Floating Point", 10, VirtualKey.D, controlShift));
		options.Items.Add(m_format.Item("80-bit Floating Point", 11, VirtualKey.E, controlShift));
		options.Items.Add(new MenuFlyoutSeparator());
		m_addressMode = new Choice(memory.physical, physical => Set(m => m with { physical = physical }));
		options.Items.Add(m_addressMode.Item("Logical Addresses", 0, VirtualKey.G, control));
		options.Items.Add(m_addressMode.Item("Physical Addresses", 1, VirtualKey.Y, control));
		options.Items.Add(new MenuFlyoutSeparator());
		m_radix = new Choice(memory.radix, radix =>
		{
			if (view.Handle == 0)
				return;
			Engine.DebugViewSetAddressRadix(view.Handle, radix);
			view.Refresh();
		});
		options.Items.Add(m_radix.Item("Hexadecimal Addresses", 16, VirtualKey.H, controlShift));
		options.Items.Add(m_radix.Item("Decimal Addresses", 10));
		options.Items.Add(m_radix.Item("Octal Addresses", 8, VirtualKey.O, controlShift));
		options.Items.Add(new MenuFlyoutSeparator());
		options.Items.Add(m_reverse = Toggle("Reverse View", memory.reverse != 0, reverse => Set(m => m with { reverse = reverse ? 1 : 0 }),
			VirtualKey.R, control));
		options.Items.Add(new MenuFlyoutSeparator());
		options.Items.Add(Item("Increase Bytes Per Line", () => Set(m => m with { chunks_per_row = m.chunks_per_row + 1 }), VirtualKey.P, control));
		options.Items.Add(Item("Decrease Bytes Per Line", () => Set(m => m with { chunks_per_row = m.chunks_per_row - 1 }), VirtualKey.O, control));

		var menuBar = Menus();
		menuBar.Items.Add(options);
		Build(Framed(view), Top(menuBar, bar));
	}

	private pinesy_debug_memory_t Memory()
	{
		pinesy_debug_memory_t memory = default;
		if (m_view.Handle != 0)
			Engine.DebugViewMemory(m_view.Handle, out memory);
		return memory;
	}

	// One setting of the view changed, the others as they are.
	private void Set(Func<pinesy_debug_memory_t, pinesy_debug_memory_t> change)
	{
		if (m_view.Handle == 0)
			return;
		pinesy_debug_memory_t memory = Memory();
		int chunks = memory.chunks_per_row;
		memory = change(memory);
		Engine.DebugViewSetMemory(m_view.Handle, memory.format, memory.chunks_per_row == chunks ? 0 : memory.chunks_per_row,
			memory.reverse, memory.physical);
		m_view.Refresh();
	}

	// A new memory space has formats and a radix of its own.
	private void SourceChanged()
	{
		pinesy_debug_memory_t memory = Memory();
		m_format.Show(memory.format);
		m_radix.Show(memory.radix);
	}

	// The memory space of a device's address space, when the list has it.
	public void SelectSpace(string tag, int space)
	{
		int index = m_view.Handle == 0 ? -1 : Engine.DebugViewSourceForSpace(m_view.Handle, tag, space);
		if (index >= 0 && index != m_source.SelectedIndex)
			m_source.SelectedIndex = index;
	}

	// A new memory window from this one shows the same space and address.
	protected override void OpenMemory()
	{
		var window = new MemoryWindow(m_app, null);
		Open(window);
		window.m_source.SelectedIndex = m_source.SelectedIndex;
		window.m_expression.Text = Debugger.Expression(m_view);
		SubmitExpression(window.m_view, window.m_expression);
	}

	// The last PC that wrote the memory at the cursor, to copy.
	private void LastPcItem(MenuFlyout menu)
	{
		if (m_view.Handle == 0)
			return;
		int known = -1;
		string text = Engine.Text(context => known = Engine.DebugViewMemoryLastPc(m_view.Handle, &Engine.ReceiveText, (void*)context));
		if (known < 0)
			return;
		var item = new MenuFlyoutItem { Text = text, IsEnabled = known > 0 };
		item.Click += (_, _) => Shell.CopyText(text);
		menu.Items.Add(new MenuFlyoutSeparator());
		menu.Items.Add(item);
	}

	protected override void SaveDetails(XElement element)
	{
		pinesy_debug_memory_t memory = Memory();
		element.Add(new XAttribute("memoryregion", m_source.SelectedIndex),
			new XAttribute("reverse", memory.reverse),
			new XAttribute("addressmode", memory.physical),
			new XAttribute("addressradix", memory.radix),
			new XAttribute("dataformat", memory.format),
			new XAttribute("rowchunks", memory.chunks_per_row));
		SaveExpression(element, m_view);
	}

	protected override void SaveHistory(XElement element) => m_expression.History.Save(element);

	// In the order MAME's own debuggers restore it: each setting as if
	// chosen in the menu.
	protected override void Restore(XElement element)
	{
		RestoreSource(m_source, Number(element, "memoryregion"));
		pinesy_debug_memory_t memory = Memory();
		if (Number(element, "reverse") is int reverse && (reverse != 0) != (memory.reverse != 0))
		{
			Set(m => m with { reverse = reverse != 0 ? 1 : 0 });
			SetToggle(m_reverse, reverse != 0);
		}
		if (Number(element, "addressmode") is int mode and (0 or 1))
			m_addressMode.Choose(mode);
		if (Number(element, "addressradix") is int radix and (16 or 10 or 8))
			m_radix.Choose(radix);
		if (Number(element, "dataformat") is int format and (1 or 2 or 4 or 8 or (>= 9 and <= 15)))
			m_format.Choose(format);
		if (Number(element, "rowchunks") is int chunks)
			Set(m => m with { chunks_per_row = chunks });
		RestoreExpression(element, m_view, m_expression);
		m_expression.History.Restore(element);
	}
}

internal sealed unsafe class DisassemblyWindow : DebuggerWindow
{
	private readonly DebugView m_view;
	private readonly ComboBox m_source;
	private readonly HistoryBox m_expression;
	private readonly Choice m_rightColumn;
	private readonly BreakpointItems m_breakpoints;

	public const int LayoutType = 3;
	protected override int Type => LayoutType;
	protected override DebugView SelectionView => m_view;

	public DisassemblyWindow(App app, XElement? layout) : base(app, "Debug: Disassembly View", 800, 400, layout)
	{
		DebugView view = m_view = View(Engine.DebugDisassembly);
		Engine.DebugViewSetSourceForCpu(view.Handle);
		var bar = new StackPanel { Orientation = Orientation.Horizontal };
		m_expression = ExpressionBox(view, "curpc");
		bar.Children.Add(m_expression.Box);
		bar.Children.Add(m_source = SourceList(view));

		var options = new MenuBarItem { Title = "Options", AccessKey = "O" };
		m_breakpoints = new BreakpointItems(
			() => Act(Engine.DebugViewToggleBreakpoint),
			() => Act(Engine.DebugViewEnableBreakpoint),
			() => Act(Engine.DebugViewRunToCursor));
		m_breakpoints.AddTo(options);
		options.Items.Add(new MenuFlyoutSeparator());
		m_rightColumn = new Choice(1, column =>
		{
			if (view.Handle == 0)
				return;
			Engine.DebugViewSetDisassembly(view.Handle, column);
			view.Refresh();
		});
		BreakpointItems.AddRightColumn(options, m_rightColumn);

		var menuBar = Menus();
		menuBar.Items.Add(options);
		view.Updated += () =>
		{
			pinesy_debug_cursor_t cursor = default;
			bool haveCursor = view.Handle != 0 && Engine.DebugViewCursor(view.Handle, out cursor) != 0 && cursor.visible != 0;
			m_breakpoints.Update(haveCursor, cursor);
		};
		Build(Framed(view), Top(menuBar, bar));
	}

	// An Options action at the cursor, on this view's CPU.
	private void Act(Func<nint, int> action)
	{
		if (m_view.Handle == 0)
			return;
		action(m_view.Handle);
		Debugger.RefreshAll();
	}

	// A new disassembly window from this one shows the same CPU and address.
	protected override void OpenDisassembly()
	{
		var window = new DisassemblyWindow(m_app, null);
		Open(window);
		window.m_source.SelectedIndex = m_source.SelectedIndex;
		window.m_expression.Text = Debugger.Expression(m_view);
		SubmitExpression(window.m_view, window.m_expression);
	}

	protected override void SaveDetails(XElement element)
	{
		element.Add(new XAttribute("cpu", m_source.SelectedIndex), new XAttribute("rightbar", m_rightColumn.Value));
		SaveExpression(element, m_view);
	}

	protected override void SaveHistory(XElement element) => m_expression.History.Save(element);

	protected override void Restore(XElement element)
	{
		RestoreSource(m_source, Number(element, "cpu"));
		int? column = Number(element, "rightbar");
		if (BreakpointItems.IsRightColumn(column))
			m_rightColumn.Choose(column!.Value);
		RestoreExpression(element, m_view, m_expression);
		m_expression.History.Restore(element);
	}
}

internal sealed class LogWindow : DebuggerWindow
{
	private readonly DebugView m_view;

	public const int LayoutType = 4;
	protected override int Type => LayoutType;
	protected override DebugView SelectionView => m_view;

	public LogWindow(App app, XElement? layout) : base(app, "Debug: Machine Log", 800, 400, layout)
	{
		Build(Framed(m_view = View(Engine.DebugLog)), Menus());
	}
}

// Breakpoints, watchpoints, registerpoints or exception points, one kind
// at a time.
internal sealed class PointsWindow : DebuggerWindow
{
	private static readonly string[] s_titles =
		["Debug: All Breakpoints", "Debug: All Watchpoints", "Debug: All Registerpoints", "Debug: All Exceptionpoints"];

	private readonly Choice m_type;

	public const int LayoutType = 5;
	protected override int Type => LayoutType;
	protected override DebugView? SelectionView => m_views[m_type.Value];

	// One view for each kind of point; the Options menu chooses the one
	// shown, and the title names it, as in MAME's Qt debugger.
	public PointsWindow(App app, XElement? layout) : base(app, s_titles[0], 800, 400, layout)
	{
		var views = new Grid();
		foreach (int type in (int[])[Engine.DebugBreakpoints, Engine.DebugWatchpoints, Engine.DebugRegisterPoints, Engine.DebugExceptionPoints])
		{
			Border view = Framed(View(type));
			view.Visibility = views.Children.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
			views.Children.Add(view);
		}
		m_type = new Choice(0, type =>
		{
			for (int i = 0; i < views.Children.Count; i++)
				views.Children[i].Visibility = i == type ? Visibility.Visible : Visibility.Collapsed;
			SetTitle(s_titles[type]);
		});

		var options = new MenuBarItem { Title = "Options", AccessKey = "O" };
		options.Items.Add(m_type.Item("Breakpoints", 0, VirtualKey.Number1, VirtualKeyModifiers.Control));
		options.Items.Add(m_type.Item("Watchpoints", 1, VirtualKey.Number2, VirtualKeyModifiers.Control));
		options.Items.Add(m_type.Item("Registerpoints", 2, VirtualKey.Number3, VirtualKeyModifiers.Control));
		options.Items.Add(m_type.Item("Exceptionpoints", 3, VirtualKey.Number4, VirtualKeyModifiers.Control));
		var menuBar = Menus();
		menuBar.Items.Add(options);
		Build(views, menuBar);
	}

	// The kind shown: 0 breakpoints, 1 watchpoints, 2 registerpoints, 3
	// exception points, as MAME numbers them.
	protected override void SaveDetails(XElement element) =>
		element.Add(new XAttribute("bwtype", m_type.Value));

	protected override void Restore(XElement element)
	{
		if (Number(element, "bwtype") is int type && type >= 0 && type < s_titles.Length)
			m_type.Choose(type);
	}
}

// The machine's devices, as a tree from the root device. A double click
// or Enter on a device opens its device window.
internal sealed unsafe class DevicesWindow : DebuggerWindow
{
	private readonly Dictionary<TreeViewNode, string> m_tags = [];

	public const int LayoutType = 6;
	protected override int Type => LayoutType;

	public DevicesWindow(App app, XElement? layout) : base(app, "Debug: All Devices", 600, 400, layout)
	{
		// a node shows its Content, the row, through the template
		var tree = new TreeView
		{
			SelectionMode = TreeViewSelectionMode.Single,
			ItemTemplate = (DataTemplate)Microsoft.UI.Xaml.Markup.XamlReader.Load(
				"<DataTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">"
				+ "<ContentPresenter Content=\"{Binding Content}\"/></DataTemplate>"),
		};
		if (Debugger.Json(context => Engine.DebugDevices(&Engine.ReceiveText, (void*)context)) is JsonObject root
				&& root.ContainsKey("tag"))
			tree.RootNodes.Add(Node(root, 0));
		tree.DoubleTapped += (_, _) => Activate(tree.SelectedNode);
		tree.KeyDown += (_, e) =>
		{
			if (e.Key == VirtualKey.Enter)
			{
				Activate(tree.SelectedNode);
				e.Handled = true;
			}
		};

		// The header lines up with the root device's row, wherever the
		// tree's item template puts it. The tag column fits the widest tag
		// once the rows can be measured, as Qt's resizeColumnToContents()
		// does, and the header's grip resizes it.
		m_header = Row("Tag", "Name", 0, header: true);
		var grip = new ResizeGrip { Width = 8, Margin = new Thickness(-4, 0, -4, 0), HorizontalAlignment = HorizontalAlignment.Left };
		Grid.SetColumn(grip, 1);
		m_header.Children.Add(grip);
		grip.Moved = width => SetTagWidth(width);
		grip.Size0 = () => m_tagWidth;
		var content = new Grid();
		content.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		content.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		content.Children.Add(m_header);
		var scroller = new ScrollViewer { Content = tree };
		Grid.SetRow(scroller, 1);
		content.Children.Add(scroller);
		if (tree.RootNodes.Count > 0 && tree.RootNodes[0].Content is Grid rootRow)
		{
			bool fitted = false;
			rootRow.SizeChanged += (_, _) =>
			{
				double x = rootRow.TransformToVisual(content).TransformPoint(default).X;
				m_header.Margin = new Thickness(x, 4, 8, 0);
				if (!fitted)
				{
					fitted = true;
					SetTagWidth(FittedTagWidth());
				}
			};
		}
		Build(content, Menus());
	}

	private readonly Grid m_header;
	private readonly List<(Grid Row, TextBlock Tag, int Depth)> m_rows = [];
	private double m_tagWidth = 220;

	// The tree indents each level by this much: TreeViewItem's
	// UpdateIndentation in WinUI.
	private const double Indentation = 16;

	// The tag column's width at the root: each row's is narrower by its
	// indentation, so every name starts at the same place.
	private void SetTagWidth(double width)
	{
		m_tagWidth = Math.Max(Indentation, width);
		m_header.ColumnDefinitions[0].Width = new GridLength(m_tagWidth);
		foreach ((Grid row, _, int depth) in m_rows)
			row.ColumnDefinitions[0].Width = new GridLength(Math.Max(0, m_tagWidth - depth * Indentation));
	}

	// The width that shows every tag whole, with a gap before the name.
	private double FittedTagWidth()
	{
		double widest = 0;
		foreach ((_, TextBlock tag, int depth) in m_rows)
		{
			tag.Measure(new Windows.Foundation.Size(double.PositiveInfinity, double.PositiveInfinity));
			widest = Math.Max(widest, depth * Indentation + tag.DesiredSize.Width);
		}
		return widest > 0 ? widest + 12 : m_tagWidth;
	}

	// A device's tag (the root device's is <root>) and its name, in two
	// columns. The tag column is narrower by the row's indentation, so
	// every name starts at the same place, as in Qt's tree view.
	private Grid Row(string tag, string name, int depth, bool header = false)
	{
		var row = new Grid();
		row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(Math.Max(0, m_tagWidth - depth * Indentation)) });
		row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		var first = new TextBlock { Text = tag, TextTrimming = TextTrimming.CharacterEllipsis };
		row.Children.Add(first);
		var second = new TextBlock { Text = name };
		Grid.SetColumn(second, 1);
		row.Children.Add(second);
		if (!header)
			m_rows.Add((row, first, depth));
		return row;
	}

	// The tree's item, which a screen reader reads, takes the row's text
	// as its name. Items are reused for other rows as the tree scrolls, so
	// the name is set each time a row is placed in one.
	private static void NameItem(Grid row, string text)
	{
		row.Loaded += (_, _) =>
		{
			DependencyObject? parent = row;
			while (parent != null && parent is not TreeViewItem)
				parent = VisualTreeHelper.GetParent(parent);
			if (parent is TreeViewItem item)
				AutomationProperties.SetName(item, text);
		};
	}

	private TreeViewNode Node(JsonObject device, int depth)
	{
		string tag = depth == 0 ? "<root>" : (string?)device["basetag"] ?? "";
		string name = (string?)device["name"] ?? "";
		Grid row = Row(tag, name, depth);
		NameItem(row, $"{tag} {name}");
		var node = new TreeViewNode
		{
			Content = row,
			IsExpanded = true,
		};
		m_tags[node] = (string?)device["tag"] ?? ":";
		foreach (JsonNode? child in device["children"] as JsonArray ?? [])
		{
			if (child is JsonObject c)
				node.Children.Add(Node(c, depth + 1));
		}
		return node;
	}

	private void Activate(TreeViewNode? node)
	{
		if (node != null && m_tags.TryGetValue(node, out string? tag))
			Open(new DeviceWindow(m_app, null, tag));
	}
}

// A grip that resizes a column, or a row when vertical, by a drag, with
// the system's resize pointer over it. UI Automation sees it as a thumb.
internal sealed class ResizeGrip : Grid
{
	public Action<double>? Moved;
	public Func<double>? Size0;
	private readonly bool m_vertical;
	private double m_start;
	private double m_startSize;

	public ResizeGrip(bool vertical = false)
	{
		m_vertical = vertical;
		Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
		ProtectedCursor = Microsoft.UI.Input.InputSystemCursor.Create(vertical
			? Microsoft.UI.Input.InputSystemCursorShape.SizeNorthSouth
			: Microsoft.UI.Input.InputSystemCursorShape.SizeWestEast);
		PointerPressed += (_, e) =>
		{
			m_start = Along(e);
			m_startSize = Size0?.Invoke() ?? 0;
			CapturePointer(e.Pointer);
			e.Handled = true;
		};
		PointerMoved += (_, e) =>
		{
			if (PointerCaptures?.Count > 0)
				Moved?.Invoke(m_startSize + Along(e) - m_start);
		};
		PointerReleased += (_, e) => ReleasePointerCapture(e.Pointer);
	}

	private double Along(PointerRoutedEventArgs e)
	{
		Windows.Foundation.Point at = e.GetCurrentPoint(null).Position;
		return m_vertical ? at.Y : at.X;
	}

	protected override AutomationPeer OnCreateAutomationPeer() => new Peer(this);

	private sealed class Peer(ResizeGrip owner) : FrameworkElementAutomationPeer(owner)
	{
		protected override AutomationControlType GetAutomationControlTypeCore() => AutomationControlType.Thumb;

		protected override string GetClassNameCore() => nameof(ResizeGrip);
	}
}

// One device: its tag, name, short name and interfaces, and its address
// spaces. A double click or Enter on a space opens a memory window on it.
internal sealed unsafe class DeviceWindow : DebuggerWindow
{
	private readonly string m_tag;

	public const int LayoutType = 7;
	protected override int Type => LayoutType;

	// tag null: the device the layout names, or the root device
	public DeviceWindow(App app, XElement? layout, string? tag) : base(app, "Debug: Device", 600, 400, layout)
	{
		tag ??= (string?)layout?.Attribute("device-tag") ?? ":";
		JsonObject device = Debugger.Json(context => Engine.DebugDevice(tag, &Engine.ReceiveText, (void*)context)) as JsonObject ?? new JsonObject();
		m_tag = (string?)device["tag"] ?? tag;
		SetTitle($"Debug: Device {m_tag}");

		var panel = new StackPanel { Margin = new Thickness(8) };
		var facts = new Grid { ColumnSpacing = 12, Margin = new Thickness(0, 0, 0, 8) };
		facts.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		facts.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		void Fact(string label, string value, bool labelled = true)
		{
			int row = facts.RowDefinitions.Count;
			facts.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
			if (labelled)
			{
				var name = new TextBlock { Text = label };
				Grid.SetRow(name, row);
				facts.Children.Add(name);
			}
			var text = new TextBlock { Text = value, IsTextSelectionEnabled = true };
			Grid.SetRow(text, row);
			Grid.SetColumn(text, 1);
			facts.Children.Add(text);
		}
		Fact("Tag", m_tag);
		Fact("Name", (string?)device["name"] ?? "");
		Fact("Shortname", (string?)device["shortname"] ?? "");
		bool first = true;
		foreach (JsonNode? intf in device["interfaces"] as JsonArray ?? [])
		{
			Fact("Interfaces", (string?)intf ?? "", first);
			first = false;
		}
		panel.Children.Add(Framed(facts));

		JsonArray spaces = device["spaces"] as JsonArray ?? [];
		if (spaces.Count > 0)
		{
			var box = new StackPanel { Margin = new Thickness(4) };
			box.Children.Add(new TextBlock { Text = "Address spaces" });
			string[] titles = ["", "Name", "Data width", "Address width", "Address shift", "Alignment", "Endianness"];
			box.Children.Add(SpaceRow(titles));
			var list = new ListView { SelectionMode = ListViewSelectionMode.Single };
			var indexes = new List<int>();
			foreach (JsonNode? space in spaces)
			{
				if (space is not JsonObject s)
					continue;
				indexes.Add((int?)s["index"] ?? 0);
				// the row's number, from 1, as Qt's table numbers its rows
				list.Items.Add(SpaceRow([
					indexes.Count.ToString(), (string?)s["name"] ?? "", ((int?)s["data_width"] ?? 0).ToString(),
					((int?)s["address_width"] ?? 0).ToString(), ((int?)s["address_shift"] ?? 0).ToString(),
					((int?)s["alignment"] ?? 0).ToString(), (string?)s["endianness"] ?? "",
				]));
			}
			void OpenSpace()
			{
				if (list.SelectedIndex < 0)
					return;
				var memory = new MemoryWindow(m_app, null);
				Open(memory);
				memory.SelectSpace(m_tag, indexes[list.SelectedIndex]);
			}
			list.DoubleTapped += (_, _) => OpenSpace();
			list.KeyDown += (_, e) =>
			{
				if (e.Key == VirtualKey.Enter)
				{
					OpenSpace();
					e.Handled = true;
				}
			};
			box.Children.Add(list);
			panel.Children.Add(Framed(box));
		}
		Build(new ScrollViewer { Content = panel }, Menus());
	}

	private static Grid SpaceRow(string[] cells)
	{
		double[] widths = [32, 110, 80, 100, 100, 80, 80];
		var row = new Grid();
		for (int i = 0; i < cells.Length; i++)
		{
			row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(widths[i]) });
			var text = new TextBlock { Text = cells[i] };
			Grid.SetColumn(text, i);
			row.Children.Add(text);
		}
		return row;
	}

	protected override void SaveDetails(XElement element) => element.Add(new XAttribute("device-tag", m_tag));
}

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The machine window: the frames MAME renders, which FrameRenderer
// draws, and the keyboard and the mouse, sent to MAME.
//
// Keys come from raw input, while the window is in front: every key
// once, both Shift keys apart, and Pause, Print Screen and Num Lock as
// keys of their own. The pump (MachineLoop) gives the window every key
// message of its own before XAML sees it, so Tab, Alt and F10 reach the
// machine; the key messages make only the typed characters, for MAME's
// menus. Alt+F4 still closes the window.

using System.Runtime.InteropServices;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI;
using Microsoft.UI.Input;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Pinesy.Native;
using Windows.Foundation;
using Windows.Graphics;

namespace Pinesy;

internal sealed unsafe class MachineWindow
{
	private readonly Window m_window;
	private readonly AppWindow m_appWindow;
	private readonly nint m_hwnd;
	private readonly TitleBar m_titleBar;
	private readonly Button m_continue;
	private readonly Button m_leaveFullScreen;
	private readonly CanvasSwapChainPanel m_panel;
	private readonly int m_windowSize;
	private GCHandle m_self;
	private readonly Win32.SubclassProc m_subclass;

	private readonly FrameRenderer m_renderer;
	private int m_aspectWidth;
	private int m_aspectHeight;

	private bool m_closed;
	// the window closes itself, after the run
	private bool m_closing;
	private bool m_running;
	private bool m_sized;
	private bool m_loaded;
	private bool m_active = true;
	private readonly HashSet<int> m_keysDown = [];
	private char m_highSurrogate;

	// the pointer: over the view, its last position, and MAME's requests
	private bool m_pointerInside;
	private Point m_pointerPosition;
	private bool m_hidePointer;
	private bool m_capturePointer;
	private bool m_cursorHidden;

	public string Errors { get; private set; } = "";

	// MAME holds the pointer in the view (true) or has let it go.
	public event Action<bool>? PointerHeldChanged;

	// The window closed by the user, which asks a run to end.
	public bool Closed => m_closed;

	public MachineWindow(string title, int windowSize)
	{
		m_windowSize = windowSize;
		m_window = new Window { Title = title, ExtendsContentIntoTitleBar = true };
		m_appWindow = m_window.AppWindow;
		m_appWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		m_hwnd = Microsoft.UI.Win32Interop.GetWindowFromWindowId(m_appWindow.Id);

		// the title bar, with Continue while a CPU is stopped
		m_continue = new Button
		{
			Content = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 6,
				Children = { new SymbolIcon(Symbol.Play), new TextBlock { Text = "Continue" } },
			},
			Visibility = Visibility.Collapsed,
			IsTabStop = false,
			Margin = new Thickness(0, 0, 8, 0),
		};
		ToolTipService.SetToolTip(m_continue, "Continue the stopped Next or Pi");
		m_continue.Click += (_, _) => Engine.Continue();
		m_titleBar = new TitleBar
		{
			Title = title,
			IconSource = new ImageIconSource { ImageSource = new Microsoft.UI.Xaml.Media.Imaging.BitmapImage(
				new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
			RightHeader = m_continue,
		};

		m_panel = new CanvasSwapChainPanel { HorizontalAlignment = HorizontalAlignment.Stretch, VerticalAlignment = VerticalAlignment.Stretch };
		m_renderer = new FrameRenderer(m_panel);
		m_leaveFullScreen = new Button
		{
			Content = new StackPanel
			{
				Orientation = Orientation.Horizontal,
				Spacing = 6,
				Children = { new SymbolIcon(Symbol.BackToWindow), new TextBlock { Text = "Leave Full Screen" } },
			},
			HorizontalAlignment = HorizontalAlignment.Center,
			VerticalAlignment = VerticalAlignment.Top,
			Margin = new Thickness(0, 8, 0, 0),
			Visibility = Visibility.Collapsed,
			IsTabStop = false,
		};
		m_leaveFullScreen.Click += (_, _) => LeaveFullScreen();

		var view = new Grid { Background = new SolidColorBrush(Colors.Black) };
		view.Children.Add(m_panel);
		view.Children.Add(m_leaveFullScreen);
		var root = new Grid { RequestedTheme = ElementTheme.Default };
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.Children.Add(m_titleBar);
		Grid.SetRow(view, 1);
		root.Children.Add(view);
		m_window.Content = root;
		m_window.SetTitleBar(m_titleBar);

		m_panel.Loaded += (_, _) => { m_loaded = true; UpdateViewSize(); };
		m_panel.SizeChanged += (_, _) => UpdateViewSize();
		m_panel.CompositionScaleChanged += (_, _) => UpdateViewSize();
		m_panel.PointerEntered += OnPointerEntered;
		m_panel.PointerMoved += OnPointerMoved;
		m_panel.PointerExited += OnPointerExited;
		m_panel.PointerPressed += OnPointerButton;
		m_panel.PointerReleased += OnPointerButton;
		m_panel.PointerWheelChanged += OnPointerWheel;
		view.PointerMoved += (_, e) => ShowLeaveFullScreen(e.GetCurrentPoint(view).Position.Y);

		m_window.Activated += (_, e) => OnActivated(e.WindowActivationState != WindowActivationState.Deactivated);
		m_appWindow.Changed += (_, e) =>
		{
			if (e.DidPresenterChange)
				OnPresenterChanged();
		};

		m_subclass = WindowProc;
		Win32.SetWindowSubclass(m_hwnd, m_subclass, 1, 0);
		m_self = GCHandle.Alloc(this);
	}

	// Shows the window and waits until its view has a size. False when
	// the user closed it first.
	public bool ShowAndWait()
	{
		m_appWindow.Resize(new SizeInt32(Scale(800), Scale(600)));
		Center();
		m_window.Activate();
		while (!m_closed && !m_loaded)
		{
			MachineLoop.PumpOnce();
			if (!m_loaded)
				Thread.Sleep(5);
		}
		if (m_closed)
			return false;
		RegisterRawInput(true);
		Engine.Focus(m_active ? 1 : 0);
		return true;
	}

	public void Close()
	{
		RegisterRawInput(false);
		ReleaseCapture();
		m_closing = true;
		Win32.RemoveWindowSubclass(m_hwnd, m_subclass, 1);
		m_closed = true;
		m_renderer.Dispose();
		m_window.Close();
		if (m_self.IsAllocated)
			m_self.Free();
	}

	public void SetRunning(bool running)
	{
		m_running = running;
		if (!running)
		{
			ReleaseCapture();
			m_continue.Visibility = Visibility.Collapsed;
		}
	}

	public PinesyHost Host()
	{
		return new PinesyHost
		{
			View = (void*)GCHandle.ToIntPtr(m_self),   // any non-null value: the window shows the first screen
			Frame = &OnFrame,
			Output = &OnOutput,
			Aspect = &OnAspect,
			Size = &OnSize,
			Pump = &MachineLoop.Pump,
			Pointer = &OnPointer,
			Stopped = &OnStopped,
			Context = (void*)GCHandle.ToIntPtr(m_self),
		};
	}

	private static MachineWindow From(void* context) => (MachineWindow)GCHandle.FromIntPtr((nint)context).Target!;

	private double ScaleFactor => Win32.GetDpiForWindow(m_hwnd) / 96.0;

	private int Scale(double logical) => (int)Math.Round(logical * ScaleFactor);

	private void Center()
	{
		DisplayArea area = DisplayArea.GetFromWindowId(m_appWindow.Id, DisplayAreaFallback.Nearest);
		RectInt32 work = area.WorkArea;
		SizeInt32 size = m_appWindow.Size;
		m_appWindow.Move(new PointInt32(work.X + Math.Max(0, (work.Width - size.Width) / 2),
			work.Y + Math.Max(0, (work.Height - size.Height) / 2)));
	}

	//------------------------------------------------------------
	//  Frames
	//------------------------------------------------------------

	[UnmanagedCallersOnly]
	private static void OnFrame(void* context, void* pixels, int width, int height, int pitch)
	{
		try
		{
			From(context).ShowFrame((byte*)pixels, width, height, pitch);
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	private void ShowFrame(byte* pixels, int width, int height, int pitch) => m_renderer.Frame(pixels, width, height, pitch);

	private void UpdateViewSize()
	{
		double width = m_panel.ActualWidth;
		double height = m_panel.ActualHeight;
		Engine.ViewSize((int)Math.Round(width), (int)Math.Round(height),
			(int)Math.Round(width * m_panel.CompositionScaleX), (int)Math.Round(height * m_panel.CompositionScaleY));
		m_renderer.ViewChanged();
	}

	//------------------------------------------------------------
	//  The window's size and shape
	//------------------------------------------------------------

	[UnmanagedCallersOnly]
	private static void OnAspect(void* context, int width, int height)
	{
		MachineWindow self = From(context);
		self.m_aspectWidth = width;
		self.m_aspectHeight = height;
	}

	// The size is the frame's, in pixels. The core gives the view's size
	// from it, the window size and the screen the window is on; the
	// title bar comes on top of the view. In full screen this is the
	// size the window takes when it leaves full screen.
	[UnmanagedCallersOnly]
	private static void OnSize(void* context, int width, int height)
	{
		try
		{
			From(context).SizeFor(width, height);
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	private void SizeFor(int frameWidth, int frameHeight)
	{
		if (frameWidth <= 0 || frameHeight <= 0)
			return;
		m_aspectWidth = frameWidth;
		m_aspectHeight = frameHeight;
		if (m_appWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen)
			return;
		RestoreSize();
		if (!m_sized)
		{
			m_sized = true;
			if (CoreApi.pinesy_core_window_full_screen(m_windowSize) != 0)
				m_appWindow.SetPresenter(AppWindowPresenterKind.FullScreen);
		}
	}

	// The window's size for the frame: the core's content size, with the
	// title bar and the window's frame around it.
	private void RestoreSize()
	{
		if (m_aspectWidth <= 0 || m_aspectHeight <= 0)
			return;
		double scale = ScaleFactor;
		RectInt32 work = DisplayArea.GetFromWindowId(m_appWindow.Id, DisplayAreaFallback.Nearest).WorkArea;
		(int frameX, int frameY) = Chrome();
		double titleBar = m_titleBar.ActualHeight;
		int usableWidth = (int)Math.Floor((work.Width - frameX) / scale);
		int usableHeight = (int)Math.Floor((work.Height - frameY) / scale - titleBar);
		if (CoreApi.pinesy_core_window_size(m_aspectWidth, m_aspectHeight, m_windowSize, scale, usableWidth, usableHeight,
			out int width, out int height) < 0)
			return;
		m_appWindow.Resize(new SizeInt32((int)Math.Round(width * scale) + frameX, (int)Math.Round((height + titleBar) * scale) + frameY));
		if (!m_sized)
			Center();
	}

	// What the window has around its content, in device pixels. The
	// content is the child window the XAML content is in, which Windows
	// resizes with the window: the title bar is extended into the client
	// area, which AppWindow's client size leaves out, and Windows keeps a
	// border of its own at the top of the client area.
	private (int Width, int Height) Chrome()
	{
		Win32.GetWindowRect(m_hwnd, out RECT window);
		nint content = Win32.FindWindowEx(m_hwnd, 0, "Microsoft.UI.Content.DesktopChildSiteBridge", null);
		RECT inner;
		if (content == 0 || !Win32.GetWindowRect(content, out inner))
			Win32.GetClientRect(m_hwnd, out inner);
		return ((window.Right - window.Left) - (inner.Right - inner.Left),
			(window.Bottom - window.Top) - (inner.Bottom - inner.Top));
	}

	// While the user resizes the window, it keeps the frame's shape: the
	// view below the title bar has the frame's shape.
	private nint WindowProc(nint hwnd, uint message, nuint wParam, nint lParam, nuint id, nuint data)
	{
		if (message == Win32.WM_SIZING && m_aspectWidth > 0 && m_aspectHeight > 0
			&& m_appWindow.Presenter.Kind != AppWindowPresenterKind.FullScreen)
		{
			RECT* rect = (RECT*)lParam;
			(int frameX, int frameY) = Chrome();
			int titleBar = Scale(m_titleBar.ActualHeight);
			int edge = (int)wParam;   // WMSZ_*
			int width = rect->Right - rect->Left - frameX;
			int height = rect->Bottom - rect->Top - frameY - titleBar;
			bool horizontal = edge == 1 || edge == 2;   // left, right
			if (horizontal)
				height = (int)Math.Round(width * (double)m_aspectHeight / m_aspectWidth);
			else
				width = (int)Math.Round(height * (double)m_aspectWidth / m_aspectHeight);
			width = Math.Max(width, 1);
			height = Math.Max(height, 1);
			int outerWidth = width + frameX;
			int outerHeight = height + frameY + titleBar;
			// the edge or corner held moves; the opposite one stays
			if (edge == 1 || edge == 4 || edge == 7)    // left, top left, bottom left
				rect->Left = rect->Right - outerWidth;
			else
				rect->Right = rect->Left + outerWidth;
			if (edge == 3 || edge == 4 || edge == 5)    // top, top left, top right
				rect->Top = rect->Bottom - outerHeight;
			else
				rect->Bottom = rect->Top + outerHeight;
			return 1;
		}
		// Every close (the title bar, Alt+F4, the taskbar, UI Automation)
		// comes as WM_CLOSE: while a machine runs, the run ends first, and
		// the window goes when it has
		if (message == Win32.WM_CLOSE && !m_closing)
		{
			m_closed = true;
			if (m_running)
				Engine.RequestExit();
			return 0;
		}
		if (message == Win32.WM_SETCURSOR && m_cursorHidden && (lParam & 0xffff) == 1)   // HTCLIENT
			return 1;
		return Win32.DefSubclassProc(hwnd, message, wParam, lParam);
	}

	//------------------------------------------------------------
	//  Full screen
	//------------------------------------------------------------

	private void OnPresenterChanged()
	{
		bool full = m_appWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen;
		m_titleBar.Visibility = full ? Visibility.Collapsed : Visibility.Visible;
		m_leaveFullScreen.Visibility = Visibility.Collapsed;
		// out of full screen, the window has the Fit to screen size for the current frame
		if (!full && m_aspectWidth > 0)
			m_window.DispatcherQueue.TryEnqueue(RestoreSize);
	}

	private void LeaveFullScreen()
	{
		m_appWindow.SetPresenter(AppWindowPresenterKind.Default);
	}

	// In full screen, Leave Full Screen shows while the pointer is at the
	// top of the screen.
	private void ShowLeaveFullScreen(double y)
	{
		if (m_appWindow.Presenter.Kind != AppWindowPresenterKind.FullScreen)
			return;
		m_leaveFullScreen.Visibility = y < 48 ? Visibility.Visible : Visibility.Collapsed;
	}

	//------------------------------------------------------------
	//  MAME's output and the debugger
	//------------------------------------------------------------

	[UnmanagedCallersOnly]
	private static void OnOutput(void* context, int channel, byte* text)
	{
		if (channel == 0 && text != null)
			From(context).Errors += Marshal.PtrToStringUTF8((nint)text);
	}

	[UnmanagedCallersOnly]
	private static void OnStopped(void* context, int stopped)
	{
		From(context).m_continue.Visibility = stopped != 0 ? Visibility.Visible : Visibility.Collapsed;
	}

	//------------------------------------------------------------
	//  The keyboard
	//------------------------------------------------------------

	private void OnActivated(bool active)
	{
		m_active = active;
		// keys held when the window loses the focus are released elsewhere
		if (!active)
		{
			ReleaseKeys();
			ReleaseCapture();
		}
		if (m_running)
			Engine.Focus(active ? 1 : 0);
	}

	private void ReleaseKeys()
	{
		foreach (int key in m_keysDown)
			Engine.Key(key, 0);
		m_keysDown.Clear();
	}

	private void RegisterRawInput(bool on)
	{
		RAWINPUTDEVICE* devices = stackalloc RAWINPUTDEVICE[2];
		devices[0] = new RAWINPUTDEVICE { UsagePage = 1, Usage = 6, Flags = on ? 0 : Win32.RIDEV_REMOVE, Target = on ? m_hwnd : 0 };
		devices[1] = new RAWINPUTDEVICE { UsagePage = 1, Usage = 2, Flags = on ? 0 : Win32.RIDEV_REMOVE, Target = on ? m_hwnd : 0 };
		Win32.RegisterRawInputDevices(devices, 2, (uint)sizeof(RAWINPUTDEVICE));
	}

	private bool InFront => Win32.GetForegroundWindow() == m_hwnd;

	// Takes a message from the pump before XAML sees it. True when the
	// message is the window's and is not dispatched.
	public bool TakeMessage(in MSG msg)
	{
		if (msg.Message == Win32.WM_INPUT)
		{
			// read, then dispatched, so the system can free it
			if (m_running)
				ReadRawInput(msg.LParam);
			return false;
		}
		if (msg.Message < Win32.WM_KEYDOWN || msg.Message > Win32.WM_SYSDEADCHAR)
			return false;
		if (msg.Hwnd == 0 || Win32.GetAncestor(msg.Hwnd, Win32.GA_ROOT) != m_hwnd)
			return false;

		switch (msg.Message)
		{
		case Win32.WM_KEYDOWN:
		case Win32.WM_SYSKEYDOWN:
			if (msg.Message == Win32.WM_SYSKEYDOWN && (int)msg.WParam == Win32.VK_F4)
				Win32.PostMessageW(m_hwnd, Win32.WM_CLOSE, 0, 0);
			// makes the typed character, for MAME's menus
			Win32.TranslateMessage(in msg);
			break;
		case Win32.WM_CHAR:
		case Win32.WM_SYSCHAR:
			TypeCharacter((char)msg.WParam);
			break;
		}
		return true;
	}

	private void TypeCharacter(char ch)
	{
		if (!m_running)
			return;
		if (char.IsHighSurrogate(ch))
		{
			m_highSurrogate = ch;
			return;
		}
		uint code = ch;
		if (char.IsLowSurrogate(ch) && m_highSurrogate != 0)
			code = (uint)char.ConvertToUtf32(m_highSurrogate, ch);
		m_highSurrogate = '\0';
		if (code >= 0x20 || code == '\r' || code == '\b' || code == '\t' || code == 0x1b)
			Engine.Char(code);
	}

	private void ReadRawInput(nint handle)
	{
		const int bufferSize = 64;
		byte* buffer = stackalloc byte[bufferSize];
		uint size = bufferSize;
		if (Win32.GetRawInputData(handle, Win32.RID_INPUT, buffer, ref size, (uint)sizeof(RAWINPUTHEADER)) == unchecked((uint)-1))
			return;
		RAWINPUTHEADER* header = (RAWINPUTHEADER*)buffer;
		if (header->Type == Win32.RIM_TYPEKEYBOARD)
		{
			if (InFront)
				RawKey((RAWKEYBOARD*)(buffer + sizeof(RAWINPUTHEADER)));
		}
		else if (header->Type == Win32.RIM_TYPEMOUSE)
		{
			RAWMOUSE* mouse = (RAWMOUSE*)(buffer + sizeof(RAWINPUTHEADER));
			if (m_capturePointer && InFront && (mouse->Flags & Win32.MOUSE_MOVE_ABSOLUTE) == 0
				&& (mouse->LastX != 0 || mouse->LastY != 0))
				Engine.MouseMove(mouse->LastX, mouse->LastY);
		}
	}

	// A raw key as the engine takes it: the scan code, with 0x100 for an
	// extended key, as the key messages give it (HIWORD(lParam) & 0x1ff).
	private void RawKey(RAWKEYBOARD* key)
	{
		const ushort VK_NUMLOCK = 0x90;
		const ushort VK_SHIFT = 0x10;
		// a key the keyboard sends only as part of another (the second
		// half of Pause, the Shift around some keys with Num Lock on)
		if (key->VKey == 0xff || (key->VKey == VK_SHIFT && (key->Flags & Win32.RI_KEY_E0) != 0))
			return;
		int code;
		if ((key->Flags & Win32.RI_KEY_E1) != 0)
			code = 0x45;                // Pause
		else if (key->VKey == VK_NUMLOCK)
			code = 0x145;               // Num Lock is extended in key messages
		else
			code = key->MakeCode | ((key->Flags & Win32.RI_KEY_E0) != 0 ? 0x100 : 0);
		bool down = (key->Flags & Win32.RI_KEY_BREAK) == 0;
		// a held key repeats; the machine wants one press
		if (down ? m_keysDown.Add(code) : m_keysDown.Remove(code))
			Engine.Key(code, down ? 1 : 0);
	}

	//------------------------------------------------------------
	//  The mouse
	//------------------------------------------------------------

	[UnmanagedCallersOnly]
	private static void OnPointer(void* context, int hide, int capture)
	{
		try
		{
			From(context).SetPointer(hide != 0, capture != 0);
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	// MAME hides the pointer over the view and holds it there: the
	// pointer stays at the view's centre, and the mouse's movement comes
	// from raw input.
	private void SetPointer(bool hide, bool capture)
	{
		m_hidePointer = hide;
		bool held = capture != m_capturePointer;
		m_capturePointer = capture;
		UpdateCursor();
		if (capture)
		{
			Point centre = m_panel.TransformToVisual(null).TransformPoint(
				new Point(m_panel.ActualWidth / 2, m_panel.ActualHeight / 2));
			var point = new POINT { X = Scale(centre.X), Y = Scale(centre.Y) };
			Win32.ClientToScreen(m_hwnd, ref point);
			Win32.SetCursorPos(point.X, point.Y);
			var clip = new RECT { Left = point.X, Top = point.Y, Right = point.X + 1, Bottom = point.Y + 1 };
			Win32.ClipCursor(&clip);
		}
		else
		{
			Win32.ClipCursor(null);
		}
		if (held)
			PointerHeldChanged?.Invoke(capture);
	}

	private void UpdateCursor()
	{
		bool hidden = m_hidePointer && m_pointerInside;
		if (hidden == m_cursorHidden)
			return;
		m_cursorHidden = hidden;
		Win32.ShowCursor(!hidden);
	}

	private void ReleaseCapture()
	{
		if (m_capturePointer)
		{
			Win32.ClipCursor(null);
			m_capturePointer = false;
			PointerHeldChanged?.Invoke(false);
		}
		m_hidePointer = false;
		UpdateCursor();
	}

	private void OnPointerEntered(object sender, PointerRoutedEventArgs e)
	{
		m_pointerInside = true;
		m_pointerPosition = e.GetCurrentPoint(m_panel).Position;
		if (m_running)
			Engine.MouseInside(1);
		UpdateCursor();
	}

	private void OnPointerMoved(object sender, PointerRoutedEventArgs e)
	{
		Point position = e.GetCurrentPoint(m_panel).Position;
		if (m_running && m_pointerInside && !m_capturePointer)
			Engine.MouseMove(position.X - m_pointerPosition.X, position.Y - m_pointerPosition.Y);
		m_pointerPosition = position;
		if (!m_pointerInside)
		{
			m_pointerInside = true;
			if (m_running)
				Engine.MouseInside(1);
			UpdateCursor();
		}
	}

	private void OnPointerExited(object sender, PointerRoutedEventArgs e)
	{
		m_pointerInside = false;
		if (m_running)
			Engine.MouseInside(0);
		UpdateCursor();
	}

	// MAME's mouse buttons: left, right, middle, then back and forward.
	private void OnPointerButton(object sender, PointerRoutedEventArgs e)
	{
		if (!m_running || e.Pointer.PointerDeviceType != PointerDeviceType.Mouse)
			return;
		(int button, bool down) = e.GetCurrentPoint(m_panel).Properties.PointerUpdateKind switch
		{
			PointerUpdateKind.LeftButtonPressed => (0, true),
			PointerUpdateKind.LeftButtonReleased => (0, false),
			PointerUpdateKind.RightButtonPressed => (1, true),
			PointerUpdateKind.RightButtonReleased => (1, false),
			PointerUpdateKind.MiddleButtonPressed => (2, true),
			PointerUpdateKind.MiddleButtonReleased => (2, false),
			PointerUpdateKind.XButton1Pressed => (3, true),
			PointerUpdateKind.XButton1Released => (3, false),
			PointerUpdateKind.XButton2Pressed => (4, true),
			PointerUpdateKind.XButton2Released => (4, false),
			_ => (-1, false),
		};
		if (button < 0)
			return;
		if (down)
			m_panel.CapturePointer(e.Pointer);
		Engine.MouseButton(button, down ? 1 : 0);
		e.Handled = true;
	}

	// A notch of the wheel is 120; positive turns away from the user.
	private void OnPointerWheel(object sender, PointerRoutedEventArgs e)
	{
		var properties = e.GetCurrentPoint(m_panel).Properties;
		if (!m_running || properties.IsHorizontalMouseWheel)
			return;
		Engine.MouseWheel(properties.MouseWheelDelta / 120.0);
		e.Handled = true;
	}
}

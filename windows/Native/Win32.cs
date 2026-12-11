// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The Win32 calls the app makes: the message pump that runs while MAME
// runs, raw input, the pointer, window shape and the shell.

using System.Runtime.InteropServices;

namespace Pinesy.Native;

[StructLayout(LayoutKind.Sequential)]
internal struct POINT
{
	public int X;
	public int Y;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RECT
{
	public int Left;
	public int Top;
	public int Right;
	public int Bottom;
}

[StructLayout(LayoutKind.Sequential)]
internal struct MSG
{
	public nint Hwnd;
	public uint Message;
	public nuint WParam;
	public nint LParam;
	public uint Time;
	public POINT Pt;
	public uint Private;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RAWINPUTDEVICE
{
	public ushort UsagePage;
	public ushort Usage;
	public uint Flags;
	public nint Target;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RAWINPUTHEADER
{
	public uint Type;
	public uint Size;
	public nint Device;
	public nuint WParam;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RAWKEYBOARD
{
	public ushort MakeCode;
	public ushort Flags;
	public ushort Reserved;
	public ushort VKey;
	public uint Message;
	public uint ExtraInformation;
}

[StructLayout(LayoutKind.Sequential)]
internal struct RAWMOUSE
{
	public ushort Flags;
	public ushort ButtonFlags;
	public ushort ButtonData;
	public uint RawButtons;
	public int LastX;
	public int LastY;
	public uint ExtraInformation;
}

internal static unsafe partial class Win32
{
	public const uint WM_DESTROY = 0x0002;
	public const uint WM_SIZE = 0x0005;
	public const uint WM_CLOSE = 0x0010;
	public const uint WM_QUIT = 0x0012;
	public const uint WM_SETCURSOR = 0x0020;
	public const uint WM_GETMINMAXINFO = 0x0024;
	public const uint WM_INPUT = 0x00FF;
	public const uint WM_KEYDOWN = 0x0100;
	public const uint WM_KEYUP = 0x0101;
	public const uint WM_CHAR = 0x0102;
	public const uint WM_DEADCHAR = 0x0103;
	public const uint WM_SYSKEYDOWN = 0x0104;
	public const uint WM_SYSKEYUP = 0x0105;
	public const uint WM_SYSCHAR = 0x0106;
	public const uint WM_SYSDEADCHAR = 0x0107;
	public const uint WM_SIZING = 0x0214;

	public const uint PM_REMOVE = 0x0001;
	public const uint RIM_TYPEMOUSE = 0;
	public const uint RIM_TYPEKEYBOARD = 1;
	public const uint RID_INPUT = 0x10000003;
	public const uint RIDEV_REMOVE = 0x00000001;
	public const ushort RI_KEY_BREAK = 0x01;
	public const ushort RI_KEY_E0 = 0x02;
	public const ushort RI_KEY_E1 = 0x04;
	public const ushort MOUSE_MOVE_ABSOLUTE = 0x01;
	public const int GA_ROOT = 2;
	public const int VK_F4 = 0x73;
	public const int GWLP_HWNDPARENT = -8;

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool PeekMessageW(out MSG msg, nint hwnd, uint filterMin, uint filterMax, uint remove);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool TranslateMessage(in MSG msg);

	[LibraryImport("user32.dll")]
	public static partial nint DispatchMessageW(in MSG msg);

	[LibraryImport("user32.dll")]
	public static partial void PostQuitMessage(int exitCode);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool PostMessageW(nint hwnd, uint message, nuint wParam, nint lParam);

	[LibraryImport("user32.dll")]
	public static partial nint GetAncestor(nint hwnd, int flags);

	[LibraryImport("user32.dll")]
	public static partial nint SetWindowLongPtrW(nint hwnd, int index, nint value);

	[LibraryImport("user32.dll")]
	public static partial nint GetForegroundWindow();

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool RegisterRawInputDevices(RAWINPUTDEVICE* devices, uint count, uint size);

	[LibraryImport("user32.dll")]
	public static partial uint GetRawInputData(nint rawInput, uint command, void* data, ref uint size, uint headerSize);

	[LibraryImport("user32.dll")]
	public static partial int ShowCursor([MarshalAs(UnmanagedType.Bool)] bool show);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool ClipCursor(RECT* rect);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool SetCursorPos(int x, int y);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool GetCursorPos(out POINT point);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool ClientToScreen(nint hwnd, ref POINT point);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool GetClientRect(nint hwnd, out RECT rect);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool GetWindowRect(nint hwnd, out RECT rect);

	[LibraryImport("user32.dll", EntryPoint = "FindWindowExW", StringMarshalling = StringMarshalling.Utf16)]
	public static partial nint FindWindowEx(nint parent, nint after, string? className, string? title);

	[LibraryImport("user32.dll")]
	public static partial uint GetDpiForWindow(nint hwnd);

	[LibraryImport("user32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool SetForegroundWindow(nint hwnd);

	// Microsoft.UI.Windowing.Core.dll, from the Windows App SDK: lets
	// XAML take its keyboard accelerators and focus moves from a message
	// before it is dispatched (microsoft.ui.dispatching.interop.h).
	[LibraryImport("Microsoft.UI.Windowing.Core.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool ContentPreTranslateMessage(in MSG msg);

	public delegate nint SubclassProc(nint hwnd, uint message, nuint wParam, nint lParam, nuint id, nuint data);

	[DllImport("comctl32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static extern bool SetWindowSubclass(nint hwnd, SubclassProc proc, nuint id, nuint data);

	[DllImport("comctl32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static extern bool RemoveWindowSubclass(nint hwnd, SubclassProc proc, nuint id);

	[LibraryImport("comctl32.dll")]
	public static partial nint DefSubclassProc(nint hwnd, uint message, nuint wParam, nint lParam);

	[LibraryImport("shell32.dll")]
	public static partial void SHAddToRecentDocs(uint flags, [MarshalAs(UnmanagedType.LPWStr)] string path);

	[LibraryImport("shell32.dll")]
	public static partial void SHChangeNotify(int eventId, uint flags, nint item1, nint item2);

	[LibraryImport("kernel32.dll")]
	[return: MarshalAs(UnmanagedType.Bool)]
	public static partial bool AttachConsole(uint processId);
}

internal static partial class Shell32
{
	[LibraryImport("shell32.dll", StringMarshalling = StringMarshalling.Utf16)]
	private static partial nint CommandLineToArgvW(string commandLine, out int count);

	[LibraryImport("kernel32.dll")]
	private static partial nint LocalFree(nint memory);

	// A command line split as Windows splits it.
	public static string[] Split(string commandLine)
	{
		nint words = CommandLineToArgvW(commandLine, out int count);
		if (words == 0)
			return [];
		try
		{
			var result = new string[count];
			for (int i = 0; i < count; i++)
				result[i] = Marshal.PtrToStringUni(Marshal.ReadIntPtr(words, i * IntPtr.Size)) ?? "";
			return result;
		}
		finally
		{
			LocalFree(words);
		}
	}
}

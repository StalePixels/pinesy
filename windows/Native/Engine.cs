// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The engine's C interface, ../../engine/include/pinesy.h, which
// documents every call. libmame_pinesy.dll is beside the app. x64 has
// one calling convention, so the C calls need none named.

using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Pinesy.Native;

[StructLayout(LayoutKind.Sequential)]
internal unsafe struct PinesyHost
{
	public void* View;
	public delegate* unmanaged<void*, void*, int, int, int, void> Frame;
	public delegate* unmanaged<void*, int, byte*, void> Output;
	public delegate* unmanaged<void*, int, int, void> Aspect;
	public delegate* unmanaged<void*, int, int, void> Size;
	public delegate* unmanaged<void*, void> Pump;
	public delegate* unmanaged<void*, int, int, void> Pointer;
	public delegate* unmanaged<void*, int, void> Stopped;
	public void* Context;
}

[StructLayout(LayoutKind.Sequential)]
internal struct pinesy_debug_view_layout_t
{
	public int total_columns, total_rows;
	public int columns, rows;
	public int column, row;
	public int cursor_column, cursor_row;
	public int cursor_visible;
	public int cursor_supported;
}

[StructLayout(LayoutKind.Sequential)]
internal struct pinesy_debug_memory_t
{
	public int format;
	public int chunks_per_row;
	public int reverse;
	public int physical;
	public int radix;
}

[StructLayout(LayoutKind.Sequential)]
internal struct pinesy_debug_cursor_t
{
	public int visible;
	public uint address;
	public int visible_cpu;
	public int breakpoint;
	public int breakpoint_enabled;
}

[StructLayout(LayoutKind.Sequential)]
internal unsafe struct PinesyDebuggerHost
{
	public delegate* unmanaged<void*, int, void> Stop;
	public delegate* unmanaged<void*, void> Pump;
	public delegate* unmanaged<void*, void> Update;
	public delegate* unmanaged<void*, void> End;
	public void* Context;
	public delegate* unmanaged<void*, byte*> SaveLayout;
	public delegate* unmanaged<void*, byte*, void> RestoreLayout;
}

internal static unsafe partial class Engine
{
	private const string Library = "libmame_pinesy.dll";

	[LibraryImport(Library, EntryPoint = "pinesy_request_exit")]
	public static partial int RequestExit();

	[LibraryImport(Library, EntryPoint = "pinesy_reset")]
	public static partial int Reset(int hard);

	[LibraryImport(Library, EntryPoint = "pinesy_toggle_pointer")]
	public static partial int TogglePointer();

	[LibraryImport(Library, EntryPoint = "pinesy_continue")]
	public static partial int Continue();

	[LibraryImport(Library, EntryPoint = "pinesy_set_lua_channel", StringMarshalling = StringMarshalling.Utf8)]
	public static partial void SetLuaChannel(string? address);

	[LibraryImport(Library, EntryPoint = "pinesy_lua_channel_valid", StringMarshalling = StringMarshalling.Utf8)]
	public static partial int LuaChannelValid(string address);

	[LibraryImport(Library, EntryPoint = "pinesy_key")]
	public static partial void Key(int keycode, int down);

	[LibraryImport(Library, EntryPoint = "pinesy_char")]
	public static partial void Char(uint ch);

	[LibraryImport(Library, EntryPoint = "pinesy_mouse_inside")]
	public static partial void MouseInside(int inside);

	[LibraryImport(Library, EntryPoint = "pinesy_mouse_move")]
	public static partial void MouseMove(double dx, double dy);

	[LibraryImport(Library, EntryPoint = "pinesy_mouse_button")]
	public static partial void MouseButton(int button, int down);

	[LibraryImport(Library, EntryPoint = "pinesy_mouse_wheel")]
	public static partial void MouseWheel(double notches);

	[LibraryImport(Library, EntryPoint = "pinesy_view_size")]
	public static partial void ViewSize(int width, int height, int pixelWidth, int pixelHeight);

	[LibraryImport(Library, EntryPoint = "pinesy_frame_rect")]
	public static partial int FrameRect(int frameWidth, int frameHeight, int viewWidth, int viewHeight,
		out int x, out int y, out int width, out int height);

	[LibraryImport(Library, EntryPoint = "pinesy_focus")]
	public static partial void Focus(int focused);

	[LibraryImport(Library, EntryPoint = "pinesy_stderr_capture")]
	public static partial int StderrCapture();

	[LibraryImport(Library, EntryPoint = "pinesy_stderr_text")]
	public static partial ulong StderrText(delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_stderr_listen")]
	public static partial void StderrListen(delegate* unmanaged<void*, byte*, int, ulong, void> fn, void* context);

	// The debugger (pinesy.h, "The debugger, with windows the host draws")
	public const int DebugConsole = 1, DebugState = 2, DebugDisassembly = 3, DebugMemory = 4, DebugLog = 5,
		DebugBreakpoints = 6, DebugWatchpoints = 7, DebugRegisterPoints = 8, DebugExceptionPoints = 9;
	public const byte DebugChanged = 0x01, DebugSelected = 0x02, DebugInvalid = 0x04, DebugDisabled = 0x08,
		DebugAncillary = 0x10, DebugCurrent = 0x20, DebugComment = 0x40, DebugVisited = 0x80;
	public const int DebugKeyUp = 1, DebugKeyDown = 2, DebugKeyLeft = 3, DebugKeyRight = 4, DebugKeyPageUp = 5,
		DebugKeyPageDown = 6, DebugKeyHome = 7, DebugKeyCtrlHome = 8, DebugKeyEnd = 9, DebugKeyCtrlEnd = 10,
		DebugKeyCtrlRight = 11, DebugKeyCtrlLeft = 12;

	[LibraryImport(Library, EntryPoint = "pinesy_set_debugger_host")]
	public static partial void SetDebuggerHost(PinesyDebuggerHost* host);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_create")]
	public static partial void* DebugViewCreate(int type, delegate* unmanaged<void*, void> changed, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_destroy")]
	public static partial void DebugViewDestroy(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_size")]
	public static partial void DebugViewSetSize(nint view, int columns, int rows);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_position")]
	public static partial void DebugViewSetPosition(nint view, int column, int row);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_layout")]
	public static partial void DebugViewLayout(nint view, out pinesy_debug_view_layout_t layout);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_cursor")]
	public static partial void DebugViewSetCursor(nint view, int visible, int column, int row);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_data")]
	public static partial byte* DebugViewData(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_char")]
	public static partial void DebugViewChar(nint view, int character);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_click")]
	public static partial void DebugViewClick(nint view, int button, int column, int row);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_sources")]
	public static partial int DebugViewSources(nint view, delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_source")]
	public static partial int DebugViewSetSource(nint view, int index);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_source_for_cpu")]
	public static partial int DebugViewSetSourceForCpu(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_expression", StringMarshalling = StringMarshalling.Utf8)]
	public static partial void DebugViewSetExpression(nint view, string expression);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_disassembly")]
	public static partial void DebugViewSetDisassembly(nint view, int rightColumn);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_memory")]
	public static partial void DebugViewSetMemory(nint view, int format, int chunksPerRow, int reverse, int physical);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_expression")]
	public static partial void DebugViewExpression(nint view, delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_memory")]
	public static partial void DebugViewMemory(nint view, out pinesy_debug_memory_t memory);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_set_address_radix")]
	public static partial void DebugViewSetAddressRadix(nint view, int radix);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_memory_last_pc")]
	public static partial int DebugViewMemoryLastPc(nint view, delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_source_for_space", StringMarshalling = StringMarshalling.Utf8)]
	public static partial int DebugViewSourceForSpace(nint view, string tag, int space);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_cursor")]
	public static partial int DebugViewCursor(nint view, out pinesy_debug_cursor_t cursor);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_toggle_breakpoint")]
	public static partial int DebugViewToggleBreakpoint(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_enable_breakpoint")]
	public static partial int DebugViewEnableBreakpoint(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_view_run_to_cursor")]
	public static partial int DebugViewRunToCursor(nint view);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_font")]
	public static partial double DebugFont(delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_images")]
	public static partial void DebugImages(delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_image_mount", StringMarshalling = StringMarshalling.Utf8)]
	public static partial int DebugImageMount(int index, string file);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_image_unmount")]
	public static partial int DebugImageUnmount(int index);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_devices")]
	public static partial void DebugDevices(delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_device", StringMarshalling = StringMarshalling.Utf8)]
	public static partial void DebugDevice(string tag, delegate* unmanaged<void*, byte*, void> fn, void* context);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_command", StringMarshalling = StringMarshalling.Utf8)]
	public static partial int DebugCommand(string command);

	[LibraryImport(Library, EntryPoint = "pinesy_debug_break")]
	public static partial void DebugBreak();

	[LibraryImport(Library, EntryPoint = "pinesy_debug_stopped")]
	public static partial int DebugStopped();

	[LibraryImport(Library, EntryPoint = "pinesy_debug_cpu_name")]
	public static partial void DebugCpuName(delegate* unmanaged<void*, byte*, void> fn, void* context);

	// Text from a pinesy_text_fn, as a string.
	public static string Text(Action<nint> call)
	{
		string? result = null;
		var handle = GCHandle.Alloc(new StrongBox<string?>(null));
		try
		{
			call(GCHandle.ToIntPtr(handle));
			result = ((StrongBox<string?>)handle.Target!).Value;
		}
		finally
		{
			handle.Free();
		}
		return result ?? "";
	}

	[UnmanagedCallersOnly]
	public static void ReceiveText(void* context, byte* text)
	{
		((StrongBox<string?>)GCHandle.FromIntPtr((nint)context).Target!).Value = Marshal.PtrToStringUTF8((nint)text);
	}
}

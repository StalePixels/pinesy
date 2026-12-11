// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The engine's C interface, ../../engine/include/pinesy.h, which
// documents every call. libmame_pinesy.dll is beside the app. x64 has
// one calling convention, so the C calls need none named.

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
}

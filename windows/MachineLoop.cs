// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The message pump that runs while MAME runs.
//
// pinesy_run() keeps MAME's own main loop on the UI thread, and MAME
// calls the host's pump callback from its event processing and from
// the debugger's wait loop. The pump runs every message waiting on the
// thread, as the Windows App SDK's own loop does: the machine window
// takes its key messages first, then ContentPreTranslateMessage() gives
// XAML its accelerators and focus moves, then the message is
// translated and dispatched. The DispatcherQueue runs its work and
// timers from these messages, and it allows a loop nested in another
// one, so XAML stays live in every window while a machine runs.

using Pinesy.Native;

namespace Pinesy;

internal static unsafe class MachineLoop
{
	// The machine window of the run, which takes its keys and raw input.
	public static MachineWindow? Window { get; set; }

	// A WM_QUIT taken while MAME ran: the run is asked to end, and the
	// message goes back on the queue when it has.
	private static bool s_quit;
	private static int s_quitCode;

	[System.Runtime.InteropServices.UnmanagedCallersOnly]
	public static void Pump(void* context)
	{
		try
		{
			PumpOnce();
		}
		catch (Exception e)
		{
			Program.Fail(e);
		}
	}

	// Runs every waiting message once, without waiting.
	public static void PumpOnce()
	{
		while (Win32.PeekMessageW(out MSG msg, 0, 0, 0, Win32.PM_REMOVE))
		{
			if (msg.Message == Win32.WM_QUIT)
			{
				s_quit = true;
				s_quitCode = (int)msg.WParam;
				Engine.RequestExit();
				continue;
			}
			if (Window != null && Window.TakeMessage(in msg))
				continue;
			if (Win32.ContentPreTranslateMessage(in msg))
				continue;
			Win32.TranslateMessage(in msg);
			Win32.DispatchMessageW(in msg);
		}
	}

	// After a run: a quit taken during it goes back on the queue.
	public static void RunEnded()
	{
		if (!s_quit)
			return;
		s_quit = false;
		Win32.PostQuitMessage(s_quitCode);
	}
}

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Runs one machine at a time, in its own window. pinesy_run() keeps
// MAME's loop on the UI thread until the machine stops; MachineLoop
// runs the app's messages meanwhile.

using Pinesy.Native;

namespace Pinesy;

internal sealed unsafe class MachineRunner
{
	private readonly App m_app;

	public MachineRunner(App app) => m_app = app;

	public bool Running { get; private set; }

	// MAME holds the pointer in the machine's view.
	public bool PointerHeld { get; private set; }

	// Running or PointerHeld changed.
	public event Action? Changed;

	// A run ended with an error: the title, MAME's exit code and its
	// error lines.
	public event Action<string, int, string>? Failed;

	public void Start(string title, List<string> arguments, bool debug, int windowSize, bool takesMouse, bool mouse,
		bool piPaused)
	{
		if (Running)
			return;
		Running = true;
		Changed?.Invoke();
		// pinesy_run() keeps its own loop. It starts from the dispatcher,
		// so the click or key that asked for the run has been handled first.
		m_app.Dispatcher.TryEnqueue(() => Run(title, arguments, debug, windowSize, takesMouse, mouse, piPaused));
	}

	private void Run(string title, List<string> arguments, bool debug, int windowSize, bool takesMouse, bool mouse,
		bool piPaused)
	{
		int code = 0;
		bool ran = false;
		var window = new MachineWindow(title, windowSize);
		window.PointerHeldChanged += held =>
		{
			if (held == PointerHeld)
				return;
			PointerHeld = held;
			Changed?.Invoke();
		};
		if (window.ShowAndWait())
		{
			PinesyHost host = window.Host();
			MachineLoop.Window = window;
			window.SetRunning(true);
			code = m_app.Core.Run(arguments, debug, takesMouse, mouse, piPaused, &host);
			window.SetRunning(false);
			MachineLoop.Window = null;
			ran = true;
		}
		string errors = window.Errors;
		window.Close();

		Running = false;
		PointerHeld = false;
		Changed?.Invoke();
		MachineLoop.RunEnded();

		if (ran && code != 0)
			Failed?.Invoke(title, code, errors);
	}

	public void Stop()
	{
		if (Running)
			Engine.RequestExit();
	}

	public void Reset(bool hard)
	{
		if (Running)
			Engine.Reset(hard ? 1 : 0);
	}

	public void TogglePointer()
	{
		if (Running)
			Engine.TogglePointer();
	}

	// Headless mode with a machine window: MAME's command line from the
	// executable's arguments. A window closed before the run still runs
	// MAME, so the exit code is MAME's; the engine keeps an exit request
	// made before the machine starts, so the machine stops at once.
	public static int RunHeadless(Core core, string[] arguments)
	{
		int split = Array.IndexOf(arguments, "--");
		IEnumerable<string> mame = split >= 0 ? arguments.Skip(split + 1) : arguments;
		string title = mame.FirstOrDefault(a => a.Length == 0 || a[0] != '-') ?? "Pi/Ne-Sy";

		var window = new MachineWindow(title, CoreApi.WindowFit);
		if (!window.ShowAndWait())
			Engine.RequestExit();
		PinesyHost host = window.Host();
		MachineLoop.Window = window;
		window.SetRunning(true);
		using var argv = new Utf8Arguments(arguments);
		int code = CoreApi.pinesy_core_headless(core.Handle, argv.Count, argv.Pointers, &host);
		window.SetRunning(false);
		MachineLoop.Window = null;
		window.Close();
		MachineLoop.RunEnded();
		return code;
	}
}

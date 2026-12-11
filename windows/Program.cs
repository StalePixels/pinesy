// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Entry point. With arguments, Pinesy runs MAME headless with that
// command line and exits with MAME's exit code (../app/README.md,
// "Headless"). Without, it starts the app, which keeps its stderr for
// the Error Viewer.
//
// A .pinesy file opened from Explorer comes as "--open <file>", which the
// installer registers for the type: it opens the file in the app, and
// never starts headless mode. One app runs per user: a second launch or
// open goes to it.

using System.Runtime.InteropServices;
using System.Text;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.Windows.AppLifecycle;
using Pinesy.Native;

namespace Pinesy;

internal static class Program
{
	// The key that makes one app per user.
	private const string InstanceKey = "Pinesy";

	// The exit code Main returns after the XAML loop ends.
	public static int ExitCode { get; set; }

	// The switch that opens a .pinesy file in the app.
	public const string OpenSwitch = "--open";

	// What a headless run with a window runs; null for the app.
	public static string[]? HeadlessArguments { get; private set; }

	// The executable a copied command line starts: Pinesy.com, the
	// console program beside the app, so a shell waits for the run and
	// shows its output.
	public static string ExecutablePath => Path.Combine(Core.ProgramFolder, "Pinesy.com");

	[STAThread]
	private static int Main(string[] args)
	{
		WinRT.ComWrappersSupport.InitializeComWrappers();

		AppActivationArguments activation = AppInstance.GetCurrent().GetActivatedEventArgs();
		bool open = args.Length == 2 && args[0] == OpenSwitch;
		if (args.Length > 0 && !open)
			return Headless(args);

		AppInstance main = AppInstance.FindOrRegisterForKey(InstanceKey);
		if (!main.IsCurrent)
		{
			Redirect(main, activation);
			return 0;
		}
		main.Activated += (_, redirected) => App.Current?.Redirected(redirected);

		Engine.StderrCapture();
		StartXaml(() => new App(activation));
		Updates.RunSetup();
		return ExitCode;
	}

	private static void StartXaml(Func<Application> make)
	{
		Application.Start(_ =>
		{
			var context = new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread());
			SynchronizationContext.SetSynchronizationContext(context);
			make();
		});
	}

	// Passes a launch or an open to the app that runs, and waits until it
	// has taken it. The wait must not block the thread's COM calls, so it
	// runs on another thread.
	private static void Redirect(AppInstance main, AppActivationArguments activation)
	{
		using var done = new ManualResetEventSlim();
		Task.Run(async () =>
		{
			try
			{
				await main.RedirectActivationToAsync(activation);
			}
			finally
			{
				done.Set();
			}
		});
		done.Wait();
	}

	//------------------------------------------------------------
	//  Headless mode
	//------------------------------------------------------------

	private static unsafe int Headless(string[] args)
	{
		using var core = new Core();
		// a window, and with it XAML, only for a run that starts a machine
		// without -video none, or opens the debugger's windows; a MAME
		// command such as -listxml needs neither
		using var argv = new Utf8Arguments(args);
		if (CoreApi.pinesy_core_headless_window(core.Handle, argv.Count, argv.Pointers) == 0
			&& CoreApi.pinesy_core_opens_debugger_windows(argv.Count, argv.Pointers) == 0)
			return CoreApi.pinesy_core_headless(core.Handle, argv.Count, argv.Pointers, null);

		HeadlessArguments = args;
		StartXaml(() => new App(null));
		return ExitCode;
	}

	// An exception that must not pass into the engine: it is reported and
	// the process ends, as an unhandled exception would end it.
	public static void Fail(Exception e)
	{
		Console.Error.WriteLine("Pinesy: " + e);
		Environment.FailFast("Pinesy: " + e.Message, e);
	}
}

// An argument vector for the C interfaces: UTF-8, NUL-terminated, freed
// with the object.
internal sealed unsafe class Utf8Arguments : IDisposable
{
	private readonly nint[] m_strings;
	private readonly byte** m_pointers;

	public Utf8Arguments(IReadOnlyList<string> arguments)
	{
		m_strings = new nint[arguments.Count];
		m_pointers = (byte**)NativeMemory.Alloc((nuint)Math.Max(1, arguments.Count), (nuint)sizeof(byte*));
		for (int i = 0; i < arguments.Count; i++)
		{
			byte[] bytes = Encoding.UTF8.GetBytes(arguments[i] + '\0');
			m_strings[i] = (nint)NativeMemory.Alloc((nuint)bytes.Length);
			Marshal.Copy(bytes, 0, m_strings[i], bytes.Length);
			m_pointers[i] = (byte*)m_strings[i];
		}
	}

	public int Count => m_strings.Length;

	public byte** Pointers => m_pointers;

	public void Dispose()
	{
		foreach (nint text in m_strings)
			NativeMemory.Free((void*)text);
		NativeMemory.Free(m_pointers);
	}
}

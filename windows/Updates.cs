// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Updates (../app/README.md, "Updates"). A build that CI made looks once,
// at startup, for a newer build of its own track. A local build has no
// identity and never looks.
//
// The app reads its track's appcast itself, and the core decides whether
// the build it finds gets the out-of-date notice. The notice is a bar at
// the top of the app's windows (UpdateBar). After Update, WinSparkle
// downloads the build, with its own progress window, checks its EdDSA
// signature and runs its installer; the app then quits, so the installer
// can replace it.

using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using System.Xml.Linq;
using Pinesy.Native;

namespace Pinesy;

internal sealed class Updates
{
	// The key that checks an update's EdDSA signature, the public half of
	// the key CI signs every update with (the macOS app's SUPublicEDKey).
	private const string PublicKey = "Pu+jxaE+ygSOh4LSBwP4r7YmG06uZslGUY5Ye6DrCXE=";

	private static readonly XNamespace Sparkle = "http://www.andymatuschak.org/xml-namespaces/sparkle";
	private static Updates? s_current;

	private readonly App m_app;
	private bool m_sparkleStarted;

	public Updates(App app)
	{
		m_app = app;
		s_current = this;
	}

	// The notice to show: the newer build and the texts, or null.
	public (string Build, JsonObject Texts)? Notice { get; private set; }

	public event Action? NoticeChanged;

	public async void Start()
	{
		if (!m_app.Core.UpdateChecks || m_app.Core.BuildIdentity["kind"]?.GetValue<string>() != "windows")
			return;
		string? url = m_app.Core.AppcastUrl;
		if (url == null)
			return;
		string? newest = await NewestBuild(url);
		if (newest == null || !m_app.Core.UpdateNotice(newest))
			return;
		Notice = (newest, m_app.Core.UpdateTexts(newest));
		NoticeChanged?.Invoke();
	}

	// The newest version in the appcast; null when it cannot be read.
	private static async Task<string?> NewestBuild(string url)
	{
		try
		{
			using var client = new HttpClient { Timeout = TimeSpan.FromSeconds(30) };
			client.DefaultRequestHeaders.UserAgent.ParseAdd("Pinesy");
			XDocument appcast = XDocument.Parse(await client.GetStringAsync(url));
			string? newest = null;
			foreach (XElement item in appcast.Descendants("item"))
			{
				string? version = item.Element(Sparkle + "version")?.Value.Trim();
				if (!string.IsNullOrEmpty(version)
					&& (newest == null || CoreApi.pinesy_core_compare_versions(version, newest) > 0))
					newest = version;
			}
			return newest;
		}
		catch (Exception e) when (e is HttpRequestException or TaskCanceledException or System.Xml.XmlException)
		{
			// offline, or the server cannot answer: no notice this time
			return null;
		}
	}

	// A choice of the notice: PINESY_CORE_UPDATE_*, or -1 when it was
	// closed without one.
	public void Choose(int choice)
	{
		if (Notice is not (string build, _))
			return;
		Notice = null;
		NoticeChanged?.Invoke();
		if (choice < 0)
			return;
		m_app.Core.UpdateChoice(choice, build);
		if (choice == CoreApi.UpdateNow)
			Install();
	}

	private unsafe void Install()
	{
		if (!m_sparkleStarted)
		{
			m_sparkleStarted = true;
			string? url = m_app.Core.AppcastUrl;
			string version = m_app.Core.BuildIdentity["version"]?.GetValue<string>() ?? "0";
			WinSparkle.win_sparkle_set_appcast_url(url ?? "");
			WinSparkle.win_sparkle_set_eddsa_public_key(PublicKey);
			WinSparkle.win_sparkle_set_app_details("StalePixels", "Pi/Ne-Sy", version);
			WinSparkle.win_sparkle_set_registry_path("Software\\StalePixels\\Pinesy\\WinSparkle");
			WinSparkle.win_sparkle_set_automatic_check_for_updates(0);
			WinSparkle.win_sparkle_set_can_shutdown_callback(&CanShutdown);
			WinSparkle.win_sparkle_set_shutdown_request_callback(&ShutdownRequest);
			WinSparkle.win_sparkle_init();
		}
		WinSparkle.win_sparkle_check_update_with_ui_and_install();
	}

	public static void Stop()
	{
		if (s_current?.m_sparkleStarted == true)
			WinSparkle.win_sparkle_cleanup();
	}

	// On WinSparkle's thread: the installer may start unless a machine runs.
	[UnmanagedCallersOnly(CallConvs = [typeof(System.Runtime.CompilerServices.CallConvCdecl)])]
	private static int CanShutdown() => s_current?.m_app.Runner.Running == true ? 0 : 1;

	// On WinSparkle's thread: the installer has started, so the app quits.
	[UnmanagedCallersOnly(CallConvs = [typeof(System.Runtime.CompilerServices.CallConvCdecl)])]
	private static void ShutdownRequest()
	{
		App? app = s_current?.m_app;
		app?.Dispatcher.TryEnqueue(app.Quit);
	}
}

// WinSparkle.dll, beside the app (winsparkle.sh gets it).
internal static unsafe partial class WinSparkle
{
	private const string Library = "WinSparkle.dll";

	[LibraryImport(Library)]
	public static partial void win_sparkle_init();

	[LibraryImport(Library)]
	public static partial void win_sparkle_cleanup();

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial void win_sparkle_set_appcast_url(string url);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int win_sparkle_set_eddsa_public_key(string key);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf16)]
	public static partial void win_sparkle_set_app_details(string company, string app, string version);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial void win_sparkle_set_registry_path(string path);

	[LibraryImport(Library)]
	public static partial void win_sparkle_set_automatic_check_for_updates(int state);

	[LibraryImport(Library)]
	public static partial void win_sparkle_set_can_shutdown_callback(delegate* unmanaged[Cdecl]<int> callback);

	[LibraryImport(Library)]
	public static partial void win_sparkle_set_shutdown_request_callback(delegate* unmanaged[Cdecl]<void> callback);

	[LibraryImport(Library)]
	public static partial void win_sparkle_check_update_with_ui_and_install();
}

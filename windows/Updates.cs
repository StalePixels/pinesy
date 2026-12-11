// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Updates (../app/README.md, "Updates"). A build that CI made looks once,
// at startup, for a newer build of its own track. A local build has no
// identity and never looks.
//
// The app reads its track's appcast, and the core picks the newest build
// in it and decides whether it gets the out-of-date notice. Every step
// shows in the update bar at the top of the app's windows (UpdateBar).
// After Update, the app downloads the build's setup program, and the
// core checks its EdDSA signature. The app then quits, and the setup
// program, run with /S /RUN, replaces it and starts the new build. While
// a machine runs, the app waits for it to stop before it quits.

using System.Diagnostics;
using System.Text.Json.Nodes;
using Pinesy.Native;

namespace Pinesy;

internal sealed class Updates
{
	// The key that checks an update's EdDSA signature, the public half of
	// the key CI signs every update with (the macOS app's SUPublicEDKey).
	private const string PublicKey = "Pu+jxaE+ygSOh4LSBwP4r7YmG06uZslGUY5Ye6DrCXE=";

	// The setup program's switches: no questions, and the app starts
	// again when it is installed (installer/pinesy.nsi).
	private const string SetupArguments = "/S /RUN";

	private static Updates? s_current;

	private readonly App m_app;
	private JsonObject? m_newest;   // the appcast's newest build: version, url, length, signature
	private CancellationTokenSource? m_download;
	private string? m_setup;        // the checked setup program, run when the app ends

	public Updates(App app)
	{
		m_app = app;
		s_current = this;
		m_app.Runner.Changed += () =>
		{
			if (State is UpdateState.Waiting && !m_app.Runner.Running)
				Quit();
		};
	}

	// What the update bar shows; null for nothing.
	public UpdateState? State { get; private set; }

	// The download's progress, from 0 to 1, while State is Downloading.
	public double Progress { get; private set; }
	public string ProgressText { get; private set; } = "";

	public event Action? StateChanged;
	public event Action? ProgressChanged;

	private string Version => m_newest?["version"]?.GetValue<string>() ?? "";

	private void Show(UpdateState? state)
	{
		State = state;
		StateChanged?.Invoke();
	}

	public async void Start()
	{
		RemoveDownloads();
		if (!m_app.Core.UpdateChecks || m_app.Core.BuildIdentity["kind"]?.GetValue<string>() != "windows")
			return;
		string? url = m_app.Core.AppcastUrl;
		if (url == null)
			return;
		m_newest = await NewestBuild(url);
		if (m_newest == null || !m_app.Core.UpdateNotice(Version))
			return;
		Show(new UpdateState.Notice(m_app.Core.UpdateTexts(Version)));
	}

	// The appcast's newest build that this Windows can run; null when the
	// appcast cannot be read or has none.
	private static async Task<JsonObject?> NewestBuild(string url)
	{
		try
		{
			using var client = Client();
			client.Timeout = TimeSpan.FromSeconds(30);
			string appcast = await client.GetStringAsync(url);
			Version os = Environment.OSVersion.Version;
			return Core.AppcastNewest(appcast, $"{os.Major}.{os.Minor}.{os.Build}");
		}
		catch (Exception e) when (e is HttpRequestException or TaskCanceledException)
		{
			// offline, or the server cannot answer: no notice this time
			return null;
		}
	}

	// The folder the setup program downloads to.
	private static string DownloadFolder => Path.Combine(Path.GetTempPath(), "Pinesy-update");

	// An earlier update's setup program; while it still runs, it stays.
	private static void RemoveDownloads()
	{
		try
		{
			if (Directory.Exists(DownloadFolder))
				Directory.Delete(DownloadFolder, true);
		}
		catch (Exception e) when (e is IOException or UnauthorizedAccessException)
		{
			// the setup program still runs; a later start removes it
		}
	}

	private static HttpClient Client()
	{
		var client = new HttpClient();
		client.DefaultRequestHeaders.UserAgent.ParseAdd("Pinesy");
		return client;
	}

	// A choice of the notice: PINESY_CORE_UPDATE_*, or -1 when it was
	// closed without one.
	public void Choose(int choice)
	{
		if (State is not UpdateState.Notice)
			return;
		Show(null);
		if (choice < 0)
			return;
		m_app.Core.UpdateChoice(choice, Version);
		if (choice == CoreApi.UpdateNow)
			Download();
	}

	// Cancel in the bar, while the download runs.
	public void Cancel() => m_download?.Cancel();

	// Closing the bar of a failed update.
	public void Dismiss()
	{
		if (State is UpdateState.Failed)
			Show(null);
	}

	private async void Download()
	{
		if (m_newest == null)
			return;
		string version = Version;
		string url = m_newest["url"]?.GetValue<string>() ?? "";
		long length = (long)(m_newest["length"]?.GetValue<double>() ?? 0);
		string signature = m_newest["signature"]?.GetValue<string>() ?? "";
		string folder = DownloadFolder;
		string setup = Path.Combine(folder, $"Pinesy-{version}-setup.exe");

		using var cancel = new CancellationTokenSource();
		m_download = cancel;
		Progress = 0;
		ProgressText = "";
		Show(new UpdateState.Downloading(version));
		var progress = new Progress<long>(done =>
		{
			Progress = length > 0 ? Math.Min(1, (double)done / length) : 0;
			ProgressText = length > 0 ? $"{Megabytes(done)} of {Megabytes(length)}" : Megabytes(done);
			ProgressChanged?.Invoke();
		});
		string? error;
		try
		{
			if (Directory.Exists(folder))
				Directory.Delete(folder, true);
			Directory.CreateDirectory(folder);
			await Fetch(url, setup, progress, cancel.Token);
			Show(new UpdateState.Checking(version));
			bool valid = await Task.Run(() => Core.UpdateSignatureValid(setup, signature, PublicKey));
			error = !valid ? "The download's signature is not valid, so it was not installed."
				: length > 0 && new FileInfo(setup).Length != length ? "The download is not the size the server gives."
				: null;
		}
		catch (OperationCanceledException) when (cancel.IsCancellationRequested)
		{
			m_download = null;
			Show(null);
			return;
		}
		catch (Exception e) when (e is HttpRequestException or IOException or UnauthorizedAccessException or TaskCanceledException)
		{
			error = e.Message;
		}
		m_download = null;
		if (error != null)
		{
			Show(new UpdateState.Failed(m_app.Core.UpdateTexts(version)["failed"]?.GetValue<string>() ?? "", error));
			return;
		}
		m_setup = setup;
		Show(new UpdateState.Waiting(version));
		if (!m_app.Runner.Running)
			Quit();
	}

	private static async Task Fetch(string url, string file, IProgress<long> progress, CancellationToken cancel)
	{
		using var client = Client();
		client.Timeout = Timeout.InfiniteTimeSpan;
		using HttpResponseMessage response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, cancel);
		response.EnsureSuccessStatusCode();
		await using Stream from = await response.Content.ReadAsStreamAsync(cancel);
		await using var to = new FileStream(file, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 16, true);
		byte[] buffer = new byte[1 << 16];
		long done = 0;
		int got;
		while ((got = await from.ReadAsync(buffer, cancel).ConfigureAwait(false)) > 0)
		{
			await to.WriteAsync(buffer.AsMemory(0, got), cancel).ConfigureAwait(false);
			done += got;
			progress.Report(done);
		}
	}

	private static string Megabytes(long bytes) => $"{bytes / 1048576.0:0.0} MB";

	// The app quits; Program runs the setup program when it has ended.
	// Every configuration window asks about unsaved changes as it closes.
	private void Quit()
	{
		Show(null);
		m_app.Quit();
	}

	// After the app has ended: starts the checked setup program, which
	// waits for this process to end before it replaces the app.
	public static void RunSetup()
	{
		if (s_current?.m_setup is not string setup || !File.Exists(setup))
			return;
		try
		{
			Process.Start(new ProcessStartInfo(setup, SetupArguments) { UseShellExecute = false })?.Dispose();
		}
		catch (System.ComponentModel.Win32Exception e)
		{
			Shell.MessageBox("The update failed.", e.Message);
		}
	}
}

// What the update bar shows.
internal abstract record UpdateState
{
	// The out-of-date notice, with the core's texts.
	public sealed record Notice(JsonObject Texts) : UpdateState;

	// The setup program downloads; Updates.Progress says how far.
	public sealed record Downloading(string Version) : UpdateState;

	// The core checks the download's signature.
	public sealed record Checking(string Version) : UpdateState;

	// The update is ready, and installs when no machine runs.
	public sealed record Waiting(string Version) : UpdateState;

	// The update failed: the core's text, and why.
	public sealed record Failed(string Title, string Error) : UpdateState;
}

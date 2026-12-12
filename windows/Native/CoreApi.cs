// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The core's C interface, ../../core/include/pinesy_core.h, which
// documents every call. Text the core returns is freed in the core, with
// pinesy_core_free(), by Take().

using System.Runtime.InteropServices;

namespace Pinesy.Native;

internal static unsafe partial class CoreApi
{
	private const string Library = "libpinesy.dll";

	public const int DefaultGdbPort = 23946;
	public const int DefaultPiGdbPort = 23947;
	public const int MinGdbPort = 1;
	public const int MaxGdbPort = 65535;
	public const int WindowFullScreen = -1;
	public const int WindowFit = 0;
	public const int WindowListedMagnifications = 4;
	public const int WindowCustom = -2;
	public const int RecentLimit = 10;
	public const int LaunchFiles = 0;
	public const int LaunchRecent = 1;
	public const int LaunchNewConfiguration = 2;
	public const int UpdateNeverRemind = 0;
	public const int UpdateIgnoreBuild = 1;
	public const int UpdateNow = 2;

	// Text the core returned, as a string, freed in the core; null for NULL.
	public static string? Take(byte* text)
	{
		if (text == null)
			return null;
		try
		{
			return Marshal.PtrToStringUTF8((nint)text);
		}
		finally
		{
			pinesy_core_free(text);
		}
	}

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial nint pinesy_core_create(string resourcesFolder, string defaultDataFolder);

	[LibraryImport(Library)]
	public static partial void pinesy_core_destroy(nint core);

	[LibraryImport(Library)]
	public static partial void pinesy_core_free(byte* text);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_set_settings(nint core, string settings);

	[LibraryImport(Library)]
	public static partial byte* pinesy_core_settings(nint core);

	[LibraryImport(Library)]
	public static partial byte* pinesy_core_data_folder(nint core);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_is_usable_rom_folder(string path);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_clear_nvram(nint core, string arguments);

	[LibraryImport(Library)]
	public static partial byte* pinesy_core_catalogue(nint core);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_search(nint core, string text);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_new_configuration(nint core, string machine);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_set_driver(nint core, string arguments, string driver);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_set_rom(nint core, string arguments, string driver, string? bios);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_set_slot(nint core, string arguments, string slot, string card);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_set_card_rom(nint core, string arguments, string slot, string bios);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_set_media(string arguments, string media, string? path);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_sd_card_problem(string path);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_summary(nint core, string arguments, string? machineHint);

	[LibraryImport(Library)]
	public static partial int pinesy_core_window_choice(int windowSize, int customChosen);

	[LibraryImport(Library)]
	public static partial int pinesy_core_window_size_for_choice(int choice, int windowSize);

	[LibraryImport(Library)]
	public static partial int pinesy_core_window_full_screen(int windowSize);

	[LibraryImport(Library)]
	public static partial int pinesy_core_window_size(int frameWidth, int frameHeight, int windowSize, double pixelRatio,
		int usableWidth, int usableHeight, out int width, out int height);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_read_document(string text);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_write_document(string machine, string arguments, int windowSize, int mouse,
		int piPaused);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_run(nint core, string arguments, int debug, int takesMouse, int mouse,
		int piPaused, PinesyHost* host);

	[LibraryImport(Library)]
	public static partial void pinesy_core_set_lua_channel(nint core, int on);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_copy_command_line(nint core, string executable, string arguments, int debug,
		int takesMouse, int mouse);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_recent_configurations(string paths);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_note_recent(string paths, string path);

	[LibraryImport(Library)]
	public static partial int pinesy_core_launch(int filesToOpen, int recentCount);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_restorable(string arguments);

	[LibraryImport(Library)]
	public static partial byte* pinesy_core_build_identity(nint core);

	[LibraryImport(Library)]
	public static partial byte* pinesy_core_appcast_url(nint core);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_appcast_newest(string appcast, string systemVersion);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_update_signature_valid(string file, string signature, string publicKey);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_compare_versions(string a, string b);

	[LibraryImport(Library)]
	public static partial int pinesy_core_update_checks(nint core);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial int pinesy_core_update_notice(nint core, string build, int newerKnown);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_update_choice(nint core, int choice, string build);

	[LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
	public static partial byte* pinesy_core_update_texts(nint core, string build, int newerKnown);

	[LibraryImport(Library)]
	public static partial int pinesy_core_video_none(int argc, byte** argv);

	[LibraryImport(Library)]
	public static partial int pinesy_core_opens_debugger_windows(int argc, byte** argv);

	[LibraryImport(Library)]
	public static partial int pinesy_core_headless_window(nint core, int argc, byte** argv);

	[LibraryImport(Library)]
	public static partial int pinesy_core_headless(nint core, int argc, byte** argv, PinesyHost* host);
}

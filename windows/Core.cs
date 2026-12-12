// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The core for the UI: libpinesy's calls with .NET types, and the
// settings, which the app stores in %APPDATA%\Pinesy\settings.json and
// gives to the core.

using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Pinesy.Native;

namespace Pinesy;

internal sealed unsafe class Core : IDisposable
{
	private readonly nint m_core;
	private JsonArray? m_catalogue;
	private JsonObject m_stored;

	// The folder of the running program: Pinesy.exe and the DLLs.
	public static string ProgramFolder => AppContext.BaseDirectory.TrimEnd('\\');

	// MAME's search folders and the bundled ROMs, beside the program.
	public static string ResourcesFolder => Path.Combine(ProgramFolder, "resources");

	// Where MAME keeps its files when the settings name no folder.
	public static string DefaultDataFolder =>
		Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Pinesy");

	// The app's own settings, and its list of recent configurations.
	public static string SettingsFile =>
		Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Pinesy", "settings.json");

	public event Action? SettingsChanged;

	public Core()
	{
		m_core = CoreApi.pinesy_core_create(ResourcesFolder, DefaultDataFolder);
		if (m_core == 0)
			throw new InvalidOperationException("The core could not start.");
		m_stored = LoadStored();
		Apply();
	}

	public void Dispose() => CoreApi.pinesy_core_destroy(m_core);

	public nint Handle => m_core;

	public static string Json(IEnumerable<string> list) => new JsonArray(list.Select(item => (JsonNode?)JsonValue.Create(item)).ToArray()).ToJsonString();

	public static List<string> List(string? json)
	{
		var result = new List<string>();
		if (string.IsNullOrEmpty(json))
			return result;
		if (JsonNode.Parse(json) is JsonArray array)
			foreach (var item in array)
				result.Add(item?.GetValue<string>() ?? "");
		return result;
	}

	private static JsonNode? Parse(string? json) => string.IsNullOrEmpty(json) ? null : JsonNode.Parse(json);

	//------------------------------------------------------------
	//  The catalogue and configurations
	//------------------------------------------------------------

	// Asks the engine the first time.
	public JsonArray Catalogue => m_catalogue ??= Parse(CoreApi.Take(CoreApi.pinesy_core_catalogue(m_core))) as JsonArray ?? [];

	public JsonArray Search(string text) => Parse(CoreApi.Take(CoreApi.pinesy_core_search(m_core, text))) as JsonArray ?? [];

	public List<string> NewConfiguration(string machine) => List(CoreApi.Take(CoreApi.pinesy_core_new_configuration(m_core, machine)));

	// An edit's result: the new command line, or the old one when the
	// core returned none (an unknown slot).
	private static List<string> Edited(byte* result, List<string> unchanged)
	{
		string? json = CoreApi.Take(result);
		return json == null ? unchanged : List(json);
	}

	public List<string> SetDriver(List<string> arguments, string driver) =>
		Edited(CoreApi.pinesy_core_set_driver(m_core, Json(arguments), driver), arguments);

	public List<string> SetRom(List<string> arguments, string driver, string? bios) =>
		Edited(CoreApi.pinesy_core_set_rom(m_core, Json(arguments), driver, bios), arguments);

	public List<string> SetSlot(List<string> arguments, string slot, string card) =>
		Edited(CoreApi.pinesy_core_set_slot(m_core, Json(arguments), slot, card), arguments);

	public List<string> SetCardRom(List<string> arguments, string slot, string bios) =>
		Edited(CoreApi.pinesy_core_set_card_rom(m_core, Json(arguments), slot, bios), arguments);

	public static List<string> SetMedia(List<string> arguments, string media, string? path) =>
		Edited(CoreApi.pinesy_core_set_media(Json(arguments), media, path), arguments);

	// Why MAME's SD card cannot use the image at path; "" when it can.
	public static string SdCardProblem(string path) => CoreApi.Take(CoreApi.pinesy_core_sd_card_problem(path)) ?? "";

	// Asks the engine.
	public JsonObject Summary(List<string> arguments, string? machineHint) =>
		Parse(CoreApi.Take(CoreApi.pinesy_core_summary(m_core, Json(arguments),
			string.IsNullOrEmpty(machineHint) ? null : machineHint))) as JsonObject ?? [];

	public string CopyCommandLine(List<string> arguments, bool debug, bool takesMouse, bool mouse) =>
		CoreApi.Take(CoreApi.pinesy_core_copy_command_line(m_core, Program.ExecutablePath, Json(arguments),
			debug ? 1 : 0, takesMouse ? 1 : 0, mouse ? 1 : 0)) ?? "";

	// A .pinesy file's text as the core reads it (pinesy_core_read_document()),
	// or null when it is not a configuration the core reads.
	public static string? ReadDocument(string text) => CoreApi.Take(CoreApi.pinesy_core_read_document(text));

	public static string? WriteDocument(string machine, List<string> arguments, int windowSize, bool mouse, bool piPaused) =>
		CoreApi.Take(CoreApi.pinesy_core_write_document(machine, Json(arguments), windowSize, mouse ? 1 : 0, piPaused ? 1 : 0));

	public bool ClearNvram(List<string> arguments) => CoreApi.pinesy_core_clear_nvram(m_core, Json(arguments)) == 0;

	public int Run(List<string> arguments, bool debug, bool takesMouse, bool mouse, bool piPaused, PinesyHost* host) =>
		CoreApi.pinesy_core_run(m_core, Json(arguments), debug ? 1 : 0, takesMouse ? 1 : 0, mouse ? 1 : 0,
			piPaused ? 1 : 0, host);

	//------------------------------------------------------------
	//  Settings
	//------------------------------------------------------------

	private static JsonObject LoadStored()
	{
		try
		{
			if (JsonNode.Parse(File.ReadAllText(SettingsFile)) is JsonObject stored)
				return stored;
		}
		catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException)
		{
			// no settings yet, or not readable: the defaults
		}
		return [];
	}

	private void Store()
	{
		Directory.CreateDirectory(Path.GetDirectoryName(SettingsFile)!);
		string temporary = SettingsFile + ".new";
		File.WriteAllText(temporary, m_stored.ToJsonString(new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
		File.Move(temporary, SettingsFile, true);
	}

	// Gives the settings to the core, then takes back the values it uses,
	// so a value the core does not accept shows as its default.
	private void Apply()
	{
		var settings = new JsonObject();
		foreach (string key in new[] { "romFolders", "dataFolder", "debugger", "gdbPort", "piGdbPort", "startPaused",
			"updateChecks", "ignoredBuild", "luaAddress" })
			if (m_stored[key] is JsonNode value)
				settings[key] = value.DeepClone();
		CoreApi.pinesy_core_set_settings(m_core, settings.ToJsonString());
		Used = Parse(CoreApi.Take(CoreApi.pinesy_core_settings(m_core))) as JsonObject ?? [];
		SettingsChanged?.Invoke();
	}

	// The settings the core uses, every value filled in.
	public JsonObject Used { get; private set; } = [];

	private void Set(string key, JsonNode? value)
	{
		m_stored[key] = value;
		Store();
		Apply();
	}

	public List<string> RomFolders => List(Used["romFolders"]?.ToJsonString());
	public string DataFolderSetting => m_stored["dataFolder"]?.GetValue<string>() ?? "";
	public string DataFolder => CoreApi.Take(CoreApi.pinesy_core_data_folder(m_core)) ?? DefaultDataFolder;
	public string Debugger { get => Used["debugger"]?.GetValue<string>() ?? "windows"; set => Set("debugger", value); }
	public int GdbPort { get => Used["gdbPort"]?.GetValue<int>() ?? CoreApi.DefaultGdbPort; set => Set("gdbPort", value); }
	public int PiGdbPort { get => Used["piGdbPort"]?.GetValue<int>() ?? CoreApi.DefaultPiGdbPort; set => Set("piGdbPort", value); }
	public bool StartPaused { get => Used["startPaused"]?.GetValue<bool>() ?? false; set => Set("startPaused", value); }

	// The Lua channel's address. Only an address the engine can listen at
	// is kept.
	public string LuaAddress
	{
		get => Used["luaAddress"]?.GetValue<string>() ?? "";
		set { if (Engine.LuaChannelValid(value) != 0) Set("luaAddress", value); }
	}

	// The Lua channel is open, for the running machine and the ones that
	// run after it (pinesy_core_set_lua_channel()).
	public bool LuaChannel
	{
		get => m_luaChannel;
		set
		{
			if (value == m_luaChannel)
				return;
			m_luaChannel = value;
			CoreApi.pinesy_core_set_lua_channel(m_core, value ? 1 : 0);
			LuaChannelChanged?.Invoke();
		}
	}
	private bool m_luaChannel;
	public event Action? LuaChannelChanged;

	// False when the core says the folder cannot be a ROM folder.
	public bool AddRomFolder(string path)
	{
		if (CoreApi.pinesy_core_is_usable_rom_folder(path) == 0)
			return false;
		var folders = RomFolders;
		if (!folders.Contains(path))
		{
			folders.Add(path);
			Set("romFolders", JsonNode.Parse(Json(folders)));
		}
		return true;
	}

	public void RemoveRomFolder(string path)
	{
		var folders = RomFolders;
		if (folders.Remove(path))
			Set("romFolders", JsonNode.Parse(Json(folders)));
	}

	// "" for the default.
	public void SetDataFolder(string path) => Set("dataFolder", path);

	//------------------------------------------------------------
	//  Recent configurations: the app keeps the list itself, in its
	//  settings file, with the core's rules
	//------------------------------------------------------------

	private List<string> RecentPaths => List(m_stored["recent"]?.ToJsonString());

	// The ones to show: path, name and folder of each, newest first.
	public JsonArray RecentConfigurations =>
		Parse(CoreApi.Take(CoreApi.pinesy_core_recent_configurations(Json(RecentPaths)))) as JsonArray ?? [];

	public void NoteRecent(string path)
	{
		m_stored["recent"] = Parse(CoreApi.Take(CoreApi.pinesy_core_note_recent(Json(RecentPaths), path)));
		Store();
		RecentChanged?.Invoke();
		Shell.AddToRecentDocuments(path);
	}

	public void ClearRecent()
	{
		m_stored["recent"] = new JsonArray();
		Store();
		RecentChanged?.Invoke();
	}

	public event Action? RecentChanged;

	//------------------------------------------------------------
	//  Updates
	//------------------------------------------------------------

	public JsonObject BuildIdentity => Parse(CoreApi.Take(CoreApi.pinesy_core_build_identity(m_core))) as JsonObject ?? [];

	// The track's appcast; null for a local build.
	public string? AppcastUrl => CoreApi.Take(CoreApi.pinesy_core_appcast_url(m_core));

	// The newest build in an appcast's text that a system of that version
	// can run: version, url, length and signature. Null when there is none.
	public static JsonObject? AppcastNewest(string appcast, string systemVersion) =>
		Parse(CoreApi.Take(CoreApi.pinesy_core_appcast_newest(appcast, systemVersion))) as JsonObject;

	// True when signature is a valid EdDSA signature of the file by the key.
	public static bool UpdateSignatureValid(string file, string signature, string publicKey) =>
		CoreApi.pinesy_core_update_signature_valid(file, signature, publicKey) != 0;

	public bool UpdateChecks => CoreApi.pinesy_core_update_checks(m_core) != 0;

	public bool UpdateNotice(string build) => CoreApi.pinesy_core_update_notice(m_core, build, 0) != 0;

	public JsonObject UpdateTexts(string build) =>
		Parse(CoreApi.Take(CoreApi.pinesy_core_update_texts(m_core, build, 0))) as JsonObject ?? [];

	public void UpdateChoice(int choice, string build)
	{
		if (Parse(CoreApi.Take(CoreApi.pinesy_core_update_choice(m_core, choice, build))) is not JsonObject changed)
			return;
		m_stored["updateChecks"] = changed["updateChecks"]?.DeepClone();
		m_stored["ignoredBuild"] = changed["ignoredBuild"]?.DeepClone();
		Store();
		Apply();
	}
}

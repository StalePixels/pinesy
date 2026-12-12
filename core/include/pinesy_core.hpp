// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy_core.hpp - the shared rules of the pinesy front ends
//
//  Every rule the front ends share: the machine catalogue,
//  the configuration model and .pinesy files, the starting
//  configuration, option checking, MAME's paths, the settings
//  schema, the machine window's size, recent configurations,
//  the copied command line and headless mode. The front ends hold only UI.
//
//  The C interface in pinesy_core.h wraps this one.
//
//  Calls that ask the engine (Core::describe and every call
//  that checks a command line, Core::catalogue the first time,
//  Core::run and Core::headless) run on the main thread, and
//  never while a machine runs.
//
//============================================================

#ifndef PINESY_CORE_HPP
#define PINESY_CORE_HPP

#include "pinesy_core.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

struct pinesy_host;

namespace pinesy::core {

//------------------------------------------------------------
//  The engine's data: the JSON documents of
//  pinesy_list_machines() and pinesy_describe(), with MAME's
//  field names, as pinesy.h documents them.
//------------------------------------------------------------

struct BiosSet
{
	std::string name;
	std::string description;
	bool is_default = false;
	bool operator==(const BiosSet &) const = default;
};

// MAME's default set: the one marked default, else the first.
const BiosSet *default_set(const std::vector<BiosSet> &sets);

struct SlotOption
{
	std::string name;
	std::string description;
	bool operator==(const SlotOption &) const = default;
};

struct Slot
{
	std::string tag;               // the option name, such as "exp" or "exp:intf1:exp"
	std::string parent;            // the slot of the card this slot belongs to; empty for the machine
	std::string kind;              // "memory", "drive", "sound" or "port"
	std::string type;
	std::string typedescription;
	bool fixed = false;
	std::string default_card;      // MAME's "default"
	std::string current;           // the fitted card; empty for none
	std::optional<std::string> currentdescription;
	std::vector<SlotOption> options;
	std::optional<std::vector<BiosSet>> biossets;  // the fitted card's ROMs
	std::optional<std::string> bios;
	bool is_port() const { return kind == "port"; }
	bool operator==(const Slot &) const = default;
};

struct MediaOwner
{
	std::string tag;
	std::string description;
	std::string slot;              // the slot of the card holding the device; empty for the machine
	std::string partof;            // the device it is part of, such as an SD card slot
	bool operator==(const MediaOwner &) const = default;
};

struct Media
{
	std::string name;              // the option name, such as "cass" or "pi"
	std::string instance;
	std::string brief;
	std::string type_name;         // MAME's "typename"
	MediaOwner owner;
	std::string extensions;        // comma-separated, without dots
	std::string interface;
	bool mandatory = false;
	std::string current;           // the file named on the command line; empty for none
	// The extensions as a list. A hard disk device (type_name
	// "harddisk") also lists img and raw, for raw disk images.
	std::vector<std::string> extension_list() const;
	bool operator==(const Media &) const = default;
};

struct MachineDescription
{
	std::optional<std::string> driver;
	std::optional<std::string> bios;
	std::optional<std::vector<BiosSet>> biossets;
	std::optional<std::vector<Slot>> slots;
	std::optional<std::vector<Media>> media;
	bool mouse = false;                    // the machine has mouse inputs
	std::string errors;
	std::optional<std::string> warnings;   // they do not stop a run

	// No errors, and MAME named the driver.
	bool is_valid() const { return errors.empty() && driver.has_value(); }
};

struct DriverInfo
{
	std::string name;
	std::string description;
	std::string manufacturer;
	std::string year;
	std::optional<std::string> cloneof;
	std::string sourcefile;
	bool unofficial = false;
	std::string status;
	std::vector<BiosSet> biossets;
	std::vector<std::string> devices;
	std::vector<Slot> slots;
};

// The list from pinesy_list_machines(). Text that does not decode
// gives an empty list.
std::vector<DriverInfo> decode_driver_list(std::string_view json);

// A description from pinesy_describe(). Text that does not decode
// gives a description with only an error.
MachineDescription decode_description(std::string_view json);

//------------------------------------------------------------
//  The catalogue: the machines the user can choose, built from
//  MAME's driver list by rules that use only MAME's data.
//------------------------------------------------------------

class Catalogue
{
public:
	struct Model
	{
		std::string driver;
		std::string label;
		std::string year;
	};

	struct Variant
	{
		std::string driver;
		std::string name;
		std::vector<BiosSet> biossets;
	};

	struct Machine
	{
		std::string id;                // the family parent when the machine has models, else its own driver
		std::string name;
		std::string manufacturer;
		std::string year;
		bool preliminary = false;
		std::vector<Model> models;      // released models, in year order
		std::vector<Model> other_models; // models MAME has that are not offered (the family parent)
		std::vector<Variant> variants;  // ROM choices that run another driver
		std::string search_text;

		// The driver a new configuration runs: the newest model.
		const std::string &default_driver() const;
		std::vector<std::string> drivers() const;
		const Model *model(std::string_view driver) const;
	};

	struct Section
	{
		std::string name;
		std::vector<Machine> machines;
		bool shows_maker = false;   // true for "Other makers"
	};

	static constexpr const char *other_makers = "Other makers";

	Catalogue() = default;
	explicit Catalogue(const std::vector<DriverInfo> &list);

	const std::vector<Section> &sections() const { return m_sections; }
	std::vector<Machine> machines() const;
	const Machine *machine_for_driver(std::string_view driver) const;
	const DriverInfo *driver(std::string_view name) const;

	// Machines whose name, maker, model or ROM name contains the text.
	// Empty text finds nothing.
	std::vector<Machine> search(std::string_view text) const;

	// The command line of a new configuration for a driver: MAME's
	// defaults, with the ports MAME fills only for convenience left
	// empty.
	std::vector<std::string> starting_arguments(const std::string &driver) const;

	// The ports of a driver's default configuration that MAME fills
	// with the same card on every model of its family.
	std::vector<std::string> convenience_ports(const std::string &driver) const;

	static int year_value(std::string_view year);
	static std::vector<std::string> makers(std::string_view manufacturer);

private:
	std::vector<Section> m_sections;
	std::map<std::string, DriverInfo, std::less<>> m_drivers;
	std::map<std::string, size_t, std::less<>> m_machine_by_driver;   // index into m_machines
	std::vector<Machine> m_machines;

	std::string family_root(const std::string &driver) const;
};

//------------------------------------------------------------
//  The configuration: a MAME command line, a driver and then
//  options, in order.
//------------------------------------------------------------

struct Arguments
{
	struct Option
	{
		std::string name;      // empty for a token that is not an option
		std::string value;
		bool has_value = true; // false for a flag
		bool operator==(const Option &) const = default;
	};

	std::string driver;
	std::vector<Option> options;

	Arguments() = default;
	explicit Arguments(std::string driver, std::vector<Option> options = {}) : driver(std::move(driver)), options(std::move(options)) {}

	// Reads a command line. A string that starts with "-" is always an
	// option name, never a value.
	static Arguments parse(const std::vector<std::string> &array);

	std::vector<std::string> array() const;

	// The value of the option with a name, when it has one.
	std::optional<std::string> get(std::string_view name) const;

	// Adds an option, or replaces the one with its name in its place.
	void set(const Option &option);

	// Sets an option's value, keeping its place; nullopt removes it.
	void set(const std::string &name, std::optional<std::string> value);
};

// A slot option value: a card and, optionally, its ROM ("intf1,bios=v2").
std::string card_choice(const std::string &card, const std::string &bios = {});

// Asks MAME about a command line (the core's fixed options come first).
using Describer = std::function<MachineDescription(const std::vector<std::string> &)>;

// Edits a configuration's command line. Every edit except set_media
// asks MAME whether the result is valid and drops options the machine
// no longer has.
namespace editor {

// A new configuration for a machine: its newest model, as it shipped.
std::vector<std::string> new_configuration(const Catalogue::Machine &machine, const Catalogue &catalogue);

// Runs another driver of the same machine (a model or a ROM variant),
// keeping every choice the new driver also has.
std::vector<std::string> set_driver(const std::vector<std::string> &arguments, const std::string &driver,
		const Catalogue &catalogue, const Describer &describe);

// Chooses a ROM: a BIOS set of the machine's driver, or of a variant driver.
std::vector<std::string> set_rom(const std::vector<std::string> &arguments, const std::string &driver,
		const std::optional<std::string> &bios, const Catalogue &catalogue, const Describer &describe);

// Fits a card in a slot; an empty card leaves the slot empty.
std::vector<std::string> set_slot(const std::vector<std::string> &arguments, const Slot &slot,
		const std::string &card, const Catalogue &catalogue, const Describer &describe);

// Chooses the ROM of the card fitted in a slot.
std::vector<std::string> set_card_rom(const std::vector<std::string> &arguments, const Slot &slot,
		const std::string &bios, const Catalogue &catalogue, const Describer &describe);

// Puts a file in a media device; nullopt empties it.
std::vector<std::string> set_media(const std::vector<std::string> &arguments, const std::string &media,
		const std::optional<std::string> &path);

// The command line with every option MAME rejects removed. When MAME
// rejects the driver itself, the command line stays as it is.
std::vector<std::string> normalise(const std::vector<std::string> &arguments, const Describer &describe);

} // namespace editor

// The sizes MAME's SD card takes (spi_sdcard.cpp, device_start): an SD
// card of up to 1 GiB, or an SDHC card of up to 32 GiB that is a
// multiple of 512 KiB. A raw image has 512-byte blocks.
namespace sd_card {

// Whether MAME's SD card takes an image of this many 512-byte blocks.
bool usable(std::uint64_t blocks);

// Why MAME's SD card cannot use an image of this many bytes; empty when
// it can.
std::string problem(std::uint64_t bytes);

// The problem with the image at a path; empty for an image that works,
// a CHD (its file size is not its disk size), or a file that is not
// there.
std::string problem(const std::string &path);

} // namespace sd_card

// What the configuration window shows, in words a Spectrum owner uses.
struct Summary
{
	struct Choice
	{
		std::string value;
		std::string label;
	};

	struct HardwareRow
	{
		Slot slot;
		std::string label;
		int depth = 0;
		std::vector<Choice> choices;
		std::optional<std::string> fixed_text;  // the fitted card, for a slot that cannot be changed
		std::optional<std::string> meant_for;   // for one of several ports of a kind
		std::vector<Choice> roms;               // the fitted card's ROMs, when there is more than one
		std::string current_rom;
	};

	struct MediaRow
	{
		Media media;
		std::string label;
	};

	struct ROMChoice
	{
		std::string driver;
		std::optional<std::string> bios;
		std::string label;
	};

	std::optional<Catalogue::Machine> machine;
	std::string driver;
	std::string year;           // of the driver that runs
	bool preliminary = false;
	std::vector<Catalogue::Model> models;
	std::vector<ROMChoice> roms;
	std::vector<ROMChoice> variant_roms;
	std::optional<ROMChoice> current_rom;
	std::vector<HardwareRow> hardware;
	std::vector<MediaRow> media;
	bool mouse = false;         // the machine has mouse inputs, so the mouse setting applies
	// the media name of the Pi's SD card (pi_sd_card()) when it holds a
	// file, so the Pi pause setting applies; empty when it does not
	std::string pi_sd_card;
	std::string errors;
	std::string warnings;
	std::vector<std::string> missing_media;   // labels of mandatory media with no file
	std::set<std::string> missing_files;      // media names of files that are not there
	// for SD card media with an image MAME's SD card cannot use: the
	// reason, by media name
	std::map<std::string, std::string> sd_card_problems;

	bool can_run() const { return errors.empty() && missing_media.empty() && sd_card_problems.empty(); }

	// machine_hint is the document's machine, used when the catalogue
	// does not have the driver.
	Summary(const std::vector<std::string> &arguments, const MachineDescription &description,
			const Catalogue &catalogue, const std::string &machine_hint = {});

	// "48K" for MAME's "48k", "2 MB" for "2m".
	static std::string memory_size(const std::string &name);
};

//------------------------------------------------------------
//  The machine window's size
//------------------------------------------------------------

namespace window {

// A configuration's window size, as a .pinesy file saves it:
// full_screen, fit, or a whole-number magnification of the frame, 1
// or more.
constexpr int full_screen = -1;
constexpr int fit = 0;

// The configuration window's choices: fit, full_screen, each
// magnification from 1 to listed_magnifications by name, and custom
// for any other magnification. custom is a choice, never a window
// size.
constexpr int listed_magnifications = 4;
constexpr int custom = -2;

// True for full_screen, fit and a magnification.
bool is_window_size(int window_size);

// The choice that shows a window size: the window size itself, or
// custom for a magnification above listed_magnifications, or fit
// for a value that is not a window size. With custom_chosen, every
// magnification shows as custom.
int choice(int window_size, bool custom_chosen = false);

// The window size a choice gives, from the current window size.
// full_screen, fit and a listed magnification give themselves.
// custom keeps window_size when it is a magnification, and gives 1
// when it is not; a number the user enters for custom goes in as
// window_size. Any other choice gives fit.
int size_for_choice(int choice, int window_size);

// True when the machine window opens in full screen.
bool opens_full_screen(int window_size);

struct ContentSize
{
	int width = 0;      // in logical units
	int height = 0;
	int multiple = 0;   // the frame's magnification; 0 when even 1x does not fit
};

// The size of the machine window's content, in logical units, for a
// frame of frame_width x frame_height device pixels. pixel_ratio is
// the screen's device pixels per logical unit, and usable_width x
// usable_height the room the window's content has on the screen, in
// logical units. The content is the frame times a whole number:
// with fit, the largest that fits the usable room; with a
// magnification, that one, or the largest that fits when it does
// not. When even 1x does not fit, the content is the largest size of
// the frame's shape that fits, and multiple is 0. A usable size of 0
// or less is a screen of unknown size: fit is then 1x, and a
// magnification is used as it is. A window_size of 0 or less is fit,
// so full_screen gives the size the window has when the user leaves
// full screen. The content is 0 x 0 when the frame size is 0 or less or
// pixel_ratio is not more than 0.
ContentSize content_size(int frame_width, int frame_height, int window_size, double pixel_ratio,
		int usable_width, int usable_height);

} // namespace window

//------------------------------------------------------------
//  .pinesy files
//------------------------------------------------------------

struct Document
{
	static constexpr int format_version = 1;

	std::string machine;                 // the machine's driver; empty until chosen
	std::vector<std::string> arguments;  // the MAME command line
	int window_size = window::fit;       // the machine window's size (window::content_size)
	bool mouse = true;                   // the mouse setting: turns the machine's mouse on or off
	bool pi_paused = false;              // the Pi pause setting: the Pi waits at its first instruction (run_switches)

	// Reads a .pinesy file's text. nullopt when it is not JSON with
	// format, machine and arguments, its format is newer than this
	// core reads, or its arguments are empty. A file without
	// windowSize, or with a value window::is_window_size() refuses,
	// reads as window::fit. A file without mouse, or with a value that
	// is not true or false, reads as true, the default. A file without
	// piPaused, or with a value that is not true or false, reads as
	// false, the default.
	static std::optional<Document> read(std::string_view text);

	// The file's text.
	std::string write() const;
};

//------------------------------------------------------------
//  Settings, paths and runs
//------------------------------------------------------------

// What the front end tells the core about its platform.
struct Platform
{
	// The folder with the bundled ROM sets ("roms") and MAME's search
	// folders. macOS: the bundle's Resources folder.
	std::string resources_folder;
	// The data folder when the settings name none. macOS:
	// ~/Library/Application Support/Pinesy. Linux: $XDG_DATA_HOME/pinesy.
	std::string default_data_folder;
};

// The settings schema: what is the same for every machine. Settings
// are added to the command line at run time and are not stored in
// configurations. The front end stores them.
struct Settings
{
	enum class Debugger { windows, gdb_stub };

	static constexpr int default_gdb_port = 23946;
	static constexpr int default_pi_gdb_port = 23947;
	static constexpr int min_gdb_port = 1;
	static constexpr int max_gdb_port = 65535;

	std::vector<std::string> rom_folders;
	std::string data_folder;   // empty: the platform's default
	Debugger debugger = Debugger::windows;
	int gdb_port = default_gdb_port;
	bool start_paused = false;                // the Next waits at its first instruction (run_switches)
	int pi_gdb_port = default_pi_gdb_port;    // the Pi's GDB stub (QEMU), same range as gdb_port
	bool update_checks = true;                // false: Never remind again (updates::notice)
	std::string ignored_build;                // Never remind for this version: the build it ignores
	std::string lua_address = PINESY_CORE_DEFAULT_LUA_ADDRESS;   // the app's Lua channel (pinesy_set_lua_channel)
};

// Pinesy's own switches, before "--" on its command line.
struct Switches
{
	// --paused: under the debugger, the Next waits at its first
	// instruction; without it, Pinesy continues the Next there
	// (pinesy_set_start_paused in the engine)
	bool paused = false;
	// --paused-pi: the Pi waits at its first instruction until a GDB
	// client or pinesy_continue() continues it; MAME's -pi_gdb_wait
	bool paused_pi = false;
	// --lua <address>: the Lua channel's address; empty for no channel
	// (pinesy_set_lua_channel in the engine)
	std::string lua;

	// The MAME options the switches add: -pi_gdb_wait for paused_pi.
	std::vector<std::string> mame_arguments() const;

	// The switches as words of a headless command line, for before
	// "--": --paused, --paused-pi, then --lua and its address.
	std::vector<std::string> words() const;

	bool operator==(const Switches &) const = default;
};

// The media name of the Pi's SD card in a command line: "pi", MAME's
// name for the image of the nextpi card, when the command line names a
// file for it. Empty when it does not.
std::string pi_sd_card(const std::vector<std::string> &arguments);

namespace paths {

// The user's ROM folder in a data folder, searched after the bundled ROMs.
std::string user_roms(const std::string &data_folder);

// False for a folder MAME cannot take in its ROM path (";" in the path).
bool is_usable_rom_folder(std::string_view path);

// The resources folder of a Linux front end. An installed copy has it
// at <installed>, a path relative to the folder of the running program
// (/proc/self/exe); when that folder exists, it is the answer.
// Otherwise, as in a run from the build folder, it is build_folder.
std::string resources_folder(const std::string &installed, const std::string &build_folder);

} // namespace paths

// "-debug" and the debugger options from the settings; empty without
// debug. A command line with a Pi SD card (pi_sd_card) also gets
// "-pi_gdb_port" and the settings' Pi GDB port.
std::vector<std::string> debug_arguments(const Settings &settings, const std::vector<std::string> &arguments, bool debug);

// The switches of a run. Only a run with the debugger has any: paused
// from the settings' start_paused, and paused_pi from pi_paused (the
// configuration's Pi pause setting) when the command line has a Pi SD
// card.
Switches run_switches(const Settings &settings, const std::vector<std::string> &arguments, bool debug, bool pi_paused);

// The mouse option of a run. For a machine that takes a mouse (the
// summary's mouse), "-mouse" with the mouse setting on, and
// "-mouse_device none" with it off, so the machine gets no mouse. For
// any other machine, nothing.
std::vector<std::string> mouse_arguments(bool takes_mouse, bool mouse);

// A string quoted for zsh; plain strings stay as they are.
std::string shell_quoted(std::string_view text);

// A word of a Windows command line, as CommandLineToArgvW and the C
// runtime read it back; plain words stay as they are.
std::string windows_quoted(std::string_view text);

// A command for PowerShell: "& '<executable>' --%", then the words quoted
// for the Windows command line. After the stop-parsing token "--%",
// PowerShell passes the rest of the line on as it is, except that it
// still replaces %NAME% with the environment variable NAME.
std::string powershell_command(const std::string &executable, const std::vector<std::string> &words);

namespace headless {

// True when the last -video option is "none", as in MAME.
bool video_none(const std::vector<std::string> &arguments);

// True when the command line asks for the debugger and does not pick
// one without windows (none or gdbstub). The last -debugger wins.
bool opens_debugger_windows(const std::vector<std::string> &arguments);

// The executable's arguments, split.
struct CommandLine
{
	Switches switches;
	std::vector<std::string> mame;   // MAME's command line, as given
	std::string error;               // why the arguments cannot run; empty when they can
};

// With "--" among the arguments, the words before the first "--" are
// Pinesy's switches (--paused, --paused-pi, --lua <address>) and the
// words after it are MAME's. Without "--", every word is MAME's. A
// word before "--" that is not a switch is an error, and so is --lua
// without an address that the engine takes
// (pinesy_lua_channel_valid).
CommandLine split(const std::vector<std::string> &arguments);

} // namespace headless

//------------------------------------------------------------
//  Recent configurations
//
//  Each front end keeps its list of recent .pinesy files in
//  the platform's own store, newest first; these rules decide
//  what of it is shown, and what a launch opens.
//------------------------------------------------------------

namespace recent {

// The most recent configurations shown, and kept by a front end that
// keeps the list itself.
constexpr int limit = 10;

struct Entry
{
	std::string path;
	std::string name;     // the file's name without its extension
	std::string folder;   // the folder the file is in
	bool operator==(const Entry &) const = default;
};

// The recent configurations to show, from the platform's list, newest
// first: each path that names an existing file, once (the first time
// it is listed), and at most limit of them. An empty path is left out.
std::vector<Entry> entries(const std::vector<std::string> &paths);

// The list to keep after a configuration is opened or saved: path
// first, then the other paths in their order without it, at most
// limit. An empty path leaves the list as it is.
std::vector<std::string> noted(const std::vector<std::string> &paths, const std::string &path);

// What a launch opens. A launch with files to open opens them. One
// with none shows the recent configurations when there is at least
// one (entries() is not empty), and otherwise a new configuration,
// which asks for the machine.
enum class Launch { files, recent, new_configuration };
Launch launch(bool files_to_open, std::size_t recent_count);

// True when a configuration window is restored at the next launch: the
// configuration has a machine. A window with no machine is not, and
// the launch shows the recent configurations in its place.
bool restorable(const std::vector<std::string> &arguments);

} // namespace recent

//------------------------------------------------------------
//  Updates
//
//  A CI build carries its identity: the track it came from,
//  its version and how it was delivered, in the file
//  build-identity.json in its resources folder. A local build
//  has none, and never looks for updates. Each front end finds the
//  newest build in its own way (Sparkle, the appcast, the Flatpak
//  repository and portal, the apt repository); these rules decide
//  what it shows.
//------------------------------------------------------------

namespace updates {

// The download server; each track is a folder on it.
inline constexpr const char *server = "https://pinesy.zx.immo";

struct Identity
{
	std::string track;     // "ci", "nightly" or "release"
	std::string version;   // compared with compare_versions()
	std::string kind;      // "macos" (Sparkle), "windows", "flatpak" or "deb"
	bool ci_build() const { return !track.empty() && !version.empty() && !kind.empty(); }
	bool operator==(const Identity &) const = default;
};

// The file in the resources folder that holds a CI build's identity: a
// JSON object with track, version and kind.
inline constexpr const char *identity_file = "build-identity.json";

// The identity in a resources folder's identity_file; empty when the
// file is missing or is not such an object, as for a local build.
Identity read_identity(const std::string &resources_folder);

// Compares two versions the way Sparkle's SUStandardVersionComparator
// does: <0 when a is older than b, 0 when they are the same, >0 when a
// is newer.
int compare_versions(std::string_view a, std::string_view b);

// True when the app looks for updates at startup: a CI build, with
// update checks on in the settings.
bool checks(const Identity &identity, const Settings &settings);

// True when the app shows the out-of-date notice for a build found on
// the server: it looks for updates (checks()), the build is not the
// one the settings ignore, and the build is newer. newer_known: the
// update tool already decided that the build is newer (a Flatpak
// build, where build is the remote commit); otherwise build is a
// version, newer when compare_versions() says so.
bool notice(const Identity &identity, const Settings &settings, const std::string &build, bool newer_known);

// The choices of the out-of-date notice.
enum class Choice { never_remind, ignore_build, update };

// The settings after a choice: never_remind turns update checks off,
// ignore_build ignores build, update changes nothing.
Settings after_choice(Settings settings, Choice choice, const std::string &build);

// What the out-of-date notice and its follow-ups say, the same in
// every app.
struct Texts
{
	std::string title;            // the notice's title
	std::string message;          // the notice's text
	std::string never_remind;     // the button of Choice::never_remind
	std::string ignore_build;     // the button of Choice::ignore_build
	std::string update;           // the button of Choice::update
	std::string package_manager;  // a "deb" build's answer to Update
	std::string new_permissions;  // the Flatpak portal refused: the build needs more permissions
	std::string failed;           // the update failed; the tool's error follows it
};

// The texts for a build found on the server: build is its version, or
// with newer_known the update tool's name for it, which the text does
// not show.
Texts texts(const Identity &identity, const std::string &build, bool newer_known);

// The folder of a track on the server, with a trailing "/".
std::string track_url(const Identity &identity);

// The appcast of the track: <track>/windows/appcast.xml for a "windows"
// build, which the Windows app reads, else <track>/macos/appcast.xml,
// which Sparkle reads. Both are in Sparkle's appcast format.
std::string appcast_url(const Identity &identity);

// An update in an appcast: an <item> with its <enclosure>.
struct AppcastItem
{
	std::string version;         // sparkle:version
	std::string url;             // the enclosure's url
	std::uint64_t length = 0;    // the enclosure's length, in bytes
	std::string signature;       // the enclosure's sparkle:edSignature, base64
	bool operator==(const AppcastItem &) const = default;
};

// The newest update in an appcast's text, by compare_versions(): an item
// with a version, an enclosure url and an EdDSA signature. An item with a
// sparkle:minimumSystemVersion newer than system_version is skipped; an
// empty system_version skips none. An empty version when there is none.
AppcastItem appcast_newest(std::string_view appcast, std::string_view system_version);

// True when signature (base64) is a valid Ed25519 signature of the whole
// content of file (a UTF-8 path) by public_key (base64), as CI signs
// every update and Sparkle checks it (sparkle:edSignature). False when
// the file cannot be read, or the signature or the key is not base64 of
// the right size.
bool signature_valid(std::string_view file, std::string_view signature, std::string_view public_key);

// The Debian architecture this build runs on ("amd64", "arm64").
std::string debian_architecture();

// The apt index of the track for an architecture:
// <track>/dists/sid/main/binary-<architecture>/Packages.
std::string apt_packages_url(const Identity &identity, const std::string &architecture);

// The newest Version of a package in an apt Packages index, by
// compare_versions(). Empty when the index does not list the package.
std::string apt_newest_version(std::string_view packages, std::string_view package);

// The file in which a Flatpak app finds its own installation: a key
// file with the app's name in [Application], and its arch, branch and
// app-commit in [Instance].
inline constexpr const char *flatpak_info_file = "/.flatpak-info";

// The ref file of the running Flatpak app in the track's repository:
// <track>/repo/refs/heads/app/<name>/<arch>/<branch>, from flatpak_info,
// the text of flatpak_info_file. Its text is the commit that the
// repository holds for the app. Empty for a local build, or when
// flatpak_info lacks the name, the arch or the branch.
std::string flatpak_ref_url(const Identity &identity, std::string_view flatpak_info);

// The commit in the text of a ref file, when it is not the commit that
// runs (app-commit in flatpak_info). The repository holds only the
// newest build of each app, so another commit is a newer build. The
// Flatpak portal's UpdateAvailable signal names the same commit
// (remote-commit). Empty when the text is not a commit, or it is the
// commit that runs.
std::string flatpak_newer_commit(std::string_view flatpak_info, std::string_view ref);

} // namespace updates

// The core: a platform, the settings, and the catalogue, built from
// the engine on first use.
class Core
{
public:
	explicit Core(Platform platform);

	const Platform &platform() const { return m_platform; }
	// The build's identity, read from the resources folder when the
	// core is made (updates::read_identity()).
	const updates::Identity &identity() const { return m_identity; }
	const Settings &settings() const { return m_settings; }
	void set_settings(Settings settings) { m_settings = std::move(settings); }

	// The data folder in use: the settings' folder, else the default.
	std::string data_folder() const;

	// The ROM folders, in search order: the bundled ROMs, the user's
	// ROM folder, then the folders from the settings. A folder with
	// ";" in its path is left out.
	std::vector<std::string> rom_folders() const;

	// The options every run starts with: -noreadconfig, -rompath, the
	// search paths in the resources folder, the folders MAME writes
	// in the data folder, and -skip_gameinfo.
	std::vector<std::string> fixed_options() const;

	// Creates the user's ROM folder and the folders MAME writes.
	void create_folders() const;

	// The folder MAME keeps NVRAM in for a configuration: the last
	// -nvram_directory in its command line, else the data folder's
	// "nvram" (fixed_options()).
	std::string nvram_folder(const std::vector<std::string> &arguments) const;

	// Deletes the NVRAM MAME saved for the configuration's driver: the
	// entries in nvram_folder() named as the driver, or as the driver,
	// "_" and a number (MAME's name for the NVRAM of a ROM that is not
	// the driver's default), files and folders alike. Nothing else is
	// deleted. True when every such entry is gone; false when one could
	// not be deleted or the command line has no driver.
	bool clear_nvram(const std::vector<std::string> &arguments) const;

	// Asks MAME about a command line, with the fixed options first.
	MachineDescription describe(const std::vector<std::string> &arguments) const;
	Describer describer() const;

	const Catalogue &catalogue();

	// The full command line of a run: fixed options, the
	// configuration, the mouse option (mouse_arguments), the debugger
	// options and the MAME options of the run's switches (run_switches).
	// pi_paused is the configuration's Pi pause setting.
	std::vector<std::string> run_command_line(const std::vector<std::string> &arguments, bool debug, bool takes_mouse,
			bool mouse, bool pi_paused) const;

	// Creates the folders and runs a configuration, with the run's
	// switches. Returns MAME's exit code.
	int run(const std::vector<std::string> &arguments, bool debug, bool takes_mouse, bool mouse, bool pi_paused,
			const pinesy_host *host) const;

	// The app's Lua channel: opens it at the settings' lua_address, or
	// closes it, for the machine that runs and every machine run after it
	// (pinesy_set_lua_channel in the engine). The address stays as it was
	// when the channel opened, until it is closed.
	void set_lua_channel(bool on);
	// The address the app's Lua channel is open at; empty when it is
	// closed.
	const std::string &lua_channel() const { return m_lua_channel; }

	// The headless command for a configuration, quoted for the platform's
	// shell, zsh on macOS and Linux and PowerShell on Windows
	// (powershell_command()): the executable, "--lua <address>" while the
	// app's Lua channel is open (lua_channel()), "--", then the command
	// line as a run has it, without the fixed options. It has none of
	// Pinesy's other switches.
	std::string copy_command_line(const std::string &executable, const std::vector<std::string> &arguments, bool debug,
			bool takes_mouse, bool mouse) const;

	// Headless mode: the executable's arguments, without its own name,
	// split by headless::split(). Creates the folders and runs MAME with
	// the fixed options first, then MAME's command line and the MAME
	// options of the switches. Returns MAME's exit code, or
	// EMU_ERR_INVALID_CONFIG (6) after printing the error when the
	// arguments do not split.
	int headless(const std::vector<std::string> &arguments, const pinesy_host *host) const;

	// True when headless mode with these arguments shows a machine window:
	// they split, MAME's command line starts a machine
	// (pinesy_starts_machine(), with the fixed options first) and its last
	// -video is not "none". A MAME command such as -listxml starts no
	// machine. Asks the engine.
	bool headless_window(const std::vector<std::string> &arguments) const;

private:
	Platform m_platform;
	updates::Identity m_identity;
	Settings m_settings;
	std::string m_lua_channel;
	std::optional<Catalogue> m_catalogue;
};

} // namespace pinesy::core

#endif // PINESY_CORE_HPP

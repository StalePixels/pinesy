// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  - the core's rules, checked against the
//  real engine
//
//  core_tests rules     the catalogue, configurations, .pinesy
//                       files, the window size, recent
//                       configurations, checking and the fixed
//                       options
//  core_tests headless  one headless run with -video none
//  core_tests stderr    the engine's stderr capture
//
//  The expected values are the rules in public/app/README.md.
//  Values that come from MAME's own data (driver names, years,
//  slot tags) are those of the engine's driver list.
//
//  The resources folder is PINESY_TEST_RESOURCES, so its roms
//  folder holds the ROM sets; the data folder, where MAME
//  writes, is PINESY_TEST_DATA in the build folder.
//
//============================================================

#include "pinesy_core.h"
#include "pinesy_core.hpp"
#include "json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

using namespace pinesy::core;
using Strings = std::vector<std::string>;

namespace {

int s_checks = 0;
int s_failed = 0;

// A copied command line of /opt/Pinesy, given as zsh has it, as this
// platform has it: the same on macOS and Linux, for PowerShell on
// Windows. The words in it need no quotes.
std::string shell(const std::string &zsh)
{
#if defined(_WIN32)
	return "& '/opt/Pinesy' --%" + zsh.substr(std::string("/opt/Pinesy").size());
#else
	return zsh;
#endif
}

void check(bool ok, const std::string &what)
{
	s_checks++;
	if (!ok) s_failed++;
	std::printf("%s - %s\n", ok ? "ok" : "FAIL", what.c_str());
}

std::string take(char *text)
{
	std::string s = text ? text : "<NULL>";
	pinesy_core_free(text);
	return s;
}

// A file of the given size that takes no disk space.
void make_sparse_file(const std::string &path, std::uint64_t size)
{
#ifdef _WIN32
	// NTFS stores the whole length of a file that is not marked sparse,
	// and resize_file() writes the zeros out
	bool ok = false;
	HANDLE file = CreateFileW(std::filesystem::path(path).c_str(), GENERIC_WRITE, 0, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file != INVALID_HANDLE_VALUE)
	{
		DWORD returned = 0;
		LARGE_INTEGER end;
		end.QuadPart = LONGLONG(size);
		ok = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr)
				&& SetFilePointerEx(file, end, nullptr, FILE_BEGIN) && SetEndOfFile(file);
		CloseHandle(file);
	}
	check(ok, "the test can make a sparse file: " + path);
#else
	std::FILE *f = std::fopen(path.c_str(), "wb");
	if (f) std::fclose(f);
	std::filesystem::resize_file(path, size);
#endif
}

json::Value parse(char *text)
{
	std::string s = take(text);
	try
	{
		return json::parse(s);
	}
	catch (const json::Error &)
	{
		return json::Value();
	}
}

Strings strings(const json::Value &v)
{
	Strings out;
	if (!v.is_array()) return out;
	for (const auto &item : v.array()) out.push_back(item.string());
	return out;
}

std::string args_json(const Strings &list)
{
	json::Array a;
	for (const auto &s : list) a.push_back(s);
	return json::write(json::Value(std::move(a)));
}

std::string show(const Strings &list)
{
	return args_json(list);
}

const json::Value *member(const json::Value &object, const char *key)
{
	return object.is_object() ? object.find(key) : nullptr;
}

std::string text_of(const json::Value &object, const char *key)
{
	const json::Value *v = member(object, key);
	return v && !v->is_null() ? v->string() : std::string("<null>");
}

const json::Value *find_by(const json::Value &list, const char *key, const std::string &value)
{
	if (!list.is_array()) return nullptr;
	for (const auto &item : list.array())
		if (text_of(item, key) == value) return &item;
	return nullptr;
}

Strings drivers_of(const json::Value &models)
{
	Strings out;
	if (models.is_array())
		for (const auto &m : models.array()) out.push_back(text_of(m, "driver"));
	return out;
}

bool contains(const Strings &list, const std::string &item)
{
	return std::find(list.begin(), list.end(), item) != list.end();
}

pinesy_core *make_core()
{
	pinesy_core *core = pinesy_core_create(PINESY_TEST_RESOURCES, PINESY_TEST_DATA);
	pinesy_core_create_folders(core);
	return core;
}

//------------------------------------------------------------
//  The catalogue
//------------------------------------------------------------

void test_switches(pinesy_core *core);

void test_catalogue(pinesy_core *core)
{
	json::Value sections = parse(pinesy_core_catalogue(core));
	check(sections.is_array() && !sections.array().empty(), "the catalogue has sections");
	if (!sections.is_array() || sections.array().empty()) return;

	auto section_of = [&](const std::string &id) -> const json::Value * {
		for (const auto &s : sections.array())
			if (find_by(*member(s, "machines"), "id", id)) return &s;
		return nullptr;
	};
	auto machine = [&](const std::string &id) -> const json::Value * {
		const json::Value *s = section_of(id);
		return s ? find_by(*member(*s, "machines"), "id", id) : nullptr;
	};

	// a driver and its clones sharing one name before a
	// colon ("ZX Spectrum Next: KS1") are one machine with a model
	// choice; the parent (tbblue) is not offered as a model.
	const json::Value *next = machine("tbblue");
	check(next && text_of(*next, "name") == "ZX Spectrum Next", "the Next is one machine named \"ZX Spectrum Next\"");
	if (next)
	{
		// models are the clones in year order;
		// their labels are the text after the colon.
		Strings models = drivers_of(*member(*next, "models"));
		check(models == Strings{ "specnext_ks1", "specnext_ks2", "specnext_ks3" },
				"the Next's models are KS1, KS2, KS3 in year order: " + show(models));
		const json::Value *ks1 = find_by(*member(*next, "models"), "driver", "specnext_ks1");
		check(ks1 && text_of(*ks1, "label") == "KS1", "the KS1 model's label is \"KS1\"");
		check(drivers_of(*member(*next, "otherModels")) == Strings{ "tbblue" },
				"tbblue is not offered as a model, only kept as the reference");
		// a new configuration uses the newest model;
		// defaultDriver is the last model.
		check(text_of(*next, "defaultDriver") == "specnext_ks3", "the Next's default driver is the newest model, specnext_ks3");
	}
	json::Value ks2 = parse(pinesy_core_machine_for_driver(core, "specnext_ks2"));
	check(text_of(ks2, "id") == "tbblue", "the KS2 driver belongs to the Next machine");

	// machines are grouped by their first maker.
	// "SpecNext Ltd., Victor Trucco, Fabio
	// Belavenuto" names the makers "SpecNext Ltd.", "Victor Trucco"
	// and "Fabio Belavenuto"; the first is the section.
	const json::Value *next_section = section_of("tbblue");
	check(next_section && text_of(*next_section, "name") == "SpecNext Ltd.", "the Next is in the \"SpecNext Ltd.\" section");

	const json::Value *spectrum = section_of("spectrum");
	const json::Value *spec128 = section_of("spec128");
	check(spectrum && text_of(*spectrum, "name") == "Sinclair Research Ltd" && spectrum == spec128,
			"the ZX Spectrum and the ZX Spectrum 128 are in the \"Sinclair Research Ltd\" section");
	check(spectrum && member(*spectrum, "showsMaker")->boolean() == false, "a maker's section does not show the maker");

	// a clone joins its parent's group only when they share
	// a maker. The +2 (Amstrad plc) is a clone of the 128 (Sinclair
	// Research Ltd), so it is in Amstrad's section with the +2a and +3.
	const json::Value *plus2 = section_of("specpls2");
	check(plus2 && text_of(*plus2, "name") == "Amstrad plc" && plus2 == section_of("specpl2a") && plus2 == section_of("specpls3"),
			"the +2, +2a and +3 are in the \"Amstrad plc\" section");

	// makers with one product are under "Other makers".
	// so is a maker MAME does not know ("<unknown>").
	// "Other makers" comes after the makers' sections.
	const json::Value &last = sections.array().back();
	check(text_of(last, "name") == Catalogue::other_makers && member(last, "showsMaker")->boolean(),
			"\"Other makers\" is the last section and shows the maker");
	check(section_of("bk08") == &last, "BK-08, the only product of its maker (Orel), is under \"Other makers\"");
	check(section_of("zvezda") == &last, "Zvezda, whose maker is \"<unknown>\", is under \"Other makers\"");

	// an unofficial driver (the +3e ROMs) is a ROM choice
	// of its machine: its parent, or the official driver in the same
	// source file with the same devices. The +3e drivers have no parent;
	// in MAME's data that driver is specpls3, the +3.
	json::Value plus3e = parse(pinesy_core_machine_for_driver(core, "specpl3e"));
	check(text_of(plus3e, "id") == "specpls3", "the +3e driver is a ROM choice of the ZX Spectrum +3");
	if (plus3e.is_object())
	{
		Strings variants = drivers_of(*member(plus3e, "variants"));
		check(contains(variants, "specpl3e") && contains(variants, "sp3e8bit") && contains(variants, "sp3eata") && contains(variants, "sp3ezcf"),
				"the +3's ROM choices hold every +3e driver: " + show(variants));
	}
	check(!machine("specpl3e"), "a ROM variant is not a machine of its own");

	// search finds machines by name, maker, model or ROM
	// variant name. Empty text finds nothing.
	auto found = [&](const char *text) {
		Strings ids;
		json::Value list = parse(pinesy_core_search(core, text));
		if (list.is_array())
			for (const auto &m : list.array()) ids.push_back(text_of(m, "id"));
		return ids;
	};
	check(contains(found("spectrum next"), "tbblue"), "search finds the Next by name, ignoring case");
	check(contains(found("SpecNext"), "tbblue"), "search finds the Next by maker");
	check(contains(found("KS2"), "tbblue"), "search finds the Next by model");
	check(contains(found("+3e 8bit ZXCF"), "specpls3"), "search finds the +3 by a ROM variant name");
	check(found("  ").empty(), "search for blank text finds nothing");
	check(!contains(found("unknown"), "zvezda"), "the maker \"<unknown>\" is not searched");
}

//------------------------------------------------------------
//  The starting configuration
//------------------------------------------------------------

const json::Value *slot_row(const json::Value &summary, const std::string &tag)
{
	const json::Value *hardware = member(summary, "hardware");
	if (!hardware || !hardware->is_array()) return nullptr;
	for (const auto &row : hardware->array())
		if (text_of(*member(row, "slot"), "tag") == tag) return &row;
	return nullptr;
}

std::string fitted(pinesy_core *core, const Strings &arguments, const std::string &tag)
{
	json::Value summary = parse(pinesy_core_summary(core, args_json(arguments).c_str(), nullptr));
	const json::Value *row = slot_row(summary, tag);
	return row ? text_of(*member(*row, "slot"), "current") : "<no slot>";
}

void test_starting(pinesy_core *core)
{
	// a port where MAME fits the same card on every model
	// of the family is left empty: the Pi and MIDI ports of the Next.
	// each becomes "-<port>", "".
	// a new configuration starts the newest model.
	Strings next = strings(parse(pinesy_core_new_configuration(core, "tbblue")));
	check(!next.empty() && next[0] == "specnext_ks3", "a new Next configuration runs the newest model, specnext_ks3: " + show(next));
	Arguments args = Arguments::parse(next);
	check(args.get("rs232_rpi") == std::string(), "a new Next configuration leaves the Pi port empty: " + show(next));
	check(args.get("mdin") == std::string() && args.get("mdthru") == std::string() && args.get("mdout") == std::string(),
			"a new Next configuration leaves the MIDI ports empty");
	// memory keeps MAME's setting; the ESP card, fitted on
	// some models and not others, stays as MAME has it.
	check(!args.get("ram") && !args.get("rs232_esp"), "a new Next configuration names no memory and no ESP option");

	check(fitted(core, next, "rs232_esp") == "esp8266_at", "the ESP is fitted on a new KS3 configuration");
	check(fitted(core, next, "rs232_rpi") == "", "the Pi port is empty on a new KS3 configuration");

	Strings ks2 = strings(parse(pinesy_core_starting_arguments(core, "specnext_ks2")));
	check(!Arguments::parse(ks2).get("rs232_esp") && fitted(core, ks2, "rs232_esp") == "esp8266_at",
			"the ESP is fitted on a new KS2 configuration: " + show(ks2));
	Strings ks1 = strings(parse(pinesy_core_starting_arguments(core, "specnext_ks1")));
	check(!Arguments::parse(ks1).get("rs232_esp") && fitted(core, ks1, "rs232_esp") == "",
			"the ESP is not fitted on a new KS1 configuration: " + show(ks1));

	// the Kempston joystick interface on the ZX Spectrum
	// and its clones is left empty.
	Strings spectrum = strings(parse(pinesy_core_starting_arguments(core, "spectrum")));
	check(Arguments::parse(spectrum).get("exp") == std::string(), "a new ZX Spectrum configuration leaves the Kempston port empty: " + show(spectrum));

	// a driver the catalogue does not have starts
	// as just the driver.
	Strings unknown = strings(parse(pinesy_core_starting_arguments(core, "nosuchdriver")));
	check(unknown == Strings{ "nosuchdriver" }, "an unknown driver starts with no options");
}

//------------------------------------------------------------
//  Arguments and .pinesy files
//------------------------------------------------------------

void test_documents()
{
	// a string that starts with "-" is always an option
	// name, never a value, so a flag stays a flag; strings that are not
	// options stay where they are.
	Strings line{ "tbblue", "-skip_gameinfo", "-pi", "/path/nextpi.img", "-rs232_rpi", "", "loose" };
	Arguments args = Arguments::parse(line);
	check(args.driver == "tbblue" && args.options.size() == 4 && !args.options[0].has_value && args.options[0].name == "skip_gameinfo",
			"a flag stays a flag");
	check(args.get("rs232_rpi") == std::string() && args.options[3].name.empty() && args.options[3].value == "loose",
			"an empty value is a value, and a loose string stays where it is");
	check(args.array() == line, "a command line reads back as it was written");

	// a JSON object
	// with format (now 1), machine, arguments, windowSize, mouse and piPaused.
	Strings saved{ "specnext_ks3", "-rs232_rpi", "", "-pi", "/tmp/a b/next.img" };
	std::string text = take(pinesy_core_write_document("tbblue", args_json(saved).c_str(), 3, 1, 1));
	json::Value written;
	try { written = json::parse(text); } catch (const json::Error &) {}
	check(written.is_object() && written.object().size() == 6 && member(written, "format") && member(written, "format")->number() == 1
			&& text_of(written, "machine") == "tbblue" && strings(*member(written, "arguments")) == saved
			&& member(written, "windowSize") && member(written, "windowSize")->number() == 3
			&& member(written, "mouse") && member(written, "mouse")->boolean()
			&& member(written, "piPaused") && member(written, "piPaused")->boolean(),
			"a .pinesy file has format 1, machine, arguments, windowSize, mouse and piPaused");
	check(text.find("\"/tmp/a b/next.img\"") != std::string::npos, "slashes are not escaped");
	check(text.find("\"arguments\"") < text.find("\"format\"") && text.find("\"format\"") < text.find("\"machine\"")
			&& text.find("\"machine\"") < text.find("\"mouse\"") && text.find("\"mouse\"") < text.find("\"piPaused\"")
			&& text.find("\"piPaused\"") < text.find("\"windowSize\""),
			"keys are written sorted");

	json::Value read = parse(pinesy_core_read_document(text.c_str()));
	check(text_of(read, "machine") == "tbblue" && member(read, "arguments") && strings(*member(read, "arguments")) == saved
			&& member(read, "windowSize") && member(read, "windowSize")->number() == 3
			&& member(read, "mouse") && member(read, "mouse")->boolean()
			&& member(read, "piPaused") && member(read, "piPaused")->boolean(),
			"a .pinesy file reads back as it was written");

	// the mouse setting: true or false; anything else, or none, is the
	// default, on
	auto mouse_of = [](const char *file) {
		json::Value document = parse(pinesy_core_read_document(file));
		const json::Value *mouse = document.is_object() ? member(document, "mouse") : nullptr;
		if (!mouse) return -1;
		try { return mouse->boolean() ? 1 : 0; } catch (const json::Error &) { return -1; }
	};
	check(mouse_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"]})") == 1,
			"a file without mouse opens with the mouse setting on");
	check(mouse_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"mouse":true})") == 1
			&& mouse_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"mouse":false})") == 0,
			"a file with mouse true or false opens with it");
	check(mouse_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"mouse":0})") == 1
			&& mouse_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"mouse":"false"})") == 1,
			"a mouse that is not true or false opens as on");
	check(pinesy::core::Document{}.mouse, "a new configuration starts with the mouse setting on");
	json::Value off = parse(pinesy_core_write_document("tbblue", args_json({ "tbblue" }).c_str(), 0, 0, 0));
	check(off.is_object() && member(off, "mouse") && !member(off, "mouse")->boolean(), "the mouse setting off is written as false");

	// the Pi pause setting: true or false; anything else, or none, is
	// the default, off
	auto pi_paused_of = [](const char *file) {
		json::Value document = parse(pinesy_core_read_document(file));
		const json::Value *paused = document.is_object() ? member(document, "piPaused") : nullptr;
		if (!paused) return -1;
		try { return paused->boolean() ? 1 : 0; } catch (const json::Error &) { return -1; }
	};
	check(pi_paused_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"]})") == 0,
			"a file without piPaused opens with the Pi pause setting off");
	check(pi_paused_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"piPaused":true})") == 1
			&& pi_paused_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"piPaused":false})") == 0,
			"a file with piPaused true or false opens with it");
	check(pi_paused_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"piPaused":1})") == 0
			&& pi_paused_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"piPaused":"true"})") == 0,
			"a piPaused that is not true or false opens as off");
	check(!pinesy::core::Document{}.pi_paused, "a new configuration starts with the Pi pause setting off");
	check(off.is_object() && member(off, "piPaused") && !member(off, "piPaused")->boolean(),
			"the Pi pause setting off is written as false");

	// the window size: full screen (-1), fit (0) or a magnification of 1 or more
	auto window_size_of = [](const char *file) {
		json::Value document = parse(pinesy_core_read_document(file));
		const json::Value *size = document.is_object() ? member(document, "windowSize") : nullptr;
		return size ? int(size->number()) : -3;
	};
	check(window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"]})") == PINESY_CORE_WINDOW_FIT,
			"a file without windowSize opens as fit");
	check(window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":4})") == 4,
			"a file with windowSize 4 opens as 4x");
	check(window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":-1})") == PINESY_CORE_WINDOW_FULL_SCREEN,
			"a file with windowSize -1 opens as full screen");
	check(window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":5})") == 5
			&& window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":100})") == 100,
			"a file with a magnification above 4 keeps it");
	check(window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":-2})") == PINESY_CORE_WINDOW_FIT
			&& window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":1.5})") == PINESY_CORE_WINDOW_FIT
			&& window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":"2"})") == PINESY_CORE_WINDOW_FIT
			&& window_size_of(R"({"format":1,"machine":"tbblue","arguments":["tbblue"],"windowSize":3000000000})") == PINESY_CORE_WINDOW_FIT,
			"a windowSize that is not -1 or a whole number from 0 to the largest int opens as fit");
	auto written_size = [](int window_size) {
		json::Value written = parse(pinesy_core_write_document("tbblue", args_json({ "tbblue" }).c_str(), window_size, 0, 0));
		const json::Value *size = written.is_object() ? member(written, "windowSize") : nullptr;
		return size ? int(size->number()) : -3;
	};
	check(written_size(PINESY_CORE_WINDOW_FULL_SCREEN) == PINESY_CORE_WINDOW_FULL_SCREEN && written_size(9) == 9,
			"full screen and a magnification above 4 are written as they are");
	check(written_size(PINESY_CORE_WINDOW_CUSTOM) == PINESY_CORE_WINDOW_FIT && written_size(-7) == PINESY_CORE_WINDOW_FIT,
			"a value that is not a window size is written as fit");
	std::string custom_text = take(pinesy_core_write_document("tbblue", args_json({ "tbblue" }).c_str(), 12, 0, 0));
	check(window_size_of(custom_text.c_str()) == 12, "a custom magnification reads back as it was written");

	// a newer format, or empty arguments,
	// is not read.
	check(take(pinesy_core_read_document(R"({"format":2,"machine":"tbblue","arguments":["tbblue"]})")) == "<NULL>",
			"a file of format 2 is not read");
	check(take(pinesy_core_read_document(R"({"format":1,"machine":"tbblue","arguments":[]})")) == "<NULL>",
			"a file with empty arguments is not read");
	check(take(pinesy_core_read_document(R"({"format":1,"arguments":["tbblue"]})")) == "<NULL>",
			"a file without machine is not read");
}

//------------------------------------------------------------
//  The machine window's size
//------------------------------------------------------------

void test_window_size()
{
	int width = -1, height = -1;
	auto size = [&](int frame_width, int frame_height, int window_size, double ratio, int usable_width, int usable_height) {
		return pinesy_core_window_size(frame_width, frame_height, window_size, ratio, usable_width, usable_height, &width, &height);
	};

	// tbblue's frame is 720 x 576 device pixels
	check(size(720, 576, PINESY_CORE_WINDOW_FIT, 1.0, 1920, 1050) == 1 && width == 720 && height == 576,
			"fit on a 1920 x 1050 screen at 1x is 1x: " + std::to_string(width) + " x " + std::to_string(height));
	check(size(720, 576, PINESY_CORE_WINDOW_FIT, 2.0, 1512, 945) == 3 && width == 1080 && height == 864,
			"fit on a 1512 x 945 screen at 2x is 3x, 1080 x 864 logical: " + std::to_string(width) + " x " + std::to_string(height));
	check(size(720, 576, PINESY_CORE_WINDOW_FIT, 2.0, 3840, 2100) == 7,
			"fit has no upper limit of its own");
	check(size(720, 576, 1, 2.0, 1512, 945) == 1 && width == 360 && height == 288,
			"1x at a pixel ratio of 2 is half the frame in logical units: " + std::to_string(width) + " x " + std::to_string(height));
	check(size(720, 576, 2, 1.5, 1706, 1000) == 2 && width == 960 && height == 768,
			"2x at a pixel ratio of 1.5 is 960 x 768 logical: " + std::to_string(width) + " x " + std::to_string(height));
	check(size(720, 576, 4, 1.0, 1920, 1050) == 1 && width == 720 && height == 576,
			"a magnification too big for the screen falls back to the largest that fits");
	check(size(720, 576, 2, 1.0, 1440, 1152) == 2 && width == 1440 && height == 1152,
			"a magnification that fits exactly is kept");
	check(size(720, 576, PINESY_CORE_WINDOW_FIT, 1.0, 640, 1000) == 0 && width == 640 && height == 512,
			"when even 1x does not fit, the window is the largest of the frame's shape that fits: "
			+ std::to_string(width) + " x " + std::to_string(height));
	check(size(720, 576, 3, 1.0, 0, 0) == 3 && width == 2160 && height == 1728,
			"on a screen of unknown size a magnification is used as it is");
	check(size(720, 576, PINESY_CORE_WINDOW_FIT, 1.0, 0, 0) == 1 && width == 720 && height == 576,
			"on a screen of unknown size fit is 1x");
	check(size(0, 576, 1, 1.0, 1920, 1050) == -1 && width == 0 && height == 0
			&& size(720, 576, 1, 0.0, 1920, 1050) == -1
			&& pinesy_core_window_size(720, 576, 1, 1.0, 1920, 1050, nullptr, &height) == -1,
			"a frame of no size, no pixel ratio or no output gives -1");
}

//------------------------------------------------------------
//  Checking with MAME
//------------------------------------------------------------

void test_checking(pinesy_core *core)
{
	// an option the machine no longer has is removed.
	// The Next has no "exp" slot.
	Strings lacking = strings(parse(pinesy_core_normalise(core, args_json({ "specnext_ks3", "-exp", "intf1" }).c_str())));
	check(lacking == Strings{ "specnext_ks3" }, "an option the Next lacks is removed: " + show(lacking));

	// a change of model keeps what the new model also has
	// and drops the rest. The KS1 takes 1m of memory; the KS3 does not.
	Strings ks1 = strings(parse(pinesy_core_starting_arguments(core, "specnext_ks1")));
	ks1.insert(ks1.end(), { "-ram", "1m" });
	Strings ks3 = strings(parse(pinesy_core_set_driver(core, args_json(ks1).c_str(), "specnext_ks3")));
	check(!ks3.empty() && ks3[0] == "specnext_ks3" && !Arguments::parse(ks3).get("ram") && Arguments::parse(ks3).get("rs232_rpi") == std::string(),
			"a KS1 configuration changed to the KS3 drops -ram 1m and keeps the empty Pi port: " + show(ks3));

	// when MAME rejects the driver itself, no option is removed.
	Strings bad{ "nosuchdriver", "-ram", "1m" };
	check(strings(parse(pinesy_core_normalise(core, args_json(bad).c_str()))) == bad,
			"no option is removed when MAME rejects the driver");

	// a command line MAME accepts stays as it is.
	Strings start = strings(parse(pinesy_core_new_configuration(core, "tbblue")));
	check(strings(parse(pinesy_core_normalise(core, args_json(start).c_str()))) == start, "a valid command line is not changed");

	// when MAME rejects the command line, the window shows
	// MAME's error text and Run is not available.
	json::Value rejected = parse(pinesy_core_summary(core, args_json({ "specnext_ks3", "-nosuch", "1" }).c_str(), nullptr));
	check(!text_of(rejected, "errors").empty() && text_of(rejected, "errors") != "<null>" && member(rejected, "canRun") && !member(rejected, "canRun")->boolean(),
			"a rejected command line has MAME's error text and cannot run: " + text_of(rejected, "errors"));

	// a media file that is not there is marked on its row.
	Strings with_tape = strings(parse(pinesy_core_set_media(args_json(start).c_str(), "cass", "/nonexistent/pinesy-test.tap")));
	json::Value tape = parse(pinesy_core_summary(core, args_json(with_tape).c_str(), "tbblue"));
	check(text_of(tape, "errors").empty() && member(tape, "missingFiles") && strings(*member(tape, "missingFiles")) == Strings{ "cass" },
			"a missing tape file is marked on the cassette row");

	// an SD card image MAME's SD
	// card cannot use is marked on its row. The images are sparse files.
	{
		namespace fs = std::filesystem;
		const std::string sdhc_max = std::string(PINESY_TEST_DATA) + "/sd-32g.img";
		const std::string too_big = std::string(PINESY_TEST_DATA) + "/sd-32g-512k.img";
		const std::uint64_t gib = std::uint64_t(1) << 30;
		make_sparse_file(sdhc_max, 32 * gib);
		make_sparse_file(too_big, 32 * gib + 512 * 1024);
		auto problems = [&](const std::string &image) {
			json::Value s = parse(pinesy_core_summary(core, args_json({ "specnext_ks3", "-hard1", image }).c_str(), nullptr));
			const json::Value *p = member(s, "sdCardProblems");
			return p ? text_of(*p, "hard1") : std::string("<no sdCardProblems>");
		};
		std::string at_max = problems(sdhc_max), over = problems(too_big);
		check(at_max == "<null>", "a 32 GiB SD card image has no problem: " + at_max);
		json::Value with_big = parse(pinesy_core_summary(core, args_json({ "specnext_ks3", "-hard1", too_big }).c_str(), nullptr));
		check(member(with_big, "canRun") && !member(with_big, "canRun")->boolean(), "a configuration with an SD card image MAME cannot use cannot run");
		check(take(pinesy_core_sd_card_problem(too_big.c_str())) == over && take(pinesy_core_sd_card_problem(sdhc_max.c_str())).empty(),
				"pinesy_core_sd_card_problem() gives the same reason as the summary");
		check(over.find("Too big") != std::string::npos, "an SD card image of 32 GiB and 512 KiB is too big: " + over);
		check(pinesy::core::sd_card::usable(std::uint64_t(1) << 21) && !pinesy::core::sd_card::usable((std::uint64_t(1) << 22) + 1),
				"2 GiB is usable and 2 GiB and one block is not");
		fs::remove(sdhc_max);
		fs::remove(too_big);
	}

	// the summary names the machine.
	json::Value summary = parse(pinesy_core_summary(core, args_json(start).c_str(), nullptr));
	check(member(summary, "machine") && text_of(*member(summary, "machine"), "id") == "tbblue" && member(summary, "canRun")->boolean(),
			"the summary of a new Next configuration names the Next and can run");
	check(!slot_row(summary, "mdin") && !slot_row(summary, "mdthru") && !slot_row(summary, "mdout"),
			"the Next's MIDI ports on the machine itself have no row");
	const json::Value *ram = slot_row(summary, "ram");
	check(ram && text_of(*ram, "label") == "Memory", "the memory slot's row is labelled \"Memory\"");

	// a hard disk device also lists img and raw; other media do not.
	{
		const json::Value *media = member(summary, "media");
		bool hard_disk = false, others_plain = true;
		for (const json::Value &row : media ? media->array() : json::Array{})
		{
			const json::Value *device = member(row, "media");
			Strings list = strings(*member(*device, "extensionList"));
			const bool raw = std::count(list.begin(), list.end(), "img") == 1 && std::count(list.begin(), list.end(), "raw") == 1;
			if (text_of(*device, "typename") == "harddisk")
				hard_disk = raw && std::find(list.begin(), list.end(), "chd") != list.end();
			else
			{
				const std::string extensions = text_of(*device, "extensions");
				if (list.size() != size_t(std::count(extensions.begin(), extensions.end(), ',')) + 1)
					others_plain = false;
			}
		}
		check(hard_disk, "the Next's SD card, a hard disk device, lists MAME's extensions and img and raw");
		check(others_plain, "media that are not hard disks list only MAME's extensions");
	}

	// the summary says whether the machine, with its hardware, has mouse
	// inputs: the Next has its Kempston mouse built in, a 48K Spectrum
	// has one only with the Kempston mouse interface fitted.
	check(member(summary, "mouse") && member(summary, "mouse")->boolean(), "the Next takes a mouse");
	Strings plain = strings(parse(pinesy_core_starting_arguments(core, "spectrum")));
	json::Value no_mouse = parse(pinesy_core_summary(core, args_json(plain).c_str(), nullptr));
	check(member(no_mouse, "mouse") && !member(no_mouse, "mouse")->boolean(), "a 48K Spectrum with no interface takes no mouse");
	Strings mouse_card = strings(parse(pinesy_core_set_slot(core, args_json(plain).c_str(), "exp", "kempmouse")));
	json::Value with_card = parse(pinesy_core_summary(core, args_json(mouse_card).c_str(), nullptr));
	check(member(with_card, "mouse") && member(with_card, "mouse")->boolean(),
			"a 48K Spectrum with the Kempston mouse interface takes a mouse: " + show(mouse_card));

	// the driver's default ROM removes -bios.
	Strings rom = strings(parse(pinesy_core_set_rom(core, args_json(start).c_str(), "specnext_ks3", "v30204")));
	check(!Arguments::parse(rom).get("bios"), "choosing the default ROM names no -bios: " + show(rom));

	// MAME's default card is written out when
	// the slot starts empty. The Spectrum's port starts empty, so fitting
	// the Kempston interface (MAME's default there) names it.
	Strings spectrum = strings(parse(pinesy_core_starting_arguments(core, "spectrum")));
	Strings kempston = strings(parse(pinesy_core_set_slot(core, args_json(spectrum).c_str(), "exp", "kempjoy")));
	check(Arguments::parse(kempston).get("exp") == std::string("kempjoy"),
			"fitting MAME's default card in a port that starts empty names the card: " + show(kempston));

	// a card ROM other than the default is
	// written as "<card>,bios=<set>"; the default ROM of MAME's default
	// card, in a slot that does not start empty, removes the option.
	Strings esp = strings(parse(pinesy_core_set_card_rom(core, args_json(start).c_str(), "rs232_esp", "at13")));
	check(Arguments::parse(esp).get("rs232_esp") == std::string("esp8266_at,bios=at13"),
			"a card ROM that is not the default is written with the card: " + show(esp));
	Strings esp_default = strings(parse(pinesy_core_set_card_rom(core, args_json(esp).c_str(), "rs232_esp", "at11")));
	check(!Arguments::parse(esp_default).get("rs232_esp"),
			"the default ROM of the default card removes the option: " + show(esp_default));
	check(take(pinesy_core_set_slot(core, args_json(start).c_str(), "nosuchslot", "")) == "<NULL>",
			"a slot the machine does not have gives NULL");
}

//------------------------------------------------------------
//  Paths, settings and command lines
//------------------------------------------------------------

void test_recent()
{
	namespace fs = std::filesystem;
	const fs::path folder = fs::path(PINESY_TEST_DATA) / "recent";
	fs::create_directories(folder);
	const std::string a = (folder / "a.pinesy").string();
	const std::string b = (folder / "b.pinesy").string();
	const std::string gone = (folder / "gone.pinesy").string();
	for (const std::string &path : { a, b })
		std::fclose(std::fopen(path.c_str(), "w"));
	fs::remove(gone);

	const auto shown = recent::entries({ a, gone, "", b, a });
	check(shown == std::vector<recent::Entry>{ { a, "a", folder.string() }, { b, "b", folder.string() } },
			"the recent configurations shown are the files that exist, newest first, each once, without empty paths");
	check(recent::entries({ folder.string() }).empty(), "a folder is not a recent configuration");

	Strings many;
	for (int i = 0; i < recent::limit + 2; i++) many.push_back(a);
	many.push_back(b);
	check(recent::entries(many).size() == 2, "a path listed again does not count toward the limit");
	Strings files;
	for (int i = 0; i < recent::limit + 2; i++)
	{
		files.push_back((folder / ("f" + std::to_string(i) + ".pinesy")).string());
		std::fclose(std::fopen(files.back().c_str(), "w"));
	}
	const auto limited = recent::entries(files);
	check(limited.size() == std::size_t(recent::limit) && limited.front().path == files.front(),
			"at most " + std::to_string(recent::limit) + " recent configurations are shown, the newest");

	check(recent::noted({ a, b, gone }, b) == Strings{ b, a, gone }, "a configuration opened again moves to the front");
	check(recent::noted({ a }, "") == Strings{ a }, "an empty path leaves the recent list as it is");
	check(recent::noted(files, b).size() == std::size_t(recent::limit) && recent::noted(files, b).front() == b,
			"the recent list keeps at most " + std::to_string(recent::limit) + " paths, the newest first");

	check(recent::launch(true, 3) == recent::Launch::files && recent::launch(true, 0) == recent::Launch::files,
			"a launch with files to open opens them");
	check(recent::launch(false, 1) == recent::Launch::recent,
			"a launch with no file to open shows the recent configurations when there are any");
	check(recent::launch(false, 0) == recent::Launch::new_configuration,
			"a launch with no file to open and no recent configuration opens a new configuration");
	check(recent::restorable({ "tbblue" }) && !recent::restorable({}),
			"a configuration window is restored only when it has a machine");

	// the C interface
	const json::Value list = parse(pinesy_core_recent_configurations(args_json({ gone, a }).c_str()));
	check(list.is_array() && list.array().size() == 1 && text_of(list.array()[0], "path") == a
			&& text_of(list.array()[0], "name") == "a" && text_of(list.array()[0], "folder") == folder.string(),
			"pinesy_core_recent_configurations() gives path, name and folder of each file that exists");
	check(take(pinesy_core_recent_configurations("not json")) == "<NULL>", "pinesy_core_recent_configurations() refuses a list that is not JSON");
	check(strings(parse(pinesy_core_note_recent(args_json({ a, b }).c_str(), b.c_str()))) == Strings{ b, a },
			"pinesy_core_note_recent() puts the path first");
	check(pinesy_core_launch(0, 2) == PINESY_CORE_LAUNCH_RECENT && pinesy_core_launch(0, 0) == PINESY_CORE_LAUNCH_NEW_CONFIGURATION
			&& pinesy_core_launch(1, 0) == PINESY_CORE_LAUNCH_FILES,
			"pinesy_core_launch() gives the same answers");
	check(pinesy_core_restorable(R"(["tbblue"])") == 1 && pinesy_core_restorable("[]") == 0 && pinesy_core_restorable(nullptr) == 0,
			"pinesy_core_restorable() gives the same answers");
}

void test_paths(pinesy_core *core)
{
	const std::string res = PINESY_TEST_RESOURCES;
	const std::string data = PINESY_TEST_DATA;
	const std::string extra = data + "/extra-roms";

	pinesy_core_set_settings(core, (R"({"romFolders":[")" + extra + R"(",")" + data + R"(/bad;folder"]})").c_str());
	Strings options = strings(parse(pinesy_core_fixed_options(core)));

	// NVRAM: the data folder's nvram, or the last -nvram_directory of the
	// command line. Clearing deletes the driver's entries and nothing else.
	{
		namespace fs = std::filesystem;
		check(take(pinesy_core_nvram_folder(core, args_json({ "tbblue" }).c_str())) == data + "/nvram",
				"a configuration's NVRAM folder is the data folder's nvram");
		const std::string folder = data + "/nvram-test";
		check(take(pinesy_core_nvram_folder(core, args_json({ "tbblue", "-nvram_directory", "/a", "-nvram_directory", folder }).c_str())) == folder,
				"the last -nvram_directory names the NVRAM folder");
		fs::remove_all(folder);
		const Strings line{ "tbblue", "-nvram_directory", folder };
		check(pinesy_core_clear_nvram(core, args_json(line).c_str()) == 0, "clearing NVRAM that was never saved succeeds");
		fs::create_directories(folder + "/tbblue/sw");
		for (const char *name : { "/tbblue/sw/dev", "/tbblue_1", "/tbblue_x", "/tbbluex", "/specnext_ks3" })
			std::fclose(std::fopen((folder + name).c_str(), "w"));
		check(pinesy_core_clear_nvram(core, args_json(line).c_str()) == 0, "clearing the Next's NVRAM succeeds");
		check(!fs::exists(folder + "/tbblue") && !fs::exists(folder + "/tbblue_1"),
				"the driver's NVRAM folder and its NVRAM for another ROM are deleted");
		check(fs::exists(folder + "/tbblue_x") && fs::exists(folder + "/tbbluex") && fs::exists(folder + "/specnext_ks3"),
				"NVRAM of other names is kept");
		check(pinesy_core_clear_nvram(core, args_json({}).c_str()) == -1, "a command line without a driver clears nothing");
		fs::remove_all(folder);
	}

	// the first option is -noreadconfig.
	check(!options.empty() && options[0] == "-noreadconfig", "the fixed options start with -noreadconfig");
	// the bundled ROMs, the data
	// folder's roms, then the settings' folders; one with ";" is left out.
	std::string rompath = options.size() > 2 && options[1] == "-rompath" ? options[2] : "<none>";
	check(rompath == res + "/roms;" + data + "/roms;" + extra,
			"the ROM path is the bundled ROMs, the data folder's roms, then the settings' folders, without the one with \";\": " + rompath);

	// 23-37.
	auto value_of = [&](const std::string &option) {
		auto at = std::find(options.begin(), options.end(), option);
		return at != options.end() && at + 1 != options.end() ? *(at + 1) : std::string("<none>");
	};
	check(value_of("-hashpath") == res + "/hash" && value_of("-bgfx_path") == res + "/bgfx" && value_of("-swpath") == res + "/software",
			"MAME's search paths are in the resources folder");
	check(value_of("-pluginspath") == res + "/plugins;" + res + "/pinesy-plugins",
			"MAME searches its plugins, then Pinesy's: " + value_of("-pluginspath"));
	check(value_of("-cfg_directory") == data + "/cfg" && value_of("-nvram_directory") == data + "/nvram" && value_of("-snapshot_directory") == data + "/snap"
			&& value_of("-inipath") == data + "/ini" && value_of("-homepath") == data + "/home",
			"the folders MAME writes are in the data folder");
	check(!options.empty() && options.back() == "-skip_gameinfo", "the fixed options end with -skip_gameinfo");
	check(take(pinesy_core_data_folder(core)) == data, "an empty data folder setting uses the default");

	// an unusable debugger or port takes its default.
	pinesy_core_set_settings(core, R"({"debugger":"nonsense","gdbPort":70000})");
	json::Value settings = parse(pinesy_core_settings(core));
	check(text_of(settings, "debugger") == "windows" && member(settings, "gdbPort")->number() == PINESY_CORE_DEFAULT_GDB_PORT,
			"an unknown debugger is \"windows\" and a port out of range is 23946");

	// the GDB stub adds its options and port.
	pinesy_core_set_settings(core, R"({"debugger":"gdbStub","gdbPort":1234})");
	Strings debug = strings(parse(pinesy_core_debug_arguments(core, args_json({ "tbblue" }).c_str(), 1)));
	check(debug == Strings{ "-debug", "-debugger", "gdbstub", "-debugger_port", "1234" }, "a debug run with the GDB stub adds its port: " + show(debug));

	// Copy Command Line gives the headless command, quoted for zsh, or
	// on Windows for PowerShell.
	std::string line = take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json({ "tbblue", "-rs232_rpi", "", "-pi", "/a b/it's.img" }).c_str(), 0, 0, 0));
#if defined(_WIN32)
	check(line == "& '/opt/Pinesy' --% -- tbblue -rs232_rpi \"\" -pi \"/a b/it's.img\"", "the copied command line is for PowerShell: " + line);
	check(windows_quoted("C:\\a b\\") == "\"C:\\a b\\\\\"" && windows_quoted("say \"hi\"") == "\"say \\\"hi\\\"\""
			&& windows_quoted("C:\\plain") == "C:\\plain",
			"a Windows word keeps its backslashes and quotes when it is read back");
	check(powershell_command("C:\\it's\\Pinesy.com", { "--" }) == "& 'C:\\it''s\\Pinesy.com' --% --",
			"a quote in the program's path is doubled for PowerShell");
#else
	check(line == "/opt/Pinesy -- tbblue -rs232_rpi '' -pi '/a b/it'\\''s.img'", "the copied command line is quoted for zsh: " + line);
#endif

	// for a machine that takes a mouse, the mouse setting adds -mouse
	// when on and -mouse_device none when off, after the configuration
	// and before the debugger options; any other machine gets neither.
	std::string with_mouse = take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json({ "tbblue" }).c_str(), 1, 1, 1));
	check(with_mouse == shell("/opt/Pinesy -- tbblue -mouse -debug -debugger gdbstub -debugger_port 1234"),
			"the copied command line has -mouse before the debugger options: " + with_mouse);
	std::string mouse_off = take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json({ "tbblue" }).c_str(), 0, 1, 0));
	check(mouse_off == shell("/opt/Pinesy -- tbblue -mouse_device none"),
			"the copied command line has -mouse_device none with the setting off: " + mouse_off);
	auto run_line = [&](int takes_mouse, int mouse) {
		Strings line = strings(parse(pinesy_core_run_command_line(core, args_json({ "tbblue" }).c_str(), 0, takes_mouse, mouse, 0)));
		auto driver = std::find(line.begin(), line.end(), "tbblue");
		return driver == line.end() ? Strings{ "<no driver>" } : Strings(driver + 1, line.end());
	};
	Strings logged = strings(parse(pinesy_core_run_command_line(core, args_json({ "tbblue" }).c_str(), 0, 0, 0, 0)));
	auto driver = std::find(logged.begin(), logged.end(), "tbblue");
	check(driver != logged.begin() && driver != logged.end() && *(driver - 1) == "-oslog",
			"a run gives MAME -oslog, before the configuration: " + show(logged));
	check(take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json({ "tbblue" }).c_str(), 0, 0, 0)).find("-oslog") == std::string::npos,
			"the copied command line has no -oslog");
	check(run_line(1, 1) == Strings{ "-mouse" }, "a run with the mouse setting on gives MAME -mouse: " + show(run_line(1, 1)));
	check(run_line(1, 0) == Strings{ "-mouse_device", "none" },
			"a run with the mouse setting off gives MAME -mouse_device none: " + show(run_line(1, 0)));
	check(run_line(0, 1).empty() && run_line(0, 0).empty(),
			"a run of a machine that takes no mouse gets no mouse option, whatever the setting");
	pinesy_core_set_settings(core, "{}");

	test_switches(core);

	// 63-83.
	const char *video[] = { "tbblue", "-video", "opengl", "-video", "none" };
	check(pinesy_core_video_none(5, video) == 1, "the last -video wins");
	const char *gdb[] = { "tbblue", "-debug", "-debugger", "gdbstub" };
	const char *windows[] = { "tbblue", "-d" };
	check(pinesy_core_opens_debugger_windows(4, gdb) == 0 && pinesy_core_opens_debugger_windows(2, windows) == 1,
			"the GDB stub opens no debugger windows; -d alone does");
	check(pinesy_core_is_usable_rom_folder("/a;b") == 0, "a folder with \";\" cannot be a ROM folder");
}

// Pinesy's switches (--paused, --paused-pi, --lua), the start paused, Pi
// GDB port settings, and the Pi pause setting of a configuration.
void test_switches(pinesy_core *core)
{
	// the settings' defaults, and an unusable value takes its default
	json::Value defaults = parse(pinesy_core_settings(core));
	check(member(defaults, "startPaused") && !member(defaults, "startPaused")->boolean()
			&& member(defaults, "piGdbPort") && member(defaults, "piGdbPort")->number() == PINESY_CORE_DEFAULT_PI_GDB_PORT,
			"start paused is off and the Pi GDB port is 23947 by default");
	pinesy_core_set_settings(core, R"({"startPaused":"yes","piGdbPort":0})");
	json::Value unusable = parse(pinesy_core_settings(core));
	check(!member(unusable, "startPaused")->boolean() && member(unusable, "piGdbPort")->number() == PINESY_CORE_DEFAULT_PI_GDB_PORT,
			"a start paused that is not true or false is off, and a Pi port out of range is 23947");

	const Strings next{ "tbblue" };
	const Strings with_pi{ "tbblue", "-rs232_rpi", "nextpi", "-pi", "/x/pi.img" };
	const Strings empty_pi{ "tbblue", "-rs232_rpi", "nextpi", "-pi", "" };
	check(pi_sd_card(with_pi) == "pi" && pi_sd_card(next).empty() && pi_sd_card(empty_pi).empty(),
			"a configuration has a Pi SD card when -pi names a file");
	json::Value summary = parse(pinesy_core_summary(core, args_json(with_pi).c_str(), "tbblue"));
	json::Value no_pi = parse(pinesy_core_summary(core, args_json(next).c_str(), "tbblue"));
	check(text_of(summary, "piSDCard") == "pi" && member(no_pi, "piSDCard") && text_of(no_pi, "piSDCard").empty(),
			"the summary names the Pi SD card's media");

	pinesy_core_set_settings(core, R"({"debugger":"gdbStub","gdbPort":1234,"startPaused":true,"piGdbPort":1235})");
	auto debug_of = [&](const Strings &args, int debug) {
		return strings(parse(pinesy_core_debug_arguments(core, args_json(args).c_str(), debug)));
	};
	check(debug_of(with_pi, 1) == Strings{ "-debug", "-debugger", "gdbstub", "-debugger_port", "1234", "-pi_gdb_port", "1235" },
			"a debug run with a Pi SD card adds the Pi GDB port: " + show(debug_of(with_pi, 1)));
	check(debug_of(next, 1) == Strings{ "-debug", "-debugger", "gdbstub", "-debugger_port", "1234" } && debug_of(with_pi, 0).empty(),
			"no Pi SD card, or no debugger, gives no Pi GDB port");

	Settings paused_settings;
	paused_settings.start_paused = true;
	check(run_switches(paused_settings, with_pi, true, true) == Switches{ true, true },
			"a debug run with start paused and the Pi pause setting has both switches");
	check(run_switches(paused_settings, with_pi, false, true) == Switches{}, "a run without the debugger has no switches");
	check(run_switches(paused_settings, next, true, true) == Switches{ true, false }, "the Pi pause setting needs a Pi SD card");
	check(run_switches(Settings{}, with_pi, true, false) == Switches{} && run_switches(Settings{}, with_pi, true, true) == Switches{ false, true },
			"start paused off gives no --paused");

	pinesy_core_set_settings(core, R"({"debugger":"gdbStub","gdbPort":1234,"startPaused":true,"piGdbPort":1235})");
	std::string copied = take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json(with_pi).c_str(), 0, 0, 0));
	check(copied == shell("/opt/Pinesy -- tbblue -rs232_rpi nextpi -pi /x/pi.img"),
			"the copied command line has none of Pinesy's switches: " + copied);
	Strings run = strings(parse(pinesy_core_run_command_line(core, args_json(with_pi).c_str(), 1, 0, 0, 1)));
	check(!run.empty() && run.back() == "-pi_gdb_wait" && std::count(run.begin(), run.end(), "--paused") == 0,
			"a run with --paused-pi gives MAME -pi_gdb_wait, and no switch: " + show(run));
	pinesy_core_set_settings(core, "{}");

	// headless mode's command line
	using headless::split;
	headless::CommandLine plain = split({ "tbblue", "-debug" });
	check(plain.mame == Strings{ "tbblue", "-debug" } && plain.switches == Switches{} && plain.error.empty(),
			"without \"--\", every word is MAME's");
	headless::CommandLine dropped = split({ "--", "tbblue", "-debug" });
	check(dropped.mame == Strings{ "tbblue", "-debug" } && dropped.switches == Switches{} && dropped.error.empty(),
			"a leading \"--\" is dropped");
	headless::CommandLine both = split({ "--paused-pi", "--paused", "--", "tbblue", "--", "-debug" });
	check(both.switches.paused && both.switches.paused_pi && both.mame == Strings{ "tbblue", "--", "-debug" } && both.error.empty(),
			"switches before the first \"--\", in any order; MAME gets the rest as it is");
	check(both.switches.mame_arguments() == Strings{ "-pi_gdb_wait" } && Switches{ true, false }.mame_arguments().empty(),
			"--paused-pi gives MAME -pi_gdb_wait; --paused gives MAME nothing");
	check(!split({ "--pause", "--", "tbblue" }).error.empty() && !split({ "tbblue", "--", "-debug" }).error.empty(),
			"a word before \"--\" that is not a switch is an error");
	check(split({ "--paused", "tbblue" }).mame == Strings{ "--paused", "tbblue" },
			"a switch without \"--\" goes to MAME");
	const char *bad[] = { "--pause", "--", "tbblue" };
	check(pinesy_core_headless(core, 3, bad, nullptr) == 6, "headless mode refuses an unknown switch with 6");

	// --lua <address>: a port, or a socket's path
	headless::CommandLine lua = split({ "--lua", "23948", "--paused", "--", "tbblue" });
	check(lua.switches.lua == "23948" && lua.switches.paused && lua.mame == Strings{ "tbblue" } && lua.error.empty(),
			"--lua takes the word after it as its address");
	check(split({ "--lua", "/tmp/pinesy.sock", "--", "tbblue" }).switches.lua == "/tmp/pinesy.sock",
			"--lua takes a socket path");
	check(lua.switches.mame_arguments().empty(), "--lua gives MAME no options");
	check(!split({ "--lua", "--", "tbblue" }).error.empty() && !split({ "--lua", "0", "--", "tbblue" }).error.empty()
			&& !split({ "--lua", "70000", "--", "tbblue" }).error.empty(),
			"--lua needs a port from 1 to 65535 or a path");
	check(split({ "--paused", "--", "tbblue" }).switches.lua.empty(), "without --lua there is no channel");
	const char *no_address[] = { "--lua", "--", "tbblue" };
	check(pinesy_core_headless(core, 3, no_address, nullptr) == 6, "headless mode refuses --lua without an address with 6");

	// the app's Lua channel address
	check(text_of(defaults, "luaAddress") == PINESY_CORE_DEFAULT_LUA_ADDRESS, "the Lua channel's address is 23948 by default");
	pinesy_core_set_settings(core, R"({"luaAddress":"/tmp/pinesy-lua.sock"})");
	check(text_of(parse(pinesy_core_settings(core)), "luaAddress") == "/tmp/pinesy-lua.sock", "a socket path is an address");
	pinesy_core_set_settings(core, R"({"luaAddress":"99999"})");
	check(text_of(parse(pinesy_core_settings(core)), "luaAddress") == PINESY_CORE_DEFAULT_LUA_ADDRESS,
			"a number that is not a port gives the default address");
	pinesy_core_set_settings(core, "{}");

	// Copy Command Line opens the channel too while the app's channel is
	// open, at the address it opened at
	check((Switches{ true, true, "23990" }.words() == Strings{ "--paused", "--paused-pi", "--lua", "23990" })
			&& Switches{}.words().empty(), "the switches as words of a headless command line");
	auto copy = [core](int debug) {
		return take(pinesy_core_copy_command_line(core, "/opt/Pinesy", args_json({ "tbblue" }).c_str(), debug, 0, 0));
	};
	pinesy_core_set_settings(core, R"({"luaAddress":"23990","startPaused":true})");
	check(copy(0) == shell("/opt/Pinesy -- tbblue"), "with the app's channel closed, no --lua: " + copy(0));
	pinesy_core_set_lua_channel(core, 1);
	check(copy(0) == shell("/opt/Pinesy --lua 23990 -- tbblue"), "with the app's channel open, --lua and its address: " + copy(0));
	check(copy(1) == shell("/opt/Pinesy --lua 23990 -- tbblue -debug"),
			"a copied debug command has --lua, and no other switch: " + copy(1));
	pinesy_core_set_settings(core, R"({"luaAddress":"23991"})");
	check(copy(0) == shell("/opt/Pinesy --lua 23990 -- tbblue"),
			"a new address in the settings changes nothing until the channel opens again: " + copy(0));
	pinesy_core_set_lua_channel(core, 0);
	check(copy(0) == shell("/opt/Pinesy -- tbblue"), "closing the app's channel takes --lua out: " + copy(0));
	pinesy_core_set_settings(core, R"({"luaAddress":"/tmp/a b.sock"})");
	pinesy_core_set_lua_channel(core, 1);
#if defined(_WIN32)
	check(copy(0) == "& '/opt/Pinesy' --% --lua \"/tmp/a b.sock\" -- tbblue", "a socket path is quoted for PowerShell: " + copy(0));
#else
	check(copy(0) == "/opt/Pinesy --lua '/tmp/a b.sock' -- tbblue", "a socket path is quoted for zsh: " + copy(0));
#endif
	pinesy_core_set_lua_channel(core, 0);
	pinesy_core_set_settings(core, "{}");

	// a window only for a run that starts a machine
	auto window = [core](std::vector<const char *> words) {
		return pinesy_core_headless_window(core, int(words.size()), words.data()) != 0;
	};
	check(window({ "--", "tbblue" }) && window({ "tbblue", "-seconds_to_run", "1" }),
			"headless mode shows a window for a machine");
	check(!window({ "--", "tbblue", "-video", "none" }), "headless mode shows no window with -video none");
	check(!window({ "--", "-listxml", "tbblue" }) && !window({ "-showconfig" }) && !window({ "-listmedia", "spectrum" }),
			"headless mode shows no window for MAME's commands");
	check(!window({ "--", "nosuchsystem" }), "headless mode shows no window for a system MAME does not have");
	check(!window({ "--pause", "--", "tbblue" }), "headless mode shows no window for arguments that do not split");
	check(window({ "--" }), "with no system named, MAME's system menu runs in a window");
}

void test_updates(pinesy_core *core)
{
	// Sparkle's own cases (SUVersionComparisonTest)
	struct Case { const char *a, *b; int result; };
	const Case cases[] = {
		{ "1.0", "1.1", -1 }, { "1.0", "1.0", 0 }, { "2.0", "1.1", 1 }, { "0.1", "0.0.1", 1 },
		{ "1.0", "1.0.0", 0 }, { "1.0.0", "1.0", 0 }, { "1.0", "1.0.1", -1 }, { "1.10", "1.9", 1 },
		{ "1.0b1", "1.0", -1 }, { "1.0", "1.0b1", 1 }, { "1.0a1", "1.0b1", -1 }, { "1.0b5", "1.0b10", -1 },
		{ "1.0 (1234)", "1.0 (1235)", -1 }, { "1.0", "1.0a", 1 }, { "1.0.1", "1.0a", 1 },
		{ "1.0b2", "1.0b2 (1234)", -1 }, { "0.1.99", "0.1.100", -1 }, { "", "1", -1 },
		// CI's versions, 0.1.YYYYMMDD.HHMM in UTC
		{ "0.1.20261122.0105", "0.1.20261122.1230", -1 }, { "0.1.20261122.2359", "0.1.20261123.0000", -1 },
		{ "0.1.20261122.0930", "0.1.20261122.0930", 0 },
	};
	for (const Case &c : cases)
	{
		const int got = updates::compare_versions(c.a, c.b);
		check(got == c.result, std::string("compare_versions(\"") + c.a + "\", \"" + c.b + "\") is " + std::to_string(c.result)
				+ ": " + std::to_string(got));
	}
	check(pinesy_core_compare_versions("0.1.2", "0.1.10") == -1 && pinesy_core_compare_versions(nullptr, "1") == 0,
			"pinesy_core_compare_versions() compares as Sparkle does");

	const updates::Identity ci{ "ci", "0.1.10", "deb" };   // any version; CI's are dates
	Settings on;
	check(updates::checks(ci, on) && !updates::checks(updates::Identity{}, on), "only a CI build looks for updates");
	Settings off = updates::after_choice(on, updates::Choice::never_remind, "0.1.11");
	check(!off.update_checks && !updates::checks(ci, off), "Never remind again turns update checks off");
	check(!updates::notice(ci, off, "0.1.11", false), "with update checks off there is no notice");
	check(updates::notice(ci, on, "0.1.11", false), "a newer version gives the notice");
	check(!updates::notice(ci, on, "0.1.10", false) && !updates::notice(ci, on, "0.1.9", false),
			"the same or an older version gives no notice");
	check(!updates::notice(updates::Identity{}, on, "9.9", false), "a local build never gives the notice");
	Settings ignoring = updates::after_choice(on, updates::Choice::ignore_build, "0.1.11");
	check(ignoring.update_checks && ignoring.ignored_build == "0.1.11", "Never remind for this version ignores that build only");
	check(!updates::notice(ci, ignoring, "0.1.11", false) && updates::notice(ci, ignoring, "0.1.12", false),
			"an ignored build gives no notice, and a newer one does");
	const Settings updated = updates::after_choice(on, updates::Choice::update, "0.1.11");
	check(updated.update_checks && updated.ignored_build.empty(), "Update changes no setting");
	check(updates::notice(ci, on, "4f3a", true) && !updates::notice(updates::Identity{ "ci", "0.1.10", "flatpak" },
			updates::after_choice(on, updates::Choice::ignore_build, "4f3a"), "4f3a", true),
			"a build the update tool found newer gives the notice unless it is ignored");

	check(updates::texts(ci, "0.1.11", false).message == "Pi/Ne-Sy 0.1.11 is available. You have 0.1.10."
			&& updates::texts(ci, "4f3a", true).message == "A newer build of Pi/Ne-Sy is available. You have 0.1.10.",
			"the notice names the new version, or only says that a newer build exists");
	const json::Value texts = parse(pinesy_core_update_texts(core, "0.1.11", 0));
	check(text_of(texts, "neverRemind") == "Never Remind Again" && text_of(texts, "ignoreBuild") == "Never Remind for This Version"
			&& text_of(texts, "update") == "Update" && !text_of(texts, "packageManager").empty()
			&& !text_of(texts, "newPermissions").empty() && !text_of(texts, "failed").empty(),
			"pinesy_core_update_texts() gives the notice's texts");
	check(updates::appcast_url(ci) == "https://pinesy.zx.immo/ci/macos/appcast.xml", "the appcast is in the track's macos folder");
	updates::Identity windows = ci;
	windows.kind = "windows";
	check(updates::appcast_url(windows) == "https://pinesy.zx.immo/ci/windows/appcast.xml",
			"a Windows build's appcast is in the track's windows folder");
	check(updates::apt_packages_url(ci, "amd64") == "https://pinesy.zx.immo/ci/dists/sid/main/binary-amd64/Packages",
			"the apt index is the track's sid main index for the architecture");
	const char *packages = "Package: pinesy\nVersion: 0.1.9\nArchitecture: amd64\n\n"
			"Package: pinesy-kde\nVersion: 0.1.30\n\n"
			"Package: pinesy\r\nVersion: 0.1.12\r\n\r\n"
			"Package: pinesy\nVersion: 0.1.11\n";
	check(updates::apt_newest_version(packages, "pinesy") == "0.1.12", "the newest version of a package in an apt index");
	check(updates::apt_newest_version(packages, "gone").empty(), "a package the index does not list has no version");
	check(take(pinesy_core_apt_newest_version(packages, "pinesy-kde")) == "0.1.30"
			&& take(pinesy_core_apt_newest_version(packages, "gone")) == "<NULL>",
			"pinesy_core_apt_newest_version() gives the same answers");

	// an appcast as CI writes it, with a newer build for a newer
	// system, a build with no signature and an item with no enclosure
	const char *appcast = R"(<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
<channel>
<title>Pi/Ne-Sy, ci</title>
<!-- <item><sparkle:version>9.9</sparkle:version></item> -->
<item>
<title>Pi/Ne-Sy 0.1.20261212.0100</title>
<sparkle:version>0.1.20261212.0100</sparkle:version>
<sparkle:minimumSystemVersion>10.0.26100</sparkle:minimumSystemVersion>
<enclosure url="https://example.com/a.exe" length="1" type="application/octet-stream" sparkle:edSignature="QQ=="/>
</item>
<item>
<title>Pi/Ne-Sy 0.1.20261211.0148</title>
<sparkle:version>0.1.20261211.0148</sparkle:version>
<sparkle:minimumSystemVersion>10.0.17763</sparkle:minimumSystemVersion>
<enclosure url="https://example.com/ci/windows/0.1.20261211.0148/Pinesy-0.1.20261211.0148-setup.exe?a=1&amp;b=2" length="105906176" type="application/octet-stream" sparkle:os="windows-x64" sparkle:installerArguments="/S /RUN" sparkle:edSignature="cgSRe5fMGk9PMqEyWcZEiO2+FHsXsFXHCrz5307RcmwH3ZUDiyNNAgysTGvogh2Hmfpp8eTR427Qvt8Cwqx2AA=="/>
</item>
<item>
<sparkle:version>0.1.20261210.0900</sparkle:version>
<enclosure url="https://example.com/b.exe" length="2" sparkle:edSignature="Qg=="/>
</item>
<item><sparkle:version>0.1.20261213.0000</sparkle:version><enclosure url="https://example.com/unsigned.exe" length="3"/></item>
<item><sparkle:version>0.1.20261214.0000</sparkle:version></item>
</channel>
</rss>
)";
	const updates::AppcastItem windows10 = updates::appcast_newest(appcast, "10.0.19045");
	check(windows10.version == "0.1.20261211.0148" && windows10.length == 105906176
					&& windows10.url == "https://example.com/ci/windows/0.1.20261211.0148/Pinesy-0.1.20261211.0148-setup.exe?a=1&b=2"
					&& windows10.signature == "cgSRe5fMGk9PMqEyWcZEiO2+FHsXsFXHCrz5307RcmwH3ZUDiyNNAgysTGvogh2Hmfpp8eTR427Qvt8Cwqx2AA==",
			"the newest signed update in an appcast that the system can run");
	check(updates::appcast_newest(appcast, "10.0.26200").version == "0.1.20261212.0100"
					&& updates::appcast_newest(appcast, "").version == "0.1.20261212.0100",
			"an update for a newer system counts on that system, or with no system version");
	check(updates::appcast_newest("<rss><channel></channel></rss>", "").version.empty()
					&& updates::appcast_newest("not xml <<", "").version.empty(),
			"an appcast with no update gives none");
	const char *other_prefix = R"(<rss xmlns:s="http://www.andymatuschak.org/xml-namespaces/sparkle"><channel>
<item><s:version>2.0</s:version><enclosure url="u2" length="5" s:edSignature="c2ln"/></item>
<item><enclosure s:version="3.0" url='u3' length='6' s:edSignature='c2ln'/></item>
<item><other:version xmlns:other="urn:x">9.0</other:version><enclosure url="u9" length="1" other:edSignature="c2ln" xmlns:other="urn:x"/></item>
</channel></rss>)";
	check(updates::appcast_newest(other_prefix, "").url == "u3",
			"an appcast reader follows the namespace, not the prefix, and takes a version on the enclosure");
	const json::Value newest = parse(pinesy_core_appcast_newest(appcast, "10.0.19045"));
	check(text_of(newest, "version") == "0.1.20261211.0148" && member(newest, "length")
					&& member(newest, "length")->number() == 105906176.0 && text_of(newest, "signature").size() == 88,
			"pinesy_core_appcast_newest() gives the same update");
	check(take(pinesy_core_appcast_newest("<rss/>", nullptr)) == "<NULL>" && take(pinesy_core_appcast_newest(nullptr, "")) == "<NULL>",
			"pinesy_core_appcast_newest() gives NULL with no update");

	// Ed25519: RFC 8032's first test (the empty message), and a file
	// of several of the reader's 1 MiB pieces signed with that key
	namespace fs = std::filesystem;
	const std::string key = "11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=";
	const fs::path signed_folder = fs::path(PINESY_TEST_DATA) / "signed";
	fs::create_directories(signed_folder);
	const fs::path empty_file = signed_folder / "empty";
	std::ofstream(empty_file, std::ios::binary).close();
	check(updates::signature_valid(empty_file.string(),
				"5VZDAMNgrHKQhuLMgG6CioSHfx645dl02HPgZSJJAVVfuIIVkKM7rMYeOXAc+bRr0lv18FlbviRlUUFDjnoQCw==", key),
			"RFC 8032's first Ed25519 signature is valid");
	const fs::path large = signed_folder / "Pinesy-setup.exe";
	{
		std::string content(3 * 1024 * 1024 + 5, '\0');
		for (std::size_t i = 0; i < content.size(); i++) content[i] = char((i * 7) % 251);
		std::ofstream(large, std::ios::binary).write(content.data(), std::streamsize(content.size()));
	}
	const std::string large_signature = "cgSRe5fMGk9PMqEyWcZEiO2+FHsXsFXHCrz5307RcmwH3ZUDiyNNAgysTGvogh2Hmfpp8eTR427Qvt8Cwqx2AA==";
	check(updates::signature_valid(large.string(), large_signature, key), "a large file's signature is valid");
	check(pinesy_core_update_signature_valid(large.string().c_str(), large_signature.c_str(), key.c_str()) == 1,
			"pinesy_core_update_signature_valid() takes it");
	{
		std::fstream change(large, std::ios::binary | std::ios::in | std::ios::out);
		change.seekp(2 * 1024 * 1024 + 17);
		change.put('\x55');
	}
	check(!updates::signature_valid(large.string(), large_signature, key), "a file with even a single changed byte has no valid signature");
	check(!updates::signature_valid(empty_file.string(),
				"5VZDAMNgrHKQhuLMgG6CioSHfx645dl02HPgZSJJAVVfuIIVkKM7rMYeOXAc+bRr0lv18FlbviRlUUFDjnoQCw==",
				"Pu+jxaE+ygSOh4LSBwP4r7YmG06uZslGUY5Ye6DrCXE="),
			"a signature is not valid with another key");
	check(!updates::signature_valid((signed_folder / "missing").string(), large_signature, key)
					&& !updates::signature_valid(empty_file.string(), "not base64!", key)
					&& !updates::signature_valid(empty_file.string(), "QQ==", key)
					&& pinesy_core_update_signature_valid(nullptr, "", "") == 0,
			"a missing file, or a signature that is not base64 of 64 bytes, is not valid");

	const char *info = "[Application]\nname=com.stalepixels.Pinesy\nruntime=runtime/org.gnome.Platform/x86_64/49\n\n"
			"[Instance]\ninstance-id=12\nbranch=nightly\narch=x86_64\n"
			"app-commit=d3cf38c80f7f6e9a26c1f138ad74d2df2e600b69547dbee9770a1fc234965244\n";
	const updates::Identity flatpak{ "nightly", "0.1.20261122.0300", "flatpak" };
	check(updates::flatpak_ref_url(flatpak, info)
					== "https://pinesy.zx.immo/nightly/repo/refs/heads/app/com.stalepixels.Pinesy/x86_64/nightly",
			"the Flatpak ref file is the app's ref in the track's repository");
	check(updates::flatpak_ref_url(updates::Identity{}, info).empty()
					&& updates::flatpak_ref_url(flatpak, "[Application]\nname=com.stalepixels.Pinesy\n").empty(),
			"a local build, or a Flatpak info without the arch and branch, has no ref file");
	const std::string newer = "fa6eba4514886e0d8dec423bd5c594fbba45a13c3a638b9cdc0a072109b2b07a";
	check(updates::flatpak_newer_commit(info, newer + "\n") == newer, "another commit in the ref file is a newer build");
	check(updates::flatpak_newer_commit(info, "d3cf38c80f7f6e9a26c1f138ad74d2df2e600b69547dbee9770a1fc234965244\n").empty(),
			"the commit that runs is no newer build");
	check(updates::flatpak_newer_commit(info, "<html>404 Not Found</html>").empty()
					&& updates::flatpak_newer_commit(info, "").empty(),
			"a ref file that holds no commit gives no build");
	check(take(pinesy_core_flatpak_newer_commit(info, newer.c_str())) == newer
					&& take(pinesy_core_flatpak_newer_commit(info, "nope")) == "<NULL>",
			"pinesy_core_flatpak_newer_commit() gives the same answers");

	// the test core is a local build: no identity, no checks, no URLs
	check(take(pinesy_core_build_identity(core)) == "{}", "a local build has no identity");
	check(take(pinesy_core_appcast_url(core)) == "<NULL>" && take(pinesy_core_apt_packages_url(core)) == "<NULL>"
					&& take(pinesy_core_flatpak_ref_url(core, info)) == "<NULL>",
			"a local build has no appcast, no apt index and no Flatpak ref file");
	check(pinesy_core_update_checks(core) == 0 && pinesy_core_update_notice(core, "99", 0) == 0,
			"a local build never looks for updates");
	const json::Value after = parse(pinesy_core_update_choice(core, PINESY_CORE_UPDATE_IGNORE_BUILD, "0.1.11"));
	check(text_of(after, "ignoredBuild") == "0.1.11" && member(after, "updateChecks") && member(after, "updateChecks")->boolean(),
			"pinesy_core_update_choice() gives the settings with the build ignored");
	const json::Value never = parse(pinesy_core_update_choice(core, PINESY_CORE_UPDATE_NEVER_REMIND, nullptr));
	check(member(never, "updateChecks") && !member(never, "updateChecks")->boolean(),
			"pinesy_core_update_choice() turns update checks off for Never remind again");
	check(take(pinesy_core_update_choice(core, 7, "x")) == "<NULL>", "pinesy_core_update_choice() refuses an unknown choice");
	// a CI build's identity is build-identity.json in its resources folder
	namespace fs = std::filesystem;
	const fs::path resources = fs::path(PINESY_TEST_DATA) / "ci-resources";
	fs::create_directories(resources);
	auto write_identity = [&](const char *text) {
		FILE *f = std::fopen((resources / updates::identity_file).string().c_str(), "w");
		std::fputs(text, f);
		std::fclose(f);
	};
	write_identity(R"({"track": "nightly", "version": "0.1.20261122.1900", "kind": "deb"})");
	check(updates::read_identity(resources.string()) == updates::Identity{ "nightly", "0.1.20261122.1900", "deb" },
			"read_identity() reads build-identity.json");
	pinesy_core *ci_core = pinesy_core_create(resources.string().c_str(), PINESY_TEST_DATA);
	const json::Value identity = parse(pinesy_core_build_identity(ci_core));
	check(text_of(identity, "track") == "nightly" && text_of(identity, "version") == "0.1.20261122.1900"
			&& text_of(identity, "kind") == "deb",
			"pinesy_core_build_identity() gives the identity from the resources folder");
	check(pinesy_core_update_checks(ci_core) == 1 && pinesy_core_update_notice(ci_core, "0.1.20261122.1901", 0) == 1
			&& pinesy_core_update_notice(ci_core, "0.1.20261122.1859", 0) == 0,
			"a CI build looks for updates and gives the notice for a newer version only");
	check(take(pinesy_core_apt_packages_url(ci_core)).starts_with("https://pinesy.zx.immo/nightly/dists/sid/main/binary-")
			&& take(pinesy_core_appcast_url(ci_core)) == "https://pinesy.zx.immo/nightly/macos/appcast.xml",
			"a CI build's URLs are on its own track");
	check(take(pinesy_core_flatpak_ref_url(ci_core, info))
					== "https://pinesy.zx.immo/nightly/repo/refs/heads/app/com.stalepixels.Pinesy/x86_64/nightly",
			"pinesy_core_flatpak_ref_url() gives the ref file on the build's track");
	pinesy_core_destroy(ci_core);
	write_identity(R"({"track": "nightly", "version": "0.1.20261122.1900"})");
	check(updates::read_identity(resources.string()) == updates::Identity{}, "an identity without a kind is no identity");
	write_identity("not json");
	check(updates::read_identity(resources.string()) == updates::Identity{}, "a file that is not JSON is no identity");
	check(updates::read_identity((resources / "missing").string()) == updates::Identity{}, "no file, no identity");

	pinesy_core_set_settings(core, "{}");
	const json::Value fresh = parse(pinesy_core_settings(core));
	check(member(fresh, "updateChecks") && member(fresh, "updateChecks")->boolean() && text_of(fresh, "ignoredBuild").empty(),
			"update checks are on and no build is ignored by default");
}

int run_rules()
{
	pinesy_core *core = make_core();
	test_documents();
	test_window_size();
	test_recent();
	test_updates(core);
	test_paths(core);
	test_catalogue(core);
	test_starting(core);
	test_checking(core);
	pinesy_core_destroy(core);
	return 0;
}

int run_headless()
{
	// headless mode runs MAME with the arguments, drops a
	// leading "--", and exits with MAME's exit code.
	pinesy_core *core = pinesy_core_create(PINESY_TEST_RESOURCES, PINESY_TEST_DATA);
	const char *argv[] = { "--", "tbblue", "-video", "none", "-sound", "none", "-seconds_to_run", "2" };
	int code = pinesy_core_headless(core, 8, argv, nullptr);
	check(code == 0, "a headless run of tbblue with -video none exits with 0: exit code " + std::to_string(code));
	// the run creates the folders MAME writes.
	check(std::filesystem::is_directory(std::string(PINESY_TEST_DATA) + "/cfg") && std::filesystem::is_directory(std::string(PINESY_TEST_DATA) + "/roms"),
			"the headless run created the data folder's folders");

	// under the debugger, MAME stops the machine at its first
	// instruction; without --paused, Pinesy continues it there, so the
	// machine runs and -seconds_to_run ends the run
	const char *debug_argv[] = { "--", "tbblue", "-debug", "-debugger", "none", "-video", "none", "-sound", "none",
			"-seconds_to_run", "2" };
	code = pinesy_core_headless(core, 11, debug_argv, nullptr);
	check(code == 0, "a headless run with -debug and no --paused runs from the start: exit code " + std::to_string(code));
	pinesy_core_destroy(core);
	return 0;
}

// The engine's stderr capture (pinesy_stderr_* in pinesy.h). The
// original stderr is a file in the data folder, so the test can read
// back what was passed on. The capture lasts for the process, so this
// mode runs in a process of its own.
std::string s_heard;              // the listener's pieces, joined
unsigned long long s_heard_total = 0;
bool s_split_piece = false;       // a piece ended inside a UTF-8 character
std::mutex s_heard_lock;

void heard(void *, const char *text, int length, unsigned long long total)
{
	std::lock_guard<std::mutex> guard(s_heard_lock);
	s_heard.append(text, size_t(length));
	s_heard_total = total;
	const unsigned char last = static_cast<unsigned char>(text[length - 1]);
	if (last >= 0xc0)
		s_split_piece = true;
}

void receive_copy(void *context, const char *text)
{
	*static_cast<std::string *>(context) = text;
}

void write_stderr(const std::string &text)
{
	size_t done = 0;
	while (done < text.size())
	{
		const ssize_t n = write(STDERR_FILENO, text.data() + done, text.size() - done);
		if (n <= 0) return;
		done += size_t(n);
	}
}

// Waits up to 10 seconds for the listener to have heard total bytes.
bool wait_heard(unsigned long long total)
{
	for (int i = 0; i < 1000; i++)
	{
		{
			std::lock_guard<std::mutex> guard(s_heard_lock);
			if (s_heard_total >= total) return true;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return false;
}

int run_stderr()
{
	std::string copy = "unchanged";
	check(pinesy_stderr_text(receive_copy, &copy) == 0 && copy.empty(), "before the capture, the kept text is empty");

	std::filesystem::create_directories(PINESY_TEST_DATA);
	const std::string original_path = std::string(PINESY_TEST_DATA) + "/stderr-original.txt";
	const int original = open(original_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (original < 0 || dup2(original, STDERR_FILENO) < 0)
	{
		check(false, "the test can put a file on stderr");
		return 0;
	}
	close(original);

	check(pinesy_stderr_capture() == 1, "the capture starts");
	check(pinesy_stderr_capture() == 1, "a second call finds the capture running");
	pinesy_stderr_listen(heard, nullptr);

	// writes from this thread and another, and a character split
	// across two writes
	std::string expected = "first line\n";
	write_stderr("first line\n");
	std::thread([] { write_stderr("from another thread\n"); }).join();
	expected += "from another thread\n";
	check(wait_heard(expected.size()), "the listener hears text from both threads");
	write_stderr("caf\xc3");
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	write_stderr("\xa9\n");
	expected += "caf\xc3\xa9\n";
	check(wait_heard(expected.size()), "the listener hears the split character");

	unsigned long long total = pinesy_stderr_text(receive_copy, &copy);
	check(copy == expected, "the kept text is everything written");
	check(total == expected.size(), "the total counts every byte: " + std::to_string(total));
	{
		std::lock_guard<std::mutex> guard(s_heard_lock);
		check(s_heard == expected, "the listener's pieces join to everything written");
		check(!s_split_piece, "no piece ends inside a UTF-8 character");
	}

	// a flood: more than the limit, in lines of 100 bytes
	const int lines = PINESY_STDERR_LIMIT / 100 + 2000;
	std::string flood;
	for (int i = 0; i < lines; i++)
	{
		char line[101];
		std::snprintf(line, sizeof(line), "line %07d %086d\n", i, 0);
		flood += line;
	}
	write_stderr(flood);
	expected += flood;
	check(wait_heard(expected.size()), "the listener hears the flood");
	total = pinesy_stderr_text(receive_copy, &copy);
	check(total == expected.size(), "the total counts the dropped text too");
	check(copy.size() <= PINESY_STDERR_LIMIT, "the kept text stays within the limit: " + std::to_string(copy.size()));
	check(copy.size() >= PINESY_STDERR_LIMIT / 2, "the kept text keeps the newest half of the limit at least");
	check(expected.compare(expected.size() - copy.size(), copy.size(), copy) == 0, "the kept text is the newest text");
	check(copy.compare(0, 5, "line ") == 0, "the kept text starts at the start of a line");

	// the original stderr got every byte
	std::string passed;
	for (int i = 0; i < 1000 && passed.size() < expected.size(); i++)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		std::FILE *f = std::fopen(original_path.c_str(), "rb");
		passed.clear();
		if (f)
		{
			char buffer[65536];
			size_t n;
			while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) passed.append(buffer, n);
			std::fclose(f);
		}
	}
	check(passed == expected, "the original stderr gets every byte, unchanged");

	pinesy_stderr_listen(nullptr, nullptr);
	return 0;
}

} // anonymous namespace

int main(int argc, char **argv)
{
	std::string mode = argc > 1 ? argv[1] : "rules";
	if (mode == "rules") run_rules();
	else if (mode == "headless") run_headless();
	else if (mode == "stderr") run_stderr();
	else
	{
		std::fprintf(stderr, "usage: core_tests rules | headless | stderr\n");
		return 2;
	}
	std::printf("%s: %d checks, %d failed\n", mode.c_str(), s_checks, s_failed);
	return s_failed ? 1 : 0;
}

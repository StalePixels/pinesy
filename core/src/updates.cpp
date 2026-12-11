// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  updates.cpp - the build's identity and the rules of the
//  out-of-date notice
//
//  CI writes the identity into build-identity.json in the
//  build's resources folder. A local build has no such file.
//
//============================================================

#include "pinesy_core.hpp"
#include "json.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pinesy::core::updates {

namespace {

// The character types of SUStandardVersionComparator.
enum class Type { number, period, punctuation, whitespace, dash, string };

Type type_of(char c)
{
	const auto u = static_cast<unsigned char>(c);
	if (c == '.') return Type::period;
	if (c == '-') return Type::dash;
	if (std::isdigit(u)) return Type::number;
	if (std::isspace(u)) return Type::whitespace;
	if (std::ispunct(u)) return Type::punctuation;
	return Type::string;
}

Type type_of(const std::string &part)
{
	return part.empty() ? Type::string : type_of(part[0]);
}

// Runs of one character type; each period is a part of its own.
std::vector<std::string> split(std::string_view version)
{
	std::vector<std::string> parts;
	if (version.empty()) return parts;
	std::string part(1, version[0]);
	Type old_type = type_of(version[0]);
	for (std::size_t i = 1; i < version.size(); i++)
	{
		const Type new_type = type_of(version[i]);
		if (old_type != new_type || old_type == Type::period)
		{
			parts.push_back(part);
			part.assign(1, version[i]);
		}
		else
		{
			part += version[i];
		}
		old_type = new_type;
	}
	parts.push_back(part);
	return parts;
}

// The number of number and period parts at the start of a version.
std::size_t leading_numbers(const std::vector<std::string> &parts)
{
	std::size_t n = 0;
	for (const std::string &part : parts)
	{
		const Type t = type_of(part);
		if (t != Type::number && t != Type::period) break;
		n++;
	}
	return n;
}

// Pads the version with fewer leading number parts with ".0" parts, so
// that "1.0" and "1.0.0" are the same version.
void balance(std::vector<std::string> &a, std::vector<std::string> &b)
{
	const std::size_t count_a = leading_numbers(a);
	const std::size_t count_b = leading_numbers(b);
	if (count_a == count_b) return;
	std::vector<std::string> &shorter = count_a < count_b ? a : b;
	const std::vector<std::string> &longer = count_a < count_b ? b : a;
	const std::size_t from = std::min(count_a, count_b);
	const std::size_t to = std::max(count_a, count_b);
	std::vector<std::string> padding;
	for (std::size_t i = from; i < to; i++)
		padding.push_back(type_of(longer[i]) == Type::period ? "." : "0");
	shorter.insert(shorter.begin() + std::ptrdiff_t(from), padding.begin(), padding.end());
}

// A key's value in a group of a key file; empty when it has none.
std::string key_file_value(std::string_view text, std::string_view group, std::string_view key)
{
	auto trim = [](std::string_view s) {
		const auto first = s.find_first_not_of(" \t\r");
		if (first == std::string_view::npos) return std::string_view();
		return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
	};
	bool in_group = false;
	std::size_t start = 0;
	while (start < text.size())
	{
		std::size_t end = text.find('\n', start);
		if (end == std::string_view::npos) end = text.size();
		const std::string_view line = trim(text.substr(start, end - start));
		start = end + 1;
		if (line.starts_with('['))
		{
			in_group = line == "[" + std::string(group) + "]";
			continue;
		}
		const std::size_t equals = line.find('=');
		if (in_group && equals != std::string_view::npos && trim(line.substr(0, equals)) == key)
			return std::string(trim(line.substr(equals + 1)));
	}
	return {};
}

// True for an OSTree commit checksum: 64 lowercase hexadecimal digits.
bool is_commit(std::string_view text)
{
	if (text.size() != 64) return false;
	for (char c : text)
		if (!std::isdigit(static_cast<unsigned char>(c)) && (c < 'a' || c > 'f')) return false;
	return true;
}

long long number_of(const std::string &part)
{
	return std::strtoll(part.c_str(), nullptr, 10);
}

} // anonymous namespace

Identity read_identity(const std::string &resources_folder)
{
	std::ifstream in(std::filesystem::path(resources_folder) / identity_file, std::ios::binary);
	if (!in) return {};
	std::stringstream text;
	text << in.rdbuf();
	try
	{
		const json::Value root = json::parse(text.str());
		auto member = [&](const char *key) {
			const json::Value *v = root.find(key);
			return v ? v->string() : std::string();
		};
		Identity identity{ member("track"), member("version"), member("kind") };
		return identity.ci_build() ? identity : Identity{};
	}
	catch (const json::Error &)
	{
		return {};
	}
}

int compare_versions(std::string_view version_a, std::string_view version_b)
{
	std::vector<std::string> a = split(version_a);
	std::vector<std::string> b = split(version_b);
	balance(a, b);

	const std::size_t n = std::min(a.size(), b.size());
	for (std::size_t i = 0; i < n; i++)
	{
		const Type type_a = type_of(a[i]);
		const Type type_b = type_of(b[i]);
		if (type_a == type_b)
		{
			if (type_a == Type::number)
			{
				const long long value_a = number_of(a[i]);
				const long long value_b = number_of(b[i]);
				if (value_a != value_b) return value_a > value_b ? 1 : -1;
			}
			else if (type_a == Type::string)
			{
				const int result = a[i].compare(b[i]);
				if (result != 0) return result > 0 ? 1 : -1;
			}
		}
		else if (type_a != Type::string && type_b == Type::string)
		{
			return 1;
		}
		else if (type_a == Type::string && type_b != Type::string)
		{
			return -1;
		}
		else
		{
			return type_a == Type::number ? 1 : -1;
		}
	}

	if (a.size() != b.size())
	{
		// The longer version's next part decides: a string makes it
		// older (1.0 is newer than 1.0b1), anything else newer.
		const bool a_longer = a.size() > b.size();
		const Type missing = type_of(a_longer ? a[n] : b[n]);
		const int longer_wins = a_longer ? 1 : -1;
		return missing == Type::string ? -longer_wins : longer_wins;
	}
	return 0;
}

bool checks(const Identity &identity, const Settings &settings)
{
	return identity.ci_build() && settings.update_checks;
}

bool notice(const Identity &identity, const Settings &settings, const std::string &build, bool newer_known)
{
	if (!checks(identity, settings) || build.empty() || build == settings.ignored_build) return false;
	return newer_known || compare_versions(build, identity.version) > 0;
}

Settings after_choice(Settings settings, Choice choice, const std::string &build)
{
	switch (choice)
	{
	case Choice::never_remind: settings.update_checks = false; break;
	case Choice::ignore_build: settings.ignored_build = build; break;
	case Choice::update: break;
	}
	return settings;
}

Texts texts(const Identity &identity, const std::string &build, bool newer_known)
{
	Texts t;
	t.title = "Pi/Ne-Sy is out of date";
	t.message = newer_known ? "A newer build of Pi/Ne-Sy is available. You have " + identity.version + "."
	                        : "Pi/Ne-Sy " + build + " is available. You have " + identity.version + ".";
	t.never_remind = "Never Remind Again";
	t.ignore_build = "Never Remind for This Version";
	t.update = "Update";
	t.package_manager = "Update Pi/Ne-Sy with your system's package manager.";
	t.new_permissions = "This update needs new permissions. Update Pi/Ne-Sy with your system's software tools.";
	t.failed = "The update failed.";
	return t;
}

std::string track_url(const Identity &identity)
{
	return std::string(server) + "/" + identity.track + "/";
}

std::string appcast_url(const Identity &identity)
{
	// WinSparkle reads the same appcast format as Sparkle
	return track_url(identity) + (identity.kind == "windows" ? "windows" : "macos") + "/appcast.xml";
}

std::string debian_architecture()
{
#if defined(__x86_64__)
	return "amd64";
#elif defined(__aarch64__)
	return "arm64";
#else
	return "";
#endif
}

std::string apt_packages_url(const Identity &identity, const std::string &architecture)
{
	return track_url(identity) + "dists/sid/main/binary-" + architecture + "/Packages";
}

std::string apt_newest_version(std::string_view packages, std::string_view package)
{
	// Paragraphs of "Field: value" lines, separated by empty lines.
	std::string newest;
	std::string name, version;
	auto finish = [&]() {
		if (name == package && !version.empty() && (newest.empty() || compare_versions(version, newest) > 0))
			newest = version;
		name.clear();
		version.clear();
	};
	std::size_t start = 0;
	while (start <= packages.size())
	{
		std::size_t end = packages.find('\n', start);
		if (end == std::string_view::npos) end = packages.size();
		std::string_view line = packages.substr(start, end - start);
		if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
		if (line.empty())
			finish();
		else if (line.starts_with("Package:"))
			name = std::string(line.substr(8));
		else if (line.starts_with("Version:"))
			version = std::string(line.substr(8));
		auto trim = [](std::string &s) {
			const auto first = s.find_first_not_of(" \t");
			s = first == std::string::npos ? std::string() : s.substr(first, s.find_last_not_of(" \t") - first + 1);
		};
		trim(name);
		trim(version);
		start = end + 1;
	}
	finish();
	return newest;
}

std::string flatpak_ref_url(const Identity &identity, std::string_view flatpak_info)
{
	const std::string name = key_file_value(flatpak_info, "Application", "name");
	const std::string arch = key_file_value(flatpak_info, "Instance", "arch");
	const std::string branch = key_file_value(flatpak_info, "Instance", "branch");
	if (!identity.ci_build() || name.empty() || arch.empty() || branch.empty()) return {};
	return track_url(identity) + "repo/refs/heads/app/" + name + "/" + arch + "/" + branch;
}

std::string flatpak_newer_commit(std::string_view flatpak_info, std::string_view ref)
{
	while (!ref.empty() && std::isspace(static_cast<unsigned char>(ref.back()))) ref.remove_suffix(1);
	if (!is_commit(ref) || ref == key_file_value(flatpak_info, "Instance", "app-commit")) return {};
	return std::string(ref);
}

} // namespace pinesy::core::updates

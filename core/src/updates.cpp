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
#include <utility>
#include <vector>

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

//------------------------------------------------------------
//  Reading an appcast
//
//  An appcast is RSS with Sparkle's namespace. The reader takes
//  only what the appcast needs: elements, attributes, text and
//  the namespace declarations. Comments, processing
//  instructions and the document type are skipped, and CDATA
//  is text.
//------------------------------------------------------------

constexpr std::string_view sparkle_namespace = "http://www.andymatuschak.org/xml-namespaces/sparkle";

// Text with XML's references replaced: the five named entities and
// character references.
std::string unescape(std::string_view text)
{
	std::string out;
	std::size_t i = 0;
	while (i < text.size())
	{
		const std::size_t amp = text.find('&', i);
		if (amp == std::string_view::npos)
		{
			out += text.substr(i);
			break;
		}
		out += text.substr(i, amp - i);
		const std::size_t semi = text.find(';', amp);
		if (semi == std::string_view::npos)
		{
			out += text.substr(amp);
			break;
		}
		const std::string_view name = text.substr(amp + 1, semi - amp - 1);
		if (name == "amp") out += '&';
		else if (name == "lt") out += '<';
		else if (name == "gt") out += '>';
		else if (name == "quot") out += '"';
		else if (name == "apos") out += '\'';
		else if (name.size() > 1 && name[0] == '#')
		{
			const bool hex = name[1] == 'x' || name[1] == 'X';
			const std::string digits(name.substr(hex ? 2 : 1));
			const unsigned long code = std::strtoul(digits.c_str(), nullptr, hex ? 16 : 10);
			// UTF-8
			if (code < 0x80) out += char(code);
			else if (code < 0x800)
			{
				out += char(0xc0 | (code >> 6));
				out += char(0x80 | (code & 0x3f));
			}
			else if (code < 0x10000)
			{
				out += char(0xe0 | (code >> 12));
				out += char(0x80 | ((code >> 6) & 0x3f));
				out += char(0x80 | (code & 0x3f));
			}
			else
			{
				out += char(0xf0 | (code >> 18));
				out += char(0x80 | ((code >> 12) & 0x3f));
				out += char(0x80 | ((code >> 6) & 0x3f));
				out += char(0x80 | (code & 0x3f));
			}
		}
		else
		{
			out += text.substr(amp, semi - amp + 1);
		}
		i = semi + 1;
	}
	return out;
}

struct Attribute
{
	std::string name;    // as written, with its prefix
	std::string value;   // with references replaced
};

// The attributes in the inside of a start tag, after its name.
std::vector<Attribute> attributes_of(std::string_view tag)
{
	std::vector<Attribute> list;
	std::size_t i = 0;
	while (i < tag.size())
	{
		while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) i++;
		const std::size_t name_start = i;
		while (i < tag.size() && tag[i] != '=' && !std::isspace(static_cast<unsigned char>(tag[i]))) i++;
		const std::string_view name = tag.substr(name_start, i - name_start);
		while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) i++;
		if (name.empty() || i >= tag.size() || tag[i] != '=') break;
		i++;
		while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) i++;
		if (i >= tag.size() || (tag[i] != '"' && tag[i] != '\'')) break;
		const char quote = tag[i++];
		const std::size_t end = tag.find(quote, i);
		if (end == std::string_view::npos) break;
		list.push_back({ std::string(name), unescape(tag.substr(i, end - i)) });
		i = end + 1;
	}
	return list;
}

// An element of the appcast, as the reader meets it.
struct Element
{
	std::string name;                   // as written, with its prefix
	std::vector<Attribute> attributes;
	std::vector<std::pair<std::string, std::string>> namespaces;   // prefix, URI ("" for the default)
	std::string text;
};

// The namespace URI of a prefix, from the innermost declaration.
std::string_view namespace_of(const std::vector<Element> &open, std::string_view prefix)
{
	for (auto e = open.rbegin(); e != open.rend(); ++e)
		for (const auto &[declared, uri] : e->namespaces)
			if (declared == prefix) return uri;
	return {};
}

// True when a qualified name (element or attribute) is local in the
// Sparkle namespace.
bool is_sparkle(const std::vector<Element> &open, std::string_view qualified, std::string_view local)
{
	const std::size_t colon = qualified.find(':');
	if (colon == std::string_view::npos || qualified.substr(colon + 1) != local) return false;
	return namespace_of(open, qualified.substr(0, colon)) == sparkle_namespace;
}

// A Sparkle attribute of an element; empty when it has none.
std::string sparkle_attribute(const std::vector<Element> &open, const Element &element, std::string_view local)
{
	for (const Attribute &a : element.attributes)
		if (is_sparkle(open, a.name, local)) return a.value;
	return {};
}

// The attribute of an element with no prefix; empty when it has none.
std::string plain_attribute(const Element &element, std::string_view name)
{
	for (const Attribute &a : element.attributes)
		if (a.name == name) return a.value;
	return {};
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
	// the same format for both: Sparkle's
	return track_url(identity) + (identity.kind == "windows" ? "windows" : "macos") + "/appcast.xml";
}

AppcastItem appcast_newest(std::string_view appcast, std::string_view system_version)
{
	AppcastItem newest;
	AppcastItem item;      // the item being read
	std::string minimum;   // its sparkle:minimumSystemVersion
	std::vector<Element> open;

	auto start_element = [&](Element element) {
		for (const Attribute &a : element.attributes)
		{
			if (a.name == "xmlns") element.namespaces.emplace_back("", a.value);
			else if (a.name.starts_with("xmlns:")) element.namespaces.emplace_back(a.name.substr(6), a.value);
		}
		open.push_back(std::move(element));
		const Element &e = open.back();
		if (e.name == "item")
		{
			item = {};
			minimum.clear();
		}
		else if (e.name == "enclosure")
		{
			item.url = plain_attribute(e, "url");
			item.length = std::strtoull(plain_attribute(e, "length").c_str(), nullptr, 10);
			item.signature = sparkle_attribute(open, e, "edSignature");
			// an older appcast puts the version on the enclosure
			if (item.version.empty()) item.version = sparkle_attribute(open, e, "version");
		}
	};
	auto end_element = [&]() {
		if (open.empty()) return;
		const Element &e = open.back();
		auto trimmed = [](const std::string &s) {
			const auto first = s.find_first_not_of(" \t\r\n");
			return first == std::string::npos ? std::string() : s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
		};
		if (is_sparkle(open, e.name, "version"))
			item.version = trimmed(e.text);
		else if (is_sparkle(open, e.name, "minimumSystemVersion"))
			minimum = trimmed(e.text);
		else if (e.name == "item")
		{
			const bool runs = minimum.empty() || system_version.empty() || compare_versions(minimum, system_version) <= 0;
			if (runs && !item.version.empty() && !item.url.empty() && !item.signature.empty()
				&& (newest.version.empty() || compare_versions(item.version, newest.version) > 0))
				newest = item;
		}
		open.pop_back();
	};

	std::size_t i = 0;
	while (i < appcast.size())
	{
		const std::size_t lt = appcast.find('<', i);
		const std::string_view text = appcast.substr(i, lt == std::string_view::npos ? std::string_view::npos : lt - i);
		if (!open.empty()) open.back().text += unescape(text);
		if (lt == std::string_view::npos) break;
		const std::string_view rest = appcast.substr(lt);
		std::size_t end;
		if (rest.starts_with("<!--"))
		{
			end = appcast.find("-->", lt);
			i = end == std::string_view::npos ? appcast.size() : end + 3;
		}
		else if (rest.starts_with("<![CDATA["))
		{
			end = appcast.find("]]>", lt);
			const std::size_t from = lt + 9;
			if (!open.empty()) open.back().text += appcast.substr(from, end == std::string_view::npos ? std::string_view::npos : end - from);
			i = end == std::string_view::npos ? appcast.size() : end + 3;
		}
		else if (rest.starts_with("<?"))
		{
			end = appcast.find("?>", lt);
			i = end == std::string_view::npos ? appcast.size() : end + 2;
		}
		else if (rest.starts_with("<!"))
		{
			// the document type; an internal subset is not read
			end = appcast.find('>', lt);
			i = end == std::string_view::npos ? appcast.size() : end + 1;
		}
		else if (rest.starts_with("</"))
		{
			end = appcast.find('>', lt);
			end_element();
			i = end == std::string_view::npos ? appcast.size() : end + 1;
		}
		else
		{
			// a start tag: the end is the first '>' outside quotes
			char quote = 0;
			end = lt + 1;
			while (end < appcast.size() && (quote || appcast[end] != '>'))
			{
				if (quote && appcast[end] == quote) quote = 0;
				else if (!quote && (appcast[end] == '"' || appcast[end] == '\'')) quote = appcast[end];
				end++;
			}
			if (end >= appcast.size()) break;
			std::string_view inside = appcast.substr(lt + 1, end - lt - 1);
			const bool empty = inside.ends_with('/');
			if (empty) inside.remove_suffix(1);
			std::size_t name_end = 0;
			while (name_end < inside.size() && !std::isspace(static_cast<unsigned char>(inside[name_end]))) name_end++;
			start_element({ std::string(inside.substr(0, name_end)), attributes_of(inside.substr(name_end)), {}, {} });
			if (empty) end_element();
			i = end + 1;
		}
	}
	return newest;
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

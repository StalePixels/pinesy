// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy_lua.cpp - pinesy-lua, the Lua channel's client
//
//  pinesy-lua [--json] <address> [<file> | - | -e <chunk>]
//
//  Sends one Lua chunk to a Pinesy machine's Lua channel
//  (docs/lua-channel.md) and prints the reply. The address is a
//  port number on the loopback address, or the path of a Unix
//  domain socket. The chunk is a file, standard input ("-", or
//  nothing), or the text after -e.
//
//  Without --json it prints what the chunk printed, then each
//  return value on a line of its own (a string as it is, any
//  other value as JSON), and the error on stderr. With --json it
//  prints the reply as it came. The exit code is 0 when the chunk
//  ran, 1 when it failed, 2 when there is no channel at the
//  address or the reply is not one, and 64 for a bad command line.
//
//============================================================

#include "json.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <variant>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#include <fcntl.h>
#include <io.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace json = pinesy::core::json;

namespace {

#if defined(_WIN32)
using socket_t = SOCKET;
constexpr socket_t no_socket = INVALID_SOCKET;
void close_socket(socket_t s) { closesocket(s); }
#else
using socket_t = int;
constexpr socket_t no_socket = -1;
void close_socket(socket_t s) { ::close(s); }
#endif

int usage()
{
	std::fputs("usage: pinesy-lua [--json] <address> [<file> | - | -e <chunk>]\n"
			"  <address>  the Lua channel: a port number, or the path of a socket\n"
			"  <file>     the Lua chunk to run; - or nothing reads standard input\n"
			"  -e <chunk> the Lua chunk to run, as text\n"
			"  --json     print the reply as it came\n", stderr);
	return 64;
}

bool is_port(const std::string &address)
{
	if (address.empty() || address.size() > 5 || address.find_first_not_of("0123456789") != std::string::npos)
		return false;
	const int port = std::stoi(address);
	return port >= 1 && port <= 65535;
}

socket_t connect_to(const std::string &address)
{
	socket_t s = no_socket;
	if (is_port(address))
	{
		s = ::socket(AF_INET, SOCK_STREAM, 0);
		if (s == no_socket) return s;
		sockaddr_in sa;
		std::memset(&sa, 0, sizeof(sa));
		sa.sin_family = AF_INET;
		sa.sin_port = htons(std::stoi(address));
		sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (::connect(s, reinterpret_cast<const sockaddr *>(&sa), sizeof(sa)) != 0)
		{
			close_socket(s);
			return no_socket;
		}
		int on = 1;
		::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&on), sizeof(on));
	}
	else
	{
		sockaddr_un sa;
		std::memset(&sa, 0, sizeof(sa));
		sa.sun_family = AF_UNIX;
		if (address.size() >= sizeof(sa.sun_path)) return no_socket;
		std::memcpy(sa.sun_path, address.c_str(), address.size());
		s = ::socket(AF_UNIX, SOCK_STREAM, 0);
		if (s == no_socket) return s;
		if (::connect(s, reinterpret_cast<const sockaddr *>(&sa), sizeof(sa)) != 0)
		{
			close_socket(s);
			return no_socket;
		}
	}
	return s;
}

bool send_all(socket_t s, const std::string &data)
{
	size_t sent = 0;
	while (sent < data.size())
	{
		const auto n = ::send(s, data.data() + sent, int(data.size() - sent), 0);
		if (n <= 0) return false;
		sent += size_t(n);
	}
	return true;
}

// The reply: its length and a newline, then that many bytes
bool receive_reply(socket_t s, std::string &reply)
{
	std::string in;
	char buffer[16384];
	size_t newline = std::string::npos;
	unsigned long long length = 0;
	for (;;)
	{
		if (newline == std::string::npos)
		{
			newline = in.find('\n');
			if (newline != std::string::npos)
			{
				const std::string header = in.substr(0, newline);
				if (header.empty() || header.find_first_not_of("0123456789") != std::string::npos)
					return false;
				length = std::stoull(header);
			}
			else if (in.size() > 20)
			{
				return false;
			}
		}
		if (newline != std::string::npos && in.size() - newline - 1 >= length)
		{
			reply = in.substr(newline + 1, size_t(length));
			return true;
		}
		const auto n = ::recv(s, buffer, sizeof(buffer), 0);
		if (n <= 0) return false;
		in.append(buffer, size_t(n));
	}
}

} // anonymous namespace

int main(int argc, char *argv[])
{
	bool raw = false;
	int first = 1;
	if (first < argc && std::strcmp(argv[first], "--json") == 0)
	{
		raw = true;
		first++;
	}
	if (first >= argc) return usage();
	const std::string address = argv[first++];

	std::string chunk;
	if (first < argc && std::strcmp(argv[first], "-e") == 0)
	{
		if (first + 2 != argc) return usage();
		chunk = argv[first + 1];
	}
	else if (first == argc || (first + 1 == argc && std::strcmp(argv[first], "-") == 0))
	{
#if defined(_WIN32)
		_setmode(_fileno(stdin), _O_BINARY);
#endif
		chunk.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
	}
	else if (first + 1 == argc)
	{
		std::ifstream file(argv[first], std::ios::binary);
		if (!file)
		{
			std::fprintf(stderr, "pinesy-lua: cannot read %s\n", argv[first]);
			return 64;
		}
		std::ostringstream text;
		text << file.rdbuf();
		chunk = text.str();
	}
	else
	{
		return usage();
	}

#if defined(_WIN32)
	WSADATA data;
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
	{
		std::fputs("pinesy-lua: cannot start Winsock\n", stderr);
		return 2;
	}
	_setmode(_fileno(stdout), _O_BINARY);
#endif

	const socket_t s = connect_to(address);
	if (s == no_socket)
	{
		std::fprintf(stderr, "pinesy-lua: no Lua channel at %s\n", address.c_str());
		return 2;
	}
	std::string reply;
	const bool ok = send_all(s, std::to_string(chunk.size()) + "\n" + chunk) && receive_reply(s, reply);
	close_socket(s);
	if (!ok)
	{
		std::fprintf(stderr, "pinesy-lua: the channel at %s closed without a reply\n", address.c_str());
		return 2;
	}

	json::Value value;
	try
	{
		value = json::parse(reply);
		value.object();
	}
	catch (const json::Error &)
	{
		std::fprintf(stderr, "pinesy-lua: the reply is not JSON: %s\n", reply.c_str());
		return 2;
	}
	const json::Value *ran = value.find("ok");
	const bool succeeded = ran && !ran->is_null() && ran->boolean();

	if (raw)
	{
		std::fwrite(reply.data(), 1, reply.size(), stdout);
		std::fputc('\n', stdout);
		return succeeded ? 0 : 1;
	}

	try
	{
		if (const json::Value *output = value.find("output"); output && !output->is_null())
			std::fwrite(output->string().data(), 1, output->string().size(), stdout);
		if (const json::Value *results = value.find("results"); results && results->is_array())
		{
			for (const json::Value &result : results->array())
			{
				const std::string text = std::holds_alternative<std::string>(result.data) ? result.string() : json::write(result);
				std::fwrite(text.data(), 1, text.size(), stdout);
				std::fputc('\n', stdout);
			}
		}
		if (const json::Value *error = value.find("error"); error && !error->is_null())
			std::fprintf(stderr, "%s\n", error->string().c_str());
	}
	catch (const json::Error &)
	{
		std::fprintf(stderr, "pinesy-lua: the reply is not a Lua channel reply: %s\n", reply.c_str());
		return 2;
	}
	std::fflush(stdout);
	return succeeded ? 0 : 1;
}

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  luachannel.cpp - the Lua channel's sockets
//
//  The Lua channel lets a local program run Lua chunks on MAME's
//  own Lua state while a machine runs (pinesy_set_lua_channel in
//  pinesy.h; docs/lua-channel.md has the wire format). This file is
//  the transport only: a listening socket on the loopback address
//  or a Unix domain socket, its connections, and the framing of
//  requests and replies. It never blocks and has no thread of its
//  own. The Pinesy plugin (../../plugins/pinesy) polls it from
//  MAME's periodic Lua callback, which MAME calls each frame and in
//  the debugger's wait loop, so chunks run at those points, on the
//  main thread, also while the debugger has the machine stopped.
//
//  Lua sees the table _pinesy_channel:
//    poll()          -> array of { id = n, chunk = "..." }: the
//                       requests that came in, at most one waiting
//                       per connection
//    reply(id, text) -> sends text as the reply to request id
//    address()       -> the address listened on, or nil
//
//============================================================

#include "pinesy.h"

// MAME headers
#include "emu.h"
#include "main.h"
#include "mame.h"
#include "luaengine.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#else
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif


namespace {

#if defined(_WIN32)
using socket_t = SOCKET;
constexpr socket_t no_socket = INVALID_SOCKET;
void close_socket(socket_t s) { closesocket(s); }
bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
bool set_nonblocking(socket_t s) { u_long on = 1; return ioctlsocket(s, FIONBIO, &on) == 0; }
std::string last_error() { return "Winsock error " + std::to_string(WSAGetLastError()); }
#else
using socket_t = int;
constexpr socket_t no_socket = -1;
void close_socket(socket_t s) { ::close(s); }
bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }
bool set_nonblocking(socket_t s) { const int flags = fcntl(s, F_GETFL, 0); return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0; }
std::string last_error() { return std::strerror(errno); }
#endif

#if defined(__linux__)
constexpr int send_flags = MSG_NOSIGNAL;
#else
constexpr int send_flags = 0;
#endif

// A request's header is its length in decimal and a newline; a longer
// header is not a header
constexpr size_t max_header = 20;

// A connection: what came in and has not made a request yet, what waits
// to go out, and whether a request of it waits for its reply. A
// connection's requests run one at a time, in order.
struct connection
{
	socket_t sock = no_socket;
	std::string in;
	std::string out;
	int waiting = 0;            // the id of the request without a reply; 0 for none
	bool ended = false;         // the client sent all it will send
	bool broken = false;        // the socket failed; nothing more goes out
};

// The address asked for (pinesy_set_lua_channel); empty for none
std::mutex s_mutex;
std::string s_requested;

// What is open
std::string s_address;            // the address listened on; empty when closed
std::string s_unix_path;          // the Unix socket's file, removed at close
socket_t s_listener = no_socket;
std::vector<std::unique_ptr<connection>> s_connections;
int s_next_id = 1;

#if defined(_WIN32)
bool s_winsock = false;
#endif

void close_all()
{
	for (auto &c : s_connections)
		close_socket(c->sock);
	s_connections.clear();
	if (s_listener != no_socket)
		close_socket(s_listener);
	s_listener = no_socket;
	if (!s_unix_path.empty())
		std::remove(s_unix_path.c_str());
	s_unix_path.clear();
	s_address.clear();
}

// A port number from 1 to 65535, or -1 when the address is a path
int port_of(const std::string &address)
{
	if (address.empty() || address.size() > 5 || address.find_first_not_of("0123456789") != std::string::npos)
		return -1;
	const int port = std::stoi(address);
	return (port >= 1 && port <= 65535) ? port : -1;
}

// Opens the listening socket for an address: a port on the loopback
// address, or a Unix domain socket at a path. Prints why it cannot.
void open_listener(const std::string &address)
{
#if defined(_WIN32)
	if (!s_winsock)
	{
		WSADATA data;
		if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
		{
			osd_printf_error("Lua channel: cannot start Winsock\n");
			return;
		}
		s_winsock = true;
	}
#endif
	const int port = port_of(address);
	socket_t s = no_socket;
	if (port > 0)
	{
		s = ::socket(AF_INET, SOCK_STREAM, 0);
		if (s == no_socket)
		{
			osd_printf_error("Lua channel: cannot make a socket: %s\n", last_error());
			return;
		}
		int on = 1;
#if !defined(_WIN32)
		// a port that a closed channel still holds can be listened on again
		::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&on), sizeof(on));
#endif
		::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&on), sizeof(on));
		sockaddr_in sa;
		std::memset(&sa, 0, sizeof(sa));
		sa.sin_family = AF_INET;
		sa.sin_port = htons(port);
		sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (::bind(s, reinterpret_cast<const sockaddr *>(&sa), sizeof(sa)) != 0)
		{
			osd_printf_error("Lua channel: cannot listen on port %d: %s\n", port, last_error());
			close_socket(s);
			return;
		}
	}
	else
	{
		sockaddr_un sa;
		std::memset(&sa, 0, sizeof(sa));
		sa.sun_family = AF_UNIX;
		if (address.size() >= sizeof(sa.sun_path))
		{
			osd_printf_error("Lua channel: the socket path is longer than %d bytes: %s\n", int(sizeof(sa.sun_path) - 1), address);
			return;
		}
		std::memcpy(sa.sun_path, address.c_str(), address.size());
#if !defined(_WIN32)
		// a socket file left by a run that ended without closing it
		struct stat st;
		if (::stat(address.c_str(), &st) == 0 && S_ISSOCK(st.st_mode))
			::unlink(address.c_str());
#endif
		s = ::socket(AF_UNIX, SOCK_STREAM, 0);
		if (s == no_socket)
		{
			osd_printf_error("Lua channel: cannot make a socket: %s\n", last_error());
			return;
		}
		if (::bind(s, reinterpret_cast<const sockaddr *>(&sa), sizeof(sa)) != 0)
		{
			osd_printf_error("Lua channel: cannot listen at %s: %s\n", address, last_error());
			close_socket(s);
			return;
		}
		s_unix_path = address;
	}
	if (::listen(s, 8) != 0 || !set_nonblocking(s))
	{
		osd_printf_error("Lua channel: cannot listen at %s: %s\n", address, last_error());
		close_socket(s);
		if (!s_unix_path.empty())
			std::remove(s_unix_path.c_str());
		s_unix_path.clear();
		return;
	}
	s_listener = s;
	s_address = address;
	osd_printf_verbose("Lua channel: listening at %s\n", address);
}

// Opens or closes the channel to match what was asked for
void follow_request()
{
	std::string requested;
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		requested = s_requested;
	}
	if (requested == s_address)
		return;
	close_all();
	if (!requested.empty())
	{
		open_listener(requested);
		// a failed address is not tried again until another is asked for
		if (s_address.empty())
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			if (s_requested == requested)
				s_requested.clear();
		}
	}
}

void accept_all()
{
	if (s_listener == no_socket)
		return;
	for (;;)
	{
		const socket_t s = ::accept(s_listener, nullptr, nullptr);
		if (s == no_socket)
			return;
		if (!set_nonblocking(s))
		{
			close_socket(s);
			continue;
		}
#if defined(__APPLE__)
		int on = 1;
		::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
		auto c = std::make_unique<connection>();
		c->sock = s;
		s_connections.push_back(std::move(c));
	}
}

void read_all(connection &c)
{
	char buffer[16384];
	while (!c.ended && !c.broken)
	{
		const auto n = ::recv(c.sock, buffer, sizeof(buffer), 0);
		if (n > 0)
			c.in.append(buffer, size_t(n));
		else if (n == 0)
			c.ended = true;
		else if (!would_block())
			c.broken = true;
		else
			return;
	}
}

void write_all(connection &c)
{
	while (!c.out.empty() && !c.broken)
	{
		const auto n = ::send(c.sock, c.out.data(), int(c.out.size()), send_flags);
		if (n > 0)
			c.out.erase(0, size_t(n));
		else if (n < 0 && would_block())
			return;
		else
			c.broken = true;
	}
}

// The text of a reply that tells the client its request was not one
std::string protocol_error(const std::string &why)
{
	std::string text = "{\"ok\":false,\"output\":\"\",\"results\":[],\"error\":\"";
	text += why;
	text += "\"}";
	return text;
}

void queue_reply(connection &c, const std::string &text)
{
	c.out += std::to_string(text.size());
	c.out += '\n';
	c.out += text;
}

// The next request in a connection's input, when one has come in full
// and none of the connection's waits for its reply
bool take_request(connection &c, std::string &chunk)
{
	if (c.waiting || c.broken)
		return false;
	const size_t newline = c.in.find('\n');
	if (newline == std::string::npos)
	{
		if (c.in.size() > max_header)
		{
			queue_reply(c, protocol_error("a request starts with its length in bytes and a newline"));
			c.in.clear();
			c.ended = true;
		}
		return false;
	}
	std::string header = c.in.substr(0, newline);
	if (!header.empty() && header.back() == '\r')
		header.pop_back();
	if (header.empty() || header.size() > max_header || header.find_first_not_of("0123456789") != std::string::npos)
	{
		queue_reply(c, protocol_error("a request starts with its length in bytes and a newline"));
		c.in.clear();
		c.ended = true;
		return false;
	}
	const unsigned long long length = std::stoull(header);
	if (c.in.size() - newline - 1 < length)
		return false;
	chunk = c.in.substr(newline + 1, size_t(length));
	c.in.erase(0, newline + 1 + size_t(length));
	return true;
}

sol::table poll(sol::this_state s)
{
	sol::state_view lua(s);
	sol::table requests = lua.create_table();

	follow_request();
	accept_all();

	int index = 1;
	for (auto &c : s_connections)
	{
		read_all(*c);
		std::string chunk;
		if (take_request(*c, chunk))
		{
			c->waiting = s_next_id++;
			sol::table request = lua.create_table();
			request["id"] = c->waiting;
			request["chunk"] = chunk;
			requests[index++] = request;
		}
		write_all(*c);
	}

	// a connection ends when its client has sent all it will and has
	// every reply, or when its socket fails
	for (auto it = s_connections.begin(); it != s_connections.end(); )
	{
		connection &c = **it;
		const bool done = c.broken || (c.ended && !c.waiting && c.out.empty() && c.in.find('\n') == std::string::npos);
		if (done)
		{
			close_socket(c.sock);
			it = s_connections.erase(it);
		}
		else
		{
			++it;
		}
	}
	return requests;
}

void reply(int id, const std::string &text)
{
	for (auto &c : s_connections)
	{
		if (c->waiting == id)
		{
			c->waiting = 0;
			queue_reply(*c, text);
			write_all(*c);
			return;
		}
	}
}

sol::object address(sol::this_state s)
{
	if (s_address.empty())
		return sol::lua_nil;
	return sol::make_object(s, s_address);
}

} // anonymous namespace


//============================================================
//  pinesy_set_lua_channel
//============================================================

extern "C" void pinesy_set_lua_channel(const char *address)
{
	std::lock_guard<std::mutex> lock(s_mutex);
	s_requested = address ? address : "";
}

extern "C" int pinesy_lua_channel_valid(const char *address)
{
	if (address == nullptr || *address == '\0')
		return 0;
	const std::string text(address);
	if (port_of(text) > 0)
		return 1;
	// a path, which a Unix domain socket's address can hold
	if (text.find_first_not_of("0123456789") == std::string::npos)
		return 0;
	return text.size() < sizeof(sockaddr_un{}.sun_path) ? 1 : 0;
}


//============================================================
//  for the OSD
//============================================================

// Gives the running machine's Lua state the channel's table. The OSD
// calls it as each machine starts.
void pinesy_lua_channel_attach()
{
	sol::state_view &lua = mame_machine_manager::instance()->lua()->sol();
	sol::table channel = lua.create_table();
	channel.set_function("poll", &poll);
	channel.set_function("reply", &reply);
	channel.set_function("address", &address);
	lua["_pinesy_channel"] = channel;
}

// True while the channel listens.
bool pinesy_lua_channel_listening()
{
	return !s_address.empty();
}

// Closes the channel's sockets when a run ends. The address asked for
// stays, for the next run.
void pinesy_lua_channel_end_run()
{
	close_all();
}

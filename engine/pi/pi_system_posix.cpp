// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_system_posix.cpp - the system's part of the link to
//  pinesy-pi, on macOS and Linux (pi_system.h)
//
//  The child gets its links and the shared memory as the file
//  descriptors pi_link.h numbers. The links are socket pairs.
//
//============================================================

#include "pi_system.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <thread>

#include <dlfcn.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;


namespace {

#if defined(MSG_NOSIGNAL)
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0; // SO_NOSIGPIPE is set on the socket
#endif

pi_shared *s_shared = nullptr;
int s_shared_fd = -1;

pid_t s_pid = -1;
int s_uart = -1;
int s_control = -1;


bool set_cloexec(int fd)
{
	return ::fcntl(fd, F_SETFD, ::fcntl(fd, F_GETFD) | FD_CLOEXEC) == 0;
}

void set_nosigpipe(int fd)
{
#if defined(SO_NOSIGPIPE)
	int const one = 1;
	::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#else
	(void)fd;
#endif
}

// A socket pair whose ends are closed in programs this process starts
bool socket_pair(int fds[2])
{
#if defined(SOCK_CLOEXEC)
	return ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0;
#else
	if (::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0)
		return false;
	set_cloexec(fds[0]);
	set_cloexec(fds[1]);
	return true;
#endif
}

void close_fd(int &fd)
{
	if (fd >= 0)
		::close(fd);
	fd = -1;
}

} // anonymous namespace


namespace pi_system {

// anonymous, so nothing is left behind when the process ends
pi_shared *shared_memory(std::string &error)
{
	if (s_shared)
		return s_shared;

	char name[32];
	std::snprintf(name, sizeof(name), "/pinesy-pi.%d", int(::getpid()));
	::shm_unlink(name);
	int const fd = ::shm_open(name, O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
	if (fd < 0)
	{
		error = std::strerror(errno);
		return nullptr;
	}
	::shm_unlink(name);
	set_cloexec(fd);
	if (::ftruncate(fd, sizeof(pi_shared)) != 0)
	{
		error = std::strerror(errno);
		::close(fd);
		return nullptr;
	}
	void *const memory = ::mmap(nullptr, sizeof(pi_shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (memory == MAP_FAILED)
	{
		error = std::strerror(errno);
		::close(fd);
		return nullptr;
	}
	s_shared = new (memory) pi_shared();
	s_shared_fd = fd;
	return s_shared;
}


std::filesystem::path find_helper()
{
	Dl_info info;
	if (!::dladdr(&s_shared, &info) || !info.dli_fname)
		return std::filesystem::path();
	std::error_code ec;
	std::filesystem::path const engine = std::filesystem::absolute(info.dli_fname, ec);
	if (ec)
		return std::filesystem::path();
	std::filesystem::path const folder = engine.parent_path();
	for (std::filesystem::path const &candidate : { folder / "pinesy-pi", folder / ".." / "MacOS" / "pinesy-pi", folder / "build" / "pinesy-pi" })
	{
		if (!::access(candidate.c_str(), X_OK))
			return candidate.lexically_normal();
	}
	return std::filesystem::path();
}


std::string start_child(std::filesystem::path const &helper, std::vector<std::string> const &args)
{
	int uart[2], control[2];
	if (!socket_pair(uart))
		return "cannot create the socket pair for the Pi UART";
	if (!socket_pair(control))
	{
		::close(uart[0]);
		::close(uart[1]);
		return "cannot create the socket pair for the Pi";
	}

	// The child's descriptors are copied to their numbers in the child
	// (pi_link.h) from numbers above those, so no copy overwrites another
	// copy's source
	int child_uart = ::fcntl(uart[1], F_DUPFD_CLOEXEC, 10);
	int child_control = ::fcntl(control[1], F_DUPFD_CLOEXEC, 10);
	int child_shared = ::fcntl(s_shared_fd, F_DUPFD_CLOEXEC, 10);
	::close(uart[1]);
	::close(control[1]);

	std::vector<std::string> argv_text;
	argv_text.push_back(helper.string());
	argv_text.insert(argv_text.end(), args.begin(), args.end());
	std::vector<char *> argv;
	for (std::string &arg : argv_text)
		argv.push_back(arg.data());
	argv.push_back(nullptr);

	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attr;
	::posix_spawn_file_actions_init(&actions);
	::posix_spawnattr_init(&attr);
	::posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
	::posix_spawn_file_actions_adddup2(&actions, child_uart, PI_FD_UART);
	::posix_spawn_file_actions_adddup2(&actions, child_control, PI_FD_CONTROL);
	::posix_spawn_file_actions_adddup2(&actions, child_shared, PI_FD_SHARED);

	// no signal blocked, and the signals this process may ignore back to
	// their defaults
	sigset_t mask;
	sigemptyset(&mask);
	::posix_spawnattr_setsigmask(&attr, &mask);
	sigset_t defaults;
	sigemptyset(&defaults);
	for (int const sig : { SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGCHLD })
		sigaddset(&defaults, sig);
	::posix_spawnattr_setsigdefault(&attr, &defaults);
	::posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

	bool const fds_ok = (child_uart >= 0) && (child_control >= 0) && (child_shared >= 0);
	pid_t pid = -1;
	int const err = fds_ok ? ::posix_spawn(&pid, argv[0], &actions, &attr, argv.data(), environ) : errno;
	::posix_spawn_file_actions_destroy(&actions);
	::posix_spawnattr_destroy(&attr);
	close_fd(child_uart);
	close_fd(child_control);
	close_fd(child_shared);
	if (!fds_ok || err)
	{
		::close(uart[0]);
		::close(control[0]);
		return std::string("cannot start ") + helper.string() + ": " + std::strerror(err);
	}

	::fcntl(uart[0], F_SETFL, ::fcntl(uart[0], F_GETFL) | O_NONBLOCK);
	set_nosigpipe(uart[0]);
	set_nosigpipe(control[0]);

	s_pid = pid;
	s_uart = uart[0];
	s_control = control[0];
	return std::string();
}


bool control_send(uint8_t const *data, size_t length)
{
	if (s_control < 0)
		return false;
	size_t sent = 0;
	while (sent < length)
	{
		ssize_t const actual = ::send(s_control, data + sent, length - sent, SEND_FLAGS);
		if (actual > 0)
			sent += size_t(actual);
		else if ((actual < 0) && (errno == EINTR))
			continue;
		else
			return false;
	}
	return true;
}


bool control_read(uint8_t *data, size_t length)
{
	while (length)
	{
		ssize_t const actual = ::read(s_control, data, length);
		if (actual > 0)
		{
			data += actual;
			length -= size_t(actual);
		}
		else if ((actual == 0) || (errno != EINTR))
		{
			return false;
		}
	}
	return true;
}


void control_shutdown()
{
	if (s_control >= 0)
		::shutdown(s_control, SHUT_WR);
}


// Only a child that has not been waited for is still this process's,
// so its PID cannot have gone to another process.
bool wait_child(std::chrono::steady_clock::duration timeout)
{
	if (s_pid < 0)
		return true;
	auto const end = std::chrono::steady_clock::now() + timeout;
	while (true)
	{
		int status;
		pid_t const result = ::waitpid(s_pid, &status, WNOHANG);
		if ((result == s_pid) || ((result < 0) && (errno != EINTR)))
		{
			// reaped, here or elsewhere (SIGCHLD ignored)
			s_pid = -1;
			return true;
		}
		if (std::chrono::steady_clock::now() >= end)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}


void kill_child()
{
	if (s_pid < 0)
		return;
	::kill(s_pid, SIGKILL);
	wait_child(std::chrono::hours(1));
}


void close_links()
{
	close_fd(s_control);
	close_fd(s_uart);
}


int uart_fd()
{
	return s_uart;
}


bool uart_open()
{
	return s_uart >= 0;
}


size_t uart_send(uint8_t const *data, size_t length)
{
	if (s_uart < 0)
		return 0;
	ssize_t const actual = ::send(s_uart, data, length, SEND_FLAGS);
	return (actual > 0) ? size_t(actual) : 0;
}


size_t uart_receive(uint8_t *data, size_t length)
{
	if (s_uart < 0)
		return 0;
	ssize_t const actual = ::read(s_uart, data, length);
	return (actual > 0) ? size_t(actual) : 0;
}


FILE *memory_file(void *data, size_t size)
{
	return ::fmemopen(data, size, "rb");
}


std::filesystem::path temporary_folder()
{
	std::error_code ec;
	std::filesystem::path const base = std::filesystem::temp_directory_path(ec);
	return ec ? std::filesystem::path() : base / ("pinesy-pi-" + std::to_string(::getpid()));
}


std::string gdb_port_check(char const *host, int port)
{
	if ((port < 1) || (port > 65535))
		return "Pi GDB port " + std::to_string(port) + " is not between 1 and 65535";

	addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_flags = AI_PASSIVE;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo *res = nullptr;
	std::string const service = std::to_string(port);
	int const rc = ::getaddrinfo(*host ? host : nullptr, service.c_str(), &hints, &res);
	if (rc)
		return std::string("cannot find the address of ") + host + " for the Pi GDB port: " + ::gai_strerror(rc);

	std::string err;
	for (addrinfo const *e = res; e && err.empty(); e = e->ai_next)
	{
		int const sock = ::socket(e->ai_family, e->ai_socktype, e->ai_protocol);
		if (sock < 0)
			continue; // QEMU skips an address family the system does not have
		int const one = 1;
		::setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		if (e->ai_family == AF_INET6)
			::setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof(one));
		if (::bind(sock, e->ai_addr, e->ai_addrlen) || ::listen(sock, 1))
		{
			int const binderr = errno;
			char addr[NI_MAXHOST];
			if (::getnameinfo(e->ai_addr, e->ai_addrlen, addr, sizeof(addr), nullptr, 0, NI_NUMERICHOST))
				std::snprintf(addr, sizeof(addr), "%s", host);
			err = "cannot use Pi GDB port " + std::to_string(port) + " on " + addr + ": " + std::strerror(binderr);
		}
		::close(sock);
	}
	::freeaddrinfo(res);
	return err;
}

} // namespace pi_system

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_client.cpp - starts, stops and serves pinesy-pi
//
//  pinesy_pi.h says what each call does, pi_link.h what passes
//  between the two processes.
//
//  A thread of the link reads the control socket: it passes SPI
//  messages to the attached handlers and sends their answers. It
//  ends when pinesy-pi closes its end, by exiting.
//
//============================================================

#include "pinesy_pi.h"
#include "pi_link.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;


namespace {

static_assert(PINESY_PI_I2S_RING == PI_I2S_RING);
static_assert(PINESY_PI_UART_FD == PI_FD_UART);

#if defined(MSG_NOSIGNAL)
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0; // SO_NOSIGPIPE is set on the socket
#endif

// how long pinesy-pi has to exit after its control socket closes
constexpr auto STOP_WAIT = std::chrono::seconds(3);

// The shared memory, mapped once and kept for the life of the process,
// so the I2S and waiting calls never see it go away
pi_shared *s_shared = nullptr;
int s_shared_fd = -1;

// the Pi
pid_t s_pid = -1;
int s_uart = -1;
std::string s_image;
std::filesystem::path s_folder;
std::thread s_reader;

// writes to the control socket, and the socket itself while it closes
std::mutex s_control_lock;
int s_control = -1;

// the SPI handlers, and how many calls of the link's thread are inside them
std::atomic<pinesy_pi_spi const *> s_spi = nullptr;
std::atomic<int> s_spi_busy = 0;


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

bool read_full(int fd, uint8_t *data, size_t length)
{
	while (length)
	{
		ssize_t const actual = ::read(fd, data, length);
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

void send_message(uint8_t type, uint8_t const *data, uint8_t length)
{
	uint8_t message[2 + 255];
	message[0] = type;
	message[1] = length;
	if (length)
		std::memcpy(&message[2], data, length);

	std::lock_guard<std::mutex> const lock(s_control_lock);
	if (s_control < 0)
		return;
	size_t sent = 0;
	size_t const total = 2 + size_t(length);
	while (sent < total)
	{
		ssize_t const actual = ::send(s_control, &message[sent], total - sent, SEND_FLAGS);
		if (actual > 0)
			sent += size_t(actual);
		else if ((actual < 0) && (errno == EINTR))
			continue;
		else
			return; // pinesy-pi has gone; its exit ends the reader
	}
}


// The shared memory: anonymous, so nothing is left behind when the
// process ends
bool map_shared()
{
	if (s_shared)
		return true;

	char name[32];
	std::snprintf(name, sizeof(name), "/pinesy-pi.%d", int(::getpid()));
	::shm_unlink(name);
	int const fd = ::shm_open(name, O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
	if (fd < 0)
		return false;
	::shm_unlink(name);
	set_cloexec(fd);
	if (::ftruncate(fd, sizeof(pi_shared)) != 0)
	{
		::close(fd);
		return false;
	}
	void *const memory = ::mmap(nullptr, sizeof(pi_shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (memory == MAP_FAILED)
	{
		::close(fd);
		return false;
	}
	s_shared = new (memory) pi_shared();
	s_shared_fd = fd;
	return true;
}

void reset_shared()
{
	s_shared->i2s_head.store(0);
	s_shared->i2s_tail.store(0);
	s_shared->i2s_rate.store(0.0);
	s_shared->waiting.store(0);
}


// pinesy-pi, beside the engine library or where the build puts it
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


void spi_select(bool selected)
{
	s_spi_busy.fetch_add(1);
	pinesy_pi_spi const *const spi = s_spi.load();
	if (spi && spi->select)
		spi->select(spi->opaque, selected);
	s_spi_busy.fetch_sub(1);
}

void spi_transfer(uint8_t const *mosi, uint32_t length)
{
	uint8_t miso[PI_SPI_BATCH_MAX];
	std::memset(miso, 0xff, sizeof(miso));
	s_spi_busy.fetch_add(1);
	pinesy_pi_spi const *const spi = s_spi.load();
	if (spi && spi->transfer)
		spi->transfer(spi->opaque, mosi, miso, length);
	s_spi_busy.fetch_sub(1);
	send_message(PI_MSG_SPI_REPLY, miso, uint8_t(length));
}

// The link's thread
void read_control(int fd)
{
	while (true)
	{
		uint8_t header[2];
		uint8_t data[255];
		if (!read_full(fd, header, sizeof(header)) || !read_full(fd, data, header[1]))
			break;
		switch (header[0])
		{
		case PI_MSG_SPI_SELECT:
			if (header[1] == 1)
				spi_select(data[0] != 0);
			break;
		case PI_MSG_SPI_TRANSFER:
			if (header[1] && (header[1] <= PI_SPI_BATCH_MAX))
				spi_transfer(data, header[1]);
			break;
		default:
			break;
		}
	}
	s_shared->waiting.store(0);
}

// Waits for the child to exit, up to the time given. Only a child that
// has not been waited for is still this process's, so its PID cannot
// have gone to another process.
bool wait_child(pid_t pid, std::chrono::steady_clock::duration timeout)
{
	auto const end = std::chrono::steady_clock::now() + timeout;
	while (true)
	{
		int status;
		pid_t const result = ::waitpid(pid, &status, WNOHANG);
		if (result == pid)
			return true;
		if ((result < 0) && (errno != EINTR))
			return true; // reaped elsewhere (SIGCHLD ignored)
		if (std::chrono::steady_clock::now() >= end)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}

// Removes the folder of the Pi's files at exit, and stops a Pi still
// running then
struct pi_exit
{
	~pi_exit() { pinesy_pi_stop(); }
} s_exit;

} // anonymous namespace


std::string pinesy_pi_start(std::string const &image, std::filesystem::path const &folder, std::vector<std::string> const &args)
{
	pinesy_pi_stop();

	// a Pi that does not start leaves no folder behind
	s_folder = folder;
	struct folder_guard
	{
		~folder_guard() { if (s_pid < 0) pinesy_pi_stop(); }
	} const guard;

	std::filesystem::path const helper = find_helper();
	if (helper.empty())
		return "cannot find pinesy-pi, the program that runs the Pi";
	if (!map_shared())
		return std::string("cannot create the memory the Pi shares: ") + std::strerror(errno);
	reset_shared();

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
	s_image = image;
	{
		std::lock_guard<std::mutex> const lock(s_control_lock);
		s_control = control[0];
	}
	s_reader = std::thread(read_control, control[0]);
	return std::string();
}


void pinesy_pi_stop()
{
	if (s_pid >= 0)
	{
		// pinesy-pi stops QEMU and exits when its control socket ends
		{
			std::lock_guard<std::mutex> const lock(s_control_lock);
			::shutdown(s_control, SHUT_WR);
		}
		if (!wait_child(s_pid, STOP_WAIT))
		{
			::kill(s_pid, SIGKILL);
			wait_child(s_pid, std::chrono::hours(1));
		}
		s_pid = -1;

		// the child has exited, so the reader sees the end of the socket
		s_reader.join();
		{
			std::lock_guard<std::mutex> const lock(s_control_lock);
			close_fd(s_control);
		}
		close_fd(s_uart);
		s_image.clear();
		reset_shared();
	}

	if (!s_folder.empty())
	{
		std::error_code ec;
		std::filesystem::remove_all(s_folder, ec);
		s_folder.clear();
	}
}


std::string const &pinesy_pi_image()
{
	return s_image;
}


int pinesy_pi_uart()
{
	return s_uart;
}


void pinesy_pi_spi_attach(pinesy_pi_spi const *spi)
{
	s_spi.store(spi);
}


void pinesy_pi_spi_detach()
{
	s_spi.store(nullptr);
	while (s_spi_busy.load())
		std::this_thread::yield();
}


double pinesy_pi_i2s_rate()
{
	return s_shared ? s_shared->i2s_rate.load(std::memory_order_relaxed) : 0.0;
}


uint32_t pinesy_pi_i2s_fill()
{
	if (!s_shared)
		return 0;
	return s_shared->i2s_head.load(std::memory_order_acquire) - s_shared->i2s_tail.load(std::memory_order_relaxed);
}


void pinesy_pi_i2s_pop(int32_t &left, int32_t &right)
{
	uint32_t const tail = s_shared->i2s_tail.load(std::memory_order_relaxed);
	int32_t const *const frame = s_shared->i2s_ring[tail & (PI_I2S_RING - 1)];
	left = frame[0];
	right = frame[1];
	s_shared->i2s_tail.store(tail + 1, std::memory_order_release);
}


void pinesy_pi_i2s_skip(uint32_t frames)
{
	s_shared->i2s_tail.fetch_add(frames, std::memory_order_release);
}


bool pinesy_pi_waiting()
{
	return s_shared && s_shared->waiting.load();
}


bool pinesy_pi_continue()
{
	bool const waiting = pinesy_pi_waiting();
	send_message(PI_MSG_CONTINUE, nullptr, 0);
	return waiting;
}

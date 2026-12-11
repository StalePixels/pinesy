// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy_pi_main.cpp - pinesy-pi, the program that runs the
//  nextpi card's Pi
//
//  pinesy-pi <QEMU's command line>
//
//  The engine starts it (pi_client.cpp), with QEMU's program
//  name and options as its arguments and the links that
//  pi_link.h lists: file descriptors on macOS and Linux, and on
//  Windows handles named by a first argument. It runs QEMU through the Pinesy bridge
//  (qemu/include/pinesy/bridge.h) on its main thread, and passes
//  the Pi's I2S frames, SPI bytes and waiting state to the
//  engine. A second thread reads the control socket; when the
//  socket ends, it stops QEMU, and ends the process if QEMU has
//  not stopped within 2 seconds.
//
//============================================================

#include "pi_link.h"

#include "../../qemu/include/pinesy/bridge.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <dirent.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#endif


namespace {

#if defined(_WIN32)

// the control link, a socket inherited from the engine
SOCKET s_control = INVALID_SOCKET;

int send_some(uint8_t const *data, size_t length)
{
	return ::send(s_control, reinterpret_cast<char const *>(data), int(length), 0);
}

int read_some(uint8_t *data, size_t length)
{
	return ::recv(s_control, reinterpret_cast<char *>(data), int(length), 0);
}

// 1 when the control link has data, 0 after timeout milliseconds without,
// -1 when it fails
int wait_control(int timeout)
{
	WSAPOLLFD poll_fd = { s_control, POLLRDNORM, 0 };
	int const ready = ::WSAPoll(&poll_fd, 1, timeout);
	return (ready == SOCKET_ERROR) ? -1 : ready;
}

constexpr bool interrupted() { return false; }

#else

#if defined(MSG_NOSIGNAL)
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0; // SO_NOSIGPIPE is set on the socket
#endif

ssize_t send_some(uint8_t const *data, size_t length)
{
	return ::send(PI_FD_CONTROL, data, length, SEND_FLAGS);
}

ssize_t read_some(uint8_t *data, size_t length)
{
	return ::read(PI_FD_CONTROL, data, length);
}

int wait_control(int timeout)
{
	pollfd poll_fd = { PI_FD_CONTROL, POLLIN, 0 };
	int const ready = ::poll(&poll_fd, 1, timeout);
	return ((ready < 0) && (errno == EINTR)) ? 0 : ready;
}

bool interrupted() { return errno == EINTR; }

#endif

pi_shared *s_shared = nullptr;

// QEMU's threads send SPI messages; the control thread reads
std::mutex s_send_lock;

// pinesy_bridge_run() has returned
std::atomic<bool> s_done = false;


#if !defined(_WIN32)

// Closes every descriptor above the ones pi_link.h gives, so none that
// the engine's process left open stays open here. On Windows the engine
// gives the child only its own handles.
void close_other_fds()
{
	std::vector<int> fds;
	if (DIR *const dir = ::opendir("/dev/fd"))
	{
		while (dirent const *const entry = ::readdir(dir))
		{
			char *end;
			long const fd = std::strtol(entry->d_name, &end, 10);
			if (!*end && (end != entry->d_name) && (fd > PI_FD_SHARED))
				fds.push_back(int(fd));
		}
		::closedir(dir);
	}
	for (int const fd : fds)
		::close(fd); // the directory's own descriptor is closed already
}

#endif

void send_message(uint8_t type, uint8_t const *data, uint8_t length)
{
	uint8_t message[2 + PI_SPI_BATCH_MAX];
	message[0] = type;
	message[1] = length;
	std::memcpy(&message[2], data, length);

	std::lock_guard<std::mutex> const lock(s_send_lock);
	size_t sent = 0;
	size_t const total = 2 + size_t(length);
	while (sent < total)
	{
		auto const actual = send_some(&message[sent], total - sent);
		if (actual > 0)
			sent += size_t(actual);
		else if ((actual < 0) && interrupted())
			continue;
		else
			return; // the engine has gone; the control thread stops QEMU
	}
}

bool read_full(uint8_t *data, size_t length)
{
	while (length)
	{
		auto const actual = read_some(data, length);
		if (actual > 0)
		{
			data += actual;
			length -= size_t(actual);
		}
		else if ((actual == 0) || !interrupted())
		{
			return false;
		}
	}
	return true;
}


// QEMU's main loop thread, with QEMU's lock held. A full ring drops the
// frame: the engine has stopped taking them.
void i2s_tx(void *opaque, int32_t const sample[2], PinesyI2SFormat const *format)
{
	(void)opaque;
	s_shared->i2s_rate.store(format->frame_rate, std::memory_order_relaxed);
	uint32_t const head = s_shared->i2s_head.load(std::memory_order_relaxed);
	if ((head - s_shared->i2s_tail.load(std::memory_order_acquire)) >= PI_I2S_RING)
		return;
	s_shared->i2s_ring[head & (PI_I2S_RING - 1)][0] = sample[0];
	s_shared->i2s_ring[head & (PI_I2S_RING - 1)][1] = sample[1];
	s_shared->i2s_head.store(head + 1, std::memory_order_release);
}

// QEMU's thread, with QEMU's lock held. The engine's answer comes on the
// control thread.
void spi_select(void *opaque, bool selected)
{
	(void)opaque;
	uint8_t const data = selected ? 1 : 0;
	send_message(PI_MSG_SPI_SELECT, &data, 1);
}

void spi_transfer(void *opaque, uint8_t const *mosi, uint32_t length)
{
	(void)opaque;
	if (length > PI_SPI_BATCH_MAX)
		length = PI_SPI_BATCH_MAX; // the bridge pads the short answer with 0xff
	send_message(PI_MSG_SPI_TRANSFER, mosi, uint8_t(length));
}


// The control thread
void read_control()
{
	while (true)
	{
		s_shared->waiting.store(pinesy_bridge_waiting() ? 1 : 0);
		int const ready = wait_control(10);
		if (ready < 0)
			break;
		if (ready == 0)
			continue;

		uint8_t header[2];
		uint8_t data[255];
		if (!read_full(header, sizeof(header)) || !read_full(data, header[1]))
			break;
		switch (header[0])
		{
		case PI_MSG_SPI_REPLY:
			pinesy_bridge_spi_reply(data, header[1]);
			break;
		case PI_MSG_CONTINUE:
			pinesy_bridge_continue();
			break;
		default:
			break;
		}
	}

	// the engine closed its end, or its process ended
	pinesy_bridge_request_stop();
	auto const end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!s_done.load() && (std::chrono::steady_clock::now() < end))
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	if (!s_done.load())
		::_exit(1);
}

} // anonymous namespace


#if defined(_WIN32)

// pinesy-pi --link=<uart>,<control>,<section> <QEMU's command line>: the
// handles the engine gave. The UART becomes C runtime descriptor
// PI_FD_UART, as QEMU's -chardev socket,fd= takes one.
bool take_links(char const *argument)
{
	unsigned long long uart = 0, control = 0, section = 0;
	if (std::sscanf(argument, "--link=%llu,%llu,%llu", &uart, &control, &section) != 3)
		return false;

	WSADATA data;
	if (::WSAStartup(MAKEWORD(2, 2), &data) != 0)
		return false;

	void *const memory = ::MapViewOfFile(reinterpret_cast<HANDLE>(uintptr_t(section)), FILE_MAP_ALL_ACCESS, 0, 0, sizeof(pi_shared));
	if (!memory)
	{
		std::fprintf(stderr, "pinesy-pi: cannot map the memory it shares with Pinesy: error %lu\n", ::GetLastError());
		return false;
	}
	::CloseHandle(reinterpret_cast<HANDLE>(uintptr_t(section)));
	s_shared = static_cast<pi_shared *>(memory);

	s_control = SOCKET(control);
	int fd = ::_open_osfhandle(intptr_t(uart), _O_BINARY);
	if ((fd >= 0) && (fd != PI_FD_UART))
	{
		int const moved = ::_dup2(fd, PI_FD_UART);
		::_close(fd);
		fd = (moved == 0) ? PI_FD_UART : -1;
	}
	if (fd != PI_FD_UART)
	{
		std::fprintf(stderr, "pinesy-pi: cannot take the Pi UART's link from Pinesy\n");
		return false;
	}
	return true;
}

#endif


int main(int argc, char *argv[])
{
	if (argc < 2)
	{
		std::fprintf(stderr, "pinesy-pi runs the Pi of Pinesy's nextpi card. Pinesy starts it.\n");
		return 2;
	}

#if defined(_WIN32)
	if ((argc < 3) || !take_links(argv[1]))
	{
		std::fprintf(stderr, "pinesy-pi runs the Pi of Pinesy's nextpi card. Pinesy starts it.\n");
		return 2;
	}
	argc--;
	argv++;
#else
	close_other_fds();

	void *const memory = ::mmap(nullptr, sizeof(pi_shared), PROT_READ | PROT_WRITE, MAP_SHARED, PI_FD_SHARED, 0);
	if (memory == MAP_FAILED)
	{
		std::fprintf(stderr, "pinesy-pi: cannot map the memory it shares with Pinesy: %s\n", std::strerror(errno));
		return 1;
	}
	::close(PI_FD_SHARED);
	s_shared = static_cast<pi_shared *>(memory);

#if defined(SO_NOSIGPIPE)
	int const one = 1;
	::setsockopt(PI_FD_CONTROL, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#endif

	PinesyI2SHandlers const i2s = { &i2s_tx, nullptr };
	pinesy_bridge_set_i2s(&i2s, nullptr);
	PinesySPIHandlers const spi = { &spi_select, &spi_transfer };
	pinesy_bridge_set_spi(&spi, nullptr);

	std::thread(read_control).detach();

	int const status = pinesy_bridge_run(argc - 1, argv + 1);
	s_shared->waiting.store(0);
	s_done.store(true);
	std::fflush(nullptr);
	::_exit(status);
}

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_client.cpp - starts, stops and serves pinesy-pi
//
//  pinesy_pi.h says what each call does, pi_link.h what passes
//  between the two processes, pi_system.h what the system does
//  for it.
//
//  A thread of the link reads the control link: it passes SPI
//  messages to the attached handlers and sends their answers. It
//  ends when pinesy-pi closes its end, by exiting.
//
//============================================================

#include "pinesy_pi.h"
#include "pi_link.h"
#include "pi_system.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


namespace {

static_assert(PINESY_PI_I2S_RING == PI_I2S_RING);
static_assert(PINESY_PI_UART_FD == PI_FD_UART);

// how long pinesy-pi has to exit after its control link closes
constexpr auto STOP_WAIT = std::chrono::seconds(3);

pi_shared *s_shared = nullptr;

// the Pi
bool s_started = false;
std::string s_image;
std::filesystem::path s_folder;
std::thread s_reader;

// writes to the control link, and the link itself while it closes
std::mutex s_control_lock;
bool s_control_open = false;

// the SPI handlers, and how many calls of the link's thread are inside them
std::atomic<pinesy_pi_spi const *> s_spi = nullptr;
std::atomic<int> s_spi_busy = 0;


void send_message(uint8_t type, uint8_t const *data, uint8_t length)
{
	uint8_t message[2 + 255];
	message[0] = type;
	message[1] = length;
	if (length)
		std::memcpy(&message[2], data, length);

	std::lock_guard<std::mutex> const lock(s_control_lock);
	if (s_control_open)
		pi_system::control_send(message, 2 + size_t(length)); // false: pinesy-pi has gone, and its exit ends the reader
}

void reset_shared()
{
	s_shared->i2s_head.store(0);
	s_shared->i2s_tail.store(0);
	s_shared->i2s_rate.store(0.0);
	s_shared->waiting.store(0);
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
void read_control()
{
	while (true)
	{
		uint8_t header[2];
		uint8_t data[255];
		if (!pi_system::control_read(header, sizeof(header)) || !pi_system::control_read(data, header[1]))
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
		~folder_guard() { if (!s_started) pinesy_pi_stop(); }
	} const guard;

	std::filesystem::path const helper = pi_system::find_helper();
	if (helper.empty())
		return "cannot find pinesy-pi, the program that runs the Pi";
	std::string error;
	s_shared = pi_system::shared_memory(error);
	if (!s_shared)
		return "cannot create the memory the Pi shares: " + error;
	reset_shared();

	error = pi_system::start_child(helper, args);
	if (!error.empty())
		return error;

	s_started = true;
	s_image = image;
	{
		std::lock_guard<std::mutex> const lock(s_control_lock);
		s_control_open = true;
	}
	s_reader = std::thread(read_control);
	return std::string();
}


void pinesy_pi_stop()
{
	if (s_started)
	{
		// pinesy-pi stops QEMU and exits when its control link ends
		{
			std::lock_guard<std::mutex> const lock(s_control_lock);
			pi_system::control_shutdown();
		}
		if (!pi_system::wait_child(STOP_WAIT))
			pi_system::kill_child();
		s_started = false;

		// the child has exited, so the reader sees the end of the link
		s_reader.join();
		{
			std::lock_guard<std::mutex> const lock(s_control_lock);
			s_control_open = false;
			pi_system::close_links();
		}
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


#if !defined(_WIN32)
int pinesy_pi_uart()
{
	return pi_system::uart_fd();
}
#endif


bool pinesy_pi_uart_open()
{
	return pi_system::uart_open();
}


size_t pinesy_pi_uart_send(uint8_t const *data, size_t length)
{
	return pi_system::uart_send(data, length);
}


size_t pinesy_pi_uart_receive(uint8_t *data, size_t length)
{
	return pi_system::uart_receive(data, length);
}


FILE *pinesy_pi_memory_file(void *data, size_t size)
{
	return pi_system::memory_file(data, size);
}


std::filesystem::path pinesy_pi_temporary_folder()
{
	return pi_system::temporary_folder();
}


std::string pinesy_pi_gdb_port_check(char const *host, int port)
{
	return pi_system::gdb_port_check(host, port);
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

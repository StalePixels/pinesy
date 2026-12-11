// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy_pi.h - the nextpi card's Pi, in a child process
//
//  The Pi is QEMU's raspi0, run by pinesy-pi, a program of its
//  own (pi_link.h). pi_client.cpp starts and stops it. There is
//  one Pi at a time. The nextpi card
//  (mame/src/devices/bus/rs232/nextpi.cpp) starts it when its
//  image loads and stops it when the image unloads; the engine
//  stops it when a run ends (pinesymain.cpp).
//
//  pinesy-pi is looked for beside the engine library, then in
//  ../MacOS from it (the macOS app bundle), then in build/ from
//  it (the engine as built in the MAME tree). On Windows it is
//  pinesy-pi.exe, beside the engine library or in build-win/
//  from it.
//
//  Call these on the emulation thread, except where a function
//  says otherwise.
//
//============================================================

#ifndef PINESY_ENGINE_PI_PINESY_PI_H
#define PINESY_ENGINE_PI_PINESY_PI_H

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

// The UART's file descriptor in the child, for QEMU's
// -chardev socket,fd=
constexpr int PINESY_PI_UART_FD = 3;

// I2S frames the link holds: a power of 2
constexpr uint32_t PINESY_PI_I2S_RING = 1 << 14;

// Starts the Pi: pinesy-pi with QEMU's command line, args, where args[0]
// is QEMU's program name. Stops a Pi that runs first. image names the SD
// image, for pinesy_pi_image(). folder holds files the Pi reads, and is
// removed when the Pi stops. Returns an empty string, or a message.
std::string pinesy_pi_start(std::string const &image, std::filesystem::path const &folder, std::vector<std::string> const &args);

// Stops the Pi: closes the control socket, waits for pinesy-pi to exit,
// and kills it if it has not exited after 3 seconds. Then closes the
// UART and removes the folder. Does nothing when no Pi was started.
void pinesy_pi_stop();

// The image of the Pi started last and not stopped since, or an empty
// string. A Pi that exited by itself (the guest powered off) still
// counts as started.
std::string const &pinesy_pi_image();

// The Pi's UART, this end: open from a start until the Pi stops.
// Nonblocking: send and receive return the bytes moved, 0 when none can
// move now, when it is not open, or when the Pi has exited.
bool pinesy_pi_uart_open();
size_t pinesy_pi_uart_send(uint8_t const *data, size_t length);
size_t pinesy_pi_uart_receive(uint8_t *data, size_t length);

#if !defined(_WIN32)
// This end of the Pi's UART as a file descriptor, or -1, for a nextpi
// card that reads and writes it itself. Only macOS and Linux have it.
int pinesy_pi_uart();
#endif

// A file open for reading that holds data (fmemopen(), where the system
// has it), for libraries that read a FILE. data must stay as it is until
// the file is closed. Null when it cannot be made.
FILE *pinesy_pi_memory_file(void *data, size_t size);

// A folder of this process's own in the system's temporary folder, for
// the files the Pi reads (pinesy_pi_start()'s folder).
std::filesystem::path pinesy_pi_temporary_folder();

// Why QEMU's GDB stub cannot listen on port of host (empty for every
// address): an empty string when it can. QEMU's -gdb tcp:host:port
// listens on every address of host that it can bind, and calls exit()
// only when it binds none, so every address must be free, or a client
// may reach another program.
std::string pinesy_pi_gdb_port_check(char const *host, int port);

// SPI. The handlers run on the link's thread, not the emulation thread,
// at any time while they are attached, and must not wait for the
// emulation thread. transfer fills in miso, which reads 0xff where it
// does not. With no handlers attached, MISO reads 0xff.
struct pinesy_pi_spi
{
	void (*select)(void *opaque, bool selected);
	void (*transfer)(void *opaque, uint8_t const *mosi, uint8_t *miso, uint32_t length);
	void *opaque;
};

// spi must stay valid until pinesy_pi_spi_detach(). Detaching waits
// until the link's thread has left the handlers.
void pinesy_pi_spi_attach(pinesy_pi_spi const *spi);
void pinesy_pi_spi_detach();

// I2S frames from the Pi, for the emulation thread. The rate is the Pi's
// frame rate, 0 before the Pi sends a frame. fill frames are waiting.
double pinesy_pi_i2s_rate();
uint32_t pinesy_pi_i2s_fill();
void pinesy_pi_i2s_pop(int32_t &left, int32_t &right);
void pinesy_pi_i2s_skip(uint32_t frames);

// Debugging (qemu/include/pinesy/bridge.h, "the Pi stopped and
// waiting"). waiting is true while the Pi waits, read about every 10 ms.
// continue continues the Pi if it waits, and returns waiting as it was.
// Both are safe from any thread.
bool pinesy_pi_waiting();
bool pinesy_pi_continue();

#endif // PINESY_ENGINE_PI_PINESY_PI_H

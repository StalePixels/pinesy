// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_system.h - the system's part of the engine's link to
//  pinesy-pi
//
//  pi_client.cpp holds what the link does on every system:
//  the control messages, the SPI handlers, the I2S ring and
//  the order of starting and stopping. This is what it needs
//  from the system: the shared memory, the child process, its
//  two socket links and the Pi's GDB port. pi_system_posix.cpp
//  makes it on macOS and Linux, pi_system_windows.cpp on
//  Windows. pi_link.h says what each process gets.
//
//  There is one child at a time. Calls come from the emulation
//  thread, except control_send() and control_read(), which say
//  where they come from.
//
//============================================================

#ifndef PINESY_ENGINE_PI_PI_SYSTEM_H
#define PINESY_ENGINE_PI_PI_SYSTEM_H

#pragma once

#include "pi_link.h"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pi_system {

// The shared memory, made and mapped at the first call and kept for the
// life of the process, so the I2S and waiting calls never see it go
// away. Null, with error set, when it cannot be made.
pi_shared *shared_memory(std::string &error);

// pinesy-pi, beside the engine library or where the build puts it; empty
// when it is not found.
std::filesystem::path find_helper();

// Starts pinesy-pi with QEMU's command line (args[0] is QEMU's program
// name), its two links and the shared memory. Returns an empty string,
// or a message.
std::string start_child(std::filesystem::path const &helper, std::vector<std::string> const &args);

// The control link. send and read move every byte or fail: false when
// the link has ended. send is called with the client's lock held, from
// any thread; read only from the link's thread.
bool control_send(uint8_t const *data, size_t length);
bool control_read(uint8_t *data, size_t length);

// Ends this side's writing, which tells pinesy-pi to stop.
void control_shutdown();

// Waits up to timeout for the child to exit; true when it has.
bool wait_child(std::chrono::steady_clock::duration timeout);

// Kills the child and waits for it to end.
void kill_child();

// After the child has ended: closes the links.
void close_links();

// The UART, nonblocking. send and receive return the bytes moved, 0 when
// none can move now, the link is closed, or the child has gone.
bool uart_open();
size_t uart_send(uint8_t const *data, size_t length);
size_t uart_receive(uint8_t *data, size_t length);

#if !defined(_WIN32)
// The UART's file descriptor, or -1.
int uart_fd();
#endif

// A file open for reading that holds data, which must stay as it is until
// the file is closed; null when it cannot be made.
FILE *memory_file(void *data, size_t size);

// A folder of this process's own in the system's temporary folder.
std::filesystem::path temporary_folder();

// Why the Pi's GDB stub cannot listen on port of host; empty when it
// can. QEMU's -gdb tcp:host:port listens on every address of host that
// it can bind, and calls exit() only when it binds none, so every
// address must be free, or a client may reach another program.
std::string gdb_port_check(char const *host, int port);

} // namespace pi_system

#endif // PINESY_ENGINE_PI_PI_SYSTEM_H

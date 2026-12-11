// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_link.h - the link between the engine and pinesy-pi
//
//  pinesy-pi (pinesy_pi_main.cpp) runs the nextpi card's Pi,
//  QEMU's raspi0, in a process of its own. pi_client.cpp starts
//  it, with QEMU's command line as its arguments, and gives it
//  two links and the shared memory (pi_shared):
//
//    the UART: its end of a socket pair, for QEMU's
//      -chardev socket,fd=3; the bytes pass straight through
//    the control link: its end of another socket pair, for the
//      messages below
//    the shared memory
//
//  On macOS and Linux these are file descriptors 3, 4 and 5,
//  in that order. On Windows the child inherits the two sockets
//  and a section of the paging file, and a first argument,
//  --link=<uart>,<control>,<section>, gives their handles;
//  pinesy-pi makes the UART's socket C runtime descriptor 3.
//
//  Its stdin is the null device. Its stdout and stderr are the
//  engine's, so QEMU's messages go where the engine's go.
//
//  pinesy-pi stops QEMU and exits when the control link ends:
//  when the engine closes its end, or when the engine's process
//  ends in any way, as the system then closes every descriptor
//  or handle the process had. On Windows a Job Object also ends
//  it with the engine's process.
//
//============================================================

#ifndef PINESY_ENGINE_PI_PI_LINK_H
#define PINESY_ENGINE_PI_PI_LINK_H

#pragma once

#include <atomic>
#include <cstdint>

// the child's file descriptors on macOS and Linux; on Windows only the
// UART's
constexpr int PI_FD_UART = 3;
constexpr int PI_FD_CONTROL = 4;
constexpr int PI_FD_SHARED = 5;

// Control messages. Each is a type byte, a length byte, then that many
// bytes of data. SPI messages keep the order QEMU makes them in.
enum : uint8_t
{
	// pinesy-pi to the engine: chip select 0 became active (data 1) or
	// inactive (data 0)
	PI_MSG_SPI_SELECT = 1,

	// pinesy-pi to the engine: the bytes the Pi sends on MOSI, 1 to
	// PI_SPI_BATCH_MAX. QEMU waits for the answer.
	PI_MSG_SPI_TRANSFER = 2,

	// the engine to pinesy-pi: the answer to the last transfer, the MISO
	// bytes, as many as it had
	PI_MSG_SPI_REPLY = 3,

	// the engine to pinesy-pi: continue the Pi if it waits
	// (pinesy_bridge_continue); no data
	PI_MSG_CONTINUE = 4,
};

// Most bytes QEMU gives in one SPI transfer call (qemu/include/pinesy/bridge.h)
constexpr uint32_t PI_SPI_BATCH_MAX = 64;

// I2S frames in the ring: a power of 2
constexpr uint32_t PI_I2S_RING = 1 << 14;

// The shared memory. pinesy-pi writes the I2S frames the Pi sends and
// whether the Pi waits; the engine takes the frames.
struct pi_shared
{
	// a ring with one writer (pinesy-pi, QEMU's main loop thread) and one
	// reader (the engine's emulation thread); a full ring drops the frame
	std::atomic<uint32_t> i2s_head;
	std::atomic<uint32_t> i2s_tail;

	// frames per second; 0 until the Pi sends a frame
	std::atomic<double> i2s_rate;

	// pinesy_bridge_waiting(), sampled about every 10 ms
	std::atomic<uint32_t> waiting;

	// left, right
	int32_t i2s_ring[PI_I2S_RING][2];
};

// the two processes share these through memory, so they must not use locks
static_assert(std::atomic<uint32_t>::is_always_lock_free);
static_assert(std::atomic<double>::is_always_lock_free);

#endif // PINESY_ENGINE_PI_PI_LINK_H

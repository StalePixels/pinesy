// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesystderr.cpp - the process's stderr, kept for the
//  front ends' Error Viewer
//
//  pinesy_stderr_capture() puts a pipe on file descriptor 2. A
//  reader thread passes every byte it reads to the original
//  stderr unchanged, then keeps a copy in a store that lives as
//  long as the process. Every thread's writes to fd 2 go
//  through the pipe: MAME's, the toolkit's. pinesy-pi, which
//  runs the nextpi card's Pi, writes to the same pipe: it gets
//  the process's fd 2 when it starts (../pi/pi_link.h).
//
//  On Windows the pipe is also the process's standard error
//  handle, which code that writes to the handle rather than to
//  fd 2 uses (.NET, the system), and which pinesy-pi gets. A
//  windowed program can start with no stderr at all; then the
//  capture still keeps the text, and passes it on to nothing.
//
//============================================================

#include "pinesy.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#include <fcntl.h>
#include <unistd.h>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#endif


namespace {

// The store. It is never freed: the reader thread can still run while
// static objects are destroyed at exit.
struct stderr_store
{
	std::mutex lock;
	std::string text;               // the newest text, at most PINESY_STDERR_LIMIT bytes
	unsigned long long total = 0;   // bytes passed to the store since the capture started
	pinesy_stderr_fn listener = nullptr;
	void *listener_context = nullptr;

	// the reader thread has reached the end of the pipe
	bool finished = false;
	std::condition_variable finished_changed;

	int original = -1;              // the original stderr; -1 for none
};

std::atomic<stderr_store *> s_store = nullptr;
std::once_flag s_started;

// The length of text without an incomplete UTF-8 sequence at its end.
// Such a sequence waits for the rest of its bytes, so each piece the
// listener gets ends on a character boundary. A byte that cannot start
// a sequence ends nothing and is passed on.
size_t complete_utf8(const char *text, size_t length)
{
	// a sequence is at most 4 bytes, so its start is in the last 4
	for (size_t back = 1; back <= 4 && back <= length; back++)
	{
		const unsigned char c = text[length - back];
		if ((c & 0xc0) == 0x80)
			continue;   // a continuation byte
		size_t need = 1;
		if ((c & 0xe0) == 0xc0) need = 2;
		else if ((c & 0xf0) == 0xe0) need = 3;
		else if ((c & 0xf8) == 0xf0) need = 4;
		return (need > back) ? length - back : length;
	}
	return length;
}

// Keeps text in the store, drops the oldest text past the limit, and
// tells the listener.
void keep(stderr_store &store, const char *text, size_t length)
{
	pinesy_stderr_fn listener;
	void *context;
	unsigned long long total;
	{
		std::lock_guard<std::mutex> guard(store.lock);
		store.text.append(text, length);
		store.total += length;
		if (store.text.size() > PINESY_STDERR_LIMIT)
		{
			// down to three quarters of the limit, from the start of a line
			size_t cut = store.text.size() - (PINESY_STDERR_LIMIT / 4) * 3;
			const size_t line = store.text.find('\n', cut);
			if (line != std::string::npos && line + 1 < store.text.size())
				cut = line + 1;
			else
				while (cut < store.text.size() && (static_cast<unsigned char>(store.text[cut]) & 0xc0) == 0x80)
					cut++;
			store.text.erase(0, cut);
		}
		listener = store.listener;
		context = store.listener_context;
		total = store.total;
	}
	if (listener != nullptr)
		listener(context, text, int(length), total);
}

// Writes all of a buffer to a file descriptor. Errors are ignored: a
// closed or full original stderr must not stop the capture.
void write_all(int fd, const char *data, size_t length)
{
	while ((fd >= 0) && (length > 0))
	{
		const ssize_t written = write(fd, data, length);
		if (written < 0)
		{
			if (errno == EINTR)
				continue;
			return;
		}
		data += written;
		length -= size_t(written);
	}
}

void reader(stderr_store &store, int pipe_fd)
{
	char buffer[8192];
	size_t held = 0;   // bytes of an incomplete UTF-8 sequence at the start of buffer
	for (;;)
	{
		const ssize_t got = read(pipe_fd, buffer + held, sizeof(buffer) - held);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		write_all(store.original, buffer + held, size_t(got));
		const size_t length = held + size_t(got);
		const size_t complete = complete_utf8(buffer, length);
		if (complete > 0)
			keep(store, buffer, complete);
		held = length - complete;
		for (size_t i = 0; i < held; i++)
			buffer[i] = buffer[complete + i];
	}
	if (held > 0)
		keep(store, buffer, held);
	close(pipe_fd);

	std::lock_guard<std::mutex> guard(store.lock);
	store.finished = true;
	store.finished_changed.notify_all();
}

// At exit: fd 2 goes back to the original stderr, and the reader thread
// gets a short time to pass on what is still in the pipe. A child
// process that holds the pipe as its stderr keeps it open; the wait
// has a limit for that.
void stop_at_exit()
{
	stderr_store &store = *s_store.load();
#if defined(_WIN32)
	if (store.original >= 0)
	{
		dup2(store.original, STDERR_FILENO);
		SetStdHandle(STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(STDERR_FILENO)));
	}
	else
	{
		// no stderr to go back to: the pipe's end closes, so the reader ends
		SetStdHandle(STD_ERROR_HANDLE, nullptr);
		close(STDERR_FILENO);
	}
#else
	dup2(store.original, STDERR_FILENO);
#endif
	std::unique_lock<std::mutex> guard(store.lock);
	store.finished_changed.wait_for(guard, std::chrono::milliseconds(500), [&store] { return store.finished; });
}

#if defined(_WIN32)

// The pipe's ends are not inherited; pinesy-pi gets the standard error
// handle as its own, by name (../pi/pi_system_windows.cpp).
void start()
{
	int fds[2];
	if (_pipe(fds, 65536, _O_BINARY | _O_NOINHERIT) != 0)
		return;
	// a windowed program can have no stderr
	const int original = (_get_osfhandle(STDERR_FILENO) >= 0) ? _dup(STDERR_FILENO) : -1;
	// bytes pass on unchanged: no "\n" becomes "\r\n"
	if (original >= 0)
		_setmode(original, _O_BINARY);
	if (dup2(fds[1], STDERR_FILENO) < 0)
	{
		close(fds[0]);
		close(fds[1]);
		if (original >= 0)
			close(original);
		return;
	}
	close(fds[1]);
	SetStdHandle(STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(STDERR_FILENO)));
	// the C runtime's stderr stream writes at once, as on the other systems
	setvbuf(stderr, nullptr, _IONBF, 0);

	stderr_store *const store = new stderr_store;
	store->original = original;
	std::thread(reader, std::ref(*store), fds[0]).detach();
	s_store = store;
	std::atexit(stop_at_exit);
}

#else

void start()
{
	int fds[2];
	if (pipe(fds) != 0)
		return;
	const int original = dup(STDERR_FILENO);
	if (original < 0)
	{
		close(fds[0]);
		close(fds[1]);
		return;
	}
	fcntl(fds[0], F_SETFD, FD_CLOEXEC);
	fcntl(original, F_SETFD, FD_CLOEXEC);
	if (dup2(fds[1], STDERR_FILENO) < 0)
	{
		close(fds[0]);
		close(fds[1]);
		close(original);
		return;
	}
	close(fds[1]);

	stderr_store *const store = new stderr_store;
	store->original = original;
	std::thread(reader, std::ref(*store), fds[0]).detach();
	s_store = store;
	std::atexit(stop_at_exit);
}

#endif

} // anonymous namespace


//============================================================
//  the C interface
//============================================================

extern "C" int pinesy_stderr_capture(void)
{
	std::call_once(s_started, start);
	return (s_store != nullptr) ? 1 : 0;
}

extern "C" unsigned long long pinesy_stderr_text(pinesy_text_fn fn, void *context)
{
	std::string text;
	unsigned long long total = 0;
	if (stderr_store *const store = s_store.load())
	{
		std::lock_guard<std::mutex> guard(store->lock);
		text = store->text;
		total = store->total;
	}
	if (fn != nullptr)
		fn(context, text.c_str());
	return total;
}

extern "C" void pinesy_stderr_listen(pinesy_stderr_fn fn, void *context)
{
	stderr_store *const store = s_store.load();
	if (store == nullptr)
		return;
	std::lock_guard<std::mutex> guard(store->lock);
	store->listener = fn;
	store->listener_context = context;
}

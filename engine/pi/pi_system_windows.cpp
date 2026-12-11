// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_system_windows.cpp - the system's part of the link to
//  pinesy-pi, on Windows (pi_system.h)
//
//  The links are pairs of connected TCP sockets on the loopback
//  address: Windows has no socketpair(), so each pair is a
//  listener, one connection to it from the pair's other end, and
//  the accepted end, as Python's socket.socketpair() makes it on
//  Windows. QEMU takes a TCP socket for its -chardev socket,fd=. The shared memory is a section of the
//  paging file. The child inherits its socket ends and the
//  section, and only those (PROC_THREAD_ATTRIBUTE_HANDLE_LIST),
//  and gets their values on its command line (pi_link.h).
//
//  The child runs in a Job Object that ends it when the job's
//  last handle closes: when this process ends in any way. Its
//  control link also ends then, as on the other systems.
//
//============================================================

#include "pi_system.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>


namespace {

pi_shared *s_shared = nullptr;
HANDLE s_section = nullptr;

HANDLE s_job = nullptr;
HANDLE s_process = nullptr;
SOCKET s_uart = INVALID_SOCKET;
SOCKET s_control = INVALID_SOCKET;


std::string system_message(DWORD error)
{
	wchar_t *text = nullptr;
	FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
			error, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
	std::string result;
	if (text)
	{
		int const size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
		if (size > 1)
		{
			result.resize(size - 1);
			WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
		}
		LocalFree(text);
	}
	while (!result.empty() && ((result.back() == '\n') || (result.back() == '\r') || (result.back() == '.')))
		result.pop_back();
	return result.empty() ? "error " + std::to_string(error) : result;
}

std::wstring wide(std::string const &text)
{
	int const size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
	std::wstring result(size > 0 ? size - 1 : 0, L'\0');
	if (size > 1)
		MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), size);
	return result;
}

bool winsock()
{
	static bool const started = []
	{
		WSADATA data;
		return WSAStartup(MAKEWORD(2, 2), &data) == 0;
	}();
	return started;
}

void close_socket(SOCKET &socket)
{
	if (socket != INVALID_SOCKET)
		closesocket(socket);
	socket = INVALID_SOCKET;
}

// A socket that this process's children do not inherit unless they are
// given it by name, with Nagle's delay off: SPI transfers wait for their
// answers
SOCKET new_socket()
{
	SOCKET const socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
	if (socket != INVALID_SOCKET)
	{
		BOOL const one = TRUE;
		setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char const *>(&one), sizeof(one));
	}
	return socket;
}

bool same_address(sockaddr_in const &a, sockaddr_in const &b)
{
	return (a.sin_family == b.sin_family) && (a.sin_port == b.sin_port) && (a.sin_addr.s_addr == b.sin_addr.s_addr);
}

// Two connected sockets: Windows has no socketpair(), so a listener on
// the loopback address takes one connection, and only the connection
// from the pair's own other end counts. Nothing is left on disk.
bool socket_pair(SOCKET pair[2], std::string &error)
{
	pair[0] = pair[1] = INVALID_SOCKET;
	if (!winsock())
	{
		error = "Windows Sockets did not start";
		return false;
	}

	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int length = sizeof(address);

	// the accepted end takes the listener's flags; an end without
	// WSA_FLAG_OVERLAPPED does one call at a time, so the link's reader,
	// waiting in recv(), would hold up shutdown() on the emulation thread
	SOCKET listener = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
	BOOL const one = TRUE;
	bool ok = (listener != INVALID_SOCKET)
			&& !setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char const *>(&one), sizeof(one))
			&& !bind(listener, reinterpret_cast<sockaddr const *>(&address), sizeof(address))
			&& !getsockname(listener, reinterpret_cast<sockaddr *>(&address), &length)
			&& !listen(listener, 1);
	sockaddr_in own = {};
	if (ok)
	{
		pair[1] = new_socket();
		length = sizeof(own);
		ok = (pair[1] != INVALID_SOCKET)
				&& !connect(pair[1], reinterpret_cast<sockaddr const *>(&address), sizeof(address))
				&& !getsockname(pair[1], reinterpret_cast<sockaddr *>(&own), &length);
	}
	// another program could connect first; its connection is dropped
	for (int tries = 0; ok && (tries < 8); tries++)
	{
		sockaddr_in peer = {};
		length = sizeof(peer);
		SOCKET const accepted = accept(listener, reinterpret_cast<sockaddr *>(&peer), &length);
		if (accepted == INVALID_SOCKET)
		{
			ok = false;
			break;
		}
		if (same_address(peer, own))
		{
			pair[0] = accepted;
			break;
		}
		closesocket(accepted);
	}
	ok = ok && (pair[0] != INVALID_SOCKET);
	if (!ok)
		error = "cannot make the Pi's link: " + system_message(WSAGetLastError());
	close_socket(listener);
	if (ok)
	{
		// the accepted end inherits nothing from the listener
		SetHandleInformation(reinterpret_cast<HANDLE>(pair[0]), HANDLE_FLAG_INHERIT, 0);
		setsockopt(pair[0], IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char const *>(&one), sizeof(one));
	}
	else
	{
		close_socket(pair[0]);
		close_socket(pair[1]);
	}
	return ok;
}

// Text of a handle's value for the child's command line
std::string handle_text(HANDLE handle)
{
	return std::to_string(reinterpret_cast<uintptr_t>(handle));
}

// The Windows rules for one word of a command line, as CommandLineToArgvW
// and the C runtime split it
std::wstring quoted(std::wstring const &word)
{
	if (!word.empty() && (word.find_first_of(L" \t\n\v\"") == std::wstring::npos))
		return word;
	std::wstring result = L"\"";
	size_t backslashes = 0;
	for (wchar_t const c : word)
	{
		if (c == L'\\')
		{
			backslashes++;
			continue;
		}
		if (c == L'"')
			result.append(backslashes * 2 + 1, L'\\');
		else
			result.append(backslashes, L'\\');
		backslashes = 0;
		result += c;
	}
	result.append(backslashes * 2, L'\\');
	return result + L"\"";
}

// One of this process's standard handles for the child, inheritable:
// a copy, which copies collects for closing, or the null device when
// this process has none
HANDLE child_standard_handle(DWORD which, HANDLE null_device, std::vector<HANDLE> &copies)
{
	HANDLE const handle = GetStdHandle(which);
	if (!handle || (handle == INVALID_HANDLE_VALUE) || (GetFileType(handle) == FILE_TYPE_UNKNOWN))
		return null_device;
	HANDLE copy = nullptr;
	if (!DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS))
		return null_device;
	copies.push_back(copy);
	return copy;
}

} // anonymous namespace


namespace pi_system {

pi_shared *shared_memory(std::string &error)
{
	if (s_shared)
		return s_shared;

	HANDLE const section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(pi_shared), nullptr);
	if (!section)
	{
		error = system_message(GetLastError());
		return nullptr;
	}
	void *const memory = MapViewOfFile(section, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(pi_shared));
	if (!memory)
	{
		error = system_message(GetLastError());
		CloseHandle(section);
		return nullptr;
	}
	s_shared = new (memory) pi_shared();
	s_section = section;
	return s_shared;
}


std::filesystem::path find_helper()
{
	HMODULE engine = nullptr;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(&s_shared), &engine))
		return std::filesystem::path();
	std::wstring name(MAX_PATH, L'\0');
	while (true)
	{
		DWORD const length = GetModuleFileNameW(engine, name.data(), DWORD(name.size()));
		if (!length)
			return std::filesystem::path();
		if (length < name.size())
		{
			name.resize(length);
			break;
		}
		name.resize(name.size() * 2);
	}
	std::filesystem::path const folder = std::filesystem::path(name).parent_path();
	for (std::filesystem::path const &candidate : { folder / "pinesy-pi.exe", folder / "build-win" / "pinesy-pi.exe" })
	{
		std::error_code ec;
		if (std::filesystem::is_regular_file(candidate, ec))
			return candidate.lexically_normal();
	}
	return std::filesystem::path();
}


std::string start_child(std::filesystem::path const &helper, std::vector<std::string> const &args)
{
	std::string error;
	SOCKET uart[2], control[2];
	if (!socket_pair(uart, error))
		return error;
	if (!socket_pair(control, error))
	{
		close_socket(uart[0]);
		close_socket(uart[1]);
		return error;
	}

	// the child's ends, and the section, become inheritable; the handle
	// list below gives the child these and its standard handles only
	HANDLE const child_uart = reinterpret_cast<HANDLE>(uart[1]);
	HANDLE const child_control = reinterpret_cast<HANDLE>(control[1]);
	SetHandleInformation(child_uart, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	SetHandleInformation(child_control, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	SetHandleInformation(s_section, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

	auto close_child_ends = [&]
	{
		SetHandleInformation(s_section, HANDLE_FLAG_INHERIT, 0);
		close_socket(uart[1]);
		close_socket(control[1]);
	};

	// stdin is the null device; stdout and stderr are this process's,
	// so QEMU's messages go where the engine's go
	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), nullptr, TRUE };
	HANDLE const null_device = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
			&inherit, OPEN_EXISTING, 0, nullptr);
	std::vector<HANDLE> copies;
	STARTUPINFOEXW startup = {};
	startup.StartupInfo.cb = sizeof(startup);
	startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startup.StartupInfo.hStdInput = null_device;
	startup.StartupInfo.hStdOutput = child_standard_handle(STD_OUTPUT_HANDLE, null_device, copies);
	startup.StartupInfo.hStdError = child_standard_handle(STD_ERROR_HANDLE, null_device, copies);
	std::vector<HANDLE> inherited = { child_uart, child_control, s_section };
	if (null_device != INVALID_HANDLE_VALUE)
		inherited.push_back(null_device);
	inherited.insert(inherited.end(), copies.begin(), copies.end());

	SIZE_T size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
	std::vector<uint8_t> attributes(size);
	startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
	bool ok = InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size)
			&& UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
					inherited.size() * sizeof(HANDLE), nullptr, nullptr);

	// pinesy-pi --link=<uart>,<control>,<section> <QEMU's command line>
	std::wstring line = quoted(helper.wstring());
	line += L" " + quoted(wide("--link=" + handle_text(child_uart) + "," + handle_text(child_control) + "," + handle_text(s_section)));
	for (std::string const &arg : args)
		line += L" " + quoted(wide(arg));

	if (!s_job)
	{
		s_job = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (s_job)
			SetInformationJobObject(s_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
	}

	PROCESS_INFORMATION process = {};
	DWORD start_error = 0;
	if (ok)
	{
		ok = CreateProcessW(helper.wstring().c_str(), line.data(), nullptr, nullptr, TRUE,
				CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
				&startup.StartupInfo, &process);
		if (!ok)
			start_error = GetLastError();
	}
	else
	{
		start_error = GetLastError();
	}
	DeleteProcThreadAttributeList(startup.lpAttributeList);
	for (HANDLE const copy : copies)
		CloseHandle(copy);
	if (null_device != INVALID_HANDLE_VALUE)
		CloseHandle(null_device);
	close_child_ends();

	if (!ok)
	{
		close_socket(uart[0]);
		close_socket(control[0]);
		return "cannot start " + helper.string() + ": " + system_message(start_error);
	}

	if (s_job)
		AssignProcessToJobObject(s_job, process.hProcess);
	ResumeThread(process.hThread);
	CloseHandle(process.hThread);

	u_long nonblocking = 1;
	ioctlsocket(uart[0], FIONBIO, &nonblocking);

	s_process = process.hProcess;
	s_uart = uart[0];
	s_control = control[0];
	return std::string();
}


bool control_send(uint8_t const *data, size_t length)
{
	if (s_control == INVALID_SOCKET)
		return false;
	size_t sent = 0;
	while (sent < length)
	{
		int const actual = send(s_control, reinterpret_cast<char const *>(data + sent), int(length - sent), 0);
		if (actual <= 0)
			return false;
		sent += size_t(actual);
	}
	return true;
}


bool control_read(uint8_t *data, size_t length)
{
	while (length)
	{
		int const actual = recv(s_control, reinterpret_cast<char *>(data), int(length), 0);
		if (actual <= 0)
			return false;
		data += actual;
		length -= size_t(actual);
	}
	return true;
}


void control_shutdown()
{
	if (s_control != INVALID_SOCKET)
		shutdown(s_control, SD_SEND);
}


bool wait_child(std::chrono::steady_clock::duration timeout)
{
	if (!s_process)
		return true;
	auto const milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
	DWORD const wait = (milliseconds >= INFINITE) ? INFINITE : DWORD(milliseconds);
	if (WaitForSingleObject(s_process, wait) != WAIT_OBJECT_0)
		return false;
	CloseHandle(s_process);
	s_process = nullptr;
	return true;
}


void kill_child()
{
	if (!s_process)
		return;
	TerminateProcess(s_process, 1);
	wait_child(std::chrono::hours(1));
}


void close_links()
{
	close_socket(s_control);
	close_socket(s_uart);
}


bool uart_open()
{
	return s_uart != INVALID_SOCKET;
}


size_t uart_send(uint8_t const *data, size_t length)
{
	if (s_uart == INVALID_SOCKET)
		return 0;
	int const actual = send(s_uart, reinterpret_cast<char const *>(data), int(length), 0);
	return (actual > 0) ? size_t(actual) : 0;
}


size_t uart_receive(uint8_t *data, size_t length)
{
	if (s_uart == INVALID_SOCKET)
		return 0;
	int const actual = recv(s_uart, reinterpret_cast<char *>(data), int(length), 0);
	return (actual > 0) ? size_t(actual) : 0;
}


// Windows has no fmemopen(): a temporary file, which the C runtime
// deletes when it closes
FILE *memory_file(void *data, size_t size)
{
	FILE *const file = std::tmpfile();
	if (!file)
		return nullptr;
	if ((std::fwrite(data, 1, size, file) != size) || std::fseek(file, 0, SEEK_SET))
	{
		std::fclose(file);
		return nullptr;
	}
	return file;
}


std::filesystem::path temporary_folder()
{
	std::error_code ec;
	std::filesystem::path const base = std::filesystem::temp_directory_path(ec);
	return ec ? std::filesystem::path() : base / ("pinesy-pi-" + std::to_string(GetCurrentProcessId()));
}


std::string gdb_port_check(char const *host, int port)
{
	if ((port < 1) || (port > 65535))
		return "Pi GDB port " + std::to_string(port) + " is not between 1 and 65535";
	if (!winsock())
		return "Windows Sockets did not start";

	addrinfo hints = {};
	hints.ai_flags = AI_PASSIVE;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo *res = nullptr;
	std::string const service = std::to_string(port);
	int const rc = getaddrinfo(*host ? host : nullptr, service.c_str(), &hints, &res);
	if (rc)
		return std::string("cannot find the address of ") + host + " for the Pi GDB port: " + system_message(DWORD(rc));

	std::string err;
	for (addrinfo const *e = res; e && err.empty(); e = e->ai_next)
	{
		SOCKET const sock = socket(e->ai_family, e->ai_socktype, e->ai_protocol);
		if (sock == INVALID_SOCKET)
			continue; // QEMU skips an address family the system does not have
		// as QEMU's own listener does: no other program can share the port
		BOOL const one = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char const *>(&one), sizeof(one));
		if (e->ai_family == AF_INET6)
			setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<char const *>(&one), sizeof(one));
		if (bind(sock, e->ai_addr, int(e->ai_addrlen)) || listen(sock, 1))
		{
			int const binderr = WSAGetLastError();
			char addr[NI_MAXHOST];
			if (getnameinfo(e->ai_addr, socklen_t(e->ai_addrlen), addr, sizeof(addr), nullptr, 0, NI_NUMERICHOST))
				std::snprintf(addr, sizeof(addr), "%s", host);
			err = "cannot use Pi GDB port " + std::to_string(port) + " on " + addr + ": " + system_message(DWORD(binderr));
		}
		closesocket(sock);
	}
	freeaddrinfo(res);
	return err;
}

} // namespace pi_system

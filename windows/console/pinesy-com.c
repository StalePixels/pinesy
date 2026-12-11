// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy-com.c - Pinesy.com, the console twin of Pinesy.exe
//
//  Pinesy.exe is a windowed program, so Command Prompt and
//  PowerShell do not wait for it and show none of its output.
//  This console program sits beside it as Pinesy.com, which a
//  shell finds first for "Pinesy" (PATHEXT has .COM before
//  .EXE). It starts Pinesy.exe with the same command line and
//  its own standard input, output and error, waits for it, and
//  exits with its exit code. A Job Object ends Pinesy.exe when
//  this program ends in any way, Ctrl+C and a closed console
//  included, as a headless run ends on the other platforms.
//  With no arguments, Pinesy.exe starts the app, which this
//  program starts and leaves running.
//
//============================================================

#include <windows.h>

#include <wchar.h>

// The command line without the program's own name, as the C runtime
// splits it: a quoted name ends at the next quote, any other at the
// first space or tab.
static const wchar_t *arguments_after_name(const wchar_t *line)
{
	if (*line == L'"')
	{
		line++;
		while (*line && *line != L'"')
			line++;
		if (*line)
			line++;
	}
	else
	{
		while (*line && *line != L' ' && *line != L'\t')
			line++;
	}
	while (*line == L' ' || *line == L'\t')
		line++;
	return line;
}

static void fail(const wchar_t *what)
{
	DWORD error = GetLastError();
	wchar_t *text = NULL;
	FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
			error, 0, (wchar_t *)&text, 0, NULL);
	fwprintf(stderr, L"Pinesy: %ls: %ls", what, text ? text : L"unknown error\n");
	LocalFree(text);
}

int wmain(void)
{
	// Pinesy.exe, beside this program
	static wchar_t program[32768];
	DWORD length = GetModuleFileNameW(NULL, program, ARRAYSIZE(program));
	if (length == 0 || length >= ARRAYSIZE(program) - 4)
	{
		fail(L"cannot find its own path");
		return 1;
	}
	wchar_t *dot = wcsrchr(program, L'.');
	wchar_t *slash = wcsrchr(program, L'\\');
	if (!dot || (slash && dot < slash))
		dot = program + length;
	wcscpy(dot, L".exe");

	const wchar_t *rest = arguments_after_name(GetCommandLineW());
	size_t size = wcslen(program) + wcslen(rest) + 4;
	wchar_t *line = HeapAlloc(GetProcessHeap(), 0, size * sizeof(wchar_t));
	if (!line)
		return 1;
	swprintf(line, size, L"\"%ls\" %ls", program, rest);

	if (*rest == L'\0')
	{
		STARTUPINFOW startup = { 0 };
		startup.cb = sizeof(startup);
		PROCESS_INFORMATION process;
		if (!CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
		{
			fail(L"cannot start Pinesy.exe");
			return 1;
		}
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		return 0;
	}

	// Pinesy.exe ends with this program
	HANDLE job = CreateJobObjectW(NULL, NULL);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (job)
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

	STARTUPINFOW startup = { 0 };
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	PROCESS_INFORMATION process;
	if (!CreateProcessW(program, line, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &startup, &process))
	{
		fail(L"cannot start Pinesy.exe");
		return 1;
	}
	if (job)
		AssignProcessToJobObject(job, process.hProcess);
	ResumeThread(process.hThread);
	CloseHandle(process.hThread);

	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD code = 1;
	GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	return (int)code;
}

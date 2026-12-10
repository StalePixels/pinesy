// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  windowsstderr.cpp - the stderr calls, on Windows
//
//  Windows has no capture: pinesy_stderr_capture() says that
//  it could not start, and the other calls do what pinesy.h
//  says they do without a capture. stderr stays as it is.
//
//============================================================

#include "pinesy.h"

extern "C" int pinesy_stderr_capture(void)
{
	return 0;
}

extern "C" unsigned long long pinesy_stderr_text(pinesy_text_fn fn, void *context)
{
	if (fn != nullptr)
		fn(context, "");
	return 0;
}

extern "C" void pinesy_stderr_listen(pinesy_stderr_fn fn, void *context)
{
}

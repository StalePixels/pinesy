// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pi_none.cpp - the engine's Pi calls, in a build without
//  the nextpi card (Windows)
//
//  MAME leaves the card out on Windows, so no Pi ever starts.
//  This file has the calls the engine itself makes
//  (pinesymain.cpp), in place of pi_client.cpp.
//
//============================================================

#include "pinesy_pi.h"

void pinesy_pi_stop()
{
}

bool pinesy_pi_waiting()
{
	return false;
}

bool pinesy_pi_continue()
{
	return false;
}

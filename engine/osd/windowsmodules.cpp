// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  windowsmodules.cpp - OSD modules the Cocoa OSD needs, on Windows
//
//  osd_common_t registers the Cocoa OSD's modules by name. The
//  joystick modules from src/osd/modules use macOS frameworks,
//  so they are not built and this file defines the same module
//  names instead, both not supported: Windows has no joysticks.
//  hostmonitor.cpp defines MONITOR_MAC on every platform.
//
//============================================================

#include "modules/osdmodule.h"
#include "modules/input/input_module.h"
#include "modules/lib/osdobj_common.h"

#include "osdcore.h"

#include <memory>


namespace osd {

namespace {

MODULE_NOT_SUPPORTED(joystick_input_macjoy, OSD_JOYSTICKINPUT_PROVIDER, "macjoy")
MODULE_NOT_SUPPORTED(joystick_input_macgame, OSD_JOYSTICKINPUT_PROVIDER, "macgame")

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(JOYSTICKINPUT_MACJOY, osd::joystick_input_macjoy)
MODULE_DEFINITION(JOYSTICKINPUT_MACGAME, osd::joystick_input_macgame)

// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  windowsxinput.cpp - joysticks on Windows, through XInput
//
//  The joystick provider "xinput", and the default one: each
//  XInput controller (an Xbox controller, or any gamepad in
//  XInput mode) connected when a machine starts is a joystick,
//  in the order of its XInput slot. It has six axes (both
//  sticks, and the triggers from released to fully pulled),
//  ten buttons (A, B, X, Y, the shoulders, Back, Start and the
//  stick clicks) and the D-pad as a hat. A controller that is
//  unplugged and plugged in again keeps its place; one plugged
//  in while a machine runs is used from the next start.
//
//  MAME's own XInput module needs the Windows OSD's build, so
//  this module stands in its place, as input_evdev.cpp does on
//  Linux: it is JOYSTICKINPUT_MACGAME, a module name the Cocoa
//  OSD registers. XInput's DLL is loaded when the module starts.
//
//============================================================

#include "modules/osdmodule.h"
#include "modules/input/input_module.h"

#include "emu.h"
#include "inpttype.h"

#include "modules/input/assignmenthelper.h"
#include "modules/input/input_common.h"
#include "osdmac.h"

#include "util/strformat.h"

#include <cstdint>
#include <string>
#include <utility>

#include <windows.h>
#include <xinput.h>


namespace osd {

namespace {

using get_state_fn = DWORD (WINAPI *)(DWORD, XINPUT_STATE *);

get_state_fn s_get_state = nullptr;

constexpr unsigned SLOTS = XUSER_MAX_COUNT;

// the D-pad's directions, in the order of MAME's hat items
enum { HAT_UP, HAT_DOWN, HAT_LEFT, HAT_RIGHT };

// A trigger reads from released to fully pulled; MAME's absolute axes
// run from INPUT_ABSOLUTE_MIN to INPUT_ABSOLUTE_MAX.
std::int32_t trigger_axis(BYTE value)
{
	return normalize_absolute_axis(value, 0, 255);
}

std::int32_t stick_axis(SHORT value)
{
	return normalize_absolute_axis(value, -32768, 32767);
}


//============================================================
//  xinput_joystick_device
//============================================================

class xinput_joystick_device : public device_info, protected joystick_assignment_helper
{
public:
	xinput_joystick_device(std::string &&name, std::string &&id, input_module &module, unsigned slot) :
		device_info(std::move(name), std::move(id), module),
		m_slot(slot)
	{
	}

	virtual void poll(bool relative_reset) override
	{
		XINPUT_STATE state;
		if (!s_get_state || (s_get_state(m_slot, &state) != ERROR_SUCCESS))
		{
			clear_state();
			return;
		}

		XINPUT_GAMEPAD const &pad = state.Gamepad;
		m_axes[0] = stick_axis(pad.sThumbLX);
		m_axes[1] = -stick_axis(pad.sThumbLY);    // XInput's up is positive, MAME's down
		m_axes[2] = stick_axis(pad.sThumbRX);
		m_axes[3] = -stick_axis(pad.sThumbRY);
		m_axes[4] = trigger_axis(pad.bLeftTrigger);
		m_axes[5] = trigger_axis(pad.bRightTrigger);
		for (unsigned i = 0; i < BUTTONS; i++)
			m_buttons[i] = (pad.wButtons & s_buttons[i].mask) ? 0x80 : 0x00;
		m_hat[HAT_UP] = (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP) ? 0x80 : 0x00;
		m_hat[HAT_DOWN] = (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) ? 0x80 : 0x00;
		m_hat[HAT_LEFT] = (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) ? 0x80 : 0x00;
		m_hat[HAT_RIGHT] = (pad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) ? 0x80 : 0x00;
	}

	virtual void reset() override
	{
		clear_state();
	}

	virtual void configure(input_device &device) override
	{
		input_device::assignment_vector assignments;

		static char const *const axis_names[AXES] = { "Left Stick X", "Left Stick Y", "Right Stick X", "Right Stick Y",
				"Left Trigger", "Right Trigger" };
		static input_item_id const axis_items[AXES] = { ITEM_ID_XAXIS, ITEM_ID_YAXIS, ITEM_ID_RXAXIS, ITEM_ID_RYAXIS,
				ITEM_ID_ZAXIS, ITEM_ID_RZAXIS };
		input_item_id axes[AXES];
		for (unsigned i = 0; i < AXES; i++)
			axes[i] = device.add_item(axis_names[i], std::string_view(), axis_items[i],
					generic_axis_get_state<std::int32_t>, &m_axes[i]);

		input_item_id buttons[BUTTONS];
		for (unsigned i = 0; i < BUTTONS; i++)
			buttons[i] = device.add_item(s_buttons[i].name, std::string_view(), input_item_id(ITEM_ID_BUTTON1 + i),
					generic_button_get_state<std::uint8_t>, &m_buttons[i]);

		static char const *const directions[4] = { "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right" };
		input_item_id hat[4];
		for (int dir = 0; dir < 4; dir++)
			hat[dir] = device.add_item(directions[dir], std::string_view(), input_item_id(ITEM_ID_HAT1UP + dir),
					generic_button_get_state<std::uint8_t>, &m_hat[dir]);

		// the left stick and the D-pad move; the face buttons, then the
		// shoulders, are the action buttons; A selects in the UI and
		// Back goes back
		add_directional_assignments(assignments, axes[0], axes[1], hat[HAT_LEFT], hat[HAT_RIGHT], hat[HAT_UP], hat[HAT_DOWN]);
		for (unsigned i = 0; i < 6; i++)
			add_button_assignment(assignments, ioport_type(IPT_BUTTON1 + i), { buttons[i] });
		add_button_assignment(assignments, IPT_START, { buttons[7] });
		add_button_assignment(assignments, IPT_SELECT, { buttons[6] });
		add_button_assignment(assignments, IPT_UI_SELECT, { buttons[0] });
		add_button_assignment(assignments, IPT_UI_BACK, { buttons[6] });

		device.set_default_assignments(std::move(assignments));
	}

private:
	static constexpr unsigned AXES = 6;
	static constexpr unsigned BUTTONS = 10;

	struct button_info
	{
		WORD mask;
		char const *name;
	};

	static constexpr button_info s_buttons[BUTTONS] = {
		{ XINPUT_GAMEPAD_A, "A" },
		{ XINPUT_GAMEPAD_B, "B" },
		{ XINPUT_GAMEPAD_X, "X" },
		{ XINPUT_GAMEPAD_Y, "Y" },
		{ XINPUT_GAMEPAD_LEFT_SHOULDER, "Left Shoulder" },
		{ XINPUT_GAMEPAD_RIGHT_SHOULDER, "Right Shoulder" },
		{ XINPUT_GAMEPAD_BACK, "Back" },
		{ XINPUT_GAMEPAD_START, "Start" },
		{ XINPUT_GAMEPAD_LEFT_THUMB, "Left Stick" },
		{ XINPUT_GAMEPAD_RIGHT_THUMB, "Right Stick" },
	};

	void clear_state()
	{
		for (auto &axis : m_axes)
			axis = 0;
		for (auto &button : m_buttons)
			button = 0;
		for (auto &dir : m_hat)
			dir = 0;
	}

	unsigned m_slot;
	std::int32_t m_axes[AXES] = { };
	std::uint8_t m_buttons[BUTTONS] = { };
	std::uint8_t m_hat[4] = { };
};


//============================================================
//  joystick_input_xinput
//============================================================

class joystick_input_xinput : public input_module_impl<xinput_joystick_device, mac_osd_interface>
{
public:
	joystick_input_xinput() :
		input_module_impl<xinput_joystick_device, mac_osd_interface>(OSD_JOYSTICKINPUT_PROVIDER, "xinput")
	{
	}

	virtual void input_init(running_machine &machine) override
	{
		input_module_impl<xinput_joystick_device, mac_osd_interface>::input_init(machine);

		// xinput1_4.dll is in Windows 8 and later; xinput9_1_0.dll in every
		// Windows since Vista
		if (!m_library)
			m_library = LoadLibraryW(L"xinput1_4.dll");
		if (!m_library)
			m_library = LoadLibraryW(L"xinput9_1_0.dll");
		if (!m_library)
		{
			osd_printf_verbose("xinput: XInput is not on this system, so there are no joysticks\n");
			return;
		}
		s_get_state = reinterpret_cast<get_state_fn>(reinterpret_cast<void *>(GetProcAddress(m_library, "XInputGetState")));
		if (!s_get_state)
			return;

		for (unsigned slot = 0; slot < SLOTS; slot++)
		{
			XINPUT_STATE state;
			if (s_get_state(slot, &state) != ERROR_SUCCESS)
				continue;
			create_device<xinput_joystick_device>(
					DEVICE_CLASS_JOYSTICK,
					util::string_format("XInput Controller %u", slot + 1),
					util::string_format("XInput %u", slot + 1),
					slot);
			osd_printf_verbose("xinput: controller in slot %u\n", slot + 1);
		}
	}

	virtual void exit() override
	{
		input_module_impl<xinput_joystick_device, mac_osd_interface>::exit();
		s_get_state = nullptr;
		if (m_library)
		{
			FreeLibrary(m_library);
			m_library = nullptr;
		}
	}

private:
	HMODULE m_library = nullptr;
};

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(JOYSTICKINPUT_MACGAME, osd::joystick_input_xinput)

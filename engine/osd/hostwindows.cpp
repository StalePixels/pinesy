// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  hostwindows.cpp - the Cocoa OSD's window layer, on a Windows host
//
//  The Cocoa OSD (src/osd/mac) reaches the platform only
//  through a set of C functions. hostview.mm makes them on a
//  host NSView and hostlinux.cpp for a GTK or Qt host; this
//  file makes them for a Windows host, the same way as on
//  Linux. MAME renders in software and passes each frame to the
//  host, which draws it. The host's events run through its pump
//  function. The host owns the windows, window order and
//  fullscreen, so those calls do nothing here. MAME's pointer
//  requests go to the host from pinesymain.cpp. It calls no
//  Windows function.
//
//============================================================

#include "pinesy.h"

#include "hostmonitor.h"

#include <cstdint>
#include <iterator>


//============================================================
//  host and surfaces
//============================================================

namespace {

// one per MAME window
struct host_surface
{
	bool shown;     // the host shows this window
	int width;      // size used when the host does not show it
	int height;
	int frame_width = 0;    // the frame size last sent to the host
	int frame_height = 0;
};

pinesy_host s_host = {};
bool s_view_in_use = false;
bool s_focused = true;

// the host's view, as pinesy_view_size() last gave it; 0 until then
int s_view_width = 0;
int s_view_height = 0;
int s_view_pixel_width = 0;
int s_view_pixel_height = 0;

} // anonymous namespace

// in pinesymain.cpp
void pinesy_retry_exit();
void pinesy_poll_pointer();
void pinesy_render_size(void *wincontroller, int &width, int &height);
void pinesy_fill_frame(void *wincontroller);
void pinesy_release_keys();

void pinesy_attach_host(const pinesy_host *host)
{
	if (host != nullptr)
		s_host = *host;
	else
		s_host = pinesy_host{};
	s_view_in_use = false;
	s_focused = true;
}

extern "C" void pinesy_view_size(int width, int height, int pixel_width, int pixel_height)
{
	s_view_width = width;
	s_view_height = height;
	s_view_pixel_width = pixel_width;
	s_view_pixel_height = pixel_height;
}

extern "C" void pinesy_focus(int focused)
{
	// keys let go in another window never reach MAME
	if (s_focused && !focused)
		pinesy_release_keys();
	s_focused = focused != 0;
}

void *CreateMAMEWindow(const char *title, int x, int y, int w, int h, bool isFullscreen, uint32_t displayID, bool headless)
{
	host_surface *surface = new host_surface{ false, w, h };

	// the host shows the first window that has a picture; the view
	// gets its size from the first frame (MacWindowGetSizePixels)
	if (!headless && !s_view_in_use && (s_host.view != nullptr))
	{
		surface->shown = true;
		s_view_in_use = true;
	}

	return surface;
}

void MacDestroyWindow(void *wincontroller)
{
	host_surface *surface = (host_surface *)wincontroller;

	if (surface->shown)
		s_view_in_use = false;
	delete surface;
}

// the native handle bgfx and the input code ask for; there is none
void *GetOSWindow(void *wincontroller)
{
	return nullptr;
}

void *GetOSStandardWindow(void *wincontroller)
{
	return nullptr;
}

void MacWindowGetSize(void *wincontroller, int *width, int *height)
{
	host_surface *surface = (host_surface *)wincontroller;

	if (surface->shown && (s_view_width > 0) && (s_view_height > 0))
	{
		*width = s_view_width;
		*height = s_view_height;
		return;
	}

	*width = surface->width;
	*height = surface->height;
}

void MacWindowGetSizePixels(void *wincontroller, int *width, int *height)
{
	host_surface *surface = (host_surface *)wincontroller;

	if (surface->shown && (s_view_pixel_width > 0) && (s_view_pixel_height > 0))
	{
		*width = s_view_pixel_width;
		*height = s_view_pixel_height;
		pinesy_render_size(wincontroller, *width, *height);

		// The first frame size, and each new one (a new screen mode),
		// goes to the host, which sizes its window for it.
		if ((*width != surface->frame_width) || (*height != surface->frame_height))
		{
			if (surface->frame_width == 0)
				pinesy_fill_frame(wincontroller);
			surface->frame_width = *width;
			surface->frame_height = *height;
			if (s_host.aspect != nullptr)
				s_host.aspect(s_host.context, *width, *height);
			if (s_host.size != nullptr)
				s_host.size(s_host.context, *width, *height);
		}
		return;
	}

	*width = surface->width;
	*height = surface->height;
}


//============================================================
//  frames
//============================================================

// hand a BGRX software-rendered frame to the host
void MacBlitVideoFrame(void *wincontroller, const void *bits, int width, int height, int pitch)
{
	if (s_host.frame != nullptr)
		s_host.frame(s_host.context, bits, width, height, pitch * 4);
}


//============================================================
//  event pump
//============================================================

// Runs the host's events once. The host's views get their key events
// here and send them back through pinesy_key().
void MacPollInputs()
{
	if (s_host.pump != nullptr)
		s_host.pump(s_host.context);

	pinesy_retry_exit();
	pinesy_poll_pointer();
}

bool MacAppHasFocus()
{
	return s_focused;
}


//============================================================
//  displays: one, of a fixed size, as the host places the
//  windows itself
//============================================================

uint32_t MacDisplayIDForWindow(void *wincontroller)
{
	return 0;
}

bool MacGetDisplayWorkArea(uint32_t displayID, int *x, int *y, int *width, int *height)
{
	return false;
}

bool host_display_area(osd_rect &area, osd_rect &work)
{
	return false;
}


//============================================================
//  window shape: passed to the host for its view
//============================================================

// The view's shape and size come from the frame (MacWindowGetSizePixels),
// so MAME's own requests are not passed on.
void MacSetWindowAspectRatio(void *wincontroller, int width, int height) { }

void MacSetWindowContentSize(void *wincontroller, int width, int height) { }


//============================================================
//  owned by the host: window order, fullscreen; the pointer
//  goes to the host from pinesymain.cpp
//============================================================

void MacOrderWindowFront(void *wincontroller) { }
void MacSetWindowMinSize(void *wincontroller, int width, int height) { }
void MacSetFullscreen(void *wincontroller, bool fullscreen, uint32_t displayID) { }

// the pointer's position over the view, which MAME's lightgun reads;
// the host does not give it
bool MacGetPointerPosition(void *wincontroller, int *outx, int *outy) { return false; }


//============================================================
//  keyboard: Windows scan codes to macOS virtual key codes
//============================================================

namespace {

// indexed by the scan code of a key that is not extended; -1 where
// the Cocoa OSD's keyboard has no key. Scroll Lock, Pause and Print
// Screen sit where an Apple extended keyboard has them: F14, F15, F13.
constexpr int16_t s_scan_to_mac[] =
{
	-1,   0x35, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16,  // 0x00: -, Esc, 1-6
	0x1a, 0x1c, 0x19, 0x1d, 0x1b, 0x18, 0x33, 0x30,  // 0x08: 7-0, -, =, Backspace, Tab
	0x0c, 0x0d, 0x0e, 0x0f, 0x11, 0x10, 0x20, 0x22,  // 0x10: Q W E R T Y U I
	0x1f, 0x23, 0x21, 0x1e, 0x24, 0x3b, 0x00, 0x01,  // 0x18: O P [ ] Enter LCtrl A S
	0x02, 0x03, 0x05, 0x04, 0x26, 0x28, 0x25, 0x29,  // 0x20: D F G H J K L ;
	0x27, 0x32, 0x38, 0x2a, 0x06, 0x07, 0x08, 0x09,  // 0x28: ' ` LShift \ Z X C V
	0x0b, 0x2d, 0x2e, 0x2b, 0x2f, 0x2c, 0x3c, 0x43,  // 0x30: B N M , . / RShift KP*
	0x3a, 0x31, 0x39, 0x7a, 0x78, 0x63, 0x76, 0x60,  // 0x38: LAlt Space Caps F1-F5
	0x61, 0x62, 0x64, 0x65, 0x6d, 0x71, 0x6b, 0x59,  // 0x40: F6-F10 Pause ScrollLock KP7
	0x5b, 0x5c, 0x4e, 0x56, 0x57, 0x58, 0x45, 0x53,  // 0x48: KP8 KP9 KP- KP4 KP5 KP6 KP+ KP1
	0x54, 0x55, 0x52, 0x41, 0x69, -1,   0x0a, 0x67,  // 0x50: KP2 KP3 KP0 KP. SysRq - 102nd F11
	0x6f, 0x51, -1,   -1,   -1,   -1,   -1,   -1,    // 0x58: F12 KP=
	-1,   -1,   -1,   -1,   0x69, 0x6b, 0x71, 0x6a,  // 0x60: - - - - F13-F16
	0x40, 0x4f, 0x50, 0x5a,                          // 0x68: F17-F20
};

// the extended keys, which a key message marks with 0x100
struct extended_key
{
	int16_t scan;
	int16_t mac;
};

constexpr extended_key s_extended_to_mac[] =
{
	{ 0x1c, 0x4c },     // KPEnter
	{ 0x1d, 0x3e },     // RCtrl
	{ 0x35, 0x4b },     // KP/
	{ 0x36, 0x3c },     // RShift
	{ 0x37, 0x69 },     // Print Screen
	{ 0x38, 0x3d },     // RAlt
	{ 0x45, 0x47 },     // NumLock
	{ 0x46, 0x71 },     // Break
	{ 0x47, 0x73 },     // Home
	{ 0x48, 0x7e },     // Up
	{ 0x49, 0x74 },     // PgUp
	{ 0x4b, 0x7b },     // Left
	{ 0x4d, 0x7c },     // Right
	{ 0x4f, 0x77 },     // End
	{ 0x50, 0x7d },     // Down
	{ 0x51, 0x79 },     // PgDn
	{ 0x52, 0x72 },     // Ins
	{ 0x53, 0x75 },     // Del
	{ 0x5b, 0x37 },     // LWin
	{ 0x5c, 0x36 },     // RWin
	{ 0x5d, 0x6e },     // Menu
};

} // anonymous namespace

// keycode is HIWORD(lParam) & 0x1ff of a key message: the scan code,
// with 0x100 set for an extended key
int pinesy_mac_keycode(int keycode)
{
	if ((keycode >= 0) && (keycode < int(std::size(s_scan_to_mac))))
		return s_scan_to_mac[keycode];
	if ((keycode >= 0x100) && (keycode < 0x200))
	{
		for (const extended_key &key : s_extended_to_mac)
			if (key.scan == keycode - 0x100)
				return key.mac;
	}
	return -1;
}

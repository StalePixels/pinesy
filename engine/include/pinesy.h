// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  pinesy.h - C interface between MAME and a native host
//
//  The host is a native application: Cocoa on macOS, GTK or Qt
//  on Linux, WinUI on Windows. It owns the windows and the
//  menus. MAME runs on the main thread inside pinesy_run() and
//  keeps its own main loop; while it runs it pumps the host's
//  events, so the host's UI stays live, also while the debugger
//  has the machine stopped. On macOS MAME pumps AppKit itself;
//  on Linux and Windows it calls the host's pump function.
//
//============================================================

#ifndef MAME_OSD_PINESY_PINESY_H
#define MAME_OSD_PINESY_PINESY_H

#ifdef __cplusplus
extern "C" {
#endif

// Called after each frame is drawn. pixels is BGRX, 4 bytes per
// pixel, top row first, pitch bytes per row. Rows can be padded, so
// pitch can be more than width * 4. It is valid only during the call.
// May be null.
typedef void (*pinesy_frame_fn)(void *context, const void *pixels, int width, int height, int pitch);

// Receives one complete UTF-8 JSON document. Valid only during the call.
typedef void (*pinesy_text_fn)(void *context, const char *text);

// Receives one line of MAME output. channel is MAME's osd_output_channel:
// 0 error, 1 warning, 2 info, 3 debug, 4 verbose, 5 log.
typedef void (*pinesy_output_fn)(void *context, int channel, const char *text);

// Receives a width and a height, in pixels.
typedef void (*pinesy_size_fn)(void *context, int width, int height);

// Runs the host's pending events once, without waiting.
typedef void (*pinesy_pump_fn)(void *context);

// What the host does with the system pointer over its view: hide is 1
// when the pointer is hidden there, capture is 1 when the pointer is
// held in the view, so that it cannot leave while the host goes on
// sending its movement.
typedef void (*pinesy_pointer_fn)(void *context, int hide, int capture);

// Receives a yes (1) or a no (0).
typedef void (*pinesy_flag_fn)(void *context, int value);

typedef struct pinesy_host
{
	// macOS: the NSView that shows the first screen. MAME sets the
	// frame as the contents of its layer, which draws it where
	// pinesy_frame_rect() says. The host keeps the view alive for the
	// whole run.
	// Linux and Windows: any non-null value says that the host shows
	// the first screen; the host draws each frame it gets in its view, where
	// pinesy_frame_rect() says. With a view, MAME renders the frame at
	// the visible area of the machine's first screen times a whole
	// number on each axis, so each machine pixel is the same number of
	// frame pixels wide and high: of the multiples that fit in 800 x
	// 900, the one with the shape closest to MAME's view of the
	// machine, and of equal ones the smaller. The picture fills the
	// frame, as with MAME's -nokeepaspect. May be null: then MAME
	// renders at its own size and only calls frame.
	void *view;

	pinesy_frame_fn frame;

	// Receives MAME's output while it runs. May be null. MAME still
	// prints the output as it does without a host.
	pinesy_output_fn output;

	// The frame's size, in pixels: aspect gives the shape to keep when
	// the user resizes the window, size the frame to size the window
	// for (pinesy_core_window_size() in the core gives the window's
	// size). MAME calls both with the first frame, and again when the
	// frame's size changes (screen mode, rotation). A resize by the
	// user brings no call. Either may be null.
	pinesy_size_fn aspect;
	pinesy_size_fn size;

	// Linux and Windows: runs the host's toolkit events
	// (g_main_context_iteration, QCoreApplication::processEvents, the
	// Win32 message queue). macOS ignores it. May be null.
	pinesy_pump_fn pump;

	// MAME's pointer requests. While the pointer is over the view
	// (pinesy_mouse_inside), MAME asks to hide it in a run with -mouse
	// or -lightgun, and to capture it in a run with -mouse. It asks to
	// show and release it when the app loses the focus, when MAME's
	// menu opens, and at the end of the run. MAME's UI Release Pointer
	// key (Command+Shift+M on macOS and Ctrl+Shift+M on Linux by
	// default, set in MAME's Input menu) or pinesy_toggle_pointer()
	// shows and frees a captured pointer, and the machine gets no mouse
	// input until the same key, pinesy_toggle_pointer() or a click in
	// the view grabs it again; that click does not reach the machine. A call comes only when either value changes. MAME's
	// debugger, while enabled, makes no requests. May be null.
	pinesy_pointer_fn pointer;

	// A CPU of the machine is stopped and waits (1), or none is (0):
	// the Next stopped in MAME's debugger, or the Pi of the nextpi card
	// waiting at its first instruction (-pi_gdb_wait) or stopped by its
	// GDB stub. pinesy_continue() continues them. Each run starts with
	// none stopped, and a run that ends while one is stopped gets a 0.
	// A call comes only when the value changes. May be null.
	pinesy_flag_fn stopped;

	void *context;
} pinesy_host;

// Runs MAME with a command line, as `mame` would get it without the
// program name: for example { "tbblue", "-pi", "nextpi.img" }.
// Main thread only. Returns when MAME exits, with MAME's exit code.
// host may be null.
int pinesy_run(int argc, const char *const argv[], const pinesy_host *host);

// Asks the running machine to exit. Returns 1 while pinesy_run() runs.
// A request made before the machine has started is kept, and the
// machine exits as soon as it has.
int pinesy_request_exit(void);

// Resets the running machine, as MAME's F3 (soft) and Shift+F3 (hard)
// do. A soft reset (hard 0) resets the machine's devices and keeps
// RAM. A hard reset (hard 1) starts the machine again from power-on,
// with the same command line. Returns 1 if a machine took the request,
// 0 if none is running or it has not started yet.
int pinesy_reset(int hard);

// Releases a captured pointer, or grabs it again, as MAME's UI Release
// Pointer key does (see pinesy_host.pointer). A grab moves the pointer
// into the view. Returns 1 while pinesy_run() runs.
int pinesy_toggle_pointer(void);

// Under MAME's debugger (-debug), MAME stops each new machine at its
// first instruction. With paused 0, the default, Pinesy continues it
// there, so it runs from the start; with 1 it stays stopped until the
// debugger, a GDB client or pinesy_continue() continues it. Applies to
// the runs that pinesy_run() starts after the call.
void pinesy_set_start_paused(int paused);

// Continues every stopped CPU (see pinesy_host.stopped): the Next, as
// the debugger's go command does, and the Pi, as GDB's continue command
// does. A GDB client that has one stopped is not told. Returns 1 if one
// was stopped, 0 if none was or no machine is running.
int pinesy_continue(void);

// The Lua channel: a local socket on which a program sends Lua chunks
// to run on MAME's Lua state, and gets back each chunk's output, return
// values and error (docs/lua-channel.md). address is a TCP port number
// on the loopback address, from 1 to 65535, or the path of a Unix
// domain socket; NULL or "" closes the channel. The channel listens
// while a machine runs, from the next frame or debugger wait after the
// call, and a run that starts later opens it again. The Pinesy plugin
// runs the chunks, so a run without it (-noplugin pinesy) has no
// channel. An address that cannot be listened on is reported on stderr
// and dropped. Safe to call from any thread.
void pinesy_set_lua_channel(const char *address);

// 1 when address can be given to pinesy_set_lua_channel(): a port
// number from 1 to 65535, or a path that fits a Unix domain socket's
// address. Another number is never a path.
int pinesy_lua_channel_valid(const char *address);

// Keyboard input. keycode is the key's position, not its character:
// on macOS a virtual key code (NSEvent keyCode, kVK_* in Carbon), on
// Linux an XKB keycode, the evdev code plus 8 (GTK
// gdk_key_event_get_keycode, Qt QKeyEvent::nativeScanCode, on X11 and
// on Wayland), on Windows the scan code with 0x100 added for an
// extended key (HIWORD(lParam) & 0x1ff of WM_KEYDOWN). Modifier keys
// are sent as key events too.
void pinesy_key(int keycode, int down);

// Typed characters, for text entry in MAME's own menus.
void pinesy_char(unsigned int ch);

// Mouse input, for MAME's mouse. MAME takes it only with -mouse; the
// machine reads it through its own mouse inputs, such as the Next's
// Kempston mouse. The host sends the events of its view of the first
// screen, and the movement of a drag that leaves the view.
//
// pinesy_mouse_inside: the pointer came over the view (1) or left it
// (0). Each run starts with the pointer outside. MAME hides and
// captures the pointer only while it is inside.
void pinesy_mouse_inside(int inside);

// pinesy_mouse_move: the pointer moved by dx, dy logical units, right
// and down positive. While the pointer is captured the host still
// sends the movement the mouse makes.
void pinesy_mouse_move(double dx, double dy);

// pinesy_mouse_button: button 0 is the left button, 1 the right, 2 the
// middle, and 3 and 4 the next two. Other buttons are ignored.
void pinesy_mouse_button(int button, int down);

// pinesy_mouse_wheel: the vertical wheel turned by a number of notches,
// positive away from the user. A device that scrolls smoothly sends
// parts of a notch.
void pinesy_mouse_wheel(double notches);

// Linux and Windows: the size of the host's view of the first screen,
// in logical units and in pixels. Call it before pinesy_run() and
// whenever the view changes size. macOS takes the size from the
// NSView and has no such function.
void pinesy_view_size(int width, int height, int pixel_width, int pixel_height);

// Where a host draws a frame in its view: at the frame's shape, as
// big as the view takes, centred. The rest of the view is black. All
// sizes are in pixels. Gives the rectangle in x, y, width and height,
// from the view's top left. Returns 1 when the drawn size is a whole
// multiple of the frame, so the host scales it with nearest-neighbour
// filtering and every frame pixel covers the same number of view
// pixels; 0 when it is not, and the host scales it with linear
// filtering. Returns 0, with every output 0, when a size is 0 or less
// or an output is null.
int pinesy_frame_rect(int frame_width, int frame_height, int view_width, int view_height,
		int *x, int *y, int *width, int *height);

// Linux and Windows: whether the host's window has the keyboard focus
// (1) or not (0). Without -background_input MAME ignores input while it
// has not. When the window loses the focus, MAME takes every key as
// released. Each run starts as focused. macOS asks NSApp and has no
// such function.
void pinesy_focus(int focused);

// The process's stderr, for the front ends' Error Viewer. Everything
// the process writes to file descriptor 2, from any thread, is kept:
// MAME's messages, the nextpi card's QEMU and the toolkit's own. The
// store lives as long as the process, across runs, so the text of a
// Pi that runs on after one run ends is there too.
//
// The store keeps the newest text, at most PINESY_STDERR_LIMIT bytes:
// when new text takes it past that, the oldest text is dropped, from
// the start of a line, down to three quarters of the limit.
#define PINESY_STDERR_LIMIT 1048576   // 1 MiB

// Receives new stderr text: length bytes at text, which is not
// NUL-terminated and is valid only during the call. Each piece ends on
// a UTF-8 character boundary. total is the number of bytes the store
// has taken since the capture started, this piece included, as
// pinesy_stderr_text() returns it.
typedef void (*pinesy_stderr_fn)(void *context, const char *text, int length, unsigned long long total);

// Starts the capture: a pipe replaces file descriptor 2, and a thread
// of its own passes every byte on to the original stderr unchanged
// before it keeps a copy. The front ends call it once, at the start of
// the app; a headless run does not, and keeps stderr as it is. Further
// calls do nothing. Returns 1 while the capture runs, 0 when it could
// not start. At exit, stderr goes back to the original, and text still
// in the pipe gets up to half a second to reach it. Text written just
// before the process crashes or is killed can miss the original
// stderr.
int pinesy_stderr_capture(void);

// The kept text: calls fn with it, NUL-terminated, valid only during
// the call. Returns the total (see pinesy_stderr_fn) at the end of that
// text, so a window that takes the text and then listens adds only the
// part of each piece past that total. Without a capture, fn gets empty
// text and the return is 0. fn may be null.
unsigned long long pinesy_stderr_text(pinesy_text_fn fn, void *context);

// Sets the one listener for new stderr text, or none (fn null). It is
// called on the capture's thread, after the text is in the store, and
// must not write to stderr. A call already under way can still come
// after a change. Does nothing without a capture.
void pinesy_stderr_listen(pinesy_stderr_fn fn, void *context);

// Every driver in the library, as one JSON array. Each driver has
// name, description, manufacturer, year, cloneof (or null),
// sourcefile, unofficial, status (good, imperfect or preliminary,
// as in -listxml), biossets, devices (the sorted device type names
// of the default configuration, without the driver itself) and
// slots (as pinesy_describe gives them, for the default
// configuration). A driver MAME cannot describe is left out.
// Returns 0.
int pinesy_list_machines(pinesy_text_fn fn, void *context);

// The machine a command line describes, as one JSON object. argv is
// a command line as pinesy_run() takes it: a driver, then options.
// MAME parses it as for a run (ini files are read only when the
// command line allows it) and builds the machine configuration
// without starting it. The object has driver, bios, biossets, slots
// and media; mouse, true when the machine with this hardware has
// mouse inputs (input fields of MAME's mouse types, the controls
// -listxml shows as type "mouse"); errors, with MAME's error text;
// and warnings, with MAME's warning text, which do not stop a run.
// Both are empty when there is none. Returns 0, or MAME's error code.
int pinesy_describe(int argc, const char *const argv[], pinesy_text_fn fn, void *context);

//------------------------------------------------------------
//  The debugger, with windows the host draws (Windows, macOS and the
//  KDE app on Linux)
//
//  With -debug and the debugger "windows", the engine's debugger
//  module hands its stops to the host, and the host draws MAME's
//  debug views in windows of its own. A view is MAME's
//  debug_view: a grid of characters, each with attributes, that
//  scrolls over a larger whole. Calls run on the main thread, while
//  a machine runs under the debugger: between the host's stop and
//  end calls.
//------------------------------------------------------------

typedef struct pinesy_debugger_host
{
	// A CPU stopped in the debugger, which now shows that CPU; first is
	// 1 for the machine's first stop. The host shows its windows.
	void (*stop)(void *context, int first);

	// Runs the host's pending events, while a CPU is stopped. On
	// Windows and macOS the engine then waits for more, for up to 10
	// ms. On Linux the engine cannot wait on the host's toolkit, so the
	// host waits here, for up to 10 ms, when no event is pending.
	pinesy_pump_fn pump;

	// The machine runs on: views may have changed. Comes often; may be
	// null.
	pinesy_pump_fn update;

	// The debugger ends with the machine: views are gone.
	pinesy_pump_fn end;

	void *context;

	// The windows' layout, kept in MAME's debugger configuration (the
	// <debugger> element of the machine's .cfg file) as MAME's own
	// debuggers keep theirs: XML text, a <debugger> element with a
	// <window> element for each window, with MAME's names for the
	// elements and attributes (src/osd/modules/debugger/xmlconfig.cpp).
	// save_layout gives the host's layout as UTF-8, when MAME saves the
	// configuration; the text stays valid until the next call, and null
	// or "" saves none. restore_layout gives the host the saved layout,
	// before the machine's first stop. Either may be null.
	const char *(*save_layout)(void *context);
	void (*restore_layout)(void *context, const char *xml);
} pinesy_debugger_host;

// Sets the debugger's host for the runs that follow, or none (null).
// Without a host the debugger "windows" is not available, and MAME
// chooses another.
void pinesy_set_debugger_host(const pinesy_debugger_host *host);

// The kinds of view, as MAME's debug_view_type numbers them.
#define PINESY_DEBUG_CONSOLE 1
#define PINESY_DEBUG_STATE 2
#define PINESY_DEBUG_DISASSEMBLY 3
#define PINESY_DEBUG_MEMORY 4
#define PINESY_DEBUG_LOG 5
#define PINESY_DEBUG_BREAKPOINTS 6
#define PINESY_DEBUG_WATCHPOINTS 7
#define PINESY_DEBUG_REGISTER_POINTS 8
#define PINESY_DEBUG_EXCEPTION_POINTS 9

// A character's attributes, as MAME's DCA_ flags give them.
#define PINESY_DEBUG_CHANGED 0x01
#define PINESY_DEBUG_SELECTED 0x02
#define PINESY_DEBUG_INVALID 0x04
#define PINESY_DEBUG_DISABLED 0x08
#define PINESY_DEBUG_ANCILLARY 0x10
#define PINESY_DEBUG_CURRENT 0x20
#define PINESY_DEBUG_COMMENT 0x40
#define PINESY_DEBUG_VISITED 0x80

// Keys a view takes besides characters, as MAME's DCH_ numbers them:
// up, down, left, right, page up, page down, home, Ctrl+Home, end,
// Ctrl+End, Ctrl+Right, Ctrl+Left.
#define PINESY_DEBUG_KEY_UP 1
#define PINESY_DEBUG_KEY_DOWN 2
#define PINESY_DEBUG_KEY_LEFT 3
#define PINESY_DEBUG_KEY_RIGHT 4
#define PINESY_DEBUG_KEY_PAGE_UP 5
#define PINESY_DEBUG_KEY_PAGE_DOWN 6
#define PINESY_DEBUG_KEY_HOME 7
#define PINESY_DEBUG_KEY_CTRL_HOME 8
#define PINESY_DEBUG_KEY_END 9
#define PINESY_DEBUG_KEY_CTRL_END 10
#define PINESY_DEBUG_KEY_CTRL_RIGHT 11
#define PINESY_DEBUG_KEY_CTRL_LEFT 12

typedef struct pinesy_debug_view pinesy_debug_view;

// Where a view is: its whole size, the part shown and where it is, and
// the cursor, in characters. cursor_visible is 1 only in a view that has
// a cursor (cursor_supported).
typedef struct pinesy_debug_view_layout_t
{
	int total_columns, total_rows;
	int columns, rows;
	int column, row;
	int cursor_column, cursor_row;
	int cursor_visible;
	int cursor_supported;
} pinesy_debug_view_layout_t;

// Makes a view of a kind (PINESY_DEBUG_*). changed is called, on the main
// thread, when what it shows changes; it may be null. Null when no
// machine runs under the debugger, or for another kind.
pinesy_debug_view *pinesy_debug_view_create(int type, pinesy_pump_fn changed, void *context);

// Frees a view. Null is allowed. A view goes with its machine: free it
// before the host's end call returns.
void pinesy_debug_view_destroy(pinesy_debug_view *view);

// The part of the view shown: its size and its top left, in characters.
void pinesy_debug_view_set_size(pinesy_debug_view *view, int columns, int rows);
void pinesy_debug_view_set_position(pinesy_debug_view *view, int column, int row);
void pinesy_debug_view_layout(pinesy_debug_view *view, pinesy_debug_view_layout_t *layout);

// The cursor of a view that has one: shown or not, and where, in
// characters of the whole view. A view with no cursor ignores it.
void pinesy_debug_view_set_cursor(pinesy_debug_view *view, int visible, int column, int row);

// The characters shown: columns x rows pairs of bytes, a character
// (Latin-1) then its attributes (PINESY_DEBUG_CHANGED...), row by row.
// Valid until the next call for the view.
const unsigned char *pinesy_debug_view_data(pinesy_debug_view *view);

// A key (a character, or PINESY_DEBUG_KEY_*), and a click at a character
// of the part shown: button 0 the left, 1 the right, 2 the middle.
void pinesy_debug_view_char(pinesy_debug_view *view, int character);
void pinesy_debug_view_click(pinesy_debug_view *view, int button, int column, int row);

// The view's sources (the CPUs of a disassembly, the memory spaces and
// regions of a memory view), as a JSON array of names; returns the index
// of the one shown, or -1. set_source shows another, by index, and
// set_source_for_cpu the one of the CPU the debugger shows; both return
// 1 when they could.
int pinesy_debug_view_sources(pinesy_debug_view *view, pinesy_text_fn fn, void *context);
int pinesy_debug_view_set_source(pinesy_debug_view *view, int index);
int pinesy_debug_view_set_source_for_cpu(pinesy_debug_view *view);

// The address expression of a disassembly or memory view, such as
// "curpc".
void pinesy_debug_view_set_expression(pinesy_debug_view *view, const char *expression);

// A disassembly's right column: 0 nothing, 1 the raw opcodes, 2 the
// decrypted opcodes, 3 comments.
void pinesy_debug_view_set_disassembly(pinesy_debug_view *view, int right_column);

// A memory view's layout: format is MAME's data format (1, 2, 4 or 8
// hex bytes per chunk, and others), chunks per row (0 keeps it), the
// bytes of each chunk reversed, and physical rather than logical
// addresses.
void pinesy_debug_view_set_memory(pinesy_debug_view *view, int format, int chunks_per_row, int reverse, int physical);

// The expression a disassembly or memory view has, as it was set.
void pinesy_debug_view_expression(pinesy_debug_view *view, pinesy_text_fn fn, void *context);

// A memory view's layout, as pinesy_debug_view_set_memory() sets it, and
// the radix of its addresses: 16, 10 or 8. A new source sets the format,
// the chunks per row and the radix to the source's own.
typedef struct pinesy_debug_memory_t
{
	int format;
	int chunks_per_row;
	int reverse;
	int physical;
	int radix;
} pinesy_debug_memory_t;

void pinesy_debug_view_memory(pinesy_debug_view *view, pinesy_debug_memory_t *memory);
void pinesy_debug_view_set_address_radix(pinesy_debug_view *view, int radix);

// The last PC known to have written the memory at a memory view's cursor,
// as text for a menu: "Address 4000 written at PC=1234" (in octal for an
// octal space) and 1, or "Unknown PC" or "Bad address" and 0. Returns -1,
// and gives no text, when the cursor is hidden or the source is not an
// address space.
int pinesy_debug_view_memory_last_pc(pinesy_debug_view *view, pinesy_text_fn fn, void *context);

// The source index of a memory view for an address space of a device, by
// the device's tag and the space's number; -1 when the view has none.
int pinesy_debug_view_source_for_space(pinesy_debug_view *view, const char *tag, int space);

// A disassembly view's cursor: whether the view shows it, the address of
// its line, whether the view shows the CPU the debugger shows, and the
// breakpoint at that address on the view's CPU, by index, or -1.
typedef struct pinesy_debug_cursor_t
{
	int visible;
	unsigned int address;
	int visible_cpu;
	int breakpoint;
	int breakpoint_enabled;
} pinesy_debug_cursor_t;

// Returns 1 for a disassembly view, 0, with every field 0 and breakpoint
// -1, for any other.
int pinesy_debug_view_cursor(pinesy_debug_view *view, pinesy_debug_cursor_t *cursor);

// At the cursor of a disassembly view, on the view's CPU, as MAME's
// disassembly windows do: sets a breakpoint, or clears the one there;
// enables or disables the one there; runs the CPU to the address. Each
// says what it did in the console. Returns 1 when the cursor is shown.
int pinesy_debug_view_toggle_breakpoint(pinesy_debug_view *view);
int pinesy_debug_view_enable_breakpoint(pinesy_debug_view *view);
int pinesy_debug_view_run_to_cursor(pinesy_debug_view *view);

// Runs a debugger console command, as typed in the console (go, step,
// bpset 1234). Its output goes to the console view. Returns 0, or -1
// when MAME rejects it.
int pinesy_debug_command(const char *command);

// Stops the machine in the debugger, as the Break key does.
void pinesy_debug_break(void);

// 1 while the machine is stopped in the debugger.
int pinesy_debug_stopped(void);

// The tag of the CPU the debugger shows, such as ":maincpu".
void pinesy_debug_cpu_name(pinesy_text_fn fn, void *context);

// MAME's -debugger_font, the font of the debug views: fn gets its name,
// "auto" when the host chooses. Returns -debugger_font_size, in points,
// 0 or less when the host chooses.
double pinesy_debug_font(pinesy_text_fn fn, void *context);

// The machine's media devices, as a JSON array: for each, name (the
// device's name) and file (the file it has, or null). A device's index in
// the array is its index for the calls below.
void pinesy_debug_images(pinesy_text_fn fn, void *context);

// Mounts a file in a media device, or unmounts the device's file. Each
// says in the console whether it worked, as MAME's debuggers do. Return 1
// when it did.
int pinesy_debug_image_mount(int index, const char *file);
int pinesy_debug_image_unmount(int index);

// The machine's devices, as one JSON object for the root device: tag,
// basetag, name, and children, an array of the same for each device it
// owns.
void pinesy_debug_devices(pinesy_text_fn fn, void *context);

// A device, by tag, as one JSON object: tag, name, shortname, interfaces
// (an array of names), and spaces, an array with an object for each of
// its address spaces: index, name, data_width, address_width,
// address_shift, alignment and endianness ("big" or "little"). The root
// device when the machine has no device with that tag.
void pinesy_debug_device(const char *tag, pinesy_text_fn fn, void *context);

// 1 when pinesy_run() with this command line would start a machine, and
// so make a window unless -video is none; 0 when it would not: a MAME
// command such as -listxml or -showconfig, a system MAME does not have,
// or a command line MAME rejects. MAME parses the command line as for a
// run. With no system named, MAME starts its system selection menu, which
// is a machine. Starts no machine. argv is as pinesy_run() takes it.
int pinesy_starts_machine(int argc, const char *const argv[]);

#ifdef __cplusplus
}
#endif

#endif // MAME_OSD_PINESY_PINESY_H

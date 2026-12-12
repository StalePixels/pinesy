# The engine

The engine is MAME built as a library: `libmame_pinesy.dylib` on macOS, `libmame_pinesy.so` on Linux, `libmame_pinesy.dll` on Windows. It is MAME from `../mame` with the `pinesy` OSD from this folder. Its C interface is `include/pinesy.h`, which documents every call. The core (`../core`) and the front ends call it; it holds no rules of its own about machines or configurations.

To build it, see [docs/build-macos.md](../docs/build-macos.md), [docs/build-linux.md](../docs/build-linux.md) or [docs/build-windows.md](../docs/build-windows.md).

## Outside MAME's source tree

The OSD and its build rules live here, not in MAME's tree. The fork's `scripts/src/osd/pinesy.lua` only loads `pinesy.lua` from this folder, which loads `pinesy_cfg.lua`. The OSD stays thin: it runs a machine, describes machines, takes input and hands out frames, sound and output. Everything else is in the core.

The OSD is the Cocoa OSD (`src/osd/mac`) with its window layer replaced. The Cocoa OSD reaches the platform only through a set of `Mac*` C functions. `osd/hostview.mm` gives them a body on a view the macOS app owns, and `osd/hostlinux.cpp` gives them a body on a GTK or Qt host. No upstream file changes for this. The header comment of each file in `osd/` says what it supplies.

## The main loop

MAME keeps its own main loop on the main thread, so its debugger works as it does in MAME. On Linux and Windows, MAME calls the host's `pump` callback from its event processing and from the debugger's wait loop, and the front end runs its toolkit's events there: `g_main_context_iteration` on GTK, `QCoreApplication::processEvents` on Qt, and the Windows app's message loop (`../windows/MachineLoop.cs`). On macOS the OSD runs AppKit's events itself.

## Linux

The Linux OSD does not use MAME's SDL OSD, because SDL owns its windows and cannot draw inside a GTK or Qt window on Wayland.

- Video: MAME renders in software and passes each frame to the host's `frame` callback, and the front end draws it on the GPU. The frame has a fixed size for the machine's screen, not the window's size, so the CPU work does not grow with the window or the screen's pixel density. `../app/README.md` ("The machine window") gives the size rule.
- Keyboard: `pinesy_key()` takes the XKB keycode (the evdev code plus 8). GTK and Qt give this code on X11 and on Wayland, so one table in `osd/hostlinux.cpp` serves both front ends.
- Sound: MAME's PortAudio module by default, which plays to ALSA's default device. Its PulseAudio module with `-sound pulse`, and its PipeWire module with `-sound pipewire`.
- Joysticks: `osd/input_evdev.cpp` reads `/dev/input/event*` and needs no library. It is the default joystick provider (`-joystickprovider evdev`; `none` turns joysticks off). The user needs read access to the device nodes; udev gives it to the user at the active local session through the `uaccess` tag.

## Windows

The Windows engine uses the same OSD, with `osd/hostwindows.cpp` as the host layer: MAME renders in software and passes each frame to the host's `frame` callback, as on Linux. `pinesy_key()` takes the scan code, with 0x100 added for an extended key. Sound goes through MAME's PortAudio module. `osd/pinesy.def` lists the DLL's exports, so a new function in `include/pinesy.h` goes there too.

Joysticks are XInput controllers (`osd/windowsxinput.cpp`): the joystick provider `xinput`, and the default.

## The Pi

The nextpi card's Pi is QEMU's `raspi0`, run by `pinesy-pi`, a program of its own: one process for each load of a Pi SD image. `pi/pinesy_pi_main.cpp` is the program, and `pi/build.sh`, which `../build-mame.sh` runs after the engine, links it with the QEMU build in `../mame/build/qemu` and writes it to `../mame/build/pinesy-pi`. `pi/pi_client.cpp`, in the engine, starts and stops it; `pi/pinesy_pi.h` is what the card and the OSD call. The engine looks for `pinesy-pi` beside the engine library, then in `../MacOS` from it (the macOS bundle), then in `build` from it (the engine in the MAME tree).

`pi/pi_link.h` says what passes between the two processes. The Pi's UART is a socket pair, with QEMU at one end and the card at the other. A control socket carries the SPI bytes, which QEMU waits for, and the Continue button. Shared memory carries the I2S frames and whether the Pi waits. `pi/pi_client.cpp` holds what the link does on every system; `pi/pi_system.h` is what it needs from the system, which `pi/pi_system_posix.cpp` makes on macOS and Linux and `pi/pi_system_windows.cpp` on Windows. The card reaches the UART, the temporary folder and the Pi's GDB port check only through `pi/pinesy_pi.h`, so it has no code of its own for any system.

On Windows, `pinesy-pi.exe` is found beside the engine library, or in `build-win` from it. Windows has no `socketpair()`, so each pair is two TCP sockets on the loopback address, made through a listener that takes only the connection from the pair's own other end. The child inherits its two sockets and a section of the paging file, and only those, and a first argument, `--link=<uart>,<control>,<section>`, gives their handles. It runs in a Job Object that ends it with the engine's process.

The card starts a Pi when its image loads, and stops it when the image unloads, except for a hard reset, which keeps the Pi that runs. The engine also stops the Pi when a run ends. `pinesy-pi` stops QEMU and exits when its control socket ends: when the engine closes it, or when the engine's process ends in any way, a crash or `kill -9` included, as the system then closes the socket. The engine stops only the process it started: it closes the socket, waits up to 3 seconds, then kills that process.

## The Lua channel

`osd/luachannel.cpp` is the Lua channel's transport ([../docs/lua-channel.md](../docs/lua-channel.md)): a socket on the loopback address or a Unix domain socket, which `pinesy_set_lua_channel()` opens. It never blocks and has no thread. The OSD gives each machine's Lua state the table `_pinesy_channel` when the machine starts, and the Pinesy plugin (`../plugins/pinesy`) polls it from MAME's periodic Lua callback and runs the chunks. On Windows it uses Winsock, with `afunix.h` for a socket path. The channel closes when a run ends and opens again in the next run.

MAME's debugger `none` runs the machine on at every stop. With the channel open, Pinesy's OSD holds the stop instead and runs the host's events while it waits (`wait_for_debugger` in `osd/pinesymain.cpp`), so a chunk sees the machine stopped until a chunk runs it on.

## Debugger windows

On Linux, `build-mame.sh` builds `libmame_pinesy.so`, the KDE app's engine, which links neither GTK nor Qt. `build-mame.sh --gtk` builds `libmame_pinesy_gtk.so`, the GNOME app's, with the GTK debugger in `../debuggers/gtk`, a GTK port of MAME's Qt debugger. No engine builds MAME's Qt debugger.

On Windows, on macOS and in the KDE app, the host app draws the debugger's windows: `osd/debughost.cpp` is the debugger module `windows`, in the place of MAME's Win32 debugger, which needs the Windows OSD's build. The GTK engine leaves it out. The macOS engine leaves out MAME's Cocoa debugger, and `debughost.cpp` gives its module name `osx` a module that is never supported, so `-debugger osx` falls back to another debugger. While the machine is stopped, the module runs the host's events, then waits up to 10 ms for more: on Windows for a message, on macOS for the main run loop's next source. On Linux the engine cannot wait on the host's toolkit, so the KDE app's pump waits for Qt's events itself, for up to 10 ms. It hands each stop to the host, and `include/pinesy.h` gives the host MAME's debug views and the debugger's commands through C calls, so the debugger can be drawn by a host in any language. It keeps the host's window layout in MAME's debugger configuration, as XML text that the host writes and reads.

The fork registers the GTK debugger in `src/osd/modules/lib/osdobj_common.cpp` inside `#ifdef PINESY_DEBUG_GTK`, which only the GTK build defines. MAME's Qt debugger is the reference: the GTK debugger and the debuggers of the KDE, Windows and macOS apps follow its menus, options, keys and saved configuration. All four also have Break in the Debug menu (Ctrl+Break, and Control-Command-Y on macOS), which stops the running machine in the debugger; the Qt debugger has no such item.

The console's docks, the processor dock and the dasm dock, are as in the Qt debugger: each has a title bar with its name, a Float button and a Close button. Float, or a double click on the title bar, moves the dock into a window of its own, named as the dock, and back. Close, or closing the floating window, hides the dock, and the Docks menu shows it again where it was. A floating dock's window shows and hides with the console and takes the console's keys. The Qt debugger saves its docks as Qt's own window state, `qtwindowstate`. The GTK debugger and the KDE, Windows and macOS apps save them as attributes of Pinesy's own, so a configuration means the same to all four. Each is `pinesy<dock>dock<what>`, `<dock>` being `processor` or `dasm`:

| `<what>` | Value |
|---|---|
| (nothing) | 1 shown, 0 hidden |
| `size` | the docked size: the processor dock's width, the dasm dock's height |
| `floating` | 1 floating, 0 docked |
| `floatsize_x`, `floatsize_y` | the floating window's size |
| `floatposition_x`, `floatposition_y` | the floating window's place on the screen, as the app keeps a window's `position_x` and `position_y`; the Windows and macOS apps save and restore it, and so does the KDE app on X11; GTK, which cannot read or set a window's place, and the KDE app on Wayland, which has no window places, ignore it |

Sizes are in GTK's logical pixels, Qt's device-independent pixels, WinUI's effective pixels and macOS's points, which are the same unit: none changes with the display's scale, so a size means the same on any screen. A dock keeps its docked size while it is hidden or floating. A docked dock keeps its size when the window changes size, and gives way only where the console would otherwise have no room.

## Machine descriptions

`pinesy_list_machines()` and `pinesy_describe()` return JSON and start no machine. `pinesy_starts_machine()` says whether a command line would start a machine, from MAME's own parser, with MAME's commands (`-listxml`, `-showconfig` and the others) added as a run adds them. `pinesy_describe()` builds the machine configuration from a command line, slot options included, as a run would, and reports its slots, BIOS sets and media. MAME's `-listxml` cannot do this: it takes no slot options, so it cannot describe a machine with devices fitted, and it gives a slot only its name, with no description for a label.

## stderr

The front ends call `pinesy_stderr_capture()` at start-up, for their Error Viewer windows. `osd/pinesystderr.cpp` puts a pipe on file descriptor 2 and runs a thread that passes every byte on to the original stderr, then keeps a copy for the process's life. It catches every thread's writes, and those of `pinesy-pi`, which gets the same file descriptor 2 when it starts. On Windows the pipe is also the process's standard error handle, which .NET and `pinesy-pi.exe` write to, and the original stderr is in binary mode, so no `\n` becomes `\r\n`. A windowed program can start with no stderr; the capture then keeps the text and passes it on to nothing. Headless runs never call it. `include/pinesy.h` gives the limit on the kept text and the listener's rules.

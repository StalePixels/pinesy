# Pinesy for Windows

The Windows app for Pi/Ne-Sy. It is a WinUI 3 app in C#, unpackaged, with the .NET runtime and the Windows App SDK in its own folder. It runs on 64-bit Windows 10 and 11.

The app follows the rules in [../app/README.md](../app/README.md), which the core holds for every front end: configurations, the machine list, the starting configuration, running, the machine window, the mouse, updates, headless mode, and MAME's paths. This file covers only what is Windows's own.

To build it, see [../docs/build-windows.md](../docs/build-windows.md).

## How it is put together

The app calls two C interfaces: the core's, `../core/include/pinesy_core.h`, in `libpinesy.dll`, and the engine's, `../engine/include/pinesy.h`, in `libmame_pinesy.dll`. Both DLLs are built with MinGW-w64. Only C crosses between them and the app, through P/Invoke (`Native/CoreApi.cs`, `Native/Engine.cs`), so the two compilers share no C++ ABI. Text the core returns is freed in the core, with `pinesy_core_free()`.

C# is the language because it is the main language of WinUI 3, and because a C interface is all it needs: the build needs the .NET SDK and nothing from Visual Studio. The Windows App SDK and Win2D come from NuGet.

Every window but the machine window opens at a size of its own, or smaller where the screen's work area is smaller, and inside the work area (`Shell.OpenSize()`), so a click reaches every control on a 1024 x 768 screen. The machine window takes its size from the frame ("The machine window").

## The main loop

`pinesy_run()` keeps MAME's main loop on the UI thread, as on the other platforms, and MAME calls the host's `pump` callback from its event processing and from the debugger's wait loop. `MachineLoop.cs` is the pump. It runs every waiting message, as the Windows App SDK's own loop does: the machine window takes its key messages first, then `ContentPreTranslateMessage()` gives XAML its keyboard accelerators and focus moves, then the message is translated and dispatched. The DispatcherQueue runs its work from these messages and allows a loop nested in another, so every window stays live while a machine runs. A run starts from the DispatcherQueue, after the click or key that asked for it has been handled.

## The machine window

`MachineWindow.cs` is the machine window. Its title bar has a Continue button while a CPU is stopped. In full screen the title bar is hidden, and a Leave Full Screen button shows while the pointer is at the top of the screen. While the user resizes the window, it keeps the frame's shape. Every way to close it (the title bar, Alt+F4, the taskbar) comes as `WM_CLOSE`; while a machine runs, the run ends first and the window goes when it has.

`FrameRenderer.cs` draws the frames on a Win2D swap chain, on a thread of its own. MAME hands each frame over on the UI thread, which copies it and goes on, so the machine never waits for the display. The render thread draws the newest frame it has and drops frames the display cannot take in time. It draws with nearest-neighbour filtering where the drawn size is a whole multiple of the frame, and with linear filtering at any other size (`pinesy_frame_rect()`).

Keys come from raw input while the window is in front. That gives every key once, both Shift keys apart, and Pause, Print Screen and Num Lock as keys of their own. The engine takes the scan code, with 0x100 added for an extended key. The window's key messages never reach XAML, so Tab, Alt and F10 go to the machine; they only make the typed characters for MAME's menus. Alt+F4 still closes the window.

The mouse comes from XAML's pointer events over the view. While MAME holds the pointer, the pointer is hidden, held at the centre of the view with `ClipCursor()`, and the movement comes from raw input.

## Headless mode and Pinesy.com

`Pinesy.exe` is a windowed program, so Command Prompt and PowerShell do not wait for it and show none of its output. `Pinesy.com`, built from `console/pinesy-com.c`, is its console twin beside it. A shell finds it first for `Pinesy`, because `PATHEXT` lists `.COM` before `.EXE`. It starts `Pinesy.exe` with the same command line and its own standard input, output and error, waits, and exits with MAME's exit code. A Job Object ends `Pinesy.exe` when `Pinesy.com` ends in any way, Ctrl+C and a closed console included. With no arguments it starts the app and leaves it running.

```powershell
Pinesy -- tbblue -video none -sound none -seconds_to_run 10
```

A headless run starts XAML only when MAME will show a machine window or the debugger's windows: `pinesy_core_headless_window()` asks MAME's own parser whether the command line starts a machine, and `pinesy_core_opens_debugger_windows()` whether it opens the debugger's windows. MAME's commands, such as `-listxml` and `-showconfig`, and a run with `-video none` and no debugger windows, need no desktop, so they also work over SSH.

Machine > Copy Command Line gives a command for PowerShell, with `Pinesy.com` and the stop-parsing token `--%` (`pinesy_core_copy_command_line()`).

## Files and folders

- The program folder holds `Pinesy.exe`, `Pinesy.com`, the engine, the core, `pinesy-pi.exe`, `gdb-pinesy.exe` and `objcopy-pinesy.exe` ([../docs/gdb.md](../docs/gdb.md)), `pinesy-lua.exe` ([../docs/lua-channel.md](../docs/lua-channel.md)), the DLLs they need, and `resources`, with the bundled ROM sets, MAME's support folders and Pinesy's plugins.
- The data folder, where MAME keeps its files, is `%LOCALAPPDATA%\Pinesy` by default.
- The app's settings and its list of recent configurations are in `%APPDATA%\Pinesy\settings.json`. A configuration that is opened or saved also goes to the shell's recent documents, which the taskbar's jump list shows.

Only one app runs per user: a second start goes to the app that runs (the Windows App SDK's `AppInstance`). The installer registers `.pinesy` files to open with `Pinesy.exe --open "<file>"`. That opens the file in the app, in the one that runs when there is one, and never starts headless mode.

## The installer

`installer/pinesy.nsi` is the installer, made with NSIS by `package.sh`. It installs for the user who runs it, with no administrator rights, into `%LOCALAPPDATA%\Programs\Pinesy`. It adds a Start menu shortcut, opens `.pinesy` files with Pinesy, puts the folder on the user's `PATH` so a shell finds `Pinesy.com` for `Pinesy`, and registers an uninstaller in Settings > Apps. An update waits for a Pinesy that runs from the folder to end, then replaces the folder's whole content. `/S` installs with no questions, and `/RUN` then starts the app.

NSIS is the installer tool because it is free under the zlib licence, with no fee and no EULA, and is in MSYS2's package list with the rest of the build. A per-user setup program installs and updates with no signature, and takes an Authenticode signature with no other change. MSIX does not install unsigned.

`sign.sh` signs every program and library of the app, the uninstaller and the setup program with Authenticode, through Azure Artifact Signing, when `PINESY_SIGNING` names a folder with the signing setup; its header gives the layout. A file that already has a valid signature, such as Microsoft's own DLLs, stays as it is. Without the setup nothing is signed, and the build log says so in one line.

An unsigned setup program shows Windows SmartScreen's "Windows protected your PC" when it runs, as a download from the internet: More info, then Run anyway, installs it. Smart App Control, on a Windows 11 PC that has it turned on, can block unsigned programs with no way past it ([../docs/windows-testing.md](../docs/windows-testing.md)).

## Updates

A build that CI published (kind `windows`) reads its track's appcast, `<track>/windows/appcast.xml`, once at startup. The core picks the newest build in it that this Windows can run (`pinesy_core_appcast_newest()`) and decides whether it gets the out-of-date notice. Every step of the update shows in a bar at the top of the app's windows (`UpdateBar.cs`), the same bar in each window:

- The notice, with the core's texts and choices. Closing it chooses nothing.
- After Update, the app downloads the build's setup program from the appcast's enclosure into `%TEMP%\Pinesy-update`. The bar shows the progress, and Cancel stops the download.
- The core checks the download's EdDSA signature (`pinesy_core_update_signature_valid()`) against the key in `Updates.cs`, the public half of the key CI signs every update with. A download with no valid signature, or of the wrong size, is not installed, and the bar says why.
- While a machine runs, the bar says that the update is ready and installs when the machine stops.
- The app then quits, as File > Exit does, so a configuration with unsaved changes asks first. When it has ended, it runs the setup program with `/S /RUN`. The setup program waits for the app to end, replaces it, and starts the new build. The next start deletes the downloaded setup program.

## The debugger

Run with Debugger, with "Debugger windows" in Settings, opens MAME's debugger in WinUI windows (`Debugger.cs`). The engine's debugger module `windows` hands its stops to the app (`pinesy_set_debugger_host()`), and the app draws MAME's own debug views: grids of characters, which every MAME debugger draws (`DebugView.cs`, with Win2D). The windows, their menus and their keys follow MAME's Qt debugger, as the GTK debugger does (`../debuggers/gtk`):

Each window has the Qt debugger's title, such as `Debug: Memory View`, and the console's names the system and the CPU it shows.

- The console, which opens at the machine's first stop: the registers, the disassembly at the program counter, the console's output and a command line. Enter runs a command and clears the line, the keypad's Enter runs it and keeps it, and an empty line steps. Up and Down go through the commands run before, and Escape clears the line. The Options menu sets or clears a breakpoint at the disassembly's cursor (F9), disables or enables it (Shift+F9), runs to the cursor (F4), and chooses the right column: raw opcodes (Ctrl+R), encrypted opcodes (Ctrl+E) or comments (Ctrl+N). These act on the CPU the debugger shows, through console commands. The Images menu mounts a file in each media device, through a file dialog that opens in the current directory, or unmounts it, and the Docks menu hides or shows the registers and the disassembly. A grip at each dock's edge resizes it. Each dock's title bar has a Float button, which moves the dock into a window of its own, owned by the console, and back, as a double click on the title bar does, and a Close button, which hides it ([../engine/README.md](../engine/README.md), "Debugger windows"). The close button runs the machine and hides the debugger, as Run And Hide Debugger does.
- Every window has the Debug menu: the new windows (below), Run (F5), Run And Hide Debugger (F12), Run to Next CPU (F6), Run to Next Interrupt on This CPU (F7), Run to Next VBlank (F8), Step Into (F11), Step Over (F10), Step Out (Shift+F11), Break (Ctrl+Break), the two resets (F3, Shift+F3), Close Window (Ctrl+W) and Quit (Ctrl+Q). Close Window in the console ends the run. Windows hidden by Run And Hide Debugger come back at the next stop.
- The Debug menu opens the other windows, each 100 pixels right of and below the window it was opened from. Memory windows (Ctrl+M) have the address and the memory space. Their Options menu chooses hex chunks (Ctrl+1, 2, 4 and 8), octal chunks (Ctrl+3, 5, 7 and 9) or floating point (Ctrl+Shift+F, D and E), logical or physical addresses (Ctrl+G, Ctrl+Y), the address radix (Ctrl+Shift+H, Ctrl+Shift+O, or decimal), Reverse View (Ctrl+R) and the bytes per line (Ctrl+P, Ctrl+O). Disassembly windows (Ctrl+D) have the address and the CPU, and the console's breakpoint and right column items in their Options menu, which act on the window's own CPU. A memory or disassembly window opened from one of its own kind starts at the same place. The error log (Ctrl+L). The points (Ctrl+B): breakpoints, watchpoints, registerpoints or exception points, which the Options menu chooses (Ctrl+1 to Ctrl+4) and the title names. The devices window: the machine's devices as a tree, with each device's tag and name in two columns. The tag column fits the widest tag, and a drag on the grip at the header's Name resizes it. A double click or Enter opens a device's window, with its interfaces and its address spaces in numbered rows; a double click on a space opens a memory window on it.

The address box of a memory or disassembly window keeps the addresses entered: Up and Down go through them, and Escape gives back the view's own. A memory view reads the address in its radix. A click selects in a view, and the arrow keys, Page Up, Page Down, Home and End move in it. Hex digits edit memory. A right click, the Menu key or Shift+F10 opens a view's context menu: Copy Visible, Paste, and in a memory view the PC that last wrote the memory at the cursor, which the console's `trackmem` command records. The views use MAME's `-debugger_font` and `-debugger_font_size`; by default, and with a font that Windows does not have, they use Courier New at 11 points, as the Qt debugger does. The colours follow the app's theme. Every debugger window closes with its machine.

The windows' layout goes in MAME's debugger configuration, the `<debugger>` element of the machine's `.cfg` file, as MAME's own debuggers keep theirs. The engine hands it to the app as XML text, with MAME's element and attribute names (`save_layout` and `restore_layout` in `pinesy_debugger_host`). MAME saves it when the machine exits: a `<window>` element for each open window, with its place and size; the console's right column, commands and docks (attributes of Pinesy's own that the GTK debugger also uses, as the Qt debugger keeps its docks in `qtwindowstate`; `../engine/README.md` lists them); a memory window's memory space, Reverse View, address mode, radix, chunk format, chunks per row, address and addresses entered; a disassembly window's CPU, right column, address and addresses entered; the points shown in the points window; a device window's device; and the cursor of every view that has one (the console's disassembly, and the memory and disassembly windows). At the machine's first stop the next run opens the same windows, each inside the work area of the screen it was on.

## The Pi

The Pi runs in `pinesy-pi.exe`, as `pinesy-pi` does on the other platforms ([../engine/README.md](../engine/README.md), "The Pi").

## Icons

`Assets/Pinesy.ico` is the app's icon, and `Assets/PinesyDocument.ico` the icon of `.pinesy` files. They are made from the same artwork as the other apps' icons.

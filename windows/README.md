# Pinesy for Windows

The Windows app for Pi/Ne-Sy. It is a WinUI 3 app in C#, unpackaged, with the .NET runtime and the Windows App SDK in its own folder. It runs on 64-bit Windows 10 and 11.

The app follows the rules in [../app/README.md](../app/README.md), which the core holds for every front end: configurations, the machine list, the starting configuration, running, the machine window, the mouse, updates, headless mode, and MAME's paths. This file covers only what is Windows's own.

To build it, see [../docs/build-windows.md](../docs/build-windows.md).

## How it is put together

The app calls two C interfaces: the core's, `../core/include/pinesy_core.h`, in `libpinesy.dll`, and the engine's, `../engine/include/pinesy.h`, in `libmame_pinesy.dll`. Both DLLs are built with MinGW-w64. Only C crosses between them and the app, through P/Invoke (`Native/CoreApi.cs`, `Native/Engine.cs`), so the two compilers share no C++ ABI. Text the core returns is freed in the core, with `pinesy_core_free()`.

C# is the language because it is the main language of WinUI 3, and because a C interface is all it needs: the build needs the .NET SDK and nothing from Visual Studio. The Windows App SDK and Win2D come from NuGet.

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

A headless run starts XAML only when MAME will show a machine window: `pinesy_core_headless_window()` asks MAME's own parser whether the command line starts a machine. MAME's commands, such as `-listxml` and `-showconfig`, and any run with `-video none`, need no desktop, so they also work over SSH.

Machine > Copy Command Line gives a command for PowerShell, with `Pinesy.com` and the stop-parsing token `--%` (`pinesy_core_copy_command_line()`).

## Files and folders

- The program folder holds `Pinesy.exe`, `Pinesy.com`, the engine, the core, `pinesy-pi.exe`, the DLLs they need, and `resources`, with the bundled ROM sets and MAME's support folders.
- The data folder, where MAME keeps its files, is `%LOCALAPPDATA%\Pinesy` by default.
- The app's settings and its list of recent configurations are in `%APPDATA%\Pinesy\settings.json`. A configuration that is opened or saved also goes to the shell's recent documents, which the taskbar's jump list shows.

Only one app runs per user: a second start goes to the app that runs (the Windows App SDK's `AppInstance`).

## The Pi

The Pi runs in `pinesy-pi.exe`, as `pinesy-pi` does on the other platforms ([../engine/README.md](../engine/README.md), "The Pi").

## Icons

`Assets/Pinesy.ico` and `Assets/PinesyDocument.ico` come from the meta repo's `assets/export-icons.sh`, with the icons of the other apps.

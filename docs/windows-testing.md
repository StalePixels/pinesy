# Test Pinesy on Windows

Pinesy for Windows runs on 64-bit Windows 10 and 11. Test builds come from the project's CI, and each installed build updates itself.

## Download

Each track has its own folder on https://pinesy.zx.immo: `ci` gets a build of every change that passes CI, and `nightly` gets one each night. In `<track>/windows/`, open the newest version's folder and download `Pinesy-<version>-setup.exe`. `SHA256SUMS` beside it holds the file's SHA-256, to check the download with `Get-FileHash` in PowerShell.

## Install

Run the setup program. It installs Pinesy for you alone and needs no administrator rights.

The builds are not signed yet, so Windows warns about them:

- SmartScreen shows "Windows protected your PC". Choose More info, then Run anyway.
- Smart App Control, on a Windows 11 PC that has it turned on, can block the setup program and the app, with no way past it for one program. Test on a PC that has it off (Windows Security > App & browser control).

Pinesy is then in the Start menu, `.pinesy` files open with it, and `Pinesy` works in Command Prompt and PowerShell (in a new window). Settings > Apps uninstalls it.

## Update

At each start, Pinesy looks for a newer build of its own track. When there is one, a bar at the top of its windows says so: Update downloads and installs it, and starts the new build. The bar can also stop the reminders for that build, or for good.

## Report a problem

Say what you did, what you expected and what happened instead, and give:

- the build's version, in Settings > Apps, or in the setup program's name;
- the text of Machine > Error Viewer, which holds everything MAME, the Pi and the app wrote since the app started;
- for a machine that does not start or run, Machine > Copy Command Line, which gives the command that runs the same machine in PowerShell.

Report it in the project's GitHub issues.

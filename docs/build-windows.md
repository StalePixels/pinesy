# Build Pinesy for Windows

The Windows build makes, for 64-bit x86 Windows:

- the engine, `mame/libmame_pinesy.dll`
- `mame/build-win/pinesy-pi.exe`, the program that runs the nextpi card's Pi with QEMU
- QEMU, `mame/build-win/qemu/qemu-system-arm.exe`
- `gdb-pinesy.exe` and `objcopy-pinesy.exe`, in `build/gdb/install/bin` ([gdb.md](gdb.md))
- the core, `build/core/libpinesy.dll`, and its tests
- the app, in `build/windows/Pinesy` ([../windows/README.md](../windows/README.md))

Build on Windows with MSYS2, or cross-build on Linux with MinGW-w64. The app, `gdb-pinesy` and `objcopy-pinesy` build on Windows only.

## Build on Windows

### You need

- 64-bit Windows 10 or later.
- [MSYS2](https://www.msys2.org/). Use its UCRT64 environment for everything below.
- These packages:

  ```sh
  pacman -S --needed bison diffutils flex git make unzip \
      mingw-w64-ucrt-x86_64-{ccache,cmake,dtc,expat,gcc,glib2,gmp,libiconv,mpfr,ncurses,ninja,nsis,pkgconf,python,zlib}
  ```

- For the app, the [.NET SDK](https://dotnet.microsoft.com/download) 10. `windows/build.sh` finds `dotnet` on the `PATH` or in `C:\dotnet`.

- Network access on the first build.

### Build

In the MSYS2 UCRT64 shell:

```sh
git clone https://github.com/StalePixels/pinesy.git
cd pinesy
./build-mame.sh
```

Before it builds anything, `build-mame.sh` checks that MSYS2 has what the build needs, and names the missing packages. Then it builds QEMU, the engine, and `pinesy-pi.exe`. The first build downloads the submodules before it compiles, and prints nothing while it does.

`qemu-system-arm.exe` and `pinesy-pi.exe` load DLLs from MSYS2, so run them from the UCRT64 shell. The app carries its own copies.

### Build gdb-pinesy and objcopy-pinesy

```sh
./build-gdb.sh
```

It checks first that MSYS2 has what GDB's build needs, and names the missing packages. It downloads GDB's source, about 100 MB, on the first build. [gdb.md](gdb.md) says what the two programs do.

GDB's and binutils' own sources give compiler warnings with MinGW-w64's GCC: format strings with `%z` and `%l`, function casts in libiberty, deprecated expat calls. They are upstream's code, which the build does not change ([gdb.md](gdb.md)).

### Build the core and run its tests

```sh
cmake -S core -B build/core
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

### Build the app

After the engine, `gdb-pinesy` and the core:

```sh
windows/build.sh
```

It checks first for what it needs and names what is missing. It takes `pinesy-lua.exe`, the Lua channel's client, from the core's build folder. The app is in `build/windows/Pinesy`; run `Pinesy.exe`, or `Pinesy.com` for headless mode from a shell.

### Make the installer

```sh
windows/package.sh <version>
```

It makes `build/windows/Pinesy-<version>-setup.exe` with NSIS (`pacman -S mingw-w64-ucrt-x86_64-nsis`). [../windows/README.md](../windows/README.md) says what it installs, and how it is signed.

## Cross-build on Linux

### You need

These are Fedora's package names:

```sh
sudo dnf install cmake gcc gcc-c++ git make ninja-build python3 \
    mingw64-gcc mingw64-gcc-c++ mingw64-glib2 mingw64-libfdt \
    mingw64-pkg-config mingw64-winpthreads-static mingw64-zlib
```

### Build

```sh
git clone https://github.com/StalePixels/pinesy.git
cd pinesy
./build-mame.sh --windows
cmake -S core -B build/core -G Ninja \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
    -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++
cmake --build build/core
```

The core's tests are built too. They run on Windows only.

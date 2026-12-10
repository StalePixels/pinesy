# Build Pinesy for Windows

There is no Windows app. The Windows build makes the parts an app is built from, for 64-bit x86 Windows:

- the engine, `mame/libmame_pinesy.dll`
- QEMU, `mame/build-win/qemu/qemu-system-arm.exe`
- the core, `build/core/libpinesy.dll`, and its tests

The engine has what the other platforms' engines have, except:

- The Pi. The nextpi card is not built, so the DLL does not hold QEMU and there is no `pinesy-pi`.
- The stderr capture. `pinesy_stderr_capture()` returns 0.
- Joysticks.

Build on Windows with MSYS2, or cross-build on Linux with MinGW-w64.

## Build on Windows

### You need

- 64-bit Windows 10 or later.
- [MSYS2](https://www.msys2.org/). Use its UCRT64 environment for everything below.
- These packages:

  ```sh
  pacman -S --needed diffutils git make \
      mingw-w64-ucrt-x86_64-{ccache,cmake,dtc,gcc,glib2,ninja,pkgconf,python,zlib}
  ```

- Network access on the first build.

### Build

In the MSYS2 UCRT64 shell:

```sh
git clone https://github.com/StalePixels/pinesy.git
cd pinesy
./build-mame.sh
```

Before it builds anything, `build-mame.sh` checks that MSYS2 has what the build needs, and names the missing packages. Then it builds QEMU, and then the engine. The first build downloads the submodules before it compiles, and prints nothing while it does.

`qemu-system-arm.exe` loads DLLs from MSYS2, so run it from the UCRT64 shell.

### Build the core and run its tests

```sh
cmake -S core -B build/core
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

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
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++
cmake --build build/core
```

The core's tests are built too. They run on Windows only.

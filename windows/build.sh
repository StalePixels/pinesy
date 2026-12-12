#!/bin/bash
# license:BSD-3-Clause
# copyright-holders:D. Rimron-Soutter
#
# Builds the Windows app, in an MSYS2 UCRT64 shell on Windows:
#
#   windows/build.sh [<output-dir>]
#
# <output-dir> is ../build/windows/Pinesy by default. It needs the engine
# (../build-mame.sh: ../mame/libmame_pinesy.dll), the core
# (cmake -S core -B build/core: ../build/core/libpinesy.dll) and
# gdb-pinesy (../build-gdb.sh: ../build/gdb/install/bin) built first.
# GDB_BIN and OBJCOPY_BIN override gdb-pinesy.exe and objcopy-pinesy.exe,
# and LUA_BIN pinesy-lua.exe (beside the core by default).
#
# The folder gets:
#   Pinesy.exe and the .NET runtime and Windows App SDK it runs on
#       (dotnet publish, self-contained, so Windows needs nothing more)
#   Pinesy.com, the console twin of Pinesy.exe (console/pinesy-com.c)
#   libmame_pinesy.dll, libpinesy.dll, pinesy-pi.exe (the program that runs
#       the Pi, which the engine looks for beside itself), gdb-pinesy.exe and
#       objcopy-pinesy.exe (../docs/gdb.md), pinesy-lua.exe (the Lua
#       channel's client, ../docs/lua-channel.md), and the MinGW and MSYS2
#       DLLs they need
#   resources, MAME's support folders and the ROM sets in ../roms
#       (../cmake/install-resources.sh)
#
# A CI build that is published sets PINESY_BUILD_TRACK (ci, nightly or
# release) and PINESY_BUILD_VERSION. They go into
# resources/build-identity.json, with the kind "windows", where the core
# reads the build's identity, and into the executable's product version
# (a CI version's date part is too large for a file version). A local
# build sets neither, and never looks for updates.
#
# Before it builds anything, it checks for what the build needs and names
# what is missing: the .NET SDK (dotnet on the PATH or C:\dotnet), and
# MSYS2's gcc, objdump, strip and unzip.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
public=$(cd "$here/.." && pwd)
out=${1:-$public/build/windows/Pinesy}
mame_lib=${MAME_LIB:-$public/mame/libmame_pinesy.dll}
core_lib=${CORE_LIB:-$public/build/core/libpinesy.dll}
lua_bin=${LUA_BIN:-$(dirname "$core_lib")/pinesy-lua.exe}
pi_bin=${PI_BIN:-$public/mame/build-win/pinesy-pi.exe}
gdb_bin=${GDB_BIN:-$public/build/gdb/install/bin/gdb-pinesy.exe}
objcopy_bin=${OBJCOPY_BIN:-$public/build/gdb/install/bin/objcopy-pinesy.exe}
dotnet_major=10

if [ "${MSYSTEM:-}" != UCRT64 ]; then
	echo "build.sh: run this in an MSYS2 UCRT64 shell" >&2
	exit 1
fi

missing=()
dotnet=$(command -v dotnet || true)
[ -n "$dotnet" ] || { [ -x /c/dotnet/dotnet.exe ] && dotnet=/c/dotnet/dotnet.exe; }
if [ -z "$dotnet" ] || ! "$dotnet" --list-sdks 2>/dev/null | grep -q "^$dotnet_major\."; then
	missing+=(".NET SDK $dotnet_major (https://dotnet.microsoft.com/download)")
fi
command -v gcc >/dev/null || missing+=("gcc: pacman -S mingw-w64-ucrt-x86_64-gcc")
command -v objdump >/dev/null && command -v strip >/dev/null || missing+=("objdump and strip: pacman -S mingw-w64-ucrt-x86_64-binutils")
command -v unzip >/dev/null || missing+=("unzip: pacman -S unzip")
[ -f "$mame_lib" ] || missing+=("the engine, $mame_lib: run ./build-mame.sh")
[ -f "$pi_bin" ] || missing+=("pinesy-pi, $pi_bin: run ./build-mame.sh")
[ -f "$core_lib" ] || missing+=("the core, $core_lib: cmake -S core -B build/core && cmake --build build/core")
[ -f "$lua_bin" ] || missing+=("pinesy-lua, $lua_bin: cmake -S core -B build/core && cmake --build build/core")
[ -f "$gdb_bin" ] || missing+=("gdb-pinesy, $gdb_bin: run ./build-gdb.sh")
[ -f "$objcopy_bin" ] || missing+=("objcopy-pinesy, $objcopy_bin: run ./build-gdb.sh")
if [ ${#missing[@]} -gt 0 ]; then
	echo "build.sh: missing:" >&2
	printf '  %s\n' "${missing[@]}" >&2
	exit 1
fi

track=${PINESY_BUILD_TRACK:-}
version=${PINESY_BUILD_VERSION:-}
if [ -n "$track$version" ] && { [ -z "$track" ] || [ -z "$version" ]; }; then
	echo "build.sh: PINESY_BUILD_TRACK and PINESY_BUILD_VERSION go together" >&2
	exit 1
fi

rm -rf "$out"
mkdir -p "$out"

# the app
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
version_options=()
[ -z "$version" ] || version_options=("-p:InformationalVersion=$version")
"$dotnet" publish "$(cygpath -w "$here/Pinesy.csproj")" -c Release -nologo \
	-o "$(cygpath -w "$out")" "${version_options[@]}"

# the console twin
gcc -std=c11 -municode -O2 -Wall -Wextra -Werror -o "$out/Pinesy.com" "$here/console/pinesy-com.c"

# the engine, the core, pinesy-pi, gdb-pinesy, objcopy-pinesy, and the
# DLLs they load from MSYS2; the copies carry no debug information, which
# is most of their size
cp "$mame_lib" "$core_lib" "$pi_bin" "$lua_bin" "$out/"
cp "$gdb_bin" "$out/gdb-pinesy.exe"
cp "$objcopy_bin" "$out/objcopy-pinesy.exe"
programs=("$out/libmame_pinesy.dll" "$out/libpinesy.dll" "$out/pinesy-pi.exe" "$out/pinesy-lua.exe" "$out/gdb-pinesy.exe" "$out/objcopy-pinesy.exe")
strip --strip-debug "${programs[@]}"
mingw_bin=$(dirname "$(command -v gcc)")
pending=("${programs[@]}")
while [ ${#pending[@]} -gt 0 ]; do
	file=${pending[0]}
	pending=("${pending[@]:1}")
	for dll in $(objdump -p "$file" | sed -n 's/^\s*DLL Name: //p'); do
		if [ -f "$mingw_bin/$dll" ] && [ ! -f "$out/$dll" ]; then
			cp "$mingw_bin/$dll" "$out/"
			pending+=("$out/$dll")
		fi
	done
done

"$public/cmake/install-resources.sh" "$out/resources"

if [ -n "$track" ]; then
	printf '{\n  "track": "%s",\n  "version": "%s",\n  "kind": "windows"\n}\n' "$track" "$version" \
		> "$out/resources/build-identity.json"
fi

echo "build.sh: built $out"

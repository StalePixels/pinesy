#!/bin/bash
#
# Build libmame_pinesy (.dylib on macOS, .so on Linux, .dll on Windows)
# with the machines listed in build-mame.conf.
#
# Usage: build-mame.sh [--qt | --gtk | --windows] [NAME=value ...]
#
# Each NAME=value goes to make (for example QT_HOME=/usr). Anything
# else is refused.
#
# --qt (Linux only) builds libmame_pinesy_qt.so instead: the same engine
# with MAME's Qt debugger, for the KDE front end. It has its own build
# folder, mame/build-qt.
#
# --gtk (Linux only) builds libmame_pinesy_gtk.so instead: the same
# engine with the GTK debugger from debuggers/gtk, for the GNOME front
# end. It has its own build folder, mame/build-gtk. pinesy.lua chooses
# this build from PINESY_DEBUG_GTK=1 in the environment.
#
# The libraries never share objects, because GENie does not recompile
# when only a define changes. All of them link the one QEMU build in
# mame/build/qemu.
#
# After the engine, it builds pinesy-pi, the program that runs the
# nextpi card's Pi, into mame/build (engine/pi/build.sh).
#
# --windows builds libmame_pinesy.dll for Windows x86_64, and is the
# default in an MSYS2 UCRT64 shell. Elsewhere it cross-builds with the
# MinGW-w64 compiler x86_64-w64-mingw32-gcc. It builds QEMU first, then
# the engine, then pinesy-pi.exe, all into mame/build-win. The DLL does
# not link QEMU; pinesy-pi.exe does.
# bash 3.2 and BSD tools.

set -e

here=$(cd "$(dirname "$0")" && pwd)
mame=$here/mame
conf=$here/build-mame.conf

qt=0
gtk=0
windows=0
if [ "$1" = "--qt" ]; then
	qt=1
	shift
elif [ "$1" = "--gtk" ]; then
	gtk=1
	shift
elif [ "$1" = "--windows" ]; then
	windows=1
	shift
fi
unset PINESY_DEBUG_GTK

# the prefix of the cross compiler; empty for a native build
cross=""
case "$(uname -s)" in
	MINGW*) windows=1 ;;
	*) [ $windows = 0 ] || cross=x86_64-w64-mingw32- ;;
esac
if [ $windows = 1 ] && { [ $qt = 1 ] || [ $gtk = 1 ]; }; then
	echo "build-mame: --qt and --gtk are for Linux only" >&2
	exit 1
fi

# The rest goes to make, so only NAME=value is allowed: make would take
# a mistyped option such as -qt as its own -q -t, which touches the
# targets instead of building them and leaves the build folder damaged.
for arg in "$@"; do
	case "$arg" in
		[A-Za-z_]*=*) ;;
		*)
			echo "build-mame: unknown argument: $arg" >&2
			echo "usage: build-mame.sh [--qt | --gtk | --windows] [NAME=value ...]" >&2
			exit 1
			;;
	esac
done

# On Linux and for Windows, check what the build needs before it starts.
# A missing compiler otherwise shows up deep in MAME's build, as an error
# about the GCC version. The check names the package of this OS for each
# missing part (cmake/PinesyEngineCheck.cmake).
if [ "$(uname -s)" != Darwin ] || [ $windows = 1 ]; then
	if ! command -v cmake >/dev/null 2>&1; then
		if [ $windows = 1 ] && [ -z "$cross" ]; then
			echo "build-mame: cmake is not installed. Install it with: pacman -S mingw-w64-ucrt-x86_64-cmake" >&2
		else
			echo "build-mame: cmake is not installed. Install the cmake package of your distribution." >&2
		fi
		exit 1
	fi
	flavour=plain
	[ $qt = 1 ] && flavour=qt
	[ $gtk = 1 ] && flavour=gtk
	[ $windows = 1 ] && flavour=windows
	qt_home=""
	for arg in "$@"; do
		case "$arg" in QT_HOME=*) qt_home=${arg#QT_HOME=} ;; esac
	done
	report=$(cmake -DFLAVOUR=$flavour -DQT_HOME="$qt_home" -DCROSS="$cross" -P "$here/cmake/PinesyEngineCheck.cmake" 2>&1)
	if [ -n "$report" ]; then
		printf '%s\n' "$report" >&2
		exit 1
	fi
fi

# mame, qemu and vendor/rpi-utils: a submodule with an empty folder is
# fetched at the commit this repo pins. A submodule that is checked out is
# built as it is, whatever its commit and its uncommitted changes, and is
# never moved; when its commit is not the pin, one line says so. After a
# pull, `git submodule update --init` puts them on the new pins. Not
# --recursive: qemu's own submodules are firmware sources that this build
# does not use.
if [ -e "$here/.git" ]; then
	for sub in mame qemu vendor/rpi-utils; do
		if [ -z "$(ls -A "$here/$sub" 2>/dev/null)" ]; then
			git -C "$here" submodule update --init -- "$sub"
			continue
		fi
		pin=$(git -C "$here" ls-tree HEAD -- "$sub" | awk '{print $3}')
		head=$(git -C "$here/$sub" rev-parse HEAD 2>/dev/null || true)
		if [ -n "$pin" ] && [ "$head" != "$pin" ]; then
			echo "build-mame: $sub is at ${head:0:11}, not its pin ${pin:0:11}; building it as it is"
		fi
	done
fi

if [ ! -f "$mame/makefile" ]; then
	echo "build-mame: $mame is empty; run: git submodule update --init" >&2
	exit 1
fi

. "$conf"
if [ -z "$SOURCES" ]; then
	echo "build-mame: SOURCES is empty in $conf" >&2
	exit 1
fi
sources=$SOURCES

if [ $windows = 1 ]; then
	# The engine builds libfdt in, from QEMU's dtc subproject. QEMU's own
	# build fetches it only when the system has no libfdt, so it is
	# fetched here, at the revision QEMU's wrap file pins.
	dtc=$here/qemu/subprojects/dtc
	if [ ! -f "$dtc/libfdt/fdt.c" ]; then
		url=$(sed -n 's/^url *= *//p' "$here/qemu/subprojects/dtc.wrap")
		revision=$(sed -n 's/^revision *= *//p' "$here/qemu/subprojects/dtc.wrap")
		rm -rf "$dtc"
		git init -q "$dtc"
		git -C "$dtc" fetch -q --depth 1 "$url" "$revision"
		git -C "$dtc" checkout -q FETCH_HEAD
	fi
	QEMU_CROSS_PREFIX=$cross bash "$mame/scripts/build-qemu.sh"
	if [ -n "$cross" ]; then
		# MAME's makefile takes the target's processor from the build host
		toolchain=(PLATFORM=x86 ARCHITECTURE=_x64 MINGW64=/usr TOOLCHAIN="$cross")
	else
		toolchain=("OVERRIDE_CC=ccache gcc" "OVERRIDE_CXX=ccache g++")
	fi
	echo "build-mame: SOURCES=$sources"
	cd "$mame"
	make REGENIE=1 PRECOMPILE=0 -j"$(nproc)" PYTHON_EXECUTABLE=python3 TOOLS=0 OSD=pinesy \
		TARGETOS=windows PTR64=1 BUILDDIR=build-win "${toolchain[@]}" \
		SOURCES="$sources" "$@"
	PINESY_CROSS=$cross "$here/engine/pi/build.sh" --windows "$mame"
	exit 0
fi

# every object goes into a shared library, so on Linux all code is PIC
extra=()
case "$(uname -s)" in
	Darwin)
		if [ $qt = 1 ] || [ $gtk = 1 ]; then
			echo "build-mame: --qt and --gtk are for Linux only" >&2
			exit 1
		fi
		jobs=$(sysctl -n hw.ncpu)
		archopts=-march=native
		;;
	*)
		jobs=$(nproc)
		archopts="-march=native -fPIC"
		if [ $qt = 1 ]; then
			extra=(USE_QTDEBUG=1 BUILDDIR=build-qt)
		elif [ $gtk = 1 ]; then
			extra=(USE_QTDEBUG=0 BUILDDIR=build-gtk)
			export PINESY_DEBUG_GTK=1
		else
			# no Qt in the engine: the GTK front end must not load it
			extra=(USE_QTDEBUG=0)
		fi
		;;
esac

echo "build-mame: SOURCES=$sources"
cd "$mame"
make REGENIE=1 PRECOMPILE=0 -j"$jobs" PYTHON_EXECUTABLE=python3 TOOLS=0 OSD=pinesy \
	"OVERRIDE_CC=ccache clang" "OVERRIDE_CXX=ccache clang++" "ARCHOPTS=$archopts" \
	SOURCES="$sources" "${extra[@]}" "$@"

"$here/engine/pi/build.sh" "$mame"

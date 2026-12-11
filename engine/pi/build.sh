#!/bin/bash
#
# Builds pinesy-pi, the program that runs the nextpi card's Pi
# (pinesy_pi_main.cpp).
#
#   engine/pi/build.sh [--windows] <mame-dir>
#
# It links the QEMU that MAME's build makes in <mame-dir>/build/qemu
# (mame/scripts/build-qemu.sh): libqemu-pinesy.a whole, so the linker
# keeps QEMU's machines and devices, which register themselves from
# constructors, then libqemu-pinesy-deps.a and the options in
# link-flags.txt. The program is <mame-dir>/build/pinesy-pi, beside the
# QEMU build, where the engine looks for it when it runs from the MAME
# tree (pinesy_pi.h). It is linked again only when a source or QEMU's
# build is newer than it. bash 3.2 and BSD tools.
#
# --windows links pinesy-pi.exe for Windows x86_64 with MinGW-w64 from
# the QEMU build in <mame-dir>/build-win/qemu, into <mame-dir>/build-win.
# PINESY_CROSS is the cross compiler's prefix (x86_64-w64-mingw32-);
# empty in an MSYS2 UCRT64 shell.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
windows=0
if [ "${1:-}" = --windows ]; then
	windows=1
	shift
fi
mame=${1:?usage: engine/pi/build.sh [--windows] <mame-dir>}
if [ $windows = 1 ]; then
	qemu=$mame/build-win/qemu
	out=$mame/build-win/pinesy-pi.exe
else
	qemu=$mame/build/qemu
	out=$mame/build/pinesy-pi
fi

for input in "$qemu/libqemu-pinesy.a" "$qemu/libqemu-pinesy-deps.a" "$qemu/link-flags.txt"; do
	if [ ! -f "$input" ]; then
		echo "engine/pi/build.sh: $input is missing; build the engine first (build-mame.sh)" >&2
		exit 1
	fi
done

sources=("$here/pinesy_pi_main.cpp" "$here/pi_link.h" "$here/../../qemu/include/pinesy/bridge.h")
stale=0
[ -x "$out" ] || stale=1
for input in "${sources[@]}" "$qemu/libqemu-pinesy.a" "$qemu/libqemu-pinesy-deps.a" "$qemu/link-flags.txt" "$0"; do
	[ "$input" -nt "$out" ] && stale=1
done
[ $stale = 1 ] || exit 0

if [ $windows = 1 ]; then
	whole=(-Wl,--whole-archive "$qemu/libqemu-pinesy.a" -Wl,--no-whole-archive)
else
	case "$(uname -s)" in
		Darwin) whole=(-Wl,-force_load,"$qemu/libqemu-pinesy.a") ;;
		*) whole=(-Wl,--whole-archive "$qemu/libqemu-pinesy.a" -Wl,--no-whole-archive) ;;
	esac
fi

# Each line of link-flags.txt is one option, and "-framework X" is two
# words
flags=()
while IFS= read -r line; do
	[ -n "$line" ] || continue
	for word in $line; do
		flags+=("$word")
	done
done <"$qemu/link-flags.txt"

echo "engine/pi/build.sh: linking $out"
if [ $windows = 1 ]; then
	# the control link and the UART are Windows sockets
	"${PINESY_CROSS:-}g++" -std=c++20 -O2 -Wall -Wextra -pthread \
		-o "$out.new" "$here/pinesy_pi_main.cpp" \
		"${whole[@]}" "$qemu/libqemu-pinesy-deps.a" "${flags[@]}" -lws2_32
	mv "$out.new" "$out"
	exit 0
fi
clang++ -std=c++20 -O2 -Wall -Wextra -pthread \
	-o "$out.new" "$here/pinesy_pi_main.cpp" \
	"${whole[@]}" "$qemu/libqemu-pinesy-deps.a" "${flags[@]}"
mv "$out.new" "$out"

#!/bin/bash
# license:BSD-3-Clause
# copyright-holders:D. Rimron-Soutter
#
# Makes the Windows installer from the app that windows/build.sh built,
# in an MSYS2 UCRT64 shell:
#
#   windows/package.sh <version> [<output-file>]
#
# The output is ../build/windows/Pinesy-<version>-setup.exe by default
# (installer/pinesy.nsi says what it installs). With PINESY_SIGNING set,
# every program and library of the app and the installer itself are
# signed with Authenticode first (sign.sh); without it they are not, and
# the log says so.

set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
public=$(cd "$here/.." && pwd)
version=${1:?usage: windows/package.sh <version> [<output-file>]}
app=$public/build/windows/Pinesy
out=${2:-$public/build/windows/Pinesy-$version-setup.exe}

command -v makensis >/dev/null || { echo "package.sh: missing makensis: pacman -S mingw-w64-ucrt-x86_64-nsis" >&2; exit 1; }
[ -f "$app/Pinesy.exe" ] || { echo "package.sh: build the app first: windows/build.sh" >&2; exit 1; }

mapfile -t binaries < <(find "$app" -type f \( -iname '*.exe' -o -iname '*.dll' -o -iname '*.com' \))
"$here/sign.sh" "${binaries[@]}"

sign=()
if [ -n "${PINESY_SIGNING:-}" ] && [ -f "$PINESY_SIGNING/signing.env" ]; then
	# NSIS runs it through the command prompt, on the uninstaller and on the setup program
	sign=("-DSIGN=\"$(cygpath -w "$(command -v bash)")\" \"$(cygpath -w "$here/sign.sh")\"")
fi

mkdir -p "$(dirname "$out")"
makensis -V2 -WX -DVERSION="$version" -DSOURCE="$(cygpath -w "$app")" -DOUTFILE="$(cygpath -w "$out")" \
	"${sign[@]}" "$(cygpath -w "$here/installer/pinesy.nsi")"
echo "package.sh: made $out"

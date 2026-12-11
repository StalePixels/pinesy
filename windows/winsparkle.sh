#!/bin/bash
# license:BSD-3-Clause
# copyright-holders:D. Rimron-Soutter
#
# Gets WinSparkle, the Windows app's updater, and prints the folder it is
# in.
#
#   windows/winsparkle.sh
#
# The release named below is downloaded once from WinSparkle's GitHub
# releases into ../build/winsparkle/<version>, and checked against its
# SHA-256. windows/build.sh puts x64/Release/WinSparkle.dll beside the
# app. bin/winsparkle-tool.exe signs updates with EdDSA.

set -euo pipefail

version=0.9.4
sha256=6037df37fc263bd1650a1c4949681a9d40ffe991d01f35892a406cb5d103c976
url=https://github.com/vslavik/winsparkle/releases/download/v$version/WinSparkle-$version.zip

here=$(cd "$(dirname "$0")" && pwd)
dir=$here/../build/winsparkle/$version

if [ ! -f "$dir/x64/Release/WinSparkle.dll" ]; then
	rm -rf "$dir.part"
	mkdir -p "$dir.part"
	curl -fsSL -o "$dir.part/WinSparkle.zip" "$url"
	got=$(sha256sum "$dir.part/WinSparkle.zip" | cut -d' ' -f1)
	if [ "$got" != "$sha256" ]; then
		echo "winsparkle.sh: WinSparkle-$version.zip has SHA-256 $got, not $sha256" >&2
		exit 1
	fi
	unzip -q "$dir.part/WinSparkle.zip" -d "$dir.part/unpacked"
	mv "$dir.part/unpacked/WinSparkle-$version"/* "$dir.part/"
	rm -rf "$dir.part/unpacked" "$dir.part/WinSparkle.zip"
	rm -rf "$dir"
	mv "$dir.part" "$dir"
fi
cd "$dir" && pwd

#!/bin/bash
# license:BSD-3-Clause
# copyright-holders:D. Rimron-Soutter
#
# Signs Windows programs and libraries with Authenticode, through Azure
# Artifact Signing, in an MSYS2 shell:
#
#   windows/sign.sh <file>...
#
# PINESY_SIGNING names a folder that holds the signing setup, outside any
# repository:
#
#   signing.env     shell lines that set SIGNTOOL (the path of signtool.exe
#                   from the Windows SDK), DLIB (the path of
#                   Azure.CodeSigning.Dlib.dll from Artifact Signing's
#                   client tools), and AZURE_TENANT_ID, AZURE_CLIENT_ID and
#                   AZURE_CLIENT_SECRET (the service principal that may sign)
#   metadata.json   Artifact Signing's metadata: Endpoint,
#                   CodeSigningAccountName and CertificateProfileName
#
# A file that already has a valid signature, such as Microsoft's own DLLs,
# is left as it is. Without PINESY_SIGNING, or with no signing.env in it,
# nothing is signed and the script says so in one line.

set -euo pipefail

setup=${PINESY_SIGNING:-}
if [ -z "$setup" ] || [ ! -f "$setup/signing.env" ]; then
	echo "sign.sh: no Authenticode signing set up (PINESY_SIGNING); the files stay unsigned"
	exit 0
fi
# shellcheck disable=SC1091
. "$setup/signing.env"
export AZURE_TENANT_ID AZURE_CLIENT_ID AZURE_CLIENT_SECRET

unsigned=()
for file in "$@"; do
	if "$SIGNTOOL" verify //pa //q "$(cygpath -w "$file")" >/dev/null 2>&1; then
		continue
	fi
	unsigned+=("$(cygpath -w "$file")")
done
[ ${#unsigned[@]} -gt 0 ] || exit 0

"$SIGNTOOL" sign //v //fd SHA256 //tr http://timestamp.acs.microsoft.com //td SHA256 \
	//dlib "$(cygpath -w "$DLIB")" //dmdf "$(cygpath -w "$setup/metadata.json")" "${unsigned[@]}"

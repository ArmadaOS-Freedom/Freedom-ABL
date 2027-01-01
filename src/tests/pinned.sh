#!/usr/bin/env bash
# Pass the editor checkout read-only to the container. Only the pinned trees
# below are exported. Do not reset, clean or patch the developer's checkout.
set -euo pipefail
umask 077

: "${OPENABL_TREE:=/oabl}"
: "${EDK_TREE:=$OPENABL_TREE/build/edk2}"
test "$(id -u)" != 0
test "$#" -gt 0
oa=e0d7281b323d4c6797382e752a86a1a5bdab4b4a
edk=aef4e86045bd151a54d33bab8ae5e8e62462a8f4
tmp=$(mktemp -d /tmp/fabl-upstream.XXXXXXXX)
trap 'if [[ "$tmp" == /tmp/fabl-upstream.???????? ]]; then rm -rf -- "$tmp"; fi' EXIT
export OABL="$tmp/openabl"
export EDK="$OABL/build/edk2"
mkdir -p "$EDK"
extract() {
    local source=$1 rev=$2 dest=$3
    shift 3
    local opts=(-c "safe.directory=$source" -C "$source")
    test "$(git "${opts[@]}" rev-parse --verify "$rev^{commit}")" = "$rev"
    git "${opts[@]}" archive --format=tar "$rev" -- "$@" |
        tar --no-same-owner --no-same-permissions -C "$dest" -xf -
}
extract "$OPENABL_TREE" "$oa" "$OABL" Base Core Efi Rt Abl/QcomModulePkg/Include
extract "$EDK_TREE" "$edk" "$EDK" MdePkg/Include MdeModulePkg/Include EmbeddedPkg/Include \
    EmbeddedPkg/Library/FdtLib QcomModulePkg/Include
test -f "$OABL/Core/Bls.c"
test -f "$EDK/MdePkg/Include/Uefi.h"
printf 'OpenABL %s\nEDK2 %s\n' "$oa" "$edk"
"$@"

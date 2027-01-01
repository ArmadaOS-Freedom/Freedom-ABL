#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -std=gnu11 -O1 -g -fshort-wchar -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DOABL_UEFI -DMDEPKG_NDEBUG -DFABL_TB323FU_OBSERVE_12 -Dstatic_assert=_Static_assert \
    -I/device -I/src/efi -I/src -I"$OABL" -I/deps -isystem /fsedk/MdePkg/Include -isystem /fsedk/MdePkg/Include/X64 \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie \
    /check/test_load12.c /src/efi/common.c "$OABL"/Core/EfiData.c "$OABL"/Base/{Buffer,Text}.c -o load12_test
./load12_test

#!/usr/bin/env bash
set -euo pipefail
cd /tmp
test -s kernel13
cc -std=gnu11 -O1 -g -fshort-wchar -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DFABL_TB323FU_DEFER_LOG -DOABL_UEFI -DMDEPKG_NDEBUG -Dstatic_assert=_Static_assert \
    -I/oabl -isystem /fsedk/MdePkg/Include -isystem /fsedk/MdePkg/Include/X64 \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie \
    /device/test_file_boot.c /oabl/Core/EfiData.c /oabl/Base/{Buffer,Text}.c -o file_boot_test
./file_boot_test

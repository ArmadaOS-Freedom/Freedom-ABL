#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -std=gnu11 -O1 -g -fshort-wchar -Wall -Wextra -Werror \
    -DOABL_UEFI -DMDEPKG_NDEBUG -Dstatic_assert=_Static_assert \
    -I/device -I/src/efi -I/src -I"$OABL" -I/deps -isystem /fsedk/MdePkg/Include -isystem /fsedk/MdePkg/Include/X64 \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie \
    /check/test_boot_options.c -o boot_options_test
./boot_options_test

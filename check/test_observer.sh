#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -std=gnu11 -O1 -g -fshort-wchar -Wall -Wextra -Werror -DOABL_UEFI -DMDEPKG_NDEBUG \
    -Dstatic_assert=_Static_assert -I/device -I"$OABL" -isystem "$EDK"/MdePkg/Include \
    -isystem "$EDK"/MdePkg/Include/X64 -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie /check/test_observer.c -o observe_test
./observe_test

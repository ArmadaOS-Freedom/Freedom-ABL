#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -std=gnu11 -O1 -g -fshort-wchar -Wall -Wextra -Werror -Wno-unused-function \
    -DOABL_UEFI -DMDEPKG_NDEBUG -Dstatic_assert=_Static_assert \
    -I/device -I/src/efi -I/src -I/oabl -I/deps -isystem /fsedk/MdePkg/Include \
    -isystem /fsedk/MdePkg/Include/X64 -isystem /edk/QcomModulePkg/Include \
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie \
    /device/test_arm64_inputs.c -o arm64_inputs_test
./arm64_inputs_test

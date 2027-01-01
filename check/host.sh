#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cc=(cc -std=gnu11 -Wall -Wextra -Werror -Isrc)
for unit in policy android_state; do
    test_file="$unit.c"
    if [[ $unit == android_state ]]; then test_file=android_state.cases.c; fi
    "${cc[@]}" "$@" "src/tests/$test_file" "src/efi/$unit.c" -o "$work/$unit"
    "$work/$unit"
done
"${cc[@]}" -O2 -shared -fPIC -Ideps device/menu_control.c \
    deps/monocypher{,-ed25519}.c -o "$work/menu_control.so"
export PYTHONPATH="$PWD/device"
FABL_CONTROL_LIB="$work/menu_control.so" python3 -B check/test_control.py
python3 -B check/test_fablboot.py

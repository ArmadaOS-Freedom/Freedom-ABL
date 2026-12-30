#!/usr/bin/env bash
set -euo pipefail
bash tests/pinned.sh cc -fPIC -shared -Wall -Wextra -O2 -I/deps /device/menu_control.c \
    /deps/monocypher.c /deps/monocypher-ed25519.c -o /tmp/menu_control.so
python3 -B /device/test_control.py
python3 -B /device/test_fablboot.py

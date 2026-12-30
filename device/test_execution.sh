#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -Wall -Wextra -Werror -std=c11 -g -O1 -fno-omit-frame-pointer -no-pie \
    -fsanitize=address,undefined -fno-sanitize-recover=all /device/test_execution.c -o exec_test
./exec_test
cd /device
python3 -B test_fablboot.py

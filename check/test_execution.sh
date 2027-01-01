#!/usr/bin/env bash
set -euo pipefail
cd /tmp
cc -Wall -Wextra -Werror -I/device -std=c11 -g -O1 -fno-omit-frame-pointer -no-pie \
    -fsanitize=address,undefined -fno-sanitize-recover=all /check/test_execution.c -o exec_test
./exec_test

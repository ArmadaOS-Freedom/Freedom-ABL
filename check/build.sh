#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Run inside a fresh container with the inputs listed in docs/build.md.
set -euo pipefail
cd /src
export EDK_TREE=/edk PARENT_DIR=/entry PYTHONDONTWRITEBYTECODE=1
export FABL_BLS=${FABL_BLS:-13} FABL_NATIVE_MODE=${FABL_NATIVE_MODE:-check}
bash /check/check_native.sh projection
bash /device/test_console.sh
mkdir -p /tmp/empty
bash /star/theme.sh
bash tests/pinned.sh python3 -B /device/build.py
python3 -B /device/check_layout.py
python3 -B /device/verify_pair.py /out "$(sha256sum /out/efisp-v01.bin | cut -c1-64)"

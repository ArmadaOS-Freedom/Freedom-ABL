#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Run inside a fresh container with the inputs listed in docs/build.md.
set -euo pipefail
cd /src
export EDK_TREE=/edk PARENT_DIR=/entry PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=/device
export FABL_BLS=${FABL_BLS:-13} FABL_NATIVE_MODE=${FABL_NATIVE_MODE:-check}
bash /check/host.sh
bash /check/check_native.sh projection
for test in /check/test_*.sh; do
    EDK=/edk bash "$test"
done
python3 -B /check/test_freedom13.py
bash /star/theme.sh
bash tests/pinned.sh python3 -B /device/build.py
python3 -B /device/check_layout.py
python3 -B /device/verify_pair.py /out "$(sha256sum /out/efisp-v01.bin | cut -c1-64)"

#!/usr/bin/env bash
set -euo pipefail
src=/freedom/devices/lenovo-tb323fu/boot/kshim-success-source/src/arch/arm64/startup.S
test "$(sha256sum "$src" | cut -d' ' -f1)" = 3fb9744407a00e1ec2a7b6d9429dbcc01efbb80cb98253bce224eee4fde1875e
# Link only the Linux ABI tail shared with the working kShimC build.
{
  cat /device/native_entry.S
  printf '\n'
  sed -n '/^\.global arm64_boot_linux$/,/^\.global arm64_boot_image$/{ /^\.global arm64_boot_image$/!p; }' "$src"
} | clang -target aarch64-unknown-windows -c -x assembler -o "$1" -

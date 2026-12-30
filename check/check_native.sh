#!/usr/bin/env bash
# Only read authenticated profiles. No VM boot and no use of physical addresses.
set -euo pipefail
export LC_ALL=C
K=/freedom/devices/lenovo-tb323fu/boot/kshim-success-source/src
cd /tmp
if [[ ${1:-} == projection ]]; then
    bash /check/run.sh signed-disk
else
    sed '/^C=(/,$d' /check/run.sh > prepare.sh
    grep -qx 'PY' prepare.sh
    bash prepare.sh
fi
cd "$K"
echo '0e9f3e4de659135e82a7fb413ea1d595f022bcaa923318c20e31624b44108428  arch/arm64/boot_disk_stage.c' | sha256sum -c -
sed -n '/^#define KSHIM_.*\(CAP\|OFFSET\|WINDOW_BYTES\) /p' arch/arm64/boot_disk_stage.c >/tmp/stage_sizes.h
test "$(sha256sum dt/{boot_disk_kernel,dt,handoff,handoff_reservations,memory_overlay,initrd}.c include/{dt,dt_handoff,initrd,manifest,boot_disk_kernel}.h | sha256sum | cut -d' ' -f1)" = 26abd63604dc08d6997003b475d914e487f3e14862cd468060bf7ab91bea0998
echo 'edbe9805ec5b0abb34d43f6f4457cd0528aac0ce9f12bf4533d2b7e0b6c5b679  dt/boot_disk_memory.c' | sha256sum -c -
sha256sum dt/{dt,handoff,handoff_reservations,memory_overlay,boot_disk_kernel,boot_disk_memory,initrd}.c
cd /kfdt
test "$(sha256sum *.c include/*.h | sha256sum | cut -d' ' -f1)" = 3132dbc4b78d4fd213d3685bd8ed4cd6df10e73ad51bf05256d3b89d9a96edf1
cd /tmp
cc -std=gnu11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined \
   -fno-sanitize-recover=all -ffunction-sections -fdata-sections -Wl,--gc-sections -no-pie \
   -I/tmp -I/kfdt/include -I"$K/include" /check/check_native.c \
   "$K"/dt/{dt,handoff,handoff_reservations,memory_overlay,boot_disk_kernel,boot_disk_memory,initrd}.c \
   /kfdt/*.c -o check_native
for profile in profile12 profile13; do
    echo "signed $profile"
    (cd "$profile" && ../check_native "$@")
done

#!/usr/bin/env bash
# Compile pinned kShimC components for the selected disk profile.
set -euo pipefail
export LC_ALL=C
K=/freedom/devices/lenovo-tb323fu/boot/kshim-success-source/src
out=$(realpath -m "$1")
tmp=$(mktemp -d /tmp/arm64-layout.XXXXXXXX)
cd "$K"
if [[ ${FABL_NATIVE_MODE:-check} == boot || $out == *.a ]];then
  sha256sum --quiet -c - <<'EOF'
fad0a9736e92fd803392a38f8b8f20af3d311a6c8e5e2b91b913f85de832be1c  dt/boot_disk_kernel.c
36d0c6397402ac93ddd8086ce81da3e90e8cb285bc1ee11a94a1feba1d79634a  include/boot_disk_kernel.h
EOF
  kernel=("$K/dt/boot_disk_kernel.c")
else
  kernel=()
fi
test "$(sha256sum dt/{dt,boot_disk_memory,initrd}.c include/{dt,boot_disk_memory,initrd,manifest,bitops}.h arch/arm64/boot_disk_stage.c | sha256sum | cut -d' ' -f1)" = 755b17257486b248d65402c54f9ef18b8353d1273abe1d2f913984af46b70c79
sed -n '/^#define KSHIM_.*\(CAP\|OFFSET\|WINDOW_BYTES\) /p' arch/arm64/boot_disk_stage.c >"$tmp/stage_sizes.h"
test "$(sha256sum core/{boot_disk_manifest,boot_disk_binding,boot_ext4,boot_disk_load,storage_block}.c include/{boot_disk_manifest,boot_disk_binding,boot_disk_entry,boot_ext4,storage_block,boot_disk_load}.h ../CMakeLists.txt|sha256sum|cut -d' ' -f1)" = 3db7be21c79f0e8016774f079f27b0556e9c5e652aa5f29ae04ca17f22c0d608
cd /bearssl
# BearSSL 7bea48e5e850ab4cafbe68d3765cdaba13a86d6f, matching kShimC.
crypto=(src/{int/i31_*,int/i32_div32,ec/ec_p256_m31,ec/ec_secp256r1,ec/ec_secp384r1,ec/ec_secp521r1,ec/ecdsa_i31_vrfy_asn1,ec/ecdsa_i31_vrfy_raw,ec/ecdsa_i31_bits,ec/ecdsa_atr,hash/sha2small,codec/dec32be,codec/enc32be,codec/ccopy}.c)
test "$(sha256sum inc/*.h src/{config,inner}.h "${crypto[@]}"|sha256sum|cut -d' ' -f1)" = 51b7f3aa79afc2c142fa3a48c063f3382e82caf25eab43bec20df41dc005cd58
python3 - >"$tmp/armada_disk_boot_key.h" <<'PY'
import hashlib,pathlib
from cryptography.hazmat.primitives import serialization as keys
from cryptography.hazmat.primitives.asymmetric import ec
pem=pathlib.Path('/trusted.pub').read_bytes()
if not __debug__:raise ValueError('enable input checks')
assert hashlib.sha256(pem).hexdigest()=='dfb76c7d7ac31dd7063e7b9dde19e59a31efb4c7421bf3c85284088d6f8616c3'
key=keys.load_pem_public_key(pem)
assert isinstance(key.curve,ec.SECP256R1)
point=key.public_bytes(keys.Encoding.X962,keys.PublicFormat.UncompressedPoint)
assert hashlib.sha256(point).hexdigest()=='0b1d96f7fbcd8347ff9e5322ef8f6ac3f22bdd8b2d678ae24fee78677f195129'
print('static const uint8_t armada_disk_boot_key[65]={'+','.join(map(str,point))+'};')
PY
cd /kfdt
test "$(sha256sum *.c include/*.h | sha256sum | cut -d' ' -f1)" = 3132dbc4b78d4fd213d3685bd8ed4cd6df10e73ad51bf05256d3b89d9a96edf1
sources=(/kfdt/fdt{,_ro,_rw,_wip,_check,_addresses}.c)
# Keep the original kShimC libfdt separate from the menu's copy.
python3 - "$tmp/legacy.h" "${sources[@]}" <<'PY'
import pathlib,re,sys
names=set()
for path in sys.argv[2:]:
    names.update(re.findall(r'^[A-Za-z_][A-Za-z_0-9 *]*?\b(fdt_[A-Za-z_0-9]+)\s*\(',
                            pathlib.Path(path).read_text(),re.M))
assert {'fdt_path_offset','fdt_check_header','fdt_setprop'} <= names
pathlib.Path(sys.argv[1]).write_text(''.join(f'#define {n} legacy_{n}\n' for n in sorted(names)))
PY
cd "$tmp"
flags=(-std=gnu11 -ffunction-sections -fdata-sections -fshort-wchar -I. -I/bearssl/inc -I/bearssl/src -I/kfdt/include -I"$K/include" -include legacy.h)
case "$out" in
  *.a) cc=cc; ar=ar; flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all);;
  *.lib) cc=clang; ar=llvm-ar; flags+=(-target aarch64-unknown-windows -O2 -ffreestanding -fno-stack-protector
          -I"$OABL"/Rt/Include -include /device/native_libc.h);;
  *) exit 2;;
esac
sources+=("$K"/dt/{dt,boot_disk_memory,initrd}.c /device/native_window.c "${kernel[@]}")
if (( ${#kernel[@]} )); then flags+=(-DFABL_DISK_KERNEL); fi
sources+=("$K"/core/{boot_disk_manifest,boot_disk_binding,boot_ext4,boot_disk_load,storage_block}.c)
sources+=("${crypto[@]/#//bearssl/}" /device/native_disk.c)
"$cc" "${flags[@]}" -c "${sources[@]}"
shopt -s nullglob
objects=(./*.o ./*.obj)
test "${#objects[@]}" = "${#sources[@]}"
"$ar" rcs "$out" "${objects[@]}"

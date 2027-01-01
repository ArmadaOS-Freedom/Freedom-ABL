#!/usr/bin/env bash
# Isolated host test only. Run with the same /device, /src, /edk, /fsedk,
# /oabl, /deps, /boot.img, /trusted.pub and /e2tools mounts as the EFI tests.
# /root-superblock is the read-only 4 KiB block at 64 KiB of the same backup.
set -euo pipefail
test -f /root-superblock
cd /tmp
export PYTHONPATH=/device PYTHONDONTWRITEBYTECODE=1
mkdir profile12 profile13
echo 'extern const UINT8 fs_pe[1];' > ext4_payload.h
python3 - <<'PY'
from pathlib import Path
import hashlib
import build,freedom12,freedom13
superblock=Path('/root-superblock').read_bytes()
assert len(superblock)==4096 and hashlib.sha256(superblock).hexdigest()==build.PROFILE['root_superblock_sha256']
build.WORK=Path('/tmp')
build.binding_table()
for num,m in [(12,freedom12),(13,freedom13)]:
    dest=Path('profile'+str(num))
    m.profile(dest,dest)
    for key,path,size,_ in m.FILES:
     if key in ('bls','kernel','ramdisk','binding','pending','finished','manifest','signature','board'):
            raw=m.archived(path)
            assert len(raw)==size
            (dest/key).write_bytes(raw)
PY
if [[ ${1:-} == prepare ]]; then exit 0; fi
C=(-std=gnu11 -O1 -g -fshort-wchar -ffunction-sections -fdata-sections -Wl,--gc-sections -DOABL_UEFI -DMDEPKG_NDEBUG -DFABL_TB323FU_GEN12 -Dstatic_assert=_Static_assert -I/tmp -I/device -I/src/efi -I/src -I/oabl -I/deps -isystem /fsedk/MdePkg/Include -isystem /fsedk/MdePkg/Include/X64 -I/edk/EmbeddedPkg/Include -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie)
# The unused ARM counter at the end of Efi.c is not a host instruction.
C+=(-isystem /edk/QcomModulePkg/Include)
if [[ ${1:-} == native-tree ]];then C+=(-DCHECK_NATIVE_TREE_ONLY);fi
if [[ ${1:-} == signed-disk || ${1:-} == signed-transfer ]];then C+=(-DCHECK_NATIVE_DISK -DFABL_NATIVE_DISK);fi
sed '/^\/\/ Reads the virtual counter/,$d' /oabl/Efi/Efi.c > host-efi.c
grep -q '^StartImageFreeExitData (' host-efi.c
cc "${C[@]}" -include /src/efi/fdt_environment.h -c /edk/EmbeddedPkg/Library/FdtLib/{fdt,fdt_ro,fdt_rw,fdt_wip}.c
bash /device/native_window.sh /tmp/native-window.a
run_profile() {
  local n=$1 action=$2
  D=(-DFABL_TB323FU_OBSERVE_12)
  if [ "$n" = 13 ];then D=(-DFABL_TB323FU_FILE13 -DFABL_CURRENT_13);fi
  cc "${C[@]}" "${D[@]}" -I/tmp/profile$n -include /src/efi/fdt_environment.h -c /device/freedom12.c -o board$n.o
  cc "${C[@]}" "${D[@]}" -c /src/efi/handoff.c -o handoff$n.o
  cc "${C[@]}" "${D[@]}" -I/tmp/profile$n -include /src/efi/fdt_environment.h -c /check/check_dtb.c -o check-dt$n.o
  cc "${C[@]}" "${D[@]}" -Dtrace=common_trace -Dread_file=common_read -Dmetadata_volume=common_volume \
     -Dsame_disk=common_disk -Don_provisioned_disk=common_provisioned -c /src/efi/common.c -o common$n.o
  cc "${C[@]}" "${D[@]}" -I/tmp/profile$n /check/check.c board$n.o handoff$n.o common$n.o check-dt$n.o \
     fdt*.o /oabl/Base/{Buffer,Text,Print}.c /oabl/Core/{EfiData,Bls,BootEntry,Sha2}.c host-efi.c \
     /tmp/native-window.a -o profile$n/test
  if [[ $action == signed-disk || $action == signed-transfer ]];then
    T=("${C[@]}" "${D[@]}" -I/tmp/profile$n -DFABL_NATIVE_BOOT -DCHECK_TRANSFER)
    cc "${T[@]}" -include /src/efi/fdt_environment.h -c /device/freedom12.c -o boot$n.o
    cc "${T[@]}" /check/check.c boot$n.o handoff$n.o common$n.o check-dt$n.o \
       fdt*.o /oabl/Base/{Buffer,Text,Print}.c /oabl/Core/{EfiData,Bls,BootEntry,Sha2}.c host-efi.c \
       /tmp/native-window.a -o profile$n/transfer
    (cd profile$n && ./transfer)
  fi
  if [[ $action != signed-transfer ]];then (cd profile$n && ./test);fi
}
run_profile 12 "${1:-}" & first=$!
run_profile 13 "${1:-}" & second=$!
status=0
wait "$first" || status=$?
wait "$second" || status=$?
if ((status));then exit "$status";fi
if [[ -z ${1:-} ]];then python3 -B /check/check_context.py;fi

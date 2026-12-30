"""Check the signed, historically booted Haptics R2 deployment, without
accepting or completing its pending legacy switch. One build selects one BLS.
"""
import hashlib
import json
from board_profile import PROFILE
import struct
import uuid
from pathlib import Path

from freedom12 import (BOOT, ROOT, REFERENCE, TRUST, archived, array, check, emit_disk_context,
                       data, sha, verify_manifest, emit_native_size, COMMIT as RECOVERY)

TREE = PROFILE['tree13']
COMMIT = PROFILE['commit13']
CURRENT_GEN = PROFILE['target_generation']
PREVIOUS_GEN = PROFILE['previous_generation']
BASE = '/armada/boot/'
BOARD = BASE + 'TB323FU/'
# Resolve fragmented files by name. The signed lengths alone do not
# imply contiguous storage after their first data block.
FILES = (
    ('bls', '/loader/entries/ostree-13.conf', 981, [(32897, 1)]),
    ('binding', BASE+'binding.bin', 152, [(91392, 1)]),
    ('manifest', BOARD+'manifest.bin', 160, [(91390, 1)]),
    ('signature', BOARD+'manifest.sig', 71, [(91391, 1)]),
    ('kernel', BASE+'kernel.img', 78612992, []),
    ('ramdisk', BASE+'initramfs.img', 23575244, []),
    ('board', BOARD+'board.dtb', 143990, [(71488, 36)]),
    ('pending', '/armada/pending-switch.json', 325, [(92608, 1)]),
    ('finished', '/armada/finished-switch.json', 533, [(116224, 1)]),
)
PINS = PROFILE['file_sha256']


def validate(items, key, read=archived):
    verify_manifest(key, items)
    check(all(sha(items[k]).hex() == v for k, v in PINS.items()), 'changed deployment')
    check(items['binding'] == b'ARMDEP1'+bytes(9)+(TREE+COMMIT).encode()+bytes(8),
          'deployment binding')
    pending = json.loads(items['pending'])
    finished = json.loads(items['finished'])
    check(pending['model'] == finished['model'] == 'TB323FU' and
          finished['newDeployment'] == pending['currentDeployment'] == 'default/'+RECOVERY+'.0'
          and pending['newDeployment'] == 'default/'+COMMIT+'.0'
          and pending['expected'] == PREVIOUS_GEN and pending['target'] == CURRENT_GEN
          and 'receipt' not in pending and finished['receipt']['planSha256'], 'legacy state')
    lines = items['bls'].decode('ascii').splitlines()
    fields = dict(line.split(' ', 1) for line in lines)
    check(len(fields) == len(lines) and fields['version'] == '13', 'BLS identity')
    opts = fields['options'].split()
    check(all(opt in opts for opt in (
        'root=UUID='+ROOT, 'boot=UUID='+BOOT, 'ostree=/ostree/boot.1/default/'+TREE+'/0',
        'armada.deployment=default/'+COMMIT+'.0', 'rootflags=subvol=root,noatime,compress=zstd:1,discard=async')),
        'BLS options')
    for field, name in [('linux', 'kernel'), ('initrd', 'ramdisk')]:
        path = fields[field]
        check(path.startswith('/boot/ostree/default-'+TREE+'/') and read(path) == items[name],
              'BLS asset '+name)
    kernel = items['kernel']
    check(kernel[:2] == b'MZ' and kernel[56:60] == b'ARMd' and
          kernel[64:70] == b'PE\0\0d\xaa' and struct.unpack_from('<H', kernel, 156)[0] == 10,
          'arm64 EFI stub')
    # The EFI file-boot verifier compares every initialized byte after mapping.
    # Keep this specific to the measured flat, relocation-free ARM64 image.
    check(len(kernel)==78612992 and struct.unpack_from('<H',kernel,70)[0]==2 and
          struct.unpack_from('<H',kernel,84)[0]==160 and
          struct.unpack_from('<H',kernel,88)[0]==0x20b and
          struct.unpack_from('<Q',kernel,112)[0]==0 and
          struct.unpack_from('<II',kernel,144)==(0x4bd0000,0x10000) and
          struct.unpack_from('<I',kernel,196)[0]==6 and not any(kernel[200:248]),
          'BLS 13 PE header layout')
    check(struct.unpack_from('<8sIIII',kernel,248)==(b'.text\0\0\0',0x3320000,0x10000,0x3320000,0x10000) and
          struct.unpack_from('<8sIIII',kernel,288)==(b'.data\0\0\0',0x18a0000,0x3330000,0x17c8a00,0x3330000),
          'BLS 13 PE section layout')
    return fields


def profile(work, out):
    items = {}
    with open('/boot.img', 'rb') as capture:
        h = hashlib.sha256()
        for chunk in iter(lambda: capture.read(4*1024*1024), b''):
            h.update(chunk)
        check(capture.tell() == 1 << 30 and h.hexdigest() == REFERENCE, 'original EXT4 capture')
        capture.seek(1128)
        check(capture.read(16) == uuid.UUID(BOOT).bytes, 'boot UUID')
        for name, path, size, spans in FILES:
            blob = archived(path)
            check(len(blob) == size, 'size '+name)
            if spans:
                check(data(capture, spans, size) == blob, 'file extents '+name)
            items[name] = blob
    fields = validate(items, Path('/trusted.pub').read_bytes())
    with (work / 'freedom_profile.h').open('w') as dst:
        print('#pragma once\n#define FABL_CURRENT_13 1', file=dst)
        for name, value in [('boot_uuid', BOOT), ('root_uuid', ROOT)]:
            print('static const UINT8 '+name+'[16]='+array(uuid.UUID(value).bytes)+';', file=dst)
        for name, field in [('expected_kernel', 'linux'), ('expected_initrd', 'initrd'),
                            ('expected_options', 'options')]:
            print('static const char '+name+'[]='+json.dumps(fields[field])+';', file=dst)
        print('static const char expected_commit[]="'+COMMIT+'";', file=dst)
        emit_native_size(dst, items['kernel'])
        emit_disk_context(dst, fields, TREE, COMMIT)
        for name, _, size, spans in FILES:
            pairs = spans+[(0, 0)]*(2-len(spans))
            print('static const FileRef file_%s={%d,%s,{%s}};' %
                  (name, size, array(sha(items[name])), ','.join(array(pair) for pair in pairs)), file=dst)
    report = dict(generation=13, model='TB323FU', commit=COMMIT, originalCapture=REFERENCE,
                  publicKey=TRUST, manifestVerified=True, blsFilesMatch=True, espProvisioned=False,
                  pendingLegacySwitch=True, legacyReceiptPresent=False,
                  partitionWrites=False, sha256={k:sha(v).hex() for k,v in items.items()})
    (out / 'freedom.json').write_text(json.dumps(report, indent=2)+'\n')
    print('TB323FU #13 signed Haptics R2 BLS, board and legacy transaction verified, no confirmation')

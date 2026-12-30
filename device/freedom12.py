"""Seal an existing BLS generation into this board's pre-migration profile.

The runtime path only reads UFS. A changed block, binding, manifest or BLS
requires a new verified profile. It cannot fall back to a different entry.
"""
import hashlib
import json
from board_profile import PROFILE
from pathlib import Path
import struct
import subprocess
import uuid

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

REFERENCE = PROFILE['boot_image_sha256']
TRUST = 'dfb76c7d7ac31dd7063e7b9dde19e59a31efb4c7421bf3c85284088d6f8616c3'
TREE = PROFILE['tree12']
COMMIT = PROFILE['commit12']
BOOT = PROFILE['boot_uuid']
ROOT = PROFILE['root_uuid']
BASE = '/armada/recovery/'
BOARD = BASE+'TB323FU/'
FILES = (
    ('bls', '/loader/entries/ostree-12.conf', 945, [(32932, 1)]),
    ('binding', BASE+'binding.bin', 152, [(33282, 1)]),
    ('manifest', BOARD+'manifest.bin', 160, [(33280, 1)]),
    ('signature', BOARD+'manifest.sig', 70, [(33281, 1)]),
    ('kernel', BASE+'kernel.img', 64715264, [(233472, 15800)]),
    ('ramdisk', BASE+'initramfs.img', 57380724, [(249856, 8192), (4338, 5817)]),
    ('board', BOARD+'board.dtb', 141786, [(249280, 35)]),
)


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha(blob):
    return hashlib.sha256(blob).digest()


def data(src, spans, size):
    check(sum(n for _, n in spans) == (size+4095)//4096, 'extent length')
    b = bytearray()
    for pos, count in spans:
        check(pos > 0 and count > 0 and pos+count <= 262144, 'extent bounds')
        src.seek(4096*pos)
        b.extend(src.read(count*4096))
    check(len(b) >= size, 'short read')
    return bytes(b[:size])


def archived(path):
    return subprocess.run(['/e2tools/wrappers/debugfs', '-R', 'cat '+path, '/boot.img'],
                          check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout


def verify_manifest(key, items):
    check(sha(key).hex() == TRUST, 'Freedom public key')
    pub = serialization.load_pem_public_key(key)
    check(isinstance(pub, ec.EllipticCurvePublicKey), 'key type')
    raw = items['manifest']
    pub.verify(items['signature'], raw, ec.ECDSA(hashes.SHA256()))
    magic, version, board, *rest = struct.unpack('<8sII3Q32s32s32s24s', raw)
    check((magic, version, board) == (b'ARMBTV1\0', 1, 2), 'board manifest')
    for i, name in enumerate(('kernel', 'ramdisk', 'board')):
        check(len(items[name]) == rest[i] and sha(items[name]) == rest[3+i], name)


def array(raw):
    return '{'+','.join(str(x) for x in raw)+'}'


BLS_SHA256 = PROFILE['bls12_sha256']


def emit_native_size(dst, kernel):
    offset, size, flags = struct.unpack_from('<QQQ', kernel, 8)
    check(kernel[56:60] == b'ARMd' and offset == 0 and size and not (flags & 1)
          and max(size, len(kernel)) <= 130 * 1024**2, 'unsupported ARM64 Image layout')
    print('static const UINT64 native_image_bytes=%dULL;' % max(size, len(kernel)), file=dst)


def emit_disk_context(dst, fields, tree, commit):
    """Keep BLS for file selection and bind Freedom's disk context to its deployment."""
    options = fields['options'].split()
    bound = {'root': 'UUID='+ROOT, 'boot': 'UUID='+BOOT,
             'ostree': '/ostree/boot.1/default/'+tree+'/0',
             'armada.deployment': 'default/'+commit+'.0'}
    for name, value in bound.items():
        check([o for o in options if o.partition('=')[0] == name] == [name+'='+value],
              'non-unique '+name)
    static = [o for o in options if o.partition('=')[0] not in bound]
    check([o for o in static if o.partition('=')[0]=='rootflags'] ==
          ['rootflags=subvol=root,noatime,compress=zstd:1,discard=async'], 'root subvolume')
    check(not any(o == '--' or o.partition('=')[0] in {
        'initrd', 'baldur.end', 'cpuidle_psci_domain.allow_cluster_off',
        'msm.dpu_use_virtual_planes', 'armada.boot'} for o in static), 'ambiguous static options')
    # This must also equal /chosen/bootargs from the signed disk board at runtime.
    fixed = ' '.join(static + ['baldur.end=hold', 'cpuidle_psci_domain.allow_cluster_off=0',
                               'msm.dpu_use_virtual_planes=0'])
    bound['ostree'] = '/ostree/armada/'+commit+'.0'
    dynamic = ' '.join(k+'='+v for k,v in bound.items())
    print('static const char expected_board_args[]='+json.dumps(fixed)+';', file=dst)
    # Test boots must never commit a pending switch or start recovery or resizing.
    safety = ('armada.boot=fabl-efi efi=novamap '
              'systemd.mask=armada-edl-root-grow.service systemd.mask=armada-update-confirm.service '
              'systemd.mask=armada-linux-recovery.service ignore_loglevel '
              'systemd.show_status=yes rd.systemd.show_status=yes')
    base = ' '.join((fixed, dynamic))
    print('#ifdef FABL_NATIVE_DISK', file=dst)
    print('static const char native_arguments[]='+json.dumps(base)+';', file=dst)
    print('static const char disk_arguments[]='+json.dumps(base+' '+safety[safety.index('systemd.mask='):])+';', file=dst)
    print('#else', file=dst)
    cmd = ' '.join((fixed, dynamic, safety))
    check(cmd.isascii() and len(cmd) <= 1800, 'disk command line')
    print('static const char disk_arguments[]='+json.dumps(cmd)+';', file=dst)
    print('#endif', file=dst)


def profile(work, out):
    with open('/boot.img', 'rb') as f:
        h = hashlib.sha256()
        while True:
            chunk = f.read(4*1024*1024)
            if not chunk:
                break
            h.update(chunk)
        check(f.tell() == 1 << 30 and h.hexdigest() == REFERENCE, 'original EXT4 capture')
        f.seek(1128)
        check(f.read(16) == uuid.UUID(BOOT).bytes, 'boot UUID')
        items = {}
        for name, path, size, spans in FILES:
            raw = data(f, spans, size)
            check(raw == archived(path), 'file and extents disagree: '+name)
            items[name] = raw
    verify_manifest(Path('/trusted.pub').read_bytes(), items)
    check(items['binding'] == b'ARMDEP1'+bytes(9)+(TREE+COMMIT).encode()+bytes(8),
          'deployment binding')
    finished = json.loads(archived('/armada/finished-switch.json'))
    check(finished['newDeployment']=='default/'+COMMIT+'.0' and
          finished['model']=='TB323FU' and finished['receipt']['planSha256'], 'activated deployment')
    check(sha(items['bls']).hex()==BLS_SHA256,
          'selected BLS')
    fields = dict(line.split(' ', 1) for line in items['bls'].decode('ascii').splitlines())
    opts = fields['options'].split()
    check(fields['version']=='12' and all(token in opts for token in (
        'root=UUID='+ROOT, 'boot=UUID='+BOOT, 'ostree=/ostree/boot.1/default/'+TREE+'/0',
        'armada.deployment=default/'+COMMIT+'.0', 'rootflags=subvol=root,noatime,compress=zstd:1,discard=async')),
        'BLS options')
    for key, part in [('linux','kernel'), ('initrd','ramdisk')]:
        path = fields[key]
        check(path.startswith('/boot/ostree/default-'+TREE+'/') and
              items[part] == archived(path) == archived(path[5:]), 'BLS file '+key)
    kernel = items['kernel']
    check(kernel[:2]==b'MZ' and kernel[56:60]==b'ARMd' and kernel[64:70]==b'PE\0\0d\xaa'
          and struct.unpack_from('<H', kernel, 156)[0]==10, 'arm64 EFI stub')
    with (work/'freedom_profile.h').open('w') as dst:
        print('#pragma once', file=dst)
        for name, value in [('boot_uuid',BOOT),('root_uuid',ROOT)]:
            print('static const UINT8 '+name+'[16]='+array(uuid.UUID(value).bytes)+';', file=dst)
        for name, field in [('expected_kernel','linux'), ('expected_initrd','initrd'),
                            ('expected_options','options')]:
            print('static const char '+name+'[]='+json.dumps(fields[field])+';', file=dst)
        print('static const char expected_commit[]="'+COMMIT+'";', file=dst)
        emit_native_size(dst, kernel)
        emit_disk_context(dst, fields, TREE, COMMIT)
        for name, _, size, spans in FILES:
            pairs = spans+[(0,0)]*(2-len(spans))
            print('static const FileRef file_%s={%d,%s,{%s}};' %
                  (name, size, array(sha(items[name])), ','.join(array(pair) for pair in pairs)), file=dst)
    report = dict(generation=12, model='TB323FU', commit=COMMIT, originalCapture=REFERENCE,
                  publicKey=TRUST, manifestVerified=True, blsFilesMatch=True, espProvisioned=False,
                  partitionWrites=False, sha256={k:sha(v).hex() for k,v in items.items()})
    (out/'freedom.json').write_text(json.dumps(report,indent=2)+'\n')
    print('TB323FU #12 verified against signed manifest, binding, BLS and seven EXT4 files')


if __name__=='__main__':
    profile(Path('/tmp'),Path('/out'))

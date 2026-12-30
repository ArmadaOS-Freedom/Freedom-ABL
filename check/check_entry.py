"""Check the final ARM64 menu binaries, independently of the host observer."""
import json
from pathlib import Path
import re
import subprocess
import sys

from verify_pair import check, require_native_disk


def instructions(image, lo, hi):
    data = subprocess.check_output([
        'llvm-objdump', '-d', '--no-show-raw-insn', '--start-address=' + hex(lo),
        '--stop-address=' + hex(hi), str(image)
    ], text=True)
    found = {}
    for addr, op in re.findall(r'^\s*([0-9a-f]+):\s+(.+)$', data, re.M):
        found[int(addr, 16)] = ' '.join(op.split('<')[0].lower().split())
    assert list(found) == list(range(lo, hi, 4))
    return list(found.values())


def inspect(folder, mode, gen):
    root = Path(folder)
    info = json.loads((root / 'build.json').read_bytes())
    assert info['nativeMode'] == mode and info['linuxBls'] == gen
    signed = check(root, info['mediaSha256'])
    assert signed['verifiedSignatures'] == 3
    image = root / 'FABL.EFI'
    mapping = (root / 'menu.map').read_text()
    meta = json.loads((root / 'freedom.json').read_bytes())
    boot = mode == 'boot'
    for policy, transfer in [(True, not boot)]:
        try:
            require_native_disk(image.read_bytes(), mapping, gen, meta, policy, transfer)
        except ValueError as exc:
            assert str(exc).startswith('wrong transfer profile')
        else:
            raise AssertionError('accepted incompatible boot profile')
    if boot:
        def symbol(name):
            addr, = re.findall(r'\s' + name + r'\s+([0-9a-fA-F]+)\s+', mapping)
            return int(addr, 16)
        entry, tail = symbol('fabl_enter_linux'), symbol('arm64_boot_linux')
        ops = instructions(image, entry, tail)
        assert ops[0] == 'msr daifset, #0xf'
        assert 'mov x2, xzr' in ops and ops.count('b ' + hex(tail)) == 2
        for el in ('el1', 'el2'):
            i = ops.index('msr sctlr_' + el + ', x7')
            assert ops[i+1:i+3] == ['isb', 'b ' + hex(tail)]
        abi = instructions(image, tail, tail + 14 * 4)
        assert abi[:6] == ['mov x8, x0', 'mov x10, x2', 'mov x0, x1',
                           'mov x1, xzr', 'mov x2, xzr', 'mov x3, xzr']
        assert abi[-4:] == ['dsb sy', 'isb', 'add x8, x8, x10', 'br x8']
    print(f'PASS BLS #{gen} {mode} signatures=3 transfer={boot} sha256={signed["sha256"]}')


if __name__ == '__main__':
    if not __debug__ or len(sys.argv) != 4:
        raise SystemExit('check_entry.py CHECK13 BOOT13 BOOT12 (assertions required)')
    for path, (mode, gen) in zip(sys.argv[1:], [('check', 13), ('boot', 13), ('boot', 12)]):
        inspect(path, mode, gen)

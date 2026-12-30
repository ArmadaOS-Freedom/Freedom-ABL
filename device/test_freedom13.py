"""Read-only host test for the #13 profile and firmware EXT4 reader."""
from pathlib import Path
from cryptography.exceptions import InvalidSignature
from freedom13 import FILES, profile, validate, archived

temp = Path('/tmp')
profile(temp, temp)
key = Path('/trusted.pub').read_bytes()
items = {k:archived(path) for k, path, size, spans in FILES}
for k in ('bls', 'binding', 'manifest', 'signature', 'board', 'pending', 'finished', 'ramdisk', 'kernel'):
    assert items[k] == (temp / (k+'13')).read_bytes(), k


calls = []
fields = dict(line.split(' ', 1) for line in items['bls'].decode('ascii').splitlines())


def from_bls(path):
    calls.append(path)
    if path not in (fields['linux'], fields['initrd']):
        raise ValueError('BLS path was rewritten')
    if 'vmlinuz-' in path:
        return items['kernel']
    if 'initramfs-' in path:
        return items['ramdisk']
    raise ValueError('unrecognized BLS target')


def rejected(modified, read=from_bls):
    try:
        validate(modified, key, read)
    except (InvalidSignature, ValueError):
        return
    raise AssertionError('bad input not rejected')


validate(items, key, from_bls)
assert calls == [fields['linux'], fields['initrd']]
for field, name in [('linux', 'kernel'), ('initrd', 'ramdisk')]:
    assert fields[field].startswith('/boot/ostree/')
    assert archived(fields[field]) == items[name]
print('PASS BLS kernel and initrd used verbatim from volume root, matching both signed files')
for k, blob in items.items():
    rejected({**items, k: bytes([blob[0] ^ 1]) + blob[1:]})
rejected(items, lambda path: b'wrong BLS file')
print('PASS EXT4 #13 signed kernel and initrd, binding and both transaction records')
print('PASS all nine modified profile inputs and a substituted BLS target rejected')

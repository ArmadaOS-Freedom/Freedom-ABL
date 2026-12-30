"""Feed actual FABL output to the two Freedom readers. Only uses a private tmpfs."""
from hashlib import sha256
import importlib.util
from pathlib import Path
import subprocess

import freedom12
import freedom13


def verified(name, digest):
    path = Path('/freedom/system_files/usr/lib', name)
    if sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError('unexpected Freedom reader: ' + name)
    return path


selector = verified('dracut/modules.d/91armada-ostree-fallback/armada-bound-deployment.sh',
                    '5de04b0b511638c24ac22c438fb2ca2db9ecb0c6d6c50ec88656ca9cf9595606')
reader = verified('armada/updates/boot_context.py',
                  '458f54c5abd2dc0697187203d77f33479520b5589df04ef18ec21b466483dbc6')
spec = importlib.util.spec_from_file_location('boot_context', reader)
context = importlib.util.module_from_spec(spec)
spec.loader.exec_module(context)


def reject(func, *args, **kwargs):
    try:
        func(*args, **kwargs)
    except context.BootContextError:
        return
    raise AssertionError('inconsistent disk context accepted')


def verify(n, profile, other):
    folder = Path('/tmp/profile' + str(n))
    args = (folder / 'cmdline').read_text('ascii')
    tokens = args.split()
    deployment = profile.COMMIT + '.0'
    root = folder / 'root'
    path = '/ostree/armada/' + deployment
    pointer = root / path.lstrip('/')
    pointer.parent.mkdir(parents=True)
    (root / 'ostree/deploy/default/deploy' / deployment).mkdir(parents=True)
    pointer.symlink_to('../deploy/default/deploy/' + deployment)
    legacy = root / 'ostree/boot.1.1/default' / profile.TREE / '0'
    legacy.parent.mkdir(parents=True)
    legacy.symlink_to('../../../deploy/default/deploy/' + deployment)
    (root / 'ostree/boot.1').symlink_to('boot.1.1')
    snapshot = dict(stateroot='default', checksum=profile.COMMIT, serial=0)
    source = folder / 'source'
    try:
        result = context.read_boot_context(snapshot, folder / 'absent', folder / 'cmdline',
                                           boot_source_path=source)
    except context.BootContextError as exc:
        print(f'BLS {n} disk context rejected: source={source.exists()} stable_path='
              f'{"ostree="+path in tokens} ({type(exc).__name__})')
        return False
    assert result == dict(state='available', bootSource='armada_boot', actualSlot=None,
                          inactiveSlot=None, deployment='default/' + deployment)
    assert source.read_bytes() == b'armada_boot\x00'
    digest = sha256((folder / 'tree').read_bytes()).hexdigest()
    assert (folder / 'measurement').read_text('ascii') == f'v1/{n}/' + digest[:48]
    print(f'BLS {n} Linux DTB SHA256 {digest}', flush=True)
    assert (folder / 'args-from-dt').read_bytes() == args.encode('ascii') + b'\x00'
    assert len(args) < 1801 and all(tokens.count(k) == 1 for k in (
        'root=UUID=' + freedom12.ROOT, 'boot=UUID=' + freedom12.BOOT,
        'rootflags=subvol=root,noatime,compress=zstd:1,discard=async',
        'armada.deployment=default/' + deployment, 'ostree=' + path,
        'baldur.end=hold', 'cpuidle_psci_domain.allow_cluster_off=0',
        'msm.dpu_use_virtual_planes=0', 'systemd.mask=armada-update-confirm.service',
        'systemd.mask=armada-linux-recovery.service', 'systemd.mask=armada-edl-root-grow.service'))
    assert not any(t.startswith('ostree=/ostree/boot.') for t in tokens)
    def run_selector(line):
        return subprocess.run(['bash', str(selector), line, str(root)],
                              text=True, capture_output=True, timeout=5)
    selected = run_selector(args)
    assert selected.returncode == 0 and selected.stdout == path + '\n'
    bad = args.replace('ostree=' + path, 'ostree=/ostree/armada/' + other.COMMIT + '.0')
    for altered in (bad, args + ' ostree=' + path, args + ' armada.deployment=default/' + deployment):
        reject(context.decode_boot_context, None, altered, snapshot, boot_source='armada_boot')
        assert run_selector(altered).returncode != 0
    reject(context.decode_boot_context, None, args, dict(snapshot, checksum=other.COMMIT),
           boot_source='armada_boot')
    reject(context.decode_boot_context, None, args, snapshot)
    reject(context.decode_boot_context, None, args.replace(path, '/' + str(legacy.relative_to(root))),
           snapshot, boot_source='armada_boot')
    pointer.unlink()
    assert run_selector(args).returncode != 0
    print(f'PASS BLS {n} signed inputs -> FABL command line and DT -> '
          'Freedom initrd selector + installed OS context, negative and missing-link checks')
    return True


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('tests require assertions')
    results = [verify(12, freedom12, freedom13), verify(13, freedom13, freedom12)]
    if not all(results):
        raise SystemExit(1)

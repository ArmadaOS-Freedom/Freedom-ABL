"""Check the host frame encoder against the exact menu verifier."""
import ctypes as c
import os
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from fablctl import ACTIONS, Console, frames, platform_info, linux_result

lib=c.CDLL(os.environ.get('FABL_CONTROL_LIB', '/tmp/menu_control.so'))
begin=lib.menu_begin
piece=lib.menu_piece
accept=lib.menu_accept
begin.argtypes=[c.c_void_p,c.c_char_p,c.c_uint64]
piece.argtypes=[c.c_void_p,c.c_char_p,c.c_size_t,c.c_uint64]
accept.argtypes=[c.c_void_p,c.c_char_p,c.c_char_p,c.c_size_t,c.c_uint64]
key=Ed25519PrivateKey.generate()
pub=key.public_key().public_bytes_raw()
wrong=Ed25519PrivateKey.generate().public_key().public_bytes_raw()
nonce=bytes(range(16))
mem=c.create_string_buffer(128)


def stage(action, start=nonce):
    assert begin(mem,start,200)
    data=frames(key,nonce.hex(),action)
    for frame in data[:3]:
        msg=' '.join(frame).encode()
        assert msg.startswith(b'oem fabl-') and len(msg)<=64
        assert piece(mem,msg[9:],len(msg)-9,211)
    return data[-1][-1].encode()


assert not begin(mem,bytes(16),200)
for i,action in enumerate(ACTIONS,1):
    msg=stage(action)
    assert accept(mem,pub,msg,len(msg),300)==i
    assert not accept(mem,pub,msg,len(msg),310)
    stage(action)
    assert not accept(mem,wrong,msg,len(msg),300)
    stage(action)
    assert not accept(mem,pub,msg,len(msg),12201)
    stage(action,bytes(reversed(nonce)))
    assert not accept(mem,pub,msg,len(msg),300)
    stage(action)
    assert not accept(mem,pub,b'back' if msg!=b'back' else b'down',4,310)
for bad in [b'',b'3 '+b'0'*40,b'1 '+b'z'*44,b'X',b'1 '+b'1'*43,b'1 '+b'0'*45]:
    assert begin(mem,nonce,20)
    assert not piece(mem,bad,len(bad),100)
for bad in [b'flash',b'boot',b'erase',b'set_active',b'linux\0',b'linux1',b'']:
    stage('linux')
    assert not accept(mem,pub,bad,len(bad),300)
print('PASS',len(ACTIONS),'paired actions, replay, wrong key, timeout, wrong nonce, altered command, malformed and unsupported requests')
assert platform_info('v1/10-?/1-/0')==dict(secureBoot=True,setupMode=False,
    auditMode='not_found',deployedMode='unknown',dbPresent=True,dbxPresent='not_found',bootSimpleFS=False)
state='returned/LOAD_IMAGE/800000000000000f'
assert linux_result(state)==dict(stage='LOAD_IMAGE',efiStatus='0x800000000000000f',booted=False)
assert not linux_result('returned/LINUX_RETURN/0000000000000000')['booted']
for func in (lambda:platform_info('v1/1101/10/0'),lambda:linux_result('menu/linux/1/night'),
             lambda:Console.execute(None,'linux',state)):
    try:
        func()
    except RuntimeError:
        continue
    raise AssertionError('unexpected status accepted')
print('PASS read-only return and platform status')

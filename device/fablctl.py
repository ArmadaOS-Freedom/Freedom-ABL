"""Windows USB console for the paired TB323FU development menu.

Transport is the platform-tools fastboot client. Only this menu's verbs are
sent. Never use an unqualified device or fall back to the first USB device.
"""
import argparse
import ctypes as ct
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ACTIONS = ('up','down','select','back','android','linux','edl-menu','recovery-menu','loader-menu')
DOMAIN = b'TB323FU FABL menu v1\0'


class Blob(ct.Structure):
    _fields_ = [('length',w.DWORD),('data',ct.c_void_p)]


def protect(data, encrypt):
    if os.name!='nt':
        raise RuntimeError('paired Windows user required')
    buf = ct.create_string_buffer(data)
    src = Blob(len(data),ct.cast(buf,ct.c_void_p))
    out = Blob()
    crypt = ct.WinDLL('crypt32',use_last_error=True)
    func = crypt.CryptProtectData if encrypt else crypt.CryptUnprotectData
    func.argtypes=[ct.POINTER(Blob),ct.c_void_p,ct.c_void_p,ct.c_void_p,ct.c_void_p,w.DWORD,ct.POINTER(Blob)]
    func.restype=w.BOOL
    free = ct.WinDLL('kernel32').LocalFree
    free.argtypes=[ct.c_void_p]
    free.restype=ct.c_void_p
    try:
        if not func(ct.byref(src),None,None,None,None,1,ct.byref(out)):
            raise ct.WinError(ct.get_last_error())
        return ct.string_at(out.data,out.length)
    finally:
        ct.memset(buf,0,len(data))
        if out.data:
            ct.memset(out.data,0,out.length)
            free(out.data)


def serial(pub):
    return 'FABL'+hashlib.sha256(pub).hexdigest()[:12].upper()


def pair(folder):
    folder.mkdir(exist_ok=False)
    key = Ed25519PrivateKey.generate()
    encrypted = protect(key.private_bytes_raw(),True)
    if protect(encrypted,False)!=key.private_bytes_raw():
        raise ValueError('DPAPI readback')
    with (folder/'host.dpapi').open('xb') as f:
        f.write(encrypted)
    with (folder/'control.pub').open('xb') as f:
        f.write(key.public_key().public_bytes_raw())


def frames(key, nonce, action):
    if action not in ACTIONS or not re.fullmatch('[a-f0-9]{32}',nonce):
        raise ValueError('action or nonce')
    message = DOMAIN+bytes.fromhex(nonce)+action.encode('ascii')
    sig = key.sign(message)
    key.public_key().verify(sig,message)
    text=sig.hex()
    return [('oem','fabl-'+str(i+1),text[44*i:44*i+44]) for i in range(3)] + [('oem','fabl',action)]


def platform_info(reply):
    if not re.fullmatch(r'v1/[01?-]{4}/[1?-]{2}/[01?]',reply):
        raise RuntimeError('unexpected firmware metadata')
    fields=('secureBoot','setupMode','auditMode','deployedMode','dbPresent','dbxPresent','bootSimpleFS')
    mapping={'0':False,'1':True,'-':'not_found','?':'unknown'}
    return {name:mapping[flag] for name,flag in zip(fields,reply[3:].replace('/',''))}


def arm64_inputs(client):
    reply=client.var('fabl-arm64-inputs')
    current=reply.startswith(('v2/','v3/','v4/'))
    window=reply.startswith(('v3/','v4/'))
    pattern=r'v1/([1?-]{6})/([R?UX-])/([0-9a-f]{2})/([0-9a-f]{16})'
    if current:
        pattern=(r'v[234]/([1?-]{6})/([R?UBOVZ-])/([0-9a-f]{2})/([0-9a-f]{16})/'
                 r'([0-9a-f]{2})/([TDSIF-])/([0-9a-f]{2})')
    if window:
        pattern+=r'/([PNMXI-])'
    if reply.startswith('v4/'):
        pattern+=r'/([0-9a-f]{4})/([0-9a-f]{4})/([CSKRIM-])/([PDFU-])/([PNMX-])'
    m=re.fullmatch(pattern,reply)
    if not m:
        raise RuntimeError('unexpected ARM64 input report')
    bits,status,count,size=m.groups()[:4]
    n,total=int(count,16),int(size,16)
    if (status=='R' and not (1<=n<=64 and total)) or (status!='R' and (n or total)):
        raise RuntimeError('inconsistent RAM partition report')
    names=('fdt','dtFixup','ddr','gblOsConfig','gblAvb','qcomVerifiedBoot')
    flags={'1':True,'-':'not_found','?':'unknown'}
    states={'R':'read','-':'not_found','?':'error','U':'unsupported','X':'invalid',
            'B':'count','O':'overlap','V':'overflow','Z':'empty'}
    data={name:flags[flag] for name,flag in zip(names,bits)}
    data.update(ram=states[status],banks=n or None,ramBytes=total or None)
    if current:
        empty,tree,reserved=int(m[5],16),m[6],int(m[7],16)
        if (n+empty>64 or (not n and empty) or bool(n)!=(tree!='-') or
                bool(reserved)!=(tree=='T')):
            raise RuntimeError('inconsistent native tree report')
        stages={'-':None,'T':'memory_readback','D':'volume','S':'signed_input',
                'I':'incompatible_tree','F':'memory_copy'}
        data.update(emptyBanks=empty if n else None,tree=stages[tree],
                    reservedChildren=reserved or None)
        if window:
            if (tree=='T')!=(m[8]!='-'):
                raise RuntimeError('inconsistent native window report')
            results={'-':None,'P':'fit','N':'no_range','M':'map_error',
                     'X':'excluded','I':'initrd_error'}
            data['window']=results[m[8]]
            if reply.startswith('v4/'):
                lo,hi,fit,pages,classic=int(m[9],16),int(m[10],16),m[11],m[12],m[13]
                if (lo>4096 or (tree=='T')!=(fit!='-') or (tree=='T')!=(classic!='-')
                    or (tree!='T' and (lo or hi)) or (fit in 'CS')!=(pages!='-')
                    or (fit=='C' and lo<98) or (fit=='S' and lo<62)
                    or (classic=='P' and lo<258) or (m[8]=='P' and classic!='P')):
                    raise RuntimeError('inconsistent native layout report')
                data.update(lowMaxMiB=lo,highMaxMiB=hi,classic=results[classic],
                            layout={'-':None,'K':'no_kernel_range','R':'no_initrd_range',
                                    'C':'compact','S':'split','I':'initrd_error','M':'map_error'}[fit],
                            pages={'-':None,'P':'reserved_and_released','D':'declined',
                                   'U':'unavailable','F':'release_error'}[pages])
    return data


def boot_options(client):
    reply=client.var('fabl-boot-options')
    if not re.fullmatch(r'v1/[1?-]{4}/[01?-]/[1?-]{2}',reply):
        raise RuntimeError('unexpected firmware boot option report')
    names=('bootCurrent','bootNext','bootOrder','bootOptionSupport',
           'firmwareUi','bootManagerPolicy','gblBootControl')
    flags={'0':False,'1':True,'-':'not_found','?':'unknown'}
    return {name:flags[flag] for name,flag in zip(names,reply[3:].replace('/',''))}


def boot_catalog(client):
    reply=client.var('fabl-boot-catalog')
    m=re.fullmatch(r'v1/([EULMDRF])/([0-3])/([0-9a-f]{2})/([0-9a-f]{2})/([0-9a-f]{2})/([0-3])',reply)
    if not m:
        raise RuntimeError('invalid boot catalog report')
    reasons={'E':'end','U':'unavailable','L':'limit','M':'oversized','D':'duplicate',
             'R':'read_error','F':'unrecognized_format'}
    anchors,total,active,internal,mask=(int(v,16) for v in m.groups()[1:])
    matches=[n for n,bit in ((12,1),(13,2)) if mask&bit]
    if not len(matches)<=internal<=active<=total<=32:
        raise RuntimeError('inconsistent boot catalog counts')
    return dict(status=reasons[m[1]],secureBootListed=bool(anchors&1),
                setupModeListed=bool(anchors&2),options=total,active=active,
                onBootVolume=internal,matchingBls=matches)


def linux_result(state,deferred=None,*,native_mode=None,client=None):
    m=re.fullmatch(r'returned/([A-Z0-9_]{1,32})/([0-9a-f]{16})',state)
    if not m:
        raise RuntimeError('expected a paired Linux return report')
    result=dict(stage=m[1],efiStatus='0x'+m[2],booted=False)
    if m[1].startswith('ARM64_'):
        # Early failures are shared by both builds. Older menus lack the mode query.
        if m[1]=='ARM64_DATA_CHECKED':
            native_mode='check'
        elif m[1].startswith('ARM64_BOOT_'):
            native_mode='boot'
        elif native_mode is None and client is not None:
            try:
                native_mode=client.var('fabl-native-mode')
            except (RuntimeError,subprocess.TimeoutExpired):
                native_mode=None
        operation={'boot':'signed_disk_boot','check':'signed_disk_check'}.get(native_mode,'unknown')
        result.update(reportedBy='FABL',kernelExecuted=False,operation=operation)
    if m[1].startswith('ARM64_AUTH_'):
        action=m[1][11:]
        if (action not in ('OK','REPLY','PATH','NONE','CHANGED') or not int(m[2],16)
                or (action=='OK' and m[2]!='8000000000000006')
                or (action=='CHANGED' and m[2]!='800000000000001a')):
            raise RuntimeError('inconsistent platform authentication result')
        result.update(fileAuthenticationCalled=action in ('OK','REPLY','CHANGED'),
                      fileAuthenticated=action=='OK')
        if action=='REPLY':
            result.update(reportedBy='Security2',fileAuthenticationStatus=result['efiStatus'])
        elif action in ('OK','CHANGED'):
            result.update(fileAuthenticationStatus='0x0000000000000000')
    if m[1].startswith('ARM64_BOOT_'):
        reason=m[1][11:]
        if (reason not in ('SERVICES','SOURCE','PAGES','MEMORY','IMAGE','TREE') and
                not re.fullmatch(r'MEMORY_(INPUT|RAM|CODE|DATA|MERGE|SPAN|EMPTY|MAP|(?:CODE|DATA)_(?:TYPE|WB|WP|RO|RP))',reason)) or not int(m[2],16):
            raise RuntimeError('inconsistent ARM64 preparation result')
        result['fileAuthenticationCalled']=False
    # Only correlate a new, exact path match from this LoadImage call.
    # Neither access denied alone nor a previous queue entry identifies why.
    if (m[1] in ('LOAD_OUT_NULL','BLS_OUT_NULL') and m[2]=='800000000000000f'
            and deferred in ('path_added','image_added')):
        result.update(loadDisposition='deferred',startImageCalled=False)
    elif m[1]=='LINUX_RETURN':
        result['startImageCalled']=True
    return result


def native_disk_report(client,state,generation=None):
    label=client.var('fabl-native-disk')
    auth=state.startswith(('returned/ARM64_AUTH_','returned/ARM64_BOOT_'))
    if auth:
        linux_result(state)
        if not label.startswith('v5/'):
            raise RuntimeError('missing pre-authentication RAM report')
    done=auth or state.startswith('returned/ARM64_DATA_CHECKED/')
    if label=='none' and not done:
        return {'state':'not_started'}
    more={}
    if label.startswith('v5/'):
        m=re.fullmatch(r'v5/(12|13)([0-9a-f]{4})([0-9a-f]{2})(V)([CS])(P)([PMNX-])/'
                       r'([0-9a-f]{6})([0-9a-f]{6})([0-9a-f]{6})/'
                       r'([0-9a-f]{8})([0-9a-f]{2})([0-9a-f]{6})/(H[0-9a-f]{6})',label)
        if not m:
            raise RuntimeError('invalid final memory report')
        more.update(finalRanges=int(m[12],16),finalBytes=int(m[13],16)<<12)
        label='/'.join(['v4',*m.groups()[:11],m[14]])
    if label.startswith('v4/'):
        parts=label.split('/')
        if (len(parts)!=13 or not all(re.fullmatch('[0-9a-f]{6}',s) for s in parts[8:11])
                or not re.fullmatch('[0-9a-f]{8}',parts[11])
                or not done):
            raise RuntimeError('invalid native RAM report')
        ranges=int(parts[11][:2],16)
        pages=int(parts[11][2:],16)
        if not 1<=ranges<=64 or pages<ranges:
            raise RuntimeError('invalid native RAM ranges')
        more.update(projectedRanges=ranges,projectedBytes=pages<<12)
        # Reuse v3 consistency checks with the coverage counters in bytes.
        label='/'.join(['v3',*parts[1:8],*(p+'000' for p in parts[8:11]),parts[12]])
    held=label.startswith('v3/')
    if held:
        tail=re.fullmatch(r'v3/(.+)/([H-])([0-9a-f]{3})([0-9a-f]{3})',label)
        if not tail:
            raise RuntimeError('invalid native reservation report')
        more.update(simultaneous=tail[2]=='H',lowBeforeMiB=int(tail[3],16),
                    heldDataBytes=int(tail[4],16)<<16)
        if 'projectedBytes' in more and more['projectedBytes']<more['heldDataBytes']:
            raise RuntimeError('data reservation exceeds RAM projection')
        if 'finalRanges' in more and not (1<=more['finalRanges']<=64 and
                more['heldDataBytes']<=more['finalBytes']<=more['projectedBytes']):
            raise RuntimeError('inconsistent final memory projection')
        label='v1/'+tail[1]
    if label.startswith('v2/'):
        tail=re.fullmatch(r'v2/(.+)/([CSKRIM-])([0-9a-f]{3})([0-9a-f]{3})',label)
        if not tail:
            raise RuntimeError('invalid native memory report')
        more=dict(withBuffers=tail[2],lowWithBuffersMiB=int(tail[3],16),lowFinalMiB=int(tail[4],16))
        label='v1/'+tail[1]
    match=re.fullmatch(r'v1/(12|13)/([0-9a-f]{4})/([0-9a-f]{2})/([V-])/([CSKRIM-])/([PDFU-])/([PMNX-])/([0-9a-f]{9})/([0-9a-f]{9})/([0-9a-f]{9})',label)
    if not match or (generation is not None and int(match[1])!=generation):
        raise RuntimeError('inconsistent native disk profile')
    reads=int(match[2],16)
    reserved=int(match[3],16)
    checked=match[4]=='V'
    total,runtime,other=(int(match[i],16) for i in (8,9,10))
    if held:
        expected=103350272 if match[1]=='13' else 123273216
        if more['simultaneous']!=done or more['heldDataBytes']!=(expected if done else 0):
            raise RuntimeError('inconsistent data reservation')
        if done and match[5]=='C' and (more['lowBeforeMiB']+1)*2**20<=expected:
            raise RuntimeError('compact reservation exceeds available space')
    if not held and more and more['withBuffers'] not in ('K','R') and (
            more['withBuffers']!=match[5] or more['lowWithBuffersMiB']!=more['lowFinalMiB']):
        raise RuntimeError('unexpected change outside placement check')
    if reads>16384 or (checked and not reads) or runtime+other>total:
        raise RuntimeError('invalid native disk evidence')
    if done and (
            not checked or reserved!=24 or match[5] not in ('C','S') or match[6]!='P'
            or (not auth and not state.endswith('/8000000000000006'))):
        raise RuntimeError('inconsistent native disk check')
    return dict(bls=int(match[1]),stripeReads=reads,reservedNodes=reserved,
                signedFilesAndBlsMatched=checked,layout=match[5],dataPages=match[6],
                legacyWindow=match[7],kernelExecuted=False,
                comparedBytes=total,runtimeOutsideTreeBytes=runtime,otherOutsideTreeBytes=other,**more)


def boot_profile(client):
    reply=client.var('fabl-profile')
    match=re.fullmatch(r'v1/ARMADA_BOOT/ext4/(12|13)',reply)
    if not match:
        raise RuntimeError('unknown FABL boot profile')
    return dict(volume='ARMADA_BOOT',filesystem='ext4',bls=int(match[1]))


def execution_report(client):
    # The return window is brief. Earlier menus expose only stage+status.
    try:
        label=client.var('fabl-execution')
    except (RuntimeError,subprocess.TimeoutExpired):
        return 'unavailable'
    valid={'no_table','indeterminate','no_new','no_path','invalid','multiple',
           'unmatched','not_applicable','untested','sig_failed','sig_passed',
           'sig_not_found','sig_found','policy_failed','other_action'}
    return label if label in valid else 'invalid_reply'


def deferred_report(client,name='fabl-deferred'):
    # No raw device paths, addresses or image data in the USB protocol.
    try:
        label=client.var(name)
    except (RuntimeError,subprocess.TimeoutExpired):
        return 'unavailable'
    labels={'not_applicable','absent','ambiguous','limit','invalid','read_error',
            'changed','preexisting','empty','no_match','other_policy',
            'image_added','path_added'}
    return label if label in labels else 'invalid_reply'


def disk_context(client,generation=None):
    try:
        raw=client.var('fabl-disk-context')
    except (RuntimeError,subprocess.TimeoutExpired):
        return {'state':'unavailable'}
    if raw=='none':
        return {'state':'not_prepared'}
    m=re.fullmatch(r'v1/(12|13)/([0-9a-f]{48})',raw)
    if not m or (generation is not None and int(m[1])!=generation):
        return {'state':'invalid_reply'}
    return dict(state='prepared',bls=int(m[1]),treeSha256Prefix=m[2])


def file_stats(client,generation=None):
    try:
        raw=client.var('fabl-file-stats')
    except (RuntimeError,subprocess.TimeoutExpired):
        return {'router':'unavailable'}
    if generation==12 and raw=='none':
        return {'router':'no_observer'}
    matched=re.fullmatch(r'v1/([ocnru])/([0-9a-f]{8})/([0-9a-f]{4})/([0-9a-f]{4})/'
                         r'([0-9a-f]{4})/([0-9a-f]{8})/([0-9a-f]{8})/([0-9a-f]{4})/([0-9a-f]{4})',raw)
    if not matched:
        return {'router':'invalid_reply'}
    router=dict(o='no_observer',c='closed',n='not_present',r='registration_failed',
                u='unregister_failed')[matched[1]]
    size,reads,reports,errors,first,last,debug,bits=[int(v,16) for v in matched.groups()[1:]]
    labels=['pe_coff','signature','authentication','policy','denied','resource',
            'allocation','relocation','unsupported','loadimage','invalid_image','malformed']
    if (bits>=1<<len(labels) or (bits and not debug) or
        (errors+debug>reports and reports!=65535) or
        (not errors and (first or last)) or (size and not reads) or
        (router in ('no_observer','not_present','registration_failed') and reports)):
        return {'router':'invalid_reply'}
    return dict(router=router,readBytes=size,reads=reads,reports=reports,errors=errors,
                firstError=matched[6] if errors else None,lastError=matched[7] if errors else None,
                debug=debug,labels=[label for i,label in enumerate(labels) if bits & (1<<i)])


class Console:
    def __init__(self, path, folder):
        self.exe=str(path.resolve(strict=True))
        self.folder=folder
        self.pub=(folder/'control.pub').read_bytes()
        if len(self.pub)!=32:
            raise ValueError('invalid control key')
        self.target=serial(self.pub)

    def run(self, args, limit=5):
        result=subprocess.run([self.exe,*args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              timeout=limit, encoding='utf8',errors='replace')
        if result.returncode:
            # Do not repeat the invocation or authentication fragments in logs.
            action=args[2] if len(args)>2 else 'list'
            raise RuntimeError('USB '+action+' failed')
        return result.stdout

    def present(self):
        lines=self.run(['devices'],3).splitlines()
        return sum(row.split()[:2]==[self.target,'fastboot'] for row in lines)==1

    def var(self, name):
        response=self.run(['-s',self.target,'getvar',name])
        hits=re.findall('(?m)^'+re.escape(name)+r':\s*([^\r\n]+)',response)
        if len(hits)!=1:
            raise RuntimeError('expected one '+name+' reply')
        return hits[0].strip()

    def status(self):
        if (not self.present() or self.var('product')!='FreedomABL' or
            self.var('fabl-board')!='TB323FU' or self.var('serialno')!=self.target):
            raise RuntimeError('not the paired FABL board')
        return self.var('fabl-state')

    def host_key(self):
        key=Ed25519PrivateKey.from_private_bytes(protect((self.folder/'host.dpapi').read_bytes(),False))
        if key.public_key().public_bytes_raw()!=self.pub:
            raise RuntimeError('unexpected host key')
        return key

    def execute(self, action, before):
        if before.startswith('returned/'):
            raise RuntimeError('read-only Linux return window')
        key=self.host_key()
        if action in ('android','linux','edl-menu','recovery-menu','loader-menu') and not before.startswith('menu/'):
            raise RuntimeError('return to main menu before choosing a destination')
        nonce=self.var('fabl-nonce')
        if self.var('fabl-state')!=before:
            raise RuntimeError('menu focus changed, no action sent')
        for frame in frames(key,nonce,action):
            response=self.run(['-s',self.target,*frame])
            if 'OKAY' not in response:
                raise RuntimeError('missing USB acknowledgement')
        return {'action':action,'acknowledged':True,'before':before}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=('pair','status',*ACTIONS))
    p.add_argument('--pair-dir',type=Path,required=True)
    p.add_argument('--fastboot',type=Path)
    p.add_argument('--details',action='store_true',help='read standard UEFI flag and filesystem availability')
    p.add_argument('--boot-options',action='store_true',help='query boot option availability in the main menu')
    p.add_argument('--arm64-inputs',action='store_true',help='query FDT and RAM availability in the main menu')
    p.add_argument('--boot-catalog',action='store_true',help='count firmware boot options for the internal Linux volume')
    p.add_argument('--wait',type=int,default=0,choices=range(0,181),metavar='0..180')
    args=p.parse_args()
    inventory=args.boot_options or args.boot_catalog or args.arm64_inputs
    if inventory and args.action!='status':
        p.error('firmware queries require status')
    if args.action=='pair':
        pair(args.pair_dir)
        print('Created host-bound key and verified DPAPI readback.')
        return
    if not args.fastboot:
        p.error('--fastboot is required')
    client=Console(args.fastboot,args.pair_dir)
    end=time.monotonic()+args.wait
    while not client.present():
        if time.monotonic()>=end:
            raise RuntimeError('paired USB menu did not enumerate')
        time.sleep(.45)
    state=client.status()
    info=dict(model='TB323FU',product='FreedomABL',pairedSerialMatched=True,state=state)
    if inventory:
        if not state.startswith('menu/'):
            raise RuntimeError('firmware query requires main menu')
        if args.arm64_inputs:
            info['arm64Inputs']=arm64_inputs(client)
        if args.boot_options:
            info['bootOptions']=boot_options(client)
        if args.boot_catalog:
            info['bootCatalog']=boot_catalog(client)
    if args.details:
        info['firmware']=platform_info(client.var('fabl-firmware'))
        try:
            info['profile']=boot_profile(client)
        except RuntimeError:
            if args.action!='status':
                raise
            info['profile']=None
    if state.startswith('returned/'):
        if args.details:
            generation=(info.get('profile') or {}).get('bls')
            if ((generation==12 and state.startswith('returned/LOAD_OUT_')) or
                    (generation==13 and state.startswith('returned/BLS_OUT_'))):
                info['deferredRecord']=deferred_report(client)
            if state.startswith('returned/ARM64_'):
                info['nativeDisk']=native_disk_report(client,state,generation)
                if state=='returned/ARM64_AUTH_REPLY/800000000000000f':
                    info['authenticationQueue']=deferred_report(client,'fabl-auth-queue')
            else:
                info['executionRecord']=execution_report(client)
                info['fileStats']=file_stats(client,generation)
                info['diskContext']=disk_context(client,generation)
        info['linuxResult']=linux_result(state,info.get('deferredRecord'),client=client)
    if args.action!='status':
        info.update(client.execute(args.action,state))
        if args.action not in ('linux','android','select'):
            info['after']=client.var('fabl-state')
    print(json.dumps(info,ensure_ascii=False))


if __name__=='__main__':
    try:
        main()
    except subprocess.TimeoutExpired:
        sys.exit('USB command timed out. Inspect device state before sending another command.')
    except (OSError,RuntimeError,ValueError) as exc:
        sys.exit(str(exc))

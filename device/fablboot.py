"""One-shot USB boot from a verified Android session through a paired FABL.

This helper has no flash, configuration, slot or arbitrary OEM operations.
A transport acknowledgement is never treated as proof of a running OS.
"""
import argparse
import json
from datetime import datetime, timezone
from pathlib import Path
import re
import subprocess
import sys
import time

from fablctl import (Console, linux_result, platform_info, execution_report,
                     deferred_report, boot_profile, file_stats, disk_context, native_disk_report)


def stamp():
    return datetime.now(timezone.utc).isoformat()


def wait_menu(console, seconds):
    deadline=time.monotonic()+seconds
    while not console.present():
        if time.monotonic()>=deadline:
            raise RuntimeError('paired menu did not enumerate')
        time.sleep(.35)
    state=console.status()
    if not state.startswith('menu/android/'):
        raise RuntimeError('unexpected initial focus')
    return state


def android_info(adb, serial):
    commands=('getprop ro.boot.serialno','getprop ro.product.model','getprop ro.soc.model',
              'getprop ro.build.display.id','getprop ro.boot.slot_suffix','getprop ro.boot.verifiedbootstate',
              'getprop ro.boot.flash.locked','getprop ro.boot.vbmeta.device_state','getprop sys.boot_completed',
              'cat /proc/sys/kernel/random/boot_id')
    args=[str(adb),'-s',serial,'shell','; '.join(commands)]
    p=subprocess.run(args,capture_output=True,text=True,timeout=6)
    if p.returncode:
        return None
    fields=p.stdout.strip().splitlines()
    if len(fields)!=10 or fields[:3]!=[serial,'TB323FU','SM8850P']:
        raise RuntimeError('wrong or incomplete Android identity')
    if not fields[3].endswith('2.0.11.043_ST_260309') or fields[4:8]!=['_a','green','1','locked']:
        raise RuntimeError('firmware, slot or verified boot state changed')
    if fields[8]!='1':
        return None
    if not re.fullmatch('[a-f0-9-]{36}',fields[9]):
        raise RuntimeError('invalid boot id')
    return fields[9]


def stock_query(console, serial, name):
    # Same hardware serial as the enrolled Android session. No unscoped command.
    raw=console.run(['-s', serial, 'getvar', name])
    values=re.findall(r'(?m)^'+re.escape(name)+r':\s*([^\r\n]+)',raw)
    if len(values)!=1:
        raise RuntimeError('incomplete stock Fastboot response')
    return values[0].strip()


def stock_present(console, serial):
    rows=console.run(['devices'],3).splitlines()
    return sum(row.split()[:2]==[serial,'fastboot'] for row in rows)==1


def inspect_stock(console, serial):
    expected={'product':'Baldur','is-userspace':'no','secure':'yes','unlocked':'no',
              'current-slot':'a','slot-count':'2','slot-successful:a':'yes',
              'slot-unbootable:a':'no','slot-unbootable:b':'yes'}
    if not stock_present(console,serial) or console.present():
        raise RuntimeError('expected stock Fastboot on the enrolled tablet only')
    for name,value in expected.items():
        if stock_query(console,serial,name)!=value:
            raise RuntimeError('unexpected stock Fastboot '+name)
    if int(stock_query(console,serial,'partition-size:efisp'),16)!=3*1024*1024:
        raise RuntimeError('unexpected efisp size')
    return dict(observed='stock-fastboot',matchedSerial=True,product='Baldur',userspace=False,
                secure=True,locked=True,slot='a',slotCount=2,slotASuccessful=True,
                slotAUnbootable=False,slotBUnbootable=True,efispBytes=3145728)


def fastboot_roundtrip(console, serial, emit, expected):
    state=wait_menu(console,55)
    profile=boot_profile(console)
    if profile['bls']!=expected:
        raise RuntimeError('wrong starting BLS profile')
    emit(dict(state=state,profile=profile))
    result=console.execute('loader-menu',state)
    focused=console.status()
    emit(dict(**result,after=focused))
    if not re.fullmatch(r'menu/loader/[0-9]+/(day|night)',focused) or console.status()!=focused:
        raise RuntimeError('loader focus changed, no confirmation sent')
    emit(console.execute('select',focused))
    deadline=time.monotonic()+60
    while not stock_present(console,serial):
        if time.monotonic()>=deadline:
            raise RuntimeError('no stock Fastboot identity, no further action')
        time.sleep(.45)
    emit(inspect_stock(console,serial))
    if not stock_present(console,serial) or console.present():
        raise RuntimeError('stock Fastboot transport changed')
    # Only a plain reboot. No flash, boot, erase, unlocking or slot commands.
    if 'OKAY' not in console.run(['-s',serial,'reboot'],10):
        raise RuntimeError('stock Fastboot reboot uncertain, no retry')
    emit(dict(operation='stock-reboot',acknowledged=True))
    state=wait_menu(console,55)
    if boot_profile(console)!=profile:
        raise RuntimeError('FABL profile changed on return')
    emit(dict(state=state,profile=profile,reappeared=True))
    emit(console.execute('android',state))


def choose(console, action, emit, expected=None, native_mode=None):
    state=wait_menu(console,55)
    event=dict(state=state,firmware=platform_info(console.var('fabl-firmware')))
    if expected is not None:
        event['profile']=boot_profile(console)
        if event['profile']['bls']!=expected:
            raise RuntimeError('unexpected BLS profile, no action sent')
    if native_mode is not None:
        event['nativeMode']=console.var('fabl-native-mode')
        if native_mode not in ('check','boot') or event['nativeMode']!=native_mode:
            raise RuntimeError('unexpected native boot mode, no action sent')
    emit(event)
    if action=='edl':
        # Never use SELECT on an unverified focus or a default-yes dialog.
        for key,expected in [('edl-menu','confirm/edl/no'),('up','confirm/edl/yes')]:
            result=console.execute(key,state)
            state=console.status()
            emit(dict(**result,after=state))
            if state!=expected:
                raise RuntimeError('unexpected rescue dialog, no confirmation sent')
        if console.status()!='confirm/edl/yes':
            raise RuntimeError('rescue focus changed')
        emit(dict(operation='confirm-edl'))
        emit(console.execute('select',state))
    else:
        emit(console.execute(action,state))


def observe(console, adb, serial, previous, action, emit, *, native_mode=None):
    deadline=time.monotonic()+105
    returned=False
    while time.monotonic()<deadline:
        if action=='linux' and not returned and console.present():
            # The paired interface returns after Linux preparation or a child error.
            try:
                state=console.status()
            except (RuntimeError,subprocess.TimeoutExpired):
                state=''
            if state.startswith('returned/'):
                record=dict(state=state)
                if state.startswith(('returned/LOAD_OUT_', 'returned/BLS_OUT_')):
                    record['deferredRecord']=deferred_report(console)
                if state.startswith('returned/ARM64_'):
                    record['nativeDisk']=native_disk_report(console,state,boot_profile(console)['bls'])
                    if state=='returned/ARM64_AUTH_REPLY/800000000000000f':
                        record['authenticationQueue']=deferred_report(console,'fabl-auth-queue')
                else:
                    record['executionRecord']=execution_report(console)
                    if state.startswith('returned/LOAD_OUT_'):
                        record['fileStats']=file_stats(console,12)
                    else:
                        record['fileStats']=file_stats(console)
                    generation=12 if state.startswith('returned/LOAD_OUT_') else (
                        13 if state.startswith('returned/BLS_OUT_') else None)
                    record['diskContext']=disk_context(console,generation)
                record['linuxResult']=linux_result(state,record.get('deferredRecord'),
                                                   native_mode=native_mode,client=console)
                emit(record)
                returned=True
        current=android_info(adb,serial)
        if current and current!=previous:
            emit(dict(observed='Android',newBoot=True,locked=True,verifiedBoot='green',slot='_a'))
            return 0 if action=='android' else 3
        time.sleep(.8)
    emit(dict(observed='not_verified',linuxRequiresSameBoardRootAndSession=True))
    return 4


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('target',choices=('android','linux','edl','fastboot-roundtrip'))
    p.add_argument('--expect-bls',type=int,choices=(12,13),help='require this menu boot entry before acting')
    p.add_argument('--expect-native',choices=('check','boot'),help='match native menu mode before choosing Linux')
    p.add_argument('--pair-dir',type=Path,required=True)
    p.add_argument('--tools',type=Path,required=True)
    p.add_argument('--serial',required=True,help='exact Android serial of this enrolled board')
    p.add_argument('--log',type=Path,required=True,help='new local JSON Lines file')
    p.add_argument('--confirm-edl',action='store_true')
    args=p.parse_args()
    if args.expect_native and (args.target!='linux' or not args.expect_bls):
        p.error('--expect-native requires linux and --expect-bls')
    if args.target=='fastboot-roundtrip' and args.expect_bls is None:
        p.error('a round trip requires the expected BLS generation')
    if args.confirm_edl!=(args.target=='edl'):
        p.error('use --confirm-edl only for a deliberate edl request')
    console=Console(args.tools/'fastboot.exe',args.pair_dir)
    serial=args.serial
    adb=(args.tools/'adb.exe').resolve(strict=True)
    prior=android_info(adb,serial)
    if not prior or console.present():
        raise RuntimeError('expected one running Android board and no paired menu')
    console.host_key()
    with args.log.open('x',encoding='utf8') as f:
        def emit(event):
            line=json.dumps(dict(model='TB323FU',utc=stamp(),**event),separators=(',',':'))
            print(line,flush=True)
            print(line,file=f,flush=True)
        if android_info(adb,serial)!=prior:
            raise RuntimeError('Android session changed')
        emit(dict(operation='ordinary-reboot',target=args.target))
        if subprocess.run([str(adb),'-s',serial,'reboot'],timeout=10,capture_output=True).returncode:
            raise RuntimeError('reboot result uncertain, no retry')
        if args.target=='fastboot-roundtrip':
            fastboot_roundtrip(console,serial,emit,args.expect_bls)
            return observe(console,adb,serial,prior,'android',emit)
        choose(console,args.target,emit,args.expect_bls,args.expect_native)
        if args.target=='edl':
            emit(dict(observed='confirmation_sent',check='verify 9008 port arrival and hardware identity separately'))
            return 0
        return observe(console,adb,serial,prior,args.target,emit,native_mode=args.expect_native)


if __name__=='__main__':
    try:
        sys.exit(main())
    except subprocess.TimeoutExpired:
        sys.exit('USB timeout, check device state before retrying.')
    except (RuntimeError,ValueError,OSError) as exc:
        sys.exit(str(exc))

"""Build the TB323FU EFI applications and touch driver."""
import hashlib
import os
import json
from board_profile import PROFILE
from pathlib import Path
import struct
import subprocess
import zlib

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

WORK = Path('/tmp/build')
OUT = Path('/out')
MEDIA = 3 * 1024 * 1024
HEADS = PROFILE['gpt_sha256']
OEM = '586d6700ee975faac809755b7fe42d6bd053d5564b5e862fac0dc506aa8d750f'

def require(value, reason):
    if not value:
        raise ValueError(reason)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def array(data):
    return '{'+','.join(str(x) for x in data)+'}'

def pe(data, subsystem=10):
    p, = struct.unpack_from('<I', data, 60)
    sig, machine, count = struct.unpack_from('<4sHH', data, p)
    require(data[:2] == b'MZ' and sig == b'PE\0\0' and machine == 0xaa64, 'ARM64 PE')
    require(struct.unpack_from('<HH', data, p+20)[0] == 240 and
            struct.unpack_from('<H', data, p+24)[0] == 0x20b and
            struct.unpack_from('<H', data, p+92)[0] == subsystem, 'EFI format')
    size, = struct.unpack_from('<I', data, p+80)
    entry, = struct.unpack_from('<I', data, p+40)
    require(0 < size < MEDIA, 'mapped size')
    sections = {}
    last = 0
    for idx in range(count):
        s = p + 264 + 40*idx
        name, vlen, va, rawlen, pos = struct.unpack_from('<8sIIII', data, s)
        name = name.rstrip(b'\0').decode()
        require(va >= last and va+vlen <= size and pos+rawlen <= len(data), 'PE bounds')
        last = va+vlen
        require(name not in sections, 'duplicate section')
        sections[name] = (va, data[pos:pos+min(vlen, rawlen)])
    va, text = sections['.text']
    require(va <= entry < va+len(text), 'entry location')
    return size, sections

def binding_table():
    data_names = {'userdata','misc','ARMADA_BOOT','ARMADA_ROOT'}
    names = data_names | {'efisp','abl_a','abl_b','boot_a','boot_b','init_boot_a','vendor_boot_a'}
    rows = {}
    for lun, expected in HEADS.items():
        buf = Path('/inputs',lun+'-head.bin').read_bytes()
        require(digest(buf) == expected and buf[4096:4104] == b'EFI PART','source GPT')
        hdr = bytearray(buf[4096:4096+92])
        crc, = struct.unpack_from('<I',hdr,16)
        hdr[16:20] = bytes(4)
        require(zlib.crc32(hdr) == crc, 'GPT header CRC')
        begin, count, width, crc = struct.unpack_from('<QIII', hdr, 72)
        parts = buf[4096*begin:4096*begin+count*width]
        require(width == 128 and len(parts)==count*width and zlib.crc32(parts)==crc, 'GPT array CRC')
        for i in range(0,len(parts),width):
            row = parts[i:i+width]
            name = row[56:].decode('utf-16-le').rstrip('\0')
            if name not in names:
                continue
            require(name not in rows and any(row[:16]) and any(row[16:32]), 'unique GPT binding')
            start,end = struct.unpack_from('<QQ',row,32)
            require((lun=='data') == (name in data_names), 'UFS LUN')
            rows[name] = (row[:16],row[16:32],start,end-start+1)
    require(set(rows) == names and rows['efisp'][2:] == (732182,768), 'efisp geometry')
    require(len(set(r[1] for r in rows.values())) == len(names),'duplicate partition GUID')
    require(rows['ARMADA_BOOT'][2:] == (14050304,262144) and
            rows['ARMADA_ROOT'][2:] == (14312448,109034240), 'Freedom geometry')
    with (WORK/'bindings.h').open('w') as out:
        print('#pragma once',file=out)
        for name, (kind, guid, start, length) in rows.items():
            sym = 'anchor_part' if name == 'userdata' else 'part_'+name
            print('static const Binding %s={%s,%s,%dULL,%dULL,"%s"};' %
                  (sym,array(kind),array(guid),start,length,name),file=out)

def build(name):
    subprocess.run(['make','-s','-j4','-f','/device/device.mk',str(WORK/name)],check=True)
    return (WORK/name).read_bytes()

def sign(key, data, name):
    pub = key.public_key()
    sig = key.sign(data)
    pub.verify(sig,data)
    (OUT/(name+'.pub')).write_bytes(pub.public_bytes(Encoding.PEM,PublicFormat.SubjectPublicKeyInfo))
    (OUT/(name+'.sig')).write_bytes(sig)
    return sig

def catalog_paths(out):
    # Only embed the two path strings for comparison. Selection and the
    # signed launch profile are independent of the boot catalog.
    import freedom12, freedom13
    for number, pin in [(12,freedom12.BLS_SHA256),(13,freedom13.PINS['bls'])]:
        raw=freedom12.archived('/loader/entries/ostree-%d.conf'%number)
        require(digest(raw)==pin,'boot catalog BLS identity')
        rows=raw.decode('ascii').splitlines()
        fields=dict(line.split(' ',1) for line in rows)
        require(len(rows)==len(fields) and fields['version']==str(number)
                and fields['linux'].startswith('/boot/ostree/'),'boot catalog path')
        print('static const char catalog_path%d[]=%s;'%(number,json.dumps(fields['linux'])),file=out)


def main():
    WORK.mkdir(exist_ok=False)
    binding_table()
    # Keep only the pinned functions through QcomChip, SysInfoStorage and
    # DisplayOpen. No Android build reader, uninstall service or display takeover.
    for module, line, checksum in (
        ('Qcom',122,'a414ca7461bda464adbc5ab67b4fa821da87782179c5eb1c4df1eac9840cbc38'),
        ('SysInfo',131,'8d03417ed1678bd4af5cfa005ba48dab3d5a598329119e3d7002cd098eb56ac9'),
        ('Display',67,'d356540a7d34b6de040df5699e69d109b1fd0a6de65ad4c5fb3f76918d1cfd49')):
        data = (Path('/prior/Efi')/(module+'.c')).read_bytes()
        require(digest(data)==checksum, 'device API snapshot '+module)
        code = b''.join(data.splitlines(True)[:line])
        require(code.rstrip().endswith(b'}'), 'function end')
        (WORK/('read-'+module+'.c')).write_bytes(code)
    # Reuse the read-only platform configuration accessor from the measured
    # build. Do not link the memory reclamation or execution-policy code.
    handover = Path('/prior/Efi/Handover.c').read_bytes()
    require(digest(handover)=='c0833a07cd3668e2a06ae789606d649616a644b3312f3e44ee2fa8e853ddb58a','XBL reader source')
    reader = b''.join(handover.splitlines(True)[35:193])
    require(reader.rstrip().endswith(b'}') and b'XblConfigRegion (' in reader, 'XBL reader boundary')
    (WORK/'xbl_read.inc').write_bytes(reader)
    oem = Path('/stock.efi').read_bytes()
    require(digest(oem)==OEM, 'stock parent')
    size, sections = pe(oem)
    base, text = sections['.text']
    # Hash only stock code. Verify the selected bytes have no base relocations.
    reloc = sections['.reloc'][1]
    at = 0
    while at+8<=len(reloc):
        page, n = struct.unpack_from('<II',reloc,at)
        if n==0 and not any(reloc[at:]):
            break
        require(8<=n<=len(reloc)-at and n%4==0,'parent relocation range')
        for j in range(at+8,at+n,2):
            item, = struct.unpack_from('<H',reloc,j)
            if item>>12:
                target = page+(item&4095)
                require(target+8<=base or target>=base+len(text), 'parent code fixup')
        at+=n
    envelope = Ed25519PrivateKey.generate()
    child = Ed25519PrivateKey.generate()
    with (WORK/'tb_profile.h').open('w') as out:
        print('#include "bindings.h"',file=out)
        print('static const AndroidMap board_map={&part_efisp,{&part_boot_a,&part_boot_b},'
              '{&part_abl_a,&part_abl_b},&part_misc};',file=out)
        print('static const UINTN parent_size=%d, parent_start=%d, parent_span=%d;'%
              (size,base,len(text)),file=out)
        print('static const UINT8 parent_pin[32]='+array(hashlib.sha256(text).digest())+';',file=out)
        print('static const UINT8 entry_key[32]='+array(envelope.public_key().public_bytes_raw())+';',file=out)
    generation = os.environ.get('FABL_BLS', '12')
    mode = os.environ.get('FABL_NATIVE_MODE','check')
    require(mode in ('check','boot'),'unknown native disk mode')
    transfer = mode=='boot'
    require(generation in ('12', '13'), 'only the two measured BLS entries are supported')
    if generation == '13':
        from freedom13 import profile
    else:
        from freedom12 import profile
    profile(WORK,OUT)
    host = Path('/inputs/control.pub').read_bytes()
    require(len(host)==32 and any(host),'local controller public key')
    with (WORK/'control_profile.h').open('w') as out:
        catalog_paths(out)
        print('static const UINT8 paired_public[32]='+array(host)+';',file=out)
        print('static const char paired_serial[]="FABL'+digest(host)[:12].upper()+'";',file=out)
    menu = build('DEVICE-MENU.EFI')
    menu_size,_ = pe(menu)
    require(menu.count(host)==1,'USB controller binding')
    require(b'fabl-boot-options\0' in menu, 'missing boot option query')
    require(b'fabl-arm64-inputs\0' in menu, 'missing ARM64 input query')
    require(b'v4/------/-/00/0000000000000000/00/-/00/-/0000/0000/-/-/-\0' in menu, 'missing native memory report')
    for symbol in ('kshim_disk_boot_find_memory','kshim_initrd_apply_disk','fabl_native_range','fabl_native_initrd'):
        require(symbol in (WORK/'menu.map').read_text(),'missing native layout check '+symbol)
    require(b'fabl-boot-catalog\0' in menu, 'missing boot catalog query')
    from verify_pair import require_native_disk
    require_native_disk(menu,(WORK/'menu.map').read_text(),int(generation),
                        json.loads((OUT/'freedom.json').read_text()),platform_check=False,transfer=transfer)
    for line in ('Linux: internal BLS {} (EXT4)', 'Freedom - ARMADA_BOOT / {}',
                 'v1/ARMADA_BOOT/ext4/{}', 'LINUX_BLS{}_OK'):
        require(line.format(generation).encode()+b'\0' in menu,'BLS selection missing')
        other='13' if generation=='12' else '12'
        require(line.format(other).encode()+b'\0' not in menu,'mixed BLS generations')
    sig = sign(child,menu,'menu')
    with (WORK/'trial_payload.h').open('w') as out:
        print('static const UINT8 menu_sig[64]='+array(sig)+';',file=out)
        print('static const UINT8 menu_key[32]='+array(child.public_key().public_bytes_raw())+';',file=out)
        print('static const UINT8 menu_pe[%d] __attribute__((aligned(16))) ='%len(menu),file=out)
        for i in range(0,len(menu),128):
            print('"'+''.join('\\x%02x'%v for v in menu[i:i+128])+'"',file=out)
        print(';',file=out)
    touch = build('TOUCH.EFI')
    pe(touch,11)
    driver = Ed25519PrivateKey.generate()
    signed = sign(driver,touch,'touch')
    with (WORK/'touch_payload.h').open('w') as out:
        print('static const UINT8 touch_sig[64]='+array(signed)+';',file=out)
        print('static const UINT8 touch_key[32]='+array(driver.public_key().public_bytes_raw())+';',file=out)
        print('static const UINT8 touch_pe[%d] __attribute__((aligned(16))) ='%len(touch),file=out)
        for i in range(0,len(touch),128):
            print('"'+''.join('\\x%02x'%v for v in touch[i:i+128])+'"',file=out)
        print(';',file=out)
    entry = build('TB323FU-TRIAL.EFI')
    mapped, layout = pe(entry)
    require(list(layout)==['.text','.rdata','.data','.reloc'] and len(entry)<=MEDIA-72, 'entry format')
    require(layout['.rdata'][1].count(menu)==1 and layout['.rdata'][1].count(sig)==1,'second PE')
    payload = entry.ljust(MEDIA-72,b'\0')+b'FABLR411'
    image = payload+sign(envelope,payload,'entry')
    require(layout['.rdata'][1].count(touch)==1 and layout['.rdata'][1].count(signed)==1,'board driver')
    (OUT/'TOUCH.EFI').write_bytes(touch)
    for name in ('entry.map','menu.map','touch.map'):
        content = (WORK/name).read_text()
        require(all(bad not in content for bad in ('fake_action','lab_platform','BootAndroid','WriteBlocks',
                                                   'SettingsFlagSet','host_command','SetActiveSlot')),name)
        (OUT/name).write_text(content)
    for name, blob in [('FABL.EFI',menu), ('TB323FU-TRIAL.EFI',entry), ('efisp-v01.bin',image)]:
        (OUT/name).write_bytes(blob)
    report = {'type':'TB323FU-2.0.11.043-pre-migration','menu':'FreedomABL v0.1',
              'firmwareAcceptance':'unmeasured','parentSha256':OEM,'parentTextSha256':digest(text),
              'menuPeBytes':len(menu),'menuMapped':menu_size,'entryPeBytes':len(entry),
              'entryMapped':mapped,'menuSha256':digest(menu),'entrySha256':digest(entry),
              'touchSha256':digest(touch),'touchBytes':len(touch),'touchMode':'EFI boot service / Android runtime FDT',
              'mediaBytes':len(image),'mediaSha256':digest(image),'capturedGpt':HEADS,
              'controllerPublicSha256':digest(host),'linuxBls':int(generation),
              'kernelLoader':'kshim-arm64' if transfer else 'kshim-disk-read',
              'nativeDiskReadback':True,'platformFileCheck':False,
              'kernelTransfer':transfer,'kernelLoadStats':False,
              'nativeMode':mode,'observeAuthenticationQueue':False,
              'blsPathsVerbatim':True,'observeImageHandle':False,'observeDeferredImages':False,
              'observeBootOptions':True,
              'observeArm64Inputs':True,
              'nativeTreeReadback':True,
              'nativeWindowReadback':True,'nativeWindowBytes':270794752,
              'nativeDataPages':True,'nativeDataBytes':103350272 if generation=='13' else 123273216,
              'measuredDiskContext':False,
              'usbProfile':'v1/ARMADA_BOOT/ext4/'+generation,
              'signatures':'ephemeral project Ed25519 integrity only','linuxEsp':False}
    (OUT/'build.json').write_text(json.dumps(report,indent=2)+'\n')
    print(f'TB323FU BLS {generation} ({mode}): {len(image)} bytes, details in build.json')

if __name__=='__main__':
    main()

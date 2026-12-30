from pathlib import Path
from cryptography.hazmat.primitives.serialization import load_pem_public_key
from hashlib import sha256
from struct import unpack_from as u
import json,re,sys
FILE_LOADERS=('uefi-file','bls-verified-buffer','bls-exact-file')

def require_native_disk(ui,mapping,gen,manifest,platform_check=False,transfer=False):
 if not __debug__ or gen not in (12,13):raise ValueError('need a measured native disk profile')
 assert manifest['publicKey']=='dfb76c7d7ac31dd7063e7b9dde19e59a31efb4c7421bf3c85284088d6f8616c3'
 for symbol in ('kshim_disk_boot_read','kshim_disk_manifest_verify','kshim_disk_binding_decode',
                'kshim_disk_bootargs','kshim_ext4_read_file','kshim_block_read',
                'br_ecdsa_i31_vrfy_asn1','fabl_disk_read','native_banks','fabl_disk_coverage','fabl_disk_compare'):
  if symbol not in mapping:raise ValueError('native disk reader missing '+symbol)
 if re.search(r'\bprepare_kernel\b',mapping):raise ValueError('unexpected EFI kernel loader')
 for banned in ('prepare_loaded_kernel','load_verified_report',
                'kshim_block_write','kshim_block_flush','kshim_gpt_find','ExitBootServices',
                'stage_transfer','StartImage','LoadImage','SetActiveSlot','WriteBlocks','handoff.obj','SetVariable'):
  if banned in mapping:raise ValueError('unexpected function '+banned)
 for tag in (b'BLS_LOAD',b'FILE_EXACT',b'LOAD_IMAGE',b'FILE_ROUTE',b'LINUX_START',
             b'fabl-deferred',b'efi=novamap',b'armada.boot=fabl-efi'):
  if tag in ui:raise ValueError('unexpected loader tag '+str(tag))
 for symbol in ('kshim_disk_prepare_kernel','fabl_enter_linux','arm64_boot_linux'):
  if bool(re.search(r'\b'+symbol+r'\b',mapping))!=transfer:raise ValueError('wrong transfer profile '+symbol)
 if platform_check:raise ValueError('unexpected file authentication')
 for tag in (b'SERVICES',b'SOURCE',b'PAGES',b'MEMORY',b'IMAGE',b'TREE'):
  if (b'ARM64_BOOT_'+tag+b'\0' in ui)!=transfer:raise ValueError('wrong boot path '+str(tag))
 for tag in (b'ARM64_AUTH_NONE',b'ARM64_AUTH_PATH',b'ARM64_AUTH_CHANGED',
             b'ARM64_AUTH_REPLY',b'ARM64_AUTH_OK'):
  if tag+b'\0' in ui:raise ValueError('unexpected authentication gate '+str(tag))
 if 'check_platform_file' in mapping:raise ValueError('unexpected file authentication')
 assert b'ARM64_FINAL_MAP\0' in ui and (b'ARM64_DATA_CHECKED\0' in ui)!=transfer
 for tag in (b'fabl-native-disk',b'ARM64_DISK_REJECTED',
             b'ARM64_MEDIA_CHANGED',b'ARM64_LAYOUT',b'armada,boot-source',b'armada_boot'):
  if tag+b'\0' not in ui:raise ValueError('missing disk tag '+str(tag))
 for name in (b'armada-edl-root-grow',b'armada-update-confirm',b'armada-linux-recovery'):
  if b'systemd.mask='+name+b'.service ' not in ui:raise ValueError('missing test boot mask')
 commit=manifest['commit'].encode('ascii')
 if b' ostree=/ostree/armada/'+commit+b'.0 armada.deployment=default/'+commit+b'.0 ' not in ui:
  raise ValueError('native boot arguments disagree with selected deployment')
 if gen==13 and not all(s+b'\0' in ui for s in (b'/armada/pending-switch.json',b'/armada/finished-switch.json')):
  raise ValueError('missing switch checks')

def check(root, expected):
 d=Path(root)
 h=lambda b:sha256(b).hexdigest()
 build=json.loads((d/'build.json').read_bytes())
 img=(d/'efisp-v01.bin').read_bytes()
 app=(d/'TB323FU-TRIAL.EFI').read_bytes()
 ui=(d/'FABL.EFI').read_bytes()
 assert h(img)==expected==build['mediaSha256'] and h(app)==build['entrySha256'] and h(ui)==build['menuSha256']
 assert len(img)==3145728 and img[:-64]==app.ljust(3145728-72,b'\0')+b'FABLR411'
 for name,message in (('menu',ui),('entry',img[:-64])):
  key=load_pem_public_key((d/(name+'.pub')).read_bytes())
  sig=(d/(name+'.sig')).read_bytes()
  assert len(sig)==64 and app.count(key.public_bytes_raw())==1
  key.verify(sig,message)
  assert (name=='entry' and sig==img[-64:]) or (name=='menu' and app.count(sig)==1)
 if 'controllerPublicSha256' in build:
  gen=build['linuxBls']
  assert gen in (12,13) and not build['linuxEsp']
  if 'observeArm64Inputs' in build or b'fabl-arm64-inputs\0' in ui:
   assert build['observeArm64Inputs'] is True and b'fabl-arm64-inputs\0' in ui
  report=b'v2/------/-/00/0000000000000000/00/-/00\0'
  current=b'v3/------/-/00/0000000000000000/00/-/00/-\0'
  layout=b'v4/------/-/00/0000000000000000/00/-/00/-/0000/0000/-/-/-\0'
  native=('fabl_native_window',)
  if 'nativeDataPages' in build or layout in ui:
   assert build['nativeDataPages'] is True and layout in ui and current not in ui
   assert build['nativeDataBytes']==(103350272 if gen==13 else 123273216)
   native=('fabl_native_range','fabl_native_initrd')
   current=layout
  if 'nativeWindowReadback' in build or current in ui:
   assert build['nativeWindowReadback'] is True and current in ui and report not in ui
   assert build['nativeWindowBytes']==270794752
   for symbol in ('kshim_disk_boot_find_memory','kshim_initrd_apply_disk',*native):
    assert symbol in (d/'menu.map').read_text()
   report=current
  if 'nativeTreeReadback' in build or report in ui:
   assert build['nativeTreeReadback'] is True and build['observeArm64Inputs'] and report in ui
  if 'observeBootOptions' in build or b'fabl-boot-options\0' in ui:
   assert build['observeBootOptions'] is True and b'fabl-boot-options\0' in ui
   for name in ('BootCurrent','BootOrder','BootNext','BootOptionSupport','OsIndicationsSupported'):
    assert (name+'\0').encode('utf-16-le') in ui
  if build.get('observeDeferredImages') or b'fabl-deferred\0' in ui:
   assert gen in (12,13) and build['observeDeferredImages'] and build['observeImageHandle']
   assert all(tag+b'\0' in ui for tag in (b'fabl-deferred',b'path_added',b'image_added'))
   assert 'freedom_deferred_report' in (d/'menu.map').read_text()
  if 'usbProfile' in build or b'fabl-profile\0' in ui:
   assert build['usbProfile']==f'v1/ARMADA_BOOT/ext4/{gen}'
   for line in ('Linux: internal BLS {} (EXT4)', 'Freedom - ARMADA_BOOT / {}',
                'v1/ARMADA_BOOT/ext4/{}', 'LINUX_BLS{}_OK'):
    assert line.format(gen).encode()+b'\0' in ui and line.format(25-gen).encode()+b'\0' not in ui
  manifest=json.loads((d/'freedom.json').read_bytes())
  assert manifest['generation']==gen and manifest['manifestVerified'] and manifest['blsFilesMatch']
  transfer=build.get('kernelLoader')=='kshim-arm64'
  native_read=transfer or build.get('kernelLoader')=='kshim-disk-read'
  if native_read or b'fabl-native-disk\0' in ui:
   assert native_read and build['nativeDiskReadback'] is True and build['kernelTransfer'] is transfer
   if transfer or 'nativeMode' in build or b'fabl-auth-queue\0' in ui:
    assert build['nativeMode']==('boot' if transfer else 'check')
    assert build['observeAuthenticationQueue'] is False
    assert b'fabl-native-mode\0' in ui
   assert build['nativeDataPages'] and build['blsPathsVerbatim']
   assert not (build['measuredDiskContext'] or build['kernelLoadStats'] or build['observeImageHandle'] or build['observeDeferredImages'])
   assert 'bootFsSha256' not in build
   require_native_disk(ui,(d/'menu.map').read_text(),gen,manifest,build.get('platformFileCheck') is True,transfer)
  elif 'measuredDiskContext' in build or b'fabl-disk-context\0' in ui:
   assert build['measuredDiskContext'] is True
   assert all(s+b'\0' in ui for s in (b'fabl-disk-context',b'LINUX_CONTEXT_READY',
                                       b'LINUX_DISK_SOURCE',b'armada,boot-source',b'armada_boot'))
   commit=manifest['commit'].encode('ascii')
   assert b' ostree=/ostree/armada/'+commit+b'.0 armada.deployment=default/'+commit+b'.0 ' in ui
   for name in (b'armada-edl-root-grow',b'armada-update-confirm',b'armada-linux-recovery'):
    assert b'systemd.mask='+name+b'.service ' in ui
  if not native_read and ('kernelLoader' in build or b'FILE_CONTENTS\0' in ui):
   via_bls=b'BLS_LOAD\0' in ui
   exact=b'FILE_EXACT\0' in ui
   if exact:
    assert gen==13 and via_bls and b'FILE_ROUTE\0' not in ui
   source='bls-exact-file' if exact else ('bls-verified-buffer' if via_bls else 'uefi-file')
   assert build['kernelLoader']==(source if gen==13 else 'verified-buffer')
   if via_bls:
    assert gen==13 and build['blsPathsVerbatim'] and b'FILE_LOAD\0' not in ui
    tags=(b'BLS_OUT_NULL',b'BLS_OUT_UNCHANGED',b'BLS_OUT_UNEXPECTED')
    if 'observeImageHandle' in build or any(t+b'\0' in ui for t in tags):
     assert build['observeImageHandle'] and all(t+b'\0' in ui for t in tags)
   if gen==13:
    tag_load=b'BLS_LOAD' if via_bls else b'FILE_LOAD'
    route=b'FILE_EXACT' if exact else b'FILE_ROUTE'
    assert all(tag+b'\0' in ui for tag in (tag_load, route, b'FILE_CHILD', b'FILE_CONTENTS'))
   elif build.get('observeImageHandle') or b'LOAD_OUT_NULL\0' in ui:
    assert build['observeImageHandle'] and not build['blsPathsVerbatim'] and not via_bls
    assert all(t+b'\0' in ui for t in (b'LOAD_OUT_NULL', b'LOAD_OUT_UNCHANGED', b'LOAD_OUT_UNEXPECTED'))
    assert 'load_verified_report' in (d/'menu.map').read_text()
  assert len(manifest['sha256'])==(9 if gen==13 else 7) and not manifest['espProvisioned']
  mapped=(d/'menu.map').read_text()
  start='start_measured_freedom'
  if gen==13:
   from freedom13 import PINS,COMMIT
   assert manifest['commit']==COMMIT and manifest['pendingLegacySwitch'] and not manifest['legacyReceiptPresent']
   assert all(manifest['sha256'].get(k)==v for k,v in PINS.items())
   assert b'LINUX_BLS13_OK' in ui and (native_read or b'LEGACY_MATCH' in ui) and b'LINUX_BLS12_OK' not in ui
  elif 'start_freedom12' in mapped:
   start='start_freedom12'  # Previous verified image.
  file_boot=build.get('kernelLoader') in FILE_LOADERS
  handoff='prepare_loaded_kernel' if file_boot else 'prepare_kernel'
  if file_boot:
   assert 'prepare_kernel' not in mapped and 'load_verified' not in mapped
  assert all(q in mapped for q in ['menu_usb_poll','menu_accept','menu_usb_close',start,'BlsParseType1'])
  if not native_read:assert handoff in mapped and 'LINUX_START' in mapped
  assert 'PROBE_ONLY' not in mapped
 driver=(d/'TOUCH.EFI').read_bytes() if 'touchSha256' in build else None
 if driver is not None:
  key=load_pem_public_key((d/'touch.pub').read_bytes())
  signature=(d/'touch.sig').read_bytes()
  assert h(driver)==build['touchSha256'] and len(driver)==build['touchBytes']
  assert app.count(signature)==app.count(key.public_bytes_raw())==app.count(driver)==1
  key.verify(signature,driver)
  board_map=(d/'touch.map').read_text()
  assert all(n in board_map for n in ['touch_apply','touch_window','finish_touch','touch_driver.obj'])
  assert not any(n in board_map for n in ['WriteBlocks','SetActiveSlot','BootAndroid','SetVariable','lab_platform'])
 fs=(d/'EXT4.EFI').read_bytes() if 'bootFsSha256' in build else None
 if fs is not None:
  assert driver and h(fs)==build['bootFsSha256'] and len(fs)==build['bootFsBytes'] and ui.count(fs)==1
  if build.get('kernelLoadStats') or b'FILE_OBSERVER\0' in ui:
   assert build['kernelLoadStats'] and build['kernelLoader'] in FILE_LOADERS
   assert b'fabl-file-stats\0' in ui and b'FILE_OBSERVER\0' in ui
   assert bytes.fromhex('36292186760ec841a03a2af2fc1c39e2') in fs
  mapping=(d/'ext4.map').read_text()
  assert all(t in mapping for t in ('fabl_ext4_attach','fabl_ext4_detach','Ext4OpenSuperblock','Ext4ReadFile'))
  assert not any(t in mapping for t in ('WriteBlocks','WriteDisk','SetVariable','BootAndroid','SetActiveSlot','lab_platform','PatcherRuntime'))
 for data in (v for v in (ui,app,driver,fs) if v is not None):
  p=u('<I',data,60)[0]
  assert data[:2]==b'MZ' and data[p:p+6]==b'PE\0\0d\xaa' and u('<H',data,p+92)[0]==(11 if data is driver or data is fs else 10)
  assert u('<HH',data,p+20)[0]==240 and u('<H',data,p+24)[0]==0x20b
  assert not any(u('<II',data,p+24+112+8))
  for j in range(u('<H',data,p+6)[0]):
   off=p+264+40*j
   name,size,rva,length,pos=u('<8sIIII',data,off)
   flags=u('<I',data,off+36)[0]
   assert (flags&0xa0000000)!=0xa0000000 and pos+length<=len(data)
   if data is app and j==1:
    assert name.rstrip(b'\0')==b'.rdata' and flags&0xa2000000==0 and size<=length
    va=rva; stop=rva+size; base=pos
    assert data[pos:pos+size].count(ui)==1
    if driver is not None:assert data[pos:pos+size].count(driver)==1
   if data is app and j==3:
    assert name.rstrip(b'\0')==b'.reloc'
    start,amount=u('<II',data,p+24+112+40)
    assert start==rva and 0<amount<=size<=length
    imageBase=u('<Q',data,p+48)[0]
    previous=va
    nfix=0
    i=pos
    while i<pos+amount:
     page,bs=u('<II',data,i)
     assert page%4096==0 and bs%4==0 and bs>=8 and i+bs<=pos+amount
     for k in range(i+8,i+bs,2):
      item=u('<H',data,k)[0]
      if not item:continue
      addr=page+(item&4095)
      assert item>>12==10 and previous<=addr and addr%8==0 and addr+8<=stop
      dest=u('<Q',data,base+addr-va)[0]-imageBase
      assert 0<=dest<build['entryMapped']
      previous=addr+8
      nfix+=1
     i+=bs
 assert nfix>=6
 for name,required in [('menu',['InputKeysPoll','ViewInit','DisplayOpen','AppInput','hardware_menu.obj']),('entry',['board_trace','android_state','tb323fu_input_idle','route_from_efi','StartImageFreeExitData','trial_bridge.obj'])]:
  m=(d/(name+'.map')).read_text()
  assert all(word in m for word in required)
  assert not any(word in m for word in ['fake_action','lab_platform','BootAndroid','WriteBlocks','SettingsFlagSet','host_command','SetActiveSlot','QcomWrite','SysInfoAndroidBuild','UninstallRead'])
 return dict(sha256=h(img),menuSha256=h(ui),verifiedSignatures=2+int(driver is not None),
             arm64EFI=2,boardDriver=h(driver) if driver is not None else None,
             dir64Fixups=nfix,bytes=len(img),stockAcceptance='not tested',linuxEsp=False)
if __name__=='__main__':
 if not __debug__:raise SystemExit('run with asserts enabled')
 print(json.dumps(check(sys.argv[1],sys.argv[2]),indent=2))

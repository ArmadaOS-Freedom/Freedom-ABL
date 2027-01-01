"""Offline command ordering and failure behavior of the one-shot host."""
import io
import json
import subprocess
import unittest
from unittest.mock import patch
import fablctl
from fablboot import (choose, observe, execution_report, Console, boot_profile,
                      fastboot_roundtrip, inspect_stock)
from fablctl import file_stats, deferred_report, linux_result


class Menu:
    def __init__(self, states):
        self.states=iter(states)
        self.sent=[]

    def present(self):
        return True

    def status(self):
        return next(self.states)

    def var(self,name):
        if name=='fabl-disk-context':
            return 'v1/13/'+'b'*48
        if name=='fabl-file-stats':
            return 'v1/c/00000010/0001/0005/0002/03040001/03050005/0002/0001'
        if name=='fabl-deferred':
            return 'path_added'
        if name=='fabl-execution':
            return 'no_table'
        assert name=='fabl-firmware'
        return 'v1/01--/--/0'

    def execute(self,key,focused):
        self.sent.append(key)
        return {'action':key,'before':focused,'acknowledged':True}


class Stock(Menu):
    def __init__(self, override=None):
        self.first='menu/android/0/night'
        self.loader='menu/loader/2/night'
        super().__init__([self.first,self.loader,self.loader,self.first])
        self.queries=[]
        self.override=override or {}
        self.generation=iter([13,13])
        self.serial='fixture'
        self.reboots=0

    def var(self,name):
        assert name=='fabl-profile'
        return 'v1/ARMADA_BOOT/ext4/'+str(next(self.generation))

    def present(self):
        return not self.sent or self.sent[-1]!='select' or bool(self.reboots)

    def run(self,args,limit=5):
        if args==['devices']:
            return self.serial+'\tfastboot\n'
        assert args[:2]==['-s','fixture']
        if args[2:]==['reboot']:
            self.reboots+=1
            return 'Rebooting OKAY'
        assert args[2]=='getvar' and len(args)==4
        vals={'product':'Baldur','is-userspace':'no','secure':'yes','unlocked':'no',
              'current-slot':'a','slot-count':'2','slot-successful:a':'yes',
              'slot-unbootable:a':'no','slot-unbootable:b':'yes','partition-size:efisp':'0x300000'}
        self.queries.append(args[3])
        return args[3]+': '+self.override.get(args[3],vals[args[3]])+'\n'


class Arm64Inputs(unittest.TestCase):
    def read(self, result):
        import fablctl
        class Probe:
            def var(inner, name):
                self.assertEqual(name, 'fabl-arm64-inputs')
                return result
        return fablctl.arm64_inputs(Probe())

    def test_ram_is_independent_of_the_device_tree(self):
        data=self.read('v1/--1-?1/R/02/0000000400000000')
        self.assertEqual(data,dict(fdt='not_found',dtFixup='not_found',ddr=True,
                                  gblOsConfig='not_found',gblAvb='unknown',qcomVerifiedBoot=True,
                                  ram='read',banks=2,ramBytes=16<<30))

    def test_unavailable_ram_is_not_empty_ram(self):
        for flag,state in zip('-?UX',('not_found','error','unsupported','invalid')):
            data=self.read('v1/11----/'+flag+'/00/0000000000000000')
            self.assertEqual(data['ram'],state)
            self.assertIsNone(data['ramBytes'])
            self.assertIsNone(data['banks'])

    def test_reject_inconsistent_memory_reports(self):
        for s in ('R/00/0000000100000000','R/41/0000000100000000',
                  'R/01/0000000000000000','-/01/0000000000000000',
                  'X/00/0000000100000000','R/02/abcd','V/00/0000000000000000'):
            with self.subTest(s=s), self.assertRaises(RuntimeError):
                self.read('v1/------/'+s)

    def test_native_tree_is_a_separate_check(self):
        r=self.read('v2/--11-1/R/03/00000003c0000000/02/T/18')
        self.assertEqual((r['banks'],r['emptyBanks'],r['reservedChildren']),(3,2,24))
        self.assertEqual(r['tree'],'memory_readback')
        for code,state in zip('BOVZ',('count','overlap','overflow','empty')):
            r=self.read('v2/--11-1/'+code+'/00/0000000000000000/00/-/00')
            self.assertEqual(r['ram'],state)
            self.assertIsNone(r['tree'])
        for tail in ('02/0000000400000000/40/T/18','01/0000000100000000/00/T/00',
                     '02/0000000400000000/00/-/00','01/0000000100000000/00/S/18'):
            with self.assertRaises(RuntimeError):
                self.read('v2/------/R/'+tail)

    def test_legacy_window_is_never_a_kernel_start(self):
        prefix='v3/--11-1/R/0a/00000003ef400000/01/T/18/'
        for flag,state in zip('PNMXI',('fit','no_range','map_error','excluded','initrd_error')):
            r=self.read(prefix+flag)
            self.assertEqual(r['window'],state)
            self.assertNotIn('booted',r)
        for reply in (prefix+'-',prefix+'P/00',prefix.replace('T/18','S/00')+'P'):
            with self.assertRaises(RuntimeError):
                self.read(reply)
        self.assertIsNone(self.read('v3/--11-1/O/00/0000000000000000/00/-/00/-')['window'])

    def test_native_page_trial_separates_capacity_and_actual_allocation(self):
        head='v4/--11-1/R/0a/00000003ef400000/01/T/18/'
        for flag,name in [('C','compact'),('S','split')]:
            read=self.read(head+'N/0080/2400/'+flag+'/P/N')
            self.assertEqual((read['lowMaxMiB'],read['highMaxMiB']),(128,9216))
            self.assertEqual((read['layout'],read['pages']),(name,'reserved_and_released'))
            self.assertNotIn('booted',read)
        self.assertEqual(self.read(head+'N/0200/0000/C/D/P')['pages'],'declined')
        self.assertEqual(self.read(head+'N/0001/0800/K/-/N')['layout'],'no_kernel_range')
        for tail in ['N/0001/0000/K/P/N','N/0700/0000/C/-/P','P/0000/0000/-/-/-',
                     'N/1001/0000/C/P/N','N/0033/0000/S/P/N','N/0040/0000/R/P/X']:
            with self.subTest(tail=tail),self.assertRaises(RuntimeError):
                self.read(head+tail)


class BootOptions(unittest.TestCase):
    def read(self, reply):
        import fablctl
        self.assertTrue(hasattr(fablctl, 'boot_options'), 'missing boot option readout')
        class Probe:
            def var(inner, name):
                self.assertEqual(name,'fabl-boot-options')
                return reply
        return fablctl.boot_options(Probe())

    def test_absence_is_not_a_negative_bit_or_a_read_error(self):
        self.assertEqual(self.read('v1/1-?1/0/-1'),dict(
            bootCurrent=True,bootNext='not_found',bootOrder='unknown',
            bootOptionSupport=True,firmwareUi=False,
            bootManagerPolicy='not_found',gblBootControl=True))

    def test_no_provider_does_not_imply_an_unsupported_platform(self):
        self.assertEqual(set(self.read('v1/----/-/--').values()),{'not_found'})
        self.assertEqual(set(self.read('v1/????/?/??').values()),{'unknown'})
        self.assertEqual(set(self.read('v1/1111/1/11').values()),{True})

    def test_rejects_truncated_or_unexpected_status(self):
        for reply in ('v2/1111/1/11','v1/1011/1/11','v1/1111/1/1','v1/1111/1/10',
                      'v1/1111/2/11','v1/1111/1/11/data'):
            with self.subTest(reply=reply), self.assertRaises(RuntimeError):
                self.read(reply)


class BootCatalog(unittest.TestCase):
    def read(self,reply):
        import fablctl
        class Probe:
            def var(inner,name):
                self.assertEqual(name,'fabl-boot-catalog')
                return reply
        return fablctl.boot_catalog(Probe())

    def test_only_report_exact_matches_among_active_options(self):
        result=self.read('v1/E/3/05/03/02/3')
        self.assertEqual(result,dict(status='end',secureBootListed=True,setupModeListed=True,
                                    options=5,active=3,onBootVolume=2,matchingBls=[12,13]))
        self.assertEqual(self.read('v1/E/3/00/00/00/0')['matchingBls'],[])

    def test_no_entries_is_distinct_from_incomplete_enumeration(self):
        self.assertFalse(self.read('v1/E/0/00/00/00/0')['secureBootListed'])
        for code in 'ULMDRF':
            with self.subTest(code=code):
                self.assertNotEqual(self.read('v1/'+code+'/0/00/00/00/0')['status'],'end')
        self.assertEqual(self.read('v1/L/1/01/01/01/2')['matchingBls'],[13])

    def test_rejects_inconsistent_counts_or_unsolicited_data(self):
        for text in ('v1/E/3/02/03/00/0','v1/E/1/04/03/04/0','v1/E/2/01/01/00/1',
                     'v1/E/3/01/01/01/3','v1/E/3/21/00/00/0','v1/E/4/00/00/00/0',
                     'v1/E/3/01/01/01/2/path','v1/X/3/00/00/00/0','v1/E/0/00'):
            with self.subTest(text=text),self.assertRaises(RuntimeError):
                self.read(text)


class RoundTrip(unittest.TestCase):
    def test_stock_then_android(self):
        m=Stock()
        events=[]
        fastboot_roundtrip(m,'fixture',events.append,13)
        self.assertEqual(m.sent,['loader-menu','select','android'])
        self.assertEqual(len(set(m.queries)),10)
        self.assertEqual(m.reboots,1)
        self.assertTrue(events[-2]['reappeared'])
        self.assertTrue(events[3]['slotBUnbootable'])

    def test_wrong_slot_lock_mode_or_board(self):
        for name,value in [('current-slot','b'),('unlocked','yes'),('secure','no'),
                           ('is-userspace','yes'),('product','other'),('slot-unbootable:b','no'),
                           ('partition-size:efisp','0x100000'),('slot-successful:a','no')]:
            m=Stock({name:value})
            with self.assertRaises(RuntimeError):
                fastboot_roundtrip(m,'fixture',lambda _:None,13)
            self.assertEqual(m.reboots,0)
            self.assertNotIn('android',m.sent)

    def test_wrong_profile_or_focus(self):
        for i in range(4):
            m=Stock()
            if i==0:m.generation=iter([12,13])
            if i==1:m.states=iter([m.first,'menu/recovery/3/night'])
            if i==2:m.states=iter([m.first,m.loader,m.first])
            if i==3:m.generation=iter([13,12])
            with self.assertRaises(RuntimeError):
                fastboot_roundtrip(m,'fixture',lambda _:None,13)
            self.assertNotIn('android',m.sent)
            if i<3:self.assertNotIn('select',m.sent)

    def test_wrong_serial(self):
        m=Stock()
        m.sent=['select']
        with self.assertRaises(RuntimeError):
            inspect_stock(m,'other')
        self.assertEqual(m.queries,[])

    def test_nonce_focus_change(self):
        m=Stock()
        m.host_key=lambda:None
        m.var=lambda x: '01'*16 if x=='fabl-nonce' else m.first
        with self.assertRaisesRegex(RuntimeError,'focus changed'):
            Console.execute(m,'select',m.loader)
        self.assertEqual(m.queries,[])
        self.assertFalse(m.sent)

    def test_unknown_profile(self):
        m=Stock()
        m.generation=iter([14])
        with self.assertRaises(RuntimeError):
            boot_profile(m)


class Boot(unittest.TestCase):
    def test_status_reports_mode_on_early_return(self):
        argv = ['fablctl', 'status', '--pair-dir', 'pair', '--fastboot', 'fastboot']
        for stage in ('DEVICE', 'UUID', 'FINAL_MAP'):
            for mode, operation in [('boot', 'signed_disk_boot'), ('check', 'signed_disk_check'),
                                    ('unexpected', 'unknown')]:
                with self.subTest(stage=stage, mode=mode):
                    menu = Menu([f'returned/ARM64_{stage}/8000000000000007'])
                    menu.var = {'fabl-native-mode': mode}.__getitem__
                    with patch('fablctl.Console', return_value=menu), patch('sys.argv', argv), \
                            patch('sys.stdout', new_callable=io.StringIO) as output:
                        fablctl.main()
                    result = json.loads(output.getvalue())['linuxResult']
                    self.assertEqual(result['operation'], operation)
                    self.assertEqual(result['stage'], 'ARM64_' + stage)
                    self.assertFalse(result['kernelExecuted'])

    @patch('fablboot.android_info', return_value='fresh')
    def test_observer_preserves_early_failure_without_expected_mode(self, _):
        for mode, operation in [('boot', 'signed_disk_boot'), ('check', 'signed_disk_check'),
                                (RuntimeError('old menu'), 'unknown'),
                                (subprocess.TimeoutExpired('fastboot', 5), 'unknown')]:
            with self.subTest(mode=mode):
                menu = Menu(['returned/ARM64_DEVICE/800000000000000e'])
                def getvar(name):
                    if name == 'fabl-native-mode' and isinstance(mode, Exception):
                        raise mode
                    return {'fabl-native-mode': mode, 'fabl-profile': 'v1/ARMADA_BOOT/ext4/13',
                            'fabl-native-disk': 'none'}[name]
                menu.var = getvar
                rows = []
                self.assertEqual(observe(menu, None, None, 'old', 'linux', rows.append), 3)
                self.assertEqual(rows[0]['linuxResult']['operation'], operation)
                self.assertEqual(rows[0]['linuxResult']['efiStatus'], '0x800000000000000e')

    def test_native_verified_is_not_booted(self):
        from fablctl import native_disk_report
        state='returned/ARM64_DATA_CHECKED/8000000000000006'
        self.assertEqual(linux_result(state),dict(stage='ARM64_DATA_CHECKED',
            efiStatus='0x8000000000000006',booted=False,reportedBy='FABL',
            kernelExecuted=False,operation='signed_disk_check'))
        with patch.object(Menu,'var',return_value='v1/13/0cf6/18/V/C/P/N/000003000/000002000/000001000'):
            self.assertEqual(native_disk_report(Menu([]),state,13),dict(bls=13,stripeReads=3318,
                reservedNodes=24,signedFilesAndBlsMatched=True,layout='C',dataPages='P',
                legacyWindow='N',kernelExecuted=False,comparedBytes=12288,
                runtimeOutsideTreeBytes=8192,otherOutsideTreeBytes=4096))

    def test_data_pages_held_during_read(self):
        from fablctl import native_disk_report
        end='returned/ARM64_DATA_CHECKED/8000000000000006'
        for bls,size in [(13,103350272),(12,123273216)]:
            prefix=f'v3/{bls}/0cf6/18/V/C/P/N/000003000/000002000/000001000/'
            with patch.object(Menu,'var',return_value=prefix+f'H080{size>>16:03x}'):
                report=native_disk_report(Menu([]),end,bls)
                self.assertTrue(report['simultaneous'])
                self.assertEqual(report['heldDataBytes'],size)
                self.assertEqual(report['lowBeforeMiB'],128)
                self.assertFalse(report['kernelExecuted'])
            for tail in ('H080000','-080000','H080fff','H010629','X080629'):
                with patch.object(Menu,'var',return_value=prefix+tail), self.assertRaises(RuntimeError):
                    native_disk_report(Menu([]),end,bls)
        failed='v3/13/0000/18/-/C/P/N/000003000/000002000/000001000/-06f000'
        with patch.object(Menu,'var',return_value=failed):
            r=native_disk_report(Menu([]),'returned/ARM64_NO_SCRATCH/8000000000000009',13)
            self.assertFalse(r['simultaneous'] or r['signedFilesAndBlsMatched'])

    def test_native_ram_projection(self):
        from fablctl import native_disk_report
        state='returned/ARM64_DATA_CHECKED/8000000000000006'
        raw='v4/13/0cf6/18/V/C/P/N/000003/000002/000001/0c05fcc4/H800629'
        with patch.object(Menu,'var',return_value=raw):
            r=native_disk_report(Menu([]),state,13)
        self.assertEqual((r['projectedRanges'],r['projectedBytes']),(12,1607221248))
        self.assertEqual((r['comparedBytes'],r['runtimeOutsideTreeBytes'],
                          r['otherOutsideTreeBytes']),(12288,8192,4096))
        self.assertTrue(r['simultaneous'] and not r['kernelExecuted'])
        for bad in ['0005fcc4','4105fcc4','0c000000','0c000001','0c05fcc','0c05fcc40']:
            with patch.object(Menu,'var',return_value=raw.replace('0c05fcc4',bad)),self.assertRaises(RuntimeError):
                native_disk_report(Menu([]),state,13)
        with patch.object(Menu,'var',return_value=raw),self.assertRaises(RuntimeError):
            native_disk_report(Menu([]),'returned/ARM64_LAYOUT/8000000000000009',13)

    def test_native_final_map(self):
        from fablctl import native_disk_report
        state='returned/ARM64_DATA_CHECKED/8000000000000006'
        raw='v5/130cf618VCPN/000003000002000001/0c05fcc410050000/H06f629'
        self.assertEqual(len(raw),59)
        with patch.object(Menu,'var',return_value=raw):
            r=native_disk_report(Menu([]),state,13)
            self.assertEqual((r['projectedRanges'],r['projectedBytes']),(12,1607221248))
            self.assertEqual((r['finalRanges'],r['finalBytes']),(16,0x50000<<12))
            self.assertEqual((r['comparedBytes'],r['heldDataBytes']),(12288,103350272))
            self.assertFalse(r['kernelExecuted'])
        for bad in ['00050000','41050000','1000628f','1005fcc5','1005000','100500000']:
            with patch.object(Menu,'var',return_value=raw.replace('10050000',bad)),self.assertRaises(RuntimeError):
                native_disk_report(Menu([]),state,13)
        with patch.object(Menu,'var',return_value=raw),self.assertRaises(RuntimeError):
            native_disk_report(Menu([]),'returned/ARM64_FINAL_MAP/8000000000000007',13)

    def test_native_platform_check(self):
        from fablctl import native_disk_report
        raw='v5/130cf618VCPN/000003000002000001/0c05fcc410050000/H06f629'
        for stage,rc,called,passed in [
                ('OK',6,True,True),('REPLY',15,True,False),('REPLY',26,True,False),
                ('NONE',14,False,False),('PATH',12,False,False),('CHANGED',26,True,False)]:
            state='returned/ARM64_AUTH_%s/%016x'%(stage,(1<<63)|rc)
            result=linux_result(state)
            self.assertEqual(result['fileAuthenticationCalled'],called)
            self.assertEqual(result['fileAuthenticated'],passed)
            self.assertFalse(result['booted'] or result['kernelExecuted'])
            with patch.object(Menu,'var',return_value=raw):
                self.assertEqual(native_disk_report(Menu([]),state,13)['finalRanges'],16)
        for bad in ('OK/800000000000000f','REPLY/0000000000000000','BAD/8000000000000006'):
            with self.assertRaises(RuntimeError):
                linux_result('returned/ARM64_AUTH_'+bad)
        with patch.object(Menu,'var',return_value='none'),self.assertRaises(RuntimeError):
            native_disk_report(Menu([]),'returned/ARM64_AUTH_OK/8000000000000006',13)

    def test_authenticated_transfer_failures(self):
        from fablctl import native_disk_report
        raw='v5/130cf618VCPN/000003000002000001/0c05fcc410050000/H06f629'
        for reason in ('SERVICES','SOURCE','PAGES','MEMORY','MEMORY_CODE','MEMORY_CODE_WB','MEMORY_DATA_TYPE','MEMORY_SPAN','IMAGE','TREE'):
            state='returned/ARM64_BOOT_'+reason+'/8000000000000003'
            result=linux_result(state)
            self.assertEqual(result['operation'],'signed_disk_boot')
            self.assertFalse(result['fileAuthenticationCalled'])
            self.assertNotIn('fileAuthenticated',result)
            self.assertNotIn('fileAuthenticationStatus',result)
            self.assertFalse(result['booted'] or result['kernelExecuted'])
            with patch.object(Menu,'var',return_value=raw):
                self.assertEqual(native_disk_report(Menu([]),state,13)['finalRanges'],16)
        for bad in ('IMAGE/0000000000000000','DONE/8000000000000003'):
            with self.assertRaises(RuntimeError):
                linux_result('returned/ARM64_BOOT_'+bad)

    def test_native_mode_selection(self):
        for actual in ('boot','check','unknown'):
            menu=Menu([self.start])
            menu.var={'fabl-profile':'v1/ARMADA_BOOT/ext4/13','fabl-firmware':'v1/01--/--/0',
                      'fabl-native-mode':actual}.__getitem__
            events=[]
            if actual=='boot':
                choose(menu,'linux',events.append,13,'boot')
                self.assertEqual(menu.sent,['linux'])
                self.assertEqual(events[0]['nativeMode'],'boot')
            else:
                with self.assertRaises(RuntimeError):
                    choose(menu,'linux',events.append,13,'boot')
                self.assertEqual(menu.sent,[])

    @patch('fablboot.android_info',return_value='fresh')
    def test_native_auth_queue_report(self,_):
        m=Menu(['returned/ARM64_AUTH_REPLY/800000000000000f'])
        m.var={'fabl-profile':'v1/ARMADA_BOOT/ext4/13',
               'fabl-native-disk':'v5/130cf618VCPN/000003000002000001/0c05fcc410050000/H06f629',
               'fabl-auth-queue':'path_added'}.__getitem__
        rows=[]
        self.assertEqual(observe(m,None,None,'old','linux',rows.append,native_mode='boot'),3)
        self.assertEqual(rows[0]['authenticationQueue'],'path_added')
        self.assertEqual(rows[0]['linuxResult']['operation'],'signed_disk_boot')
        self.assertFalse(rows[0]['linuxResult']['kernelExecuted'])
        self.assertNotIn('loadDisposition',rows[0]['linuxResult'])

    def test_native_pressure(self):
        from fablctl import native_disk_report
        state='returned/ARM64_DATA_CHECKED/8000000000000006'
        prefix='v2/13/0cf6/18/V/C/P/N/000003000/000002000/000001000/'
        with patch.object(Menu,'var',return_value=prefix+'K024080'):
            report=native_disk_report(Menu([]),state,13)
            self.assertEqual((report['withBuffers'],report['lowWithBuffersMiB'],report['lowFinalMiB']),('K',36,128))
        with patch.object(Menu,'var',return_value=prefix+'C024080'),self.assertRaises(RuntimeError):
            native_disk_report(Menu([]),state,13)

    def test_native_rejects_inconsistent_results(self):
        from fablctl import native_disk_report
        for value in ['none','v1/13/0cf6/18/V/C/P/N/000002fff/000002000/000001000',
                      'v1/13/0000/18/V/C/P/N/000003000/000002000/000001000','v1/12/0cf6/18/V/C/P/N/000003000/000002000/000001000',
                      'v1/13/0cf6/17/V/C/P/N/000003000/000002000/000001000','v1/13/0cf6/18/-/C/P/N/000003000/000002000/000001000',
                      'v1/13/0cf6/18/V/K/P/N/000003000/000002000/000001000','v1/13/0cf6/18/V/C/D/N/000003000/000002000/000001000']:
            with patch.object(Menu,'var',return_value=value),self.assertRaises(RuntimeError):
                native_disk_report(Menu([]),'returned/ARM64_DATA_CHECKED/8000000000000006',13)

    @patch('fablboot.android_info',return_value='fresh')
    def test_native_session(self,_):
        m=Menu(['returned/ARM64_DATA_CHECKED/8000000000000006'])
        m.var={'fabl-profile':'v1/ARMADA_BOOT/ext4/13',
               'fabl-native-disk':'v1/13/0cf6/18/V/C/P/N/000003000/000002000/000001000'}.__getitem__
        out=[]
        self.assertEqual(observe(m,None,None,None,'linux',out.append),3)
        self.assertEqual(out[0]['nativeDisk']['stripeReads'],3318)
        self.assertFalse(out[0]['linuxResult']['booted'])
        self.assertEqual(out[1]['observed'],'Android')

    start='menu/android/0/night'
    no='confirm/edl/no'
    yes='confirm/edl/yes'

    def test_disk_tree_measurement_is_not_a_boot_receipt(self):
        from fablctl import disk_context
        m=Menu([])
        self.assertEqual(disk_context(m,13),{'state':'prepared','bls':13,'treeSha256Prefix':'b'*48})
        self.assertEqual(disk_context(m,12),{'state':'invalid_reply'})
        for raw in ('v1/13/'+'b'*47, 'v1/14/'+'0'*48, 'v1/13/'+'?'*48,'unknown'):
            with patch.object(m,'var',return_value=raw):
                self.assertEqual(disk_context(m),{'state':'invalid_reply'})
        with patch.object(m,'var',return_value='none'):
            self.assertEqual(disk_context(m),{'state':'not_prepared'})
        with patch.object(m,'var',side_effect=RuntimeError('earlier build')):
            self.assertEqual(disk_context(m),{'state':'unavailable'})

    def test_recovery_profile_without_read_observer(self):
        m=Menu([])
        with patch.object(m,'var',return_value='none'):
            self.assertEqual(file_stats(m,12),{'router':'no_observer'})
            self.assertEqual(file_stats(m,13),{'router':'invalid_reply'})
            self.assertEqual(file_stats(m),{'router':'invalid_reply'})

    def test_file_stats(self):
        m=Menu([])
        result=file_stats(m)
        self.assertEqual(result['readBytes'],16)
        self.assertEqual(result['router'],'closed')
        self.assertEqual(result['firstError'],'03040001')
        self.assertEqual(result['labels'],['pe_coff'])
        for value in ['v2/u',m.var('fabl-file-stats')+'/',m.var('fabl-file-stats')[:-4]+'8000',
                      m.var('fabl-file-stats').replace('0005/0002','0001/0002')]:
            with patch.object(m,'var',return_value=value):
                self.assertEqual(file_stats(m),{'router':'invalid_reply'})
        with patch.object(m,'var',side_effect=RuntimeError('earlier build')):
            self.assertEqual(file_stats(m),{'router':'unavailable'})

    def test_execution_labels(self):
        m=Menu([])
        self.assertEqual(execution_report(m),'no_table')
        with patch.object(m,'var',return_value='private/reply'):
            self.assertEqual(execution_report(m),'invalid_reply')
        with patch.object(m,'var',side_effect=RuntimeError('older menu')):
            self.assertEqual(execution_report(m),'unavailable')

    def test_deferred_labels(self):
        m=Menu([])
        for value in ('path_added','image_added','preexisting','empty','absent','changed',
                      'no_match','read_error','other_policy','invalid','ambiguous','limit','not_applicable'):
            with patch.object(m,'var',return_value=value) as get:
                self.assertEqual(deferred_report(m),value)
                get.assert_called_once_with('fabl-deferred')
        with patch.object(m,'var',return_value='path_added/private'):
            self.assertEqual(deferred_report(m),'invalid_reply')
        with patch.object(m,'var',side_effect=RuntimeError('old menu')):
            self.assertEqual(deferred_report(m),'unavailable')

    @patch('fablboot.android_info',return_value='new')
    def test_deferred_entry_is_not_a_boot(self,get):
        records=[]
        m=Menu(['returned/LOAD_OUT_NULL/800000000000000f'])
        replies={'fabl-execution':'no_table','fabl-deferred':'path_added','fabl-file-stats':'none',
                 'fabl-disk-context':'none'}
        with patch.object(m,'var',side_effect=lambda key:replies[key]):
            self.assertEqual(observe(m,None,None,'old','linux',records.append),3)
        self.assertEqual(records[0]['deferredRecord'],'path_added')
        self.assertEqual(records[0]['fileStats'],{'router':'no_observer'})
        self.assertEqual(records[0]['diskContext'],{'state':'not_prepared'})
        self.assertEqual(records[0]['linuxResult']['loadDisposition'],'deferred')
        self.assertIs(records[0]['linuxResult']['startImageCalled'],False)
        self.assertFalse(records[0]['linuxResult']['booted'])
        self.assertEqual(records[1]['observed'],'Android')
        self.assertFalse(m.sent)

    @patch('fablboot.android_info',return_value='new')
    def test_bls_deferred_record_preserves_read_counts(self,get):
        records=[]
        m=Menu(['returned/BLS_OUT_NULL/800000000000000f'])
        self.assertEqual(observe(m,None,None,'old','linux',records.append),3)
        self.assertEqual(records[0]['deferredRecord'],'path_added')
        self.assertEqual(records[0]['fileStats'],file_stats(m,13))
        self.assertEqual(records[0]['diskContext']['treeSha256Prefix'],'b'*48)
        self.assertEqual(records[0]['linuxResult']['loadDisposition'],'deferred')
        self.assertIs(records[0]['linuxResult']['startImageCalled'],False)
        self.assertFalse(records[0]['linuxResult']['booted'])
        self.assertEqual(records[1]['observed'],'Android')
        self.assertFalse(m.sent)

    def test_only_correlated_new_deferrals_explain_a_denial(self):
        denied='returned/LOAD_OUT_NULL/800000000000000f'
        for observation in ('path_added','image_added'):
            self.assertEqual(linux_result(denied,observation)['loadDisposition'],'deferred')
        for observation in (None,'preexisting','no_match','ambiguous','unavailable',
                            'changed','read_error','other_policy','invalid_reply'):
            result=linux_result(denied,observation)
            self.assertNotIn('loadDisposition',result)
        for state in ('returned/LINUX_RETURN/800000000000000f',
                      'returned/LOAD_OUT_NULL/800000000000001a',
                      'returned/LOAD_OUT_UNEXPECTED/800000000000000f',
                      'returned/BLS_OUT_UNCHANGED/800000000000000f'):
            self.assertNotIn('loadDisposition',linux_result(state,'path_added'))
        self.assertTrue(linux_result('returned/LINUX_RETURN/0000000000000000')['startImageCalled'])
        self.assertFalse(linux_result('returned/LINUX_RETURN/0000000000000000')['booted'])

    def test_rescue(self):
        m=Menu([self.start,self.no,self.yes,self.yes])
        choose(m,'edl',lambda event:None)
        self.assertEqual(m.sent,['edl-menu','up','select'])

    def test_changed_focus(self):
        for states in ([self.yes],[self.start,self.yes],[self.start,self.no,self.no],
                       [self.start,self.no,self.yes,self.no]):
            m=Menu(states)
            with self.assertRaises(RuntimeError):
                choose(m,'edl',lambda event:None)
            self.assertNotIn('select',m.sent)

    def test_destinations(self):
        for key in ('linux','android'):
            m=Menu([self.start])
            choose(m,key,lambda event:None)
            self.assertEqual(m.sent,[key])

    @patch('fablboot.android_info',return_value='new')
    def test_fallback_is_not_linux(self, get):
        records=[]
        m=Menu(['returned/LOAD_IMAGE/800000000000000f'])
        self.assertEqual(observe(m,None,None,'old','linux',records.append),3)
        self.assertFalse(records[0]['linuxResult']['booted'])
        self.assertEqual(records[0]['executionRecord'],'no_table')
        self.assertEqual(records[0]['fileStats']['router'],'closed')
        self.assertEqual(records[1]['observed'],'Android')
        self.assertEqual(observe(m,None,None,'old','android',records.append),0)


if __name__=='__main__':
    unittest.main()

"""Offline fixtures only. No live logs, route automation, images or controllers."""
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_triage as t


def event(k,ms,src,arm):
    return (f'AC TEST moving seat frame={k} elapsed={ms} from={src} '
            f'next={arm} readAtSeat={int(src>0)}\n')


class Triage(unittest.TestCase):
    def setUp(self):
        tmp=TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        base=Path(tmp.name).resolve()
        roots=patch.object(t.route,'ADDONS',base)
        roots.start()
        self.addCleanup(roots.stop)
        self.folder=base/'ac-test-20261222-120000-987'
        self.folder.mkdir()
        self.log=(f'[ 42] AC TEST directory created: {self.folder.name}\n'
                  'AC TEST OPERATION route, reviewed keyboard steps only\n'
                  'Inspection 1 ready frame=101 stage=3\nInspection closed after 1 images\n')
        self.summary=dict(pid=987,session=self.folder.name,launcher_exited=True,logs=['AC6VR.log'],
                          settings_and_ordinary_saves_verified=True,dedicated_files_verified=True)
        self.save()
        self.closed=('AC TEST recording accepted on image 1\n'
                     'AC TEST OPERATION recording stopped, camera=1\n')

    def save(self,extra=''):
        (self.folder/'AC6VR.log').write_text(self.log+extra,encoding='utf8')
        (self.folder/'auto-ac-test-summary.json').write_text(json.dumps(self.summary),encoding='utf8')

    def failure(self,stage='LOCKED',frame=101):
        (self.folder/'inspect-001.txt').write_bytes(f'{frame}\n1001\n{stage}\n'.encode())
        (self.folder/'auto-ac-test-error.json').write_text(json.dumps(
            dict(pid=987,reason='trainer target timeout',latest_image=1,requests_used=0)),encoding='utf8')

    def read(self):
        r=t.report(self.folder)
        self.assertTrue(r['diagnostic_only'])
        for key in ('owner_known','live_publish','eligible_for_projection'):
            self.assertIs(r[key],False)
        return [(x['team'],x['reason']) for x in r['tasks']]

    def test_entry_distinct_from_invalid_hud(self):
        self.failure()
        self.save('AC TEST seat HUD option ignored\n')
        self.assertEqual(self.read(),[('route','arena-entry'),('hud','invalid-option-or-mode')])
        self.save()
        for stage,code in [('OPERATION','launch-or-menu'),('TRAINER_PICK_ROW','trainer-menu'),
                           ('TRAINER_DONE','trainer-unconfirmed')]:
            self.failure(stage)
            self.assertEqual(self.read(),[('route',code)])

    def test_foreign_ticket_or_summary(self):
        self.failure(frame=202)
        with self.assertRaisesRegex(ValueError,'ticket'):self.read()
        self.failure()
        for key,value in [('session','wrong'),('pid',988),('launcher_exited',False)]:
            with patch.dict(self.summary,{key:value}):
                self.save()
                with self.assertRaises(ValueError):self.read()
        (self.folder/'auto-ac-test-summary.json').unlink()
        with self.assertRaises(ValueError):self.read()

    def test_require_unchanged_summary_and_check_cleanup(self):
        self.summary['dedicated_files_verified']=False
        self.save(self.closed)
        self.assertEqual(self.read(),[('archive','settings-or-save-check')])
        with patch.object(t,'stamp',side_effect=[{}, {'x':1}]):
            with self.assertRaisesRegex(ValueError,'changed'):self.read()

    def test_focus_precedes_launcher_symptom_only_before_combat(self):
        self.failure('TRAINER_ENEMY_ROW')
        path=self.folder/'auto-ac-test-error.json'
        failure=dict(pid=987,reason='launcher exited early',latest_image=1,requests_used=1)
        path.write_text(json.dumps(failure),encoding='utf8')
        self.log=self.log.partition('Inspection 1')[0]+'[ 42] Inspection 1 ready frame=101 stage=3\n'
        for image,phase in [(1,0),(2,1),(1,2),(1,3)]:
            stop=f'[ 42] Inspection trainer stopped image={image} reason=focus phase={phase}\n'
            closed=f'[ 42] Inspection closed after {image} images\n'
            self.save(stop+closed)
            self.assertEqual(self.read(),[('route','focus')])
            info=t.report(self.folder)['entry']
            self.assertEqual((info['last_ready'],info['image'],info['phase']),(1,image,phase))
            self.assertEqual(info['launcher_reason'],failure['reason'])
            self.assertEqual(t.route.diagnose(self.folder)['failure'],failure)
            self.save(stop.replace('focus','surface-or-stale')+closed)
            self.assertEqual(self.read(),[('route','surface-or-stale')])
            for bad in (closed+stop,stop+stop+closed,stop.replace('42','52')+closed,
                        stop+closed.replace('after '+str(image),'after 3'),
                        stop.replace(f'phase={phase}','phase=1' if image==1 else 'phase=0')+closed,
                        self.closed+stop+closed,'AC TEST OPERATION combat window 1\n'+stop+closed):
                self.save(bad)
                self.assertNotIn('inspection_stop',t.route.diagnose(self.folder))

    def test_strafe_requires_matching_thread_and_unique_denial(self):
        boot=self.folder/'boot.log'
        self.save(self.closed+'AC TEST strafe trial elapsed=5078 consumed=-1 pads=0 eligible=1 valid=0 spawn=0\n')
        ready='[ 42] Garage keyboard simulation ready\n'
        denied='[ 42] Garage strafe denied reason=poll-stale check=poll\n'
        boot.write_text(ready+denied,encoding='utf8')
        self.assertIn(('timing','poll-stale'),self.read())
        for bad in [denied.replace('42','43'),denied+denied]:
            boot.write_text(ready+bad,encoding='utf8')
            self.assertNotIn(('timing','poll-stale'),self.read())
        self.save(self.closed+'AC TEST strafe trial elapsed=5050 consumed=1 pads=0 eligible=1 valid=1 spawn=1\n')
        self.assertIn(('input','partial-trial'),self.read())

    def test_gap_boundary_not_identity(self):
        known={3:(8070,1),61:(8070,100),83:(1010,120)}
        def draw(n,k,ms,pair=False):
            return SimpleNamespace(stamp=(n,k,ms),seen={8070:61,1010:83} if pair else {8070:61})
        (self.folder/'core-draw.csv').touch()
        def sample(rows):
            with patch.object(t.identity.draws,'samples',return_value=rows), \
                 patch.object(t.identity.draws,'table',return_value=[]), \
                 patch.object(t.identity,'generations',return_value=(known,3,61,83)), \
                 patch.object(t.identity,'sparse',side_effect=lambda d,k:(d.seen,{})):
                return t.spawn(self.folder)['code']
        solo=draw(1,121,100)
        self.assertEqual(sample([solo]),'pair-missing')
        self.assertEqual(sample([draw(1,122,1100,True)]),'solo-missing')
        self.assertEqual(sample([solo,draw(2,122,1100,True)]),'adjacent-samples')
        self.assertEqual(sample([solo,draw(2,122,1101,True)]),'spawn-gap')
        self.assertEqual(sample([draw(1,120,100),draw(2,122,101,True)]),'spawn-gap')
        with self.assertRaises(ValueError):sample([solo,draw(2,121,101,True)])

    def test_pose_change_requires_confirmed_prefix(self):
        log=event(100,4000,0,1)+event(101,4020,100,1)+event(102,4040,101,0)
        self.save(self.closed+log)
        self.assertIn(('seat','seat-stopped'),self.read())
        (self.folder/'depth-b4.tsv').touch()
        end=dict(frame=102,failed=['forward'],delta_deg=82.2,forward_chord=1.31,chord_limit=1.3)
        prefix=dict(live_permitted=False,full_run=False,writes=2,last=end)
        with patch.object(t.partial,'audit',return_value=prefix):
            self.assertIn(('pose','seat-forward-change'),self.read())
            for field,value in [('live_permitted',True),('full_run',True),('writes',1)]:
                with patch.dict(prefix,{field:value}):
                    self.assertIn(('seat','seat-stopped'),self.read())
            end['frame']=100
            self.assertIn('prefix_error',t.seat(self.folder,log))

    def test_final_arm_is_not_confirmed_success(self):
        def code(log):return t.seat(self.folder,log)['code']
        self.assertEqual(code(''),'no-seat-events')
        self.assertEqual(code(event(1,4000,0,1)),'seat-not-applied')
        for elapsed,arm,expected in [(8899,1,'seat-log-ended'),(8900,1,'armed-at-boundary'),
                                     (8980,0,'seat-stopped'),(9000,0,'seat-boundary')]:
            self.assertEqual(code(event(1,elapsed-20,0,1)+event(2,elapsed,1,arm)),expected)
        with self.assertRaises(ValueError):code(event(1,4000,0,1)+event(3,8999,1,1))

    def test_native_header_requires_isolated_trial(self):
        log=('AC TEST native strafe observe-only armMs=5900 cameraWrite=0\n'
             'AC TEST seat HUD requested armMs=5900\nAC TEST recording accepted on image 1 frame 101\n'
             'AC TEST strafe trial elapsed=0 consumed=0 pads=0 eligible=1 valid=0 spawn=0\n'
             'AC TEST strafe trial elapsed=5188 consumed=-1 pads=0 eligible=1 valid=0 spawn=0\n'
             'AC TEST OPERATION recording stopped, camera=1 steam=1062\n')
        self.save(log)
        data=dict(code='adjacent-samples',resting=dict(resting_match=False),conflicts=[10180])
        with patch.object(t,'native_spawn',return_value=data):
            tasks=self.read()
            self.assertNotIn(('seat','no-seat-events'),tasks)
            self.assertIn(('identity','resting-unconfirmed'),tasks)
            self.assertIn(('pose','selector-conflict-or-insufficient'),tasks)
            self.assertFalse(t.report(self.folder)['seat']['seat_writes_verified'])
        with patch.object(t,'native_spawn',side_effect=ValueError('missing solo')):
            for status in ('adjacent-samples','spawn-gap'):
                with patch.object(t,'spawn',return_value=dict(code=status)):
                    result=t.report(self.folder)['spawn']
                    self.assertEqual(result['code'],'unresolved' if status=='adjacent-samples' else status)
        for bad in (log.replace('cameraWrite=0','cameraWrite=1'),log+event(50,4000,0,1),
                    log.replace('armMs=5900','armMs=4500')):
            self.save(bad)
            with patch.object(t,'native_spawn',side_effect=AssertionError):
                self.assertIn(('archive','mixed-or-invalid-native-mode'),self.read())

    def test_native_draws_require_combat_coverage_and_clock_overlap(self):
        from contextlib import ExitStack
        a=t.identity
        (self.folder/'core-draw.csv').touch()
        frames={k:(n,2,{('8070','full'):4}) for n,k in enumerate((10,11,15,16),1)}
        rows=[(k,[dict(sample=n,model='8070',lod='full',main='4')])
              for n,k in enumerate((15,16),1)]
        with ExitStack() as stack:
            def stub(module,key,value):
                return stack.enter_context(patch.object(module,key,return_value=value))
            stub(a,'session',12)
            stub(a.draws,'table',[])
            stub(a,'generations',({83:(1010,3)},3,61,83))
            stub(a.draws,'timeline',(15,0,30000,{0:(0,None),1:(21,None)},None))
            scan=stub(a,'scan',(frames,10,11))
            stub(a.draws,'samples',[SimpleNamespace(stamp=(n,k,ms))
                                   for n,(k,ms) in enumerate([(10,100),(11,618),(15,1100),(16,1122)],1)])
            refs=stub(a,'hypotheses',{15:{},16:{}})
            dense=stub(a.branches,'audit',dict(paired_complete_frames=2,actor_frames=2))
            stub(a.branches,'groups',rows)
            stub(a,'pair','same_references')
            report=t.native_spawn(self.folder)
            self.assertFalse(report['owner_known'])
            self.assertEqual(report['draw_clock_offset_ms'],[1100,1101])
            self.assertEqual(report['gap_ms'],518)
            refs.return_value={15:{}}
            with self.assertRaisesRegex(ValueError,'overlap'):t.native_spawn(self.folder)
            dense.return_value['paired_complete_frames']=1
            with self.assertRaisesRegex(ValueError,'coverage'):t.native_spawn(self.folder)
            scan.return_value=(frames,11,15)
            with self.assertRaisesRegex(ValueError,'after acceptance'):t.native_spawn(self.folder)

    def test_gauge_mode_uses_matching_sample_and_never_masks_mixed_modes(self):
        log=('AC TEST gauge bands requested, values unknown\nAC TEST seat HUD requested armMs=4500\n'
             'AC TEST OPERATION combat window 1\nAC TEST seat HUD qualified core=1\n'
             'AC TEST seat HUD armed core=2\nAC TEST seat HUD sample core=3 elapsed=4516 source=2 qpc=4 accepted=1\n'
             'AC TEST gauge span core=3 qpc=4 list=1\n')
        files={'display.ac6hud'}
        self.assertEqual(t.hud_status(log,files),'gauge-records-present')
        self.assertEqual(t.hud_status(log.replace('qpc=4 list','qpc=9 list'),files),'gauge-records-missing')
        self.assertEqual(t.hud_status(log,files|{'reticle.ac6layer'}),'mixed-hud-modes')
        self.assertEqual(t.hud_status(log.replace('accepted=1','accepted=0'),files),'sample-rejected')


if __name__=='__main__':unittest.main()

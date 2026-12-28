"""Standalone synthetic CPU timing tests. No live recording access."""
import copy
import csv
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import ac_test_timing_join as j


class Timing(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder=Path(tmp.name)
        self.camera,self.view,self.actor,self.b5=[],[],[],[]
        previous=0
        for i,ms in enumerate((3980,3999,4000,8999,9000)):
            k=30+i
            # High counter to force integer subtraction before conversion to us.
            q=2**55+ms*10000
            pose=[0,0,0,1,0,0,0,1,0,0,0,1]
            camera=[0,12.8,27.173,-1,0,0,0,1,0,0,0,-1,.785398]
            self.camera.append(dict(zip(j.CAMERA,[i,ms,q,k,1,1,1]+camera)))
            if not i:
                v=[k,q,10000000,0,0,0,q+10,q+20,0,0,0,1,1]+[0]*10+['gap',1,0,0,0]
            else:
                v=[k,q,10000000,i,previous,q+5,q+10,q+20,k,1,1,1,1,0,0,
                   q-120,q-110,q-120,q-110,1,2,1,2,'read-write',1,1,1,1]
            self.view.append(dict(zip(j.VIEW,v,strict=True)))
            previous=q+5
            if not i:continue
            for model,lod,g,t in [('8070','full',61,2),('1010','medium',89,3)]:
                base=[i,k,model,lod,g,t,1]
                timing=base+[10000000,q-100,q-90,q-85,q-100,q-80,q-70,q-30,i+40,1,1]
                self.actor.append(dict(zip(j.ACTOR,timing,strict=True)))
                for slot in sorted(j.SLOTS[model]):
                    branch=base+[0,1,'same-references',slot,slot,'rigid']+pose+pose
                    self.b5.append(dict(zip(j.BRANCHES,branch,strict=True)))
        self.all=[self.camera,self.view,self.actor,self.b5]

    def save(self,rows=None):
        for (name,header),data in zip(j.FILES.items(),rows or self.all,strict=True):
            with (self.folder/name).open('w',newline='',encoding='ascii') as f:
                w=csv.DictWriter(f,fieldnames=header,delimiter='\t')
                w.writeheader()
                w.writerows(data)

    def run_data(self):
        self.save()
        return j.audit(self.folder,True)

    def target_views(self):
        for v in self.view[1:]:
            q=v['qpc']
            v.update(order='ambiguous',clean=0,unmatchedWrites=8,
                     writeOrder=9,lastWriteOrder=9,readOrder=10,lastReadOrder=10,
                     writeQpc=q-120,lastWriteQpc=q-120,readQpc=q-110,lastReadQpc=q-110)
        self.save()

    def test_target_camera_keeps_native_ambiguity(self):
        self.target_views()
        self.assertEqual(j.audit(self.folder)['joined_draws'],0)
        report=j.audit(self.folder,timeline=True,target_camera=True)
        self.assertEqual(report['camera']['native_clean'],0)
        self.assertEqual(report['camera']['ambiguous'],4)
        self.assertEqual(report['camera']['target_write_read'],4)
        self.assertEqual(report['target_camera']['write_to_read_us']['median'],1)
        self.assertEqual(report['joined_draws'],8)
        self.assertTrue(all(not r['clean'] and r['candidateSameFrame'] for r in report['timeline']))

    def test_target_camera_rejects_unsafe_orders(self):
        self.target_views()
        q=self.view[2]['qpc']
        for changes in [dict(switches=1),dict(unmatchedWrites=9),
                        dict(unmatchedWrites=7,writeOrder=8,lastWriteOrder=8,readOrder=9,lastReadOrder=9),
                        dict(writeOrder=8,lastWriteOrder=8),dict(clean=1),
                        dict(readQpc=q,lastReadQpc=q),dict(readQpc=q-120,lastReadQpc=q-120),
                        dict(candidateFrame=0,candidateSameFrame=0),
                        dict(consumeQpc=q+11),dict(intervalValid=0,candidateSameFrame=0)]:
            with self.subTest(changes=changes):
                data=copy.deepcopy(self.all)
                data[1][2].update(changes)
                self.save(data)
                with self.assertRaises(ValueError):j.audit(self.folder,target_camera=True)
        self.view[1].update(poseEndQpc=q-120)
        self.save()
        with self.assertRaisesRegex(ValueError,'target-camera interval'):
            j.audit(self.folder,target_camera=True)

    def test_target_camera_static_seat_timing(self):
        import ac_test_static_seat as trial
        self.target_views()
        cams={r['coreFrame']:r for r in self.camera}
        with self.assertRaisesRegex(ValueError,'ambiguous'):
            trial.timing(self.folder,cams,29,False)
        orders=trial.timing(self.folder,cams,29,False,target_camera=True)
        self.assertEqual(list(orders.values()),['gap']+['write-read']*4)
        self.view[-1]['switches']=1
        self.save()
        with self.assertRaisesRegex(ValueError,'target-camera interval'):
            trial.timing(self.folder,cams,29,False,target_camera=True)

    def test_native_headers(self):
        for name,start,header in (('view_timing.hpp','coreFrame',j.VIEW),
                                  ('actor_timing.hpp','sample',j.ACTOR),
                                  ('manual_camera.hpp','frame',j.CAMERA)):
            text=(ROOT/'src'/name).read_text(encoding='utf8')
            literal=text.split('"'+start+r'\t',1)[1].split(r'\n"',1)[0]
            self.assertEqual([start]+re.sub(r'"\s*"','',literal).split(r'\t'),header)

    def test_windows_and_ties(self):
        report=self.run_data()
        self.assertEqual(report['camera']['gap'],1)
        self.assertEqual(report['joined_draws'],8)
        self.assertEqual([w['frames'] for w in report['phases'].values()],[1,2,1])
        draw=report['timeline'][0]
        self.assertIn('read < write < bind4=bind5',draw['order'])
        self.assertEqual(draw['us']['submit:present'],3)
        self.assertEqual(draw['us']['read:bind4'],2)
        self.assertEqual(draw['us']['b5:b5End'],1)

    def test_optional_hud_qpc(self):
        path=self.folder/'display.ac6hud'
        def packet(stamp,hz):
            path.write_bytes(struct.pack('<8s7Iqq',b'AC6DSP01',1,1,28,32,1,1,1,stamp,hz)+bytes(60))
        q=self.view[2]['qpc']
        packet(q,10000000)
        self.run_data()
        for wrong in [(q+1,10000000),(q,1000)]:
            packet(*wrong)
            with self.assertRaisesRegex(ValueError,'HUD clock'):self.run_data()

    def test_manual_origin(self):
        path=self.folder/'manual-window.tsv'
        path.write_text('\t'.join(j.WINDOW)+'\n0\t3980\t33980\t50000\t80000\t1\t37\n')
        result=self.run_data()
        self.assertEqual(result['origin_ms'],3980)
        self.assertEqual(result['timeline'][0]['ms'],19)
        self.assertEqual([w['frames'] for w in result['phases'].values()],[2,2,0])
        path.write_text(path.read_text().replace('3980','3981'))
        with self.assertRaisesRegex(ValueError,'window mismatch'):self.run_data()

    def test_write_first_and_late(self):
        v=self.view[1]
        v.update(readOrder=2,lastReadOrder=2,writeOrder=1,lastWriteOrder=1,
                 readQpc=v['qpc']+1,lastReadQpc=v['qpc']+1,order='write-read',clean=0)
        result=self.run_data()
        self.assertEqual(result['camera']['write-read'],1)
        self.assertEqual(result['timeline'][0]['us']['read:present'],-.1)
        self.assertEqual(result['timeline'][0]['us']['read:write'],-11.1)

    def test_unavailable_actor_and_ambiguous_camera(self):
        self.actor[0].update(b4BindQpc=0,valid=0)
        self.view[2].update(order='ambiguous',switches=1,clean=0)
        data=self.run_data()
        self.assertEqual(data['excluded'],dict(invalid_actor=1,ambiguous_or_missing_camera=2))
        self.assertEqual(data['joined_draws'],5)

    def test_calibration_is_separate_from_observed_read(self):
        (self.folder/'AC6VR.log').write_text(
            'AC TEST static seat frame=32 elapsed=4000 from=0 next=1 readAtSeat=0\n'
            'AC TEST static seat frame=33 elapsed=8999 from=32 next=1 readAtSeat=1\n'
            'AC TEST static seat frame=34 elapsed=9000 from=33 next=0 readAtSeat=0\n')
        self.camera[3].update(px=-.010,py=7.260576,pz=.323)
        result=self.run_data()['phases']
        self.assertEqual(result['4_to_9s']['camera']['reads_at_seat'],1)
        self.assertEqual(result['after_9s']['camera']['writes_from_seat'],1)
        self.assertEqual(result['after_9s']['camera']['reads_at_seat'],0)
        self.camera[3]['px']=3.0
        with self.assertRaises(ValueError):self.run_data()

    def test_mixed_records_rejected(self):
        for table,i,field in [(0,2,'qpc'),(0,2,'reads'),(0,2,'coreFrame'),(1,2,'qpc'),
                              (1,2,'frequency'),(1,2,'beginQpc'),(1,2,'candidateFrame'),
                              (1,2,'intervalId'),(1,2,'readOrder'),(1,2,'consumeQpc'),
                              (2,0,'sample'),(2,0,'ticket'),(2,0,'generation'),(2,0,'paired'),
                              (2,0,'coreFrame'),(2,0,'qpcFrequency'),(2,0,'submitQpc'),
                              (2,0,'b5Candidate'),(2,0,'valid'),(3,0,'ticket'),(3,1,'generation'),
                              (3,0,'sample'),(3,0,'coreFrame'),(3,0,'ownerKnown')]:
            with self.subTest(table=table,field=field):
                rows=copy.deepcopy(self.all)
                rows[table][i][field]+=1
                self.save(rows)
                with self.assertRaises(ValueError):j.audit(self.folder)

    def test_cross_frame_submit(self):
        for t in self.actor[:2]:t['submitQpc']=self.view[1]['poseEndQpc']+1
        with self.assertRaisesRegex(ValueError,'outside frame'):self.run_data()

    def test_shared_ticket_disagreement(self):
        for r in self.actor+self.b5:
            if r['model']=='1010':r['ticket']=2
        with self.assertRaisesRegex(ValueError,'ticket'):self.run_data()

    def test_duplicate_missing_or_truncated(self):
        for table in range(4):
            for duplicate in (True,False):
                rows=copy.deepcopy(self.all)
                if duplicate:rows[table].append(rows[table][-1])
                else:rows[table].pop()
                self.save(rows)
                with self.assertRaises(ValueError):j.audit(self.folder)
        self.save()
        path=self.folder/'view-timing.tsv'
        path.write_bytes(path.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError,'unfinished'):j.audit(self.folder)


if __name__=='__main__':
    unittest.main()

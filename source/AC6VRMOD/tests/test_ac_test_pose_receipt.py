"""Offline receipt checks including a late invalidation and a QPC tie."""
from pathlib import Path
import csv,sys,unittest
sys.path[:0]=[str(Path(__file__).resolve().parents[1]/'tools'),str(Path(__file__).resolve().parent)]
import ac_test_pose_receipt as r

class Receipt(unittest.TestCase):
    def setUp(self):
        from test_ac_test_timing_join import Timing
        data=Timing()
        data.setUp()
        self.addCleanup(data.doCleanups)
        self.folder=data.folder
        data.target_views()
        self.rows=[]
        for i,v in enumerate(data.view[1:],1):
            q=v['qpc']
            v.update(readQpc=q-10,writeQpc=q-20,lastReadQpc=q-10,lastWriteQpc=q-20)
            if i==2:
                v.update(candidateSameFrame=0,candidateFrame=0)
            seat=q-25
            pair=q-23 if i<=2 else q-20
            row=[v['coreFrame'],v['frequency'],1,0,q-28,seat,40+i,61,pair,40+i,
                 61,2,40+i,89,3,40+i,1,int(i!=2),int(i!=2)]
            if i==4:
                row[3]=1
                row[5:]=[0]*14
            self.rows.append(dict(zip(r.HEADER,row,strict=True)))
        data.save()

    def inspect(self,fields=r.HEADER):
        with (self.folder/'pose-receipt.tsv').open('w',encoding='ascii',newline='') as f:
            writer=csv.DictWriter(f,fields,delimiter='\t')
            writer.writeheader()
            writer.writerows(self.rows)
        return r.audit(self.folder)

    def test_early_is_not_final(self):
        d=self.inspect()
        self.assertFalse(d['mount_clock'])
        self.assertNotIn('mount_observed',d['counts'])
        self.assertEqual(d['frames'],4)
        self.assertEqual(d['final_candidates'],3)
        self.assertEqual(d['counts']['rig_busy_attempts'],1)
        self.assertEqual(d['counts']['seat_before_write'],3)
        self.assertEqual(d['counts']['pair_before_write'],2)
        self.assertEqual(d['counts']['pair_before_write_but_changed'],1)
        self.assertEqual(d['counts']['pair_before_write_and_final_match'],1)
        self.assertFalse(d['owner_known'] or d['live_publish'])

    def test_mount_clock(self):
        for row in self.rows:
            row.update(mountQpc=row['pairQpc']+1 if row['pairQpc'] else 0,
                       finalMountMatch=row['finalPairMatch'])
        d=self.inspect(r.MOUNT_HEADER)
        self.assertTrue(d['mount_clock'])
        self.assertEqual(d['counts']['mount_observed'],3)
        self.assertEqual(d['counts']['mount_before_write_and_final_match'],1)
        self.assertEqual(d['counts']['mount_before_write_but_changed'],1)
        self.assertEqual(d['counts']['mount_after_write_and_final_match'],1)
        self.assertEqual(d['counts']['pair_tie_with_write'],1)
        for i,key,value in [(0,'mountQpc',0),(1,'finalMountMatch',1),
                            (3,'mountQpc',1),(0,'finalMountMatch',2),
                            (0,'mountQpc',self.rows[0]['pairQpc']-1)]:
            with self.subTest(i=i,key=key):
                old=self.rows[i][key]
                self.rows[i][key]=value
                with self.assertRaises(ValueError):self.inspect(r.MOUNT_HEADER)
                self.rows[i][key]=old

    def test_bad_log(self):
        for key in ('seatGeneration','playerTicket','trainerSubmit','frequency','sameReferences'):
            with self.subTest(key=key):
                self.rows[0][key]+=1
                with self.assertRaises(ValueError):self.inspect()
                self.rows[0][key]-=1
        self.rows[1]['finalSeatMatch']=1
        with self.assertRaisesRegex(ValueError,'final candidate'):self.inspect()
        self.rows[1]['finalSeatMatch']=0
        self.rows.pop()
        with self.assertRaisesRegex(ValueError,'missing'):self.inspect()
if __name__=='__main__':unittest.main()

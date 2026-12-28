"""Synthetic log regressions. No game or capture required."""
import csv
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_actor_branches as tool


class ActorBranches(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path=Path(tmp.name)
        self.actors=[]
        self.branches=[]
        self.hud(51)
        self.sample(51)

    def sample(self,frame,paired=True):
        for model,lod,g,t in [('8070','full',61,5),('1010','medium',83,7)]:
            if not paired and model=='1010':
                continue
            p=[g,0,0,1,0,0,0,1,0,0,0,1]
            base=dict(sample=frame-50,coreFrame=frame,model=model,lod=lod,ownerKnown=0,paired=int(paired))
            b4=dict(zip(tool.B4,p))
            self.actors.append(dict(**base,reason='b4',main=2,other=2,gbuffer=1,validB4=2,
                                    valid=int(paired),**(b4 if paired else {})))
            b4['b4PosY']=.00000049
            for slot in sorted(tool.SLOTS[model]):
                self.branches.append(dict(**base,generation=g,ticket=t,hypothesisOnly=1,
                       comparison='other-unresolved',slot=slot,index=slot,status='rigid',
                       **b4,**dict(zip(tool.B5,p))))

    def hud(self,frame):
        header=struct.pack('<8s7Iqq',b'AC6DSP01',1,1,28,frame,1,1,1,100,1000)
        (self.path/'display.ac6hud').write_bytes(header+bytes(60))

    def run_files(self):
        for name,cols,rows in [('core-actors.tsv',tool.ACTORS,self.actors),
                               ('core-actors-b5.tsv',tool.BRANCHES,self.branches)]:
            with (self.path/name).open('w',newline='',encoding='ascii') as out:
                w=csv.DictWriter(out,fieldnames=cols,delimiter='\t')
                w.writeheader()
                w.writerows(rows)
        return tool.audit(self.path)

    def test_paired_and_solo(self):
        self.sample(52,False)
        info=self.run_files()
        self.assertEqual(info['complete_frames'],{'8070':2,'1010':1})
        self.assertEqual(info['paired_complete_frames'],1)
        self.assertEqual(info['hud_complete_models'],['1010','8070'])
        self.assertFalse(info['owner_known'])
        self.hud(52)
        self.assertEqual(self.run_files()['hud_complete_models'],['8070'])
        self.hud(53)
        self.assertFalse(self.run_files()['hud_actor_frame'])

    def test_stale_or_conflicting(self):
        for change in [dict(ticket=6),dict(coreFrame=50),dict(sample=2),dict(model='1010'),
                       dict(generation=84),dict(ownerKnown=1),dict(hypothesisOnly=0),dict(paired=0),
                       dict(slot=self.branches[1]['slot']),dict(b5PosZ='nan'),dict(b5UpY=-1),
                       dict(b4PosY=.003),dict(lod='medium')]:
            saved=self.branches[0]
            self.branches[0]={**saved,**change}
            with self.subTest(change=change),self.assertRaises(ValueError):
                self.run_files()
            self.branches[0]=saved
        self.branches.pop()
        with self.assertRaises(ValueError):
            self.run_files()

    def test_cross_model_generation_and_ticket(self):
        for name in ('generation','ticket'):
            value=self.branches[4][name]
            for row in self.branches[4:]:
                row[name]=self.branches[0][name]
            with self.assertRaises(ValueError):
                self.run_files()
            for row in self.branches[4:]:
                row[name]=value
        self.sample(52)
        for row in self.branches[5:9]:
            row['ticket']=4
        with self.assertRaises(ValueError):
            self.run_files()

    def test_unavailable_and_partial(self):
        row=self.branches[-1]
        row.update(comparison='unavailable',slot='',index='',status='no-candidate')
        self.branches[0]['status']='nonrigid'
        for col in tool.B5:
            row[col]=self.branches[0][col]=''
        info=self.run_files()
        self.assertEqual(info['hud_complete_models'],[])
        self.assertEqual(info['partial_frames'],{'8070':1})
        self.assertEqual(info['states']['1010/unavailable'],1)

    def test_absent_whole_frame_or_model(self):
        self.sample(52)
        del self.branches[9:]
        with self.assertRaises(ValueError):
            self.run_files()
        del self.branches[5:]
        with self.assertRaises(ValueError):
            self.run_files()

    def test_wrong_trainer_slot(self):
        self.branches[-1]['slot']='8'
        with self.assertRaises(ValueError):
            self.run_files()

    def test_truncated_and_wrong_schema(self):
        self.run_files()
        path=self.path/'core-actors-b5.tsv'
        data=path.read_bytes()
        for damaged in (data[:-1],data.replace(b'slot',b'ticket',1)):
            path.write_bytes(damaged)
            with self.assertRaises(ValueError):
                tool.audit(self.path)


if __name__=='__main__':
    unittest.main()

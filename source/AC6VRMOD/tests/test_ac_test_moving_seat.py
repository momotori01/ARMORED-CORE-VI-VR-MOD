"""CPU-only tests. Startup and interrupted event sequences are synthesized in memory."""
from pathlib import Path
import csv
import sys,unittest
sys.path[:0]=[str(Path(__file__).resolve().parents[1]/'tools'),str(Path(__file__).resolve().parent)]
import ac_test_moving_seat as r

class Replay(unittest.TestCase):
    def test_distance_requires_two_verified_seat_pairs(self):
        meta=dict(requested=(6000,),armed=(300,6015,120),sample=(301,6047,300,5030,1))
        cams={120:dict(ms=2400,qpc=900),300:dict(ms=6015,qpc=5000),301:dict(ms=6047,qpc=5030),
              309:dict(ms=6500,qpc=5490),310:dict(ms=6562,qpc=5550)}
        entries=[dict(frame=i,source=i-1,sourceQpc=cams.get(i-1,{}).get('qpc'),**cams[i])
                 for i in (300,301,309,310)]
        events={e['frame']:dict(arm=1,read=1) for e in entries}
        def clock(i):
            return dict(frame=i,source=i-1,source_qpc=cams[i-1]['qpc'],source_ms=cams[i-1]['ms'],**cams[i])
        audit=dict(verified=True,mode='distance',errors={},distance=dict(changes=dict(changed=438)),
                   distance_clocks=dict(sample=clock(301),witness=clock(310)))
        def join(pairs):
            return r.distance_join(audit,meta,cams,pairs,events)
        self.assertTrue(join(entries)['synchronized_seat'])
        for i in range(4):
            with self.assertRaises(ValueError):join(entries[:i]+entries[i+1:])
        entries[-1]['sourceQpc']+=1
        with self.assertRaises(ValueError):join(entries)

    def test_seat_hud_exact_clock(self):
        text=('AC TEST seat HUD requested armMs=6000\n'
              'AC TEST seat HUD armed core=300 elapsed=6015 qualified=120\n'
              'AC TEST seat HUD sample core=301 elapsed=6047 source=300 qpc=5030 accepted=1\n')
        cams={120:dict(ms=2400,qpc=900),300:dict(ms=6015,qpc=5000),301:dict(ms=6047,qpc=5030)}
        entries={i:dict(frame=i,source=i-1,**cams[i]) for i in (300,301)}
        events={i:dict(arm=1,read=1) for i in entries}
        def join(log):
            return r.hud_join(r.hud_events(log),301,5030,cams,entries,events)
        self.assertFalse(join('')['synchronized_seat'])
        self.assertTrue(join(text)['synchronized_seat'])
        for bad in [text+text, text.splitlines()[0], text.replace('accepted=1','accepted=0'),
                    text.replace('armMs=6000','armMs=5900'),text.replace('qpc=5030','qpc=5031'),
                    text.replace('core=301','core=302'),text.replace('source=300','source=299'),
                    text.replace('qualified=120','qualified=119'),text.replace('6047','6048')]:
            with self.assertRaises(ValueError):join(bad)
        entries[301]['source']=299
        with self.assertRaises(ValueError):join(text)
        entries[301]['source']=300
        del entries[300]
        with self.assertRaises(ValueError):join(text)
    def test_ground_range(self):
        s=((0,7.260576,.323),(-1,0,0),(0,1,0),(0,0,-1))
        self.assertTrue(r.ground(s))
        self.assertFalse(r.ground(((75,7.260576,.323),*s[1:])))
        self.assertFalse(r.ground((s[0],s[1],s[2],s[2])))
    def test_log(self):
        text=('seq AC TEST moving seat frame=101 elapsed=4040 from=100 next=0 readAtSeat=1\n'
              'AC TEST strafe trial elapsed=5000 consumed=-1 pads=1 eligible=0 valid=0 spawn=1')
        events,pulses=r.logs(text,True)
        self.assertEqual(events[101]['src'],100)
        self.assertEqual(pulses[0]['mask'],-1)
        for bad in (text+chr(10)+text,text.replace('moving','static'),text.replace('next=0','next=2')):
            with self.assertRaises(ValueError):r.logs(bad,True)
    def test_strict_profile(self):
        v=dict(candidateSameFrame=1,intervalValid=1,flatValid=1,coreFrame=2,intervalId=1,
               switches=0,reads=1,writes=1,writeQpc=21,readQpc=22,qpc=25,
               clean=0,order='ambiguous',unmatchedWrites=8,writeOrder=9,readOrder=10)
        p=dict(coreFrame=1,intervalId=0,poseEndQpc=20)
        self.assertTrue(r.allowed(v,p))
        for fld,val in [('candidateSameFrame',0),('intervalValid',0),('switches',1),('reads',2),
                        ('writeQpc',20),('readQpc',25),('unmatchedWrites',9),('readOrder',9)]:
            self.assertFalse(r.allowed(v|{fld:val},p))
        self.assertEqual(r.runs([1,2,4,5,9]),[[1,2],[4,5],[9,9]])
    def test_generation_or_unpaired(self):
        events={99:dict(ms=4100,arm=1),100:dict(src=99,read=1,ms=4120)}
        views={k:dict(ok=True) for k in events}
        actors={k:{m:dict(generation=1,ticket=3) for m in ('8070','1010')} for k in events}
        def check():return r.reason(100,events[100],events,events,views,{99:1},actors)
        self.assertIsNone(check())
        actors[100]['1010']['ticket']=4
        self.assertIn('ticket',check())
        del actors[100]['1010']
        self.assertIn('incomplete',check())

    def test_interrupted_trial(self):
        from test_ac_test_timing_join import Timing
        data=Timing()
        data.setUp()
        self.addCleanup(data.doCleanups)
        folder=data.folder
        fields=[p+c for p in 'pruf' for c in 'xyz']
        rows=[]
        for i,c in enumerate(data.camera):
            c['ms']=(0,6000,6020,6040,6060)[i]
            seat=[i*.01,7.260576,.323,-1,0,0,0,1,0,0,0,-1]
            if i>=2:
                c.update(dict(zip(fields,[(i-1)*.01,*seat[1:]])))
            if i>=1:
                rows.append(dict(frame=i+30,qpc=c['qpc'],model=8070,ownerKnown=0,
                                 valid=1,xrTime=0,unitsPerMetre=1,refFrame=i+29,
                                 refQpc=data.camera[i-1]['qpc'],**dict(zip(fields,seat))))
        data.target_views()
        def save():
            with (folder/'seat-probe.tsv').open('w',newline='',encoding='ascii') as stream:
                writer=csv.DictWriter(stream,fieldnames=rows[0].keys(),delimiter='\t')
                writer.writeheader()
                writer.writerows(rows)
        save()
        (folder/'manual-window.tsv').write_text('\t'.join(r.j.WINDOW)+'\n0\t0\t30000\t100\t30100\t1\t37\n')
        (folder/'AC6VR.log').write_text(
            'AC TEST moving seat frame=31 elapsed=6000 from=0 next=1 readAtSeat=0\n'
            'AC TEST moving seat frame=32 elapsed=6020 from=31 next=1 readAtSeat=1\n'
            'AC TEST moving seat frame=33 elapsed=6040 from=32 next=1 readAtSeat=1\n')
        report,samples=r.analyze(folder)
        self.assertEqual(report['verified_runs'],[[32,33]])
        self.assertEqual(report['arms_without_logged_write'][0]['frame'],33)
        self.assertEqual(report['hud']['status'],'no_layer')
        self.assertEqual(samples[0]['sourceQpc'],data.camera[1]['qpc'])
        rows[1]['px']=0
        save()
        report,samples=r.analyze(folder)
        self.assertEqual(report['verified_runs'],[[32,32]])
        self.assertIn(33,report['rejected'])

if __name__=='__main__':unittest.main()

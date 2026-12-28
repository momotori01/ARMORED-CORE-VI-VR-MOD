"""Synthetic numerical coverage only. No live process or graphics devices."""
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import core_visibility_audit as v


class Coverage(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path=Path(tmp.name)
        self.rows={name:[] for name in ('core-copy.csv','core-bounds.csv','core-actors-b5.tsv',
            'core-actor-timing.tsv','core-actors.tsv','core-draw.csv','core-visibility.tsv','manual-camera.tsv')}
        (self.path/'core-visibility.tsv').touch()
        for f in range(10,14):
            pair=f in (10,13)
            self.rows['manual-camera.tsv'].append(dict(coreFrame=f,ms=f*20))
            for m,g in ((8070,61),(1010,83)):
                if m==1010 and not pair:continue
                item=dict(coreFrame=f,sample=f,model=m,generation=g,ticket=g+1,paired=str(int(pair)))
                self.rows['core-actors-b5.tsv'].append(dict(item,slot='4',hypothesisOnly='1',ownerKnown='0'))
                self.rows['core-actor-timing.tsv'].append(dict(item,valid='1'))
                self.rows['core-actors.tsv'].append(dict(item,lod='full',valid=item['paired'],ownerKnown='0',
                                                        main='1',other='0',gbuffer='1'))
                key=dict(frame=f,sample=f,list=7,draw=m)
                self.rows['core-draw.csv'].append(dict(key,truncated='0',vb=str(g),ib=str(g),ib_offset='0',
                    index_size='2',vertex_offset='0',instance_count='1',first_instance='0',
                    vb_offset=303728 if m==8070 else 100880,stride=44,first_index=0,index_count=82758 if m==8070 else 26646))
                self.rows['core-visibility.tsv'].append(dict(key,generation=str(g),modelHint=str(m),part=0,
                    ownerKnown='0',suppressed='0',uploadLinked='0'))
        self.replay=io.StringIO()

    def audit(self,diagnose=True):
        with patch.object(v,'table',lambda _,name:self.rows[name]),patch.object(
                v.ac_test_actors,'uploads',return_value={61:(8070,1,1),83:(1010,2,2)}):
            return v.audit(self.path,self.replay,diagnose)

    def test_strict_remains_strict(self):
        with self.assertRaisesRegex(ValueError,'unexpected actor evidence'):
            self.audit(False)

    def test_missing_frames_do_not_enter_replay_or_counts(self):
        report=self.audit()
        self.assertFalse(report['ownerKnown'] or report['suppressed'])
        self.assertEqual((report['actorFrames'],report['frames'],report['bodyDraws'],report['controlDraws']),
                         (2,2,2,2))
        self.assertEqual(len(self.replay.getvalue().splitlines()),4)
        self.assertEqual(report['visibility']['excludedMissing1010'],2)
        cover=report['coverage']
        self.assertEqual(cover['excludedDrawFrames'],[11,12])
        self.assertEqual(cover['intervals'][1],
            dict(start=11,end=12,frames=2,startMs=220,endMs=240,status='missing1010'))

    def test_inconsistent_sources_refused(self):
        for file,key,value in [('core-actors-b5.tsv','paired','1'),('core-actors-b5.tsv','ownerKnown','1'),
                ('core-actors-b5.tsv','hypothesisOnly','0'),('core-actor-timing.tsv','generation',62),
                ('core-actor-timing.tsv','ticket',8),('core-actors.tsv','valid','1'),
                ('core-visibility.tsv','modelHint','1010'),('core-visibility.tsv','suppressed','1'),
                ('core-draw.csv','truncated','1')]:
            with self.subTest(file=file,key=key),patch.dict(self.rows[file][2],{key:value}),self.assertRaises(ValueError):
                self.audit()
        for name in ('core-actor-timing.tsv','core-actors.tsv','manual-camera.tsv'):
            with self.subTest(missing=name),patch.dict(self.rows,{name:[]}),self.assertRaises(ValueError):
                self.audit()

    def test_incomplete_hud_is_diagnostic_only(self):
        path=self.path/'hud-passes-11.tsv'
        path.write_text('# coreFrame=11 rows=1 dropped=0\n'
            'kind\tvb0\tib\tibOffset\tindexSize\tinstances\tbase\tfirstInstance\toff0\tstride0\tfirst\tcount\trt\tdsv\tw\th\tfmt\trtCount\tvs\n'
            'indexed\t61\t61\t0\t2\t1\t0\t0\t303728\t44\t0\t82758\t1\t2\t1920\t1080\t28\t1\tx_Gbuf_Skin@\n')
        report=self.audit()
        self.assertEqual(report['coverage']['excludedHudFrames'],[11])
        self.assertEqual(len(self.replay.getvalue().splitlines()),4)
        with self.assertRaisesRegex(ValueError,'missing model'):v.hud(path,{},io.StringIO())
        path.write_text(path.read_text().replace('303728','100880').replace('82758','26646'))
        with self.assertRaisesRegex(ValueError,'contradicts'):self.audit()


if __name__=='__main__':
    unittest.main()

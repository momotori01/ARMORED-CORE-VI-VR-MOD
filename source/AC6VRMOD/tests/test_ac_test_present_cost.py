"""Synthetic local timestamps. No game, rendering, desktop or external logs."""
from contextlib import redirect_stderr,redirect_stdout
import csv
import io
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_present_cost as cost


class Cost(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)
        self.d=self.root/'case'
        self.d.mkdir()
        self.a=[9861,5063,5,0,1000,1000,1001,1003,1005,1006,1010,1012,1013,1014,1015,1016,1017,1018,1020]
        self.b=[9862,5266,0,0,1000,1188,0,1203,1208,1210,1211,1212,1213,1214,1215,1216,1217,1218,1220]

    def table(self,name,fields,*rows):
        with (self.d/name).open('w',encoding='ascii',newline='') as f:
            w=csv.writer(f,delimiter='\t')
            w.writerows([fields.split() if isinstance(fields,str) else fields,*rows])

    def record(self):
        self.table('present-cost.tsv',cost.header,self.a,self.b)
        return cost.read(self.d/'present-cost.tsv')

    def test_split(self):
        self.record()
        rows,_,out=cost.profile(self.d)
        x=out['over100Tick'][0]
        self.assertEqual(x['clockGap'],203)
        self.assertEqual(x['tickGap'],203)
        self.assertEqual([x[k] for k in ('afterClock','unobserved','nextBeforeClock')],[15,168,20])
        self.assertEqual(rows[1]['entry->deltaService'],15)
        self.assertNotIn('entry->deltaPoll',rows[1])
        self.assertNotIn('nextPulseMs',rows[1])
        self.assertEqual(rows[0]['nextPulseMs'],200)

    def test_disjoint(self):
        for i,v in ((0,9863),(5,1010)):
            old=self.b[i]
            self.b[i]=v
            rows,out=cost.analyze(self.record())
            self.assertTrue(out['invalidJoins'])
            self.assertFalse(out['longest'])
            self.assertNotIn('nextTickMs',rows[0])
            self.b[i]=old

    def test_invalid(self):
        for i,v in ((0,9861),(4,2000),(8,0),(12,100),(1,-1)):
            old=self.b[i]
            self.b[i]=v
            with self.assertRaises(ValueError):
                self.record()
            self.b[i]=old
        self.record()
        (self.d/'present-cost.partial').touch()
        with self.assertRaises(ValueError):
            cost.profile(self.d)

    def test_session_binding(self):
        self.record()
        f=self.d/'AC6VR.log'
        f.write_text('AC TEST directory created: unknown\n',encoding='ascii')
        with self.assertRaisesRegex(ValueError,'session'):
            cost.profile(self.d)
        f.write_text('AC TEST directory created: case\nAC TEST seat HUD sample core=9861 elapsed=5063 source=9860 qpc=8 accepted=1\n',encoding='ascii')
        with self.assertRaisesRegex(ValueError,'HUD'):
            cost.profile(self.d)

    def test_missing_neutral(self):
        data=self.record()
        record='Garage strafe qpc phase=1 direction=-1 begin=1030 end=1030 neutral=0 hz=1000'
        edges=cost.pulse_edges(record,data)
        self.assertEqual(edges[0]['hudOffsetMs'],10)
        self.assertEqual(edges[2]['missing'],'unrecorded')
        with self.assertRaises(ValueError):
            cost.pulse_edges(record.replace('hz=1000','hz=100'),data)

    def test_stale_boundary(self):
        data=self.record()
        denied='Garage strafe denied reason=poll-stale check=poll\n'
        line='Garage stale boundary frame=9861 updated=1015 begin=1132 checked=1134 closed=1135 hz=1000\n'
        self.assertIsNone(cost.stale_boundary(denied,data))
        result=cost.stale_boundary(denied+line,data)
        self.assertEqual((result['untilPollMs'],result['guardMs'],result['finalCheckMs'],
                          result['stopToNextEntryMs']),(117,2,1,53))
        self.assertIn('missing',cost.stale_boundary(denied+line,data[:1]))
        for bad in (line,denied+line+line,denied+line.replace('1015','1017'),
                    denied+line.replace('1134','1130'),denied+line.replace('1135','1230'),
                    denied+line.replace('1000','999'),denied+line.replace('1135','bad')):
            with self.assertRaises(ValueError):
                cost.stale_boundary(bad,data)

    def test_legacy(self):
        self.table('manual-camera.tsv','coreFrame qpc ms',[9861,1000,5063],[9862,1205,5266])
        self.table('view-timing.tsv','coreFrame qpc poseEndQpc frequency',[9861,1000,1006,1000],[9862,1205,1211,1000])
        rows,_,out=cost.profile(self.d,legacy=True)
        self.assertEqual(out['over100Tick'][0]['tickGap'],203)
        self.assertEqual(rows[0]['poseEndToNextEntryMs'],199)
        self.assertNotIn('nextPulseMs',rows[0])
        self.record()
        with self.assertRaises(ValueError):
            cost.profile(self.d,legacy=True)

    def test_preview_ticket(self):
        data=self.record()
        self.table('menu-origin.tsv','coreFrame clockMs',[9682,100000])
        for qpc in (1000,1010):
            self.table('manual-frames.tsv','coreFrame frame ms qpc image clockMs ticket',
                       [9861,179,5063,qpc,5,105063,105063])
            if qpc==1000:
                result=cost.previews(self.d,data)[0]
                self.assertEqual(result['candidates'],[9861])
                self.assertEqual(result['previewTickMs'],4)
            else:
                with self.assertRaises(ValueError):
                    cost.previews(self.d,data)

    def test_matching_bridge_only(self):
        data=self.record()
        self.table('view-timing.tsv','coreFrame qpc frequency writeQpc readQpc order',[9862,1188,1000,1185,1186,'ambiguous'])
        self.table('pose-receipt.tsv','coreFrame frequency seatSerial seatGeneration seatQpc finalSeatMatch',
                   [9862,1000,6,2,1182,1])
        self.table('core-actor-timing.tsv','coreFrame model qpcFrequency generation ticket submission b4BindQpc b5BindQpc submitQpc valid',
                   [9862,8070,1000,2,3,6,1178,1178,1180,1])
        for root,ticket in ((1183,3),(0,3),(1183,5)):
            self.table('pose-access.tsv','coreFrame writeQpc visits rootSubmit rootGeneration rootTicket rootReadQpc rootEqual',
                       [9862,1185,1,6,2,ticket,root,1])
            row=cost.bridge(self.d,data)[0]
            if root and ticket==3:
                self.assertEqual(row['hud->bind'],158)
                self.assertEqual(row['cameraOrder'],'ambiguous')
            else:
                self.assertIn('missing',row)
                self.assertNotIn('hud->bind',row)

    def test_report_never_overwrites(self):
        self.record()
        output=self.root/'report'
        args=[str(self.d),'--out',str(output)]
        with redirect_stdout(io.StringIO()),redirect_stderr(io.StringIO()):
            self.assertEqual(cost.main(args),0)
            self.assertEqual(cost.main(args),1)
            self.assertEqual(cost.main([str(self.d),'--out',str(self.d/'case')]),1)
        self.assertEqual(len(list(self.d.iterdir())),1)
        self.assertTrue((output/'summary.json').exists())


if __name__=='__main__':
    unittest.main()

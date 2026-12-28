"""Synthetic observations and optional completed archives. Never issue a request."""
from pathlib import Path
import io
import os
import sys
import unittest
from unittest.mock import Mock, patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import garage_selection_review as review


def fixture(x, top, length=48):
    rgb = np.zeros((1080, 1920, 3), np.uint8)
    rgb[top:top+length, x:x+2] = 180
    rgb[top:top+length, x+23:x+353] = 112
    return rgb


def item(number, label, step, result='none', ms=None):
    t = review.stock.Ticket(number, 100+number, ms or 3000*number, review.stock.STAGES[step])
    event = dict(number=number, frame=t.frame, stage=review.LOG_STAGES[step], result=result)
    if result == 'accepted':
        event['next_stage'] = review.LOG_STAGES[step+1]
    return t, event, dict(candidate=label)


class Positions(unittest.TestCase):
    def test_four_rows_and_static_cap(self):
        for x, y, label in [(90,133,'design'), (90,513,'operation'),
                            (483,133,'mission'), (483,323,'test')]:
            frame = fixture(x, y)
            frame[127:129, x:x+2] = 230
            sample = review.observe(frame)
            self.assertEqual(sample['candidate'], label)
            self.assertIn(y, [guide['top'] for guide in sample['rails']])

    def test_ambiguous_or_damaged(self):
        for frame in [fixture(90,133,47), fixture(90,133,49), fixture(90,134),
                      fixture(90,450), fixture(90,133) | fixture(483,323),
                      fixture(90,133) | fixture(90,513), fixture(483,513)]:
            self.assertIsNone(review.observe(frame)['candidate'])
        for x in (90, 483):
            for off in (0, 1, 24, 350):
                frame = fixture(x, 133)
                frame[:, x+off] = 0
                self.assertIsNone(review.observe(frame)['candidate'])
        with self.assertRaises(ValueError):
            review.observe(np.zeros((720,1280,3),np.uint8))

    def test_dialog_two_sides(self):
        frame = np.zeros((1080,1920,3),np.uint8)
        for left, right, expected in [(0,0,None),(0,190,'no'),(190,0,'yes'),(190,190,None)]:
            frame[570:618,605:937] = left
            frame[570:618,985:1316] = right
            self.assertEqual(review.observe(frame)['candidate'], expected)
        frame[:] = 40
        frame[570:618,605:937] = 190
        self.assertIsNone(review.observe(frame)['candidate'])


class Timeline(unittest.TestCase):
    def test_order_and_boundary(self):
        items = []
        for step, label in enumerate(review.LABELS):
            items.extend([item(2*step+1,label,step), item(2*step+2,label,step,'accepted')])
        items.extend([item(13,None,6), item(14,'design',0)])
        r = review.timeline(items)
        self.assertEqual(r['stable_at'], [2,4,6,8,10,12])
        self.assertEqual(r['accepted_at'], r['stable_at'])
        self.assertTrue(r['boundary_seen'])
        self.assertEqual([e['image'] for e in r['transitions']], [3,5,7,9,11,13])
        self.assertEqual(len(r['observations']), 13)

    def test_no_completion_by_inference(self):
        seq = [item(1,'design',0), item(2,'design',0,'rejected'),
               item(3,'design',0), item(4,None,0), item(5,'operation',0),
               item(6,'design',0,'accepted')]
        r = review.timeline(seq)
        self.assertEqual(r['stable_at'], [2])
        self.assertEqual(r['rejected_at'], [2])
        self.assertEqual(r['accepted_without_pair'], [6])
        self.assertEqual(r['unresolved_at'], [4,5])
        self.assertEqual(r['observations'][4]['reason'], 'route-mismatch')
        self.assertFalse(r['boundary_seen'])

    def test_interval_and_recapture(self):
        for dt in [1199,1200,12000,12001]:
            r = review.timeline([item(1,'design',0),item(2,'design',0,ms=3000+dt),
                                 item(3,'design',0,ms=4500+dt)])
            self.assertEqual(r['stable_at'], [2,3] if 1200 <= dt <= 12000 else [3])

    def test_no_splicing(self):
        first = item(1,'design',0)
        for second in [item(3,'design',0),item(2,'design',0,ms=3000),item(2,'mission',2)]:
            with self.assertRaises(ValueError):
                review.timeline([first,second])
        t, event, sample = item(2,'design',0,'accepted')
        for bad in [dict(event,frame=101),dict(event,stage=1),dict(event,next_stage=2)]:
            with self.assertRaises(ValueError):
                review.timeline([first,(t,bad,sample)])

    def test_observe_without_selection_metadata(self):
        # The screenshot can disagree with both log and ticket. Never
        # overwrite that measurement with the expected stage.
        first = item(1,'design',0)
        t, event, _ = item(2,'design',0,'accepted')
        sample = review.observe(fixture(90,513))
        report = review.timeline([first,(t,event,sample)])
        self.assertEqual(report['observations'][1]['candidate'], 'operation')
        self.assertEqual(report['unresolved_at'], [2])
        self.assertEqual(report['accepted_without_pair'], [2])
        self.assertFalse(report['stable_at'])


class Archive(unittest.TestCase):
    folder = Path('ac-test-20261222-053013-53260')
    log = ('AC TEST directory created: ac-test-20261222-053013-53260\n'
           'AC TEST OPERATION route, reviewed keyboard steps only\n'
           'Inspection 1 ready frame=4737 stage=0\n'
           'Garage command candidate image=2 frame=4761 present=4761 qpc=237446177344 frequency=10000000 rows=4\n'
           'Inspection 2 ready frame=4761 stage=0\n'
           'Inspection accepted one step on frame 4761 stage=0\n'
           'Inspection closed after 2 images\n')

    def test_closed_log(self):
        self.assertEqual(review.records(self.folder,self.log)[1]['result'], 'accepted')
        for a,b in [('53260','53261'), ('after 2','after 3'), ('closed','unclosed'),
                    ('on frame 4761','on frame 4737'), ('Inspection 2','Inspection 1'),
                    ('Inspection closed','Inspection accepted one step on frame 4761 stage=0\nInspection closed')]:
            with self.assertRaises(ValueError):
                review.records(self.folder,self.log.replace(a,b))

    def test_hud_chain(self):
        fields = review.garage.hud.HEADER + review.garage.hud.EXTRA
        def row(rt, fmt, shader='', inputs=''):
            values = dict(rt=rt, fmt=fmt, list=rt, ordinal=1, back=int(rt==4), kind='draw',
                          w=1920,h=1080,rtCount=1,ps=shader,boundPixelSRVs=inputs)
            return '\t'.join(str(values.get(k,'')) for k in fields)+'\n'
        data = ('# garage=2\tcoreFrame=4761\tqpc=237446177344\tfrequency=10000000\tpresent=4761'
                '\trows=4\tdropped=0\tback=4\n' + '\t'.join(fields)+'\n' +
                row(1,24,'ToneMap_PostOETFPS.ppo.pdb') + row(2,28) +
                row(3,28,inputs='1.0:t0.0=2:1920x1080:28') +
                row(4,24,'GXSimple_BlendUI_SDR2SDR_F.ppo.pdb',
                    '1.0:t0.0=1:1920x1080:24;1.1:t1.0=3:1920x1080:28'))
        def load(text, log=self.log):
            stream = Mock()
            stream.open.return_value = io.StringIO(text)
            with patch.object(Path,'glob',return_value=[self.folder/'garage-hud-4761.tsv']), \
                 patch.object(review.garage,'regular',return_value=stream):
                return review.hud_record(self.folder,log,4761)
        self.assertEqual(load(data)['ui_writers'],1)
        for a,b in [('garage=2','matched=1'),('dropped=0','dropped=1'),('4761','4762'),
                    ('qpc=237','qpc=236'),('frequency=100','frequency=101'),('rows=4','rows=5'),
                    ('t1.0=3','t1.0=9'),('GXSimple_BlendUI','other')]:
            with self.assertRaises(ValueError):
                load(data.replace(a,b))
        with self.assertRaises(ValueError):
            load(data, self.log.replace('Inspection 2 ready','missing'))

    @unittest.skipUnless(os.environ.get('AC6_MENU_ARCHIVE'), 'optional archived AC TEST recordings')
    def test_real_archives(self):
        root = Path(os.environ['AC6_MENU_ARCHIVE'])
        for pid in [62924,60328,57800,54184,49168,37464,53260]:
            folder, = root.glob(f'ac-test-*-{pid}')
            with self.subTest(pid=pid):
                r = review.review(folder)
                self.assertEqual(r['hud']['ui_writers'],79)
                self.assertEqual(r['hud']['frame'],r['observations'][1]['frame'])
                self.assertEqual(r['hud']['observed_selection'],'design')
                self.assertTrue(r['hud']['stable_pair'])
                self.assertEqual(r['unresolved_at'],[])
                self.assertEqual(r['stable_at'],[2,4,6,8,10,12])
                self.assertEqual(r['accepted_without_pair'],[])
                self.assertEqual(r['rejected_at'],[12] if pid==62924 else [])
                self.assertEqual(r['boundary_seen'],pid!=62924)
                self.assertEqual([r['observations'][i]['candidate'] for i in range(0,12,2)],
                                 list(review.LABELS))


if __name__ == '__main__':
    unittest.main()

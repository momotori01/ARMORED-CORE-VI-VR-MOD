"""CPU-only observations. No application, device, IPC or key events."""
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import garage_position_review as g


def frame(after):
    cy=536.8 if after else 157
    points=[[91,cy,.000045,.000747],[98,cy-38.55,422,78.05],
            [312,cy+.475,.0061,.00095],[277.5,cy+.5,.00525,.00095],
            [153,cy-14,.05,.05],[92,750,.05,.05]]
    counts=[30,6,6,30,54 if after else 48,432 if after else 366]
    return dict(candidates=[dict(cb_bytes=g.SIZES[i],count=counts[i],ui=40+i,
                 command=(13,i+1),origin_scale_by_offset={g.OFFSETS[i]:point})
                 for i,point in enumerate(points)])


def image(after):
    im=np.zeros((1080,1920,3),np.uint8)
    y=513 if after else 133
    im[y:y+48,90:92]=181
    im[y:y+48,113:443]=94
    for n in range(9 if after else 8):
        x=154+n*18
        im[y+17:y+32,x:x+10]=220
    im[754:770,94:(679 if after else 470)]=230
    return im


class Position(unittest.TestCase):
    def test_command_only(self):
        first=g.geometry(frame(False))
        last=g.geometry(frame(True))
        self.assertEqual(g.pair(first,last),[379.8]*5+[0])
        self.assertEqual(first['row'],'design')
        self.assertEqual(last['row'],'operation')
        with self.assertRaises(ValueError):
            g.pair(first,first)

    def test_missing_or_wrong_slot(self):
        for i in range(6):
            bad=frame(True)
            point=bad['candidates'][i]['origin_scale_by_offset']
            point[g.OFFSETS[i]+64]=point.pop(g.OFFSETS[i])
            with self.assertRaises(ValueError):
                g.geometry(bad)

    def test_reject_distorted(self):
        for i,key,change in [(0,1,10),(1,0,2),(2,1,.5),(3,1,.25),(4,1,5),(5,1,380),
                             (0,2,1),(1,2,float('nan'))]:
            bad=frame(True)
            bad['candidates'][i]['origin_scale_by_offset'][g.OFFSETS[i]][key]+=change
            with self.subTest(i=i,key=key):
                with self.assertRaises(ValueError):
                    g.pair(g.geometry(frame(False)),g.geometry(bad))

    def test_independent_pixels(self):
        for after in (True,False):
            metrics=g.picture(image(after))
            self.assertEqual(metrics['runs'],9 if after else 8)
            g.align(g.geometry(frame(after)),metrics)
            with self.assertRaises(ValueError):
                g.align(g.geometry(frame(not after)),metrics)
        shifted=image(True)
        shifted[513:561,100:102]=190
        with self.assertRaisesRegex(ValueError,'guide'):
            g.picture(shifted)
        with self.assertRaises(ValueError):
            g.picture(image(True)[:800])

    @unittest.skipUnless(os.environ.get('AC6_POSITION_ARCHIVE'),'optional PID 36356 archive')
    def test_recorded(self):
        root=Path(os.environ['AC6_POSITION_ARCHIVE'])
        report=g.review(root)
        self.assertEqual(report['first']['positions'],[48,49,50,51,52,19])
        self.assertEqual(report['last']['positions'],[45,46,47,48,49,19])
        self.assertEqual(report['guide_delta_y'],380)
        self.assertFalse(report['input_authorized'])
        self.assertLess(max(abs(delta-379.8) for delta in report['delta_y'][:5]),.001)
        self.assertEqual(report['delta_y'][5],0)
        self.assertTrue(report['coop_layout']['neighbor_alignment'])
        self.assertFalse(report['coop_layout']['gap_has_ink'])
        self.assertAlmostEqual(report['coop_layout']['interpolated_center'][1],474,places=3)
        samples=[s for s in report['samples'] if s['same_present']]
        self.assertEqual([s['frame'] for s in samples],[4941,5001])
        self.assertTrue(all(s['guide_max_error']<.21 and s['band_max_error']<.22 for s in samples))
        self.assertEqual([s['pixels']['description'][2] for s in samples],[470,679])
        original=g.menu.stock.read_image
        def replace(path):
            return original(root/'inspect-002.ppm' if path.name=='inspect-004.ppm' else path)
        with patch.object(g.menu.stock,'read_image',side_effect=replace):
            with self.assertRaisesRegex(ValueError,'disagrees'):
                g.review(root)


if __name__=='__main__':
    unittest.main()

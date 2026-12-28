"""Synthetic timing and motion discrimination checks. No graphics or input."""
from pathlib import Path
import sys
import math
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_camera_separation as s


def camera(x):
    return [1,0,0,0,1,0,0,0,1,x,0,0,2*math.atan(.5)]


class Motion(unittest.TestCase):
    def test_parallax_and_depth(self):
        cams=[camera(x) for x in (-.5,0,.5)]
        near=s.distance_sets(cams,[[0,0,180],[.05,0,180]])
        far=s.distance_sets(cams,[[0,0,270],[.05,0,270]])
        self.assertAlmostEqual(near["min_gap"],2.7)
        self.assertTrue(near["separates"])
        self.assertAlmostEqual(far["min_gap"],1.8)
        self.assertFalse(far["separates"])

    def test_return_to_previous(self):
        r=s.distance_sets([camera(0),camera(1),camera(0)],[[0,0,180]])
        self.assertGreater(r["previous"],s.MARGIN)
        self.assertFalse(r["separates"])

    def test_clip(self):
        for point in ([0,0,-2],[90,0,2]):
            self.assertIsNone(s.distance_sets([camera(0)]*3,[point]))
        with self.assertRaises(ValueError):
            s.disjoint([[0,0]],[[0,math.nan]])


class Timers(unittest.TestCase):
    def setUp(self):
        self.rows={i:dict(qpc=100+i,ms=5820+30*i,pose=camera(.48*i)) for i in range(1,8)}

    def test_one_present_early(self):
        self.assertEqual(s.timed(self.rows,5900),4)
        self.assertAlmostEqual(s.baseline(self.rows,4),.48)
        self.assertIsNone(s.timed(self.rows,8300))

    def test_reject_gap(self):
        del self.rows[3]
        self.assertIsNone(s.timed(self.rows,5900))
        self.assertIsNone(s.baseline(self.rows,4))

    def test_reject_clock(self):
        for key,value in (("qpc",100),("ms",6100)):
            bad={**self.rows,4:dict(self.rows[4],**{key:value})}
            self.assertIsNone(s.timed(bad,5900))
            self.assertIsNone(s.baseline(bad,4))

    def test_timer_bounds(self):
        for target in (3999,8900):
            with self.assertRaises(ValueError):
                s.timed(self.rows,target)


if __name__=="__main__":
    unittest.main()

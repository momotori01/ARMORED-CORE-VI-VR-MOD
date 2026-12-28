"""Offline HUD ray geometry. No game, HMD, recorded user assets or fixed offsets."""
import math
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_native_ray as r

cam=(0,0,-1, 0,1,0, 1,0,0, 3,7,9, 2*math.atan(.5))
# +Z forward, translated from optical center only for the synthetic draw.
lens=(1.125,0,0,0, 0,2,0,0, 0,0,0,1, 0,0,1,0)


class NativeRay(unittest.TestCase):
    def test_unrelated_baselines_do_not_hide_distance_mode(self):
        with TemporaryDirectory() as temp:
            folder=Path(temp)/"sample"
            folder.mkdir()
            with patch.dict(r.marker.HUD,audit=lambda d:dict(mode="distance",status="verified")), \
                    self.assertRaisesRegex(ValueError,"distance HUD"):
                r.audit(folder)
            with patch.object(r.marker,"inspect",return_value={}), \
                    self.assertRaisesRegex(ValueError,"requires both sibling"):
                r.audit(folder)

    def test_rotated_camera(self):
        for xy in ([960,540],[38.5,99.5],[1190,920]):
            bias=[-.25,1/6]
            ray=r.unproject(cam,xy,bias,42)
            self.assertAlmostEqual(math.hypot(*ray["direction"]),1)
            self.assertAlmostEqual(ray["point"][0],45)
            p=r.predict(cam,ray["point"],xy,bias)
            self.assertLess(p["hypothetical_error_px"],1.e-9)
            self.assertGreater(p["error_px"],.2)
            self.assertAlmostEqual(math.dist(cam[9:12],ray["point"]),ray["range_units"])

    def test_bad_depth(self):
        for d in (-1.,0.,float("nan"),float("inf")):
            with self.assertRaises(ValueError):
                r.unproject(cam,[960,540],[0,0],d)
        with self.assertRaises(ValueError):
            r.draw_pixel(lens,[0,0,-2])
        self.assertEqual(r.predict(cam,[1,2,3],[960,540],None)["status"],"behind")

    def test_parallax(self):
        c=(1,0,0,0,1,0,0,0,1,2,0,0,2*math.atan(.5))
        case=r.transfer(c,[960,540],[0,0,100],lens,[0,0])["centered"]
        self.assertAlmostEqual(case["scene_xy"][0],981.6)
        low,high=case["sensitivity_xy"]
        self.assertGreater(low[0],case["scene_xy"][0])
        self.assertLess(high[0],case["scene_xy"][0])

    def test_no_stale_source(self):
        rows={k:dict(coreFrame=k,source=k-1,sourceQpc=10*k-10,qpc=10*k,intervalId=k,
                     frequency=1000,writeQpc=10*k-5,readQpc=10*k-3) for k in (5,6,7)}
        report=dict(measurement=6,target=True,rejected={})
        self.assertEqual(len(r.adjacent(rows,6,report,60)),3)
        for key in ("source","sourceQpc","qpc","intervalId","frequency","writeQpc","readQpc"):
            bad={**rows,6:dict(rows[6],**{key:0})}
            with self.assertRaises(ValueError):
                r.adjacent(bad,6,report,60)
        with self.assertRaises(ValueError):
            r.adjacent(rows,6,dict(report,rejected={5:"missing original"}),60)

    def test_no_self_fit(self):
        sample=dict(session="s",seat=True)
        with self.assertRaises(ValueError):
            r.held_out(sample,dict(sample,seat=False),"b4")
        with self.assertRaises(ValueError):
            r.held_out(sample,dict(sample,session="t"),"b4")

    def test_reject_camera_mismatch(self):
        with self.assertRaises(ValueError):
            r.draw_matrix(dict(frame=dict(clocks=dict(coreFrame=3,qpc=5))),dict(frame=3,qpc=6))


if __name__=="__main__":
    unittest.main()

"""Regression against local recordings. No new capture or game access."""
import math
from pathlib import Path
import runpy
import sys
import unittest

T=runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools/ac_test_seat_displacement.py"))
ROOT=None


class Displacement(unittest.TestCase):
    def test_model_sensitivity(self):
        cam=[1,0,0,0,1,0,0,0,1,0,0,0,math.pi/2]
        data={"models":{"b4":{"world":[0,0,135]},"b5":{"world":[0,0,135]}}}
        marker={"marker":[960,540]}
        same=T["discrimination"](data,cam,marker)
        self.assertEqual(same["max_separation_px"],0)
        self.assertAlmostEqual(same["lateral_m_for_8px_at_fixed_orientation"],2)
        cam[9]=2
        moved=T["discrimination"](data,cam,marker)
        self.assertAlmostEqual(moved["max_separation_px"],8)

    def test_no_reuse(self):
        with self.assertRaises(ValueError):
            T["evaluate"]({"session":"x"},{"session":"x"},None)


class Recordings(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if ROOT is None:
            raise unittest.SkipTest("provide local addons directory")
        cls.data=T["analyze"](ROOT)

    def test_real_transfer(self):
        r=self.data
        self.assertEqual([x["frame"] for x in r["frames"]],[10022,9458,9856])
        self.assertEqual(r["screen_center_px"],8.5)
        a,b,c=r["frames"]
        for key in ("dot","ticks"):
            self.assertEqual(a["components"][key],c["components"][key])
        self.assertNotEqual(a["components"]["outer"],c["components"]["outer"])
        for entry in r["predictions"].values():
            self.assertLessEqual(entry["fixed_hud_px"],.5)
            self.assertLess(entry["fixed_vs_prior_camera"]["max_separation_px"],.11)
            for candidate in entry["models"].values():
                self.assertTrue(15.96<candidate["seat_error"]<16.07)
                self.assertLess(candidate["before_error"],.51)
        self.assertFalse(r["identity_proven"] or r["screen_anchor_proven"] or r["applied_to_game"])

    def test_clock_and_actor(self):
        t=self.data["transition"]
        self.assertEqual((t["native_frame"],t["first_seated"],t["confirmed"]),(9831,9832,25))
        self.assertAlmostEqual(t["distance"],27.40782,4)
        self.assertEqual(self.data["actor_motion"]["1010"]["span_x"],0)
        self.assertEqual(self.data["frames"][-1]["actor"]["order"],"ambiguous")

    def test_missing_or_stale(self):
        folder=ROOT/T["C"]
        lines=(folder/"AC6VR.log").read_text("utf8",errors="replace")
        frame=self.data["frames"][-1]
        tag="moving seat frame=9850"
        self.assertIn(tag,lines)
        for bad in (lines.replace(tag,"dropped event"),lines.replace(tag,"moving seat frame=9849"),
                    lines.replace("from=9855 next=1","from=9854 next=1")):
            with self.assertRaises(ValueError):
                T["transition"](folder,bad,frame)


if __name__=="__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        ROOT=Path(sys.argv.pop(1))
    unittest.main(verbosity=2)

"""Analytical projection and optional real-frame tests. No game or screen access."""
import copy
import math
from pathlib import Path
import runpy
import sys
import unittest
from unittest.mock import patch

M=runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools/ac_test_marker_alignment.py"))
BASE=None


class Projection(unittest.TestCase):
    def test_distance_verification_never_implies_a_marker(self):
        for valid in (True,False):
            trace=dict(verified=valid,status="verified" if valid else "evidence-mismatch",
                       mode="distance",errors={},profile={"center":[960,540]})
            with patch.dict(M["HUD"],audit=lambda folder:trace),self.assertRaisesRegex(
                    ValueError,"distance HUD.*reticle.ac6layer.*ac_test_distance_probe.*ac_test_seat_hud"):
                M["inspect"](Path("test-distance"))

    def test_no_marker_profile_or_center(self):
        for profile in (None,{}):
            trace=dict(verified=True,errors={},profile=profile)
            with patch.dict(M["HUD"],audit=lambda folder:trace),self.assertRaisesRegex(
                    ValueError,"missing verified reticle"):
                M["inspect"](Path("test-missing"))

    def test_project_backproject(self):
        camera=[1,0,0,0,1,0,0,0,1, 2,4,8,math.pi/2]
        report=M["compare"](camera,[3,2,18],[960,540])
        self.assertAlmostEqual(report["depth"],10)
        self.assertAlmostEqual(report["projected"][0],1014)
        self.assertAlmostEqual(report["projected"][1],648)
        self.assertAlmostEqual(report["conditional_shift_m"],math.sqrt(5))
        self.assertLess(math.dist(report["conditional_target"],[2,4,18]),1e-10)
        for bad in ([2,4,8],[3,2,3],[2,4,math.nan]):
            with self.assertRaises(ValueError):
                M["project"](camera,bad)
        with self.assertRaises(ValueError):
            M["project"]([2]+camera[1:],[3,2,18])

    def test_reference_is_frozen(self):
        reference={"session":"A","anchors":{"b4":{"local_delta":[1.,2.,0.]}}}
        row={"session":"B","camera":[1,0,0,0,1,0,0,0,1,0,0,0,math.pi/2],
             "marker":[945,513],"anchors":{"b4":{"point":[0,0,540],"basis":[[0,1,0],[-1,0,0],[0,0,1]]}}}
        M["transfer"](reference,row)
        result=row["anchors"]["b4"]["reference_check"]
        self.assertEqual(result["projected"],[958.,539.])
        row["marker"]=[960.,540.]
        M["transfer"](reference,row)
        self.assertEqual(result["projected"],row["anchors"]["b4"]["reference_check"]["projected"])
        with self.assertRaises(ValueError):
            M["transfer"](row,row)

    def test_real_frames(self):
        if not BASE:self.skipTest("supply the local addons directory")
        a,b=[M["inspect"](BASE/M[k]) for k in ("A","B")]
        self.assertEqual([a["frame"],b["frame"]],[10022,9458])
        self.assertEqual([a["marker"],b["marker"]],[[960,548.5],[959.5,548.5]])
        M["transfer"](a,b)
        for sample in (a,b):
            self.assertTrue(sample["analysis_only"])
            self.assertFalse(sample["seat"] or sample["eligible_for_projection"] or sample["actor"]["owner_known"])
            self.assertEqual(sample["actor"]["order"],"ambiguous")
            for key,c in sample["anchors"].items():
                self.assertTrue(191.7<c["depth"]<191.8)
                self.assertTrue(1.70<c["error_px"]<1.86)
                self.assertLess(math.dist(M["project"](sample["camera"],c["conditional_target"])[0],sample["marker"]),.001)
                self.assertEqual(c["to_marker_px"][1]>0,key=="b4")
        for c in b["anchors"].values():
            self.assertTrue(.49<c["reference_check"]["residual_px"]<.51)

    def test_reject_unpaired_clock_and_pose(self):
        if not BASE:self.skipTest("supply the local addons directory")
        folder=BASE/M["B"]
        read=M["HUD"]["read_rows"]
        for path,key,value in (("core-actors-b5.tsv","ticket","99999"),("core-actor-timing.tsv","submitQpc","1"),
                               ("core-actors.tsv","b4RightX","0"),("view-timing.tsv","qpc","181490199257"),
                               ("core-actors-b5.tsv","coreFrame","9459")):
            def corrupt(file):
                for r in read(file):
                    if file.name==path and r["coreFrame"]=="9458" and r.get("model","1010")=="1010":
                        r=copy.copy(r)
                        r[key]=value
                    yield r
            with self.subTest(file=path,key=key),patch.dict(M["HUD"],read_rows=corrupt):
                with self.assertRaises(ValueError):
                    M["actors"](folder,9458,181490199256,10000000)


if __name__=="__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        BASE=Path(sys.argv.pop(1))
    unittest.main(verbosity=2)

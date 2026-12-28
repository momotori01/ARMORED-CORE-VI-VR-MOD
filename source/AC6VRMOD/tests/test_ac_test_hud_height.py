"""Pure geometry plus optional closed, single-session capture checks."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_hud_height as tool

sessions = []
while Path(sys.argv[-1]).name.startswith("ac-test-"):
    sessions.append(Path(sys.argv.pop()))


class HudHeight(unittest.TestCase):
    camera=[-1.,0.,0.,0.,1.,0.,0.,0.,-1.,1.,4.,2.,math.pi/2]

    def test_depth_not_range(self):
        r=tool.measure(self.camera,[960,540],[4,12,-8])
        self.assertEqual(r["depth"],10)
        self.assertEqual(r["at_depth"],[1.,4.,-8.])
        self.assertEqual(r["ray_minus_anchor"],[-3.,-8.,0.])
        self.assertAlmostEqual(r["distance"],math.sqrt(73))

    def test_observation_changes_height(self):
        p=[0,1,-106]
        a=tool.measure(self.camera,[960,540],p)
        b=tool.measure(self.camera,[960,541],p)
        self.assertAlmostEqual(b["at_depth"][1]-a["at_depth"][1],a["dY_per_pixel"])
        self.assertAlmostEqual(a["dY_per_pixel"],-.2)

    def test_tilted(self):
        t=math.radians(17)
        a,b=math.cos(t),math.sin(t)
        c=[-1,0,0,0,a,-b,0,-b,-a,1,3,4,1.3]
        p=[2.,8.,-72.]
        m=tool.m.project(c,p)[0]
        self.assertLess(tool.measure(c,m,p)["distance"],1.e-9)

    def test_reject_invalid(self):
        for marker,p in (([0,1080],[1,4,-8]),([960,540],[0,0,3]),
                         ([math.nan,540],[0,0,-1]),([0,0],[math.inf,0,-4])):
            with self.subTest(marker=marker),self.assertRaises(ValueError):
                tool.measure(self.camera,marker,p)
        with self.assertRaises(ValueError):
            tool.measure([1,*self.camera[1:]],[960,540],[0,0,-1])

    @unittest.skipUnless(sessions,"optional archived recordings")
    def test_archived(self):
        for folder in sessions:
            with self.subTest(session=folder.name):
                pid=folder.name.split("-")[-1]
                if pid in ("55632","21276"):
                    with self.assertRaisesRegex(ValueError,"no original-camera receipt" if pid=="55632" else "invalid actors"):
                        tool.audit(folder)
                    continue
                result=tool.audit(folder)
                self.assertEqual(len(result["b4_bind"]),6)
                a=result["b4_bind"]["Spine1"]
                b=result["b5_slot13_spine_hypothesis"]
                self.assertTrue(-.263<a["ray_minus_anchor"][1]<-.260)
                self.assertTrue(.242<b["ray_minus_anchor"][1]<.254)
                self.assertTrue(result["opposite_y_signs"])
                self.assertLess(result["depth_choice_y_difference"],.00019)
                self.assertFalse(any(result[key] for key in ("projection_authorized","target_identity_verified",
                    "live_publish","source_camera_proven","depth_measured_from_hud")))
                if pid=="55540":
                    self.assertAlmostEqual(b["at_depth"][1],8.20545138,places=6)
                    self.assertAlmostEqual(b["distance"],.27577698,places=6)


if __name__=="__main__":
    unittest.main()

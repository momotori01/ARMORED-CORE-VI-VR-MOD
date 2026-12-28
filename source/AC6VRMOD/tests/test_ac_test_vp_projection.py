"""Independent CPU-only mixed-space tests."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_vp_projection as p

vp=p.vp


def scene():
    # Nontrivial yaw, camera displaced along three world axes.
    v=(0,0,1,0, 0,1,0,0, -1,0,0,0, 9,-7,-3,1)
    iv=(0,0,-1,0, 0,1,0,0, 1,0,0,0, 3,7,9,1)
    lens=(1.125,0,0,0, 0,2,0,0, 0,0,0,1, 0,0,1,0)
    il=(1/1.125,0,0,0, 0,.5,0,0, 0,0,0,1, 0,0,1,0)
    lens,il=vp.shifted(lens,il,-1/3840,-1/3240)
    return dict(V=v,IV=iv,P=lens,IP=il,VP=vp.mul(v[:12]+vp.I[12:],lens),IVP=vp.mul(il,iv))


class Projection(unittest.TestCase):
    def test_mixed_space_roundtrip(self):
        m=scene()
        a,mat,errors=p.reconcile(m)
        self.assertGreater(errors["raw_forward"],1)
        self.assertLess(vp.error(a,vp.mul(m["V"],m["P"])),1.e-12)
        for key,values in mat.items():
            if not key.startswith("raw"):
                self.assertLess(max(map(abs,values)),1.e-12)
        self.assertEqual(m,scene())

    def test_project(self):
        m=scene()
        camera=(0,0,-1,0,1,0,1,0,0,3,7,9,2*math.atan(.5))
        s=p.trial(m,[103,7,9],[960,540],camera)
        self.assertAlmostEqual(s["relative"]["pixel"][0],959.75)
        self.assertAlmostEqual(s["relative"]["pixel"][1],540+1/6)
        self.assertLess(s["centered_error_px"],1.e-9)
        self.assertLess(s["round_trip_error"],1.e-9)
        self.assertGreater(s["no_origin_subtraction"]["distance_px"],1)
        self.assertLess(math.dist(s["world"]["pixel"],s["relative"]["pixel"]),1.e-9)

    def test_clip(self):
        a,_,_=p.reconcile(scene())
        for point,status in [([0,7,9],"behind"),([3.5,7,9],"depth_clipped"),
                             ([15,7,55],"outside"),([15,7,9],"in_frame")]:
            self.assertEqual(p.project(a,point,[960,540])["status"],status)
        with self.assertRaises(ValueError):
            p.project(a,[math.nan,0,9],[960,540])

    def test_no_relaxed_inverse(self):
        s=dict(layout=1,camera=dict(view_reciprocal=True,projection_reciprocal=True,
                                     vp_reciprocal=False),**vp.diagnose(scene()))
        p.eligible(s)
        for key,val in (("layout",2),("forward_fits",[]),("inverse_fits",[]),
                        ("fits",["same.now.absolute"]),("camera",dict(s["camera"],vp_reciprocal=True))):
            with self.assertRaises(ValueError):
                p.eligible(dict(s,**{key:val}))

    def test_hud_clock(self):
        q=2**55
        ids=dict.fromkeys(vp.KEYS,1)
        ids.update(qpc=q,coreFrame=9,source=8,bindQpc=q-30,beginQpc=q-29,endQpc=q-28,
                   submitQpc=q-4,writeQpc=q-3,readQpc=q-2,frequency=10000000)
        hud=dict(frame=9,qpc=q,seat=True,camera=[1]*13)
        seat=dict(ids,sourceQpc=q-99,readback=",".join(["1"]*13))
        sample=dict(clocks=ids,camera=dict(paired=True,read_sequence="before_write",matches=["previous"]))
        self.assertAlmostEqual(p.sync(hud,sample,seat)["readQpc"],-.0002)
        for changed in (dict(qpc=q+1),dict(frame=8),dict(seat=False),dict(camera=[0]*13)):
            with self.assertRaises(ValueError):
                p.sync(dict(hud,**changed),sample,seat)
        for changed in (dict(ticket=2),dict(sourceQpc=q-29),dict(intervalId=4),dict(source=7)):
            with self.assertRaises(ValueError):
                p.sync(hud,sample,dict(seat,**changed))
        for changed in (dict(matches=["previous","original"]),dict(paired=False),
                        dict(read_sequence="after_read")):
            with self.assertRaises(ValueError):
                p.sync(hud,dict(sample,camera=dict(sample["camera"],**changed)),seat)


if __name__=="__main__":
    unittest.main()

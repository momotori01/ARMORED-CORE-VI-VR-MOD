"""Synthetic row-vector examples. No game data, GPU or HMD."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_vp_residuals as vp


def example(x=5.,fx=2.):
    v=(0.,0.,1.,0., 0.,1.,0.,0., -1.,0.,0.,0., 15.,-7.,-x,1.)
    iv=(0.,0.,-1.,0., 0.,1.,0.,0., 1.,0.,0.,0., x,7.,15.,1.)
    p=(fx,0.,0.,0., 0.,3.,0.,0., 0.,0.,0.,1., 0.,0.,.25,0.)
    ip=(1./fx,0.,0.,0., 0.,1./3,0.,0., 0.,0.,0.,4., 0.,0.,1.,0.)
    return dict(V=v,IV=iv,P=p,IP=ip,VP=vp.mul(v,p),IVP=vp.mul(ip,iv))


def encode(m,bit=1):
    flat=vp.transpose(m["V"])[:12]
    for key in ("IVP","IP","P","IV","VP"):
        flat+=vp.transpose(m[key]) if bit==1 else m[key]
    return flat


class Matrix(unittest.TestCase):
    def test_layout(self):
        m=example()
        for bit in (1,2):
            self.assertEqual(vp.decode(encode(m,bit),bit),m)
        with self.assertRaises(ValueError):
            vp.decode(encode(m),0)

    def test_absolute_and_reversed(self):
        m=example()
        for name,f,b in vp.hypotheses(m):
            d=vp.diagnose(dict(m,VP=f,IVP=b))
            self.assertEqual(d["fits"],["same.now."+name])
            self.assertLess(max(d["reciprocal_max_abs"]["vp"]),1.e-6)

    def test_origins_disagree(self):
        m=example()
        d=vp.diagnose(dict(m,VP=vp.mul(m["V"][:12]+vp.I[12:],m["P"])))
        self.assertEqual(d["forward_fits"],["same.now.relative"])
        self.assertEqual(d["inverse_fits"],["same.now.absolute"])
        self.assertLess(vp.error(d["p_times_ivp"],m["IV"]),1.e-6)
        self.assertLess(vp.error(d["vp_times_ip"],m["V"][:12]+vp.I[12:]),1.e-6)
        self.assertFalse(d["fits"])
        self.assertGreater(max(d["reciprocal_max_abs"]["vp"]),.002)

    def test_transposed_inverse(self):
        m=example()
        d=vp.diagnose(dict(m,IVP=vp.transpose(m["IVP"])))
        self.assertFalse(d["fits"])
        self.assertEqual(d["inverse_fits"],["transposed.now.absolute"])
        self.assertLess(max(d["reciprocal_max_abs"]["vp_inverse_transposed"]),.002)

    def test_jitter(self):
        m=example()
        f,b=vp.shifted(m["VP"],m["IVP"],.0004,-.0003)
        d=vp.diagnose(dict(m,VP=f,IVP=b))
        self.assertFalse(d["fits"])
        self.assertEqual(d["shift_fits"],["same.now.absolute"])
        d=vp.diagnose(dict(m,VP=f))
        self.assertFalse(d["shift_fits"])
        self.assertLess(d["shifts"]["same.now.absolute"]["forward"],1.e-8)
        self.assertGreater(d["shifts"]["same.now.absolute"]["inverse"],vp.FIT)
        d=vp.diagnose(dict(m,IVP=b))
        fit=d["shifts"]["same.now.absolute"]["independent_inverse"]
        self.assertLess(fit["residual"],1.e-8)
        self.assertAlmostEqual(fit["ndc"][0],.0004)
        self.assertAlmostEqual(fit["ndc"][1],-.0003)
        bad=list(f)
        bad[10]+=.1
        self.assertFalse(vp.diagnose(dict(m,VP=tuple(bad),IVP=b))["shift_fits"])

    def test_center_moves_with_both_matrices(self):
        m=example()
        p,ip=vp.shifted(m["P"],m["IP"],-.0003,.0002)
        f,b=vp.shifted(m["VP"],m["IVP"],-.0003,.0002)
        d=vp.diagnose(dict(m,P=p,IP=ip,VP=f,IVP=b),m)
        self.assertEqual(d["projection_ndc"],[-.0003,.0002])
        self.assertEqual(d["previous_projection_ndc"],[0,0])
        self.assertIn("same.now.absolute",d["fits"])

    def test_previous(self):
        m=example()
        prev=example(3.,1.5)
        d=vp.diagnose(dict(m,VP=prev["VP"],IVP=prev["IVP"]),prev)
        self.assertEqual(d["fits"],["same.previous.absolute"])
        d=vp.diagnose(dict(m,IVP=prev["IVP"]),prev)
        self.assertFalse(d["fits"])
        self.assertEqual(d["inverse_fits"],["same.previous.absolute"])
        old=example(3.)
        self.assertEqual(vp.diagnose(dict(m,VP=old["VP"],IVP=old["IVP"]),prev)["fits"],
                         ["same.old_view.absolute"])
        self.assertEqual(len(vp.diagnose(m,m)["fits"]),2)

    def test_no_implicit_previous(self):
        a=dict(coreFrame=7,intervalId=3,ticket=1,generation=5,frequency=1000,
               submission=9,qpc=10)
        b=dict(a,coreFrame=8,intervalId=4,submission=20,bindQpc=11)
        self.assertTrue(vp.adjacent(a,b))
        for key in ("coreFrame","intervalId","frequency","ticket","generation","bindQpc","submission"):
            self.assertFalse(vp.adjacent(a,dict(b,**{key:0})))


class Trace(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path=Path(tmp.name)/"scene-vp.bin"
        self.row=dict.fromkeys(vp.KEYS,1)
        self.row.update(coreFrame=91,intervalId=10,frequency=1000,ordered=1,stage=5,extended=2,
                        finite=7,orientation=1,inversePose="0,0,-1,0,1,0,1,0,0,5,7,15",focalY=3,
                        clipSign=1,viewInverse=1,projectionInverse=1,vpInverse=1,basis0=0,translation0=0,mode=0)
        self.b=vp.RECORD.pack(*(self.row[k] for k in vp.KEYS),*encode(example()))
        self.path.write_bytes(vp.MAGIC+self.b)

    def read(self):
        return list(vp.join(self.path,[self.row],{91:self.row},[dict(frame=91)]))

    def test_roundtrip(self):
        self.assertEqual(self.read()[0]["fits"],["same.now.absolute"])

    def test_full_timing_join(self):
        import test_ac_test_timing_join as timing
        fixture=timing.Timing()
        self.addCleanup(fixture.doCleanups)
        fixture.setUp()
        fixture.target_views()
        folder=fixture.folder
        (folder/"seat-views.tsv").write_text("coreFrame\tsource\n",encoding="ascii")
        path=folder/"scene-vp.bin"
        with (folder/"scene-audit.tsv").open("w",newline="",encoding="ascii") as stream, path.open("wb") as raw:
            raw.write(vp.MAGIC)
            out=csv.DictWriter(stream,fieldnames=vp.scene.FIELDS,delimiter="\t")
            out.writeheader()
            for v in fixture.view[1:]:
                q=v["qpc"]
                d=dict.fromkeys(vp.scene.FIELDS,0)
                d.update({k:self.row[k] for k in d if k in self.row})
                d.update(coreFrame=v["coreFrame"],qpc=q,source=0,writeQpc=v["writeQpc"],readQpc=v["readQpc"],
                         unmatched=8,otherWrites=8,generation=61,ticket=2,submission=40+v["intervalId"],
                         bindQpc=q-100,beginQpc=q-84,endQpc=q-82,submitQpc=q-30,
                         perspective=3,affine=1,rigid=1,lens=3,compatible=1)
                out.writerow(d)
                ids=dict(v,**d)
                raw.write(vp.RECORD.pack(*(ids[k] for k in vp.KEYS),*encode(example())))
        summary=vp.audit(folder,32)
        self.assertEqual(summary["samples"],4)
        self.assertEqual(summary["frame"]["previous_frame"],31)
        self.assertGreater(summary["frame"]["clocks"]["qpc"],2**55)
        self.assertFalse(summary["projection_authorized"] or summary["live_publish"])
        with path.open("r+b") as raw:
            raw.seek(16)
            raw.write(b"\0"*8)
        with self.assertRaises(ValueError):
            vp.audit(folder)

    def test_identity_and_evidence(self):
        for key in vp.KEYS[1:]+["viewInverse","vpInverse","basis0","focalY","ordered","extended"]:
            old=self.row[key]
            self.row[key]=0 if old else 5
            with self.subTest(key=key),self.assertRaises(ValueError):
                self.read()
            self.row[key]=old

    def test_corrupt(self):
        for body in (b"",self.b[:-1],self.b*2,self.b[:-4]+b"\0\0\xc0\x7f"):
            self.path.write_bytes(vp.MAGIC+body)
            with self.assertRaises(ValueError):
                self.read()
        self.path.write_bytes(b"BADTRACE"+self.b)
        with self.assertRaises(ValueError):
            self.read()


if __name__=="__main__":
    unittest.main()

"""Offline 8070-only layout checks and rejection of ambiguous observations."""
from pathlib import Path
import sys
import unittest
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_core_scope as s

folders=[]
while len(sys.argv)>1 and Path(sys.argv[-1]).name.startswith("ac-test-"):
    folders.append(Path(sys.argv.pop()))


class Scope(unittest.TestCase):
    def setUp(self):
        self.draws={}
        self.vis={}
        for kind,parts in s.EXPECTED.items():
            for signature,part in s.CORE.items():
                if part not in parts:continue
                offset,stride,first,n=signature
                i=len(self.vis)+1
                key=1,80,2,i
                k=dict(sample="1",frame="80",list="2",draw=str(i))
                self.draws[key]=dict(k,vb="22",ib="22",truncated="0",vb_offset=offset,stride=stride,
                    first_index=first,index_count=n,ib_offset=0,index_size=2,instance_count=1,
                    vertex_offset=0,first_instance=0)
                r=dict(k,modelHint="8070",generation="22",part=part,levelIndex="0",ownerKnown=0,
                       suppressed=0,partial=0,incomplete=0,uploadLinked=1,targetKnown=1,viewKnown=1,
                       vx=0,vy=0,vw=1920,vh=1080,rtCount=5,rtW=1920,rtH=1080,rtFmt=24,
                       depthW=1920,depthH=1080,depthFmt=19,vs=kind,ps=kind)
                if kind=="depth8192":
                    r.update(vs="Dpt",ps="unknown",rtCount=0,rtW=0,rtH=0,rtFmt=0,
                             depthW=8192,depthH=8192,depthFmt=53,vw=2048,vh=2048)
                if kind=="pre":r.update(vs="DptA",ps="DptA")
                if kind=="Velo":r.update(rtCount=1,rtFmt=34)
                self.vis[key]=r

    def test_family(self):
        self.assertEqual(len(self.draws),15)
        self.assertEqual(s.family(self.draws,self.vis,22),"DptA")

    def test_unsafe(self):
        key=next(iter(self.draws))
        for name,value in (("ownerKnown",1),("generation",23),("modelHint",1010),("partial",1),
                           ("uploadLinked",0),("suppressed",1),("targetKnown",0),("rtW",100)):
            with self.subTest(name=name),self.assertRaises(ValueError):
                s.family(self.draws,{**self.vis,key:{**self.vis[key],name:value}},22)

    def test_same_root_other_mesh(self):
        key=next(iter(self.draws))
        for off in (81808,152128,1064192,416144,100880):
            with self.subTest(off=off),self.assertRaises(ValueError):
                s.family({**self.draws,key:dict(self.draws[key],vb_offset=off)},self.vis,22)

    def test_pass_missing(self):
        key=next(iter(self.draws))
        del self.draws[key],self.vis[key]
        with self.assertRaises(ValueError):s.family(self.draws,self.vis,22)

    def test_sided_box(self):
        eye=np.vstack([np.zeros(3),np.eye(3)])
        box=np.array([[1,-.25,-3],[2,1,2]])
        test=s.edge_test(box,eye,eye,400,([],[ (340,143) ]))
        self.assertEqual(test["side"],"right")
        self.assertTrue(test["samples"][0]["beyond_width"] and test["samples"][0]["below_limit"])
        box[0,0]=-1
        with self.assertRaises(ValueError):s.edge_test(box,eye,eye,400,([],[]))

    @unittest.skipUnless(folders,"optional 53000, 12200, 50348, 47612, 55540, 33128")
    def test_archive(self):
        for d in folders:
            with self.subTest(session=d.name):
                pid=int(d.name.split("-")[-1])
                result=s.audit(d,pid==12200)
                self.assertFalse(result["owner_known"] or result["suppression_authorized"] or
                                 result["live_publish"] or result["pixel_owner"])
                if pid==12200:
                    proof=next(r for r in result["silhouettes"] if r["frame"]==5857)
                    self.assertFalse(proof["paired"])
                    self.assertEqual(proof["other_81808_draws"],0)
                    for offset,name in ((152128,"L_ArmJoint"),(1064192,"R_ArmJoint")):
                        item=proof["shape_test"][offset]
                        self.assertEqual(item["bind_sockets_inside"],[name])
                        self.assertLess(item["max_inward"],113)
                        self.assertEqual([v["y"] for v in item["samples"]
                                          if v["below_limit"] and v["beyond_width"]],[280,340,350])
                else:
                    counts=result["layout"]["counts"]
                    self.assertEqual(counts["core_draws"],465 if pid==50348 else 765)
                    if pid==53000:
                        self.assertEqual(counts["other_with_same_b4"],48)
                        self.assertEqual(counts["non_core_draws"],16048)
                        self.assertEqual(result["layout"]["prepass"],{"Dpt":48,"DptA":3})
                        self.assertEqual(result["hud_layout"][-1]["frame"],9621)
                        shot=next(r for r in result["silhouettes"] if r["frame"]==9610)
                        self.assertFalse(shot["simultaneous_part_sample"])
                        self.assertIsNone(shot["shape_test"])


if __name__=="__main__":
    unittest.main()

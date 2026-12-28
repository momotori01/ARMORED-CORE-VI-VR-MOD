"""Synthetic records only. An acquired CPU draw is not proof of ownership."""
from pathlib import Path
import sys
import unittest
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_draw_probe as dp


class DrawProbe(unittest.TestCase):
    def setUp(self):
        self.row=dict(zip(dp.FIELDS,map(str,[45,1,1,61,2,100,110,115,120,1,1,160,162,163,1,1,1,1,
                                               0,0,0,1,0,0,0,1,0,0,0,1])))
        self.view=dict(coreFrame=45,frequency=1000000,beginQpc=90,writeQpc=160,readQpc=170,qpc=190)
        self.previous=dict(frame=44,end=95,generation=61,ticket=2,eye=(0.,7.260576,-.15))
        self.timing=dict(coreFrame="45",generation="61",ticket="2",b4EndQpc="100",b5EndQpc="110",
                         submitQpc="150",submission="15",valid="1",paired="1")
        self.actor=dict(ownerKnown="0",model="8070",reason="b4",paired="1",coreFrame="45",
                        gbuffer="1",main="4",other="4",validB4="4")
        self.parts=[]
        for i in (4,8,11,13):
            p=dict(coreFrame="45",ticket="2",generation="61",ownerKnown="0",model="8070",paired="1",hypothesisOnly="1",
                   comparison="same-references",slot=str(i))
            for col,xyz in zip(("Pos","Right","Up","Forward"),dp.m.pose(self.row)):
                p.update({"b4"+col+key:str(v) for key,v in zip("XYZ",xyz)})
            self.parts.append(p)

    def observe(self,**params):
        return dp.observe(dict(self.row,**params),self.view,self.previous)

    def verdict(self,**params):
        return dp.verdict(dict(self.row,**params),self.actor,self.timing,self.parts)

    def make8(self):
        self.row.update(dict(zip(dp.SLOT8,map(str,[1,1,1,1,.75,2.25,-3.5,1,0,0,0,1,0,0,0,1]))))
        self.timing.update(b5BeginQpc="108",qpcFrequency="1000000")
        self.scene=dict(self.timing,ordered="1",writeQpc="160",beginQpc="101",endQpc="102")
        p=self.parts[1]
        p.update(index="8",status="rigid")
        for col,xyz in zip(("Pos","Right","Up","Forward"),dp.early8(self.row)[1]):
            p.update({"b5"+col+key:str(v) for key,v in zip("XYZ",xyz)})

    def check8(self):
        early=dp.early8(self.row)
        self.verdict()
        return dp.score8(self.row,early,self.parts,self.timing,self.scene,1000000)

    def test_slot8_legacy_and_columns(self):
        self.assertEqual(dp.early8(self.row),("not-recorded",None))
        self.make8()
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"draw-offer.tsv"
            for fields in (dp.FIELDS,dp.FIELDS+dp.SLOT8):
                path.write_text("\t".join(fields)+"\n"+"\t".join(self.row[k] for k in fields)+"\n")
                self.assertEqual(set(dp.offers(path)[45]),set(fields))
            path.write_text("\t".join(dp.FIELDS+dp.SLOT8[:-1])+"\n")
            with self.assertRaises(ValueError):dp.offers(path)

    def test_slot8_temporal_association(self):
        self.make8()
        a=self.check8()
        self.assertEqual(a["slot8_status"],"matched")
        self.assertEqual((a["slot8_batch_us"],a["slot8_write_lead_us"],a["slot8_after_b8_us"]),(2,50,8))
        for key in ("submission","generation","ticket","endQpc","writeQpc"):
            old=self.scene[key];self.scene[key]="500"
            with self.assertRaises(ValueError):self.check8()
            self.scene[key]=old
        self.timing["b5BeginQpc"]="120"
        with self.assertRaises(ValueError):self.check8()

    def test_slot8_conditional_and_rejected(self):
        self.make8()
        self.row.update(sameReferences="0",verified8="0")
        for r in self.parts:r["comparison"]="other-unresolved"
        self.assertEqual(self.check8()["slot8_status"],"conditional")
        self.row.update(verified8="1")
        with self.assertRaises(ValueError):self.check8()
        self.row.update(verified8="0",equal8="0")
        self.assertEqual(self.check8()["slot8_status"],"rejected")
        self.row.update(has8="0",acquired8="0")
        with self.assertRaises(ValueError):self.check8()
        self.row.update({k:"" for k in dp.SLOT8[4:]})
        self.assertEqual(self.check8()["slot8_status"],"unavailable")

    def test_slot8_corruption(self):
        self.make8()
        for field,value in (("s8px","1"),("s8py","nan"),("s8rx","-1"),("has8","0"),("acquired8","0"),
                            ("verified8","0"),("equal8","0")):
            old=self.row[field];self.row[field]=value
            with self.assertRaises(ValueError):self.check8()
            self.row[field]=old
        self.parts[1]["index"]="13"
        with self.assertRaises(ValueError):self.check8()

    def test_success(self):
        mode,seat,cost=self.observe()
        self.assertEqual(mode,"draft")
        self.assertEqual(seat[0],(0,7.260576,.15))
        self.assertEqual(cost,dict(publish_us=5,offer_lead_us=40,post_b5_us=5,visit_us=1))
        self.assertEqual(self.verdict(),"equal")

    def test_causal(self):
        decision=self.observe()
        for field in ("visits","draws"):
            extra={field:"2","verified":"0"}
            self.assertEqual(self.observe(**extra),decision)
            self.assertEqual(self.verdict(**extra),"duplicate")
            with self.assertRaises(ValueError):self.verdict(**{field:"2"})
        refused=dict(submitted="0",equal="0",verified="0")
        self.assertEqual(self.observe(**refused),decision)
        self.assertEqual(self.verdict(**refused),"not-submitted")
        self.assertEqual(self.verdict(equal="0",verified="0"),"unverified")

    def test_missing(self):
        self.row.update({k:"" for k in dp.FIELDS[18:]})
        self.row.update(acquired="0",verified="0")
        self.assertEqual(self.observe()[0],"not-acquired")
        self.assertEqual(self.verdict(),"not-acquired")
        self.assertEqual(self.observe(ready="160")[0],"late")
        no=dict(eligible="0",sameReferences="0",draws="0",submitted="0",equal="0")
        self.assertEqual(self.observe(**no)[0],"unavailable")
        self.assertEqual(self.verdict(**no),"no-draw")
        with self.assertRaises(ValueError):self.observe(px="0")

    def test_stale(self):
        self.assertEqual(self.observe(ticket="3")[0],"discontinuous")
        self.assertEqual(self.observe(generation="62")[0],"discontinuous")
        self.assertEqual(dp.observe(self.row,self.view,None)[0],"no-prior")
        self.assertEqual(self.observe(py=".04")[0],"outside")
        self.view["frequency"]=7000
        self.assertEqual(self.observe()[0],"old")

    def test_temporal_mismatches(self):
        for key,val in (("coreFrame",46),("write",161),("visitBegin",159),("visitEnd",180),
                        ("b4End",89),("b5End",116),("ready",160),("eligible",0),("acquired",2),
                        ("rz",1),("py","nan")):
            with self.assertRaises(ValueError):self.observe(**{key:str(val)})
        with self.assertRaises(ValueError):dp.m.indexed([self.row,self.row],"coreFrame")

    def test_other_reference_path(self):
        for r in self.parts:r["comparison"]="other-unresolved"
        self.assertEqual(self.verdict(sameReferences="0"),"equal")
        self.parts[1]["comparison"]="different-references"
        with self.assertRaises(ValueError):self.verdict(sameReferences="0")

    def test_verdict_mismatches(self):
        for key,val in (("generation","63"),("ticket","9"),("ready","151"),("b5End","112"),
                        ("sameReferences","0"),("submitted","0")):
            with self.assertRaises(ValueError):self.verdict(**{key:val})
        self.parts[2]["b4PosX"]="1"
        with self.assertRaises(ValueError):self.verdict()


if __name__=="__main__":unittest.main()

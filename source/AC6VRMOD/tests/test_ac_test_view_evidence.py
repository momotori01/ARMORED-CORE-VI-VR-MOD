"""Offline synthetic receipts. Optionally consume the C++ test's first TSV row."""
import os
from pathlib import Path
import runpy
import struct
import tempfile
import unittest
from unittest.mock import patch

E = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_view_evidence.py"))
M = E["M"]
IDENTITY = "1,0,0,0,1,0,0,0,1,0,0,0"
READ = "1,0,0,0,1,0,0,0,1,2,0,0,1"


class Evidence(unittest.TestCase):
    def setUp(self):
        expected = dict(zip(E["FIELDS"], map(str, (
            42,190,1000,7,41,90,110,115,1,1,IDENTITY+",1",READ,2,3,4,105,130,135,160,1,1,IDENTITY,"1,2,0.125,-0.25"))))
        self.e = expected
        if "AC6VR_TEST_VIEW_FIXTURE" in os.environ:
            self.e = next(E["H"]["read_rows"](Path(os.environ["AC6VR_TEST_VIEW_FIXTURE"])))
            self.assertEqual(self.e,expected)
        self.view = dict(coreFrame="42",qpc="190",frequency="1000",intervalId="7",beginQpc="100",consumeQpc="200",
                         poseBeginQpc="210",poseEndQpc="220",candidateFrame="42",reads="1",writes="1",observedReads="1",
                         observedWrites="1",switches="0",unmatchedWrites="0",readQpc="115",writeQpc="110",
                         lastReadQpc="115",lastWriteQpc="110",readOrder="2",writeOrder="1",lastReadOrder="2",
                         lastWriteOrder="1",order="write-read",flatValid="1",intervalValid="1",clean="1",candidateSameFrame="1")
        self.src = dict(coreFrame="41",qpc="90",valid="1")
        self.seat = dict(frame="42",qpc="190",refFrame="41",refQpc="90",valid="1")
        self.actor = dict(coreFrame="42",model="8070",lod="full",sample="1",generation="2",ticket="3",submission="4",
                          valid="1",paired="1",b5Candidate="1",qpcFrequency="1000",b4BindQpc="105",b5BindQpc="105",
                          b4BeginQpc="120",b4EndQpc="125",b5BeginQpc="140",b5EndQpc="150",submitQpc="160")
        self.sample = dict(frame=42,qpc=190,seat=True,camera=E["vector"](READ,13),marker=[960,540],
                           actor=dict(sample=1,owner_known=False),anchors={
                               k:dict(basis=M["axes"](E["vector"](READ,13)),point=[0,0,10])
                               for k in ("b4","b5_slot13")})
        self.refs = [dict(session=M[k],frame=i,seat=False,marker=[960,540],
                          anchors={a:dict(local_delta=[0,0,0]) for a in self.sample["anchors"]})
                     for i,k in enumerate(("A","B"))]

    def join(self):
        return E["join"](self.sample,1000,self.e,self.view,self.src,self.seat,self.actor)

    def test_optics(self):
        result = E["compare"](self.sample,self.join(),self.refs)
        self.assertEqual(result["consistent_within_1px"], ["fixed","original"])
        self.assertIn("original-vs-fixed-overlap",result["reasons"])
        self.assertFalse(result["eligible_for_projection"])
        self.assertEqual(result["predictions"][0]["pixels"]["scene"], [1080,675])
        self.assertEqual(len(result["predictions"]),4)
        for ref in self.refs:
            ref["marker"]=[860,540]
        result = E["compare"](self.sample,self.join(),self.refs)
        self.assertEqual(result["consistent_within_1px"], ["original"])
        self.assertEqual(result["status"],"held")

    def test_distance_no_reticle(self):
        self.sample.update(marker=None,distance=dict(stamp_matched=True))
        result = E["compare"](self.sample,self.join(),self.refs)
        self.assertEqual(result["status"],"held")
        self.assertIn("distance-mode-no-reticle",result["reasons"])
        self.assertIsNone(result["consistent_within_1px"])
        self.assertIsNone(result["marker"])
        self.assertEqual(len(result["predictions"]),4)
        for p in result["predictions"]:
            self.assertIsNone(p["errors_px"])
            self.assertAlmostEqual(p["readback_minus_original_px"][0],-M["optics"](self.sample["camera"])*.2)
            self.assertEqual(p["readback_minus_original_px"][1],0)
            self.assertEqual(p["original_to_readback_px"],abs(p["readback_minus_original_px"][0]))
        self.sample["distance"]["stamp_matched"]=False
        self.e["original"]=READ
        held = E["compare"](self.sample,self.join(),self.refs)["reasons"]
        self.assertIn("no-distance-payload",held)
        self.assertIn("original-vs-readback-overlap",held)

    def test_distance_stamp(self):
        t = dict(core=42,qpc=190)
        meta = dict(qpc=190,present=61,matched=1)
        r = dict(kind="indexed",count="24",stride0="20",fmt="28",list="7",ordinal="211",pso="17")
        fake = dict(load=lambda path:(meta,[]),ui_writers=lambda m,rows:[(1,r)]*130)
        mask = E["H"]["RET"]["key"]([17])
        blob = struct.pack("<8s7IqQIII",b"AC6DST01",42,61,7,1920,1080,111,1,190,int(mask,16),17,0,1)
        log = (f"AC TEST HUD distance core=42 present=61 list=7 width=1920 height=1080 "
               f"mask110=control mask111={mask} changed111=1 rgb111=1 alpha111=0 box111=17,0,18,1 saved=1 removed=0\n")
        with tempfile.TemporaryDirectory() as tmp, patch.dict(E["H"]["HUD"],fake):
            folder = Path(tmp)
            path = folder/"distance.ac6probe"
            call = lambda text:E["distance_stamp"](folder,text,t)
            self.assertFalse(call(log.replace("saved=1","saved=0"))["stamp_matched"])
            self.assertFalse(call("AC TEST distance probe core=42 list=7 rank=111 ordinal=211 pso=17 enable=1")["stamp_matched"])
            for offset in (0,8,12,16,20,24,28,32,36,44,52):
                corrupt = bytearray(blob)
                corrupt[offset] ^= 1
                path.write_bytes(corrupt)
                with self.assertRaises(ValueError):
                    call(log)
            path.write_bytes(blob)
            self.assertTrue(call(log)["stamp_matched"])
            for bad in (log+log,log.replace("list=7","list=8"),log+"AC TEST HUD group "):
                with self.assertRaises(ValueError):
                    call(bad)
            (folder/"reticle.ac6layer").touch()
            with self.assertRaises(ValueError):
                call(log)

    def test_reject(self):
        for target, changes in [
                (self.e, dict(coreFrame=43,source=40,sourceQpc=91,intervalId=0,frequency=2,writeQpc=112,
                              original="nan,"+IDENTITY,readback=IDENTITY+",1",draw="0,"+IDENTITY,
                              lens="1,2,nan,0",ticket=7,generation=1,submission=5,bindQpc=0,beginQpc=124,
                              endQpc=141,submitQpc=161,ordered=0,mode=3)),
                (self.seat,dict(refQpc=89,refFrame=42)),(self.src,dict(qpc=88,valid=0)),
                (self.actor,dict(sample=2,lod="medium",paired=0,model=1010,b5Candidate=0)),
                (self.view,dict(readOrder=1,lastWriteQpc=111,observedWrites=2,switches=1,clean=0,candidateFrame=43))]:
            for key,value in changes.items():
                before = target[key]
                with self.subTest(key=key):
                    target[key] = str(value)
                    with self.assertRaises(ValueError):
                        self.join()
                    target[key] = before
        with self.assertRaises(ValueError):
            E["single"]([self.e,self.e],"views")
        with self.assertRaises(ValueError):
            E["single"]([],"views")

    def test_held(self):
        self.view.update(unmatchedWrites="8",clean="0",order="ambiguous",readQpc="171",lastReadQpc="171")
        self.e.update(clean="0",readQpc="171",mode="2")
        reasons = self.join()["held"]
        self.assertEqual(set(reasons),{"unmatched-camera-writes","readback-not-before-scene-read",
                                      "camera-relative-b8-hypothesis"})
        self.e.update(draw="",lens="",mode="0",ordered="0")
        self.assertIn("missing-b8-view",self.join()["held"])


if __name__ == "__main__":
    unittest.main()

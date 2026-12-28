from pathlib import Path
import sys
import unittest
from tempfile import TemporaryDirectory
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_depth_replay as replay


class TestEarlyProof(unittest.TestCase):
    def test_early_stop_hints_only_and_preserves_gate(self):
        with TemporaryDirectory() as temp:
            folder=Path(temp)
            text=(f"AC TEST directory created: {folder.name}\n"
                  "AC TEST moving seat frame=103 elapsed=4000 from=0 next=1 readAtSeat=0\n"
                  "AC TEST moving seat frame=104 elapsed=4020 from=103 next=1 readAtSeat=1\n"
                  "AC TEST moving seat frame=105 elapsed=4040 from=104 next=0 readAtSeat=1\n")
            log=folder/"AC6VR.log"
            log.write_text(text)
            self.assertFalse(replay.prefix_hint(folder))
            (folder/"depth-b4.tsv").touch()
            with patch.object(replay.command,"audit",side_effect=ValueError("missing transition")), \
                    self.assertRaisesRegex(ValueError,"missing transition.*F105.*ac_test_depth_partial"):
                replay.audit(folder)
            missing=FileNotFoundError(2,"missing",str(folder/"display.ac6hud"))
            with patch.object(replay.command,"audit",side_effect=missing), \
                    self.assertRaisesRegex(ValueError,"requires display.ac6hud.*F105.*ac_test_depth_partial"):
                replay.audit(folder)
            for bad in (text.replace(folder.name,"other"),text.replace("4040","9000"),
                        text+text,text.replace("next=0","next=1"),text.replace("104 next=0","104 malformed")):
                log.write_text(bad)
                self.assertFalse(replay.prefix_hint(folder))
                with patch.object(replay.command,"audit",side_effect=ValueError("missing transition")), \
                        self.assertRaisesRegex(ValueError,"^missing transition$"):
                    replay.audit(folder)

    def setUp(self):
        self.w=dict(coreFrame="101",generation="27",ticket="2",submission="9",
                    dptBind="5",dptBegin="9",dptEnd="11",gbufBind="12",gbufBegin="19",
                    gbufEnd="21",status="actor")
        self.s=dict(coreFrame="101",generation="27",ticket="2",submission="9",
                    bindQpc="12",beginQpc="19",endQpc="21")
        self.a=dict(model="8070",reason="b4",main="4",other="4",validB4="4",gbuffer="1",ownerKnown="0")
        self.t=dict(beginQpc=4,qpc=31,writeQpc=27,frequency=1000)
        self.c=dict(b4BeginQpc="14",qpcFrequency="1000")
        self.v=[dict(rtCount="5",targetKnown="1",uploadLinked="1",partial="0",incomplete="0",
                     generation="27",viewKnown="1",vx="0",vy="0",rtW="1920",depthW="1920",
                     vw="1920",rtH="1080",depthH="1080",vh="1080",vs=vs)
                for vs in ("DptA","Gbuf")]

    def proof(self):
        return replay.early_b4(self.w,self.s,self.a,self.v,self.t,self.c)

    def test_world_is_not_a_camera_proof(self):
        observed=self.proof()
        self.assertFalse(observed["early_camera_proven"])
        self.assertEqual(observed["lead_to_gbuf_b4_begin_ms"],5)
        self.assertEqual(observed["lead_to_camera_write_ms"],18)
        self.w["status"]="solo-pose"
        self.assertTrue(self.proof()["early_camera_proven"])

    def test_missing_or_stale_pass(self):
        self.a["validB4"]="3"
        self.assertIsNone(self.proof())
        self.a["validB4"]="4"
        self.v[0]["generation"]="29"
        self.assertIsNone(self.proof())
        self.v=[]
        self.assertFalse(self.proof()["matched_visibility"])
        self.w["dptBegin"]="0"
        self.assertIsNone(self.proof())

    def test_direct_world_timing(self):
        d=dict(zip(replay.DEPTH,"101 27 2 0 1 4 5 8 10 7 9 1".split()))
        clock=dict(self.c,coreFrame="101",generation="27",ticket="2",paired="0",submission="9")
        def read(**kw):return replay.direct_b4(dict(d,**kw),clock,self.t,self.proof())
        r=read()
        self.assertFalse(r["paired"])
        self.assertEqual(r["lead_to_gbuf_b4_begin_ms"],6)
        self.assertEqual(r["submit_to_camera_write_ms"],17)
        self.assertEqual(replay.direct_stats([r])["submitted_before_gbuf"],1)
        self.assertIsNone(read(valid="0"))
        for bad in (dict(count="2"),dict(endQpc="10"),dict(paired="1"),dict(ticket="3"),
                    dict(submission="9"),dict(bindQpc="3"),dict(gbufSubmission="10")):
            with self.assertRaises(ValueError):read(**bad)

    def test_shadow_and_duplicate_exclusion(self):
        self.v.append(dict(self.v[0],vs="Dpt",rtCount="0",depthH="8192"))
        self.assertTrue(self.proof()["matched_visibility"])
        self.v.append(self.v[0])
        self.assertIsNone(self.proof())

    def test_mismatched_clock_and_actor(self):
        for key in ("generation","submission","ticket","coreFrame","gbufBind","dptBind","dptEnd"):
            old=self.w[key]
            self.w[key]="1"
            with self.assertRaises(ValueError):self.proof()
            self.w[key]=old


if __name__=="__main__":
    unittest.main()

"""Pure CPU tests for projected origin, timing and unavailable b8."""
from pathlib import Path
import runpy
import tempfile
import json
import unittest
V=runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools/ac_test_view_span.py"))


class Span(unittest.TestCase):
    def test_signed_delta(self):
        clocks=dict(coreFrame=3,mode=2,clean=0,readQpc=110,writeQpc=100,beginQpc=90,submitQpc=99,frequency=1000)
        pose=[1,0,0,0,1,0,0,0,1,0,0,0,1]
        original=pose.copy()
        original[10]=20
        receipt=dict(clocks=clocks,original=original,readback=pose,draw=pose[:12],
                     lens=[1,2,.01,.02],held=["camera-relative-b8-hypothesis"])
        r=V["observations"](receipt)
        self.assertEqual(r["scene_minus_write_ms"],-10)
        self.assertEqual(r["submit_minus_write_ms"],-1)
        self.assertEqual(r["scene_readback_units"],0)
        self.assertEqual(r["scene_original_units"],20)
        self.assertAlmostEqual(r["scene_cx"],969.6)
        self.assertAlmostEqual(r["scene_cy"],529.2)
        self.assertEqual(r["original_readback_deg"],0)
        clocks["mode"]=0
        del receipt["draw"]
        self.assertNotIn("scene_original_units",V["observations"](receipt))

    def test_stats(self):
        self.assertIsNone(V["stats"]([]))
        self.assertEqual(V["stats"]([6,9,3]),dict(min=3,median=6,max=9))
        self.assertAlmostEqual(V["angle"]([0,1,0],[0,0,1]),90)

    def test_missing_pair(self):
        actor=dict(valid="0",paired="0",gbuffer="1",lod="full")
        camera=dict.fromkeys("generation ticket submission bindQpc beginQpc endQpc submitQpc ordered mode".split(),"0")
        camera.update(draw="",lens="")
        self.assertFalse(V["actor_gate"](actor,camera))
        for key in camera:
            with self.subTest(key=key),self.assertRaises(ValueError):
                V["actor_gate"](actor,{**camera,key:"1"})
        self.assertTrue(V["actor_gate"]({**actor,"valid":"1","paired":"1"},camera))

    def test_trainer(self):
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp)/"session-99"
            folder.mkdir()
            log="AC TEST seat HUD requested armMs=6000\n"
            for i in (42,43):
                (folder/f"inspect-{i:03}.txt").write_text(f"{10*i}\n{5*i}\nTRAINER_DONE\n","ascii")
                log+=f"Inspection {i} ready frame={10*i} stage=3\n"
            log+="Inspection closed after 43 images\n"
            (folder/"auto-ac-test-error.json").write_text(json.dumps(dict(pid=99,
                reason="TRAINER_DONE: expected target_candidate, got unknown",requests_used=42,latest_image=43)),"ascii")
            r=V["preflight"](folder,log)
            self.assertIsNone(r["target"])
            self.assertFalse(r["eligible_for_projection"])
            self.assertIsNone(V["preflight"](folder,log+"AC TEST OPERATION combat window "))
            with self.assertRaises(ValueError):
                V["preflight"](folder,log.replace("frame=420","frame=428"))
            (folder/"display.ac6hud").touch()
            with self.assertRaises(ValueError):
                V["preflight"](folder,log)

    def tail(self,reason,count):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        folder=Path(tmp.name)/"session-99"
        folder.mkdir()
        text="AC TEST seat HUD requested trigger=first-turn\nAC TEST OPERATION route, reviewed\n"
        for i in range(41,42+count):
            stage="TRAINER_DONE" if i>41 else "TRAINER_RESUME"
            (folder/f"inspect-{i:03}.txt").write_text(f"{i*20}\n{i*1500}\n{stage}\n","ascii")
            text+=f"Inspection {i} ready frame={i*20} stage=3\n"
            if i==41:
                text+=f"Inspection accepted one step on frame {i*20} stage=3\n"
            if i<41+count:
                body=b"CAPTURE" if i>41 else b"TRAINER_RESUME 1234567890abcdef"
                (folder/f"inspect-{i:03}-{i*1500}.req.used").write_bytes(body)
        text+=f"Inspection closed after {41+count} images\n"
        (folder/"auto-ac-test-error.json").write_text(json.dumps(dict(pid=99,reason=reason,
            requests_used=40+count,latest_image=41+count)),"ascii")
        return folder,text

    def test_held_capture_only(self):
        for reason,length in (("trainer target timeout",7),("unconfirmed trainer landing",4)):
            d,text=self.tail(reason,length)
            report=V["preflight"](d,text)
            self.assertEqual(report["status"],"held")
            self.assertEqual(len(report["inspection"]),length)
            for flag in ("owner_known","lock_verified","tracking_identified","eligible_for_projection"):
                self.assertFalse(report[flag])
            self.assertIsNone(report["measurement"])
            self.assertIsNone(report["target"])

    def test_held_inconsistent_session(self):
        d,text=self.tail("trainer target timeout",7)
        for invalid in (text.replace("42 ready","43 ready"),text.replace("frame=820 stage=3","frame=819 stage=3"),
                        text+"Inspection accepted one step on frame 920 stage=3\n",
                        text+"AC TEST recording accepted on image 48 frame 960\n"):
            with self.assertRaises(ValueError):
                V["preflight"](d,invalid)
        for name in ("inspect-048-72000.req.used","inspect-049.txt","view-timing.tsv","ac-test.start.used"):
            path=d/name
            path.touch()
            with self.assertRaises(ValueError):
                V["preflight"](d,text)
            path.unlink()
        (d/"inspect-043-64500.req.used").write_bytes(b"TRAINER_HUD")
        with self.assertRaisesRegex(ValueError,"expected capture only"):
            V["preflight"](d,text)


class B8Span(unittest.TestCase):
    def setUp(self):
        pose=[-1,0,0,0,1,0,0,0,-1,0,7,.3]
        # Same position as previous, but a 90 degree yaw in the readback.
        current=[0,0,-1,0,1,0,1,0,0,0,7,.3]
        self.old=dict(zip(V["CAM"],pose+[.7853981634]),coreFrame=49,qpc=80,valid="1")
        self.new=dict(zip(V["CAM"],current+[.7853981634]),coreFrame=50,qpc=240,valid="1")
        self.v=dict(coreFrame=50,qpc=240,writeQpc=200,readQpc=205,unmatchedWrites=2,
                    intervalValid=1,switches=0,reads=1,writes=1,writeOrder=3,readOrder=4,
                    clean=0,frequency=1000,beginQpc=100)
        self.a=dict(coreFrame=50,qpcFrequency=1000,generation=61,ticket=2,submission=6515,submitQpc=190,
                    model="8070",lod="full",paired="1",valid="1",b4EndQpc=132,b5BeginQpc=150)
        self.row=dict.fromkeys(V["S"]["FIELDS"],0)
        self.row.update(coreFrame=50,qpc=240,source=49,writeQpc=200,readQpc=205,
            unmatched=2,otherWrites=2,generation=61,ticket=2,submission=6515,bindQpc=130,
            beginQpc=140,endQpc=145,submitQpc=190,ordered=1,stage=5,extended=2,finite=7,
            perspective=3,affine=1,lens=3,compatible=1,rigid=1,viewInverse=1,
            projectionInverse=1,orientation=1,clipSign=1,focalY=2.41421356,
            inversePose=",".join(map(str,pose)))
        self.seat=self.row | dict(sourceQpc=80,original=",".join(map(str,pose[:9]+[0,12,27,.7853981634])),
                                readback=",".join(map(str,current+[.7853981634])))
        self.receipt=dict(clocks=self.v | dict(mode=0),original=pose+[.7853981634],
                          readback=current+[.7853981634],held=["unmatched-camera-writes","missing-b8-view"])

    def diagnostic(self,**changes):
        return V["b8_diagnostic"](self.row | changes,self.v,self.a,self.old,self.new,self.seat)

    def test_previous_not_position_only(self):
        d=self.diagnostic()
        self.assertEqual(d["matches"],["previous"])
        self.assertEqual(d["errors"]["readback"]["position_mm"],0)
        self.assertGreater(d["errors"]["readback"]["axis"],1)
        self.assertAlmostEqual(d["unit_clip_vfov_deg"],45,places=5)
        self.assertFalse(d["vp_reciprocal"] or d["projection_authorized"])
        r=V["observations"](self.receipt,d)
        self.assertEqual(r["held"],["unmatched-camera-writes","b8-inverse-only-ambiguous-lens"])
        self.assertNotIn("scene_fx",r)
        self.assertIn("missing-b8-view",self.receipt["held"])
        self.assertEqual(V["b8_summary"]([r])["inverse_orientation"],{"direct":1})

    def test_no_record_vs_record_without_inverse(self):
        old=V["observations"](self.receipt)
        self.assertEqual(old["b8"]["status"],"no-record")
        d=self.diagnostic(orientation=0,inversePose="",clipSign=0,focalY=0,
                          viewInverse=0,projectionInverse=0)
        r=V["observations"](self.receipt,d)
        self.assertEqual(d["status"],"no-inverse")
        self.assertNotIn("missing-b8-view",r["held"])
        self.assertFalse(d["projection_authorized"])
        self.assertIsNone(V["b8_summary"]([old,r])["unit_clip_vfov_deg"])

    def test_transpose_and_fov_are_independent(self):
        d=self.diagnostic(affine=2,rigid=2,compatible=2,orientation=2,viewInverse=2,
                          projectionInverse=2,translation1=7.5)
        self.assertEqual(d["inverse_orientation"],"transposed")
        self.assertAlmostEqual(d["unit_clip_vfov_deg"],45,places=5)
        self.assertEqual(d["translation_error"],7.5)
        self.assertFalse(d["projection_authorized"])
        shifted=self.diagnostic(focalY=1)
        self.assertAlmostEqual(shifted["vfov_delta_deg"]["original"],45,places=5)
        self.assertFalse(shifted["projection_authorized"])

    def test_matches_cannot_promote_a_view(self):
        # Even a full current pose match plus a reciprocal VP cannot
        # disambiguate lens mask 3 or convert a mode-zero receipt.
        d=self.diagnostic(inversePose=self.seat["readback"].rsplit(",",1)[0],vpInverse=1)
        self.assertEqual(d["matches"],["readback"])
        self.assertTrue(d["vp_reciprocal"])
        self.assertFalse(d["projection_authorized"])
        result=V["observations"](self.receipt,d)
        self.assertEqual(result["mode"],0)
        self.assertIn("b8-inverse-only-ambiguous-lens",result["held"])
        self.assertNotIn("scene_cx",result)

    def test_no_reciprocal_view_is_not_a_missing_row(self):
        d=self.diagnostic(viewInverse=0,rotationOnly=1,projectionInverse=0)
        self.assertEqual(d["status"],"inverse-only")
        self.assertFalse(d["view_reciprocal"])
        self.assertTrue(d["rotation_only"])
        self.assertFalse(d["projection_authorized"])

    def test_unpaired_and_mixed_tickets(self):
        for changed in [dict(qpc=245),dict(source=48),dict(submission=6516),dict(ticket=5),
                        dict(orientation=2),dict(focalY="nan"),dict(inversePose="")]:
            with self.subTest(changed=changed),self.assertRaises(ValueError):
                self.diagnostic(**changed)
        self.a["paired"]="0"
        for key in ("generation","ticket","submission","mode","bindQpc","beginQpc","endQpc","submitQpc","ordered"):
            self.seat[key]=0
        self.receipt["held"].append("no-paired-actor")
        solo=self.diagnostic(mode=2,lens=1)
        self.assertFalse(solo["paired"] or solo["projection_authorized"])
        self.assertIn("no-paired-actor",V["observations"](self.receipt,solo)["held"])
        self.a["qpcFrequency"]=900
        with self.assertRaises(ValueError):
            self.diagnostic(mode=2,lens=1)


if __name__=="__main__":
    unittest.main()

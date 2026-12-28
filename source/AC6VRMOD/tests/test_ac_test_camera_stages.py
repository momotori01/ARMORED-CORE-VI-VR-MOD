"""Offline camera comparison. Optional archives: 55540, 33128 and 53000."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_camera_stages as stages

folders=[]
while len(sys.argv)>1 and Path(sys.argv[-1]).name.startswith("ac-test-"):
    folders.insert(0,Path(sys.argv.pop()))


class CameraStages(unittest.TestCase):
    eye=[-1,0,0,0,1,0,0,0,-1,0,0,0,math.pi/4]

    def test_no_change(self):
        r=stages.components(self.eye,self.eye,[0,0,-10],[960,540])
        self.assertEqual(r["average_change_px"],{x:[0.,0.] for x in ("x","height","z","axes")})

    def test_height_sign(self):
        moved=self.eye.copy()
        moved[10]=1
        effects=stages.components(self.eye,moved,[0,0,-10],[960,540])["average_change_px"]
        self.assertAlmostEqual(effects["height"][1],54/math.tan(math.pi/8))
        self.assertEqual(effects["axes"],[0,0])

    def test_fov_not_fitted(self):
        with self.assertRaises(ValueError):
            stages.components(self.eye,self.eye[:-1]+[1.],[0,0,-10],[960,540])

    def test_behind_or_outside(self):
        a=stages.project(self.eye,[0,0,1],[960,540])
        self.assertFalse(a["visible"])
        self.assertIsNone(a["delta_px"])
        self.assertFalse(stages.project(self.eye,[15,0,-1],[960,540])["visible"])

    def test_bad_source(self):
        r=dict(qpc="10",frame="1",model="8070",valid="1",ownerKnown="0",xrTime="0",unitsPerMetre="1")
        v=dict(qpc="10",coreFrame="1",candidateSameFrame="1")
        for field,value in (("qpc","9"),("model","1010"),("valid","0"),("frame","0")):
            with self.subTest(field=field),self.assertRaises(ValueError):
                stages.seat_camera({**r,field:value},v,self.eye[-1])

    def test_clocks(self):
        view=dict(qpc=90,coreFrame=50,frequency=10000,writeQpc=60,readQpc=65,poseEndQpc=93)
        draw=dict(view,generation=3,ticket=1,submission=9,bindQpc=10,beginQpc=20,endQpc=30,submitQpc=55)
        player=dict(draw,qpcFrequency=10000,model="8070",valid="1",b4BindQpc=10,b4BeginQpc=11,b4EndQpc=15)
        ev=dict(coreFrame=50,frequency=10000,seatGeneration=3,seatSerial=9,finalSeatMatch="1",seatQpc=70,pairQpc=72)
        self.assertEqual(stages.compare_clock(50,view,draw,ev,player)["seatQpc"],70)
        for field,value in (("seatQpc",40),("seatSerial",8),("coreFrame",49),("pairQpc",68),
                            ("frequency",20000),("finalSeatMatch","0")):
            with self.subTest(field=field),self.assertRaises(ValueError):
                stages.compare_clock(50,view,draw,{**ev,field:value},player)

    def test_no_coordinates_without_same_b8(self):
        proof=dict(session="test",frame=3,qpc=87)
        event=dict(proof,candidates={},trainer_matrix_verified=False,matrix_source=None)
        for status in ("not_recorded","not_at_hud","different","incomplete"):
            held=dict(event,actor_b8=dict(proof,status=status),held_reason=status)
            self.assertEqual(stages.comparison_mode(held),"timing_only")
            with self.assertRaises(ValueError):
                stages.comparison_mode(dict(held,candidates={"b5_slot13":{}}))
        pair=dict(proof,status="same",comparison=dict(numeric_equal=True,different=[]))
        event.update(held_reason=None,matrix_source="1010_equal_to_8070_all_six",
                     actor_b8=pair,trainer_matrix_verified=True,candidates={"b4":{},"b5_slot13":{}})
        self.assertEqual(stages.comparison_mode(event),"paired_b8")
        for bad in (dict(pair,qpc=88),dict(pair,comparison=dict(numeric_equal=True,different=["vp"])),
                    dict(pair,comparison=dict(numeric_equal=False,different=[]))):
            with self.assertRaises(ValueError):
                stages.comparison_mode(dict(event,actor_b8=bad))
        with self.assertRaises(ValueError):
            stages.comparison_mode(dict(event,candidates={"b4":{}}))

    def test_write_receipts_are_exclusive(self):
        t=dict(endQpc=20,submitQpc=25,seatQpc=30,pairQpc=40,writeQpc=50,b4EndQpc=15)
        a=dict(visits="1",rootReadQpc="31",pairReadQpc="40",rootEqual="1",pairEqual="1",
               rootGeneration="4",rootTicket="7",rootSubmit="30")
        p=dict(coreFrame="12",generation="4",ticket="7",submission="30")
        h=dict(p,readyQpc="31",raw="1",step="1",previousRaw="1",source="11",
               b4EndQpc="15",submitQpc="25",newX="0",newY="0",newZ="0",newYaw="0",flags="128")
        def check(clock=t,access=a,shadow=h):
            return stages.current_timing(clock,access,shadow,p,self.eye)
        self.assertEqual(check(),"offered_after_scene_before_write")
        miss=dict(t,seatQpc=60,pairQpc=70)
        self.assertEqual(check(miss,dict(a,rootReadQpc="0",pairReadQpc="0",rootEqual="0",pairEqual="0"),
                               dict(h,raw="0",readyQpc="0")),"missed_write")
        for clock in (miss,dict(t,seatQpc=50),dict(t,pairQpc=51),dict(t,endQpc=32)):
            with self.assertRaises(ValueError):
                check(clock)
        for key,value in (("pairEqual","0"),("rootTicket","9"),("pairReadQpc","41"),("visits","2")):
            with self.assertRaises(ValueError):
                check(access=dict(a,**{key:value}))
        with self.assertRaises(ValueError):
            check(shadow=dict(h,newX="1"))

    @unittest.skipUnless(folders,"optional 55540, 33128 and 53000")
    def test_measured_turns(self):
        self.assertEqual(len(folders),len(set(folders)))
        for folder in folders:
            with self.subTest(session=folder.name):
                data=stages.audit(folder)
                k,n,early,qpc,copy={55540:(9898,224,183,339320605864,24.1298),
                    33128:(9146,247,219,304049772602,25.2763),
                    53000:(9621,271,249,354463300445,23.1517)}[int(folder.name.split("-")[-1])]
                self.assertEqual((data["frame"],data["intervals"],data["write_rows"]),(k,n,n))
                self.assertEqual(data["qpc"],qpc)
                self.assertEqual(data["seat_before_write"],early)
                self.assertAlmostEqual(data["read_to_next_b8_copy_ms"],copy,places=4)
                self.assertEqual(data["b8_before_write"],n)
                self.assertEqual(data["b4_end_before_b8_copy"],n)
                self.assertEqual(data["seat_before_b8_copy"],0)
                self.assertEqual(data["b4_end_before_bind"],0)
                self.assertFalse(any(data[key] for key in ("projection_authorized","live_publish",
                    "owner_known","target_verified","game_camera_build_time_known","hud_build_time_known")))
                if k!=9621:
                    self.assertEqual(data["mode"],"timing_only")
                    self.assertEqual(data["held_reason"],"not_recorded")
                    self.assertEqual(data["current_timing"],"missed_write")
                    self.assertGreater(data["relative_to_write_ms"]["seatQpc"],0)
                    self.assertFalse(data["trainer_matrix_verified"])
                    self.assertIsNone(data["matrix_source"])
                    self.assertIsNone(data["marker"])
                    self.assertEqual(data["candidates"],{})
                    continue
                self.assertEqual(data["mode"],"paired_b8")
                self.assertEqual(data["current_timing"],"offered_after_scene_before_write")
                self.assertAlmostEqual(data["relative_to_write_ms"]["seatQpc"],-.5601,places=4)
                self.assertTrue(data["trainer_matrix_verified"])
                self.assertEqual(data["actor_b8"]["status"],"same")
                self.assertIsNone(data["held_reason"])
                self.assertEqual(set(data["candidates"]),{"b4","b5_slot13"})
                a=data["candidates"]["b5_slot13"]
                self.assertAlmostEqual(a["decomposition"]["native"][1],1.65276,places=4)
                self.assertFalse(a["prior_offer_or_current_read"]["visible"])
                self.assertFalse(a["current_offer_after_scene"]["visible"])
                self.assertNotIn("unavailable_same_frame",a)
                self.assertAlmostEqual(a["measured_scene_delta_px"][0],.08905,places=4)
                self.assertAlmostEqual(a["measured_scene_delta_px"][1],-14.21704,places=4)
                self.assertAlmostEqual(data["candidates"]["b4"]["measured_scene_delta_px"][1],-18.20367,places=4)


if __name__=="__main__":
    unittest.main()

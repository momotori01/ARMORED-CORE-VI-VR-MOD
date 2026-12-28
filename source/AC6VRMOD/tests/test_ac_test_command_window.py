"""Synthetic clocks only. No processes, camera changes or GPU work."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_command_window as replay


def fixture():
    p=dict(old_pose=10,cmd_lower=11,cmd_upper=12,bind=22,b4=24,b8=25,
           submit=26,write=28,read=29,entry=30,pose_begin=31,pose_end=34,
           later_lower=35,later_upper=36,draw_bind=45,draw_b4=46,draw_b8=50,next_write=52)
    obs=dict(zip(replay.WINDOW,(102,4,5,77,39,40,42,45,48,50,"slice")))
    scene=dict(coreFrame=102,generation=4,ticket=5,submission=77,bindQpc=45,beginQpc=48,
               endQpc=50,ordered=1,orientation=1,viewInverse=1,projectionInverse=1)
    return p,obs,scene


class TestCommandWindow(unittest.TestCase):
    def test_read_is_not_confirmation(self):
        p,_,_=fixture()
        r=replay.compare(p,1000)
        self.assertTrue(r["b4_before_write"] and r["submit_before_write"])
        self.assertFalse(r["same_frame_confirmed_before_write"])
        self.assertFalse(r["same_frame_confirmed_before_read"])
        self.assertEqual(r["confirmed_to_draw_bind_ms"],11)
        self.assertTrue(r["next_command_before_binding"])
        r=replay.compare(dict(p,submit=30),1000)
        self.assertFalse(r["submit_before_write"])
        self.assertEqual(r["submit_to_write_ms"],-2)

    def test_fail_closed(self):
        p,_,_=fixture()
        for edit in [dict(read=28),dict(entry=0),dict(submit=36),dict(draw_b8=52),dict(cmd_upper=10)]:
            with self.assertRaises(ValueError):
                replay.compare(dict(p,**edit),1000)
        with self.assertRaises(ValueError):
            replay.compare(p,0)
        self.assertEqual(replay.summarize([])["n"],0)

    def test_dpt_upper_bound_and_distinct_upload(self):
        p,obs,scene=fixture()
        rows=[dict(observation=replay.availability(dict(obs,status=k),scene,p,1000))
              for k in ("slice","pose","different","actor","pass","order","scene")]
        self.assertEqual(rows[0]["observation"]["earlier_than_gbuf_start_ms"],6)
        self.assertEqual(rows[0]["observation"]["confirmed_to_dpt_end_ms"],8)
        report=replay.bounds(rows)
        self.assertEqual(report["matching_camera"]["before_gbuf_binding"],2)
        self.assertEqual(report["same_upload_slice"]["n"],1)
        self.assertFalse(report["generation_timestamp_proven"])
        self.assertEqual(replay.bounds([])["matching_camera"]["n"],0)

    def test_mismatch_and_clock_reuse(self):
        p,obs,scene=fixture()
        for edit in [dict(dptEnd=48),dict(generation=5),dict(ticket=0),dict(coreFrame=101),
                     dict(submission=99),dict(gbufBind=47),dict(status="accepted")]:
            with self.assertRaises(ValueError):
                replay.availability(dict(obs,**edit),scene,p,1000)
        for edit in [dict(orientation=2),dict(viewInverse=0),dict(ordered=0)]:
            with self.assertRaises(ValueError):
                replay.availability(obs,dict(scene,**edit),p,1000)
        self.assertEqual(replay.availability(dict(obs,dptBegin=29,dptBind=25),scene,p,1000)["status"],
                         "not_after_read")

    def test_single_actor_stays_separate(self):
        p,obs,scene=fixture()
        solo=dict(obs,status="solo-slice")
        sample=replay.availability(solo,scene,p,1000,paired=False)
        report=replay.bounds([dict(observation=sample)])
        self.assertEqual(report["solo_camera"]["n"],1)
        self.assertEqual(report["solo_same_upload_slice"]["n"],1)
        self.assertEqual(report["matching_camera"]["n"],0)
        for row,pair,other in ((obs,False,False),(solo,True,True),(solo,False,True)):
            with self.assertRaises(ValueError):
                replay.availability(row,scene,p,1000,paired=pair,other=other)


if __name__=="__main__":
    unittest.main()

from pathlib import Path
import math
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_rigid_delay as delay


def camera(x,angle=0):
    a=math.radians(angle);c=math.cos(a);s=math.sin(a)
    return ((x,7.260576,0),(-c,0,-s),(0,1,0),(s,0,-c))


def stamps():
    return dict(source_b4=5,source_present=7,source_confirmed=9,command_lower=10,command_upper=11,
                callback_b4=19,callback_b5=20,callback_submit=22,callback_write=23,callback_read=24,
                callback_present=25,interval=26,callback_check=27,callback_confirmed=28,
                scene_bind=36,draw_b4=37,scene_begin=38,scene_end=39,draw_submit=40,draw_write=41,
                draw_present=42,draw_check=43,draw_confirmed=44)


class DelayTest(unittest.TestCase):
    def test_clock_budget_telescopes(self):
        r=delay.chronology(stamps(),1000)
        self.assertEqual(r["b4_age_ms"],33)
        self.assertEqual(sum(r[k] for k in ("source_b4_to_present_ms","source_present_to_confirm_ms",
                         "confirm_to_write_ms","write_to_read_ms","read_to_interval_ms","interval_to_draw_ms")),
                         r["b4_age_ms"])
        self.assertEqual(r["newer_b5_before_write_ms"],3)
        self.assertEqual(r["newer_check_after_write_ms"],4)
        self.assertEqual(r["same_check_after_scene_ms"],4)

    def test_ambiguity_and_late_submit(self):
        p=stamps()
        self.assertLess(delay.chronology(dict(p,callback_submit=25),1000)["newer_submit_before_write_ms"],0)
        for values in (dict(callback_read=23),dict(source_b4=0),dict(callback_b5=24),dict(scene_end=44),
                       dict(draw_check=40),dict(scene_bind=39)):
            with self.assertRaises(ValueError):delay.chronology(dict(p,**values),1000)
        with self.assertRaises(ValueError):delay.chronology(p,0)

    def test_measured_mean_can_add_lag(self):
        p=[camera(x) for x in range(4)]
        r=delay.motion(p,p[1:])
        self.assertEqual(r["phase"],"moving")
        self.assertEqual(r["rotated_eye_offset_m"],0)
        self.assertEqual(r["prior_halfstep_effect_m"],.5)
        self.assertEqual(r["seat_m"],2)
        rest=delay.motion([p[1]]*4,[p[1]]*3)
        self.assertEqual(rest["phase"],"settled")
        self.assertEqual(rest["prior_halfstep_effect_m"],0)

    def test_signed_yaw_wrap(self):
        p=[camera(0,d) for d in (160,170,-170,-165)]
        r=delay.motion(p,p[1:])
        self.assertAlmostEqual(r["older_yaw_deg"],20)
        self.assertAlmostEqual(r["newer_yaw_deg"],5)
        self.assertAlmostEqual(r["yaw_deg"],25)
        self.assertEqual(r["phase"],"turn")


if __name__=="__main__":
    unittest.main()

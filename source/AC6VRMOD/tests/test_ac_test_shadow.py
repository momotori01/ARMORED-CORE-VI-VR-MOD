from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_shadow as s


def pose(x=0,angle=0):
    return (x,7.260576,.33),angle


def frame(k,old,latest,**changes):
    return dict(write=k,old=pose(old),latest=pose(latest),target=pose(latest+.2),
                after=True,state="copied_equal",continuity=True,age_ms=1,same_refs=True)|changes


class Replay(unittest.TestCase):
    def test_wrap_and_bound(self):
        r=frame(10,0,1)
        r.update(old=pose(0,179),latest=pose(1,-177))
        p,used=s.choose(r,"strict-bounded")
        self.assertTrue(used)
        self.assertLessEqual(s.gap(p,r["old"])[0],s.BUDGET_M+.00001)
        self.assertLessEqual(s.gap(p,r["old"])[1],s.BUDGET_DEG+.00001)
        self.assertGreater(p[1],179)

    def test_no_advance_without_proof(self):
        for change in (dict(age_ms=0),dict(age_ms=10),dict(state="seat_late"),dict(continuity=False),
                       dict(same_refs=False),dict(state="callback_not_observed")):
            r=frame(10,0,.01,**change)
            for profile in ("strict-bounded","strict-direct"):
                self.assertEqual(s.choose(r,profile),(r["old"],False))

    def test_new_copy_cannot_cross_missing_frame(self):
        rows=[frame(10,0,.4),frame(11,.4,.8,state="seat_late"),frame(12,.8,1.2)]
        raw=s.replay(rows,"raw")
        self.assertTrue(raw[1]["repeated"])
        self.assertAlmostEqual(raw[2]["extra_m"],.4)
        limited=s.replay(rows,"strict-bounded")
        self.assertFalse(limited[1]["repeated"])
        self.assertAlmostEqual(limited[2]["extra_m"],.025)
        self.assertNotIn("switch",s.replay(rows[::2],"raw")[1])

    def test_cpp_comparison(self):
        row=dict(zip(s.SHADOW,("101 100 26 24 20 22 61 2 92 0 1 0 0 0 7.260576 .33 0 "
                               ".01 7.260576 .33 0 .01 0").split()+[""]*4))
        events=[frame(101,0,.01)]
        access={101:dict(visits="1",writeQpc="26",rootReadQpc="24")}
        times={101:row}
        def check(**changes):
            return s.cross_check({101:row|changes},events,times,access)
        self.assertEqual(check()["zero_flags"],1)
        for edit in (dict(writeQpc="25"),dict(ticket="3"),dict(newYaw="1"),dict(deltaM=".2"),
                     dict(source="99"),dict(flags="32"),dict(step="1"),dict(previousRaw="1")):
            with self.subTest(edit=edit),self.assertRaises(ValueError):
                check(**edit)
        events[0]["state"]="selector_conflict"
        with self.assertRaises(ValueError):
            check()


if __name__=="__main__":
    unittest.main()

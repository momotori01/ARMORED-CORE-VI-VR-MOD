"""Run with an optional --recording PATH for the captured PID53000 regression."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_strafe_acceptance as check

recording = None


def trace():
    # A fast turn settles back to centre. Readback and B8 follow the body.
    angles=[0.,0.,39.,90.,90.,0.,0.,0.,0.,0.,0.]
    return [dict(f=i+10, q=i*50+1, draw_q=i*50+2, yaw=yaw, native=0.,
                 x=i*.25, z=0., paired=True, references=[0.,0.,0.],
                 readback=angles[max(i-1,0)], draw=angles[max(i-2,0)], age=101.)
            for i,yaw in enumerate(angles)]


def measure(rows):
    return check.summarize(rows, -1, 32, 120, 155, 1000)


class Acceptance(unittest.TestCase):
    def test_transient_despite_matched_tail(self):
        phase=measure(trace())
        self.assertTrue(phase["rejection"])
        self.assertEqual(phase["tail_native_error_deg"],0.)
        self.assertEqual(phase["paired_violation"]["draw_deg"],0.)
        self.assertEqual(phase["paired_violation"]["drawn_at"]["yaw_deg"],39.)

    def test_camera_or_uncertain_phase(self):
        for key,value in [("native",5.),("references",[0.,39.,90.]),("paired",False)]:
            rows=trace()
            for r in rows[2:5]:
                r[key]=value
            self.assertFalse(measure(rows)["rejection"])
        rows=trace()
        rows[3]["paired"]=False
        self.assertFalse(measure(rows)["rejection"])

    def test_wrong_side_or_already_misaligned(self):
        rows=trace()
        rows[0]["yaw"]=90.
        self.assertFalse(measure(rows)["rejection"])
        rows=trace()
        for r in rows:
            r["x"]=-r["x"]
        self.assertFalse(measure(rows)["rejection"])

    def test_stable_heading_and_wrap(self):
        rows=trace()
        for row in rows:
            row.update(yaw=-179.,native=179.,references=[179.]*3,x=-row["x"])
        phase=measure(rows)
        self.assertFalse(phase["rejection"])
        self.assertEqual(phase["peak"]["native_error_deg"],2.)

    def test_missing_or_duplicate(self):
        for bad in ("f","q"):
            rows=trace()
            rows[3][bad]=rows[2][bad]
            with self.assertRaises(ValueError):
                measure(rows)
        with self.assertRaises(ValueError):
            measure(trace()[:-2])

    def test_pulses(self):
        edges=[dict(phase=i,direction=-1 if i<3 else 1,mark=m,qpc=i*500+j*50,frame=10*i+j)
               for i in range(1,5) for j,m in enumerate(("first","last","neutral"))]
        trial=[dict(read_mask=i,valid=1,eligible=1,pads=0) for i in (0,1,3,7,15)]
        self.assertEqual(len(check.pulses(edges,trial)),4)
        for key,v in [("phase",2),("direction",1),("qpc",0),("frame",0)]:
            bad=list(edges)
            bad[2]=dict(bad[2],**{key:v})
            with self.assertRaises(ValueError):
                check.pulses(bad,trial)
        for change in (dict(eligible=0),dict(valid=0),dict(pads=1),dict(read_mask=-1)):
            with self.assertRaises(ValueError):
                check.pulses(edges,trial[:-1]+[dict(trial[-1],**change)])

    def test_recording(self):
        if recording is None:
            self.skipTest("provide --recording for PID53000")
        result=check.inspect(recording)
        self.assertEqual(result["status"],"not_met")
        self.assertFalse(result["owner_confirmed"] or result["lock_confirmed"] or result["fcs_confirmed"])
        p=result["phases"]
        self.assertEqual([r["rejection"] for r in p],[True,False,False,False])
        self.assertEqual([r["paired_count"] for r in p],[6,0,0,0])
        self.assertEqual([r["first_turn"]["frame"] if r["first_turn"] else None for r in p],
                         [9620,None,9726,None])
        first=p[0]["paired_violation"]
        self.assertLess(p[0]["last_input_ms"],first["b4_ms"])
        self.assertLess(first["b4_ms"],p[0]["neutral_ms"])
        self.assertEqual(first["drawn_at"]["frame"],9622)
        self.assertAlmostEqual(first["drawn_at"]["age_ms"],51.6973,places=3)
        self.assertAlmostEqual(first["native_error_deg"],39.47335,places=4)
        self.assertAlmostEqual(first["drawn_at"]["yaw_deg"],first["yaw_deg"],places=4)
        self.assertTrue(all(r["native_drift_deg"]<.001 and r["tail_draw_error_deg"]<.01
                            and r["tail_native_error_deg"]>89 for r in p))
        self.assertEqual([r["kind"] for r in result["turns"]],["quarter","half"])


if __name__=="__main__":
    if "--recording" in sys.argv:
        i=sys.argv.index("--recording")
        recording=Path(sys.argv[i+1])
        del sys.argv[i:i+2]
    unittest.main()

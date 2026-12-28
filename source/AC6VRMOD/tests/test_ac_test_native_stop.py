"""CPU-only. Optional real record plus an in-memory synthetic slot. No captured HUD is relabelled on disk."""
import sys
from pathlib import Path
from unittest import TestCase,main,skipUnless
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_native_stop as s

record=Path(sys.argv.pop()) if sys.argv[-1].endswith("-35620") else None


class NativeStop(TestCase):
    def test_not_a_matched_layer(self):
        for key,value in (("matched",1),("coreFrame",2),("qpc",101),("present",60),("dropped",1)):
            m=dict(coreFrame=1,qpc=100,present=61,matched=0,dropped=0,rows=1,back=1)
            m[key]=value
            with self.subTest(key=key),self.assertRaisesRegex(ValueError,"wrong pass stamp"):
                s.unmatched(m,[{}],1,100)

    @skipUnless(record,"optional 35620 replay")
    def test_closed_capture(self):
        r=s.inspect(record)
        self.assertFalse(r["diagnostic_timing_verified"])
        self.assertFalse(r["native_capture_verified"])
        self.assertEqual((r["stop"]["frame"],r["frames_checked"],r["ms"]),(9971,21,[5907,5938]))

    @skipUnless(record,"optional 35620 replay")
    def test_synthetic_pass_only(self):
        original=s.n.hud.read_log(record/"AC6VR.log",record)
        extra=("\nAC TEST native rejection core=9971 elapsed=5188 qpc=333291872159 prior=9970 dtMs=47 reason=forward-step only=1 position=0.23424747 forward=1.34974428 checked=9970 mask=1 denied=1 watch=1\n"
               "AC TEST native stopped passes stage=begin core=9990 elapsed=5907 qpc=333299106054 sample=191 clean=1 matched=0\n"
               "AC TEST native stopped passes stage=finish core=9991 elapsed=5938 qpc=333299458805 sample=192 clean=1 matched=0\n")
        # Copy only an existing command sequence into a mock response, never publish it.
        m,rows=s.draws.load(record/"hud-passes-9857.tsv")
        synthetic=dict(m,present=61,coreFrame=9991,qpc=333299458805)
        with patch.object(s.draws,"load",return_value=(synthetic,rows)):
            with patch.object(s.n.hud,"read_log",return_value=original+extra):
                report=s.inspect(record)
                self.assertTrue(report["diagnostic_timing_verified"])
                for key in ("native_capture_verified","seat_capture_verified","projection_authorized",
                            "tracking_proven","live_publish","human_input_proven"):
                    self.assertFalse(report[key])
            with patch.object(s.n.hud,"read_log",return_value=original+extra.replace("denied=1","denied=0")):
                with self.assertRaises(ValueError):
                    s.inspect(record)
        with self.assertRaises(ValueError):
            s.draws.ui_writers(synthetic,rows)


if __name__=="__main__":
    main()

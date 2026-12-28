"""No early pose is used or manufactured when a callback is missing."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_root_timeline as x


class RootTimeline(unittest.TestCase):
    def setUp(self):
        self.row = dict(self_selector="same-references")
        self.receipt = dict(seatQpc=80, finalSeatMatch=1)
        self.access = dict(visits=1, rootReadQpc=90, rootEqual=1)

    def status(self, access, **changes):
        return x.status(self.row, access, self.receipt | changes, 100)

    def test_missing_never_imputed(self):
        self.assertEqual(self.status(dict(visits=1, pairEqual=1)), "root_not_in_format")
        missing = dict(visits=1, rootReadQpc=0, rootEqual=0)
        self.assertEqual(self.status(missing), "seat_early_no_root_proof")
        self.assertEqual(self.status(missing | dict(visits=0)), "callback_not_observed")
        self.assertEqual(self.status(missing, seatQpc=100), "seat_tie")
        self.assertEqual(self.status(missing, seatQpc=101), "seat_late")
        self.assertEqual(self.status(missing, seatQpc=0), "seat_missing")

    def test_copy_conflicts(self):
        self.assertEqual(self.status(self.access), "copied_equal")
        self.assertEqual(self.status(self.access | dict(rootEqual=0)), "copy_not_final")
        with self.assertRaises(ValueError):
            self.status(self.access | dict(rootReadQpc=100))
        with self.assertRaises(ValueError):
            self.status(self.access, finalSeatMatch=0)
        self.row["self_selector"]="different-references"
        self.assertEqual(self.status(self.access), "selector_conflict")

    def test_gaps_never_joined(self):
        rows = [dict(frame=k, ms=30*k, state=s) for k,s in
                [(1,"copied_equal"), (2,"copied_equal"), (3,"seat_late"),
                 (4,"copied_equal"), (7,"copied_equal")]]
        self.assertEqual([(e["start"],e["end"]) for e in x.segments(rows)],
                         [(1,2), (3,3), (4,4), (7,7)])

    def test_pulse_order(self):
        p=dict(ms=5000,mask=1,eligible=1,valid=1,pads=0)
        phase=x.phases([p,p|dict(mask=3,ms=5600),p|dict(mask=-1,ms=5900)])
        self.assertEqual([phase(t) for t in (4500,5100,5700,6000)],
                         ["before","left","coast","stopped"])
        with self.assertRaises(ValueError):
            x.phases([p,p|dict(mask=7,ms=6900)])
        with self.assertRaises(ValueError):
            x.phases([p|dict(pads=1)])

    def test_empty_motion(self):
        d=x.describe([])
        self.assertEqual(d["n"],0)
        self.assertIsNone(d["movement_m"]["peak"])
        self.assertIsNone(d["turn_deg"]["magnitude_coverage"])


if __name__=="__main__":
    unittest.main()

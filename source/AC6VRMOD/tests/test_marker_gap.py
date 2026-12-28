"""A UI cue cannot grant a world marker. Optional replay uses existing data only."""
import itertools
import os
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_marker_gap as gap


class Classification(unittest.TestCase):
    def test_veto(self):
        for pair,red,text,visible in itertools.product((None,(42,100),(41,100),(42,99)),
                                                     (False,True),(False,True),(None,False,True)):
            r=gap.classify((42,100),pair,red,text,visible)
            self.assertTrue(r["preserve_native"])
            self.assertFalse(r["transfer"] or r["suppress"])
            if pair!=(42,100):
                self.assertEqual(r["reason"],"ui_without_pair" if red and text else "no_current_pair")
            elif visible is False:
                self.assertEqual(r["reason"],"not_visible")

    def test_reacquisition_is_not_a_target(self):
        for i,found in enumerate([True,False,False,True]):
            stamp=(100+i,500+i)
            r=gap.classify(stamp,stamp if found else None,True,True)
            self.assertEqual(r["reason"],"target_identity_unproven" if found else "ui_without_pair")
            self.assertFalse(r["transfer"])

    def test_incomplete_preview(self):
        self.assertRaises(ValueError,gap.image_flags,b"P6\n640 360\n255\n")


@unittest.skipUnless(os.environ.get("AC6_OFFLINE_53000"),"optional completed PID53000 recording")
class Measured(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder=Path(os.environ["AC6_OFFLINE_53000"])
        cls.result=gap.audit(cls.folder)

    def test_sequence(self):
        r=self.result
        self.assertEqual([k["frame"] for k in r["checks"]],list(range(9621,9847)))
        self.assertEqual(r["solo_frames"],224)
        self.assertEqual(r["preview_samples"],4)
        self.assertEqual(r["both_observed"],4)
        self.assertEqual(r["if_stationary"].get("in_frame",0),0)
        self.assertTrue(all(k["preserve_native"] and not k["transfer"] and not k["suppress"] for k in r["checks"]))
        self.assertEqual(sum(k["paired"] for k in r["checks"]),2)
        hits=[k for k in r["checks"][1:-1] if k["photo"]]
        self.assertEqual([k["frame"] for k in hits],[9652,9705,9750,9796])
        self.assertEqual([k["photo"]["center_x"] for k in hits],[327,346,340,321])
        self.assertLess(max(abs(k["photo"]["x_error_if_stationary"]) for k in hits),.34)

    def test_command_control(self):
        records=self.result["shape_comparison"][9630]
        self.assertTrue(all(r["shape_equal"] for r in records.values()))
        self.assertEqual([k for k,v in records.items() if v["b0_digest_equal"]],[94,95,96])
        self.assertRaises(ValueError,gap.trace,self.folder/"hud-eligibility-9630.tsv",9630,354465161700,0)
        self.assertRaises(ValueError,gap.trace,self.folder/"hud-eligibility-9630.tsv",9630,354465161699,1)

    def test_insufficient_ink(self):
        raw=(self.folder/"manual-0006.ppm").read_bytes()
        self.assertTrue(gap.image_flags(raw)["distance_like"])
        # Drop measured samples in memory. Never compose or save an image.
        for start,end in ((170,195),(204,210)):
            data=bytearray(raw)
            base=len(b"P6\n640 360\n255\n")
            data[base+1920*start:base+1920*end]=bytes(1920*(end-start))
            result=gap.image_flags(data)
            if start==170:
                self.assertIsNone(result)
            else:
                self.assertFalse(result["distance_like"])


if __name__=="__main__":
    unittest.main()

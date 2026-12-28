from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_draw_lag as lag


class DrawLag(unittest.TestCase):
    def test_delta(self):
        matrix=((0,0,0),(1,0,0),(0,1,0),(0,0,1))
        rotated=((3,4,0),(0,0,-1),(0,1,0),(1,0,0))
        distance, angle=lag.error(matrix,rotated)
        self.assertAlmostEqual(distance,5)
        self.assertAlmostEqual(angle,90)

    def test_miss_not_imputed(self):
        unsupported=dict(state="unverified_render_camera")
        valid=dict(state="seat_early_no_root_proof",actual_m=2,actual_deg=4,age_ms=30,paired=True)
        candidate=dict(valid,state="copied_equal",earlier_m=.5,earlier_deg=5)
        result=lag.describe([unsupported,valid,candidate])
        self.assertEqual((result["n"],result["verified"],result["copied"]),(3,2,1))
        self.assertEqual(result["m"]["observed"]["n"],2)
        self.assertEqual(result["m"]["observed_with_copy"]["n"],1)
        self.assertEqual(result["m"]["earlier_with_copy"]["max"],.5)
        self.assertEqual(result["deg"]["worse"],1)

    def test_no_evidence(self):
        result=lag.describe([])
        self.assertEqual(result["m"]["observed"],{})
        self.assertEqual(result["peaks"],[])


if __name__=="__main__":
    unittest.main()

import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_depth_partial as partial


class LimitsTest(unittest.TestCase):
    def test_44740(self):
        a=((-0.00143237,7.260576,.30824447),(-.99143773,0,-.13058013),
           (0,1,0),(.13058013,0,-.99143773))
        b=((-0.02088076,7.260576,.06211261),(.0073971413,0,-.99997264),
           (0,1,0),(.99997264,0,.0073971413))
        result=partial.limits(a,b,a,.7853982,31)
        self.assertEqual(result["failed"],["forward"])
        self.assertAlmostEqual(result["delta_deg"],82.92071,4)
        self.assertEqual(partial.limits(a,a,a,.7853982,100)["failed"],[])
        self.assertEqual(partial.limits(a,a,a,.7853982,101)["failed"],["order"])
        self.assertEqual(partial.limits(a,a,b,.7853982,31)["failed"],["readback"])


if __name__=="__main__":
    unittest.main()

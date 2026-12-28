import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_offer_control as control


class ControlTest(unittest.TestCase):
    def test_assert_later_equality_after_choice(self):
        prev=dict(submission="30",ticket="2",generation="61")
        visit=dict(coreFrame="40",writeQpc="91",visits="1",rootGeneration="61",
                   rootTicket="2",rootReadQpc="90",rootSubmit="31",rootEqual="0")
        shadow=dict(raw="1",writeQpc="91",readyQpc="90",newX="1",newY="2",newZ="3",newYaw="45")
        self.assertTrue(control.copied(40,91,visit,prev))
        with self.assertRaises(ValueError):control.verify(visit,shadow)
        confirmed=dict(visit,rootEqual="1")
        self.assertTrue(control.copied(40,91,confirmed,prev))
        self.assertEqual(control.verify(confirmed,shadow),((1.,2.,3.),45.))
        with self.assertRaises(ValueError):control.verify(confirmed,None)
        with self.assertRaises(ValueError):control.copied(40,90,visit,prev)

    def test_missing_observer_does_not_create_an_offer(self):
        visit=dict(coreFrame="40",writeQpc="0",visits="0",rootReadQpc="0",rootEqual="0")
        self.assertFalse(control.copied(40,91,visit,{}))
        with self.assertRaises(ValueError):
            control.copied(40,91,dict(visit,rootReadQpc="90"),{})


if __name__=="__main__":
    unittest.main()

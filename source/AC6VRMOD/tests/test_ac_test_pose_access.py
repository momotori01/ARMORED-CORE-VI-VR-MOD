import sys
from pathlib import Path
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_pose_access as a


class Probe(unittest.TestCase):
    def setUp(self):
        self.r = dict(coreFrame=12, pairQpc=201, mountQpc=207, finalPairMatch=1, finalMountMatch=1)
        self.v = dict(coreFrame=12, writeQpc=210)
        self.c = dict(coreFrame=12, writeQpc=210, visits=1, pairReadQpc=201, mountReadQpc=207,
                      pairEqual=1, mountEqual=1)

    def test_correlated_copy(self):
        d = a.check(self.c, self.r, self.v)
        self.assertEqual(d["pair_copied_equal"], 1)
        self.assertEqual(d["mount_copied_equal"], 1)
        self.c.update(mountEqual=0)
        self.assertEqual(a.check(self.c, self.r, self.v)["mount_copied_changed"], 1)

    def test_no_silent_promotions(self):
        for edit in (dict(writeQpc=211), dict(coreFrame=13), dict(visits=2), dict(pairReadQpc=0),
                     dict(pairReadQpc=202), dict(mountReadQpc=208), dict(mountReadQpc=0)):
            with self.subTest(edit=edit):
                with self.assertRaises(ValueError):
                    a.check(self.c | edit, self.r, self.v)
        with self.assertRaises(ValueError):
            a.check(self.c, self.r | dict(finalMountMatch=0), self.v)
        with self.assertRaises(ValueError):
            a.check(self.c | dict(writeQpc=207), self.r, self.v | dict(writeQpc=207))

    def test_independent_root(self):
        a = self.c | dict(pairReadQpc=0, mountReadQpc=0, pairEqual=0, mountEqual=0,
                          rootReadQpc=204, rootGeneration=61, rootTicket=2, rootSubmit=51, rootEqual=1)
        r = self.r | dict(seatQpc=201, seatGeneration=61, finalSeatMatch=1, pairQpc=0,
                          finalPairMatch=0, mountQpc=0, finalMountMatch=0)
        actor = dict(coreFrame=12, generation=61, ticket=2, submission=51, valid=1,
                     submitQpc=180, paired=0)
        d = self.read_root(a, r, actor)
        self.assertEqual(d["root_without_final_pair"], 1)
        self.assertEqual(d["pair_copied_equal"], 0)
        for change in (dict(rootReadQpc=210), dict(rootReadQpc=200), dict(rootTicket=3),
                       dict(rootGeneration=63), dict(rootSubmit=52), dict(rootReadQpc=0)):
            with self.assertRaises(ValueError):
                self.read_root(a | change, r, actor)
        with self.assertRaises(ValueError):
            self.read_root(a, r | dict(finalSeatMatch=0), actor)
        self.assertEqual(self.read_root(a | dict(rootEqual=0), r, actor)["root_copied_changed"], 1)

    def read_root(self, row, receipt, actor):
        return a.check(row, receipt, self.v, actor)

    def test_contention_is_unobserved(self):
        self.c.update(visits=0, writeQpc=0, pairReadQpc=0, mountReadQpc=0, pairEqual=0, mountEqual=0)
        d = a.check(self.c, self.r, self.v)
        self.assertEqual(d["unobserved"], 1)
        self.assertEqual(d["pair_not_copied"], 1)
        self.assertEqual(d["mount_not_copied"], 1)


if __name__ == "__main__":
    unittest.main()

"""Synthetic comparisons. No game data required."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_actor_b8 as b


class ActorMatrices(unittest.TestCase):
    def setUp(self):
        self.row = dict(zip(b.FIELDS, ("1 42 medium 61 62 43 100 121 122 5 2 "
                                      "83 84 44 100 141 142 5 2 63 1 same").split(), strict=True))
        self.ids = dict(coreFrame=42, generation=61, ticket=62, submission=43, qpc=151,
                        frequency=10_000_000, bindQpc=100, beginQpc=121, endQpc=122, submitQpc=150)
        self.actors = [dict(model=m, paired="1", valid="1", b5Candidate="1", coreFrame="42",
                            sample="1", lod=lod, generation=g, ticket=t, submission=s,
                            submitQpc="150", qpcFrequency="10000000", b4BindQpc="100",
                            b4BeginQpc="110", b4EndQpc="120")
                       for m, lod, g, t, s in (("8070", "full", "61", "62", "43"),
                                               ("1010", "medium", "83", "84", "44"))]

    def inspect(self):
        return b.compare(b.parse(self.row), self.ids, self.actors, 99)

    def test_match(self):
        self.assertEqual(self.inspect(), dict(numeric_equal=True, byte_equal=True,
                                              different=[], same_submission=False))
        self.row.update(sameBytes="0")
        self.assertFalse(self.inspect()["byte_equal"])

    def test_unequal(self):
        self.row.update(status="different", sameBytes="0", equalMask="47")
        self.assertEqual(self.inspect()["different"], ["viewProjection"])

    def test_incomplete(self):
        for k, v in (("trainerBegin", "99"), ("trainerEnd", "151"), ("trainerTicket", "62"),
                     ("trainerStage", "4"), ("trainerExtended", "1"), ("playerSubmission", "45"),
                     ("playerBegin", "120"), ("equalMask", "64"), ("status", "actor")):
            before = self.row[k]
            self.row[k] = v
            self.assertRaises(ValueError, self.inspect)
            self.row[k] = before
        self.actors.pop()
        self.assertRaises(ValueError, self.inspect)


if __name__ == "__main__":
    unittest.main()

"""A missing trainer is not evidence of a paired or a disambiguated pose."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_pose_continuity as p


class Continuity(unittest.TestCase):
    def test_missing_must_be_bracketed_by_observations(self):
        all_frames = {1, 2, 3, 4}
        self.assertEqual(p.bounded_single(all_frames, {1, 4}, {2, 3}), {2, 3})
        for frames, pairs, follow in (({1, 3, 4}, {1, 4}, {3}), (all_frames, {2, 3, 4}, {1}),
                                      (all_frames, {1, 2, 3}, {4}), (all_frames, {1, 4}, {2})):
            with self.assertRaises(ValueError):
                p.bounded_single(frames, pairs, follow)

    def test_reject_different_resource_or_slot(self):
        a = dict(model="8070", lod="full", valid="0", paired="0", ownerKnown="0",
                 main="4", other="4", validB4="4", reason="b4", gbuffer="1")
        slots = [dict(model="8070", paired="0", slot=i, index=i, status="rigid",
                      generation="61", ticket="2") for i in ("4", "8", "11", "13")]
        p.solo_sample(a, slots, (61, 2), None)
        for change in (dict(generation="62"), dict(ticket="3"), dict(index="5"),
                       dict(paired="1"), dict(model="1010"), dict(status="zero")):
            with self.assertRaises(ValueError):
                p.solo_sample(a, [slots[0] | change, *slots[1:]], (61, 2), None)
        with self.assertRaises(ValueError):
            p.solo_sample(a | dict(gbuffer="2"), slots, (61, 2), None)

    def test_no_trainer_no_target(self):
        r = dict(finalPairMatch=0, pairQpc=0)
        a = dict(visits=1, pairReadQpc=0, mountReadQpc=0, pairEqual=0, mountEqual=0)
        self.assertEqual(p.copy_status(False, a, r, "absent"), "single")
        for key in ("pairReadQpc", "mountReadQpc", "pairEqual", "mountEqual"):
            with self.assertRaises(ValueError):
                p.copy_status(False, a | {key: 1}, r, "absent")
        with self.assertRaises(ValueError):
            p.copy_status(False, a, dict(finalPairMatch=1, pairQpc=1), "absent")

    def test_selector_gate(self):
        r = dict(finalPairMatch=1, pairQpc=10)
        a = dict(visits=1, pairReadQpc=10, mountReadQpc=15, pairEqual=1, mountEqual=1)
        self.assertEqual(p.copy_status(True, a, r, "same_references"), "both_selectors_and_mount")
        self.assertEqual(p.copy_status(True, a, r, "unresolved"), "paired_unresolved")
        with self.assertRaises(ValueError):
            p.copy_status(True, a, r, "rejected")

    def test_direction(self):
        self.assertAlmostEqual(p.rotation((1, 0, 0), (0, 0, -1)), 90)
        self.assertAlmostEqual(p.rotation((1, 0, 0), (-1, 0, 0)), 180)


if __name__ == "__main__":
    unittest.main()

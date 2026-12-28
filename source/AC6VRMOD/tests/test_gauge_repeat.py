"""Independent replay comparison, synthetic data only."""
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch

R = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_repeat.py"))
clear = 0, 0xffffffff
dark = 0, 0xfefefefe
edge = 0, 0xa0a0a0a0


class Repeat(unittest.TestCase):
    def test_presence_and_colour(self):
        first = {12: (clear, dark), 129: (dark, edge)}
        second = {12: (clear, dark), 129: (clear, edge)}
        self.assertTrue(R["compare"](first, first)["exact"])
        self.assertEqual(R["compare"](first, second)["before_or_after_changed"], 1)
        second[129] = dark, clear
        self.assertFalse(R["compare"](first, second)["exact"])
        second[128] = first[129]
        del second[129]
        result = R["compare"](first, second)
        self.assertEqual((result["identical"], result["missing"], result["extra"]), (1, 1, 1))
        self.assertRaises(ValueError, R["compare"], first, {})

    def test_interval(self):
        ranks = {n: {} for n in range(26, 31)}
        ranks[26] = {12: (edge, dark)}
        history = {12: [(23, clear, dark), (25, dark, edge), (26, edge, dark)],
                   42: [(23, clear, dark), (24, dark, clear)]}
        grouped = R["collapse"](history, ranks)
        self.assertEqual(grouped[23], {12: (clear, edge)})
        self.assertEqual(grouped[26], ranks[26])
        self.assertEqual(R["digit_commands"]({42: (0, 0, 0, clear[1], dark[1], dark[1])}),
                         {31: {42: (clear, dark)}, 32: {}})

    def test_duplicate_and_mutable_source(self):
        focal, ref = Path("a"), Path("b")
        self.assertRaises(ValueError, R["audit"], focal, [])
        self.assertRaises(ValueError, R["audit"], focal, [(focal, "joint")])
        data = {31: {7: (dark, edge)}}
        args = focal, [(ref, "digits")]
        audit = R["audit"]
        with patch.dict(audit.__globals__, dict(snapshot=lambda f: 1, load=lambda f, k: ({"qpc": 7}, data))):
            self.assertRaisesRegex(ValueError, "duplicate command time", audit, *args)
        stamps = iter([1, 2, 1, 3])
        with patch.dict(audit.__globals__, dict(snapshot=lambda f: next(stamps),
                        load=lambda f, k: ({"qpc": 7+int(f == ref)}, data))):
            self.assertRaisesRegex(ValueError, "recording changed", audit, *args)


if __name__ == "__main__":
    unittest.main()

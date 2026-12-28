"""Isolated aggregate receipt checks. No game or capture file required."""
from pathlib import Path
import runpy
import unittest

G = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_text.py"))


class GaugeReceiptTests(unittest.TestCase):
    def setUp(self):
        self.lines = [
            f"AC TEST gauge candidate core=9 qpc=20 present=61 list=2 rank={rank} white={white} "
            "mask=0123456789abcdef changed=10 rgb=9 alpha=1 box=10,10,25,30 runs=5 value=unknown removed=0"
            for rank in (31, 32) for white in (0, 1)]

    def read(self, lines):
        return G["measurements"]("\n".join(lines), 9, 20, 2)

    def test_summary(self):
        entries = self.read(self.lines)
        self.assertEqual(len(entries), 4)
        self.assertTrue(all(r["runs"] == 5 and "AP" not in r for r in entries))
        self.lines[0] = self.lines[0].replace("changed=10 rgb=9 alpha=1 box=10,10,25,30",
                                             "changed=0 rgb=0 alpha=0 box=0,0,0,0")
        self.assertEqual(self.read(self.lines)[0]["changed"], 0)

    def test_rejections(self):
        for lines in (self.lines[:-1], self.lines+self.lines, self.lines[:3]+self.lines[0:1]):
            self.assertRaises(ValueError, self.read, lines)
        for old, new in (("qpc=20", "qpc=21"), ("core=9", "core=10"), ("list=2", "list=1"),
                         ("present=61", "present=60"), ("changed=10", "changed=0"),
                         ("10,10,25,30", "10,10,2050,11"), ("10,10,25,30", "10,10,11,11"),
                         ("runs=5", "runs=4"), ("value=unknown", "value=8900"), ("removed=0", "removed=1")):
            self.assertRaises(ValueError, self.read, [self.lines[0].replace(old, new)]+self.lines[1:])


if __name__ == "__main__":
    unittest.main()

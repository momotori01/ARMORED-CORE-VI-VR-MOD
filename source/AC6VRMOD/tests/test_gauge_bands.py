"""Bounded, timestamped AC TEST diagnostics. No game files required."""
from pathlib import Path
import runpy
import unittest

G = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_bands.py"))


class BandReceiptTests(unittest.TestCase):
    def setUp(self):
        self.stamp = 23, 4321, 11
        self.lines = [
            "AC TEST gauge band core=23 qpc=4321 present=61 list=11 ranks=23-27 black=2000 white=3000 "
            "blackMask=0123456789abcdef whiteMask=aaaaaaaaaaaaaaaa spans=2 value=unknown removed=0",
            "AC TEST gauge span core=23 qpc=4321 list=11 first=23 index=0 box=0,10,200,20",
            "AC TEST gauge span core=23 qpc=4321 list=11 first=23 index=1 box=300,10,400,20",
            "AC TEST gauge band core=23 qpc=4321 present=61 list=11 ranks=28-30 black=0 white=0 "
            "blackMask=bbbbbbbbbbbbbbbb whiteMask=bbbbbbbbbbbbbbbb spans=0 value=unknown removed=0"]

    def read(self, lines):
        return G["receipts"]("\n".join(lines), self.stamp)

    def test_valid(self):
        first, second = self.read(self.lines)
        self.assertEqual(first["spans"][1], (300, 10, 400, 20))
        self.assertEqual(second["spans"], [])
        self.assertNotIn("AP", first)

    def test_veto(self):
        for lines in (self.lines[:-1], self.lines+self.lines, self.lines[:2]+self.lines[1:]):
            self.assertRaises(ValueError, self.read, lines)
        for old, new in (("qpc=4321", "qpc=4322"), ("core=23", "core=24"), ("list=11", "list=12"),
                         ("present=61", "present=60"), ("spans=2", "spans=65"),
                         ("ranks=23-27", "ranks=23-28"), ("value=unknown", "value=8000"),
                         ("removed=0", "removed=1"), ("white=3000", "white=0"),
                         ("300,10,400,20", "200,10,400,20"), ("300,10,400,20", "0,20,200,25"),
                         ("300,10,400,20", "300,10,363,20"), ("300,10,400,20", "300,10,1921,20"),
                         ("index=1", "index=2"), ("first=23", "first=28")):
            lines = "\n".join(self.lines).replace(old, new, 1)
            self.assertRaises(ValueError, G["receipts"], lines, self.stamp)


if __name__ == "__main__":
    unittest.main()

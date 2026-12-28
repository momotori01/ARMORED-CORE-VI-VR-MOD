"""Exercise fill rejection and synthetic command traces. No game required."""
import runpy
from pathlib import Path
import unittest

TOOLS = Path(__file__).resolve().parents[1]/"tools"
P = runpy.run_path(str(TOOLS/"ac_test_gauge_pixels.py"))
F = runpy.run_path(str(TOOLS/"ac_test_gauge_fill.py"))
R = P["R"]


class Fill(unittest.TestCase):
    def test_dark_empty_and_frame(self):
        boxes = F["PROFILES"]["AP"]
        parts = {(x, y, u, v): {j*1920+i for j in range(y, v) for i in range(x, u)}
                 for x, y, u, v in boxes}
        def probe(colour):
            support = set().union(*parts.values())
            return F["inspect_fill"]("AP", parts, lambda _: colour, R["key"](support), len(support))
        self.assertEqual(probe(0xb2a68f)["lit_width"], 343)
        for bad in (0, 0x101010, 0x5f5f5f, 0x2060ff, 0xffb2a68f):
            self.assertRaises(ValueError, probe, bad)
        parts[boxes[1]].remove(895*1920+276)
        self.assertRaises(ValueError, probe, 0xb2a68f)
        del parts[boxes[1]]
        self.assertRaises(ValueError, probe, 0xb2a68f)


class Trace(unittest.TestCase):
    def setUp(self):
        self.h = P["HEADER"].pack(b"AC6GAU01", 6, 61, 2, 1920, 1080, 2, 34)
        self.a = P["CELL"].pack(12, 0, 0, 0, 0xffffffff, 0x80808080, 0x80808080)
        self.b = P["CELL"].pack(13, 0, 0, 0x404040, 0xffffffff, 0x80808080, 0x40808080)
        rows = []
        for j, points in enumerate(([], [12, 13], [13], [13])):
            rows.append(dict(rank=31+j//2, white=bool(j%2), runs=1,
                             mask=R["key"](points), changed=len(points),
                             rgb=(0, 2, 1, 0)[j], alpha=(0, 2, 0, 1)[j],
                             box=R["bounds"](points) if points else (0, 0, 0, 0)))
        self.report = dict(frame=6, qpc=34, command_list=2, samples=rows)

    def test_shared_underlay(self):
        cells, a, b = P["decode"](self.h+self.a+self.b, self.report)
        summary = P["summary"](cells, a, b, lambda i: (cells[i][2], cells[i][5]))
        self.assertEqual((summary["overlap"], summary["underlay_only"], summary["later_change"]), (1, 1, 0))
        self.assertFalse(summary["suppress"])
        self.assertEqual(P["summary"](cells, a, b, lambda i: (9, 9))["later_change"], 2)

    def test_stale_or_incomplete(self):
        for payload in (self.a, self.b+self.a, self.a+self.a, self.a+self.b+b"x"):
            self.assertRaises(ValueError, P["decode"], self.h+payload, self.report)
        for key in ("frame", "qpc", "command_list"):
            self.assertRaises(ValueError, P["decode"], self.h+self.a+self.b, dict(self.report, **{key: 99}))
        self.report["samples"][1]["mask"] = "0"*16
        self.assertRaises(ValueError, P["decode"], self.h+self.a+self.b, self.report)


if __name__ == "__main__":
    unittest.main()

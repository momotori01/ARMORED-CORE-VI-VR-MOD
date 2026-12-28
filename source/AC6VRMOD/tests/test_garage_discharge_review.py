"""No game, captures or display required."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import garage_discharge_review as g

STAMP = "image=2 frame=303 present=303 qpc=100000"
ROW = (STAMP+" display=800:0:0:0:0:40:1:0:0:4 other=0:0:0:0:0:0:0:0:0:0 kinds=128:0 "
       "displayHints=0:0:2:0:0:2:0:0 otherHints=0:0:0:0:0:0:0:0")
D = STAMP+" queue=0 ps=0:0:0:0:0:0:0:0:1:1:0 cs=0:0:1:1:0:0:0"
O = STAMP+" queue=1 ps=0:0:0:0:0:0:0:0:0:0:0 cs=0:0:0:0:0:0:0"


def inspect(data, *bindings):
    key, record = g.parse(data, g.INTERVAL)
    result = g.collect(["B "+r for r in bindings], "B ", g.BINDINGS) if bindings else None
    return g.join({key: record}, key, record["display"], result)[0]


class Discharge(unittest.TestCase):
    def test_candidate_bounds_and_strict_thresholds(self):
        import numpy as np
        import garage_cable_compare as c
        image = np.zeros((158, 419, 3), np.uint8)
        reference = np.zeros_like(image, dtype=np.float64)
        image[82, 275] = image[152, 315] = (122, 26, 123)
        image[82, 274] = image[81, 275] = image[153, 315] = image[152, 316] = (0, 140, 160)
        image[83, 275] = (200, 230, 200)
        image[84, 275] = (0, 26, 120)
        image[85, 275] = (0, 25, 121)
        image[86, 275] = (0, 26, 121)
        reference[86, 275, 2] = 71
        self.assertEqual(c.score(image, reference), 2)
        self.assertEqual(c.score(image, image.astype(np.float64)), 0)

    def test_known_and_unknown_are_separate(self):
        row = inspect(ROW, D, O)
        self.assertEqual(row["other"]["bound_general_vfx"], {"pixel": {}, "compute": {}})
        r = row["display"]
        self.assertEqual(r["general_cs_classes"], ["EmitCorrect"])
        self.assertEqual(r["vfx_cs"], 1)
        self.assertEqual(r["indirect_unknown"], 4)
        self.assertEqual(r["bound_general_vfx"]["pixel"], {"CheapDirLightGlow": 1, "Glow": 1})
        self.assertEqual(r["bound_general_vfx"]["compute"], {"EmitCorrect": 1, "Yurayura": 1})
        self.assertEqual((r["spark_ps"], r["spark_emit"], r["spark_correct"]), (0, 0, 0))

    def test_legacy_absence(self):
        self.assertIsNone(inspect(ROW)["display"]["bound_general_vfx"])
        self.assertIsNone(inspect(ROW)["other"]["bound_general_vfx"])

    def test_bad_binding(self):
        for fields in ((D,), (O,), (D, D, O), (O, O, D), (D, O.replace("queue=1", "queue=9")),
                       (D.replace("frame=303", "frame=302"), O), (D.replace("qpc=1", "qpc=2"), O),
                       (D.replace("1:1:0 cs", "1:0:0 cs"), O), (D.replace("cs=0", "cs=2"), O),
                       (D.replace("ps=0", "ps=4294967296"), O), (D, O[:-2])):
            with self.subTest(fields=fields):
                self.assertRaises(ValueError, inspect, ROW, *fields)

    def test_inconsistent_history(self):
        for bad in ("kinds=1:0", "kinds=0:0", "kinds=192:0", "kinds=128:64"):
            self.assertRaises(ValueError, inspect, ROW.replace("kinds=128:0", bad))
        self.assertRaises(ValueError, inspect, ROW.replace("displayHints=0", "displayHints=1"))
        key, item = g.parse(ROW, g.INTERVAL)
        self.assertRaises(ValueError, g.join, {key: item}, key, [0]*10, None)
        self.assertRaises(ValueError, g.join, {(2, 302, 303, 1): item, key: item}, key, item["display"], None)


if __name__ == "__main__":
    unittest.main()

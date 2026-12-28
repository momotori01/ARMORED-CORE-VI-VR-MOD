import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import garage_cable_events as c


class CableEvents(unittest.TestCase):
    def test_emitters_are_not_inferred(self):
        a = np.zeros((15, 17, 3), np.uint8)
        b = a.copy()
        a[0, 0] = [243, 214, 187]
        a[5, 5] = [70, 120, 180]
        a[7, 7] = [220, 220, 220]
        a[14, 16] = b[12, 14] = [243, 214, 187]
        cold, warm = c.changes(a, b)
        self.assertEqual(np.argwhere(cold).tolist(), [[5, 5]])
        self.assertEqual(np.argwhere(warm).tolist(), [[0, 0]])
        self.assertFalse(any(q.any() for q in c.changes(b, a)))
        self.assertFalse(any(q.any() for q in c.changes(a, a)))

    def test_shape(self):
        a = np.zeros((8, 5, 3), np.uint8)
        self.assertRaises(ValueError, c.changes, a, a[:6])
        self.assertRaises(ValueError, c.changes, a, a.astype(float))

    def test_history(self):
        def sample(frame, count):
            return dict(frame=frame, present=frame, other={}, display=dict(
                vfx_cs=count, bound_general_vfx=dict(pixel=dict(DirLightGlow=2))))
        x = [sample(1, 2), sample(2, 0), sample(3, 1)]
        y = [sample(4, 1), sample(5, 2), sample(6, 0), sample(7, 1)]
        self.assertTrue(c.history_match(x, y)["same_summary"])
        self.assertEqual(c.history_match(x, y)["intervals"], 3)
        self.assertIsNone(c.history_match(None, y))
        self.assertRaises(ValueError, c.history_match, x[::2], y)
        x[1]["display"]["vfx_cs"] = 1
        self.assertFalse(c.history_match(x, y)["same_summary"])


if __name__ == "__main__":
    unittest.main()

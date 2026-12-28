"""Synthetic checks of command ownership, replay and restoration without game data."""
from array import array
from pathlib import Path
import runpy
import unittest

G = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_instruments.py"))
clear = G["CLEAR"]
shade = (0, 0xfdfdfdfd)
edge = (0, 0xf8f8f8f8)
fill = (0x010101, 0x40414141)


class Instruments(unittest.TestCase):
    def setUp(self):
        self.history = {10: [(23, clear, shade), (25, shade, fill)],
                        41: [(26, clear, shade), (30, shade, edge)],
                        43: [(28, clear, shade)]}

    def test_overlap(self):
        layers = G["isolate"](self.history)
        self.assertEqual(set(layers["EN"]), {10})
        self.assertEqual(set(layers["label"]) & set(layers["AP"]), {41})
        blocked, error = G["replay"](self.history, layers, lambda i: self.history[i][-1][2])
        self.assertFalse(blocked)
        self.assertLessEqual(error, 1)

    def test_keep_ap(self):
        layers = G["isolate"](self.history)
        displayed = {10: fill, 41: edge, 43: fill}
        blocked, _ = G["replay"](self.history, layers, displayed.get)
        self.assertEqual(blocked, {43})
        size = G["SIZE"]
        surface = array("I", [0x12031042])*(2*size)
        for i, (a, b) in displayed.items():
            surface[i], surface[i+size] = a, b
        self.assertEqual(G["simulate_clear"](self.history, layers, surface, blocked), (1, size-1))
        with self.assertRaises(ValueError):
            G["simulate_clear"](self.history, layers, surface, set())

    def test_broken_links(self):
        for steps in ([(23, shade, fill)], [(26, clear, shade), (30, clear, edge)],
                      [(23, clear, shade), (30, shade, edge)],
                      [(26, clear, fill), (30, fill, edge)], [(23, clear, (0, 0x10102210))]):
            with self.assertRaises(ValueError):
                G["isolate"]({20: steps})

    def test_unidentified_later_change(self):
        layers = G["isolate"](self.history)
        for k in (10, 41):
            with self.assertRaises(ValueError):
                G["replay"](self.history, layers, lambda i: clear if k == i else self.history[i][-1][2])


if __name__ == "__main__":
    unittest.main()

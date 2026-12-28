"""Synthetic joint gauge stream checks without renderer or game assets."""
from pathlib import Path
import runpy
import unittest

J = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_joint.py"))
stamp = (204, 102991, 4)
A, B, C = 0xffffffff, 0xfafafafa, 0xeaeaeaea


def packet(*events):
    body = J["HEADER"].pack(b"AC6GAJ01", stamp[0], 61, stamp[2], 1920, 1080, len(events), stamp[1])
    return body + b"".join(J["EVENT"].pack(*event) for event in events)


class Joint(unittest.TestCase):
    def setUp(self):
        self.bar = (100, 30, 0, 0, A, B)
        self.shared = (100, 31, 0, 0, B, C)
        self.shadow = (200, 31, 0, 0, A, C)
        self.face = (200, 32, 0, 0x222222, C, 0xa0c2c2c2)
        self.events = (self.bar, self.shared, self.shadow, self.face)

    def test_same_frame_overlap(self):
        history, stages = J["decode"](packet(*self.events), stamp)
        cells = J["digits"](stages)
        base = {100: history[100][:1]}
        layers = J["I"]["isolate"](base)
        merged, shared = J["merge"](base, layers, cells)
        self.assertEqual(shared, {100})
        self.assertEqual(set(merged["AP"]), {100, 200})
        unknown, err = J["I"]["replay"](history, merged, lambda i: history[i][-1][2])
        self.assertFalse(unknown)
        self.assertLessEqual(err, 1)
        self.assertRaises(ValueError, J["merge"], {}, layers, cells)

    def test_packet(self):
        raw = packet(*self.events)
        for invalid in (raw[:-1], raw+b".", b"AC6GAS01"+raw[8:], packet(self.shared),
                        packet(self.bar, self.bar), packet(self.shadow, self.bar),
                        packet((100, 24, 0, 0, A, B)), packet((100, 33, 0, 0, A, B)),
                        packet((1920*1080, 23, 0, 0, A, B)), packet((1, 31, 0, 0, A, A)),
                        packet(self.bar, (100, 31, 0, 0, A, B))):
            self.assertRaises(ValueError, J["decode"], invalid, stamp)
        for i in range(3):
            stale = list(stamp)
            stale[i] += 1
            self.assertRaises(ValueError, J["decode"], raw, tuple(stale))

    def test_missing_digit_events(self):
        _, stages = J["decode"](packet(*self.events), stamp)
        stages[31].pop(200)
        self.assertRaises(ValueError, J["digits"], stages)

    def test_label_instead_of_bar(self):
        history, stages = J["decode"](packet((100, 26, 0, 0, A, B), *self.events[1:]), stamp)
        base = {100: history[100][:1]}
        self.assertRaises(ValueError, J["merge"], base, J["I"]["isolate"](base), J["digits"](stages))


if __name__ == "__main__":
    unittest.main()

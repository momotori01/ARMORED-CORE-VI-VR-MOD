"""No game required. Positive probe chain and stage rejection tests."""
from pathlib import Path
import runpy
import unittest

G = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_stages.py"))
R = G["R"]


class GaugeStages(unittest.TestCase):
    def setUp(self):
        self.report = dict(frame=321, qpc=12345, command_list=12)
        self.rows = [(10, 23, 0, 0, 0xffffffff, 0x90909090),
                     (10, 26, 0, 42, 0x90909090, 0x60606060),
                     (10, 30, 42, 22, 0x60606060, 0x30303030),
                     (11, 29, 0, 10, 0xffffffff, 0xffffffff)]
        self.refs = [(None,)*3+(23, 27, 1, 1, R["key"]([10]), R["key"]([10])),
                     (None,)*3+(28, 30, 2, 1, R["key"]([10, 11]), R["key"]([10]))]

    def blob(self, rows):
        return (G["HEADER"].pack(b"AC6GAS01", 321, 61, 12, 1920, 1080, len(rows), 12345)+
                b"".join(G["EVENT"].pack(*r) for r in rows))

    def test_exact(self):
        by_index, by_rank = G["decode"](self.blob(self.rows), self.report)
        masks, prior, later = G["aggregate"](by_index, self.refs, lambda i: by_index[i][-1][2])
        self.assertEqual((prior, later), (0, 0))
        self.assertEqual(masks[0][0], {10})
        self.assertEqual(masks[1][0], {10, 11})
        entries = G["incidence"](by_rank, {})
        self.assertEqual(entries[0]["white_only"], 1)
        self.assertEqual(entries[1]["union"], 0)
        self.assertEqual(entries[3]["measured_black_parts"], {"unknown": 1})
        self.assertRaises(ValueError, G["roles"], masks, lambda i: 0)
        _, _, changed = G["aggregate"](by_index, self.refs, lambda i: (0, 0))
        self.assertEqual(changed, 2)
        self.assertRaises(ValueError, G["aggregate"], by_index, self.refs[::-1], lambda i: (0, 0))

    def test_reject(self):
        for rows in (self.rows[1::-1], self.rows[:2]+self.rows[1:], self.rows[:1]+self.rows[2:],
                     [(9, 30, 1, 1, 2, 2)], [(10, 31, 0, 1, 2, 3)]):
            self.assertRaises(ValueError, G["decode"], self.blob(rows), self.report)
        for field in self.report:
            self.assertRaises(ValueError, G["decode"], self.blob(self.rows), dict(self.report, **{field: 0}))
        self.assertRaises(ValueError, G["decode"], self.blob(self.rows)[:-1], self.report)


if __name__ == "__main__":
    unittest.main()

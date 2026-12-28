"""Offline solo gauge joins and timing failures."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_solo_gauge as s


class Join(unittest.TestCase):
    def setUp(self):
        self.t = dict(core=102, armed=101, qpc=1040)
        self.g = dict(frame=102, qpc=1040, live=False, suppress=False)
        self.r = dict(coreFrame=102, qpc=1040, source=101, sourceQpc=1020)
        self.source = dict(source=101, source_qpc=1020, owner_known=0)
        self.views = {k:dict(frequency=1000, writeQpc=20*k-4, readQpc=20*k-2,
                             qpc=20*k) for k in range(1,4)}
        self.cams = {k:dict(qpc=20*k) for k in range(4)}

    def check(self):
        s.evidence(self.t, self.g, self.r, self.source)

    def test_same(self):
        self.check()

    def test_mixed(self):
        for row in (self.g, self.r, self.source):
            for key in row:
                with self.subTest(key=key):
                    old = row[key]
                    row[key] += 1
                    with self.assertRaises(ValueError):
                        self.check()
                    row[key] = old

    def test_elapsed(self):
        d = s.duration(self.views, self.cams, 1, 2, 2)
        self.assertEqual(d["first_read_to_last_ms"], 20)
        self.assertEqual(d["first_read_to_restore_ms"], 40)
        self.assertEqual(d["first_read_to_capture_present_ms"], 22)

    def test_bad_clock(self):
        for key, value in (("frequency",1), ("qpc",42), ("writeQpc",39), ("readQpc",41)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                s.duration({**self.views,2:{**self.views[2],key:value}}, self.cams, 1, 2, 2)

    def test_after_stop(self):
        with self.assertRaises(ValueError):
            s.duration(self.views, self.cams, 1, 2, 3)


if __name__ == "__main__":
    unittest.main()

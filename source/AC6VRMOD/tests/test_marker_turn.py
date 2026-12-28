"""Synthetic clock and projection invariants. No display or game required."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_marker_turn as t


class MarkerTurn(unittest.TestCase):
    def setUp(self):
        self.current = "-1,0,0,0,1,0,0,0,-1,0,0,0"
        self.next = "0,0,-1,0,1,0,1,0,0,0,0,0"
        self.rows = [dict(coreFrame=frame, qpc=tick, inversePose=basis, stage="5")
                     for frame, tick, basis in ((5, 110, self.current), (6, 132, self.next))]
        self.receipt = dict(coreFrame=5, qpc=110, frequency=1000, source=4,
                            readback=self.next+",0.785398")
        self.info = dict(frame=5, clocks=dict(qpc=110, frequency=1000), neighbors={
            k: dict(camera_matches=["previous"], source=k-1, present=stamp,
                    position=[0., 0., 0.], yaw_deg=yaw)
            for k, stamp, yaw in ((5, 110, 0.), (6, 132, 90.))})

    def check(self):
        return t.check_pair(self.info, self.receipt, *self.rows)

    def test_observed_next_receipt(self):
        read, lag = self.check()
        self.assertEqual(t.yaw(read), 90.)
        self.assertEqual(lag, 22.)

    def test_clock_and_matrix(self):
        for row, key, bad in ((self.receipt, "source", 5), (self.receipt, "qpc", 109),
                              (self.rows[1], "coreFrame", 8), (self.rows[0], "stage", "4"),
                              (self.info["neighbors"][6], "camera_matches", ["readback"]),
                              (self.rows[1], "inversePose", self.current),
                              (self.receipt, "readback", self.current+",0.785398")):
            original = row[key]
            row[key] = bad
            self.assertRaises(ValueError, self.check)
            row[key] = original
        self.rows[1]["qpc"] = self.info["neighbors"][6]["present"] = 211
        self.assertRaises(ValueError, self.check)

    def test_projection(self):
        camera = t.pose(self.current+",0.785398", True)
        sample = dict(point=[0., 0., -50.], relative=dict(pixel=[960., 540.]),
                      world=dict(pixel=[960., 540.]), without_lens_offset=[960., 540.],
                      readback_pixel=[960., 540.])
        result = t.compare(sample, [961., 539.], camera, camera)
        self.assertEqual(result["original_delta_px"], [-1., 1.])
        self.assertEqual(result["read_minus_scene_px"], [0., 0.])
        sample["readback_pixel"][0] += 1
        self.assertRaises(ValueError, t.compare, sample, [961., 539.], camera, camera)


if __name__ == "__main__":
    unittest.main()

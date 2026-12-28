"""Synthetic controls, no live capture required."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import warp_readback as wr


class Readback(unittest.TestCase):
    def setUp(self):
        pose = dict.fromkeys(wr.FIELDS, "0")
        pose.update(rx="1", uy="1", fz="-1", px="-0.04719609")
        self.seat = dict(pose, frame=9, qpc=10, valid="1", model="8070", unitsPerMetre="1", xrTime="0")
        for prefix in "lr":
            self.seat.update({prefix+k: v for k, v in pose.items()})
        self.next = dict(self.seat, frame=10, qpc=20, refFrame=9, refQpc=10)
        self.camera = dict(pose, coreFrame=10, qpc=20, valid="1", reads="1", writes="1",
                           px="-0.047196094", verticalRad="0.7853982")
        self.view = dict(coreFrame=10, source=9, qpc=20, sourceQpc=10, flat="1", frequency=1000,
                         writeQpc=15, readQpc=16)
        self.sync()

    def sync(self):
        self.view["readback"] = ",".join(self.camera[k] for k in wr.DISPLAY)
        self.body = wr.HEADER.pack(b"AC6DSP01",1920,1080,28,10,61,1,1,20,1000,
                                   *(float(self.camera[k]) for k in wr.DISPLAY))

    def check(self):
        return wr.verify(self.body,10,20,10,self.seat,self.next,self.camera,self.view)

    def test_one_position_ulp(self):
        result = self.check()
        self.assertEqual(result["position_delta"], {"px":dict(command="bd4150b0", readback="bd4150b1", ulp=1)})
        self.assertFalse(result["target_verified"] or result["draw_view_verified"])

    def test_no_replica(self):
        self.view = None
        with self.assertRaises(ValueError):
            self.check()
        self.seat["px"] = self.camera["px"]
        self.assertEqual(self.check()["position_delta"], {})

    def test_stale_even_on_exact_pose(self):
        self.seat["px"] = self.camera["px"]
        for target, fields in ((self.view,"coreFrame qpc source sourceQpc frequency writeQpc readQpc flat"),
                               (self.camera,"coreFrame qpc reads writes valid"),
                               (self.next,"refFrame refQpc frame qpc valid model xrTime unitsPerMetre"),
                               (self.seat,"qpc frame valid model")):
            for field in fields.split():
                with self.subTest(key=field), self.assertRaises(ValueError):
                    old = target[field]
                    target[field] = str(int(old)+1)
                    if field == "readQpc": target[field] = 21
                    self.check()
                target[field] = old

    def test_equal_clock(self):
        self.view["readQpc"] = self.view["writeQpc"]
        with self.assertRaises(ValueError):
            self.check()

    def test_camera_replica(self):
        self.camera["px"] = self.seat["px"]
        with self.assertRaisesRegex(ValueError,"display and camera"):
            self.check()
        self.sync()
        self.view["readback"] = self.view["readback"].replace("-0.04719609","-0.047196094")
        with self.assertRaisesRegex(ValueError,"seat view"):
            self.check()

    def test_reject_larger_position_or_multiple(self):
        self.seat["px"] = "-0.047196086"
        with self.assertRaises(ValueError):
            self.check()
        self.seat["px"] = "-0.04719609"
        self.seat["py"] = "1e-45"
        with self.assertRaises(ValueError):
            self.check()

    def test_rotation_and_nonfinite(self):
        self.seat["px"] = self.camera["px"]
        for rx in ("1.000000119","nan","inf"):
            self.seat["rx"] = rx
            with self.assertRaises(ValueError):
                self.check()


if __name__ == "__main__":
    unittest.main()

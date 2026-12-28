"""CPU-only static-seat validation. All trial files, including P6, live in memory."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ac_test_static_seat as trial


def fields(pose, prefix=""):
    return {prefix + a + b: str(v) for a, xyz in zip("PRUF" if prefix else "pruf", pose)
            for b, v in zip("xyz", xyz)}


def sample(frame):
    # Time-varying seat position makes selecting one stale pose measurable.
    return ((-.01 + (frame % 10) * .0002, 7.260576, .323), *trial.SEAT[1:])


class Capture:
    def __init__(self, order="read-write", control=False):
        self.folder = Path("virtual")
        self.text = {}
        self.pixels = {}
        self.data = {
            "menu-origin": [dict(coreFrame=1000, clockMs=70000)],
            "manual-window": [dict(frame=0, startMs=0, endMs=30000, startClockMs=70000, endClockMs=100000)],
            "manual-camera": [], "manual-frames": [], "seat-probe": [], "view-timing": [],
        }
        self.log = ["AC TEST OPERATION combat window frame=1000 ms=70000 duration=30000"]
        last = trial.NATIVE
        for i in range(600):
            t, k, q = 50 * i, 1000 + i, 900000 + 500000 * i
            rw = order == "read-write"
            write_index = k - int(rw)
            seated = not control and 1080 < write_index <= 1180
            actual = sample(write_index-1) if seated else trial.NATIVE
            if not control and 1080 <= k <= 1180:
                self.log.append(f"AC TEST static seat frame={k} elapsed={t} from={k-1 if k>1080 else 0} "
                                f"next={int(k<1180)} readAtSeat={int(seated)}")
            self.data["manual-camera"].append(dict(frame=str(i), coreFrame=k, ms=t, qpc=q,
                valid="1", reads="1", writes="1", verticalRad=.7853982, **fields(actual)))
            self.data["seat-probe"].append(dict(frame=k, valid=str(int(i >= 2)), model="8070",
                xrTime="0", ownerKnown="0", unitsPerMetre=1, qpc=q, refQpc=q-500000,
                refFrame=k-1, refVerticalRad=.7853982, **fields(sample(k)), **fields(last, "ref")))
            if i:
                self.data["view-timing"].append(dict(coreFrame=k, qpc=q, order=order, clean="1",
                    readOrder=1 if rw else 2, writeOrder=2 if rw else 1, readQpc=q-2 if rw else q-1,
                    writeQpc=q-1 if rw else q-2, beginQpc=q-10000, consumeQpc=q+2,
                    candidateSameFrame="1", candidateFrame=k))
            last = actual
        self.log.append("AC TEST OPERATION recording stopped, camera=1 steam=600")
        for n, t in enumerate((3200, 4800, 6400, 8000, 10800, 29000), 1):
            c = self.data["manual-camera"][t // 50]
            q, k, clock = c["qpc"], c["coreFrame"], t+70000
            self.data["manual-frames"].append(dict(image=n, frame=c["frame"], ms=t,
                coreFrame=k, qpc=q, clockMs=clock, ticket=clock+100))
            self.text[f"manual-{n:04}.txt"] = f"{k}\n{clock+100}\n{q}\n{clock}\n"
            shade = 100 if not control and 4000 < t < 9000 else 10
            band = bytes((shade, 150, 210))*640 + bytes((shade, 50, 30))*640
            self.pixels[f"manual-{n:04}.ppm"] = b"P6\n640 360\n255\n" + band*180
        if control:
            del self.data["view-timing"]

    def run(self, control=False):
        self.text["AC6VR.log"] = "\n".join(self.log)
        with patch.object(trial, "rows", lambda _, n: self.data[n]), \
             patch.object(Path, "read_text", lambda p, **kw: self.text[p.name]), \
             patch.object(Path, "read_bytes", lambda p: self.pixels[p.name]), \
             patch.object(Path, "exists", lambda p: p.stem in self.data):
            return trial.inspect(self.folder, control)


class StaticTrial(unittest.TestCase):
    def test_orders(self):
        for order in ("read-write", "write-read"):
            with self.subTest(order=order):
                result = Capture(order).run()
                self.assertEqual((result["applied_writes"], result["seat_reads"]), (100, 100))
                self.assertEqual(result["max_seat_error"], 0)
                self.assertEqual(result["selected"]["seat"]["image"], 3)

    def test_unmodified_is_not_trial(self):
        capture = Capture(control=True)
        self.assertEqual(capture.run(True)["mode"], "control")
        with self.assertRaisesRegex(ValueError, "no static seat"):
            capture.run()

    def test_no_guessing_on_missing_data(self):
        for name in ("manual-camera", "view-timing", "seat-probe", "manual-frames"):
            with self.subTest(name=name):
                capture = Capture()
                capture.data[name].pop(2)
                with self.assertRaises(ValueError):
                    capture.run()
        capture = Capture()
        capture.log.pop(10)
        with self.assertRaisesRegex(ValueError, "missing or unordered static frame"):
            capture.run()

    def test_clock_and_command_drift(self):
        for name in ("view-timing", "seat-probe", "manual-camera", "manual-frames"):
            with self.subTest(name=name):
                capture = Capture()
                capture.data[name][2]["qpc"] += 1
                with self.assertRaises(ValueError):
                    capture.run()
        for bad in ("from=0", "from=1080"):
            capture = Capture()
            capture.log[3] = capture.log[3].replace("from=1081", bad)
            with self.assertRaisesRegex(ValueError, "chain"):
                capture.run()

    def test_bad_readback_and_failed_restore(self):
        for index, reason in ((98, "seat mismatch"), (182, "expected native camera")):
            capture = Capture()
            capture.data["manual-camera"][index]["px"] = "1"
            capture.data["seat-probe"][index+1]["refPx"] = "1"
            with self.assertRaisesRegex(ValueError, reason):
                capture.run()
        capture = Capture()
        capture.data["view-timing"][85]["order"] = "multiple"
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            capture.run()

    def test_image_failures(self):
        for image, replacement, why in ((2, 1, "scene mismatch"), (5, 2, "did not return")):
            capture = Capture()
            capture.pixels[f"manual-{image:04}.ppm"] = capture.pixels[f"manual-{replacement:04}.ppm"]
            with self.assertRaisesRegex(ValueError, why):
                capture.run()
        capture = Capture()
        capture.text["manual-0003.txt"] = "1\n2\n3\n4\n"
        with self.assertRaisesRegex(ValueError, "preview timestamp"):
            capture.run()
        capture = Capture()
        capture.pixels["manual-0003.ppm"] = b"P6\n640 360\n255\n" + bytes((200, 0, 0))*640*360
        with self.assertRaisesRegex(ValueError, "blank scene"):
            capture.run()


if __name__ == "__main__":
    unittest.main()

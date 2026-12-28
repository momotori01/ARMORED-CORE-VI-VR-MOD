import csv
import math
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_seat_turns as check


def pose(angle, native=False):
    x, z = math.sin(math.radians(angle)), math.cos(math.radians(angle))
    return (-z, 0, -x, 0, 1, 0, x, 0, -z, 0, 12.8 if native else 7.26, 27 if native else .32)


def write(folder, name, data):
    with (folder/(name+".tsv")).open("w", newline="") as stream:
        out = csv.DictWriter(stream, fieldnames=list(data[0]), delimiter="\t")
        out.writeheader()
        out.writerows(data)


def fixture(folder, headings, count=None, delay=0, mutate=lambda data: None):
    count = count or len(headings)
    data = {n: [] for n in ("manual-camera", "seat-views", "seat-probe", "core-actors-b5", "scene-audit")}
    native = pose(0, True)
    columns = [a+c for a in "rufp" for c in "xyz"]
    axes = [a+c for a in ("Right", "Up", "Forward") for c in "XYZ"]
    sample = {i+1: pose(y) for i, y in enumerate(headings)}
    prior = native
    for f in range(1, len(headings)+3):
        q = f*20 + (delay if f > count+1 else 0)
        view = 2 <= f <= count+1
        src = f-1 if view else 0
        read = sample[src] if src else native
        data["manual-camera"].append(dict(coreFrame=f, qpc=q, valid=1, reads=1, writes=1, **dict(zip(columns, read))))
        data["scene-audit"].append(dict(coreFrame=f, qpc=q, source=src, stage=5, orientation=1,
                                        viewInverse=1, inversePose=",".join(map(str, prior))))
        prior = read
        if view:
            data["seat-views"].append(dict(coreFrame=f, source=src, qpc=q, sourceQpc=q-20, frequency=1000, flat=1,
                original=",".join(map(str, native+(.785,))), readback=",".join(map(str, read+(.785,)))))
        if f in sample:
            data["seat-probe"].append(dict(frame=f, model=8070, valid=1, unitsPerMetre=1, qpc=q,
                                          **dict(zip(columns, sample[f]))))
            b = {prefix+a: val*(1 if a.startswith("Up") else -1)
                 for prefix in ("b4", "b5") for a, val in zip(axes, sample[f])}
            data["core-actors-b5"].append(dict(coreFrame=f, model=8070, lod="full", slot=8, index=8, status="rigid", **b))
    mutate(data)
    for name, values in data.items():
        write(folder, name, values)


class TestTurns(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name)

    def test_turns_and_exit(self):
        fixture(self.folder, [0, 48, 90, 90, 140, 173, -169, -120, -90])
        result = check.analyze(self.folder)
        for key in ("body", "readback"):
            self.assertEqual([e["kind"] for e in result[key]["events"]], ["quarter", "half"])
            self.assertAlmostEqual(result[key]["wraps"][0]["short_step_deg"], 18)
        self.assertEqual([result[k]["wraps"][0]["frame"] for k in ("body", "readback", "b8")], [7, 8, 9])
        self.assertEqual([s["kind"] for s in result["switches"]], ["entry", "exit"])
        self.assertAlmostEqual(result["switches"][1]["yaw_deg"], 90)
        self.assertGreater(result["switches"][1]["displacement_m"], 27)
        self.assertEqual(result["b8"]["match_prior_axes"], 10)

    def test_stopped_before_turn(self):
        fixture(self.folder, [0, 0, 83, 90], count=2)
        result = check.analyze(self.folder)
        self.assertEqual(result["body"]["events"][0]["seat_sources"], 0)
        self.assertFalse(result["readback"]["events"])
        self.assertEqual(result["switches"][1]["yaw_deg"], 0)

    def test_gap_and_optional_b8(self):
        fixture(self.folder, [0, 0, 0], delay=185, mutate=lambda data: data.pop("scene-audit"))
        r = check.analyze(self.folder)
        self.assertIsNone(r["b8"])
        self.assertEqual(len(r["switches"]), 1)
        self.assertEqual(r["unconfirmed"][0]["interval_ms"], 205)
        self.assertFalse(r["body"]["events"])

    def test_bad_sources(self):
        for fn in (lambda d: d["seat-views"][0].update(sourceQpc=1),
                   lambda d: d["seat-views"][0].update(source=0),
                   lambda d: d["seat-views"].pop(1),
                   lambda d: d["seat-probe"].append(d["seat-probe"][0]),
                   lambda d: d["core-actors-b5"][0].update(b4RightX=-1, b4ForwardZ=-1),
                   lambda d: d["manual-camera"][1].update(px=99),
                   lambda d: d["scene-audit"][1].update(qpc=999)):
            fixture(self.folder, [0, 0, 0], mutate=fn)
            with self.assertRaises(ValueError):
                check.analyze(self.folder)

    def test_ambiguous_half_and_missing_frame(self):
        a = {1: pose(0), 2: pose(180), 4: pose(90)}
        r = check.turns(a, {1: 10, 2: 20, 4: 40})
        self.assertEqual(r["breaks"], [2, 4])
        self.assertEqual(r["events"], [])

    def test_wrap_alone(self):
        for sign in (1, -1):
            r = check.turns({1: pose(sign*179), 2: pose(-sign*179)}, {1: 20, 2: 40})
            self.assertEqual(r["events"][0]["kind"], "other")
            self.assertAlmostEqual(r["wraps"][0]["short_step_deg"], sign*2)

    def test_bad_axes(self):
        for p in ((1, 0, 0, 0, 1, 0, 0, 0, -1), (1, 0, 0, 0, 1, 0, math.nan, 0, 1),
                  (1, 0, 0, 0, 0, -1, 0, 1, 0)):
            with self.assertRaises(ValueError):
                check.ypr(check.pose(p+(0, 0, 0)))


if __name__ == "__main__":
    unittest.main()

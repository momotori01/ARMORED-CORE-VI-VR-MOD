import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ac_test_mount_trial as m


GEOMETRY = dict(eye_mm=2, axis=.00001, lower_mm=.3, pan_mm=3, independent_mm=.2)


def fixture(until=9000, reason="expired", native_first=False):
    events, cameras, views = {}, {}, {}
    checks = checked = 0
    for k, ms in enumerate(range(2500, until+100, 50), 100):
        terminal = ms == until
        qpc = ms*1000
        src = k-1 if 4200 < ms < 9000 and ms <= until else 0
        fixed = bool(src and not (ms == 4250 and native_first))
        cameras[k] = dict(ms=ms, qpc=qpc, p=m.TARGET if fixed else m.NATIVE, fov=.7853982)
        views[k] = dict(ok=True, qpc=qpc, poseEndQpc=qpc+500, writeQpc=qpc-600, readQpc=qpc-500)
        if ms > until:
            break
        same = ms % 100 == 0 and ms != 4100
        if same and not terminal:
            checks += 1
            checked = ms
        arm = int(4200 <= ms < until)
        state = (reason if terminal else "settling" if not arm else
                 "fixed-verified" if same else "fixed-unresolved")
        events[k] = dict(ms=ms, src=src, arm=arm, read=int(fixed), state=state,
                         refs=2 if same else 1, checks=checks, age=ms-checked)

    def evidence(k, dz=0):
        return (1, 2, 3, 4), m.SEAT[0], GEOMETRY if events[k]["refs"] == 2 else None

    return (events, reason, k), cameras, views, evidence, 1_000_000


class MountTrialTest(unittest.TestCase):
    def test_optical_presets(self):
        for mm in m.HEIGHTS:
            args = fixture()
            args[0][0][100].update(nativeZ=27.19965, translated=True, heightMm=mm)
            for c in args[1].values():
                c["p"] = (m.mount_target(.02665, mm) if c["p"] == m.TARGET
                          else ((0, 12.8, 27.19965), *m.NATIVE[1:]))
            rep = m.replay(*args)
            self.assertEqual(rep["comparison_height_mm"], mm)
            self.assertEqual(rep["physical_reference_mm"], 9424)
            self.assertEqual(rep["status"], "held_and_restored")
            args[1][138]["p"] = m.mount_target(.02665, 9100 if mm!=9100 else 9150)
            with self.assertRaises(ValueError):
                m.replay(*args)
        with self.assertRaises(ValueError):
            m.mount_target(0, 9376)

    def test_readback_and_native(self):
        result = m.replay(*fixture())
        self.assertEqual(result["status"], "held_and_restored")
        self.assertEqual(result["reason"], "expired")
        self.assertEqual(result["commands"], 96)
        self.assertEqual(result["fixed_reads"], 95)
        self.assertEqual(result["verified"], 64)
        self.assertEqual(result["native_ms"], 9050)
        self.assertEqual(result["observed"]["receipt_to_write_ms"]["median"], 48.9)
        self.assertEqual(result["observed"]["write_to_read_us"]["median"], 100)
        self.assertEqual(m.replay(*fixture(native_first=True))["fixed_reads"], 94)

    def test_interrupt_reports_only_verified_prefix(self):
        r = m.replay(*fixture(4550, "invalid-draw-or-pad"))
        self.assertEqual(r["status"], "partial")
        self.assertEqual(r["native_ms"], 4600)
        self.assertEqual(r["fixed_reads"], 7)

    def test_await(self):
        args = fixture()
        events = args[0][0]
        for k in range(100, 102):
            events[k].update(state="await-start", checks=0, age=0)
        for k in range(102, 231):
            events[k]["checks"] -= 1
        self.assertEqual(m.replay(*args)["status"], "held_and_restored")

    def test_no_native_proof(self):
        parsed, cameras, *args = fixture()
        cameras[parsed[2]]["p"] = m.SEAT
        r = m.replay((parsed[0], parsed[1], None), cameras, *args)
        self.assertEqual(r["status"], "partial")
        self.assertIsNone(r["native_frame"])

    def test_anchor(self):
        args = fixture()
        args[0][0][100]["nativeZ"] = 27.19965
        p = ((0, 12.8, 27.19965), *m.NATIVE[1:])
        for c in args[1].values():
            if c["p"] == m.NATIVE:
                c["p"] = p
        self.assertFalse(m.camera_read(p, .7853982)[0])
        self.assertEqual(m.replay(*args)["status"], "held_and_restored")
        for k in (100, 112, 231):
            args[1][k]["p"] = ((0, 12.8, 27.198), *p[1:])
            with self.assertRaises(ValueError):
                m.replay(*args)
            args[1][k]["p"] = p
        self.assertFalse(m.camera_read(p, .7853982, 27.204)[0])

    def test_translated_pad(self):
        args = fixture()
        args[0][0][100].update(nativeZ=27.19965, translated=True)
        for c in args[1].values():
            c["p"] = m.mount_target(.02665) if c["p"] == m.TARGET else ((0, 12.8, 27.19965), *m.NATIVE[1:])
        result = m.replay(*args)
        self.assertEqual(result["status"], "held_and_restored")
        self.assertAlmostEqual(result["pad_shift_mm"], 26.65)
        args[1][138]["p"] = m.TARGET
        with self.assertRaises(ValueError):
            m.replay(*args)

    def test_anchor_log(self):
        line = ("AC TEST mount anchor frame=92 z=27.19965\n"
                "AC TEST mount comparison frame=92 elapsed=2600 from=0 next=0 readFixed=0 "
                "state=settling refs=1 checks=0 age=0\n"
                "AC TEST mount comparison frame=93 elapsed=2630 from=0 next=0 readFixed=0 "
                "state=camera-mismatch refs=1 checks=0 age=0\n"
                "AC TEST mount closed reason=camera-mismatch\n")
        self.assertEqual(m.parse(line)[0][92]["nativeZ"], 27.19965)
        self.assertFalse(m.parse(line)[0][92]["translated"])
        translated = line.replace("z=27.19965", "z=27.19965 pad=relative")
        self.assertTrue(m.parse(translated)[0][92]["translated"])
        tag = "AC TEST mount height_mm=9150\n"
        self.assertEqual(m.parse(tag+translated)[0][92]["heightMm"], 9150)
        for msg in [translated+tag, tag+tag+translated, tag.replace("9150","9999")+translated]:
            with self.assertRaises(ValueError):
                m.parse(msg)
        for bad in ("frame=92 z=27.204", "frame=93 z=27.19965"):
            with self.assertRaises(ValueError):
                m.parse(line.replace("frame=92 z=27.19965", bad))

    def test_bad_sources_timing_and_state(self):
        for group, k, edits in (
            ("event", 136, dict(src=129)), ("event", 136, dict(age=1)),
            ("event", 134, dict(arm=0)), ("event", 135, dict(refs=2)),
            ("event", 136, dict(checks=95)), ("event", 230, dict(arm=1)),
            ("view", 135, dict(writeQpc=4250001)), ("view", 135, dict(ok=False)),
            ("camera", 136, dict(p=m.NATIVE)), ("camera", 137, dict(fov=.765)),
            ("camera", 231, dict(p=m.TARGET)), ("camera", 134, dict(qpc=42)),
        ):
            with self.subTest(group=group, k=k, edits=edits):
                args = fixture()
                row = {"event": args[0][0], "camera": args[1], "view": args[2]}[group][k]
                row.update(edits)
                with self.assertRaises(ValueError):
                    m.replay(*args)

    def test_expired_even_if_fresh_measurement_returns(self):
        args = fixture()
        for k in range(135, 144):
            args[0][0][k].update(checks=17, refs=1, state="fixed-unresolved", age=(k-134)*50)
        with self.assertRaisesRegex(ValueError, "expired verification"):
            m.replay(*args)

    def test_reject_mixed_trial(self):
        line = ("AC TEST mount comparison frame=92 elapsed=9000 from=0 next=0 readFixed=0 "
                "state=expired refs=1 checks=7 age=23\nAC TEST mount closed reason=expired\n"
                "AC TEST mount native confirmed frame=93\n")
        self.assertEqual(m.parse(line)[2], 93)
        for extra in ("AC TEST strafe trial elapsed=1", line, "AC TEST mount native confirmed frame=94"):
            with self.assertRaises(ValueError):
                m.parse(line+extra)

    def test_geometry_not_summed_with_b4(self):
        slots = dict.fromkeys((4, 8, 11, 13), m.TARGET)
        j = [(0, 0, 0)]*4
        self.assertTrue(m.geometry_ok(m.mounted(j, slots)))
        slots[11] = ((-.001, 9.424, .343), *m.TARGET[1:])
        self.assertFalse(m.geometry_ok(m.mounted(j, slots)))


if __name__ == "__main__":
    unittest.main()

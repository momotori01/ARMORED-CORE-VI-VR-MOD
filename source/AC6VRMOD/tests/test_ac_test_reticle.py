"""Offline PID58076 regression. All corruptions and simulated group records stay in RAM."""
import io
from pathlib import Path
import runpy
import struct
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
T = runpy.run_path(str(ROOT/"tools/ac_test_reticle.py"))
CAPTURE = ROOT/"offline/addons/ac-test-20261222-024304-58076"
GROUP = ("AC TEST HUD group core=9879 present=61 list=16 width=1920 height=1080 "
         "mask9495=cad18e9766742059 changed9495=560 rgb9495=560 alpha9495=256 box9495=900,510,1019,587 "
         "mask96=09a3cb8b08c1bce7 changed96=114 rgb96=114 alpha96=114 box96=928,516,992,581")


def modified(name, value):
    original = Path.open
    def substitute(path, *args, **kwargs):
        if path == CAPTURE/name:
            return io.StringIO(value) if isinstance(value, str) else io.BytesIO(value)
        return original(path, *args, **kwargs)
    return patch.object(Path, "open", substitute)


def analyze():
    return T["analyze"](CAPTURE)


class Reticle(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.log = (CAPTURE/"AC6VR.log").read_text(encoding="utf-8", errors="replace")
        cls.line, = [s for s in cls.log.splitlines() if "AC TEST HUD pair " in s]
        cls.group = cls.log.replace(cls.line, GROUP)
        cls.file = (CAPTURE/"display.ac6hud").read_bytes()

    def test_full_frame_key(self):
        self.assertEqual(T["key"]([0, 1919, 1920, 2073599]), "40d70bd45830aa89")
        a = T["summary"]({0, 1921, 3842})
        b = T["summary"]({0, 1920, 3842})
        self.assertEqual((a["box"], a["changed"]), (b["box"], b["changed"]))
        self.assertNotEqual(a["mask"], b["mask"])
        for bad in ([-1], [2073600], [1, 1]):
            with self.assertRaises(ValueError):
                T["key"](bad)

    def test_observed_pair(self):
        result = analyze()
        self.assertTrue(result["verified"])
        self.assertEqual((result["core"],result["qpc"],result["follow_up"]), (9879,137744032997,9888))
        self.assertEqual(result["kind"], "pair")
        self.assertEqual(set(result["measured"]), {"94", "95"})
        for n, count, mask, box in (
            ("94", 304, "378d33c299e8c55b", (900,510,1019,587)),
            ("95", 256, "ce2a15bb003b1623", (933,522,988,576)),
            ("9495", 560, "cad18e9766742059", (900,510,1019,587)),
            ("96", 114, "09a3cb8b08c1bce7", (928,516,992,581))):
            self.assertEqual(result["predicted"][n], dict(mask=mask, changed=count, box=box))

    def test_simulated_group(self):
        with modified("AC6VR.log", self.group):
            result = analyze()
        self.assertTrue(result["verified"])
        self.assertEqual(result["kind"], "group")
        self.assertEqual(set(result["measured"]), {"9495", "96"})
        name = "hud-eligibility-9888.tsv"
        source = (CAPTURE/name).read_text(encoding="ascii")
        self.assertIn("00e488a7:4992f7e0", source)
        with modified("AC6VR.log", self.group), modified(name, source.replace("00e488a7:4992f7e0",
                                                                            "00e488a7:4992f7e1")):
            with self.assertRaises(ValueError):
                analyze()

    def test_wrong_pixels_or_misassigned_keys(self):
        for log in (self.log.replace("ce2a15bb003b1623", "ce2a15bb003b1622"),
                    self.log.replace("378d33c299e8c55b", "ce2a15bb003b1623"),
                    self.group.replace("09a3cb8b08c1bce7", "cad18e9766742059"),
                    self.group.replace("96=928,516", "96=929,516"),
                    self.group.replace("changed96=114", "changed96=115")):
            with self.subTest(), modified("AC6VR.log", log):
                self.assertFalse(analyze()["verified"])

    def test_malformed_or_ambiguous_log(self):
        for log in (self.log.replace(self.line, ""), self.log+"\n"+self.line,
                    self.log+"\n"+GROUP, self.group.replace(GROUP, GROUP[:-1]),
                    self.group.replace("rgb96=114", "rgb96=115"), self.group.replace("992,581", "1921,581"),
                    self.group.replace("mask96=", "mask95="), self.group.replace("group core=9879", "group core=9888"),
                    self.log.replace("list=16 ordinal=94", "list=17 ordinal=94").replace("list=16 width=", "list=17 width="),
                    self.log.replace("qpc=137744032997", "qpc=137744032998"),
                    self.log.replace(CAPTURE.name, CAPTURE.name+"-other"),
                    self.log.replace("eligibility prior=9879", "eligibility prior=9880"),
                    self.log+"\nAC TEST HUD delta rejected, retained=1"):
            with self.subTest(), modified("AC6VR.log", log), self.assertRaises(ValueError):
                analyze()

    def test_wrong_header_or_damage(self):
        for offset, code, value in ((0, "8s", b"AC6DSP00"), (8, "I", 1919), (16, "I", 29),
                                    (24, "I", 62), (36, "q", 137744032998), (100, "f", float("nan"))):
            buf = bytearray(self.file)
            struct.pack_into("<"+code, buf, offset, value)
            with self.subTest(offset=offset), modified("display.ac6hud", buf), self.assertRaises(ValueError):
                analyze()
        with modified("display.ac6hud", self.file[:-4]), self.assertRaises(ValueError):
            analyze()
        # Drop precisely the central dot without reading or saving a rectangular image.
        buf = bytearray(self.file)
        for y in range(547, 550):
            for x in range(959, 961):
                struct.pack_into("<I", buf, 104+4*(y*1920+x), 0)
        with modified("display.ac6hud", buf), self.assertRaises(ValueError):
            analyze()

    def test_foreign_or_incomplete_trace(self):
        for name, old, bad in (
                ("manual-camera.tsv", "137744032997", "137744032998"),
                ("hud-passes-9879.tsv", "dropped=0", "dropped=1"),
                ("hud-passes-9879.tsv", "f992757f", "f992757e"),
                ("hud-passes-9879.tsv", "12f13318", "12f13319"),
                ("hud-passes-9879.tsv", "qpc=137744032997", "qpc=137744032998"),
                ("hud-passes-9879.tsv", "16\t95\tindexed", "16\t94\tindexed"),
                ("hud-eligibility-9888.tsv", "qpc=137746691014", "qpc=137744032997"),
                ("hud-eligibility-9888.tsv", "matched=0", "matched=1"),
                ("hud-eligibility-9888.tsv", "predication-unknown", "missing"),
                ("hud-eligibility-9888.tsv", "16\t110\tindexed", "16\t112\tindexed")):
            text = (CAPTURE/name).read_text(encoding="ascii")
            self.assertIn(old, text)
            with self.subTest(name=name, old=old), modified(name, text.replace(old, bad)), self.assertRaises(ValueError):
                analyze()


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        CAPTURE = Path(sys.argv.pop(1)).resolve()
    unittest.main(verbosity=2)

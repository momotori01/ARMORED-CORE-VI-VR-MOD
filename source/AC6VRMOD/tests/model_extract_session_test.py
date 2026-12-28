"""Synthetic completed garage session. No game, binaries or saved assets required."""
import csv
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import model_extract_session as review
from check_core_draws import HEADER


class Capture(unittest.TestCase):
    def setUp(self):
        review.OUTPUT.mkdir(parents=True, exist_ok=True)
        tmp = tempfile.TemporaryDirectory(dir=review.OUTPUT)
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.model = 1010
        self.layout = next(k for k, v in review.catalog().items() if v == self.model)
        start, stop, indices = self.layout
        vertices = (stop-start)//44
        self.path = self.folder/f"core-shell-{self.model}.acs"
        self.point_path = self.folder/f"core-points-{self.model}.bin"
        self.xyz = np.array([[x, y/10, z] for x in (-1., 1.) for y in range(24)
                             for z in (-.8, 1.2)], dtype="<f4")
        self.header = struct.pack("<4s9I", b"ACS1", self.model, 6, 12, 4710, *self.layout,
                                  vertices, len(self.xyz))
        self.raw = self.header+self.xyz.tobytes()
        self.path.write_bytes(self.raw)
        self.draw = (HEADER+"\n" +
                     f"12,4710,200,9,1,6,{start},44,6,0,2,0,{indices},0,1,0,0,0,0,0\n"
                     f"12,4710,200,9,2,6,{stop+512},36,6,0,2,{stop//2},240,0,1,0,0,0,0,0\n")
        self.copy = ("dst,frame,ms,dst_offset,src_heap,truncated,bytes,dst_size\n"
                     f"6,4709,100,0,2,0,{stop+4096},{stop+4096}\n")
        self.bounds = ("ms,dst,vb_offset,vertices,min_x,min_y,min_z,max_x,max_y,max_z\n"
                       f"100,6,{start},{vertices},-1,0,-1.2,1,2.3,0.8\n")
        for name, data in (("draw", self.draw), ("copy", self.copy), ("bounds", self.bounds)):
            (self.folder/f"core-{name}.csv").write_text(data, encoding="ascii")

    def with_rig(self):
        j = np.array([[0, 0, 0], [0, .2, 0], [0, 2, .1], [0, 2.25, .1],
                      [-1.7, 1.7, 0], [1.7, 1.7, 0]], dtype="<f4")
        self.point_path.write_bytes(b"ACP1"+self.header[4:]+j.tobytes()+self.xyz.tobytes())
        row = str(self.model)+" "+" ".join(str(v) for v in j.flat)
        (self.folder/"core-joints.txt").write_text(row+"\n", encoding="ascii")
        (self.folder/"seat-version.txt").write_text("2\n", encoding="ascii")
        fake_cabin = {k: np.zeros((2, 3)) for k in review.KEYS}
        cabin = patch.object(review, "parts", return_value=fake_cabin)
        cabin.start()
        self.addCleanup(cabin.stop)

    def test_shell_only_without_rig_or_seat(self):
        with patch.object(review, "parts", side_effect=AssertionError), \
                patch.object(review, "fit", side_effect=AssertionError):
            report, data, shells, probes = review.collect(self.folder)
        self.assertFalse(report["rejected"])
        self.assertFalse(data)
        self.assertIsNone(probes)
        self.assertEqual(len(report["catalog"]), 17)
        r, pts = shells[self.model]
        np.testing.assert_array_equal(pts, self.xyz)
        np.testing.assert_allclose(r["size"], [2, 2.3, 2])
        for key in ("eye", "joints", "bands", "margin_cm"):
            self.assertNotIn(key, r)
        review.write_tables(self.folder, report, data, shells)
        self.assertFalse((self.folder/"measurements.csv").exists())
        with (self.folder/"shells.csv").open(encoding="utf-8-sig") as stream:
            row, = list(csv.DictReader(stream))
            self.assertEqual(row["points"], "96")
        self.assertEqual(report["status_counts"]["shell"], 1)
        self.assertEqual(report["status_counts"]["rig"], 0)
        pages = review.plates(self.folder, report, data, shells, probes)
        self.assertEqual([page.name for page in pages], ["00-coverage.png", "01-shells.png"])
        for image in pages:
            with Image.open(image) as png:
                png.verify()

    def test_bad_format(self):
        for offset, fmt, value in ((0, "4s", b"ACP1"), (4, "I", 1011), (8, "I", 0),
                                   (12, "I", 0), (16, "I", 0), (20, "I", 0),
                                   (24, "I", 0), (28, "I", 0), (32, "I", 999),
                                   (36, "I", 31), (40, "f", np.nan), (48, "f", np.inf)):
            raw = bytearray(self.raw)
            struct.pack_into("<"+fmt, raw, offset, value)
            self.path.write_bytes(raw)
            with self.assertRaises(ValueError):
                review.load_shell(self.path)
        for raw in (self.raw[:20], self.raw[:-1], self.raw+b"x", self.raw+bytes(72),
                    self.raw[:52]+self.raw[40:52]+self.raw[64:],
                    self.raw[:40]+self.raw[52:64]+self.raw[40:52]+self.raw[64:]):
            self.path.write_bytes(raw)
            with self.assertRaises(ValueError):
                review.load_shell(self.path)
        self.point_path.write_bytes(self.raw)
        with self.assertRaises(ValueError):
            review.load_shell(self.point_path)
        with self.assertRaises(ValueError):
            review.load_points(self.point_path)

    def test_reject_mismatched_evidence(self):
        for kind, original, altered in (
                ("copy", self.copy, self.copy.replace("4709", "4711")),
                ("copy", self.copy, self.copy.replace("0,2,0,", "0,2,1,")),
                ("bounds", self.bounds, self.bounds.replace("-1.2", "-0.9")),
                ("bounds", self.bounds, self.bounds.replace("-1.2", "nan")),
                ("draw", self.draw, self.draw.replace("4710", "4711")),
                ("draw", self.draw, self.draw.replace(",6,", ",7,"))):
            path = self.folder/f"core-{kind}.csv"
            path.write_text(altered, encoding="ascii")
            report, _, shells, _ = review.collect(self.folder)
            self.assertIn(self.path.name, report["rejected"])
            self.assertFalse(shells)
            path.write_text(original, encoding="ascii")

    def test_both_formats_independent(self):
        self.with_rig()
        report, data, shells, _ = review.collect(self.folder)
        self.assertFalse(report["rejected"])
        self.assertEqual(set(data), set(shells))
        self.assertEqual(report["status_counts"]["rig"], 1)
        self.assertEqual(report["status_counts"]["shell"], 0)
        self.assertTrue(next(r for r in report["catalog"] if r["id"] == self.model)["same_points"])
        other = self.xyz.copy()
        other[-1, 2] -= .1
        self.path.write_bytes(self.header+other.tobytes())
        report, data, shells, _ = review.collect(self.folder)
        self.assertFalse(next(r for r in report["catalog"] if r["id"] == self.model)["same_points"])
        self.assertEqual(report["status_counts"]["conflict"], 1)
        np.testing.assert_array_equal(data[self.model][1], self.xyz)
        np.testing.assert_array_equal(shells[self.model][1], other)
        (self.folder/"core-joints.txt").write_text("0 0\n", encoding="ascii")
        report, data, shells, _ = review.collect(self.folder)
        self.assertIn(self.point_path.name, report["rejected"])
        self.assertFalse(data)
        self.assertIn(self.model, shells)
        report, data, shells, _ = review.collect(self.folder, shell_only=True)
        self.assertFalse(report["rejected"])
        self.assertFalse(data)
        self.assertIn(self.model, shells)

    def test_archive_refuses_partial_or_conflicting_input(self):
        self.with_rig()
        other = self.xyz.copy()
        other[-1, 2] -= .1
        with patch.object(review, "OUTPUT", self.folder/"reports"), \
                patch.object(review, "archive") as archive, \
                patch.object(review, "plates", return_value=[]), \
                patch.object(sys, "argv", ["test", str(self.folder), "--archive"]), \
                redirect_stderr(io.StringIO()), redirect_stdout(io.StringIO()):
            for damaged in (self.raw[:-1], self.header+other.tobytes()):
                self.path.write_bytes(damaged)
                with self.assertRaises(SystemExit) as error:
                    review.main()
                self.assertEqual(error.exception.code, 2)
                archive.assert_not_called()
            self.path.write_bytes(self.raw)
            review.main()
            archive.assert_called_once()

    def test_incomplete_bands_are_not_counted_as_passes(self):
        self.with_rig()
        model, coords, bones, info, eye = review.Session(self.folder).rig(self.point_path)
        probes = {"seat": np.array([[0., 0., 0.], [0., 5., 0.]])}
        result, *_ = review.placement(model, coords, bones, info, eye, probes)
        self.assertEqual(result["bands"][0]["parts"]["seat"]["unknown"], 1)
        self.assertEqual(result["margin_cm"]["seat"]["valid"], 0)
        self.assertIsNone(result["margin_cm"]["seat"]["base"])


if __name__ == "__main__":
    unittest.main()

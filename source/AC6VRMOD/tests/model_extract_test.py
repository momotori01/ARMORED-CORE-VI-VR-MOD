"""Entirely synthetic geometry, with a non-game ID and a private layout."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import model_extract as m
import model_extract_fit as seating

JOINTS = np.array([[0, 0, 0], [0, .2, 0], [0, 2, .1], [0, 2.25, .1],
                   [-1.7, 1.7, 0], [1.7, 1.7, 0]])
LAYOUT = (80, 432, 36)
CLOUD_LAYOUT = (32000, 252000, 15000)


def cloud():
    y, angle = np.meshgrid(np.arange(.05, 2.4, .1), np.linspace(0, 2*np.pi, 120, endpoint=False))
    width = .55 + .9*np.sin(y*.9)**2
    depth = .75 + .75*np.sin(y*1.2)**2
    xyz = np.column_stack(((width*np.cos(angle)).ravel(), y.ravel(), (depth*np.sin(angle)+.28).ravel()))
    points = np.unique(xyz.astype("<f4"), axis=0)
    header = struct.pack("<4s9I", b"ACP1", 9999, 6, 12, 4710, *CLOUD_LAYOUT, 5000, len(points))
    return bytearray(header+JOINTS.astype("<f4").tobytes()+points.tobytes())


def fixture():
    header = 2048
    data = bytearray(header+576)

    def put(offset, fmt, *values):
        struct.pack_into("<"+fmt, data, offset, *values)

    data[:12] = b"FLVER\0L\0\x1b\0\x02\0"
    put(12, "7I", header, 576, 0, 0, 6, 2, 2)
    put(80, "3I", 2, 1, 0)
    for i, (name, xyz) in enumerate(zip(m.JOINTS, JOINTS*m.SIGN)):
        offset = 1504+i*48
        encoded = name.encode("utf-16-le")
        data[offset:offset+len(encoded)] = encoded
        parent = i-1
        local = xyz if not i else xyz-JOINTS[parent]*m.SIGN
        put(128+i*128, "3fI3fhh3f", *local, offset, 0, 0, 0, parent, -1, 1, 1, 1)
        put(1280+i*16, "4hII", parent, -1, -1, -1, i, 0)
    for i, (start, stride, count, vb) in enumerate(((0, 44, 36, 80), (432, 36, 3, 448))):
        put(896+i*48+32, "4I", 1, 1400+4*i, 1, 1416+4*i)
        put(1400+4*i, "I", i)
        put(1416+4*i, "I", i)
        put(992+32*i, "8I", 0, 0, count, start, 2*count, 0, 16, 0)
        n = 8 if not i else 3
        put(1056+i*32, "8I", 0, 0, stride, n, 0, 0, stride*n, vb)
    put(1120, "4I", 1, 0, 0, 1440)
    put(1440, "5I", 0, 0, 2, 0, 0)
    put(1136, "HHII", 0, 6, 0, 1280)
    for i, (a, b, c, d) in enumerate(((0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4),
                                       (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))):
        put(header+12*i, "6H", a, b, c, a, c, d)
    for i in range(8):
        x = (-1, 1, 1, -1)[i % 4]
        z = (-1, -1, 1, 1)[i % 4]
        put(header+80+i*44, "3f", x*(1.5 if i >= 4 else 1), 2.1 if i >= 4 else 0, z*.8)
    put(header+432, "3H", 0, 1, 2)
    for i, p in enumerate(((-.5, .7, -.8), (.5, .7, -.8), (0, 1.9, -1.3))):
        put(header+448+i*36, "3f", *p)
    return data


def binder(payload):
    data = bytearray(160)
    data[:4] = b"BND4"
    struct.pack_into("<I", data, 12, 1)
    struct.pack_into("<Q", data, 32, 36)
    struct.pack_into("<QQIII", data, 72, len(payload), len(payload), 160, 200, 108)
    data[108:138] = "bd_m_9999.flver".encode("utf-16-le")
    return data+payload


class Layouts(unittest.TestCase):
    def test_monitor_shader_boundaries(self):
        from model_extract_comfort import monitor_points
        old = monitor_points()
        proposal = monitor_points(True)
        np.testing.assert_array_equal(old[old[:, 1] >= -.6], proposal[proposal[:, 1] >= -.6])
        for points in (old, proposal):
            x, y, z = (points+[0, 1.05, -.28]).T
            side = .6029-(.6029-.4647)*.25-(.6029-.4647)/.8634**2*(z+.1263)**2
            front = .7371+.27*.4894-.27*y-.29*x*x
            slack = np.minimum.reduce([front-z, .89+z, side-abs(x)])-np.maximum(0., y-1.385)
            self.assertGreaterEqual(slack.min(), -1e-12)
            if points is old:
                np.testing.assert_allclose(slack, 0., atol=1e-12)

    def test_synthetic_headers_against_catalog(self):
        m.OUTPUT.mkdir(parents=True, exist_ok=True)
        mock_data = cloud()
        layouts = m.catalog()
        self.assertEqual(len(layouts), 17)
        with tempfile.TemporaryDirectory(dir=m.OUTPUT) as folder:
            for (vb, stop, count), model in layouts.items():
                vertices = (stop-vb)//44
                struct.pack_into("<I", mock_data, 4, model)
                struct.pack_into("<4I", mock_data, 20, vb, stop, count, vertices)
                path = Path(folder)/f"core-points-{model}.bin"
                path.write_bytes(mock_data)
                number, points, joints, info = m.load_points(path)
                self.assertEqual(number, model)
                self.assertEqual(info["vertices"], vertices)
                if number == 8070:
                    report = m.inspect(number, points, joints, "SYNTHETIC")
                    m.compare(report, points, joints, dict(seat=np.zeros((1, 3))))
                    self.assertAlmostEqual(report["cabin"]["common"]["eye"][1], 1.19)
                    self.assertAlmostEqual(report["cabin"]["current"]["eye"][1], 1.42)


class Inspection(unittest.TestCase):
    def setUp(self):
        m.OUTPUT.mkdir(parents=True, exist_ok=True)
        temp = tempfile.TemporaryDirectory(dir=m.OUTPUT)
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.path = self.folder / "bd_m_9999.flver"
        for context in (patch.dict(m.ASSEMBLY, {9999: "SYNTHETIC"}),
                        patch.object(m, "catalog", return_value={LAYOUT: 9999, CLOUD_LAYOUT: 9999})):
            context.start()
            self.addCleanup(context.stop)

    def test_both_formats_and_output(self):
        self.path.write_bytes(fixture())
        path = self.path.with_suffix(".partsbnd")
        path.write_bytes(binder(fixture()))
        model, triangles, joints = m.load_part(path)
        self.assertEqual(model, 9999)
        np.testing.assert_allclose(joints, JOINTS, atol=1e-6)
        self.assertEqual(triangles.shape, (13, 3, 3))
        np.testing.assert_equal(triangles, m.load_part(self.path)[1])
        with patch.object(m, "OUTPUT", self.folder):
            out = m.export(model, triangles, joints, "SYNTHETIC TEST")
        report = json.loads((out/"inspection.json").read_text(encoding="utf-8"))
        np.testing.assert_allclose(report["size"], [3, 2.1, 2.1])
        np.testing.assert_allclose(report["joints"]["Head"]["from_spine"], [0, 2.05, .1])
        self.assertAlmostEqual(report["joints"]["Head"]["distance"], .15, places=5)
        row = np.loadtxt(out/"core-joints.txt")
        np.testing.assert_allclose(row, np.r_[9999, JOINTS.ravel()], atol=1e-6)
        with Image.open(out/"inspection.png") as png:
            self.assertEqual(png.size, (1600, 970))
            png.verify()

    def test_closest_face_edge_vertex_and_degenerate(self):
        tri = np.array([[[0., 0, 0], [3, 0, 0], [0, 3, 0]]])
        for q, expected in (([1, 1, 1], [1, 1, 0]), ([2, 2, 0], [1.5, 1.5, 0]),
                            ([-1, -1, 0], [0, 0, 0])):
            hit, _ = m.closest(tri, np.array(q))
            np.testing.assert_allclose(hit, expected)
        tri[0, 2] = 0
        hit, d = m.closest(tri, np.array([1., 2, 0]))
        np.testing.assert_allclose(hit, [1, 0, 0])
        self.assertEqual(d, 2)

    def test_reject_mislabeled_alternate_and_incomplete(self):
        for name in ("bd_m_9999_l.flver", "bd_m_1410.flver", "bd_m_0621.flver",
                     "bd_m_8070.flver", "bd_m_9999.partsbnd.dcx"):
            path = self.folder/name
            path.write_bytes(fixture())
            with self.assertRaises(ValueError):
                m.load_part(path)
        with self.assertRaises(ValueError):
            m.verify_layout(fixture()[:-1], 9999)
        with self.assertRaises(ValueError):
            m.binder_model(binder(fixture()), 8070)

    def test_reject_bad_layout_joint_and_index(self):
        for at, fmt, value in ((992+8, "I", 33), (1056+28, "I", 32), (1024+12, "I", 401),
                               (128+12, "I", 1504+48), (2048, "H", 8)):
            data = fixture()
            struct.pack_into("<"+fmt, data, at, value)
            self.path.write_bytes(data)
            with self.assertRaises(ValueError):
                m.load_part(self.path)

    def test_invalid_coordinates(self):
        self.path.write_bytes(fixture())
        model, tri, joints = m.load_part(self.path)
        with self.assertRaises(ValueError):
            m.inspect(model, tri, joints*m.SIGN, "test")
        tri[0, 0, 0] = np.nan
        with self.assertRaises(ValueError):
            m.inspect(model, tri, joints, "test")

    def test_cloud(self):
        path = self.folder/"core-points-9999.bin"
        path.write_bytes(cloud())
        model, xyz, joints, info = m.load_points(path)
        np.testing.assert_allclose(joints, JOINTS)
        self.assertEqual(xyz.shape, (2880, 3))
        self.assertEqual(info["pointCount"], 2880)
        self.assertEqual(info["sample"], 12)
        self.assertGreater(abs(xyz[:, 2].max()), abs(xyz[:, 2].min()))
        report = m.inspect(model, xyz, joints, "SYNTHETIC")
        self.assertIsNone(report["triangles"])
        self.assertNotIn("nearest_surface", report["joints"]["Neck"])
        self.assertIn("nearest_sample", report["joints"]["Neck"])
        with patch.object(m, "OUTPUT", self.folder):
            out = m.export(model, xyz, joints, "SYNTHETIC", info)
        report = json.loads((out/"inspection.json").read_text(encoding="utf-8"))
        self.assertEqual(report["capture"], info)
        if "cabin" in report:
            self.assertFalse(report["cabin"]["collision_verified"])
            with Image.open(out/"seat-sections.png") as png:
                png.verify()

    def test_reject_bad_cloud(self):
        path = self.folder/"core-points-9999.bin"
        data = cloud()
        for at, fmt, value in ((0, "I", 0), (4, "I", 8070), (8, "I", 0),
                               (20, "I", 0), (32, "I", 4999), (36, "I", 2),
                               (112, "f", np.nan), (40, "f", np.inf)):
            damaged = data.copy()
            struct.pack_into("<"+fmt, damaged, at, value)
            path.write_bytes(damaged)
            with self.assertRaises(ValueError):
                m.load_points(path)
        for invalid in (data[:-1], data+b"x", data[:124]+data[112:124]+data[136:],
                        data[:112]+data[124:136]+data[112:124]+data[136:]):
            path.write_bytes(invalid)
            with self.assertRaises(ValueError):
                m.load_points(path)

    def test_convex_section_margins(self):
        # The corner (1.5,1.5) fits the X/Z extrema but is outside the diamond.
        xyz = np.array([[-2., 0, 0], [0, 0, 2], [2, 0, 0], [0, 0, -2],
                        [0, .25, 0], [1, .25, 0], [2, .25, 0]])
        polygons = seating.sections(xyz, 0.)
        self.assertEqual(list(polygons), [0])
        parts = {"seat": np.array([[0., 0, 0], [1.5, 0, 1.5], [0, .25, 0]]),
                 "controls": np.array([[0., .35, 0]])}
        result, marks = seating.evaluate(parts, np.zeros(3), 0., polygons)
        self.assertEqual(result["parts"]["seat"]["outside"], 1)
        self.assertEqual(result["parts"]["seat"]["unknown"], 1)
        self.assertIsNone(result["parts"]["controls"]["min_margin"])
        np.testing.assert_allclose(marks["seat"][1], [np.sqrt(2), -1/np.sqrt(2), np.nan])


def demo():
    m.OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=m.OUTPUT) as folder, \
            patch.dict(m.ASSEMBLY, {9999: "SYNTHETIC TEST"}), \
            patch.object(m, "catalog", return_value={CLOUD_LAYOUT: 9999}):
        path = Path(folder)/"core-points-9999.bin"
        path.write_bytes(cloud())
        model, xyz, joints, info = m.load_points(path)
        print(m.export(model, xyz, joints, "SYNTHETIC ACP1", info))


if __name__ == "__main__":
    if sys.argv[1:] == ["--demo"]:
        demo()
    else:
        unittest.main()

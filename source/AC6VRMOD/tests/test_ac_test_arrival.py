"""Run with python -I -B tests/test_ac_test_arrival.py. Captures are optional."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from ac_test_arrival import has_arrived, is_ac_test_hud, hud_evidence


def fixture(scale, omit=''):
    """Geometric cues only. No enemy, reticle, world image or AP reading."""
    width, height = 640*scale, 360*scale
    raw = bytearray(width*height*3)

    def dot(x, y):
        offset = 3*((y*scale + scale//2)*width + x*scale + scale//2)
        raw[offset:offset+3] = bytes((146, 170, 183))

    for name, start, end, y in [('ap', 43, 158, 298), ('en', 222, 418, 306)]:
        if omit != name:
            for x in range(start, end):
                dot(x, y)
                dot(x, y+1)
    if omit != 'digits':
        for x in range(101, 160, 12):
            for y in range(284, 294):
                dot(x, y)
                dot(x+7, y)
    if omit != 'compass':
        for x in range(194, 448, 4):
            dot(x, 335 + int(0.00015*(x-320)**2))
    for name, x in [('left', 29), ('right', 610)]:
        if omit != name:
            for y in (113, 117, 128, 132, 139, 150, 154, 165, 169, 176, 191, 206, 213, 228, 232):
                dot(x, y)
    return f'P6\n{width} {height}\n255\n'.encode() + raw


class ArrivalTests(unittest.TestCase):
    def test_region_and_sequence_guards(self):
        with tempfile.TemporaryDirectory() as folder:
            for scale in (1, 3):
                prefix = 'manual' if scale == 1 else 'inspect'
                a, b, c = [Path(folder)/f'{prefix}-{i:03d}.ppm' for i in range(1, 4)]
                good = fixture(scale)
                for path in (a, b, c):
                    path.write_bytes(good)
                self.assertTrue(has_arrived(a, b))
                self.assertTrue(has_arrived(str(b), str(c)))
                for pair in [(None, a), (a, str(a)), (a, c), (b, a), (c, None)]:
                    self.assertFalse(has_arrived(*pair))
                for missing in ('ap', 'en', 'digits', 'compass', 'left', 'right'):
                    with self.subTest(scale=scale, missing=missing):
                        b.write_bytes(fixture(scale, missing))
                        self.assertFalse(is_ac_test_hud(b))
                        self.assertFalse(has_arrived(a, b))
                        self.assertFalse(has_arrived(b, c))
                for data in (b'', good[:-1], good+b'!', b'P6\n640 480\n255\n', b'P6\n640 360\n255\n'+bytes(640*360*3)):
                    b.write_bytes(data)
                    self.assertFalse(is_ac_test_hud(b))
                b.unlink()
                self.assertFalse(has_arrived(a, b))

    def test_recorded_transitions(self):
        for session, first, pause in [('202313-53528', 64, 96), ('204500-58728', 69, 71)]:
            folder = ROOT/'offline'/'addons'/('ac-test-20261221-'+session)
            if not folder.is_dir():
                self.skipTest('local manual recordings unavailable')
            paths = [folder/f'manual-{i:04d}.ppm' for i in range(1, pause+2)]
            for i, path in enumerate(paths, 1):
                self.assertTrue(path.is_file(), path)
                self.assertEqual(is_ac_test_hud(path), first <= i < pause, path)
                if i > 1:
                    self.assertEqual(has_arrived(paths[i-2], path), first < i < pause, path)
            self.assertGreaterEqual(hud_evidence(paths[first-2]).en, 50)

    def test_operation_menu(self):
        folder = ROOT/'offline'/'addons'/'ac-test-20261221-205841-57012'
        if not folder.is_dir():
            self.skipTest('local OPERATION recording unavailable')
        for i in range(1, 9):
            path = folder/f'inspect-{i:03d}.ppm'
            self.assertEqual(path.stat().st_size, 6220817)
            self.assertFalse(is_ac_test_hud(path), path)

    def test_full_size_separated_hud(self):
        folder = ROOT/'確認画像'/'20261221-204645_AC_TEST_分離HUD_黒白'
        if not folder.is_dir():
            self.skipTest('local separated planes unavailable')
        try:
            from PIL import Image
        except ImportError:
            self.skipTest('Pillow unavailable for PNG test')
        with Image.open(folder/'black.png') as image:
            self.assertTrue(is_ac_test_hud(image))
            self.assertTrue(is_ac_test_hud(image.resize((640, 360), Image.Resampling.BILINEAR)))
            self.assertFalse(has_arrived(image, image))
        self.assertFalse(is_ac_test_hud(folder/'white.png'))


if __name__ == '__main__':
    unittest.main()

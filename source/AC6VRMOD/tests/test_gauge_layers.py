"""Offline layer math and negative controls. No capture is required."""
from pathlib import Path
import runpy
import unittest

L = runpy.run_path(str(Path(__file__).resolve().parents[1]/"tools"/"ac_test_gauge_layers.py"))
rgba = 0x01010101


class Layers(unittest.TestCase):
    def test_underlay_preexists(self):
        for u in range(249, 256):
            for v in range(145, u):
                under, letters, both = L["split"]((0, 0, 0, u*rgba, v*rgba, v*rgba))
                self.assertEqual(letters, 0)
                self.assertEqual(under, both)
                self.assertEqual(L["over"](under, u*rgba), (v*rgba) & 0xffffff)

    def test_letter_alone_is_not_total(self):
        a, b, c = L["split"]((0, 0, 0xbfb299, 0xffffffff, 0xa5a5a5a5, 0x29e8dbc2))
        self.assertNotEqual(b, c)
        for background in (0, 0xffffff, 0x937459, 0xff, 0xff00, 0xff0000):
            staged = L["over"](b, L["over"](a, background))
            self.assertLessEqual(L["error"](staged, L["over"](c, background)), 1)

    def test_unverified(self):
        for row in ((1, 0, 0, 255*rgba, 254*rgba, 254*rgba),
                    (0, 0, 0, 249*rgba, 254*rgba, 254*rgba),
                    (0, 0, 0, 248*rgba, 200*rgba, 200*rgba),
                    (0, 0, 1, 249*rgba, 200*rgba, 199*rgba),
                    (0, 0, 0, 255*rgba, 200*rgba, 199*rgba+8),
                    (0, 0, 0, 255*rgba, 0, 0)):
            self.assertRaises(ValueError, L["split"], row)


if __name__ == "__main__":
    unittest.main()

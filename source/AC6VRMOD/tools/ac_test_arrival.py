"""Offline AC TEST arrival check for the default 16:9 HUD.

Call has_arrived(previous, current) with two consecutive captures after the
AC TEST confirmation. This identifies the combat HUD, not a particular map.
Inputs are PIL images or local image paths. Game P6 dumps need no packages.
No polling, input, game state access, filesystem writes or retained frames.
"""
from os import PathLike
from pathlib import Path
import re
from typing import NamedTuple


class Evidence(NamedTuple):
    ap: int = 0         # supported columns out of 56
    digits: int = 0     # occupied digit cells out of 5, no OCR
    en: int = 0         # supported columns out of 96
    compass: int = 0    # strongest phase minus next non-adjacent phase
    left: int = 0       # speed scale peaks out of 15
    right: int = 0      # altitude scale peaks out of 15

    @property
    def visible(self):
        # During the blue grid transition AP, EN and compass can appear
        # before the two side scales. Wait for the complete stationary HUD.
        scales = self.compass >= 10 and min(self.left, self.right) >= 7
        return self.ap >= 39 and self.digits >= 4 and self.en >= 50 and scales


_SIZES = ((640, 360), (1920, 1080))
_NAME = re.compile(r'(manual|inspect)-(\d+)\.ppm', re.I)


def _rgb(image):
    if isinstance(image, (str, PathLike)):
        path = Path(image)
        if path.suffix.lower() == '.ppm':
            # Exact game dump header and length. A partially written capture
            # must fail closed even if its HUD rows are already present.
            with path.open('rb') as stream:
                if stream.readline(4) != b'P6\n':
                    return None
                size = stream.readline(16)
                for w, h in _SIZES:
                    if size == f'{w} {h}\n'.encode() and stream.readline(5) == b'255\n':
                        raw = stream.read(3*w*h + 1)
                        if len(raw) == 3*w*h:
                            return w, raw
            return None
        from PIL import Image
        try:
            with Image.open(path) as opened:
                return _rgb(opened)
        except Image.DecompressionBombError:
            return None
    if getattr(image, 'size', None) in _SIZES:
        return image.width, image.convert('RGB').tobytes()
    return None


def hud_evidence(image):
    """Return the per-region measurements, or zeroes for unreadable inputs."""
    try:
        frame = _rgb(image)
    except (OSError, ValueError, TypeError, ImportError, EOFError):
        return Evidence()
    if frame is None:
        return Evidence()
    width, rgb = frame
    scale = width // 640
    pitch = 3*width

    def pixel(x, y):
        return (scale*y + scale//2)*pitch + 3*(scale*x + scale//2)

    def bar(start, stop, y):
        count = 0
        for x in range(start, stop, 2):
            pos = pixel(x, y)
            r, g, b = rgb[pos:pos+3]
            # Blue-white fill on two adjacent rows, bracketed by darker rows.
            if (105 <= r <= 202 and 8 <= g-r <= 50 and 16 <= b-r <= 78
                    and rgb[pos+scale*pitch] >= 85
                    and r-max(rgb[pos-scale*pitch], rgb[pos+2*scale*pitch]) >= 30):
                count += 1
        return count

    ap = bar(44, 156, 298)
    en = bar(224, 416, 306)
    digits = 0
    for start in range(101, 160, 12):
        bright = 0
        for y in range(284, 294):
            for x in range(start, start+10):
                pos = pixel(x, y)
                r, g, b = rgb[pos:pos+3]
                bright += 105 <= r <= 230 and 4 <= g-r <= 58 and 10 <= b-r <= 85
        digits += 14 <= bright <= 80

    def ticks(x):
        count = 0
        for y in (113, 117, 128, 132, 139, 150, 154, 165, 169, 176, 191, 206, 213, 228, 232):
            pos = pixel(x, y)
            count += rgb[pos] - max(rgb[pos-scale*pitch], rgb[pos+scale*pitch]) >= 20
        return count

    # Compass ticks are spaced every four thumbnail pixels. Heading changes
    # their phase, and the outer ends of the scale curve slightly downwards.
    period = 4*scale
    peaks = [0]*period
    for x in range(168*scale, 472*scale):
        y = 335 + int(0.00015*(x/scale-320)**2)
        for row in range(y-1, y+2):
            pos = (row*scale+scale//2)*pitch + x*3
            if rgb[pos] - max(rgb[pos-3*scale], rgb[pos+3*scale]) >= 10:
                peaks[x % period] += 1
                break
    best = peaks.index(max(peaks))
    other = max(n for i, n in enumerate(peaks) if scale <= (i-best) % period <= 3*scale)
    return Evidence(ap, digits, en, peaks[best]-other, ticks(29), ticks(610))


def is_ac_test_hud(image):
    """Single-frame check. Use has_arrived for an arrival decision."""
    return hud_evidence(image).visible


def has_arrived(previous, current):
    """Require two positives. For numbered game files enforce session and order.

    For PIL images the caller supplies consecutive observations, including
    negative frames. Never skip a failed frame or pass the same object twice.
    """
    if previous is None or current is None or previous is current:
        return False
    if isinstance(previous, (str, PathLike)) and isinstance(current, (str, PathLike)):
        a, b = Path(previous), Path(current)
        if a == b or a.parent != b.parent:
            return False
        first, last = _NAME.fullmatch(a.name), _NAME.fullmatch(b.name)
        if first or last:
            if not (first and last and first[1].lower() == last[1].lower()
                    and int(last[2]) == int(first[2])+1):
                return False
    return is_ac_test_hud(previous) and is_ac_test_hud(current)

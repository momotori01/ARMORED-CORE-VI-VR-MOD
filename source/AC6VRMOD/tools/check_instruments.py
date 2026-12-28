"""Measure the fixed flight and ignition previews, without rendering or writing files.

Run python -I tools/check_instruments.py --self-test with NumPy installed.
Use --font-test instead to validate only the vector font without preview files.
Windows are in output pixels for the poses and FOVs of tests/garage_replay.cpp.
Contrast is the difference of encoded Rec.709 luma percentiles (0..255).
"""
import argparse
import re
from pathlib import Path
import numpy as np

BUILD = Path(__file__).resolve().parents[1] / "build"
# Centres of the eight 4 px switch lenses: five left, three right.
LENSES = (150, 165, 180, 195, 210, 239, 254, 269)
WORDS = {"000-dark": "STANDBY", "239-ready": "READY", None: "ONLINE"}  # ONLINE: the letters only, no picture of this pose


def outlines():
    """Read the curve controls, independently of HLSL letter and path indices."""
    shader = (BUILD.parent / "src/startup_panel.hpp").read_text(encoding="utf-8")
    table = shader.partition("panelPaths[")[2].partition("};")[0]
    font = {}
    for letter, data in re.findall(r"// ([A-Z])\s+([^/]+)", table):
        font[letter] = [tuple(map(int, row.split(","))) for row in re.findall(r"int4\(([^)]+)\)", data)]
    if set(font) != set("STANDBYREOLIC") or not all(font.values()):
        raise ValueError("incomplete panel path data")
    return font


FONT = outlines()


def word_width(word):
    return sum(36 if c == "I" else 132 for c in word)-20


def reference(word, width, height):
    """Signed stroke distance at pixel centres and individual character slices."""
    scale = word_width(word) / width
    x = (np.arange(width)+.5)*scale
    y = (np.arange(height)[:, None]+.5)*100/height
    dist = np.full((height, width), np.inf)
    start, spans = 0, []
    for char in word:
        end = start + (16 if char == "I" else 112)
        span = slice(round(start/scale), round(end/scale))
        spans.append(span)
        u = x[span]-start
        for a, b, c, d in FONT[char]:
            if a < 0:
                # Project onto the arc, clamping the angle at both tangents.
                qx, qy = (u+a)*np.sign(c), (y-b)*np.sign(d)
                angle = np.where((qx >= 0) & (qy >= 0), np.arctan2(qy, qx),
                                 np.where(qx > qy, 0, np.pi/2))
                radius = abs(c)
                gap = np.hypot(qx-radius*np.cos(angle), qy-radius*np.sin(angle))
            else:
                dx, dy = c-a, d-b
                t = np.clip(((u-a)*dx+(y-b)*dy)/(dx*dx+dy*dy), 0, 1)
                gap = np.hypot(u-a-t*dx, y-b-t*dy)
            dist[:, span] = np.minimum(dist[:, span], gap)
        start = end+20
    return dist-(9.7 if word in ("ACS", "EN") else 5.9), spans


def check_letters(word, ink):
    h, w = ink.shape
    distance, spans = reference(word, w, h)
    ideal = distance <= 0
    # The small labels have only about two pixels per stroke. Compare each
    # silhouette separately so a missing narrow I cannot be averaged away.
    padded = np.pad(ink, ((0, 0), (1, 1)))
    for index, (letter, span) in enumerate(zip(word, spans)):
        if letter == "I":
            # A single vertical stem can occupy one to three full columns.
            stem = padded[:, span.start:span.stop+2]
            if not 1 <= (stem.sum(0) >= .75*h).sum() <= 3:
                raise ValueError(f"{word} missing or thick I")
            continue
        # A preview stroke is only two pixels wide. Allow one pixel of
        # horizontal rasterization error without moving adjacent letters.
        b = ideal[:, span]
        score = 0.
        for shift in (-1, 0, 1):
            start = span.start + shift
            a = padded[:, start+1:start+1+b.shape[1]]
            score = max(score, (a & b).sum() / max(1, (a | b).sum()))
        if score < .54:
            raise ValueError(f"{word} glyph {index+1} ({letter}) overlap {score:.0%}")
    if (ink & ~ideal).sum() > .42*ideal.sum():
        raise ValueError(f"{word} excessive fill or missing spacing")


# Relative X from LCD centre, absolute Y. Exclude the lower-left objective underline at
# y=811 and the ticks above/below the bars. Minimum dimensions and contrast
# allow small changes to filtering, while protecting the outermost letters.
#             x0   y0    x1  y1    width height contrast  glyphs
WINDOWS = {
    "AP":       (-2, 641, 134, 680, 120, 24, 150, 5),
    "AP bar": (-192, 681, 192, 700, 360,  5, 130, 0),
    "ACS":    (-235, 702,-186, 726,  36, 13, 120, 3),
    "EN":     (-222, 727,-186, 750,  23, 13, 130, 2),
    "objective":(-226,789, -42,811, 137,  8, 120, 0),
}


def load(path, side):
    magic, size, peak, pixels = path.read_bytes().split(b"\n", 3)
    if (magic, size.split(), peak) != (b"P6", [str(side).encode()]*2, b"255"):
        raise ValueError(f"{path}: expected {side}x{side} RGB8 PPM")
    return np.frombuffer(pixels, np.uint8).reshape(side, side, 3)


def luma(rgb):
    return rgb @ np.array([.2126, .7152, .0722], dtype=np.float32)


def region(panel, x0, y0, x1, y1):
    return panel[y0-630:y1-630, x0+260:x1+260]


def extent(mask):
    # Ignore isolated specular pixels and the faint scene left by HUD separation.
    rows = np.flatnonzero(mask.sum(1) >= max(2, mask.shape[1]*.07))
    cols = np.flatnonzero(mask.sum(0) >= 2)
    if not rows.size or not cols.size:
        raise ValueError("no visible ink")
    return cols[0], rows[0], cols[-1]+1, rows[-1]+1


def readout(name, normal, damage):
    _, _, _, _, min_w, min_h, min_delta, count = WINDOWS[name]
    y = luma(normal)
    ink = y > 128
    left, top, right, bottom = extent(ink)
    if name == "AP bar":
        # Only the continuous fill counts. Thin vertical end caps survive
        # even when the interior is empty or broken in two.
        active = ink.sum(0) >= 4
        edges = np.flatnonzero(np.diff(np.pad(active.astype(int), 1)))
        if not edges.size:
            raise ValueError("missing AP bar")
        left, right = max(edges.reshape(-1, 2), key=lambda pair: pair[1]-pair[0])
        ink[:, :left] = ink[:, right:] = False
    w, h = right-left, bottom-top
    delta = np.percentile(y, 95) - np.percentile(y, 20)
    if w < min_w or h < min_h or delta < min_delta:
        raise ValueError(f"small or faint: {w}x{h}, contrast {delta:.0f}")
    if name in ("ACS", "EN"):
        # Follow the compact proportions of the AP caption (25 x 14).
        if w > 14*count or h > 16:
            raise ValueError(f"oversized gauge caption: {w}x{h}")
        check_letters(name, ink[top:bottom, left:right])
    elif count:
        # Check individual characters too. A missing middle digit does not
        # change the outer extent of the string.
        for i, glyph in enumerate(np.array_split(ink[top:bottom, left:right], count, axis=1)):
            if not .17 < glyph.mean() < .81 or glyph.any(1).sum() < min_h:
                raise ValueError(f"clipped or blank character {i+1}")
    elif name == "objective" and any(part.sum() < 8 for part in np.array_split(ink[:, left:right], 15, axis=1)):
        raise ValueError("gap in objective text")
    r, g, b = damage.astype(np.float32).transpose(2, 0, 1)
    # Compare the red warning field before the shader's bright-stroke lift.
    # Reconstruct smoothstep from the *normal* image, independent of the
    # warning output. The fixed preview uses gamma 2.2, not the sRGB curve.
    linear = (normal.astype(np.float32)/255)**2.2
    t = np.clip((np.minimum(linear[..., 1], linear[..., 2])-.06)/.59, 0, 1)
    lift = t*t*(3-2*t)
    shown = (damage.astype(np.float32)/255)**2.2
    field = np.maximum(0, shown-lift[..., None]*[.06, .24, .155])
    rr, gg, bb = (255*field**(1/2.2)).transpose(2, 0, 1)
    warning = (rr > 90) & (rr > 1.5*gg) & (rr > 1.5*bb) & (r > g) & (r > b)
    # The unclipped source can exceed the decoded normal sample. Check a
    # lower bound on the visible green and blue lifts with 2 code values
    # of tolerance for the two 8-bit conversions.
    expected = [.003, .001]+linear[..., 1:]*[.19, .095]+lift[..., None]*[.24, .155]
    floor = 255*np.minimum(1, expected)**(1/2.2)
    bright = ink & (lift > .5)
    if bright.any() and (damage[..., 1:][bright]+2.0 < floor[bright]).any():
        raise ValueError("missing warning stroke lift")
    low = luma(damage)
    retained = np.median(low[ink])-np.percentile(low, 20)
    if warning.mean() < .93 or retained < 36:
        raise ValueError(f"low AP red {warning.mean():.1%}, retained contrast {retained:.0f}")
    return w, h, delta, retained


def tracks(panel):
    # The fixture has an empty ACS track and a short red EN warning.
    acs = luma(region(panel, -166, 705, 213, 722))
    middle = np.median(acs[6:12], axis=0)
    edges = np.minimum(acs[:5].max(0), acs[-4:].max(0))
    if (edges-middle > 55).mean() < .88:
        raise ValueError("missing or filled ACS track")
    r, g, b = region(panel, -175, 727, 215, 749).astype(np.float32).transpose(2, 0, 1)
    red = (r > 185) & (r > 2*g) & (r > 2*b)
    left, top, right, bottom = extent(red)
    if left > 9 or not 65 <= right-left <= 95 or bottom-top < 5 or red.sum() < 360:
        raise ValueError("wrong EN warning length or thickness")
    red_delta = np.median(r[red])-np.median(r[~red])
    if red_delta < 140:
        raise ValueError("faint EN warning")
    return np.median(edges-middle), right-left, bottom-top, red_delta


def blackout(panel, world):
    # The shutdown display is electrically dark, including the warning layer.
    lcd = np.concatenate((panel[10:56, 126:394].reshape(-1, 3),
                          panel[56:184, 21:499].reshape(-1, 3)))
    dark = lcd.max(1) <= 4
    if (~dark).sum() > 20 or (world.max(2) > 4).mean() > .001:
        raise ValueError(f"blackout incomplete: LCD black {dark.mean():.2%}")
    return dark.mean()


def startup(word, rgb, names=False):
    # Fixed 960-square ignition pose. The centre of the title is at LCD
    # v=.46 (row 763), the eight 4 px switch lenses at v=.56 (row 787).
    y = luma(rgb)
    title = y[58:88, 132:288]
    ink = title > 86
    rows, cols = np.nonzero(ink)
    if not rows.size:
        raise ValueError(f"missing {word}")
    left, top, right, bottom = cols.min(), rows.min(), cols.max()+1, rows.max()+1
    w, h = right-left, bottom-top
    if abs(w-.152*word_width(word)) > 4 or not 13 <= h <= 17:
        raise ValueError(f"expected compact {word}, got {w}x{h} ink")
    if abs(left+right-title.shape[1]) > 6 or abs(top+bottom-title.shape[0]) > 6:
        raise ValueError(f"{word} off centre")
    check_letters(word, ink[top:bottom, left:right])
    contrast = np.median(title[ink]) - np.median(title[~ink])
    if not 90 <= contrast <= 165:
        raise ValueError(f"{word} contrast {contrast:.0f}")
    if names:
        return w, h, contrast  # the names of the switches and OK are around it: tests/start_labels.cpp

    outside = y > 12
    outside[58:88, 132:288] = False
    for i, x in enumerate(LENSES):
        led = y[92:103, x-5:x+5]
        level = np.percentile(led, 95)
        if not 8 <= (led > 24).sum() <= 26 or not 42 < level < 175:
            raise ValueError(f"{word} indicator {i+1} missing or oversized")
        if (level > 100) != (word != "STANDBY"):
            raise ValueError(f"{word} indicator {i+1} wrong latch state")
        outside[92:103, x-5:x+5] = False
    if outside.any():
        raise ValueError(f"{word} expected black surround, got {outside.sum()} lit pixels")
    return w, h, contrast


def font_test():
    """CPU-only check, also usable while the previews are being regenerated."""
    words = {}
    for word in (*WORDS.values(), "ACS", "EN"):
        label = word in ("ACS", "EN")
        width = round(word_width(word)*(.102 if label else .152))
        height = 14 if label else 15
        field, spans = reference(word, width, height)
        ink = field <= 0
        check_letters(word, ink)
        for span in spans:
            clipped = ink.copy()
            clipped[:, span] = False
            try:
                check_letters(word, clipped)
            except ValueError:
                continue
            raise AssertionError(f"missed blank letter in {word}")
        if not label:
            tile = np.zeros((150, 420, 3), np.uint8)
            x, y = 210-width//2, 73-height//2
            tile[y:y+height, x:x+width] = (ink*130)[:, :, None]
            for x in LENSES:
                tile[95:99, x-2:x+2] = 55 if word == "STANDBY" else 145
            startup(word, tile)
            words[word] = tile
    for word, bad in damaged_titles(words):
        try:
            startup(word, bad)
        except ValueError:
            continue
        raise AssertionError(f"missed damaged {word} panel")
    print("vector font OK (5 words, 23 missing-letter cases, 4 damaged panels)")


def damaged_titles(words):
    yield "READY", words["STANDBY"]
    # Remove the narrow I while leaving ONLINE's outer dimensions intact.
    broken = words["ONLINE"].copy()
    broken[58:88, 218:222] = 0
    yield "ONLINE", broken
    broken = words["READY"].copy()
    broken[92:103, 205:215] = 0
    yield "READY", broken
    broken = words["STANDBY"].copy()
    broken[22, :] = 70
    yield "STANDBY", broken


def self_test(panel, low, black, world, words):
    rejected = 0

    def reject(fn, *args):
        nonlocal rejected
        try:
            fn(*args)
        except ValueError:
            rejected += 1
            return
        raise AssertionError(f"{fn.__name__} accepted damaged fixture")

    for name, window in WINDOWS.items():
        tile = region(panel, *window[:4])
        tint = region(low, *window[:4])
        cut = tile.copy()
        left, _, right, _ = extent(luma(tile) > 128)
        cut[:, :left+(right-left)//3] = 0
        reject(readout, name, cut, tint)
        reject(readout, name, tile//3, tint)
        reject(readout, name, tile, tile)
        if name in ("AP", "AP bar", "EN", "objective"):
            faded = tint.copy()
            faded[..., 1:] //= 2
            reject(readout, name, tile, faded)
            white = tint.copy()
            white[luma(tile) > 128] = 255
            reject(readout, name, tile, white)
        if name in ("AP", "AP bar", "objective"):
            missing = tile.copy()
            mid = tile.shape[1]//2
            missing[:, mid-12:mid+12] = 0
            reject(readout, name, missing, tint)
    for row in (705, 727):
        broken = panel.copy()
        broken[row-630:row-630+22, 85:475] = 0
        reject(tracks, broken)
    reject(blackout, panel, world)
    reject(blackout, black, np.full_like(world, 74))
    reject(startup, "READY", words["STANDBY"], True)
    broken = words["READY"].copy()
    broken[58:88, 195:215] = 0
    reject(startup, "READY", broken, True)
    return rejected


def inspect_eye(build, eye, test):
    cx = 747 if eye == "L" else 693
    ix = 513 if eye == "L" else 447
    flight = build / "replay-flight"
    ignition = build / "replay-ignition"
    normal, low, dead = [load(flight / f"flight-{n}-{eye}.ppm", 1440) for n in range(3)]
    panel, damage, black = [f[630:820, cx-260:cx+260] for f in (normal, low, dead)]
    world = dead[100:460, 475:965]
    words = {word: load(ignition / f"{frame}-{eye}.ppm", 960)[675:825, ix-210:ix+210]
             for frame, word in WORDS.items() if frame}
    sizes = {}
    for name, window in WINDOWS.items():
        try:
            w, h, delta, red = readout(name, region(panel, *window[:4]),
                                       region(damage, *window[:4]))
        except ValueError as exc:
            raise ValueError(f"{name}: {exc}") from exc
        sizes[name] = (w, h)
        print(f"{eye} {name:9} {w}x{h}px contrast={delta:.0f} low-AP={red:.0f}")
    acs, w, h, red_delta = tracks(panel)
    sizes["EN bar"] = (w, h)
    dark = blackout(black, world)
    print(f"{eye} ACS edge contrast={acs:.0f} EN red={w}x{h}px "
          f"red-channel delta={red_delta:.0f} blackout={dark:.2%}")
    for word, tile in words.items():
        w, h, delta = startup(word, tile, True)
        sizes[word] = (w, h)
        print(f"{eye} {word:9} {w}x{h}px contrast={delta:.0f}")
    if test:
        rejected = self_test(panel, damage, black, world, words)
        print(f"{eye} self-test OK ({rejected} negative cases)")
    return sizes


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=BUILD)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--font-test", action="store_true", help="test vector glyphs without PPMs")
    args = parser.parse_args()
    if args.self_test or args.font_test:
        font_test()
    if args.font_test:
        raise SystemExit(0)
    results = {}
    for eye in "LR":
        try:
            results[eye] = inspect_eye(args.build, eye, args.self_test)
        except (OSError, ValueError) as error:
            print(f"{eye} FAIL: {error}")
    if len(results) != 2:
        raise SystemExit(1)
    for name, (w, h) in results["L"].items():
        rw, rh = results["R"][name]
        if abs(w-rw) > 4 or abs(h-rh) > 2:
            raise SystemExit(f"FAIL: {name} stereo size mismatch")
    print("instruments OK (both eyes)")

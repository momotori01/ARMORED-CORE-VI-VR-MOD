"""Offline F4975-style AP reconstruction. Never emit a live HUD/marker packet."""
import argparse
from array import array
import json
from pathlib import Path
import runpy
import struct
import sys

P = runpy.run_path(str(Path(__file__).with_name("ac_test_gauge_pixels.py")))
R, G, require = P["R"], P["G"], P["require"]
WIDTH = 1920
TILE = 256
CHANNELS = (0, 8, 16)


def ratio(after, before):
    require(0 < before <= 255 and 0 <= after <= before, "unresolved transmission")
    return (255*after+before//2)//before


def split(row):
    a, b, c, wa, wb, wc = row
    # Only a dark underlay and RGB premultiplied on black have been observed.
    # The first draw can overlap a pre-existing dark edge. Undo its attenuation.
    u, v, w = wa >> 24, wb >> 24, wc >> 24
    require(not a and not b and c >> 24 == 0 and wa == u*0x01010101 and wb == v*0x01010101
            and u >= 249 and v >= 145 and u > v >= w and (u == 255 or (c, wc) == (b, wb)),
            "unsupported prior HUD or changed blend")
    require(all(abs(((wc >> k) & 255) - min(255, ((c >> k) & 255)+w)) <= 1 for k in CHANNELS),
            "non-affine foreground")
    return ((255-ratio(v, u)) << 24, c | ((255-ratio(w, v)) << 24), c | ((255-ratio(w, u)) << 24))


def over(src, dst):
    t = 255-(src >> 24)
    return sum(min(255, ((src >> k) & 255)+((((dst >> k) & 255)*t+127)//255)) << k for k in CHANNELS)


def error(a, b):
    return max(abs(((a >> k) & 255)-((b >> k) & 255)) for k in CHANNELS)


def rebuild(cells, shadow, face, body, stamp, out=None):
    header = R["HEADER"].unpack_from(body)
    require(len(body) == R["HEADER"].size+8*R["SIZE"] and (header[4], header[8]) == stamp,
            "wrong display")
    require(bool(face) and face < shadow and shadow == set(cells), "unexpected coverage")
    require(len(list(R["components"](face))) == 5, "unexpected text")
    left, top, right, bottom = R["bounds"](shadow)
    require((left, top, right, bottom) == (296, 846, 486, 887), "unknown AP layout")
    size = R["SIZE"]
    final = memoryview(body)[R["HEADER"].size:].cast("I")
    restored = array("I", final)
    prior = []
    before = set()
    outside = []
    layers = [array("I", [0])*(TILE*TILE) for _ in range(3)]
    endpoint = combined_error = 0
    for i, values in cells.items():
        a, b, c, wa, wb, wc = values
        require((c, wc) == (final[i], final[size+i]), "subsequent HUD change")
        u, v, all_in = split(values)
        require((i in face) == bool(c) and (i in face) == (wc != wb), "glyph group mismatch")
        if (a, wa) != (0, 0xffffffff):
            before.add(i)
            prior.append((i % WIDTH, i // WIDTH, wa >> 24))
        restored[i], restored[size+i] = a, wa
        # The destination tile is built from command cells only, not a cut-out.
        x, y = i % WIDTH-left+1, i // WIDTH-top+3
        for layer, value in zip(layers, (u, v, all_in)):
            layer[y*TILE+x] = value
        for base, mid, result in ((a, b, c), (wa, wb, wc)):
            require(over(u, base) == mid & 0xffffff, "inexact underlay reconstruction")
            endpoint = max(endpoint, error(over(v, mid), result), error(over(all_in, base), result))
        for bg in (0, 0xffffff, 0x937459, 0xff, 0xff00, 0xff0000):
            combined_error = max(combined_error, error(over(all_in, bg), over(v, over(u, bg))))
    require(endpoint <= 1 and combined_error <= 1 and not (before & face), "layer precision or overlap")
    for y in range(top, bottom):
        for x in range(left, right):
            i = y*WIDTH+x
            if i not in cells and (final[i], final[size+i]) != (0, 0xffffffff):
                outside.append((x, y, final[size+i] >> 24))
    # This checks the complete image, including neighbouring HUD and the 8
    # pixels inside the old bounds which the commands never touched.
    changed = {i for i in range(size) if (restored[i], restored[size+i]) != (final[i], final[size+i])}
    require(changed == shadow, "unrelated change or missing restoration")
    if out:
        out.mkdir(exist_ok=True)
        with (out/"layers.bin").open("wb") as f:
            for layer in layers:
                layer.tofile(f)
    return dict(frame=stamp[0], qpc=stamp[1], support=len(shadow), digits=len(face),
                underlay_only=len(shadow-face), prior=len(prior), prior_cells=sorted(prior),
                later_changes=0, unaffected_inside=outside, unrelated_changes=len(changed-shadow),
                unaffected_outside_layer=size-len(shadow), max_endpoint_error=endpoint,
                max_separate_vs_combined=combined_error, coefficients="estimated from UNORM endpoint ratios",
                suppress=False, live=False)


def audit(folder, out=None):
    info = P["audit"](folder)
    require(info["later_change"] == 0 and info["endpoint_error"] <= 1, "ambiguous final contribution")
    report = G["audit"](folder)
    stamp = report["frame"], report["qpc"]
    require(stamp == (info["frame"], info["qpc"]), "mixed frame")
    raw = folder/"gauge-text.ac6probe"
    require(raw.stat().st_size <= P["HEADER"].size+8192*P["CELL"].size, "oversize input")
    cells, shadow, face = P["decode"](raw.read_bytes(), report)
    return rebuild(cells, shadow, face, (folder/"display.ac6hud").read_bytes(), stamp, out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--out", type=Path, help="write only the isolated offline WARP texture fixture")
    args = parser.parse_args()
    try:
        report = audit(args.folder, args.out)
        print(json.dumps(report, indent=2))
    except (OSError, ValueError, TypeError, KeyError, IndexError, struct.error) as exc:
        print(json.dumps(dict(suppress=False, live=False, error=str(exc))))
        sys.exit(2)

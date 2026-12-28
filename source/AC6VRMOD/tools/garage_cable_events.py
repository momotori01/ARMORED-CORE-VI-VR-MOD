"""Rank transient light in two closed garage captures, without effect attribution."""
import argparse
import csv
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import garage_cable_compare as cable

need = cable.need


def changes(sample, reference):
    """Two temporal directions. Permit two pixels of edge motion in the control."""
    need(sample.dtype == reference.dtype == np.uint8 and sample.ndim == 3 and
         sample.shape == reference.shape and sample.shape[2] == 3, "different RGB views")
    high = reference.copy()
    for axis in (0, 1):
        padding = [(0, 0)]*3
        padding[axis] = (2, 2)
        strip = np.pad(high, padding, mode="edge")
        for j in range(5):
            neighbors = strip[j:j+sample.shape[0]] if not axis else strip[:, j:j+sample.shape[1]]
            np.maximum(high, neighbors, out=high)
    rgb = sample.astype(np.int16)
    red, green, blue = rgb.transpose(2, 0, 1)
    dr, dg, db = (rgb-high).transpose(2, 0, 1)
    cold = (blue > 120) & (blue > red) & (db > 50) & (dg > 25)
    # Empirical warm highlights. A reflection, lamp or particle may pass.
    warm = ((red >= 185) & (blue >= 145) & (red > green) & (green > blue)
            & (red-blue > 20) & (red-green <= 55) & (green-blue <= 45)
            & (dr > 50) & (dg > 25))
    return cold, warm


def points(mask, rgb, other):
    y, x = np.where(mask)
    return [dict(x=int(u), y=int(v), rgb=rgb[v,u].tolist(), control=other[v,u].tolist())
            for u, v in zip(x, y)]


def score(rgb, other):
    cold, warm = changes(rgb, other)
    # Prior cable site only for reporting. The warm search also lists other
    # locations across the full frame to expose distractors and moving UI.
    near = np.zeros_like(warm)
    near[430:501, 1040:1081] = True
    need(warm.sum() <= 512 and (cold & near).sum() <= 512, "broad lighting change")
    return dict(blue_at_site=points(cold & near, rgb, other),
                warm_at_site=points(warm & near, rgb, other),
                other_warm=points(warm & ~near, rgb, other))


def history_match(a, b):
    # Only the VFX columns are compared. No clock, unseen graphic, or full
    # command-stream equivalence is inferred from these summary fields.
    if not a or not b:
        return None
    n = min(len(a), len(b))
    for tail in (a[-n:], b[-n:]):
        need(all(x["frame"]+1 == y["frame"] and x["present"]+1 == y["present"]
                 for x, y in zip(tail, tail[1:])), "nonconsecutive history")
    return dict(intervals=n,
                binding_details=a[-1]["display"]["bound_general_vfx"] is not None,
                same_summary=all(x[k] == y[k] for x, y in zip(a[-n:], b[-n:]) for k in ("display", "other")))


def review(folder, require_bindings=False):
    def stamp():
        return (cable.snapshot(folder), [(s.st_ino, s.st_size, s.st_mtime_ns)
                for i in (2,4) for s in [(folder/f"inspect-{i:03d}.ppm").stat()]])
    before = stamp()
    measured = list(cable.measure(folder))
    first, second = (r[0] for r in measured)
    need(first["frame"] < second["frame"] and first["qpc"] < second["qpc"], "reversed capture")
    corr = float(np.corrcoef(*(a.mean(2).ravel() for _, a in measured))[0,1])
    need(corr > .90, "garage moved")
    traces = {}
    if first["final_interval"] or second["final_interval"] or require_bindings:
        traces = {r["frame"]:r["intervals"] for r in cable.audit(folder, require_bindings)["images"]}
        need(set(traces) == {first["frame"], second["frame"]}, "missing history")
    pixels = []
    for entry, roi in measured:
        raw = (folder/f"inspect-{entry['image']:03d}.ppm").read_bytes()
        hdr = cable.draw.menu.stock.HEADER
        need(raw.startswith(hdr) and len(raw) == len(hdr)+1920*1080*3, "changed capture")
        frame = np.frombuffer(raw, np.uint8, offset=len(hdr)).reshape(1080,1920,3)
        need(np.array_equal(frame[348:506,765:1184], roi), "region changed")
        pixels.append(frame)
    for i, (entry, _) in enumerate(measured):
        entry["changes"] = score(pixels[i], pixels[1-i])
        rows = traces.get(entry["frame"], [])
        need((rows[-1] if rows else None) == entry["final_interval"], "counter mismatch")
        entry["vfx_cs_counts"] = [r["display"]["vfx_cs"] for r in rows] if rows else None
    need(stamp() == before, "session changed")
    return dict(session=folder.name, frames=[first, second], region_correlation=corr,
                common_history=history_match(traces.get(first["frame"]), traces.get(second["frame"])),
                candidate_only=True, provider_usable=False, cable_confirmed=False, live=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    parser.add_argument("--require-bindings", action="store_true")
    args = parser.parse_args()
    try:
        need(len({p.resolve() for p in args.folders}) == len(args.folders), "duplicate session")
        print(json.dumps([review(p, args.require_bindings) for p in args.folders], indent=2, allow_nan=False))
    except (OSError, TypeError, ValueError, IndexError, KeyError, csv.Error) as exc:
        parser.error(str(exc))

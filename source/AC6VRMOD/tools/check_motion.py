"""Check consecutive motion-NNN-L/R.ppm captures for missing or flickering eyes.

python -I tools/check_motion.py offline/addons --expected 180
python -I tools/check_motion.py --self-test

Without --expected, only gaps through the last observed number can be found.
Run on one capture at a time. A scene cut or genuine flash can also trigger this
screening test. It does not measure stereo disparity or detect dropped presents
that the capture code silently renumbers.
"""
import argparse
import json
from pathlib import Path
import re

import numpy as np


NAME = re.compile(r"motion-(\d{3})-([LR])\.ppm")
MAX_PAIRS = 180


def blocks(raw):
    """Read the AC6 dump format. Reduce 320x180 to 16x9 mean luma samples."""
    magic, dims, maximum, pixels = raw.split(b"\n", 3)
    w, h = map(int, dims.split())
    if (magic.strip() != b"P6" or maximum.strip() != b"255" or
            w < 16 or h < 9 or len(pixels) != w*h*3):
        raise ValueError("invalid PPM")
    rgb = np.frombuffer(pixels, np.uint8).reshape(h, w, 3)
    # Centre crop only the remainder, so non-multiple dimensions also work.
    x, y = (w % 16)//2, (h % 9)//2
    rgb = rgb[y:y+h//9*9, x:x+w//16*16]
    grid = rgb.reshape(9, h//9, 16, w//16, 3).mean((1, 3), dtype=np.float32)
    return (w, h), grid @ np.array([.2126, .7152, .0722], np.float32)


def check_eye(frames):
    """Flag near-black runs and brief excursions from two similar neighbours."""
    issues = {}
    for i, current in enumerate(frames):
        if current is None:
            continue
        if current.mean() <= 4:
            issues[i] = "blackout"
        if not 0 < i < len(frames)-1:
            continue
        prev, nxt = frames[i-1], frames[i+1]
        if prev is None or nxt is None:
            continue
        # A global pulse can still be measured as the head rotates. Do not
        # treat a recovery between two blackouts as a white flash.
        a, b, c = (float(f.mean()) for f in (prev, current, nxt))
        if min(a, c) <= 4 or i in issues:
            continue
        if b < min(a, c)*.2:
            issues[i] = "blackout"
            continue
        if abs(a-c) <= 6 and (b > max(a, c)+12 or b < min(a, c)-12):
            issues[i] = "flash" if b > a else "dip"
            continue
        # As in Enshrouded check_burst_flicker, exclude moving edges by
        # requiring agreement before/after the event. Require a patch of
        # neighbouring blocks to change together during head motion.
        stable = np.abs(prev-nxt) <= 7
        for label, delta in (("flash", current-np.maximum(prev, nxt)),
                             ("dip", np.minimum(prev, nxt)-current)):
            mask = stable & (delta > 20)
            if (mask[:-1, :-1] & mask[1:, :-1] & mask[:-1, 1:] & mask[1:, 1:]).any():
                issues[i] = label
                break
    return issues


def inspect(files, expected=None, moving=False):
    count = expected or max(3, 1+max((n for n, _ in files), default=-1))
    if not 3 <= count <= MAX_PAIRS or any(n >= count for n, _ in files):
        raise ValueError("capture outside expected range, check for stale files")
    frames = {eye: [None]*count for eye in "LR"}
    problems = {eye: {} for eye in "LR"}
    previous = {}
    size = None
    for i in range(count):
        for eye in "LR":
            path = files.get((i, eye))
            if path is None:
                problems[eye][i] = "missing"
                continue
            try:
                raw = path.read_bytes()
                dims, grid = blocks(raw)
            except (OSError, ValueError):
                problems[eye][i] = "unreadable"
                continue
            if size is None:
                size = dims
            if dims != size:
                problems[eye][i] = "size_mismatch"
                continue
            if moving and previous.get(eye) == (i-1, raw):
                problems[eye][i] = "repeated"
            previous[eye] = (i, raw)
            frames[eye][i] = grid
        if moving and all(previous.get(e, (-1,))[0] == i for e in "LR"):
            if previous["L"][1] == previous["R"][1]:
                for eye in "LR":
                    problems[eye].setdefault(i, "identical_eyes")
    for eye in "LR":
        problems[eye].update(check_eye(frames[eye]))
    events = []
    totals = dict(L=0, R=0, both=0)
    for i in sorted(set(problems["L"]) | set(problems["R"])):
        event = {eye: problems[eye][i] for eye in "LR" if i in problems[eye]}
        totals["both" if len(event) == 2 else next(iter(event))] += 1
        events.append(dict(frame=i, **event))
    return dict(pairs=count, size=size, affected=totals, events=events)


def self_test():
    from unittest.mock import Mock

    def ppm(image):
        pixels = np.repeat(image[:, :, None], 3, axis=2)
        return Mock(read_bytes=lambda: b"P6\n320 180\n255\n" + pixels.tobytes())

    # Pan a textured scene with disparity, then inject known disturbances.
    y, x = np.indices((180, 320))
    scene = (80+30*np.sin(x/18)+25*np.cos(y/10)).astype(np.uint8)
    files = {(i, eye): ppm(np.roll(scene, i*4+(eye == "R")*3, axis=1))
             for i in range(18) for eye in "LR"}
    if inspect(files, moving=True)["events"]:
        raise AssertionError("false positive during smooth pan")
    stalled = dict(files)
    stalled[3, "R"] = stalled[2, "R"]
    stalled[7, "L"] = stalled[7, "R"]
    if inspect(stalled, moving=True)["events"] != [
        dict(frame=3, R="repeated"),
        dict(frame=7, L="identical_eyes", R="identical_eyes")
    ]:
        raise AssertionError("missed a frozen eye or a duplicated pair")
    for eye in "LR":
        files[2, eye] = ppm(scene*0)
        files[5, eye] = ppm(scene*0+240)
        del files[8, eye]
    files[3, "L"] = ppm(scene*0)
    files[10, "R"] = ppm(scene//2)
    local = np.roll(scene, 48, axis=1)
    local[40:100, 40:140] = 220
    files[12, "L"] = ppm(local)
    del files[14, "R"]
    files[15, "L"] = Mock(read_bytes=lambda: b"P6\n320 180\n255\nshort")
    result = inspect(files, 19)
    if result["events"] != [
        dict(frame=2, L="blackout", R="blackout"), dict(frame=3, L="blackout"),
        dict(frame=5, L="flash", R="flash"), dict(frame=8, L="missing", R="missing"),
        dict(frame=10, R="dip"), dict(frame=12, L="flash"), dict(frame=14, R="missing"),
        dict(frame=15, L="unreadable"), dict(frame=18, L="missing", R="missing"),
    ] or result["affected"] != dict(L=3, R=2, both=4):
        raise AssertionError(result)
    print("check_motion self-test passed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path, nargs="?", default=Path("offline/addons"))
    p.add_argument("--expected", type=int, help="total number of pairs, 3 to 180")
    p.add_argument("--self-test", action="store_true")
    p.add_argument("--moving", action="store_true",
                   help="also flag identical consecutive images and identical eyes on the garage motion path")
    args = p.parse_args()
    if args.self_test:
        self_test()
        return 0
    if args.expected is not None and not 3 <= args.expected <= MAX_PAIRS:
        p.error("--expected must be 3 to 180")
    try:
        files = {(int(m[1]), m[2]): path for path in args.folder.iterdir()
                 if (m := NAME.fullmatch(path.name))}
        report = inspect(files, args.expected, args.moving)
    except (OSError, ValueError) as exc:
        p.error(str(exc))
    print(json.dumps(report, indent=2))
    return int(bool(report["events"]))


if __name__ == "__main__":
    raise SystemExit(main())

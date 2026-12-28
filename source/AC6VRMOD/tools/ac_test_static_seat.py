"""Check a completed 30-second OPERATION run without opening the game.

python -I -B tools/ac_test_static_seat.py <run> [--archive] [--target-camera]
--target-camera accepts only the AC TEST 8-nonmatch prefix followed by
matched write/read events 9/10. Those intervals remain natively ambiguous.
Use --control only for unmodified third-person reference recordings.
The comparison concerns one stationary flat-screen trial, not owner or XR proof.
"""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image


def check(ok, why):
    if not ok:
        raise ValueError(why)


def rows(folder, name):
    with (folder / (name + ".tsv")).open(encoding="utf-8-sig", newline="") as f:
        data = list(csv.DictReader(f, delimiter="\t"))
    check(data and all(None not in r and None not in r.values() for r in data),
          f"{name}: empty or incomplete row")
    return data


def pose(r, prefix=""):
    return tuple(tuple(float(r[prefix + a + b]) for b in "xyz")
                 for a in ("PRUF" if prefix else "pruf"))


def errors(a, b):
    return (math.dist(a[0], b[0]), max(math.dist(x, y) for x, y in zip(a[1:], b[1:])))


NATIVE = ((0, 12.8, 27.173), (-1, 0, 0), (0, .999848, -.0174524), (0, -.0174524, -.999848))
SEAT = ((-.010, 7.260576, .323), (-1, 0, 0), (0, 1, 0), (0, 0, -1))
TRIAL = re.compile(r"AC TEST static seat frame=(\d+) elapsed=(\d+) from=(\d+) next=([01]) readAtSeat=([01])$")


def timeline(folder, control):
    origin, = rows(folder, "menu-origin")
    window, = rows(folder, "manual-window")
    base, start = int(origin["coreFrame"]), int(origin["clockMs"])
    check(base > 0 and start > 0 and
          [int(window[k]) for k in ("frame", "startMs", "endMs", "startClockMs", "endClockMs")] ==
          [0, 0, 30000, start, start + 30000], "expected 30s OPERATION window")
    lines = (folder / "AC6VR.log").read_text(encoding="utf-8", errors="replace").splitlines()
    check(any(f"AC TEST OPERATION combat window frame={base} ms={start} duration=30000" in line
              for line in lines) and any("AC TEST OPERATION recording stopped, camera=1" in line
                                          for line in lines), "missing session start or clean stop")
    events = {}
    for line in lines:
        if "AC TEST static seat frame=" not in line:
            continue
        m = TRIAL.search(line)
        check(m, "malformed static seat log")
        k, ms, src, arm, read = map(int, m.groups())
        check(k not in events, f"duplicate static log {k}")
        events[k] = ms, src, arm, read
    check(bool(events) != control, "unexpected seat event in control" if control else "no static seat log")
    if events:
        first, last = min(events), max(events)
        check(list(events) == list(range(first, last + 1)), "missing or unordered static frame")
        check(4000 <= events[first][0] < 9000 <= events[last][0] <= 9100, "incomplete 4–9s trial")
        for k, (ms, src, arm, _) in events.items():
            check(src == (0 if k == first else k - 1) and arm == int(ms < 9000),
                  f"command chain broken at {k}")
    return base, start, events


def timing(folder, cams, base, control, target_camera=False):
    if target_camera:
        if __name__ == "__main__":
            sys.path.insert(0, str(Path(__file__).resolve().parent))
        import ac_test_timing_join as join
        camera = join.cameras(folder / "manual-camera.tsv")
        check(camera.keys() == cams.keys() and all(
            camera[k]["qpc"] == int(c["qpc"]) for k, c in cams.items()), "camera timestamp changed")
        views, _, _ = join.read_views(folder / "view-timing.tsv", camera, target_camera=True)
        check(list(views) == list(range(base + 1, max(cams) + 1)), "missing view-timing interval")
        return {k: "write-read" if v["candidateSameFrame"] else "gap" for k, v in views.items()}
    if control and not (folder / "view-timing.tsv").exists():
        return {}
    order = {}
    for r in rows(folder, "view-timing"):
        k = int(r["coreFrame"])
        check(k in cams and k not in order and int(r["qpc"]) == int(cams[k]["qpc"]),
              f"timing timestamp mismatch {k}")
        order[k] = r["order"]
        if k < base + 2:
            continue  # Unarmed first interval, then the first candidate.
        rw = order[k] == "read-write"
        a, b = int(r["readQpc"]), int(r["writeQpc"])
        check(order[k] in ("read-write", "write-read") and
              (int(r["readOrder"]), int(r["writeOrder"])) == ((1, 2) if rw else (2, 1)) and
              (a <= b if rw else b <= a) and
              0 < int(r["beginQpc"]) <= min(a, b) <= max(a, b) < int(r["qpc"]) <= int(r["consumeQpc"]) and
              r["clean"] == "1" and r["candidateSameFrame"] == "1" and int(r["candidateFrame"]) == k,
              f"ambiguous read/write or candidate at {k}")
    check(list(order) == list(range(base + 1, max(cams) + 1)), "missing view-timing interval")
    return order


def camera_check(folder, base, events, control, target_camera=False):
    data = rows(folder, "manual-camera")
    cams = {int(r["coreFrame"]): r for r in data}
    check(len(data) == len(cams) and list(cams) == list(range(base, base + len(data))),
          "missing, duplicate or unordered camera frame")
    end = int(data[-1]["ms"])
    check(int(data[0]["ms"]) == 0 and 29500 <= end < 30000, "truncated measurement window")
    probes = rows(folder, "seat-probe")
    check([int(r["frame"]) for r in probes] == list(cams), "missing or reordered seat-probe frame")
    order = timing(folder, cams, base, control, target_camera)
    seats, optical, applied = {}, {}, {}
    previous_qpc = previous_ms = 0
    if events:
        check(events.keys() <= cams.keys(), "static log outside camera window")
    for (k, c), p in zip(cams.items(), probes):
        q, ms = int(c["qpc"]), int(c["ms"])
        check(k == base + int(c["frame"]) and q > previous_qpc and ms >= previous_ms and
              q == int(p["qpc"]), f"frame/QPC mismatch {k}")
        check(c["valid"] == c["reads"] == c["writes"] == "1" and
              abs(float(c["verticalRad"]) - .7853982) < .001, f"missing camera or FOV {k}")
        optical[k] = pose(c)
        check(all(math.isfinite(v) for vec in optical[k] for v in vec), f"non-finite camera {k}")
        if k < base + 2:
            check(p["valid"] == "0", f"unexpected startup pose {k}")
        else:
            check(p["valid"] == "1" and p["model"] == "8070" and p["ownerKnown"] == "0" and
                  p["xrTime"] == "0" and float(p["unitsPerMetre"]) == 1, f"missing/foreign seat {k}")
            seats[k] = pose(p)
            pos, axes = errors(seats[k], SEAT)
            check(all(math.isfinite(v) for vec in seats[k] for v in vec) and
                  pos <= .035 and axes <= .001, f"not stationary at seat {k}")
            check(int(p["refFrame"]) == k - 1 and int(p["refQpc"]) == previous_qpc and
                  pose(p, "ref") == optical[k - 1] and
                  float(p["refVerticalRad"]) == float(cams[k - 1]["verticalRad"]),
                  f"incorrect camera reference {k}")
        if k in events:
            t, src, _, _ = events[k]
            check(t == ms and ms - previous_ms <= 100, f"event clock or frame gap {k}")
            if src:
                check(src in seats, f"missing command source {k}")
                applied[k] = src
        previous_qpc, previous_ms = q, ms

    # At read-before-write the camera still contains the preceding write.
    # The very first seat command and the first native restore are asymmetric.
    seen, position, basis, native_error = {}, [], [], []
    for k, actual in optical.items():
        src = applied.get(k - int(order.get(k) == "read-write"))
        if k in events:
            check(events[k][3] == int(src is not None), f"readAtSeat mismatch {k}")
        if src is not None:
            pos, axes = errors(actual, seats[src])
            check(pos <= .00002 and axes <= .00002, f"seat mismatch {k}, source {src}, errors {pos:g}/{axes:g}")
            position.append(pos)
            basis.append(axes)
            seen[k] = src
        else:
            pos, axes = errors(actual, NATIVE)
            check(pos <= .02 and axes <= .002, f"expected native camera {k}")
            delta = errors(actual, optical[base])
            check(max(delta) <= .001, f"native camera not restored at {k}")
            native_error.append(delta[0])
    if not control:
        check(seen and list(seen) == list(range(min(seen), max(seen) + 1)) and
              max(seen) + 2 < max(cams), "missing contiguous seat or restore")
    return cams, seen, dict(camera_frames=len(cams), seat_samples=len(seats),
                            initial_probe_gaps=2, applied_writes=len(applied), seat_reads=len(seen),
                            read_orders=dict(Counter(order.values())), max_native_error=max(native_error),
                            max_seat_error=max(position, default=None), max_basis_error=max(basis, default=None))


def images(folder, cams, start, seen, control):
    captures = []
    for n, row in enumerate(rows(folder, "manual-frames"), 1):
        k, ms, q = (int(row[f]) for f in ("coreFrame", "ms", "qpc"))
        ticket, clock = int(row["ticket"]), int(row["clockMs"])
        stem = folder / f"manual-{n:04}"
        check(int(row["image"]) == n and k in cams and (not captures or k > captures[-1][0]) and
              (q, ms, row["frame"]) == (int(cams[k]["qpc"]), int(cams[k]["ms"]), cams[k]["frame"]) and
              clock == start + ms and 0 <= ticket-clock <= 6500 and
              list(map(int, stem.with_suffix(".txt").read_text(encoding="ascii").splitlines())) ==
              [k, ticket, q, clock], f"preview timestamp mismatch {n}")
        data = stem.with_suffix(".ppm").read_bytes()
        magic = b"P6\n640 360\n255\n"
        check(data.startswith(magic) and len(data) == len(magic) + 640*360*3, f"incomplete preview {n}")
        pixels = np.frombuffer(data, dtype=np.uint8, offset=len(magic)).reshape(360, 640, 3)
        captures.append((k, ms, n, pixels))

    before = [x for x in captures if x[1] < 3900 and x[0] not in seen]
    middle = [x for x in captures if 4200 <= x[1] < 8800 and (control or x[0] in seen)]
    after = [x for x in captures if x[1] >= 9500 and x[0] not in seen]
    check(before and len(middle) >= 2 and after, "missing before/during/after previews")
    # Test visible scene change independently from hook readback. Keep the full
    # frame for review, including possible occlusion. Ignore HUD edges for MAD.
    def roi(x):
        return x[3][85:280, 198:442].astype(np.float32)
    ref = roi(before[-1])
    def difference(x):
        return float(np.abs(roi(x) - ref).mean())
    middle_mad = [difference(x) for x in middle]
    after_mad = [difference(x) for x in after]
    check(all(roi(x).mean(axis=2).std() > 5 for x in [before[-1], *middle, *after]),
          "blank scene preview")
    check(max(after_mad) <= 6, f"native image did not return: MAD {max(after_mad):.3f}")
    check(max(middle_mad) <= 6 if control else min(middle_mad) > 6,
          f"scene mismatch during trial: MAD {min(middle_mad):.3f}..{max(middle_mad):.3f}")
    chosen = dict(before=before[-1], control=middle[len(middle)//2], restored=after[0])
    if not control:
        chosen["seat"] = chosen.pop("control")
    return chosen, dict(previews=len(captures), during_previews=len(middle),
                        minimum_trial_mad=min(middle_mad), max_restore_mad=max(after_mad),
                        selected={s: dict(frame=x[0], ms=x[1], image=x[2]) for s, x in chosen.items()})


def inspect(folder, control=False, archive=False, target_camera=False):
    base, start, events = timeline(folder, control)
    cams, seen, summary = camera_check(folder, base, events, control, target_camera)
    if target_camera:
        summary.update(target_camera=True, prior_nonmatches=8, native_clean=0,
                       native_ambiguous=summary["read_orders"]["write-read"])
    chosen, result = images(folder, cams, start, seen, control)
    if archive:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import archive_reviews
        with TemporaryDirectory() as tmp:
            paths = []
            for label, (k, ms, n, pixels) in sorted(chosen.items(), key=lambda item: item[1][0]):
                path = Path(tmp) / f"{ms:05}-{label}-{k}.png"
                Image.fromarray(pixels).save(path)
                paths.append(path)
            archive_reviews.archive(paths, "AC_TEST_静止対照" if control else "AC_TEST_座席切替")
    return dict(ok=True, mode="control" if control else "static-seat", **summary, **result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--control", action="store_true")
    parser.add_argument("--archive", action="store_true")
    parser.add_argument("--target-camera", action="store_true", help="require AC TEST matched events 9/10 throughout")
    args = parser.parse_args()
    try:
        print(json.dumps(inspect(args.folder, args.control, args.archive, args.target_camera), allow_nan=False))
    except (ValueError, OSError, KeyError, csv.Error) as exc:
        print(json.dumps(dict(ok=False, reason=str(exc))))
        sys.exit(1)

"""Offline AC TEST low seat. Compare B4 at its source, camera readback and optional B8.
No pose is filled across a gap. No actor, FCS, displayed frame or XR timing is inferred.
"""
import argparse
import csv
import json
import math
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def rows(folder, name, key="coreFrame", select=lambda row: True):
    result = {}
    with (folder / (name + ".tsv")).open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream, delimiter="\t", strict=True):
            require(None not in row and None not in row.values(), "malformed " + name)
            if not select(row):
                continue
            frame = int(row[key])
            require(frame > 0 and frame not in result, f"{name} duplicate/zero F{frame}")
            result[frame] = row
    return result


def pose(v):
    """Camera basis right/up/forward then position, with -Z as yaw zero."""
    v = tuple(map(float, v))
    require(len(v) == 12 and all(map(math.isfinite, v)), "invalid pose")
    r, u, f = v[:3], v[3:6], v[6:9]
    cross = (r[1]*u[2]-r[2]*u[1], r[2]*u[0]-r[0]*u[2], r[0]*u[1]-r[1]*u[0])
    require(all(abs(sum(a*b for a, b in zip(x, y)) - (i == j)) < .002
                for i, x in enumerate((r, u, f)) for j, y in enumerate((r, u, f))) and math.dist(cross, f) < .005,
            "non-rigid or mirrored basis")
    return v


def recorded(r):
    return pose(r[axis+c] for axis in "rufp" for c in "xyz")


def basis(r, prefix):
    # Mirrors core_training_pose::finish. B5 is an independent hypothesis.
    return pose([float(r[prefix+k+c]) * (1 if k == "Up" else -1)
                 for k in ("Right", "Up", "Forward") for c in "XYZ"] + [0]*3)


def ypr(p):
    h = math.hypot(p[6], p[8])
    require(h > .01, "yaw undefined near a pole")
    return tuple(map(math.degrees, (math.atan2(p[6], -p[8]), math.atan2(p[7], h),
                                    math.atan2(p[1], p[4]))))


def change(a, b):
    # Do not infer a turn side from exactly antipodal samples.
    d = math.remainder(ypr(b)[0] - ypr(a)[0], 360.)
    return None if abs(d) > 179.999 else d


def delta(a, b):
    return dict(yaw_deg=change(a, b), displacement_m=math.dist(a[9:], b[9:]),
                vertical_m=b[10]-a[10])


def turns(samples, times, used=None):
    """Group consecutive moving samples. Labels describe excursions, not control inputs."""
    result, wraps, breaks, run = [], [], [], []
    min_frame = min(samples, default=None)
    peak = 0.

    def emit():
        if not run:
            return
        start, end = run[0][0]-1, run[-1][0]
        total = sum(d for _, d in run)
        span = abs(total)
        kind = ("quarter" if 70 <= span <= 110 else "half" if 150 <= span <= 210
                else "other")
        result.append(dict(kind=kind, start=start, end=end, yaw_deg=total,
                           duration_ms=times[end]-times[start], steps=len(run),
                           max_step_deg=max(abs(d) for _, d in run)))
        if used is not None:
            result[-1]["seat_sources"] = sum(f in used for f, _ in run)
        run.clear()

    for f in sorted(samples):
        if f-1 not in samples or not 0 < times[f]-times[f-1] <= 100:
            emit()
            if f != min_frame:
                breaks.append(f)
            continue
        a, b = samples[f-1], samples[f]
        d = change(a, b)
        if d is None:
            emit()
            breaks.append(f)
            continue
        if abs(ypr(b)[0] - ypr(a)[0]) > 180:
            wraps.append(dict(frame=f, short_step_deg=d))
        peak = max(peak, abs(d))
        if abs(d) >= .25:
            run.append((f, d))
        else:
            emit()
    emit()
    return dict(events=result, wraps=wraps, breaks=breaks, peak_step_deg=peak)


def ranges(samples):
    return {name: [min(values), max(values)] for name, values in
            zip(("yaw", "pitch", "roll"), zip(*(ypr(p) for p in samples.values())))}


def observed_camera(field):
    values = list(map(float, field.split(",")))
    require(len(values) == 13 and 0 < values[-1] < math.pi, "bad camera or FOV")
    return pose(values[:-1])


def analyze(folder):
    folder = Path(folder)
    views = rows(folder, "seat-views")
    require(views, "no seat observations")
    cams = rows(folder, "manual-camera")
    seats = rows(folder, "seat-probe", "frame", lambda r: r["valid"] == "1")
    targets = rows(folder, "core-actors-b5", select=lambda r:
                   r["model"] == "8070" and r["lod"] == "full" and r["slot"] == r["index"] == "8")
    require(len({v["frequency"] for v in views.values()}) == 1, "frequency changed")
    hz = int(next(iter(views.values()))["frequency"])
    require(hz > 0, "bad frequency")
    origin = int(cams[min(views)]["qpc"])
    times = {f: (int(r["qpc"])-origin)*1000/hz for f, r in cams.items()}
    camera = {f: recorded(r) for f, r in cams.items()
              if r["valid"] == r["reads"] == r["writes"] == "1"}
    body, upper, readers, original = {}, {}, {}, {}
    for f, r in seats.items():
        if f not in targets or f not in camera or r["model"] != "8070":
            continue
        require(r["qpc"] == cams[f]["qpc"] and float(r["unitsPerMetre"]) == 1, f"seat stamp F{f}")
        body[f] = recorded(r)
        require(math.dist(body[f][:9], basis(targets[f], "b4")[:9]) < .0001, f"B4 F{f}")
        if targets[f]["status"] == "rigid":
            upper[f] = basis(targets[f], "b5")
    used = set()
    for f, r in views.items():
        src = int(r["source"])
        require(src == f-1 and src in body and f in camera and r["flat"] == "1"
                and r["sourceQpc"] == seats[src]["qpc"] and r["qpc"] == cams[f]["qpc"]
                and 0 < times[f]-times[src] <= 100, f"unmatched seat source F{f}")
        readers[f] = observed_camera(r["readback"])
        original[f] = observed_camera(r["original"])
        require(math.dist(readers[f], camera[f]) < .0001 and
                math.dist(body[src], readers[f]) < .0001, f"not a B4 low seat F{f}")
        used.add(src)

    # Only an adjacent native sample matching the recorded pre-write camera
    # may demonstrate a return. Never infer an exit in a hole in the log.
    lo, hi = min(views), max(views)
    require(len(views) == hi-lo+1, "interrupted seat log")
    audit = {}
    inverse = {}
    if (folder/"scene-audit.tsv").exists():
        audit = rows(folder, "scene-audit")
        for f, r in audit.items():
            if f not in camera or not r["inversePose"] or r["stage"] != "5":
                continue
            require(r["qpc"] == cams[f]["qpc"], f"B8 stamp F{f}")
            if int(r["orientation"]) & int(r["viewInverse"]):
                inverse[f] = pose(r["inversePose"].split(","))

    switches, unconfirmed = [], []
    for name, a, b, outside, inside in (("entry",lo-1,lo,lo-1,lo), ("exit",hi,hi+1,hi+1,hi)):
        if outside not in camera:
            unconfirmed.append(dict(kind=name, reason="no adjacent camera", frame=outside))
            continue
        if not 0 < times[b]-times[a] <= 100:
            unconfirmed.append(dict(kind=name, reason="discontinuous", frame=outside,
                                    interval_ms=times[b]-times[a]))
            continue
        ext = camera[outside]
        if (outside in audit and int(audit[outside]["source"])) or (
                math.dist(ext[:9], original[inside][:9]) > .01 or
                math.dist(ext[9:], original[inside][9:]) > 2):
            unconfirmed.append(dict(kind=name, reason="native mismatch", frame=outside))
            continue
        switches.append(dict(kind=name, frame=b, **delta(camera[a], camera[b])))
    b8 = turns(inverse, times) if inverse else None
    if b8:
        b8 = dict(samples=len(inverse), wraps=b8["wraps"], ranges=ranges(inverse),
                  match_prior_axes=sum(f-1 in camera and math.dist(v[:9], camera[f-1][:9]) < .0001
                                       for f, v in inverse.items()))
    return dict(recording=folder.name, samples=len(body), reads=len(readers),
                basis=ranges(body), upper_hypothesis=ranges(upper), b8=b8,
                body=turns(body, times, used), readback=turns(readers, times),
                pre_write=ranges(original), switches=switches, unconfirmed=unconfirmed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    results = []
    failed = False
    for folder in parser.parse_args().folders:
        try:
            results.append(analyze(folder))
        except (ValueError, KeyError, OSError, csv.Error, OverflowError) as exc:
            failed = True
            results.append(dict(recording=folder.name, error=str(exc)))
    print(json.dumps(results, indent=2, allow_nan=False))
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())

"""Offline AC TEST camera replay. No game, browser launch or external packages.

python -I tools/replay_manual_camera.py offline/addons/ac-test-20261221-202313-53528 --html build/tmp/camera.html
python -I tools/replay_manual_camera.py --self-test

The default interval is manual-window.tsv, if recorded. --all includes the garage.
Use a new output path. Exports contain local camera measurements, never game assets.
--height 30 bookmarks continuous samples with camera Y >= 30 in game units.
No samples are inserted. Only adjacent, valid rows in a segment have deltas.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import tempfile

FIELDS = "frame ms qpc coreFrame valid reads writes px py pz rx ry rz ux uy uz fx fy fz verticalRad".split()
DEG = math.degrees


def table(path, required):
    with path.open(encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f, delimiter="\t", strict=True)
        if not reader.fieldnames or not set(required) <= set(reader.fieldnames) or len(set(reader.fieldnames)) != len(reader.fieldnames):
            raise ValueError(f"{path.name}: unexpected header")
        for row in reader:
            if None in row or None in row.values():
                raise ValueError(f"{path.name}:{reader.line_num}: partial or extra fields")
            yield row


def dot(a, b):
    return sum(x*y for x, y in zip(a, b))


def cross(a, b):
    x, y, z = a
    i, j, k = b
    return y*k-z*j, z*i-x*k, x*j-y*i


def pose(values):
    # Same right/up/forward and vertical FOV checks as Camera::usable and Recorder.
    if not all(map(math.isfinite, values)) or not 0.1 < values[-1] < 3.14:
        return False
    r, u, f = values[3:6], values[6:9], values[9:12]
    return (all(abs(dot(v, v)-1) < .002 for v in (r, u, f))
            and all(abs(dot(a, b)) < .002 for a, b in ((r, u), (u, f), (r, f)))
            and dot(cross(r, u), f) > .997)


def rotation(a, b):
    # atan2 is stable at small angles and across the +/-180 degree yaw wrap.
    axes = [(a[i:i+3], b[i:i+3]) for i in (3, 6, 9)]
    skew = [cross(x, y) for x, y in axes]
    return DEG(math.atan2(math.hypot(*map(sum, zip(*skew))), sum(dot(x, y) for x, y in axes)-1))


def samples(path):
    prev = None
    for n, raw in enumerate(table(path, FIELDS), 2):
        frame, ms, qpc, core, valid, reads, writes = [int(raw[k]) for k in FIELDS[:7]]
        if min(frame, ms, core, reads, writes) < 0 or qpc <= 0 or valid not in (0, 1):
            raise ValueError(f"line {n}: invalid counters")
        if prev and (frame <= prev[0] or ms < prev[1] or qpc <= prev[2] or core <= prev[3]):
            raise ValueError(f"line {n}: repeated or reversed frame/clock")
        prev = frame, ms, qpc, core
        payload = [raw[k] for k in FIELDS[7:]]
        xyz = list(map(float, payload)) if valid else None
        if valid and (reads != 1 or writes != 1 or not pose(xyz)):
            raise ValueError(f"line {n}: inconsistent valid camera")
        if not valid and any(payload):
            raise ValueError(f"line {n}: invalid camera with stale pose")
        yield dict(frame=frame, ms=ms, qpc=qpc, coreFrame=core, reads=reads, writes=writes, pose=xyz)


def height_ranges(data, level):
    # These are absolute coordinates, not height above terrain or a flight state.
    ranges = []
    if level is None:
        return ranges
    if not math.isfinite(level):
        raise ValueError("height must be finite")
    current = None
    for p in data:
        if not p["pose"] or p["y"] < level:
            current = None
            continue
        if not current or p["boundary"]:
            current = dict(start=p["t"], first=p["frame"], peakMs=p["t"],
                           peakFrame=p["frame"], peakY=p["y"], count=0)
            ranges.append(current)
        if p["y"] > current["peakY"]:
            current.update(peakMs=p["t"], peakFrame=p["frame"], peakY=p["y"])
        current.update(last=p["frame"], end=p["t"], count=current["count"]+1)
    return ranges


def analyze(path, full=False, gap_ms=100, step=5., turn=15., zoom=5., height=None):
    if path.is_dir():
        path = path/"manual-camera.tsv"
    root = path.parent
    data = list(samples(path))
    if not data:
        raise ValueError("empty camera log")
    if not all(math.isfinite(x) and x > 0 for x in (gap_ms, step, turn, zoom)):
        raise ValueError("thresholds must be finite and positive")
    index = {p["frame"]: p for p in data}
    previews = root/"manual-frames.tsv"
    unmatched = 0
    if previews.exists():
        for v in table(previews, ("image", "frame", "ms", "qpc", "coreFrame")):
            p = index.get(int(v["frame"]))
            if p is None:
                unmatched += 1
                continue
            if "image" in p or any(int(v[k]) != p[k] for k in ("ms", "coreFrame", "qpc")):
                raise ValueError(f"image {v['image']}: inconsistent camera association")
            p["image"] = int(v["image"])
    window = root/"manual-window.tsv"
    combat = window.exists() and not full
    start, end = data[0]["ms"], data[-1]["ms"]+1
    first_frame = data[0]["frame"]
    if combat:
        w, = table(window, ("frame", "startMs", "endMs"))
        first_frame, start, end = (int(w[k]) for k in ("frame", "startMs", "endMs"))
        if start < 0 or end <= start or first_frame < 0:
            raise ValueError("bad combat window")
        data = [p for p in data if p["frame"] >= first_frame and start <= p["ms"] < end]
        if not data:
            raise ValueError("no camera samples inside the recorded window")
    gaps, breaks, segment, previous = [], {}, 0, None
    for p in data:
        a = p["pose"]
        p["t"] = p["ms"]-start
        reason = "invalid" if not a else "start" if previous is None else ""
        if a:
            fx, fy, fz = a[9:12]
            p.update(y=a[1], pitch=DEG(math.atan2(fy, math.hypot(fx, fz))),
                     yaw=DEG(math.atan2(fx, fz)) if math.hypot(fx, fz)>1e-7 else None, fov=DEG(a[-1]))
        if previous is not None:
            b = previous["pose"]
            dt = p["t"]-previous["t"]
            missing = p["frame"]-previous["frame"]-1
            core_missing = p["coreFrame"]-previous["coreFrame"]-1
            if missing or core_missing or dt > gap_ms:
                gaps.append(dict(after=previous["frame"], before=p["frame"], start=previous["t"],
                                 end=p["t"], missing=missing, coreMissing=core_missing))
                if a:
                    reason = "gap"
            elif a and not b:
                reason = "resume"
            elif a and b:
                distance, angle, dfov = math.dist(a[:3], b[:3]), rotation(b, a), p["fov"]-previous["fov"]
                if distance > step or angle > turn or abs(dfov) > zoom:
                    reason = "step"  # conservative boundary, not evidence of a scene cut
                else:
                    p.update(dy=a[1]-b[1], distance=distance, turn=angle, dfov=dfov)
        if reason:
            breaks[reason] = breaks.get(reason, 0)+1
            segment += int(bool(a))
        p.update(boundary=reason, segment=segment if a else None)
        previous = p
    valid = [p for p in data if p["pose"]]
    def extent(k):
        if not valid:
            return None
        return [dict(value=p[k], frame=p["frame"], ms=p["t"])
                for p in (fn(valid, key=lambda p: p[k]) for fn in (min, max))]
    summary = dict(scope="combat" if combat else "all", startMs=start, endExclusiveMs=end,
                   firstRecordedMs=data[0]["t"], lastRecordedMs=data[-1]["t"],
                   rows=len(data), valid=len(valid), invalid=len(data)-len(valid),
                   missing=sum(g["missing"] for g in gaps), leadingMissing=data[0]["frame"]-first_frame,
                   segments=segment, boundaries=breaks, gaps=gaps,
                   repeatedMs=sum(a["ms"] == b["ms"] for a,b in zip(data, data[1:])),
                   previewMatches=sum("image" in p for p in data), unmatchedPreviewsAll=unmatched,
                   y=extent("y"), pitchDegrees=extent("pitch"), verticalFovDegrees=extent("fov"),
                   limits=dict(ms=gap_ms, distance=step, turnDeg=turn, fovDeg=zoom),
                   heightLevel=height, heightRanges=height_ranges(data, height))
    for name in ("combat-pad", "menu-input"):
        source = root/(name+".tsv")
        summary[name+"RowsAll"] = sum(1 for _ in table(source, ("frame", "ms"))) if source.exists() else None
    return summary, data


def export(path, data):
    keys = "t frame ms coreFrame qpc image segment boundary reads writes valid".split()+FIELDS[7:]+[
        "yaw", "pitch", "fov", "dy", "distance", "turn", "dfov"]
    with path.open("x", encoding="utf-8", newline="") as out:
        writer = csv.DictWriter(out, keys, delimiter="\t", extrasaction="ignore")
        writer.writeheader()
        for p in data:
            writer.writerow(dict(p, valid=int(bool(p["pose"])), **dict(zip(FIELDS[7:], p["pose"] or []))))


def self_test():
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        f = d/"manual-camera.tsv"
        def row(i, t, y=1, yaw=0, valid=1, fov=1):
            c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
            return [i,t,100+i,20+i,valid,valid,valid]+([0,y,0,c,0,-s,0,1,0,s,0,c,fov] if valid else [""]*13)
        def save(values):
            with f.open("w", newline="") as out:
                csv.writer(out, delimiter="\t").writerows([FIELDS]+values)
        def check(test):
            if not test:
                raise AssertionError("camera replay regression")
        save([row(0,0,yaw=179),row(1,0,yaw=-179),row(2,15,valid=0),row(3,30),
              row(5,45),row(6,200),row(7,215,20),row(8,230,21),row(9,250,21,fov=1.3)])
        summary, data = analyze(d)
        check(summary["missing"]==1 and summary["invalid"]==1 and summary["repeatedMs"]==1)
        check(abs(data[1]["turn"]-2)<1e-8 and data[7]["dy"]==1)
        check([p["boundary"] for p in data]==["start","","invalid","resume","gap","gap","step","","step"])
        check(all("dy" not in p for p in data if p["boundary"]))
        check([r["count"] for r in height_ranges(data, 1)] == [2,1,1,1,2,1])
        (d/"manual-window.tsv").write_text("frame\tstartMs\tendMs\n3\t30\t230\n")
        check([p["frame"] for p in analyze(f)[1]]==[3,5,6,7])
        export(d/"out.tsv", data)
        check(len(list(table(d/"out.tsv", ["dy"])))==9)
        bad = row(1,12)
        bad[10]=-1
        for sample in ([bad], [row(0,0),row(0,2)], [row(0,0,y=float("nan"))], [row(0,0)[:-1]]):
            save(sample)
            try:
                analyze(f, full=True)
            except ValueError:
                continue
            raise AssertionError("accepted malformed camera row")
    print("camera replay checks passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path, nargs="?")
    parser.add_argument("--all", action="store_true", help="ignore the optional combat window")
    parser.add_argument("--html", type=Path, help="new local playback page")
    parser.add_argument("--table", type=Path, help="new TSV with raw pose and within-segment deltas")
    parser.add_argument("--gap-ms", type=float, default=100)
    parser.add_argument("--step", type=float, default=5, help="maximum position step in game units")
    parser.add_argument("--turn", type=float, default=15, help="maximum basis rotation in degrees per frame")
    parser.add_argument("--zoom", type=float, default=5, help="maximum vertical FOV change in degrees per frame")
    parser.add_argument("--height", type=float, help="bookmark camera Y at or above this coordinate")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return
    if not args.path:
        parser.error("supply manual-camera.tsv or its directory")
    try:
        result, data = analyze(args.path, args.all, args.gap_ms, args.step, args.turn, args.zoom, args.height)
        if args.table:
            export(args.table, data)
        if args.html:
            template = Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
            payload = json.dumps([result, data], allow_nan=False, separators=(",", ":"))
            with args.html.open("x", encoding="utf-8") as out:
                out.write(template.replace("/*CAMERA_DATA*/null", payload))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, csv.Error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()

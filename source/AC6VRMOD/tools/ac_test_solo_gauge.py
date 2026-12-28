"""Read-only static solo AC TEST diagnostics. Gauge sampling never certifies reticle or XR."""
import argparse
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_solo_scene as solo
import ac_test_seat_hud as hud
import ac_test_gauge_joint as joint
import ac_test_view_span as span

require, static = solo.require, solo.static


def partial_events(folder, text):
    # Only used for reporting a stopped trial. Keep the full-trial verdict failed.
    origin, = static.rows(folder, "menu-origin")
    events = {}
    for line in text.splitlines():
        if "AC TEST static seat frame=" not in line:
            continue
        m = static.TRIAL.search(line)
        require(m, "bad event")
        k, ms, source, arm, read = map(int, m.groups())
        require(k > 0 and (not events or k == next(reversed(events))+1) and
                4000 <= ms < 9000 and source == (k-1 if events else 0) and
                read == int(bool(events)) and arm == 1, "not a contiguous early stop")
        events[k] = ms, source, arm, read
    require(len(events) >= 2, "no applied seat")
    return int(origin["coreFrame"]), events


def evidence(t, sample, record, source):
    require((sample["frame"], sample["qpc"]) == (t["core"], t["qpc"]) ==
            (int(record["coreFrame"]), int(record["qpc"])) and
            source["source"] == t["armed"] == t["core"]-1 == int(record["source"]) and
            source["source_qpc"] == int(record["sourceQpc"]) and
            source["owner_known"] == 0 and sample["live"] is False and sample["suppress"] is False,
            "gauge/seat evidence mismatch")


def duration(views, cameras, first, last, target):
    hz = int(views[first]["frequency"])
    require(hz > 0 and first <= target <= last, "bad interval")
    gap = {}
    for k in range(first, last+2):
        row = views[k]
        begin, write, read, end = (int(cameras[k-1]["qpc"]), int(row["writeQpc"]),
                                    int(row["readQpc"]), int(cameras[k]["qpc"]))
        require(int(row["frequency"]) == hz and int(row["qpc"]) == end and
                begin < write <= read <= end, f"clock mismatch F{k}")
        gap[k] = (write-begin)*1000/hz
    def delta(k, field="readQpc"):
        return (int(views[k][field])-int(views[first]["readQpc"]))*1000/hz
    return dict(hz=hz, first_read_to_last_ms=delta(last), first_read_to_restore_ms=delta(last+1),
                first_read_to_capture_present_ms=delta(target, "qpc"),
                max_applied_present_to_write_ms=max(gap[k] for k in range(first, last+1)),
                restore_present_to_write_ms=gap[last+1],
                restore_present_step_ms=(int(cameras[last+1]["qpc"])-int(cameras[last]["qpc"]))*1000/hz)


def inspect(folder):
    def stamp():
        return sorted((p.name, s.st_size, s.st_mtime_ns, s.st_ino)
                      for p in folder.iterdir() if p.is_file() for s in (p.stat(),))
    before = stamp()
    text = hud.read_log(folder/"AC6VR.log", folder)
    accepted = solo.route(folder)
    failure = None
    try:
        base, _, events = static.timeline(folder, False)
    except ValueError as exc:
        if str(exc) != "incomplete 4–9s trial":
            raise
        failure = str(exc)
        base, events = partial_events(folder, text)
    if not failure:
        solo.audit(folder)
    require(base > accepted, "wrong boundary")
    cameras, seen, optical = static.camera_check(folder, base, events, False, True)
    first, last = min(seen), max(seen)
    require((first-1, last) == (min(events), max(events)), "unexpected application order")
    indexed = solo.movement.indexed
    records = indexed(hud.read_rows(folder/"seat-views.tsv"), "coreFrame")
    probes = indexed(hud.read_rows(folder/"seat-probe.tsv"), "frame")
    views, _, _ = solo.timing.read_views(folder/"view-timing.tsv",
                                         solo.timing.cameras(folder/"manual-camera.tsv"), True)
    require(list(records) == list(seen), "missing or extra receipt")
    slots = dict(solo.b.groups(folder/"core-actors-b5.tsv", solo.b.BRANCHES))
    eye = solo.mount.bind(folder/"core-joints.txt")[0]
    def root(k):
        r = slots[k][0]
        require(r["model"] == "8070" and r["paired"] == r["ownerKnown"] == "0", "wrong actor")
        return solo.mount.basis(r, solo.b.B4)
    current, applied = [], []
    for k, rec in records.items():
        solo.seat_copy(rec, views[k], int(cameras[k-1]["qpc"]), static.pose(cameras[base]))
        observed = static.pose(cameras[k])
        require(solo.scene.vector(rec["readback"], 13) == observed, f"wrong readback F{k}")
        for frame, distances in ((k-1, applied), (k, current)):
            matrix = root(frame)
            estimate = (solo.mount.point(matrix, eye), *matrix[1:])
            require(max(static.errors(estimate, static.pose(probes[frame]))) < .0001,
                    f"invalid B4 F{frame}")
            dist, axes = static.errors(estimate, observed)
            require(math.isfinite(dist) and axes <= .0001, "invalid pose")
            distances.append(1000*dist)

    t = hud.timeline(text)
    f = t["core"]
    source = hud.seat_join(folder, t)
    hud.dual(folder/"display.ac6hud", t, hud.camera(folder, t))
    sample = joint.audit(folder)
    evidence(t, sample, records[f], source)
    reticle = hud.audit(folder)
    target = span.inspect(folder)["target"]
    require(target["frame"] == f and not target["b8"]["projection_authorized"], "unexpected span")
    _, observations = solo.scene.audit(folder)
    scenes = indexed(observations, "frame")
    edges = {name:solo.transition(scenes, k) for name,k in
             (("first", first), ("restored", last+1))}
    require(before == stamp(), "recording changed")
    return dict(session=folder.name, full_trial=failure is None, failure=failure, optical=optical,
                endpoints={name:dict(frame=k, ms=int(cameras[k]["ms"]), qpc=int(cameras[k]["qpc"]))
                           for name, k in (("armed", first-1), ("first", first), ("sample", f),
                                           ("last", last), ("restored", last+1))},
                last_next=events[last][2], scene_boundaries=edges,
                duration=duration(views, cameras, first, last, f),
                bind_local=eye, source_b4=root(f-1), current_b4=root(f),
                source_seat=static.pose(probes[f-1]), current_seat=static.pose(probes[f]),
                original=solo.scene.vector(records[f]["original"], 13), camera=static.pose(cameras[f]),
                vfov_deg=math.degrees(float(cameras[f]["verticalRad"])),
                from_source_mm=solo.movement.stats(applied), from_current_mm=solo.movement.stats(current),
                sample_from_current_mm=current[f-first], gauge=sample, target=target,
                reticle_verified=reticle["verified"], reticle_status=reticle["status"],
                hud_draws=reticle.get("hud_draws"), reticle_errors=sorted(reticle["errors"]),
                owner_known=False, xr_authorized=False, marker_authorized=False,
                projection_authorized=False, live_publish=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        result = inspect(args.folder)
        print(json.dumps(result, allow_nan=False, indent=2))
        sys.exit(0 if result["full_trial"] else 1)
    except (OSError, KeyError, IndexError, ValueError, StopIteration) as exc:
        parser.error(str(exc))

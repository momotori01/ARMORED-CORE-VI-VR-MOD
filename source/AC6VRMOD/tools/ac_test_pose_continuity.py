"""Replay the AC TEST one-frame seat commands across a missing trainer draw.

A single 8070 can support a rigid continuity check, never a paired pose or a
target. Keep the original paired-only audit separate. No runtime control.
"""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_training_identity as identity
import ac_test_actor_branches as b
from ac_test_actor_branches import require
import ac_test_moving_seat as moving
import ac_test_mount_trial as mount
import ac_test_pose_access as access
import ac_test_timing_join as clock


def bounded_single(frames, paired, follow):
    """Retrospective only. Never carry an earlier trainer forward."""
    require(frames and frames == set(range(min(frames), max(frames)+1)), "capture gap")
    single = frames - paired
    require(paired <= frames and single <= follow and min(frames) in paired and
            max(frames) in paired, "unbracketed trainer absence")
    return single


def solo_sample(actor, slots, key, ref):
    require((actor["model"], actor["lod"]) == ("8070", "full") and
            actor["valid"] == actor["paired"] == actor["ownerKnown"] == "0" and
            actor["main"] == actor["other"] == actor["validB4"] == "4" and
            actor["reason"] == "b4" and actor["gbuffer"] == "1", "unexpected solo draw")
    require(len(slots) == 4 and {s["slot"] for s in slots} == b.SLOTS["8070"], "missing solo slots")
    for s in slots:
        require(s["model"] == "8070" and s["paired"] == "0" and s["slot"] == s["index"]
                and s["status"] == "rigid" and (int(s["generation"]), int(s["ticket"])) == key,
                "replaced or ambiguous solo upload")
        if ref:
            comparison, values = ref[s["slot"]]
            require(comparison == s["comparison"] and all(abs(x-y) <= .0001 for x, y in
                    zip(values, b.rigid(s, b.B4)+b.rigid(s, b.B5))), "solo sparse mismatch")


def copy_status(paired, a, r, state):
    require(bool(int(r["finalPairMatch"])) == paired, "final pair mismatch")
    if not paired:
        require(not any(int(a[n]) for n in ("pairReadQpc", "mountReadQpc", "pairEqual", "mountEqual"))
                and not int(r["pairQpc"]), "unexpected pair while trainer absent")
        return "single"
    if state == "rejected":
        require(not int(a["mountEqual"]), "conflicting mount")
        return "selector_conflict"
    if not int(a["visits"]):
        return "unobserved"
    if not int(a["pairEqual"]):
        return "pair_unavailable_at_write"
    if state != "same_references":
        return "paired_unresolved"
    return "both_selectors_and_mount" if int(a["mountEqual"]) else "paired_no_mount"


def rotation(a, c):
    return math.degrees(math.acos(min(1., max(-1., sum(x*y for x, y in zip(a, c)) /
                                         (math.hypot(*a)*math.hypot(*c))))))


def audit(folder, *, present_clock=False):
    def stamps():
        return identity.stamp(folder, True), [(s.st_size, s.st_mtime_ns, s.st_ino) for s in
                ((folder/name).stat() for name in (*clock.FILES, *(("present-cost.tsv",) if present_clock else ()), "pose-access.tsv", "pose-receipt.tsv",
                                                     "seat-views.tsv", "core-joints.txt"))]
    start = stamps()
    counts = access.audit(folder)
    accepted = identity.session(folder)
    known, garage, self_gen, other_gen = identity.generations(
        list(identity.draws.table(folder/"core-copy.csv")), list(identity.draws.table(folder/"core-bounds.csv")))
    tickets = {"8070": (self_gen, 2), "1010": (other_gen, 3)}
    camera = clock.cameras(folder/"manual-camera.tsv")
    views, _, hz = clock.read_views(folder/"view-timing.tsv", camera, target_camera=True)
    expect = {k for k, v in views.items() if v["intervalId"]}
    raw = moving.indexed(moving.table(folder/"manual-camera.tsv"), "coreFrame")
    seats = moving.indexed(moving.table(folder/"seat-probe.tsv"), "frame")
    commands = moving.indexed(moving.table(folder/"seat-views.tsv"), "coreFrame")
    follow = identity.moving_frames(folder)
    require(set(commands) == {k-1 for k in follow}, "commands and readbacks differ")
    a = moving.indexed(moving.table(folder/"pose-access.tsv"), "coreFrame")
    receipts = moving.indexed(moving.table(folder/"pose-receipt.tsv"), "coreFrame")
    dense = b.audit(folder)
    actors = dict(b.groups(folder/"core-actors.tsv", b.ACTORS))
    slots = dict(b.groups(folder/"core-actors-b5.tsv", b.BRANCHES))
    require(set(actors) == set(slots) == set(a) == set(receipts) == expect and
            dense["complete_frames"]["8070"] == len(expect), "missing actor records")
    paired = {k for k in actors if all(row["paired"] == "1" for row in actors[k])}
    single = bounded_single(expect, paired, follow)
    stamps_ms = {k: c["ms"] for k,c in camera.items()}
    profile = None
    if present_clock:
        import ac_test_present_clock
        stamps_ms, profile = ac_test_present_clock.audit(folder, camera, views, hz, commands)
    frames, _, first_pair = identity.scan(folder, known, garage, self_gen, other_gen,
                                         stamps_ms, follow, single)
    resting = {}
    references = identity.hypotheses(folder, frames, diagnostics=resting)
    require(min(expect) >= max(first_pair, accepted) and len(expect & references.keys()) >= 2,
            "missing cross-check")
    eye = mount.bind(folder/"core-joints.txt")[0]
    samples = []
    for k in sorted(expect):
        p, v, r = seats[k], views[k], receipts[k]
        require(int(r["finalSeatMatch"]) == 1 and int(r["seatGeneration"]) == self_gen and
                p["ownerKnown"] == p["xrTime"] == "0" and p["valid"] == "1" and
                p["model"] == "8070" and float(p["unitsPerMetre"]) == 1 and
                int(p["qpc"]) == v["qpc"] and int(p["refFrame"]) == k-1 and
                int(p["refQpc"]) == camera[k-1]["qpc"], f"seat clock F{k}")
        if k in frames:
            require({(q["model"], q["lod"]): int(q["main"]) for q in actors[k]} == frames[k][2],
                    "sparse and dense shapes disagree")
        if k in paired:
            state = identity.pair(actors[k], slots[k], tickets, references.get(k), k in follow)
        else:
            row, = actors[k]
            solo_sample(row, slots[k], tickets["8070"], references.get(k))
            state = "absent"
        self_row = next(row for row in slots[k] if row["model"] == "8070")
        matrix = mount.basis(self_row, b.B4)
        seat = moving.pose(p)
        require(max(moving.compare((mount.point(matrix, eye), *matrix[1:]), seat)) <= .0001,
                f"rigid B4 seat mismatch F{k}")
        row = dict(frame=k, ms=camera[k]["ms"], paired=k in paired,
                   self_selector=self_row["comparison"], selector=state,
                   access=copy_status(k in paired, a[k], r, state),
                   copied_pair=bool(int(a[k]["pairEqual"])), copied_mount=bool(int(a[k]["mountEqual"])),
                   early_root_clock=int(r["seatQpc"]) < v["writeQpc"])
        if k in commands:
            record = commands[k]
            require(int(record["source"]) == k-1 and int(record["sourceQpc"]) == camera[k-1]["qpc"]
                    and all(int(record[n]) == v[n] for n in ("coreFrame", "qpc", "frequency",
                                                               "intervalId", "writeQpc", "readQpc")),
                    f"command clock F{k}")
            read = moving.pose(raw[k])
            optical = tuple(float(x) for x in record["readback"].split(","))
            require(len(optical) == 13 and all(math.isclose(x, y, abs_tol=1e-6, rel_tol=1e-6) for x,y in
                    zip(optical, (*read[1], *read[2], *read[3], *read[0], float(raw[k]["verticalRad"])))),
                    f"write readback F{k}")
            pos, axis = moving.compare(read, moving.pose(seats[k-1]))
            require(max(pos, axis) <= .0001, "wrong issued pose")
            row.update(source=k-1, error_mm=1000*pos, axis_error=axis,
                       source_age_ms=1000*(v["writeQpc"]-views[k-1]["poseEndQpc"])/hz,
                       now_delta_m=math.dist(read[0], seat[0]), now_delta_deg=rotation(read[3], seat[3]),
                       seat_x=seat[0][0], heading_deg=math.degrees(math.atan2(seat[3][0], -seat[3][2])))
        samples.append(row)
    require(start == stamps(), "recording changed")
    active = [row for row in samples if "source" in row]
    require(active and all(row["source_age_ms"] > 0 for row in active), "no verified previous-frame reads")
    def stats(rows):
        return dict(n=len(rows), status=dict(Counter(row["access"] for row in rows)),
                    early_root_clock=sum(row["early_root_clock"] for row in rows),
                    copied_pair=sum(row["copied_pair"] for row in rows),
                    copied_mount=sum(row["copied_mount"] for row in rows),
                    self_selector=dict(Counter(row["self_selector"] for row in rows)))
    return dict(session=folder.name, training_only=True, clock_profile=profile, owner_known=False, live_publish=False,
                same_frame_applied=False, marker_approved=False, upload_keys=tickets, resting=resting,
                trainer_absent=moving.runs(single), paired=moving.runs(paired),
                conflict_frames=[row["frame"] for row in samples if row["self_selector"]=="different-references"],
                total=stats(samples), camera_readback=stats(active), access=counts,
                agreement={key:moving.stats(row[key] for row in active) for key in
                           ("source_age_ms", "error_mm", "axis_error", "now_delta_m", "now_delta_deg")}), samples


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    cli.add_argument("--timeline", action="store_true")
    cli.add_argument("--present-clock",action="store_true",help="check both QPC clocks and the active ten-second window")
    args = cli.parse_args()
    try:
        report, timeline = audit(args.folder,present_clock=args.present_clock)
        if args.timeline:
            report["timeline"] = timeline
        print(json.dumps(report, allow_nan=False))
    except (OSError, csv.Error, ValueError, KeyError, StopIteration) as exc:
        cli.error(str(exc))

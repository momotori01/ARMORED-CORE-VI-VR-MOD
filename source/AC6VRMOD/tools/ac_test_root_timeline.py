"""Reconcile before-write copies against applied AC TEST seat readbacks.

Do not impute a pose on a missed copy. A zero retrospective residual is a
tautology when rootEqual is set, not a measured latency improvement. Instead
measure which previous-frame displacements had a newer, identical-to-final B4
already copied on the camera callback, and how far it preceded the write.
"""
from collections import Counter
import argparse
import csv
import json
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_pose_continuity as continuity
import ac_test_moving_seat as m
import ac_test_timing_join as j
from ac_test_actor_branches import require


def status(row, access, receipt, write):
    if "rootEqual" not in access:
        return "root_not_in_format"
    if not int(access["visits"]):
        return "callback_not_observed"
    if row["self_selector"] == "different-references":
        return "selector_conflict"
    if int(access["rootEqual"]):
        require(0 < int(receipt["seatQpc"]) <= int(access["rootReadQpc"]) < write and
                int(receipt["finalSeatMatch"]) == 1, "invalid early copy")
        return "copied_equal"
    if int(access["rootReadQpc"]):
        return "copy_not_final"
    when = int(receipt["seatQpc"])
    if not when:
        return "seat_missing"
    if when >= write:
        return "seat_tie" if when == write else "seat_late"
    return "seat_early_no_root_proof"


def segments(rows):
    out = []
    for row in rows:
        k = row["frame"]
        if not out or k != out[-1]["end"]+1 or out[-1]["state"] != row["state"]:
            out.append(dict(start=k, end=k, state=row["state"], start_ms=row["ms"], end_ms=row["ms"]))
        else:
            out[-1].update(end=k, end_ms=row["ms"])
    return out


def describe(rows):
    available = [r for r in rows if r["state"] == "copied_equal"]
    missing = [r for r in rows if r["state"] != "copied_equal"]
    # Pair equality also checks the embedded rigid candidate. Keep this
    # separate from the newer, independent root-only callback measurement.
    paired = [r for r in rows if r["copied_pair"] and r["self_selector"] != "different-references"]
    def peak(group, key):
        if not group:
            return None
        r = max(group, key=lambda item: item[key])
        return dict(frame=r["frame"], ms=r["ms"], value=round(r[key],6), state=r["state"])
    def support(key):
        total = sum(r[key] for r in rows)
        have = sum(r[key] for r in available)
        return dict(observed=m.stats(r[key] for r in rows),
                    supported=m.stats(r[key] for r in available),
                    missed=m.stats(r[key] for r in missing),
                    peak=peak(rows, key), missed_peak=peak(missing, key),
                    pair_copy_peak=peak(paired,key),
                    pair_magnitude_coverage=round(sum(r[key] for r in paired)/total,6) if total else None,
                    magnitude_coverage=round(have/total,6) if total and available else None)
    return dict(n=len(rows), root_equal=len(available), pair_equal=sum(r["copied_pair"] for r in rows),
                without_trainer=sum(not r["paired"] for r in rows),
                pair_runs=m.runs([r["frame"] for r in paired]),
                root_no_trainer=sum(not r["paired"] for r in available),
                state_counts=dict(Counter(r["state"] for r in rows)),
                longest_consecutive=max((s["end"]-s["start"]+1 for s in segments(rows)
                                         if s["state"]=="copied_equal"),default=0),
                movement_m=support("now_delta_m"), turn_deg=support("now_delta_deg"),
                previous_receipt_age_ms=m.stats(r["source_age_ms"] for r in rows),
                previous_b4_age_ms=m.stats(r["prev_b4_age_ms"] for r in available),
                early_b4_age_ms=m.stats(r["now_b4_age_ms"] for r in available),
                copied_lead_ms=m.stats(r["lead_ms"] for r in available))


def phases(pulses):
    # Report recorded transitions. A consumed pulse does not prove locomotion.
    positive = [p for p in pulses if p["mask"] > 0]
    require([p["mask"] for p in positive] == [1,3,7,15][:len(positive)] and
            all(p["eligible"] and p["valid"] and p["pads"] == 0 for p in positive) and
            all(p["mask"] != -1 for p in pulses[:-1]), "invalid pulse sequence")
    def phase(ms):
        state = 0
        for p in pulses:
            if p["ms"] <= ms:
                state = p["mask"]
        return {0:"before",1:"left",3:"coast",7:"right",15:"released",-1:"stopped"}[state]
    return phase


def audit(folder, *, present_clock=False):
    failure = m.startup_failure(folder)
    if failure:
        return dict(**failure, root_measured=False, owner_known=False,
                    early_applied=False, live_approved=False), []
    def stamps():
        return continuity.identity.stamp(folder, True), [(s.st_size, s.st_mtime_ns) for s in
                ((folder/p).stat() for p in (*j.FILES,"pose-receipt.tsv","pose-access.tsv",
                                              "seat-views.tsv","core-joints.txt"))]
    start = stamps()
    base, observations = continuity.audit(folder,present_clock=present_clock)
    _, pulses = m.logs((folder/"AC6VR.log").read_text(encoding="utf8", errors="replace"), True)
    phase = phases(pulses)
    def rows(file):
        return m.indexed(m.table(folder/file), "coreFrame")
    access, receipts, views = map(rows, ("pose-access.tsv", "pose-receipt.tsv", "view-timing.tsv"))
    actors = m.indexed((r for r in m.table(folder/"core-actor-timing.tsv")
                        if r["model"]=="8070"), "coreFrame")
    timeline = []
    for r in observations:
        if "source" not in r:
            continue
        k = r["frame"]
        v, a, t = views[k], access[k], receipts[k]
        write, hz = int(v["writeQpc"]), int(v["frequency"])
        state = status(r, a, t, write)
        require(r["source"] == k-1 and k in actors and k-1 in actors, "missing B4 interval")
        b, old = actors[k], actors[k-1]
        require(all(b[f] == old[f] for f in ("generation", "ticket")) and
                (int(b["generation"]), int(b["ticket"])) == base["upload_keys"]["8070"] and
                b["valid"] == old["valid"] == "1", "discontinuous upload")
        previous, now = int(old["b4EndQpc"]), int(b["b4EndQpc"])
        require(0 < previous < int(v["beginQpc"]) <= now <= int(v["poseEndQpc"]) and
                previous < write, "unrelated B4 clocks")
        lead = None
        if state == "copied_equal":
            require(now <= int(b["submitQpc"]) <= int(a["rootReadQpc"]) < write and
                    int(a["rootGeneration"]) == int(b["generation"]) and
                    int(a["rootTicket"]) == int(b["ticket"]) and
                    int(a["rootSubmit"]) == int(b["submission"]), "wrong root draw")
            lead = (write-int(a["rootReadQpc"]))*1000/hz
        timeline.append(dict(**r, state=state, phase=phase(r["ms"]), lead_ms=lead,
                             prev_b4_age_ms=(write-previous)*1000/hz, now_b4_age_ms=(write-now)*1000/hz,
                             write_qpc=write, root_qpc=int(a.get("rootReadQpc",0)) or None))
    require(start == stamps() and timeline, "empty or changing capture")
    start_ms = next((p["ms"] for p in pulses if p["mask"]==1),None)
    # The callback at the transition may precede input delivery. Do not
    # count that first readback as evidence of motion.
    motion = [r for r in timeline if start_ms is not None and r["ms"]>start_ms and
              r["phase"] not in ("before", "stopped")]
    return dict(session=folder.name,status="readbacks", clock_profile=base.get("clock_profile"), root_measured=base["access"]["root_measured"],
                owner_known=False, early_applied=False, live_approved=False,
                pulse_events=pulses, applied=describe(timeline), after_onset=describe(motion),
                motion_runs=segments(motion),
                coverage_by_phase={phase:describe([r for r in timeline if r["phase"]==phase])
                                   for phase in dict.fromkeys(r["phase"] for r in timeline)}), timeline


if __name__ == "__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    cli.add_argument("--timeline", action="store_true")
    cli.add_argument("--present-clock",action="store_true",help="check both QPC clocks and the active ten-second window")
    args=cli.parse_args()
    try:
        result, timeline=audit(args.folder,present_clock=args.present_clock)
        if args.timeline:
            result["timeline"]=timeline
        print(json.dumps(result, allow_nan=False))
        if result["status"] != "readbacks":
            sys.exit(1)
    except (KeyError, ValueError, OSError, csv.Error, StopIteration) as exc:
        cli.error(str(exc))

"""Offline negative acceptance check for four AC TEST seat pulses.
A seated readback follows the body. Only the pre-write native camera is a
reference here. Neither a player identity nor a solved FCS ray is inferred.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_draw_lag as lag
import ac_test_heading as heading
import ac_test_present_cost as cost
import ac_test_seat_turns as seat
from ac_test_seat_turns import require

LIMIT = 10.0  # same horizontal tolerance as the simulation check, diagnostic only


def pulses(edges, trial):
    require(len(edges) == 12 and [t["read_mask"] for t in trial] == [0, 1, 3, 7, 15],
            "incomplete or stopped trial")
    out = []
    for i, sign in enumerate((-1, -1, 1, 1), 1):
        group = edges[3*i-3:3*i]
        require([r["mark"] for r in group] == ["first", "last", "neutral"] and
                all(r["phase"] == i and r["direction"] == sign and r.get("frame") for r in group),
                "ambiguous edge or direction")
        t = trial[i]
        require(t["eligible"] == t["valid"] == 1 and t["pads"] == 0, "trial not eligible")
        a, b, c = [r["qpc"] for r in group]
        require(0 < a <= b < c and (not out or out[-1][3] < a), "unordered pulse")
        out.append((sign, a, b, c))
    return out


def gap(a, b):
    return abs(math.remainder(a-b, 360.))


def summarize(trace, direction, begin, end, neutral, hz):
    # Fixed initial response for each pulse, including post-release rotation.
    # Report rendering time separately; never attribute the lagged B8 to the input.
    require(hz > 0 and 0 < begin <= end < neutral < begin + hz/2, "bad observation window")
    before = [r for r in trace if r["q"] < begin]
    run = [r for r in trace if 0 <= (r["q"]-begin)*2 < hz]
    require(before and len(run) >= 3 and (run[-1]["q"]-begin)*100 >= hz*45,
            "short response")
    base = before[-1]
    for p, r in zip([base]+run, run):
        require(r["f"] == p["f"]+1 and 0 < (r["q"]-p["q"])*10 <= hz, "sample gap")
    # Rotate the horizontal displacement into the native camera's right axis.
    angle = math.radians(base["native"])
    side = -(run[-1]["x"]-base["x"])*math.cos(angle) - (run[-1]["z"]-base["z"])*math.sin(angle)
    aligned = direction*side
    def ms(q):
        return round((q-begin)*1000/hz, 4)
    def event(r):
        if r is None:
            return None
        follow = next((v for v in trace if v["f"] == r["f"]+2), None)
        return dict(frame=r["f"], b4_ms=ms(r["q"]), yaw_deg=r["yaw"], native_deg=r["native"],
                    readback_deg=r["readback"], draw_deg=r["draw"], lag_ms=r["age"],
                    drawn_at=None if not follow else dict(frame=follow["f"],
                        b8_ms=ms(follow["draw_q"]), age_ms=follow["age"], yaw_deg=follow["draw"]),
                    native_error_deg=gap(r["yaw"], r["native"]), paired=r["paired"])
    def violates(r):
        # The pre-write camera exists on both sides of this sample. A one-frame
        # shift must not turn a moving native view into a false rejection.
        return min(gap(r["yaw"], a) for a in r["references"]) > LIMIT
    first_turn = next((r for r in run if gap(r["yaw"], base["yaw"]) > LIMIT), None)
    witness = next((a for a, b in zip(run, run[1:]) if a["paired"] and b["paired"]
                    and violates(a) and violates(b)), None)
    # An already sideways machine, an opposite displacement or a moving camera
    # cannot establish an input-associated departure from aligned facing.
    fixed = max(gap(r["native"], base["native"]) for r in run) <= 1.
    rejected = bool(base["paired"] and gap(base["yaw"], base["native"]) <= LIMIT and
                    fixed and aligned > 1. and witness)
    peak = max(run, key=lambda r: gap(r["yaw"], r["native"]))
    return dict(direction=direction, first=run[0]["f"], last=run[-1]["f"],
                last_input_ms=ms(end), neutral_ms=ms(neutral), response_end_ms=ms(run[-1]["q"]),
                signed_right_m=side, initial_error_deg=gap(base["yaw"], base["native"]),
                native_drift_deg=max(gap(r["native"], base["native"]) for r in run),
                first_turn=event(first_turn), paired_violation=event(witness), peak=event(peak),
                peak_lag_error_deg=max(gap(r["yaw"], r["draw"]) for r in run),
                tail_native_error_deg=gap(run[-1]["yaw"], run[-1]["native"]),
                tail_draw_error_deg=gap(run[-1]["yaw"], run[-1]["draw"]),
                paired_count=sum(r["paired"] for r in run), samples=len(run),
                rejection=rejected)


def inspect(folder):
    folder = Path(folder)
    def stamp():
        return {p.name:(s.st_size, s.st_mtime_ns, s.st_ino) for p in folder.iterdir()
                if p.suffix in (".tsv", ".log") for s in (p.stat(),)}
    initial = stamp()
    turns = seat.analyze(folder)  # Proves B4 axes, seat source and readback continuity.
    _, timeline = lag.audit(folder, present_clock=True)
    records = {r["draw"]: r for r in timeline}
    costs = cost.read(folder/"present-cost.tsv")
    frames = cost.frames(costs)
    hz = costs[0]["hz"]
    boot = (folder/"boot.log").read_text(encoding="utf8", errors="replace")
    require(boot.count("Garage strafe qpc ") == 4 and "Garage strafe denied" not in boot,
            "incomplete or denied movement")
    events = pulses(cost.pulse_edges(boot, costs), heading.trial(folder))
    require(all((b[1]-a[1])*2 > hz for a,b in zip(events,events[1:])), "overlapping windows")
    views = seat.rows(folder,"seat-views")
    scene = seat.rows(folder,"scene-audit")
    native = {k:seat.ypr(seat.observed_camera(r["original"]))[0] for k,r in views.items()}
    def candidate(r):
        return r["model"] == "8070" and r["lod"] == "full"
    times = seat.rows(folder,"core-actor-timing",select=candidate)
    raw = seat.rows(folder,"core-actors",select=candidate)
    # The independent B4 columns survive even without the second model.
    # Never use a B5 matrix or unpaired sample as a rejection witness.
    roots = seat.rows(folder,"core-actors-b5",select=lambda r:
                      candidate(r) and r["slot"] == r["index"] == "8")
    trace = []
    for k in sorted(views):
        q = int(times[k]["b4EndQpc"])
        if not (events[0][1]-hz//10 <= q <= events[-1][1]+hz//2):
            continue
        a, t, v, s, b, proof = raw[k], times[k], views[k], scene[k], roots[k], records[k]
        require(proof.get("age_ms", 0) > 0 and proof["source"] == k-2 and proof["write"] == k-1
                and proof["paired"] == (t["paired"] == "1"), f"unverified draw F{k}")
        require(t["valid"] == "1" and a["sample"] == t["sample"] == b["sample"] and
                a["paired"] == b["paired"] == t["paired"] and
                all(t[key] == s[key] for key in ("generation","ticket","submission","submitQpc")) and
                all(t[key] == b[key] for key in ("generation","ticket")) and
                all(s[key] == v[key] for key in ("qpc","source","writeQpc","readQpc")), f"identity F{k}")
        require(int(t["qpcFrequency"]) == int(v["frequency"]) == hz and
                int(frames[k]["entryQpc"]) == int(v["qpc"]) and
                int(views[k-1]["qpc"]) < q < int(s["beginQpc"]) < int(s["submitQpc"]) and
                int(s["beginQpc"]) < int(v["writeQpc"]) < int(v["readQpc"]) <= int(v["qpc"]),
                f"clock F{k}")
        basis = seat.basis(b,"b4")
        xyz = [float(b["b4Pos"+c]) for c in "XYZ"]
        require(all(map(math.isfinite, xyz)), "non-finite position")
        if proof["paired"]:
            require(a["valid"] == a["gbuffer"] == "1" and
                    math.dist(basis,seat.basis(a,"b4")) < .0001 and
                    math.dist(xyz,[float(a["b4Pos"+c]) for c in "XYZ"]) < .0001,
                    f"unconfirmed paired B4 F{k}")
        trace.append(dict(f=k,q=q,draw_q=int(s["beginQpc"]),yaw=seat.ypr(basis)[0],native=native[k],
                          references=[native[k-1],native[k],native[k+1]],paired=proof["paired"],
                          x=xyz[0],z=xyz[2],age=proof["age_ms"],
                          readback=seat.ypr(seat.observed_camera(v["readback"]))[0],
                          draw=seat.ypr(seat.pose(s["inversePose"].split(",")))[0]))
    require(stamp() == initial, "recording changed")
    result = [summarize(trace,*e,hz) for e in events]
    return dict(recording=folder.name, status="not_met" if any(r["rejection"] for r in result)
                else "inconclusive", diagnostic_only=True, owner_confirmed=False,
                fcs_confirmed=False, lock_confirmed=False, phases=result,
                turns=[e for e in turns["body"]["events"]
                       if trace[0]["f"] <= e["start"] <= e["end"] <= trace[-1]["f"]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        result = inspect(args.folder)
    except (ValueError,KeyError,IndexError,OSError,StopIteration,csv.Error,ArithmeticError) as exc:
        result = dict(status="inconclusive", error=str(exc))
    print(json.dumps(result, indent=2, allow_nan=False))
    sys.exit(1 if result["status"] == "not_met" else 2)

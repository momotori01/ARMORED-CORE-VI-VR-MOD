"""AC TEST b8 inverse-camera cross-check. No live projection or identity claim.

Mode zero can mean an omitted actor, failed mapping, ambiguous lens, or rejected
optics. Only the optional scene-audit sidecar distinguishes these outcomes.
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_moving_seat as movement
import ac_test_timing_join as timing
from ac_test_actor_branches import require

FIELDS = ("coreFrame qpc source writeQpc readQpc unmatched nullWrites otherWrites generation ticket "
          "submission bindQpc beginQpc endQpc submitQpc ordered mode stage extended finite perspective "
          "affine lens compatible rigid viewInverse rotationOnly projectionInverse vpInverse orientation "
          "clipSign focalY basis0 basis1 translation0 translation1 inversePose").split()
STAGES = ("no_paired_actor_or_fit", "invalid_snapshot", "unsupported_layout",
          "range_rejected", "copy_failed", "sampled")


def vector(field, count):
    values = tuple(map(float, field.split(",")))
    require(len(values) == count and all(math.isfinite(x) for x in values), "invalid vector")
    r, u, f = values[:3], values[3:6], values[6:9]
    cross = (r[1]*u[2]-r[2]*u[1], r[2]*u[0]-r[0]*u[2], r[0]*u[1]-r[1]*u[0])
    require(all(abs(sum(x*y for x,y in zip(a,b)) - (i==j)) < .00201
                for i,a in enumerate((r,u,f)) for j,b in enumerate((r,u,f))) and
            sum(x*y for x,y in zip(cross,f)) > .9969, "non-rigid camera")
    return values[9:12], r, u, f


def classify(d):
    require(d["stage"] in range(len(STAGES)) and d["mode"] in (0,1,2) and
            d["ordered"] in (0,1) and d["extended"] in (0,1,2), "invalid stage")
    require(d["finite"] in range(8) and all(d[i] in range(4) for i in FIELDS[20:30]) and
            d["compatible"] == d["affine"] & d["perspective"] & d["lens"] and
            d["rigid"] & ~d["affine"] == 0 and d["orientation"] in (0,1,2) and
            d["orientation"] & ~(d["rigid"] & d["perspective"]) == 0, "inconsistent matrix flags")
    require(not any(d[key] for key in FIELDS[25:29]) or d["extended"] == 2, "unread inverse")
    require(not d["orientation"] or (d["stage"] == 5 and d["finite"] == 7 and
            d["clipSign"] in (-1,1) and abs(d["focalY"]) > 1.e-5), "invalid inverse metadata")
    if d["stage"] != 5:
        require(not d["mode"] and not d["finite"], "unsampled projection")
        return STAGES[d["stage"]]
    if d["mode"]:
        return ("absolute" if d["mode"]==1 else "relative_hypothesis")
    if d["finite"] != 7:
        return "nonfinite_or_out_of_range"
    if d["lens"] == 3:
        # This is the exact gate in diagnoseScene() after verifiedProjection fails.
        # A single affine inverse can still be checked independently.
        return "ambiguous_lens"
    if not d["compatible"]:
        return "no_compatible_layout"
    if not d["rigid"]:
        return "no_rigid_inverse"
    return "unverified_or_rejected_optics"


def compare(row, v, actor, previous, latest, seat):
    d = {k:int(row[k]) for k in FIELDS[:31]}
    d.update({k:float(row[k]) for k in FIELDS[31:-1]})
    require(all(math.isfinite(d[k]) for k in FIELDS[31:-1]) and
            all(d[k] >= 0 for k in FIELDS[:30]+FIELDS[32:-1]), "nonfinite or negative field")
    why = classify(d)
    k = d["coreFrame"]
    require(all(d[key] == v[key] for key in ("coreFrame","qpc","writeQpc","readQpc")) and
            d["unmatched"] == d["nullWrites"]+d["otherWrites"] == v["unmatchedWrites"] and
            v["intervalValid"] and not v["switches"] and v["reads"] == v["writes"] == 1 and
            v["writeOrder"] == 1+d["unmatched"] and v["readOrder"] == v["writeOrder"]+1 and
            0 < v["writeQpc"] < v["readQpc"] < v["qpc"], f"callback mismatch F{k}")
    require(bool(row["inversePose"]) == bool(d["orientation"] and d["ordered"]),
            "incorrect inverse presence")
    require(bool(d["source"]) == bool(seat), f"source mismatch F{k}")
    candidates = {"previous":previous, "readback":latest}
    if seat:
        require(d["source"] == k-1 and all(int(seat[key]) == d[key] for key in
                ("source", "coreFrame", "qpc", "writeQpc", "readQpc")), f"seat evidence mismatch F{k}")
        solo = actor and actor["paired"] == "0"
        require(all(int(seat[key]) == (0 if solo else d[key]) for key in
                ("generation", "ticket", "submission", "mode", "bindQpc", "beginQpc", "endQpc",
                 "submitQpc", "ordered")), f"seat actor mismatch F{k}")
        require(max(movement.compare(vector(seat["readback"],13), latest)) <= .0001, "optical mismatch")
        candidates["original"] = vector(seat["original"],13)
    result = dict(frame=k, reason=why, source=d["source"], prefix_null=d["nullWrites"],
                  prefix_other=d["otherWrites"], native_clean=bool(v["clean"]), matches=[],
                  paired=bool(actor and actor["paired"]=="1"))
    if not d["ordered"]:
        return result
    require(actor and actor["model"] == "8070" and actor["lod"] == "full" and
            actor["valid"] == "1" and actor["paired"] in ("0","1") and
            all(int(actor[name]) == d[name] for name in ("coreFrame", "generation", "ticket",
                                                          "submission", "submitQpc")) and
            v["beginQpc"] <= d["bindQpc"] <= d["beginQpc"] <= d["endQpc"] <= d["submitQpc"]
            <= v["qpc"] and int(actor["b4EndQpc"]) <= d["beginQpc"] and
            d["endQpc"] <= int(actor["b5BeginQpc"]), f"unconfirmed draw F{k}")
    result["read_sequence"] = ("before_write" if d["endQpc"] < v["writeQpc"] else
                               "after_read" if v["readQpc"] < d["beginQpc"] else "overlap_or_tie")
    result["lead_ms"] = (v["writeQpc"]-d["endQpc"])*1000/v["frequency"]
    if not row["inversePose"]:
        return result
    pose = vector(row["inversePose"], 12)
    bit = d["orientation"]
    result["view_reciprocal"] = bool(bit & d["viewInverse"])
    result["projection_reciprocal"] = bool(bit & d["projectionInverse"])
    result["vp_reciprocal"] = bool(bit & d["vpInverse"])
    result["rotation_only"] = bool(bit & d["rotationOnly"])
    result["clip_sign"] = d["clipSign"]
    result["errors"] = {}
    for name, sample in candidates.items():
        pos, axis = movement.compare(pose, sample)
        result["errors"][name] = dict(position_mm=pos*1000, axis=axis)
        if pos <= .001 and axis <= .0001:
            result["matches"].append(name)
    return result


def summarize(rows):
    values = defaultdict(list)
    for data in rows:
        for name,error in data.get("errors",{}).items():
            values[name].append(error["position_mm"])
    return dict(n=len(rows), paired=sum(r["paired"] for r in rows), reasons=dict(Counter(s["reason"] for s in rows)),
                sequence=dict(Counter(s.get("read_sequence","no_evidence") for s in rows)),
                prefix=dict(Counter(f'{r["prefix_null"]} null / {r["prefix_other"]} nonmatch' for r in rows)),
                native_clean=sum(r["native_clean"] for r in rows),
                before_write_ms=movement.stats(r["lead_ms"] for r in rows if "lead_ms" in r),
                angular_and_position_matches=dict(Counter("+".join(r["matches"]) or "none"
                                                        for r in rows if "errors" in r)),
                reciprocal_view_and_projection_matches=dict(Counter("+".join(r["matches"]) or "none"
                    for r in rows if r.get("view_reciprocal") and r.get("projection_reciprocal"))),
                position_mm={name:movement.stats(v) for name,v in values.items()})


def audit(folder):
    def stamps():
        return [(s.st_size,s.st_mtime_ns) for s in ((folder/name).stat() for name in
                (*timing.FILES,"seat-views.tsv","scene-audit.tsv"))]
    before = stamps()
    timing.audit(folder)
    cams = timing.cameras(folder/"manual-camera.tsv")
    views,_,_ = timing.read_views(folder/"view-timing.tsv", cams)
    manual = movement.indexed(movement.table(folder/"manual-camera.tsv"),"coreFrame")
    seats = movement.indexed(movement.table(folder/"seat-views.tsv"),"coreFrame")
    actors = movement.indexed((r for r in timing.read(folder/"core-actor-timing.tsv",timing.ACTOR)
                               if r["model"]=="8070"),"coreFrame")
    records = movement.indexed(timing.read(folder/"scene-audit.tsv",FIELDS),"coreFrame")
    require(list(records) == [k for k,v in views.items() if v["intervalValid"]] and
            seats.keys() <= records.keys(), "missing or misordered interval")
    rows = []
    for k,r in records.items():
        require(manual[k-1]["valid"] == manual[k]["valid"] == "1", "invalid camera")
        rows.append(compare(r, views[k], actors.get(k), movement.pose(manual[k-1]),
                            movement.pose(manual[k]), seats.get(k)))
    require(before == stamps() and rows, "empty or changing capture")
    return dict(session=folder.name, all=summarize(rows),
                applied=summarize([s for s in rows if s["source"]]), camera_proven=False,
                projection_authorized=False, live_publish=False), rows


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    cli.add_argument("--frame",type=int)
    args=cli.parse_args()
    try:
        result,rows = audit(args.folder)
        if args.frame is not None:
            result["frame"] = next(r for r in rows if r["frame"]==args.frame)
        print(json.dumps(result, allow_nan=False, indent=2))
    except (ValueError, OSError, KeyError, StopIteration, csv.Error) as exc:
        cli.error(str(exc))

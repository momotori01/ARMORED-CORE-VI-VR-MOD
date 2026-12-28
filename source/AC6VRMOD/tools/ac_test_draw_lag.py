"""Retrospective AC TEST timing across rendered view, callback and rigid seat.

Draw D can only be attributed to callback D-1 if the inverse view and its
reciprocals independently match. Compare D-2 vs D-1 against seat D, retaining
the original observation for missing copies. Never enables live prediction.
"""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import sys
import struct

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_scene_audit as s
import ac_test_root_timeline as root
from ac_test_actor_branches import require

m=s.movement


def error(a,b):
    return math.dist(a[0],b[0]),root.continuity.rotation(a[3],b[3])


def describe(rows):
    out=dict(n=len(rows), states=dict(Counter(r["state"] for r in rows)))
    valid=[r for r in rows if "actual_m" in r]
    have=[r for r in valid if r["state"]=="copied_equal"]
    out.update(verified=len(valid), copied=len(have), absent=sum(not r["paired"] for r in valid),
               timings_ms=m.stats(r["age_ms"] for r in valid),
               peaks=[])
    for unit in ("m","deg"):
        actual="actual_"+unit
        earlier="earlier_"+unit
        out[unit]=dict(observed=m.stats(r[actual] for r in valid),
                       observed_with_copy=m.stats(r[actual] for r in have),
                       earlier_with_copy=m.stats(r[earlier] for r in have),
                       worse=sum(r[earlier]>r[actual]+1e-5 for r in have))
        if valid:
            k=max(valid,key=lambda r:r[actual])
            out["peaks"].append(k)
    return out


def audit(folder, *, present_clock=False):
    def stamps():
        paths=sorted(p for p in folder.iterdir() if p.suffix in {".tsv",".txt",".csv",".log",".ac6hud"})
        return [(p.name,q.st_size,q.st_mtime_ns,q.st_ino) for p in paths for q in (p.stat(),)]
    before=stamps()
    timing, commands=root.audit(folder,present_clock=present_clock)
    require(commands and timing["status"]=="readbacks","no readbacks")
    summary, allrows=s.audit(folder)
    raw=m.indexed(m.table(folder/"scene-audit.tsv"),"coreFrame")
    records=m.indexed(allrows,"frame")
    seats=m.indexed(m.table(folder/"seat-probe.tsv"),"frame")
    actor=m.indexed((r for r in m.table(folder/"core-actor-timing.tsv") if r["model"]=="8070"),"coreFrame")
    start=next((p["ms"] for p in timing["pulse_events"] if p["mask"]==1),None)
    timeline=[]
    for c in commands:
        k=c["frame"]+1
        r=records.get(k)
        row=dict(draw=k,write=k-1,source=k-2,ms=c["ms"],phase=c["phase"],state=c["state"])
        timeline.append(row)
        if (not r or not all(r.get(flag) for flag in ("view_reciprocal","projection_reciprocal"))
            or "previous" not in r["matches"] or r["read_sequence"]!="before_write" or
            int(raw[k]["clipSign"])!=1 or float(raw[k]["focalY"])<=0):
            row.update(state="unverified_render_camera")
            continue
        require(all(seats[h]["valid"]=="1" and actor[h]["valid"]=="1" for h in (k,k-1,k-2)),
                "missing aligned B4")
        a=actor[k]
        require(all((a["generation"],a["ticket"])==(actor[h]["generation"],actor[h]["ticket"])
                    for h in (k-1,k-2)), "stale draw")
        rendered=s.vector(raw[k]["inversePose"],12)
        current,prior,source=(m.pose(seats[h]) for h in (k,k-1,k-2))
        require(max(m.compare(rendered,source))<=.0001 and
                int(raw[k]["beginQpc"])>c["write_qpc"]>int(actor[k-2]["b4EndQpc"]),
                "unexplained render lag")
        age=1000*(int(raw[k]["beginQpc"])-int(actor[k-2]["b4EndQpc"]))/int(a["qpcFrequency"])
        position,angle=error(rendered,current)
        row.update(actual_m=position,actual_deg=angle,age_ms=age,paired=r["paired"])
        if c["state"]=="copied_equal":
            row["earlier_m"],row["earlier_deg"]=error(prior,current)
    require(stamps()==before,"recording changed")
    motion=[r for r in timeline if start is not None and r["ms"]>start and r["phase"] not in ("before","stopped")]
    return dict(session=folder.name, owner_known=False, live_approved=False, early_applied=False,
                clock_profile=timing.get("clock_profile"), scene=summary["all"], all=describe(timeline), after_input=describe(motion)), timeline


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--timeline",action="store_true")
    parser.add_argument("--present-clock",action="store_true",help="check both QPC clocks and the active ten-second window")
    args=parser.parse_args()
    try:
        result,rows=audit(args.folder,present_clock=args.present_clock)
        if args.timeline:
            result["timeline"]=rows
        print(json.dumps(result,allow_nan=False,indent=2))
    except (ValueError, KeyError, OSError, StopIteration, csv.Error, struct.error) as exc:
        parser.error(str(exc))

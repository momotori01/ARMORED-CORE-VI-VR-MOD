"""AC TEST rigid seat. Time composition and kinematics, no simulated camera.

D means a Gbuf draw. The measured callback that supplied its inverse view
is D-1. Its applied rigid seat was finalized on Present D-2. These are CPU
boundaries only. Present entry does not date GPU or display completion.
"""
import argparse
from collections import defaultdict
import csv
import json
import math
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_depth_offer as sim
import ac_test_depth_partial as stop
from ac_test_actor_branches import require
cmd=sim.replay.command
m,j=sim.m,sim.j


def delta(a,b):return tuple(y-x for x,y in zip(a,b))
def plus(a,b):return tuple(x+y for x,y in zip(a,b))
def turn(a,b):return (sim.yaw(b)-sim.yaw(a)+180)%360-180


def motion(seats,roots):
    """Exact decompositions. No reorientation or extrapolation of measured poses."""
    prior,source,applied,current=seats
    left=turn(source,applied);right=turn(applied,current)
    yaw=turn(source,current)
    require(abs((left+right-yaw+180)%360-180)<1.e-6,"yaw decomposition")
    origin=delta(roots[0][0],roots[-1][0])
    local0=delta(roots[0][0],source[0])
    local1=delta(roots[-1][0],current[0])
    lever=delta(local0,local1)
    net=delta(source[0],current[0])
    require(math.dist(net,plus(origin,lever))<1.e-6,"rigid displacement decomposition")
    # A causal two-point mean would add half of the PRECEDING displacement
    # to the displacement residual. Compare residuals only, not output poses.
    extra=tuple(v*.5 for v in delta(prior[0],source[0]))
    residual=math.hypot(*net)
    event=sim.stage((math.dist(source[0],applied[0])+math.dist(applied[0],current[0]),
                     abs(left)+abs(right)))
    return dict(phase=event,body_m=math.hypot(*origin),rotated_eye_offset_m=math.hypot(*lever),
                seat_m=residual,vertical_m=abs(net[1]),yaw_deg=abs(yaw),
                older_yaw_deg=left,newer_yaw_deg=right,
                older_m=math.dist(source[0],applied[0]),newer_m=math.dist(applied[0],current[0]),
                prior_halfstep_effect_m=math.hypot(*plus(net,extra))-residual)


def chronology(points,hz):
    """All ordered marks are CPU-side. 'interval' opens at preceding consume."""
    p=points
    names=("source_b4","source_present","source_confirmed","command_lower","command_upper",
           "callback_write","callback_read","callback_present","interval",
           "draw_b4","scene_begin","scene_end","draw_submit",
           "draw_present","draw_check","draw_confirmed")
    require(hz>0 and all(p[n]>0 for n in names) and
            all(p[a]<=p[b] for a,b in zip(names,names[1:])) and
            p["callback_write"]<p["callback_read"]<p["callback_present"] and
            0<p["callback_b4"]<=p["callback_b5"]<=p["callback_submit"]<=p["callback_present"] and
            p["interval"]<=p["callback_check"]<=p["callback_confirmed"] and
            p["callback_write"]<p["callback_present"] and
            p["scene_end"]<p["draw_write"]<p["draw_present"] and
            p["interval"]<=p["scene_bind"]<=p["scene_begin"],"event inversion")
    def span(a,b):return round((p[b]-p[a])*1000/hz,6)
    return dict(source_b4_to_present_ms=span("source_b4","source_present"),
                source_present_to_confirm_ms=span("source_present","source_confirmed"),
                confirm_to_write_ms=span("source_confirmed","callback_write"),
                write_to_read_ms=span("callback_write","callback_read"),
                read_to_interval_ms=span("callback_read","interval"),
                interval_to_draw_ms=span("interval","scene_begin"),
                draw_to_present_ms=span("scene_begin","draw_present"),
                b4_age_ms=span("source_b4","scene_begin"),
                b4_to_cpu_present_ms=span("source_b4","draw_present"),
                write_to_interval_ms=span("callback_write","interval"),
                issue_uncertainty_ms=span("command_lower","command_upper"),
                newer_root_before_write_ms=span("callback_b4","callback_write"),
                newer_b5_before_write_ms=span("callback_b5","callback_write"),
                newer_check_after_write_ms=span("callback_write","callback_check"),
                newer_submit_before_write_ms=span("callback_submit","callback_write"),
                newer_confirm_after_write_ms=span("callback_write","callback_confirmed"),
                newer_confirm_before_bind_ms=span("callback_confirmed","scene_bind"),
                same_b4_to_scene_ms=span("draw_b4","scene_begin"),
                same_submit_after_scene_ms=span("scene_end","draw_submit"),
                same_check_after_scene_ms=span("scene_end","draw_check"),
                same_confirm_after_scene_ms=span("scene_end","draw_confirmed"),
                same_write_after_scene_ms=span("scene_end","draw_write"))


def summary(rows):
    def count(key):return sum(r[key] for r in rows)
    return dict(n=len(rows),copies=count("copy"),
                submitted_before_callback=sum(r["newer_submit_before_write_ms"]>0 for r in rows),
                missed_copies_with_b5_lead_over_100us=sum(not r["copy"] and
                    r["newer_b5_before_write_ms"]>.1 for r in rows),
                confirmed_before_callback=sum(r["newer_confirm_after_write_ms"]<0 for r in rows),
                confirmed_before_draw=sum(r["same_confirm_after_scene_ms"]<0 for r in rows),
                halfstep_worse_over_mm=sum(r["prior_halfstep_effect_m"]>.001 for r in rows),
                halfstep_better_over_mm=sum(r["prior_halfstep_effect_m"]<-.001 for r in rows),
                metrics={k:m.stats(r[k] for r in rows if r.get(k) is not None)
                         for k in rows[0] if k.endswith(("_ms","_m","_deg"))} if rows else {})


def audit(folder,partial=False):
    def stamp():
        return [(p.name,s.st_size,s.st_mtime_ns,s.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".log",".tsv",".csv",".bin") for s in (p.stat(),)]
    before=stamp()
    def table(name):return m.table(folder/(name+".tsv"))
    def idx(name,field="coreFrame"):return m.indexed(table(name),field)
    views=idx("view-timing");seats=idx("seat-probe","frame");scene=idx("scene-audit")
    clocks=m.indexed((r for r in table("core-actor-timing") if r["model"]=="8070"),"coreFrame")
    receipts=idx("pose-access");marks=idx("present-cost");cam=idx("manual-camera");writes=idx("seat-views")
    depth=idx("depth-b4") if (folder/"depth-b4.tsv").is_file() else {}
    window=idx("b8-window") if (folder/"b8-window.tsv").is_file() else {}
    bones=defaultdict(list)
    for b in table("core-actors-b5"):
        if b["model"]=="8070":bones[int(b["coreFrame"])].append(b)
    if partial:
        proof=stop.audit(folder)
        frames=sorted(k for k in writes if k-1 in writes)
        selected=proof["last"]["frame"]
    else:
        _,timeline=cmd.audit(folder)
        frames=[r["draw"] for r in timeline]
        text=(folder/"AC6VR.log").read_text(encoding="utf8",errors="replace")
        selected=m.hud_events(text).get("sample",(0,))[0]
    out=[]
    for d in frames:
        k=d-1;s=d-2
        hz=int(views[d]["frequency"])
        require(all(int(views[t]["frequency"])==hz and seats[t]["valid"]=="1" and
                    int(seats[t]["qpc"])==int(views[t]["qpc"]) and clocks[t]["valid"]=="1" and
                    clocks[t]["generation"]==clocks[d]["generation"] and
                    clocks[t]["ticket"]==clocks[d]["ticket"] and seats[t]["model"]=="8070" and
                    seats[t]["ownerKnown"]=="0" for t in range(s-1,d+1)),"invalid seat history")
        roots=[]
        for t in range(s,d+1):
            entries=bones[t]
            poses={tuple(tuple(float(r["b4"+label+axis]) for axis in "XYZ")
                         for label in ("Pos","Right","Up","Forward")) for r in entries}
            require(len(entries)==4 and len(poses)==1 and
                    all(r["generation"]==clocks[t]["generation"] and r["ticket"]==clocks[t]["ticket"]
                        for r in entries),"unmatched B4 pose")
            roots.append(next(iter(poses)))
        path=[m.pose(seats[t]) for t in range(s-1,d+1)]
        offsets=[sim.seed(root,seat) for root,seat in zip(roots,path[1:])]
        require(all(offsets) and max(math.dist(offsets[0],x) for x in offsets)<=.0001,"eye offset changed")
        v=scene[d];a=clocks[d];t=views[d];x=writes[k]
        require(int(x["source"])==s and int(x["sourceQpc"])==int(views[s]["qpc"]) and
                all(x[f]==views[k][f] for f in ("writeQpc","readQpc","qpc")) and
                int(marks[s]["entryQpc"])==int(views[s]["qpc"]) and
                int(views[k]["consumeQpc"])==int(t["beginQpc"]) and
                all(v[f]==a[f] for f in ("generation","ticket","submission","submitQpc")) and
                int(v["ordered"])==1 and int(v["orientation"])==1 and int(v["viewInverse"])&1 and
                int(v["projectionInverse"])&1,"clock chain")
        inverse=sim.replay.vp.scene.vector(v["inversePose"],12)
        require(max(m.compare(inverse,path[1]))<=.0001 and
                max(m.compare(inverse,m.pose(cam[k])))<=.0001,"inverse and readback mismatch")
        p=dict(source_b4=clocks[s]["b4EndQpc"],source_present=views[s]["qpc"],
               source_confirmed=views[s]["poseEndQpc"],command_lower=max(int(marks[s]["seatQpc"]),
               int(marks[s]["pulseQpc"])),command_upper=marks[s]["displayBeginQpc"],
               callback_b4=clocks[k]["b4EndQpc"],callback_submit=clocks[k]["submitQpc"],
               callback_b5=clocks[k]["b5EndQpc"],callback_check=views[k]["poseBeginQpc"],
               callback_write=x["writeQpc"],callback_read=x["readQpc"],callback_present=views[k]["qpc"],
               callback_confirmed=views[k]["poseEndQpc"],interval=t["beginQpc"],draw_b4=a["b4EndQpc"],
               scene_bind=v["bindQpc"],scene_begin=v["beginQpc"],scene_end=v["endQpc"],
               draw_submit=a["submitQpc"],draw_write=t["writeQpc"],draw_present=t["qpc"],
               draw_check=t["poseBeginQpc"],draw_confirmed=t["poseEndQpc"])
        p={f:int(q) for f,q in p.items()}
        e=depth.get(d)
        b8=window.get(d)
        row=dict(draw=d,source=s,copy=receipts[k]["rootEqual"]=="1",
                 paired=a["paired"]=="1",**motion(path,roots),**chronology(p,hz))
        row.update(depth_end_to_scene_ms=None,depth_submit_after_scene_ms=None,
                   depth_confirm_to_read_ms=None,depth_same_pose=False,depth_same_slice=False)
        if e and e["valid"]=="1":
            require(all(e[key]==a[key] for key in ("generation","ticket","paired")) and
                    e["gbufSubmission"]==a["submission"] and int(e["count"])==1 and
                    p["interval"]<=int(e["bindQpc"])<=int(e["beginQpc"])<=int(e["endQpc"])<=
                    int(e["submitQpc"])<=p["draw_present"],"DptA order")
            row["depth_end_to_scene_ms"]=(p["scene_begin"]-int(e["endQpc"]))*1000/hz
            row["depth_submit_after_scene_ms"]=(int(e["submitQpc"])-p["scene_end"])*1000/hz
            if b8 and b8["status"] in ("pose","slice","solo-pose","solo-slice"):
                require(all(b8[key]==v[key] for key in ("generation","ticket","submission")) and
                        int(b8["gbufBegin"])==p["scene_begin"] and
                        int(e["endQpc"])<=int(b8["dptBegin"])<=int(b8["dptEnd"])<p["scene_begin"] and
                        b8["status"].startswith("solo-")!=row["paired"],"DptA scene mismatch")
                row["depth_confirm_to_read_ms"]=(int(b8["dptEnd"])-p["callback_confirmed"])*1000/hz
                row["depth_same_pose"]=True;row["depth_same_slice"]=b8["status"].endswith("slice")
        out.append(row)
    require(before==stamp() and out,"changed or empty trace")
    return dict(session=folder.name,partial=partial,confirmed_owner=False,live_approved=False,
                gpu_clock=False,all=summary(out),motion={phase:summary([r for r in out if r["phase"]==phase])
                for phase in ("moving","turn","settled")},sample=next((r for r in out if r["draw"]==selected),None)),out


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder",type=Path);p.add_argument("--partial",action="store_true")
    p.add_argument("--timeline",action="store_true")
    args=p.parse_args()
    try:
        report,rows=audit(args.folder,args.partial)
        if args.timeline:report["timeline"]=rows
        print(json.dumps(report,indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,StopIteration,struct.error,csv.Error) as exc:
        p.error(str(exc))

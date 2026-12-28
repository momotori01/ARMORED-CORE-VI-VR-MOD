"""AC TEST. Retrospective timing proof only. No ownership or live commands."""
import argparse
from collections import Counter,defaultdict
import csv
import json
import math
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_command_window as command
import ac_test_vp_residuals as vp
from ac_test_actor_branches import require
m=command.m
j=vp.scene.timing
DEPTH=("coreFrame generation ticket paired count bindQpc beginQpc endQpc submitQpc "
       "submission gbufSubmission valid").split()


def direct_b4(row,clock,view,earlier):
    if not row or row["valid"]=="0":
        return None
    d={k:int(row[k]) for k in DEPTH}
    require(d["valid"]==d["count"]==1 and d["paired"] in (0,1) and
            all(d[k]==int(clock[k]) for k in DEPTH[:4]) and
            d["gbufSubmission"]==int(clock["submission"]) and
            d["submission"]>0 and d["submission"]!=d["gbufSubmission"] and
            0<view["beginQpc"]<=d["bindQpc"]<=d["beginQpc"]<=d["endQpc"]<=d["submitQpc"]<=view["qpc"]
            and (not earlier or d["endQpc"]<=earlier["b4_upper_qpc"]),
            "invalid DptA clock, generation, submission or depth read")
    def ms(ticks):
        return round(ticks*1000/view["frequency"],6)
    return dict(paired=bool(d["paired"]),bind=d["bindQpc"],begin=d["beginQpc"],end=d["endQpc"],
                submit=d["submitQpc"],submission=d["submission"],
                lead_to_gbuf_b4_begin_ms=ms(int(clock["b4BeginQpc"])-d["endQpc"]),
                lead_to_camera_write_ms=ms(view["writeQpc"]-d["endQpc"]),
                submit_to_camera_write_ms=ms(view["writeQpc"]-d["submitQpc"]),
                submitted_before_gbuf=d["submitQpc"]<int(clock["b4BeginQpc"]))


def direct_stats(rows):
    return dict(n=len(rows),submitted_before_gbuf=sum(r["submitted_before_gbuf"] for r in rows),
                submitted_before_write=sum(r["submit_to_camera_write_ms"]>0 for r in rows),
                **{k:m.stats(r[k] for r in rows) for k in
                   ("lead_to_gbuf_b4_begin_ms","lead_to_camera_write_ms","submit_to_camera_write_ms")})


def early_b4(w,s,actor,vis,view,clock):
    """Dpt(B4) <= Dpt(b8 begin) by program order. Not a b8 content proof."""
    if not w:return None
    require(all(int(w[key])==int(s[key]) for key in command.WINDOW[:4]) and
            all(int(w[p])==int(s[k]) for p,k in
            zip(command.WINDOW[7:10],("bindQpc","beginQpc","endQpc"))),
            "depth receipt differs from Gbuf")
    bound=int(w["dptBegin"])
    if not bound:return None
    require(0<view["beginQpc"]<=int(w["dptBind"])<=bound<=int(w["dptEnd"])<=view["qpc"]
            and int(clock["qpcFrequency"])==view["frequency"],"depth outside interval")
    # A passing Dpt b8 probe requires out.world. All four B4 values must
    # have matched exactly in the native actor and stock-seat collectors.
    if any(actor[k]!=v for k,v in dict(model="8070",reason="b4",main="4",other="4",
                                       validB4="4",gbuffer="1",ownerKnown="0").items()):
        return None
    if vis:
        main=[r for r in vis if r["rtCount"]=="5" and r["targetKnown"]=="1" and
              r["uploadLinked"]=="1" and r["partial"]==r["incomplete"]=="0" and
              r["generation"]==s["generation"] and r["viewKnown"]=="1" and
              r["vx"]==r["vy"]=="0" and all(r["rt"+k]==r["depth"+k]==r["v"+k.lower()]
                                             for k in ("W","H"))]
        if sorted(r["vs"] for r in main) not in (["Dpt","Gbuf"],["DptA","Gbuf"]):
            return None
    def delta(q):
        return round((q-bound)*1000/view["frequency"],6)
    return dict(b4_upper_qpc=bound,lead_to_gbuf_b4_begin_ms=delta(int(clock["b4BeginQpc"])),
                lead_to_camera_write_ms=delta(view["writeQpc"]),
                dpt_after_interval_begin=bound>view["beginQpc"],matched_visibility=bool(vis),
                early_camera_proven=w["status"] in ("slice","pose","solo-slice","solo-pose"),
                status=w["status"])


def prefix_hint(folder):
    # A hint only. The partial tool must verify every command and receipt
    # independently, and can never satisfy this full-run proof.
    if not (folder/"depth-b4.tsv").is_file():return ""
    try:
        text=(folder/"AC6VR.log").read_text(encoding="utf8",errors="replace")
        if text.count("AC TEST directory created: ")!=1 or not any(
                line.endswith("AC TEST directory created: "+folder.name) for line in text.splitlines()):
            return ""
        events,_=m.logs(text,True)
    except (OSError,ValueError):
        return ""
    if len(events)<3:return ""
    k=max(events)
    last=events[k]
    if last["arm"] or not last["read"] or last["ms"]>=9000:return ""
    return (f"; seat writes stopped at F{k} ({last['ms']} ms). "
            "Use ac_test_depth_partial.py to check only the recorded prefix")


def audit(folder):
    def stamps():
        return [(p.name,x.st_size,x.st_mtime_ns,x.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".tsv",".bin",".log",".csv",".txt") for x in (p.stat(),)]
    before=stamps()
    try:
        profile,timeline=command.audit(folder)
    except FileNotFoundError as error:
        if not error.filename:raise
        raise ValueError(f"full command replay requires {Path(error.filename).name}"+
                         prefix_hint(folder)) from error
    except ValueError as error:
        hint=prefix_hint(folder)
        if not hint:raise
        raise ValueError(str(error)+hint) from error
    def rows(stem):return m.table(folder/(stem+".tsv"))
    def idx(stem,key="coreFrame"):return m.indexed(rows(stem),key)
    def player(stem):return m.indexed((r for r in rows(stem) if r["model"]=="8070"),"coreFrame")
    vis=defaultdict(list)
    for r in rows("core-visibility"):
        if r["modelHint"]=="8070" and r["part"]=="0":vis[int(r["frame"])].append(r)
    scene,window=idx("scene-audit"),idx("b8-window")
    actors,clocks=player("core-actors"),player("core-actor-timing")
    path=folder/"depth-b4.tsv"
    depth=m.indexed(j.read(path,DEPTH),"coreFrame") if path.exists() else {}
    seats=idx("seat-probe","frame")
    cams=j.cameras(folder/"manual-camera.tsv")
    callbacks=idx("manual-camera")
    views,_,hz=j.read_views(folder/"view-timing.tsv",cams,True)
    text=(folder/"AC6VR.log").read_text(encoding="utf-8",errors="replace")
    events,pulses=m.logs(text,True)
    hud=m.hud_events(text)
    sample=hud["sample"][0]
    hudproof=m.hud_join(hud,sample,views[sample]["qpc"],cams,
        {k:dict(source=int(r["source"]),qpc=int(r["qpc"]),ms=cams[k]["ms"])
         for k,r in idx("seat-views").items()},events)
    with (folder/f"hud-passes-{sample}.tsv").open("rb") as f:
        meta=dict(k.split("=") for k in f.readline().decode("ascii").strip()[2:].split("\t"))
        require((int(meta["coreFrame"]),int(meta["qpc"]),meta["matched"],meta["dropped"])==
                (sample,views[sample]["qpc"],"1","0") and len(f.readlines())==int(meta["rows"])+1,
                "HUD rows not simultaneous")
    targets={t["draw"] for t in timeline}
    require(sample in targets,"HUD outside inspected window")
    matrices={}
    for ids,values in vp.records(folder/"scene-vp.bin"):
        k=ids["coreFrame"]
        if k in targets:
            matrices[k]=vp.check_sample(ids,values,scene[k],views[k])["IV"]
    require(set(matrices)==targets,"VP gap")
    def ms(t):return round(1000*t/hz,6)
    def yaw(p):return math.degrees(math.atan2(p[3][0],-p[3][2]))
    out=[]
    for r in timeline:
        k=r["draw"];a=clocks[k];s=scene[k];v=views[k]
        require((a["generation"],a["ticket"],a["submission"],a["submitQpc"])==
                (s["generation"],s["ticket"],s["submission"],s["submitQpc"]) and
                a["valid"]=="1" and s["ordered"]=="1" and seats[k]["valid"]=="1" and
                int(a["b4EndQpc"])<=int(s["beginQpc"])<=int(s["endQpc"])<v["writeQpc"] and
                views[k-1]["readQpc"]<v["beginQpc"],"unverified B4 interval")
        current,prior,source=(m.pose(seats[n]) for n in (k,k-1,k-2))
        iv=matrices[k]
        camera=tuple(tuple(iv[n:n+3]) for n in (12,0,4,8))
        require(max(m.compare(camera,source))<=.0001 and
                max(m.compare(camera,m.pose(callbacks[k-1])))<=.0001,
                "VP inverse does not agree with D-2 seat and previous callback")
        read=m.pose(callbacks[k]) if k in events else None
        if read:
            require(events[k]["read"] and events[k]["src"]==k-1 and
                    max(m.compare(read,prior))<=.0001,"callback not previous seat")
        early=early_b4(window.get(k),s,actors[k],vis[k],v,a)
        direct=direct_b4(depth.get(k),a,v,early)
        out.append(dict(frame=k,ms=cams[k]["ms"],phase=next((e["mask"] for e in reversed(pulses)
                        if e["ms"]<=cams[k]["ms"]),0),paired=a["paired"]=="1",
                        body_x=current[0][0],body_yaw=yaw(current),
                        command_x=read[0][0] if read else None,
                        command_yaw=yaw(read) if read else None,
                        camera_x=camera[0][0],camera_yaw=yaw(camera),
                        delta_m=math.dist(camera[0],current[0]),
                        delta_deg=abs(command.shadow.angle(yaw(current),yaw(camera))),
                        age_ms=ms(int(s["beginQpc"])-int(clocks[k-2]["b4EndQpc"])),
                        b4_to_scene_us=round(1.e6*(int(s["beginQpc"])-int(a["b4EndQpc"]))/hz,5),
                        b4_to_write_ms=ms(v["writeQpc"]-int(a["b4EndQpc"])),
                        submit_to_write_ms=ms(v["writeQpc"]-int(a["submitQpc"])),
                        pose_end_after_write_ms=ms(v["poseEndQpc"]-v["writeQpc"]),
                        earlier=early,direct=direct))
    require(before==stamps(),"recording changed")
    early=[r["earlier"] for r in out if r["earlier"]]
    traces=[r["direct"] for r in out if r["direct"]]
    summary=dict(session=folder.name,actual_owner_known=False,can_apply=False,n=len(out),
                 sample=next(r for r in out if r["frame"]==sample),hud=hudproof["synchronized_seat"],
                 paired=sum(r["paired"] for r in out),
                 direct_paired=direct_stats([r for r in traces if r["paired"]]),
                 direct_solo=direct_stats([r for r in traces if not r["paired"]]),
                 missing_or_invalid_direct=len(out)-len(traces),
                 window_all=dict(Counter(r["status"] for r in window.values())),
                 window_motion=profile["availability"]["status"],copies=profile["after_input"]["copied_status"],
                 measurements={k:m.stats(r[k] for r in out) for k in
                 ("body_x","body_yaw","delta_m","delta_deg","age_ms","b4_to_scene_us",
                  "b4_to_write_ms","submit_to_write_ms","pose_end_after_write_ms")},
                 early_b4=dict(n=len(early),camera_proven=sum(r["early_camera_proven"] for r in early),
                    matched_visibility=sum(r["matched_visibility"] for r in early),
                    **{k:m.stats(r[k] for r in early) for k in
                        ("lead_to_gbuf_b4_begin_ms","lead_to_camera_write_ms")}))
    return summary,out


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--timeline",action="store_true")
    args=parser.parse_args()
    try:
        result,rows=audit(args.folder)
        if args.timeline:result["timeline"]=rows
        print(json.dumps(result,indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,StopIteration,struct.error,csv.Error) as exc:
        parser.error(str(exc))

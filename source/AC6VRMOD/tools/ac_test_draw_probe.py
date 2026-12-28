"""AC TEST draw-offer audit. Camera callback observation only, never a pose provider."""
import argparse
from collections import Counter,defaultdict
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
j,m=sim.j,sim.m
FIELDS=("coreFrame draws visits generation ticket b4End b5End begin ready eligible sameReferences "
        "write visitBegin visitEnd acquired submitted equal verified px py pz rx ry rz ux uy uz fx fy fz").split()
SLOT8=["has8","acquired8","equal8","verified8"]+["s8"+k for k in FIELDS[18:]]


def offers(path):
    with path.open(encoding="ascii",newline="") as f:
        header=next(csv.reader(f,delimiter="\t",strict=True),[])
    require(header in (FIELDS,FIELDS+SLOT8),"unsupported draw-offer columns")
    return m.indexed(j.read(path,header),"coreFrame")


def early8(obs):
    """An independent check of what the write callback actually copied."""
    if "has8" not in obs:return "not-recorded",None
    has,copied=int(obs["has8"]),int(obs["acquired8"])
    require(has in (0,1) and copied in (0,1) and has<=int(obs["eligible"]) and
            copied==has*int(obs["acquired"]),"invalid slot 8 acquisition")
    if not copied:
        require(not any(obs[k] for k in SLOT8[4:]),"unread slot 8 values")
        return ("missed" if has else "unavailable"),None
    joint=m.pose({k:obs["s8"+k] for k in FIELDS[18:]})
    require(sim.rigid(joint),"nonrigid slot 8")
    return ("same" if obs["sameReferences"]=="1" else "conditional"),joint


def score8(obs,early,parts,timing,scene,hz):
    """Submission-time agreement and batch bounds, never an individual slot timestamp."""
    state,joint=early
    result=dict(slot8_copy=state,slot8_status=state)
    if state=="not-recorded":return result
    equal,verified=int(obs["equal8"]),int(obs["verified8"])
    require(equal in (0,1) and verified in (0,1) and equal<=int(obs["equal"]) and
            equal<=int(obs["acquired8"]) and verified==int(equal and state=="same" and
            obs["verified"]=="1"),"invalid slot 8 verification")
    if joint is None:return result
    if not equal or obs["verified"]!="1":
        result["slot8_status"]="rejected"
        return result
    joint_rows=[p for p in parts if p["slot"]=="8"]
    require(len(joint_rows)==1,"missing or duplicate slot 8")
    p=joint_rows[0]
    recorded=tuple(tuple(float(p["b5"+col+x]) for x in "XYZ") for col in ("Pos","Right","Up","Forward"))
    require(p["index"]=="8" and p["status"]=="rigid" and recorded==joint,"different slot 8 submission")
    start,end=int(timing["b5BeginQpc"]),int(timing["b5EndQpc"])
    require(0<hz==int(timing["qpcFrequency"]) and 0<int(obs["b4End"])<=start<=end==
            int(obs["b5End"])<=int(obs["begin"])<=int(obs["ready"])<int(obs["write"]),
            "incorrect slot 8 collection interval")
    result.update(slot8_status="matched" if verified else "conditional",
                  slot8_batch_us=(end-start)*1.e6/hz,slot8_write_lead_us=(int(obs["write"])-end)*1.e6/hz,
                  slot8_delta_yaw_deg=sim.gap(joint,m.pose(obs))[1])
    if scene and scene["ordered"]=="1":
        require(all(scene[k]==timing[k] for k in ("coreFrame","generation","ticket","submission","submitQpc")) and
                scene["writeQpc"]==obs["write"] and int(obs["b4End"])<=int(scene["beginQpc"])<=
                int(scene["endQpc"])<=start,"slot 8 vs b8 receipt mismatch")
        result["slot8_after_b8_us"]=(end-int(scene["endQpc"]))*1.e6/hz
    return result


def observe(row,v,previous):
    """Only callback-time facts. No submission status or current final pose."""
    q={k:int(row[k]) for k in FIELDS[:15] if k not in ("draws","visits")}
    require(q["coreFrame"]==v["coreFrame"] and v["frequency"]>0 and
            0<v["beginQpc"]<=q["write"]==v["writeQpc"]<=q["visitBegin"]<=
            q["visitEnd"]<=v["readQpc"]<=v["qpc"],"callback outside exact interval")
    require(all(q[k] in (0,1) for k in ("eligible","sameReferences","acquired")) and
            q["sameReferences"]<=q["eligible"] and q["acquired"]<=q["eligible"],"bad draw flags")
    hz=v["frequency"]
    metric=dict(visit_us=1.e6*(q["visitEnd"]-q["visitBegin"])/hz)
    if q["eligible"]:
        require(min(q["generation"],q["ticket"])>0 and
                v["beginQpc"]<=q["b4End"]<=q["b5End"]<=q["begin"]<=q["ready"]<=v["qpc"],
                "bad draw clocks or ticket")
        metric.update(publish_us=1.e6*(q["ready"]-q["begin"])/hz,
                      offer_lead_us=1.e6*(q["write"]-q["ready"])/hz,
                      post_b5_us=1.e6*(q["begin"]-q["b5End"])/hz)
    if not q["acquired"]:
        require(not any(row[f] for f in FIELDS[18:]),"missing copy carried values")
        return ("unavailable" if not q["eligible"] else
                "late" if q["ready"]>=q["write"] else "not-acquired"),None,metric
    require(q["ready"]<q["write"],"late offer copied")
    raw=m.pose(row)
    require(sim.rigid(raw),"nonrigid draw")
    if (q["write"]-q["b4End"])*1000>8*hz:return "old",None,metric
    if not previous or previous["eye"] is None:return "no-prior",None,metric
    if not (previous["frame"]+1==q["coreFrame"] and previous["ticket"]==q["ticket"] and
            previous["generation"]==q["generation"] and 0<previous["end"]<q["b4End"]):
        return "discontinuous",None,metric
    seat=sim.project(raw,previous["eye"])
    x,y,z=seat[0]
    if not (sim.rigid(seat) and abs(x)<=28 and abs(y-7.260576)<.035 and
            abs(z-.323)<1 and math.dist(seat[2],(0,1,0))<=.01):
        return "outside",None,metric
    return "draft",seat,metric


def verdict(row,actor,timing,parts):
    """After the selection, check the final actor, submitting list and world."""
    d={k:int(row[k]) for k in FIELDS[:18]}
    require(all(d[k] in (0,1) for k in ("submitted","equal","verified")) and
            d["verified"]<=d["equal"]<=d["submitted"] and d["visits"]>=1 and d["draws"]>=0 and
            d["verified"]==int(d["visits"]==d["draws"]==1 and d["acquired"] and d["equal"]) and
            (not d["eligible"] or d["draws"]>0),"invalid final proof")
    if d["submitted"]:
        require(all(row[k]==timing[k] for k in ("coreFrame","generation","ticket")) and
                d["b4End"]==int(timing["b4EndQpc"]) and d["b5End"]==int(timing["b5EndQpc"]) and
                d["ready"]<=int(timing["submitQpc"]) and int(timing["submission"])>0,"mixed submission")
    if d["equal"]:
        require(d["eligible"] and timing["valid"]=="1" and actor["ownerKnown"]=="0" and
                actor["model"]=="8070" and actor["reason"]=="b4" and actor["paired"]==timing["paired"] and
                actor["coreFrame"]==row["coreFrame"] and actor["gbuffer"]=="1" and
                actor["main"]==actor["other"]==actor["validB4"]=="4" and len(parts)==4 and
                {r["slot"] for r in parts}=={"4","8","11","13"},
                "invalid final actor")
        if d["acquired"]:
            raw=m.pose(row)
            for r in parts:
                world=tuple(tuple(float(r["b4"+name+x]) for x in "XYZ")
                            for name in ("Pos","Right","Up","Forward"))
                require(all(r[k]==row[k] for k in ("coreFrame","ticket","generation")) and
                        r["ownerKnown"]=="0" and r["model"]=="8070" and r["hypothesisOnly"]=="1" and
                        r["paired"]==actor["paired"] and raw==world and
                        r["comparison"]==("same-references" if d["sameReferences"] else "other-unresolved"),
                        "wrong final pose")
    return ("duplicate" if max(d["draws"],d["visits"])>1 else
            "no-draw" if not d["draws"] else "not-submitted" if not d["submitted"] else
            "unverified" if not d["equal"] else "not-acquired" if not d["verified"] else "equal")


def group(rows):
    draft=[r for r in rows if r["decision"]=="draft"]
    return dict(n=len(rows),decisions=dict(Counter(r["decision"] for r in rows)),
                outcomes=dict(Counter(r["result"] for r in rows)),
                slot8_copies=dict(Counter(r.get("slot8_copy","missing") for r in rows)),
                slot8_outcomes=dict(Counter(r.get("slot8_status","missing") for r in rows)),
                acquired=sum(r["acquired"] for r in rows),drafts=len(draft),
                verified_drafts=sum(r["verified"] for r in draft),
                failed_drafts=sum(not r["verified"] for r in draft),
                unresolved_drafts=sum(not r["same_references"] for r in draft),
                recovered_after_existing_miss=sum(r["verified"] and not r["existing_copy"] for r in draft),
                **{k:m.stats(r[k] for r in rows if k in r)
                   for k in ("publish_us","visit_us","offer_lead_us","post_b5_us","position_m","rotation_deg",
                             "slot8_batch_us","slot8_write_lead_us","slot8_delta_yaw_deg","slot8_after_b8_us")})


def audit(folder,partial=False):
    def stamps():
        return [(p.name,s.st_size,s.st_mtime_ns,s.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".bin",".csv",".tsv",".log") for s in (p.stat(),)]
    before=stamps()
    if partial:stop.audit(folder)
    else:sim.replay.command.audit(folder)
    observations=offers(folder/"draw-offer.tsv")
    def rows(stem):return m.table(folder/(stem+".tsv"))
    def player(stem):return m.indexed((r for r in rows(stem) if r["model"]=="8070"),"coreFrame")
    clocks=player("core-actor-timing");actors=player("core-actors")
    scenes=m.indexed(rows("scene-audit"),"coreFrame") if (folder/"scene-audit.tsv").exists() else {}
    access=m.indexed(rows("pose-access"),"coreFrame");seat=m.indexed(rows("seat-probe"),"frame")
    receipts=m.indexed(rows("pose-receipt"),"coreFrame");bones=defaultdict(list)
    for b in rows("core-actors-b5"):
        if b["model"]=="8070":bones[int(b["coreFrame"])].append(b)
    cams=j.cameras(folder/"manual-camera.tsv")
    commands=m.indexed(rows("seat-views"),"coreFrame")
    views={}
    for row in j.read(folder/"view-timing.tsv",j.VIEW):
        k=int(row["coreFrame"])
        if k not in commands and k+1 not in commands:continue
        v=j.numbers(row,j.VIEW[:23]+j.VIEW[24:]);v["order"]=row["order"]
        j.check_view(v,cams[k])
        require(k not in views,"duplicate view")
        views[k]=v
    out=[]
    for k in sorted(commands):
        obs=observations.get(k)
        record=dict(frame=k,decision="missing",result="missing",acquired=False,verified=False,
                    existing_copy=access[k]["rootEqual"]=="1",same_references=False)
        out.append(record)
        if not obs:continue
        require(m.allowed(views[k],views[k-1]) and int(commands[k]["source"])==k-1 and
                int(commands[k]["writeQpc"])==views[k]["writeQpc"],"wrong seat interval")
        previous=sim.prior(k-1,clocks,bones,seat,views,receipts)
        decision,draft,metric=observe(obs,views[k],previous)
        early=early8(obs)
        result=verdict(obs,actors[k],clocks[k],bones[k])
        record.update(score8(obs,early,bones[k],clocks[k],scenes.get(k),views[k]["frequency"]))
        record.update(decision=decision,result=result,acquired=obs["acquired"]=="1",
                      same_references=obs["sameReferences"]=="1",**metric)
        if draft:
            final=m.pose(seat[k])
            pos,deg=sim.gap(draft,final)
            record.update(position_m=pos,rotation_deg=deg,
                          verified=result=="equal" and max(m.compare(draft,final))<=.0001)
    require(before==stamps() and observations and out,"empty or changing trace")
    return dict(session=folder.name,partial=partial,owner_known=False,can_publish=False,
                unapplied_observations=len(set(observations)-set(commands)),all=group(out),
                paired=group([r for r in out if actors[r["frame"]]["paired"]=="1"]),
                solo=group([r for r in out if actors[r["frame"]]["paired"]=="0"])),out


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder",type=Path)
    p.add_argument("--partial",action="store_true")
    p.add_argument("--timeline",action="store_true")
    args=p.parse_args()
    try:
        report,rows=audit(args.folder,args.partial)
        if args.timeline:report["timeline"]=rows
        print(json.dumps(report,indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,StopIteration,struct.error,csv.Error) as exc:
        p.error(str(exc))

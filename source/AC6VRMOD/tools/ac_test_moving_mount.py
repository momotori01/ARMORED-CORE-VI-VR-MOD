"""Offline verification of same-Present, same-draw moving-mount diagnostics."""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_depth_offer as sim
import ac_test_pose_access as access
from ac_test_actor_branches import require
m,j=sim.m,sim.j
FIELDS=("coreFrame previousFrame previousQpc qpc frequency sample status candidate sameSeat mountQpc "
        "consumeQpc b4EndQpc b5EndQpc generation ticket submission sameEye ownerKnown hypothesisOnly gap "
        "px py pz rx ry rz ux uy uz fx fy fz panX panY panZ neckX neckY neckZ headX headY headZ "
        "leftX leftY leftZ rightX rightY rightZ").split()
REASONS="ok missing window pair key selector clock stale axes geometry gap early-mismatch".split()


def offsets(lines):
    found=[r.split()[1:] for r in lines if r.split()[:1]==["8070"]]
    require(len(found)==1 and len(found[0])==18,"missing or repeated 8070 joints")
    data=tuple(map(float,found[0]))
    bones=[data[i:i+3] for i in range(0,18,3)]
    require(all(math.hypot(*b)<=20 for b in bones),"invalid bind input")
    root,spine,neck,head,left,right=bones
    eye=(0,min(root[1]+1.42,neck[1]-.56),min(root[2]+1.25,max(root[2]-.25,neck[2]+.04)))
    pan=(0,eye[1]+.2808303-1.05,eye[2]-.16+.28)
    return eye,pan,neck,head,left,right,spine


def geometry(r,parts,seat,local):
    require(len(parts)==4 and [b["slot"] for b in parts]==["4","8","11","13"],"missing skin")
    def matrix(b,name):
        pose=tuple(tuple(float(b[name+c+x]) for x in "XYZ") for c in ("Pos","Right","Up","Forward"))
        require(sim.rigid(pose),"invalid matrix")
        return pose
    base=matrix(parts[0],"b4")
    for b in parts:
        require(all(r[x]==b[x] for x in ("sample","coreFrame","ticket","generation")) and
                b["model"]=="8070" and b["index"]==b["slot"] and b["status"]=="rigid" and
                b["ownerKnown"]=="0" and b["paired"]==b["hypothesisOnly"]=="1" and
                b["comparison"]=="same-references" and matrix(b,"b4")==base,"foreign skin receipt")
    require(seat["valid"]=="1" and seat["model"]=="8070" and seat["ownerKnown"]=="0" and
            seat["qpc"]==r["qpc"] and seat["frame"]==r["coreFrame"] and
            max(m.compare(m.pose(seat),sim.project(base,local[0])))<.0001,"wrong rigid seat")
    lower,upper,left,right=(matrix(b,"b5") for b in parts)
    expected=[sim.project(upper,p)[0] for p in local]
    eye=m.pose(r)
    actual=[eye[0]]+[tuple(float(r[k+x]) for x in "XYZ") for k in ("pan","neck","head","left","right")]
    require(all(math.isfinite(x) for p in actual for x in p) and sim.rigid(eye),"invalid mount")
    error=max(math.dist(a,b) for a,b in zip(actual,expected[:6]))
    require(error<1.e-5 and m.compare(eye,sim.project(upper,local[0]))[1]<1.e-5,"misaligned overlay")
    gap=max(math.dist(expected[i],sim.project(joint,local[i])[0]) for i,joint in ((4,left),(5,right),(6,lower)))
    require(0<=float(r["gap"])<.005 and abs(gap-float(r["gap"]))<1.e-5,"independent displacement")
    return dict(max_error_mm=error*1000,gap_mm=1000*float(r["gap"]),height_m=eye[0][1])


def verify(r,v,prior,receipt,actor,trainer):
    k,hz=int(r["coreFrame"]),int(r["frequency"])
    require(r["status"] in REASONS and k==v["coreFrame"]==int(receipt["coreFrame"]) and
            int(r["previousFrame"])==prior["coreFrame"]==k-1 and int(r["sample"])>0 and
            hz==v["frequency"]==prior["frequency"]>0 and int(r["qpc"])==v["qpc"] and
            int(r["previousQpc"])==prior["qpc"] and r["mountQpc"]==receipt["mountQpc"] and
            r["ownerKnown"]=="0" and r["hypothesisOnly"]=="1" and
            int(r["candidate"])==v["candidateSameFrame"] and r["sameSeat"]==receipt["finalSeatMatch"],
            "mount receipt mismatch")
    if actor:
        require(all(r[x]==actor[x] for x in ("coreFrame","sample","generation","ticket","submission",
                                              "b4EndQpc","b5EndQpc")),"changed actor")
    if r["status"]!="ok":
        require(r["sameEye"]==r["consumeQpc"]=="0" and not any(r[x] for x in FIELDS[19:]),
                "rejected record carried a pose")
        return {}
    require(actor and trainer and r["candidate"]==r["sameSeat"]==r["sameEye"]=="1" and
            receipt["finalPairMatch"]==receipt["finalMountMatch"]=="1" and
            actor["generation"]!=trainer["generation"] and actor["ticket"]!=trainer["ticket"] and
            0<int(receipt["seatSerial"])<=int(receipt["pairSerial"]) and
            prior["qpc"]<int(receipt["beginQpc"])<=int(receipt["seatQpc"])<=int(receipt["pairQpc"]),
            "no same-frame confirmation")
    for row,model,lod,name in ((actor,"8070","full","player"),(trainer,"1010","medium","trainer")):
        require(row["valid"]==row["paired"]==row["b5Candidate"]=="1" and row["model"]==model and
                row["lod"]==lod and row["sample"]==r["sample"] and row["coreFrame"]==r["coreFrame"] and
                row["generation"]==receipt[name+"Generation"] and row["ticket"]==receipt[name+"Ticket"] and
                row["submission"]==receipt[name+"Submit"] and int(row["submission"])<=int(receipt["pairSerial"])
                and prior["qpc"]<int(row["b4BindQpc"])<=int(row["b4BeginQpc"]) and
                prior["qpc"]<int(row["b5BindQpc"])<=int(row["b4BeginQpc"])<=int(row["b4EndQpc"])<=
                int(row["b5BeginQpc"])<=int(row["b5EndQpc"])<=int(row["submitQpc"])<=int(receipt["pairQpc"]),
                "unpaired or stale draw")
    at,t4,t5=map(int,(r["consumeQpc"],r["b4EndQpc"],r["b5EndQpc"]))
    require(0<prior["qpc"]<t4<=t5<=int(actor["submitQpc"])<=int(receipt["pairQpc"])<=
            int(r["mountQpc"])<v["qpc"]<=v["poseBeginQpc"]<=at<=v["poseEndQpc"] and
            1000*(v["qpc"]-prior["qpc"])<=100*hz and (at-t4)*1000<=8*hz,"stale or unordered mount")
    return dict(b4_age_ms=(at-t4)*1000/hz,b5_batch_age_ms=(at-t5)*1000/hz)


def summary(rows):
    good=[x for x in rows if x["status"]=="ok"]
    run=best=0
    prior=None
    for row in good:
        run=run+1 if prior==row["frame"]-1 else 1
        prior=row["frame"];best=max(run,best)
    return dict(count=len(rows),outcomes=dict(Counter(x["status"] for x in rows)),
                same_seat=sum(x["same_seat"] for x in rows),accepted=len(good),longest_run=best,
                already_copied_at_write=sum(x["copied"] for x in good),
                **{k:m.stats(x[k] for x in good) for k in ("b4_age_ms","b5_batch_age_ms","gap_mm","max_error_mm","height_m")})


def audit(folder):
    def stamps():
        return [(f.name,s.st_size,s.st_mtime_ns,s.st_ino) for f in sorted(folder.iterdir())
                if f.suffix in (".log",".tsv",".txt",".bin") for s in (f.stat(),)]
    stamp=stamps()
    access.audit(folder)
    cams=j.cameras(folder/"manual-camera.tsv")
    views,_,_=j.read_views(folder/"view-timing.tsv",cams)
    def indexed(name,key="coreFrame",model=None):
        return m.indexed((r for r in m.table(folder/(name+".tsv")) if model is None or r["model"]==model),key)
    actors=indexed("core-actor-timing",model="8070")
    trainers=indexed("core-actor-timing",model="1010")
    rec=indexed("pose-receipt")
    copied=indexed("pose-access")
    seats=indexed("seat-probe","frame")
    local=offsets((folder/"core-joints.txt").read_text("ascii").splitlines())
    parts=defaultdict(list)
    for b in j.read(folder/"core-actors-b5.tsv",j.BRANCHES):
        if b["model"]=="8070":parts[int(b["coreFrame"])].append(b)
    rows=m.indexed(j.read(folder/"moving-mount.tsv",FIELDS),"coreFrame")
    require(rows and list(rows)==list(rec),"missing mount interval")
    out=[]
    last=None
    for k,r in rows.items():
        require(last is None or int(r["sample"])==last+1,"sample order")
        last=int(r["sample"])
        evidence=verify(r,views[k],views[k-1],rec[k],actors.get(k),trainers.get(k))
        if r["status"]=="ok":evidence.update(geometry(r,parts[k],seats[k],local))
        out.append(dict(frame=k,status=r["status"],ms=cams[k]["ms"],same_seat=r["sameSeat"]=="1",
                        copied=copied[k]["mountEqual"]=="1",**evidence))
    require(stamps()==stamp,"changing evidence")
    return dict(session=folder.name,all=summary(out),movement=summary([x for x in out if 5000<=x["ms"]<8000]),
                owner_known=False,hypothesis_only=True,live_publish=False),out


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    cli.add_argument("--timeline",action="store_true")
    args=cli.parse_args()
    try:
        report,rows=audit(args.folder)
        if args.timeline:report["timeline"]=rows
        print(json.dumps(report,indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,csv.Error) as exc:
        cli.error(str(exc))

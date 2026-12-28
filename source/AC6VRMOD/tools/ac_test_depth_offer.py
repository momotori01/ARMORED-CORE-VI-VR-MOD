"""Causal AC TEST replay of DptA submissions. No camera or ownership output.

The k-1 seat and root were already finalized when k began. Only the first k
offer may influence selection before write k. Final k and k+1 values score the
selection later, including false positives. Never invent a pose for old logs.
"""
import argparse
from collections import Counter,defaultdict
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_depth_replay as replay
from ac_test_actor_branches import require
m,j=replay.m,replay.j
OFFER=("coreFrame generation ticket bindQpc beginQpc endQpc submitQpc submission readyQpc "
       "available px py pz rx ry rz ux uy uz fx fy fz").split()


def dot(a,b):return sum(x*y for x,y in zip(a,b))
def cross(a,b):return tuple(a[i-2]*b[i-1]-a[i-1]*b[i-2] for i in range(3))


def rigid(p):
    _,x,y,z=p
    return all(math.isfinite(t) for col in p for t in col) and all(
        abs(dot(a,b)-(i==k))<.002 for i,a in enumerate((x,y,z)) for k,b in enumerate((x,y,z))) and \
        dot(cross(x,y),z)>.997


def basis(world):
    return tuple(tuple(-v for v in a) if i!=1 else a for i,a in enumerate(world[1:]))


def seed(world,seat):
    """Recover the bind-space eye from PREVIOUS measurements, not the test frame."""
    axes=basis(world)
    if not (rigid(world) and rigid(seat) and
            max(math.dist(a,b) for a,b in zip(axes,seat[1:]))<=.0001):
        return None
    diff=tuple(a-b for a,b in zip(seat[0],world[0]))
    det=dot(axes[0],cross(axes[1],axes[2]))
    return tuple(dot(diff,cross(axes[i-2],axes[i-1]))/det for i in range(3))


def project(world,local):
    axes=basis(world)
    pos=tuple(c+dot(col,local) for c,col in zip(world[0],zip(*axes)))
    return (pos,*axes)


def pick(k,write,hz,previous,offer,reserve_us,max_age_us=8000):
    """Inputs deliberately exclude the current final generation, pairing and pose."""
    if offer is None:return "not-recorded",None
    f={key:int(offer[key]) for key in OFFER[:10]}
    if f["available"]!=1:return "missing",None
    if previous is None or previous["eye"] is None:return "unseeded",None
    if (f["coreFrame"]!=k or previous["frame"]!=k-1 or
        not all(0<f[key]==previous[key] for key in ("ticket","generation"))):
        return "stale",None
    if not (0<previous["end"]<f["bindQpc"]<=f["beginQpc"]<=f["endQpc"]<=
            f["submitQpc"]<=f["readyQpc"] and 0<previous["submission"]<f["submission"]):
        return "order",None
    if not (0<hz and reserve_us>=0 and (write-f["readyQpc"])*1000000>reserve_us*hz):
        return "late",None
    if (write-f["endQpc"])*1000000>max_age_us*hz:return "too-old",None
    root=m.pose(offer)
    if not rigid(root):return "nonrigid",None
    p=project(root,previous["eye"])
    x,y,z=p[0]
    if not (rigid(p) and abs(x)<=28 and abs(y-7.260576)<.035 and abs(z-.323)<1
            and math.dist(p[2],(0,1,0))<=.01):
        return "outside",None
    return "draft",p


def yaw(p):return math.degrees(math.atan2(p[3][0],-p[3][2]))


def gap(a,b):
    return math.dist(a[0],b[0]),abs((yaw(a)-yaw(b)+180)%360-180)


def stage(step):
    if step[1]>5:return "turn"
    if step[0]<.01 and step[1]<.1:return "settled"
    return "moving"


def prior(k,clock,bones,seats,views,receipts):
    a=clock.get(k)
    if not a or a["valid"]!="1" or len(bones[k])!=4 or receipts[k]["finalSeatMatch"]!="1":
        return None
    def root(r):
        return tuple(tuple(float(r["b4"+col+x]) for x in "XYZ") for col in ("Pos","Right","Up","Forward"))
    if not all(r["generation"]==a["generation"] and r["ticket"]==a["ticket"] and
               r["ownerKnown"]=="0" and root(r)==root(bones[k][0]) for r in bones[k]):
        return None
    if not (seats[k]["valid"]=="1" and seats[k]["model"]=="8070" and
            seats[k]["ownerKnown"]=="0" and int(seats[k]["qpc"])==views[k]["qpc"]):
        return None
    return dict(frame=k,end=views[k]["poseEndQpc"],generation=int(a["generation"]),
                ticket=int(a["ticket"]),submission=int(a["submission"]),
                eye=seed(root(bones[k][0]),m.pose(seats[k])))


def describe(rows):
    used=[r for r in rows if r["decision"]=="draft"]
    timed=[r for r in rows if r["submit_lead_ms"] is not None]
    return dict(n=len(rows),clocked=len(timed),submit_before_write=sum(r["submit_lead_ms"]>0 for r in timed),
                clock_status=dict(Counter(r["clock_status"] for r in rows)),
                prior_available=sum(r["prior_available"] for r in rows),
                before_gbuf=sum(r["submit_to_gbuf_ms"]>0 for r in timed),
                earlier_missed_copy=sum(r["submit_lead_ms"]>0 and not r["gbuf_copy"] for r in timed),
                final_depth_verified=sum(r["direct_verified"] for r in timed),
                decision=dict(Counter(r["decision"] for r in rows)),chosen=len(used),
                unverified_after_selection=sum(not r["verified"] for r in used),
                repeated=sum(r["repeat"] for r in rows) if used else None,
                **{key:m.stats(r[key] for r in rows if r[key] is not None) for key in
                    ("submit_lead_ms","submit_to_gbuf_ms","ready_lead_ms","baseline_m","baseline_deg")},
                trial=({key:m.stats(r[key] for r in rows) for key in
                       ("trial_m","trial_deg","gain_m","gain_deg","extra_step_m","extra_step_deg")}
                       if used else None))


def clock_status(d,write,hz,reserve_us,max_age_us):
    if d is None:return "not-recorded"
    if not (0<int(d["bindQpc"])<=int(d["beginQpc"])<=int(d["endQpc"])<=int(d["submitQpc"])):
        return "bad-clock"
    if (write-int(d["submitQpc"]))*1000000<=reserve_us*hz:return "late"
    if (write-int(d["endQpc"]))*1000000>max_age_us*hz:return "too-old"
    return "inside-window"


def audit(folder,reserve_us=100,max_age_us=8000):
    require(0<=reserve_us<max_age_us<=50000,"invalid reserve or age")
    def stamps():
        return [(p.name,t.st_size,t.st_mtime_ns,t.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".tsv",".bin",".log",".csv",".txt") for t in (p.stat(),)]
    before=stamps()
    reference,timeline=replay.audit(folder)
    def read(name,fields):
        path=folder/name
        return m.indexed(j.read(path,fields),"coreFrame") if path.is_file() else {}
    depth=read("depth-b4.tsv",replay.DEPTH)
    offers=read("depth-offer.tsv",OFFER)
    def rows(name):return m.table(folder/(name+".tsv"))
    clock=m.indexed((r for r in rows("core-actor-timing") if r["model"]=="8070"),"coreFrame")
    bones=defaultdict(list)
    for r in rows("core-actors-b5"):
        if r["model"]=="8070":bones[int(r["coreFrame"])].append(r)
    receipts=m.indexed(rows("pose-receipt"),"coreFrame")
    copies=m.indexed(rows("pose-access"),"coreFrame")
    seats=m.indexed(rows("seat-probe"),"frame")
    cams=j.cameras(folder/"manual-camera.tsv")
    views,_,hz=j.read_views(folder/"view-timing.tsv",cams,True)
    def ms(ticks):return round(1000*ticks/hz,6)
    out=[];last=None
    for row in timeline:
        draw=row["frame"];k=draw-1
        write=views[k]["writeQpc"]
        previous=prior(k-1,clock,bones,seats,views,receipts)
        offer=offers.get(k)
        decision,draft=pick(k,write,hz,previous,offer,reserve_us,max_age_us)
        base=m.pose(seats[k-1])
        actual=base if draft is None else draft
        # No subsequent result participates in selecting or rejecting this draft.
        target,final=m.pose(seats[draw]),m.pose(seats[k])
        d=depth.get(k)
        a=clock[k]
        direct=replay.direct_b4(d,a,views[k],None)
        lead=gain=ready=None
        if d and int(d["submitQpc"])>0:
            lead=ms(write-int(d["submitQpc"]))
            gain=ms(int(a["submitQpc"])-int(d["submitQpc"]))
        if offer:
            require(d and all(offer[x]==d[x] for x in ("coreFrame","bindQpc","beginQpc",
                    "endQpc","submitQpc","submission")), "mixed DptA clock")
            if int(offer["readyQpc"])>0:ready=ms(write-int(offer["readyQpc"]))
        verified=bool(draft and direct and all(offer[x]==a[x] for x in ("generation","ticket"))
                      and max(m.compare(draft,final))<=.0001)
        position,angle=gap(base,target)
        sim,turn=gap(actual,target)
        extra=delta=0;repeat=False
        if last and last[0]==k-1:
            step,spin=gap(last[1],actual)
            ref,normal=gap(last[2],base)
            extra=step-ref;delta=spin-normal
            repeat=step<.00001 and spin<.001 and (ref>.0001 or normal>.01)
        last=k,actual,base
        out.append(dict(draw=draw,write=k,stage=stage(gap(base,target)),decision=decision,
                        prior_available=previous is not None and previous["eye"] is not None,
                        clock_status=clock_status(d,write,hz,reserve_us,max_age_us),
                        paired=a["paired"]=="1",gbuf_copy=copies[k]["rootEqual"]=="1",
                        submit_lead_ms=lead,submit_to_gbuf_ms=gain,ready_lead_ms=ready,
                        direct_verified=bool(direct),verified=verified,repeat=repeat,
                        baseline_m=position,baseline_deg=angle,trial_m=sim if offers else None,
                        trial_deg=turn if offers else None,gain_m=position-sim if offers else None,
                        gain_deg=angle-turn if offers else None,extra_step_m=extra if offers else None,
                        extra_step_deg=delta if offers else None))
    require(before==stamps(),"recording changed")
    return dict(session=folder.name,reserve_us=reserve_us,max_age_us=max_age_us,actual_owner_known=False,live_approved=False,
                mode="first-offer" if offers else "clocks-only" if depth else "no-depth-clock",
                sample=next(r for r in out if r["draw"]==reference["sample"]["frame"]),
                all=describe(out),phase={phase:describe([r for r in out if r["stage"]==phase])
                   for phase in ("turn","moving","settled")}),out


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--reserve-us",type=int,default=100)
    parser.add_argument("--max-age-us",type=int,default=8000)
    parser.add_argument("--timeline",action="store_true")
    args=parser.parse_args()
    try:
        result,rows=audit(args.folder,args.reserve_us,args.max_age_us)
        if args.timeline:result["timeline"]=rows
        print(json.dumps(result,indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,StopIteration,struct.error,csv.Error) as exc:
        parser.error(str(exc))

"""Offline AC TEST. Quantify orientation vs travel without inferring owner, aim or lock from rendering."""
import argparse
import csv
import json
import math
from collections import Counter, defaultdict
from itertools import groupby
from pathlib import Path
import re


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream, delimiter="\t", strict=True):
            require(None not in row and None not in row.values(), "malformed "+path.name)
            yield row


def yaw(x,z):
    require(math.isfinite(x) and math.isfinite(z) and math.hypot(x,z) > 1e-5, "bad heading")
    return math.degrees(math.atan2(x,z))


def wrap(d):
    return math.remainder(d,360.)


def classify(samples, side):
    # Tuple: phase milliseconds, world X, Z, rigid yaw (degrees). No camera or button inputs.
    if len(samples)<4 or side not in (-1,1):
        return {"motion":"insufficient"}
    if not all(all(math.isfinite(v) for v in p) for p in samples):
        return {"motion":"invalid"}
    turns=[0.]
    for a,b in zip(samples,samples[1:]):
        if not 0<=b[0]-a[0]<=100:
            return {"motion":"gap"}
        d=wrap(b[3]-a[3])
        if abs(d)>75:
            return {"motion":"cut"}
        turns.append(turns[-1]+d)
    t=samples[0][0]
    start=next((i for i,p in enumerate(samples) if p[0]-t>=600),None)
    def at(ms):
        return max(i for i,p in enumerate(samples) if p[0]-t<=ms)
    result={"motion":"insufficient","span_ms":samples[-1][0]-t,
            "turn140":round(turns[at(140)],2),"turn350":round(turns[at(350)],2),
            "max_departure":round(max(map(abs,turns)),2)}
    if start is None or samples[-1][0]-samples[start][0]<200 or len(samples)-start<4:
        return result
    _,x,z,heading=samples[-1]
    dx,dz=x-samples[start][1],z-samples[start][2]
    distance=math.hypot(dx,dz)
    result.update(turn600=round(turns[start],2),distance=round(distance,3))
    if distance<=1:
        return dict(result,motion="stationary_or_short")
    angle=wrap(yaw(dx,dz)-heading)
    departure=max(map(abs,turns))
    settled=max(turns[start:])-min(turns[start:])
    motion="mixed"
    if settled<=20:
        if abs(angle)<=20:
            motion="turn_then_forward" if departure>=30 else "forward"
        elif abs(wrap(angle-side*90))<=20:
            motion="turn_then_strafe" if departure>=30 else "strafe" if departure<=15 else "mixed"
        elif abs(wrap(angle+side*90))<=20:
            motion="opposite_side"
    return dict(result,motion=motion,travel_vs_body=round(angle,2),settled_yaw_range=round(settled,2))


def lateral(r):
    x,y,rx,ry=map(float,(r["LX"],r["LY"],r["RX"],r["RY"]))
    return (int(x>.55)-int(x<-.55)) if (abs(y)<=.35 and max(abs(rx),abs(ry))<=.1
                                        and r["R3"]==r["A"]=="0") else 0


def joined(folder):
    camera={}
    last=0
    for c in rows(folder/"manual-camera.tsv"):
        k=int(c["coreFrame"])
        require(k not in camera and int(c["qpc"])>last, "duplicate camera or reversed QPC")
        last=int(c["qpc"])
        camera[k]=c
    samples={}
    statuses=Counter()
    prior=-1
    for r in rows(folder/"manual-steam.tsv"):
        if r["phase"]!="combat":
            continue
        k=int(r["coreFrame"])
        require(k>prior and k in camera, "camera frame missing or repeated")
        prior=k
        c=camera[k]
        require(all(c[x]==r[x] for x in ("frame","ms","qpc")), "camera input mismatch")
        statuses[r["status"]]+=1
        if r["status"]!="ok" or not c["valid"]==c["reads"]==c["writes"]=="1":
            continue
        require(all(abs(float(r[x]))<=1.001 for x in ("LX","LY","RX","RY"))
                and all(r[x] in ("0","1") for x in ("A","R3")),"invalid controller")
        samples[k]=r,c
    return samples,statuses


def windows(samples):
    legs=[]
    edges=[]
    previous=None
    series=[]
    direction=0
    for k,(r,_) in samples.items():
        adjacent=(previous==k-1 and 0<=int(r["phase_ms"])-int(samples[previous][0]["phase_ms"])<=100)
        if adjacent and r["R3"]=="1" and samples[previous][0]["R3"]=="0":
            edges.append(k)
        sign=lateral(r)
        if series and (not adjacent or sign!=direction):
            legs.append((direction,series))
            series=[]
        if sign:
            series.append(k)
        direction=sign
        previous=k
    if series:
        legs.append((direction,series))
    return edges,[(d,seq) for d,seq in legs
                  if int(samples[seq[-1]][0]["phase_ms"])-int(samples[seq[0]][0]["phase_ms"])>=250]


def tracks(folder):
    out=defaultdict(dict)
    bad=set()
    for r in rows(folder/"core-actors.tsv"):
        if r["gbuffer"]=="0":
            continue
        k,model=int(r["coreFrame"]),r["model"]
        if model in out[k] or not (r["valid"]==r["paired"]==r["gbuffer"]=="1" and r["reason"]=="b4"):
            bad.add(k)
            continue
        x,z=float(r["b4PosX"]),float(r["b4PosZ"])
        require(math.isfinite(x) and math.isfinite(z),"invalid position")
        out[k][model]=(x,z,yaw(-float(r["b4ForwardX"]),-float(r["b4ForwardZ"])))
    for k,group in groupby(rows(folder/"core-actors-b5.tsv"),lambda r:int(r["coreFrame"])):
        if any(r["comparison"]=="different-references" for r in group):
            bad.add(k)
    return out,bad


def leg(samples,track,bad,edges,side,frames):
    a,b=frames[0],frames[-1]
    result=dict(first=a,last=b,side=side,r3_edges=sum(k<a for k in edges),lock="unknown")
    if not track.get(a) or any(k in bad or track.get(k,{}).keys()!=track[a].keys() for k in frames):
        return dict(result,motion="ambiguous_or_gap")
    cam=samples[a][1]
    rx,rz=float(cam["rx"]),float(cam["rz"])
    require(.95<=math.hypot(rx,rz)<=1.001,"bad horizontal camera reference")
    moved=[]
    for model in track[a]:
        x,z,_=track[a][model]
        u,v,_=track[b][model]
        if side*((u-x)*rx+(v-z)*rz)>1:
            moved.append(model)
    if len(moved)!=1:
        return dict(result,motion="ambiguous_or_static")
    model=moved[0]
    values=[(int(samples[k][0]["phase_ms"]),*track[k][model]) for k in frames]
    return dict(result,candidate=model,**classify(values,side))


def trial(folder):
    log=folder/"AC6VR.log"
    if not log.exists():
        return []
    pattern=r"AC TEST strafe trial elapsed=(\d+) consumed=(-?\d+) pads=(-?\d+) eligible=(\d+) valid=(\d+) spawn=(\d+)"
    return [dict(zip(("ms","read_mask","pads","eligible","valid","spawn"),map(int,m.groups())))
            for m in re.finditer(pattern,log.read_text(encoding="utf8",errors="replace"))]


def analyze(folder):
    samples,statuses=joined(folder)
    edges,segments=windows(samples)
    result=dict(session=folder.name,combat_status=dict(statuses),joined=len(samples),
                right_peak=max((max(abs(float(r[k])) for k in ("RX","RY")) for r,c in samples.values()),default=None),
                owner_confirmed=False,lock_confirmed=False,aim_confirmed=False,r3=edges,legs=[],trial=trial(folder))
    if segments:
        track,bad=tracks(folder)
        result["legs"]=[leg(samples,track,bad,edges,d,seq) for d,seq in segments]
    return result


FIELDS="epoch update qpc hz controller actor eligible side forward turn rootX rootZ rootYaw aimYaw fcs".split()


def simulation(records):
    """Explicit simulation export only. No join to b4 models or R3. Angles are degrees."""
    out=[]
    key=None
    series=[]
    prior=0
    lastq=0

    def end():
        if len(series)<2:
            return
        epoch,hz,controller,actor,lock,direction=key
        values=[((p[1]-series[0][1])*1000./hz,*p[2:5]) for p in series]
        m=classify(values,direction)
        # Integrate displacements in the contemporaneous sight frame.
        # Turning the whole net displacement into the final frame is biased
        # if the confirmed sight itself turned during the test.
        right=advance=travel=0.
        all_errors=[abs(wrap(p[4]-p[5])) for p in series]
        # A return to the correct heading after a turn is not evidence
        # that facing was independent throughout the initial response.
        sight_cut=any(abs(wrap(b[5]-a[5]))>75 for a,b in zip(series,series[1:]))
        for a,b in zip(series,series[1:]):
            if (a[1]-series[0][1])*1000 < 600*hz:
                continue
            dx,dz=b[2]-a[2],b[3]-a[3]
            angle=math.radians(b[5])
            right+=dx*math.cos(angle)-dz*math.sin(angle)
            advance+=dx*math.sin(angle)+dz*math.cos(angle)
            travel+=math.hypot(dx,dz)
        error=[abs(wrap(p[4]-p[5])) for p in series if (p[1]-series[0][1])*1000>=600*hz]
        verified=None
        if not sight_cut and m["motion"] not in ("cut","gap","invalid","insufficient") and travel>1 and error:
            verified=(right*direction/travel>=.90 and abs(advance)/travel<=.30 and max(error)<=10)
        out.append(dict(m,epoch=epoch,first_update=series[0][0],last_update=series[-1][0],side=direction,
                        reported_lock=lock,aim_error_max=round(max(error),3) if error else None,
                        aim_error_full_max=round(max(all_errors),3),sight_cut=sight_cut,
                        held_facing_and_strafed=None if verified is None else verified and max(all_errors)<=10,
                        sight_strafe=verified))

    for r in records:
        require(list(r)==FIELDS,"unexpected simulation schema")
        epoch,update,q,hz,controller,actor,eligible=map(int,[r[k] for k in FIELDS[:7]])
        if key and epoch==key[0]:
            require(update>prior and hz==key[1],"duplicate or reversed update, or changed QPC frequency")
        side,forward,turn,x,z,yaw_deg,aim=map(float,[r[k] for k in FIELDS[7:14]])
        lock=r["fcs"]
        require(min(epoch,update,hz)>0 and q>lastq and eligible in (0,1) and
                lock in ("unknown","locked","released") and
                max(abs(side),abs(forward),abs(turn))<=1.001 and
                all(math.isfinite(v) for v in (side,forward,turn,x,z,yaw_deg,aim)),"invalid simulation sample")
        sign=(int(side>.55)-int(side<-.55)) if eligible and abs(forward)<=.35 and abs(turn)<=.1 else 0
        if sign:
            require(min(controller,actor)>0,"missing controller or machine")
        current=(epoch,hz,controller,actor,lock,sign)
        if series and (current!=key or update!=prior+1 or (q-lastq)*1000>100*hz):
            end()
            series=[]
        if sign:
            series.append((update,q,x,z,yaw_deg,aim))
        key,prior,lastq=current,update,q
    end()
    return out


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("folders",type=Path,nargs="*")
    p.add_argument("--simulation",type=Path,help="Optional same-update motion TSV, supplied by the simulation owner")
    args=p.parse_args()
    if not args.folders and not args.simulation:
        p.error("provide a recording directory or a simulation TSV")
    results=[analyze(f) for f in args.folders]
    if args.simulation:
        results.append(dict(source="supplied_simulation",segments=simulation(rows(args.simulation))))
    print(json.dumps(results,indent=2,allow_nan=False))

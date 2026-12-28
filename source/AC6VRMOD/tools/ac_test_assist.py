"""Read archived AC TEST input and draw poses. No input replay or inference of game lock state."""
import argparse
import json
import math
from pathlib import Path
import statistics
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_heading as heading
from ac_test_heading import require,rows,wrap,yaw

OTHER="L3 RB LB A B X Y up down left right start back".split()


def clock(folder):
    # The recording frequency is absent from manual-steam.tsv. Validate the
    # display header against the same camera ticket, even if it predates R3.
    fmt=struct.Struct("<8s7Iqq")
    with (folder/"display.ac6hud").open("rb") as f:
        header=f.read(fmt.size)
    require(len(header)==fmt.size,"short display header")
    magic,_,_,_,k,_,_,_,q,hz=fmt.unpack(header)
    require(magic==b"AC6DSP01" and hz>0 and q>0 and
            [int(r["qpc"]) for r in rows(folder/"manual-camera.tsv") if int(r["coreFrame"])==k]==[q],
            "unmatched display clock")
    return hz


def runs(samples,hz):
    # Never compare across missing, unfocused or irregular samples.
    run={}
    for k,(r,c) in samples.items():
        require(all(r[key] in ("0","1") for key in OTHER),"bad button")
        if run:
            last=next(reversed(run))
            a=run[last][0]
            if (k!=last+1 or int(r["frame"])!=int(a["frame"])+1 or
                not 0<int(r["qpc"])-int(a["qpc"])<=hz/10 or
                not 0<=int(r["phase_ms"])-int(a["phase_ms"])<=100):
                yield run
                run={}
        run[k]=r,c
    if run:
        yield run


def presses(run,hz):
    """Bound each observed high run by two available low samples."""
    out=[]
    down=None
    for k,(r,_) in run.items():
        if r["R3"]=="1":
            if down is None:down=k
        elif down is not None:
            out.append(event(run,hz,down,k))
            down=None
    if down is not None:out.append(event(run,hz,down,None))
    return out


def event(run,hz,first,up):
    down=first if first-1 in run else None
    def stamp(k):
        if k is None:return None
        r=run[k][0]
        return dict(coreFrame=k,qpc=int(r["qpc"]),phase_ms=int(r["phase_ms"]))
    a,b=stamp(down),stamp(up)
    result=dict(first_high=first,down=a,up=b,complete=bool(a and b),observed_ms=None,isolated=None)
    if a and b:
        result.update(observed_ms=round((b["qpc"]-a["qpc"])*1000/hz,4),
                      isolated=all(all(run[k][0][name]=="0" for name in OTHER) and
                                   max(abs(float(run[k][0][axis])) for axis in ("LX","LY","RX","RY"))<=.1
                                   for k in range(first-1,up+1)))
    return result


def observe(run,frames,sign,hz,seats,tracks,bad):
    """Seat-associated candidate only. Two distinct concurrent draws are required."""
    seq=[]
    models=None
    def skip(reason):return dict(classification="unknown",reason=reason)
    for k in frames:
        r,c=run[k]
        if any(r[name]!="0" for name in OTHER):return skip("other_control")
        s=seats.get(k)
        if (not s or s["valid"]!="1" or s["qpc"]!=r["qpc"] or k-1 not in run or
                int(s["refFrame"])!=k-1 or s["refQpc"]!=run[k-1][0]["qpc"]):
            return skip("seat_gap")
        group=tracks.get(k,{})
        model=s["model"]
        if k in bad or len(group)!=2 or model not in group:return skip("ambiguous_draw")
        other=next(m for m in group if m!=model)
        if models and models!=(model,other):return skip("draw_changed")
        models=model,other
        x,z,body=group[model]
        ox,oz,_=group[other]
        if math.hypot(ox-x,oz-z)<=1:return skip("overlap")
        if abs(wrap(yaw(float(s["fx"]),float(s["fz"]))-body))>.1:return skip("seat_mismatch")
        view=yaw(float(c["fx"]),float(c["fz"]))
        bearing=yaw(ox-x,oz-z)
        if seq and any(abs(wrap(new-old))>75 for new,old in zip((body,view,bearing),seq[-1][3:6])):
            return skip("cut")
        seq.append((int(r["qpc"]),x,z,body,view,bearing,ox,oz))
    tail=[p for p in seq if (p[0]-seq[0][0])*1000>=600*hz]
    if len(tail)<4 or (tail[-1][0]-tail[0][0])*1000<200*hz:return skip("short")
    distance=side=radial=along=0.
    for a,b in zip(tail,tail[1:]):
        dx,dz=b[1]-a[1],b[2]-a[2]
        distance+=math.hypot(dx,dz)
        angle=math.radians(a[4]+.5*wrap(b[4]-a[4]))
        side+=sign*(dx*math.cos(angle)-dz*math.sin(angle))
        radial+=abs(dx*math.sin(angle)+dz*math.cos(angle))
        facing=math.radians(a[3]+.5*wrap(b[3]-a[3]))
        along+=dx*math.sin(facing)+dz*math.cos(facing)
    if distance<=1:return skip("stationary")
    def error(p):return wrap(p[3]-p[4])
    peak=max(abs(error(p)) for p in tail)
    target=max(abs(wrap(p[3]-p[5])) for p in tail)
    held=max(abs(error(p)) for p in seq)
    classification="mixed"
    if side/distance>=.90 and radial/distance<=.30:
        if peak<=10 and target<=10:
            held_other=max(abs(wrap(p[3]-p[5])) for p in seq)
            classification="kept_facing" if max(held,held_other)<=10 else "aligned_late"
        elif along/distance>=.90 and min(abs(error(p)) for p in tail)>=60:
            classification="faced_travel"
    return dict(classification=classification,samples=len(seq),tail_samples=len(tail),
                body_view_median=round(statistics.median(map(error,tail)),4),
                body_view_peak=round(peak,4),body_view_peak_full=round(held,4),
                body_other_peak=round(target,4),signed_side_fraction=round(side/distance,4),
                body_forward_fraction=round(along/distance,4))


def summarize(samples,hz,seats,tracks,bad):
    result=[]
    for run in runs(samples,hz):
        events=presses(run,hz)
        _,windows=heading.windows(run)
        legs=[]
        for sign,frames in windows:
            before=[e for e in events if e["up"] and e["up"]["coreFrame"]<frames[0]]
            after=[e for e in events if e["down"] and e["down"]["coreFrame"]>frames[-1]]
            def anchor(e):
                return e["down"]["coreFrame"] if e and e["isolated"] else None
            legs.append(dict(first=frames[0],last=frames[-1],side=sign,
                             after_r3=anchor(before[-1] if before else None),
                             before_r3=anchor(after[0] if after else None),
                             **observe(run,frames,sign,hz,seats,tracks,bad)))
        if events or legs:
            result.append(dict(first=min(run),last=max(run),events=events,legs=legs))
    return dict(hz=hz,owner=None,game_aim=None,assist=None,lock=None,blocks=result)


def analyze(folder):
    hz=clock(folder)
    samples,status=heading.joined(folder)
    seats={}
    for s in rows(folder/"seat-probe.tsv"):
        k=int(s["frame"])
        require(k not in seats,"duplicate seat")
        seats[k]=s
    tracks,bad=heading.tracks(folder)
    return dict(session=folder.name,status=dict(status),**summarize(samples,hz,seats,tracks,bad))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    print(json.dumps(analyze(args.folder),indent=2,allow_nan=False))

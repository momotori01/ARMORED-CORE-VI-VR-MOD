"""AC TEST existing Gbuf-copy control. This is NOT a DptA numerical replay.

Choose only from the actual callback visit, offer key and source clock.
A missing later recording or unequal copy invalidates this experiment. It
must never silently select the baseline for a failed post-hoc confirmation.
"""
import argparse
import json
import math
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_depth_offer as sim
from ac_test_actor_branches import require
m=sim.m


def copied(frame,write,access,prev):
    if access["visits"]=="0":
        require(int(access["coreFrame"])==frame and
                all(int(v)==0 for k,v in access.items() if k!="coreFrame"),"unverified visit")
        return False
    require(int(access["coreFrame"])==frame and int(access["writeQpc"])==write and
            int(access["visits"])==1,"ambiguous visit")
    ready=int(access["rootReadQpc"])
    if not ready:return False
    require(int(access["visits"])==1 and int(prev["submission"])<int(access["rootSubmit"]) and
            all(int(access[f])==int(prev[g])>0 for f,g in
                (("rootGeneration","generation"),("rootTicket","ticket"))) and
            0<ready<write,"ambiguous offer")
    return True


def verify(access,shadow):
    require(shadow and int(access["rootEqual"])==int(shadow["raw"])==1 and
            int(access["rootReadQpc"])==int(shadow["readyQpc"]) and
            int(access["writeQpc"])==int(shadow["writeQpc"]),"missing or changed copy")
    return tuple(float(shadow["new"+k]) for k in ("X","Y","Z")),float(shadow["newYaw"])


def gap(a,b):return math.dist(a[0],b[0]),abs((a[1]-b[1]+180)%360-180)


def report(group):
    return dict(n=len(group),copied=sum(r["copied"] for r in group),
                missed=sum(not r["copied"] for r in group),
                repeated=sum(r["repeat"] for r in group),
                **{key:m.stats(r[key] for r in group) for key in
                   ("baseline_m","baseline_deg","trial_m","trial_deg","extra_m","extra_deg")})


def audit(folder):
    def stamp():
        return [(p.name,t.st_size,t.st_mtime_ns) for p in sorted(folder.glob("*.tsv")) for t in (p.stat(),)]
    before=stamp()
    reference,rows=sim.audit(folder)
    def read(name):return m.table(folder/(name+".tsv"))
    def idx(name):return m.indexed(read(name),"coreFrame")
    prev=m.indexed((r for r in read("core-actor-timing") if r["model"]=="8070"),"coreFrame")
    access,sh,view=idx("pose-access"),idx("seat-shadow"),idx("view-timing")
    seats=m.indexed(read("seat-probe"),"frame")
    def pose(k):
        seat=m.pose(seats[k])
        return seat[0],sim.yaw(seat)
    out=[];last=None
    for row in rows:
        k=row["write"]
        choice=copied(k,int(view[k]["writeQpc"]),access[k],prev[k-1])
        base=pose(k-1)
        shot=verify(access[k],sh.get(k)) if choice else base
        target=pose(k+1)
        position,yaw=gap(shot,target)
        extra=deg=0.;repeat=False
        if last and last[0]+1==k:
            normal,spin=gap(base,last[1])
            step,turn=gap(shot,last[2])
            repeat=step<1e-5 and turn<.001 and (normal>.0001 or spin>.01)
            extra=step-normal;deg=turn-spin
        last=k,base,shot
        out.append(dict(draw=k+1,write=k,stage=row["stage"],copied=choice,repeat=repeat,
                        baseline_m=row["baseline_m"],baseline_deg=row["baseline_deg"],
                        trial_m=position,trial_deg=yaw,extra_m=extra,extra_deg=deg))
    require(before==stamp(),"changing control")
    sample=reference["sample"]["draw"]
    return dict(session=folder.name,mode="existing-gbuffer-at-callback",live_approved=False,
                sample=[r for r in out if r["draw"] in (sample,sample+1)],all=report(out),
                phases={key:report([r for r in out if r["stage"]==key])
                        for key in ("moving","turn","settled")})


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    print(json.dumps(audit(args.folder),indent=2,allow_nan=False))

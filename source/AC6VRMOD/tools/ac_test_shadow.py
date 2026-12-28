"""Read-only AC TEST replay. Never select a pose for the live camera.

The callback can see a provisional candidate. Only after Present can we test
it against the final submission. The simulated substitutions below are upper
bounds on availability, not authorization, a prediction, or a fallback chain.
"""
from collections import Counter
import argparse
import csv
import json
import math
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_draw_lag as lag
from ac_test_actor_branches import require

m=lag.m
# Limit error introduced by switching back to the original path. No
# extrapolation, no time-smoothing through a missing candidate.
BUDGET_M=.025
BUDGET_DEG=1.
AGE_MS=8.
SHADOW=("coreFrame source writeQpc readyQpc b4EndQpc submitQpc generation ticket submission "
        "flags raw step previousRaw oldX oldY oldZ oldYaw newX newY newZ newYaw "
        "deltaM deltaDeg oldStepM oldStepDeg rawStepM rawStepDeg").split()


def yaw(c):
    return math.degrees(math.atan2(c[3][0],-c[3][2]))


def angle(a,b):
    return (a-b+180)%360-180


def planar(c):
    require(math.dist(c[2],(0,1,0))<.001,"nonplanar candidate")
    return c[0],yaw(c)


def gap(a,b):
    return math.dist(a[0],b[0]),abs(angle(a[1],b[1]))


def mix(a,b,f):
    require(0<=f<=1,"bad interpolation")
    return (tuple(x+(y-x)*f for x,y in zip(a[0],b[0])),a[1]+angle(b[1],a[1])*f)


def choose(row,profile):
    old,latest=row["old"],row["latest"]
    if profile=="baseline" or row["state"]!="copied_equal":
        return old,False
    if profile=="raw":
        return latest,True
    if not 0<row["age_ms"]<=AGE_MS or not row["continuity"]:
        return old,False
    if profile.startswith("strict") and not row["same_refs"]:
        return old,False
    if profile=="strict-direct":
        pos,rot=gap(old,latest)
        return (latest,True) if pos<=BUDGET_M and rot<=BUDGET_DEG else (old,False)
    pos,rot=gap(old,latest)
    f=min(.5,BUDGET_M/max(pos,1e-12),BUDGET_DEG/max(rot,1e-12))
    return mix(old,latest,f),True


def replay(frames,profile):
    result=[]
    previous=None
    for row in frames:
        old=row["old"]
        shot,active=choose(row,profile)
        pos,turn=gap(shot,row["target"])
        delta,dr=gap(shot,old)
        out=dict(write=row["write"],draw=row["write"]+1,chosen=active,
                 error_m=pos,error_deg=turn,delta_m=delta,delta_deg=dr)
        if previous and previous[0]+1==row["write"]:
            _,last,last_old,used=previous
            step,rotation=gap(shot,last)
            normal,normal_deg=gap(old,last_old)
            out.update(switch=("drop" if used and not active else "enter" if not used and active else
                               "retained" if active else "base"),
                       step_m=step,step_deg=rotation,
                       extra_m=step-normal,extra_deg=rotation-normal_deg,
                       repeated=step<1e-5 and rotation<.001 and (normal>.0001 or normal_deg>.01))
        previous=row["write"],shot,old,active
        if row["after"]:
            result.append(out)
    return result


def metrics(rows):
    def summary(group):
        return dict(n=len(group),repeated=sum(r.get("repeated",False) for r in group),
                    **{field:m.stats(r[field] for r in group if field in r)
                       for field in ("step_m","step_deg","extra_m","extra_deg")})
    return dict(n=len(rows),chosen=sum(r["chosen"] for r in rows),
                **{field:m.stats(r[field] for r in rows)
                   for field in ("error_m","error_deg","delta_m","delta_deg")},
                motion=summary(rows),drop=summary([r for r in rows if r.get("switch")=="drop"]),
                enter=summary([r for r in rows if r.get("switch")=="enter"]))


def cross_check(records,frames,timing,access):
    """Check actual snapshots at write, never fabricate one from the baseline."""
    require(set(records)=={r["write"] for r in frames if int(access[r["write"]]["visits"])},
            "missing or unapplied shadow commands")
    prior=None
    status=Counter()
    for event in frames:
        k=event["write"]
        if k not in records:
            prior=None
            continue
        r=records[k]
        a,t=access[k],timing[k]
        require(all(r[name]==t[name] for name in
                    ("coreFrame","generation","ticket","submission","submitQpc","b4EndQpc")) and
                int(r["source"])==k-1 and r["writeQpc"]==a["writeQpc"] and r["readyQpc"]==a["rootReadQpc"]
                and int(a["visits"])==1,"mixed comparison receipts")
        flags=int(r["flags"])
        require(0<=flags<256 and all(r[n] in ("0","1") for n in ("raw","step","previousRaw")),
                "invalid comparison flags")
        raw=r["raw"]=="1"
        step=bool(prior and prior[0]+1==k)
        require(raw==(not (flags&63)) and step==(r["step"]=="1") and
                (r["previousRaw"]=="1")==bool(step and prior[1]),"inconsistent comparison step")
        require(not raw or (event["state"]=="copied_equal" and event["continuity"] and
                0<event["age_ms"]<=AGE_MS and bool(flags&64)!=event["same_refs"]),
                "unproven early sample")
        def numbers(fields,values):
            require(len(fields)==len(values) and all(math.isclose(float(r[name]),v,abs_tol=2e-5)
                    for name,v in zip(fields,values)),f"comparison residual F{k}")
        def optical(prefix,pose):
            numbers([prefix+i for i in "XYZ"],pose[0])
            require(abs(angle(float(r[prefix+"Yaw"]),pose[1]))<=.00002,"comparison yaw")
        old=event["old"]
        optical("old",old)
        pose=old
        if raw:
            pose=event["latest"]
            optical("new",pose)
            dx,da=gap(pose,old)
            numbers(SHADOW[21:23],(dx,da))
            require(bool(flags&128)==(float(r["deltaM"])>BUDGET_M or float(r["deltaDeg"])>BUDGET_DEG),
                    "inconsistent jump gate")
        else:
            require(not any(r[f] for f in SHADOW[17:23]),"unexpected candidate on a missed copy")
        if step:
            numbers(SHADOW[23:],gap(old,prior[2])+gap(pose,prior[3]))
        else:
            require(not any(r[f] for f in SHADOW[23:]),"reused previous pose")
        prior=k,raw,old,pose
        status[str(flags)]+=1
    return dict(observed=len(records),flags=dict(status),zero_flags=status["0"])


def terminal_offer(folder,events,rows,raw,seats,timing,access,slots):
    """The probe copies the pending command before take() checks expiration.

    Permit one checked but *unapplied* boundary observation. Do not add it
    to the writes, the quality statistics or the interpolation chain.
    """
    last=rows[-1]["write"]
    k=last+1
    if k not in events:
        return None
    from ac_test_training_identity import moving_events
    previous=moving_events((folder/"AC6VR.log").read_text(encoding="utf8",errors="replace"))
    require(max(previous)==last and previous[last][2]==1 and
            0<9000-int(raw[last]["ms"])<=100 and 9000<=int(raw[k]["ms"])<=9100 and
            raw[k]["valid"]=="1" and int(events[k]["source"])==last,"unexplained unapplied offer")
    vk=m.indexed(m.table(folder/"scene-audit.tsv"),"coreFrame")[k]
    observed=m.pose(raw[k])
    require(int(vk["source"])==0 and vk["qpc"]==raw[k]["qpc"] and
            vk["writeQpc"]==events[k]["writeQpc"] and
            abs(observed[0][1]-12.8)<.15 and abs(observed[0][2]-27.173)<1 and
            math.dist(observed[3],(0,-.0174524,-.999848))<=.01 and
            math.dist(observed[1],(-1,0,0))<=.01 and abs(float(raw[k]["verticalRad"])-.7853982)<.001,
            "missing native restore at terminal offer")
    t,a=timing[k],access[k]
    require(t["valid"]=="1" and seats[k]["valid"]=="1" and
            all(t[n]==timing[last][n] for n in ("ticket","generation")) and
            int(t["submission"])>int(timing[last]["submission"]),"mixed terminal draw")
    age=(int(a["writeQpc"])-int(t["b4EndQpc"]))*1000/int(t["qpcFrequency"])
    copied=int(a["rootEqual"])==1
    if copied:
        require(all(a[x]==t[y] for x,y in (("rootGeneration","generation"),("rootTicket","ticket"),
                 ("rootSubmit","submission"))) and
                int(t["b4EndQpc"])<=int(t["submitQpc"])<=int(a["rootReadQpc"])<int(a["writeQpc"]),
                "unconfirmed terminal copy")
    return dict(write=k,old=planar(m.pose(seats[last])),latest=planar(m.pose(seats[k])),
                state="copied_equal" if copied else "not_equal",age_ms=age,
                same_refs=slots[k]["comparison"]=="same-references",
                continuity=slots[last]["comparison"]!="different-references")


def audit(folder, *, present_clock=False):
    def stamps():
        return [(p.name,s.st_size,s.st_mtime_ns,s.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".tsv",".csv",".log",".txt") for s in (p.stat(),)]
    before=stamps()
    evidence, timeline=lag.audit(folder,present_clock=present_clock)
    profile=evidence.get("clock_profile")
    onset=next((r["ms"] for r in timeline if r["phase"]=="left"),None)
    require(onset is not None and evidence["after_input"]["verified"]>0,"no motion evidence")
    seat=m.indexed(m.table(folder/"seat-probe.tsv"),"frame")
    raw=m.indexed(m.table(folder/"manual-camera.tsv"),"coreFrame")
    access=m.indexed(m.table(folder/"pose-access.tsv"),"coreFrame")
    timing=m.indexed((r for r in m.table(folder/"core-actor-timing.tsv") if r["model"]=="8070"),"coreFrame")
    slots=m.indexed((r for r in m.table(folder/"core-actors-b5.tsv") if r["model"]=="8070" and r["slot"]=="4"),"coreFrame")
    rows=[]
    for event in timeline:
        k=event["write"]
        require("actual_m" in event and event["source"]==k-1 and event["draw"]==k+1,
                "missing previous rendering receipt")
        old,latest,target=(planar(m.pose(seat[h])) for h in (k-1,k,k+1))
        require(max(gap(old,planar(m.pose(raw[k]))))<.0001,"not an unmodified baseline")
        a,t,prev=access[k],timing[k],timing[k-1]
        age=(int(a["writeQpc"])-int(t["b4EndQpc"]))*1000/int(t["qpcFrequency"])
        same=slots[k]["comparison"]=="same-references"
        continuity=all(t[n]==prev[n] for n in ("generation","ticket")) and \
            0<int(prev["submission"])<int(t["submission"]) and \
            slots[k-1]["comparison"]!="different-references"
        if event["state"]=="copied_equal":
            require(int(a["visits"])==int(a["rootEqual"])==1 and
                    all(a[name]==t[other] for name,other in
                        (("rootGeneration","generation"),("rootTicket","ticket"),("rootSubmit","submission"))) and
                    0<int(t["b4EndQpc"])<=int(t["submitQpc"])<=int(a["rootReadQpc"])<int(a["writeQpc"]),
                    "mixed root evidence")
        rows.append(dict(write=k,old=old,latest=latest,target=target,age_ms=age,same_refs=same,
                         state=event["state"],continuity=continuity,
                         after=event["ms"]>onset and event["phase"] not in ("before","stopped")))
    sidecar=folder/"seat-shadow.tsv"
    evidence=None
    if sidecar.exists():
        events=m.indexed(lag.s.timing.read(sidecar,SHADOW),"coreFrame")
        boundary=terminal_offer(folder,events,rows,raw,seat,timing,access,slots) if present_clock else None
        if boundary:
            cross_check(events,rows+[boundary],timing,access)
            del events[boundary["write"]]
        evidence=cross_check(events,rows,timing,access)
        evidence["unapplied_terminal_offer"]=boundary["write"] if boundary else None
        for r in rows:
            k=r["write"]
            if k not in events or events[k]["raw"]!="1":
                r["continuity"]=False
    require(before==stamps(),"capture changed")
    active=[r for r in rows if r["after"]]
    valid=[r for r in active if r["state"]=="copied_equal"]
    profiles={p:replay(rows,p) for p in ("baseline","raw","strict-direct","strict-bounded","bounded")}
    return dict(session=folder.name,training_only=True,live_approved=False,owner_known=False,clock_profile=profile,sidecar=evidence,
                early_applied=False,copies=len(valid),same_refs=sum(r["same_refs"] for r in valid),
                states=dict(Counter(r["state"] for r in active)),copy_age_ms=m.stats(r["age_ms"] for r in valid),
                profiles={name:metrics(trace) for name,trace in profiles.items()}),profiles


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

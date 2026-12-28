"""Read-only prefix proof for a stopped AC TEST. Does not authorize resuming."""
from pathlib import Path
import argparse
import json
import math
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_depth_offer as sim
from ac_test_actor_branches import require
j,m,replay=sim.j,sim.m,sim.replay


def limits(last,current,read,fov,dt):
    diff=math.dist(last[3],current[3])
    yaw=sim.gap(last,current)[1]
    dist=math.dist(last[0],current[0])
    x,y,z=current[0]
    flags=dict(order=0<=dt<=100,position=dist<=2,
               ground=sim.rigid(current) and abs(x)<=28 and abs(y-7.260576)<.035 and
                      abs(z-.323)<1 and math.dist(current[2],(0,1,0))<=.01,
               readback=sim.rigid(read) and all(math.dist(last[n],read[n])<=.0001 for n in (0,2,3))
                     and abs(fov-.7853982)<.001,forward=diff<=1.3)
    return dict(elapsed_step_ms=dt,source_yaw=sim.yaw(last),current_yaw=sim.yaw(current),delta_deg=yaw,
                delta_m=dist,forward_chord=diff,chord_limit=1.3,failed=[k for k,v in flags.items() if not v])


def audit(folder):
    def stamp():return [(p.name,t.st_size,t.st_mtime_ns) for p in sorted(folder.iterdir())
                       if p.suffix in (".tsv",".log",".bin") for t in (p.stat(),)]
    before=stamp()
    raw_scene=m.indexed(j.read(folder/"scene-audit.tsv",replay.vp.scene.FIELDS),"coreFrame")
    def rows(name):return m.table(folder/(name+".tsv"))
    cams=j.cameras(folder/"manual-camera.tsv")
    body=m.indexed(rows("seat-probe"),"frame")
    commands=m.indexed(rows("seat-views"),"coreFrame")
    manual=m.indexed(rows("manual-camera"),"coreFrame")
    clock=m.indexed((r for r in rows("core-actor-timing") if r["model"]=="8070"),"coreFrame")
    access=m.indexed(rows("pose-access"),"coreFrame")
    depth=m.indexed(j.read(folder/"depth-b4.tsv",replay.DEPTH),"coreFrame")
    events,pulses=m.logs((folder/"AC6VR.log").read_text(encoding="utf8",errors="replace"),True)
    start=events.pop(min(commands)-1)
    require(start["src"]==0 and start["arm"]==1 and start["read"]==0,"no initial arm")
    require(events and set(events)==set(commands),"unmatched write")
    end=max(events)
    # Scope deliberately ends at the last seat write. The terminal native
    # callback can outlive manual-camera by one frame; never synthesize it.
    views={};hz=0
    for r in j.read(folder/"view-timing.tsv",j.VIEW):
        k=int(r["coreFrame"])
        if not min(events)-1<=k<=end:continue
        v=j.numbers(r,j.VIEW[:23]+j.VIEW[24:]);v["order"]=r["order"]
        hz=hz or v["frequency"]
        require(k not in views and k in cams and 0<hz==v["frequency"] and
                (not views or (k-1 in views and v["beginQpc"]==views[k-1]["consumeQpc"] and
                 v["intervalId"]==views[k-1]["intervalId"]+1)), "incomplete prefix")
        j.check_view(v,cams[k])
        views[k]=v
    require(len(views)==len(events)+1,"missing prefix")
    require(events[end]["arm"]==0 and events[end]["ms"]<9000 and events[end]["read"]==1,
            "no early terminal write")
    accepted=[];checks=[]
    for k in sorted(events):
        a=clock[k];v=views[k];e=events[k]
        require(e["src"]==k-1 and int(commands[k]["source"])==k-1 and
                int(commands[k]["writeQpc"])==v["writeQpc"] and m.allowed(v,views[k-1]) and
                e["read"] and e["ms"]==cams[k]["ms"] and a["valid"]=="1" and
                all(body[f]["model"]=="8070" and body[f]["valid"]=="1" and
                    body[f]["ownerKnown"]=="0" and int(body[f]["qpc"])==views[f]["qpc"]
                    for f in (k-1,k)),"invalid command or seat")
        if k>min(events):
            require(k-1 in events and events[k-1]["arm"]==1,"gap in armed sequence")
            lim=limits(m.pose(body[k-1]),m.pose(body[k]),m.pose(manual[k]),float(manual[k]["verticalRad"]),
                       e["ms"]-events[k-1]["ms"])
            lim.update(frame=k,present_step_ms=(v["qpc"]-views[k-1]["qpc"])*1000/hz)
            checks.append(lim)
            if k!=end:require(not lim["failed"],"prior unaccounted stop")
        if k not in depth:continue
        d=replay.direct_b4(depth[k],a,v,None)
        if d:
            scene=replay.vp.scene.compare(raw_scene[k],v,a,m.pose(manual[k-1]),
                                          m.pose(manual[k]),commands[k])
            require(scene["view_reciprocal"] and scene["projection_reciprocal"] and
                    scene["read_sequence"]=="before_write" and "previous" in scene["matches"],
                    "unverified scene")
            d.update(frame=k,gbuf_copy=access[k]["rootEqual"]=="1",
                     submit_to_gbuf_us=(int(a["submitQpc"])-d["submit"])*1.e6/hz,
                     status=sim.clock_status(depth[k],v["writeQpc"],hz,100,8000))
            accepted.append(d)
    require(before==stamp() and accepted and checks,"changing or empty proof")
    return dict(session=folder.name,live_permitted=False,full_run=False,last=checks[-1],
                writes=len(events),direct=replay.direct_stats(accepted),
                submit_to_gbuf_us=m.stats(r["submit_to_gbuf_us"] for r in accepted),
                inside_window=sum(r["status"]=="inside-window" for r in accepted),
                previous_limit_failures=sum(bool(r["failed"]) for r in checks[:-1]),
                gbuf_copies=sum(r["gbuf_copy"] for r in accepted),tail=accepted[-4:])


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    print(json.dumps(audit(parser.parse_args().folder),indent=2,allow_nan=False))

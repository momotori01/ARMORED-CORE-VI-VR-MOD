"""Extra AC TEST clock profile. Do not turn a long post-test stall into pose evidence.

core-draw.csv samples steady_clock inside corelog::present, near Present entry.
manual-camera.tsv combines that entry QPC with the GetTickCount64 value read
*after* recordViewTiming. For the first ten seconds present-cost.tsv measures
both moments directly. For later ticks, check the actual bounds and require
the projection to Present to agree independently across every sparse draw.
"""
from pathlib import Path
import ac_test_present_cost as cost
from ac_test_actor_branches import require
import ac_test_training_identity as identity


def span(values):
    return max(values)-min(values)


def verify(camera,views,draws,marks,hz,commands):
    first,last=min(camera),max(camera)
    require(hz>0 and camera[first]["ms"]==0 and list(camera)==list(range(first,last+1)) and
            list(views)==list(range(first+1,last+1)) and camera[last]["ms"]>=29500,
            "incomplete camera clock")
    origin=camera[first]["qpc"]
    entry={k:(c["qpc"]-origin)*1000/hz for k,c in camera.items()}
    ticks={r["coreFrame"]:r for r in marks}
    require(len(ticks)==len(marks) and list(ticks)==list(range(first+1,max(ticks)+1)) and
            set(commands) <= set(ticks) and max(ticks)<last and camera[max(ticks)]["ms"]>=9900 and
            camera[max(ticks)+1]["ms"]>=10000,"unverified active clock window")
    offsets=[]
    for k,r in ticks.items():
        v=views[k]
        require(r["hz"]==hz and r["entryQpc"]==camera[k]["qpc"]==v["qpc"] and
                r["ms"]==camera[k]["ms"] and
                v["qpc"]<=v["poseEndQpc"]<=r["clockQpc"]<=r["cameraQpc"]<camera[k+1]["qpc"],
                f"mixed clock or interrupted active entry F{k}")
        offsets.append((r["clockQpc"]-origin)*1000/hz-r["ms"])
    # A fixed clock origin, allowing quantized Windows millisecond samples.
    require(span(offsets)<=20 and max(map(abs,offsets))<=20,"unsteady clock anchor")
    delays={}
    for k,v in views.items():
        require(camera[k]["qpc"]==v["qpc"] and v["qpc"]<=v["poseEndQpc"],"bad Present anchor")
        if k<last:
            require(v["poseEndQpc"]<camera[k+1]["qpc"],"overlapping Presents")
        tick=camera[k]["ms"]
        finish=(v["poseEndQpc"]-origin)*1000/hz
        if k not in ticks:
            # Never recover a command or an active frame from this window.
            # Only bound its late wall clock. Do not assign an exact time.
            end=entry.get(k+1,finish)
            require(tick>=10000 and k not in commands and
                    finish<=tick+max(offsets)+2 and tick+min(offsets)-2<=end,
                    f"unexplained late wall clock F{k}")
        delays[k]=tick-entry[k]
    require(set(draws)<=camera.keys() and span([delays[k] for k in ticks])<=100,
            "missing draw clock or delayed active sample")
    active=[value-camera[k]["ms"] for k,value in draws.items() if k in ticks]
    actual=[value-entry[k] for k,value in draws.items()]
    require(len(active)>=2 and span(active)<=100 and span(actual)<=10,
            "draw and active combat clocks disagree")
    return entry,dict(clock="present-entry", covered=len(ticks), sparse=len(actual), active_sparse=len(active),
                      covered_spread_ms=round(span(active),3), present_spread_ms=round(span(actual),3),
                      late_after_10s=[k for k,t in delays.items() if k not in ticks and abs(t)>100],
                      max_late_ms=round(max(delays.values()),3), tail_used_for_commands=False)


def audit(folder,camera,views,hz,commands):
    marks=cost.read(Path(folder)/"present-cost.tsv")
    selected={}
    with (Path(folder)/"core-draw.csv").open("rb") as stream:
        for sample in identity.draws.samples(stream,closed=True):
            _,k,value=sample.stamp
            if k in camera:
                require(k not in selected,"duplicate sparse draw")
                selected[k]=value
    return verify(camera,views,selected,marks,hz,commands)

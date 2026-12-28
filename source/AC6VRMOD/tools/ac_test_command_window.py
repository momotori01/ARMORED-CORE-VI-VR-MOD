"""AC TEST: compare the observed camera command window and the next B4.

Define D as the actor draw. D-2 is the source of the actual seat command,
D-1 the camera write that consumed it. Command issue is bracketed, never
timestamped more accurately than the recorded Present marks. No game calls.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_present_cost as cost
import ac_test_shadow as shadow
from ac_test_actor_branches import require
m=shadow.m
WINDOW=("coreFrame generation ticket submission dptBind dptBegin dptEnd "
        "gbufBind gbufBegin gbufEnd status").split()


def availability(observed,scene,p,hz,*,paired=True,other=False):
    """Only an upper bound on observing camera values, never a CPU store."""
    status=observed["status"]
    label=status.removeprefix("solo-")
    require(label in ("actor","pass","scene","order","different","pose","slice"),
            "unknown b8-window result")
    if label not in ("pose","slice"):
        return dict(status=status)
    require((label==status and paired) or (label!=status and not paired and not other),
            "b8-window actor scope mismatch")
    r={k:int(observed[k]) for k in WINDOW[:-1]}
    require(hz>0 and min(r.values())>0 and all(r[k]==int(scene[k]) for k in WINDOW[:4]) and
            all(r[a]==int(scene[b]) for a,b in zip(WINDOW[7:10],("bindQpc","beginQpc","endQpc"))) and
            int(scene["ordered"])==1 and int(scene["orientation"])==1 and
            int(scene["viewInverse"])&1 and int(scene["projectionInverse"])&1 and
            r["dptBind"]<=r["dptBegin"]<=r["dptEnd"]<r["gbufBegin"]<=r["gbufEnd"] and
            p["draw_bind"]==r["gbufBind"]<=r["gbufBegin"] and p["draw_b8"]==r["gbufEnd"],
            "b8-window timing, actor or scene mismatch")
    if r["dptBegin"]<=p["read"]:
        return dict(status="not_after_read" if paired else "solo-not_after_read")
    ms=lambda ticks: round(ticks*1000/hz,6)
    return dict(status=status,begin=r["dptBegin"],end=r["dptEnd"],
                read_to_dpt_end_ms=ms(r["dptEnd"]-p["read"]),
                confirmed_to_dpt_end_ms=ms(r["dptEnd"]-p["pose_end"]),
                earlier_than_gbuf_start_ms=ms(r["gbufBegin"]-r["dptEnd"]),
                before_gbuf_binding=r["dptEnd"]<r["gbufBind"])


def bounds(rows):
    probes=[r["observation"] for r in rows]
    def group(values):
        keys=("read_to_dpt_end_ms","confirmed_to_dpt_end_ms","earlier_than_gbuf_start_ms")
        return dict(n=len(values),before_gbuf_binding=sum(o["before_gbuf_binding"] for o in values),
                    **{k:m.stats(o[k] for o in values) for k in keys})
    return dict(status=dict(Counter(o["status"] for o in probes)),
                matching_camera=group([o for o in probes if o["status"] in ("pose","slice")]),
                same_upload_slice=group([o for o in probes if o["status"]=="slice"]),
                solo_camera=group([o for o in probes if o["status"] in ("solo-pose","solo-slice")]),
                solo_same_upload_slice=group([o for o in probes if o["status"]=="solo-slice"]),
                generation_timestamp_proven=False)


def compare(stamps, hz):
    p=stamps
    require(hz>0 and min(p.values())>0 and
            p["old_pose"]<=p["cmd_lower"]<=p["cmd_upper"]<p["write"]<p["read"]<
            p["entry"]<=p["pose_begin"]<=p["pose_end"]<=p["later_lower"]<=p["later_upper"] and
            p["bind"]<=p["b4"]<=p["b8"]<=p["submit"]<=p["pose_end"] and
            p["draw_bind"]<=p["draw_b4"]<=p["draw_b8"]<p["next_write"],
            "invalid command, draw, or callback order")
    def delta(src,dst):
        return round((p[dst]-p[src])*1000/hz,6)
    return dict(command_span_ms=delta("cmd_lower","cmd_upper"),
                command_to_write_min_ms=delta("cmd_upper","write"),
                command_to_bind_min_ms=delta("cmd_upper","bind"),
                command_to_b4_min_ms=delta("cmd_upper","b4"),
                b4_to_write_ms=delta("b4","write"),submit_to_write_ms=delta("submit","write"),
                write_to_read_ms=delta("write","read"),write_to_entry_ms=delta("write","entry"),
                read_to_pose_begin_ms=delta("read","pose_begin"),
                write_to_pose_end_ms=delta("write","pose_end"),
                confirmed_to_draw_bind_ms=delta("pose_end","draw_bind"),
                confirmed_to_draw_b8_ms=delta("pose_end","draw_b8"),
                latest_command_to_draw_bind_min_ms=delta("later_upper","draw_bind"),
                bind_after_command=p["bind"]>p["cmd_upper"],
                b4_before_command=p["b4"]<p["cmd_lower"],
                b4_before_write=p["b4"]<p["write"],
                submit_before_write=p["submit"]<p["write"],
                same_frame_confirmed_before_write=p["pose_end"]<p["write"],
                same_frame_confirmed_before_read=p["pose_end"]<p["read"],
                next_command_before_binding=p["later_upper"]<p["draw_bind"])


def summarize(rows):
    if not rows:
        return dict(n=0,counts={},clocks={},copied_status={})
    times={k:m.stats(r[k] for r in rows) for k in rows[0] if k.endswith("_ms")}
    counts={k:sum(r[k] for r in rows) for k,v in rows[0].items() if type(v) is bool}
    return dict(n=len(rows),counts=counts,clocks=times,
                copied_status=dict(Counter(r["state"] for r in rows)))


def audit(folder):
    def stamps():
        return [(p.name,q.st_size,q.st_mtime_ns,q.st_ino) for p in sorted(folder.iterdir())
                if p.suffix in (".tsv",".csv",".log",".txt") for q in (p.stat(),)]
    before=stamps()
    proof,profiles=shadow.audit(folder,present_clock=True)
    profile={r["write"]:r for r in profiles["raw"]}
    require(profile,"missing movements")
    core=shadow.lag.s.timing
    cams=core.cameras(folder/"manual-camera.tsv")
    views,_,hz=core.read_views(folder/"view-timing.tsv",cams,True)
    draws=m.indexed(m.table(folder/"scene-audit.tsv"),"coreFrame")
    actor=m.indexed((r for r in m.table(folder/"core-actor-timing.tsv")
                     if r["model"]=="8070"),"coreFrame")
    probe=m.indexed(m.table(folder/"seat-probe.tsv"),"frame")
    commands=m.indexed(m.table(folder/"seat-views.tsv"),"coreFrame")
    marks=m.indexed(cost.read(folder/"present-cost.tsv"),"coreFrame")
    sidecar=folder/"b8-window.tsv"
    window=m.indexed(core.read(sidecar,WINDOW),"coreFrame") if sidecar.exists() else {}
    other={int(r["coreFrame"]) for r in m.table(folder/"core-actors.tsv") if r["model"]!="8070"}
    rows=[]
    for k,r in profile.items():
        prev,v,next_view=views[k-1],views[k],views[k+1]
        initial,current=marks[k-1],marks[k]
        src=commands[k]
        require(int(src["source"])==k-1 and int(src["sourceQpc"])==initial["entryQpc"] and
                int(src["qpc"])==current["entryQpc"] and
                initial["hz"]==current["hz"]==hz and int(src["writeQpc"])==v["writeQpc"] and
                v["reads"]==v["writes"]==1 and v["candidateSameFrame"] and not v["switches"] and
                int(draws[k]["ordered"])==int(draws[k+1]["ordered"])==1,"unmatched command")
        p=dict(old_pose=prev["poseEndQpc"],
               cmd_lower=max(initial["seatQpc"],initial["pulseQpc"]),
               cmd_upper=initial["displayBeginQpc"],bind=int(actor[k]["b4BindQpc"]),
               b4=int(actor[k]["b4EndQpc"]),b8=int(draws[k]["endQpc"]),
               submit=int(actor[k]["submitQpc"]),write=v["writeQpc"],read=v["readQpc"],
               entry=v["qpc"],pose_begin=v["poseBeginQpc"],pose_end=v["poseEndQpc"],
               later_lower=max(current["seatQpc"],current["pulseQpc"]),
               later_upper=current["displayBeginQpc"],draw_bind=int(draws[k+1]["bindQpc"]),
               draw_b4=int(actor[k+1]["b4EndQpc"]),draw_b8=int(draws[k+1]["endQpc"]),
               next_write=next_view["writeQpc"])
        old,new=m.pose(probe[k-1]),m.pose(probe[k])
        same=old==new
        # The last successful write can be followed by a failed or expired
        # command. Mark that bracket separately. It never supplies a pose.
        observation=availability(window[k+1],draws[k+1],p,hz,paired=actor[k+1]["paired"]=="1",
                                 other=k+1 in other) if k+1 in window else dict(status="absent")
        rows.append(dict(source=k-1,write=k,draw=k+1,observation=observation,
                         state="copied_equal" if r["chosen"] else "miss",
                         unchanged_pose=same,below_camera_tolerance=max(m.compare(old,new))<=.0001,
                         later_command_observed=(k+1 in commands),times=p,**compare(p,hz)))
    require(before==stamps(),"recording changed")
    return dict(session=folder.name,camera_updated=False,owner_known=False,live_approved=False,
                clock_profile=proof["clock_profile"],after_input=summarize(rows),availability=bounds(rows),
                observed_next_commands=summarize([r for r in rows if r["later_command_observed"]])), rows


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--timeline",action="store_true")
    args=parser.parse_args()
    try:
        result,rows=audit(args.folder)
        if args.timeline:
            result["timeline"]=rows
        print(json.dumps(result,allow_nan=False,indent=2))
    except (ValueError,KeyError,OSError,StopIteration,struct.error,csv.Error) as exc:
        parser.error(str(exc))

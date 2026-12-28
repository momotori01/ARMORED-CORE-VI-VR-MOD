"""Offline trainer turns. Keep captured scene, native output and hypothetical timing separate."""
import argparse
import csv
import itertools
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_marker_turn as turn
import ac_test_marker_alignment as optics
import ac_test_pose_receipt as receipt
from ac_test_actor_branches import require


def project(camera, target, center):
    optics.optics(camera)
    z = optics.dot(optics.sub(target, camera[9:12]), camera[6:9])
    require(math.isfinite(z), "invalid anchor")
    if z <= .001:
        return dict(visible=False, depth=z, delta_px=None)
    (x,y),depth = optics.project(camera, target)
    return dict(visible=0<=x<1920 and 0<=y<1080, depth=depth, delta_px=[x-center[0],y-center[1]])


def components(native, scene, point, marker):
    # No fitted parameter. Hold the observed vertical FOV throughout.
    require(abs(native[-1]-scene[-1])<1e-6, "different FOV")
    names = ("x","height","z","axes")
    grid = {}
    for count in range(5):
        for fields in itertools.combinations(names,count):
            camera = native.copy()
            for i,key in enumerate(names[:3]):
                if key in fields:
                    camera[9+i] = scene[9+i]
            if "axes" in fields:
                camera[:9] = scene[:9]
            grid[fields] = project(camera,point,marker)["delta_px"]
    require(all(grid.values()),"near or behind decomposition")
    # Average incremental change over each order of swapping the four measured quantities.
    parts = {key:[0.,0.] for key in names}
    for order in itertools.permutations(names):
        prev = grid[()]
        for i,key in enumerate(order):
            after = grid[tuple(x for x in names if x in order[:i+1])]
            for axis in range(2):
                parts[key][axis] += (after[axis]-prev[axis])/24
            prev = after
    require(all(abs(grid[()][j]+sum(v[j] for v in parts.values())-grid[names][j])<1e-7
                for j in range(2)), "incomplete decomposition")
    return dict(native=grid[()], seat_no_jitter=grid[names], average_change_px=parts,
                seat_translation_native_axes=grid[names[:3]], native_translation_seat_axes=grid[("axes",)])


def index(folder, name, key="coreFrame", actor=None):
    rows = [r for r in turn.HUD["read_rows"](folder/(name+".tsv"))
            if actor is None or r["model"]==actor]
    data = {int(r[key]):r for r in rows}
    require(len(data)==len(rows), "duplicate "+name)
    return data


def compare_clock(k, view, draw, evidence, player):
    require(all(int(r["coreFrame"])==k for r in (view,draw,evidence,player)) and
            view["qpc"]==draw["qpc"] and view["writeQpc"]==draw["writeQpc"] and
            view["readQpc"]==draw["readQpc"] and view["frequency"]==evidence["frequency"]==
            player["qpcFrequency"] and player["model"]=="8070" and player["valid"]=="1" and
            player["generation"]==draw["generation"]==evidence["seatGeneration"] and
            player["ticket"]==draw["ticket"] and player["submission"]==draw["submission"]==
            evidence["seatSerial"] and player["submitQpc"]==draw["submitQpc"] and
            evidence["finalSeatMatch"]=="1","mixed clock/actor")
    ticks = {key:int(draw[key]) for key in ("bindQpc","beginQpc","endQpc","submitQpc",
                                             "writeQpc","readQpc","qpc")}
    ticks.update(b4EndQpc=int(player["b4EndQpc"]), seatQpc=int(evidence["seatQpc"]),
                 pairQpc=int(evidence["pairQpc"]), poseEndQpc=int(view["poseEndQpc"]))
    t=ticks
    require(0<t["bindQpc"]<=t["beginQpc"]<=t["endQpc"]<=t["submitQpc"]<=t["seatQpc"] and
            0<int(player["b4BindQpc"])<=int(player["b4BeginQpc"])<=t["b4EndQpc"]<=t["submitQpc"] and
            0<t["writeQpc"]<t["readQpc"]<t["qpc"]<=t["poseEndQpc"] and
            (not t["pairQpc"] or t["pairQpc"]>=t["seatQpc"]), "clock order")
    return ticks


def seat_camera(row, view, vfov):
    require(row["qpc"]==view["qpc"] and row["frame"]==view["coreFrame"] and
            row["model"]=="8070" and row["valid"]==row["unitsPerMetre"]=="1" and
            row["ownerKnown"]==row["xrTime"]=="0" and view["candidateSameFrame"]=="1",
            "unverified or foreign seat")
    cam=[float(row[a+b]) for a in "rufp" for b in "xyz"]+[vfov]
    optics.optics(cam)
    return cam


def comparison_mode(event):
    # Missing or different B8 matrices are never a source of trainer coordinates.
    proof=event["actor_b8"]
    require(all(proof[key]==event[key] for key in ("session","frame","qpc")), "mixed B8 evidence")
    if proof["status"]!="same":
        require(not event["candidates"] and not event["trainer_matrix_verified"] and
                event["matrix_source"] is None and event["held_reason"]==proof["status"],
                "trainer coordinates without B8 equality")
        return "timing_only"
    comp=proof["comparison"]
    require(comp and comp["numeric_equal"] and not comp["different"] and
            event["trainer_matrix_verified"] and event["held_reason"] is None and
            event["matrix_source"]=="1010_equal_to_8070_all_six" and
            set(event["candidates"])=={"b4","b5_slot13"}, "incomplete B8 comparison")
    return "paired_b8"


def current_timing(t, access, shadow, player, seat):
    if t["seatQpc"]>t["writeQpc"]:
        require(access["visits"]=="1" and
                access["rootReadQpc"]==access["pairReadQpc"]==shadow["readyQpc"]=="0" and
                shadow["raw"]=="0","not a missed current pose")
        return "missed_write"
    # A different capture profile. Both offers reached the write after the scene copy.
    # The actual readback must still match the prior seat, checked by audit().
    require(t["endQpc"]<t["seatQpc"]<=int(access["rootReadQpc"])<=
            int(access["pairReadQpc"])==t["pairQpc"]<t["writeQpc"] and
            access["visits"]==access["rootEqual"]==access["pairEqual"]=="1" and
            access["rootReadQpc"]==shadow["readyQpc"] and
            all(access[key]==shadow[field]==player[field] for key,field in
                (("rootGeneration","generation"),("rootTicket","ticket"),("rootSubmit","submission"))) and
            int(shadow["source"])+1==int(player["coreFrame"]) and
            int(shadow["b4EndQpc"])==t["b4EndQpc"] and int(shadow["submitQpc"])==t["submitQpc"] and
            shadow["raw"]==shadow["step"]==shadow["previousRaw"]=="1" and
            int(shadow["flags"]) in (128,192) and
            math.dist([float(shadow["new"+a]) for a in "XYZ"],seat[9:12])<.0001 and
            abs(float(shadow["newYaw"])-turn.yaw(seat))<.0001, "unverified pre-write pose")
    return "offered_after_scene_before_write"


def audit(folder):
    def stamps():
        return {p.name:(s.st_size,s.st_mtime_ns,s.st_ino) for p in folder.iterdir()
                if p.is_file() for s in [p.stat()]}
    before=stamps()
    event=turn.audit(folder)
    mode=comparison_mode(event)
    base=receipt.audit(folder)
    k=event["frame"]
    v=index(folder,"view-timing")
    d=index(folder,"scene-audit")
    r=index(folder,"pose-receipt")
    p=index(folder,"core-actor-timing",actor="8070")
    s=index(folder,"seat-probe","frame")
    w=index(folder,"seat-views")
    access=index(folder,"pose-access")
    shadow=index(folder,"seat-shadow")
    hz=int(v[k]["frequency"])
    require(hz>0 and int(v[k]["qpc"])==event["qpc"],"HUD time")
    # Count only intervals with an observed 8070 draw and a matching final seat.
    clocks={f:compare_clock(f,v[f],row,r[f],p[f]) for f,row in d.items()
            if f in w and row["stage"]=="5" and int(row["beginQpc"]) and r[f]["finalSeatMatch"]=="1"}
    t=clocks[k]
    require(hz==int(r[k]["frequency"]) and int(d[k]["source"])==k-1 and
            t["bindQpc"]<t["b4EndQpc"]<t["beginQpc"] and
            t["pairQpc"]>=t["seatQpc"] and t["qpc"]>=t["pairQpc"],"unverified timing profile")
    original=turn.pose(w[k]["original"],True)
    read=turn.pose(w[k]["readback"],True)
    scene=turn.pose(d[k]["inversePose"])+[read[-1]]
    require(all(int(w[f]["source"])==f-1 and w[f]["sourceQpc"]==s[f-1]["qpc"] and
                w[f]["writeQpc"]==v[f]["writeQpc"]==access[f]["writeQpc"]==shadow[f]["writeQpc"]
                and p[f]["generation"]==p[k]["generation"] and p[f]["ticket"]==p[k]["ticket"]
                and r[f]["finalPairMatch"]=="1" for f in (k-1,k)), "wrong receipt")
    require(p[k-2]["generation"]==p[k]["generation"] and p[k-2]["ticket"]==p[k]["ticket"] and
            int(p[k-2]["submission"])<int(p[k-1]["submission"])<int(p[k]["submission"]) and
            int(v[k-2]["poseEndQpc"])<int(w[k-1]["writeQpc"])<int(v[k-1]["poseEndQpc"])<
            t["bindQpc"]<t["endQpc"]<t["writeQpc"],"not a consecutive early scene")
    seats={f:seat_camera(s[f],v[f],read[-1]) for f in (k-2,k-1,k)}
    require(math.dist(scene,seats[k-2])<.0001 and math.dist(read,seats[k-1])<.0001 and
            math.dist(scene,turn.pose(w[k-1]["readback"],True))<.0001,"pose chain")
    previous=access[k-1]
    early=int(previous["rootReadQpc"])
    require(previous["rootEqual"]=="1" and previous["visits"]=="1" and
            previous["rootGeneration"]==p[k-1]["generation"] and
            previous["rootTicket"]==p[k-1]["ticket"] and
            int(shadow[k-1]["flags"]) in (128,192) and
            int(shadow[k-1]["readyQpc"])==early and previous["rootSubmit"]==p[k-1]["submission"] and
            clocks[k-1]["seatQpc"]<=early<clocks[k-1]["writeQpc"] and shadow[k-1]["raw"]=="1" and
            math.dist([float(shadow[k-1]["new"+a]) for a in "XYZ"],read[9:12])<.0001 and
            abs(float(shadow[k-1]["newYaw"])-turn.yaw(read))<.0001, "prior offer unavailable")
    timing=current_timing(t,access[k],shadow[k],p[k],seats[k])
    report={}
    for name,data in event["candidates"].items():
        point=data["point"]
        effects=components(original,scene,point,event["marker"])
        require(math.dist(effects["native"],data["original_delta_px"])<.001 and
                math.dist(effects["seat_no_jitter"],data["no_lens_shift_delta_px"])<.001 and
                math.dist(optics.add(effects["seat_no_jitter"],event["observed_offset_px"]),
                          data["delta_px"])<.001, "scene mismatch")
        report[name]=dict(point=point, measured_scene_delta_px=data["delta_px"], decomposition=effects,
            previous_native=project(turn.pose(w[k-1]["original"],True),point,event["marker"]),
            prior_offer_or_current_read=project(read,point,event["marker"]))
        key="unavailable_same_frame" if timing=="missed_write" else "current_offer_after_scene"
        report[name][key]=project(seats[k],point,event["marker"])
    require(before==stamps(),"record changed")
    return dict(session=folder.name,frame=k,qpc=event["qpc"],frequency=hz,
        mode=mode,current_timing=timing,actor_b8=event["actor_b8"],
        trainer_matrix_verified=event["trainer_matrix_verified"],held_reason=event["held_reason"],
        matrix_source=event["matrix_source"],marker=event["marker"] if report else None,
        vfov_deg=math.degrees(read[-1]),lens_offset_px=event["observed_offset_px"],
        scene_matching_seat_frame=k-2,read_matching_seat_frame=k-1,scene_yaw=turn.yaw(scene),read_yaw=turn.yaw(read),
        same_frame_yaw=turn.yaw(seats[k]),next_present_ms=event["next_after_ms"],
        clocks=t,relative_to_write_ms={key:1000*(value-t["writeQpc"])/hz for key,value in t.items()},
        prior_root_lead_ms=1000*(clocks[k-1]["writeQpc"]-early)/hz,
        prior_pose_to_scene_bind_ms=1000*(t["bindQpc"]-clocks[k-1]["poseEndQpc"])/hz,
        prior_shadow_flags=int(shadow[k-1]["flags"]),intervals=len(clocks),write_rows=len(w),
        b4_end_before_bind=sum(c["b4EndQpc"]<c["bindQpc"] for c in clocks.values()),
        b4_to_b8_copy_us=1e6*(t["beginQpc"]-t["b4EndQpc"])/hz,
        read_to_next_b8_copy_ms=1000*(int(d[k+1]["beginQpc"])-t["readQpc"])/hz,
        b4_end_before_b8_copy=sum(c["b4EndQpc"]<c["beginQpc"] for c in clocks.values()),
        seat_before_b8_copy=sum(c["seatQpc"]<c["beginQpc"] for c in clocks.values()),
        seat_before_write=sum(c["seatQpc"]<c["writeQpc"] for c in clocks.values()),
        b8_before_write=sum(c["endQpc"]<c["writeQpc"] for c in clocks.values()),
        all_trial_frames=base["frames"],all_trial_clean=base["native_clean"],
        candidates=report,unmatched_writes=event["camera_conflicts"],
        same_submission=event["same_submission"],hud_build_time_known=False,scene_camera_proven=False,
        game_camera_build_time_known=False,owner_known=False,target_verified=False,
        projection_authorized=False,live_publish=False)


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folders",nargs="+",type=Path)
    args=cli.parse_args()
    try:
        reports=[audit(p) for p in args.folders]
        require(len({r["session"] for r in reports})==len(reports),"duplicate capture")
        print(json.dumps(reports,indent=2,allow_nan=False))
    except (KeyError,ValueError,OSError,IndexError,csv.Error,StopIteration) as e:
        cli.error(str(e))

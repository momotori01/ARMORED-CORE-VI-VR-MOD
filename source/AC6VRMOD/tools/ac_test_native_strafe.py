"""Closed, offline native-camera OPERATION evidence only. No game or input control."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_marker_alignment as geometry
import ac_test_seat_hud as hud
import ac_test_view_evidence as evidence
import ac_test_view_span as span
import ac_test_vp_residuals as vp
from ac_test_actor_branches import require

MODE="AC TEST native strafe observe-only armMs=5900 cameraWrite=0"
PULSE=(r"AC TEST strafe trial elapsed=(\d+) consumed=(-?\d+) pads=(-?\d+) "
       r"eligible=(\d+) valid=(\d+) spawn=(\d+)$")
NATIVE=(r"AC TEST native strafe frame=(\d+) elapsed=(\d+) source=(\d+) checked=(\d+) "
        r"pair=(\d+) sample=(\d+) ready=(\d+) mask=(-?\d+)$")


def number(text,pattern):
    return tuple(map(int,hud.one(text,"AC TEST "+pattern+"$","native "+pattern.split()[0])))


def mode(text):
    require(text.count(MODE)==1 and text.count("AC TEST OPERATION route, reviewed keyboard steps only")==1
            and text.count("AC TEST seat HUD requested ")==1 and
            "AC TEST seat HUD requested armMs=5900" in text and
            not re.search(r"AC TEST (?:moving seat|static seat|mount comparison|seat HUD turn) ",text),
            "not an isolated native-camera trial")
    require(text.count("AC TEST OPERATION recording stopped, camera=1 ")==1 and
            len(re.findall(r"Inspection closed after \d+ images$",text,re.M))==1,
            "recording not closed")
    pulses=[tuple(map(int,t)) for t in re.findall(PULSE,text,re.M)]
    require(pulses and pulses[0][1]==0 and len(pulses)==text.count("AC TEST strafe trial elapsed=")
            and all(x[0]<=y[0] for x,y in zip(pulses,pulses[1:])),"invalid strafe log")
    masks=[row[1] for row in pulses]
    stopped=masks[-1]==-1
    sequence=masks[:-1] if stopped else masks
    require(sequence==[0,1,3,7,15][:len(sequence)],"unexpected pulse order")
    return pulses,stopped


def step(a,b):
    def xyz(r,k):
        return tuple(float(r[k+i]) for i in "xyz")
    fa,fb=xyz(a,"f"),xyz(b,"f")
    require(all(abs(math.hypot(*v)-1)<.001 for v in (fa,fb)),"invalid forward vector")
    p=math.dist(xyz(a,"p"),xyz(b,"p"))
    require(math.isfinite(p),"invalid position")
    f=math.dist(fa,fb)
    return dict(forward_step=f,angle_deg=math.degrees(2*math.asin(min(1.,f*.5))),
                position_step=p,over_forward_limit=f>1.300001,
                over_position_limit=p>2.000001,near_boundary=abs(f-1.3)<=1.e-6)


def stop_reason(folder,pulse,cams):
    ms,_,pads,eligible,valid,_=pulse
    out=dict(elapsed=ms,pads=pads,eligible=eligible,valid=valid,exclusive_cause_proven=False)
    boot=folder/"boot.log"
    if boot.is_file():
        out["denials"]=re.findall(r"Garage strafe denied reason=([\w-]+) check=(\w+)",boot.read_text("utf8",errors="replace"))
    hits=[k for k,c in cams.items() if int(c["ms"])==ms]
    if len(hits)!=1:
        return dict(out,reason="no unique stop frame")
    k=hits[0]
    out["frame"]=k
    try:
        native_camera(cams[k])
        out["native_pose_at_denial"]=cams[k]["valid"]==cams[k]["reads"]==cams[k]["writes"]=="1"
    except (ValueError,KeyError):
        out["native_pose_at_denial"]=False
    seats=vp.scene.movement.indexed(hud.read_rows(folder/"seat-probe.tsv"),"frame")
    if not all(i in seats and i in cams and seats[i]["model"]=="8070" and
               seats[i]["valid"]=="1" and seats[i]["qpc"]==cams[i]["qpc"] for i in (k-1,k)):
        return dict(out,reason="missing same-frame 8070 evidence")
    dt=ms-int(cams[k-1]["ms"])
    out.update(step(seats[k-1],seats[k]),dt_ms=dt)
    if (k-2 in seats and k-2 in cams and seats[k-2]["valid"]=="1" and seats[k-2]["model"]=="8070"
            and seats[k-2]["qpc"]==cams[k-2]["qpc"]):
        out["preceding_step"]=dict(frame=k-1,**step(seats[k-2],seats[k-1]))
    if pads!=0 or not eligible:
        why="eligibility/pad gate"
    elif not 0<=dt<=100:
        why="frame time outside 100 ms"
    elif out["over_forward_limit"] and not valid:
        why="forward-step exceeds 1.3 at denial"
    elif out["over_position_limit"] and not valid:
        why="position-step exceeds 2 at denial"
    elif out.get("preceding_step",{}).get("over_forward_limit"):
        why="forward-step exceeded 1.3 only in preceding interval; denial cause unproven"
    else:
        why="gate closed; exact cause not recorded"
    return dict(out,reason=why)


def timeline(text,pulses):
    origin,_,duration=number(text,r"OPERATION combat window frame=(\d+) ms=(\d+) duration=(\d+)")
    learned,q0=number(text,r"seat HUD qualified core=(\d+) qpc=(\d+)")
    arm,start,prior=number(text,r"seat HUD armed core=(\d+) elapsed=(\d+) qualified=(\d+)")
    k,ms,source,qpc,ok=number(text,r"seat HUD sample core=(\d+) elapsed=(\d+) source=(\d+) qpc=(\d+) accepted=(\d+)")
    require(0<origin<learned==prior<arm==k-1 and 0<q0<qpc and source==0 and ok==1 and
            5900<=start<=6000 and start<=ms<=start+100 and ms<duration,"native HUD time or source")
    require(hud.raw_stamp(text)==dict(core=k,qpc=qpc,slot=61),"dual HUD mismatch")
    data=[tuple(map(int,r)) for r in re.findall(NATIVE,text,re.M)]
    require(len(data)==text.count("AC TEST native strafe frame=") and
            all(r[2]==0 for r in data),"seat source in native window")
    pair=[]
    for frame,t in ((arm,start),(k,ms)):
        hits=[r for r in data if r[0]==frame]
        require(len(hits)==1,"missing or repeated native receipt")
        _,elapsed,_,checked,both,sample,ready,mask=hits[0]
        require(t==elapsed and checked==frame-1 and both==ready==1 and sample>0 and mask==3,
                "unconfirmed native read or pair")
        pair.append(sample)
    require(pair[0]+1==pair[1],"sample gap")
    armed=[p for p in pulses if p[0]<=ms]
    require([p[1] for p in armed]==[0,1,3] and armed[-1][0]<=start and
            all(p[2]==0 and p[3]==p[4]==1 for p in armed[1:]),"unconfirmed automated motion")
    return dict(origin=origin,learned=learned,learned_qpc=q0,armed=arm,arm_ms=start,
                core=k,qpc=qpc,sample_ms=ms,gap_from_learning=k-learned,samples=pair)


def native_camera(row):
    v=[float(row[x]) for x in span.CAM]
    evidence.valid_pose(v)
    require(abs(v[9])<=28 and abs(v[10]-12.8)<.15 and abs(v[11]-27.173)<1 and
            math.dist(v[:3],(-1,0,0))<.01 and math.dist(v[6:9],(0,-.0174524,-.999848))<.01 and
            abs(v[-1]-.7853982)<.001,"not a native ground camera")
    return v


def pair_checks(t,cams,seats,actors):
    result=[]
    identities={}
    for f,sample in zip((t["armed"],t["core"]),t["samples"],strict=True):
        c,prior=cams[f],cams[f-1]
        q=int(c["qpc"])
        p=native_camera(c)
        seat=seats[f]
        require(seat["qpc"]==c["qpc"] and seat["valid"]=="1" and seat["model"]=="8070" and
                seat["ownerKnown"]==seat["xrTime"]=="0" and abs(p[9]-float(seat["px"]))<2 and
                abs(float(seat["py"])-7.260576)<.035 and abs(float(seat["pz"])-.323)<1,
                "seat candidate/clock mismatch")
        group=[r for r in actors if int(r["coreFrame"])==f]
        require(len(group)==2,"two draw receipts required")
        proof={}
        for model,lod in (("8070","full"),("1010","medium")):
            r=geometry.single([a for a in group if a["model"]==model],model)
            g,ticket,serial=(int(r[k]) for k in ("generation","ticket","submission"))
            require(min(g,ticket,serial)>0 and r["lod"]==lod and int(r["sample"])==sample
                    and r["valid"]==r["paired"]==r["b5Candidate"]=="1" and
                    int(prior["qpc"])<min(int(r["b4BindQpc"]),int(r["b5BindQpc"]))<=int(r["submitQpc"])<=q,
                    "stale or invalid actor")
            if model in identities:
                old=identities[model]
                require((g,ticket)==old[:2] and serial>old[2],"actor changed")
            identities[model]=(g,ticket,serial)
            proof[model]=dict(generation=g,ticket=ticket,submission=serial,submit_qpc=int(r["submitQpc"]))
        result.append(dict(frame=f,sample=sample,qpc=q,camera=p,actors=proof))
    return result


def bind_reference(item,witnesses,older,trainer):
    """Associate one native IV with nearby measured reads. Never choose a target or shift the marker."""
    a,b=witnesses
    c=item["clocks"]
    v=item["camera"]
    k=b["frame"]
    require(k==c["coreFrame"]==v["frame"] and k-1==a["frame"]==item["previous_frame"]
            and a["sample"]+1==b["sample"] and c["qpc"]==b["qpc"] and
            not c["source"] and not v["source"] and v["paired"] and
            v["read_sequence"]=="before_write" and v["view_reciprocal"] and not v["rotation_only"],
            "no consecutive native view receipts")
    require(0<older["qpc"]<a["qpc"]<c["bindQpc"]<=c["beginQpc"]<=c["endQpc"]<
            c["writeQpc"]<c["readQpc"]<b["qpc"] and older["frame"]==k-2 and
            c["endQpc"]<=c["submitQpc"]<=b["qpc"],"noncausal native view")
    player=b["actors"]["8070"]
    other=b["actors"]["1010"]
    require(all(player[x]==c[x] for x in ("generation","ticket","submission"))
            and player["submit_qpc"]==c["submitQpc"] and trainer["sample"]==b["sample"]
            and all(other[x]==trainer[x] and player[x]!=other[x] for x in ("generation","ticket"))
            and trainer["branch"] in ("same-references","other-unresolved"),
            "wrong draw actor or trainer reference")
    # Recompute from the checked binary inverse. F-2 is a negative control for a
    # repeated pose. A stationary camera cannot fix a frame of origin by value.
    iv=item["matrices"]["IV"]
    require(len(iv)==16 and all(math.isfinite(x) for x in iv),"invalid native IV")
    inv=[iv[i:i+3] for i in (12,0,4,8)]
    errors={}
    matches=[]
    for name,r in (("older",older),("previous",a),("readback",b)):
        pos,axis=vp.scene.movement.compare(inv,[r["camera"][i:i+3] for i in (9,0,3,6)])
        errors[name]=dict(frame=r["frame"],qpc=r["qpc"],position_mm=pos*1000,axis=axis)
        if pos<=.001 and axis<=.0001:matches.append(name)
    require([x for x in matches if x!="older"]==v["matches"],"binary and camera evidence disagree")
    return dict(status="unique_previous" if matches==["previous"] else "not_unique_previous",
                frame=k,matches=matches,errors=errors,draw=c,actors=b["actors"],
                trainer_branch=trainer["branch"],clean=v["native_clean"],
                marker_time_proven=False,target_identity_verified=False,projection_authorized=False)


def draw_reference(folder,k,cams,proof=None,witnesses=None):
    """A stopped trial has no HUD witness. Its comparison remains explicitly diagnostic."""
    if proof is None:proof=vp.audit(folder,k)
    require(proof["status"]=="diagnostic_only","missing VP recording")
    item=proof["frame"]
    if witnesses is None:
        records=list(vp.scene.timing.read(folder/"core-actor-timing.tsv",vp.scene.timing.ACTOR))
        seats=vp.scene.movement.indexed(hud.read_rows(folder/"seat-probe.tsv"),"frame")
        samples=[int(geometry.single([r for r in records if int(r["coreFrame"])==i and
                                     r["model"]=="8070"],"native actor")["sample"]) for i in (k-1,k)]
        witnesses=pair_checks(dict(armed=k-1,core=k,samples=samples),cams,seats,records)
    require(witnesses[1]["frame"]==k,"missing native witness")
    earlier=cams[k-2]
    require(earlier["valid"]==earlier["reads"]==earlier["writes"]=="1","missing older read")
    older=dict(frame=k-2,qpc=int(earlier["qpc"]),camera=native_camera(earlier))
    _,_,trainer=geometry.actors(folder,k,witnesses[1]["qpc"],item["clocks"]["frequency"])
    return bind_reference(item,witnesses,older,trainer)


def inspect(folder):
    folder=Path(folder)
    def stamps():
        return {f.name:(s.st_size,s.st_mtime_ns) for f in folder.iterdir() if f.is_file()
                and f.suffix.lower() in (".log",".tsv",".bin",".ac6hud",".ac6layer",".txt")
                for s in (f.stat(),)}
    before=stamps()
    text=hud.read_log(folder/"AC6VR.log",folder)
    pulses,stopped=mode(text)
    cams=vp.scene.movement.indexed(vp.scene.timing.read(folder/"manual-camera.tsv",vp.scene.timing.CAMERA),"coreFrame")
    out=dict(session=folder.name,native_capture_verified=False,seat_capture_verified=False,
             automated_trial=True,human_input_proven=False,tracking_proven=False,owner_proven=False,
             projection_authorized=False,live_publish=False,eligible_for_projection=False,
             no_seat_writes_verified=False,stopped=stopped)
    if stopped:
        out["stop"]=stop_reason(folder,pulses[-1],cams)
    try:
        require(not list(vp.scene.timing.read(folder/"seat-views.tsv",evidence.FIELDS)),"nonempty seat evidence")
        require(not any(int(r["source"]) for r in vp.scene.timing.read(folder/"scene-audit.tsv",vp.scene.FIELDS)),
                "scene contains seat write")
        require("AC TEST seat views incomplete" not in text and
                "AC TEST seat views flush failed" not in text,"incomplete receipt log")
        out["seat_receipt_rows"]=0
        out["scene_calibration_sources"]=0
        if stopped and "AC TEST seat HUD sample " not in text:
            raise ValueError("stopped before native HUD sample")
        t=timeline(text,pulses)
        hud.camera(folder,t)
        raw=hud.audit(folder)
        require(raw.get("raw_verified") and not raw.get("verified") and
                raw.get("raw_only")==dict(core=t["core"],qpc=t["qpc"],slot=61) and
                raw.get("profile") and set(raw["errors"])<= {"timeline"},"unverified native HUD")
        proof=vp.audit(folder,t["core"])
        item=proof["frame"]
        require(proof["status"]=="diagnostic_only" and item.get("matrices") and
                item["camera"]["paired"] and item["clocks"]["qpc"]==t["qpc"] and
                item["clocks"]["source"]==0,"missing or stale b8")
        actors=list(vp.scene.timing.read(folder/"core-actor-timing.tsv",vp.scene.timing.ACTOR))
        seats=vp.scene.movement.indexed(hud.read_rows(folder/"seat-probe.tsv"),"frame")
        witnesses=pair_checks(t,cams,seats,actors)
        _,_,actor=geometry.actors(folder,t["core"],t["qpc"],item["clocks"]["frequency"])
        require(actor["sample"]==t["samples"][-1],"trainer sample mismatch")
        out.update(native_capture_verified=True,no_seat_writes_verified=True,
                   marker=raw["profile"]["center"],pixels=raw["layer_pixels"],
                   timeline=t,witnesses=witnesses,b8=item["camera"],status="automatic_native_capture")
    except (OSError,KeyError,ValueError,TypeError,IndexError,ArithmeticError,csv.Error,struct.error) as exc:
        out.update(status="stopped_without_confirmation" if stopped else "unverified",reason=str(exc))
    # A verified HUD alone does not prove the age of the drawn camera. Keep
    # this independent result even when motion was denied before any HUD sample.
    capture=out["native_capture_verified"]
    k=out["timeline"]["core"] if capture else out.get("stop",{}).get("frame")
    if k is not None and out.get("seat_receipt_rows")==0:
        try:
            ref=(draw_reference(folder,k,cams,proof,witnesses) if capture else
                 draw_reference(folder,k,cams))
        except (OSError,KeyError,ValueError,TypeError,IndexError,ArithmeticError,csv.Error,struct.error) as exc:
            ref=dict(status="unverified",reason=str(exc))
        out["draw_reference"]=dict(ref,event="native_hud" if capture else "denial_without_verified_hud")
    require(stamps()==before,"changing capture")
    return out


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    try:
        report=inspect(cli.parse_args().folder)
        print(json.dumps(report,indent=2,allow_nan=False))
        sys.exit(0 if report["native_capture_verified"] else 2)
    except (OSError,KeyError,TypeError,IndexError,ValueError,ArithmeticError,csv.Error,struct.error) as exc:
        cli.error(str(exc))

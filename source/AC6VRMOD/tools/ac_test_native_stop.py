"""Read-only AC TEST. An unmatched CPU pass list can never attest pixels, input or tracking."""
import argparse
import json
import math
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_native_strafe as n
import ac_test_hud_draws as draws
from ac_test_actor_branches import require


def unmatched(meta, rows, frame, qpc):
    # Slot 61 with matched=0 is deliberately rejected by the ordinary dual-plane check.
    require((meta["coreFrame"], meta["qpc"], meta["present"], meta["matched"],
             meta["dropped"], meta["rows"]) == (frame, qpc, 61, 0, 0, len(rows))
            and 0 < len(rows) <= 1024 and meta["back"] > 0, "wrong pass stamp")
    targets = {}
    prior = 0, 0
    for i, r in enumerate(rows):
        key = int(r["list"]), int(r["ordinal"])
        require(min(key)>0 and key>prior and int(r["rt"])>0 and
                int(r["back"])==int(int(r["rt"])==meta["back"]), "draw order/target")
        prior = key
        targets.setdefault(r["rt"], []).append((i,r))

    def one(rt, fmt, before):
        group = targets.get(rt, [])
        require(len(group)==1, "multiple producers")
        i, r = group[0]
        require(i < before and r["kind"]=="draw" and r["rtCount"]=="1" and
                (r["fmt"],r["w"],r["h"])==(fmt,"1920","1080"), "producer mismatch")
        return i,r

    last, final = one(str(meta["back"]), "24", len(rows))
    require(final["ps"]=="GXSimple_BlendUI_SDR2SDR_F.ppo.pdb", "missing UI blend")
    post, ui = one(draws.source(final, 1, 28), "28", last)
    _, scene = one(draws.source(final, 0, 24), "24", last)
    target = draws.source(ui, 0, 28)
    group = targets.get(target, [])
    require(scene["ps"]=="ToneMap_PostOETFPS.ppo.pdb" and
            len({target,scene["rt"],ui["rt"],final["rt"]})==4 and group and group[-1][0]<post,
            "missing HUD chain")
    shape = [draws.shape(r) for _,r in group]
    require(len({r["list"] for _,r in group})==1 and len(shape)==130 and
            shape[93:97]==draws.PROFILE[93:97], "unexpected trainer HUD")
    return dict(rows=len(rows), ui_writers=len(group), matched=False, core=frame, present_qpc=qpc)


def inspect(folder):
    def stamps():
        return {p.name:(s.st_size,s.st_mtime_ns,s.st_ino) for p in folder.iterdir()
                if p.is_file() for s in (p.stat(),)}
    before=stamps()
    text=n.hud.read_log(folder/"AC6VR.log",folder)
    pulses,stopped=n.mode(text)
    old=n.inspect(folder)
    require(stopped and [p[1] for p in pulses]==[0,1,-1] and pulses[1][2:5]==(0,1,1) and
            pulses[-1][2:5]==(0,1,0) and 5000<=pulses[-1][0]<5600 and
            old.get("seat_receipt_rows")==old.get("scene_calibration_sources")==0 and
            old["reason"]=="stopped before native HUD sample" and
            not any((folder/name).exists() for name in ("display.ac6hud","reticle.ac6layer")) and
            not any(x in text for x in ("AC TEST seat HUD armed ","AC TEST native stopped passes rejected",
                                         "AC TEST native strafe frame=")), "not an isolated early stop")
    stop=old["stop"]
    require(stop.get("native_pose_at_denial") and stop.get("over_forward_limit") and
            not stop.get("over_position_limit") and 0<stop["dt_ms"]<=100 and
            stop["denials"]==[("motion-gate","trial")], "ambiguous rejection")
    k=stop["frame"]
    timing=n.vp.scene.timing
    index=n.vp.scene.movement.indexed
    cams=index(timing.read(folder/"manual-camera.tsv",timing.CAMERA),"coreFrame")
    seats=index(n.hud.read_rows(folder/"seat-probe.tsv"),"frame")
    rows=list(timing.read(folder/"core-actor-timing.tsv",timing.ACTOR))
    arm=next(f for f in cams if int(cams[f]["ms"])>=5900)
    sample=arm+1
    require(k<arm and int(cams[sample]["ms"])<=6000, "late or missing sample")
    samples={int(r["coreFrame"]):int(r["sample"]) for r in rows if r["model"]=="8070"}
    trail=[]
    for f in range(k,sample+1):
        prior,c=cams[f-1],cams[f]
        require(c["valid"]==c["reads"]==c["writes"]=="1" and
                0<int(c["ms"])-int(prior["ms"])<=100 and samples[f]==samples[f-1]+1,
                "discontinuous camera or actor")
        a,b=n.pair_checks(dict(armed=f-1,core=f,samples=[samples[f-1],samples[f]]),cams,seats,rows)
        threshold=.4 if int(c["ms"])>=5600 else -.1
        require(min(float(c["px"]),float(seats[f]["px"]))>=threshold and
                abs(float(seats[f]["uy"])-1)<.001, "unexpected ground movement")
        if f>k:
            step=n.step(seats[f-1],seats[f])
            require(step["forward_step"]<=1.3 and step["position_step"]<=2, "second turn")
        trail.append(b)
    proof=n.vp.audit(folder,sample)["frame"]
    hz=proof["clocks"]["frequency"]
    require(proof["clocks"]["qpc"]==trail[-1]["qpc"] and proof["clocks"]["source"]==0 and
            proof["camera"]["paired"] and proof["matrices"], "wrong camera interval")
    _,_,actor=n.geometry.actors(folder,sample,trail[-1]["qpc"],hz)
    require(actor["sample"]==samples[sample],"trainer sample")
    boot=(folder/"boot.log").read_text("utf8")
    steps=re.findall(r"Garage strafe qpc phase=1 direction=-1 begin=(\d+) end=(\d+) neutral=(\d+) hz=(\d+)$",boot,re.M)
    require(len(steps)==boot.count("Garage strafe qpc ")==1,"ambiguous pulse")
    start,end,neutral,rate=map(int,steps[0])
    require(0<start<=end<neutral<=trail[0]["qpc"]<=start+hz//2 and rate==hz,"pulse clocks")
    out=dict(session=folder.name,stop=stop,frames_checked=len(trail),window=trail[-2:],
             ms=[int(cams[f]["ms"]) for f in (arm,sample)],b8=proof["camera"],
             status="historical_replay_only",native_capture_verified=False,seat_capture_verified=False,
             diagnostic_timing_verified=False,owner_proven=False,tracking_proven=False,
             human_input_proven=False,projection_authorized=False,live_publish=False)
    if "AC TEST native rejection " in text:
        require(text.count("AC TEST native rejection ")==1 and
                text.count("AC TEST native stopped passes ")==2,"non-unique evidence")
        rejection=n.hud.one(text,r"AC TEST native rejection core=(\d+) elapsed=(\d+) qpc=(\d+) prior=(\d+) dtMs=(\d+) reason=forward-step only=1 position=([0-9.]+) forward=([0-9.]+) checked=(\d+) mask=1 denied=1 watch=1$","rejection")
        require(tuple(map(int,rejection[:5]))==(k,stop["elapsed"],trail[0]["qpc"],k-1,stop["dt_ms"])
                and int(rejection[-1])==k-1 and all(math.isclose(float(a),stop[b],abs_tol=1.e-5)
                  for a,b in zip(rejection[5:7],("position_step","forward_step"))),"wrong rejection")
        for name,f in (("begin",arm),("finish",sample)):
            stamp=n.number(text,"native stopped passes stage="+name+
                r" core=(\d+) elapsed=(\d+) qpc=(\d+) sample=(\d+) clean=1 matched=0")
            require(stamp==(f,int(cams[f]["ms"]),int(cams[f]["qpc"]),samples[f]),"wrong pass clock")
        meta,data=draws.load(folder/f"hud-passes-{sample}.tsv")
        out["hud"]=unmatched(meta,data,sample,trail[-1]["qpc"])
        out.update(status="stopped_cpu_pass_timing_only",diagnostic_timing_verified=True)
    require(before==stamps(),"changing record")
    return out


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    try:
        answer=inspect(args.folder)
        print(json.dumps(answer,indent=2,allow_nan=False))
        sys.exit(0 if answer["diagnostic_timing_verified"] else 1)
    except (ValueError,KeyError,IndexError,OSError,StopIteration) as e:
        parser.error(str(e))

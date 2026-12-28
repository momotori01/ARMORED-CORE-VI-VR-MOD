"""Read-only AC TEST OPERATION seat HUD audit. Python 3.10+, no external packages.

Use --log explicitly while the session log has not yet been archived. No
output pixels, screenshots, inferred target positions or removal permission.
A nonzero exit means the full chain was not verified; inspect the JSON stages.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import runpy
import struct

LAYER = runpy.run_path(str(Path(__file__).with_name("ac_test_reticle_layer.py")))
DISTANCE = runpy.run_path(str(Path(__file__).with_name("ac_test_distance_probe.py")))
RET = LAYER["RET"]
HUD = RET["HUD"]
require = RET["require"]
ERRORS = (OSError, ValueError, TypeError, KeyError, IndexError, csv.Error, struct.error, OverflowError)
LIMIT = 32 * 1024 * 1024


def one(text, pattern, label):
    hits = re.findall(pattern, text, re.M)
    require(len(hits) == 1, f"{label}: expected one, found {len(hits)}")
    return hits[0]


def events(text):
    prefixes = ("seat HUD ", "HUD ", "matched dual HUD ", "display:", "layer ", "reticle ", "distance probe ",
                "readback failed", "OPERATION ", "graphics retired")
    return [line.split("AC TEST ", 1)[1] for line in text.splitlines()
            if "AC TEST " in line and line.split("AC TEST ", 1)[1].startswith(prefixes)][-64:]


def read_log(path, folder):
    require(path.stat().st_size <= LIMIT, "oversize log")
    text = path.read_text(encoding="utf-8-sig", errors="replace")
    require(re.findall(r"AC TEST directory created: (\S+)", text) == [folder.name],
            "missing, duplicate or unrelated session")
    return text


def inventory(folder):
    result={}
    for f in folder.iterdir():
        if not f.name.startswith(("hud-passes-","hud-eligibility-","display.","reticle.","distance.")) or not f.is_file():
            continue
        info=result[f.name]={"bytes":f.stat().st_size}
        if f.name in ("display.ac6hud","display.partial","reticle.ac6layer"):
            sparse=f.name=="reticle.ac6layer"
            fmt=LAYER["HEADER"] if sparse else RET["HEADER"]
            with f.open("rb") as stream:
                data=stream.read(fmt.size)
            if len(data)==fmt.size:
                a=fmt.unpack(data)
                info.update(core=a[1 if sparse else 4],qpc=a[4 if sparse else 8],
                            magic=a[0].decode("ascii","replace"))
                if not sparse:
                    info.update(slot=a[5],complete_rows=(info["bytes"]-fmt.size)//7680)
        elif f.name=="distance.ac6probe":
            fmt=DISTANCE["HEADER"]
            with f.open("rb") as stream:
                data=stream.read(fmt.size)
            if len(data)==fmt.size:
                a=fmt.unpack(data)
                info.update(core=a[1],slot=a[2],qpc=a[8],magic=a[0].decode("ascii","replace"))
        elif f.suffix==".tsv":
            with f.open("rb") as stream:
                info["metadata"]=stream.readline(512).decode("ascii","replace").strip()
    return result


def distance_mode(text,files):
    return ("distance.ac6probe" in files or "AC TEST HUD distance " in text or
            "AC TEST distance probe " in text)


def reason(text,files):
    # Report the last observed gate, not a speculation about why a gate failed.
    if "AC TEST seat HUD option ignored" in text:return "invalid-option-or-mode"
    if "AC TEST seat HUD requested " not in text:return "no-seat-request"
    if "AC TEST OPERATION combat window " not in text:return "no-combat-window"
    if "AC TEST display: seat qualification failed" in text:return "qualification-rejected"
    if "AC TEST seat HUD qualified " not in text:return "qualification-not-observed"
    if "AC TEST seat HUD prepare failed " in text:return "delta-prepare-failed"
    if "AC TEST seat HUD not armed " in text:return "arm-gate-rejected"
    if "AC TEST seat HUD armed " not in text:return "arm-not-observed"
    if "AC TEST seat HUD sample " not in text:return "sample-not-observed"
    if re.search(r"AC TEST seat HUD sample .* accepted=0",text):
        return "readback-failed" if "AC TEST readback failed " in text else "sample-rejected"
    if "display.ac6hud" not in files:
        return "partial-dual" if "display.partial" in files else "dual-not-published"
    if "AC TEST HUD delta rejected" in text:return "delta-rejected"
    if "AC TEST reticle layer rejected" in text:return "layer-rejected"
    if "AC TEST layer file " in text:return "layer-file-error"
    if distance_mode(text,files):
        if "reticle.ac6layer" in files or re.search(r"AC TEST (?:HUD group|reticle layer|layer blend) ",text):
            return "mixed-hud-modes"
        if "distance.ac6probe" not in files:return "distance-not-published"
        return "files-present"
    if "reticle.ac6layer" not in files:return "layer-not-published"
    return "files-present"


def timeline(text):
    def fields(expr, tag):
        match = one(text, rf"AC TEST seat HUD {expr}$", tag)
        return tuple(map(int, match if isinstance(match, tuple) else (match,)))
    request=one(text,r"AC TEST seat HUD requested ([^\r\n]+)$","request")
    turn=request=="trigger=first-turn yawDeg=5"
    ms=None if turn else fields(r"requested armMs=(\d+)", "request")[0]
    origin,clock,duration=map(int,one(text,r"AC TEST OPERATION combat window frame=(\d+) ms=(\d+) duration=(\d+)$",
                                      "combat window"))
    learned, q0 = fields(r"qualified core=(\d+) qpc=(\d+)", "qualification")
    arm, start, prior = fields(r"armed core=(\d+) elapsed=(\d+) qualified=(\d+)", "arm")
    core, elapsed, source, qpc, ok = fields(
        r"sample core=(\d+) elapsed=(\d+) source=(\d+) qpc=(\d+) accepted=(\d+)", "sample")
    require(ok == 1, "sample rejected")
    require((4000 <= start <= 8899 if turn else 4000 <= ms <= 8899 and ms <= start <= ms+100)
            and start <= elapsed < 9000
            and elapsed-start <= 100, "seat time gate mismatch")
    require(0 < origin < learned == prior < arm == source == core-1 and 0 < q0 < qpc and
            clock>0 and elapsed<duration, "seat source or clock mismatch")
    require(re.findall(r"AC TEST matched dual HUD core=(\d+) present=(\d+) qpc=(\d+)",text)
            == [(str(core), "61", str(qpc))], "dual publication mismatch")
    for f,t in ((arm,start),(core,elapsed)):
        one(text, rf"AC TEST (?:static|moving) seat frame={f} elapsed={t} from={f-1} next=1 readAtSeat=1$",
            f"seat confirmation F{f}")
    extra={}
    if turn:
        witnesses=[]
        require(text.count("AC TEST seat HUD turn reason=")==2,"unexpected turn attempts")
        for why,f,tm in (("first-turn",arm,start),("confirmed",core,elapsed)):
            clock,sample,player,trainer=fields(
                rf"turn reason={why} core={f} qpc=(\d+) elapsed={tm} source={f-1} pairFrame={f} "
                r"sample=(\d+) player=(\d+) trainer=(\d+)",why)
            require(min(clock,sample,player,trainer)>0 and
                    f"AC TEST moving seat frame={f} " in text,"missing moving pair")
            witnesses.append([clock,sample,player,trainer])
        a,b=witnesses
        require(q0<a[0]<b[0]==qpc and b[1]==a[1]+1 and b[2]>a[2] and b[3]>a[3],"turn clocks")
        extra=dict(trigger="first-turn",turn=witnesses)
    else:
        require("AC TEST seat HUD turn reason=" not in text,"mixed timed and turn gates")
    return dict(**extra,request_ms=ms, origin=origin, learned=learned, learned_qpc=q0, armed=arm, arm_ms=start, core=core,
                sample_ms=elapsed, qpc=qpc, slot=61, gap_from_learning=core-learned)


def read_rows(path):
    require(path.stat().st_size <= LIMIT, "oversize table")
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f, delimiter="\t", strict=True)


def camera(folder, t):
    if "learned" not in t:
        rows=[r for r in read_rows(folder/"manual-camera.tsv") if int(r["coreFrame"])==t["core"]]
        require(len(rows)==1 and int(rows[0]["qpc"])==t["qpc"] and
                rows[0]["valid"]==rows[0]["reads"]==rows[0]["writes"]=="1","camera not paired")
        return rows[0]
    rows = [r for r in read_rows(folder/"manual-camera.tsv")
            if t["learned"] <= int(r["coreFrame"]) <= t["core"]]
    require(len(rows) == t["gap_from_learning"]+1 and len(rows)>=3, "missing camera interval")
    last_qpc = 0
    for i,r in enumerate(rows):
        require(int(r["coreFrame"]) == t["learned"]+i == int(r["frame"])+t["origin"] and int(r["qpc"])>last_qpc,
                "non-contiguous camera interval")
        last_qpc=int(r["qpc"])
    for r in (rows[0], rows[-2], rows[-1]):
        require(r["reads"] == r["writes"] == r["valid"] == "1", "invalid camera")
    require(int(rows[0]["qpc"]) == t["learned_qpc"] and last_qpc == t["qpc"]
            and int(rows[-2]["ms"]) == t["arm_ms"] and int(rows[-1]["ms"]) == t["sample_ms"],
            "camera clock mismatch")
    return rows[-1]


def turn_join(folder,t,issued):
    frames=[t["armed"],t["core"]]
    timings=[r for r in read_rows(folder/"core-actor-timing.tsv") if int(r["coreFrame"]) in frames]
    cameras=[r for r in read_rows(folder/"manual-camera.tsv") if frames[0]-1<=int(r["coreFrame"])<=frames[1]]
    require(len(timings)==4 and [int(c["coreFrame"]) for c in cameras]==[frames[0]-1,*frames],"turn evidence count")
    identities={}
    for i,(f,proof) in enumerate(zip(frames,t["turn"])):
        clock,sample,player,trainer=proof
        prior=int(cameras[i]["qpc"])
        require(0<prior<clock==int(cameras[i+1]["qpc"]) and cameras[i+1]["valid"]=="1","turn camera clock")
        for model,lod,serial in (("8070","full",player),("1010","medium",trainer)):
            matches=[r for r in timings if r["model"]==model and int(r["coreFrame"])==f]
            require(len(matches)==1,"missing unique actor")
            r=matches[0]
            key=int(r["generation"]),int(r["ticket"])
            require(min(key)>0 and identities.setdefault(model,key)==key and r["lod"]==lod and
                    int(r["sample"])==sample and int(r["submission"])==serial and
                    r["valid"]==r["paired"]==r["b5Candidate"]=="1" and
                    prior<min(int(r["b4BindQpc"]),int(r["b5BindQpc"]))<=int(r["submitQpc"])<=clock,
                    "turn actor mismatch")
    before,after=cameras[1:]
    require(all(abs(float(issued[k])-float(after[k]))<=.0001 for k in
                "px py pz rx ry rz ux uy uz fx fy fz".split()),"turn readback mismatch")
    def yaw(r):
        x,z=float(r["fx"]),float(r["fz"])
        require(abs(math.hypot(x,z)-1)<.002,"non-unit seat axis")
        return math.atan2(x,z)
    angle=abs(math.degrees(math.remainder(yaw(after)-yaw(before),2*math.pi)))
    require(angle>5,"turn missing")
    return angle


def seat_join(folder,t):
    rows=[r for r in read_rows(folder/"seat-probe.tsv") if int(r["frame"]) in (t["armed"],t["core"])]
    require(len(rows)==2 and [int(r["frame"]) for r in rows]==[t["armed"],t["core"]],
            "missing or duplicate seat")
    a,b=rows
    require(all(r["model"]=="8070" and r["valid"]=="1" for r in rows) and
            int(b["qpc"])==t["qpc"] and int(b["refFrame"])==t["armed"] and
            0<int(a["qpc"])==int(b["refQpc"])<t["qpc"], "seat reference mismatch")
    extra={"turn_degrees":turn_join(folder,t,a)} if t.get("trigger")=="first-turn" else {}
    return dict(**extra,source=int(a["frame"]),source_qpc=int(a["qpc"]),owner_known=int(b["ownerKnown"]))


def dual(path, t, cam):
    require(path.stat().st_size == RET["HEADER"].size+8*RET["SIZE"], "incomplete dual planes")
    data = path.read_bytes()
    magic,w,h,fmt,core,slot,reads,writes,qpc,hz,*values = RET["HEADER"].unpack_from(data)
    require((magic,w,h,fmt,core,slot,reads,writes,qpc) ==
            (b"AC6DSP01",1920,1080,28,t["core"],61,1,1,t["qpc"]) and hz>0, "dual header mismatch")
    require(all(map(math.isfinite,values)) and 0.1 < values[-1] < 3.14,"invalid optics")
    if cam:
        names="rx ry rz ux uy uz fx fy fz px py pz verticalRad".split()
        require(all(math.isclose(float(cam[k]),v,rel_tol=1e-6,abs_tol=1e-6)
                    for k,v in zip(names,values)), "dual camera mismatch")
    return data


def profile(layer):
    """Use only the sparse layer. Translate a copy for shape checks, never for mask keys."""
    outer, inner = set(),set()
    for i,c in layer.pixels:
        red,alpha=c&255,c>>24
        require(red and not c&0xffff00 and alpha in (0,red), "unexpected color profile")
        require(0 < i%1920 < 1919 and 0 < i//1920 < 1079, "border clipping cannot be excluded")
        (inner if alpha else outer).add(i)
    def size(points):
        x,y,u,v=RET["bounds"](points)
        return u-x,v-y
    dots=[p for p in RET["components"](inner) if max(size(p))<=4]
    require(len(dots)==1,"ambiguous center dot")
    x,y,u,v=RET["bounds"](dots[0])
    cx,cy=(x+u)/2,(y+v)/2
    dx,dy=960-int(cx),548-int(cy)
    shift=dy*1920+dx
    require(all(0<=i%1920+dx<1920 and 0<=i//1920+dy<1080 for i,_ in layer.pixels),
            "unrelated or wrapped components")
    RET["classify"]({i+shift for i in outer},{i+shift for i in inner})
    ticks=set().union(*(p for p in RET["components"](inner) if 9<=max(size(p))<=14))
    groups={k:RET["summary"](s) for k,s in (("9495",outer | (inner-ticks)),("96",ticks))}
    return dict(center=[cx,cy],offset_from_F10022=[cx-960,cy-548.5],groups=groups)


def passes(folder, t, out):
    core=t["core"]
    meta,rows=HUD["load"](folder/f"hud-passes-{core}.tsv")
    require(meta["qpc"]==t["qpc"] and meta["matched"]==1 and rows and len(rows[0])==81,
            "wrong pass or timestamp")
    group=[r for _,r in HUD["ui_writers"](meta, rows)]
    # Report candidate rank even if other HUD widgets changed list length.
    candidates=[]
    for i in range(len(group)-3):
        four=group[i:i+4]
        if [r["count"] for r in four]==["684","750","30","30"]:
            candidates.append(i+1)
    out["hud_draws"]=len(group)
    out["possible_start_ranks"]=candidates
    out["boundary"]=[{k:r[k] for k in ("list","ordinal","pso","kind","count","instances","stride0",
                                      "depthEnable","stencilEnable","rt0WriteMask")} for r in group[93:97]]
    RET["sequence"](group,97)
    return int(group[93]["list"])


def inspect_layer(path,text,t):
    with path.open("rb") as stream:
        layer=LAYER["decode"](stream.read(40+8*LAYER["LIMIT"]+1))
    require((layer.frame,layer.qpc)==(t["core"],t["qpc"]), "layer frame mismatch")
    LAYER["check_log"](text,layer)
    return layer


def check_groups(layer, position, measured):
    for k,count,alpha in (("9495",layer.first,layer.first-layer.additive),
                          ("96",layer.second,layer.second)):
        m=measured[k]
        require(all(m[n]==v for n,v in position["groups"][k].items()) and
                (m["changed"],m["rgb"],m["alpha"])==(count,count,alpha), f"group {k} disagrees")
    return True


def check_evidence(text,t,comparison):
    values=one(text,rf"AC TEST layer evidence core={t['core']} final=1 sink=1 compared=(\d+) "
                    r"blackMismatch=0 whiteMismatch=0 whiteVsOver=(\d+)$","dual evidence")
    require(tuple(map(int,values))==(comparison["black_matches"],comparison["white_vs_over"]),
            "evidence does not match source")
    return True


def blend(text,t,rows):
    # ReShade enum order: RGB and alpha each use (src, dst, op). Match the
    # actual command-list ordinals, which need not equal the ranks on this RT.
    require(len(rows)==4,"missing boundaries")
    result={}
    for rank,row in enumerate(rows[:3],94):
        p=(rf"AC TEST layer blend core={t['core']} list={row['list']} ordinal={row['ordinal']} "
           rf"pso={row['pso']} enable=1 rgb=(\d+,\d+,\d+) alpha=(\d+,\d+,\d+) logic=-1 atoc=0$")
        rgb,alpha=one(text,p,f"RT0 blend {rank}")
        expected=("6,1,0","0,1,0") if rank==94 else ("5,1,0","1,7,0")
        require((rgb,alpha)==expected,f"unexpected blend at {rank}: {rgb} / {alpha}")
        result[str(rank)]="additive" if rank==94 else "screen"
    return result


def raw_stamp(text):
    core,qpc=one(text,r"AC TEST matched dual HUD core=(\d+) present=61 qpc=(\d+)$","dual stamp")
    return dict(core=int(core),qpc=int(qpc),slot=61)


def replay_white(layer,data):
    """Only valid for the proven, disjoint 94 and 95/96 color supports."""
    offset=RET["HEADER"].size+4*RET["SIZE"]
    mismatch=0
    for i,c in layer.pixels:
        # Over transparent black the effective additive contribution already
        # includes src_alpha; multiplying by the stored zero alpha would erase it.
        def channel(shift,dst=255):
            emitted=(c>>shift)&255
            if c>>24:
                return dst+((255-dst)*emitted+127)//255
            return min(255,dst+emitted)
        expected=channel(0)|(channel(8)<<8)|(channel(16)<<16)
        mismatch+=(struct.unpack_from("<I",data,offset+4*i)[0]&0xffffff)!=expected
    return mismatch


def distance_evidence(folder,text,t):
    result=DISTANCE["audit"](folder,log=text)
    core,follow=result["frame"],result["followup_frame"]
    require(result["verified_probe"] and not result["exclusive"] and not result["removed_from_hud"]
            and (core,result["qpc"])==(t["core"],t["qpc"]) and result["later_changes"]==0,
            "distance stamp or final black-plane mismatch")
    require(text.count("AC TEST HUD distance ")==1 and text.count("AC TEST distance probe ")==2,
            "ambiguous distance evidence")
    for frame,cmd in ((core,result["command"]),(follow,result["witness"])):
        one(text,rf"AC TEST distance probe core={frame} list={cmd['command_list']} rank=111 "
                 rf"ordinal={cmd['ordinal']} pso={cmd['pso']} enable=1 rgb=6,7,0 alpha=0,7,0 logic=-1 atoc=0$",
            f"distance blend F{frame}")
    return result


def distance_clocks(folder,text,t,result):
    # Only the first draw has pixels. The later draw is a signature witness,
    # with its own Present, camera and seat source, never a second pixel sample.
    core,follow=t["core"],result["followup_frame"]
    require(core<follow and result["followup_present"]==61+follow-core and
            result["followup_qpc"]>t["qpc"],"invalid distance follow-up")
    need={core-1,core,follow-1,follow}
    def keyed(name,key):
        rows=[r for r in read_rows(folder/name) if int(r[key]) in need]
        require(len(rows)==len(need) and [int(r[key]) for r in rows]==sorted(need),
                "missing or duplicate distance clock: "+name)
        return {int(r[key]):r for r in rows}
    cams=keyed("manual-camera.tsv","coreFrame")
    seats=keyed("seat-probe.tsv","frame")
    last=0
    for f in sorted(need):
        c,s=cams[f],seats[f]
        require(last<int(c["qpc"])==int(s["qpc"]) and int(c["frame"])+t["origin"]==f and
                c["valid"]==c["reads"]==c["writes"]==s["valid"]=="1" and s["model"]=="8070"
                and float(s["unitsPerMetre"])==1,"distance seat/camera mismatch")
        last=int(c["qpc"])
        one(text,rf"AC TEST (?:moving|static) seat frame={f} elapsed={int(c['ms'])} from={f-1} next=1 readAtSeat=1$",
            f"distance seat F{f}")
    def pair(f,stamp,present):
        c,s,source=cams[f],seats[f],seats[f-1]
        require(int(s["qpc"])==stamp and int(s["refFrame"])==f-1 and
                int(s["refQpc"])==int(source["qpc"]) and int(cams[f-1]["ms"])<=int(c["ms"]),
                "distance seat source mismatch")
        require(all(math.isclose(float(c[a+b]),float(source[a+b]),abs_tol=1e-6,rel_tol=1e-6)
                    for a in "pruf" for b in "xyz"),"distance pose mismatch")
        return dict(frame=f,qpc=stamp,present=present,ms=int(c["ms"]),source=f-1,
                    source_qpc=int(source["qpc"]),source_ms=int(cams[f-1]["ms"]))
    sample=pair(core,t["qpc"],61)
    witness=pair(follow,result["followup_qpc"],result["followup_present"])
    require(sample["ms"]==t["sample_ms"] and sample["source_ms"]==t["arm_ms"] and
            sample["ms"]<=witness["source_ms"]<=witness["ms"]<9000,"distance time mismatch")
    return dict(sample=sample,witness=witness)


def audit(folder, log=None):
    folder=Path(folder).resolve()
    out=dict(session=folder.name,verified=False,removed_from_hud=False,errors={})
    def stage(name, fn, *args):
        try:
            return fn(*args)
        except ERRORS as e:
            out["errors"][name]=str(e)
            return None
    out["files"]=stage("inventory",inventory,folder) or {}
    text=stage("log",read_log,Path(log) if log else folder/"AC6VR.log",folder)
    if text is None:
        out["status"]="unbound-log"
        return out
    out["events"]=events(text)
    out["status"]=reason(text,out["files"])
    out["combat_window"]="AC TEST OPERATION combat window " in text
    out["closed"]="Inspection closed after " in text
    if out["status"]!="files-present":
        out["errors"]["capture"]=out["status"]
    t=stage("timeline",timeline,text)
    out["timeline"]=t
    if t:
        out["seat"]=stage("seat",seat_join,folder,t)
    else:
        # An ordinary acquisition still provides useful render evidence.
        # Never label it as seat capture, even if every pixel agrees.
        if "AC TEST matched dual HUD " not in text:
            return out
        t=stage("raw_stamp",raw_stamp,text)
        if not t:
            return out
        out["raw_only"]=t
    cam=stage("camera",camera,folder,t)
    if cam:
        out["camera"]=dict(frame=int(cam["frame"]),ms=int(cam["ms"]),core=int(cam["coreFrame"]))
    if text.count("AC TEST display: saved")!=1:
        out["errors"]["save"]="no completed publication"
    data=stage("dual",dual,folder/"display.ac6hud",t,cam)
    if distance_mode(text,out["files"]):
        out["mode"]="distance"
        evidence=stage("distance",distance_evidence,folder,text,t)
        if evidence:
            out["distance"]=evidence
            if out["timeline"]:
                out["distance_clocks"]=stage("distance_clocks",distance_clocks,folder,text,t,evidence)
        out["raw_verified"]=not (out["errors"].keys()-{"seat","timeline","capture","distance_clocks"}) and bool(
            cam and data and evidence and out["status"]!="mixed-hud-modes")
        out["verified"]=not out["errors"] and out["raw_verified"] and bool(out.get("distance_clocks"))
        if out["status"]=="files-present":
            out["status"]="verified" if out["verified"] else "evidence-mismatch"
        return out
    command=stage("passes",passes,folder,t,out)
    if command:
        out["command_list"]=command
        out["blend"]=stage("blend",blend,text,t,out.get("boundary",[]))
    out["follow_up"]=stage("eligibility",RET["follow_up"],folder,text,t["core"],t["qpc"],97)
    if command:
        record=stage("group",RET["parse_measurement"],text,t["core"],command)
        if record and record[0]=="group":
            out["groups"]=record[1]
        elif record:
            out["errors"]["group"]="expected grouped diagnostic"
    layer=stage("layer",inspect_layer,folder/"reticle.ac6layer",text,t)
    if layer:
        out["layer_pixels"]=len(layer.pixels)
        position=stage("shape",profile,layer)
        if position:
            out["profile"]=position
            if "groups" in out:
                stage("masks",check_groups,layer,position,out["groups"])
        if data:
            result=stage("colors",LAYER["check_final"],layer,data)
            if result:
                out["comparison"]=result
                stage("evidence",check_evidence,text,t,result)
                if position and out.get("blend") and "groups" in out and "masks" not in out["errors"]:
                    result["white_vs_blend"]=replay_white(layer,data)
                    if result["white_vs_blend"]:
                        out["errors"]["blend_white"]="predicted white replay differs"
    out["raw_verified"]=not (out["errors"].keys()-{"seat","timeline","capture"}) and bool(
        command and cam and layer and data and out.get("comparison") and out.get("groups") and out.get("blend"))
    out["verified"]=not out["errors"] and out["raw_verified"]
    if out["status"]=="files-present":
        out["status"]="verified" if out["verified"] else "evidence-mismatch"
    return out


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("session",type=Path)
    p.add_argument("--log",type=Path)
    args=p.parse_args()
    report=audit(args.session,args.log)
    print(json.dumps(report,indent=2))
    return 0 if report["verified"] else 1


if __name__=="__main__":
    raise SystemExit(main())

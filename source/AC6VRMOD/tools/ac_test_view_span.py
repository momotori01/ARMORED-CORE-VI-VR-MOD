"""Offline AC TEST. Compare camera origins/times across valid intervals, never substitute previous frames."""
import argparse
import collections
import csv
import json
import math
from pathlib import Path
import re
import runpy
import statistics
import sys

E=runpy.run_path(str(Path(__file__).with_name("ac_test_view_evidence.py")))
S=runpy.run_path(str(Path(__file__).with_name("ac_test_scene_audit.py")))
H,M=E["H"],E["M"]
require=E["check"]
CAM="rx ry rz ux uy uz fx fy fz px py pz verticalRad".split()


def stats(values):
    return dict(min=min(values),median=statistics.median(values),max=max(values)) if values else None


def angle(a,b):
    return math.degrees(math.acos(max(-1,min(1,M["dot"](a,b)/math.sqrt(M["dot"](a,a)*M["dot"](b,b))))))


def b8_diagnostic(row,view,actor,previous,current,seat):
    """Independent inverse-view evidence. Never construct a draw/lens pair."""
    v={k:int(x) for k,x in view.items() if k!="order"}
    require(int(previous["coreFrame"])+1==int(current["coreFrame"])==v["coreFrame"] and
            int(previous["qpc"])==int(seat["sourceQpc"]) and int(current["qpc"])==v["qpc"] and
            previous["valid"]==current["valid"]=="1","B8 camera mismatch")
    if actor:
        require(int(actor["qpcFrequency"])==v["frequency"] and int(actor["coreFrame"])==v["coreFrame"],
                "B8 actor stamp")
    prev=[float(previous[k]) for k in CAM]
    latest=[float(current[k]) for k in CAM]
    E["valid_pose"](prev)
    E["valid_pose"](latest)
    audit=S["compare"](row,v,actor,S["movement"].pose(previous),S["movement"].pose(current),seat)
    data=dict(status="no-inverse",reason=audit["reason"],scene_mode=int(row["mode"]),
              paired=audit["paired"],matches=audit["matches"],projection_authorized=False)
    if not row["inversePose"]:
        return data
    bit=int(row["orientation"])
    focal=float(row["focalY"])
    # A diagonal term is unchanged by transposition. Compare angles assuming
    # unit clip depth; this cannot select a VP layout or prove its centre.
    vfov=2*math.atan2(1,abs(focal))
    settings={"previous":prev[-1],"original":float(seat["original"].split(",")[-1]),
              "readback":latest[-1]}
    require(all(.1<x<3.14 for x in settings.values()),"B8 FOV")
    data.update(status="inverse-only" if int(seat["mode"])==0 else "inverse-with-seat-draw",
                inverse_orientation="direct" if bit==1 else "transposed",
                lens_mask=int(row["lens"]),compatible_mask=int(row["compatible"]),
                basis_error=float(row["basis"+str(bit-1)]),
                translation_error=float(row["translation"+str(bit-1)]),
                focal_y=focal,unit_clip_vfov_deg=math.degrees(vfov),
                vfov_delta_deg={k:math.degrees(vfov-x) for k,x in settings.items()})
    for k in ("lead_ms","read_sequence","clip_sign","view_reciprocal","projection_reciprocal",
              "vp_reciprocal","rotation_only","errors"):
        data[k]=audit[k]
    return data


def b8_summary(items):
    rows=[r["b8"] for r in items if "b8" in r]
    poses=[r for r in rows if "inverse_orientation" in r]
    return dict(status=dict(collections.Counter(r["status"] for r in rows)),
                reason=dict(collections.Counter(r.get("reason","no-record") for r in rows)),
                inverse_orientation=dict(collections.Counter(r["inverse_orientation"] for r in poses)),
                view_reciprocal=sum(r["view_reciprocal"] for r in poses),
                projection_reciprocal=sum(r["projection_reciprocal"] for r in poses),
                vp_reciprocal=sum(r["vp_reciprocal"] for r in poses),
                unit_clip_vfov_deg=stats([r["unit_clip_vfov_deg"] for r in poses]),
                original_abs_delta_deg=stats([abs(r["vfov_delta_deg"]["original"]) for r in poses]),
                projection_authorized=False)


def observations(receipt,b8=None):
    c=receipt["clocks"]
    orig,read=receipt["original"],receipt["readback"]
    result=dict(frame=c["coreFrame"],mode=c["mode"],clean=c["clean"],held=receipt["held"],
                original_readback_units=math.dist(orig[9:12],read[9:12]),
                original_readback_deg=angle(orig[6:9],read[6:9]),
                read_minus_write_ms=(c["readQpc"]-c["writeQpc"])*1000/c["frequency"])
    if b8 is not None:
        result["b8"]=b8
    if "draw" not in receipt:
        if b8 is None:
            result["b8"]=dict(status="no-record",projection_authorized=False)
        else:
            # Seat mode zero means no validated draw, not necessarily no B8.
            reason="b8-"+b8["status"]+"-"+b8["reason"].replace("_","-")
            result["held"]=[reason if x=="missing-b8-view" else x for x in receipt["held"]]
        return result
    draw=receipt["draw"]
    sx,sy,ox,oy=receipt["lens"]
    for key,pose in (("original",orig),("readback",read)):
        result["scene_"+key+"_units"]=math.dist(draw[9:12],pose[9:12])
        result["scene_"+key+"_deg"]=angle(draw[6:9],pose[6:9])
    result.update(scene_minus_write_ms=(c["beginQpc"]-c["writeQpc"])*1000/c["frequency"],
                  submit_minus_write_ms=(c["submitQpc"]-c["writeQpc"])*1000/c["frequency"],
                  scene_cx=960*(1+ox),scene_cy=540*(1-oy),scene_fx=960*sx,scene_fy=540*sy,
                  readback_focal=M["optics"](read))
    return result


def preflight(folder,text):
    """Recognize only a closed, failed trainer confirmation. Never loosen the gate."""
    path=folder/"auto-ac-test-error.json"
    if "AC TEST OPERATION combat window " in text or not path.is_file():
        return None
    require(path.stat().st_size<=4096,"oversize failure log")
    log=json.loads(path.read_text("utf8"))
    tail={"trainer target timeout":7,"unconfirmed trainer landing":4}.get(log["reason"])
    if not tail and not log["reason"].startswith("TRAINER_DONE:"):
        return None
    require(folder.name.endswith("-"+str(log["pid"])) and
            (tail or log["reason"]=="TRAINER_DONE: expected target_candidate, got unknown") and
            "AC TEST seat HUD requested " in text and
            "AC TEST matched dual HUD " not in text and
            "AC TEST recording accepted" not in text and
            not any((folder/key).exists() for key in ("seat-views.tsv","display.ac6hud","seat-probe.tsv","view-timing.tsv"))
            and not any(folder.glob("ac-test.start*")), "inconsistent stop")
    number=log["latest_image"]
    require(number==log["requests_used"]+1 and 1<number<=999 and
            re.findall(r"Inspection closed after (\d+) images$",text,re.M)==[str(number)],
            "wrong final image")
    result=[]
    if tail:
        require(tail<number<=80 and "AC TEST OPERATION route," in text and
                not any(folder.glob("*.req")) and not any(folder.glob(f"inspect-{number:03}-*.req.used")) and
                not any(folder.glob(f"inspect-{number+1:03}.*")), "unfinished inspection")
        before=number-tail
        resume=folder/f"inspect-{before:03}.txt"
        require(not resume.is_symlink() and resume.stat().st_size<=128,"invalid resume stamp")
        frame,tick,stage=resume.read_text("ascii").splitlines()
        require(frame.isdigit() and tick.isdigit() and stage=="TRAINER_RESUME" and
                re.findall(rf"Inspection {before} ready frame=(\d+) stage=3$",text,re.M)==[frame] and
                len(re.findall(rf"Inspection accepted one step on frame {frame} stage=3$",text,re.M))==1,
                "unverified resume")
        request=folder/f"inspect-{before:03}-{tick}.req.used"
        require(not request.is_symlink() and request.stat().st_size<=96 and
                re.fullmatch(rb"TRAINER_RESUME [0-9a-f]{16}",request.read_bytes()),"unexpected resume request")
    for n in range(number-(tail or 2)+1,number+1):
        stamp=folder/f"inspect-{n:03}.txt"
        require(not stamp.is_symlink() and stamp.stat().st_size<=128,"invalid inspection stamp")
        f,clock,state=stamp.read_text("ascii").splitlines()
        require(state=="TRAINER_DONE" and f.isdigit() and clock.isdigit() and
                re.findall(rf"Inspection {n} ready frame=(\d+) stage=3$",text,re.M)==[f],
                "wrong inspection stamp")
        if tail and n<number:
            used=folder/f"inspect-{n:03}-{clock}.req.used"
            require(list(folder.glob(f"inspect-{n:03}-*.req.used"))==[used] and
                    not used.is_symlink() and used.stat().st_size==7 and used.read_bytes()==b"CAPTURE",
                    "expected capture only")
        if result:
            dt=int(clock)-result[-1]["tick"]
            require(result[-1]["frame"]<int(f) and (1200<=dt<=12000 if tail else dt>0),
                    "unordered inspections")
        elif tail:
            require(int(frame)<int(f) and 1200<=int(clock)-int(tick)<=12000,"unordered resume")
        result.append(dict(image=n,frame=int(f),tick=int(clock)))
    if tail:
        require(not any(int(f)>=result[0]["frame"] for f in
                        re.findall(r"Inspection accepted one step on frame (\d+)",text)),
                "unexpected action after resume")
    return dict(session=folder.name,measurement=None,target=None,inspection=result,
                failure=log["reason"],lock_verified=False,owner_known=False,
                status="held",reasons=["no-combat-window","trainer-target-not-confirmed"],
                tracking_identified=False,eligible_for_projection=False)


def describe_tail(folder,report,reference):
    """Archived visual observations only. Never infer a lock or enable a projection."""
    import ac_test_arrival as arrival
    import auto_ac_test as auto
    from PIL import Image
    refs=auto.trainer_reference(reference)
    previous=None
    for item in report["inspection"]:
        native=auto.read_image(folder/f"inspect-{item['image']:03}.ppm")
        label=auto.trainer_label(native,refs,arrival,report_spawn=True)
        evidence=arrival.hud_evidence(Image.fromarray(native))
        red,green,blue=auto.crop(native,(876,450,168,165)).astype("int16").transpose(2,0,1)
        body=auto.crop(native,(927,522,66,84))
        item.update(label=label,elapsed_ms=item["tick"]-report["inspection"][0]["tick"],
                    hud=evidence._asdict(),hud_visible=evidence.visible,
                    central_red_pixels=int(((red>100)&(red-green>65)&(red-blue>60)).sum()),
                    similar_to_previous=bool(auto.trainer_match(body,previous,(0,0,66,84),.995))
                    if previous is not None else None)
        previous=body.copy()


def actor_gate(m,r):
    paired=m["valid"]==m["paired"]==m["gbuffer"]=="1" and m["lod"]=="full"
    # A missing actor pair can still accompany an independent camera sample.
    # Never consume a draw or infer identity from an unpaired receipt.
    if not paired:
        require(r["mode"]=="0" and not r["draw"] and not r["lens"] and
                all(int(r[k])==0 for k in ("generation","ticket","submission","bindQpc",
                                             "beginQpc","endQpc","submitQpc","ordered")),
                "unpaired draw receipt")
    return paired


def inspect(folder,reference=None):
    text=H["read_log"](folder/"AC6VR.log",folder)
    failure=preflight(folder,text)
    if failure is not None:
        if reference is not None:
            describe_tail(folder,failure,reference)
        return failure
    require(reference is None,"trainer replay only applies to stopped preflight")
    t=H["timeline"](text)
    H["seat_join"](folder,t)
    cam=H["camera"](folder,t)
    data=H["dual"](folder/"display.ac6hud",t,cam)
    hz=H["RET"]["HEADER"].unpack_from(data)[9]
    def group(name,key="coreFrame",model=None):
        d=collections.defaultdict(list)
        for row in H["read_rows"](folder/name):
            if model is None or row["model"]==model:
                d[int(row[key])].append(row)
        return d
    def one(group,f,name):
        return E["single"](group.get(f,[]),name)
    views=group("view-timing.tsv")
    camera=group("manual-camera.tsv")
    seat=group("seat-probe.tsv","frame")
    actor=group("core-actor-timing.tsv",model="8070")
    model=group("core-actors.tsv",model="8070")
    rows=group("seat-views.tsv")
    audit=folder/"scene-audit.tsv"
    scene=None
    if audit.exists():
        scene=S["movement"].indexed(S["timing"].read(audit,S["FIELDS"]),"coreFrame")
    accepted=[]
    rejected={}
    for f in rows:
        try:
            r=one(rows,f,"seat receipt")
            m=one(model,f,"8070")
            paired=actor_gate(m,r)
            c=one(camera,f,"readback")
            require(c["valid"]==c["reads"]==c["writes"]=="1","invalid camera")
            s=one(seat,f,"seat")
            require(s["model"]=="8070","seat model")
            sample=dict(frame=f,qpc=int(c["qpc"]),camera=[float(c[k]) for k in CAM],
                        actor=dict(sample=int(m["sample"])))
            timing=one(views,f,"view")
            previous=one(camera,f-1,"source")
            clock=one(actor,f,"8070 timing") if f in actor else None
            receipt=E["join"](sample,hz,r,timing,previous,s,clock)
            if not paired:
                receipt["held"].append("no-paired-actor")
            b8=None
            if scene is not None:
                require(f in scene,"missing B8 interval in audit")
                b8=b8_diagnostic(scene[f],timing,clock,previous,c,r)
                require(not clock or (b8["paired"]==paired and int(clock["sample"])==int(m["sample"])),
                        "B8 actor mismatch")
            accepted.append(observations(receipt,b8))
        except (ValueError,TypeError,KeyError,IndexError,ArithmeticError) as exc:
            rejected[f]=str(exc)
    target=[r for r in accepted if r["frame"]==t["core"]]
    results={}
    for mode in sorted(set(r["mode"] for r in accepted)):
        items=[r for r in accepted if r["mode"]==mode]
        results[mode]=dict(count=len(items),clean=sum(r["clean"] for r in items),
            unpaired=sum("no-paired-actor" in r["held"] for r in items),
            before_write=sum(r["submit_minus_write_ms"]<0 for r in items) if mode else None,
            b8=b8_summary(items),
            statistics={k:stats([r[k] for r in items]) for k in items[0] if k not in ("frame","mode","held","clean","b8")})
    return dict(session=folder.name,measurement=t["core"],target=target[0] if target else None,
                input_intervals=len(rows),accepted=len(accepted),rejected=rejected,
                by_mode=results,tracking_identified=False,eligible_for_projection=False)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--trainer-reference",type=Path,help="replay archived preflight images only, still held")
    args=parser.parse_args()
    try:
        sys.path.insert(0,str(Path(__file__).resolve().parent))
        report=inspect(args.folder,args.trainer_reference)
        print(json.dumps(report,indent=2,allow_nan=False))
        sys.exit(0 if report["target"] else 2)
    except (ValueError,OSError,KeyError,TypeError,ArithmeticError,IndexError,csv.Error,AttributeError,ImportError) as exc:
        print(json.dumps(dict(eligible_for_projection=False,error=str(exc))))
        sys.exit(2)

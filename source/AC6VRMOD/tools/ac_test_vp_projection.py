"""AC TEST offline mixed-origin matrix comparison. No live or transfer path."""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ac_test_marker_alignment as marker
import ac_test_vp_residuals as vp
from ac_test_actor_branches import require


def vector(p,m):
    return tuple(sum(p[i]*m[4*i+j] for i in range(4)) for j in range(4))


def product_delta(a,b):
    return tuple(x-y for x,y in zip(vp.mul(a,b),vp.I))


def reconcile(m):
    # Row vectors. A world point needs one subtraction before the relative VP.
    origin=m["IV"][12:15]
    translate=vp.I[:12]+tuple(-x for x in origin)+(1.,)
    absolute=vp.mul(translate,m["VP"])
    inverse_relative=vp.mul(m["IVP"],translate)
    matrices=dict(raw_forward=product_delta(m["VP"],m["IVP"]),
                  raw_backward=product_delta(m["IVP"],m["VP"]),
                  world_forward=product_delta(absolute,m["IVP"]),
                  world_backward=product_delta(m["IVP"],absolute),
                  relative_forward=product_delta(m["VP"],inverse_relative),
                  relative_backward=product_delta(inverse_relative,m["VP"]))
    return absolute,matrices,{k:max(map(abs,v)) for k,v in matrices.items()}


def lens_offset(p):
    require(abs(p[11])>1.e-5,"no perspective")
    return [960*p[8]/p[11],-540*p[9]/p[11]]


def project(m,point,center):
    clip=vector((*point,1.),m)
    require(all(map(math.isfinite,clip)),"invalid projection")
    x,y,z,w=clip
    if w<=1.e-6:
        return dict(status="behind",depth=w)
    pixel=[960*(1+x/w),540*(1-y/w)]
    status=("depth_clipped" if not 0<=z/w<=1 else
            "in_frame" if 0<=pixel[0]<1920 and 0<=pixel[1]<1080 else "outside")
    return dict(status=status,depth=w,pixel=pixel,distance_px=math.dist(pixel,center),
                to_marker=[a-b for a,b in zip(center,pixel)])


def trial(m,point,center,camera):
    absolute,_,_=reconcile(m)
    result=project(absolute,point,center)
    require(result["status"]=="in_frame","reference sample not visible in test frustum")
    clip=vector((*point,1.),absolute)
    back=vector(clip,m["IVP"])
    require(abs(back[3])>1.e-6,"singular reconstruction")
    x,y=lens_offset(m["P"])
    px=result["pixel"]
    require(abs(m["P"][11]-1)<1.e-5 and abs(m["P"][3])+abs(m["P"][7])<1.e-6,
            "unsupported test lens")
    stable=[px[0]-x,px[1]-y]
    read,_=marker.project(camera,point)
    return dict(point=point,relative=result,world=project(vp.mul(m["V"],m["P"]),point,center),
                no_origin_subtraction=project(m["VP"],point,center),
                round_trip_error=math.dist(point,[a/back[3] for a in back[:3]]),
                without_lens_offset=stable,centered_error_px=math.dist(stable,center),
                readback_pixel=read,readback_error_px=math.dist(read,center))


def eligible(sample):
    r=sample["camera"]
    require(sample["layout"]==1 and r.get("view_reciprocal") and r.get("projection_reciprocal") and
            not r.get("vp_reciprocal") and "same.now.relative" in sample["forward_fits"] and
            "same.now.absolute" in sample["inverse_fits"] and not sample["fits"],
            "not the measured mixed-origin case")


def sync(hud,sample,seat):
    ids=sample["clocks"]
    cam=sample["camera"]
    require(hud["seat"] and (hud["frame"],hud["qpc"])==(ids["coreFrame"],ids["qpc"]) and
            cam["paired"] and cam["read_sequence"]=="before_write" and
            cam["matches"]==["previous"] and ids["source"]==hud["frame"]-1 and
            int(seat["sourceQpc"])<ids["bindQpc"] and
            all(int(seat[k])==ids[k] for k in vp.KEYS) and
            0<int(seat["sourceQpc"]) and
            max(abs(x-y) for x,y in zip(hud["camera"],map(float,seat["readback"].split(",")),
                                         strict=True))<.0001,"HUD/receipt mismatch")
    return {k:1000*(int(t)-ids["qpc"])/ids["frequency"] for k,t in
            (("sourceQpc",seat["sourceQpc"]),*((k,ids[k]) for k in
            ("bindQpc","beginQpc","endQpc","submitQpc","writeQpc","readQpc","qpc")))}


def audit(folder):
    folder=Path(folder)
    def stamp():
        files=sorted(f for f in folder.iterdir() if f.is_file() and
                     f.suffix.lower() in {".tsv",".bin",".ac6hud",".ac6layer",".txt",".log"})
        return [(f.name,s.st_size,s.st_mtime_ns) for f in files for s in [f.stat()]]
    start=stamp()
    hud=marker.inspect(folder)
    frame=hud["frame"]
    _,observed=vp.scene.audit(folder)
    timing=vp.scene.timing
    views,_,_=timing.read_views(folder/"view-timing.tsv",timing.cameras(folder/"manual-camera.tsv"))
    rows=timing.read(folder/"scene-audit.tsv",vp.scene.FIELDS)
    seats=vp.scene.movement.indexed(vp.scene.movement.table(folder/"seat-views.tsv"),"coreFrame")
    require(frame in seats,"missing seat receipt")
    errors=Counter()
    offsets=Counter()
    neighbors={}
    total=consecutive=alternating=0
    prior=None
    for sample in vp.join(folder/"scene-vp.bin",rows,views,observed):
        eligible(sample)
        k=sample["clocks"]["coreFrame"]
        m=sample["matrices"]
        _,_,residuals=reconcile(m)
        for key,v in residuals.items():
            errors[key]=max(errors[key],v)
        for key,model in (("forward","relative"),("inverse","absolute")):
            errors[key]=max(errors[key],sample[key]["same.now."+model])
        shift=tuple(round(n,6) for n in lens_offset(m["P"]))
        offsets[shift]+=1
        if sample["previous_frame"] is not None:
            consecutive+=1
            alternating+=int(prior!=shift)
        prior=shift
        total+=1
        if abs(k-frame)<=1:
            neighbors[k]=sample
    require(frame in neighbors,"no matrix at HUD stamp")
    s=neighbors[frame]
    m=s["matrices"]
    delta=sync(hud,s,seats[frame])
    require(frame-1 in views and views[frame-1]["qpc"]==int(seats[frame]["sourceQpc"]),
            "wrong source QPC")
    _,matrices,peaks=reconcile(m)
    summary=dict(session=folder.name,frame=frame,hud_qpc=hud["qpc"],marker=hud["marker"],
                 intervals=total,peak_errors=errors,
                 offset_px=[dict(x=k[0],y=k[1],n=v) for k,v in sorted(offsets.items())],
                 consecutive=consecutive,offset_changes=alternating,clocks=s["clocks"],
                 from_present_ms=delta,camera=s["camera"],actor=hud["actor"],residuals=matrices,
                 frame_max=peaks,neighbors={},anchors={},eligible_for_projection=False,
                 projection_authorized=False,live_publish=False,target_identity_verified=False,
                 camera_proven=False,analysis_only=True)
    for k,item in neighbors.items():
        if k<frame and s["previous_frame"]!=k or k>frame and item["previous_frame"]!=frame:
            continue
        a=item["matrices"]
        summary["neighbors"][k]=dict(camera_matches=item["camera"]["matches"],
             present=item["clocks"]["qpc"],offset_px=lens_offset(a["P"]),
             yaw_deg=math.degrees(math.atan2(a["IV"][8],-a["IV"][10])),
             position=a["IV"][12:15],source=item["clocks"]["source"])
    for name,data in hud["anchors"].items():
        summary["anchors"][name]=trial(m,data["point"],hud["marker"],hud["camera"])
    require(stamp()==start,"recording changed")
    return summary


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    args=cli.parse_args()
    try:
        print(json.dumps(audit(args.folder),indent=2,allow_nan=False))
    except (ValueError,KeyError,OSError,csv.Error,struct.error) as exc:
        cli.error(str(exc))

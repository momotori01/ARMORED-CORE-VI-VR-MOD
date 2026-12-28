"""Offline AC TEST HUD rays and original-camera counterfactuals. No publication."""
import argparse
import csv
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import ac_test_marker_alignment as marker
import ac_test_view_span as span
import ac_test_vp_residuals as vp
from ac_test_actor_branches import require


def unproject(camera,pixel,offset,depth):
    """Depth is signed distance along the optical axis, not radial distance."""
    f=marker.optics(camera)
    require(math.isfinite(depth) and depth>0 and len(pixel)==len(offset)==2 and
            all(math.isfinite(v) for pair in (pixel,offset) for v in pair),"invalid ray")
    x,y=marker.sub(pixel,offset)
    ray=marker.world(marker.axes(camera),[(x-960)/f,(540-y)/f,1.])
    length=math.sqrt(marker.dot(ray,ray))
    return dict(direction=[v/length for v in ray],axial_depth=depth,range_units=depth*length,
                point=marker.add(camera[9:12],[v*depth for v in ray]))


def predict(camera,point,center,offset):
    marker.optics(camera)
    if marker.dot(marker.sub(point,camera[9:12]),camera[6:9])<=.001:
        return dict(status="behind")
    pixel,depth=marker.project(camera,point)
    result=dict(status="projected",xy=pixel,error_px=math.dist(pixel,center),depth=depth)
    if offset is not None:
        # The scene's measured lens center is tested, never assumed to be used by the HUD.
        shifted=marker.add(pixel,offset)
        result.update(hypothetical_xy=shifted,hypothetical_error_px=math.dist(shifted,center))
    return result


def draw_matrix(record,hud):
    s=record["frame"]
    c=s["clocks"]
    require(c["coreFrame"]==hud["frame"] and c["qpc"]==hud["qpc"] and
            s["camera"]["paired"] and s["camera"]["read_sequence"]=="before_write" and
            s["camera"]["matches"]==["previous"] and s["layout"]==1 and
            s["camera"]["view_reciprocal"] and s["camera"]["projection_reciprocal"] and
            not s["camera"]["vp_reciprocal"] and "same.now.relative" in s["forward_fits"] and
            "same.now.absolute" in s["inverse_fits"] and not s["fits"],"unmatched drawing evidence")
    m=s["matrices"]
    t=vp.I[:12]+tuple(-x for x in m["IV"][12:15])+(1.,)
    world=vp.mul(t,m["VP"])
    require(max(vp.reciprocal(world,m["IVP"]))<.002 and abs(m["P"][11]-1)<1.e-5,
            "inconsistent world matrix")
    return world,[960*s["projection_ndc"][0],-540*s["projection_ndc"][1]]


def draw_pixel(world,point):
    r=(*point,1.)
    x,y,z,w=[sum(r[i]*world[4*i+j] for i in range(4)) for j in range(4)]
    require(all(map(math.isfinite,(x,y,z,w))) and w>.001 and 0<=z<=w,"outside depth interval")
    return [960*(1+x/w),540*(1-y/w)]


def transfer(camera,center,point,world,offset):
    _,depth=marker.project(camera,point)
    cases={}
    for name,bias in (("centered",[0.,0.]),("scene_offset_hypothesis",offset)):
        ray=unproject(camera,center,bias,depth)
        require(math.dist(marker.add(marker.project(camera,ray["point"])[0],bias),center)<.001,
                "source ray roundtrip")
        px=draw_pixel(world,ray["point"])
        # Perturb axial depth, holding the source angle fixed. Never fit the marker.
        cases[name]=dict(ray,scene_xy=px,scene_without_offset=marker.sub(px,offset),
                         sensitivity_xy=[draw_pixel(world,unproject(camera,center,bias,depth*a)["point"])
                                         for a in (.95,1.05)])
    return cases


def adjacent(rows,frame,validated,qpc):
    require(validated.get("target") and validated["measurement"]==frame and
            int(rows[frame]["qpc"])==qpc,"invalid HUD receipt")
    trio=[]
    for k in range(frame-1,frame+2):
        require(k in rows and k not in validated["rejected"],"unverified original camera")
        r=rows[k]
        if trio:
            prior=trio[-1]
            require(int(r["sourceQpc"])==int(prior["qpc"]) and
                    int(r["intervalId"])==int(prior["intervalId"])+1 and
                    r["frequency"]==prior["frequency"],"discontinuous original camera")
        require(int(r["source"])==k-1 and int(r["coreFrame"])==k and
                0<int(r["sourceQpc"])<int(r["writeQpc"])<int(r["readQpc"])<int(r["qpc"]),
                "stale seat stamp")
        trio.append(r)
    return trio


def held_out(hud,reference,key):
    require(hud["session"]!=reference["session"] and not reference["seat"] and hud["seat"],
            "not an independent reference")
    a=hud["anchors"][key]
    delta=reference["anchors"][key]["local_delta"]
    return marker.add(a["point"],marker.world(a["basis"],delta))


def audit(folder):
    folder=Path(folder).resolve()
    def stamps():
        return [(d.name,f.name,s.st_size,s.st_mtime_ns) for d in (folder,folder.parent/marker.A,folder.parent/marker.B)
                if d.is_dir() for f in sorted(d.iterdir()) if f.is_file() and f.suffix.lower() in
                {".tsv",".ac6hud",".ac6layer",".log",".bin",".txt"} for s in (f.stat(),)]
    start=stamps()
    hud=marker.inspect(folder)
    require(all((folder.parent/n).is_dir() for n in (marker.A,marker.B)),
            "native ray requires both sibling reticle references (PID52932 and PID16416)")
    require(hud["seat"] and hud["marker"] and (folder/"seat-views.tsv").exists(),
            "no original camera receipt")
    center=hud["marker"]
    frame=hud["frame"]
    rows=vp.scene.movement.indexed(vp.scene.movement.table(folder/"seat-views.tsv"),"coreFrame")
    trio=adjacent(rows,frame,span.inspect(folder),hud["qpc"])
    world=offset=None
    if (folder/"scene-vp.bin").exists():
        world,offset=draw_matrix(vp.audit(folder,frame),hud)
    refs=[marker.inspect(folder.parent/n) for n in (marker.A,marker.B)]
    points={key:data["point"] for key,data in hud["anchors"].items()}
    for ref in refs:
        for key in hud["anchors"]:
            points[key+"@"+ref["session"].split("-")[-1]]=held_out(hud,ref,key)
    result=dict(session=folder.name,frame=frame,hud_qpc=hud["qpc"],marker=center,points=points,
                captured_lens_offset_px=offset,originals={},readbacks={},scene={},conditional={},
                held=["camera selection unknown","target and depth unverified","no live use"],
                eligible_for_projection=False,projection_authorized=False,live_publish=False,
                analysis_only=True,target_identity_verified=False,camera_proven=False)
    for row in trio:
        k=int(row["coreFrame"])
        for column in ("original","readback"):
            camera=list(map(float,row[column].split(",")))
            span.E["valid_pose"](camera)
            name=column+"s"
            result[name][k]=dict(pose=camera,write_qpc=int(row["writeQpc"]),read_qpc=int(row["readQpc"]),
                predictions={key:predict(camera,p,center,offset) for key,p in points.items()})
            if world and column=="original":
                result["conditional"][k]=transfer(camera,center,points["b5_slot13"],world,offset)
    if world:
        for key,p in points.items():
            xy=draw_pixel(world,p)
            stable=marker.sub(xy,offset)
            result["scene"][key]=dict(xy=xy,error_px=math.dist(xy,center),
                                      centered_xy=stable,centered_error_px=math.dist(stable,center))
    require(stamps()==start,"changing input")
    return result


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    args=cli.parse_args()
    try:
        print(json.dumps(audit(args.folder),allow_nan=False,indent=2))
    except (ValueError,KeyError,TypeError,IndexError,OSError,struct.error,csv.Error,ArithmeticError) as e:
        cli.error(str(e))
